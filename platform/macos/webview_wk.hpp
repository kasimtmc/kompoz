#pragma once

// WebView's engine on macOS (webview_wk.mm): WebKit's WKWebView, a view of its own laid on the app's
// window where the composable is (cut to the part of it shown), drawing, scrolling and taking the
// mouse, the keyboard and the input method as any Mac app's web view does; Kompoz's own content in
// that window is under it.

namespace kompoz::wkwebview {

// Sets WebView's engine and cookie store. On the main thread, once.
void init();
// The view of the window being composed (an NSView*, flipped): the next WebViews' pages go on it.
void setWindow(void* view);

} // namespace kompoz::wkwebview
