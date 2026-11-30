// WebView's engine on Android (webview.hpp): dev.kompoz.KompozWebView, an android.webkit.WebView
// in the activity's window drawing into an ImageReader, its frames copied into the WebView's image.
// All on the UI thread (native Kompoz's); WebView calls Java's and Java's callbacks come back here.

#include "android_webview.hpp"

#include "android_ime.hpp"

#include <kompoz/runtime.hpp>
#include <kompoz/webview.hpp>

#include <jni.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <variant>

namespace kompoz::android_webview {

namespace {

JNIEnv* env() { return static_cast<JNIEnv*>(android_ime::jniEnv()); }

bool failed(JNIEnv* e) {
    if (!e->ExceptionCheck()) return false;
    e->ExceptionDescribe();
    e->ExceptionClear();
    return true;
}

std::string str(JNIEnv* e, jstring s) {
    if (!s) return {};
    const char* c = e->GetStringUTFChars(s, nullptr);
    std::string out = c ? c : "";
    if (c) e->ReleaseStringUTFChars(s, c);
    return out;
}

jstring jstr(JNIEnv* e, const std::string& s) { return e->NewStringUTF(s.c_str()); }

jobject gActivity = nullptr;
jclass gClass = nullptr;
jmethodID gNew, gDestroy, gResize, gPlace, gPointer, gScroll, gFocus, gLoadUrl, gLoadData, gPostUrl, gBack, gForward, gReload, gStop, gEvaluate,
    gApply, gSetBridge, gSetConsole, gSetIntercepting, gSaveState, gScrollOffset, gRestoreState, gSetCookie, gGetCookies,
    gRemoveAllCookies, gRemoveCookies;

using detail::WebEngine;

class AndroidWebEngine final : public WebEngine {
public:
    AndroidWebEngine(Events events) : events_(std::move(events)) {
        JNIEnv* e = env();
        jobject local = e->NewObject(gClass, gNew, gActivity, jlong(reinterpret_cast<intptr_t>(this)));
        if (!failed(e) && local) {
            java_ = e->NewGlobalRef(local);
            e->DeleteLocalRef(local);
        }
    }
    ~AndroidWebEngine() override {
        if (!java_) return;
        JNIEnv* e = env();
        e->CallVoidMethod(java_, gDestroy);
        failed(e);
        e->DeleteGlobalRef(java_);
    }
    bool ok() const { return java_ != nullptr; }

    void resize(int widthPx, int heightPx, float) override { call(gResize, jint(widthPx), jint(heightPx)); }
    void place(float xPx, float yPx) override { call(gPlace, jfloat(xPx), jfloat(yPx)); }

