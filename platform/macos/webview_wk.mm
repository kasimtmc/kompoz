// WebView's engine on macOS: WebKit's WKWebView laid on the app's window where the composable is,
// in a view of its own cut to the part of the composable shown (the layouts around it clip it).
// AppKit gives it the mouse, the wheel, the keyboard, the input method and the cursor as it gives
// any view; the app's view takes the keyboard back when its own content is clicked. Kompoz draws
// nothing there: what Kompoz draws over that place (a menu in the same window) is under the page.
// The JS bridge, the console and the scroll are the scripts every engine puts in its pages, posting
// to WKScriptMessageHandlers; cookies are the default website data store's.

#include "webview_wk.hpp"

#include "kompoz/webview.hpp"

#import <AppKit/AppKit.h>
#import <WebKit/WebKit.h>

#include <algorithm>
#include <cmath>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <variant>
#include <vector>

// The view the page is in: flipped as the app's view is, cutting the page to its own bounds.
@interface KompozWebClip : NSView
@end
@implementation KompozWebClip
- (BOOL)isFlipped {
    return YES;
}
@end

namespace kompoz::wkwebview {
namespace {
class Engine;
NSView* gWindow = nil;  // the view of the window being composed (KompozView)
}  // namespace
}  // namespace kompoz::wkwebview

// The page's delegates and the observer of its properties, for its engine (until it goes).
@interface KompozWebDelegate : NSObject <WKNavigationDelegate, WKUIDelegate, WKScriptMessageHandler> {
@public
    kompoz::wkwebview::Engine* engine;
}
@end

