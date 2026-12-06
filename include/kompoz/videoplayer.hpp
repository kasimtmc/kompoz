#pragma once

// Video in a composable (kdroidFilter's ComposeMediaPlayer, the video player Compose Multiplatform
// apps use; Compose has none). Its state plays, pauses, seeks and says how playback goes; its
// surface shows the picture, with what the app lays over it:
//
//   val playerState = rememberVideoPlayerState()
//   LaunchedEffect(Unit) { playerState.openUri("https://media.w3.org/2010/05/sintel/trailer.mp4") }
//   Column {
//       VideoPlayerSurface(playerState = playerState, modifier = Modifier.fillMaxWidth().height(240.dp))
//       Slider(value = playerState.sliderPos, onValueChange = { playerState.seekStart(it) },
//              onValueChangeFinished = { playerState.seekFinished() }, valueRange = 0f..1000f)
//       Text("${playerState.positionText} / ${playerState.durationText}")
//       Button(onClick = { if (playerState.isPlaying) playerState.pause() else playerState.play() }) { Text("Play") }
//   }
//
// Each platform's own player decodes and plays (the sound too): on Linux GStreamer (when Kompoz was
// built with it: KOMPOZ_WITH_GSTREAMER), its frames drawn as any other picture here (clipped,
// turned, drawn over); without a player the surface says so where the picture would be.

#include "coroutines.hpp"
#include "media_playback.hpp"
#include "filekit.hpp"
#include "graphics.hpp"
#include "layout.hpp"
#include "named.hpp"
#include "runtime.hpp"
#include "widgets.hpp"

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <variant>
#include <vector>

namespace kompoz {

// A subtitles file to show over the picture (ComposeMediaPlayer's SubtitleTrack): SRT or WebVTT,
// a path or an http(s) URL.
struct SubtitleTrack {
    std::string label, language, src;
    friend bool operator==(const SubtitleTrack&, const SubtitleTrack&) = default;
};

// How asking for picture-in-picture went (ComposeMediaPlayer's PipResult).
struct PipResult {
    struct SuccessResult {
        friend bool operator==(SuccessResult, SuccessResult) = default;
    };
    struct NotSupportedResult {
        friend bool operator==(NotSupportedResult, NotSupportedResult) = default;
    };
    struct NotEnabledResult {
        friend bool operator==(NotEnabledResult, NotEnabledResult) = default;
    };
    struct NotPossibleResult {  // (supported and enabled, but not now)
        friend bool operator==(NotPossibleResult, NotPossibleResult) = default;
    };
    std::variant<SuccessResult, NotSupportedResult, NotEnabledResult, NotPossibleResult> kompoz_value;
    PipResult(SuccessResult r) : kompoz_value(r) {}
    PipResult(NotSupportedResult r = {}) : kompoz_value(r) {}
    PipResult(NotEnabledResult r) : kompoz_value(r) {}
    PipResult(NotPossibleResult r) : kompoz_value(r) {}
    static const PipResult Success, NotSupported, NotEnabled, NotPossible;
    friend bool operator==(const PipResult&, const PipResult&) = default;
};
inline const PipResult PipResult::Success{PipResult::SuccessResult{}}, PipResult::NotSupported{PipResult::NotSupportedResult{}},
    PipResult::NotEnabled{PipResult::NotEnabledResult{}}, PipResult::NotPossible{PipResult::NotPossibleResult{}};

namespace detail {
struct VideoPlayerData;
} // namespace detail

// A player's state (ComposeMediaPlayer's VideoPlayerState): what it plays and how, and the calls
// that change it. Its properties are observed (as mutableStateOf's): position, duration and the
// picture follow playback. sliderPos is the position in 0..1000, as a Slider shows it; seekStart
// moves it while a finger drags it (userDragging, the player's position not taking it back),
// seekFinished seeks there. Calls go to the platform's player and return at once; isLoading is
// true while it opens or seeks. Copies share it; dispose (rememberVideoPlayerState's when it
// leaves the composition) lets the player go.
class VideoPlayerState {
public:
    static constexpr float MIN_PLAYBACK_SPEED = kompoz::MIN_PLAYBACK_SPEED, MAX_PLAYBACK_SPEED = kompoz::MAX_PLAYBACK_SPEED;

