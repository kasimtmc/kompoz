#include <kompoz/videoplayer.hpp>

#include <kompoz/display_list.hpp>
#include <kompoz/draw.hpp>
#include <kompoz/lifecycle.hpp>
#include <kompoz/material.hpp>
#include <kompoz/strings.hpp>
#include <kompoz/window.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <fstream>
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

struct VideoPlayerData {
    AudioMode audioMode;
    CacheConfig cacheConfig;
    std::unique_ptr<VideoEngine> engine;
    bool preview = false;   // (a PreviewableVideoPlayerState's: what it was given, its calls doing nothing)
    bool disposed = false;
    MutableState<bool> hasMedia{false}, isPlaying{false}, isLoading{false};
    MutableState<float> volume{1}, sliderPos{0};
    MutableState<bool> userDragging{false}, loop{false};
    MutableState<float> playbackSpeed{1};
    std::function<void()> onPlaybackEnded, onRestart;
    MutableState<std::string> positionText{"00:00"}, durationText{"00:00"};
    MutableState<double> duration{0};
    double previewCurrentTime = 0;
    MutableState<bool> isFullscreen{false};
    MutableState<float> aspectRatio{16.f / 9.f};
    MutableState<bool> isPipActive{false}, isPipEnabled{false};
    bool pipSupported = false;
    MutableState<bool> pipFullscreen{false};  // (shown filling the window as it goes into picture-in-picture)
    MutableState<std::optional<VideoPlayerError>> error{std::nullopt};
    VideoMetadata metadata;
    MutableState<bool> subtitlesEnabled{false};
    MutableState<std::optional<SubtitleTrack>> currentSubtitleTrack{std::nullopt};
    std::vector<SubtitleTrack> availableSubtitleTracks;
    MutableState<TextStyle> subtitleTextStyle{defaultSubtitleTextStyle()};
    MutableState<Color> subtitleBackgroundColor{defaultSubtitleBackground};
    // The picture.
    ImageBitmap frame;
    MutableState<uint64_t> frameTick{0};
    std::vector<uint8_t> scratch;
    // What it was asked to open, how, and a seek under way.
    std::optional<std::string> lastUri;
    bool lastIsAsset = false;
    bool opening = false;          // opened, its info not come yet
    bool playWhenOpen = false;
    std::optional<double> seekTarget;
    bool ended = false;  // played to its end (not looping): played again from the start
    int outputWidth = 0, outputHeight = 0;  // what the surface showing it asked for (px)

    void makeEngine(const std::shared_ptr<VideoPlayerData>& self);
    void open(const std::string& source, bool asset, InitialPlayerState initial);
    void resetState();
    void updatePosition();
    void applyOutputSize();
    void setError(VideoPlayerError e) {
        isLoading.set(false);
        error.set(std::move(e));
    }
};

namespace {
// A local file that isn't there (a path or a file:// URL; any other source the player reads).
bool missingLocalFile(const std::string& uri) {
    size_t scheme = uri.find("://");
    std::string kind = scheme == std::string::npos ? "" : uri.substr(0, scheme);
    if (!kind.empty() && kind != "file") return false;
    std::string path = kind == "file" ? uri.substr(7) : uri;
    std::ifstream in(path, std::ios::binary);
    return !in.good();
}
} // namespace

namespace {
PictureInPicture& pictureInPicture();
std::weak_ptr<VideoPlayerData>& pipCandidate();
} // namespace