    void load(const WebContent& content) override {
        JNIEnv* e = env();
        std::visit(
            [&](const auto& c) {
                using C = std::decay_t<decltype(c)>;
                if constexpr (std::is_same_v<C, WebContent::Url>) {
                    jclass stringClass = e->FindClass("java/lang/String");
                    jobjectArray headers = e->NewObjectArray(jsize(c.additionalHttpHeaders.size() * 2), stringClass, nullptr);
                    jsize i = 0;
                    for (const auto& [k, v] : c.additionalHttpHeaders) {
                        jstring jk = jstr(e, k), jv = jstr(e, v);
                        e->SetObjectArrayElement(headers, i++, jk);
                        e->SetObjectArrayElement(headers, i++, jv);
                        e->DeleteLocalRef(jk), e->DeleteLocalRef(jv);
                    }
                    jstring url = jstr(e, c.url);
                    e->CallVoidMethod(java_, gLoadUrl, url, headers);
                    e->DeleteLocalRef(url), e->DeleteLocalRef(headers), e->DeleteLocalRef(stringClass);
                } else if constexpr (std::is_same_v<C, WebContent::Data>) {
                    jstring data = jstr(e, c.data), mime = jstr(e, c.mimeType.value_or("text/html")), encoding = jstr(e, c.encoding);
                    jstring base = c.baseUrl ? jstr(e, *c.baseUrl) : nullptr, history = c.historyUrl ? jstr(e, *c.historyUrl) : nullptr;
                    e->CallVoidMethod(java_, gLoadData, data, base, mime, encoding, history);
                    for (jstring s : {data, mime, encoding, base, history})
                        if (s) e->DeleteLocalRef(s);
                } else if constexpr (std::is_same_v<C, WebContent::File>) {
                    // (the app's assets, as the library's Android reads them; else a path)
                    std::string url = c.readType == WebViewFileReadType::ASSET_RESOURCES ? "file:///android_asset/" + c.fileName : "file://" + c.fileName;
                    load(WebContent::Url{url, {}});
                } else if constexpr (std::is_same_v<C, WebContent::Post>) {
                    jstring url = jstr(e, c.url);
                    jbyteArray data = e->NewByteArray(jsize(c.postData.size()));
                    e->SetByteArrayRegion(data, 0, jsize(c.postData.size()), reinterpret_cast<const jbyte*>(c.postData.data()));
                    e->CallVoidMethod(java_, gPostUrl, url, data);
                    e->DeleteLocalRef(url), e->DeleteLocalRef(data);
                }
            },
            content.kompoz_value);
        failed(e);
    }
    void goBack() override { call(gBack); }
    void goForward() override { call(gForward); }
    void reload() override { call(gReload); }
    void stopLoading() override { call(gStop); }
    void evaluateJavaScript(const std::string& script, std::function<void(std::string)> callback) override {
        JNIEnv* e = env();
        auto* held = callback ? new std::function<void(std::string)>(std::move(callback)) : nullptr;
        if (held) callbacks_.push_back(held);
        jstring s = jstr(e, script);
        e->CallVoidMethod(java_, gEvaluate, s, jlong(reinterpret_cast<intptr_t>(held)));
        e->DeleteLocalRef(s);
        failed(e);
    }
    void applySettings(const WebSettings& s) override {
        JNIEnv* e = env();
        const auto& a = s.androidWebSettings;
        jstring agent = s.customUserAgentString ? jstr(e, *s.customUserAgentString) : nullptr;
        jstring font = jstr(e, a.standardFontFamily);
        Color c = s.backgroundColor;
        auto byte = [](float v) { return jint(std::lround(std::clamp(v, 0.f, 1.f) * 255)); };
        jint argb = jint(uint32_t(byte(c.alpha())) << 24 | uint32_t(byte(c.red())) << 16 | uint32_t(byte(c.green())) << 8 | uint32_t(byte(c.blue())));
        e->CallVoidMethod(java_, gApply, jboolean(s.isJavaScriptEnabled), agent, jboolean(s.supportZoom), jboolean(s.allowFileAccessFromFileURLs),
                          jboolean(s.allowUniversalAccessFromFileURLs), argb, jboolean(a.allowFileAccess), jint(a.textZoom),
                          jboolean(a.useWideViewPort), font, jint(a.defaultFontSize), jboolean(a.loadsImagesAutomatically),
                          jboolean(a.isAlgorithmicDarkeningAllowed), jboolean(a.safeBrowsingEnabled), jboolean(a.domStorageEnabled),
                          jboolean(a.mediaPlaybackRequiresUserGesture), jboolean(a.allowProtectedMedia), jboolean(a.allowMidiSysexMessages),
                          jboolean(a.hideDefaultVideoPoster), jint(a.layerType));
        if (agent) e->DeleteLocalRef(agent);
        e->DeleteLocalRef(font);
        failed(e);
    }
    bool lastFrame(std::vector<uint8_t>& rgba, int& width, int& height) override {
        if (frame_.empty()) return false;
        rgba = frame_;
        width = width_, height = height_;
        return true;
    }
    void pointer(PointerKind kind, float x, float y, int, KeyModifiers, int) override {
        int action = kind == PointerKind::Press ? 0 : kind == PointerKind::Release ? 1 : kind == PointerKind::Move ? 2 : -1;
        if (kind == PointerKind::Move && !pressed_) return;  // (a touch page: hovers aren't its)
        if (action < 0) return;
        pressed_ = kind == PointerKind::Press || (pressed_ && kind != PointerKind::Release);
        call(gPointer, jint(action), jfloat(x), jfloat(y), jboolean(false));
    }
    void scroll(float x, float y, float dx, float dy, KeyModifiers) override { call(gScroll, jfloat(x), jfloat(y), jfloat(dx), jfloat(dy)); }
    void key(const KeyEvent&) override {}  // (the page's view has Android's focus: the keys and the keyboard go to it)
    void focus(bool focused) override { call(gFocus, jboolean(focused), gActivity); }
    void setJsBridge(const std::string& name) override {
        JNIEnv* e = env();
        jstring n = jstr(e, name);
        e->CallVoidMethod(java_, gSetBridge, n);
        e->DeleteLocalRef(n);
        failed(e);
    }
    void setConsoleCapture(bool capture) override { call(gSetConsole, jboolean(capture)); }
    void setIntercepting(bool intercepting) override { call(gSetIntercepting, jboolean(intercepting)); }
    std::optional<std::vector<uint8_t>> saveState() override {
        JNIEnv* e = env();
        auto bytes = static_cast<jbyteArray>(e->CallObjectMethod(java_, gSaveState));
        if (failed(e) || !bytes) return std::nullopt;
        std::vector<uint8_t> out(size_t(e->GetArrayLength(bytes)));
        e->GetByteArrayRegion(bytes, 0, jsize(out.size()), reinterpret_cast<jbyte*>(out.data()));
        e->DeleteLocalRef(bytes);
        return out;
    }
    std::pair<int, int> scrollOffset() override {
        JNIEnv* e = env();
        auto at = static_cast<jintArray>(e->CallObjectMethod(java_, gScrollOffset));
        if (failed(e) || !at) return {0, 0};
        jint xy[2] = {0, 0};
        e->GetIntArrayRegion(at, 0, 2, xy);
        e->DeleteLocalRef(at);
        return {xy[0], xy[1]};
    }
    void restoreState(const std::vector<uint8_t>& session, std::pair<int, int> scroll) override {
        JNIEnv* e = env();
        jbyteArray bytes = e->NewByteArray(jsize(session.size()));
        e->SetByteArrayRegion(bytes, 0, jsize(session.size()), reinterpret_cast<const jbyte*>(session.data()));
        e->CallVoidMethod(java_, gRestoreState, bytes, jint(scroll.first), jint(scroll.second));
        e->DeleteLocalRef(bytes);
        failed(e);
    }

