// WebView's engine on the web: an <iframe> in a box of its own laid on the page over the canvas
// where the composable is, the box cut to the part of the composable shown (the layouts around it
// clip it). The browser gives the page its own mouse, keyboard, input method and cursor; what
// Kompoz draws over that place on the canvas is under it.
//
// The browser keeps a document of another origin from the page around it: its title and address,
// scripts run in it (and the JS bridge, the console and the scroll, put in it as the other engines
// put them), its history are known for pages of the app's own origin (HTML given to the WebView,
// the app's own files and pages). Its history is the engine's own: what it loaded, gone back to with
// location.replace (the app's own history untouched). Navigations aren't asked of the interceptor:
// a page can't stop an iframe's. Cookies are the app's origin's (document.cookie, not HttpOnly).

#include "webview_iframe.hpp"

#include "kompoz/webview.hpp"

#include <emscripten.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <variant>
#include <vector>

namespace {

// ---- The page's side ----

// What every WebView's box and iframe are, and what it hears: the scripts' messages (posted to
// this window by the iframe's document, told apart by their source) and its documents loading.
EM_JS(void, wv_install, (), {
    if (Module.kompozWebViews) return;
    Module.kompozWebViews = {};
    const send = (fn, id, ...texts) => {
        const ps = texts.map(t => stringToNewUTF8(t == null ? "" : String(t)));
        fn(id, ...ps);
        ps.forEach(p => _free(p));
    };
    Module.kompozWebViewSend = send;
    window.addEventListener('message', e => {
        const d = e.data;
        if (!d || typeof d !== 'object' || typeof d.kompozWebView !== 'string') return;
        for (const id in Module.kompozWebViews) {
            if (Module.kompozWebViews[id].frame.contentWindow !== e.source) continue;
            send(_kompoz_webview_message, +id, d.kompozWebView, typeof d.message === 'string' ? d.message : JSON.stringify(d.message));
            return;
        }
    });
    // A document loaded: its title, address and history (its own origin's: else what was loaded),
    // the scripts put in it, its title followed as it changes, its scroll given back.
    Module.kompozWebViewLoaded = id => {
        const v = Module.kompozWebViews[id];
        if (!v) return;
        let same = false, title = "", href = v.current, doc = null;
        try {
            doc = v.frame.contentDocument;
            if (doc) href = v.frame.contentWindow.location.href, title = doc.title, same = true;
        } catch (e) {}
        if (!v.started) return;  // (the iframe's first, empty document)
        if (v.observer) v.observer.disconnect(), v.observer = null;
        if (same) {
            for (const s of v.scripts) try { v.frame.contentWindow.eval(s); } catch (e) {}
            const tell = () => {
                try { send(_kompoz_webview_title, id, v.frame.contentDocument.title); } catch (e) {}
            };
            v.observer = new MutationObserver(tell);
            v.observer.observe(doc.head || doc.documentElement, {childList: true, subtree: true, characterData: true});
            if (v.scrollBack) v.frame.contentWindow.scrollTo(v.scrollBack[0], v.scrollBack[1]);
        }
        v.scrollBack = null;
        const entry = {url: href === 'about:srcdoc' ? null : href, srcdoc: href === 'about:srcdoc' ? v.srcdoc : null};
        if (v.moving === 'back') v.index--;
        else if (v.moving === 'forward') v.index++;
        else if (v.moving !== 'reload') v.entries.length = v.index + 1, v.entries.push(entry), v.index++;
        v.moving = null;
        if (v.log) console.log('kompoz: webview: loaded ' + href);
        send((i, t, u) => _kompoz_webview_loaded(i, same ? 1 : 0, t, u, v.index > 0 ? 1 : 0, v.index < v.entries.length - 1 ? 1 : 0), id, title, href);
    };
    // Each box where its WebView is over the canvas, and again as the canvas moves on the page (a
    // frame's look while there are WebViews).
    Module.kompozWebViewPlace = v => {
        const a = v.layout;
        if (!a) return;
        const [x, y, w, h, cx, cy, cw, ch, k] = a;
        if (cw <= 0 || ch <= 0) {
            v.box.style.display = "none";
            return;
        }
        const r = document.getElementById('canvas').getBoundingClientRect();
        const b = v.box.style, f = v.frame.style;
        b.display = 'block', b.left = (r.left + cx / k) + 'px', b.top = (r.top + cy / k) + 'px', b.width = (cw / k) + 'px', b.height = (ch / k) + 'px';
        f.left = ((x - cx) / k) + 'px', f.top = ((y - cy) / k) + 'px', f.width = (w / k) + 'px', f.height = (h / k) + 'px';
    };
    Module.kompozWebViewFollow = () => {
        if (Module.kompozWebViewFollowing) return;
        Module.kompozWebViewFollowing = true;
        let last = '';
        const look = () => {
            const views = Object.values(Module.kompozWebViews);
            if (!views.length) {
                Module.kompozWebViewFollowing = false;
                return;
            }
            const r = document.getElementById('canvas').getBoundingClientRect(), at = r.left + ' ' + r.top;
            if (at !== last) last = at, views.forEach(Module.kompozWebViewPlace);
            requestAnimationFrame(look);
        };
        requestAnimationFrame(look);
    };
    // To a URL: the document's own navigation once it has one (no entry in the app's history).
    Module.kompozWebViewGo = (v, url) => {
        if (v.started) {
            try { v.frame.contentWindow.location.replace(url); return; } catch (e) {}
        }
        v.started = true;
        v.frame.src = url;
    };
});
EM_JS_DEPS(wv_install, "$stringToNewUTF8,$UTF8ToString");

EM_JS(void, wv_create, (int id), {
    const box = document.createElement('div');
    box.style.cssText = 'position:fixed;overflow:hidden;display:none;left:0;top:0;width:0;height:0';
    const frame = document.createElement('iframe');
    frame.name = 'kompozWebView' + id;
    frame.style.cssText = 'position:absolute;border:0;margin:0;padding:0;left:0;top:0;box-sizing:border-box';
    box.appendChild(frame);
    document.body.appendChild(box);
    Module.kompozWebViews[id] = {box, frame, scripts: [], entries: [], index: -1, moving: null, current: "", srcdoc: null,
                                 started: false, scrollBack: null, observer: null, log: false};
    frame.addEventListener('load', () => Module.kompozWebViewLoaded(id));
});

EM_JS(void, wv_destroy, (int id), {
    const v = Module.kompozWebViews[id];
    if (!v) return;
    if (v.observer) v.observer.disconnect();
    if (document.activeElement === v.frame && Module.kompozArea) Module.kompozArea.focus({preventScroll: true});
    v.box.remove();
    delete Module.kompozWebViews[id];
});

// Its box at its part shown, its page at its place in it (CSS px: the engine's px over the scale).
EM_JS(void, wv_layout, (int id, float x, float y, float w, float h, float cx, float cy, float cw, float ch, float k), {
    const v = Module.kompozWebViews[id];
    if (!v) return;
    v.layout = [x, y, w, h, cx, cy, cw, ch, k];
    Module.kompozWebViewPlace(v);
    Module.kompozWebViewFollow();
});

// kind 0: a URL; 1: HTML (srcdoc, the scripts first in it so that its own see them).
EM_JS(void, wv_load, (int id, int kind, const char* what), {
    const v = Module.kompozWebViews[id];
    if (!v) return;
    const s = UTF8ToString(what);
    v.moving = null;
    if (v.log) console.log('kompoz: webview: load ' + (kind == 1 ? 'HTML' : s));
    if (kind == 1) {
        v.srcdoc = s, v.current = 'about:srcdoc', v.started = true;
        const first = v.scripts.length ? '<script>' + v.scripts.join('\n;\n') + '</' + 'script>' : "";
        v.frame.srcdoc = first + s;
    } else {
        v.current = s;
        Module.kompozWebViewGo(v, s);
    }
    _kompoz_webview_started(id);
});

// A POST: a form of its fields (application/x-www-form-urlencoded) sent into the iframe.
EM_JS(void, wv_post, (int id, const char* url, const char* body), {
    const v = Module.kompozWebViews[id];
    if (!v) return;
    const form = document.createElement('form');
    form.method = 'post', form.action = UTF8ToString(url), form.target = v.frame.name, form.style.display = 'none';
    for (const [name, value] of new URLSearchParams(UTF8ToString(body))) {
        const input = document.createElement('input');
        input.type = 'hidden', input.name = name, input.value = value;
        form.appendChild(input);
    }
    document.body.appendChild(form);
    v.current = UTF8ToString(url), v.started = true, v.moving = null;
    form.submit();
    form.remove();
    _kompoz_webview_started(id);
});

// 0 back, 1 forward (its own history), 2 reload, 3 stop.
EM_JS(void, wv_nav, (int id, int what), {
    const v = Module.kompozWebViews[id];
    if (!v) return;
    if (what == 0 || what == 1) {
        const e = v.entries[v.index + (what == 0 ? -1 : 1)];
        if (!e) return;
        v.moving = what == 0 ? 'back' : 'forward';
        if (e.srcdoc != null) {
            v.srcdoc = e.srcdoc, v.current = 'about:srcdoc';
            const first = v.scripts.length ? '<script>' + v.scripts.join('\n;\n') + '</' + 'script>' : "";
            v.frame.srcdoc = first + e.srcdoc;
        } else {
            v.current = e.url;
            Module.kompozWebViewGo(v, e.url);
        }
        _kompoz_webview_started(id);
    } else if (what == 2) {
        v.moving = 'reload';
        try { v.frame.contentWindow.location.reload(); } catch (e) { Module.kompozWebViewGo(v, v.current); }
        _kompoz_webview_started(id);
    } else {
        try { v.frame.contentWindow.stop(); } catch (e) {}
    }
});

// A script run in the document (its own origin's), its value as JSON ('' for none), told after.
EM_JS(void, wv_eval, (int id, const char* script), {
    const v = Module.kompozWebViews[id];
    if (!v) return;
    let out = "";
    try {
        const r = v.frame.contentWindow.eval(UTF8ToString(script));
        out = r === undefined ? "" : JSON.stringify(r);
    } catch (e) {
        if (v.log) console.log('kompoz: webview: script not run: ' + e);
    }
    setTimeout(() => { if (Module.kompozWebViews[id]) Module.kompozWebViewSend(_kompoz_webview_result, id, out); }, 0);
});

// The scripts every document gets (the scroll's, the JS bridge's, the console's), in the one shown now too.
EM_JS(void, wv_scripts, (int id, const char* joined), {
    const v = Module.kompozWebViews[id];
    if (!v) return;
    v.scripts = UTF8ToString(joined).split(String.fromCharCode(1)).filter(s => s.length);
    try {
        if (v.frame.contentDocument) for (const s of v.scripts) v.frame.contentWindow.eval(s);
    } catch (e) {}
});

EM_JS(void, wv_apply, (int id, const char* background, const char* border, const char* sandbox, int sandboxed, int fullscreen, const char* custom, int log), {
    const v = Module.kompozWebViews[id];
    if (!v) return;
    const f = v.frame;
    f.style.background = UTF8ToString(background);
    f.style.border = UTF8ToString(border) || '0';
    if (sandboxed) f.setAttribute('sandbox', UTF8ToString(sandbox));
    else f.removeAttribute('sandbox');
    if (fullscreen) f.setAttribute('allowfullscreen', "");
    else f.removeAttribute('allowfullscreen');
    const style = UTF8ToString(custom);
    if (style !== (v.custom || "")) {  // (the box's own look: its place stays the layout's)
        const keep = ['display', 'left', 'top', 'width', 'height'].map(p => [p, v.box.style[p]]);
        v.box.style.cssText = 'position:fixed;overflow:hidden;' + style;
        for (const [p, value] of keep) v.box.style[p] = value;
        v.custom = style;
    }
    v.log = !!log;
});

EM_JS(void, wv_focus, (int id, int focused), {
    const v = Module.kompozWebViews[id];
    if (!v) return;
    if (focused) v.frame.focus();
    else if (document.activeElement === v.frame && Module.kompozArea) Module.kompozArea.focus({preventScroll: true});
});

// Where a page shown again goes back to, once it has loaded.
EM_JS(void, wv_scroll_back, (int id, int x, int y), {
    const v = Module.kompozWebViews[id];
    if (v) v.scrollBack = [x, y];
});

EM_JS(char*, wv_cookies, (), { return stringToNewUTF8(document.cookie); });
EM_JS(void, wv_set_cookie, (const char* line), { document.cookie = UTF8ToString(line); });
EM_JS(char*, wv_host, (), { return stringToNewUTF8(location.hostname); });
EM_JS_DEPS(wv_page, "$stringToNewUTF8,$UTF8ToString");

std::string taken(char* s) {
    std::string out = s ? s : "";
    std::free(s);
    return out;
}

// Later, on the browser's loop (what the cookie store's callers wait for comes after they asked).
void later(std::function<void()> f) {
    auto* call = new std::function<void()>(std::move(f));
    emscripten_async_call([](void* p) {
        std::unique_ptr<std::function<void()>> c(static_cast<std::function<void()>*>(p));
        (*c)();
    }, call, 0);
}

} // namespace

