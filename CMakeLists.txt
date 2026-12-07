cmake_minimum_required(VERSION 3.24)
project(kompoz VERSION 0.1.1 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
include(GNUInstallDirs)

# Mobile platforms, the web and Windows have no system FreeType or libpng packages, so build them
# from source.
if(ANDROID OR IOS OR EMSCRIPTEN)
    set(kompoz_mobile ON)
else()
    set(kompoz_mobile OFF)
endif()
if(kompoz_mobile OR WIN32)
    set(kompoz_vendored ON)
else()
    set(kompoz_vendored OFF)
endif()
# Linking the showcase (sanitizers, debug info) takes GNU ld about 25 s and lld about 1: on a
# desktop that has lld, it is used unless a linker was chosen (CMAKE_LINKER_TYPE, CMake 3.29+).
if(PROJECT_IS_TOP_LEVEL AND NOT DEFINED CMAKE_LINKER_TYPE AND NOT kompoz_mobile AND NOT WIN32 AND NOT APPLE
   AND CMAKE_VERSION VERSION_GREATER_EQUAL 3.29)
    include(CheckLinkerFlag)
    check_linker_flag(CXX "-fuse-ld=lld" kompoz_has_lld)
    if(kompoz_has_lld)
        set(CMAKE_LINKER_TYPE LLD)
    endif()
endif()
option(KOMPOZ_BUILD_APP "Build the platform layer apps run on (kompoz::app)" ON)
# cmake --install: the headers, the libraries, the assets and a package for find_package(kompoz),
# with FreeType, HarfBuzz, zlib and libpng when they are built here (see the end).
if(PROJECT_IS_TOP_LEVEL AND NOT kompoz_mobile)
    set(kompoz_install_default ON)
else()
    set(kompoz_install_default OFF)
endif()
option(KOMPOZ_INSTALL "Install rules and a CMake package for find_package(kompoz)" ${kompoz_install_default})
option(KOMPOZ_BUILD_EXAMPLES "Build the example apps (needs the platform layer)" ON)
option(KOMPOZ_VENDORED_DEPS "Build FreeType, HarfBuzz, zlib and libpng from third_party/ (run scripts/fetch-deps.sh)" ${kompoz_vendored})
if(kompoz_mobile)
    option(KOMPOZ_BUILD_TESTS "Build the headless tests" OFF)
else()
    option(KOMPOZ_BUILD_TESTS "Build the headless tests" ON)
endif()

if(EMSCRIPTEN)
    # No threads on the web (they would need cross-origin isolated pages): mutexes are no-ops.
    add_library(Threads::Threads INTERFACE IMPORTED)
else()
    find_package(Threads REQUIRED)
endif()

# Platform-independent core: runtime, layout, input, widgets. No system dependencies.
add_library(kompoz_core STATIC
    src/runtime.cpp
    src/snapshot.cpp
    src/saved_value.cpp
    src/animated.cpp
    src/bidi.cpp
    src/adaptive.cpp
    src/animation.cpp
    src/bottom_sheet.cpp
    src/carousel.cpp
    src/components.cpp
    src/curves.cpp
    src/coroutines.cpp
    src/datatable.cpp
    src/date_picker.cpp
    src/disk_cache.cpp
    src/display_list.cpp
    src/strings.cpp
    src/time_picker.cpp
    src/tooltip.cpp
    src/chip_text_field.cpp
    src/disclosure.cpp
    src/exposed_dropdown.cpp
    src/number_field.cpp
    src/otp_field.cpp
    src/placeholder.cpp
    src/toaster.cpp
    src/zoomable.cpp
    src/rating_bar.cpp
    src/kotstep.cpp
    src/breadcrumb_bar.cpp
    src/color_picker.cpp
    src/webview.cpp
    src/videoplayer.cpp
    src/media_playback.cpp
    src/media_downloads.cpp
    src/media_session.cpp
    src/audio_player.cpp
    src/vico/vico_common.cpp
    src/vico/vico_data.cpp
    src/vico/vico_axis.cpp
    src/vico/vico_line.cpp
    src/vico/vico_column.cpp
    src/vico/vico_candlestick.cpp
    src/vico/vico_marker.cpp
    src/vico/vico_chart.cpp
    src/text_mask.cpp
    src/flexbox.cpp
    src/grid.cpp
    src/hct.cpp
    src/floating_toolbar.cpp
    src/draw.cpp
    src/dynamic_color.cpp
    src/graphics.cpp
    src/color.cpp
    src/colorspace.cpp
    src/content.cpp
    src/path_effect.cpp
    src/image_bitmap.cpp
    src/text.cpp
    src/html.cpp
    src/text_measure.cpp
    src/gestures.cpp
    src/layout.cpp
    src/lifecycle.cpp
    src/loading_indicator.cpp
    src/material_shapes.cpp
    src/marquee.cpp
    src/menu_bar.cpp
    src/scrollbar.cpp
    src/host.cpp
    src/interaction.cpp
    src/lazy.cpp
    src/material.cpp
    src/navigation.cpp
    src/nav_host.cpp
    src/nested_scroll.cpp
    src/pager.cpp
    src/platform.cpp
    src/preview.cpp
    src/pull_refresh.cpp
    src/reorderable.cpp
    src/search.cpp
    src/splitpane.cpp
    src/shared_transition.cpp
    src/short_navigation_bar.cpp
    src/overlays.cpp
    src/vector.cpp
    src/viewmodel.cpp
    src/wavy_progress.cpp
    src/widgets.cpp
    src/window.cpp
    src/tray.cpp
    src/tree.cpp
    src/filekit.cpp
    src/markdown_parser.cpp
    src/richtext.cpp
    src/richtext_html.cpp
    src/richtext_markdown.cpp
    src/markdown.cpp)
target_include_directories(kompoz_core PUBLIC $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
                                              $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>)
set_target_properties(kompoz_core PROPERTIES EXPORT_NAME core)
add_library(kompoz::core ALIAS kompoz_core)
target_link_libraries(kompoz_core PUBLIC Threads::Threads)
if(MSVC)
    target_compile_options(kompoz_core PRIVATE /W4)
    # KOMPOZ_ROUTE needs the conforming preprocessor (__VA_OPT__), in apps too; the sources and the
    # headers are UTF-8 (U'İ', "…"), which MSVC reads as the system's code page without /utf-8. The
    # headers' templates make more sections than an object file holds without /bigobj (widgets.cpp).
    target_compile_options(kompoz_core PUBLIC /Zc:preprocessor /utf-8 /bigobj)
else()
    # Designated initializers with omitted fields are how named arguments are written here.
    target_compile_options(kompoz_core PRIVATE -Wall -Wextra -Wno-missing-field-initializers)
endif()

# kompozc: the compiler for @Kompozable functions written in Kotlin's syntax in C++ sources,
# run on a target's sources by kompozable(target). A tool of the machine that builds: not built
# for one that is built for (Android, the web).
if(CMAKE_CROSSCOMPILING)
    option(KOMPOZ_BUILD_COMPILER "Build kompozc, the compiler for @Kompozable functions in Kotlin syntax" OFF)
else()
    option(KOMPOZ_BUILD_COMPILER "Build kompozc, the compiler for @Kompozable functions in Kotlin syntax" ON)
endif()
if(KOMPOZ_BUILD_COMPILER)
    add_subdirectory(compiler)
endif()
include(cmake/Kompozable.cmake)

if(KOMPOZ_BUILD_TESTS)
    enable_testing()
    add_executable(kompoz_tests tests/kompoz_tests.cpp tests/kompoz_tests_more.cpp)
    target_link_libraries(kompoz_tests PRIVATE kompoz_core)
    add_test(NAME kompoz_tests COMMAND kompoz_tests)
    if(TARGET kompozc)
        add_executable(kompozable_tests tests/kompozable_tests.cpp tests/kompozable_tests_other.cpp tests/kompozable_tests_namespaces.cpp)
        target_link_libraries(kompozable_tests PRIVATE kompoz_core)
        kompozable(kompozable_tests)
        add_test(NAME kompozable_tests COMMAND kompozable_tests)
    endif()
endif()

if(KOMPOZ_BUILD_APP)
    if(KOMPOZ_VENDORED_DEPS)
        foreach(dep freetype zlib libpng)
            if(NOT EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/third_party/${dep}/CMakeLists.txt)
                message(FATAL_ERROR "third_party/${dep} is missing. Run scripts/fetch-deps.sh first.")
            endif()
        endforeach()

        foreach(feature ZLIB BZIP2 PNG HARFBUZZ BROTLI)
            set(FT_DISABLE_${feature} ON CACHE BOOL "" FORCE)
        endforeach()
        if(KOMPOZ_INSTALL)  # installed with Kompoz, with its own package
            set(SKIP_INSTALL_ALL OFF)
            add_subdirectory(third_party/freetype)
        else()
            add_subdirectory(third_party/freetype EXCLUDE_FROM_ALL)
        endif()
        if(NOT TARGET Freetype::Freetype)
            add_library(Freetype::Freetype ALIAS freetype)
        endif()
        # HarfBuzz as one translation unit, with its FreeType font functions.
        if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/third_party/harfbuzz/src/harfbuzz.cc)
            add_library(kompoz_harfbuzz STATIC third_party/harfbuzz/src/harfbuzz.cc)
            target_compile_definitions(kompoz_harfbuzz PRIVATE HAVE_FREETYPE=1)
            target_include_directories(kompoz_harfbuzz PUBLIC $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/third_party/harfbuzz/src>)
            set_target_properties(kompoz_harfbuzz PROPERTIES EXPORT_NAME harfbuzz)  # (in Kompoz's package)
            target_link_libraries(kompoz_harfbuzz PUBLIC Freetype::Freetype)
            add_library(harfbuzz::harfbuzz ALIAS kompoz_harfbuzz)
        endif()
        # zlib and libpng (PNG read and written), static libraries of their sources: zlib's deflate
        # and inflate, libpng without its SIMD code (the plain C, the same everywhere).
        set(kompoz_zlib_dir ${CMAKE_CURRENT_SOURCE_DIR}/third_party/zlib)
        add_library(kompoz_zlib STATIC)
        foreach(src adler32 crc32 deflate inffast inflate inftrees trees zutil)
            target_sources(kompoz_zlib PRIVATE ${kompoz_zlib_dir}/${src}.c)
        endforeach()
        target_include_directories(kompoz_zlib PUBLIC $<BUILD_INTERFACE:${kompoz_zlib_dir}>)
        set_target_properties(kompoz_zlib PROPERTIES EXPORT_NAME zlib)  # (in Kompoz's package)
        set(kompoz_png_dir ${CMAKE_CURRENT_SOURCE_DIR}/third_party/libpng)
        configure_file(${kompoz_png_dir}/scripts/pnglibconf.h.prebuilt ${CMAKE_CURRENT_BINARY_DIR}/libpng/pnglibconf.h COPYONLY)
        add_library(kompoz_png STATIC)
        foreach(src png pngerror pngget pngmem pngpread pngread pngrio pngrtran pngrutil pngset pngtrans pngwio pngwrite pngwtran pngwutil)
            target_sources(kompoz_png PRIVATE ${kompoz_png_dir}/${src}.c)
        endforeach()
        target_include_directories(kompoz_png PUBLIC $<BUILD_INTERFACE:${kompoz_png_dir}> $<BUILD_INTERFACE:${CMAKE_CURRENT_BINARY_DIR}/libpng>)
        target_compile_definitions(kompoz_png PRIVATE PNG_ARM_NEON_OPT=0 PNG_INTEL_SSE_OPT=0 PNG_MIPS_MSA_OPT=0 PNG_MIPS_MMI_OPT=0
                                   PNG_POWERPC_VSX_OPT=0 PNG_LOONGARCH_LSX_OPT=0 PNG_RISCV_RVV_OPT=0)
        set_target_properties(kompoz_png PROPERTIES EXPORT_NAME png)
        target_link_libraries(kompoz_png PUBLIC kompoz_zlib)
        add_library(PNG::PNG ALIAS kompoz_png)
    else()
        find_package(Freetype REQUIRED)
        find_package(harfbuzz CONFIG QUIET)
        find_package(PNG REQUIRED)
    endif()

    # An OBJECT library because the platform defines the entry point (main, the activity's native
    # methods on Android), which must always end up in the final binary.
    if(ANDROID)
        set(kompoz_platform_source platform/android/android_platform.cpp)
    else()
        set(kompoz_platform_source platform/main.cpp)
    endif()
    add_library(kompoz_app OBJECT platform/app/app_core.cpp platform/app/title_bar.cpp platform/common/clip_formats.cpp platform/common/system.cpp ${kompoz_platform_source} platform/common/font_system.cpp
                                   platform/common/image_loader.cpp platform/common/image_codec.cpp
                                   platform/common/header_proxy.cpp)  # (the video player's request headers, Windows' and macOS')
    target_link_libraries(kompoz_app PUBLIC kompoz_core Freetype::Freetype PNG::PNG)
    set_target_properties(kompoz_app PROPERTIES EXPORT_NAME app)
    add_library(kompoz::app ALIAS kompoz_app)
    # Images (AsyncImage): Android, Windows and the web decode and download with the platform's
    # own; Linux and macOS with libjpeg-turbo, libwebp and libcurl (cmake/KompozImageLibraries.cmake).
    if(WIN32)
        target_link_libraries(kompoz_app PUBLIC windowscodecs ole32 wininet ws2_32)
        target_compile_definitions(kompoz_app PRIVATE NOMINMAX)  # (windows.h's min and max macros break std::min/max)
    elseif(NOT ANDROID AND NOT EMSCRIPTEN)
        include(cmake/KompozImageLibraries.cmake)
        set(kompoz_image_libraries)
        foreach(lib JPEG WEBP CURL)
            set(KOMPOZ_WITH_${lib} AUTO CACHE STRING "AsyncImage's ${lib} library (Linux, macOS): AUTO (when found), ON (required) or OFF")
            set_property(CACHE KOMPOZ_WITH_${lib} PROPERTY STRINGS AUTO ON OFF)
            kompoz_find_image_library(${lib} ${KOMPOZ_WITH_${lib}})
            if(KOMPOZ_${lib}_TARGET)
                target_link_libraries(kompoz_app PUBLIC ${KOMPOZ_${lib}_TARGET})
                list(APPEND kompoz_image_libraries ${lib})
            endif()
        endforeach()
        if(KOMPOZ_JPEG_TARGET)
            target_compile_definitions(kompoz_app PRIVATE KOMPOZ_TURBOJPEG=1)
            if(KOMPOZ_JPEG_VERSION VERSION_GREATER_EQUAL 3.0)
                target_compile_definitions(kompoz_app PRIVATE KOMPOZ_TURBOJPEG3=1)
            endif()
        endif()
        if(KOMPOZ_WEBP_TARGET)
            target_compile_definitions(kompoz_app PRIVATE KOMPOZ_WEBP=1)
        endif()
        if(KOMPOZ_CURL_TARGET)
            target_compile_definitions(kompoz_app PRIVATE KOMPOZ_CURL=1)
        endif()
        message(STATUS "Kompoz: images: JPEG ${KOMPOZ_JPEG_HOW} ${KOMPOZ_JPEG_VERSION}, WebP ${KOMPOZ_WEBP_HOW}, HTTP ${KOMPOZ_CURL_HOW} (libjpeg-turbo, libwebp, libcurl; empty: not used)")
    endif()
    # The video player's streaming modules (as Nucleus's media-hls, media-dash, media-smoothstreaming:
    # an app links the ones it plays). On the web hls.js and dash.js (third_party/, from
    # scripts/fetch-deps.sh) and Kompoz's JS over them, put before its code; on Android Media3's
    # media3-exoplayer-hls, -dash and -smoothstreaming are the app's Gradle dependencies; the desktops'
    # players have their own.
    foreach(module hls dash smoothstreaming)
        add_library(kompoz_media_${module} INTERFACE)
        add_library(kompoz::media_${module} ALIAS kompoz_media_${module})
    endforeach()
    if(EMSCRIPTEN)
        set(kompoz_js ${CMAKE_CURRENT_SOURCE_DIR}/third_party)
        set(kompoz_web ${CMAKE_CURRENT_SOURCE_DIR}/platform/web)
        if(NOT EXISTS ${kompoz_js}/hlsjs/dist/hls.min.js OR NOT EXISTS ${kompoz_js}/dashjs/dist/modern/umd/dash.all.min.js)
            message(STATUS "Kompoz: no hls.js or dash.js in third_party/ (scripts/fetch-deps.sh): kompoz::media_hls, media_dash and media_smoothstreaming can't be linked")
        endif()
        target_link_options(kompoz_media_hls INTERFACE "--pre-js=${kompoz_js}/hlsjs/dist/hls.min.js" "--pre-js=${kompoz_web}/streaming_hls.js")
        target_link_options(kompoz_media_dash INTERFACE "--pre-js=${kompoz_js}/dashjs/dist/modern/umd/dash.all.min.js" "--pre-js=${kompoz_web}/streaming_dash.js")
        target_link_options(kompoz_media_smoothstreaming INTERFACE "--pre-js=${kompoz_js}/dashjs/dist/modern/umd/dash.all.min.js"
                            "--pre-js=${kompoz_web}/streaming_dash.js" "--pre-js=${kompoz_web}/streaming_mss_save.js"
                            "--pre-js=${kompoz_js}/dashjs/dist/modern/umd/dash.mss.min.js" "--pre-js=${kompoz_web}/streaming_mss_restore.js")
    endif()
    # The GPU renderer (platform/gpu): its core everywhere, and the Vulkan backend wherever Vulkan
    # is a GPU API (Linux, Android, Windows). Vulkan's headers come from the system or the package
    # manager, else from third_party/ (scripts/fetch-deps.sh); the Vulkan Memory Allocator is in
    # platform/gpu/external/. Neither is needed by apps: Vulkan itself is loaded at run time.
    # The OpenGL ES 3 backend needs nothing to build: the context is the platform's, its functions
    # looked up at run time (on the web WebGL 2's, which apps are linked for).
    target_sources(kompoz_app PRIVATE platform/gpu/device.cpp platform/gpu/path_geometry.cpp platform/gpu/renderer.cpp
                   platform/gpu/gles_device.cpp)
    target_compile_definitions(kompoz_app PRIVATE KOMPOZ_GPU_GLES=1)
    # On the web the WebGPU backend too: Dawn's webgpu.h for Emscripten (its emdawnwebgpu port), and
    # ASYNCIFY, through which a readback waits for the GPU (WebGPU's mapping is asynchronous).
    if(EMSCRIPTEN)
        target_sources(kompoz_app PRIVATE platform/gpu/webgpu_device.cpp platform/web/web_platform.cpp  # (and Kompoz's own web platform,
                       platform/web/webview_iframe.cpp platform/web/video_html.cpp)  # its WebView's pages iframes, its videos <video>s)
        target_compile_definitions(kompoz_app PRIVATE KOMPOZ_WEB=1)
        set_source_files_properties(platform/gpu/webgpu_device.cpp PROPERTIES COMPILE_OPTIONS --use-port=emdawnwebgpu)
        target_compile_definitions(kompoz_app PRIVATE KOMPOZ_GPU_WEBGPU=1)
        target_link_options(kompoz_app INTERFACE -sMAX_WEBGL_VERSION=2 --use-port=emdawnwebgpu -sASYNCIFY)
    endif()
    # The Metal backend on Apple's systems: Objective-C++ (with ARC) over the system's frameworks.
    if(APPLE)
        enable_language(OBJCXX)
        target_sources(kompoz_app PRIVATE platform/gpu/metal_device.mm)
        set_source_files_properties(platform/gpu/metal_device.mm PROPERTIES COMPILE_OPTIONS -fobjc-arc)
        target_compile_definitions(kompoz_app PRIVATE KOMPOZ_GPU_METAL=1)
        target_link_libraries(kompoz_app PUBLIC "-framework Metal" "-framework QuartzCore" "-framework Foundation")
        # Kompoz's macOS platform (platform/macos).
        if(NOT IOS)
            target_sources(kompoz_app PRIVATE platform/macos/macos_platform.mm)
            set_source_files_properties(platform/macos/macos_platform.mm PROPERTIES COMPILE_OPTIONS -fobjc-arc)
            target_compile_definitions(kompoz_app PRIVATE KOMPOZ_MACOS=1)
            target_link_libraries(kompoz_app PUBLIC "-framework AppKit" "-framework IOKit" "-framework AVFoundation" "-framework MediaToolbox" "-framework MediaPlayer" "-weak_framework UniformTypeIdentifiers")
            # WebView's engine (webview.hpp): WebKit's WKWebView, a view laid on the window (platform/macos/webview_wk.mm).
            target_sources(kompoz_app PRIVATE platform/macos/webview_wk.mm)
            set_source_files_properties(platform/macos/webview_wk.mm PROPERTIES COMPILE_OPTIONS -fobjc-arc)
            target_compile_definitions(kompoz_app PRIVATE KOMPOZ_WKWEBVIEW=1)
            target_link_libraries(kompoz_app PUBLIC "-framework WebKit")
            # The video player's engine (videoplayer.hpp): AVFoundation's AVPlayer (platform/macos/video_av.mm).
            target_sources(kompoz_app PRIVATE platform/macos/video_av.mm)
            set_source_files_properties(platform/macos/video_av.mm PROPERTIES COMPILE_OPTIONS -fobjc-arc)
            target_link_libraries(kompoz_app PUBLIC "-framework CoreMedia" "-framework CoreVideo")
        endif()
    endif()
    if(NOT APPLE AND NOT EMSCRIPTEN)
        find_package(VulkanHeaders CONFIG QUIET)
        # (find_path searches where the toolchain's headers are: the NDK's sysroot, MinGW's, the
        # system's, not the build machine's when cross-compiling.)
        find_path(KOMPOZ_VULKAN_INCLUDE_DIR vulkan/vulkan.h)
        if(TARGET Vulkan::Headers)
            get_target_property(kompoz_vulkan_include Vulkan::Headers INTERFACE_INCLUDE_DIRECTORIES)
        elseif(KOMPOZ_VULKAN_INCLUDE_DIR)
            set(kompoz_vulkan_include ${KOMPOZ_VULKAN_INCLUDE_DIR})
        elseif(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/third_party/Vulkan-Headers/include/vulkan/vulkan.h)
            set(kompoz_vulkan_include ${CMAKE_CURRENT_SOURCE_DIR}/third_party/Vulkan-Headers/include)
        else()
            message(FATAL_ERROR "Kompoz's Vulkan backend needs Vulkan's headers: install them (vulkan-headers, libvulkan-dev) "
                                "or run scripts/fetch-deps.sh")
        endif()
        target_sources(kompoz_app PRIVATE platform/gpu/vulkan_device.cpp platform/gpu/vma.cpp)
        target_include_directories(kompoz_app PRIVATE $<BUILD_INTERFACE:${kompoz_vulkan_include}>
                                   $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/platform/gpu/external>)
        target_compile_definitions(kompoz_app PRIVATE KOMPOZ_GPU_VULKAN=1)
        set(kompoz_gpu_vulkan ON)
        set_source_files_properties(platform/gpu/vma.cpp PROPERTIES COMPILE_OPTIONS "$<$<CXX_COMPILER_ID:GNU,Clang>:-w>")  # (its warnings)
    endif()
    # Kompoz's platforms on Linux: Wayland's (platform/linux/wayland) in a
    # Wayland session, built where Wayland's and xkbcommon's headers are (the protocols' code is
    # generated ahead, scripts/wayland-protocols.sh), and X11's (platform/linux/x11), built where
    # X11's, XInput 2's, Xcursor's, XRandR's and xkbcommon's headers are. They are linked to none of
    # those libraries, nor to EGL: they are loaded at run time.
    if(UNIX AND NOT APPLE AND NOT ANDROID AND NOT EMSCRIPTEN)
        find_path(KOMPOZ_WAYLAND_INCLUDE_DIR wayland-client-core.h PATH_SUFFIXES wayland)
        find_path(KOMPOZ_XKBCOMMON_INCLUDE_DIR xkbcommon/xkbcommon.h)
        find_path(KOMPOZ_X11_INCLUDE_DIR X11/Xlib.h)
        find_path(KOMPOZ_XI_INCLUDE_DIR X11/extensions/XInput2.h)
        find_path(KOMPOZ_XCURSOR_INCLUDE_DIR X11/Xcursor/Xcursor.h)
        find_path(KOMPOZ_XRANDR_INCLUDE_DIR X11/extensions/Xrandr.h)
        set(kompoz_linux_platform OFF)
        if(KOMPOZ_WAYLAND_INCLUDE_DIR AND KOMPOZ_XKBCOMMON_INCLUDE_DIR)
            file(GLOB kompoz_wayland_protocols CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/platform/linux/wayland/generated/*.c)
            target_sources(kompoz_app PRIVATE platform/linux/wayland/wayland_platform.cpp platform/linux/wayland/wayland_dynamic.cpp
                           ${kompoz_wayland_protocols})
            target_include_directories(kompoz_app PRIVATE ${KOMPOZ_WAYLAND_INCLUDE_DIR})
            target_compile_definitions(kompoz_app PRIVATE KOMPOZ_WAYLAND=1)
            set(kompoz_linux_platform ON)
        else()
            message(STATUS "Kompoz: Wayland's or xkbcommon's headers not found; Wayland sessions run on X11's platform (XWayland)")
        endif()
        if(KOMPOZ_X11_INCLUDE_DIR AND KOMPOZ_XI_INCLUDE_DIR AND KOMPOZ_XCURSOR_INCLUDE_DIR AND KOMPOZ_XRANDR_INCLUDE_DIR
           AND KOMPOZ_XKBCOMMON_INCLUDE_DIR)
            target_sources(kompoz_app PRIVATE platform/linux/x11/x11_platform.cpp platform/linux/x11/x11_dynamic.cpp)
            target_include_directories(kompoz_app PRIVATE ${KOMPOZ_X11_INCLUDE_DIR} ${KOMPOZ_XI_INCLUDE_DIR} ${KOMPOZ_XCURSOR_INCLUDE_DIR}
                                       ${KOMPOZ_XRANDR_INCLUDE_DIR})
            target_compile_definitions(kompoz_app PRIVATE KOMPOZ_X11=1)
            set(kompoz_linux_platform ON)
        else()
            message(STATUS "Kompoz: X11's, XInput 2's, Xcursor's, XRandR's or xkbcommon's headers not found; no X11 platform")
        endif()
        if(NOT kompoz_linux_platform)
            message(FATAL_ERROR "Kompoz needs Wayland's and xkbcommon's headers, or X11's, XInput 2's, Xcursor's, XRandR's and "
                                "xkbcommon's, for a platform to run apps on (see docs/guide/en/setup.md), or -DKOMPOZ_BUILD_APP=OFF")
        endif()
        if(kompoz_linux_platform)
            target_sources(kompoz_app PRIVATE platform/linux/desktop_services.cpp platform/linux/file_chooser.cpp platform/common/egl_window.cpp platform/linux/media_devices.cpp
                           platform/linux/key_text.cpp)
            target_include_directories(kompoz_app PRIVATE ${KOMPOZ_XKBCOMMON_INCLUDE_DIR})
        endif()
        # WebView's engine (webview.hpp): WPE WebKit 2.x with its WPE Platform API, where it is
        # (pkg-config's wpe-webkit-2.0 and wpe-platform-2.0); without it a WebView says pages can't
        # be shown. Linked: WebKit runs in this process.
        set(KOMPOZ_WITH_WPE AUTO CACHE STRING "WebView's engine on Linux, WPE WebKit: AUTO (when found), ON (required) or OFF")
        set_property(CACHE KOMPOZ_WITH_WPE PROPERTY STRINGS AUTO ON OFF)
        if(kompoz_linux_platform AND NOT KOMPOZ_WITH_WPE STREQUAL "OFF")
            find_package(PkgConfig QUIET)
            if(PkgConfig_FOUND)
                pkg_check_modules(KOMPOZ_WPE QUIET wpe-webkit-2.0 wpe-platform-2.0)
            endif()
            if(KOMPOZ_WPE_FOUND)
                target_sources(kompoz_app PRIVATE platform/linux/webview_wpe.cpp)
                # (by the libraries' own paths, not pkg-config's imported target: the installed package exports them so)
                target_include_directories(kompoz_app PRIVATE ${KOMPOZ_WPE_INCLUDE_DIRS})
                target_compile_options(kompoz_app PRIVATE ${KOMPOZ_WPE_CFLAGS_OTHER})
                target_link_libraries(kompoz_app PRIVATE ${KOMPOZ_WPE_LINK_LIBRARIES})
                target_compile_definitions(kompoz_app PRIVATE KOMPOZ_WPE=1)
                message(STATUS "Kompoz: WebView on WPE WebKit ${KOMPOZ_WPE_wpe-webkit-2.0_VERSION}")
            elseif(KOMPOZ_WITH_WPE STREQUAL "ON")
                message(FATAL_ERROR "KOMPOZ_WITH_WPE=ON: WPE WebKit 2.x (pkg-config wpe-webkit-2.0, wpe-platform-2.0) not found")
            else()
                message(STATUS "Kompoz: WPE WebKit not found; a WebView says pages can't be shown")
            endif()
        endif()
        # The video player's engine (videoplayer.hpp): GStreamer 1.x's playbin, where it is
        # (pkg-config's gstreamer-1.0, gstreamer-app-1.0, gstreamer-video-1.0, gstreamer-audio-1.0); without it a video
        # player's surface says video can't be played. What it plays: the GStreamer plugins installed.
        set(KOMPOZ_WITH_GSTREAMER AUTO CACHE STRING "The video player's engine on Linux, GStreamer: AUTO (when found), ON (required) or OFF")
        set_property(CACHE KOMPOZ_WITH_GSTREAMER PROPERTY STRINGS AUTO ON OFF)
        if(kompoz_linux_platform AND NOT KOMPOZ_WITH_GSTREAMER STREQUAL "OFF")
            find_package(PkgConfig QUIET)
            if(PkgConfig_FOUND)
                pkg_check_modules(KOMPOZ_GST QUIET gstreamer-1.0 gstreamer-app-1.0 gstreamer-video-1.0 gstreamer-audio-1.0)
            endif()
            if(KOMPOZ_GST_FOUND)
                target_sources(kompoz_app PRIVATE platform/linux/video_gst.cpp)
                # (by the libraries' own paths, not pkg-config's imported target: the installed package exports them so)
                target_include_directories(kompoz_app PRIVATE ${KOMPOZ_GST_INCLUDE_DIRS})
                target_compile_options(kompoz_app PRIVATE ${KOMPOZ_GST_CFLAGS_OTHER})
                target_link_libraries(kompoz_app PRIVATE ${KOMPOZ_GST_LINK_LIBRARIES})
                target_compile_definitions(kompoz_app PRIVATE KOMPOZ_GSTREAMER=1)
                message(STATUS "Kompoz: video player on GStreamer ${KOMPOZ_GST_gstreamer-1.0_VERSION}")
            elseif(KOMPOZ_WITH_GSTREAMER STREQUAL "ON")
                message(FATAL_ERROR "KOMPOZ_WITH_GSTREAMER=ON: GStreamer 1.x (pkg-config gstreamer-1.0, gstreamer-app-1.0, gstreamer-video-1.0, gstreamer-audio-1.0) not found")
            else()
                message(STATUS "Kompoz: GStreamer not found; a video player says video can't be played")
            endif()
        endif()
    endif()
    # Text is shaped with HarfBuzz when it is there: ligatures, kerning, Arabic joining, Indic
    # scripts, emoji sequences.
    if(TARGET harfbuzz::harfbuzz)
        target_link_libraries(kompoz_app PUBLIC harfbuzz::harfbuzz)
        target_compile_definitions(kompoz_app PRIVATE KOMPOZ_HARFBUZZ=1)
    else()
        message(STATUS "Kompoz: HarfBuzz not found; text is drawn character by character (no ligatures, joining or emoji sequences)")
    endif()
    if(ANDROID)
        target_sources(kompoz_app PRIVATE platform/android/android_ime.cpp  # + platform/android/java
                                           platform/android/android_files.cpp platform/android/android_performance.cpp
                                           platform/android/android_webview.cpp
                                           # (+ platform/android/java-media3, in an app that plays videos)
                                           platform/android/android_video.cpp)
        target_link_libraries(kompoz_app PUBLIC android log EGL ${CMAKE_DL_LIBS})
    elseif(UNIX AND NOT APPLE AND NOT EMSCRIPTEN)
        # The desktop's accent color from the XDG portal (libdbus loaded at run time): dynamic color.
        # Screen readers read the semantics tree through AT-SPI (the same libdbus).
        # The system's media controls through MPRIS (media_session.hpp), on the same libdbus.
        target_sources(kompoz_app PRIVATE platform/linux/desktop_accent.cpp platform/linux/atspi_bridge.cpp
                       platform/linux/status_notifier.cpp platform/linux/mpris.cpp)
        target_compile_definitions(kompoz_app PRIVATE KOMPOZ_DESKTOP_ACCENT=1 KOMPOZ_ATSPI=1 KOMPOZ_MPRIS=1)
        target_link_libraries(kompoz_app PUBLIC ${CMAKE_DL_LIBS})
    elseif(WIN32)
        # Windows' accent color (DWM's, in the registry): dynamic color. Screen readers read the
        # semantics tree through UI Automation. Kompoz's Win32 platform (platform/windows).
        target_sources(kompoz_app PRIVATE platform/windows/desktop_accent.cpp platform/windows/uia_bridge.cpp
                       platform/windows/win32_platform.cpp platform/windows/win32_tray.cpp platform/windows/file_dialog.cpp platform/common/egl_window.cpp
                       platform/windows/video_mf.cpp  # (the video player's engine: Media Foundation's Media Engine)
                       platform/windows/media_session_smtc.cpp)  # (the system's media controls: SMTC)
        target_compile_definitions(kompoz_app PRIVATE KOMPOZ_DESKTOP_ACCENT=1 KOMPOZ_UIA=1 KOMPOZ_WIN32=1)
        target_link_libraries(kompoz_app PUBLIC uiautomationcore ole32 oleaut32 dwmapi imm32 winmm cfgmgr32 shell32 uuid mfplat mfreadwrite mfuuid shlwapi runtimeobject)
        # WebView's engine (webview.hpp): Edge WebView2, its pages captured into images
        # (platform/windows/webview2.cpp). Its headers: the Microsoft.Web.WebView2 package's
        # (scripts/fetch-deps.sh puts it in third_party/webview2; vcpkg's webview2 port); its loader,
        # WebView2Loader.dll, loaded as a WebView is first made from beside the program: copied
        # beside the ones built here and installed with Kompoz. Without them a WebView says pages
        # can't be shown.
        set(KOMPOZ_WITH_WEBVIEW2 AUTO CACHE STRING "WebView's engine on Windows, Edge WebView2: AUTO (when its headers are found), ON (required) or OFF")
        if(NOT KOMPOZ_WITH_WEBVIEW2 STREQUAL "OFF")
            if(CMAKE_SYSTEM_PROCESSOR MATCHES "ARM64|arm64|aarch64")
                set(kompoz_webview2_arch arm64)
            else()
                set(kompoz_webview2_arch x64)
            endif()
            set(kompoz_webview2_dir ${CMAKE_CURRENT_SOURCE_DIR}/third_party/webview2/build/native)
            find_path(KOMPOZ_WEBVIEW2_INCLUDE WebView2.h HINTS ${kompoz_webview2_dir}/include)
            find_file(KOMPOZ_WEBVIEW2_LOADER WebView2Loader.dll HINTS ${kompoz_webview2_dir}/${kompoz_webview2_arch} PATH_SUFFIXES bin)
            if(KOMPOZ_WEBVIEW2_INCLUDE)
                target_sources(kompoz_app PRIVATE platform/windows/webview2.cpp)
                target_include_directories(kompoz_app PRIVATE ${KOMPOZ_WEBVIEW2_INCLUDE})
                target_compile_definitions(kompoz_app PRIVATE KOMPOZ_WEBVIEW2=1)
                target_link_libraries(kompoz_app PUBLIC d3d11 dxgi runtimeobject coremessaging shlwapi)
                if(KOMPOZ_WEBVIEW2_LOADER)
                    file(COPY ${KOMPOZ_WEBVIEW2_LOADER} DESTINATION ${CMAKE_BINARY_DIR})
                    if(KOMPOZ_INSTALL AND KOMPOZ_WEBVIEW2_LOADER MATCHES "^${kompoz_webview2_dir}")  # (vcpkg's: its webview2 port's)
                        install(FILES ${KOMPOZ_WEBVIEW2_LOADER} DESTINATION ${CMAKE_INSTALL_BINDIR})
                    endif()
                endif()
                message(STATUS "Kompoz: WebView on Edge WebView2 (loader: ${KOMPOZ_WEBVIEW2_LOADER})")
            elseif(KOMPOZ_WITH_WEBVIEW2 STREQUAL "ON")
                message(FATAL_ERROR "KOMPOZ_WITH_WEBVIEW2=ON but WebView2.h isn't found (run scripts/fetch-deps.sh)")
            else()
                message(STATUS "Kompoz: WebView2's headers not found; a WebView says pages can't be shown")
            endif()
        endif()
    endif()
    # Kompoz's headless platform on the desktops (KOMPOZ_HEADLESS=1: tests, scripted runs, CI).
    if(NOT kompoz_mobile)
        target_sources(kompoz_app PRIVATE platform/headless/headless.cpp platform/headless/headless_gpu.cpp)
        target_compile_definitions(kompoz_app PRIVATE KOMPOZ_HEADLESS=1)
    endif()
    if(WIN32 OR (UNIX AND NOT APPLE AND NOT ANDROID AND NOT EMSCRIPTEN))
        # The wallpaper's own colors, found and picked on a thread (Android's come from the system).
        target_sources(kompoz_app PRIVATE platform/common/wallpaper_colors.cpp)
        target_compile_definitions(kompoz_app PRIVATE KOMPOZ_WALLPAPER_COLORS=1)
    endif()
    # The platform code that runs without a window (the wallpaper's colors, AT-SPI; UI Automation on
    # Windows), tested on its own.
    if(KOMPOZ_BUILD_TESTS AND UNIX AND NOT APPLE AND NOT ANDROID AND NOT EMSCRIPTEN)
        add_executable(kompoz_platform_tests tests/platform_tests.cpp platform/common/wallpaper_colors.cpp platform/common/clip_formats.cpp
                       platform/common/image_loader.cpp platform/common/image_codec.cpp platform/linux/atspi_bridge.cpp
                       platform/common/system.cpp platform/common/header_proxy.cpp platform/linux/mpris.cpp)
        target_link_libraries(kompoz_platform_tests PRIVATE $<TARGET_PROPERTY:kompoz_app,INTERFACE_LINK_LIBRARIES>)
        target_compile_definitions(kompoz_platform_tests PRIVATE $<TARGET_PROPERTY:kompoz_app,COMPILE_DEFINITIONS>)
        target_compile_definitions(kompoz_platform_tests PRIVATE KOMPOZ_TEST_DATA="${CMAKE_CURRENT_SOURCE_DIR}/tests/data/")
        if(KOMPOZ_GST_FOUND)  # (the video player's engine, with GStreamer itself)
            target_sources(kompoz_platform_tests PRIVATE platform/linux/video_gst.cpp)
            target_include_directories(kompoz_platform_tests PRIVATE ${KOMPOZ_GST_INCLUDE_DIRS})
            target_compile_options(kompoz_platform_tests PRIVATE ${KOMPOZ_GST_CFLAGS_OTHER})
            target_link_libraries(kompoz_platform_tests PRIVATE ${KOMPOZ_GST_LINK_LIBRARIES})
        endif()
        add_test(NAME kompoz_platform_tests COMMAND kompoz_platform_tests)
    elseif(KOMPOZ_BUILD_TESTS AND WIN32)
        add_executable(kompoz_platform_tests tests/platform_tests_windows.cpp platform/windows/uia_bridge.cpp platform/windows/video_mf.cpp
                       platform/windows/media_session_smtc.cpp
                       platform/common/system.cpp platform/common/header_proxy.cpp)
        target_link_libraries(kompoz_platform_tests PRIVATE kompoz_core)
        target_compile_definitions(kompoz_platform_tests PRIVATE NOMINMAX KOMPOZ_TEST_DATA="${CMAKE_CURRENT_SOURCE_DIR}/tests/data/")
        target_link_libraries(kompoz_platform_tests PRIVATE $<TARGET_PROPERTY:kompoz_app,INTERFACE_LINK_LIBRARIES>)
        if(KOMPOZ_WEBVIEW2_INCLUDE AND NOT KOMPOZ_WITH_WEBVIEW2 STREQUAL "OFF")  # (WebView's engine, with WebView2 itself)
            target_sources(kompoz_platform_tests PRIVATE platform/windows/webview2.cpp)
            target_include_directories(kompoz_platform_tests PRIVATE ${KOMPOZ_WEBVIEW2_INCLUDE})
            target_compile_definitions(kompoz_platform_tests PRIVATE KOMPOZ_WEBVIEW2=1)
        endif()
        add_test(NAME kompoz_platform_tests COMMAND kompoz_platform_tests)
    elseif(KOMPOZ_BUILD_TESTS AND APPLE AND NOT IOS)  # (WebView's and the video player's engines, with WebKit and AVFoundation themselves)
        add_executable(kompoz_platform_tests tests/platform_tests_macos.mm platform/macos/webview_wk.mm platform/macos/video_av.mm
                       platform/common/system.cpp platform/common/header_proxy.cpp)
        set_source_files_properties(tests/platform_tests_macos.mm platform/macos/webview_wk.mm platform/macos/video_av.mm PROPERTIES COMPILE_OPTIONS -fobjc-arc)
        target_compile_definitions(kompoz_platform_tests PRIVATE KOMPOZ_TEST_DATA="${CMAKE_CURRENT_SOURCE_DIR}/tests/data/")
        target_link_libraries(kompoz_platform_tests PRIVATE kompoz_core "-framework AppKit" "-framework WebKit" "-framework AVFoundation"
                              "-framework CoreMedia" "-framework CoreVideo" "-framework QuartzCore" "-framework MediaToolbox" "-framework MediaPlayer" "-framework CoreAudio"
                              "-weak_framework UniformTypeIdentifiers")
        add_test(NAME kompoz_platform_tests COMMAND kompoz_platform_tests)
    elseif(KOMPOZ_BUILD_TESTS AND EMSCRIPTEN)  # (WebView's engine, in the browser: emrun build-web/kompoz_platform_tests.html)
        add_executable(kompoz_platform_tests tests/platform_tests_web.cpp platform/web/webview_iframe.cpp platform/web/video_html.cpp
                       platform/common/system.cpp)
        target_link_libraries(kompoz_platform_tests PRIVATE kompoz_core kompoz::media_hls kompoz::media_smoothstreaming)
        set_target_properties(kompoz_platform_tests PROPERTIES SUFFIX ".html")
        # (the video player's test movie: in its file system, and beside the page to be loaded by URL; its
        # HLS and DASH streams beside it)
        target_link_options(kompoz_platform_tests PRIVATE -sASYNCIFY -sEXIT_RUNTIME=1 -sALLOW_MEMORY_GROWTH=1 --emrun
                            "--preload-file=${CMAKE_CURRENT_SOURCE_DIR}/tests/data/red.mp4@/red.mp4")
        file(COPY ${CMAKE_CURRENT_SOURCE_DIR}/tests/data/red.mp4 ${CMAKE_CURRENT_SOURCE_DIR}/tests/data/frames.mp4 ${CMAKE_CURRENT_SOURCE_DIR}/tests/data/hls
                  ${CMAKE_CURRENT_SOURCE_DIR}/tests/data/dash
             DESTINATION ${CMAKE_BINARY_DIR})
    endif()

    # For an app's CMakeLists: copies what every app ships (Kompoz's assets/: the bundled fonts and
    # the licenses) next to `target`'s binary each time it is built (desktops; Android and the web
    # take assets/ into the APK and the page's data, as the showcase does).
    function(kompoz_copy_assets target)
        add_custom_command(TARGET ${target} POST_BUILD
                           COMMAND ${CMAKE_COMMAND} -E copy_directory ${CMAKE_CURRENT_FUNCTION_LIST_DIR}/assets $<TARGET_FILE_DIR:${target}>)
    endfunction()

    # The GPU renderer drawn on a real device (Vulkan or Metal, or OpenGL ES with KOMPOZ_GPU=gles), against
    # pictures in tests/golden/. On Android (KOMPOZ_BUILD_TESTS=ON with the NDK's toolchain) a
    # program run from adb shell, on a phone's own GPU; on the web (with Emscripten's) a page,
    # kompoz_gpu_tests.html, on the browser's WebGL 2: its fonts and the pictures in its data, its
    # query its environment (as the showcase's), and emrun to open it in a browser and report what it
    # printed and how it ended:
    #   emrun --browser chrome build-web/kompoz_gpu_tests.html KOMPOZ_GPU_REQUIRED=1
    if(KOMPOZ_BUILD_TESTS AND (kompoz_gpu_vulkan OR EMSCRIPTEN OR APPLE))
        add_executable(kompoz_gpu_tests tests/gpu_tests.cpp platform/gpu/device.cpp platform/gpu/path_geometry.cpp platform/gpu/renderer.cpp
                       platform/gpu/gles_device.cpp platform/common/font_system.cpp platform/common/image_codec.cpp platform/common/system.cpp)
        if(kompoz_gpu_vulkan)
            target_sources(kompoz_gpu_tests PRIVATE platform/gpu/vulkan_device.cpp platform/gpu/vma.cpp)
            target_include_directories(kompoz_gpu_tests PRIVATE ${kompoz_vulkan_include} platform/gpu/external)
            set_source_files_properties(platform/gpu/vma.cpp TARGET_DIRECTORY kompoz_gpu_tests PROPERTIES COMPILE_OPTIONS
                                        "$<$<CXX_COMPILER_ID:GNU,Clang>:-w>")
        endif()
        if(APPLE)
            target_sources(kompoz_gpu_tests PRIVATE platform/gpu/metal_device.mm)
        endif()
        if(EMSCRIPTEN)
            target_sources(kompoz_gpu_tests PRIVATE platform/gpu/webgpu_device.cpp)
        else()
            target_sources(kompoz_gpu_tests PRIVATE platform/headless/headless_gpu.cpp)
        endif()
        if(ANDROID)
            target_sources(kompoz_gpu_tests PRIVATE platform/android/android_ime.cpp)  # (the font system's glyphs Android draws)
        endif()
        target_link_libraries(kompoz_gpu_tests PRIVATE $<TARGET_PROPERTY:kompoz_app,INTERFACE_LINK_LIBRARIES>)
        target_link_options(kompoz_gpu_tests PRIVATE $<TARGET_PROPERTY:kompoz_app,INTERFACE_LINK_OPTIONS>)
        target_compile_definitions(kompoz_gpu_tests PRIVATE $<TARGET_PROPERTY:kompoz_app,COMPILE_DEFINITIONS>)
        if(EMSCRIPTEN)
            set_target_properties(kompoz_gpu_tests PROPERTIES SUFFIX ".html")
            target_compile_definitions(kompoz_gpu_tests PRIVATE KOMPOZ_GOLDEN_DIR="/golden")
            target_link_options(kompoz_gpu_tests PRIVATE -sALLOW_MEMORY_GROWTH=1 -sINITIAL_MEMORY=64MB -sEXIT_RUNTIME=1
                                -sEXPORTED_RUNTIME_METHODS=ENV --emrun
                                "--shell-file=${CMAKE_CURRENT_SOURCE_DIR}/platform/web/shell.html"
                                "--preload-file=${CMAKE_CURRENT_SOURCE_DIR}/assets/fonts@/fonts"
                                "--preload-file=${CMAKE_CURRENT_SOURCE_DIR}/tests/golden@/golden")
        else()
            target_compile_definitions(kompoz_gpu_tests PRIVATE KOMPOZ_GOLDEN_DIR="${CMAKE_CURRENT_SOURCE_DIR}/tests/golden")
            kompoz_copy_assets(kompoz_gpu_tests)
            add_test(NAME kompoz_gpu_tests COMMAND kompoz_gpu_tests WORKING_DIRECTORY $<TARGET_FILE_DIR:kompoz_gpu_tests>)
        endif()
    endif()

    if(KOMPOZ_BUILD_EXAMPLES)
        add_subdirectory(examples/showcase)
    endif()
endif()

# cmake --install: Kompoz's headers, kompoz_core, the platform layer's objects (the entry point) and
# the assets, and a CMake package: find_package(kompoz) gives kompoz::core, kompoz::app and
# kompoz_copy_assets. FreeType built here is installed beside it with its own package, HarfBuzz,
# zlib and libpng built here in Kompoz's; the system's are found again where they were.
if(KOMPOZ_INSTALL)
    include(CMakePackageConfigHelpers)
    set(kompoz_cmake_dir ${CMAKE_INSTALL_LIBDIR}/cmake/kompoz)
    install(DIRECTORY include/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
    install(TARGETS kompoz_core EXPORT kompozTargets ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR})
    set(KOMPOZ_PACKAGE_APP OFF)
    if(TARGET kompoz_app)
        set(KOMPOZ_PACKAGE_APP ON)
        install(TARGETS kompoz_app EXPORT kompozTargets OBJECTS DESTINATION ${CMAKE_INSTALL_LIBDIR}/kompoz)
        if(TARGET kompoz_harfbuzz)
            install(TARGETS kompoz_harfbuzz EXPORT kompozTargets ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR})
        endif()
        if(TARGET kompoz_png)
            install(TARGETS kompoz_png kompoz_zlib EXPORT kompozTargets ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR})
        endif()
        install(DIRECTORY assets/ DESTINATION ${CMAKE_INSTALL_DATADIR}/kompoz/assets)
    endif()
    install(EXPORT kompozTargets NAMESPACE kompoz:: DESTINATION ${kompoz_cmake_dir})
    # What the package finds again: kompoz_app's dependencies, the way they were found here.
    set(KOMPOZ_PACKAGE_VENDORED ${KOMPOZ_VENDORED_DEPS})
    if(KOMPOZ_VENDORED_DEPS)
        set(KOMPOZ_PACKAGE_HARFBUZZ OFF)  # (built here: in Kompoz's own package)
    else()
        set(KOMPOZ_PACKAGE_HARFBUZZ ${harfbuzz_FOUND})
    endif()
    foreach(lib JPEG WEBP CURL)
        set(KOMPOZ_PACKAGE_${lib}_HOW "${KOMPOZ_${lib}_HOW}")
    endforeach()
    install(FILES cmake/KompozImageLibraries.cmake DESTINATION ${kompoz_cmake_dir})
    # kompozc and kompozable: the compiler itself where it was built here, and its sources, for
    # an app built for another machine (Android, the web) to build it for the one that builds.
    if(TARGET kompozc)
        install(TARGETS kompozc EXPORT kompozTargets RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
    endif()
    install(FILES cmake/Kompozable.cmake DESTINATION ${kompoz_cmake_dir})
    install(DIRECTORY compiler/ DESTINATION ${kompoz_cmake_dir}/compiler)
    configure_package_config_file(cmake/kompozConfig.cmake.in ${CMAKE_CURRENT_BINARY_DIR}/kompozConfig.cmake
                                  INSTALL_DESTINATION ${kompoz_cmake_dir} PATH_VARS CMAKE_INSTALL_DATADIR CMAKE_INSTALL_INCLUDEDIR)
    write_basic_package_version_file(${CMAKE_CURRENT_BINARY_DIR}/kompozConfigVersion.cmake COMPATIBILITY SameMinorVersion)
    install(FILES ${CMAKE_CURRENT_BINARY_DIR}/kompozConfig.cmake ${CMAKE_CURRENT_BINARY_DIR}/kompozConfigVersion.cmake
            DESTINATION ${kompoz_cmake_dir})
endif()
