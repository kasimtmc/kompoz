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
#include "filekit.hpp"
#include "graphics.hpp"
#include "layout.hpp"
#include "named.hpp"
#include "runtime.hpp"
#include "widgets.hpp"

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <variant>
#include <vector>

namespace kompoz {

// How the app's sound goes with other apps' (ComposeMediaPlayer's AudioMode; the phones' audio
// session): alone, mixed with theirs, or theirs made quieter; and played with the ringer silenced.
enum class InterruptionMode { DoNotMix, MixWithOthers, DuckOthers };
struct AudioMode {
    InterruptionMode interruptionMode = InterruptionMode::DoNotMix;
    bool playsInSilentMode = true;
    friend bool operator==(const AudioMode&, const AudioMode&) = default;
};

// Media read from the network kept on disk for the next time (ComposeMediaPlayer's CacheConfig):
// where the platform's player can (Android, iOS).
struct CacheConfig {
    bool enabled = false;
    int64_t maxCacheSizeBytes = int64_t(100) * 1024 * 1024;
    friend bool operator==(const CacheConfig&, const CacheConfig&) = default;
};

// What a player does once its media is open (ComposeMediaPlayer's InitialPlayerState).
enum class InitialPlayerState { PLAY, PAUSE };

// A subtitles file to show over the picture (ComposeMediaPlayer's SubtitleTrack): SRT or WebVTT,
// a path or an http(s) URL.
struct SubtitleTrack {
    std::string label, language, src;
    friend bool operator==(const SubtitleTrack&, const SubtitleTrack&) = default;
};

namespace detail {
struct VideoMetadataData;
}

// What is known of the media playing (ComposeMediaPlayer's VideoMetadata), filled as the player
// finds it out; none known: null. Duration in ms, bitrate in bits per second. Its fields are
// observed (as mutableStateOf's); copies share them, copy() makes another.
class VideoMetadata {
public:
    VideoMetadata(std::optional<std::string> title = {}, std::optional<int64_t> duration = {}, std::optional<int> width = {},
                  std::optional<int> height = {}, std::optional<int64_t> bitrate = {}, std::optional<float> frameRate = {},
                  std::optional<std::string> mimeType = {}, std::optional<int> audioChannels = {},
                  std::optional<int> audioSampleRate = {});
    // VideoMetadata(title = "…", width = 1920)
    template <class... A>
        requires(sizeof...(A) > 0 && detail::anyNamedArgument<A...>)
    explicit VideoMetadata(A&&... args);

    std::optional<std::string> title() const;
    void setTitle(std::optional<std::string> value) const;
    std::optional<int64_t> duration() const;
    void setDuration(std::optional<int64_t> value) const;
    std::optional<int> width() const;
    void setWidth(std::optional<int> value) const;
    std::optional<int> height() const;
    void setHeight(std::optional<int> value) const;
    std::optional<int64_t> bitrate() const;
    void setBitrate(std::optional<int64_t> value) const;
    std::optional<float> frameRate() const;
    void setFrameRate(std::optional<float> value) const;
    std::optional<std::string> mimeType() const;
    void setMimeType(std::optional<std::string> value) const;
    std::optional<int> audioChannels() const;
    void setAudioChannels(std::optional<int> value) const;
    std::optional<int> audioSampleRate() const;
    void setAudioSampleRate(std::optional<int> value) const;
    bool isAllNull() const;
    // Another with these fields changed (the rest this one's).
    VideoMetadata copy() const;
    template <class... A>
        requires(sizeof...(A) > 0 && detail::anyNamedArgument<A...>)
    VideoMetadata copy(A&&... args) const;
    std::string toString() const;
    friend bool operator==(const VideoMetadata& a, const VideoMetadata& b);