    // From Java.
    void frame(const uint8_t* pixels, int width, int height, int rowStride) {
        frame_.resize(size_t(width) * size_t(height) * 4);
        for (int y = 0; y < height; ++y) std::memcpy(frame_.data() + size_t(y) * size_t(width) * 4, pixels + size_t(y) * size_t(rowStride), size_t(width) * 4);
        width_ = width, height_ = height;
        if (events_.frame) events_.frame();
    }
    void jsResult(jlong callback, std::string value) {
        auto* held = reinterpret_cast<std::function<void(std::string)>*>(callback);
        auto it = std::find(callbacks_.begin(), callbacks_.end(), held);
        if (it == callbacks_.end()) return;
        callbacks_.erase(it);
        (*held)(std::move(value));
        delete held;
    }
    bool navigation(WebRequest request) {
        if (!events_.navigation) return true;
        bool allow = true;
        events_.navigation(std::move(request), [&allow](bool a) { allow = a; });  // (decided at once: here on the UI thread)
        return allow;
    }
    Events events_;

private:
    template <class... A>
    void call(jmethodID method, A... args) {
        if (!java_) return;
        JNIEnv* e = env();
        e->CallVoidMethod(java_, method, args...);
        failed(e);
    }
    jobject java_ = nullptr;
    std::vector<uint8_t> frame_;
    int width_ = 0, height_ = 0;
    bool pressed_ = false;
    std::vector<std::function<void(std::string)>*> callbacks_;  // evaluateJavaScript's, until answered
};

AndroidWebEngine* engineOf(jlong p) { return reinterpret_cast<AndroidWebEngine*>(p); }

// The WebViews' cookies: android.webkit.CookieManager's (Java), parsed from its "a=1; b=2".
class AndroidCookieStore final : public detail::WebCookieStore {
public:
    void set(const std::string& url, const Cookie& cookie, std::function<void()> done) override {
        JNIEnv* e = env();
        jstring u = jstr(e, url), c = jstr(e, cookie.toString());
        e->CallStaticVoidMethod(gClass, gSetCookie, u, c, hold([done](std::string) { done(); }));
        e->DeleteLocalRef(u), e->DeleteLocalRef(c);
        failed(e);
    }
    void get(const std::string& url, std::function<void(std::vector<Cookie>)> done) override {
        JNIEnv* e = env();
        jstring u = jstr(e, url);
        e->CallStaticVoidMethod(gClass, gGetCookies, u, hold([done](std::string text) {
                                    std::vector<Cookie> cookies;
                                    size_t at = 0;
                                    while (at < text.size()) {
                                        size_t end = text.find(';', at);
                                        std::string pair = text.substr(at, end == std::string::npos ? std::string::npos : end - at);
                                        at = end == std::string::npos ? text.size() : end + 1;
                                        size_t from = pair.find_first_not_of(' ');
                                        if (from == std::string::npos) continue;
                                        pair = pair.substr(from);
                                        size_t eq = pair.find('=');
                                        cookies.push_back(Cookie{.name = pair.substr(0, eq), .value = eq == std::string::npos ? "" : pair.substr(eq + 1)});
                                    }
                                    done(std::move(cookies));
                                }));
        e->DeleteLocalRef(u);
        failed(e);
    }
    void removeAll(std::function<void()> done) override {
        JNIEnv* e = env();
        e->CallStaticVoidMethod(gClass, gRemoveAllCookies, hold([done](std::string) { done(); }));
        failed(e);
    }
    void remove(const std::string& url, std::function<void()> done) override {
        JNIEnv* e = env();
        jstring u = jstr(e, url);
        e->CallStaticVoidMethod(gClass, gRemoveCookies, u, hold([done](std::string) { done(); }));
        e->DeleteLocalRef(u);
        failed(e);
    }

private:
    static jlong hold(std::function<void(std::string)> f) { return jlong(reinterpret_cast<intptr_t>(new std::function<void(std::string)>(std::move(f)))); }
};

} // namespace

void init(void* envPointer, void* activity) {
    auto* e = static_cast<JNIEnv*>(envPointer);
    if (gActivity) e->DeleteGlobalRef(gActivity);
    gActivity = e->NewGlobalRef(static_cast<jobject>(activity));
    if (!gClass) {
        jclass local = e->FindClass("dev/kompoz/KompozWebView");
        if (!local || failed(e)) return;
        gClass = static_cast<jclass>(e->NewGlobalRef(local));
        e->DeleteLocalRef(local);
        gNew = e->GetMethodID(gClass, "<init>", "(Ldev/kompoz/KompozActivity;J)V");
        gDestroy = e->GetMethodID(gClass, "destroy", "()V");
        gResize = e->GetMethodID(gClass, "resize", "(II)V");
        gPlace = e->GetMethodID(gClass, "place", "(FF)V");
        gPointer = e->GetMethodID(gClass, "pointer", "(IFFZ)V");
        gScroll = e->GetMethodID(gClass, "scroll", "(FFFF)V");
        gFocus = e->GetMethodID(gClass, "focus", "(ZLdev/kompoz/KompozActivity;)V");
        gLoadUrl = e->GetMethodID(gClass, "loadUrl", "(Ljava/lang/String;[Ljava/lang/String;)V");
        gLoadData = e->GetMethodID(gClass, "loadData", "(Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;)V");
        gPostUrl = e->GetMethodID(gClass, "postUrl", "(Ljava/lang/String;[B)V");
        gBack = e->GetMethodID(gClass, "goBack", "()V");
        gForward = e->GetMethodID(gClass, "goForward", "()V");
        gReload = e->GetMethodID(gClass, "reload", "()V");
        gStop = e->GetMethodID(gClass, "stopLoading", "()V");
        gEvaluate = e->GetMethodID(gClass, "evaluate", "(Ljava/lang/String;J)V");
        gApply = e->GetMethodID(gClass, "apply", "(ZLjava/lang/String;ZZZIZIZLjava/lang/String;IZZZZZZZZI)V");
        gSetBridge = e->GetMethodID(gClass, "setBridge", "(Ljava/lang/String;)V");
        gSetConsole = e->GetMethodID(gClass, "setConsole", "(Z)V");
        gSetIntercepting = e->GetMethodID(gClass, "setIntercepting", "(Z)V");
        gSaveState = e->GetMethodID(gClass, "saveState", "()[B");
        gScrollOffset = e->GetMethodID(gClass, "scrollOffset", "()[I");
        gRestoreState = e->GetMethodID(gClass, "restoreState", "([BII)V");
        gSetCookie = e->GetStaticMethodID(gClass, "setCookie", "(Ljava/lang/String;Ljava/lang/String;J)V");
        gGetCookies = e->GetStaticMethodID(gClass, "getCookies", "(Ljava/lang/String;J)V");
        gRemoveAllCookies = e->GetStaticMethodID(gClass, "removeAllCookies", "(J)V");
        gRemoveCookies = e->GetStaticMethodID(gClass, "removeCookies", "(Ljava/lang/String;J)V");
        if (failed(e)) {
            e->DeleteGlobalRef(gClass);
            gClass = nullptr;
            return;
        }
    }
    detail::setWebEngineFactory([](WebEngine::Events events, std::function<void(std::function<void()>)>) -> std::unique_ptr<WebEngine> {
        auto engine = std::make_unique<AndroidWebEngine>(std::move(events));
        if (!engine->ok()) return nullptr;
        return engine;
    });
    detail::setWebCookieStore(std::make_shared<AndroidCookieStore>());
}

} // namespace kompoz::android_webview