namespace kompoz::webiframe {
namespace {

using detail::WebEngine;

class Engine;
std::map<int, Engine*>& engines() {
    static std::map<int, Engine*> all;
    return all;
}
int gNext = 0;

std::string css(Color c) {
    auto byte = [](float v) { return std::to_string(int(std::lround(std::clamp(v, 0.f, 1.f) * 255))); };
    return "rgba(" + byte(c.red()) + "," + byte(c.green()) + "," + byte(c.blue()) + "," + std::to_string(c.alpha()) + ")";
}

class Engine final : public WebEngine {
public:
    explicit Engine(Events events) : events_(std::move(events)), id_(++gNext) {
        engines()[id_] = this;
        wv_create(id_);
        scripts();
    }
    ~Engine() override {
        engines().erase(id_);
        wv_destroy(id_);
    }

    void resize(int width, int height, float scale) override {
        width_ = std::max(1, width), height_ = std::max(1, height), scale_ = scale > 0 ? scale : 1;
        layout();
    }
    void place(float x, float y) override {
        x_ = x, y_ = y;
        layout();
    }
    void clip(Rect visible) override {
        visible_ = visible;
        layout();
    }
    void load(const WebContent& content) override {
        std::visit(
            [this](const auto& c) {
                using C = std::decay_t<decltype(c)>;
                if constexpr (std::is_same_v<C, WebContent::Url>) {
                    wv_load(id_, 0, c.url.c_str());  // (an iframe's request takes no headers of the app's)
                } else if constexpr (std::is_same_v<C, WebContent::Data>) {
                    // (its links resolve against its base URL: a <base> before it)
                    std::string html = c.baseUrl ? "<base href=\"" + attribute(*c.baseUrl) + "\">" + c.data : c.data;
                    wv_load(id_, 1, html.c_str());
                } else if constexpr (std::is_same_v<C, WebContent::File>) {
                    // (the page's own files: its assets/ as compose-webview-multiplatform's web has them)
                    std::string url = c.readType == WebViewFileReadType::ASSET_RESOURCES ? "assets/" + c.fileName : c.fileName;
                    wv_load(id_, 0, url.c_str());
                } else if constexpr (std::is_same_v<C, WebContent::Post>) {
                    std::string body(c.postData.begin(), c.postData.end());
                    wv_post(id_, c.url.c_str(), body.c_str());
                }
            },
            content.kompoz_value);
    }
    void goBack() override { wv_nav(id_, 0); }
    void goForward() override { wv_nav(id_, 1); }
    void reload() override { wv_nav(id_, 2); }
    void stopLoading() override { wv_nav(id_, 3); }
    void evaluateJavaScript(const std::string& script, std::function<void(std::string)> callback) override {
        calls_.push_back(std::move(callback));
        wv_eval(id_, script.c_str());
    }
    void applySettings(const WebSettings& s) override {
        const auto& w = s.wasmJSWebSettings;
        std::optional<Color> background = w.backgroundColor;
        if (!background && s.backgroundColor.alpha() > 0) background = s.backgroundColor;
        // (JavaScript off: a sandbox without scripts, the app's own permissions else)
        std::string sandbox = w.enableSandbox ? w.sandboxPermissions : std::string("allow-same-origin allow-forms allow-popups allow-modals allow-downloads");
        if (!s.isJavaScriptEnabled)
            for (size_t at; (at = sandbox.find("allow-scripts")) != std::string::npos;) sandbox.erase(at, 13);
        wv_apply(id_, background ? css(*background).c_str() : "", w.showBorder ? w.borderStyle.c_str() : "", sandbox.c_str(),
                 w.enableSandbox || !s.isJavaScriptEnabled, w.allowFullscreen, w.customContainerStyle.value_or("").c_str(), w.enableConsoleLogging);
    }
    // (drawn by the browser in the iframe: no frames for Kompoz)
    bool lastFrame(std::vector<uint8_t>&, int&, int&) override { return false; }
    // (the browser gives the page its own input)
    void pointer(PointerKind, float, float, int, KeyModifiers, int) override {}
    void scroll(float, float, float, float, KeyModifiers) override {}
    void key(const KeyEvent&) override {}
    void focus(bool focused) override { wv_focus(id_, focused); }
    void setJsBridge(const std::string& name) override {
        bridge_ = name.empty() ? std::string() : detail::jsBridgeScript(name, post("bridge"));
        scripts();
    }
    void setConsoleCapture(bool capture) override {
        console_ = capture ? detail::consoleScript(post("console")) : std::string();
        scripts();
    }
    // Its page's address (its own origin's: what it loaded else), shown again with its scroll.
    std::optional<std::vector<uint8_t>> saveState() override {
        if (url_.empty() || url_ == "about:srcdoc") return std::nullopt;
        return std::vector<uint8_t>(url_.begin(), url_.end());
    }
    std::pair<int, int> scrollOffset() override { return scroll_; }
    void restoreState(const std::vector<uint8_t>& session, std::pair<int, int> scroll) override {
        std::string url(session.begin(), session.end());
        if (url.empty()) return;
        wv_load(id_, 0, url.c_str());
        if (scroll != std::pair<int, int>{0, 0})
            wv_scroll_back(id_, scroll.first, scroll.second);
    }

