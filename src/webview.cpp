// Web pages in a composable (webview.hpp): the state, the navigator and the WebView over a
// platform's engine (webview_wpe.cpp on Linux).

#include <kompoz/display_list.hpp>
#include <kompoz/draw.hpp>
#include <kompoz/gestures.hpp>
#include <kompoz/strings.hpp>
#include <kompoz/webview.hpp>
#include <kompoz/widgets.hpp>

#include <chrono>
#include <cctype>
#include <cmath>
#include <cstring>
#include <cstdio>
#include <ctime>

namespace kompoz {

namespace detail {

struct WebViewData {
    MutableState<std::optional<std::string>> lastLoadedUrl{std::nullopt};
    MutableState<WebContent> content{WebContent{}};
    MutableState<LoadingState> loadingState{LoadingState{}};
    MutableState<std::optional<std::string>> pageTitle{std::nullopt};
    MutableState<std::vector<WebViewError>> errors{std::vector<WebViewError>{}};
    WebSettings settings;
    std::optional<WebViewBundle> viewState;
    std::pair<int, int> scroll{0, 0};
    WebEngine* engine = nullptr;  // its WebView's now (what is saved is that one's)
};

} // namespace detail

WebViewState::WebViewState(WebContent content) : data_(std::make_shared<detail::WebViewData>()) { data_->content.set(std::move(content)); }
std::optional<std::string> WebViewState::lastLoadedUrl() const { return data_->lastLoadedUrl.get(); }
WebContent WebViewState::content() const { return data_->content.get(); }
void WebViewState::setContent(WebContent content) const { data_->content.set(std::move(content)); }
LoadingState WebViewState::loadingState() const { return data_->loadingState.get(); }
std::optional<std::string> WebViewState::pageTitle() const { return data_->pageTitle.get(); }
std::vector<WebViewError> WebViewState::errorsForCurrentRequest() const { return data_->errors.get(); }
WebSettings& WebViewState::webSettings() const { return data_->settings; }
std::optional<WebViewBundle> WebViewState::viewState() const { return data_->viewState; }
std::pair<int, int> WebViewState::scrollOffset() const { return data_->scroll; }

namespace {
// A saved session as text (a saved value has no bytes).
std::string base64(const std::vector<uint8_t>& bytes) {
    static const char* digits = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    for (size_t i = 0; i < bytes.size(); i += 3) {
        uint32_t n = uint32_t(bytes[i]) << 16 | (i + 1 < bytes.size() ? uint32_t(bytes[i + 1]) << 8 : 0) | (i + 2 < bytes.size() ? bytes[i + 2] : 0);
        out += digits[n >> 18 & 63];
        out += digits[n >> 12 & 63];
        out += i + 1 < bytes.size() ? digits[n >> 6 & 63] : '=';
        out += i + 2 < bytes.size() ? digits[n & 63] : '=';
    }
    return out;
}
std::vector<uint8_t> unbase64(const std::string& text) {
    std::vector<uint8_t> out;
    uint32_t n = 0;
    int bits = 0;
    for (char c : text) {
        int v = c >= 'A' && c <= 'Z' ? c - 'A' : c >= 'a' && c <= 'z' ? c - 'a' + 26 : c >= '0' && c <= '9' ? c - '0' + 52 : c == '+' ? 62 : c == '/' ? 63 : -1;
        if (v < 0) continue;
        n = n << 6 | uint32_t(v);
        if ((bits += 6) >= 8) out.push_back(uint8_t(n >> (bits -= 8)));
    }
    return out;
}
} // namespace

SavedValue Saver<WebViewState>::save(const WebViewState& state) {
    const auto& d = *state.data_;
    std::optional<WebViewBundle> bundle = d.viewState;
    std::pair<int, int> scroll = d.scroll;
    if (d.engine) {  // (its WebView's, as it is now)
        if (auto session = d.engine->saveState()) bundle = WebViewBundle{std::move(*session)};
        scroll = d.engine->scrollOffset();
    }
    SavedValue::Map m;
    if (auto title = d.pageTitle.peek()) m["pagetitle"] = *title;
    if (auto url = d.lastLoadedUrl.peek()) m["lastloaded"] = *url;
    if (bundle) m["bundle"] = base64(bundle->data);
    m["scrollOffset"] = SavedValue::List{scroll.first, scroll.second};
    return m;
}
std::optional<WebViewState> Saver<WebViewState>::restore(const SavedValue& saved) {
    if (!saved.map()) return std::nullopt;
    WebViewState state{WebContent::NavigatorOnly{}};
    auto& d = *state.data_;
    if (auto* title = saved["pagetitle"].string()) d.pageTitle.set(*title);
    if (auto* url = saved["lastloaded"].string()) d.lastLoadedUrl.set(*url);
    if (auto* bundle = saved["bundle"].string()) d.viewState = WebViewBundle{unbase64(*bundle)};
    if (auto* scroll = saved["scrollOffset"].list(); scroll && scroll->size() == 2)
        d.scroll = {int((*scroll)[0].integer().value_or(0)), int((*scroll)[1].integer().value_or(0))};
    return state;
}

namespace {
// The state remembered, its content set to what it is given each time (compose-webview-multiplatform's
// rememberWebViewState: a new URL loads it).
WebViewState rememberWithContent(WebContent content, std::function<void(WebSettings&)> extraSettings, CallSite site) {
    KompozableScope scope(site);
    WebViewState state = remember([content] { return WebViewState(content); });
    state.setContent(std::move(content));
    if (extraSettings) extraSettings(state.webSettings());
    return state;
}
} // namespace

WebViewState rememberWebViewState(std::string url, std::map<std::string, std::string> additionalHttpHeaders,
                                  std::function<void(WebSettings&)> extraSettings, CallSite site) {
    return rememberWithContent(WebContent::Url{std::move(url), std::move(additionalHttpHeaders)}, std::move(extraSettings), site);
}
WebViewState rememberWebViewStateWithHTMLData(std::string data, std::optional<std::string> baseUrl, std::string encoding,
                                              std::optional<std::string> mimeType, std::optional<std::string> historyUrl, CallSite site) {
    return rememberWithContent(WebContent::Data{std::move(data), std::move(baseUrl), std::move(encoding), std::move(mimeType), std::move(historyUrl)},
                               {}, site);
}
WebViewState rememberWebViewStateWithHTMLFile(std::string fileName, WebViewFileReadType readType, CallSite site) {
    return rememberWithContent(WebContent::File{std::move(fileName), readType}, {}, site);
}
WebViewState rememberSaveableWebViewState(std::string, std::map<std::string, std::string>, CallSite site) {
    return rememberSaveable([] { return WebViewState(WebContent::NavigatorOnly{}); }, site);
}

// ---- The navigator ------------------------------------------------------------------------

struct WebViewNavigator::Data {
    MutableState<bool> canGoBack{false}, canGoForward{false};
    std::shared_ptr<RequestInterceptor> interceptor;
    detail::WebEngine* engine = nullptr;  // the WebView's using it now (on the UI thread)
    std::vector<std::function<void(detail::WebEngine&)>> waiting;  // asked before one was there
    void run(std::function<void(detail::WebEngine&)> command) {
        if (engine) command(*engine);
        else waiting.push_back(std::move(command));
    }
};

WebViewNavigator::WebViewNavigator(std::shared_ptr<RequestInterceptor> requestInterceptor) : data_(std::make_shared<Data>()) {
    data_->interceptor = std::move(requestInterceptor);
}
std::shared_ptr<RequestInterceptor> WebViewNavigator::requestInterceptor() const { return data_->interceptor; }
bool WebViewNavigator::canGoBack() const { return data_->canGoBack.get(); }
bool WebViewNavigator::canGoForward() const { return data_->canGoForward.get(); }
void WebViewNavigator::navigateBack() const {
    data_->run([](detail::WebEngine& e) { e.goBack(); });
}
void WebViewNavigator::navigateForward() const {
    data_->run([](detail::WebEngine& e) { e.goForward(); });
}
void WebViewNavigator::reload() const {
    data_->run([](detail::WebEngine& e) { e.reload(); });
}
void WebViewNavigator::stopLoading() const {
    data_->run([](detail::WebEngine& e) { e.stopLoading(); });
}
void WebViewNavigator::loadUrl(std::string url, std::map<std::string, std::string> headers) const {
    data_->run([content = WebContent(WebContent::Url{std::move(url), std::move(headers)})](detail::WebEngine& e) { e.load(content); });
}
void WebViewNavigator::loadHtml(std::string html, std::optional<std::string> baseUrl, std::optional<std::string> mimeType,
                                std::optional<std::string> encoding, std::optional<std::string> historyUrl) const {
    WebContent content = WebContent::Data{std::move(html), std::move(baseUrl), encoding.value_or("utf-8"), std::move(mimeType), std::move(historyUrl)};
    data_->run([content](detail::WebEngine& e) { e.load(content); });
}
void WebViewNavigator::loadHtmlFile(std::string fileName, WebViewFileReadType readType) const {
    data_->run([content = WebContent(WebContent::File{std::move(fileName), readType})](detail::WebEngine& e) { e.load(content); });
}
void WebViewNavigator::postUrl(std::string url, std::vector<uint8_t> postData) const {
    data_->run([content = WebContent(WebContent::Post{std::move(url), std::move(postData)})](detail::WebEngine& e) { e.load(content); });
}
void WebViewNavigator::evaluateJavaScript(std::string script, std::function<void(std::string)> callback) const {
    data_->run([script = std::move(script), callback = std::move(callback)](detail::WebEngine& e) { e.evaluateJavaScript(script, callback); });
}

WebViewNavigator rememberWebViewNavigator(std::shared_ptr<RequestInterceptor> requestInterceptor, CallSite site) {
    KompozableScope scope(site);
    return remember([&] { return WebViewNavigator(std::move(requestInterceptor)); });
}

// ---- The JS bridge, the console --------------------------------------------------------------

struct WebViewJsBridge::Data {
    std::optional<WebViewNavigator> navigator;
    std::string name;
    std::map<std::string, std::shared_ptr<IJsMessageHandler>> handlers;  // by their method
    detail::WebEngine* engine = nullptr;  // the WebView's using it now
};
WebViewJsBridge::WebViewJsBridge(std::optional<WebViewNavigator> navigator, std::string jsBridgeName) : data_(std::make_shared<Data>()) {
    data_->navigator = std::move(navigator);
    data_->name = std::move(jsBridgeName);
}
std::optional<WebViewNavigator> WebViewJsBridge::navigator() const { return data_->navigator; }
std::string WebViewJsBridge::jsBridgeName() const { return data_->name; }
void WebViewJsBridge::register_(std::shared_ptr<IJsMessageHandler> handler) const {
    if (handler) data_->handlers[handler->methodName()] = std::move(handler);
}
void WebViewJsBridge::unregister(const std::shared_ptr<IJsMessageHandler>& handler) const {
    if (handler) data_->handlers.erase(handler->methodName());
}
void WebViewJsBridge::clear() const { data_->handlers.clear(); }
void WebViewJsBridge::dispatch(JsMessage message) const {
    std::shared_ptr<IJsMessageHandler> handler;
    for (auto& [name, h] : data_->handlers)
        if (h->canHandle(message.methodName)) {
            handler = h;
            break;
        }
    if (!handler) return;
    int id = message.callbackId;
    std::weak_ptr<Data> weak = data_;
    handler->handle(std::move(message), data_->navigator, [weak, id](std::string result) {
        auto d = weak.lock();
        if (!d || !d->engine || id < 0) return;  // (no callback in the page: nothing to answer)
        std::string script = "window." + d->name + ".onCallback(" + std::to_string(id) + ", ";
        detail::json::quote(script, result);
        d->engine->evaluateJavaScript(script + ")", {});
    });
}
WebViewJsBridge rememberWebViewJsBridge(std::optional<WebViewNavigator> navigator, CallSite site) {
    KompozableScope scope(site);
    return remember([&] { return WebViewJsBridge(std::move(navigator)); });
}

void ConsoleBridge::emitFromPlatform(std::string level, std::string content, std::optional<std::string> sourceId, int lineNumber,
                                     std::string timestamp) const {
    if (!onLog) return;
    for (char& c : level) c = char(std::tolower(static_cast<unsigned char>(c)));
    std::string type = level == "error" ? "error" : level == "exception" ? "exception" : "normal";
    std::string cause = level == "warn" || level == "warning" ? "warning" : level == "error" ? "error" : level == "debug" ? "debug" : "user_code";
    std::string emoji = level == "error" ? "❌" : level == "warn" || level == "warning" ? "⚠" : level == "debug" ? "🔍" : level == "info" ? "ℹ" : "📝";
    std::string filePath = sourceId.value_or("");
    std::string fileName = filePath.substr(filePath.find_last_of("/\\") == std::string::npos ? 0 : filePath.find_last_of("/\\") + 1);
    std::string out = "{";
    auto field = [&](const char* key, const std::string& value, bool more = true) {
        detail::json::quote(out, key);
        out += ':';
        detail::json::quote(out, value);
        if (more) out += ',';
    };
    field("emoji", emoji);
    field("type", type);
    field("level", level);
    field("content", content);
    field("cause", cause);
    out += "\"lineNumber\":" + std::to_string(lineNumber) + ",";
    field("fileName", fileName);
    field("filePath", filePath);
    field("timestamp", timestamp, false);
    onLog(out + "}");
}

// ---- Cookies ---------------------------------------------------------------------------------

std::string Cookie::toString() const {
    std::string s = name + "=" + value;
    if (domain) s += "; Domain=" + *domain;
    if (path) s += "; Path=" + *path;
    if (expiresDate && !isSessionOnly) {
        std::time_t t = std::time_t(*expiresDate);
        std::tm tm{};
#ifdef _WIN32
        gmtime_s(&tm, &t);
#else
        gmtime_r(&t, &tm);
#endif
        // (HTTP's date, in English whatever the locale)
        static const char* days[] = {"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"};
        static const char* months[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
        char buffer[64];
        std::snprintf(buffer, sizeof buffer, "%s, %02d %s %04d %02d:%02d:%02d GMT", days[tm.tm_wday], tm.tm_mday, months[tm.tm_mon], tm.tm_year + 1900,
                      tm.tm_hour, tm.tm_min, tm.tm_sec);
        s += std::string("; Expires=") + buffer;
    }
    if (maxAge) s += "; Max-Age=" + std::to_string(*maxAge);
    if (isSecure.value_or(false)) s += "; Secure";
    if (isHttpOnly.value_or(false)) s += "; HttpOnly";
    if (sameSite) s += *sameSite == HTTPCookieSameSitePolicy::NONE ? "; SameSite=None" : *sameSite == HTTPCookieSameSitePolicy::LAX ? "; SameSite=Lax" : "; SameSite=Strict";
    return s;
}

namespace detail {
void awaitWebCall(JobState& job, std::coroutine_handle<> h, std::function<void(std::function<void()> resume)> begin) {
    std::weak_ptr<JobState> weak = job.weak_from_this();
    begin([weak, h] {
        if (auto j = weak.lock()) j->dispatcher->resumeNow(j, h);  // (not if cancelled meanwhile)
    });
}
namespace {
std::shared_ptr<WebCookieStore>& cookieStore() {
    static std::shared_ptr<WebCookieStore> store;
    return store;
}
} // namespace
void setWebCookieStore(std::shared_ptr<WebCookieStore> store) { cookieStore() = std::move(store); }
std::shared_ptr<WebCookieStore> webCookieStore() { return cookieStore(); }

std::string jsBridgeScript(const std::string& name, const std::string& post) {
    std::string quoted;
    json::quote(quoted, name);
    return "(function () { var name = " + quoted + R"(;
if (typeof window[name] === 'undefined') {
    var bridge = window[name] = {
        callbacks: {},
        callbackId: 0,
        callNative: function (methodName, params, callback) {
            var message = { methodName: methodName, params: params, callbackId: callback ? bridge.callbackId++ : -1 };
            if (callback) bridge.callbacks[message.callbackId] = callback;
            bridge.postMessage(JSON.stringify(message));
        },
        onCallback: function (callbackId, data) {
            var callback = bridge.callbacks[callbackId];
            if (callback) {
                callback(data);
                delete bridge.callbacks[callbackId];
            }
        }
    };
}
window[name].postMessage = )" + post + R"(;
})();)";
}

