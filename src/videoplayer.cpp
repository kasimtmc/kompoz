#include <kompoz/videoplayer.hpp>
#include "media_playback_data.hpp"

#include <kompoz/display_list.hpp>
#include <kompoz/draw.hpp>
#include <kompoz/lifecycle.hpp>
#include <kompoz/media_downloads.hpp>
#include <kompoz/material.hpp>
#include <kompoz/strings.hpp>
#include <kompoz/window.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <mutex>
#include <regex>
#include <sstream>
#include <stdexcept>

#if defined(__APPLE__)
#include <TargetConditionals.h>
#endif

namespace kompoz {

namespace detail {

namespace {
std::function<std::vector<uint8_t>(const std::string&)>& httpGetter() {
    static std::function<std::vector<uint8_t>(const std::string&)> get;
    return get;
}
} // namespace
void setHttpGet(std::function<std::vector<uint8_t>(const std::string& url)> get) { httpGetter() = std::move(get); }
std::function<std::vector<uint8_t>(const std::string&)>& fileReader() {
    static std::function<std::vector<uint8_t>(const std::string&)> read;
    return read;
}
void setFileReader(std::function<std::vector<uint8_t>(const std::string& path)> read) { fileReader() = std::move(read); }

// ---- Thumbnails ----

namespace {
std::mutex& grabberMutex() {
    static std::mutex m;
    return m;
}
VideoFrameGrabber& grabber() {
    static VideoFrameGrabber g;
    return g;
}

// co_await: the platform's grabber asked, the coroutine resumed on the UI thread with its frame.
struct FrameAwaiter {
    VideoFrameGrabber grab;
    std::string uri;
    int64_t positionMs;
    int maxSize;
    std::map<std::string, std::string> headers;
    std::shared_ptr<std::optional<VideoFrame>> result = std::make_shared<std::optional<VideoFrame>>();
    bool await_ready() const noexcept { return false; }
    template <class P>
    void await_suspend(std::coroutine_handle<P> h) {
        std::weak_ptr<JobState> job = h.promise().job->weak_from_this();
        grab(uri, positionMs, maxSize, headers, [result = result, job, h](std::optional<VideoFrame> frame) {
            *result = std::move(frame);
            runOnUiThread([job, h] {
                if (auto j = job.lock()) j->dispatcher->resumeNow(j, h);  // (not if cancelled meanwhile)
            });
        });
    }
    std::optional<VideoFrame> await_resume() { return std::move(*result); }
};

// `frame` scaled down to width × height, each pixel the mean of the source's it covers.
std::vector<uint8_t> scaledDown(const VideoFrame& frame, int width, int height) {
    std::vector<uint8_t> out(size_t(width) * size_t(height) * 4);
    for (int y = 0; y < height; ++y) {
        int y0 = y * frame.height / height, y1 = std::max(y0 + 1, (y + 1) * frame.height / height);
        for (int x = 0; x < width; ++x) {
            int x0 = x * frame.width / width, x1 = std::max(x0 + 1, (x + 1) * frame.width / width);
            uint32_t sum[4] = {0, 0, 0, 0};
            for (int sy = y0; sy < y1; ++sy)
                for (int sx = x0; sx < x1; ++sx)
                    for (int c = 0; c < 4; ++c) sum[c] += frame.rgba[(size_t(sy) * size_t(frame.width) + size_t(sx)) * 4 + size_t(c)];
            uint32_t n = uint32_t((y1 - y0) * (x1 - x0));
            for (int c = 0; c < 4; ++c) out[(size_t(y) * size_t(width) + size_t(x)) * 4 + size_t(c)] = uint8_t((sum[c] + n / 2) / n);
        }
    }
    return out;
}
} // namespace

void setVideoFrameGrabber(VideoFrameGrabber g) {
    std::lock_guard lock(grabberMutex());
    grabber() = std::move(g);
}

VideoFrameGrabber videoFrameGrabber() {
    std::lock_guard lock(grabberMutex());
    return grabber();
}

std::pair<int, int> fitThumbnail(int width, int height, int maxSize) {
    double scale = std::min(1.0, double(maxSize) / double(std::max(width, height)));
    return {std::max(1, int(std::lround(width * scale))), std::max(1, int(std::lround(height * scale)))};
}

// ---- Time ----

std::string formatTime(double seconds) {
    long long total = seconds > 0 ? (long long)seconds : 0;
    long long hours = total / 3600, minutes = total % 3600 / 60, secs = total % 60;
    char text[32];
    if (hours > 0) std::snprintf(text, sizeof text, "%02lld:%02lld:%02lld", hours, minutes, secs);
    else std::snprintf(text, sizeof text, "%02lld:%02lld", minutes, secs);
    return text;
}

int64_t toTimeMs(const std::string& text) {
    std::vector<long long> parts;
    std::stringstream in(text);
    std::string part;
    while (std::getline(in, part, ':')) {
        try {
            size_t used = 0;
            parts.push_back(std::stoll(part, &used));
            if (used != part.size()) parts.back() = 0;
        } catch (const std::exception&) {
            parts.push_back(0);  // (as toLongOrNull() ?: 0)
        }
    }
    if (parts.size() == 2) return (parts[0] * 60 + parts[1]) * 1000;
    if (parts.size() == 3) return (parts[0] * 3600 + parts[1] * 60 + parts[2]) * 1000;
    return 0;
}

// ---- Metadata ----

struct VideoMetadataData {
    MutableState<std::optional<std::string>> title{std::nullopt};
    MutableState<std::optional<int64_t>> duration{std::nullopt};
    MutableState<std::optional<int>> width{std::nullopt}, height{std::nullopt};
    MutableState<std::optional<int64_t>> bitrate{std::nullopt};
    MutableState<std::optional<float>> frameRate{std::nullopt};
    MutableState<std::optional<std::string>> mimeType{std::nullopt};
    MutableState<std::optional<int>> audioChannels{std::nullopt}, audioSampleRate{std::nullopt};
};

// ---- The player's state ----

// A video player (Nucleus's DefaultVideoPlayerState): its playback (every behaviour) plus what only a
// video has: its picture, its shape, fullscreen, subtitles, picture-in-picture.
struct VideoPlayerData : std::enable_shared_from_this<VideoPlayerData> {
    MediaPlaybackState playback;
    bool preview = false;
    // (a preview's texts and shape, as it was given them)
    std::optional<std::string> previewPosition, previewDuration;
    std::optional<float> previewAspect;
    MutableState<bool> isFullscreen{false};
    MutableState<bool> isPipActive{false}, isPipEnabled{false};
    bool pipSupported = false;
    MutableState<bool> pipFullscreen{false};  // (shown filling the window as it goes into picture-in-picture)
    MutableState<bool> subtitlesEnabled{false};
    MutableState<std::optional<SubtitleTrack>> currentSubtitleTrack{std::nullopt};
    std::vector<SubtitleTrack> availableSubtitleTracks;
    MutableState<TextStyle> subtitleTextStyle{defaultSubtitleTextStyle()};
    MutableState<Color> subtitleBackgroundColor{defaultSubtitleBackground};
    // The picture.
    ImageBitmap frame;
    MutableState<uint64_t> frameTick{0};
    std::vector<uint8_t> scratch;

