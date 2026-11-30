// WebView's engine on Linux: WPE WebKit (webview.hpp), drawing on the CPU into shared memory that
// the WebView shows as a bitmap. Built with KOMPOZ_WITH_WPE.
//
// WebKit takes the thread that first uses it for its main thread, so every WebView's page lives on
// one thread of Kompoz's own ("the web thread"), with its own GLib main loop, and one display of
// Kompoz's (a WPEDisplay that has no EGL: WebKit draws on the CPU into WPEBufferSHMs). Calls go to
// it through its main context; what it reports comes back on the UI thread.

#include <kompoz/webview.hpp>

#include <wpe/webkit.h>
#include <wpe/wpe-platform.h>

#include <atomic>
#include <condition_variable>
#include <mutex>
#include <set>
#include <thread>

// ---- The WPE platform: a display, toplevels and views of Kompoz's -----------------------------

// g_signal_connect as a function (its macro takes a lambda's commas for its own).
static gulong connectSignal(gpointer instance, const char* signal, GCallback handler, gpointer data) {
    return g_signal_connect_data(instance, signal, handler, data, nullptr, GConnectFlags(0));
}

G_DECLARE_FINAL_TYPE(KompozWpeDisplay, kompoz_wpe_display, KOMPOZ, WPE_DISPLAY, WPEDisplay)
struct _KompozWpeDisplay {
    WPEDisplay parent;
    WPEKeymap* keymap;
};
G_DEFINE_FINAL_TYPE(KompozWpeDisplay, kompoz_wpe_display, WPE_TYPE_DISPLAY)

G_DECLARE_FINAL_TYPE(KompozWpeToplevel, kompoz_wpe_toplevel, KOMPOZ, WPE_TOPLEVEL, WPEToplevel)
struct _KompozWpeToplevel {
    WPEToplevel parent;
};
G_DEFINE_FINAL_TYPE(KompozWpeToplevel, kompoz_wpe_toplevel, WPE_TYPE_TOPLEVEL)

G_DECLARE_FINAL_TYPE(KompozWpeView, kompoz_wpe_view, KOMPOZ, WPE_VIEW, WPEView)
struct _KompozWpeView {
    WPEView parent;
    WPEBuffer* pending;    // the latest frame, shown at the next commit
    WPEBuffer* committed;  // the one shown (released when the next one is)
    GSource* commit;
    std::function<void(WPEBuffer*)>* onFrame;  // the engine's
};
G_DEFINE_FINAL_TYPE(KompozWpeView, kompoz_wpe_view, WPE_TYPE_VIEW)

namespace {

gboolean resizeView(WPEToplevel* toplevel, WPEView* view, gpointer) {
    int w = 0, h = 0;
    wpe_toplevel_get_size(toplevel, &w, &h);
    wpe_view_resized(view, w, h);
    return FALSE;
}

// A frame is shown (and the one before it released) on a later turn of the loop, as WebKit's own
// platforms do: telling WebKit it was rendered inside render_buffer stops the frames.
gboolean commitFrame(gpointer data) {
    auto* self = KOMPOZ_WPE_VIEW(data);
    self->commit = nullptr;
    WPEView* view = WPE_VIEW(self);
    if (self->committed) {
        wpe_view_buffer_released(view, self->committed);
        g_object_unref(self->committed);
    }
    self->committed = std::exchange(self->pending, nullptr);
    if (self->committed) {
        if (self->onFrame && *self->onFrame) (*self->onFrame)(self->committed);
        wpe_view_buffer_rendered(view, self->committed);
    }
    return G_SOURCE_REMOVE;
}

} // namespace

static gboolean kompozWpeViewRenderBuffer(WPEView* view, WPEBuffer* buffer, const WPERectangle*, guint, GError**) {
    auto* self = KOMPOZ_WPE_VIEW(view);
    if (self->pending) g_object_unref(self->pending);
    self->pending = WPE_BUFFER(g_object_ref(buffer));
    if (!self->commit) {
        self->commit = g_idle_source_new();
        g_source_set_callback(self->commit, commitFrame, view, nullptr);
        g_source_attach(self->commit, g_main_context_get_thread_default());
        g_source_unref(self->commit);
    }
    return TRUE;
}

static void kompozWpeViewDispose(GObject* object) {
    auto* self = KOMPOZ_WPE_VIEW(object);
    if (self->commit) g_source_destroy(self->commit), self->commit = nullptr;
    if (self->pending) g_object_unref(self->pending), self->pending = nullptr;
    if (self->committed) g_object_unref(self->committed), self->committed = nullptr;
    G_OBJECT_CLASS(kompoz_wpe_view_parent_class)->dispose(object);
}

static void kompoz_wpe_view_class_init(KompozWpeViewClass* klass) {
    G_OBJECT_CLASS(klass)->dispose = kompozWpeViewDispose;
    WPE_VIEW_CLASS(klass)->render_buffer = kompozWpeViewRenderBuffer;
}

static void kompoz_wpe_view_init(KompozWpeView* self) {
    // Added to a toplevel: its size, and shown.
    connectSignal(self, "notify::toplevel", reinterpret_cast<GCallback>(+[](WPEView* view, GParamSpec*, gpointer) {
        WPEToplevel* toplevel = wpe_view_get_toplevel(view);
        if (!toplevel) {
            wpe_view_unmap(view);
            return;
        }
        int w = 0, h = 0;
        wpe_toplevel_get_size(toplevel, &w, &h);
        if (w && h) wpe_view_resized(view, w, h);
        wpe_view_map(view);
    }), nullptr);
}

static void kompozWpeToplevelConstructed(GObject* object) {
    G_OBJECT_CLASS(kompoz_wpe_toplevel_parent_class)->constructed(object);
    wpe_toplevel_state_changed(WPE_TOPLEVEL(object), WPE_TOPLEVEL_STATE_ACTIVE);
}

static gboolean kompozWpeToplevelResize(WPEToplevel* toplevel, int width, int height) {
    wpe_toplevel_resized(toplevel, width, height);
    wpe_toplevel_foreach_view(toplevel, resizeView, nullptr);
    return TRUE;
}

static void kompoz_wpe_toplevel_class_init(KompozWpeToplevelClass* klass) {
    G_OBJECT_CLASS(klass)->constructed = kompozWpeToplevelConstructed;
    WPE_TOPLEVEL_CLASS(klass)->resize = kompozWpeToplevelResize;
}
static void kompoz_wpe_toplevel_init(KompozWpeToplevel*) {}