    // ---- From the page ----

    void started() {
        if (events_.loading) events_.loading(LoadingState::Loading{0.1f});
    }
    void loaded(bool sameOrigin, std::string title, std::string url, bool back, bool forward) {
        url_ = url;
        if (events_.urlChanged) events_.urlChanged(url);
        if (sameOrigin && events_.titleChanged) events_.titleChanged(title);
        if (events_.historyChanged) events_.historyChanged(back, forward);
        if (events_.loading) events_.loading(LoadingState::Finished{});
    }
    void titled(std::string title) {
        if (events_.titleChanged) events_.titleChanged(std::move(title));
    }
    void message(const std::string& kind, const std::string& text) {
        if (kind == "bridge") {
            if (events_.jsMessage) events_.jsMessage(text);
        } else if (kind == "console") {
            if (!events_.console) return;
            if (auto m = detail::consoleMessage(text)) events_.console(m->level, m->content, m->sourceId, m->lineNumber);
        } else if (kind == "scroll") {
            try {
                for (const auto& [key, item] : detail::json::parse(text).members) {
                    if (key == "x") scroll_.first = std::atoi(item.text.c_str());
                    else if (key == "y") scroll_.second = std::atoi(item.text.c_str());
                }
            } catch (const std::invalid_argument&) {
            }
        }
    }
    void evaluated(std::string json) {
        if (calls_.empty()) return;
        auto call = std::move(calls_.front());
        calls_.erase(calls_.begin());
        if (call) call(std::move(json));
    }

private:
    Events events_;
    int id_;
    int width_ = 1, height_ = 1;
    float scale_ = 1, x_ = 0, y_ = 0;
    std::optional<Rect> visible_;
    std::string bridge_, console_, url_;
    std::pair<int, int> scroll_{0, 0};
    std::vector<std::function<void(std::string)>> calls_;  // the scripts' callbacks, in order

