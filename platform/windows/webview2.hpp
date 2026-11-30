#pragma once

// WebView's engine on Windows (webview2.cpp): Microsoft Edge WebView2, its pages hosted in a
// visual (WebView2's visual hosting) captured with Windows.Graphics.Capture into the image Kompoz
// draws; the mouse sent to it, the keyboard and the input method its own through the focus.

#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

namespace kompoz::webview2 {

// Sets WebView's engine and cookie store when WebView2 can show pages here: its loader
// (WebView2Loader.dll) beside the program and its runtime installed (else a WebView says pages
// can't be shown). On the UI thread, once.
void init();
// The window being composed: the next WebViews' pages go in it (their keyboard focus, popups and
// input method windows are its).
void setWindow(HWND window);

} // namespace kompoz::webview2