static gboolean kompozWpeDisplayConnect(WPEDisplay*, GError**) { return TRUE; }
static WPEView* kompozWpeDisplayCreateView(WPEDisplay* display) {
    return WPE_VIEW(g_object_new(kompoz_wpe_view_get_type(), "display", display, nullptr));
}
static WPEToplevel* kompozWpeDisplayCreateToplevel(WPEDisplay* display, guint) {
    return WPE_TOPLEVEL(g_object_new(kompoz_wpe_toplevel_get_type(), "display", display, nullptr));
}
// No EGL: WebKit draws on the CPU, into shared memory.
static gpointer kompozWpeDisplayGetEGLDisplay(WPEDisplay*, GError** error) {
    g_set_error_literal(error, WPE_DISPLAY_ERROR, WPE_DISPLAY_ERROR_NOT_SUPPORTED, "Kompoz's WPE display draws on the CPU");
    return nullptr;
}
static WPEKeymap* kompozWpeDisplayGetKeymap(WPEDisplay* display) {
    auto* self = KOMPOZ_WPE_DISPLAY(display);
    if (!self->keymap) self->keymap = wpe_keymap_xkb_new();
    return self->keymap;
}
static void kompoz_wpe_display_class_init(KompozWpeDisplayClass* klass) {
    WPEDisplayClass* c = WPE_DISPLAY_CLASS(klass);
    c->connect = kompozWpeDisplayConnect;
    c->create_view = kompozWpeDisplayCreateView;
    c->create_toplevel = kompozWpeDisplayCreateToplevel;
    c->get_egl_display = kompozWpeDisplayGetEGLDisplay;
    c->get_keymap = kompozWpeDisplayGetKeymap;
}
static void kompoz_wpe_display_init(KompozWpeDisplay*) {}

namespace kompoz::detail {

namespace {

// The web thread: WebKit's main thread here, its loop running for the process's life (one for all
// WebViews; never stopped: WebKit doesn't tear down to start again).
class WebThread {
public:
    static WebThread& get() {
        static WebThread* thread = new WebThread();  // (kept: torn down at exit, WebKit hangs)
        return *thread;
    }
    // Runs `f` on the web thread (now, if this is it).
    void run(std::function<void()> f) {
        auto* call = new std::function<void()>(std::move(f));
        g_main_context_invoke_full(context_, G_PRIORITY_DEFAULT, [](gpointer data) -> gboolean {
            (*static_cast<std::function<void()>*>(data))();
            return G_SOURCE_REMOVE;
        }, call, [](gpointer data) { delete static_cast<std::function<void()>*>(data); });
    }
    WPEDisplay* display() const { return display_; }

private:
    WebThread() {
        context_ = g_main_context_new();
        std::mutex m;
        std::condition_variable ready;
        bool started = false;
        thread_ = std::thread([this, &m, &ready, &started] {
            g_main_context_push_thread_default(context_);
            display_ = WPE_DISPLAY(g_object_new(kompoz_wpe_display_get_type(), nullptr));
            GError* error = nullptr;
            if (!wpe_display_connect(display_, &error)) g_clear_error(&error);
            // WebKit's defaults are released at exit on the process's main thread, which isn't
            // WebKit's (this one is): it aborts. Held here, they outlive that (the process is ending).
            g_object_ref(webkit_web_context_get_default());
            g_object_ref(webkit_network_session_get_default());
            GMainLoop* loop = g_main_loop_new(context_, FALSE);
            {
                std::lock_guard lock(m);
                started = true;
            }
            ready.notify_one();
            g_main_loop_run(loop);
        });
        thread_.detach();
        std::unique_lock lock(m);
        ready.wait(lock, [&] { return started; });
    }
    GMainContext* context_ = nullptr;
    WPEDisplay* display_ = nullptr;
    std::thread thread_;
};

WPEModifiers modifiersOf(KeyModifiers m, int buttons = 0) {
    unsigned out = 0;
    if (m.ctrl) out |= WPE_MODIFIER_KEYBOARD_CONTROL;
    if (m.shift) out |= WPE_MODIFIER_KEYBOARD_SHIFT;
    if (m.alt) out |= WPE_MODIFIER_KEYBOARD_ALT;
    if (buttons & 1) out |= WPE_MODIFIER_POINTER_BUTTON1;
    if (buttons & 2) out |= WPE_MODIFIER_POINTER_BUTTON2;
    if (buttons & 4) out |= WPE_MODIFIER_POINTER_BUTTON3;
    return WPEModifiers(out);
}

// Kompoz's buttons (1 primary, 2 secondary, 3 tertiary, 4 back, 5 forward) as WPE's (X11's).
guint wpeButton(int button) {
    switch (button) {
    case 2: return 3;
    case 3: return 2;
    case 4: return 8;
    case 5: return 9;
    default: return 1;
    }
}

guint32 now() { return guint32(g_get_monotonic_time() / 1000); }

// A key that isn't text, as its keysym (text comes as text: KeyEventType::Unknown's).
guint keyvalOf(Key key) {
    switch (key) {
    case Key::Enter: return WPE_KEY_Return;
    case Key::Escape: return WPE_KEY_Escape;
    case Key::Tab: return WPE_KEY_Tab;
    case Key::Backspace: return WPE_KEY_BackSpace;
    case Key::Delete: return WPE_KEY_Delete;
    case Key::Left: return WPE_KEY_Left;
    case Key::Right: return WPE_KEY_Right;
    case Key::Up: return WPE_KEY_Up;
    case Key::Down: return WPE_KEY_Down;
    case Key::Home: return WPE_KEY_Home;
    case Key::End: return WPE_KEY_End;
    case Key::PageUp: return WPE_KEY_Page_Up;
    case Key::PageDown: return WPE_KEY_Page_Down;
    case Key::Space: return WPE_KEY_space;
    case Key::Minus: return WPE_KEY_minus;
    case Key::Equals: return WPE_KEY_equal;
    case Key::Plus: return WPE_KEY_plus;
    default: break;
    }
    if (key >= Key::F1 && key <= Key::F12) return WPE_KEY_F1 + guint(int(key) - int(Key::F1));
    if (key >= Key::A && key <= Key::Z) return WPE_KEY_a + guint(int(key) - int(Key::A));
    if (key >= Key::Zero && key <= Key::Nine) return WPE_KEY_0 + guint(int(key) - int(Key::Zero));
    return 0;
}

// UTF-8 text as code points.
std::vector<guint32> codePoints(const std::string& text) {
    std::vector<guint32> out;
    const char* p = text.c_str();
    while (*p) {
        gunichar c = g_utf8_get_char_validated(p, -1);
        if (c == gunichar(-1) || c == gunichar(-2)) break;
        out.push_back(c);
        p = g_utf8_next_char(p);
    }
    return out;
}

class WpeEngine final : public WebEngine {
public:
    WpeEngine(Events events, std::function<void(std::function<void()>)> post)
        : shared_(std::make_shared<Shared>()) {
        shared_->events = std::move(events);
        shared_->post = std::move(post);
        auto shared = shared_;
        WebThread::get().run([shared] { shared->create(); });
    }
    ~WpeEngine() override {
        auto shared = shared_;
        shared->alive = false;
        WebThread::get().run([shared] { shared->destroy(); });
    }