using kompoz::android_webview::engineOf;

// (each on the UI thread, while its engine is there: KompozWebView stops calling as it is destroyed)
extern "C" JNIEXPORT void JNICALL Java_dev_kompoz_KompozWebView_nativeFrame(JNIEnv* e, jclass, jlong engine, jobject pixels, jint width,
                                                                          jint height, jint rowStride) {
    auto* p = static_cast<const uint8_t*>(e->GetDirectBufferAddress(pixels));
    if (p) engineOf(engine)->frame(p, width, height, rowStride);
}
extern "C" JNIEXPORT void JNICALL Java_dev_kompoz_KompozWebView_nativeLoading(JNIEnv*, jclass, jlong engine, jfloat progress, jboolean finished) {
    auto& e = engineOf(engine)->events_;
    if (!e.loading) return;
    if (finished) e.loading(kompoz::LoadingState::Finished{});
    else e.loading(kompoz::LoadingState::Loading{progress});
}
extern "C" JNIEXPORT void JNICALL Java_dev_kompoz_KompozWebView_nativeTitle(JNIEnv* env, jclass, jlong engine, jstring title) {
    auto& e = engineOf(engine)->events_;
    if (e.titleChanged) e.titleChanged(kompoz::android_webview::str(env, title));
}
extern "C" JNIEXPORT void JNICALL Java_dev_kompoz_KompozWebView_nativeUrl(JNIEnv* env, jclass, jlong engine, jstring url) {
    auto& e = engineOf(engine)->events_;
    if (e.urlChanged) e.urlChanged(kompoz::android_webview::str(env, url));
}
extern "C" JNIEXPORT void JNICALL Java_dev_kompoz_KompozWebView_nativeHistory(JNIEnv*, jclass, jlong engine, jboolean back, jboolean forward) {
    auto& e = engineOf(engine)->events_;
    if (e.historyChanged) e.historyChanged(back, forward);
}
extern "C" JNIEXPORT void JNICALL Java_dev_kompoz_KompozWebView_nativeError(JNIEnv* env, jclass, jlong engine, jint code, jstring description,
                                                                          jboolean mainFrame) {
    auto& e = engineOf(engine)->events_;
    if (e.error) e.error(kompoz::WebViewError{code, kompoz::android_webview::str(env, description), bool(mainFrame)});
}
extern "C" JNIEXPORT void JNICALL Java_dev_kompoz_KompozWebView_nativeJsMessage(JNIEnv* env, jclass, jlong engine, jstring message) {
    auto& e = engineOf(engine)->events_;
    if (e.jsMessage) e.jsMessage(kompoz::android_webview::str(env, message));
}
extern "C" JNIEXPORT void JNICALL Java_dev_kompoz_KompozWebView_nativeBringIntoView(JNIEnv*, jclass, jlong engine, jint x, jint y, jint width,
                                                                                  jint height) {
    auto& e = engineOf(engine)->events_;
    if (e.bringIntoView) e.bringIntoView(kompoz::Rect{float(x), float(y), float(width), float(height)});
}
extern "C" JNIEXPORT void JNICALL Java_dev_kompoz_KompozWebView_nativeJsResult(JNIEnv* env, jclass, jlong engine, jlong callback, jstring value) {
    engineOf(engine)->jsResult(callback, kompoz::android_webview::str(env, value));
}
extern "C" JNIEXPORT void JNICALL Java_dev_kompoz_KompozWebView_nativeConsole(JNIEnv* env, jclass, jlong engine, jstring level, jstring content,
                                                                            jstring sourceId, jint line) {
    auto& e = engineOf(engine)->events_;
    if (!e.console) return;
    std::optional<std::string> source;
    if (sourceId) source = kompoz::android_webview::str(env, sourceId);
    e.console(kompoz::android_webview::str(env, level), kompoz::android_webview::str(env, content), source, line);
}
extern "C" JNIEXPORT jboolean JNICALL Java_dev_kompoz_KompozWebView_nativeNavigation(JNIEnv* env, jclass, jlong engine, jstring url, jobjectArray headers,
                                                                                    jboolean mainFrame, jboolean redirect, jstring method) {
    kompoz::WebRequest request{.url = kompoz::android_webview::str(env, url), .isForMainFrame = bool(mainFrame), .isRedirect = bool(redirect),
                               .method = kompoz::android_webview::str(env, method)};
    jsize n = env->GetArrayLength(headers);
    for (jsize i = 0; i + 1 < n; i += 2) {
        auto k = static_cast<jstring>(env->GetObjectArrayElement(headers, i)), v = static_cast<jstring>(env->GetObjectArrayElement(headers, i + 1));
        request.headers[kompoz::android_webview::str(env, k)] = kompoz::android_webview::str(env, v);
        env->DeleteLocalRef(k), env->DeleteLocalRef(v);
    }
    return engineOf(engine)->navigation(std::move(request));
}
extern "C" JNIEXPORT void JNICALL Java_dev_kompoz_KompozWebView_nativeCookiesDone(JNIEnv* env, jclass, jlong done, jstring cookies) {
    auto* f = reinterpret_cast<std::function<void(std::string)>*>(done);
    (*f)(cookies ? kompoz::android_webview::str(env, cookies) : std::string());
    delete f;
}
