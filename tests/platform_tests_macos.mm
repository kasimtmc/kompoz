// Tests of the macOS platform code that runs without the app's window: WebView's engine on WebKit's
// WKWebView, in a window of the tests' own: the page laid where the WebView is and cut to its part
// shown (its colors where the page has them, in a snapshot), its title, a script run, the JS
// bridge's message, the console's, a navigation the interceptor stops, the saved state, cookies set,
// read and removed, and its view gone with it.

#include "../platform/macos/video_av.hpp"
#include "../platform/macos/webview_wk.hpp"
#include "kompoz/videoplayer.hpp"
#include "kompoz/webview.hpp"

#import <AppKit/AppKit.h>
#import <WebKit/WebKit.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <optional>
#include <string>
#include <vector>

using namespace kompoz;

@interface KompozTestView : NSView
@end
@implementation KompozTestView
- (BOOL)isFlipped {
    return YES;
}
@end

namespace {

int checks = 0, failures = 0;
#define CHECK(c)                                                                  \
    do {                                                                          \
        ++checks;                                                                 \
        if (!(c)) {                                                               \
            ++failures;                                                           \
            std::printf("  %s:%d: CHECK(%s) failed\n", __FILE__, __LINE__, #c);   \
        }                                                                         \
    } while (0)

// The app's events for `ms` milliseconds, or until `done`.
bool pump(int ms, const std::function<bool()>& done = {}) {
    auto end = std::chrono::steady_clock::now() + std::chrono::milliseconds(ms);
    while (std::chrono::steady_clock::now() < end) {
        if (done && done()) return true;
        @autoreleasepool {
            NSEvent* e = [NSApp nextEventMatchingMask:NSEventMaskAny untilDate:[NSDate dateWithTimeIntervalSinceNow:0.01] inMode:NSDefaultRunLoopMode dequeue:YES];
            if (e) [NSApp sendEvent:e];
        }
    }
    return done && done();
}

bool sameRect(NSRect a, NSRect b) {
    return std::abs(a.origin.x - b.origin.x) < 0.5 && std::abs(a.origin.y - b.origin.y) < 0.5 && std::abs(a.size.width - b.size.width) < 0.5 &&
           std::abs(a.size.height - b.size.height) < 0.5;
}

void webViewShowsPages() {
    std::printf("WKWebView\n");
    NSWindow* window = [[NSWindow alloc] initWithContentRect:NSMakeRect(100, 100, 500, 400)
                                                   styleMask:NSWindowStyleMaskTitled
                                                     backing:NSBackingStoreBuffered
                                                       defer:NO];
    window.releasedWhenClosed = NO;
    KompozTestView* root = [[KompozTestView alloc] initWithFrame:NSMakeRect(0, 0, 500, 400)];
    window.contentView = root;
    [window makeKeyAndOrderFront:nil];
    wkwebview::init();
    wkwebview::setWindow((__bridge void*)root);
    std::string title, jsMessage, console;
    std::vector<std::string> asked;
    detail::WebEngine::Events events{
        .titleChanged = [&](std::string t) { title = std::move(t); },
        .jsMessage = [&](std::string m) { jsMessage = std::move(m); },
        .console = [&](std::string level, std::string content, std::optional<std::string>, int) { console = level + " " + content; },
        .navigation =
            [&](WebRequest request, std::function<void(bool)> decide) {
                asked.push_back(request.url);
                decide(request.url.find("blocked") == std::string::npos);
            },
    };
    auto engine = detail::makeWebEngine(events, [](std::function<void()> f) { f(); });
    CHECK(engine != nullptr);
    if (!engine) return;
    // 400 x 200 px at scale 2 (200 x 100 points), at 60, 40 px; only its top half shown.
    engine->resize(400, 200, 2);
    engine->place(60, 40);
    engine->clip(kompoz::Rect{60, 40, 400, 100});
    engine->load(WebContent::Data{.data = "<html><head><title>Kompoz</title></head>"
                                          "<body style='margin:0;background:#ff0000'><div style='width:100px;height:100px;background:#0000ff'></div></body></html>"});
    CHECK(pump(30000, [&] { return title == "Kompoz"; }));
    NSView* clip = root.subviews.count == 1 ? root.subviews[0] : nil;
    WKWebView* web = clip && clip.subviews.count == 1 && [clip.subviews[0] isKindOfClass:WKWebView.class] ? (WKWebView*)clip.subviews[0] : nil;
    CHECK(web != nil);
    if (!web) return;
    std::printf("  cut to %s, page at %s\n", NSStringFromRect(clip.frame).UTF8String, NSStringFromRect(web.frame).UTF8String);
    CHECK(sameRect(clip.frame, NSMakeRect(30, 20, 200, 50)) && sameRect(web.frame, NSMakeRect(0, 0, 200, 100)));
    // Its colors where the page has them (a snapshot of the page, in points).
    pump(500);
    NSMutableArray<NSImage*>* shots = [NSMutableArray array];  // (what the snapshot gives)
    [web takeSnapshotWithConfiguration:nil completionHandler:^(NSImage* image, NSError*) { [shots addObject:image ?: [NSImage new]]; }];
    CHECK(pump(10000, [&] { return shots.count > 0; }));
    NSImage* shot = shots.firstObject;
    if (shot && shot.size.width > 0) {
        NSBitmapImageRep* rep = [[NSBitmapImageRep alloc] initWithCGImage:[shot CGImageForProposedRect:nil context:nil hints:nil]];
        double k = rep.pixelsWide / 200.0;
        auto rgb = [&](int x, int y) {
            NSColor* c = [[rep colorAtX:NSInteger(x * k) y:NSInteger(y * k)] colorUsingColorSpace:NSColorSpace.sRGBColorSpace];
            return std::array<int, 3>{int(std::lround(c.redComponent * 255)), int(std::lround(c.greenComponent * 255)), int(std::lround(c.blueComponent * 255))};
        };
        // (near: the snapshot's colors come through its color space, sRGB's blue as 4 51 255)
        auto alike = [](std::array<int, 3> a, std::array<int, 3> b) {
            return std::abs(a[0] - b[0]) < 64 && std::abs(a[1] - b[1]) < 64 && std::abs(a[2] - b[2]) < 64;
        };
        std::printf("  (50, 50) %d %d %d, (150, 80) %d %d %d\n", rgb(50, 50)[0], rgb(50, 50)[1], rgb(50, 50)[2], rgb(150, 80)[0], rgb(150, 80)[1], rgb(150, 80)[2]);
        CHECK(alike(rgb(50, 50), {0, 0, 255}) && alike(rgb(150, 80), {255, 0, 0}));
    }
    // A script's value, as JSON.
    std::string value;
    engine->evaluateJavaScript("1 + 2", [&](std::string v) { value = std::move(v); });
    CHECK(pump(10000, [&] { return value == "3"; }));
    // The JS bridge's message, the console's.
    engine->setJsBridge("kmpJsBridge");
    engine->evaluateJavaScript("window.kmpJsBridge.callNative('Greet', 'hi', function () {})", {});
    CHECK(pump(10000, [&] { return jsMessage.find("\"methodName\":\"Greet\"") != std::string::npos; }));
    engine->setConsoleCapture(true);
    engine->evaluateJavaScript("console.log('merhaba', 2)", {});
    CHECK(pump(10000, [&] { return console == "log merhaba 2"; }));
    // A navigation the interceptor stops: asked, and the page stays.
    engine->setIntercepting(true);
    engine->evaluateJavaScript("location.href = 'https://example.com/blocked'", {});
    CHECK(pump(10000, [&] { return std::find(asked.begin(), asked.end(), "https://example.com/blocked") != asked.end(); }));
    pump(1000);
    CHECK(title == "Kompoz");
    // Its session kept (macOS 12: WebKit's interaction state).
    if (@available(macOS 12.0, *)) CHECK(engine->saveState().has_value());
    // Cookies: set, read, removed.
    auto store = detail::webCookieStore();
    CHECK(store != nullptr);
    if (store) {
        bool set = false, removed = false;
        std::optional<std::vector<Cookie>> got, left;
        store->set("https://example.com", Cookie{.name = "kompoz", .value = "1"}, [&] { set = true; });
        CHECK(pump(10000, [&] { return set; }));
        store->get("https://example.com", [&](std::vector<Cookie> c) { got = std::move(c); });
        CHECK(pump(10000, [&] { return got.has_value(); }));
        CHECK(got && got->size() == 1 && (*got)[0].name == "kompoz" && (*got)[0].value == "1");
        store->remove("https://example.com", [&] { removed = true; });
        CHECK(pump(10000, [&] { return removed; }));
        store->get("https://example.com", [&](std::vector<Cookie> c) { left = std::move(c); });
        CHECK(pump(10000, [&] { return left.has_value(); }));
        CHECK(left && left->empty());
    }
    // Gone, its view with it.
    engine.reset();
    CHECK(root.subviews.count == 0);
    [window close];
}

// The video player's engine on AVFoundation: a little H.264 and AAC movie (tests/data/red.mp4:
// red, 64x48, 24 fps, two seconds, stereo at 44.1 kHz) opened (what is known of it, its first frame
// red), scaled, sought, played to its end at twice the speed; a file that isn't media, and one that
// isn't there, said so.
void videoIsPlayedByAVFoundation() {
    std::printf("video played by AVFoundation\n");
    namespace fs = std::filesystem;
    video_av::init();
    auto post = [&](std::function<void()> f) {
        dispatch_async(dispatch_get_main_queue(), ^{
            f();
        });
    };
    auto until = [&](const std::function<bool()>& done, double seconds) { return pump(int(seconds * 1000), done); };
    std::optional<detail::VideoEngine::Info> info;
    std::optional<VideoPlayerError> error;
    int frames = 0, seeked = 0, ended = 0;
    detail::VideoEngine::Events events{
        .frame = [&] { ++frames; },
        .info = [&](detail::VideoEngine::Info i) { info = i; },
        .seeked = [&] { ++seeked; },
        .ended = [&] { ++ended; },
        .error = [&](VideoPlayerError e) { error = e; },
    };
    std::unique_ptr<detail::VideoEngine> engine = detail::makeVideoEngine({}, events, post);
    CHECK(engine != nullptr);
    if (!engine) return;
    std::vector<uint8_t> rgba;
    int w = 0, h = 0;
    // Opened: paused on its first frame, what it is told.
    engine->open(KOMPOZ_TEST_DATA "red.mp4");
    CHECK(until([&] { return info && frames > 0; }, 10));
    if (info) {
        std::printf("  %dx%d, %.2f s, %.1f fps, %d channels at %d Hz, %s\n", info->width, info->height, info->duration, info->frameRate,
                    info->audioChannels, info->audioSampleRate, info->mimeType.value_or("?").c_str());
        CHECK(info->width == 64 && info->height == 48 && std::abs(info->duration - 2.0) < 0.1);
        CHECK(std::abs(info->frameRate - 24) < 0.01f && info->audioChannels == 2 && info->audioSampleRate == 44100);
    }
    CHECK(engine->lastFrame(rgba, w, h) && w == 64 && h == 48 && rgba.size() == 64u * 48 * 4);
    if (rgba.size() >= 4) CHECK(rgba[0] > 200 && rgba[1] < 60 && rgba[2] < 60 && rgba[3] == 255);  // (red, opaque)
    // Scaled down for a smaller surface, played: its frames that size.
    engine->setOutputSize(32, 24);
    engine->play();
    CHECK(until([&] { return engine->lastFrame(rgba, w, h) && w == 32 && h == 24; }, 3));
    // Sought: there once it says so.
    engine->pause();
    engine->seek(1.0);
    CHECK(until([&] { return seeked > 0; }, 5));
    CHECK(std::abs(engine->position() - 1.0) < 0.1);
    // From the start at twice the speed: at its end in about a second.
    engine->seek(0);
    CHECK(until([&] { return seeked > 1; }, 5));
    engine->setRate(2);
    auto start = std::chrono::steady_clock::now();
    engine->play();
    CHECK(until([&] { return ended > 0; }, 5));
    double took = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    std::printf("  at its end in %.2f s at twice the speed\n", took);
    CHECK(took < 1.6);
    CHECK(!error);
    // Not media: the coding's error; not there: the source's.
    fs::path dir = fs::temp_directory_path() / ("kompoz-video-" + std::to_string(getpid()));
    fs::create_directories(dir);
    fs::path text = dir / "notes.txt";
    std::ofstream(text) << "not a video at all, just some words";
    engine->open(text.string());
    CHECK(until([&] { return error.has_value(); }, 5));
    CHECK(error && std::holds_alternative<VideoPlayerError::CodecError>(error->kompoz_value));
    if (error) std::printf("  not media: %s\n", error->message().c_str());
    error.reset();
    engine->open((dir / "missing.mp4").string());
    CHECK(until([&] { return error.has_value(); }, 5));
    CHECK(error && std::holds_alternative<VideoPlayerError::SourceError>(error->kompoz_value));
    if (error) std::printf("  not there: %s\n", error->message().c_str());
    engine.reset();
    fs::remove_all(dir);
}

} // namespace

int main() {
    setvbuf(stdout, nullptr, _IOLBF, 0);  // what failed seen before a crash
    @autoreleasepool {
        [NSApplication sharedApplication];
        [NSApp setActivationPolicy:NSApplicationActivationPolicyAccessory];
        [NSApp finishLaunching];
        webViewShowsPages();
        videoIsPlayedByAVFoundation();
    }
    std::printf("%d checks, %d failed\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