std::string consoleScript(const std::string& post) {
    return R"((function () {
    if (window.__kompozConsole) return;
    window.__kompozConsole = true;
    var send = )" + post + R"(;
    function post(level, content, source, line) {
        try {
            send(JSON.stringify({ level: level, content: content, sourceId: source, lineNumber: line }));
        } catch (e) {}
    }
    function text(a) {
        if (typeof a === 'string') return a;
        try { var s = JSON.stringify(a); return s === undefined ? String(a) : s; } catch (e) { return String(a); }
    }
    ['log', 'info', 'warn', 'error', 'debug'].forEach(function (level) {
        var original = console[level];
        console[level] = function () {
            var lines = ((new Error()).stack || '').split('\n');
            if (/^Error/.test(lines[0])) lines.shift();  // (Chromium's stack starts with the error, WebKit's with the frames)
            var where = lines[1] || '';  // (the caller's: the first is this function)
            var m = /([^@( ]*):(\d+):\d+\)?$/.exec(where);
            post(level, Array.prototype.map.call(arguments, text).join(' '), m ? m[1] : null, m ? parseInt(m[2], 10) : 0);
            return original.apply(console, arguments);
        };
    });
    window.addEventListener('error', function (e) { post('error', 'Uncaught ' + e.message, e.filename || null, e.lineno || 0); });
})();)";
}