    void resize(int widthPx, int heightPx, float scale) override {
        onWeb([widthPx, heightPx, scale](Shared& s) {
            s.scale = scale > 0 ? scale : 1;
            WPEToplevel* toplevel = wpe_view_get_toplevel(s.view());
            if (!toplevel) return;
            wpe_toplevel_scale_changed(toplevel, s.scale);
            wpe_toplevel_resize(toplevel, std::max(1, int(widthPx / s.scale)), std::max(1, int(heightPx / s.scale)));
        });
    }
    void load(const WebContent& content) override {
        onWeb([content](Shared& s) { s.load(content); });
    }
    void goBack() override {
        onWeb([](Shared& s) { webkit_web_view_go_back(s.web); });
    }
    void goForward() override {
        onWeb([](Shared& s) { webkit_web_view_go_forward(s.web); });
    }
    void reload() override {
        onWeb([](Shared& s) { webkit_web_view_reload(s.web); });
    }
    void stopLoading() override {
        onWeb([](Shared& s) { webkit_web_view_stop_loading(s.web); });
    }
    void evaluateJavaScript(const std::string& script, std::function<void(std::string)> callback) override {
        onWeb([script, callback](Shared& s) { s.evaluate(script, callback); });
    }
    void applySettings(const WebSettings& settings) override {
        onWeb([settings](Shared& s) { s.apply(settings); });
    }
    bool lastFrame(std::vector<uint8_t>& rgba, int& width, int& height) override {
        std::lock_guard lock(shared_->frameMutex);
        if (shared_->frame.empty()) return false;
        rgba = shared_->frame;
        width = shared_->frameWidth, height = shared_->frameHeight;
        return true;
    }
    void pointer(PointerKind kind, float x, float y, int button, KeyModifiers modifiers, int clickCount) override {
        onWeb([kind, x, y, button, modifiers, clickCount](Shared& s) { s.pointer(kind, x / s.scale, y / s.scale, button, modifiers, clickCount); });
    }
    void scroll(float x, float y, float dx, float dy, KeyModifiers modifiers) override {
        onWeb([x, y, dx, dy, modifiers](Shared& s) {
            // (wheel notches, down positive here; WPE's deltas: one notch a step, down positive too)
            WPEEvent* e = wpe_event_scroll_new(s.view(), WPE_INPUT_SOURCE_MOUSE, now(), modifiersOf(modifiers, s.buttons), dx, dy, FALSE, FALSE,
                                               x / s.scale, y / s.scale);
            wpe_view_event(s.view(), e);
            wpe_event_unref(e);
        });
    }
    void key(const KeyEvent& event) override {
        onWeb([event](Shared& s) { s.key(event); });
    }
    std::optional<std::vector<uint8_t>> saveState() override {
        std::lock_guard lock(shared_->stateMutex);
        return shared_->session;
    }
    std::pair<int, int> scrollOffset() override {
        std::lock_guard lock(shared_->stateMutex);
        return shared_->scroll;
    }
    void restoreState(const std::vector<uint8_t>& session, std::pair<int, int> scroll) override {
        onWeb([session, scroll](Shared& s) { s.restore(session, scroll); });
    }
    void setJsBridge(const std::string& name) override {
        onWeb([name](Shared& s) { s.setBridge(name); });
    }
    void setConsoleCapture(bool capture) override {
        onWeb([capture](Shared& s) { s.setConsole(capture); });
    }
    void setIntercepting(bool intercepting) override {
        onWeb([intercepting](Shared& s) { s.intercepting = intercepting; });
    }
    void skipNextDecision() override {
        onWeb([](Shared& s) { s.skipNext = true; });
    }
    void focus(bool focused) override {
        onWeb([focused](Shared& s) {
            if (focused) wpe_view_focus_in(s.view());
            else wpe_view_focus_out(s.view());
        });
    }

private:
    // What the web thread and the UI thread share; the WebKit objects only on the web thread.
    struct Shared : std::enable_shared_from_this<Shared> {
        Events events;
        std::function<void(std::function<void()>)> post;
        std::atomic<bool> alive{true};
        WebKitWebView* web = nullptr;
        float scale = 1;
        int buttons = 0;  // the pointer's buttons held (bits: 1, 2, 4 for WPE's 1, 2, 3)
        std::function<void(WPEBuffer*)> onFrame;
        std::mutex frameMutex;
        std::vector<uint8_t> frame;  // premultiplied RGBA
        int frameWidth = 0, frameHeight = 0;
        WebKitUserScript* bridgeScript = nullptr;
        WebKitUserScript* consoleScript = nullptr;
        bool bridgeHandler = false, consoleHandler = false;
        bool intercepting = false;
        bool skipNext = false;  // a Modify's load: its response not asked
        std::set<std::string> redirects;
        // Its session (serialized as the page loads and the history changes) and the page's scroll,
        // for the UI thread to save at once.
        std::mutex stateMutex;
        std::optional<std::vector<uint8_t>> session;
        std::pair<int, int> scroll{0, 0};
        std::optional<std::pair<int, int>> scrollBack;  // a restored page's, once it has loaded  // the main frame's navigations that were redirects, until its response
        bool popupsHere = false;  // DesktopWebSettings.disablePopupWindows: a popup's page loads in the WebView itself

        WPEView* view() const { return webkit_web_view_get_wpe_view(web); }

        // Runs `f` on the UI thread while the engine is there.
        void toUi(std::function<void(Events&)> f) {
            auto self = shared_from_this();
            post([self, f] {
                if (self->alive) f(self->events);
            });
        }

