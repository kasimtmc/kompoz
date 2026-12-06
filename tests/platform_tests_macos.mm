// Tests of the macOS platform code that runs without the app's window: WebView's engine on WebKit's
// WKWebView, in a window of the tests' own: the page laid where the WebView is and cut to its part
// shown (its colors where the page has them, in a snapshot), its title, a script run, the JS
// bridge's message, the console's, a navigation the interceptor stops, the saved state, cookies set,
// read and removed, and its view gone with it.

#include "test_http_server.hpp"
#include "test_session_listener.hpp"

#include "../platform/common/audio_effects.hpp"
#include "../platform/macos/video_av.hpp"
#include "../platform/macos/webview_wk.hpp"
#include "kompoz/media_session.hpp"
#include "kompoz/videoplayer.hpp"
#include "kompoz/webview.hpp"

#import <AppKit/AppKit.h>
#import <AVFoundation/AVFoundation.h>
#import <MediaPlayer/MediaPlayer.h>
#import <CoreAudio/CoreAudio.h>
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

// Whether the Mac has a sound output (a default output device).
bool hasSoundOutput() {
    AudioObjectPropertyAddress address{kAudioHardwarePropertyDefaultOutputDevice, kAudioObjectPropertyScopeGlobal, kAudioObjectPropertyElementMain};
    AudioDeviceID device = kAudioObjectUnknown;
    UInt32 size = sizeof device;
    return AudioObjectGetPropertyData(kAudioObjectSystemObject, &address, 0, nullptr, &size, &device) == noErr && device != kAudioObjectUnknown;
}

} // namespace
// (the shared checks at file scope: they include standard headers; they use this file's CHECK)
#include "test_offline_downloads.hpp"
#include "test_video_thumbnails.hpp"
namespace {

// The media player's engine on AVFoundation: a little H.264 and AAC movie (tests/data/red.mp4:
// red, 64x48, 24 fps, two seconds, stereo at 44.1 kHz) opened (what is known of it, its first frame
// red), scaled, sought (exactly, and to a key frame), looped by the player, played to its end at
// twice the speed with the pitch shifted; over HTTP with request headers (through the proxy);
// tests/data/tracks.mp4's two sound tracks and subtitles listed and chosen, the subtitles' text
// told; a file that isn't media, and one that isn't there, said so.
void videoIsPlayedByAVFoundation() {
    std::printf("video played by AVFoundation\n");
    namespace fs = std::filesystem;
    video_av::init();
    std::unique_ptr<detail::PlaybackEngine> engine = detail::makePlaybackEngine({});
    CHECK(engine != nullptr);
    if (!engine) return;
    // (the session's events come on the main thread: waited for with the app's events)
    auto until = [&](SessionHeard& heard, const std::function<bool()>& done, double seconds) {
        return pump(int(seconds * 1000), [&] {
            std::lock_guard l(heard.lock);
            return done();
        });
    };
    auto heard = std::make_shared<SessionHeard>();
    std::unique_ptr<detail::PlaybackSession> session = engine->open(KOMPOZ_TEST_DATA "red.mp4", heard, {});
    std::vector<uint8_t> rgba;
    int w = 0, h = 0;
    // Opened: paused on its first frame, what it is told.
    CHECK(until(*heard, [&] { return heard->info && heard->frames > 0; }, 10));
    if (heard->info) {
        const detail::MediaInfo& i = *heard->info;
        std::printf("  %dx%d, %lld ms, %.1f fps, %d channels at %d Hz, %s\n", i.width, i.height, (long long)i.durationMs, i.frameRate.value_or(0),
                    i.audioChannels.value_or(0), i.audioSampleRate.value_or(0), i.mimeType.value_or("?").c_str());
        CHECK(i.width == 64 && i.height == 48 && std::abs(i.durationMs - 2000) < 100 && i.hasAudio);
        CHECK(i.frameRate && std::abs(*i.frameRate - 24) < 0.01f && i.audioChannels == 2 && i.audioSampleRate == 44100);
    }
    CHECK(session->lastFrame(rgba, w, h) && w == 64 && h == 48 && rgba.size() == 64u * 48 * 4);
    if (rgba.size() >= 4) CHECK(rgba[0] > 200 && rgba[1] < 60 && rgba[2] < 60 && rgba[3] == 255);  // (red, opaque)
    // Scaled down for a smaller surface, played: its frames that size, counted.
    session->setOutputSize(32, 24);
    session->play();
    CHECK(until(*heard, [&] { return session->lastFrame(rgba, w, h) && w == 32 && h == 24; }, 3));
    // Sought exactly while paused: there once it says so, the frame shown that one's.
    session->pause();
    session->seekTo(1000);
    CHECK(until(*heard, [&] { return heard->seeks > 0; }, 5));
    CHECK(std::abs(session->positionMs() - 1000) < 50 && heard->landed == 1000);
    CHECK(until(*heard, [&] { auto at = session->displayedFrameMs(); return at && std::abs(*at - 1000) <= 42; }, 2));
    CHECK(session->stats().renderedFrames > 0);
    // Looped by the player: from near its end around to the start, said as a loop, not an end.
    session->setLooping(true);
    session->seekTo(1800);
    CHECK(until(*heard, [&] { return heard->seeks > 1; }, 5));
    session->play();
    CHECK(until(*heard, [&] { return heard->loops > 0; }, 5));
    CHECK(heard->ends == 0);
    session->pause();
    session->setLooping(false);
    // From the start at twice the speed, the pitch shifted with it: at its end in about a second.
    int seeks = heard->seeks;
    session->seekTo(0);
    CHECK(until(*heard, [&] { return heard->seeks > seeks; }, 5));
    session->setPreservesPitch(false);
    session->setRate(2);
    auto start = std::chrono::steady_clock::now();
    session->play();
    CHECK(until(*heard, [&] { return heard->ends > 0; }, 5));
    double took = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    std::printf("  at its end in %.2f s at twice the speed\n", took);
    CHECK(took < 1.6);
    CHECK(!heard->error);
    session->release();
    // The audio effects, on the movie's 440 Hz tone: the tap a session's item gets, run by an
    // AVAssetReader (it needs no sound output; CI's Macs have none), and the session's own where
    // there is one: the level measured after them; +6 dB of loudness 6 dB up, a -12 dB band on
    // 440 Hz 12 dB down, the same band on 5 kHz nothing.
    {
        auto tapLevel = [](float gainDb, std::vector<EqualizerBand> bands) {
            auto fx = std::make_shared<platform::AudioEffects>();
            fx->set(gainDb, std::move(bands));
            AVURLAsset* asset = [AVURLAsset URLAssetWithURL:[NSURL fileURLWithPath:@KOMPOZ_TEST_DATA "red.mp4"] options:nil];
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
            AVAssetTrack* track = [asset tracksWithMediaType:AVMediaTypeAudio].firstObject;
#pragma clang diagnostic pop
            AVAssetReader* reader = [AVAssetReader assetReaderWithAsset:asset error:nil];
            if (!track || !reader) return -300.f;
            AVAssetReaderAudioMixOutput* out = [AVAssetReaderAudioMixOutput
                assetReaderAudioMixOutputWithAudioTracks:@[track]
                                           audioSettings:@{AVFormatIDKey: @(kAudioFormatLinearPCM), AVLinearPCMBitDepthKey: @32, AVLinearPCMIsFloatKey: @YES,
                                                           AVLinearPCMIsNonInterleaved: @NO, AVLinearPCMIsBigEndianKey: @NO}];
            out.audioMix = video_av::effectsMix(fx, track);
            if (!out.audioMix) return -400.f;
            [reader addOutput:out];
            [reader startReading];
            // (the first second: the tone steady, before the end's padding)
            while (CMSampleBufferRef buffer = [out copyNextSampleBuffer]) {
                double at = CMTimeGetSeconds(CMSampleBufferGetPresentationTimeStamp(buffer));
                CFRelease(buffer);
                if (at > 1) break;
            }
            [reader cancelReading];
            return fx->levelDb().value_or(-200);
        };
        float flat = tapLevel(0, {}), louder = tapLevel(6, {}), cut = tapLevel(0, {{440, -12}}), away = tapLevel(0, {{5000, -12}});
        std::printf("  the tap's level %.2f dB; +6 dB loudness %.2f, -12 dB at 440 Hz %.2f, at 5 kHz %.2f\n", flat, louder, cut, away);
        CHECK(flat > -40 && flat < 0);
        CHECK(std::abs(louder - flat - 6) < 0.3 && std::abs(cut - flat + 12) < 0.5 && std::abs(away - flat) < 0.3);
    }
    if (!hasSoundOutput()) {
        std::printf("  (no sound output here: a session's effects not measured)\n");
    } else {
        auto effectsHeard = std::make_shared<SessionHeard>();
        session = engine->open(KOMPOZ_TEST_DATA "red.mp4", effectsHeard, {});
        CHECK(until(*effectsHeard, [&] { return effectsHeard->info.has_value(); }, 10));
        session->setLooping(true);
        session->setAudioEffects(0, {});
        session->play();
        auto level = [&] {
            pump(400);  // (buffers through the new ones)
            return session->outputLevelDb().value_or(-200);
        };
        level();  // (the sound settled first: its first buffers start it)
        float flat = level();
        session->setAudioEffects(6, {});
        float louder = level();
        session->setAudioEffects(0, {{440, -12}});
        float cut = level();
        session->setAudioEffects(0, {{5000, -12}});
        float away = level();
        std::printf("  level %.2f dB; +6 dB loudness %.2f, -12 dB at 440 Hz %.2f, at 5 kHz %.2f\n", flat, louder, cut, away);
        CHECK(flat > -40 && flat < 0);
        CHECK(std::abs(louder - flat - 6) < 0.3 && std::abs(cut - flat + 12) < 0.5 && std::abs(away - flat) < 0.3);
        session->release();
    }
    // HLS and DASH (tests/data/hls, tests/data/dash: red.mp4's movie in segments of a second) over
    // HTTP with request headers (through the proxy: the playlists and the segments given them): what
    // is known of it, its first frame red, played to its end. (AVFoundation plays no DASH: an .mpd
    // fails at once, the source's error, as on Nucleus's macOS.)
    {
        auto files = TestHttpServer::folder(KOMPOZ_TEST_DATA "hls", "/hls");
        files.merge(TestHttpServer::folder(KOMPOZ_TEST_DATA "dash", "/dash"));
        TestHttpServer server(std::move(files));
        for (const char* manifest : {"/hls/master.m3u8", "/dash/red.mpd"}) {
            auto streamHeard = std::make_shared<SessionHeard>();
            session = engine->open(server.url(manifest), streamHeard, {{"X-Kompoz", "1"}});
            CHECK(until(*streamHeard, [&] { return (streamHeard->info && streamHeard->frames > 0) || streamHeard->error; }, 10));
            if (streamHeard->error) std::printf("  %s: %s\n", manifest, streamHeard->error->second.c_str());
            if (std::string(manifest).ends_with(".mpd")) {
                CHECK(streamHeard->error && streamHeard->error->first == detail::SessionErrorKind::Source);
                session->release();
                continue;
            }
            if (streamHeard->info) {
                std::printf("  %s: %dx%d, %lld ms\n", manifest, streamHeard->info->width, streamHeard->info->height, (long long)streamHeard->info->durationMs);
                CHECK(streamHeard->info->width == 64 && streamHeard->info->height == 48 && std::abs(streamHeard->info->durationMs - 2000) < 150);
            }
            CHECK(until(*streamHeard, [&] { return session->lastFrame(rgba, w, h) && rgba.size() >= 4 && rgba[0] > 200 && rgba[1] < 60 && rgba[2] < 60; }, 3));
            session->play();
            CHECK(until(*streamHeard, [&] { return streamHeard->ends > 0; }, 6));
            CHECK(!streamHeard->error);
            session->release();
        }
        std::vector<std::string> paths = server.paths();
        CHECK(std::count(paths.begin(), paths.end(), std::string("/hls/red1.ts")) > 0);
        CHECK(server.header("x-kompoz") == "1");
    }
    // (NSURLSession downloading)
    downloadsArePlayedOffline(*engine, fs::temp_directory_path() / "kompoz-downloads-test",
                              [](const std::function<bool()>& done, double seconds) { return pump(int(seconds * 1000), done); });
    thumbnailsAreTheFramesAtTheirTimes([](const std::function<bool()>& done, double seconds) { return pump(int(seconds * 1000), done); });
    // The system's media controls: Now Playing shows the state, nothing once released.
    {
        std::shared_ptr<PlatformMediaSession> media = platformMediaSession();
        media->start([](SessionCommand) {});
        media->update({.title = "Sintel", .artist = "Blender", .playing = true, .positionMs = 12000, .durationMs = 52000, .hasNext = true});
        NSDictionary* info = [MPNowPlayingInfoCenter defaultCenter].nowPlayingInfo;
        CHECK([info[MPMediaItemPropertyTitle] isEqualToString:@"Sintel"] && [info[MPMediaItemPropertyArtist] isEqualToString:@"Blender"]);
        CHECK([info[MPMediaItemPropertyPlaybackDuration] doubleValue] == 52.0 && [info[MPNowPlayingInfoPropertyElapsedPlaybackTime] doubleValue] == 12.0);
        CHECK([MPNowPlayingInfoCenter defaultCenter].playbackState == MPNowPlayingPlaybackStatePlaying);
        CHECK([MPRemoteCommandCenter sharedCommandCenter].nextTrackCommand.enabled && ![MPRemoteCommandCenter sharedCommandCenter].previousTrackCommand.enabled);
        media->release();
        CHECK([MPNowPlayingInfoCenter defaultCenter].nowPlayingInfo == nil);
    }
    // Over HTTP with request headers: through the proxy, the server given them.
    {
        std::ifstream in(KOMPOZ_TEST_DATA "red.mp4", std::ios::binary);
        TestHttpServer server(std::string(std::istreambuf_iterator<char>(in), {}));
        auto overHttp = std::make_shared<SessionHeard>();
        session = engine->open(server.url("/movies/red.mp4"), overHttp, {{"Authorization", "Bearer k"}});
        CHECK(until(*overHttp, [&] { return overHttp->info && overHttp->frames > 0; }, 10));
        CHECK(server.header("authorization") == "Bearer k" && !overHttp->error);
        if (overHttp->error) std::printf("  over HTTP: %s\n", overHttp->error->second.c_str());
        session->release();
    }
    // Tracks: two sound tracks (the stream's default playing), subtitles off until chosen (AVFoundation
    // offers their forced-only part too), their text told; key frames one a second, a seek to the
    // nearest landing on one.
    auto tracksHeard = std::make_shared<SessionHeard>();
    session = engine->open(KOMPOZ_TEST_DATA "tracks.mp4", tracksHeard, {});
    auto of = [&](TrackType type) {
        std::vector<MediaTrack> out;
        for (const MediaTrack& t : tracksHeard->tracks)
            if (t.type == type) out.push_back(t);
        return out;
    };
    CHECK(until(*tracksHeard, [&] { return tracksHeard->info && of(TrackType::AUDIO).size() == 2 && !of(TrackType::TEXT).empty(); }, 10));
    for (const MediaTrack& t : tracksHeard->tracks)
        std::printf("  track %s %s %s%s\n", t.id.c_str(), t.label.value_or("").c_str(), t.language.value_or("").c_str(), t.selected ? " (selected)" : "");
    std::vector<MediaTrack> audio = of(TrackType::AUDIO), subtitles = of(TrackType::TEXT);
    if (audio.size() == 2 && !subtitles.empty()) {
        CHECK(audio[0].selected != audio[1].selected && std::none_of(subtitles.begin(), subtitles.end(), [](const MediaTrack& t) { return t.selected; }));
        int first = audio[0].selected ? 0 : 1, other = 1 - first;
        session->setSeekMode(SeekMode::CLOSEST_SYNC);
        session->seekTo(1300);
        CHECK(until(*tracksHeard, [&] { return tracksHeard->seeks > 0; }, 5));
        CHECK(tracksHeard->landed == 1000 && std::abs(session->positionMs() - 1000) < 50);
        session->seekTo(300);
        CHECK(until(*tracksHeard, [&] { return tracksHeard->seeks > 1; }, 5));
        CHECK(tracksHeard->landed == 0);
        session->setSeekMode(SeekMode::EXACT);
        session->selectTrack(audio[size_t(other)].id);
        session->selectTrack(subtitles[0].id);
        CHECK(until(*tracksHeard, [&] { auto a = of(TrackType::AUDIO), t = of(TrackType::TEXT); return a.size() == 2 && a[size_t(other)].selected && !t.empty() && t[0].selected; }, 5));
        session->play();
        CHECK(until(*tracksHeard, [&] { return tracksHeard->cues == std::vector<std::string>{"Merhaba"}; }, 5));
        CHECK(until(*tracksHeard, [&] { return tracksHeard->cues.empty(); }, 5));
        session->clearTrackSelection(TrackType::TEXT);
        session->clearTrackSelection(TrackType::AUDIO);
        CHECK(until(*tracksHeard, [&] {
            auto a = of(TrackType::AUDIO), t = of(TrackType::TEXT);
            return a.size() == 2 && a[size_t(first)].selected && std::none_of(t.begin(), t.end(), [](const MediaTrack& m) { return m.selected; });
        }, 5));
    }
    session->release();
    // Not media: the source's error (not recognised); not there: the source's too.
    fs::path dir = fs::temp_directory_path() / ("kompoz-video-" + std::to_string(getpid()));
    fs::create_directories(dir);
    fs::path text = dir / "notes.txt";
    std::ofstream(text) << "not a video at all, just some words";
    auto notMedia = std::make_shared<SessionHeard>();
    session = engine->open(text.string(), notMedia, {});
    CHECK(until(*notMedia, [&] { return notMedia->error.has_value(); }, 5));
    CHECK(notMedia->error && notMedia->error->first == detail::SessionErrorKind::Source);
    if (notMedia->error) std::printf("  not media: %s\n", notMedia->error->second.c_str());
    session->release();
    auto missing = std::make_shared<SessionHeard>();
    session = engine->open((dir / "missing.mp4").string(), missing, {});
    CHECK(until(*missing, [&] { return missing->error.has_value(); }, 5));
    CHECK(missing->error && missing->error->first == detail::SessionErrorKind::Source);
    session.reset();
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