void VideoPlayerData::makeEngine(const std::shared_ptr<VideoPlayerData>& self) {
    std::weak_ptr<VideoPlayerData> weak = self;
    VideoEngine::Events events{
        .frame =
            [weak] {
                auto d = weak.lock();
                if (!d || !d->engine) return;
                int w = 0, h = 0;
                if (!d->engine->lastFrame(d->scratch, w, h) || w <= 0 || h <= 0) return;
                if (d->frame.empty() || d->frame.width() != w || d->frame.height() != h) d->frame = ImageBitmap(w, h);
                bitmaps::store(d->frame, d->scratch, true);
                d->frameTick.set(d->frameTick.peek() + 1);
                if (d->isLoading.peek() && !d->seekTarget && !d->opening) d->isLoading.set(false);
                d->updatePosition();
            },
        .info =
            [weak](VideoEngine::Info info) {
                auto d = weak.lock();
                if (!d) return;
                const VideoMetadata& m = d->metadata;
                if (info.width > 0 && info.height > 0) {
                    m.setWidth(info.width);
                    m.setHeight(info.height);
                    d->aspectRatio.set(float(info.width) / float(info.height));
                    // (the window going in by itself shaped as this picture)
                    if (pipCandidate().lock() == d && pictureInPicture().autoEnter) pictureInPicture().autoEnter(true, d->aspectRatio.peek());
                }
                if (info.duration > 0) {
                    m.setDuration(int64_t(std::llround(info.duration * 1000)));
                    d->duration.set(info.duration);
                    d->durationText.set(formatTime(info.duration));
                }
                if (info.frameRate > 0) m.setFrameRate(info.frameRate);
                if (info.title) m.setTitle(info.title);
                if (info.mimeType) m.setMimeType(info.mimeType);
                if (info.bitrate > 0) m.setBitrate(info.bitrate);
                if (info.audioChannels > 0) m.setAudioChannels(info.audioChannels);
                if (info.audioSampleRate > 0) m.setAudioSampleRate(info.audioSampleRate);
                if (!d->opening) return;
                // Opened: playing if it was asked to, at the volume and speed set.
                d->opening = false;
                d->hasMedia.set(true);
                d->isLoading.set(false);
                d->engine->setVolume(d->volume.peek());
                d->engine->setRate(d->playbackSpeed.peek());
                d->applyOutputSize();
                d->isPlaying.set(d->playWhenOpen);
                if (d->playWhenOpen) d->engine->play();
                d->updatePosition();
            },
        .buffering =
            [weak](bool held) {
                if (auto d = weak.lock(); d && !d->opening) d->isLoading.set(held);
            },
        .seeked =
            [weak] {
                auto d = weak.lock();
                if (!d || !d->seekTarget) return;
                d->seekTarget.reset();
                d->isLoading.set(false);
                d->updatePosition();
            },
        .ended =
            [weak] {
                auto d = weak.lock();
                if (!d || !d->engine) return;
                if (d->loop.peek()) {
                    d->engine->seek(0);
                    d->engine->play();
                    d->isPlaying.set(true);
                    if (d->onRestart) d->onRestart();
                } else {
                    d->ended = true;
                    d->engine->pause();
                    d->isPlaying.set(false);
                    d->isLoading.set(false);
                    if (!d->userDragging.peek()) {
                        d->sliderPos.set(1000);
                        d->positionText.set(formatTime(d->duration.peek()));
                    }
                    if (d->onPlaybackEnded) d->onPlaybackEnded();
                }
            },
        .error =
            [weak](VideoPlayerError e) {
                auto d = weak.lock();
                if (!d) return;
                d->opening = false;
                d->isPlaying.set(false);
                d->setError(std::move(e));
            },
        .tick =
            [weak] {
                if (auto d = weak.lock()) d->updatePosition();
            },
        .playing =
            [weak](bool playing) {
                auto d = weak.lock();
                if (!d || !d->hasMedia.peek()) return;
                d->isPlaying.set(playing);
                d->updatePosition();
            },
    };
    engine = makeVideoEngine({audioMode, cacheConfig}, std::move(events), [](std::function<void()> f) { runOnUiThread(std::move(f)); });
}

void VideoPlayerData::open(const std::string& source, bool asset, InitialPlayerState initial) {
    if (preview || disposed) return;
    lastUri = source;
    lastIsAsset = asset;
    if (!asset && missingLocalFile(source)) return setError(VideoPlayerError::SourceError{"File not found: " + source});
    isLoading.set(true);
    error.set(std::nullopt);
    if (playbackSpeed.peek() != 1) {
        playbackSpeed.set(1);
        if (engine) engine->setRate(1);
    }
    if (!engine) return setError(VideoPlayerError::UnknownError{"No media player on this platform"});
    if (hasMedia.peek()) {
        engine->close();
        hasMedia.set(false);
        isPlaying.set(false);
    }
    seekTarget.reset();
    ended = false;
    opening = true;
    playWhenOpen = initial == InitialPlayerState::PLAY;
    if (asset) engine->openAsset(source);
    else engine->open(source);
}

void VideoPlayerData::resetState() {
    hasMedia.set(false);
    isPlaying.set(false);
    isLoading.set(false);
    positionText.set("00:00");
    durationText.set("00:00");
    aspectRatio.set(16.f / 9.f);
    error.set(std::nullopt);
    frame = ImageBitmap();
    frameTick.set(frameTick.peek() + 1);
}