    explicit VideoPlayerState(AudioMode audioMode = {}, CacheConfig cacheConfig = {});

    // The playback it shows (Nucleus's): every behaviour, and the settings this API doesn't mirror
    // (the pitch, silences, loudness, the equalizer, timed metadata).
    MediaPlaybackState playback() const;

    bool hasMedia() const;
    bool isPlaying() const;
    bool isLoading() const;
    float volume() const;  // 0..1
    void setVolume(float value) const;
    float sliderPos() const;  // 0..1000
    void setSliderPos(float value) const;
    bool userDragging() const;
    void setUserDragging(bool value) const;
    bool loop() const;
    void setLoop(bool value) const;
    float playbackSpeed() const;  // MIN_PLAYBACK_SPEED..MAX_PLAYBACK_SPEED
    void setPlaybackSpeed(float value) const;
    PlaybackStats stats() const;  // frames shown and dropped, buffered ahead (a snapshot: poll it)
    SeekMode seekMode() const;    // EXACT (the frame containing the target) or CLOSEST_SYNC (the nearest key frame)
    void setSeekMode(SeekMode mode) const;
    // Called as playback reaches the end (not looping), or starts again from the start (looping).
    std::function<void()> onPlaybackEnded() const;
    void setOnPlaybackEnded(std::function<void()> callback) const;
    std::function<void()> onRestart() const;
    void setOnRestart(std::function<void()> callback) const;
    std::string positionText() const;  // "01:05", "1:02:03" past an hour
    std::string durationText() const;
    double currentTime() const;  // seconds
    double duration() const;     // seconds
    bool isFullscreen() const;
    void setIsFullscreen(bool value) const;
    float aspectRatio() const;  // the picture's width / height (16:9 until known)
    bool isPipSupported() const;
    bool isPipActive() const;
    void setIsPipActive(bool value) const;
    bool isPipEnabled() const;
    void setIsPipEnabled(bool value) const;
    // The app's window into picture-in-picture, the picture filling it (a suspend fun: co_await it).
    TaskOf<PipResult> enterPip() const;

    void play() const;
    void pause() const;
    void stop() const;
    void seekTo(float value) const;  // 0..1000
    void seekStart(float value) const;
    void seekFinished() const;
    void restart() const;
    void toggleFullscreen() const;

    // A playlist (Nucleus's): the items setPlaylist gave (one after openUri), the one playing,
    // what follows the end of one, a random order, told as another starts.
    std::vector<MediaItem> playlist() const;
    int currentIndex() const;
    RepeatMode repeatMode() const;  // ONE is loop
    void setRepeatMode(RepeatMode mode) const;
    bool shuffle() const;
    void setShuffle(bool value) const;
    std::function<void(int)> onItemChanged() const;
    void setOnItemChanged(std::function<void(int)> callback) const;
    void setPlaylist(std::vector<MediaItem> items, int startIndex = 0, InitialPlayerState initializeplayerState = InitialPlayerState::PLAY) const;
    template <class... A>
        requires(detail::anyNamedArgument<A...>)
    void setPlaylist(A&&... args) const {
        playback().setPlaylist(std::forward<A>(args)...);
    }
    void next() const;
    void previous() const;  // the item before within its first 3 s, else this one's start
    void skipTo(int index) const;
    // A live stream (no end, duration 0) and its window (DVR) the slider spans, ms.
    bool isLive() const;
    int64_t seekableStartMs() const;
    int64_t seekableEndMs() const;
    // The media's own tracks: audio languages, video variants, subtitles (whose text showing now
    // is cues, drawn by the surface).
    std::vector<MediaTrack> tracks() const;
    std::vector<std::string> cues() const;
    void selectTrack(const MediaTrack& track) const;
    void clearTrackSelection(TrackType type) const;
    // The media to play: a path, a file:// or http(s) URL (or any the player reads); a file the
    // file dialogs gave; one of the app's assets (a relative path: next to the program, Android's
    // assets/).
    void openUri(std::string uri, InitialPlayerState initializeplayerState = InitialPlayerState::PLAY) const;
    // (headers sent with its every request: Authorization, Cookie, User-Agent, ...)
    void openUri(std::string uri, std::map<std::string, std::string> headers, InitialPlayerState initializeplayerState = InitialPlayerState::PLAY) const;
    void openFile(const PlatformFile& file, InitialPlayerState initializeplayerState = InitialPlayerState::PLAY) const;
    void openAsset(std::string fileName, InitialPlayerState initializeplayerState = InitialPlayerState::PLAY) const;
    // openUri(uri, initializeplayerState = InitialPlayerState.PAUSE), and the others so
    template <class... A>
        requires(detail::anyNamedArgument<A...>)
    void openUri(A&&... args) const {
        playback().openUri(std::forward<A>(args)...);
    }
    template <class... A>
        requires(detail::anyNamedArgument<A...>)
    void openFile(A&&... args) const {
        open<detail::names::File>([this](auto&& file, InitialPlayerState s) { openFile(file, s); }, args...);
    }
    template <class... A>
        requires(detail::anyNamedArgument<A...>)
    void openAsset(A&&... args) const {
        open<detail::names::FileName>([this](auto&& name, InitialPlayerState s) { openAsset(std::string(name), s); }, args...);
    }

