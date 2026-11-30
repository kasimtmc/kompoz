#pragma once

// Web pages in a composable (KevinnZou's compose-webview-multiplatform, the WebView Compose apps
// use; Compose has none). Its state says what to show and how loading goes, its navigator moves it:
//
//   val state = rememberWebViewState("https://kotlinlang.org")
//   val navigator = rememberWebViewNavigator()
//   Column {
//       Text(state.pageTitle ?: "")
//       if (state.isLoading) LinearProgressIndicator(progress = { (state.loadingState as? LoadingState.Loading)?.progress ?: 0f })
//       WebView(state = state, navigator = navigator, modifier = Modifier.fillMaxSize())
//   }
//
// Each platform's own engine draws the page: on Linux WPE WebKit (when Kompoz was built with it:
// KOMPOZ_WITH_WPE), drawing into a picture shown as any other here (clipped, turned, drawn over);
// without an engine the WebView says so where the page would be.

#include "layout.hpp"
#include "coroutines.hpp"
#include "named.hpp"
#include "runtime.hpp"

#include <charconv>
#include <concepts>
#include <coroutine>
#include <functional>
#include <map>
#include <stdexcept>
#include <memory>
#include <optional>
#include <string>
#include <variant>
#include <vector>

namespace kompoz {

// How loading goes (compose-webview-multiplatform's LoadingState): not started, under way (its
// progress, 0..1), done.
struct LoadingState {
    struct Initializing {
        friend bool operator==(const Initializing&, const Initializing&) = default;
    };
    struct Loading {
        float progress = 0;
        friend bool operator==(const Loading&, const Loading&) = default;
    };
    struct Finished {
        friend bool operator==(const Finished&, const Finished&) = default;
    };
    std::variant<Initializing, Loading, Finished> kompoz_value;  // (a sealed class's: `is LoadingState.Loading`)
    LoadingState(Initializing s = {}) : kompoz_value(s) {}
    LoadingState(Loading s) : kompoz_value(s) {}
    LoadingState(Finished s) : kompoz_value(s) {}
    bool isLoading() const { return std::holds_alternative<Loading>(kompoz_value); }
    bool isFinished() const { return std::holds_alternative<Finished>(kompoz_value); }
    float progress() const { return isLoading() ? std::get<Loading>(kompoz_value).progress : isFinished() ? 1.f : 0.f; }
    friend bool operator==(const LoadingState&, const LoadingState&) = default;
};

// Where a file of WebContent::File is read from (compose-webview-multiplatform's
// WebViewFileReadType): the app's resources (Kompoz's resource directory), or a path.
enum class WebViewFileReadType { ASSET_RESOURCES, COMPOSE_RESOURCE_FILES };

// What a WebView shows (compose-webview-multiplatform's WebContent).
struct WebContent {
    struct Url {
        std::string url;
        std::map<std::string, std::string> additionalHttpHeaders;
        friend bool operator==(const Url&, const Url&) = default;
    };
    struct Data {
        std::string data;
        std::optional<std::string> baseUrl;
        std::string encoding = "utf-8";
        std::optional<std::string> mimeType, historyUrl;
        friend bool operator==(const Data&, const Data&) = default;
    };
    struct File {
        std::string fileName;
        WebViewFileReadType readType = WebViewFileReadType::ASSET_RESOURCES;
        friend bool operator==(const File&, const File&) = default;
    };
    struct Post {
        std::string url;
        std::vector<uint8_t> postData;
        friend bool operator==(const Post&, const Post&) = default;
    };
    struct NavigatorOnly {
        friend bool operator==(const NavigatorOnly&, const NavigatorOnly&) = default;
    };
    std::variant<NavigatorOnly, Url, Data, File, Post> kompoz_value;  // (a sealed class's)
    WebContent(NavigatorOnly c = {}) : kompoz_value(c) {}
    WebContent(Url c) : kompoz_value(std::move(c)) {}
    WebContent(Data c) : kompoz_value(std::move(c)) {}
    WebContent(File c) : kompoz_value(std::move(c)) {}
    WebContent(Post c) : kompoz_value(std::move(c)) {}
    friend bool operator==(const WebContent&, const WebContent&) = default;
};

// A failed load (compose-webview-multiplatform's WebViewError).
struct WebViewError {
    int code = 0;
    std::string description;
    bool isFromMainFrame = true;
    friend bool operator==(const WebViewError&, const WebViewError&) = default;
};

// The page's settings (compose-webview-multiplatform's WebSettings, the ones every engine has):
// the state's own, changed in place (state.webSettings().isJavaScriptEnabled = false), taken by
// the WebView as it is composed.
// How much the WebView logs (compose-webview-multiplatform's KLogSeverity): what it tells of its
// work (to stderr, "kompoz: webview: …"), from this level up.
enum class KLogSeverity { Verbose, Debug, Info, Warn, Error, Assert };

// Each platform's own settings (compose-webview-multiplatform's PlatformWebSettings), taken where
// that platform's engine is.
struct PlatformWebSettings {
    struct AndroidWebSettings {
        bool allowFileAccess = false;
        int textZoom = 100;
        bool useWideViewPort = false;
        std::string standardFontFamily = "sans-serif";
        int defaultFontSize = 16;
        bool loadsImagesAutomatically = true, isAlgorithmicDarkeningAllowed = false, safeBrowsingEnabled = true, domStorageEnabled = false;
        bool mediaPlaybackRequiresUserGesture = true, allowProtectedMedia = false, allowMidiSysexMessages = false, hideDefaultVideoPoster = false;
        struct LayerType {
            static constexpr int NONE = 0, SOFTWARE = 1, HARDWARE = 2;
        };
        int layerType = LayerType::HARDWARE;
        bool enableSandbox = false;
        std::string sandboxSubdomain = "/app/";
        friend bool operator==(const AndroidWebSettings&, const AndroidWebSettings&) = default;
    };
    // (the desktop's: Linux takes disablePopupWindows; the others are its KCEF's)
    struct DesktopWebSettings {
        bool offScreenRendering = false, transparent = true, disablePopupWindows = false;
        friend bool operator==(const DesktopWebSettings&, const DesktopWebSettings&) = default;
    };
    struct IOSWebSettings {
        bool opaque = false;
        std::optional<Color> backgroundColor, underPageBackgroundColor;
        bool bounces = true, scrollEnabled = true, showHorizontalScrollIndicator = true, showVerticalScrollIndicator = true;
        bool mediaPlaybackRequiresUserGesture = true, isInspectable = false;
        friend bool operator==(const IOSWebSettings&, const IOSWebSettings&) = default;
    };
    struct WasmJSWebSettings {
        std::optional<Color> backgroundColor;
        bool showBorder = false;
        std::string borderStyle = "1px solid #ccc";
        bool enableSandbox = false;
        std::string sandboxPermissions = "allow-scripts allow-same-origin allow-forms";
        bool allowFullscreen = true;
        std::optional<std::string> customContainerStyle;
        bool enableConsoleLogging = false;
        friend bool operator==(const WasmJSWebSettings&, const WasmJSWebSettings&) = default;
    };
};

struct WebSettings {
    bool isJavaScriptEnabled = true;
    std::optional<std::string> customUserAgentString;
    double zoomLevel = 1;
    bool supportZoom = true;
    bool allowFileAccessFromFileURLs = false, allowUniversalAccessFromFileURLs = false;
    KLogSeverity logSeverity = KLogSeverity::Info;
    Color backgroundColor = colors::Transparent;
    PlatformWebSettings::AndroidWebSettings androidWebSettings;
    PlatformWebSettings::DesktopWebSettings desktopWebSettings;
    PlatformWebSettings::IOSWebSettings iOSWebSettings;
    PlatformWebSettings::WasmJSWebSettings wasmJSWebSettings;
    friend bool operator==(const WebSettings&, const WebSettings&) = default;
};

// A cookie (compose-webview-multiplatform's Cookie): expiresDate and maxAge in seconds; one without
// an expiry, or isSessionOnly, lasts as long as the app. toString() is its Set-Cookie line.
#pragma push_macro("STRICT")  // (windows.h's macro: here the policy's name)
#undef STRICT
struct Cookie {
    enum class HTTPCookieSameSitePolicy { NONE, LAX, STRICT };
    std::string name, value;
    std::optional<std::string> domain, path;
    std::optional<int64_t> expiresDate;
    bool isSessionOnly = false;
    std::optional<HTTPCookieSameSitePolicy> sameSite;
    std::optional<bool> isSecure, isHttpOnly;
    std::optional<int64_t> maxAge;
    std::string toString() const;
    friend bool operator==(const Cookie&, const Cookie&) = default;
};
#pragma pop_macro("STRICT")

namespace detail {
// Runs `begin` and suspends the coroutine until the call it is given (`resume`, on the UI thread)
// says it is done (not when it was cancelled meanwhile).
void awaitWebCall(JobState& job, std::coroutine_handle<> h, std::function<void(std::function<void()> resume)> begin);
// What a cookie call gives back when it is done, awaited in a coroutine (co_await).
template <class T>
struct CookieAwaiter {
    std::function<void(std::function<void(T)>)> start;  // begins it; the call it is given has the result (on the UI thread)
    std::shared_ptr<std::optional<T>> result = std::make_shared<std::optional<T>>();
    bool await_ready() const noexcept { return false; }
    template <class P>
    void await_suspend(std::coroutine_handle<P> h) {
        suspend(*h.promise().job, h);
    }
    T await_resume() { return std::move(**result); }

private:
    void suspend(JobState& job, std::coroutine_handle<> h) {
        awaitWebCall(job, h, [start = start, result = result](std::function<void()> resume) {
            start([result, resume](T value) {
                *result = std::move(value);
                resume();
            });
        });
    }
};
struct Done {};  // (a call giving nothing)
} // namespace detail

// The WebViews' cookies (compose-webview-multiplatform's CookieManager; one store for all of an app's
// WebViews): their calls suspend until done, in a coroutine (LaunchedEffect's, a scope's).
class CookieManager {
public:
    detail::CookieAwaiter<detail::Done> setCookie(std::string url, Cookie cookie) const;
    detail::CookieAwaiter<std::vector<Cookie>> getCookies(std::string url) const;
    detail::CookieAwaiter<detail::Done> removeAllCookies() const;
    detail::CookieAwaiter<detail::Done> removeCookies(std::string url) const;
};
CookieManager WebViewCookieManager();

namespace detail {
struct WebViewData;
}

// A WebView's saved state (compose-webview-multiplatform's WebViewBundle): its engine's session
// (the history, the page), as the engine writes it.
struct WebViewBundle {
    std::vector<uint8_t> data;
    friend bool operator==(const WebViewBundle&, const WebViewBundle&) = default;
};

// A WebView's state (compose-webview-multiplatform's WebViewState): what it should show (setting
// content loads it), and what it shows: the last URL, the title, how loading goes, the errors of
// the current load (observed); its settings. Copies share it.
class WebViewState {
public:
    explicit WebViewState(WebContent content = {});
    std::optional<std::string> lastLoadedUrl() const;
    WebContent content() const;
    void setContent(WebContent content) const;
    LoadingState loadingState() const;
    bool isLoading() const { return !loadingState().isFinished(); }
    std::optional<std::string> pageTitle() const;
    std::vector<WebViewError> errorsForCurrentRequest() const;
    WebSettings& webSettings() const;
    CookieManager cookieManager() const { return {}; }
    // What its WebView was when it went (or when the state was saved: rememberSaveableWebViewState),
    // shown again by the next WebView of a NavigatorOnly state; the page's scroll then, in px.
    std::optional<WebViewBundle> viewState() const;
    std::pair<int, int> scrollOffset() const;
    friend bool operator==(const WebViewState& a, const WebViewState& b) { return a.data_ == b.data_; }
    std::shared_ptr<detail::WebViewData> data_;
};
// (written out as the library's saver writes it: pagetitle, lastloaded, bundle, scrollOffset)
template <>
struct Saver<WebViewState> {
    static SavedValue save(const WebViewState& state);
    static std::optional<WebViewState> restore(const SavedValue& saved);
};

WebViewState rememberWebViewState(std::string url, std::map<std::string, std::string> additionalHttpHeaders = {},
                                  std::function<void(WebSettings&)> extraSettings = {}, CallSite site = CallSite::current());
WebViewState rememberWebViewStateWithHTMLData(std::string data, std::optional<std::string> baseUrl = {}, std::string encoding = "utf-8",
                                              std::optional<std::string> mimeType = {}, std::optional<std::string> historyUrl = {},
                                              CallSite site = CallSite::current());
WebViewState rememberWebViewStateWithHTMLFile(std::string fileName, WebViewFileReadType readType = WebViewFileReadType::ASSET_RESOURCES,
                                              CallSite site = CallSite::current());
// A state saved with the app's (compose-webview-multiplatform's rememberSaveableWebViewState): its
// WebView's history, page and scroll, the title and URL. It shows nothing of its own (NavigatorOnly:
// `if (state.viewState == null) navigator.loadUrl(url)`); `url` and the headers are the library's
// signature's.
WebViewState rememberSaveableWebViewState(std::string url, std::map<std::string, std::string> additionalHttpHeaders = {},
                                          CallSite site = CallSite::current());
// By name: rememberWebViewState(url, extraSettings = { … }), rememberWebViewStateWithHTMLData(data = …, baseUrl = …).
template <class... A>
    requires(detail::anyNamedArgument<A...>)
WebViewState rememberWebViewState(A&&... args) {
    namespace n = detail::names;
    using P = detail::Params<n::Url, n::AdditionalHttpHeaders, n::ExtraSettings>;
    static_assert(P::check<A...>());
    std::map<std::string, std::string> headers;
    std::function<void(WebSettings&)> extraSettings;
    P::template set<n::AdditionalHttpHeaders>(headers, args...);
    P::template set<n::ExtraSettings>(extraSettings, args...);
    return rememberWebViewState(std::string(P::template arg<n::Url>(args...)), std::move(headers), std::move(extraSettings));
}
template <class... A>
    requires(detail::anyNamedArgument<A...>)
WebViewState rememberSaveableWebViewState(A&&... args) {
    namespace n = detail::names;
    using P = detail::Params<n::Url, n::AdditionalHttpHeaders>;
    static_assert(P::check<A...>());
    std::map<std::string, std::string> headers;
    P::template set<n::AdditionalHttpHeaders>(headers, args...);
    return rememberSaveableWebViewState(std::string(P::template arg<n::Url>(args...)), std::move(headers));
}
template <class... A>
    requires(detail::anyNamedArgument<A...>)
WebViewState rememberWebViewStateWithHTMLData(A&&... args) {
    namespace n = detail::names;
    using P = detail::Params<n::Data, n::BaseUrl, n::Encoding, n::MimeType, n::HistoryUrl>;
    static_assert(P::check<A...>());
    std::optional<std::string> baseUrl, mimeType, historyUrl;
    std::string encoding = "utf-8";
    P::template set<n::BaseUrl>(baseUrl, args...);
    P::template set<n::Encoding>(encoding, args...);
    P::template set<n::MimeType>(mimeType, args...);
    P::template set<n::HistoryUrl>(historyUrl, args...);
    return rememberWebViewStateWithHTMLData(std::string(P::template arg<n::Data>(args...)), std::move(baseUrl), std::move(encoding), std::move(mimeType),
                                            std::move(historyUrl));
}
template <class... A>
    requires(detail::anyNamedArgument<A...>)
WebViewState rememberWebViewStateWithHTMLFile(A&&... args) {
    namespace n = detail::names;
    using P = detail::Params<n::FileName, n::ReadType>;
    static_assert(P::check<A...>());
    WebViewFileReadType readType = WebViewFileReadType::ASSET_RESOURCES;
    P::template set<n::ReadType>(readType, args...);
    return rememberWebViewStateWithHTMLFile(std::string(P::template arg<n::FileName>(args...)), readType);
}

class WebViewNavigator;

// A navigation the page is about to make (compose-webview-multiplatform's WebRequest), and what a
// RequestInterceptor makes of it: let it go, stop it, or load another request instead.
struct WebRequest {
    std::string url;
    std::map<std::string, std::string> headers;
    bool isForMainFrame = false, isRedirect = false;
    std::string method = "GET";
    friend bool operator==(const WebRequest&, const WebRequest&) = default;
};
struct WebRequestInterceptResult {
    struct AllowResult {
        friend bool operator==(const AllowResult&, const AllowResult&) = default;
    };
    struct RejectResult {
        friend bool operator==(const RejectResult&, const RejectResult&) = default;
    };
    struct Modify {
        WebRequest request;
        friend bool operator==(const Modify&, const Modify&) = default;
    };
    // (results themselves, as Kotlin's data objects: `if (…) Reject else Allow` is one type)
    static const WebRequestInterceptResult Allow, Reject;
    std::variant<AllowResult, RejectResult, Modify> kompoz_value;  // (a sealed class's)
    WebRequestInterceptResult(AllowResult r = {}) : kompoz_value(r) {}
    WebRequestInterceptResult(RejectResult r) : kompoz_value(r) {}
    WebRequestInterceptResult(Modify r) : kompoz_value(std::move(r)) {}
    friend bool operator==(const WebRequestInterceptResult&, const WebRequestInterceptResult&) = default;
};
inline const WebRequestInterceptResult WebRequestInterceptResult::Allow{AllowResult{}};
inline const WebRequestInterceptResult WebRequestInterceptResult::Reject{RejectResult{}};
// Asked of the main frame's pages before they show (not of the load a Modify made); on Linux as each
// one's response comes (WebKit's navigation decisions don't tell a subframe's apart before 2.56).
class RequestInterceptor {
public:
    virtual ~RequestInterceptor() = default;
    virtual WebRequestInterceptResult onInterceptUrlRequest(WebRequest request, WebViewNavigator navigator) = 0;
};

// Moves a WebView (compose-webview-multiplatform's WebViewNavigator): back and forward, reload,
// stop, load something else, run JavaScript (its result, as JSON, to the callback). What it is
// asked while no WebView uses it waits for one.
class WebViewNavigator {
public:
    explicit WebViewNavigator(std::shared_ptr<RequestInterceptor> requestInterceptor = nullptr);
    std::shared_ptr<RequestInterceptor> requestInterceptor() const;
    bool canGoBack() const;     // (observed)
    bool canGoForward() const;  // (observed)
    void navigateBack() const;
    void navigateForward() const;
    void reload() const;
    void stopLoading() const;
    void loadUrl(std::string url, std::map<std::string, std::string> additionalHttpHeaders = {}) const;
    void loadHtml(std::string html, std::optional<std::string> baseUrl = {}, std::optional<std::string> mimeType = {},
                  std::optional<std::string> encoding = "utf-8", std::optional<std::string> historyUrl = {}) const;
    void loadHtmlFile(std::string fileName, WebViewFileReadType readType = WebViewFileReadType::ASSET_RESOURCES) const;
    void postUrl(std::string url, std::vector<uint8_t> postData) const;
    void evaluateJavaScript(std::string script, std::function<void(std::string)> callback = {}) const;
    // By name: loadHtml(html = …, baseUrl = …), evaluateJavaScript(script = …, callback = …), …
    template <class... A>
        requires(detail::anyNamedArgument<A...>)
    void loadUrl(A&&... args) const {
        namespace n = detail::names;
        using P = detail::Params<n::Url, n::AdditionalHttpHeaders>;
        static_assert(P::check<A...>());
        std::map<std::string, std::string> headers;
        P::template set<n::AdditionalHttpHeaders>(headers, args...);
        loadUrl(std::string(P::template arg<n::Url>(args...)), std::move(headers));
    }
    template <class... A>
        requires(detail::anyNamedArgument<A...>)
    void loadHtml(A&&... args) const {
        namespace n = detail::names;
        using P = detail::Params<n::Html, n::BaseUrl, n::MimeType, n::Encoding, n::HistoryUrl>;
        static_assert(P::check<A...>());
        std::optional<std::string> baseUrl, mimeType, encoding = "utf-8", historyUrl;
        P::template set<n::BaseUrl>(baseUrl, args...);
        P::template set<n::MimeType>(mimeType, args...);
        P::template set<n::Encoding>(encoding, args...);
        P::template set<n::HistoryUrl>(historyUrl, args...);
        loadHtml(std::string(P::template arg<n::Html>(args...)), std::move(baseUrl), std::move(mimeType), std::move(encoding), std::move(historyUrl));
    }
    template <class... A>
        requires(detail::anyNamedArgument<A...>)
    void loadHtmlFile(A&&... args) const {
        namespace n = detail::names;
        using P = detail::Params<n::FileName, n::ReadType>;
        static_assert(P::check<A...>());
        WebViewFileReadType readType = WebViewFileReadType::ASSET_RESOURCES;
        P::template set<n::ReadType>(readType, args...);
        loadHtmlFile(std::string(P::template arg<n::FileName>(args...)), readType);
    }
    template <class... A>
        requires(detail::anyNamedArgument<A...>)
    void postUrl(A&&... args) const {
        namespace n = detail::names;
        using P = detail::Params<n::Url, n::PostData>;
        static_assert(P::check<A...>());
        postUrl(std::string(P::template arg<n::Url>(args...)), std::vector<uint8_t>(P::template arg<n::PostData>(args...)));
    }
    template <class... A>
        requires(detail::anyNamedArgument<A...>)
    void evaluateJavaScript(A&&... args) const {
        namespace n = detail::names;
        using P = detail::Params<n::Script, n::Callback>;
        static_assert(P::check<A...>());
        std::function<void(std::string)> callback;
        P::template set<n::Callback>(callback, args...);
        evaluateJavaScript(std::string(P::template arg<n::Script>(args...)), std::move(callback));
    }
    friend bool operator==(const WebViewNavigator& a, const WebViewNavigator& b) { return a.data_ == b.data_; }
    struct Data;
    std::shared_ptr<Data> data_;
};
WebViewNavigator rememberWebViewNavigator(std::shared_ptr<RequestInterceptor> requestInterceptor = nullptr, CallSite site = CallSite::current());
// rememberWebViewNavigator(requestInterceptor = object : RequestInterceptor { … })
template <class... A>
    requires(detail::anyNamedArgument<A...>)
WebViewNavigator rememberWebViewNavigator(A&&... args) {
    namespace n = detail::names;
    using P = detail::Params<n::RequestInterceptor>;
    static_assert(P::check<A...>());
    std::shared_ptr<RequestInterceptor> interceptor;
    P::template set<n::RequestInterceptor>(interceptor, args...);
    return rememberWebViewNavigator(std::move(interceptor));
}

// ---- JavaScript and the app (compose-webview-multiplatform's JS bridge) ----

// A call from the page: window.kmpJsBridge.callNative(methodName, params, callback) (params a string,
// JSON as a rule), its callback's id (-1: none).
struct JsMessage {
    int callbackId = -1;
    std::string methodName, params;
    friend bool operator==(const JsMessage&, const JsMessage&) = default;
};
// What handles one method of the page's calls: callback(result) answers it (the page's callback is
// given the result).
class IJsMessageHandler {
public:
    virtual ~IJsMessageHandler() = default;
    virtual std::string methodName() = 0;
    virtual bool canHandle(std::string methodName) { return this->methodName() == methodName; }
    virtual void handle(JsMessage message, std::optional<WebViewNavigator> navigator, std::function<void(std::string)> callback) = 0;
};
// The page's calls to the app: window.<jsBridgeName>.callNative(…) in every page the WebView shows,
// each to the handler registered for its method. Copies share it.
class WebViewJsBridge {
public:
    explicit WebViewJsBridge(std::optional<WebViewNavigator> navigator = std::nullopt, std::string jsBridgeName = "kmpJsBridge");
    std::optional<WebViewNavigator> navigator() const;
    std::string jsBridgeName() const;
    void register_(std::shared_ptr<IJsMessageHandler> handler) const;  // (Kotlin's register)
    template <class H>
        requires std::derived_from<H, IJsMessageHandler>
    void register_(H handler) const {
        register_(std::shared_ptr<IJsMessageHandler>(std::make_shared<H>(std::move(handler))));
    }
    void unregister(const std::shared_ptr<IJsMessageHandler>& handler) const;  // (the one of its method)
    template <class H>
        requires std::derived_from<H, IJsMessageHandler>
    void unregister(H handler) const {
        unregister(std::shared_ptr<IJsMessageHandler>(std::make_shared<H>(std::move(handler))));
    }
    void clear() const;
    void dispatch(JsMessage message) const;
    friend bool operator==(const WebViewJsBridge& a, const WebViewJsBridge& b) { return a.data_ == b.data_; }
    struct Data;
    std::shared_ptr<Data> data_;
};
WebViewJsBridge rememberWebViewJsBridge(std::optional<WebViewNavigator> navigator = std::nullopt, CallSite site = CallSite::current());

// A message's params as T, and T as JSON (compose-webview-multiplatform's processParams and
// dataToJsonString, with kotlinx.serialization's Json): T a @Serializable class (its fields strings,
// numbers, booleans, lists, maps, nullable, other @Serializable classes). A JSON that isn't one
// throws std::invalid_argument.
template <class T>
T processParams(const JsMessage& message);
template <class T>
std::string dataToJsonString(const T& value);

// The page's console (compose-webview-multiplatform's ConsoleBridge): each console.log, info, warn,
// error and debug as JSON (emoji, type, level, content, cause, lineNumber, fileName, filePath,
// timestamp) to onLog.
struct ConsoleBridge {
    std::function<void(std::string)> onLog;
    void emitFromPlatform(std::string level, std::string content, std::optional<std::string> sourceId, int lineNumber, std::string timestamp) const;
};

// WebView's (captureBackPresses: the system's back goes back in the page's history while it can).
struct WebViewOptions {
    bool captureBackPresses = true;
    std::optional<WebViewNavigator> navigator;  // unset: one of its own
    std::optional<WebViewJsBridge> webViewJsBridge;
    std::optional<ConsoleBridge> consoleBridge;
    std::function<void()> onCreated, onDispose;
};

namespace detail {
void WebView(const WebViewState& state, const Modifier& modifier, const WebViewOptions& options, CallSite site = CallSite::current());
struct WebViewImpl {
    using P = Params<names::State, names::Modifier, names::CaptureBackPresses, names::Navigator, names::WebViewJsBridge, names::ConsoleBridge,
                     names::OnCreated, names::OnDispose>;
    template <class... A>
    static void call(CallSite site, A&&... args) {
        static_assert(P::check<A...>());
        WebViewOptions o;
        P::set<names::CaptureBackPresses>(o.captureBackPresses, args...);
        if constexpr (P::template given<names::Navigator, A...>()) o.navigator = WebViewNavigator(P::arg<names::Navigator>(args...));
        if constexpr (P::template given<names::WebViewJsBridge, A...>()) o.webViewJsBridge = P::arg<names::WebViewJsBridge>(args...);
        if constexpr (P::template given<names::ConsoleBridge, A...>()) o.consoleBridge = P::arg<names::ConsoleBridge>(args...);
        P::set<names::OnCreated>(o.onCreated, args...);
        P::set<names::OnDispose>(o.onDispose, args...);
        WebView(P::arg<names::State>(args...), P::get<names::Modifier>(Modifier{}, args...), o, site);
    }
};

// A page engine (one a platform has): it loads what it is told, draws into `frame` (its pixels,
// premultiplied RGBA, at `size` px) and reports how loading goes; the WebView gives it its size
// and the user's input. Made on the UI thread; it calls back there (through `post`).
struct WebEngine {
    struct Events {
        std::function<void()> frame;  // a new frame (read it with lastFrame)
        std::function<void(LoadingState)> loading;
        std::function<void(std::string url)> urlChanged;
        std::function<void(std::string title)> titleChanged;
        std::function<void(bool canGoBack, bool canGoForward)> historyChanged;
        std::function<void(WebViewError)> error;
        std::function<void(std::string json)> jsMessage;  // the page's postMessage to the JS bridge
        std::function<void(std::string level, std::string content, std::optional<std::string> sourceId, int lineNumber)> console;
        // A navigation to decide on (when intercepting): `decide(true)` lets it go, `decide(false)` stops it.
        std::function<void(WebRequest request, std::function<void(bool allow)> decide)> navigation;
        std::function<void(Cursor cursor)> cursor;  // the mouse pointer's look the page asks for
        // A part of the page to show, px from its top left: the caret of the field typed in, as
        // the keyboard comes up (the scrollables around the WebView bring it into view).
        std::function<void(Rect px)> bringIntoView;
    };
    virtual ~WebEngine() = default;
    virtual void resize(int widthPx, int heightPx, float scale) = 0;
    // Where the page is in the window, px (a platform's own view laid out there: its keyboard,
    // selection handles and popups where the page is shown).
    virtual void place(float xPx, float yPx) { (void)xPx, (void)yPx; }
    // The part of it shown in the window, px (the layouts around it cut it; empty: none of it): where
    // a platform's own view laid on the window is cut to (macOS' WKWebView).
    virtual void clip(Rect visiblePx) { (void)visiblePx; }
    virtual void load(const WebContent& content) = 0;
    virtual void goBack() = 0;
    virtual void goForward() = 0;
    virtual void reload() = 0;
    virtual void stopLoading() = 0;
    virtual void evaluateJavaScript(const std::string& script, std::function<void(std::string)> callback) = 0;
    virtual void applySettings(const WebSettings& settings) = 0;
    // The latest frame: premultiplied RGBA rows of width * 4 bytes; false when there is none yet.
    virtual bool lastFrame(std::vector<uint8_t>& rgba, int& width, int& height) = 0;
    // Input, in px from the page's top left.
    enum class PointerKind { Press, Release, Move, Enter, Leave };
    virtual void pointer(PointerKind kind, float x, float y, int button, KeyModifiers modifiers, int clickCount) = 0;
    virtual void scroll(float x, float y, float dx, float dy, KeyModifiers modifiers) = 0;
    virtual void key(const KeyEvent& event) = 0;
    virtual void focus(bool focused) = 0;
    // The JS bridge as window.<name> in every page (empty: none); the console's messages to
    // Events::console; the navigations to Events::navigation. (An engine without them: nothing.)
    virtual void setJsBridge(const std::string& name) { (void)name; }
    virtual void setConsoleCapture(bool capture) { (void)capture; }
    virtual void setIntercepting(bool intercepting) { (void)intercepting; }
    // A Modify's load comes next: let it go without asking (an engine that asks of its own loads).
    virtual void skipNextDecision() {}
    // Its session now (none yet: nothing shown), the page's scroll in px; a saved one shown again.
    virtual std::optional<std::vector<uint8_t>> saveState() { return std::nullopt; }
    virtual std::pair<int, int> scrollOffset() { return {0, 0}; }
    virtual void restoreState(const std::vector<uint8_t>& session, std::pair<int, int> scroll) {
        (void)session, (void)scroll;
    }
};
// The platform's engine maker (set by the platform layer as it starts: Linux's WPE WebKit when built
// with it; a test's own): none set, the WebView says pages can't be shown. `post` runs a call on the
// UI thread (the engine's events go through it).
using WebEngineFactory = std::function<std::unique_ptr<WebEngine>(WebEngine::Events events, std::function<void(std::function<void()>)> post)>;
void setWebEngineFactory(WebEngineFactory factory);
std::unique_ptr<WebEngine> makeWebEngine(WebEngine::Events events, std::function<void(std::function<void()>)> post);

// The platform's cookie store (its WebViews'), set with its engine: each call's `done` on the UI thread.
struct WebCookieStore {
    virtual ~WebCookieStore() = default;
    virtual void set(const std::string& url, const Cookie& cookie, std::function<void()> done) = 0;
    virtual void get(const std::string& url, std::function<void(std::vector<Cookie>)> done) = 0;
    virtual void removeAll(std::function<void()> done) = 0;
    virtual void remove(const std::string& url, std::function<void()> done) = 0;
};
void setWebCookieStore(std::shared_ptr<WebCookieStore> store);
std::shared_ptr<WebCookieStore> webCookieStore();

// The scripts an engine puts in its pages (at each document's start, and the page shown now), each
// giving what it tells to `post`, a JavaScript function taking one argument:
// the JS bridge as window[name] (as compose-webview-multiplatform injects it), its postMessage
// posting the message (a JSON string);
std::string jsBridgeScript(const std::string& name, const std::string& post);
// the console's log, info, warn, error and debug (and uncaught errors), each posted as a JSON
// string {level, content, sourceId, lineNumber} (read with consoleMessage);
std::string consoleScript(const std::string& post);
struct ConsoleMessage {
    std::string level, content;
    std::optional<std::string> sourceId;
    int lineNumber = 0;
};
std::optional<ConsoleMessage> consoleMessage(const std::string& json);
// the page's scroll, posted as {x, y} (px, whole) as it changes, once a frame at most.
std::string scrollScript(const std::string& post);
} // namespace detail

inline constexpr Composable<detail::WebViewImpl> WebView;

// ---- processParams, dataToJsonString: JSON for @Serializable classes ----

namespace detail::json {
struct Value {
    enum Kind { Null, Bool, Number, String, Array, Object } kind = Null;
    bool boolean = false;
    std::string text;  // a string's, or a number as written
    std::vector<Value> items;
    struct Member;  // (a key and its value: defined below, where Value is complete)
    std::vector<Member> members;
};
struct Value::Member {
    std::string key;
    Value value;
};
Value parse(std::string_view json);           // throws std::invalid_argument
void quote(std::string& out, std::string_view s);  // a JSON string literal
template <class T>
concept Serializable = requires(const T* p) { kompozRouteSpec(p); };
template <class T>
inline constexpr bool isOptional = false;
template <class T>
inline constexpr bool isOptional<std::optional<T>> = true;
template <class T>
inline constexpr bool isVector = false;
template <class T>
inline constexpr bool isVector<std::vector<T>> = true;
template <class T>
inline constexpr bool isMap = false;
template <class T>
inline constexpr bool isMap<std::map<std::string, T>> = true;

[[noreturn]] inline void fail(const std::string& what) { throw std::invalid_argument("kompoz: JSON: " + what); }

template <class T>
T decode(const Value& v) {
    if constexpr (isOptional<T>) {
        if (v.kind == Value::Null) return std::nullopt;
        return decode<typename T::value_type>(v);
    } else if constexpr (std::is_same_v<T, std::string>) {
        if (v.kind != Value::String) fail("a string expected");
        return v.text;
    } else if constexpr (std::is_same_v<T, bool>) {
        if (v.kind != Value::Bool) fail("a boolean expected");
        return v.boolean;
    } else if constexpr (std::is_arithmetic_v<T>) {
        if (v.kind != Value::Number) fail("a number expected");
        T n{};
        auto [end, error] = std::from_chars(v.text.data(), v.text.data() + v.text.size(), n);
        if (error != std::errc() || end != v.text.data() + v.text.size()) fail("not a number of its type: " + v.text);
        return n;
    } else if constexpr (isVector<T>) {
        if (v.kind != Value::Array) fail("an array expected");
        T out;
        for (const Value& item : v.items) out.push_back(decode<typename T::value_type>(item));
        return out;
    } else if constexpr (isMap<T>) {
        if (v.kind != Value::Object) fail("an object expected");
        T out;
        for (const auto& [k, item] : v.members) out.emplace(k, decode<typename T::mapped_type>(item));
        return out;
    } else if constexpr (Serializable<T>) {
        // (as kotlinx.serialization's Json: a key the class hasn't is an error; one it lacks keeps its default)
        if (v.kind != Value::Object) fail("an object expected");
        T out{};
        auto spec = kompozRouteSpec(static_cast<const T*>(nullptr));
        for (const auto& [key, item] : v.members) {
            bool known = false;
            std::apply([&](const auto&... f) { ((key == f.name ? (out.*f.member = decode<std::remove_cvref_t<decltype(out.*f.member)>>(item), known = true) : false), ...); },
                       spec.fields);
            if (!known) fail("no field '" + key + "' in " + std::string(spec.name));
        }
        return out;
    } else {
        static_assert(sizeof(T) == 0, "kompoz: processParams: a type JSON doesn't have here (a @Serializable class, a string, a number, a boolean, a list, a map)");
    }
}

template <class T>
void encode(std::string& out, const T& v) {
    if constexpr (isOptional<T>) {
        if (!v) out += "null";
        else encode(out, *v);
    } else if constexpr (std::is_same_v<T, std::string>) {
        quote(out, v);
    } else if constexpr (std::is_same_v<T, bool>) {
        out += v ? "true" : "false";
    } else if constexpr (std::is_integral_v<T>) {
        out += std::to_string(v);
    } else if constexpr (std::is_floating_point_v<T>) {
        char buffer[64];
        auto [end, error] = std::to_chars(buffer, buffer + sizeof buffer, v);
        std::string_view n(buffer, size_t(end - buffer));
        out += n;
        if (n.find_first_of(".eEn") == std::string_view::npos) out += ".0";  // (Kotlin's 1.0, not 1)
    } else if constexpr (isVector<T>) {
        out += '[';
        for (size_t i = 0; i < v.size(); ++i) {
            if (i) out += ',';
            encode(out, v[i]);
        }
        out += ']';
    } else if constexpr (isMap<T>) {
        out += '{';
        bool first = true;
        for (const auto& [k, item] : v) {
            if (!std::exchange(first, false)) out += ',';
            quote(out, k);
            out += ':';
            encode(out, item);
        }
        out += '}';
    } else if constexpr (Serializable<T>) {
        out += '{';
        bool first = true;
        auto spec = kompozRouteSpec(static_cast<const T*>(nullptr));
        std::apply(
            [&](const auto&... f) {
                ((out += std::exchange(first, false) ? "" : ",", quote(out, f.name), out += ':', encode(out, v.*f.member)), ...);
            },
            spec.fields);
        out += '}';
    } else {
        static_assert(sizeof(T) == 0, "kompoz: dataToJsonString: a type JSON doesn't have here (a @Serializable class, a string, a number, a boolean, a list, a map)");
    }
}
} // namespace detail::json

template <class T>
T processParams(const JsMessage& message) {
    return detail::json::decode<T>(detail::json::parse(message.params));
}
template <class T>
std::string dataToJsonString(const T& value) {
    std::string out;
    detail::json::encode(out, value);
    return out;
}

} // namespace kompoz
