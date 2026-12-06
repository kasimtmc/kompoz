#pragma once

// The system's media controls on Linux (media_session.hpp's PlatformMediaSession): MPRIS 2.2 on the
// session bus, as org.mpris.MediaPlayer2.<app>.instance<pid>_<n> (one name a session: the desktop's
// controls list each), served from a thread of its own over libdbus (loaded as it is needed).

#include <kompoz/media_session.hpp>

#include <memory>
#include <string>

namespace kompoz::platform {

// A session shown as `identity` (the app's name); none where there is no libdbus.
std::shared_ptr<PlatformMediaSession> mprisSession(const std::string& identity);

} // namespace kompoz::platform