        void create() {
            web = WEBKIT_WEB_VIEW(g_object_new(WEBKIT_TYPE_WEB_VIEW, "display", WebThread::get().display(), nullptr));
            auto* kview = KOMPOZ_WPE_VIEW(view());
            onFrame = [this](WPEBuffer* buffer) { copyFrame(buffer); };
            kview->onFrame = &onFrame;
            connectSignal(web, "load-changed", reinterpret_cast<GCallback>(+[](WebKitWebView* web, WebKitLoadEvent event, gpointer data) {
                auto* s = static_cast<Shared*>(data);
                if (event == WEBKIT_LOAD_COMMITTED) {
                    std::lock_guard lock(s->stateMutex);
                    s->scroll = {0, 0};  // (a new page, at its top)
                }
                if (event == WEBKIT_LOAD_FINISHED) {
                    s->keepSession();
                    if (auto back = std::exchange(s->scrollBack, std::nullopt)) {
                        std::string js = "window.scrollTo(" + std::to_string(back->first) + ", " + std::to_string(back->second) + ")";
                        webkit_web_view_evaluate_javascript(web, js.c_str(), -1, nullptr, nullptr, nullptr, nullptr, nullptr);
                    }
                }
                if (event == WEBKIT_LOAD_FINISHED) s->toUi([](Events& e) { if (e.loading) e.loading(LoadingState::Finished{}); });
                else {
                    float progress = float(webkit_web_view_get_estimated_load_progress(web));
                    s->toUi([progress](Events& e) { if (e.loading) e.loading(LoadingState::Loading{progress}); });
                }
            }), this);
            connectSignal(web, "notify::estimated-load-progress", reinterpret_cast<GCallback>(+[](WebKitWebView* web, GParamSpec*, gpointer data) {
                auto* s = static_cast<Shared*>(data);
                if (!webkit_web_view_is_loading(web)) return;
                float progress = float(webkit_web_view_get_estimated_load_progress(web));
                s->toUi([progress](Events& e) { if (e.loading) e.loading(LoadingState::Loading{progress}); });
            }), this);
            connectSignal(web, "notify::title", reinterpret_cast<GCallback>(+[](WebKitWebView* web, GParamSpec*, gpointer data) {
                const char* title = webkit_web_view_get_title(web);
                std::string t = title ? title : "";
                static_cast<Shared*>(data)->toUi([t](Events& e) { if (e.titleChanged) e.titleChanged(t); });
            }), this);
            connectSignal(web, "notify::uri", reinterpret_cast<GCallback>(+[](WebKitWebView* web, GParamSpec*, gpointer data) {
                const char* uri = webkit_web_view_get_uri(web);
                std::string u = uri ? uri : "";
                static_cast<Shared*>(data)->toUi([u](Events& e) { if (e.urlChanged) e.urlChanged(u); });
            }), this);
            connectSignal(web, "load-failed", reinterpret_cast<GCallback>(+[](WebKitWebView*, WebKitLoadEvent, char*, GError* error, gpointer data) -> gboolean {
                // (a load the interceptor stopped: no error of the page's)
                if (error && error->domain == WEBKIT_POLICY_ERROR && error->code == WEBKIT_POLICY_ERROR_FRAME_LOAD_INTERRUPTED_BY_POLICY_CHANGE) return FALSE;
                WebViewError e{error ? error->code : 0, error && error->message ? error->message : "", true};
                static_cast<Shared*>(data)->toUi([e](Events& ev) { if (ev.error) ev.error(e); });
                return FALSE;  // (WebKit shows its error page)
            }), this);
            connectSignal(web, "decide-policy",
                          reinterpret_cast<GCallback>(+[](WebKitWebView* web, WebKitPolicyDecision* decision, WebKitPolicyDecisionType type, gpointer data) -> gboolean {
                              return static_cast<Shared*>(data)->decide(web, decision, type);
                          }),
                          this);
            // The page's scroll, told as it changes (once a frame at most).
            WebKitUserContentManager* manager = webkit_web_view_get_user_content_manager(web);
            webkit_user_content_manager_register_script_message_handler(manager, "kompozScroll", nullptr);
            connectSignal(manager, "script-message-received::kompozScroll", reinterpret_cast<GCallback>(+[](WebKitUserContentManager*, JSCValue* value, gpointer data) {
                auto* s = static_cast<Shared*>(data);
                JSCValue* x = jsc_value_object_get_property(value, "x");
                JSCValue* y = jsc_value_object_get_property(value, "y");
                std::lock_guard lock(s->stateMutex);
                s->scroll = {jsc_value_to_int32(x), jsc_value_to_int32(y)};
                g_object_unref(x);
                g_object_unref(y);
            }), this);
            WebKitUserScript* scrollScript = webkit_user_script_new(R"((function () {
    var pending = false;
    window.addEventListener('scroll', function () {
        if (pending) return;
        pending = true;
        requestAnimationFrame(function () {
            pending = false;
            window.webkit.messageHandlers.kompozScroll.postMessage({ x: Math.round(window.scrollX), y: Math.round(window.scrollY) });
        });
    }, { passive: true });
})();)", WEBKIT_USER_CONTENT_INJECT_TOP_FRAME, WEBKIT_USER_SCRIPT_INJECT_AT_DOCUMENT_START, nullptr, nullptr);
            webkit_user_content_manager_add_script(manager, scrollScript);
            webkit_user_script_unref(scrollScript);
            connectSignal(webkit_web_view_get_back_forward_list(web), "changed",
                             reinterpret_cast<GCallback>(+[](WebKitBackForwardList*, WebKitBackForwardListItem*, GList*, gpointer data) {
                                 auto* s = static_cast<Shared*>(data);
                                 s->keepSession();
                                 bool back = webkit_web_view_can_go_back(s->web), forward = webkit_web_view_can_go_forward(s->web);
                                 s->toUi([back, forward](Events& e) { if (e.historyChanged) e.historyChanged(back, forward); });
                             }),
                             this);
        }
        void destroy() {
            if (!web) return;
            g_signal_handlers_disconnect_by_data(webkit_web_view_get_back_forward_list(web), this);
            g_signal_handlers_disconnect_by_data(web, this);
            g_signal_handlers_disconnect_by_data(webkit_web_view_get_user_content_manager(web), this);
            if (bridgeScript) webkit_user_script_unref(bridgeScript);
            if (consoleScript) webkit_user_script_unref(consoleScript);
            bridgeScript = consoleScript = nullptr;
            KOMPOZ_WPE_VIEW(view())->onFrame = nullptr;
            g_object_unref(web);
            web = nullptr;
        }

        // The SHM buffer's pixels (premultiplied BGRA) as premultiplied RGBA, for the UI.
        void copyFrame(WPEBuffer* buffer) {
            if (!WPE_IS_BUFFER_SHM(buffer)) return;
            auto* shm = WPE_BUFFER_SHM(buffer);
            gsize size = 0;
            const auto* p = static_cast<const uint8_t*>(g_bytes_get_data(wpe_buffer_shm_get_data(shm), &size));
            int w = wpe_buffer_get_width(buffer), h = wpe_buffer_get_height(buffer);
            guint stride = wpe_buffer_shm_get_stride(shm);
            if (!p || size < gsize(stride) * gsize(h)) return;
            {
                std::lock_guard lock(frameMutex);
                frame.resize(size_t(w) * size_t(h) * 4);
                for (int y = 0; y < h; ++y) {
                    const uint8_t* row = p + size_t(y) * stride;
                    uint8_t* out = frame.data() + size_t(y) * size_t(w) * 4;
                    for (int x = 0; x < w; ++x) {
                        out[x * 4 + 0] = row[x * 4 + 2];
                        out[x * 4 + 1] = row[x * 4 + 1];
                        out[x * 4 + 2] = row[x * 4 + 0];
                        out[x * 4 + 3] = row[x * 4 + 3];
                    }
                }
                frameWidth = w, frameHeight = h;
            }
            toUi([](Events& e) { if (e.frame) e.frame(); });
        }