    std::shared_ptr<detail::VideoMetadataData> data_;
};

// What went wrong (ComposeMediaPlayer's VideoPlayerError): the media's coding can't be decoded,
// the network failed, the source can't be read, or else.
struct VideoPlayerError {
    struct CodecError {
        std::string message;
        friend bool operator==(const CodecError&, const CodecError&) = default;
    };
    struct NetworkError {
        std::string message;
        friend bool operator==(const NetworkError&, const NetworkError&) = default;
    };
    struct SourceError {
        std::string message;
        friend bool operator==(const SourceError&, const SourceError&) = default;
    };
    struct UnknownError {
        std::string message;
        friend bool operator==(const UnknownError&, const UnknownError&) = default;
    };
    std::variant<CodecError, NetworkError, SourceError, UnknownError> kompoz_value;  // (a sealed class's: `is VideoPlayerError.CodecError`)
    VideoPlayerError(CodecError e) : kompoz_value(std::move(e)) {}
    VideoPlayerError(NetworkError e) : kompoz_value(std::move(e)) {}
    VideoPlayerError(SourceError e) : kompoz_value(std::move(e)) {}
    VideoPlayerError(UnknownError e) : kompoz_value(std::move(e)) {}
    const std::string& message() const {
        return std::visit([](const auto& e) -> const std::string& { return e.message; }, kompoz_value);
    }
    friend bool operator==(const VideoPlayerError&, const VideoPlayerError&) = default;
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
    static constexpr float MIN_PLAYBACK_SPEED = 0.25f, MAX_PLAYBACK_SPEED = 2.0f;