// The position as the player has it, to the slider and the texts (not while a finger drags it; a
// seek's position once the player gets there).
void VideoPlayerData::updatePosition() {
    if (!engine || !hasMedia.peek() || userDragging.peek()) return;
    double total = duration.peek();
    if (total <= 0) return;
    double current = engine->position();
    positionText.set(formatTime(current));
    durationText.set(formatTime(total));
    if (seekTarget) {
        if (std::abs(current - *seekTarget) < 0.3) {
            seekTarget.reset();
            isLoading.set(false);
        } else {
            return;
        }
    }
    sliderPos.set(float(std::clamp(current / total * 1000, 0.0, 1000.0)));
}

// The frames scaled down to the surface's size, the picture's shape kept.
void VideoPlayerData::applyOutputSize() {
    if (!engine || outputWidth <= 0 || outputHeight <= 0) return;
    float ratio = aspectRatio.peek();
    float surface = float(outputWidth) / float(outputHeight);
    int w = outputWidth, h = outputHeight;
    if (ratio > surface) h = std::max(1, int(outputWidth / ratio));
    else w = std::max(1, int(outputHeight * ratio));
    engine->setOutputSize(w, h);
}

TextStyle defaultSubtitleTextStyle() {
    TextStyle s;
    s.color = Color::White;
    s.fontSize = TextUnit::sp(18);
    s.fontWeight = FontWeight::Normal;
    s.textAlign = TextAlign::Center;
    return s;
}

