# Setup

Build Kompoz, add it to your own CMake project, and run your app on Linux, Windows, macOS, Android and the web.

## Start here: from nothing to your own app

This part is for you if you have never built Kompoz. It goes slowly, one small step at a time, and two scripts do the work for you. It is for Linux (Arch, Debian, Ubuntu, Fedora and the systems made from them); for Windows, macOS, Android and the web, see [Platforms](#platforms).

What you will do:

1. Open a terminal.
2. Run one command. It asks you some questions, gets everything ready, and shows you Kompoz's showcase app.
3. Run a second command. It makes your own app and opens it.
4. Change your app, and see the change.

### Step 1: open a terminal

A terminal is a window where you type commands instead of clicking. Press **Ctrl+Alt+T**, or look for "Terminal" in your applications. A window with a blinking cursor opens: that's it.

### Step 2: run the installer

Copy this line, paste it into the terminal (**Ctrl+Shift+V**) and press **Enter**:

```bash
bash <(curl -fsSL https://raw.githubusercontent.com/kasimtmc/kompoz/main/scripts/kompoz-install-en.sh)
```

It fetches Kompoz's installer from GitHub and starts it. (If the terminal says `curl: command not found`, install curl first: `sudo apt install curl` on Debian and Ubuntu, `sudo dnf install curl` on Fedora, `sudo pacman -S curl` on Arch. If you already have Kompoz's folder, run `scripts/kompoz-install-en.sh` in it instead.)

The installer asks questions, one at a time. Answer with a number or with `y` (yes) or `n` (no), then press **Enter**. Pressing only **Enter** means no. Nothing is changed before you say yes. If you are not sure, answer like this:

