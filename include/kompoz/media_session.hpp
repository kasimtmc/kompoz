#pragma once

// The system's media controls (Nucleus's media-session): a player shown where the system shows what
// plays (Android's notification and lock screen, Linux's MPRIS, Windows' media overlay, macOS' Now
// Playing, the browser's media hub), the media keys and a headset's buttons sent back to it.
//
//   val playback = createMediaPlaybackState()
//   MediaSessionEffect(playback)  // while in the composition
//
//   val binding = MediaSessionBinding(playback)  // or for as long as wanted
//   binding.close()
//
// Linux: MPRIS (org.mpris.MediaPlayer2.<app>) on the session bus. Windows: the System Media
// Transport Controls of the app's window. macOS: MPNowPlayingInfoCenter and MPRemoteCommandCenter.
// Android: a Media3 MediaSession (its notification and playback in the background need the app's
// KompozPlaybackService declared). The web: navigator.mediaSession.

#include "media_playback.hpp"
#include "runtime.hpp"

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <variant>

namespace kompoz {

// What the system's media controls show (Nucleus's SessionState): the item playing and where it
// stands.
struct SessionState {
    std::optional<std::string> title, artist, artworkUri;
    bool playing = false;
    int64_t positionMs = 0, durationMs = 0;
    bool hasNext = false, hasPrevious = false;
    friend bool operator==(const SessionState&, const SessionState&) = default;
};

// A command from the system's media controls (media keys, the notification, the lock screen, a
// headset): Nucleus's sealed SessionCommand.
struct SessionCommand {
    struct Play {
        friend bool operator==(const Play&, const Play&) = default;
    };
    struct Pause {
        friend bool operator==(const Pause&, const Pause&) = default;
    };
    struct Toggle {  // play or pause, whichever it isn't doing
        friend bool operator==(const Toggle&, const Toggle&) = default;
    };
    struct Stop {  // paused at the start
        friend bool operator==(const Stop&, const Stop&) = default;
    };
    struct Next {
        friend bool operator==(const Next&, const Next&) = default;
    };
    struct Previous {  // the item before, or this one's start
        friend bool operator==(const Previous&, const Previous&) = default;
    };
    struct SeekTo {
        int64_t positionMs = 0;
        friend bool operator==(const SeekTo&, const SeekTo&) = default;
    };
    struct SeekBy {  // from where it stands (negative: back)
        int64_t offsetMs = 0;
        friend bool operator==(const SeekBy&, const SeekBy&) = default;
    };
    std::variant<Play, Pause, Toggle, Stop, Next, Previous, SeekTo, SeekBy> kompoz_value;  // (a sealed class's: `is SessionCommand.SeekTo`)
    SessionCommand(Play c) : kompoz_value(c) {}
    SessionCommand(Pause c) : kompoz_value(c) {}
    SessionCommand(Toggle c) : kompoz_value(c) {}
    SessionCommand(Stop c) : kompoz_value(c) {}
    SessionCommand(Next c) : kompoz_value(c) {}
    SessionCommand(Previous c) : kompoz_value(c) {}
    SessionCommand(SeekTo c) : kompoz_value(c) {}
    SessionCommand(SeekBy c) : kompoz_value(c) {}
    friend bool operator==(const SessionCommand&, const SessionCommand&) = default;
};

// The system's media session of one player (Nucleus's PlatformMediaSession): shows a SessionState,
// sends SessionCommands (from any thread: the binding takes them to the UI thread).
class PlatformMediaSession {
public:
    virtual ~PlatformMediaSession() = default;
    virtual void update(const SessionState& state) = 0;  // on every change
    virtual void start(std::function<void(SessionCommand)> onCommand) = 0;
    virtual void release() = 0;  // nothing is sent after it
};

// The platform's (one per app where the system has a single one; a silent one where there is none).
std::shared_ptr<PlatformMediaSession> platformMediaSession();

namespace detail {
struct MediaSessionBindingData;
// The platform's session maker (set by the platform layer as it starts; a test's own).
void setPlatformMediaSessionFactory(std::function<std::shared_ptr<PlatformMediaSession>()> factory);
// What the controls show of a player: its item's title (else the media's, else the URI's last
// part), artist and artwork, whether it plays, its position in whole seconds (the system's controls
// count on between updates), its duration, whether there is an item after and before.
SessionState sessionStateOf(const MediaPlaybackState& playback);
} // namespace detail

// Binds a player to the system's media controls until close() (Nucleus's MediaSessionBinding): what
// it plays and where it stands shown there (followed as its states change), their commands carried
// out on it. Copies share it.
class MediaSessionBinding {
public:
    explicit MediaSessionBinding(MediaPlaybackState playback, std::shared_ptr<PlatformMediaSession> session = platformMediaSession());
    void close() const;  // no longer shown nor heard (idempotent)

private:
    std::shared_ptr<detail::MediaSessionBindingData> data_;
};

namespace detail {
void MediaSessionEffect(const MediaPlaybackState& playback, CallSite site = CallSite::current());
struct MediaSessionEffectImpl {
    static void call(CallSite site, const MediaPlaybackState& playback) { MediaSessionEffect(playback, site); }
};
} // namespace detail
// The player shown in the system's media controls while this is in the composition.
inline constexpr Composable<detail::MediaSessionEffectImpl> MediaSessionEffect;

} // namespace kompoz