        void load(const WebContent& content) {
            std::visit(
                [this](const auto& c) {
                    using C = std::decay_t<decltype(c)>;
                    if constexpr (std::is_same_v<C, WebContent::Url>) {
                        WebKitURIRequest* request = webkit_uri_request_new(c.url.c_str());
                        if (SoupMessageHeaders* headers = webkit_uri_request_get_http_headers(request))
                            for (const auto& [k, v] : c.additionalHttpHeaders) soup_message_headers_append(headers, k.c_str(), v.c_str());
                        webkit_web_view_load_request(web, request);
                        g_object_unref(request);
                    } else if constexpr (std::is_same_v<C, WebContent::Data>) {
                        GBytes* bytes = g_bytes_new(c.data.data(), c.data.size());
                        webkit_web_view_load_bytes(web, bytes, c.mimeType.value_or("text/html").c_str(), c.encoding.c_str(),
                                                   c.baseUrl ? c.baseUrl->c_str() : nullptr);
                        g_bytes_unref(bytes);
                    } else if constexpr (std::is_same_v<C, WebContent::File>) {
                        // (a path as it is, or the app's resource of the name)
                        std::string path = c.fileName;
                        if (!g_path_is_absolute(path.c_str())) {
                            char* cwd = g_get_current_dir();
                            char* full = g_build_filename(cwd, path.c_str(), nullptr);
                            path = full;
                            g_free(full), g_free(cwd);
                        }
                        char* uri = g_filename_to_uri(path.c_str(), nullptr, nullptr);
                        if (uri) webkit_web_view_load_uri(web, uri);
                        g_free(uri);
                    } else if constexpr (std::is_same_v<C, WebContent::Post>) {
                        // (WebKit's API has no request body: a form that posts it, as a browser would)
                        std::string body(c.postData.begin(), c.postData.end());
                        std::string html = "<html><body><form id=f method=post action=\"" + escape(c.url) + "\">";
                        for (const auto& field : split(body, '&')) {
                            auto eq = field.find('=');
                            std::string name = unescape(field.substr(0, eq)), value = eq == std::string::npos ? "" : unescape(field.substr(eq + 1));
                            html += "<input type=hidden name=\"" + escape(name) + "\" value=\"" + escape(value) + "\">";
                        }
                        html += "</form><script>document.getElementById('f').submit()</script></body></html>";
                        webkit_web_view_load_html(web, html.c_str(), nullptr);
                    }
                },
                content.kompoz_value);
        }

        static std::vector<std::string> split(const std::string& s, char sep) {
            std::vector<std::string> out;
            size_t start = 0;
            while (start <= s.size()) {
                size_t end = s.find(sep, start);
                if (end == std::string::npos) end = s.size();
                if (end > start) out.push_back(s.substr(start, end - start));
                start = end + 1;
            }
            return out;
        }
        static std::string escape(const std::string& s) {
            std::string out;
            for (char ch : s) {
                if (ch == '"') out += "&quot;";
                else if (ch == '&') out += "&amp;";
                else if (ch == '<') out += "&lt;";
                else out += ch;
            }
            return out;
        }
        static std::string unescape(const std::string& s) {
            std::string plus = s;
            for (char& ch : plus)
                if (ch == '+') ch = ' ';
            char* decoded = g_uri_unescape_string(plus.c_str(), nullptr);
            std::string out = decoded ? decoded : plus;
            g_free(decoded);
            return out;
        }

        void evaluate(const std::string& script, std::function<void(std::string)> callback) {
            struct Call {
                std::shared_ptr<Shared> self;
                std::function<void(std::string)> callback;
            };
            auto* call = new Call{shared_from_this(), std::move(callback)};
            webkit_web_view_evaluate_javascript(web, script.c_str(), -1, nullptr, nullptr, nullptr, [](GObject* source, GAsyncResult* result, gpointer data) {
                std::unique_ptr<Call> call(static_cast<Call*>(data));
                GError* error = nullptr;
                JSCValue* value = webkit_web_view_evaluate_javascript_finish(WEBKIT_WEB_VIEW(source), result, &error);
                std::string json;
                if (value) {
                    char* s = jsc_value_to_json(value, 0);
                    json = s ? s : "";
                    g_free(s);
                    g_object_unref(value);
                } else if (error) {
                    g_error_free(error);
                }
                if (call->callback) {
                    auto cb = call->callback;
                    call->self->toUi([cb, json](Events&) { cb(json); });
                }
            }, call);
        }

        void apply(const WebSettings& settings) {
            WebKitSettings* s = webkit_web_view_get_settings(web);
            webkit_settings_set_enable_javascript(s, settings.isJavaScriptEnabled);
            if (settings.customUserAgentString) webkit_settings_set_user_agent(s, settings.customUserAgentString->c_str());
            webkit_settings_set_allow_file_access_from_file_urls(s, settings.allowFileAccessFromFileURLs);
            webkit_settings_set_allow_universal_access_from_file_urls(s, settings.allowUniversalAccessFromFileURLs);
            webkit_web_view_set_zoom_level(web, settings.zoomLevel);
            WebKitColor color{settings.backgroundColor.red(), settings.backgroundColor.green(), settings.backgroundColor.blue(),
                              settings.backgroundColor.alpha()};
            webkit_web_view_set_background_color(web, &color);
            popupsHere = settings.desktopWebSettings.disablePopupWindows;
        }

