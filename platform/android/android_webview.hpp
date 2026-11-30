#pragma once

// WebView's engine on Android (android_webview.cpp, dev.kompoz.KompozWebView): set as the
// platform starts, with the activity the pages' views go in.

namespace kompoz::android_webview {
void init(void* env, void* activity);  // (a JNIEnv*, the KompozActivity)
}