    static std::string post(const char* kind) {
        return std::string("function (message) { window.parent.postMessage({ kompozWebView: '") + kind + "', message: message }, '*'); }";
    }
    static std::string attribute(const std::string& s) {
        std::string out;
        for (char ch : s) out += ch == '"' ? std::string("&quot;") : ch == '&' ? std::string("&amp;") : std::string(1, ch);
        return out;
    }
    void layout() {
        Rect shown = visible_.value_or(Rect{x_, y_, float(width_), float(height_)});
        wv_layout(id_, x_, y_, float(width_), float(height_), shown.x, shown.y, shown.width, shown.height, scale_);
    }
    void scripts() {
        std::string joined = detail::scrollScript(post("scroll"));
        for (const std::string* s : {&bridge_, &console_})
            if (!s->empty()) joined += '\x01' + *s;
        wv_scripts(id_, joined.c_str());
    }
};

// ---- Cookies: the app's origin's (document.cookie: not HttpOnly ones, nor other sites') ----

std::string hostOf(const std::string& url) {
    size_t start = url.find("://");
    start = start == std::string::npos ? 0 : start + 3;
    size_t end = url.find_first_of(":/?#", start);
    return url.substr(start, end == std::string::npos ? std::string::npos : end - start);
}
bool ours(const std::string& url) { return hostOf(url) == taken(wv_host()); }

std::vector<std::pair<std::string, std::string>> pageCookies() {
    std::vector<std::pair<std::string, std::string>> out;
    std::string all = taken(wv_cookies());
    size_t at = 0;
    while (at < all.size()) {
        size_t end = all.find(';', at);
        if (end == std::string::npos) end = all.size();
        std::string pair = all.substr(at, end - at);
        at = end + 1;
        size_t first = pair.find_first_not_of(' ');
        if (first == std::string::npos) continue;
        pair = pair.substr(first);
        size_t eq = pair.find('=');
        out.emplace_back(eq == std::string::npos ? pair : pair.substr(0, eq), eq == std::string::npos ? "" : pair.substr(eq + 1));
    }
    return out;
}

class CookieStore final : public detail::WebCookieStore {
public:
    void set(const std::string& url, const Cookie& c, std::function<void()> done) override {
        if (ours(url)) {
            std::string line = c.name + "=" + c.value + "; Path=" + c.path.value_or("/");
            if (c.domain) line += "; Domain=" + *c.domain;
            if (c.maxAge) {
                line += "; Max-Age=" + std::to_string(*c.maxAge);
            } else if (c.expiresDate && !c.isSessionOnly) {
                auto now = std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch()).count();
                line += "; Max-Age=" + std::to_string(std::max<int64_t>(0, *c.expiresDate - now));
            }
            if (c.isSecure && *c.isSecure) line += "; Secure";
            if (c.sameSite)
                line += *c.sameSite == Cookie::HTTPCookieSameSitePolicy::LAX      ? "; SameSite=Lax"
                        : *c.sameSite == Cookie::HTTPCookieSameSitePolicy::NONE ? "; SameSite=None"
                                                                                  : "; SameSite=Strict";
            wv_set_cookie(line.c_str());
        }
        later(std::move(done));
    }
    void get(const std::string& url, std::function<void(std::vector<Cookie>)> done) override {
        std::vector<Cookie> out;
        if (ours(url))
            for (auto& [name, value] : pageCookies()) out.push_back(Cookie{.name = name, .value = value});
        later([done, out = std::move(out)] { done(out); });
    }
    void removeAll(std::function<void()> done) override {
        expire(taken(wv_host()), "/");
        later(std::move(done));
    }
    void remove(const std::string& url, std::function<void()> done) override {
        if (ours(url)) {
            size_t start = url.find("://");
            size_t slash = url.find('/', start == std::string::npos ? 0 : start + 3);
            expire(hostOf(url), slash == std::string::npos ? "/" : url.substr(slash, url.find_first_of("?#", slash) - slash));
        }
        later(std::move(done));
    }

private:
    // Each cookie it sees set expired as every one it may be: the host's own or a domain's it is
    // in, for each path the URL's is in.
    static void expire(const std::string& host, const std::string& path) {
        std::vector<std::string> domains{""};
        for (std::string d = host; d.find('.') != std::string::npos && d.find('.') > 0; d = d.substr(d.find('.') + 1)) domains.push_back("; Domain=" + d);
        std::vector<std::string> paths{"/"};
        for (size_t at = path.find('/', 1);; at = path.find('/', at + 1)) {
            std::string prefix = at == std::string::npos ? path : path.substr(0, at);
            if (prefix.size() > 1 && std::find(paths.begin(), paths.end(), prefix) == paths.end()) paths.push_back(prefix);
            if (at == std::string::npos) break;
        }
        for (auto& [name, value] : pageCookies())
            for (const std::string& d : domains)
                for (const std::string& p : paths) wv_set_cookie((name + "=; Max-Age=0; Path=" + p + d).c_str());
    }
};

Engine* engine(int id) {
    auto it = engines().find(id);
    return it == engines().end() ? nullptr : it->second;
}

}  // namespace

