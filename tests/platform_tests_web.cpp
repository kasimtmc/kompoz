// Tests of the web platform code that runs without the app: WebView's engine on an <iframe> in the
// browser (emrun): its box at the part of it shown over the canvas and its page at its place, its
// title (and as a script changes it), scripts' values as JSON, the JS bridge's message, the
// console's, its history going back and forward, cookies of the page's origin set, read and
// removed, and its iframe gone with it.
//   emrun --browser chrome build-web/kompoz_platform_tests.html

#include "../platform/web/video_html.hpp"
#include "../platform/web/webview_iframe.hpp"
#include "kompoz/media_downloads.hpp"
#include "kompoz/media_session.hpp"
#include "kompoz/videoplayer.hpp"
#include "kompoz/webview.hpp"

#include <emscripten.h>

#include "test_session_listener.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

using namespace kompoz;

namespace {

int checks = 0, failures = 0;
#define CHECK(c)                                                                \
    do {                                                                        \
        ++checks;                                                               \
        if (!(c)) {                                                             \
            ++failures;                                                         \
            std::printf("  %s:%d: CHECK(%s) failed\n", __FILE__, __LINE__, #c); \
        }                                                                       \
    } while (0)

// The browser's loop for `ms` milliseconds, or until `done`.
bool pump(int ms, const std::function<bool()>& done = {}) {
    double end = emscripten_get_now() + ms;
    while (emscripten_get_now() < end) {
        if (done && done()) return true;
        emscripten_sleep(10);
    }
    return done && done();
}

void webViewShowsPages() {
    std::printf("iframe\n");
    webiframe::init();
    std::string title, jsMessage, console;
    bool back = false, forward = false;
    detail::WebEngine::Events events{
        .titleChanged = [&](std::string t) { title = std::move(t); },
        .historyChanged = [&](bool b, bool f) { back = b, forward = f; },
        .jsMessage = [&](std::string m) { jsMessage = std::move(m); },
        .console = [&](std::string level, std::string content, std::optional<std::string>, int) { console = level + " " + content; },
    };
    auto engine = detail::makeWebEngine(events, [](std::function<void()> f) { f(); });
    CHECK(engine != nullptr);
    if (!engine) return;
    // 400 x 200 px at scale 2 (200 x 100 CSS px), at 60, 40 px over the canvas; only its top half shown.
    engine->resize(400, 200, 2);
    engine->place(60, 40);
    engine->clip(Rect{60, 40, 400, 100});
    engine->setJsBridge("kmpJsBridge");
    engine->setConsoleCapture(true);
    engine->load(WebContent::Data{.data = "<html><head><title>Kompoz</title></head><body style='margin:0;height:2000px'>sayfa</body></html>"});
    CHECK(pump(10000, [&] { return title == "Kompoz"; }));
    // (where the canvas moves, emrun's page growing with the output, the box follows it on the next frame)
    std::string box;
    pump(2000, [&] {
        box = emscripten_run_script_string(
            "(() => { const c = document.getElementById('canvas').getBoundingClientRect(), v = Object.values(Module.kompozWebViews)[0];"
            " const b = v.box.getBoundingClientRect(), f = v.frame.getBoundingClientRect();"
            " return [b.left - c.left, b.top - c.top, b.width, b.height, f.left - b.left, f.top - b.top, f.width, f.height].map(Math.round).join(' '); })()");
        return box == "30 20 200 50 0 0 200 100";
    });
    std::printf("  box and page: %s\n", box.c_str());
    CHECK(box == "30 20 200 50 0 0 200 100");
    // Scripts' values as JSON.
    std::string value;
    engine->evaluateJavaScript("1 + 2", [&](std::string v) { value = std::move(v); });
    CHECK(pump(5000, [&] { return value == "3"; }));
    engine->evaluateJavaScript("'ğ' + document.body.textContent", [&](std::string v) { value = std::move(v); });
    CHECK(pump(5000, [&] { return value == "\"ğsayfa\""; }));
    // Its title as a script changes it; the JS bridge's message, the console's.
    engine->evaluateJavaScript("document.title = 'Değişti'", {});
    CHECK(pump(5000, [&] { return title == "Değişti"; }));
    engine->evaluateJavaScript("window.kmpJsBridge.callNative('Greet', 'hi', function () {})", {});
    CHECK(pump(5000, [&] { return jsMessage.find("\"methodName\":\"Greet\"") != std::string::npos; }));
    engine->evaluateJavaScript("console.log('merhaba', 2)", {});
    CHECK(pump(5000, [&] { return console == "log merhaba 2"; }));
    // Its scroll, kept.
    engine->evaluateJavaScript("window.scrollTo(0, 300)", {});
    CHECK(pump(5000, [&] { return engine->scrollOffset() == std::pair<int, int>{0, 300}; }));
    // Its history: another page, back, forward.
    engine->load(WebContent::Data{.data = "<html><head><title>İkinci</title></head><body>2</body></html>"});
    CHECK(pump(10000, [&] { return title == "İkinci" && back && !forward; }));
    engine->goBack();
    CHECK(pump(10000, [&] { return title == "Kompoz" && !back && forward; }));
    engine->goForward();
    CHECK(pump(10000, [&] { return title == "İkinci" && back && !forward; }));
    // Cookies of the page's origin.
    std::string origin = emscripten_run_script_string("location.origin");
    auto store = detail::webCookieStore();
    CHECK(store != nullptr);
    if (store) {
        bool set = false, removed = false;
        std::optional<std::vector<Cookie>> got, left;
        store->set(origin, Cookie{.name = "kompoz", .value = "1"}, [&] { set = true; });
        CHECK(pump(5000, [&] { return set; }));
        store->get(origin, [&](std::vector<Cookie> c) { got = std::move(c); });
        CHECK(pump(5000, [&] { return got.has_value(); }));
        CHECK(got && got->size() == 1 && (*got)[0].name == "kompoz" && (*got)[0].value == "1");
        store->remove(origin, [&] { removed = true; });
        CHECK(pump(5000, [&] { return removed; }));
        store->get(origin, [&](std::vector<Cookie> c) { left = std::move(c); });
        CHECK(pump(5000, [&] { return left.has_value(); }));
        CHECK(left && left->empty());
    }
    // Gone, its iframe with it.
    engine.reset();
    CHECK(std::string(emscripten_run_script_string("String(document.querySelectorAll('iframe').length)")) == "0");
}

} // namespace

// The media player's engine on the browser's <video>: a little H.264 and AAC movie
// (tests/data/red.mp4: red, 64x48, two seconds) given from the app's file system (a blob), by URL
// (beside the page) and by URL with request headers (fetched with them, then a blob): opened (its
// size and duration, its first frame red), scaled, sought, looped by the element, played to its end
// at twice the speed; a file that isn't media, and ones that aren't there, said so.
void videoIsPlayedByTheBrowser() {
    std::printf("video played by the browser\n");
    videohtml::init();
    std::unique_ptr<detail::PlaybackEngine> engine = detail::makePlaybackEngine({});
    CHECK(engine != nullptr);
    if (!engine) return;
    CHECK(engine->assetUri("v.mp4") == "v.mp4");
    // (single-threaded: the session's events come from the browser's loop, waited for with it)
    auto until = [&](const std::function<bool()>& done, int ms) { return pump(ms, done); };
    auto beside = [](const char* name) {
        char* page = static_cast<char*>(EM_ASM_PTR({ return stringToNewUTF8(new URL(UTF8ToString($0), location.href).href); }, name));
        std::string url = page;
        std::free(page);
        return url;
    };
    std::vector<uint8_t> rgba;
    int w = 0, h = 0;
    for (int source = 0; source < 3; ++source) {
        const char* how[] = {"a blob", "a URL", "a URL with headers"};
        auto heard = std::make_shared<SessionHeard>();
        std::unique_ptr<detail::PlaybackSession> session =
            source == 0 ? engine->open("/red.mp4", heard, {}) : engine->open(beside("red.mp4"), heard, source == 2 ? std::map<std::string, std::string>{{"X-Kompoz", "1"}} : std::map<std::string, std::string>{});
        // Opened: paused on its first frame (red, once the browser has it drawn), what it is told.
        CHECK(until([&] { return heard->info && heard->frames > 0; }, 10000));
        if (heard->info) {
            std::printf("  %s: %dx%d, %lld ms\n", how[source], heard->info->width, heard->info->height, (long long)heard->info->durationMs);
            CHECK(heard->info->width == 64 && heard->info->height == 48 && std::abs(heard->info->durationMs - 2000) < 100);
        }
        auto red = [&] { return session->lastFrame(rgba, w, h) && w == 64 && h == 48 && rgba[0] > 200 && rgba[1] < 60 && rgba[2] < 60 && rgba[3] == 255; };
        CHECK(until(red, 2000));
        // Scaled down for a smaller surface, played: its frames that size.
        session->setOutputSize(32, 24);
        session->play();
        CHECK(until([&] { return session->lastFrame(rgba, w, h) && w == 32 && h == 24; }, 3000));
        // Sought: there once it says so (emrun's server gives no ranges: a URL there can't be
        // sought, its seek said done at once, where it is; a blob can).
        session->pause();
        session->seekTo(1000);
        CHECK(until([&] { return heard->seeks > 0; }, 5000));
        if (source != 1) CHECK(std::abs(session->positionMs() - 1000) < 100 && std::abs(heard->landed - 1000) < 100);
        CHECK(!session->seeksToKeyFrames());  // (Chrome has no fastSeek: it seeks exactly)
        if (source == 0) {
            // Looped by the element: from near its end around to the start, said as a loop, not an end.
            session->setLooping(true);
            session->seekTo(1800);
            CHECK(until([&] { return heard->seeks > 1; }, 5000));
            session->play();
            CHECK(until([&] { return heard->loops > 0; }, 5000));
            CHECK(heard->ends == 0);
            session->pause();
            session->setLooping(false);
            CHECK(session->stats().renderedFrames > 0);
        }
        // From the start at twice the speed, the pitch shifted: at its end in about a second.
        int seeks = heard->seeks;
        session->seekTo(0);
        CHECK(until([&] { return heard->seeks > seeks; }, 5000));
        session->setPreservesPitch(false);
        session->setRate(2);
        double start = emscripten_get_now();
        session->play();
        CHECK(until([&] { return heard->ends > 0; }, 5000));
        double took = (emscripten_get_now() - start) / 1000;
        std::printf("  at its end in %.2f s at twice the speed\n", took);
        CHECK(took < 1.6);
        CHECK(!heard->error);
        if (heard->error) std::printf("  error: %s\n", heard->error->second.c_str());
        session->release();
    }
    // The audio effects, on the movie's 440 Hz tone (looped meanwhile): a WebAudio graph made on the
    // first effect that isn't flat, the level measured after it; +6 dB of loudness 6 dB up, a -12 dB
    // band on 440 Hz 12 dB down, the same band on 5 kHz nothing.
    {
        auto heard = std::make_shared<SessionHeard>();
        auto session = engine->open("/red.mp4", heard, {});
        CHECK(until([&] { return heard->info.has_value(); }, 10000));
        session->setAudioEffects(0, {});
        CHECK(!session->outputLevelDb());  // (flat: no graph)
        session->setLooping(true);
        session->play();
        auto level = [&] {
            pump(400);  // (the analyser's window through the new ones)
            return session->outputLevelDb().value_or(-200);
        };
        session->setAudioEffects(6, {});
        float louder = level();
        session->setAudioEffects(0, {});
        float flat = level();
        session->setAudioEffects(0, {{440, -12}});
        float cut = level();
        session->setAudioEffects(0, {{5000, -12}});
        float away = level();
        std::printf("  level %.2f dB; +6 dB loudness %.2f, -12 dB at 440 Hz %.2f, at 5 kHz %.2f\n", flat, louder, cut, away);
        CHECK(flat > -40 && flat < 0);
        CHECK(std::abs(louder - flat - 6) < 0.5 && std::abs(cut - flat + 12) < 0.7 && std::abs(away - flat) < 0.5);
        session->release();
    }
    // HLS through hls.js and DASH through dash.js (kompoz::media_hls, media_smoothstreaming), with
    // request headers on every request: what is known of it, its first frame red, its variant a track,
    // played to its end; a stream that isn't there, the source's error.
    for (const char* manifest : {"hls/master.m3u8", "dash/red.mpd"}) {
        auto heard = std::make_shared<SessionHeard>();
        auto session = engine->open(beside(manifest), heard, {{"X-Kompoz", "1"}});
        CHECK(until([&] { return (heard->info && heard->frames > 0) || heard->error; }, 10000));
        if (heard->error) std::printf("  %s: %s\n", manifest, heard->error->second.c_str());
        if (heard->info) {
            std::printf("  %s: %dx%d, %lld ms\n", manifest, heard->info->width, heard->info->height, (long long)heard->info->durationMs);
            CHECK(heard->info->width == 64 && heard->info->height == 48 && std::abs(heard->info->durationMs - 2000) < 150);
        }
        CHECK(until([&] { return session->lastFrame(rgba, w, h) && rgba.size() >= 4 && rgba[0] > 200 && rgba[1] < 60 && rgba[2] < 60; }, 3000));
        CHECK(until([&] { return std::any_of(heard->tracks.begin(), heard->tracks.end(), [](const MediaTrack& t) { return t.id == "v:0" && t.width == 64; }); }, 3000));
        session->play();
        CHECK(until([&] { return heard->ends > 0; }, 6000));
        CHECK(!heard->error);
        session->release();
    }
    // Offline (MediaDownloads: Cache Storage): red.mp4 and the HLS copy downloaded with request
    // headers, listed, kept in localStorage's index; then played from the device, the server asked for
    // nothing more; removed.
    {
        std::string file = beside("red.mp4"), stream = beside("hls/master.m3u8");
        auto requests = [] { return EM_ASM_INT({ return performance.getEntriesByType('resource').filter(e => e.name.includes('red.mp4') || e.name.includes('/hls/')).length; }); };
        auto state = [](const std::string& uri) {
            for (const MediaDownload& d : MediaDownloads::downloads.value())
                if (d.uri == uri) return std::optional<MediaDownload>(d);
            return std::optional<MediaDownload>();
        };
        MediaDownloads::download(file, {{"X-Kompoz", "2"}});
        MediaDownloads::download(stream, {{"X-Kompoz", "2"}});
        CHECK(until([&] {
            auto a = state(file), b = state(stream);
            return a && b && a->state >= DownloadState::COMPLETED && b->state >= DownloadState::COMPLETED;
        }, 10000));
        for (const std::string& uri : {file, stream}) {
            auto d = state(uri);
            if (d) std::printf("  downloaded %s: %lld bytes %s\n", uri.c_str(), (long long)d->bytesDownloaded, d->error.value_or("").c_str());
            CHECK(d && d->state == DownloadState::COMPLETED && d->bytesDownloaded > 0 && d->bytesDownloaded == d->totalBytes);
        }
        CHECK(EM_ASM_INT({ return (localStorage.getItem('kompoz-media-downloads') || '').split('\n').filter(l => l.startsWith('2\t')).length; }) == 2);
        int before = requests();
        for (const std::string& uri : {file, stream}) {
            auto heard = std::make_shared<SessionHeard>();
            auto session = engine->open(uri, heard, {});
            CHECK(until([&] { return (heard->info && heard->frames > 0) || heard->error; }, 10000));
            if (heard->error) std::printf("  stored %s: %s\n", uri.c_str(), heard->error->second.c_str());
            CHECK(until([&] { return session->lastFrame(rgba, w, h) && rgba.size() >= 4 && rgba[0] > 200 && rgba[1] < 60 && rgba[2] < 60; }, 3000));
            session->play();
            CHECK(until([&] { return heard->ends > 0; }, 6000));
            CHECK(!heard->error);
            session->release();
        }
        std::printf("  requests to the server while playing the stored copies: %d\n", requests() - before);
        CHECK(requests() == before);
        MediaDownloads::remove(file);
        MediaDownloads::remove(stream);
        CHECK(MediaDownloads::downloads.value().empty());
        CHECK(until([] { return EM_ASM_INT({ return (localStorage.getItem('kompoz-media-downloads') || '') === '' ? 1 : 0; }) == 1; }, 2000));
    }
    // Thumbnails (loadVideoThumbnail: a <video> of its own): tests/data/frames.mp4 (80x60, 12 fps, 3 s;
    // frame n a gray of 8 + 7n) the frame containing each time, fitted to the bound by the canvas; the
    // last past the end; none for a stream or a file not there.
    {
        detail::VideoFrameGrabber grab = detail::videoFrameGrabber();
        CHECK(grab != nullptr);
        auto frameOf = [&](const std::string& uri, int64_t positionMs, int maxSize) {
            std::optional<std::optional<detail::VideoFrame>> got;
            grab(uri, positionMs, maxSize, {}, [&got](std::optional<detail::VideoFrame> f) { got = std::move(f); });
            until([&] { return got.has_value(); }, 10000);
            return got.value_or(std::nullopt);
        };
        for (int64_t at : {0, 500, 1040, 1500, 2083, 2500, 2950, 9000}) {
            std::optional<detail::VideoFrame> f = frameOf(beside("frames.mp4"), at, 320);
            int expected = std::min<int>(35, int(at * 12 / 1000)), number = -1;
            if (f) number = int(std::lround((f->rgba[(size_t(f->height / 2) * size_t(f->width) + size_t(f->width / 2)) * 4] - 8) / 7.0));
            if (f) std::printf("  thumbnail at %lld ms: %dx%d, frame %d (%d expected)\n", (long long)at, f->width, f->height, number, expected);
            CHECK(f && f->width == 80 && f->height == 60 && number == expected);
        }
        std::optional<detail::VideoFrame> fitted = frameOf(beside("frames.mp4"), 500, 40);
        CHECK(fitted && fitted->width == 40 && fitted->height == 30);
        CHECK(!frameOf(beside("hls/master.m3u8"), 0, 320) && !frameOf(beside("missing.mp4"), 0, 320));
    }
    // The system's media controls (navigator.mediaSession): what it shows, its actions as commands,
    // nothing once released.
    {
        std::shared_ptr<PlatformMediaSession> media = platformMediaSession();
        std::vector<std::string> commands;
        media->start([&](SessionCommand c) {
            if (std::holds_alternative<SessionCommand::SeekTo>(c.kompoz_value)) commands.push_back("seek to " + std::to_string(std::get<SessionCommand::SeekTo>(c.kompoz_value).positionMs));
            else if (std::holds_alternative<SessionCommand::SeekBy>(c.kompoz_value)) commands.push_back("seek by " + std::to_string(std::get<SessionCommand::SeekBy>(c.kompoz_value).offsetMs));
            else if (std::holds_alternative<SessionCommand::Pause>(c.kompoz_value)) commands.push_back("pause");
            else if (std::holds_alternative<SessionCommand::Next>(c.kompoz_value)) commands.push_back("next");
            else commands.push_back("other");
        });
        media->update({.title = "Sintel", .artist = "Blender", .artworkUri = "https://x/a.png", .playing = true, .positionMs = 12000, .durationMs = 52000,
                       .hasNext = true});
        auto shown = [] {
            char* text = static_cast<char*>(EM_ASM_PTR({
                const s = navigator.mediaSession;
                const m = s.metadata;
                return stringToNewUTF8(m ? [m.title, m.artist, m.artwork.length ? m.artwork[0].src : '', s.playbackState].join('|') : '|||' + s.playbackState);
            }));
            std::string out = text;
            std::free(text);
            return out;
        };
        std::printf("  media session: %s\n", shown().c_str());
        CHECK(shown() == "Sintel|Blender|https://x/a.png|playing");
        int id = EM_ASM_INT({ return Module.kompozMediaSession; });
        EM_ASM({ _kompoz_media_command($0, 1, 0); _kompoz_media_command($0, 5, 30000); _kompoz_media_command($0, 6, -10000); _kompoz_media_command($0, 3, 0); }, id);
        CHECK((commands == std::vector<std::string>{"pause", "seek to 30000", "seek by -10000", "next"}));
        media->release();
        CHECK(shown() == "|||none");
        EM_ASM({ _kompoz_media_command($0, 1, 0); }, id);
        CHECK(commands.size() == 4);
    }
    {
        auto heard = std::make_shared<SessionHeard>();
        auto session = engine->open(beside("hls/missing.m3u8"), heard, {});
        CHECK(until([&] { return heard->error.has_value(); }, 10000));
        CHECK(heard->error && heard->error->first == detail::SessionErrorKind::Source);
        if (heard->error) std::printf("  a stream not there: %s\n", heard->error->second.c_str());
        session->release();
    }
    // Not media: the source's error (not recognised); not there (a file, a URL, a URL with headers):
    // the source's too.
    {
        FILE* f = std::fopen("/notes.txt", "w");
        std::fputs("not a video at all, just some words", f);
        std::fclose(f);
    }
    auto failsAs = [&](const std::string& uri, std::map<std::string, std::string> headers, detail::SessionErrorKind kind, const char* what) {
        auto heard = std::make_shared<SessionHeard>();
        auto session = engine->open(uri, heard, headers);
        CHECK(until([&] { return heard->error.has_value(); }, 5000));
        CHECK(heard->error && heard->error->first == kind);
        if (heard->error) std::printf("  %s: %s\n", what, heard->error->second.c_str());
        session->release();
    };
    failsAs("/notes.txt", {}, detail::SessionErrorKind::Source, "not media");
    failsAs("/missing.mp4", {}, detail::SessionErrorKind::Source, "not there");
    failsAs(beside("missing.mp4"), {}, detail::SessionErrorKind::Source, "not on the server");
    failsAs(beside("missing.mp4"), {{"X-Kompoz", "1"}}, detail::SessionErrorKind::Source, "not on the server (headers)");
}

int main() {
    webViewShowsPages();
    videoIsPlayedByTheBrowser();
    std::printf("%d checks, %d failed\n", checks, failures);
    // (main's return is lost once it has waited, ASYNCIFY's: exit tells emrun, and the CI step, the result)
    std::exit(failures == 0 ? 0 : 1);
}