namespace {
VideoEngineFactory& engineFactory() {
    static VideoEngineFactory factory;
    return factory;
}
} // namespace
void setVideoEngineFactory(VideoEngineFactory factory) { engineFactory() = std::move(factory); }
std::unique_ptr<VideoEngine> makeVideoEngine(VideoEngine::Options options, VideoEngine::Events events,
                                             std::function<void(std::function<void()>)> post) {
    return engineFactory() ? engineFactory()(std::move(options), std::move(events), std::move(post)) : nullptr;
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
    if (pictureInPicture().enter(d->aspectRatio.peek())) showInPip(d);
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
    if (!pictureInPicture().enter(d->aspectRatio.peek())) {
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

VideoPlayerState::VideoPlayerState(AudioMode audioMode, CacheConfig cacheConfig) : data_(std::make_shared<detail::VideoPlayerData>()) {
    data_->audioMode = audioMode;
    data_->cacheConfig = cacheConfig;
    auto& pip = detail::pictureInPicture();
    data_->pipSupported = pip.supported && pip.supported();
    data_->makeEngine(data_);
}

bool VideoPlayerState::hasMedia() const { return data_->hasMedia.get(); }
bool VideoPlayerState::isPlaying() const { return data_->isPlaying.get(); }
bool VideoPlayerState::isLoading() const { return data_->isLoading.get(); }
float VideoPlayerState::volume() const { return data_->volume.get(); }
void VideoPlayerState::setVolume(float value) const {
    float v = std::clamp(value, 0.f, 1.f);
    if (data_->volume.peek() == v) return;
    data_->volume.set(v);
    if (data_->engine && !data_->preview) data_->engine->setVolume(v);
}
float VideoPlayerState::sliderPos() const { return data_->sliderPos.get(); }
void VideoPlayerState::setSliderPos(float value) const { data_->sliderPos.set(value); }
bool VideoPlayerState::userDragging() const { return data_->userDragging.get(); }
void VideoPlayerState::setUserDragging(bool value) const { data_->userDragging.set(value); }
bool VideoPlayerState::loop() const { return data_->loop.get(); }
void VideoPlayerState::setLoop(bool value) const { data_->loop.set(value); }
float VideoPlayerState::playbackSpeed() const { return data_->playbackSpeed.get(); }
void VideoPlayerState::setPlaybackSpeed(float value) const {
    float v = std::clamp(value, MIN_PLAYBACK_SPEED, MAX_PLAYBACK_SPEED);
    if (data_->playbackSpeed.peek() == v) return;
    data_->playbackSpeed.set(v);
    if (data_->engine && !data_->preview) data_->engine->setRate(v);
}
std::function<void()> VideoPlayerState::onPlaybackEnded() const { return data_->onPlaybackEnded; }
void VideoPlayerState::setOnPlaybackEnded(std::function<void()> callback) const { data_->onPlaybackEnded = std::move(callback); }
std::function<void()> VideoPlayerState::onRestart() const { return data_->onRestart; }
void VideoPlayerState::setOnRestart(std::function<void()> callback) const { data_->onRestart = std::move(callback); }
std::string VideoPlayerState::positionText() const { return data_->positionText.get(); }
std::string VideoPlayerState::durationText() const { return data_->durationText.get(); }
double VideoPlayerState::currentTime() const {
    if (data_->preview) return data_->previewCurrentTime;
    return data_->engine && data_->hasMedia.peek() ? data_->engine->position() : 0;
}
double VideoPlayerState::duration() const { return data_->duration.get(); }
bool VideoPlayerState::isFullscreen() const { return data_->isFullscreen.get(); }
void VideoPlayerState::setIsFullscreen(bool value) const { data_->isFullscreen.set(value); }
float VideoPlayerState::aspectRatio() const { return data_->aspectRatio.get(); }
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
    if (auto& autoEnter = detail::pictureInPicture().autoEnter) autoEnter(value, data_->aspectRatio.peek());
}
TaskOf<PipResult> VideoPlayerState::enterPip() const {
    return detail::enterPip(data_);
}

void VideoPlayerState::play() const {
    auto& d = *data_;
    if (d.preview) return;
    if (!d.hasMedia.peek() && d.lastUri && !d.opening) {
        d.open(*d.lastUri, d.lastIsAsset, InitialPlayerState::PLAY);
    } else if (d.hasMedia.peek() && d.engine) {
        if (d.ended) {  // (at its end: from the start, as the library's)
            d.ended = false;
            d.seekTarget = 0;
            d.engine->seek(0);
        }
        d.engine->play();
        d.isPlaying.set(true);
    } else if (d.opening) {
        d.playWhenOpen = true;
    } else {
        d.isPlaying.set(false);
        d.isLoading.set(false);
    }
}
void VideoPlayerState::pause() const {
    auto& d = *data_;
    if (d.preview) return;
    if (d.opening) d.playWhenOpen = false;
    if (!d.engine || !d.hasMedia.peek()) return;
    d.engine->pause();
    d.isPlaying.set(false);
    d.isLoading.set(false);
    d.updatePosition();
}
void VideoPlayerState::stop() const {
    auto& d = *data_;
    if (d.preview) return;
    if (d.engine && (d.hasMedia.peek() || d.opening)) d.engine->close();
    d.opening = false;
    d.seekTarget.reset();
    d.sliderPos.set(0);
    d.resetState();
}
void VideoPlayerState::seekTo(float value) const {
    auto& d = *data_;
    if (d.preview || !d.engine || !d.hasMedia.peek()) return;
    double total = d.duration.peek();
    if (total <= 0) return;
    double at = std::clamp(double(value) / 1000 * total, 0.0, total);
    d.isLoading.set(true);
    d.ended = false;
    d.seekTarget = at;
    d.sliderPos.set(value);
    d.positionText.set(detail::formatTime(at));
    d.engine->seek(at);
}
void VideoPlayerState::seekStart(float value) const {
    setUserDragging(true);
    setSliderPos(value);
}
void VideoPlayerState::seekFinished() const {
    seekTo(data_->sliderPos.peek());
    setUserDragging(false);
}
void VideoPlayerState::restart() const {
    seekTo(0);
    play();
}
void VideoPlayerState::toggleFullscreen() const { data_->isFullscreen.set(!data_->isFullscreen.peek()); }
void VideoPlayerState::openUri(std::string uri, InitialPlayerState initializeplayerState) const {
    data_->open(uri, false, initializeplayerState);
}
void VideoPlayerState::openFile(const PlatformFile& file, InitialPlayerState initializeplayerState) const {
    data_->open(file.path(), false, initializeplayerState);
}
void VideoPlayerState::openAsset(std::string fileName, InitialPlayerState initializeplayerState) const {
    data_->open(fileName, true, initializeplayerState);
}
std::optional<VideoPlayerError> VideoPlayerState::error() const { return data_->error.get(); }
void VideoPlayerState::clearError() const { data_->error.set(std::nullopt); }
VideoMetadata VideoPlayerState::metadata() const { return data_->metadata; }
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
void VideoPlayerState::clearCache() const {
    if (data_->cacheConfig.enabled && data_->engine && !data_->preview) data_->engine->clearCache();
}
void VideoPlayerState::dispose() const {
    auto& d = *data_;
    d.disposed = true;
    if (d.engine) d.engine->close();
    d.engine.reset();
}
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
    d.engine.reset();
    d.preview = true;
    d.hasMedia.set(hasMedia);
    d.isPlaying.set(isPlaying);
    d.isLoading.set(isLoading);
    d.volume.set(volume);
    d.sliderPos.set(sliderPos);
    d.userDragging.set(userDragging);
    d.loop.set(loop);
    d.playbackSpeed.set(playbackSpeed);
    d.positionText.set(positionText);
    d.durationText.set(durationText);
    d.previewCurrentTime = currentTime;
    d.duration.set(duration);
    d.isFullscreen.set(isFullscreen);
    d.aspectRatio.set(aspectRatio);
    d.error.set(error);
    d.metadata = metadata;
    d.subtitlesEnabled.set(subtitlesEnabled);
    d.currentSubtitleTrack.set(currentSubtitleTrack);
    d.availableSubtitleTracks = availableSubtitleTracks;
    d.subtitleTextStyle.set(subtitleTextStyle);
    d.subtitleBackgroundColor.set(subtitleBackgroundColor);
    d.pipSupported = isPipSupported;
    d.isPipActive.set(isPipActive);
    d.isPipEnabled.set(isPipEnabled);
    d.onPlaybackEnded = onPlaybackEnded;
    d.onRestart = onRestart;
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

// The picture's own box in the surface, as the library's toCanvasModifier makes it.
Modifier canvasModifier(ContentScale scale, float aspectRatio, std::optional<int> width, std::optional<int> height) {
    switch (scale) {
    case ContentScale::Fit:
    case ContentScale::Inside: return Modifier().fillMaxHeight().aspectRatio(aspectRatio);
    case ContentScale::FillWidth: return Modifier().fillMaxWidth().aspectRatio(aspectRatio);
    case ContentScale::FillHeight: return Modifier().fillMaxHeight().aspectRatio(aspectRatio);
    case ContentScale::Crop:
    case ContentScale::FillBounds: return Modifier().fillMaxSize();
    case ContentScale::None: return Modifier().width(float(width.value_or(0))).height(float(height.value_or(0)));
    }
    return Modifier();
}

// The frame into the picture's box: all of it (the box has its shape), or for Crop the middle
// of it that covers the box.
void drawScaledFrame(DrawScope& d, const ImageBitmap& image, ContentScale scale) {
    Size box = d.size();
    if (image.empty() || box.width <= 0 || box.height <= 0) return;
    if (scale == ContentScale::Crop) {
        float k = std::max(box.width / image.width(), box.height / image.height());
        int srcW = std::min(image.width(), int(box.width / k)), srcH = std::min(image.height(), int(box.height / k));
        int srcX = std::max(0, (image.width() - srcW) / 2), srcY = std::max(0, (image.height() - srcH) / 2);
        d.drawImage(image, IntOffset{srcX, srcY}, IntSize{srcW, srcH}, Offset{}, box, 1, Fill, std::nullopt, BlendMode::Src);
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
        data->outputWidth = asked.width;
        data->outputHeight = asked.height;
        data->applyOutputSize();
    });
    Box(modifier.onSizeChanged([sizePx, density](Size size) {
        sizePx.set(IntSize{int(std::lround(size.width * density)), int(std::lround(size.height * density))});
    }),
        Alignment::Center, [state, data, contentScale, overlay, drawing] {
            if (!data->engine && !data->preview) {
                Text(LocalStrings.current().videoPlayerUnavailable);
            } else if (state.hasMedia() && drawing) {
                ImageBitmap frame = state.currentFrame();
                if (!frame.empty()) {
                    VideoMetadata m = state.metadata();
                    Box(canvasModifier(contentScale, state.aspectRatio(), m.width(), m.height()).drawBehind([frame, contentScale](DrawScope& d) {
                        drawScaledFrame(d, frame, contentScale);
                    }));
                }
                std::optional<SubtitleTrack> track = state.currentSubtitleTrack();
                if (state.subtitlesEnabled() && track) {
                    int64_t durationMs = toTimeMs(state.durationText());
                    int64_t currentTimeMs = int64_t(state.sliderPos() / 1000.f * float(durationMs));
                    ComposeSubtitleLayer(currentTimeMs, durationMs, state.isPlaying(), track, state.subtitlesEnabled(), Modifier(),
                                         state.subtitleTextStyle(), state.subtitleBackgroundColor());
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

} // namespace kompoz
