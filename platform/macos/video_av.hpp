#pragma once

// The video player's engine on macOS (video_av.mm): AVFoundation's AVPlayer, set as the platform
// starts (on the main thread).

#include <memory>

namespace kompoz::platform {
class AudioEffects;
}

namespace kompoz::video_av {
void init();
}

#ifdef __OBJC__
#import <AVFoundation/AVFoundation.h>
namespace kompoz::video_av {
// The audio effects' audio mix on `track` and `others` (an MTAudioProcessingTap each), as a session's
// item has it; nil when a tap can't be made. (The platform tests run it through an AVAssetReader too.)
AVAudioMix* effectsMix(std::shared_ptr<platform::AudioEffects>& effects, AVAssetTrack* track, NSArray<AVAssetTrack*>* others = nil);
}
#endif