    explicit VideoPlayerState(AudioMode audioMode = {}, CacheConfig cacheConfig = {});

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
    // The media to play: a path, a file:// or http(s) URL (or any the player reads); a file the
    // file dialogs gave; one of the app's assets (a relative path: next to the program, Android's
    // assets/).
    void openUri(std::string uri, InitialPlayerState initializeplayerState = InitialPlayerState::PLAY) const;
    void openFile(const PlatformFile& file, InitialPlayerState initializeplayerState = InitialPlayerState::PLAY) const;
    void openAsset(std::string fileName, InitialPlayerState initializeplayerState = InitialPlayerState::PLAY) const;
    // openUri(uri, initializeplayerState = InitialPlayerState.PAUSE), and the others so
    template <class... A>
        requires(detail::anyNamedArgument<A...>)
    void openUri(A&&... args) const {
        open<detail::names::Uri>([this](auto&& uri, InitialPlayerState s) { openUri(std::string(uri), s); }, args...);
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

// ---- The platforms' players ----

namespace detail {
// A media player (one a platform has): it opens what it is told, plays its sound, gives its frames
// (RGBA rows, opaque) and says how playback goes. Made on the UI thread; it calls back there
// (through `post`).
struct VideoEngine {
    struct Info {  // what is known of the media once it is open, and as more is found out
        int width = 0, height = 0;  // the picture's, px (0: none yet, or sound only)
        double duration = 0;        // s (0: not known, a live stream)
        float frameRate = 0;
        std::optional<std::string> title, mimeType;
        int64_t bitrate = 0;
        int audioChannels = 0, audioSampleRate = 0;
    };
    // How the state was made (rememberVideoPlayerState's): the sound with other apps', the cache.
    struct Options {
        AudioMode audioMode;
        CacheConfig cacheConfig;
    };
    struct Events {
        std::function<void()> frame;           // a new frame (read it with lastFrame)
        std::function<void(Info)> info;        // opened (ready to play), or more known of it
        std::function<void(bool)> buffering;   // the network holds it up / it goes on
        std::function<void()> seeked;          // a seek done (its frame shown)
        std::function<void()> ended;           // played to the end
        std::function<void(VideoPlayerError)> error;
        std::function<void()> tick;            // time going on while it plays (some ten times a second)
        // It stopped or went on by itself: another app took the sound, the headphones came out,
        // the screen was locked (and unlocked).
        std::function<void(bool)> playing;
    };
    virtual ~VideoEngine() = default;
    // Opens a media (a URI: file://, http(s)://, ...; an asset: its relative path), paused on its
    // first frame; Events::info says when it is ready, Events::error when it can't be.
    virtual void open(const std::string& uri) = 0;
    virtual void openAsset(const std::string& fileName) = 0;
    virtual void play() = 0;
    virtual void pause() = 0;
    virtual void close() = 0;  // stops and lets the media go
    virtual void seek(double seconds) = 0;
    virtual void setVolume(float volume) = 0;  // 0..1
    virtual void setRate(float rate) = 0;      // the speed, the sound's pitch kept
    virtual double position() = 0;             // s
    // The frames' largest size, px: the picture scaled down to it (aspect kept) before it is
    // handed over (0: as it is).
    virtual void setOutputSize(int width, int height) { (void)width, (void)height; }
    // The latest frame: RGBA rows of width * 4 bytes; false when there is none yet.
    virtual bool lastFrame(std::vector<uint8_t>& rgba, int& width, int& height) = 0;
    virtual void clearCache() {}  // what CacheConfig kept on disk
};
// The platform's player maker (set by the platform layer as it starts: Linux's GStreamer when built
// with it; a test's own): none set, a surface says video can't be played. `post` runs a call on the
// UI thread (the player's events go through it).
using VideoEngineFactory = std::function<std::unique_ptr<VideoEngine>(VideoEngine::Options options, VideoEngine::Events events,
                                                                      std::function<void(std::function<void()>)> post)>;
void setVideoEngineFactory(VideoEngineFactory factory);
std::unique_ptr<VideoEngine> makeVideoEngine(VideoEngine::Options options, VideoEngine::Events events,
                                             std::function<void(std::function<void()>)> post);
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
// "01:05", "1:02:03" (ComposeMediaPlayer's formatTime), and back to ms (toTimeMs).
std::string formatTime(double seconds);
int64_t toTimeMs(const std::string& text);
} // namespace detail

template <class... A>
    requires(sizeof...(A) > 0 && detail::anyNamedArgument<A...>)
VideoMetadata::VideoMetadata(A&&... args) : VideoMetadata() {
    namespace n = detail::names;
    using P = detail::Params<n::Title, n::Duration, n::Width, n::Height, n::Bitrate, n::FrameRate, n::MimeType, n::AudioChannels,
                             n::AudioSampleRate>;
    static_assert(P::check<A...>());
    if constexpr (P::template given<n::Title, A...>()) setTitle(P::template arg<n::Title>(args...));
    if constexpr (P::template given<n::Duration, A...>()) setDuration(P::template arg<n::Duration>(args...));
    if constexpr (P::template given<n::Width, A...>()) setWidth(P::template arg<n::Width>(args...));
    if constexpr (P::template given<n::Height, A...>()) setHeight(P::template arg<n::Height>(args...));
    if constexpr (P::template given<n::Bitrate, A...>()) setBitrate(P::template arg<n::Bitrate>(args...));
    if constexpr (P::template given<n::FrameRate, A...>()) setFrameRate(P::template arg<n::FrameRate>(args...));
    if constexpr (P::template given<n::MimeType, A...>()) setMimeType(P::template arg<n::MimeType>(args...));
    if constexpr (P::template given<n::AudioChannels, A...>()) setAudioChannels(P::template arg<n::AudioChannels>(args...));
    if constexpr (P::template given<n::AudioSampleRate, A...>()) setAudioSampleRate(P::template arg<n::AudioSampleRate>(args...));
}
template <class... A>
    requires(sizeof...(A) > 0 && detail::anyNamedArgument<A...>)
VideoMetadata VideoMetadata::copy(A&&... args) const {
    VideoMetadata other = copy();
    VideoMetadata given(std::forward<A>(args)...);
    namespace n = detail::names;
    using P = detail::Params<n::Title, n::Duration, n::Width, n::Height, n::Bitrate, n::FrameRate, n::MimeType, n::AudioChannels,
                             n::AudioSampleRate>;
    if constexpr (P::template given<n::Title, A...>()) other.setTitle(given.title());
    if constexpr (P::template given<n::Duration, A...>()) other.setDuration(given.duration());
    if constexpr (P::template given<n::Width, A...>()) other.setWidth(given.width());
    if constexpr (P::template given<n::Height, A...>()) other.setHeight(given.height());
    if constexpr (P::template given<n::Bitrate, A...>()) other.setBitrate(given.bitrate());
    if constexpr (P::template given<n::FrameRate, A...>()) other.setFrameRate(given.frameRate());
    if constexpr (P::template given<n::MimeType, A...>()) other.setMimeType(given.mimeType());
    if constexpr (P::template given<n::AudioChannels, A...>()) other.setAudioChannels(given.audioChannels());
    if constexpr (P::template given<n::AudioSampleRate, A...>()) other.setAudioSampleRate(given.audioSampleRate());
    return other;
}

} // namespace kompoz
