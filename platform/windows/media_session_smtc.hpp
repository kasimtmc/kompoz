#pragma once

// The system's media controls on Windows (media_session.hpp's PlatformMediaSession): the System Media
// Transport Controls (the volume overlay's media flyout, the lock screen, the media keys) of a hidden
// window of each session's own, set as the platform starts.

namespace kompoz {
class PlatformMediaSession;
}

namespace kompoz::smtc {
void init();
// A session's hidden window (an HWND: no windows.h here, Kompoz's headers before it), whose controls
// it shows (the platform tests read them back); null if it isn't one of these.
void* windowOf(const PlatformMediaSession& session);
}