namespace kompoz::wkwebview {
namespace {

using detail::WebEngine;

NSString* ns(const std::string& s) { return [[NSString alloc] initWithBytes:s.data() length:s.size() encoding:NSUTF8StringEncoding] ?: @""; }
std::string str(NSString* s) { return s ? std::string(s.UTF8String ?: "") : std::string(); }

// A script's value as JSON (a string, a number, true or false, an array, an object), "" for none.
std::string json(id value) {
    if (!value || value == NSNull.null) return value ? "null" : "";
    NSData* data = [NSJSONSerialization dataWithJSONObject:value options:NSJSONWritingFragmentsAllowed error:nil];
    return data ? std::string(static_cast<const char*>(data.bytes), data.length) : std::string();
}

class Engine final : public WebEngine {
public:
    Engine(NSView* window, Events events) : events_(std::move(events)), window_(window) {
        delegate_ = [KompozWebDelegate new];
        delegate_->engine = this;
        WKWebViewConfiguration* configuration = [WKWebViewConfiguration new];
        WKUserContentController* scripts = configuration.userContentController;
        for (NSString* name in @[ @"kompozJsBridge", @"kompozConsole", @"kompozScroll" ]) [scripts addScriptMessageHandler:delegate_ name:name];
        clip_ = [[KompozWebClip alloc] initWithFrame:NSZeroRect];
        clip_.wantsLayer = YES;
        clip_.layer.masksToBounds = YES;
        clip_.hidden = YES;  // (until it is laid out)
        web_ = [[WKWebView alloc] initWithFrame:NSZeroRect configuration:configuration];
        web_.navigationDelegate = delegate_;
        web_.UIDelegate = delegate_;
        for (NSString* key in @[ @"title", @"URL", @"canGoBack", @"canGoForward", @"estimatedProgress" ])
            [web_ addObserver:delegate_ forKeyPath:key options:NSKeyValueObservingOptionNew context:nullptr];
        [clip_ addSubview:web_];
        [window_ addSubview:clip_];
        installScripts();
    }
    ~Engine() override {
        for (NSString* key in @[ @"title", @"URL", @"canGoBack", @"canGoForward", @"estimatedProgress" ]) [web_ removeObserver:delegate_ forKeyPath:key];
        WKUserContentController* scripts = web_.configuration.userContentController;
        for (NSString* name in @[ @"kompozJsBridge", @"kompozConsole", @"kompozScroll" ]) [scripts removeScriptMessageHandlerForName:name];
        delegate_->engine = nullptr;
        web_.navigationDelegate = nil;
        web_.UIDelegate = nil;
        focus(false);
        [web_ stopLoading];
        [clip_ removeFromSuperview];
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
                    NSMutableURLRequest* request = [NSMutableURLRequest requestWithURL:[NSURL URLWithString:ns(c.url)]];
                    for (const auto& [k, v] : c.additionalHttpHeaders) [request setValue:ns(v) forHTTPHeaderField:ns(k)];
                    ownLoads_++;
                    [web_ loadRequest:request];
                } else if constexpr (std::is_same_v<C, WebContent::Data>) {
                    ownLoads_++;
                    NSData* data = [NSData dataWithBytes:c.data.data() length:c.data.size()];
                    NSURL* base = c.baseUrl ? [NSURL URLWithString:ns(*c.baseUrl)] : [NSURL URLWithString:@"about:blank"];
                    [web_ loadData:data MIMEType:ns(c.mimeType.value_or("text/html")) characterEncodingName:ns(c.encoding) baseURL:base];
                } else if constexpr (std::is_same_v<C, WebContent::File>) {
                    // (a path as it is, or one in the current folder: its folder readable by the page)
                    NSString* path = ns(c.fileName);
                    if (!path.isAbsolutePath) path = [NSFileManager.defaultManager.currentDirectoryPath stringByAppendingPathComponent:path];
                    NSURL* file = [NSURL fileURLWithPath:path];
                    ownLoads_++;
                    [web_ loadFileURL:file allowingReadAccessToURL:file.URLByDeletingLastPathComponent];
                } else if constexpr (std::is_same_v<C, WebContent::Post>) {
                    NSMutableURLRequest* request = [NSMutableURLRequest requestWithURL:[NSURL URLWithString:ns(c.url)]];
                    request.HTTPMethod = @"POST";
                    request.HTTPBody = [NSData dataWithBytes:c.postData.data() length:c.postData.size()];
                    [request setValue:@"application/x-www-form-urlencoded" forHTTPHeaderField:@"Content-Type"];
                    ownLoads_++;
                    [web_ loadRequest:request];
                }
            },
            content.kompoz_value);
    }
    void goBack() override { [web_ goBack]; }
    void goForward() override { [web_ goForward]; }
    void reload() override { [web_ reload]; }
    void stopLoading() override { [web_ stopLoading]; }
    void evaluateJavaScript(const std::string& script, std::function<void(std::string)> callback) override {
        std::weak_ptr<bool> alive = alive_;
        [web_ evaluateJavaScript:ns(script)
               completionHandler:^(id result, NSError*) {
                   if (!alive.expired() && callback) callback(json(result));
               }];
    }
    void applySettings(const WebSettings& s) override {
        javaScript_ = s.isJavaScriptEnabled;  // (each navigation's preferences)
        web_.customUserAgent = s.customUserAgentString ? ns(*s.customUserAgentString) : nil;
        web_.allowsMagnification = s.supportZoom;
        if (@available(macOS 11.0, *)) web_.pageZoom = s.zoomLevel;
        if (@available(macOS 12.0, *)) {  // (what shows past the page's ends)
            Color c = s.backgroundColor;
            web_.underPageBackgroundColor = c.alpha() > 0 ? [NSColor colorWithSRGBRed:c.red() green:c.green() blue:c.blue() alpha:c.alpha()] : nil;
        }
        popupsHere_ = s.desktopWebSettings.disablePopupWindows;
    }
    // (drawn by WebKit in its own view: no frames for Kompoz)
    bool lastFrame(std::vector<uint8_t>&, int&, int&) override { return false; }
    // (AppKit gives the page its own input)
    void pointer(PointerKind, float, float, int, KeyModifiers, int) override {}
    void scroll(float, float, float, float, KeyModifiers) override {}
    void key(const KeyEvent&) override {}
    void focus(bool focused) override {
        NSWindow* window = web_.window;
        if (!window) return;
        if (focused) {
            if (!holdsFocus()) [window makeFirstResponder:web_];
        } else if (holdsFocus()) {
            [window makeFirstResponder:window_];
        }
    }
    void setJsBridge(const std::string& name) override {
        bridge_ = name.empty() ? std::string() : detail::jsBridgeScript(name, "function (message) { window.webkit.messageHandlers.kompozJsBridge.postMessage(message); }");
        installScripts();
        if (!bridge_.empty()) [web_ evaluateJavaScript:ns(bridge_) completionHandler:nil];  // (the page shown now too)
    }
    void setConsoleCapture(bool capture) override {
        console_ = capture ? detail::consoleScript("function (message) { window.webkit.messageHandlers.kompozConsole.postMessage(message); }") : std::string();
        installScripts();
        if (!console_.empty()) [web_ evaluateJavaScript:ns(console_) completionHandler:nil];
    }
    void setIntercepting(bool intercepting) override { intercepting_ = intercepting; }
    void skipNextDecision() override { ownLoads_++; }
    // Its session: WebKit's interaction state (macOS 12: the history, the page, its scroll).
    std::optional<std::vector<uint8_t>> saveState() override {
        if (@available(macOS 12.0, *)) {
            id state = web_.interactionState;
            if (!state) return std::nullopt;
            NSData* data = [state isKindOfClass:NSData.class] ? state : [NSKeyedArchiver archivedDataWithRootObject:state requiringSecureCoding:NO error:nil];
            if (!data) return std::nullopt;
            std::vector<uint8_t> out(1, uint8_t([state isKindOfClass:NSData.class] ? 'D' : 'A'));
            out.insert(out.end(), static_cast<const uint8_t*>(data.bytes), static_cast<const uint8_t*>(data.bytes) + data.length);
            return out;
        }
        return std::nullopt;
    }
    std::pair<int, int> scrollOffset() override { return scroll_; }
    void restoreState(const std::vector<uint8_t>& session, std::pair<int, int> scroll) override {
        if (session.size() < 2) return;
        if (@available(macOS 12.0, *)) {
            NSData* data = [NSData dataWithBytes:session.data() + 1 length:session.size() - 1];
            id state = data;
            if (session[0] == 'A') {
                NSKeyedUnarchiver* reader = [[NSKeyedUnarchiver alloc] initForReadingFromData:data error:nil];
                reader.requiresSecureCoding = NO;
                state = [reader decodeObjectForKey:NSKeyedArchiveRootObjectKey];
            }
            if (!state) return;
            ownLoads_++;
            web_.interactionState = state;
            if (scroll != std::pair<int, int>{0, 0}) scrollBack_ = scroll;
        }
    }

    // ---- From the delegate ----

    bool decide(WKNavigationAction* action, WKWebpagePreferences* preferences) {
        if (@available(macOS 11.0, *)) preferences.allowsContentJavaScript = javaScript_;
        if (!action.targetFrame.isMainFrame) return true;  // (a subframe's: not asked, as on the other platforms)
        WKNavigationType type = action.navigationType;
        if (type == WKNavigationTypeBackForward || type == WKNavigationTypeReload) return true;  // (its own)
        if (ownLoads_ > 0 && type == WKNavigationTypeOther) {
            ownLoads_--;
            return true;
        }
        if (!intercepting_ || !events_.navigation) return true;
        WebRequest request;
        request.url = str(action.request.URL.absoluteString);
        request.method = str(action.request.HTTPMethod ?: @"GET");
        request.isForMainFrame = true;
        for (NSString* key in action.request.allHTTPHeaderFields) request.headers[str(key)] = str(action.request.allHTTPHeaderFields[key]);
        bool allow = true;
        events_.navigation(request, [&allow](bool a) { allow = a; });  // (decided as it is asked)
        return allow;
    }
    void observed(NSString* key) {
        if ([key isEqualToString:@"title"]) {
            if (events_.titleChanged) events_.titleChanged(str(web_.title));
        } else if ([key isEqualToString:@"URL"]) {
            if (events_.urlChanged) events_.urlChanged(str(web_.URL.absoluteString));
        } else if ([key isEqualToString:@"canGoBack"] || [key isEqualToString:@"canGoForward"]) {
            if (events_.historyChanged) events_.historyChanged(web_.canGoBack, web_.canGoForward);
        } else if ([key isEqualToString:@"estimatedProgress"]) {
            if (web_.isLoading && events_.loading) events_.loading(LoadingState::Loading{float(web_.estimatedProgress)});
        }
    }
    void finished() {
        if (events_.loading) events_.loading(LoadingState::Finished{});
        if (scrollBack_) {
            auto [x, y] = *std::exchange(scrollBack_, std::nullopt);
            [web_ evaluateJavaScript:ns("window.scrollTo(" + std::to_string(x) + ", " + std::to_string(y) + ")") completionHandler:nil];
        }
    }
    void failed(NSError* error) {
        // (one the interceptor stopped, or a load replaced by the next: no error)
        bool stopped = [error.domain isEqualToString:NSURLErrorDomain] && error.code == NSURLErrorCancelled;
        bool policy = [error.domain isEqualToString:@"WebKitErrorDomain"] && error.code == 102;
        if (!stopped && !policy && events_.error) events_.error(WebViewError{int(error.code), str(error.localizedDescription), true});
        if (events_.loading) events_.loading(LoadingState::Finished{});
    }
    void message(WKScriptMessage* m) {
        if ([m.name isEqualToString:@"kompozJsBridge"]) {
            if (events_.jsMessage && [m.body isKindOfClass:NSString.class]) events_.jsMessage(str(m.body));
        } else if ([m.name isEqualToString:@"kompozConsole"]) {
            if (!events_.console || ![m.body isKindOfClass:NSString.class]) return;
            if (auto c = detail::consoleMessage(str(m.body))) events_.console(c->level, c->content, c->sourceId, c->lineNumber);
        } else if ([m.name isEqualToString:@"kompozScroll"] && [m.body isKindOfClass:NSDictionary.class]) {
            NSDictionary* at = m.body;
            scroll_ = {[at[@"x"] intValue], [at[@"y"] intValue]};
        }
    }
    // A popup: none of its own (in the WebView itself when popups are disabled).
    void popup(NSURLRequest* request) {
        if (popupsHere_ && request.URL) [web_ loadRequest:request];
    }

