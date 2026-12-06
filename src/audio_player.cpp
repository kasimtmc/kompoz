// AudioPlayer (audio_player.hpp): Nucleus's, every call its sound-only playback's.

#include <kompoz/audio_player.hpp>

#include <algorithm>

namespace kompoz {

AudioPlayer::AudioPlayer(AudioMode audioMode, CacheConfig cacheConfig) : playback_(createMediaPlaybackState(audioMode, cacheConfig, true)) {}

MediaPlaybackState AudioPlayer::playback() const { return playback_; }

AudioPlayerState AudioPlayer::state() const {
    if (playback_.isLoading()) return AudioPlayerState::BUFFERING;
    if (playback_.isPlaying()) return AudioPlayerState::PLAYING;
    if (playback_.hasMedia()) return AudioPlayerState::PAUSED;
    return AudioPlayerState::IDLE;
}
bool AudioPlayer::isPlaying() const { return playback_.isPlaying(); }
int64_t AudioPlayer::positionMs() const { return playback_.positionMs(); }
int64_t AudioPlayer::durationMs() const { return playback_.durationMs(); }
std::optional<VideoPlayerError> AudioPlayer::error() const { return playback_.error(); }
float AudioPlayer::volume() const { return playback_.volume(); }
float AudioPlayer::rate() const { return playback_.playbackSpeed(); }
bool AudioPlayer::loop() const { return playback_.loop(); }
void AudioPlayer::setLoop(bool value) const { playback_.setLoop(value); }

void AudioPlayer::play(const std::string& url, bool loop) const {
    // (opened first: loading as the loop is set, no state of the source before shown in between)
    playback_.openUri(url, InitialPlayerState::PLAY);
    playback_.setLoop(loop);
}
void AudioPlayer::play(std::vector<MediaItem> items, int startIndex) const { playback_.setPlaylist(std::move(items), startIndex, InitialPlayerState::PLAY); }
void AudioPlayer::play() const { playback_.play(); }
void AudioPlayer::pause() const { playback_.pause(); }
void AudioPlayer::stop() const { playback_.stop(); }
void AudioPlayer::seekTo(int64_t timeMs) const { playback_.seekToMillis(timeMs); }
void AudioPlayer::setVolume(float volume) const { playback_.setVolume(std::clamp(volume, 0.f, 1.f)); }
void AudioPlayer::setRate(float rate) const { playback_.setPlaybackSpeed(std::clamp(rate, 0.25f, 2.f)); }

std::vector<MediaItem> AudioPlayer::playlist() const { return playback_.playlist(); }
int AudioPlayer::currentIndex() const { return playback_.currentIndex(); }
RepeatMode AudioPlayer::repeatMode() const { return playback_.repeatMode(); }
void AudioPlayer::setRepeatMode(RepeatMode mode) const { playback_.setRepeatMode(mode); }
bool AudioPlayer::shuffle() const { return playback_.shuffle(); }
void AudioPlayer::setShuffle(bool value) const { playback_.setShuffle(value); }
std::function<void(int)> AudioPlayer::onItemChanged() const { return playback_.onItemChanged(); }
void AudioPlayer::setOnItemChanged(std::function<void(int)> callback) const { playback_.setOnItemChanged(std::move(callback)); }
void AudioPlayer::next() const { playback_.next(); }
void AudioPlayer::previous() const { playback_.previous(); }
void AudioPlayer::skipTo(int index) const { playback_.skipTo(index); }
bool AudioPlayer::isLive() const { return playback_.isLive(); }
std::vector<MediaTrack> AudioPlayer::tracks() const { return playback_.tracks(); }
void AudioPlayer::selectTrack(const MediaTrack& track) const { playback_.selectTrack(track); }

std::optional<int64_t> AudioPlayer::currentPosition() const {
    if (!playback_.hasMedia()) return std::nullopt;
    return playback_.positionMs();
}
std::optional<int64_t> AudioPlayer::currentDuration() const {
    int64_t d = playback_.durationMs();
    if (!playback_.hasMedia() || d <= 0) return std::nullopt;
    return d;
}
AudioPlayerState AudioPlayer::currentPlayerState() const { return state(); }
float AudioPlayer::currentVolume() const { return volume(); }

void AudioPlayer::setOnErrorListener(ErrorListener listener) const {
    if (!listener) return playback_.setOnError({});
    playback_.setOnError([listener = std::move(listener)](VideoPlayerError e) { listener(e.message()); });
}
void AudioPlayer::release() const { playback_.dispose(); }

ComposeAudioPlayerLiveState rememberAudioPlayerLiveState(AudioMode audioMode, CacheConfig cacheConfig, CallSite site) {
    KompozableScope scope(site);
    AudioPlayer player = remember(audioMode, cacheConfig, [&] { return AudioPlayer(audioMode, cacheConfig); });
    DisposableEffect(player, [player]() -> std::function<void()> { return [player] { player.release(); }; });
    return {player, player.state(), player.volume(), player.positionMs(), player.durationMs()};
}

} // namespace kompoz
