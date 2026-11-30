// Web pages in a composable (webview.hpp): the state, the navigator and the WebView over a
// platform's engine (webview_wpe.cpp on Linux).

#include <kompoz/display_list.hpp>
#include <kompoz/draw.hpp>
#include <kompoz/gestures.hpp>
#include <kompoz/strings.hpp>
#include <kompoz/webview.hpp>
#include <kompoz/widgets.hpp>

#include <cmath>

namespace kompoz {

namespace detail {

struct WebViewData {
    MutableState<std::optional<std::string>> lastLoadedUrl{std::nullopt};
    MutableState<WebContent> content{WebContent{}};
    MutableState<LoadingState> loadingState{LoadingState{}};
    MutableState<std::optional<std::string>> pageTitle{std::nullopt};
    MutableState<std::vector<WebViewError>> errors{std::vector<WebViewError>{}};
    WebSettings settings;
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

// ---- The navigator ------------------------------------------------------------------------

struct WebViewNavigator::Data {
    MutableState<bool> canGoBack{false}, canGoForward{false};
    detail::WebEngine* engine = nullptr;  // the WebView's using it now (on the UI thread)
    std::vector<std::function<void(detail::WebEngine&)>> waiting;  // asked before one was there
    void run(std::function<void(detail::WebEngine&)> command) {
        if (engine) command(*engine);
        else waiting.push_back(std::move(command));
    }
};

WebViewNavigator::WebViewNavigator() : data_(std::make_shared<Data>()) {}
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

WebViewNavigator rememberWebViewNavigator(CallSite site) {
    KompozableScope scope(site);
    return remember([] { return WebViewNavigator(); });
}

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
    std::vector<uint8_t> scratch;
    std::optional<WebContent> loaded;  // what it was last told to load
    std::optional<WebSettings> applied;
    std::optional<WebViewNavigator> navigator;
    float density = 1;
    int widthPx = -1, heightPx = -1;  // the size the engine was given, at that density
    float sizedAt = 0;
    bool focused = false;
    ~EngineHolder() {
        if (navigator && navigator->data_->engine == engine.get()) navigator->data_->engine = nullptr;
    }
};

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
                    auto errors = data->errors.peek();
                    errors.push_back(std::move(e));
                    data->errors.set(std::move(errors));
                },
        };
        holder->engine = makeWebEngine(std::move(events), [](std::function<void()> f) { runOnUiThread(std::move(f)); });
        if (holder->engine && options.onCreated) options.onCreated();
    }
    WebEngine* engine = holder->engine.get();
    // The navigator's commands go to this engine (those it was asked before, now).
    if (engine && navigator.data_->engine != engine) {
        navigator.data_->engine = engine;
        holder->navigator = navigator;
        auto waiting = std::exchange(navigator.data_->waiting, {});
        for (auto& command : waiting) command(*engine);
    }
    auto onDispose = options.onDispose;
    DisposableEffect(holder, [holder, onDispose]() -> std::function<void()> {
        return [holder, onDispose] {
            if (holder->engine && onDispose) onDispose();
            if (holder->navigator && holder->navigator->data_->engine == holder->engine.get()) holder->navigator->data_->engine = nullptr;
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
    // What to show, and the settings, as they change.
    WebContent content = state.content();
    if (!holder->loaded || *holder->loaded != content) {
        holder->loaded = content;
        if (!std::holds_alternative<WebContent::NavigatorOnly>(content.kompoz_value)) engine->load(content);
    }
    WebSettings settings = state.webSettings();
    if (!holder->applied || *holder->applied != settings) {
        holder->applied = settings;
        engine->applySettings(settings);
    }
    // The system's back: back in the page's history while it can.
    BackHandler(options.captureBackPresses && navigator.canGoBack(), [navigator] { navigator.navigateBack(); });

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
                     .clipToBounds()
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
                             holder->engine->focus(f.isFocused);
                         }
                     })
                     .onKeyEvent([holder](const KeyEvent& e) {
                         if (!holder->engine || !holder->focused) return false;
                         holder->engine->key(e);
                         return true;  // (the page's, as a text field's)
                     })
                     .focusRequester(requester)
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
