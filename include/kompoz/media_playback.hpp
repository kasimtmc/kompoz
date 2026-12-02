#pragma once

// Playback of media with no UI (Nucleus's media-engine, where kdroidFilter's ComposeMediaPlayer
// went on): MediaPlaybackState holds every behaviour of a player, the same on every platform, and a
// platform only gives sessions that turn its commands into its player's calls and say what that
// player did (detail::PlaybackSession). The video player (videoplayer.hpp) is one of these plus a
// picture; playlists, request headers, seek modes, tracks, live streams' windows, the sound's
// pitch and effects are all here:
//
//   val playback = createMediaPlaybackState()
//   playback.setPlaylist(listOf(MediaItem("https://example.com/a.mp4", title = "A"),
//                               MediaItem("https://example.com/b.mp4", headers = mapOf("Authorization" to "Bearer …"))))
//   playback.repeatMode = RepeatMode.ALL
//   playback.seekToMillis(30_000)
//
// What a rule says (an open, a seek, a pause, the end, a stop, errors) is Nucleus's contract
// (its docs/internals/media-player.md); the state machine below is its MediaPlaybackState.

#include "animation.hpp"
#include "named.hpp"
#include "runtime.hpp"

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

class PlatformFile;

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


// One entry of a playlist (Nucleus's MediaItem): what to open, and what the system's media controls
// show while it plays; `headers` go with every HTTP request for it (Authorization, Cookie, ...).
struct MediaItem {
    std::string uri;
    std::optional<std::string> title, artist, artworkUri;
    std::map<std::string, std::string> headers;
    MediaItem(std::string uri = {}, std::optional<std::string> title = {}, std::optional<std::string> artist = {},
              std::optional<std::string> artworkUri = {}, std::map<std::string, std::string> headers = {})
        : uri(std::move(uri)), title(std::move(title)), artist(std::move(artist)), artworkUri(std::move(artworkUri)), headers(std::move(headers)) {}
    // MediaItem(uri, title = "…", headers = mapOf(…))
    template <class... A>
        requires(detail::anyNamedArgument<A...>)
    explicit MediaItem(A&&... args);
    friend bool operator==(const MediaItem&, const MediaItem&) = default;
};

// What happens at the end of an item (RepeatMode, animation.hpp's, whose OFF, ONE and ALL are the
// player's): the next one (the playlist stops after the last), the same one again (loop), or the
// next one with the first after the last.

// Where a seek lands: the frame containing the target (the default), or the closest key frame
// (faster: a scrubbing slider's), the position then moving to it.
enum class SeekMode { EXACT, CLOSEST_SYNC };

// What a MediaTrack carries: sound (a language), a picture (an adaptive stream's variant), subtitles.
enum class TrackType { AUDIO, VIDEO, TEXT };

// One track of the media (Nucleus's MediaTrack): an audio language, a video variant, subtitles.
struct MediaTrack {
    std::string id;
    TrackType type = TrackType::AUDIO;
    std::optional<std::string> label, language;
    int width = 0, height = 0, bitrate = 0;
    bool selected = false;
    MediaTrack(std::string id = {}, TrackType type = TrackType::AUDIO, std::optional<std::string> label = {},
               std::optional<std::string> language = {}, int width = 0, int height = 0, int bitrate = 0, bool selected = false)
        : id(std::move(id)), type(type), label(std::move(label)), language(std::move(language)), width(width), height(height), bitrate(bitrate),
          selected(selected) {}
    template <class... A>
        requires(detail::anyNamedArgument<A...>)
    explicit MediaTrack(A&&... args);
    friend bool operator==(const MediaTrack&, const MediaTrack&) = default;
};

// What playback costs and how far ahead it is, since the media opened (Nucleus's PlaybackStats).
struct PlaybackStats {
    int64_t renderedFrames = 0, droppedFrames = 0, bufferedAheadMs = 0;
    friend bool operator==(const PlaybackStats&, const PlaybackStats&) = default;
};