private:
    Events events_;
    NSView* window_;
    KompozWebDelegate* delegate_;
    KompozWebClip* clip_;
    WKWebView* web_;
    std::shared_ptr<bool> alive_ = std::make_shared<bool>(true);
    int width_ = 1, height_ = 1;
    float scale_ = 1, x_ = 0, y_ = 0;
    std::optional<Rect> visible_;
    bool intercepting_ = false, popupsHere_ = false, javaScript_ = true;
    int ownLoads_ = 0;  // its own loads coming: not asked of the interceptor
    std::string bridge_, console_;
    std::pair<int, int> scroll_{0, 0};
    std::optional<std::pair<int, int>> scrollBack_;

    // Laid where the composable is (points, in the window's flipped view), cut to its part shown.
    void layout() {
        float k = scale_;
        Rect shown = visible_.value_or(Rect{x_, y_, float(width_), float(height_)});
        clip_.hidden = shown.width <= 0 || shown.height <= 0;
        clip_.frame = NSMakeRect(shown.x / k, shown.y / k, std::max(0.f, shown.width) / k, std::max(0.f, shown.height) / k);
        web_.frame = NSMakeRect((x_ - shown.x) / k, (y_ - shown.y) / k, width_ / k, height_ / k);
    }
    bool holdsFocus() const {
        NSResponder* r = web_.window.firstResponder;
        return [r isKindOfClass:NSView.class] && [static_cast<NSView*>(r) isDescendantOf:web_];
    }
    // The scripts in every page: the scroll's always, the JS bridge's and the console's when set.
    void installScripts() {
        WKUserContentController* scripts = web_.configuration.userContentController;
        [scripts removeAllUserScripts];
        std::string scroll = detail::scrollScript("function (at) { window.webkit.messageHandlers.kompozScroll.postMessage(at); }");
        for (const std::string* source : {&scroll, &bridge_, &console_})
            if (!source->empty())
                [scripts addUserScript:[[WKUserScript alloc] initWithSource:ns(*source)
                                                              injectionTime:WKUserScriptInjectionTimeAtDocumentStart
                                                           forMainFrameOnly:YES]];
    }
};