    explicit VideoPlayerData(MediaPlaybackState p) : playback(std::move(p)) {}
    MediaPlaybackData& pd() const { return *playback.data_; }
    float aspectRatio() const {
        if (previewAspect) return *previewAspect;
        int w = playback.videoWidth(), h = playback.videoHeight();
        return w > 0 && h > 0 ? float(w) / float(h) : 16.f / 9.f;
    }
    // The playback's new picture into the image the surface draws.
    void takeFrame() {
        auto& p = pd();
        int w = 0, h = 0;
        if (!p.session || !p.session->lastFrame(scratch, w, h) || w <= 0 || h <= 0) return;
        if (frame.empty() || frame.width() != w || frame.height() != h) frame = ImageBitmap(w, h);
        bitmaps::store(frame, scratch, true);
        frameTick.set(frameTick.peek() + 1);
    }
    // The frames scaled down to the surface's size (px), the picture's shape kept.
    void setOutputSize(int width, int height) {
        auto& p = pd();
        if (width <= 0 || height <= 0) return;
        float ratio = aspectRatio(), surface = float(width) / float(height);
        int w = width, h = height;
        if (ratio > surface) h = std::max(1, int(width / ratio));
        else w = std::max(1, int(height * ratio));
        p.outputWidth = w, p.outputHeight = h;
        p.applyOutputSize();
    }
};

TextStyle defaultSubtitleTextStyle() {
    TextStyle s;
    s.color = Color::White;
    s.fontSize = TextUnit::sp(18);
    s.fontWeight = FontWeight::Normal;
    s.textAlign = TextAlign::Center;
    return s;
}

namespace {
PictureInPicture& pictureInPicture() {
    static PictureInPicture pip;
    return pip;
}
std::weak_ptr<VideoPlayerData>& playerInPip() {  // (the one that went in: its state follows the window's)
    static std::weak_ptr<VideoPlayerData> player;
    return player;
}
std::weak_ptr<VideoPlayerData>& pipCandidate() {  // (the last one enabled: the one the system's own entering shows)
    static std::weak_ptr<VideoPlayerData> player;
    return player;
}
bool pipWindow = false;  // (the app's window in picture-in-picture)

// In it: the picture filling the window, its state saying so.
void showInPip(const std::shared_ptr<VideoPlayerData>& d) {
    playerInPip() = d;
    d->pipFullscreen.set(true);
    d->isPipActive.set(true);
}

// As the app leaves (its lifecycle pausing): into it at once, as Android asks (before 12 the
// activity can go in only while it pauses); the picture filling the window as it does.
void enterPipNow(const std::shared_ptr<VideoPlayerData>& d) {
    if (!d->pipSupported || d->preview || !d->isPipEnabled.peek() || !pictureInPicture().enter) return;
    if (pipWindow || d->isPipActive.peek()) return;  // (there already: the system took it in itself)
    if (pictureInPicture().enter(d->aspectRatio())) showInPip(d);
}

// As the library's: shown filling the window first (two frames for it to be drawn so), then the
// window into picture-in-picture, shaped as the picture.
TaskOf<PipResult> enterPip(std::shared_ptr<VideoPlayerData> d) {
    if (!d->pipSupported || d->preview) co_return PipResult::NotSupported;  // (a preview's: the interface's default)
    if (!d->isPipEnabled.peek()) co_return PipResult::NotEnabled;
    if (!pictureInPicture().enter) co_return PipResult::NotPossible;
    if (d->isPipActive.peek()) co_return PipResult::Success;  // (there already)
    if (pipWindow) {  // (the window there already: this one shown in it)
        showInPip(d);
        co_return PipResult::Success;
    }
    if (!d->pipFullscreen.peek()) {
        d->pipFullscreen.set(true);
        co_await awaitFrame();
        co_await awaitFrame();
    }
    if (!pictureInPicture().enter(d->aspectRatio())) {
        d->pipFullscreen.set(false);  // (not left filling the screen for nothing)
        co_return PipResult::NotPossible;
    }
    showInPip(d);
    co_return PipResult::Success;
}
} // namespace
void setPictureInPicture(PictureInPicture pip) {
    pictureInPicture() = std::move(pip);
    pipWindow = false;
}
void pictureInPictureChanged(bool active) {
    pipWindow = active;
    auto d = playerInPip().lock();
    if (!d) d = pipCandidate().lock();
    if (!d) return;
    if (active) {
        showInPip(d);  // (whoever put the window there: the system as the user left, or enterPip)
    } else {
        d->isPipActive.set(false);  // (the surface stops filling the window)
        playerInPip().reset();
    }
}

} // namespace detail

// ---- VideoMetadata ----

VideoMetadata::VideoMetadata(std::optional<std::string> title, std::optional<int64_t> duration, std::optional<int> width, std::optional<int> height,
                             std::optional<int64_t> bitrate, std::optional<float> frameRate, std::optional<std::string> mimeType,
                             std::optional<int> audioChannels, std::optional<int> audioSampleRate)
    : data_(std::make_shared<detail::VideoMetadataData>()) {
    data_->title.set(std::move(title));
    data_->duration.set(duration);
    data_->width.set(width);
    data_->height.set(height);
    data_->bitrate.set(bitrate);
    data_->frameRate.set(frameRate);
    data_->mimeType.set(std::move(mimeType));
    data_->audioChannels.set(audioChannels);
    data_->audioSampleRate.set(audioSampleRate);
}
std::optional<std::string> VideoMetadata::title() const { return data_->title.get(); }
void VideoMetadata::setTitle(std::optional<std::string> value) const { data_->title.set(std::move(value)); }
std::optional<int64_t> VideoMetadata::duration() const { return data_->duration.get(); }
void VideoMetadata::setDuration(std::optional<int64_t> value) const { data_->duration.set(value); }
std::optional<int> VideoMetadata::width() const { return data_->width.get(); }
void VideoMetadata::setWidth(std::optional<int> value) const { data_->width.set(value); }
std::optional<int> VideoMetadata::height() const { return data_->height.get(); }
void VideoMetadata::setHeight(std::optional<int> value) const { data_->height.set(value); }
std::optional<int64_t> VideoMetadata::bitrate() const { return data_->bitrate.get(); }
void VideoMetadata::setBitrate(std::optional<int64_t> value) const { data_->bitrate.set(value); }
std::optional<float> VideoMetadata::frameRate() const { return data_->frameRate.get(); }
void VideoMetadata::setFrameRate(std::optional<float> value) const { data_->frameRate.set(value); }
std::optional<std::string> VideoMetadata::mimeType() const { return data_->mimeType.get(); }
void VideoMetadata::setMimeType(std::optional<std::string> value) const { data_->mimeType.set(std::move(value)); }
std::optional<int> VideoMetadata::audioChannels() const { return data_->audioChannels.get(); }
void VideoMetadata::setAudioChannels(std::optional<int> value) const { data_->audioChannels.set(value); }
std::optional<int> VideoMetadata::audioSampleRate() const { return data_->audioSampleRate.get(); }
void VideoMetadata::setAudioSampleRate(std::optional<int> value) const { data_->audioSampleRate.set(value); }
bool VideoMetadata::isAllNull() const {
    return !title() && !duration() && !width() && !height() && !bitrate() && !frameRate() && !mimeType() && !audioChannels() &&
           !audioSampleRate();
}
VideoMetadata VideoMetadata::copy() const {
    return VideoMetadata(title(), duration(), width(), height(), bitrate(), frameRate(), mimeType(), audioChannels(), audioSampleRate());
}
std::string VideoMetadata::toString() const {
    auto text = [](const auto& v) -> std::string {
        if (!v) return "null";
        using T = std::decay_t<decltype(*v)>;
        if constexpr (std::is_same_v<T, std::string>) return *v;
        else if constexpr (std::is_same_v<T, float>) {
            std::ostringstream out;
            out << *v;
            std::string s = out.str();
            return s.find('.') == std::string::npos ? s + ".0" : s;  // (Kotlin's Float)
        } else return std::to_string(*v);
    };
    return "VideoMetadata(title=" + text(title()) + ", duration=" + text(duration()) + ", width=" + text(width()) + ", height=" +
           text(height()) + ", bitrate=" + text(bitrate()) + ", frameRate=" + text(frameRate()) + ", mimeType=" + text(mimeType()) +
           ", audioChannels=" + text(audioChannels()) + ", audioSampleRate=" + text(audioSampleRate()) + ")";
}
bool operator==(const VideoMetadata& a, const VideoMetadata& b) {
    return a.title() == b.title() && a.duration() == b.duration() && a.width() == b.width() && a.height() == b.height() &&
           a.bitrate() == b.bitrate() && a.frameRate() == b.frameRate() && a.mimeType() == b.mimeType() &&
           a.audioChannels() == b.audioChannels() && a.audioSampleRate() == b.audioSampleRate();
}

// ---- VideoPlayerState ----

VideoPlayerState::VideoPlayerState(AudioMode audioMode, CacheConfig cacheConfig)
    : data_(std::make_shared<detail::VideoPlayerData>(MediaPlaybackState(audioMode, cacheConfig))) {
    auto& pip = detail::pictureInPicture();
    data_->pipSupported = pip.supported && pip.supported();
    std::weak_ptr<detail::VideoPlayerData> weak = data_;
    data_->pd().frameListener = [weak] {
        if (auto d = weak.lock()) d->takeFrame();
    };
    data_->pd().sizeListener = [weak] {
        auto d = weak.lock();
        // (the window going in by itself shaped as this picture)
        if (d && detail::pipCandidate().lock() == d && detail::pictureInPicture().autoEnter) detail::pictureInPicture().autoEnter(true, d->aspectRatio());
    };
}

MediaPlaybackState VideoPlayerState::playback() const { return data_->playback; }
bool VideoPlayerState::hasMedia() const { return data_->playback.hasMedia(); }
bool VideoPlayerState::isPlaying() const { return data_->playback.isPlaying(); }
bool VideoPlayerState::isLoading() const { return data_->playback.isLoading(); }
float VideoPlayerState::volume() const { return data_->playback.volume(); }
void VideoPlayerState::setVolume(float value) const { data_->playback.setVolume(value); }
float VideoPlayerState::sliderPos() const { return data_->playback.sliderPos(); }
void VideoPlayerState::setSliderPos(float value) const { data_->playback.setSliderPos(value); }
bool VideoPlayerState::userDragging() const { return data_->playback.userDragging(); }
void VideoPlayerState::setUserDragging(bool value) const { data_->playback.setUserDragging(value); }
bool VideoPlayerState::loop() const { return data_->playback.loop(); }
void VideoPlayerState::setLoop(bool value) const { data_->playback.setLoop(value); }
float VideoPlayerState::playbackSpeed() const { return data_->playback.playbackSpeed(); }
void VideoPlayerState::setPlaybackSpeed(float value) const { data_->playback.setPlaybackSpeed(value); }
PlaybackStats VideoPlayerState::stats() const { return data_->playback.stats(); }
SeekMode VideoPlayerState::seekMode() const { return data_->playback.seekMode(); }
void VideoPlayerState::setSeekMode(SeekMode mode) const { data_->playback.setSeekMode(mode); }
std::function<void()> VideoPlayerState::onPlaybackEnded() const { return data_->playback.onPlaybackEnded(); }
void VideoPlayerState::setOnPlaybackEnded(std::function<void()> callback) const { data_->playback.setOnPlaybackEnded(std::move(callback)); }
std::function<void()> VideoPlayerState::onRestart() const { return data_->playback.onRestart(); }
void VideoPlayerState::setOnRestart(std::function<void()> callback) const { data_->playback.setOnRestart(std::move(callback)); }
std::string VideoPlayerState::positionText() const { return data_->previewPosition ? *data_->previewPosition : data_->playback.positionText(); }
std::string VideoPlayerState::durationText() const { return data_->previewDuration ? *data_->previewDuration : data_->playback.durationText(); }
double VideoPlayerState::currentTime() const { return data_->playback.currentTime(); }
double VideoPlayerState::duration() const { return data_->playback.duration(); }
bool VideoPlayerState::isFullscreen() const { return data_->isFullscreen.get(); }
void VideoPlayerState::setIsFullscreen(bool value) const { data_->isFullscreen.set(value); }
float VideoPlayerState::aspectRatio() const {
    data_->playback.videoWidth(), data_->playback.videoHeight();  // (observed with them)
    return data_->aspectRatio();
}
bool VideoPlayerState::isPipSupported() const { return data_->pipSupported; }
bool VideoPlayerState::isPipActive() const { return data_->isPipActive.get(); }
void VideoPlayerState::setIsPipActive(bool value) const {
    if (data_->pipSupported || data_->preview) data_->isPipActive.set(value);
}
bool VideoPlayerState::isPipEnabled() const { return data_->isPipEnabled.get(); }
void VideoPlayerState::setIsPipEnabled(bool value) const {
    if (!data_->pipSupported && !data_->preview) return;
    data_->isPipEnabled.set(value);
    if (data_->preview) return;
    // (the window going in by itself as the user leaves: this player's from now on, or no one's)
    auto& candidate = detail::pipCandidate();
    if (value) candidate = data_;
    else if (candidate.lock() == data_) candidate.reset();
    else return;
    if (auto& autoEnter = detail::pictureInPicture().autoEnter) autoEnter(value, data_->aspectRatio());
}
TaskOf<PipResult> VideoPlayerState::enterPip() const { return detail::enterPip(data_); }

void VideoPlayerState::play() const { data_->playback.play(); }
void VideoPlayerState::pause() const { data_->playback.pause(); }
void VideoPlayerState::stop() const { data_->playback.stop(); }
void VideoPlayerState::seekTo(float value) const { data_->playback.seekTo(value); }
void VideoPlayerState::seekStart(float value) const { data_->playback.seekStart(value); }
void VideoPlayerState::seekFinished() const { data_->playback.seekFinished(); }
void VideoPlayerState::restart() const { data_->playback.restart(); }
void VideoPlayerState::toggleFullscreen() const { data_->isFullscreen.set(!data_->isFullscreen.peek()); }

std::vector<MediaItem> VideoPlayerState::playlist() const { return data_->playback.playlist(); }
int VideoPlayerState::currentIndex() const { return data_->playback.currentIndex(); }
RepeatMode VideoPlayerState::repeatMode() const { return data_->playback.repeatMode(); }
void VideoPlayerState::setRepeatMode(RepeatMode mode) const { data_->playback.setRepeatMode(mode); }
bool VideoPlayerState::shuffle() const { return data_->playback.shuffle(); }
void VideoPlayerState::setShuffle(bool value) const { data_->playback.setShuffle(value); }
std::function<void(int)> VideoPlayerState::onItemChanged() const { return data_->playback.onItemChanged(); }
void VideoPlayerState::setOnItemChanged(std::function<void(int)> callback) const { data_->playback.setOnItemChanged(std::move(callback)); }
void VideoPlayerState::setPlaylist(std::vector<MediaItem> items, int startIndex, InitialPlayerState initializeplayerState) const {
    data_->playback.setPlaylist(std::move(items), startIndex, initializeplayerState);
}
void VideoPlayerState::next() const { data_->playback.next(); }
void VideoPlayerState::previous() const { data_->playback.previous(); }
void VideoPlayerState::skipTo(int index) const { data_->playback.skipTo(index); }
bool VideoPlayerState::isLive() const { return data_->playback.isLive(); }
int64_t VideoPlayerState::seekableStartMs() const { return data_->playback.seekableStartMs(); }
int64_t VideoPlayerState::seekableEndMs() const { return data_->playback.seekableEndMs(); }
std::vector<MediaTrack> VideoPlayerState::tracks() const { return data_->playback.tracks(); }
std::vector<std::string> VideoPlayerState::cues() const { return data_->playback.cues(); }
void VideoPlayerState::selectTrack(const MediaTrack& track) const { data_->playback.selectTrack(track); }
void VideoPlayerState::clearTrackSelection(TrackType type) const { data_->playback.clearTrackSelection(type); }

void VideoPlayerState::openUri(std::string uri, InitialPlayerState initializeplayerState) const {
    data_->playback.openUri(std::move(uri), initializeplayerState);
}
void VideoPlayerState::openUri(std::string uri, std::map<std::string, std::string> headers, InitialPlayerState initializeplayerState) const {
    data_->playback.openUri(std::move(uri), std::move(headers), initializeplayerState);
}
void VideoPlayerState::openFile(const PlatformFile& file, InitialPlayerState initializeplayerState) const {
    data_->playback.openFile(file, initializeplayerState);
}
void VideoPlayerState::openAsset(std::string fileName, InitialPlayerState initializeplayerState) const {
    data_->playback.openAsset(std::move(fileName), initializeplayerState);
}
std::optional<VideoPlayerError> VideoPlayerState::error() const { return data_->playback.error(); }
void VideoPlayerState::clearError() const { data_->playback.clearError(); }
VideoMetadata VideoPlayerState::metadata() const { return data_->playback.metadata(); }

bool VideoPlayerState::subtitlesEnabled() const { return data_->subtitlesEnabled.get(); }
void VideoPlayerState::setSubtitlesEnabled(bool value) const { data_->subtitlesEnabled.set(value); }
std::optional<SubtitleTrack> VideoPlayerState::currentSubtitleTrack() const { return data_->currentSubtitleTrack.get(); }
void VideoPlayerState::setCurrentSubtitleTrack(std::optional<SubtitleTrack> track) const { data_->currentSubtitleTrack.set(std::move(track)); }
std::vector<SubtitleTrack>& VideoPlayerState::availableSubtitleTracks() const { return data_->availableSubtitleTracks; }
TextStyle VideoPlayerState::subtitleTextStyle() const { return data_->subtitleTextStyle.get(); }
void VideoPlayerState::setSubtitleTextStyle(TextStyle style) const { data_->subtitleTextStyle.set(std::move(style)); }
Color VideoPlayerState::subtitleBackgroundColor() const { return data_->subtitleBackgroundColor.get(); }
void VideoPlayerState::setSubtitleBackgroundColor(Color color) const { data_->subtitleBackgroundColor.set(color); }
void VideoPlayerState::selectSubtitleTrack(std::optional<SubtitleTrack> track) const {
    data_->subtitlesEnabled.set(track.has_value());
    data_->currentSubtitleTrack.set(std::move(track));
}
void VideoPlayerState::disableSubtitles() const {
    data_->subtitlesEnabled.set(false);
    data_->currentSubtitleTrack.set(std::nullopt);
}
void VideoPlayerState::clearCache() const { data_->playback.clearCache(); }
void VideoPlayerState::dispose() const { data_->playback.dispose(); }
ImageBitmap VideoPlayerState::currentFrame() const {
    data_->frameTick.get();
    return data_->frame;
}

VideoPlayerState createVideoPlayerState(AudioMode audioMode, CacheConfig cacheConfig) { return VideoPlayerState(audioMode, cacheConfig); }

VideoPlayerState rememberVideoPlayerState(AudioMode audioMode, CacheConfig cacheConfig, CallSite site) {
    KompozableScope scope(site);
    struct Key {
        AudioMode audioMode;
        CacheConfig cacheConfig;
        bool operator==(const Key&) const = default;
    };
    VideoPlayerState state = remember(Key{audioMode, cacheConfig}, [&] { return createVideoPlayerState(audioMode, cacheConfig); });
    DisposableEffect(state, [state]() -> std::function<void()> { return [state] { state.dispose(); }; });
    return state;
}

PreviewableVideoPlayerState::operator VideoPlayerState() const {
    VideoPlayerState state;
    auto& d = *state.data_;
    auto& p = d.pd();
    p.engine.reset();
    p.preview = d.preview = true;
    p.hasMedia.set(hasMedia);
    p.isPlaying.set(isPlaying);
    p.isLoading.set(isLoading);
    p.volume.set(volume);
    p.sliderPos.set(sliderPos);
    p.userDragging.set(userDragging);
    p.repeat.set(loop ? RepeatMode::ONE : RepeatMode::OFF);
    p.speed.set(playbackSpeed);
    p.currentTime.set(currentTime);
    p.duration.set(duration);
    p.error.set(error);
    p.metadata = metadata;
    p.onPlaybackEnded = onPlaybackEnded;
    p.onRestart = onRestart;
    d.previewPosition = positionText;
    d.previewDuration = durationText;
    d.previewAspect = aspectRatio;
    d.isFullscreen.set(isFullscreen);
    d.subtitlesEnabled.set(subtitlesEnabled);
    d.currentSubtitleTrack.set(currentSubtitleTrack);
    d.availableSubtitleTracks = availableSubtitleTracks;
    d.subtitleTextStyle.set(subtitleTextStyle);
    d.subtitleBackgroundColor.set(subtitleBackgroundColor);
    d.pipSupported = isPipSupported;
    d.isPipActive.set(isPipActive);
    d.isPipEnabled.set(isPipEnabled);
    return state;
}

// ---- Subtitles ----

namespace {
std::vector<std::string> linesOf(const std::string& content) {
    std::vector<std::string> lines;
    size_t start = 0;
    while (true) {  // (as Kotlin's lines(): \r\n, \n and \r end a line)
        size_t end = content.find_first_of("\r\n", start);
        if (end == std::string::npos) {
            lines.push_back(content.substr(start));
            break;
        }
        lines.push_back(content.substr(start, end - start));
        start = end + (content[end] == '\r' && end + 1 < content.size() && content[end + 1] == '\n' ? 2 : 1);
    }
    return lines;
}
std::string trimmed(const std::string& s) {
    size_t a = s.find_first_not_of(" \t\r\n\f\v"), b = s.find_last_not_of(" \t\r\n\f\v");
    return a == std::string::npos ? std::string() : s.substr(a, b - a + 1);
}
bool blank(const std::string& s) { return trimmed(s).empty(); }
long long number(const std::string& digits) { return std::stoll(digits); }
} // namespace

std::vector<SubtitleCue> SubtitleCueList::getActiveCues(int64_t currentTimeMs) const {
    std::vector<SubtitleCue> active;
    for (const auto& cue : cues)
        if (cue.isActive(currentTimeMs)) active.push_back(cue);
    return active;
}

SubtitleCueList SrtParser::parse(const std::string& content) {
    static const std::regex time(R"((\d{2}):(\d{2}):(\d{2}),(\d{3}))");
    static const std::regex timing(R"((\d{2}:\d{2}:\d{2},\d{3}) --> (\d{2}:\d{2}:\d{2},\d{3}))");
    auto millis = [](const std::string& text) -> int64_t {
        std::smatch m;
        if (!std::regex_search(text, m, time)) return 0;
        return (number(m[1]) * 3600 + number(m[2]) * 60 + number(m[3])) * 1000 + number(m[4]);
    };
    std::vector<std::string> lines = linesOf(content);
    SubtitleCueList list;
    size_t i = 0;
    while (i < lines.size()) {
        if (blank(lines[i])) {
            ++i;
            continue;
        }
        std::string head = trimmed(lines[i]);
        bool sequence = !head.empty() && head.find_first_not_of("0123456789") == std::string::npos && head.size() < 10;
        if (!sequence && head.size() > 1 && (head[0] == '-' || head[0] == '+'))
            sequence = head.find_first_not_of("0123456789", 1) == std::string::npos && head.size() < 11;  // (toIntOrNull's)
        if (!sequence) {
            ++i;
            continue;
        }
        if (++i >= lines.size()) break;
        std::smatch m;
        if (!std::regex_search(lines[i], m, timing)) {
            ++i;
            continue;
        }
        int64_t start = millis(m[1]), end = millis(m[2]);
        ++i;
        std::string text;
        while (i < lines.size() && !blank(lines[i])) {
            if (!text.empty()) text += "\n";
            text += lines[i++];
        }
        text = trimmed(text);
        if (!text.empty()) list.cues.push_back({start, end, text});
    }
    return list;
}

SubtitleCueList WebVttParser::parse(const std::string& content) {
    static const std::regex withHours(R"((\d{2}):(\d{2}):(\d{2})\.(\d{3}))");
    static const std::regex withoutHours(R"((\d{2}):(\d{2})\.(\d{3}))");
    static const std::regex timing(R"((\d{2}:\d{2}:\d{2}\.\d{3}|\d{2}:\d{2}\.\d{3}) --> (\d{2}:\d{2}:\d{2}\.\d{3}|\d{2}:\d{2}\.\d{3}))");
    auto millis = [](const std::string& text) -> int64_t {
        std::smatch m;
        if (std::regex_search(text, m, withHours)) return (number(m[1]) * 3600 + number(m[2]) * 60 + number(m[3])) * 1000 + number(m[4]);
        if (std::regex_search(text, m, withoutHours)) return (number(m[1]) * 60 + number(m[2])) * 1000 + number(m[3]);
        return 0;
    };
    if (trimmed(content).rfind("WEBVTT", 0) != 0) return {};  // (not WebVTT)
    std::vector<std::string> lines = linesOf(content);
    SubtitleCueList list;
    size_t i = 0;
    while (i < lines.size() && !std::regex_search(lines[i], timing)) ++i;
    while (i < lines.size()) {
        std::smatch m;
        if (!std::regex_search(lines[i], m, timing)) {
            ++i;
            continue;
        }
        int64_t start = millis(m[1]), end = millis(m[2]);
        ++i;
        std::string text;
        while (i < lines.size() && !lines[i].empty()) {
            if (!text.empty()) text += "\n";
            text += lines[i++];
        }
        text = trimmed(text);
        if (!text.empty()) list.cues.push_back({start, end, text});
    }
    return list;
}

namespace {
std::string readSubtitles(const std::string& src) {
    if (src.rfind("http://", 0) == 0 || src.rfind("https://", 0) == 0) {
        std::vector<uint8_t> body = detail::httpGetter() ? detail::httpGetter()(src) : std::vector<uint8_t>{};
        if (body.empty()) throw std::runtime_error("subtitles not downloaded: " + src);
        return std::string(body.begin(), body.end());
    }
    std::string path = src.rfind("file://", 0) == 0 ? src.substr(7) : src;
    if (detail::fileReader()) {  // (the platform's: an asset too)
        std::vector<uint8_t> bytes = detail::fileReader()(path);
        if (!bytes.empty()) return std::string(bytes.begin(), bytes.end());
    }
    std::ifstream in(path, std::ios::binary);
    if (!in) throw std::runtime_error("subtitles not read: " + src);
    std::ostringstream out;
    out << in.rdbuf();
    return out.str();
}
} // namespace

BackgroundAwaiter<std::string> loadSubtitleContent(std::string src) {
    return {[src] { return readSubtitles(src); }};
}
BackgroundAwaiter<SubtitleCueList> SrtParser::loadFromUrl(std::string url) {
    return {[url] {
        try {
            return parse(readSubtitles(url));
        } catch (const std::exception&) {
            return SubtitleCueList{};
        }
    }};
}
BackgroundAwaiter<SubtitleCueList> WebVttParser::loadFromUrl(std::string url) {
    return {[url] {
        try {
            return parse(readSubtitles(url));
        } catch (const std::exception&) {
            return SubtitleCueList{};
        }
    }};
}

namespace detail {

void SubtitleDisplay(const SubtitleCueList& subtitles, int64_t currentTimeMs, const Modifier& modifier, const TextStyle& textStyle,
                     Color backgroundColor, CallSite site) {
    KompozableScope scope(site);
    std::vector<SubtitleCue> active = subtitles.getActiveCues(currentTimeMs);
    if (active.empty()) return;
    std::string text;
    for (const auto& cue : active) text += (text.empty() ? "" : "\n") + cue.text;
    Box(modifier.fillMaxWidth().padding(16, 8), Alignment::BottomCenter, [text, textStyle, backgroundColor] {
        BasicText(text, Modifier().background(backgroundColor, RoundedCornerShape(4)).padding(8, 4), textStyle);
    });
}

void AutoUpdatingSubtitleDisplay(const SubtitleCueList& subtitles, int64_t currentTimeMs, bool isPlaying, const Modifier& modifier,
                                 const TextStyle& textStyle, Color backgroundColor, CallSite site) {
    KompozableScope scope(site);
    MutableState<int64_t> displayTimeMs = remember([currentTimeMs] { return mutableStateOf(currentTimeMs); });
    LaunchedEffect(currentTimeMs, [displayTimeMs, currentTimeMs]() -> Task {
        displayTimeMs.set(currentTimeMs);
        co_return;
    });
    // (while playing, the time goes on between the player's)
    LaunchedEffect(isPlaying, currentTimeMs, [displayTimeMs, isPlaying]() -> Task {
        if (!isPlaying) co_return;
        auto mark = std::chrono::steady_clock::now();
        while (true) {
            co_await delay(std::chrono::milliseconds(16));
            auto now = std::chrono::steady_clock::now();
            displayTimeMs.set(displayTimeMs.peek() + std::chrono::duration_cast<std::chrono::milliseconds>(now - mark).count());
            mark = now;
        }
    });
    SubtitleDisplay(subtitles, displayTimeMs.get(), modifier, textStyle, backgroundColor);
}

void ComposeSubtitleLayer(int64_t currentTimeMs, int64_t durationMs, bool isPlaying, const std::optional<SubtitleTrack>& subtitleTrack,
                          bool subtitlesEnabled, const Modifier& modifier, const TextStyle& textStyle, Color backgroundColor, CallSite site) {
    KompozableScope scope(site);
    (void)durationMs;
    MutableState<std::optional<SubtitleCueList>> subtitles = remember([] { return mutableStateOf(std::optional<SubtitleCueList>()); });
    // The track's file read and parsed as the track changes (SRT by its name or its text, else WebVTT).
    LaunchedEffect(subtitleTrack, [subtitles, subtitleTrack, subtitlesEnabled]() -> Task {
        if (!subtitleTrack || !subtitlesEnabled) {
            subtitles.set(std::nullopt);
            co_return;
        }
        std::string src = subtitleTrack->src;
        SubtitleCueList cues = co_await withBackground([src] {
            try {
                std::string content = readSubtitles(src);
                std::string lower = src;
                std::transform(lower.begin(), lower.end(), lower.begin(), [](unsigned char c) { return char(std::tolower(c)); });
                bool srtByName = lower.size() >= 4 && lower.compare(lower.size() - 4, 4, ".srt") == 0;
                std::vector<std::string> lines = linesOf(trimmed(content));
                bool srtByContent = false;
                if (lines.size() >= 2) {
                    std::string first = trimmed(lines[0]);
                    srtByContent = !first.empty() && first.find_first_not_of("0123456789") == std::string::npos &&
                                   lines[1].find("-->") != std::string::npos && lines[1].find(',') != std::string::npos;
                }
                bool vttByContent = trimmed(content).rfind("WEBVTT", 0) == 0;
                return srtByName || (srtByContent && !vttByContent) ? SrtParser::parse(content) : WebVttParser::parse(content);
            } catch (const std::exception&) {
                return SubtitleCueList{};
            }
        });
        subtitles.set(std::move(cues));
    });
    std::optional<SubtitleCueList> shown = subtitles.get();
    Box(modifier.fillMaxSize(), Alignment::BottomCenter, [shown, subtitlesEnabled, currentTimeMs, isPlaying, textStyle, backgroundColor] {
        if (shown && subtitlesEnabled) AutoUpdatingSubtitleDisplay(*shown, currentTimeMs, isPlaying, Modifier(), textStyle, backgroundColor);
    });
}

// ---- The surface ----

namespace {

// The picture's own box in the surface: for Fit the largest of the picture's shape the surface
// holds (fillMaxHeight first, as the library's toCanvasModifier has it, stretched the picture where
// the surface is narrower than that: a phone's screen upright); for the fills and Crop all of it,
// the frame drawn into it at its scale.
Modifier canvasModifier(ContentScale scale, float aspectRatio, std::optional<int> width, std::optional<int> height) {
    switch (scale) {
    case ContentScale::Fit:
    case ContentScale::Inside: return Modifier().aspectRatio(aspectRatio);
    case ContentScale::FillWidth:
    case ContentScale::FillHeight:
    case ContentScale::Crop:
    case ContentScale::FillBounds: return Modifier().fillMaxSize();
    case ContentScale::None: return Modifier().width(float(width.value_or(0))).height(float(height.value_or(0)));
    }
    return Modifier();
}

// The frame into the picture's box: all of it (Fit's box has its shape; FillBounds stretches it
// as asked), or at its scale, Crop's covering the box, FillWidth's its width, FillHeight's its
// height: the middle of it where it is bigger than the box, centered where it is smaller.
void drawScaledFrame(DrawScope& d, const ImageBitmap& image, ContentScale scale) {
    Size box = d.size();
    if (image.empty() || box.width <= 0 || box.height <= 0) return;
    if (scale == ContentScale::Crop || scale == ContentScale::FillWidth || scale == ContentScale::FillHeight) {
        float kw = box.width / image.width(), kh = box.height / image.height();
        float k = scale == ContentScale::Crop ? std::max(kw, kh) : scale == ContentScale::FillWidth ? kw : kh;
        int srcW = std::min(image.width(), int(std::lround(box.width / k))), srcH = std::min(image.height(), int(std::lround(box.height / k)));
        int srcX = std::max(0, (image.width() - srcW) / 2), srcY = std::max(0, (image.height() - srcH) / 2);
        Size shown{srcW * k, srcH * k};
        Offset at{(box.width - shown.width) / 2, (box.height - shown.height) / 2};
        d.drawImage(image, IntOffset{srcX, srcY}, IntSize{srcW, srcH}, at, shown, 1, Fill, std::nullopt, BlendMode::Src);
    } else {
        d.drawImage(image, IntOffset{0, 0}, IntSize{image.width(), image.height()}, Offset{}, box, 1, Fill, std::nullopt, BlendMode::Src);
    }
}

void Surface(const VideoPlayerState& state, const Modifier& modifier, ContentScale contentScale, const Content& overlay, bool inFullscreen) {
    auto data = state.data_;
    float density = LocalDensity.current().density;
    // The surface's size, told to the player (a moment after it last changed: not each step of a
    // window's resizing), which hands over frames no bigger.
    MutableState<IntSize> sizePx = remember([] { return mutableStateOf(IntSize{0, 0}); });
    bool drawing = !(state.isFullscreen() || data->pipFullscreen.get()) || inFullscreen;
    IntSize asked = sizePx.get();
    LaunchedEffect(asked, drawing, [data, asked, drawing]() -> Task {
        if (!drawing || asked.width <= 0 || asked.height <= 0) co_return;
        co_await delay(std::chrono::milliseconds(120));
        data->setOutputSize(asked.width, asked.height);
    });
    Box(modifier.onSizeChanged([sizePx, density](Size size) {
        sizePx.set(IntSize{int(std::lround(size.width * density)), int(std::lround(size.height * density))});
    }),
        Alignment::Center, [state, data, contentScale, overlay, drawing] {
            if (!data->pd().engine && !data->preview) {
                Text(LocalStrings.current().videoPlayerUnavailable);
            } else if (state.hasMedia() && drawing) {
                ImageBitmap frame = state.currentFrame();
                if (!frame.empty()) {
                    VideoMetadata m = state.metadata();
                    Box(canvasModifier(contentScale, state.aspectRatio(), m.width(), m.height()).drawBehind([frame, contentScale](DrawScope& d) {
                        drawScaledFrame(d, frame, contentScale);
                    }));
                }
                // The app's subtitles at the playback's time (Nucleus's VideoSurfaceLayout).
                std::optional<SubtitleTrack> track = state.currentSubtitleTrack();
                if (state.subtitlesEnabled() && track) {
                    ComposeSubtitleLayer(int64_t(state.currentTime() * 1000), int64_t(state.duration() * 1000), state.isPlaying(), track,
                                         state.subtitlesEnabled(), Modifier(), state.subtitleTextStyle(), state.subtitleBackgroundColor());
                }
                // Subtitles carried by the media itself (a selected text track): the same style.
                std::vector<std::string> cues = state.cues();
                if (!cues.empty()) {
                    std::string text;
                    for (const std::string& c : cues) text += (text.empty() ? "" : "\n") + c;
                    TextStyle style = state.subtitleTextStyle();
                    style.textAlign = TextAlign::Center;
                    Color background = state.subtitleBackgroundColor();
                    Box(Modifier().fillMaxSize().padding(0, 0, 0, 24), Alignment::BottomCenter, [text, style, background] {
                        Text(text, Modifier().background(background).padding(6), style);
                    });
                }
            }
            // The app's controls over it.
            Box(Modifier().fillMaxSize(), Alignment::TopStart, [overlay] {
                if (overlay) overlay();
            });
        });
}

} // namespace

void VideoPlayerSurface(const VideoPlayerState& playerState, const Modifier& modifier, ContentScale contentScale, const Content& overlay,
                        CallSite site) {
    KompozableScope scope(site);
    auto data = playerState.data_;
    // Out of picture-in-picture: no longer filling the window for it (the library's).
    bool pipActive = playerState.isPipActive();
    LaunchedEffect(pipActive, [data, pipActive]() -> Task {
        if (!pipActive && data->pipFullscreen.peek()) data->pipFullscreen.set(false);
        co_return;
    });
    // Into it as the app goes to the background, when it is enabled (the library's AutoPipEffect).
    std::shared_ptr<LifecycleOwner> lifecycle = currentLifecycleOwner();  // (a navigation entry's, else the app's)
    DisposableEffect(lifecycle, [lifecycle, data]() -> std::function<void()> {
        std::shared_ptr<void> observer = lifecycle->lifecycle().addObserver([data](LifecycleEvent event) {
            if (event == LifecycleEvent::ON_PAUSE) enterPipNow(data);
        });
        return [observer] {};
    });
    Surface(playerState, modifier, contentScale, overlay, false);
    if (!playerState.isFullscreen() && !data->pipFullscreen.get()) return;
    // Fullscreen (asked for, or for picture-in-picture): the picture and the controls on black,
    // filling the screen; Escape (or the window's closing, the dialog's dismissal) leaves it.
    VideoPlayerState state = playerState;
    auto leave = [state, data] {
        state.setIsFullscreen(false);
        data->pipFullscreen.set(false);
    };
    auto content = [state, contentScale, overlay, leave] {
        auto& focus = remember([] { return FocusRequester(); });
        FocusRequester requester = focus;
        LaunchedEffect(0, [requester]() -> Task {
            requester.requestFocus();
            co_return;
        });
        Box(Modifier()
                .fillMaxSize()
                .background(Color::Black)
                .onKeyEvent([leave](const KeyEvent& e) {
                    if (e.key == Key::Escape && e.type == KeyEventType::KeyDown) {
                        leave();
                        return true;
                    }
                    return false;
                })
                .focusRequester(requester)
                .focusable(),
            Alignment::TopStart, [state, contentScale, overlay] { Surface(state, Modifier().fillMaxSize(), contentScale, overlay, true); });
    };
#if defined(__ANDROID__) || defined(__EMSCRIPTEN__) || (defined(__APPLE__) && TARGET_OS_IPHONE)
    // (the phones and the browser give an app one window: a dialog filling it, as the library's FullScreenLayout)
    Dialog(leave, content, DialogProperties{.dismissOnBackPress = false, .dismissOnClickOutside = false, .usePlatformDefaultWidth = false});
#else
    WindowState windowState = remember([] { return WindowState(Size{800, 600}, false, WindowPlacement::Fullscreen); });
    Window(leave, windowState, true, "Fullscreen Player", content, std::nullopt, true);
#endif
}

} // namespace detail

TaskOf<std::optional<ImageBitmap>> loadVideoThumbnail(std::string uri, int64_t positionMs, int maxSize, std::map<std::string, std::string> headers) {
    detail::VideoFrameGrabber grab;
    {
        std::lock_guard lock(detail::grabberMutex());
        grab = detail::grabber();
    }
    if (!grab || maxSize <= 0) co_return std::nullopt;
    // (a stored download: its copy, no headers, as a player opens it)
    if (std::optional<std::string> stored = detail::storedMediaUri(uri)) uri = *stored, headers.clear();
    std::optional<detail::VideoFrame> frame =
        co_await detail::FrameAwaiter{std::move(grab), std::move(uri), std::max<int64_t>(0, positionMs), maxSize, std::move(headers)};
    if (!frame || frame->width <= 0 || frame->height <= 0 || frame->rgba.size() < size_t(frame->width) * size_t(frame->height) * 4) co_return std::nullopt;
    auto [w, h] = detail::fitThumbnail(frame->width, frame->height, maxSize);
    if (w == frame->width && h == frame->height) co_return ImageBitmap::fromPixels(w, h, std::move(frame->rgba));
    co_return ImageBitmap::fromPixels(w, h, detail::scaledDown(*frame, w, h));
}

} // namespace kompoz
