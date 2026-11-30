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
#include "named.hpp"
#include "runtime.hpp"

#include <functional>
#include <map>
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
struct WebSettings {
    bool isJavaScriptEnabled = true;
    std::optional<std::string> customUserAgentString;
    double zoomLevel = 1;
    bool supportZoom = true;
    bool allowFileAccessFromFileURLs = false, allowUniversalAccessFromFileURLs = false;
    Color backgroundColor = colors::Transparent;
    friend bool operator==(const WebSettings&, const WebSettings&) = default;
};

namespace detail {
struct WebViewData;
}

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
    friend bool operator==(const WebViewState& a, const WebViewState& b) { return a.data_ == b.data_; }
    std::shared_ptr<detail::WebViewData> data_;
};

WebViewState rememberWebViewState(std::string url, std::map<std::string, std::string> additionalHttpHeaders = {},
                                  std::function<void(WebSettings&)> extraSettings = {}, CallSite site = CallSite::current());
WebViewState rememberWebViewStateWithHTMLData(std::string data, std::optional<std::string> baseUrl = {}, std::string encoding = "utf-8",
                                              std::optional<std::string> mimeType = {}, std::optional<std::string> historyUrl = {},
                                              CallSite site = CallSite::current());
WebViewState rememberWebViewStateWithHTMLFile(std::string fileName, WebViewFileReadType readType = WebViewFileReadType::ASSET_RESOURCES,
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

// Moves a WebView (compose-webview-multiplatform's WebViewNavigator): back and forward, reload,
// stop, load something else, run JavaScript (its result, as JSON, to the callback). What it is
// asked while no WebView uses it waits for one.
class WebViewNavigator {
public:
    WebViewNavigator();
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
WebViewNavigator rememberWebViewNavigator(CallSite site = CallSite::current());

// WebView's (captureBackPresses: the system's back goes back in the page's history while it can).
struct WebViewOptions {
    bool captureBackPresses = true;
    std::optional<WebViewNavigator> navigator;  // unset: one of its own
    std::function<void()> onCreated, onDispose;
};

namespace detail {
void WebView(const WebViewState& state, const Modifier& modifier, const WebViewOptions& options, CallSite site = CallSite::current());
struct WebViewImpl {
    using P = Params<names::State, names::Modifier, names::CaptureBackPresses, names::Navigator, names::OnCreated, names::OnDispose>;
    template <class... A>
    static void call(CallSite site, A&&... args) {
        static_assert(P::check<A...>());
        WebViewOptions o;
        P::set<names::CaptureBackPresses>(o.captureBackPresses, args...);
        if constexpr (P::template given<names::Navigator, A...>()) o.navigator = WebViewNavigator(P::arg<names::Navigator>(args...));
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
    };
    virtual ~WebEngine() = default;
    virtual void resize(int widthPx, int heightPx, float scale) = 0;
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
};
// The platform's engine maker (set by the platform layer as it starts: Linux's WPE WebKit when built
// with it; a test's own): none set, the WebView says pages can't be shown. `post` runs a call on the
// UI thread (the engine's events go through it).
using WebEngineFactory = std::function<std::unique_ptr<WebEngine>(WebEngine::Events events, std::function<void(std::function<void()>)> post)>;
void setWebEngineFactory(WebEngineFactory factory);
std::unique_ptr<WebEngine> makeWebEngine(WebEngine::Events events, std::function<void(std::function<void()>)> post);
} // namespace detail

inline constexpr Composable<detail::WebViewImpl> WebView;

} // namespace kompoz
