#pragma once

#include "runtime.hpp"

#include <cstdint>
#include <functional>
#include <optional>
#include <string>

namespace kompoz {

// A window shown as a tray icon's popup (Window's popup, as the panels' own applets are): no title
// bar, above the other windows, placed next to `anchor` (screen coordinates as the platform has
// them: Tray's onAction gives them; none: where the platform puts it), its onCloseRequest called as
// it loses the keyboard's focus (a click elsewhere) or Escape goes unused in it. Wayland: a layer
// surface (wlr-layer-shell; a plain window where the compositor has none); X11, Windows: an
// undecorated window kept on top, out of the taskbar. Elsewhere a plain window.
struct WindowPopup {
    std::optional<IntOffset> anchor;
    // false: losing the keyboard's focus doesn't close it (as Compose's PopupProperties'
    // dismissOnClickOutside), so a click in another window, as a file dragged from a file manager
    // to it begins, leaves it open; the app closes it (its tray icon clicked again, Escape).
    bool dismissOnFocusLoss = true;
    // The keyboard's focus taken as the pointer comes over it, not only as it is clicked (a panel's
    // shortcuts, Ctrl+V, without a click). Wayland's layer surface: its keyboard interactivity
    // exclusive while the pointer is on it, on demand again as it leaves; X11: the input focus set
    // at the pointer's entering; Windows: made the foreground window; macOS: the key window, the
    // app activated. A plain window on Wayland (no layer-shell) can't take it: the compositor gives
    // it as it is clicked.
    bool focusOnHover = false;
    bool operator==(const WindowPopup&) const = default;
};

// How a window is on the screen (Compose Desktop's WindowPlacement): at its own size and place,
// maximized (filling the screen's work area, with the window manager's frame), or fullscreen
// (filling the screen, nothing else over it).
enum class WindowPlacement { Floating, Maximized, Fullscreen };

// Which GPU draws, on a computer with two (a laptop's integrated one and a discrete one), as Compose
// Desktop's Skiko has it (skiko.directx.gpu.priority). Auto: the one the screen is on where the
// platform tells (Linux), else the integrated one; Integrated: the integrated one; Discrete: the
// discrete one, else the integrated one. On Linux, unless Discrete, an NVIDIA GPU the screen isn't on
// (Optimus) has its Vulkan driver left unloaded: loaded, it wakes the sleeping GPU as the app starts
// and again as it ends (some 2 s each). KOMPOZ_GPU_PRIORITY=auto|integrated|discrete overrides it,
// KOMPOZ_GPU_DEVICE=<part of a name> both. Desktops only.
enum class GpuPriority { Auto, Integrated, Discrete };

struct Application {
    std::string title = "Kompoz";
    int width = 480, height = 800;  // initial window size in dp (desktop only)
    Content content;
    std::string fontPath, boldFontPath, mediumFontPath;  // optional; otherwise bundled/system fonts are used
    // Images AsyncImage downloaded are kept in the app's cache directory up to this size (the
    // least recently used go first), for the next time and the next run; 0: not kept. Not on
    // the web, where the browser caches.
    uint64_t imageDiskCacheBytes = uint64_t(64) << 20;
    // The user closing the app's window (its title bar's ×, Alt+F4): none, the app ends; else this,
    // which may hide the window instead (setAppWindowVisible(false), a Tray to show it again) or end
    // it (exitApplication). A signal (Ctrl+C, SIGTERM) ends the app either way. Desktops only.
    std::function<void()> onCloseRequest;
    // The window opened as a popup (WindowPopup): Window's popup, for which the app core sets it.
    std::optional<WindowPopup> popup;
    // Its window without the system's frame and title bar (Compose Desktop's undecorated): the app
    // draws all of it. A popup is.
    bool undecorated = false;
    // Its window see-through where the app draws nothing, or draws with alpha (Compose Desktop's
    // transparent): content of its own shape (a Surface with rounded corners) shows the desktop
    // around it. Undecorated windows only (a popup is). Wayland: an alpha surface; X11: a 32-bit
    // visual (with a compositing window manager); macOS: a clear window; Windows: an alpha
    // swapchain where the GPU's has one, else Windows 11's rounded corners. Where none of these can
    // be had, the window is opaque.
    bool transparent = false;
    GpuPriority gpuPriority = GpuPriority::Auto;  // (GpuPriority)
};

// Implemented by the application. The platform backend owns the real entry point
// (main on the desktops and the web, the activity's native methods on Android) and calls this once.
Application createApplication(int argc, char** argv);

} // namespace kompoz