std::optional<ConsoleMessage> consoleMessage(const std::string& text) {
    ConsoleMessage m;
    try {
        json::Value v = json::parse(text);
        for (const auto& [key, item] : v.members) {
            if (key == "level") m.level = item.text;
            else if (key == "content") m.content = item.text;
            else if (key == "sourceId" && item.kind == json::Value::String) m.sourceId = item.text;
            else if (key == "lineNumber" && item.kind == json::Value::Number) m.lineNumber = std::atoi(item.text.c_str());
        }
    } catch (const std::invalid_argument&) {
        return std::nullopt;
    }
    return m;
}

std::string scrollScript(const std::string& post) {
    return R"((function () {
    var pending = false, send = )" + post + R"(;
    window.addEventListener('scroll', function () {
        if (pending) return;
        pending = true;
        requestAnimationFrame(function () {
            pending = false;
            send({ x: Math.round(window.scrollX), y: Math.round(window.scrollY) });
        });
    }, { passive: true });
})();)";
}
} // namespace detail

// (without a platform's store: done at once, no cookies)
detail::CookieAwaiter<detail::Done> CookieManager::setCookie(std::string url, Cookie cookie) const {
    return {[url = std::move(url), cookie = std::move(cookie)](std::function<void(detail::Done)> done) {
        if (auto store = detail::webCookieStore()) store->set(url, cookie, [done] { done({}); });
        else runOnUiThread([done] { done({}); });
    }};
}
detail::CookieAwaiter<std::vector<Cookie>> CookieManager::getCookies(std::string url) const {
    return {[url = std::move(url)](std::function<void(std::vector<Cookie>)> done) {
        if (auto store = detail::webCookieStore()) store->get(url, done);
        else runOnUiThread([done] { done({}); });
    }};
}
detail::CookieAwaiter<detail::Done> CookieManager::removeAllCookies() const {
    return {[](std::function<void(detail::Done)> done) {
        if (auto store = detail::webCookieStore()) store->removeAll([done] { done({}); });
        else runOnUiThread([done] { done({}); });
    }};
}
detail::CookieAwaiter<detail::Done> CookieManager::removeCookies(std::string url) const {
    return {[url = std::move(url)](std::function<void(detail::Done)> done) {
        if (auto store = detail::webCookieStore()) store->remove(url, [done] { done({}); });
        else runOnUiThread([done] { done({}); });
    }};
}
CookieManager WebViewCookieManager() { return {}; }

