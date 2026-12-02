// Tests of the web platform code that runs without the app: WebView's engine on an <iframe> in the
// browser (emrun): its box at the part of it shown over the canvas and its page at its place, its
// title (and as a script changes it), scripts' values as JSON, the JS bridge's message, the
// console's, its history going back and forward, cookies of the page's origin set, read and
// removed, and its iframe gone with it.
//   emrun --browser chrome build-web/kompoz_platform_tests.html

#include "../platform/web/video_html.hpp"
#include "../platform/web/webview_iframe.hpp"
#include "kompoz/videoplayer.hpp"
#include "kompoz/webview.hpp"

#include <emscripten.h>

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <functional>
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

// The video player's engine on the browser's <video>: a little H.264 and AAC movie (tests/data/red.mp4:
// red, 64x48, two seconds) given from the app's file system (a blob) and by URL (beside the page):
// opened (its size and duration, its first frame red), scaled, sought, played to its end at twice
// the speed; a file that isn't media, and one that isn't there, said so.
void videoIsPlayedByTheBrowser() {
    std::printf("video played by the browser\n");
    videohtml::init();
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
    auto engine = detail::makeVideoEngine({}, events, [](std::function<void()> f) { f(); });
    CHECK(engine != nullptr);
    if (!engine) return;
    std::vector<uint8_t> rgba;
    int w = 0, h = 0;
    for (int source = 0; source < 2; ++source) {
        info.reset();
        frames = seeked = ended = 0;
        // Opened: paused on its first frame, what it is told.
        char* page = static_cast<char*>(EM_ASM_PTR({ return stringToNewUTF8(new URL('red.mp4', location.href).href); }));
        std::string url = page;
        std::free(page);
        engine->open(source == 0 ? std::string("/red.mp4") : url);
        CHECK(pump(10000, [&] { return info && frames > 0; }));
        if (info) {
            std::printf("  %s: %dx%d, %.2f s\n", source == 0 ? "a blob" : "a URL", info->width, info->height, info->duration);
            CHECK(info->width == 64 && info->height == 48 && std::abs(info->duration - 2.0) < 0.1);
        }
        CHECK(engine->lastFrame(rgba, w, h) && w == 64 && h == 48 && rgba.size() == 64u * 48 * 4);
        if (rgba.size() >= 4) CHECK(rgba[0] > 200 && rgba[1] < 60 && rgba[2] < 60 && rgba[3] == 255);  // (red, opaque)
        // Scaled down for a smaller surface, played: its frames that size.
        engine->setOutputSize(32, 24);
        engine->play();
        CHECK(pump(3000, [&] { return engine->lastFrame(rgba, w, h) && w == 32 && h == 24; }));
        // Sought: there once it says so (a blob's: emrun's server gives no ranges, a URL there can't be sought; its
        // seek said done at once, where it is).
        engine->pause();
        engine->seek(1.0);
        CHECK(pump(5000, [&] { return seeked > 0; }));
        if (source == 0) CHECK(std::abs(engine->position() - 1.0) < 0.1);
        // From the start at twice the speed: at its end in about a second.
        engine->seek(0);
        CHECK(pump(5000, [&] { return seeked > 1; }));
        engine->setRate(2);
        double start = emscripten_get_now();
        engine->play();
        CHECK(pump(5000, [&] { return ended > 0; }));
        double took = (emscripten_get_now() - start) / 1000;
        std::printf("  at its end in %.2f s at twice the speed\n", took);
        CHECK(took < 1.6);
        CHECK(!error);
        engine->setRate(1);
        engine->setOutputSize(0, 0);
    }
    // Not media: the coding's error; not there: the source's.
    {
        FILE* f = std::fopen("/notes.txt", "w");
        std::fputs("not a video at all, just some words", f);
        std::fclose(f);
    }
    engine->open("/notes.txt");
    CHECK(pump(5000, [&] { return error.has_value(); }));
    CHECK(error && std::holds_alternative<VideoPlayerError::CodecError>(error->kompoz_value));
    if (error) std::printf("  not media: %s\n", error->message().c_str());
    error.reset();
    engine->open("/missing.mp4");
    CHECK(pump(5000, [&] { return error.has_value(); }));
    CHECK(error && std::holds_alternative<VideoPlayerError::SourceError>(error->kompoz_value));
    // A URL the server hasn't: the source's too.
    error.reset();
    char* page = static_cast<char*>(EM_ASM_PTR({ return stringToNewUTF8(new URL('missing.mp4', location.href).href); }));
    std::string missing = page;
    std::free(page);
    error.reset();
    engine->open(missing);
    CHECK(pump(5000, [&] { return error.has_value(); }));
    CHECK(error && std::holds_alternative<VideoPlayerError::SourceError>(error->kompoz_value));
    if (error) std::printf("  not there: %s\n", error->message().c_str());
    engine.reset();
}

int main() {
    webViewShowsPages();
    videoIsPlayedByTheBrowser();
    std::printf("%d checks, %d failed\n", checks, failures);
    // (main's return is lost once it has waited, ASYNCIFY's: exit tells emrun, and the CI step, the result)
    std::exit(failures == 0 ? 0 : 1);
}
