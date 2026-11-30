#pragma once

// WebView's engine on the web (webview_iframe.cpp): an <iframe> laid on the page over the canvas
// where the composable is, cut to the part of it shown. The browser gives it its own input. What
// the app learns of it and does in it beyond loading (its title and address, scripts, the JS
// bridge, the console, the scroll, its history) is for pages of the app's own origin: the browser
// keeps other origins' documents from the page around them.

namespace kompoz::webiframe {

// Sets WebView's engine and cookie store (the app's own origin's cookies: document.cookie).
void init();

} // namespace kompoz::webiframe