// ---- JSON ------------------------------------------------------------------------------------

namespace detail::json {
namespace {
struct Parser {
    std::string_view s;
    size_t at = 0;
    void space() {
        while (at < s.size() && (s[at] == ' ' || s[at] == '\t' || s[at] == '\n' || s[at] == '\r')) ++at;
    }
    bool take(char c) {
        space();
        if (at < s.size() && s[at] == c) return ++at, true;
        return false;
    }
    void expect(char c) {
        if (!take(c)) fail(std::string("'") + c + "' expected at " + std::to_string(at));
    }
    void word(std::string_view w) {
        if (s.substr(at, w.size()) != w) fail("unexpected text at " + std::to_string(at));
        at += w.size();
    }
    static void utf8(std::string& out, uint32_t c) {
        if (c < 0x80) out += char(c);
        else if (c < 0x800) out += char(0xC0 | (c >> 6)), out += char(0x80 | (c & 0x3F));
        else if (c < 0x10000) out += char(0xE0 | (c >> 12)), out += char(0x80 | ((c >> 6) & 0x3F)), out += char(0x80 | (c & 0x3F));
        else out += char(0xF0 | (c >> 18)), out += char(0x80 | ((c >> 12) & 0x3F)), out += char(0x80 | ((c >> 6) & 0x3F)), out += char(0x80 | (c & 0x3F));
    }
    uint32_t hex4() {
        if (at + 4 > s.size()) fail("a short \\u escape");
        uint32_t c = 0;
        auto [end, error] = std::from_chars(s.data() + at, s.data() + at + 4, c, 16);
        if (error != std::errc() || end != s.data() + at + 4) fail("a bad \\u escape");
        at += 4;
        return c;
    }
    std::string string() {
        expect('"');
        std::string out;
        while (true) {
            if (at >= s.size()) fail("an unended string");
            char c = s[at++];
            if (c == '"') return out;
            if (c != '\\') {
                out += c;
                continue;
            }
            if (at >= s.size()) fail("an unended string");
            switch (char e = s[at++]) {
            case 'n': out += '\n'; break;
            case 't': out += '\t'; break;
            case 'r': out += '\r'; break;
            case 'b': out += '\b'; break;
            case 'f': out += '\f'; break;
            case 'u': {
                uint32_t c1 = hex4();
                if (c1 >= 0xD800 && c1 < 0xDC00 && s.substr(at, 2) == "\\u") {  // (a surrogate pair)
                    at += 2;
                    uint32_t c2 = hex4();
                    c1 = 0x10000 + ((c1 - 0xD800) << 10) + (c2 - 0xDC00);
                }
                utf8(out, c1);
                break;
            }
            default: out += e;
            }
        }
    }
    Value value() {
        space();
        if (at >= s.size()) fail("a value expected");
        Value v;
        char c = s[at];
        if (c == '{') {
            ++at;
            v.kind = Value::Object;
            if (take('}')) return v;
            do {
                space();
                std::string key = string();
                expect(':');
                v.members.push_back({std::move(key), value()});
            } while (take(','));
            expect('}');
        } else if (c == '[') {
            ++at;
            v.kind = Value::Array;
            if (take(']')) return v;
            do v.items.push_back(value());
            while (take(','));
            expect(']');
        } else if (c == '"') {
            v.kind = Value::String;
            v.text = string();
        } else if (c == 't') {
            word("true");
            v.kind = Value::Bool, v.boolean = true;
        } else if (c == 'f') {
            word("false");
            v.kind = Value::Bool;
        } else if (c == 'n') {
            word("null");
        } else {
            size_t from = at;
            while (at < s.size() && (std::isdigit(static_cast<unsigned char>(s[at])) || std::strchr("+-.eE", s[at]))) ++at;
            if (at == from) fail("unexpected text at " + std::to_string(at));
            v.kind = Value::Number;
            v.text = std::string(s.substr(from, at - from));
            if (v.text.front() == '+') v.text.erase(0, 1);  // (from_chars takes no plus)
        }
        return v;
    }
};
} // namespace

std::string writeJson(const Value& v) {
    std::string out;
    switch (v.kind) {
    case Value::Null: out = "null"; break;
    case Value::Bool: out = v.boolean ? "true" : "false"; break;
    case Value::Number: out = v.text; break;
    case Value::String: quote(out, v.text); break;
    case Value::Array:
        out = "[";
        for (size_t i = 0; i < v.items.size(); ++i) out += (i ? "," : "") + writeJson(v.items[i]);
        out += "]";
        break;
    case Value::Object:
        out = "{";
        for (size_t i = 0; i < v.members.size(); ++i) {
            if (i) out += ",";
            quote(out, v.members[i].key);
            out += ":" + writeJson(v.members[i].value);
        }
        out += "}";
        break;
    }
    return out;
}

Value parse(std::string_view json) {
    Parser p{json};
    Value v = p.value();
    p.space();
    if (p.at != json.size()) fail("text after the value at " + std::to_string(p.at));
    return v;
}

void quote(std::string& out, std::string_view s) {
    out += '"';
    for (char c : s) {
        switch (c) {
        case '"': out += "\\\""; break;
        case '\\': out += "\\\\"; break;
        case '\n': out += "\\n"; break;
        case '\r': out += "\\r"; break;
        case '\t': out += "\\t"; break;
        case '\b': out += "\\b"; break;
        case '\f': out += "\\f"; break;
        default:
            if (static_cast<unsigned char>(c) < 0x20) {
                char buffer[8];
                std::snprintf(buffer, sizeof buffer, "\\u%04x", c);
                out += buffer;
            } else {
                out += c;
            }
        }
    }
    out += '"';
}
} // namespace detail::json

