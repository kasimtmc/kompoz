#pragma once

// The video player's engine on macOS (video_av.mm): AVFoundation's AVPlayer, set as the platform
// starts (on the main thread).

namespace kompoz::video_av {
void init();
}