// A timed metadata event of the stream, delivered as playback reaches it (Nucleus's TimedMetadata):
// a DASH EventStream event, or an HLS stream's ID3 text frame (schemeIdUri ID3_SCHEME).
struct TimedMetadata {
    std::string schemeIdUri, value, id, data;
    int64_t presentationTimeMs = 0, durationMs = 0;
    friend bool operator==(const TimedMetadata&, const TimedMetadata&) = default;
};
inline const std::string ID3_SCHEME = "id3";

// One band of the equalizer: a peaking filter at frequencyHz (about an octave wide), gainDb up or down.
struct EqualizerBand {
    float frequencyHz = 0, gainDb = 0;
    friend bool operator==(const EqualizerBand&, const EqualizerBand&) = default;
};

inline constexpr float MIN_PLAYBACK_SPEED = 0.25f, MAX_PLAYBACK_SPEED = 2.0f;
inline constexpr float MAX_EQUALIZER_GAIN_DB = 15.f, MAX_LOUDNESS_GAIN_DB = 20.f;
inline constexpr int64_t PREVIOUS_RESTARTS_AFTER_MS = 3000;  // previous(): the item before within this much of this one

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
} // namespace detail

// ---- The platform's side: an engine opening a session per source ----

namespace detail {

// What the media turned out to be, said once as it is ready.
struct MediaInfo {
    int64_t durationMs = 0;  // 0: not known, or unbounded (a live stream)
    int width = 0, height = 0;  // as shown (rotation applied); 0: no picture
    bool hasAudio = true;
    std::optional<std::string> title, mimeType;
    std::optional<int64_t> bitrate;
    std::optional<float> frameRate;
    std::optional<int> audioChannels, audioSampleRate;
};

enum class SessionErrorKind { Source, Network, Codec, Unknown };

// What a session says (Nucleus's SessionListener), from any thread, in order, until it is released.
struct SessionListener {
    virtual ~SessionListener() = default;
    virtual void onReady(MediaInfo info) = 0;          // open and playable: once, before the rest (but an error)
    virtual void onBuffering(bool buffering) = 0;      // waiting for data, or going on
    virtual void onSeekCompleted(int64_t positionMs) = 0;  // a seek landed (one for a burst of them)
    virtual void onEnded() = 0;                        // at the end (never while it loops by itself)
    virtual void onItemTransition(MediaInfo info) = 0; // went on into the source queueNext gave
    virtual void onTracks(std::vector<MediaTrack> tracks) = 0;
    virtual void onCues(std::vector<std::string> cues) = 0;  // the selected subtitles' text showing now
    virtual void onTimedMetadata(TimedMetadata metadata) = 0;
    virtual void onLooped() = 0;                       // its own loop wrapped (loopsNatively)
    virtual void onPausedByEngine() = 0;               // paused by itself: the sound's focus, headphones, a call
    virtual void onVideoSize(int width, int height) = 0;
    virtual void onError(SessionErrorKind kind, std::string message) = 0;  // the session is done with
    virtual void onFrame() = 0;  // a new picture (Kompoz's: read with PlaybackSession::lastFrame)
};

// One opened source (Nucleus's PlaybackSession): commands from the UI thread, one at a time, never
// after release; no state of its own beyond its player's, no policy (looping, ends, stops).
struct PlaybackSession {
    virtual ~PlaybackSession() = default;
    virtual void play() = 0;
    virtual void pause() = 0;
    virtual void seekTo(int64_t positionMs) = 0;  // clamped already; the frame containing it shown
    virtual void setSeekMode(SeekMode mode) { (void)mode; }
    virtual bool seeksToKeyFrames() const { return false; }  // CLOSEST_SYNC lands on key frames
    virtual void setVolume(float volume) = 0;  // 0..1
    virtual void setRate(float rate) = 0;
    virtual void setPreservesPitch(bool preserves) { (void)preserves; }
    virtual void setSkipSilence(bool skip) { (void)skip; }
    virtual bool skipsSilence() const { return false; }
    virtual void setAudioEffects(float loudnessGainDb, const std::vector<EqualizerBand>& bands) { (void)loudnessGainDb, (void)bands; }
    virtual std::optional<float> outputLevelDb() const { return std::nullopt; }
    virtual bool loopsNatively() const { return false; }
    virtual void setLooping(bool looping) { (void)looping; }
    virtual bool queuesNext() const { return false; }
    virtual void queueNext(const std::string& uri) { (void)uri; }
    virtual void clearNext() {}
    virtual void selectTrack(const std::string& id) { (void)id; }
    virtual void clearTrackSelection(TrackType type) { (void)type; }
    virtual int64_t positionMs() = 0;
    virtual std::optional<std::pair<int64_t, int64_t>> seekableMs() { return std::nullopt; }  // a live stream's window
    virtual std::optional<int64_t> displayedFrameMs() { return std::nullopt; }  // the picture shown's start
    virtual PlaybackStats stats() { return {}; }
    // Kompoz's picture: its frames no bigger than this (aspect kept), and the latest one as RGBA.
    virtual void setOutputSize(int width, int height) { (void)width, (void)height; }
    virtual bool lastFrame(std::vector<uint8_t>& rgba, int& width, int& height) { (void)rgba, (void)width, (void)height; return false; }
    virtual void release() = 0;  // idempotent; nothing said after it returns
};

// What `audioOnly` and the rest of how a state was made ask of its engine.
struct PlaybackOptions {
    AudioMode audioMode;
    CacheConfig cacheConfig;
    bool audioOnly = false;
};

// Opens sessions (Nucleus's PlaybackEngine): one per state. open never throws: a source that can't
// even be tried is said through the listener.
struct PlaybackEngine {
    virtual ~PlaybackEngine() = default;
    virtual std::unique_ptr<PlaybackSession> open(const std::string& uri, std::shared_ptr<SessionListener> listener,
                                                  const std::map<std::string, std::string>& headers) = 0;
    virtual std::optional<std::string> assetUri(const std::string& fileName) { (void)fileName; return std::nullopt; }
    virtual void clearCache() {}
};
using PlaybackEngineFactory = std::function<std::unique_ptr<PlaybackEngine>(PlaybackOptions options)>;
// The platform's (set as it starts); without one, the simpler VideoEngine's below, sessions over it.
void setPlaybackEngineFactory(PlaybackEngineFactory factory);
bool hasVideoEngineFactory();
std::unique_ptr<PlaybackEngine> makePlaybackEngine(PlaybackOptions options);

// The position's clock: every 100 ms the states with media read it (a thread of Kompoz's posting to
// the UI thread). A test drives it by hand instead: manual, then tickPlayback() is one tick.
void setManualPlaybackTicks(bool manual);
void tickPlayback();

struct MediaPlaybackData;
} // namespace detail