// ---- The WebView --------------------------------------------------------------------------

namespace detail {

namespace {

// A WebView's engine and what it shows: its latest frame as a bitmap (a new one when the size
// changes), redrawn as frames come.
struct EngineHolder {
    std::unique_ptr<WebEngine> engine;
    bool tried = false;
    ImageBitmap frame;
    MutableState<uint64_t> frameTick{0};
    MutableState<Cursor> cursor{Cursor::Default};  // the page's over it
    std::vector<uint8_t> scratch;
    std::optional<WebContent> loaded;  // what it was last told to load
    std::optional<WebSettings> applied;
    std::optional<WebViewNavigator> navigator;
    std::optional<WebViewJsBridge> bridge;
    std::optional<ConsoleBridge> console;
    std::shared_ptr<WebViewData> state;  // the state it shows (its engine's)
    std::string bridgeName;  // what the engine was told
    bool capturing = false, intercepting = false;
    float density = 1;
    int widthPx = -1, heightPx = -1;  // the size the engine was given, at that density
    float sizedAt = 0;
    bool focused = false;
    // What the page asked to show (dp from its top left: the caret typed at), shown again when the
    // room left for it shrinks (asked as the keyboard starts coming up, before the viewport is
    // shorter): the window's height above the keyboard, as the keyboard settles; how.
    std::optional<Rect> shown;
    float ime = 0, room = -1;
    std::function<void(Rect)> bringIntoView;
    std::optional<Job> bringing;
    ~EngineHolder() { detach(); }
    void detach() {
        if (state && state->engine == engine.get() && engine) {  // (what it was, kept in the state for the next WebView)
            if (auto session = engine->saveState()) state->viewState = WebViewBundle{std::move(*session)};
            state->scroll = engine->scrollOffset();
            state->engine = nullptr;
        }
        if (navigator && navigator->data_->engine == engine.get()) navigator->data_->engine = nullptr;
        if (bridge && bridge->data_->engine == engine.get()) bridge->data_->engine = nullptr;
    }
};

// What the WebView tells of its work (WebSettings.logSeverity, KLogger's): to stderr.
KLogSeverity& minSeverity() {
    static KLogSeverity severity = KLogSeverity::Info;
    return severity;
}
void log(KLogSeverity severity, const std::string& what) {
    if (severity >= minSeverity()) std::fprintf(stderr, "kompoz: webview: %s\n", what.c_str());
}

// The page's postMessage to the bridge: {methodName, params, callbackId} (params a string, or any JSON as its text).
std::optional<JsMessage> jsMessageOf(const std::string& text) {
    try {
        json::Value v = json::parse(text);
        if (v.kind != json::Value::Object) return std::nullopt;
        JsMessage m;
        for (const auto& [key, item] : v.members) {
            if (key == "methodName" && item.kind == json::Value::String) m.methodName = item.text;
            else if (key == "callbackId" && item.kind == json::Value::Number) m.callbackId = std::atoi(item.text.c_str());
            else if (key == "params") {
                if (item.kind == json::Value::String) m.params = item.text;
                else if (item.kind != json::Value::Null) m.params = json::writeJson(item);
            }
        }
        return m;
    } catch (const std::invalid_argument&) {
        return std::nullopt;
    }
}

// The time as the platforms' console bridge gives it: UTC, yyyy-MM-dd'T'HH:mm:ss.SSS'Z'.
std::string utcNow() {
    auto now = std::chrono::system_clock::now();
    std::time_t t = std::chrono::system_clock::to_time_t(now);
    int ms = int(std::chrono::duration_cast<std::chrono::milliseconds>(now.time_since_epoch()).count() % 1000);
    std::tm tm{};
#ifdef _WIN32
    gmtime_s(&tm, &t);
#else
    gmtime_r(&t, &tm);
#endif
    char buffer[40];
    std::strftime(buffer, sizeof buffer, "%Y-%m-%dT%H:%M:%S", &tm);
    char out[48];
    std::snprintf(out, sizeof out, "%s.%03dZ", buffer, ms);
    return out;
}

// Kompoz's pointer as the engine's: px from the page's top left.
WebEngine::PointerKind kindOf(PointerEventType type) {
    switch (type) {
    case PointerEventType::Press: return WebEngine::PointerKind::Press;
    case PointerEventType::Release: return WebEngine::PointerKind::Release;
    case PointerEventType::Enter: return WebEngine::PointerKind::Enter;
    case PointerEventType::Exit: return WebEngine::PointerKind::Leave;
    default: return WebEngine::PointerKind::Move;
    }
}

// The mouse over the page without a button (its moves with one are the pointerInput's).
void hover(EngineHolder& holder, PointerEvent& e) {
    if (!holder.engine || (e.type == PointerEventType::Move && e.change.pressed)) return;
    float k = holder.density;
    holder.engine->pointer(kindOf(e.type), e.change.position.x * k, e.change.position.y * k, 0, e.keyboardModifiers, 0);
}

} // namespace

void WebView(const WebViewState& state, const Modifier& modifier, const WebViewOptions& options, CallSite site) {
    KompozableScope scope(site);
    auto& own = remember([] { return WebViewNavigator(); });
    WebViewNavigator navigator = options.navigator.value_or(own);
    auto& holderRef = remember([] { return std::make_shared<EngineHolder>(); });
    std::shared_ptr<EngineHolder> holder = holderRef;
    std::weak_ptr<EngineHolder> weak = holder;
    holder->density = LocalDensity.current().density;
    if (!holder->tried) {
        holder->tried = true;
        auto data = state.data_;
        WebViewNavigator nav = navigator;
        WebEngine::Events events{
            .frame =
                [weak] {
                    auto h = weak.lock();
                    if (!h || !h->engine) return;
                    int w = 0, hgt = 0;
                    if (!h->engine->lastFrame(h->scratch, w, hgt) || w <= 0 || hgt <= 0) return;
                    if (h->frame.empty() || h->frame.width() != w || h->frame.height() != hgt) h->frame = ImageBitmap(w, hgt);
                    bitmaps::store(h->frame, h->scratch, true);
                    h->frameTick.set(h->frameTick.peek() + 1);
                },
            .loading =
                [data](LoadingState s) {
                    if (s.isLoading() && !data->loadingState.peek().isLoading()) data->errors.set({});  // (a new load: its errors anew)
                    data->loadingState.set(s);
                },
            .urlChanged = [data](std::string url) { data->lastLoadedUrl.set(std::move(url)); },
            .titleChanged = [data](std::string title) { data->pageTitle.set(std::move(title)); },
            .historyChanged =
                [nav](bool back, bool forward) {
                    nav.data_->canGoBack.set(back);
                    nav.data_->canGoForward.set(forward);
                },
            .error =
                [data](WebViewError e) {
                    log(KLogSeverity::Error, "load failed: " + std::to_string(e.code) + " " + e.description);
                    auto errors = data->errors.peek();
                    errors.push_back(std::move(e));
                    data->errors.set(std::move(errors));
                },
            .jsMessage =
                [weak](std::string text) {
                    auto h = weak.lock();
                    if (!h || !h->bridge) return;
                    auto message = jsMessageOf(text);
                    if (!message) return log(KLogSeverity::Warn, "not a JS bridge message: " + text);
                    log(KLogSeverity::Debug, "JS bridge: " + message->methodName + " " + message->params);
                    h->bridge->dispatch(std::move(*message));
                },
            .console =
                [weak](std::string level, std::string content, std::optional<std::string> sourceId, int line) {
                    auto h = weak.lock();
                    if (h && h->console) h->console->emitFromPlatform(std::move(level), std::move(content), std::move(sourceId), line, utcNow());
                },
            .navigation =
                [weak](WebRequest request, std::function<void(bool)> decide) {
                    auto h = weak.lock();
                    auto interceptor = h && h->navigator ? h->navigator->requestInterceptor() : nullptr;
                    if (!interceptor) return decide(true);
                    WebViewNavigator navigator = *h->navigator;
                    WebRequestInterceptResult result = interceptor->onInterceptUrlRequest(request, navigator);
                    if (auto* m = std::get_if<WebRequestInterceptResult::Modify>(&result.kompoz_value)) {
                        log(KLogSeverity::Debug, "request " + request.url + " made " + m->request.url);
                        decide(false);
                        if (h->engine) h->engine->skipNextDecision();  // (the load it makes isn't asked again)
                        navigator.stopLoading();
                        navigator.loadUrl(m->request.url, m->request.headers);
                        return;
                    }
                    bool allow = std::holds_alternative<WebRequestInterceptResult::AllowResult>(result.kompoz_value);
                    if (!allow) log(KLogSeverity::Debug, "request " + request.url + " rejected");
                    decide(allow);
                },
            .cursor =
                [weak](Cursor c) {
                    if (auto h = weak.lock()) h->cursor.set(c);
                },
            .bringIntoView =
                [weak](Rect px) {
                    auto h = weak.lock();
                    if (!h) return;
                    float k = h->density;
                    h->shown = Rect{px.x / k, px.y / k, px.width / k, px.height / k};
                    if (h->bringIntoView) h->bringIntoView(*h->shown);
                },
        };
        holder->engine = makeWebEngine(std::move(events), [](std::function<void()> f) { runOnUiThread(std::move(f)); });
        if (holder->engine && options.onCreated) options.onCreated();
    }
    WebEngine* engine = holder->engine.get();
    // The navigator's commands go to this engine (those it was asked before, now).
    if (engine && navigator.data_->engine != engine) {
        if (holder->navigator && holder->navigator->data_->engine == engine) holder->navigator->data_->engine = nullptr;
        navigator.data_->engine = engine;
        holder->navigator = navigator;
    }
    // The JS bridge, the console, the interceptor: told to the engine before it loads anything.
    if (engine) {
        if (holder->state != state.data_) {
            if (holder->state && holder->state->engine == engine) holder->state->engine = nullptr;
            holder->state = state.data_;
            holder->state->engine = engine;
        }
        if (holder->bridge != options.webViewJsBridge) {
            if (holder->bridge && holder->bridge->data_->engine == engine) holder->bridge->data_->engine = nullptr;
            holder->bridge = options.webViewJsBridge;
            if (holder->bridge) holder->bridge->data_->engine = engine;
        }
        std::string bridgeName = holder->bridge ? holder->bridge->jsBridgeName() : std::string();
        if (holder->bridgeName != bridgeName) engine->setJsBridge(holder->bridgeName = bridgeName);
        holder->console = options.consoleBridge;
        if (holder->capturing != options.consoleBridge.has_value()) engine->setConsoleCapture(holder->capturing = options.consoleBridge.has_value());
        bool intercepting = navigator.requestInterceptor() != nullptr;
        if (holder->intercepting != intercepting) engine->setIntercepting(holder->intercepting = intercepting);
    }
    auto onDispose = options.onDispose;
    DisposableEffect(holder, [holder, onDispose]() -> std::function<void()> {
        return [holder, onDispose] {
            if (holder->engine && onDispose) onDispose();
            holder->detach();
            holder->engine.reset();
        };
    });
    if (!engine) {
        // No engine here: said where the page would be.
        Box(modifier.fillMaxSize(), Alignment::Center, [] {
            Text(LocalStrings.current().webViewUnavailable);
        });
        return;
    }
    // The settings, and what to show, as they change (the settings first: the page loads with them).
    WebSettings settings = state.webSettings();
    if (!holder->applied || *holder->applied != settings) {
        holder->applied = settings;
        minSeverity() = settings.logSeverity;
        engine->applySettings(settings);
    }
    WebContent content = state.content();
    if (!holder->loaded || *holder->loaded != content) {
        bool first = !holder->loaded;
        holder->loaded = content;
        if (!std::holds_alternative<WebContent::NavigatorOnly>(content.kompoz_value)) engine->load(content);
        else if (first && state.data_->viewState) engine->restoreState(state.data_->viewState->data, state.data_->scroll);  // (shown again)
    }
    // What the navigator was asked before it had this engine, now (after what the state shows).
    auto waiting = std::exchange(navigator.data_->waiting, {});
    for (auto& command : waiting) command(*engine);
    // The system's back: back in the page's history while it can.
    BackHandler(options.captureBackPresses && navigator.canGoBack(), [navigator] { navigator.navigateBack(); });

    // What the page asks to show, brought into view; again as the keyboard settles while it has the
    // focus (the caret of the field typed in stays above it).
    auto& bringRequester = remember([] { return BringIntoViewRequester(); });
    CoroutineScope coroutines = rememberCoroutineScope();
    holder->bringIntoView = [holder = holder.get(), coroutines, bring = bringRequester](Rect r) {
        if (holder->bringing) holder->bringing->cancel();
        holder->bringing = coroutines.launch([bring, r]() -> Task { co_await bring.bringIntoView(r); });
    };
    const SystemInsets& insets = LocalSystemInsets.current();
    float windowHeight = LocalWindowInfo.current().containerSize.height;
    SideEffect([holder, insets, windowHeight] {
        if (!insets.imeAnimating) holder->ime = insets.ime.bottom;
        float room = windowHeight - holder->ime;
        bool less = holder->room >= 0 && room < holder->room;
        holder->room = room;
        if (less && holder->focused && holder->shown) holder->bringIntoView(*holder->shown);
    });

    // A press focuses it (its keys, then, are the page's).
    auto& focusRequester = remember([] { return FocusRequester(); });
    FocusRequester requester = focusRequester;
    Modifier m = modifier
                     .onSizeChanged([holder](Size size) {
                         // (told again as the WebView is composed again: the engine only when it changed)
                         int w = int(std::lround(size.width * holder->density)), h = int(std::lround(size.height * holder->density));
                         if (!holder->engine || (w == holder->widthPx && h == holder->heightPx && holder->density == holder->sizedAt)) return;
                         holder->widthPx = w, holder->heightPx = h, holder->sizedAt = holder->density;
                         holder->engine->resize(w, h, holder->density);
                     })
                     .onGloballyPositioned([holder](const LayoutCoordinates& c) {
                         if (!holder->engine) return;
                         float k = holder->density;
                         Offset at = c.positionInWindow();
                         Rect shown = c.boundsInWindow();
                         holder->engine->place(at.x * k, at.y * k);
                         holder->engine->clip(Rect{shown.x * k, shown.y * k, std::max(0.f, shown.width) * k, std::max(0.f, shown.height) * k});
                     })
                     .clipToBounds()
                     .pointerHoverIcon(holder->cursor.get())
                     .drawBehind([holder](DrawScope& d) {
                         holder->frameTick.get();  // (drawn again with each frame)
                         if (!holder->frame.empty())
                             d.drawImage(holder->frame, IntOffset{0, 0}, IntSize{holder->frame.width(), holder->frame.height()}, Offset{},
                                         Size{holder->frame.width() / holder->density, holder->frame.height() / holder->density});
                     })
                     .pointerInput(holder.get(), [holder, requester](PointerInputScope& s) -> Task {
                         int64_t lastPress = -1;
                         Offset lastAt;
                         int clicks = 0;
                         while (true) {
                             PointerEvent e = co_await s.awaitPointerEvent();
                             if (!holder->engine) continue;
                             float k = holder->density;
                             Offset p = e.change.position;
                             int button = e.button ? int(*e.button) + 1 : 1;
                             if (e.type == PointerEventType::Press) {
                                 // (clicks counted as the platform does: quick and near the last one)
                                 bool again = lastPress >= 0 && e.change.uptimeMillis - lastPress < s.viewConfiguration().doubleTapTimeoutMillis() &&
                                              std::hypot(p.x - lastAt.x, p.y - lastAt.y) < s.viewConfiguration().touchSlop;
                                 clicks = again ? clicks + 1 : 1;
                                 lastPress = e.change.uptimeMillis;
                                 lastAt = p;
                                 e.change.consume();
                                 // (each press: pointing ends the keyboard focus of all but text fields; this
                                 // takes it back in the same frame, so the page doesn't see it leave)
                                 requester.requestFocus();
                             }
                             if (e.type == PointerEventType::Move && e.change.pressed) e.change.consume();
                             holder->engine->pointer(kindOf(e.type), p.x * k, p.y * k, button, e.keyboardModifiers, clicks);
                         }
                     })
                     // (the mouse over it without a button: pointerInput hears only presses' moves)
                     .onPointerEvent(PointerEventType::Enter, [holder](PointerEvent& e) { hover(*holder, e); })
                     .onPointerEvent(PointerEventType::Move, [holder](PointerEvent& e) { hover(*holder, e); })
                     .onPointerEvent(PointerEventType::Exit, [holder](PointerEvent& e) { hover(*holder, e); })
                     .onPointerEvent(PointerEventType::Scroll,
                                     [holder](PointerEvent& e) {
                                         if (!holder->engine) return;
                                         float k = holder->density;
                                         holder->engine->scroll(e.change.position.x * k, e.change.position.y * k, e.change.scrollDelta.x,
                                                                e.change.scrollDelta.y, e.keyboardModifiers);
                                         e.change.consume();
                                     })
                     .onFocusChanged([holder](FocusState f) {
                         if (holder->engine && holder->focused != f.isFocused) {
                             holder->focused = f.isFocused;
                             if (!f.isFocused) holder->shown.reset();
                             holder->engine->focus(f.isFocused);
                         }
                     })
                     .onKeyEvent([holder](const KeyEvent& e) {
                         if (!holder->engine || !holder->focused) return false;
                         holder->engine->key(e);
                         return true;  // (the page's, as a text field's)
                     })
                     .focusRequester(requester)
                     .bringIntoViewRequester(bringRequester)
                     .focusable();
    Box(m);
}

namespace {
WebEngineFactory& engineFactory() {
    static WebEngineFactory factory;
    return factory;
}
} // namespace
void setWebEngineFactory(WebEngineFactory factory) { engineFactory() = std::move(factory); }
std::unique_ptr<WebEngine> makeWebEngine(WebEngine::Events events, std::function<void(std::function<void()>)> post) {
    return engineFactory() ? engineFactory()(std::move(events), std::move(post)) : nullptr;
}

} // namespace detail

} // namespace kompoz