void init() {
    wv_install();
    detail::setWebEngineFactory([](WebEngine::Events events, std::function<void(std::function<void()>)>) -> std::unique_ptr<WebEngine> {
        return std::make_unique<Engine>(std::move(events));
    });
    detail::setWebCookieStore(std::make_shared<CookieStore>());
}

}  // namespace kompoz::webiframe

extern "C" {
using kompoz::webiframe::engine;
EMSCRIPTEN_KEEPALIVE void kompoz_webview_started(int id) {
    if (auto* e = engine(id)) e->started();
}
EMSCRIPTEN_KEEPALIVE void kompoz_webview_loaded(int id, int sameOrigin, const char* title, const char* url, int back, int forward) {
    if (auto* e = engine(id)) e->loaded(sameOrigin, title, url, back, forward);
}
EMSCRIPTEN_KEEPALIVE void kompoz_webview_title(int id, const char* title) {
    if (auto* e = engine(id)) e->titled(title);
}
EMSCRIPTEN_KEEPALIVE void kompoz_webview_message(int id, const char* kind, const char* text) {
    if (auto* e = engine(id)) e->message(kind, text);
}
EMSCRIPTEN_KEEPALIVE void kompoz_webview_result(int id, const char* json) {
    if (auto* e = engine(id)) e->evaluated(json);
}
}