        // A popup's navigation (WebKit opens none of its own here: in the WebView itself when popups
        // are disabled), and the interceptor's: asked of the main frame's page as its response comes
        // (WebKit's navigation decisions don't tell the main frame's from a subframe's before 2.56;
        // its response decisions do), whether it was a redirect told by the navigation before it.
        gboolean decide(WebKitWebView* web, WebKitPolicyDecision* decision, WebKitPolicyDecisionType type) {
            if (type == WEBKIT_POLICY_DECISION_TYPE_NEW_WINDOW_ACTION) {
                auto* action = webkit_navigation_policy_decision_get_navigation_action(WEBKIT_NAVIGATION_POLICY_DECISION(decision));
                const char* uri = webkit_uri_request_get_uri(webkit_navigation_action_get_request(action));
                if (popupsHere && uri && *uri) webkit_web_view_load_uri(web, uri);
                webkit_policy_decision_ignore(decision);
                return TRUE;
            }
            if (!intercepting) return FALSE;
            if (type == WEBKIT_POLICY_DECISION_TYPE_NAVIGATION_ACTION) {
                auto* action = webkit_navigation_policy_decision_get_navigation_action(WEBKIT_NAVIGATION_POLICY_DECISION(decision));
                const char* uri = webkit_uri_request_get_uri(webkit_navigation_action_get_request(action));
                if (webkit_navigation_action_is_redirect(action) && uri) redirects.insert(uri);
                return FALSE;
            }
            auto* response = WEBKIT_RESPONSE_POLICY_DECISION(decision);
            if (!webkit_response_policy_decision_is_main_frame_main_resource(response)) return FALSE;
            if (std::exchange(skipNext, false)) return FALSE;
            WebKitURIRequest* r = webkit_response_policy_decision_get_request(response);
            const char* uri = webkit_uri_request_get_uri(r);
            const char* method = webkit_uri_request_get_http_method(r);
            WebRequest request{.url = uri ? uri : "", .isForMainFrame = true, .isRedirect = redirects.erase(uri ? uri : "") > 0,
                               .method = method && *method ? method : "GET"};
            redirects.clear();
            if (SoupMessageHeaders* headers = webkit_uri_request_get_http_headers(r))
                soup_message_headers_foreach(headers, [](const char* name, const char* value, gpointer out) {
                    (*static_cast<std::map<std::string, std::string>*>(out))[name] = value;
                }, &request.headers);
            bool supported = webkit_response_policy_decision_is_mime_type_supported(response);
            g_object_ref(decision);
            auto self = shared_from_this();
            // (decided on the UI thread; the decision kept until then, WebKit's load waiting for it; let
            // go, as WebKit would: shown if it can be, else not)
            auto decided = [decision, supported](bool allow) {
                WebThread::get().run([decision, allow, supported] {
                    if (allow && supported) webkit_policy_decision_use(decision);
                    else webkit_policy_decision_ignore(decision);
                    g_object_unref(decision);
                });
            };
            post([self, request, decided] {
                if (self->alive && self->events.navigation) self->events.navigation(request, decided);
                else decided(true);
            });
            return TRUE;
        }

        // Its session as WebKit serializes it, kept for saving.
        void keepSession() {
            if (!webkit_web_view_get_uri(web)) return;
            WebKitWebViewSessionState* state = webkit_web_view_get_session_state(web);
            GBytes* bytes = webkit_web_view_session_state_serialize(state);
            gsize size = 0;
            const auto* p = static_cast<const uint8_t*>(g_bytes_get_data(bytes, &size));
            std::vector<uint8_t> copy(p, p + size);
            g_bytes_unref(bytes);
            webkit_web_view_session_state_unref(state);
            std::lock_guard lock(stateMutex);
            session = std::move(copy);
        }
        // A saved session shown again: its history, its page (loaded again), its scroll once loaded.
        void restore(const std::vector<uint8_t>& saved, std::pair<int, int> at) {
            GBytes* bytes = g_bytes_new(saved.data(), saved.size());
            WebKitWebViewSessionState* state = webkit_web_view_session_state_new(bytes);
            g_bytes_unref(bytes);
            if (!state) return;
            webkit_web_view_restore_session_state(web, state);
            webkit_web_view_session_state_unref(state);
            if (at != std::pair<int, int>{0, 0}) scrollBack = at;
            if (WebKitBackForwardListItem* item = webkit_back_forward_list_get_current_item(webkit_web_view_get_back_forward_list(web)))
                webkit_web_view_go_to_back_forward_list_item(web, item);
        }

