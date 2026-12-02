#pragma once

// The video player's engine on Android (android_video.cpp, dev.kompoz.KompozVideoPlayer: Media3's
// ExoPlayer, where the app is built with it) and picture-in-picture (KompozActivity's): set as the
// platform starts, with the activity.

namespace kompoz::android_video {
void init(void* env, void* activity);  // (a JNIEnv*, the KompozActivity)
}