// Playback of one source at a time, with no UI (Nucleus's MediaPlaybackState): the transport, the
// position, the playlist, errors and metadata. Calls are made on the UI thread; each updates what is
// read at once (isPlaying is true as play() returns with media loaded) and the engine is brought
// to it after (a storm of calls costs a few of the engine's, the latest wins). Its properties are
// observed (as mutableStateOf's). Copies share it; dispose lets its session go.
class MediaPlaybackState {
public:
    explicit MediaPlaybackState(AudioMode audioMode = {}, CacheConfig cacheConfig = {}, bool audioOnly = false);

    bool hasMedia() const;
    bool isPlaying() const;
    bool isLoading() const;  // opening, or waiting for the network
    std::optional<VideoPlayerError> error() const;
    double currentTime() const;  // s
    double duration() const;     // s (0: not known, a live stream)
    VideoMetadata metadata() const;
    int videoWidth() const;  // as shown; 0 without a picture
    int videoHeight() const;
    float sliderPos() const;  // 0..1000
    void setSliderPos(float value) const;
    bool userDragging() const;
    void setUserDragging(bool value) const;
    RepeatMode repeatMode() const;
    void setRepeatMode(RepeatMode mode) const;
    bool loop() const;  // repeatMode == ONE
    void setLoop(bool value) const;
    std::vector<MediaItem> playlist() const;
    int currentIndex() const;  // in playlist; -1 with none
    bool shuffle() const;
    void setShuffle(bool value) const;
    std::vector<MediaTrack> tracks() const;
    std::vector<std::string> cues() const;
    void selectTrack(const MediaTrack& track) const;
    void clearTrackSelection(TrackType type) const;
    bool hasNext() const;
    std::function<void(int)> onItemChanged() const;
    void setOnItemChanged(std::function<void(int)> callback) const;
    std::function<void(TimedMetadata)> onTimedMetadata() const;
    void setOnTimedMetadata(std::function<void(TimedMetadata)> callback) const;
    float volume() const;  // 0..1
    void setVolume(float value) const;
    float playbackSpeed() const;  // MIN_PLAYBACK_SPEED..MAX_PLAYBACK_SPEED
    void setPlaybackSpeed(float value) const;
    bool preservesPitch() const;  // a speed other than 1 keeps the pitch (the default), or shifts it
    void setPreservesPitch(bool value) const;
    bool skipSilence() const;
    void setSkipSilence(bool value) const;
    float loudnessGainDb() const;  // 0..MAX_LOUDNESS_GAIN_DB
    void setLoudnessGainDb(float value) const;
    std::vector<EqualizerBand> equalizer() const;
    void setEqualizer(std::vector<EqualizerBand> bands) const;
    std::optional<float> outputLevelDb() const;  // the output's RMS level after the effects, dBFS
    SeekMode seekMode() const;
    void setSeekMode(SeekMode mode) const;
    std::string positionText() const;
    std::string durationText() const;
    std::function<void()> onPlaybackEnded() const;
    void setOnPlaybackEnded(std::function<void()> callback) const;
    std::function<void()> onRestart() const;
    void setOnRestart(std::function<void()> callback) const;
    std::function<void(VideoPlayerError)> onError() const;
    void setOnError(std::function<void(VideoPlayerError)> callback) const;
    int64_t positionMs() const;
    bool isLive() const;
    PlaybackStats stats() const;  // a snapshot (not observed: poll it)
    int64_t seekableStartMs() const;  // a live stream's window (its DVR); 0 otherwise
    int64_t seekableEndMs() const;
    int64_t durationMs() const;

