// Tests of the web platform code that runs without the app: WebView's engine on an <iframe> in the
// browser (emrun): its box at the part of it shown over the canvas and its page at its place, its
// title (and as a script changes it), scripts' values as JSON, the JS bridge's message, the
// console's, its history going back and forward, cookies of the page's origin set, read and
// removed, and its iframe gone with it.
//   emrun --browser chrome build-web/kompoz_platform_tests.html

#include "../platform/web/webview_iframe.hpp"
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
    std::string box = emscripten_run_script_string(
        "(() => { const c = document.getElementById('canvas').getBoundingClientRect(), v = Object.values(Module.kompozWebViews)[0];"
        " const b = v.box.getBoundingClientRect(), f = v.frame.getBoundingClientRect();"
        " return [b.left - c.left, b.top - c.top, b.width, b.height, f.left - b.left, f.top - b.top, f.width, f.height].map(Math.round).join(' '); })()");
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

int main() {
    webViewShowsPages();
    std::printf("%d checks, %d failed\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