// ---- Cookies: the default website data store's (every WebView's) ----

// Whether a cookie goes with a URL's requests (its domain the URL's host or one it is in, its path
// the URL's or one above it).
bool sendsTo(NSHTTPCookie* c, NSURL* url) {
    NSString* host = url.host.lowercaseString ?: @"";
    NSString* domain = c.domain.lowercaseString;
    bool dotted = [domain hasPrefix:@"."];
    NSString* bare = dotted ? [domain substringFromIndex:1] : domain;
    bool hostMatches = [host isEqualToString:bare] || [host hasSuffix:[@"." stringByAppendingString:bare]];
    NSString* path = url.path.length ? url.path : @"/";
    NSString* cookiePath = c.path.length ? c.path : @"/";
    bool pathMatches = [path hasPrefix:cookiePath] &&
                       (path.length == cookiePath.length || [cookiePath hasSuffix:@"/"] || [path characterAtIndex:cookiePath.length] == '/');
    return hostMatches && pathMatches;
}

class CookieStore final : public detail::WebCookieStore {
public:
    void set(const std::string& url, const Cookie& cookie, std::function<void()> done) override {
        NSURL* at = [NSURL URLWithString:ns(url)];
        NSMutableDictionary* p = [NSMutableDictionary dictionary];
        p[NSHTTPCookieName] = ns(cookie.name);
        p[NSHTTPCookieValue] = ns(cookie.value);
        p[NSHTTPCookieDomain] = cookie.domain ? ns(*cookie.domain) : (at.host ?: @"");
        p[NSHTTPCookiePath] = ns(cookie.path.value_or("/"));
        if (cookie.maxAge) p[NSHTTPCookieExpires] = [NSDate dateWithTimeIntervalSinceNow:double(*cookie.maxAge)];
        else if (cookie.expiresDate && !cookie.isSessionOnly) p[NSHTTPCookieExpires] = [NSDate dateWithTimeIntervalSince1970:double(*cookie.expiresDate)];
        if (cookie.isSecure && *cookie.isSecure) p[NSHTTPCookieSecure] = @"TRUE";
        if (cookie.isHttpOnly && *cookie.isHttpOnly) p[@"HttpOnly"] = @"TRUE";
        if (@available(macOS 10.15, *))
            if (cookie.sameSite)
                p[NSHTTPCookieSameSitePolicy] = *cookie.sameSite == Cookie::HTTPCookieSameSitePolicy::LAX      ? NSHTTPCookieSameSiteLax
                                                : *cookie.sameSite == Cookie::HTTPCookieSameSitePolicy::STRICT ? NSHTTPCookieSameSiteStrict
                                                                                                                : @"none";
        NSHTTPCookie* c = [NSHTTPCookie cookieWithProperties:p];
        if (!c) return done();
        [store() setCookie:c completionHandler:^{ done(); }];
    }
    void get(const std::string& url, std::function<void(std::vector<Cookie>)> done) override {
        NSURL* at = [NSURL URLWithString:ns(url)];
        [store() getAllCookies:^(NSArray<NSHTTPCookie*>* all) {
            std::vector<Cookie> out;
            for (NSHTTPCookie* c in all) {
                if (!sendsTo(c, at)) continue;
                Cookie k;
                k.name = str(c.name), k.value = str(c.value), k.domain = str(c.domain), k.path = str(c.path);
                k.isSessionOnly = c.isSessionOnly;
                if (c.expiresDate) k.expiresDate = int64_t(c.expiresDate.timeIntervalSince1970);
                k.isSecure = bool(c.isSecure), k.isHttpOnly = bool(c.isHTTPOnly);
                if (@available(macOS 10.15, *)) {
                    NSString* site = c.sameSitePolicy;
                    if ([site isEqualToString:NSHTTPCookieSameSiteLax]) k.sameSite = Cookie::HTTPCookieSameSitePolicy::LAX;
                    else if ([site isEqualToString:NSHTTPCookieSameSiteStrict]) k.sameSite = Cookie::HTTPCookieSameSitePolicy::STRICT;
                    else if (site) k.sameSite = Cookie::HTTPCookieSameSitePolicy::NONE;
                }
                out.push_back(std::move(k));
            }
            done(std::move(out));
        }];
    }
    void removeAll(std::function<void()> done) override {
        [WKWebsiteDataStore.defaultDataStore removeDataOfTypes:[NSSet setWithObject:WKWebsiteDataTypeCookies]
                                                 modifiedSince:NSDate.distantPast
                                             completionHandler:^{ done(); }];
    }
    void remove(const std::string& url, std::function<void()> done) override {
        NSURL* at = [NSURL URLWithString:ns(url)];
        WKHTTPCookieStore* cookies = store();
        [cookies getAllCookies:^(NSArray<NSHTTPCookie*>* all) {
            auto left = std::make_shared<int>(1);  // (one for the loop itself)
            auto one = [left, done] {
                if (--*left == 0) done();
            };
            for (NSHTTPCookie* c in all)
                if (sendsTo(c, at)) {
                    ++*left;
                    [cookies deleteCookie:c completionHandler:^{ one(); }];
                }
            one();
        }];
    }

private:
    static WKHTTPCookieStore* store() { return WKWebsiteDataStore.defaultDataStore.httpCookieStore; }
};

}  // namespace

