#pragma once

// Sound only (Nucleus's audio-player): AudioPlayer plays audio with the platform's own decoders (the
// same engines as the video player's: GStreamer, Media Foundation, AVFoundation, Media3, the
// browser), on a MediaPlaybackState made sound-only, so it opens the same sources and behaves as the
// video player does. MP3, AAC (M4A), WAV and FLAC play everywhere.
//
//   val player = AudioPlayer()
//   player.play("https://example.com/track.mp3")
//   ...
//   player.release()
//
//   val live = rememberAudioPlayerLiveState()  // released as it leaves the composition
//   Text("${live.position} / ${live.duration}")

#include "media_playback.hpp"
#include "named.hpp"
#include "runtime.hpp"

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace kompoz {

// What an AudioPlayer is doing (Nucleus's AudioPlayerState): playing; media loaded and standing
// still (paused, stopped, at its end); opening or waiting for data; no media (never opened, failed,
// released).
enum class AudioPlayerState { PLAYING, PAUSED, BUFFERING, IDLE };

// An AudioPlayer's failures (Nucleus's ErrorListener: onError(message)).
using ErrorListener = std::function<void(std::optional<std::string> message)>;

// Nucleus's AudioPlayer. Its reads (state, positionMs, durationMs, ...) are observed (as
// mutableStateOf's); calls are made on the UI thread. Copies share it.
class AudioPlayer {
public:
    explicit AudioPlayer(AudioMode audioMode = {}, CacheConfig cacheConfig = {});
    // AudioPlayer(audioMode = AudioMode(...))
    template <class... A>
        requires(sizeof...(A) > 0 && detail::anyNamedArgument<A...>)
    explicit AudioPlayer(A&&... args);

    MediaPlaybackState playback() const;  // the playback it drives

    AudioPlayerState state() const;
    bool isPlaying() const;
    int64_t positionMs() const;  // 0 without media
    int64_t durationMs() const;  // 0 without media, or unknown (a live stream)
    std::optional<VideoPlayerError> error() const;  // the last failure, until the next play of a URL
    float volume() const;  // 0..1
    float rate() const;    // 0.25..2
    bool loop() const;     // restarting at its end
    void setLoop(bool value) const;

    // Opens `url` (http(s), a path, a file: URI) and plays it from the start; `loop`: restarting at
    // its end until stop or the next play of a URL.
    void play(const std::string& url, bool loop = false) const;
    // Plays `items` from `startIndex`, each after the one before (the next prepared ahead).
    void play(std::vector<MediaItem> items, int startIndex = 0) const;
    void play() const;  // resumes (from the start once it ended)
    void pause() const;
    void stop() const;  // paused at the start
    void seekTo(int64_t timeMs) const;  // clamped to the duration
    void setVolume(float volume) const;  // clamped to 0..1; not the system's volume
    void setRate(float rate) const;      // clamped to 0.25..2

    std::vector<MediaItem> playlist() const;
    int currentIndex() const;  // -1 with none
    RepeatMode repeatMode() const;
    void setRepeatMode(RepeatMode mode) const;
    bool shuffle() const;
    void setShuffle(bool value) const;
    std::function<void(int)> onItemChanged() const;
    void setOnItemChanged(std::function<void(int)> callback) const;
    void next() const;
    void previous() const;  // the item before in an item's first seconds, its start after them
    void skipTo(int index) const;
    bool isLive() const;
    std::vector<MediaTrack> tracks() const;
    void selectTrack(const MediaTrack& track) const;  // a sound track (a language) of the media

    std::optional<int64_t> currentPosition() const;  // null without media
    std::optional<int64_t> currentDuration() const;  // null without media or unknown
    AudioPlayerState currentPlayerState() const;
    float currentVolume() const;
    // Every failure from now on; none: no longer told.
    void setOnErrorListener(ErrorListener listener) const;
    void release() const;  // lets its engine go; not used after

    friend bool operator==(const AudioPlayer& a, const AudioPlayer& b) { return a.playback_ == b.playback_; }

private:
    MediaPlaybackState playback_;
};

template <class... A>
    requires(sizeof...(A) > 0 && detail::anyNamedArgument<A...>)
AudioPlayer::AudioPlayer(A&&... args)
    : AudioPlayer(detail::Params<detail::names::AudioMode, detail::names::CacheConfig>::template get<detail::names::AudioMode>(AudioMode{}, args...),
                  detail::Params<detail::names::AudioMode, detail::names::CacheConfig>::template get<detail::names::CacheConfig>(CacheConfig{}, args...)) {
    static_assert(detail::Params<detail::names::AudioMode, detail::names::CacheConfig>::template check<A...>());
}

// A snapshot of an AudioPlayer for display (Nucleus's ComposeAudioPlayerLiveState).
struct ComposeAudioPlayerLiveState {
    AudioPlayer player;
    AudioPlayerState state = AudioPlayerState::IDLE;
    float volume = 1;
    int64_t position = 0, duration = 0;
};

// An AudioPlayer made and remembered, released as the caller leaves the composition, and its state
// read: the caller recomposes as it plays (Nucleus's rememberAudioPlayerLiveState).
ComposeAudioPlayerLiveState rememberAudioPlayerLiveState(AudioMode audioMode = {}, CacheConfig cacheConfig = {}, CallSite site = CallSite::current());
template <class... A>
    requires(detail::anyNamedArgument<A...>)
ComposeAudioPlayerLiveState rememberAudioPlayerLiveState(A&&... args) {
    namespace n = detail::names;
    using P = detail::Params<n::AudioMode, n::CacheConfig>;
    static_assert(P::template check<A...>());
    return rememberAudioPlayerLiveState(P::template get<n::AudioMode>(AudioMode{}, args...), P::template get<n::CacheConfig>(CacheConfig{}, args...));
}

} // namespace kompoz