| The installer asks | You answer | What it means |
|---|---|---|
| Compiler | `1`, then `auto` | A compiler turns code into a program you can open. GCC, from your system, is a good one. |
| Confirm compiler selection? | `y` | |
| Target | `1` | Linux desktop: apps that open windows on this computer. |
| Install HarfBuzz? | `y` | Text looks right in every language. |
| Linux backend | `3` | Both Wayland and X11: your apps open in any kind of desktop session. |
| libcurl, libwebp, libturbojpeg, D-Bus | `y` to each | Pictures from the internet, WebP and JPEG pictures, and your desktop's colors and dark mode. |
| Install GStreamer? | `y` | Videos play in your apps. |
| Proceed with installation? | `y` | Now it installs the packages. It asks for your password (that's `sudo`): type it and press **Enter**. You don't see it as you type: that's normal. |
| Download Kompoz from GitHub now? | `y`, then **Enter** | Kompoz is put in a folder named `kompoz` in your home folder. |
| Build Kompoz and its showcase now? | `y` | This takes a few minutes. Lots of text goes by: that's normal. |
| Open the showcase now? | `y` | A window opens: Kompoz's showcase, with every component Kompoz has. Look around, then close it to go on. |
| Install Kompoz for your own projects? | `y`, then **Enter** | Kompoz is put in `~/.local`, where your own apps will find it. |

You have just built and opened your first Kompoz app.

If something goes wrong, the installer stops and says which step failed; the lines above that say why (often a missing package). Fix it and run the same command again: it uses what is already there.

### Step 3: make your own app

Run the second script, from the folder where you want your app (your home folder is fine):

```bash
~/kompoz/scripts/kompoz-new-en.sh
```

It asks for your app's name (just **Enter**: `myapp`) and its folder (just **Enter**: `myapp` here). It makes the folder with three files, builds the app and offers to open it: a window with a number and an **Add** button. Each click adds one.

The three files:

- `main.cpp` is your app. It is written like Kotlin with Jetpack Compose: `Counter` is a screen, `Text` shows text, `Button` is a button. `createApplication` is where the app starts.
- `CMakeLists.txt` is the recipe: which files make the app, and that it uses Kompoz.
- `.gitignore` keeps the built files out of git, if you keep your app in git.

### Step 4: change your app

Open `myapp/main.cpp` in any text editor. Change `Text("Add")` to `Text("Add one")` and save the file. Then build it and open it again:

```bash
cd ~/myapp
cmake --build build && ./build/myapp
```

The button now says **Add one**. That is all there is to it: change `main.cpp`, build, open. The [Tutorial](tutorial.md) shows what to write next, step by step. For an editor that understands the Kotlin in your `.cpp` files (VS Code, CLion, Android Studio, Kate), see [Tools](tools.md).

### What the two scripts did

The same, by hand, for when you want to know or do it yourself:

1. **The packages:** a compiler, CMake and the libraries in [Requirements](#requirements), from your system's package manager.
2. **Kompoz:** `git clone https://github.com/kasimtmc/kompoz.git ~/kompoz`
3. **Building it and its showcase:**
   ```bash
   cmake -S ~/kompoz -B ~/kompoz/build -DCMAKE_BUILD_TYPE=Release -DKOMPOZ_BUILD_TESTS=OFF
   cmake --build ~/kompoz/build --target showcase -j 4
   ~/kompoz/build/showcase
   ```
4. **Installing it:** `cmake --install ~/kompoz/build --prefix ~/.local`. Your projects find it with `find_package(kompoz)`; kompozc goes into `~/.local/bin`.
5. **Remembering the choices:** where Kompoz is installed and which compiler built it, in `~/.config/kompoz/setup.env`, for `kompoz-new-en.sh`. An app is built with the compiler Kompoz was built with.
6. **Your app:** the `CMakeLists.txt` and `main.cpp` of [Use Kompoz in your project](#use-kompoz-in-your-project), built with `cmake -S myapp -B myapp/build` and `cmake --build myapp/build`.

## Requirements

- A C++20 compiler: GCC 13 or newer, or Clang 17 or newer (Kompoz is tested with GCC 16 and Clang 22). GCC 13 crashes on some coroutine lambdas, with an internal compiler error that GCC 14 doesn't have.
- CMake 3.24 or newer.
- For Android and the web, a C++ compiler for the machine that builds as well: Kompoz's compiler, kompozc, runs there (see [below](#kompozc)).
- FreeType and libpng.
- Optional: HarfBuzz for text shaping (Arabic joining, Indic scripts, ligatures, emoji sequences). Without it, text is drawn character by character.
- Optional on Linux: libcurl, libwebp and libturbojpeg (3.0 or later), which `AsyncImage` uses to download images and decode WebP and JPEG. libdbus is loaded at run time, if present, to read the desktop's accent color and its light or dark preference. GStreamer (`gstreamer-1.0`, `gstreamer-app-1.0`, `gstreamer-video-1.0`; `libgstreamer1.0-dev` and `libgstreamer-plugins-base1.0-dev`) for the video player, with the plugins that decode what it plays (`gst-plugins-good`, `gst-libav`).
- On Linux, xkbcommon's headers (`libxkbcommon-dev`; on Arch they come with `libxkbcommon`) with Wayland's (`libwayland-dev`; `wayland`) for Kompoz's own Wayland platform, which a Wayland session runs on, and X11's, XInput 2's, Xcursor's and XRandR's (`libx11-dev`, `libxi-dev`, `libxcursor-dev`, `libxrandr-dev`; `libx11`, `libxi`, `libxcursor`, `libxrandr`) for its X11 platform, which an X11 session runs on; their libraries are loaded at run time. At least one of the two is needed.
- On Linux, Vulkan's headers (`libvulkan-dev`; `vulkan-headers` on Arch and Fedora), for the GPU renderer's Vulkan backend; Vulkan itself is loaded at run time. Without them, `scripts/fetch-deps.sh` downloads them.

On Linux, install these from your distribution's packages: `scripts/kompoz-install-en.sh` (in Turkish, `scripts/kompoz-install-tr.sh`) asks which compiler, targets and options you want, and installs them with pacman, apt or dnf from your configured repositories. For Android, the web and Windows, Kompoz builds FreeType, HarfBuzz, zlib and libpng from source; `scripts/fetch-deps.sh` downloads them (see below).

## Build the framework and the showcase

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
./build/showcase
```

This builds the core library (`kompoz_core`), the platform layer apps run on (`kompoz_app`), kompozc (the compiler that turns the Kotlin code in your `.cpp` files into C++), the showcase app, and the headless tests (`./build/kompoz_tests`, `./build/kompozable_tests`).

Useful options:

| Option | Default | What it does |
|---|---|---|
| `KOMPOZ_BUILD_APP` | `ON` | Build the platform layer apps run on (`kompoz::app`). `OFF` builds only the core and the tests, with no window system. |
| `KOMPOZ_BUILD_EXAMPLES` | `ON` | Build the showcase. |
| `KOMPOZ_BUILD_TESTS` | `ON` (`OFF` on Android, iOS and the web) | Build the headless tests. |
| `KOMPOZ_VENDORED_DEPS` | `ON` on Android, iOS, the web and Windows | Build FreeType, HarfBuzz, zlib and libpng from `third_party/` instead of using the system's. |
| `KOMPOZ_BUILD_COMPILER` | `ON` (`OFF` when cross-compiling) | Build kompozc with Kompoz. Where it's off, `kompozable` builds it for the machine that builds. |
| `KOMPOZC` | empty | A kompozc of yours to use instead (one built from `compiler/`, or an installed one). |

On desktops that have lld, Kompoz links with it unless you chose another linker: about one second instead of GNU ld's twenty-five for the showcase.

## Use Kompoz in your project

Add Kompoz as a subdirectory, a clone or a git submodule, link its platform layer, `kompoz::app`, which brings the program's entry point, and give your target to `kompozable`, so that its composables can be written in Kotlin's syntax.

```cmake
cmake_minimum_required(VERSION 3.24)
project(myapp LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 20)

set(KOMPOZ_BUILD_EXAMPLES OFF)
set(KOMPOZ_BUILD_TESTS OFF)
add_subdirectory(kompoz)        # a clone or a git submodule

add_executable(myapp main.cpp)
target_link_libraries(myapp PRIVATE kompoz::app)
kompozable(myapp)           # its sources through kompozc: @Kompozable functions in Kotlin's syntax
kompoz_copy_assets(myapp)       # the fonts and the licenses next to the binary
```

`kompozable` runs kompozc on the target's sources before the C++ compiler, as Compose's compiler plugin rewrites Kotlin: call it after the target's sources are all added. `kompoz_copy_assets` copies what every app ships, the bundled Noto Sans fonts and the licenses, next to your binary each time it is built.

Or install Kompoz once and find it as a package, on Linux, macOS or Windows. Built with the system's FreeType,
HarfBuzz and libpng, it finds them there again; built with its own (`scripts/fetch-deps.sh`: Windows, or
`-DKOMPOZ_VENDORED_DEPS=ON`), it installs them beside it:

```bash
cmake -S kompoz -B kompoz/build -DCMAKE_BUILD_TYPE=Release -DKOMPOZ_BUILD_EXAMPLES=OFF -DKOMPOZ_BUILD_TESTS=OFF
cmake --build kompoz/build -j
cmake --install kompoz/build --prefix ~/.local
```

```cmake
find_package(kompoz 0.1 REQUIRED)  # -DCMAKE_PREFIX_PATH=~/.local, if that isn't searched already
add_executable(myapp main.cpp)
target_link_libraries(myapp PRIVATE kompoz::app)
kompozable(myapp)
kompoz_copy_assets(myapp)
```

The package installs kompozc with it, and its sources, for an app built for another machine.

With vcpkg or Conan, from a clone of the repository (its overlay port and its recipe build that clone, with the
package manager's FreeType, HarfBuzz and libpng), then `find_package(kompoz)` as above:

```bash
vcpkg install kompoz --overlay-ports=kompoz/packaging/vcpkg/ports
conan create kompoz/packaging/conan --build=missing -s compiler.cppstd=20
```

On Linux and macOS `AsyncImage` decodes JPEG with libjpeg-turbo (2.x or 3.x), WebP with libwebp and downloads with
libcurl (Windows, Android and the web have their own). Each is used when found; `-DKOMPOZ_WITH_JPEG=ON` (or `WEBP`,
`CURL`) requires it, `OFF` leaves it out. vcpkg's features `jpeg`, `webp`, `curl` and Conan's options `with_jpeg`,
`with_webp`, `with_curl` (all on by default) are the same.

Your `main.cpp` has your composables, in Kotlin's syntax, and defines `kompoz::createApplication` instead of `main`:

```kotlin
@Kompozable
fun Counter() {
    var count by remember { mutableStateOf(0) }

    Column(modifier = Modifier.padding(16.dp), verticalArrangement = Arrangement.spacedBy(8.dp)) {
        Text("Count: $count", style = MaterialTheme.typography.titleLarge)
        Button(onClick = { count++ }) { Text("Add") }
    }
}

kompoz::Application kompoz::createApplication(int, char**) {
    return {.title = "Demo", .content = [] { MaterialTheme(lightColorScheme(), [] { Counter(); }); }};
}
```

All of Kompoz is in one header, `#include <kompoz/kompoz.hpp>`, and in the `kompoz` namespace; a file with composables says `using namespace kompoz;` after it, as a Kotlin file imports Compose's packages. [Coming from Compose](coming-from-compose.md) shows what kompozc reads and how it meets the C++ around it.

### kompozc

kompozc runs on the machine that builds. Built for that machine, Kompoz builds it with itself; built for another (Android, the web), `kompozable` builds it on its own from `compiler/`, with this machine's C++ compiler, the first time it is needed. Where there is no such compiler (Android Studio on Windows without Visual Studio's), set `KOMPOZC` to a kompozc built elsewhere from Kompoz's `compiler/` (`cmake -S kompoz/compiler -B build-kompozc && cmake --build build-kompozc`) or installed with Kompoz.

### The Application

`createApplication` gets the command line and returns an `Application`:

| Field | Meaning |
|---|---|
| `title` | The window's title. |
| `width`, `height` | The window's first size in dp, on the desktop. |
| `content` | The composable that fills the window. |
| `fontPath`, `boldFontPath`, `mediumFontPath` | Fonts to use instead of the bundled ones. |
| `imageDiskCacheBytes` | How much of the images `AsyncImage` downloads is kept on disk (64 MB by default; 0 keeps none). |
| `gpuPriority` | Which GPU draws on a computer with two, as Compose Desktop's Skiko has it, on the desktop: `GpuPriority::Auto` (the default) the one the screen is on where Linux tells, else the integrated one; `Integrated` the integrated one; `Discrete` the discrete one, else the integrated one. On Linux, unless `Discrete`, an NVIDIA GPU the screen isn't on (a laptop's Optimus GPU) has its Vulkan driver left unloaded: loaded, it wakes that GPU from its sleep as the app starts and again as it ends, some 2 s each. `KOMPOZ_GPU_PRIORITY` overrides it (see [Tools](tools.md)). |

On the desktop the command line can carry a deep link that the app opens with, such as `./myapp kompoz://item/42` (see [Navigation](navigation.md)).

### More windows

On the desktop an app opens more windows as Compose Desktop does: `Window` opens one while it is composed, and closes it as it leaves the composition. Its content is a composition of its own that sees the app's state and the composition locals where `Window` is called (the theme); the user closing it calls `onCloseRequest`, which decides (usually by no longer composing it).

```kotlin
@Kompozable
fun Phones(apps: List<String>) {
    var shown by remember { mutableStateOf(true) }
    val state = rememberWindowState(size = DpSize(400.dp, 860.dp))
    Button(onClick = { state.toFront() }) { Text("Bring it to the front") }
    if (shown) {
        Window(onCloseRequest = { shown = false }, title = "Messages", state = state) {
            Text("${apps.size} apps")
        }
    }
}
```

`WindowState` holds its size (dp), whether it is minimized and its `placement` (`WindowPlacement.Floating`, `Maximized` or `Fullscreen`; `rememberWindowState(placement = …)`), all set from code (the window follows) and read back as the user changes them (on Linux, Windows and macOS: fullscreen there is the window without its frame covering its monitor on Windows, as Compose Desktop's, and a space of its own on macOS); `toFront()` restores it and brings it to the front with the keyboard's focus. `visible = false` keeps it composed but not shown. Closing the app's window closes them all. On Android and the web, which give an app one window, a `Window` isn't shown. A script reaches one by its title: `@Messages: shot messages.png` (see [Tools](tools.md)).

## Platforms

### Linux

The build above is all it takes. Dark mode and the desktop's accent color come from the XDG desktop portal and follow it as it changes: `isSystemInDarkTheme()` and `dynamicLightColorScheme()` see them. The wallpaper is read from the desktop's settings (KDE Plasma, GNOME, Cinnamon, MATE, Xfce) for `wallpaperLightColorScheme()`. In a Wayland session the compositor decorates the window where it does (KDE Plasma, Sway); where it doesn't (GNOME), Kompoz draws the title bar itself, in the system's colors and with the buttons the desktop lays out, and shadows around the window that resize it.

### Windows

Windows builds are cross-compiled from Linux with MinGW-w64 (on Arch: `pacman -S mingw-w64-gcc`). The dependencies are built from source and linked statically, so the program needs only Windows' own DLLs and runs on Windows 10 and later, on Kompoz's own Win32 platform: aware of each monitor's DPI, its title bar dark with Windows' dark mode.

```bash
scripts/fetch-deps.sh
cmake -S . -B build-windows -DCMAKE_TOOLCHAIN_FILE=cmake/mingw-w64-x86_64.cmake -DCMAKE_BUILD_TYPE=Release
cmake --build build-windows -j
```

Ship the executable with the `fonts/` and `licenses/` folders next to it. The tests also run under Wine: `WINEPATH=/usr/x86_64-w64-mingw32/bin wine build-windows/kompoz_tests.exe`.

Kompoz's GPU renderer on OpenGL ES (`KOMPOZ_GPU=gles`) uses ANGLE where the app has ANGLE's `libEGL.dll` and `libGLESv2.dll` next to it: OpenGL ES over Direct3D 11, the same on every Windows GPU. vcpkg builds them from Google's source (`vcpkg install angle:x64-windows-release`: ship the DLLs of its `bin/`, which add the `zlib1.dll` they use); without them, the GPU driver's own OpenGL ES is used. A Windows computer without a Vulkan driver (a virtual machine, Remote Desktop, a CI runner) has neither of those: ship ANGLE with the app, and it draws with Direct3D 11's WARP on the CPU there.

### Android

You need the Android SDK, NDK 29.0.14206865, the SDK's CMake 4.1.2 (from Android Studio's SDK Manager, or `sdkmanager "ndk;29.0.14206865" "cmake;4.1.2"`) and JDK 17 or newer (Android Studio's bundled JBR will do).

```bash
scripts/fetch-deps.sh
cd examples/showcase/android && ./gradlew installDebug
```

`fetch-deps.sh` downloads FreeType, HarfBuzz, zlib and libpng into `third_party/` at pinned versions and checks their SHA-256 sums. Gradle builds Kompoz's CMake project with the NDK into your app's `libmain.so`, and kompozc for your computer on the way (see [kompozc](#kompozc)).

To make your own app, start from the showcase's `android/` folder: it has only the manifest, a theme and a `MainActivity` that extends Kompoz's `KompozActivity` (which loads `libmain.so`, runs your app on its UI thread and draws each frame on the display's beat). The manifest also declares Kompoz's `dev.kompoz.KompozFiles` activity: file dialogs are shown from it ([Files](resources.md#files)). The fonts go into the APK from Kompoz's `assets/` folder. Its `build.gradle.kts` also adds the video player's engine (`platform/android/java-media3` and Media3's libraries; the manifest's `WAKE_LOCK` and `supportsPictureInPicture` go with it): an app without videos leaves those out ([Video](material.md#video)). On Android, Kompoz supports the soft keyboard with suggestions, edge-to-edge insets, the back gesture and predictive back, the system's dark mode and font size, dynamic color on Android 12+ and TalkBack. When Android creates the activity again in a process that is still running (it was swiped away from the recent apps while a foreground service kept the process), the app starts again in it, as Compose's `setContent` in a new activity: its composition is new, and what the process holds (statics, singletons, what its services run) is kept.

### Web

Kompoz builds for the browser with Emscripten (on Arch: `pacman -S emscripten`). FreeType, HarfBuzz, zlib and libpng are built from source; the fonts and images are packed into a `.data` file next to the page. The app runs on Kompoz's own web platform: typing and input methods (and a phone's keyboard) go through a hidden textarea, the clipboard is the system's (copied with Ctrl+C, pasted with Ctrl+V), files and text can be dropped on the page, and `keepScreenOn` holds a screen wake lock.

```bash
scripts/fetch-deps.sh
emcmake cmake -S . -B build-web -DCMAKE_BUILD_TYPE=Release -DKOMPOZ_BUILD_TESTS=OFF
cmake --build build-web -j
python3 -m http.server 8765 --directory build-web
```

Then open `http://localhost:8765/showcase.html`. There are no threads on the web, so work you would put on a thread runs in a coroutine instead. Characters the bundled font lacks (emoji, CJK, Arabic) are drawn with the browser's own fonts. The page's query is the app's environment (`showcase.html?KOMPOZ_GPU=gles`, see [Tools](tools.md#environment-variables)): Kompoz's GPU renderer draws there on WebGL 2 (`gles`) or WebGPU (`webgpu`). The page is linked with ASYNCIFY, through which a readback (a bitmap drawn into, a screenshot) waits for WebGPU.

For the web build of your own app, copy the Emscripten options from `examples/showcase/CMakeLists.txt`.

### macOS and iOS

On macOS Kompoz builds with Homebrew's FreeType, HarfBuzz and libpng (`brew install freetype harfbuzz libpng`) as on Linux, and runs: CI builds it there, runs the tests and an app in a real window, on Kompoz's own macOS platform (AppKit, Metal). It hasn't been used by hand on a Mac yet, and screen readers there (NSAccessibility) aren't connected. iOS hasn't been built: it needs an Xcode project or CMake setup like the Android one.

## System tray on desktop

`Tray` adds an icon for as long as it is composed. It accepts an `ImageBitmap`, a tooltip, an activation callback, and a `MenuScope` with `Item` and `Separator`. It updates the icon and menu when state changes. The desktop application's `onCloseRequest` can hide its window while the composition and its effects continue:

```kotlin
@Kompozable
fun App() {
    val icon = imageResource("tray.png")
    Tray(icon = icon, tooltip = "My app", onAction = { setAppWindowVisible(true) }) {
        Item("Open", onClick = { setAppWindowVisible(true) })
        Separator()
        Item("Quit", onClick = { exitApplication() })
    }
}

kompoz::Application kompoz::createApplication(int, char**) {
    return {.title = "My app", .content = [] { App(); }, .onCloseRequest = [] {
        if (kompoz::isTraySupported()) kompoz::setAppWindowVisible(false);
        else kompoz::exitApplication();
    }};
}
```

Windows uses its notification area; Linux uses the StatusNotifierItem host (for example KDE Plasma or a GNOME AppIndicator extension). `isTraySupported()` allows a close button to exit normally where no tray is available. The tray API does not create a phone background service; an Android app must manage that with Android's service lifecycle.

### Notifications

As in Compose Desktop, a notification goes through a tray icon's state: `rememberTrayState()`, given to `Tray` as `state`, and its `sendNotification`:

```kotlin
@Kompozable
fun Notifier(icon: ImageBitmap) {
    val trayState = rememberTrayState()
    Tray(icon = icon, state = trayState, tooltip = "My app")
    Button(onClick = { trayState.sendNotification(Notification("My app", "3 files received", Notification.Type.Info)) }) {
        Text("Notify")
    }
}
```

`Notification.Type` is `None`, `Info`, `Warning` or `Error`: the icon it is shown with (with `None` the tray icon's). On Linux it is the desktop's notification (`org.freedesktop.Notifications`: KDE's, GNOME's, mako, dunst), also where no tray shows the icon; on Windows the icon's notification in the notification area (a toast from Windows 10 on). Elsewhere nothing is shown. One sent before its `Tray` is composed waits for it.

### A panel at the tray icon

`onAction` can also take the point where the icon was clicked (`{ at -> … }`, an `IntOffset?` in screen coordinates; `null` where the host doesn't say). A `Window` given `popup = WindowPopup(anchor = at)` opens there as the icon's panel, like the panels' own applets: no title bar, above other windows, next to the panel, and its `onCloseRequest` is called when it loses the keyboard focus (a click elsewhere) or when Escape is not used by its content:

```kotlin
@Kompozable
fun TrayPanel(icon: ImageBitmap) {
    var popup by remember { mutableStateOf<WindowPopup?>(null) }
    Tray(icon = icon, tooltip = "My app", onAction = { at -> popup = WindowPopup(anchor = at) })
    popup?.let { p ->
        Window(onCloseRequest = { popup = null }, popup = p,
               state = rememberWindowState(size = DpSize(380.dp, 560.dp))) {
            Text("panel")
        }
    }
}
```

On Wayland the panel is a wlr-layer-shell surface (KDE Plasma, Sway, Hyprland), placed at the anchor's output edge nearer to it; where the compositor has no layer-shell (GNOME) it is a plain window. On X11 it is an undecorated window kept on top and out of the taskbar, and on Windows a `WS_POPUP` tool window, both placed inside the work area at the anchor. Elsewhere it is a normal window. The panel is read once, when the window opens.

Two of `WindowPopup`'s fields change how the panel behaves. `dismissOnFocusLoss = false` (as Compose's `PopupProperties`' `dismissOnClickOutside`) keeps it open when the keyboard focus goes to another window, so a file can be dragged to it from a file manager, whose click takes the focus: Escape left unused still closes it, and the app closes it otherwise (its icon clicked again). `focusOnHover = true` gives it the keyboard as the pointer comes over it, not only when it is clicked, so its shortcuts work without a click (Ctrl+V caught by `Modifier.onKeyEvent`). On Wayland the layer surface takes the keyboard exclusively while the pointer is on it and on demand again when it leaves; on X11 the input focus is set as the pointer enters; on Windows it becomes the foreground window; on macOS the key window, the app activated. A plain window on Wayland (no layer-shell) can't take the focus this way: the compositor gives it when the window is clicked.

```kotlin
@Kompozable
fun DropPanel(icon: ImageBitmap) {
    var popup by remember { mutableStateOf<WindowPopup?>(null) }
    Tray(icon = icon, tooltip = "My app", onAction = { at ->
        popup = if (popup == null) WindowPopup(anchor = at, dismissOnFocusLoss = false, focusOnHover = true) else null
    })
    popup?.let { p ->
        Window(onCloseRequest = { popup = null }, popup = p) {
            Text("drop files here")
        }
    }
}
```

A `Window` given `transparent = true` (Compose Desktop's) is see-through wherever its content draws nothing, so content of its own shape shows the desktop around it: a panel with rounded corners. A transparent window is undecorated (`undecorated = true` alone: no frame or title bar, the content draws all of it), as a popup is:

```kotlin
@Kompozable
fun RoundedPanel(onClose: () -> Unit) {
    Window(onCloseRequest = onClose, popup = WindowPopup(), transparent = true) {
        Surface(shape = RoundedCornerShape(16.dp), tonalElevation = 2.dp) {
            Text("panel", modifier = Modifier.padding(24.dp))
        }
    }
}
```

On Wayland its surface has an alpha channel; on X11 it gets a 32-bit visual when a compositing window manager runs; on macOS it is a clear, non-opaque window. On Windows the swapchain's alpha is composited where the GPU's can be (its Vulkan swapchains usually can't), and Windows 11 rounds the window's corners either way. Where none of this can be had, the window is opaque, as before. `Application` has `transparent` and `undecorated` for the app's own window.

## Packaging

```bash
scripts/package.sh
```

`package.sh` packages the showcase for every platform whose toolchain it finds, into `dist/`: a Linux `.tar.gz`, a Windows `.zip`, an Android `.apk` signed with the debug key, and a web `.zip`. Name the platforms to build only some: `scripts/package.sh linux web`. The packages carry the version from `CMakeLists.txt`, plus the commit when they are not built from the release's tag. Use the script as a model for packaging your own app.

## See also

- [Tutorial](tutorial.md): your first app, step by step.
- [Tools](tools.md): rebuilding on save, previews, screenshots and profiling.