    // The media: a path, a file:// or http(s) URL; with headers sent with its every request; a
    // playlist (each item after the one before, the next prepared ahead); a picked file; one of
    // the app's assets.
    void openUri(std::string uri, InitialPlayerState initializeplayerState = InitialPlayerState::PLAY) const;
    void openUri(std::string uri, std::map<std::string, std::string> headers, InitialPlayerState initializeplayerState = InitialPlayerState::PLAY) const;
    void setPlaylist(std::vector<MediaItem> items, int startIndex = 0, InitialPlayerState initializeplayerState = InitialPlayerState::PLAY) const;
    void openFile(const PlatformFile& file, InitialPlayerState initializeplayerState = InitialPlayerState::PLAY) const;
    void openAsset(std::string fileName, InitialPlayerState initializeplayerState = InitialPlayerState::PLAY) const;
    template <class... A>
        requires(detail::anyNamedArgument<A...>)
    void openUri(A&&... args) const;
    template <class... A>
        requires(detail::anyNamedArgument<A...>)
    void setPlaylist(A&&... args) const;
    void next() const;
    void previous() const;  // the item before within its first 3 s, else this one's start
    void skipTo(int index) const;

    void play() const;   // from the start once it ended
    void pause() const;  // the position then the frame shown's
    void stop() const;   // paused at the start, the media kept
    void seekTo(float value) const;  // 0..1000 of the duration (a live stream's window)
    void seekToMillis(int64_t positionMs) const;
    void seekStart(float value) const;  // a drag: the slider only, until seekFinished
    void seekFinished() const;
    void restart() const;
    void clearError() const;
    void clearCache() const;
    void dispose() const;