void init() {
    detail::setWebEngineFactory([](WebEngine::Events events, std::function<void(std::function<void()>)>) -> std::unique_ptr<WebEngine> {
        if (!gWindow) return nullptr;
        return std::make_unique<Engine>(gWindow, std::move(events));
    });
    detail::setWebCookieStore(std::make_shared<CookieStore>());
}

void setWindow(void* view) { gWindow = (__bridge NSView*)view; }

}  // namespace kompoz::wkwebview

@implementation KompozWebDelegate
- (void)webView:(WKWebView*)webView
    decidePolicyForNavigationAction:(WKNavigationAction*)action
                        preferences:(WKWebpagePreferences*)preferences
                    decisionHandler:(void (^)(WKNavigationActionPolicy, WKWebpagePreferences*))decisionHandler {
    bool allow = engine ? engine->decide(action, preferences) : true;
    decisionHandler(allow ? WKNavigationActionPolicyAllow : WKNavigationActionPolicyCancel, preferences);
}
- (void)webView:(WKWebView*)webView didFinishNavigation:(WKNavigation*)navigation {
    if (engine) engine->finished();
}
- (void)webView:(WKWebView*)webView didFailNavigation:(WKNavigation*)navigation withError:(NSError*)error {
    if (engine) engine->failed(error);
}
- (void)webView:(WKWebView*)webView didFailProvisionalNavigation:(WKNavigation*)navigation withError:(NSError*)error {
    if (engine) engine->failed(error);
}
- (WKWebView*)webView:(WKWebView*)webView
    createWebViewWithConfiguration:(WKWebViewConfiguration*)configuration
               forNavigationAction:(WKNavigationAction*)action
                    windowFeatures:(WKWindowFeatures*)features {
    if (engine) engine->popup(action.request);
    return nil;
}
- (void)userContentController:(WKUserContentController*)controller didReceiveScriptMessage:(WKScriptMessage*)message {
    if (engine) engine->message(message);
}
- (void)observeValueForKeyPath:(NSString*)keyPath ofObject:(id)object change:(NSDictionary*)change context:(void*)context {
    if (engine) engine->observed(keyPath);
}
@end