        // The JS bridge: window[name] in every page (as compose-webview-multiplatform injects it),
        // its postMessage to the kompozJsBridge message handler.
        void setBridge(const std::string& name) {
            WebKitUserContentManager* manager = webkit_web_view_get_user_content_manager(web);
            if (bridgeScript) {
                webkit_user_content_manager_remove_script(manager, bridgeScript);
                webkit_user_script_unref(bridgeScript);
                bridgeScript = nullptr;
            }
            if (name.empty()) return;
            if (!std::exchange(bridgeHandler, true)) {
                webkit_user_content_manager_register_script_message_handler(manager, "kompozJsBridge", nullptr);
                connectSignal(manager, "script-message-received::kompozJsBridge",
                              reinterpret_cast<GCallback>(+[](WebKitUserContentManager*, JSCValue* value, gpointer data) {
                                  char* text = jsc_value_to_string(value);
                                  std::string t = text ? text : "";
                                  g_free(text);
                                  static_cast<Shared*>(data)->toUi([t](Events& e) { if (e.jsMessage) e.jsMessage(t); });
                              }),
                              this);
            }
            std::string quoted;
            json::quote(quoted, name);
            std::string js = "(function () { var name = " + quoted + R"(;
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
window[name].postMessage = function (message) { window.webkit.messageHandlers.kompozJsBridge.postMessage(message); };
})();)";
            bridgeScript = webkit_user_script_new(js.c_str(), WEBKIT_USER_CONTENT_INJECT_TOP_FRAME, WEBKIT_USER_SCRIPT_INJECT_AT_DOCUMENT_START, nullptr, nullptr);
            webkit_user_content_manager_add_script(manager, bridgeScript);
            webkit_web_view_evaluate_javascript(web, js.c_str(), -1, nullptr, nullptr, nullptr, nullptr, nullptr);  // (the page shown now too)
        }

        // The console: its log, info, warn, error and debug (and uncaught errors) to the kompozConsole
        // message handler, with where they were called.
        void setConsole(bool capture) {
            WebKitUserContentManager* manager = webkit_web_view_get_user_content_manager(web);
            if (consoleScript) {
                webkit_user_content_manager_remove_script(manager, consoleScript);
                webkit_user_script_unref(consoleScript);
                consoleScript = nullptr;
            }
            if (!capture) return;
            if (!std::exchange(consoleHandler, true)) {
                webkit_user_content_manager_register_script_message_handler(manager, "kompozConsole", nullptr);
                connectSignal(manager, "script-message-received::kompozConsole",
                              reinterpret_cast<GCallback>(+[](WebKitUserContentManager*, JSCValue* value, gpointer data) {
                                  char* text = jsc_value_to_string(value);
                                  std::string t = text ? text : "";
                                  g_free(text);
                                  std::string level, content;
                                  std::optional<std::string> source;
                                  int line = 0;
                                  try {
                                      json::Value v = json::parse(t);
                                      for (const auto& [key, item] : v.members) {
                                          if (key == "level") level = item.text;
                                          else if (key == "content") content = item.text;
                                          else if (key == "sourceId" && item.kind == json::Value::String) source = item.text;
                                          else if (key == "lineNumber" && item.kind == json::Value::Number) line = std::atoi(item.text.c_str());
                                      }
                                  } catch (const std::invalid_argument&) {
                                      return;
                                  }
                                  static_cast<Shared*>(data)->toUi([level, content, source, line](Events& e) {
                                      if (e.console) e.console(level, content, source, line);
                                  });
                              }),
                              this);
            }
            const char* js = R"((function () {
    if (window.__kompozConsole) return;
    window.__kompozConsole = true;
    function post(level, content, source, line) {
        try {
            window.webkit.messageHandlers.kompozConsole.postMessage(JSON.stringify({ level: level, content: content, sourceId: source, lineNumber: line }));
        } catch (e) {}
    }
    function text(a) {
        if (typeof a === 'string') return a;
        try { var s = JSON.stringify(a); return s === undefined ? String(a) : s; } catch (e) { return String(a); }
    }
    ['log', 'info', 'warn', 'error', 'debug'].forEach(function (level) {
        var original = console[level];
        console[level] = function () {
            var where = ((new Error()).stack || '').split('\n')[1] || '';
            var m = /([^@]*):(\d+):\d+$/.exec(where);
            post(level, Array.prototype.map.call(arguments, text).join(' '), m ? m[1] : null, m ? parseInt(m[2], 10) : 0);
            return original.apply(console, arguments);
        };
    });
    window.addEventListener('error', function (e) { post('error', 'Uncaught ' + e.message, e.filename || null, e.lineno || 0); });
})();)";
            consoleScript = webkit_user_script_new(js, WEBKIT_USER_CONTENT_INJECT_TOP_FRAME, WEBKIT_USER_SCRIPT_INJECT_AT_DOCUMENT_START, nullptr, nullptr);
            webkit_user_content_manager_add_script(manager, consoleScript);
            webkit_web_view_evaluate_javascript(web, js, -1, nullptr, nullptr, nullptr, nullptr, nullptr);
        }

        void pointer(PointerKind kind, float x, float y, int button, KeyModifiers modifiers, int clickCount) {
            WPEView* v = view();
            WPEEvent* e = nullptr;
            guint wpe = wpeButton(button);
            int bit = wpe == 1 ? 1 : wpe == 2 ? 2 : wpe == 3 ? 4 : 0;
            switch (kind) {
            case PointerKind::Press:
                // (WebKit doesn't take the first press of a view without the focus: it has it first)
                if (!wpe_view_get_has_focus(v)) wpe_view_focus_in(v);
                buttons |= bit;
                e = wpe_event_pointer_button_new(WPE_EVENT_POINTER_DOWN, v, WPE_INPUT_SOURCE_MOUSE, now(), modifiersOf(modifiers, buttons), wpe, x, y,
                                                 guint(std::max(1, clickCount)));
                break;
            case PointerKind::Release:
                buttons &= ~bit;
                // (a release has no press count)
                e = wpe_event_pointer_button_new(WPE_EVENT_POINTER_UP, v, WPE_INPUT_SOURCE_MOUSE, now(), modifiersOf(modifiers, buttons), wpe, x, y, 0);
                break;
            case PointerKind::Move:
                e = wpe_event_pointer_move_new(WPE_EVENT_POINTER_MOVE, v, WPE_INPUT_SOURCE_MOUSE, now(), modifiersOf(modifiers, buttons), x, y, 0, 0);
                break;
            case PointerKind::Enter:
                e = wpe_event_pointer_move_new(WPE_EVENT_POINTER_ENTER, v, WPE_INPUT_SOURCE_MOUSE, now(), modifiersOf(modifiers, buttons), x, y, 0, 0);
                break;
            case PointerKind::Leave:
                e = wpe_event_pointer_move_new(WPE_EVENT_POINTER_LEAVE, v, WPE_INPUT_SOURCE_MOUSE, now(), modifiersOf(modifiers, buttons), x, y, 0, 0);
                break;
            }
            if (!e) return;
            wpe_view_event(v, e);
            wpe_event_unref(e);
        }

        void sendKey(guint keyval, WPEModifiers modifiers) {
            WPEView* v = view();
            for (WPEEventType type : {WPE_EVENT_KEYBOARD_KEY_DOWN, WPE_EVENT_KEYBOARD_KEY_UP}) {
                WPEEvent* e = wpe_event_keyboard_new(type, v, WPE_INPUT_SOURCE_KEYBOARD, now(), modifiers, 0, keyval);
                wpe_view_event(v, e);
                wpe_event_unref(e);
            }
        }
        void key(const KeyEvent& event) {
            WPEModifiers mods = modifiersOf(event.modifiers);
            if (event.type == KeyEventType::Unknown) {  // typed text: each character a key
                for (guint32 c : codePoints(event.text)) sendKey(wpe_unicode_to_keyval(c), mods);
                return;
            }
            // Letters, digits and space type text (that comes as text) unless Ctrl or Alt is held.
            bool typing = (event.key >= Key::A && event.key <= Key::Z) || (event.key >= Key::Zero && event.key <= Key::Nine) ||
                          event.key == Key::Space || event.key == Key::Minus || event.key == Key::Equals || event.key == Key::Plus;
            if (typing && !event.modifiers.ctrl && !event.modifiers.alt) return;
            guint keyval = keyvalOf(event.key);
            if (!keyval) return;
            WPEView* v = view();
            WPEEvent* e = wpe_event_keyboard_new(event.type == KeyEventType::KeyUp ? WPE_EVENT_KEYBOARD_KEY_UP : WPE_EVENT_KEYBOARD_KEY_DOWN, v,
                                                 WPE_INPUT_SOURCE_KEYBOARD, now(), mods, 0, keyval);
            wpe_view_event(v, e);
            wpe_event_unref(e);
        }
    };

    // Runs `f` on the web thread with the shared part (once WebKit's view is made).
    void onWeb(std::function<void(Shared&)> f) {
        auto shared = shared_;
        WebThread::get().run([shared, f] {
            if (shared->web) f(*shared);
        });
    }

    std::shared_ptr<Shared> shared_;
};