    friend bool operator==(const MediaPlaybackState& a, const MediaPlaybackState& b) { return a.data_ == b.data_; }
    std::shared_ptr<detail::MediaPlaybackData> data_;
};

// A playback of its own (Nucleus's createMediaPlaybackState); audioOnly: the sound of any media,
// its picture not decoded.
MediaPlaybackState createMediaPlaybackState(AudioMode audioMode = {}, CacheConfig cacheConfig = {}, bool audioOnly = false);
template <class... A>
    requires(detail::anyNamedArgument<A...>)
MediaPlaybackState createMediaPlaybackState(A&&... args) {
    namespace n = detail::names;
    using P = detail::Params<n::AudioMode, n::CacheConfig, n::AudioOnly>;
    static_assert(P::check<A...>());
    return createMediaPlaybackState(P::template get<n::AudioMode>(AudioMode{}, args...), P::template get<n::CacheConfig>(CacheConfig{}, args...),
                                    P::template get<n::AudioOnly>(false, args...));
}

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

template <class... A>
    requires(detail::anyNamedArgument<A...>)
MediaItem::MediaItem(A&&... args) {
    namespace n = detail::names;
    using P = detail::Params<n::Uri, n::Title, n::Artist, n::ArtworkUri, n::Headers>;
    static_assert(P::template check<A...>());
    uri = std::string(P::template arg<n::Uri>(args...));
    if constexpr (P::template given<n::Title, A...>()) title = std::string(P::template arg<n::Title>(args...));
    if constexpr (P::template given<n::Artist, A...>()) artist = std::string(P::template arg<n::Artist>(args...));
    if constexpr (P::template given<n::ArtworkUri, A...>()) artworkUri = std::string(P::template arg<n::ArtworkUri>(args...));
    if constexpr (P::template given<n::Headers, A...>()) headers = P::template arg<n::Headers>(args...);
}
template <class... A>
    requires(detail::anyNamedArgument<A...>)
MediaTrack::MediaTrack(A&&... args) {
    namespace n = detail::names;
    using P = detail::Params<n::Id, n::Type, n::Label, n::Language, n::Width, n::Height, n::Bitrate, n::Selected>;
    static_assert(P::template check<A...>());
    id = std::string(P::template arg<n::Id>(args...));
    type = P::template arg<n::Type>(args...);
    if constexpr (P::template given<n::Label, A...>()) label = std::string(P::template arg<n::Label>(args...));
    if constexpr (P::template given<n::Language, A...>()) language = std::string(P::template arg<n::Language>(args...));
    width = P::template get<n::Width>(0, args...);
    height = P::template get<n::Height>(0, args...);
    bitrate = P::template get<n::Bitrate>(0, args...);
    selected = P::template get<n::Selected>(false, args...);
}
template <class... A>
    requires(detail::anyNamedArgument<A...>)
void MediaPlaybackState::openUri(A&&... args) const {
    namespace n = detail::names;
    using P = detail::Params<n::Uri, n::Headers, n::InitializeplayerState>;
    static_assert(P::template check<A...>());
    InitialPlayerState initial = P::template get<n::InitializeplayerState>(InitialPlayerState::PLAY, args...);
    if constexpr (P::template given<n::Headers, A...>())
        openUri(std::string(P::template arg<n::Uri>(args...)), std::map<std::string, std::string>(P::template arg<n::Headers>(args...)), initial);
    else
        openUri(std::string(P::template arg<n::Uri>(args...)), initial);
}
template <class... A>
    requires(detail::anyNamedArgument<A...>)
void MediaPlaybackState::setPlaylist(A&&... args) const {
    namespace n = detail::names;
    using P = detail::Params<n::Items, n::StartIndex, n::InitializeplayerState>;
    static_assert(P::template check<A...>());
    setPlaylist(std::vector<MediaItem>(P::template arg<n::Items>(args...)), P::template get<n::StartIndex>(0, args...),
                P::template get<n::InitializeplayerState>(InitialPlayerState::PLAY, args...));
}

} // namespace kompoz