    std::optional<VideoPlayerError> error() const;
    void clearError() const;
    VideoMetadata metadata() const;

    bool subtitlesEnabled() const;
    void setSubtitlesEnabled(bool value) const;
    std::optional<SubtitleTrack> currentSubtitleTrack() const;
    void setCurrentSubtitleTrack(std::optional<SubtitleTrack> track) const;
    std::vector<SubtitleTrack>& availableSubtitleTracks() const;  // (the app's list, as the library's)
    TextStyle subtitleTextStyle() const;
    void setSubtitleTextStyle(TextStyle style) const;
    Color subtitleBackgroundColor() const;
    void setSubtitleBackgroundColor(Color color) const;
    void selectSubtitleTrack(std::optional<SubtitleTrack> track) const;
    void disableSubtitles() const;

    void clearCache() const;
    void dispose() const;

    // The picture as the player last gave it (empty: none yet), and a count of the frames shown,
    // observed (VideoPlayerSurface draws it).
    ImageBitmap currentFrame() const;

    friend bool operator==(const VideoPlayerState& a, const VideoPlayerState& b) { return a.data_ == b.data_; }
    std::shared_ptr<detail::VideoPlayerData> data_;

private:
    template <class Source, class F, class... A>
    static void open(F&& f, A&&... args) {
        using P = detail::Params<Source, detail::names::InitializeplayerState>;
        static_assert(P::template check<A...>());
        f(P::template arg<Source>(args...), P::template get<detail::names::InitializeplayerState>(InitialPlayerState::PLAY, args...));
    }
};

// A player state made outside the composition (ComposeMediaPlayer's createVideoPlayerState): its
// player let go with dispose().
VideoPlayerState createVideoPlayerState(AudioMode audioMode = {}, CacheConfig cacheConfig = {});
// One remembered while the composable stays (a new one when the modes change), its player let go
// as it leaves.
VideoPlayerState rememberVideoPlayerState(AudioMode audioMode = {}, CacheConfig cacheConfig = {}, CallSite site = CallSite::current());
template <class... A>
    requires(detail::anyNamedArgument<A...>)
VideoPlayerState rememberVideoPlayerState(A&&... args) {
    namespace n = detail::names;
    using P = detail::Params<n::AudioMode, n::CacheConfig>;
    static_assert(P::check<A...>());
    return rememberVideoPlayerState(P::template get<n::AudioMode>(AudioMode{}, args...), P::template get<n::CacheConfig>(CacheConfig{}, args...));
}

// A state that only says what it is given, with no player (ComposeMediaPlayer's
// PreviewableVideoPlayerState): for previews and tests of the controls laid over a surface.
struct PreviewableVideoPlayerState {
    bool hasMedia = true, isPlaying = true, isLoading = false;
    float volume = 1, sliderPos = 500;
    bool userDragging = false, loop = true;
    float playbackSpeed = 1;
    std::string positionText = "00:05", durationText = "00:10";
    double currentTime = 5000, duration = 10;
    bool isFullscreen = false;
    float aspectRatio = 1.7f;
    std::optional<VideoPlayerError> error;
    VideoMetadata metadata;
    bool subtitlesEnabled = false;
    std::optional<SubtitleTrack> currentSubtitleTrack;
    std::vector<SubtitleTrack> availableSubtitleTracks;
    TextStyle subtitleTextStyle;
    Color subtitleBackgroundColor = Color::Transparent;
    bool isPipSupported = false, isPipActive = false, isPipEnabled = false;
    std::function<void()> onPlaybackEnded, onRestart;
    operator VideoPlayerState() const;  // (a state as any other, its calls doing nothing)
};

// ---- Subtitles (ComposeMediaPlayer's subtitle package) ----

// One subtitle and when it shows, ms (ComposeMediaPlayer's SubtitleCue).
struct SubtitleCue {
    int64_t startTime = 0, endTime = 0;
    std::string text;
    bool isActive(int64_t currentTimeMs) const { return currentTimeMs >= startTime && currentTimeMs <= endTime; }
    friend bool operator==(const SubtitleCue&, const SubtitleCue&) = default;
};
struct SubtitleCueList {
    std::vector<SubtitleCue> cues;
    std::vector<SubtitleCue> getActiveCues(int64_t currentTimeMs) const;
    friend bool operator==(const SubtitleCueList&, const SubtitleCueList&) = default;
};
// SubRip's text read into cues (SrtParser.parse(content)), and WebVTT's (WebVttParser.parse(content)).
// loadFromUrl reads the file first (loadSubtitleContent's): none read, no cues. (Kotlin's objects:
// SrtParser::parse in C++.)
struct SrtParser {
    static SubtitleCueList parse(const std::string& content);
    static BackgroundAwaiter<SubtitleCueList> loadFromUrl(std::string url);
};
struct WebVttParser {
    static SubtitleCueList parse(const std::string& content);
    static BackgroundAwaiter<SubtitleCueList> loadFromUrl(std::string url);
};
// A subtitles file's text: a path (or an asset's), a file:// or http(s) URL, read on a worker
// thread (it throws std::runtime_error if it can't be read).
BackgroundAwaiter<std::string> loadSubtitleContent(std::string src);

namespace detail {
TextStyle defaultSubtitleTextStyle();  // white, 18 sp, centered
inline const Color defaultSubtitleBackground = Color(0.f, 0.f, 0.f, 0.5f);
void SubtitleDisplay(const SubtitleCueList& subtitles, int64_t currentTimeMs, const Modifier& modifier, const TextStyle& textStyle,
                     Color backgroundColor, CallSite site = CallSite::current());
void AutoUpdatingSubtitleDisplay(const SubtitleCueList& subtitles, int64_t currentTimeMs, bool isPlaying, const Modifier& modifier,
                                 const TextStyle& textStyle, Color backgroundColor, CallSite site = CallSite::current());
void ComposeSubtitleLayer(int64_t currentTimeMs, int64_t durationMs, bool isPlaying, const std::optional<SubtitleTrack>& subtitleTrack,
                          bool subtitlesEnabled, const Modifier& modifier, const TextStyle& textStyle, Color backgroundColor,
                          CallSite site = CallSite::current());
// The cues showing at a time, in a box at the bottom (ComposeMediaPlayer's SubtitleDisplay).
struct SubtitleDisplayImpl {
    using P = Params<names::Subtitles, names::CurrentTimeMs, names::Modifier, names::TextStyle, names::BackgroundColor>;
    template <class... A>
    static void call(CallSite site, A&&... args) {
        static_assert(P::check<A...>());
        SubtitleDisplay(P::arg<names::Subtitles>(args...), int64_t(P::arg<names::CurrentTimeMs>(args...)), P::get<names::Modifier>(Modifier{}, args...),
                        P::get<names::TextStyle>(defaultSubtitleTextStyle(), args...),
                        P::get<names::BackgroundColor>(defaultSubtitleBackground, args...), site);
    }
};
// The same, its time going on by itself while playing (ComposeMediaPlayer's AutoUpdatingSubtitleDisplay).
struct AutoUpdatingSubtitleDisplayImpl {
    using P = Params<names::Subtitles, names::CurrentTimeMs, names::IsPlaying, names::Modifier, names::TextStyle, names::BackgroundColor>;
    template <class... A>
    static void call(CallSite site, A&&... args) {
        static_assert(P::check<A...>());
        AutoUpdatingSubtitleDisplay(P::arg<names::Subtitles>(args...), int64_t(P::arg<names::CurrentTimeMs>(args...)),
                                    P::arg<names::IsPlaying>(args...), P::get<names::Modifier>(Modifier{}, args...),
                                    P::get<names::TextStyle>(defaultSubtitleTextStyle(), args...),
                                    P::get<names::BackgroundColor>(defaultSubtitleBackground, args...), site);
    }
};
// A subtitle track's file read (SRT or WebVTT, by its name or its text) and shown over a surface
// (ComposeMediaPlayer's ComposeSubtitleLayer).
struct ComposeSubtitleLayerImpl {
    using P = Params<names::CurrentTimeMs, names::DurationMs, names::IsPlaying, names::SubtitleTrack, names::SubtitlesEnabled, names::Modifier,
                     names::TextStyle, names::BackgroundColor>;
    template <class... A>
    static void call(CallSite site, A&&... args) {
        static_assert(P::check<A...>());
        ComposeSubtitleLayer(int64_t(P::arg<names::CurrentTimeMs>(args...)), int64_t(P::arg<names::DurationMs>(args...)),
                             P::arg<names::IsPlaying>(args...), std::optional<SubtitleTrack>(P::arg<names::SubtitleTrack>(args...)),
                             P::arg<names::SubtitlesEnabled>(args...), P::get<names::Modifier>(Modifier{}, args...),
                             P::get<names::TextStyle>(defaultSubtitleTextStyle(), args...),
                             P::get<names::BackgroundColor>(defaultSubtitleBackground, args...), site);
    }
};
} // namespace detail
inline constexpr Composable<detail::SubtitleDisplayImpl> SubtitleDisplay;
inline constexpr Composable<detail::AutoUpdatingSubtitleDisplayImpl> AutoUpdatingSubtitleDisplay;
inline constexpr Composable<detail::ComposeSubtitleLayerImpl> ComposeSubtitleLayer;

// ---- The surface ----

namespace detail {
void VideoPlayerSurface(const VideoPlayerState& playerState, const Modifier& modifier, ContentScale contentScale, const Content& overlay,
                        CallSite site = CallSite::current());
struct VideoPlayerSurfaceImpl {
    using P = Params<names::PlayerState, names::Modifier, names::ContentScale, names::Overlay>;
    template <class... A>
    static void call(CallSite site, A&&... args) {
        static_assert(P::check<A...>());
        Content overlay;
        P::set<names::Overlay>(overlay, args...);
        VideoPlayerSurface(VideoPlayerState(P::arg<names::PlayerState>(args...)), P::get<names::Modifier>(Modifier{}, args...),
                           P::get<names::ContentScale>(ContentScale::Fit, args...), overlay, site);
    }
};
} // namespace detail
// The picture of a player's media, scaled by contentScale, its subtitles over it, then `overlay`
// (the app's controls) filling it (ComposeMediaPlayer's VideoPlayerSurface). While the state is
// fullscreen the picture shows in a window of its own filling the screen (on the desktops; a
// dialog over the app on the phones) and Escape leaves it.
inline constexpr Composable<detail::VideoPlayerSurfaceImpl> VideoPlayerSurface;

// ---- Thumbnails ----

// The default bound of loadVideoThumbnail's longer side, in pixels (Nucleus's DEFAULT_THUMBNAIL_SIZE).
inline constexpr int DEFAULT_THUMBNAIL_SIZE = 320;

// The frame of `uri` containing `positionMs` (the one a paused player would show there), scaled to
// fit maxSize × maxSize with its aspect ratio kept (never up), decoded apart from any player (a seek
// bar's previews, chapters' pictures); `headers` go with its HTTP requests, a stored download is read
// from the device (Nucleus's loadVideoThumbnail). Null when the media can't be read. Linux: a
// GStreamer pipeline of its own; Windows: a Media Foundation source reader; macOS:
// AVAssetImageGenerator with no time tolerance; Android: MediaMetadataRetriever; the web: a <video>
// of its own drawn into a canvas (files the element plays, not HLS or DASH; another site's needs
// CORS).
//   val picture = loadVideoThumbnail(uri, positionMs = 30_000, maxSize = 160)
TaskOf<std::optional<ImageBitmap>> loadVideoThumbnail(std::string uri, int64_t positionMs, int maxSize = DEFAULT_THUMBNAIL_SIZE,
                                                      std::map<std::string, std::string> headers = {});
template <class... A>
    requires(detail::anyNamedArgument<A...>)
TaskOf<std::optional<ImageBitmap>> loadVideoThumbnail(A&&... args) {
    namespace n = detail::names;
    using P = detail::Params<n::Uri, n::PositionMs, n::MaxSize, n::Headers>;
    static_assert(P::template check<A...>());
    return loadVideoThumbnail(std::string(P::template arg<n::Uri>(args...)), int64_t(P::template arg<n::PositionMs>(args...)),
                              int(P::template get<n::MaxSize>(DEFAULT_THUMBNAIL_SIZE, args...)),
                              P::template get<n::Headers>(std::map<std::string, std::string>{}, args...));
}

// ---- The platforms' players ----

namespace detail {
// The platform's picture-in-picture (set by the platform layer as it starts: Android's), none set
// where there is none: whether it has one, and the app's window into it, shaped as the picture
// (width / height); false if it can't now. `autoEnter`: the window going in by itself as the user
// leaves the app, or no longer (Android 12+'s, where the system does it). The platform tells as the
// window goes in and comes out (pictureInPictureChanged), whoever put it there.
struct PictureInPicture {
    std::function<bool()> supported;
    std::function<bool(float aspectRatio)> enter;
    std::function<void(bool enabled, float aspectRatio)> autoEnter;
};
void setPictureInPicture(PictureInPicture pip);
void pictureInPictureChanged(bool active);
// The platform's http(s) GET (set by the platform layer as it starts): the body, empty if it failed.
// Subtitles' files are downloaded with it.
void setHttpGet(std::function<std::vector<uint8_t>(const std::string& url)> get);
// The platform's file reader (set with it): a path as it is, else the app's assets (next to the
// program, Android's APK); empty if none has it. Subtitles' files are read with it.
void setFileReader(std::function<std::vector<uint8_t>(const std::string& path)> read);
// The platform's frame grabber for loadVideoThumbnail (set by the platform layer as it starts; a
// test's own): the frame of `uri` (as a player opens it: a stored download's copy, headers through
// the proxy where the platform needs it) containing `positionMs`, as straight RGBA no bigger than
// maxSize × maxSize where the platform scales it (bigger is scaled by the caller), given to `done`
// from any thread, or none.
struct VideoFrame {
    std::vector<uint8_t> rgba;
    int width = 0, height = 0;
};
using VideoFrameGrabber = std::function<void(const std::string& uri, int64_t positionMs, int maxSize, const std::map<std::string, std::string>& headers,
                                             std::function<void(std::optional<VideoFrame>)> done)>;
void setVideoFrameGrabber(VideoFrameGrabber grabber);
VideoFrameGrabber videoFrameGrabber();  // (the one set: the platform tests')
// width × height fitted to maxSize × maxSize, never up, at least 1 × 1 (Nucleus's fitThumbnail).
std::pair<int, int> fitThumbnail(int width, int height, int maxSize);
// "01:05", "1:02:03" (ComposeMediaPlayer's formatTime), and back to ms (toTimeMs).
std::string formatTime(double seconds);
int64_t toTimeMs(const std::string& text);
} // namespace detail

} // namespace kompoz