// The WebViews' cookies: WebKit's default network session's (WebKitCookieManager), on the web thread.
class WpeCookieStore final : public WebCookieStore {
public:
    void set(const std::string& url, const Cookie& cookie, std::function<void()> done) override {
        WebThread::get().run([url, cookie, done] {
            // (a cookie without a domain or path: the URL's host, the whole site; seconds since the epoch)
            std::string domain = cookie.domain.value_or(hostOf(url));
            int maxAge = cookie.isSessionOnly || (!cookie.expiresDate && !cookie.maxAge) ? -1 : cookie.maxAge ? int(*cookie.maxAge) : -1;
            SoupCookie* c = soup_cookie_new(cookie.name.c_str(), cookie.value.c_str(), domain.c_str(), cookie.path.value_or("/").c_str(), maxAge);
            if (cookie.expiresDate && !cookie.isSessionOnly && !cookie.maxAge) {
                GDateTime* at = g_date_time_new_from_unix_utc(*cookie.expiresDate);
                soup_cookie_set_expires(c, at);
                g_date_time_unref(at);
            }
            if (cookie.isSecure) soup_cookie_set_secure(c, *cookie.isSecure);
            if (cookie.isHttpOnly) soup_cookie_set_http_only(c, *cookie.isHttpOnly);
            if (cookie.sameSite)
                soup_cookie_set_same_site_policy(c, *cookie.sameSite == Cookie::HTTPCookieSameSitePolicy::NONE  ? SOUP_SAME_SITE_POLICY_NONE
                                                    : *cookie.sameSite == Cookie::HTTPCookieSameSitePolicy::LAX ? SOUP_SAME_SITE_POLICY_LAX
                                                                                                                : SOUP_SAME_SITE_POLICY_STRICT);
            webkit_cookie_manager_add_cookie(manager(), c, nullptr, [](GObject* source, GAsyncResult* result, gpointer data) {
                webkit_cookie_manager_add_cookie_finish(WEBKIT_COOKIE_MANAGER(source), result, nullptr);
                finish(data);
            }, new std::function<void()>(done));
            soup_cookie_free(c);
        });
    }
    void get(const std::string& url, std::function<void(std::vector<Cookie>)> done) override {
        WebThread::get().run([url, done] {
            webkit_cookie_manager_get_cookies(manager(), url.c_str(), nullptr, [](GObject* source, GAsyncResult* result, gpointer data) {
                GList* list = webkit_cookie_manager_get_cookies_finish(WEBKIT_COOKIE_MANAGER(source), result, nullptr);
                std::vector<Cookie> cookies;
                for (GList* l = list; l; l = l->next) cookies.push_back(cookieOf(static_cast<SoupCookie*>(l->data)));
                g_list_free_full(list, reinterpret_cast<GDestroyNotify>(soup_cookie_free));
                auto* call = static_cast<std::function<void(std::vector<Cookie>)>*>(data);
                runOnUiThread([call = std::move(*call), cookies = std::move(cookies)] { call(cookies); });
                delete call;
            }, new std::function<void(std::vector<Cookie>)>(done));
        });
    }
    void removeAll(std::function<void()> done) override {
        WebThread::get().run([done] {
            WebKitWebsiteDataManager* data = webkit_network_session_get_website_data_manager(webkit_network_session_get_default());
            webkit_website_data_manager_clear(data, WEBKIT_WEBSITE_DATA_COOKIES, 0, nullptr, [](GObject* source, GAsyncResult* result, gpointer call) {
                webkit_website_data_manager_clear_finish(WEBKIT_WEBSITE_DATA_MANAGER(source), result, nullptr);
                finish(call);
            }, new std::function<void()>(done));
        });
    }
    void remove(const std::string& url, std::function<void()> done) override {
        // (the URL's cookies, each deleted; done when the last is)
        WebThread::get().run([url, done] {
            webkit_cookie_manager_get_cookies(manager(), url.c_str(), nullptr, [](GObject* source, GAsyncResult* result, gpointer data) {
                GList* list = webkit_cookie_manager_get_cookies_finish(WEBKIT_COOKIE_MANAGER(source), result, nullptr);
                auto* call = static_cast<std::function<void()>*>(data);
                auto left = std::make_shared<std::pair<int, std::function<void()>>>(int(g_list_length(list)), std::move(*call));
                delete call;
                if (left->first == 0) runOnUiThread(left->second);
                for (GList* l = list; l; l = l->next) {
                    webkit_cookie_manager_delete_cookie(WEBKIT_COOKIE_MANAGER(source), static_cast<SoupCookie*>(l->data), nullptr,
                                                        [](GObject* source, GAsyncResult* result, gpointer data) {
                                                            webkit_cookie_manager_delete_cookie_finish(WEBKIT_COOKIE_MANAGER(source), result, nullptr);
                                                            auto* left = static_cast<std::shared_ptr<std::pair<int, std::function<void()>>>*>(data);
                                                            if (--(*left)->first == 0) runOnUiThread((*left)->second);
                                                            delete left;
                                                        },
                                                        new std::shared_ptr<std::pair<int, std::function<void()>>>(left));
                }
                g_list_free_full(list, reinterpret_cast<GDestroyNotify>(soup_cookie_free));
            }, new std::function<void()>(done));
        });
    }

private:
    static WebKitCookieManager* manager() { return webkit_network_session_get_cookie_manager(webkit_network_session_get_default()); }
    static void finish(gpointer data) {
        auto* call = static_cast<std::function<void()>*>(data);
        runOnUiThread(std::move(*call));
        delete call;
    }
    static std::string hostOf(const std::string& url) {
        GUri* uri = g_uri_parse(url.c_str(), G_URI_FLAGS_NONE, nullptr);
        std::string host = uri && g_uri_get_host(uri) ? g_uri_get_host(uri) : "";
        if (uri) g_uri_unref(uri);
        return host;
    }
    static Cookie cookieOf(SoupCookie* c) {
        Cookie cookie{.name = soup_cookie_get_name(c), .value = soup_cookie_get_value(c)};
        if (const char* d = soup_cookie_get_domain(c)) cookie.domain = d;
        if (const char* p = soup_cookie_get_path(c)) cookie.path = p;
        if (GDateTime* at = soup_cookie_get_expires(c)) cookie.expiresDate = g_date_time_to_unix(at);
        cookie.isSessionOnly = !cookie.expiresDate;
        switch (soup_cookie_get_same_site_policy(c)) {
        case SOUP_SAME_SITE_POLICY_NONE: cookie.sameSite = Cookie::HTTPCookieSameSitePolicy::NONE; break;
        case SOUP_SAME_SITE_POLICY_LAX: cookie.sameSite = Cookie::HTTPCookieSameSitePolicy::LAX; break;
        case SOUP_SAME_SITE_POLICY_STRICT: cookie.sameSite = Cookie::HTTPCookieSameSitePolicy::STRICT; break;
        }
        cookie.isSecure = bool(soup_cookie_get_secure(c));
        cookie.isHttpOnly = bool(soup_cookie_get_http_only(c));
        return cookie;
    }
};

} // namespace

} // namespace kompoz::detail

namespace kompoz::platform {
// Linux's WebView engine, set as the platform starts.
void useWpeWebEngine() {
    detail::setWebEngineFactory([](detail::WebEngine::Events events, std::function<void(std::function<void()>)> post) -> std::unique_ptr<detail::WebEngine> {
        return std::make_unique<detail::WpeEngine>(std::move(events), std::move(post));
    });
    detail::setWebCookieStore(std::make_shared<detail::WpeCookieStore>());
}
} // namespace kompoz::platform
