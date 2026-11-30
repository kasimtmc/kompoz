// WebView's engine on Windows: Microsoft Edge WebView2 through its composition controller (visual
// hosting: its pages in a visual of Windows.UI.Composition, no window of their own shown), that
// visual captured with Windows.Graphics.Capture (GraphicsCaptureItem::CreateFromVisual) into the
// image Kompoz draws. The mouse is sent to it (SendMouseInput, at the image's place); the keyboard
// and the input method are its own window's under the app's, which takes the focus as the page is
// clicked or focused (MoveFocus) and gives it back as Kompoz's focus leaves. WebView2's loader is
// loaded as a WebView is first made (WebView2Loader.dll beside the program).

// (MinGW-w64's WinRT headers define IReference<BYTE> and IReference<boolean>, one type: not the first)
#define ____FIReference_1_BYTE_INTERFACE_DEFINED__
#include "webview2.hpp"

#include "kompoz/webview.hpp"

#include <d3d11.h>
#include <dispatcherqueue.h>
#include <dxgi.h>
#include <roapi.h>
#include <shlwapi.h>
#include <windows.graphics.capture.h>
#include <windows.graphics.directx.direct3d11.h>
#include <windows.ui.composition.h>
#include <winstring.h>
#include <wrl/client.h>

#include <WebView2.h>
#undef STRICT  // (windows.h's: here Cookie's)

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <variant>
#include <vector>

#if __has_include(<windows.graphics.directx.direct3d11.interop.h>)
#include <windows.graphics.directx.direct3d11.interop.h>
using Windows::Graphics::DirectX::Direct3D11::IDirect3DDxgiInterfaceAccess;
#else  // (MinGW-w64 has no header for these: as the Windows SDK's declares them)
extern "C" HRESULT WINAPI CreateDirect3D11DeviceFromDXGIDevice(IDXGIDevice* dxgiDevice, IInspectable** graphicsDevice);
struct IDirect3DDxgiInterfaceAccess : IUnknown {
    virtual HRESULT STDMETHODCALLTYPE GetInterface(REFIID iid, void** p) = 0;
};
#endif

namespace kompoz::webview2 {
namespace {

using Microsoft::WRL::ComPtr;
using detail::WebEngine;
namespace Capture = ABI::Windows::Graphics::Capture;
namespace Composition = ABI::Windows::UI::Composition;
namespace D3D = ABI::Windows::Graphics::DirectX::Direct3D11;

const IID kDxgiInterfaceAccess = {0xa9b3d012, 0x3df2, 0x4ee3, {0xb8, 0xd1, 0x86, 0x95, 0xf4, 0x57, 0xd3, 0xc1}};

std::wstring wide(const std::string& s) {
    if (s.empty()) return {};
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), nullptr, 0);
    std::wstring out(size_t(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), out.data(), n);
    return out;
}
std::string narrow(const wchar_t* s) {
    if (!s || !*s) return {};
    int n = WideCharToMultiByte(CP_UTF8, 0, s, -1, nullptr, 0, nullptr, nullptr);
    std::string out(size_t(std::max(0, n - 1)), '\0');
    WideCharToMultiByte(CP_UTF8, 0, s, -1, out.data(), n, nullptr, nullptr);
    return out;
}
// A string WebView2 gives (CoTaskMemAlloc'd), freed when it goes.
struct CoString {
    LPWSTR p = nullptr;
    CoString() = default;
    CoString(const CoString&) = delete;
    CoString& operator=(const CoString&) = delete;
    ~CoString() { CoTaskMemFree(p); }
    LPWSTR* out() { return &p; }
    std::string str() const { return narrow(p); }
};
struct HString {
    HSTRING h = nullptr;
    explicit HString(const wchar_t* s) { WindowsCreateString(s, UINT32(wcslen(s)), &h); }
    HString(const HString&) = delete;
    HString& operator=(const HString&) = delete;
    ~HString() { WindowsDeleteString(h); }
};

// A COM object calling a function: the handlers WebView2 and WinRT are given (I's Invoke).
template <class M>
struct InvokeOf;
template <class C, class... A>
struct InvokeOf<HRESULT (STDMETHODCALLTYPE C::*)(A...)> {
    template <class I, class F>
    struct Object final : I {
        IID iid;
        F f;
        std::atomic<ULONG> refs{1};
        Object(const IID& id, F fn) : iid(id), f(std::move(fn)) {}
        HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void** out) override {
            if (IsEqualIID(id, IID_IUnknown) || IsEqualIID(id, iid)) {
                *out = static_cast<I*>(this);
                AddRef();
                return S_OK;
            }
            *out = nullptr;
            return E_NOINTERFACE;
        }
        ULONG STDMETHODCALLTYPE AddRef() override { return ++refs; }
        ULONG STDMETHODCALLTYPE Release() override {
            ULONG left = --refs;
            if (!left) delete this;
            return left;
        }
        HRESULT STDMETHODCALLTYPE Invoke(A... a) override { return f(a...); }
    };
};
template <class I, class F>
ComPtr<I> handler(const IID& iid, F f) {
    ComPtr<I> h;
    h.Attach(new typename InvokeOf<decltype(&I::Invoke)>::template Object<I, F>(iid, std::move(f)));
    return h;
}
#define KOMPOZ_HANDLER(I, ...) handler<I>(IID_##I, __VA_ARGS__)

// One of WebView2's interfaces of an object (by its IID: MinGW-w64 has no __uuidof of them for ComPtr::As).
template <class T>
HRESULT as(IUnknown* from, const IID& iid, ComPtr<T>& to) {
    return from->QueryInterface(iid, reinterpret_cast<void**>(to.ReleaseAndGetAddressOf()));
}
#define KOMPOZ_AS(from, I, to) as((from).Get(), IID_##I, to)

// ---- The process's WebView2: its loader and environment, the compositor and the capture ----

using CreateEnvironmentFn = HRESULT(STDAPICALLTYPE*)(PCWSTR, PCWSTR, ICoreWebView2EnvironmentOptions*,
                                                    ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler*);
using VersionFn = HRESULT(STDAPICALLTYPE*)(PCWSTR, LPWSTR*);

struct Runtime {
    CreateEnvironmentFn createEnvironment = nullptr;
    HWND window = nullptr;  // the window being composed
    // The environment, made once (what waits for it is given it, or nullptr when it can't be made).
    ComPtr<ICoreWebView2Environment3> environment;
    bool starting = false, failed = false;
    std::vector<std::function<void(ICoreWebView2Environment3*)>> waiting;
    // What draws the pages into images: a compositor (on this thread's DispatcherQueue) and Direct3D.
    bool graphicsTried = false;
    ComPtr<ABI::Windows::System::IDispatcherQueueController> dispatcher;
    ComPtr<Composition::ICompositor> compositor;
    ComPtr<ID3D11Device> d3d;
    ComPtr<ID3D11DeviceContext> context;
    ComPtr<D3D::IDirect3DDevice> device;
    ComPtr<Capture::IGraphicsCaptureItemStatics> items;
    ComPtr<Capture::IDirect3D11CaptureFramePoolStatics> pools;

    void withEnvironment(std::function<void(ICoreWebView2Environment3*)> then) {
        if (environment || failed) return then(environment.Get());
        waiting.push_back(std::move(then));
        if (std::exchange(starting, true)) return;
        // Its data (cookies, caches) in the user's local app data, in a folder named for the program.
        wchar_t exe[MAX_PATH] = {};
        GetModuleFileNameW(nullptr, exe, MAX_PATH);
        std::wstring name = PathFindFileNameW(exe);
        if (auto dot = name.rfind(L'.'); dot != std::wstring::npos) name.resize(dot);
        wchar_t local[MAX_PATH] = {};
        std::wstring folder;
        if (GetEnvironmentVariableW(L"LOCALAPPDATA", local, MAX_PATH)) folder = std::wstring(local) + L"\\" + name + L"\\WebView2";
        HRESULT hr = createEnvironment(nullptr, folder.empty() ? nullptr : folder.c_str(), nullptr,
                                       KOMPOZ_HANDLER(ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler,
                                                      [this](HRESULT result, ICoreWebView2Environment* made) -> HRESULT {
                                                          if (SUCCEEDED(result) && made) made->QueryInterface(IID_ICoreWebView2Environment3, &environment);
                                                          ready();
                                                          return S_OK;
                                                      })
                                           .Get());
        if (FAILED(hr)) ready();
    }
    void ready() {
        failed = !environment;
        starting = false;
        for (auto& then : std::exchange(waiting, {})) then(environment.Get());
    }

    bool graphics() {
        if (std::exchange(graphicsTried, true)) return compositor && device && items && pools;
        // (the compositor needs a DispatcherQueue on its thread: this one's, unless it has one)
        ComPtr<ABI::Windows::System::IDispatcherQueueStatics> queues;
        ComPtr<ABI::Windows::System::IDispatcherQueue> queue;
        if (SUCCEEDED(RoGetActivationFactory(HString(L"Windows.System.DispatcherQueue").h, __uuidof(ABI::Windows::System::IDispatcherQueueStatics), &queues)))
            queues->GetForCurrentThread(&queue);
        if (!queue) {
            DispatcherQueueOptions options{sizeof options, DQTYPE_THREAD_CURRENT, DQTAT_COM_STA};
            PDISPATCHERQUEUECONTROLLER controller = nullptr;
            if (FAILED(CreateDispatcherQueueController(options, &controller))) return false;
            dispatcher.Attach(reinterpret_cast<ABI::Windows::System::IDispatcherQueueController*>(controller));
        }
        ComPtr<IInspectable> made;
        if (FAILED(RoActivateInstance(HString(L"Windows.UI.Composition.Compositor").h, &made)) || FAILED(made.As(&compositor))) return false;
        UINT flags = D3D11_CREATE_DEVICE_BGRA_SUPPORT;
        if (FAILED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, flags, nullptr, 0, D3D11_SDK_VERSION, &d3d, nullptr, &context)) &&
            FAILED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, flags, nullptr, 0, D3D11_SDK_VERSION, &d3d, nullptr, &context)))
            return false;
        ComPtr<IDXGIDevice> dxgi;
        ComPtr<IInspectable> wrapped;
        if (FAILED(d3d.As(&dxgi)) || FAILED(CreateDirect3D11DeviceFromDXGIDevice(dxgi.Get(), &wrapped)) || FAILED(wrapped.As(&device))) return false;
        ComPtr<Capture::IGraphicsCaptureSessionStatics> sessions;
        boolean supported = false;
        if (FAILED(RoGetActivationFactory(HString(L"Windows.Graphics.Capture.GraphicsCaptureSession").h, __uuidof(Capture::IGraphicsCaptureSessionStatics), &sessions)) ||
            FAILED(sessions->IsSupported(&supported)) || !supported)
            return false;
        if (FAILED(RoGetActivationFactory(HString(L"Windows.Graphics.Capture.GraphicsCaptureItem").h, __uuidof(Capture::IGraphicsCaptureItemStatics), &items)) ||
            FAILED(RoGetActivationFactory(HString(L"Windows.Graphics.Capture.Direct3D11CaptureFramePool").h, __uuidof(Capture::IDirect3D11CaptureFramePoolStatics), &pools)))
            return false;
        return true;
    }
};
Runtime& runtime() {
    static Runtime r;
    return r;
}

double unixNow() {
    return std::chrono::duration<double>(std::chrono::system_clock::now().time_since_epoch()).count();
}

// The host of a URL ("https://a.example:8080/x" → "a.example").
std::string hostOf(const std::string& url) {
    size_t start = url.find("://");
    start = start == std::string::npos ? 0 : start + 3;
    size_t end = url.find_first_of(":/?#", start);
    return url.substr(start, end == std::string::npos ? std::string::npos : end - start);
}

// ---- One WebView's page ----

class WebView2Engine final : public WebEngine {
public:
    WebView2Engine(HWND parent, Events events) : parent_(parent), events_(std::move(events)) {
        std::weak_ptr<bool> alive = alive_;
        runtime().withEnvironment([this, alive](ICoreWebView2Environment3* environment) {
            if (alive.expired()) return;
            if (!environment || !runtime().graphics()) return unavailable();
            HRESULT hr = environment->CreateCoreWebView2CompositionController(
                parent_, KOMPOZ_HANDLER(ICoreWebView2CreateCoreWebView2CompositionControllerCompletedHandler,
                                        [this, alive](HRESULT result, ICoreWebView2CompositionController* made) -> HRESULT {
                                            if (alive.expired()) {
                                                ComPtr<ICoreWebView2Controller> c;
                                                if (made && SUCCEEDED(made->QueryInterface(IID_ICoreWebView2Controller, &c))) c->Close();
                                                return S_OK;
                                            }
                                            if (FAILED(result) || !made) return unavailable(), S_OK;
                                            created(made);
                                            return S_OK;
                                        })
                             .Get());
            if (FAILED(hr)) unavailable();
        });
    }
    ~WebView2Engine() override {
        alive_.reset();
        if (pool_) pool_->remove_FrameArrived(frameToken_);
        if (session_) {
            ComPtr<ABI::Windows::Foundation::IClosable> closable;
            if (SUCCEEDED(session_.As(&closable))) closable->Close();
        }
        if (pool_) {
            ComPtr<ABI::Windows::Foundation::IClosable> closable;
            if (SUCCEEDED(pool_.As(&closable))) closable->Close();
        }
        if (giveFocusBack()) SetFocus(parent_);
        if (controller_) controller_->Close();
    }

    void resize(int width, int height, float scale) override {
        width_ = std::max(1, width), height_ = std::max(1, height), scale_ = scale;
        whenReady([this] { layout(); });
    }
    void place(float x, float y) override {
        x_ = int(std::lround(x)), y_ = int(std::lround(y));
        whenReady([this] { layout(); });
    }
    void load(const WebContent& content) override {
        whenReady([this, content] { show(content); });
    }
    void goBack() override {
        whenReady([this] { own(), web_->GoBack(); });
    }
    void goForward() override {
        whenReady([this] { own(), web_->GoForward(); });
    }
    void reload() override {
        whenReady([this] { own(), web_->Reload(); });
    }
    void stopLoading() override {
        whenReady([this] { web_->Stop(); });
    }
    void evaluateJavaScript(const std::string& script, std::function<void(std::string)> callback) override {
        whenReady([this, script, callback] {
            std::weak_ptr<bool> alive = alive_;
            web_->ExecuteScript(wide(script).c_str(), KOMPOZ_HANDLER(ICoreWebView2ExecuteScriptCompletedHandler, [alive, callback](HRESULT, LPCWSTR json) -> HRESULT {
                                    if (!alive.expired() && callback) callback(narrow(json));
                                    return S_OK;
                                }).Get());
        });
    }
    void applySettings(const WebSettings& settings) override {
        whenReady([this, settings] { apply(settings); });
    }
    bool lastFrame(std::vector<uint8_t>& rgba, int& width, int& height) override {
        if (frame_.empty()) return false;
        rgba = frame_;
        width = frameWidth_, height = frameHeight_;
        return true;
    }
    void pointer(PointerKind kind, float x, float y, int button, KeyModifiers modifiers, int clickCount) override {
        whenReady([this, kind, x, y, button, modifiers, clickCount] {
            int bit = button == 2 ? MK_RBUTTON : button == 3 ? MK_MBUTTON : button == 4 ? MK_XBUTTON1 : button == 5 ? MK_XBUTTON2 : MK_LBUTTON;
            if (kind == PointerKind::Press) buttons_ |= bit;
            if (kind == PointerKind::Release) buttons_ &= ~bit;
            COREWEBVIEW2_MOUSE_EVENT_KIND what = COREWEBVIEW2_MOUSE_EVENT_KIND_MOVE;
            UINT32 data = 0;
            bool twice = kind == PointerKind::Press && clickCount == 2;
            switch (kind) {
            case PointerKind::Press:
            case PointerKind::Release: {
                bool down = kind == PointerKind::Press;
                switch (bit) {
                case MK_RBUTTON:
                    what = twice ? COREWEBVIEW2_MOUSE_EVENT_KIND_RIGHT_BUTTON_DOUBLE_CLICK
                                 : down ? COREWEBVIEW2_MOUSE_EVENT_KIND_RIGHT_BUTTON_DOWN : COREWEBVIEW2_MOUSE_EVENT_KIND_RIGHT_BUTTON_UP;
                    break;
                case MK_MBUTTON:
                    what = twice ? COREWEBVIEW2_MOUSE_EVENT_KIND_MIDDLE_BUTTON_DOUBLE_CLICK
                                 : down ? COREWEBVIEW2_MOUSE_EVENT_KIND_MIDDLE_BUTTON_DOWN : COREWEBVIEW2_MOUSE_EVENT_KIND_MIDDLE_BUTTON_UP;
                    break;
                case MK_XBUTTON1:
                case MK_XBUTTON2:
                    what = twice ? COREWEBVIEW2_MOUSE_EVENT_KIND_X_BUTTON_DOUBLE_CLICK
                                 : down ? COREWEBVIEW2_MOUSE_EVENT_KIND_X_BUTTON_DOWN : COREWEBVIEW2_MOUSE_EVENT_KIND_X_BUTTON_UP;
                    data = bit == MK_XBUTTON1 ? XBUTTON1 : XBUTTON2;
                    break;
                default:
                    what = twice ? COREWEBVIEW2_MOUSE_EVENT_KIND_LEFT_BUTTON_DOUBLE_CLICK
                                 : down ? COREWEBVIEW2_MOUSE_EVENT_KIND_LEFT_BUTTON_DOWN : COREWEBVIEW2_MOUSE_EVENT_KIND_LEFT_BUTTON_UP;
                    break;
                }
                break;
            }
            case PointerKind::Leave: what = COREWEBVIEW2_MOUSE_EVENT_KIND_LEAVE; break;
            default: break;
            }
            POINT at{LONG(std::lround(x)), LONG(std::lround(y))};
            composition_->SendMouseInput(what, keys(modifiers), data, kind == PointerKind::Leave ? POINT{} : at);
            // (the keyboard the page's as it is clicked: the app's window took it with the press)
            if (kind == PointerKind::Press) controller_->MoveFocus(COREWEBVIEW2_MOVE_FOCUS_REASON_PROGRAMMATIC);
        });
    }
    void scroll(float x, float y, float dx, float dy, KeyModifiers modifiers) override {
        whenReady([this, x, y, dx, dy, modifiers] {
            // (wheel notches, down and right positive here; Windows' wheel: up positive, WHEEL_DELTA a notch)
            POINT at{LONG(std::lround(x)), LONG(std::lround(y))};
            if (dy != 0)
                composition_->SendMouseInput(COREWEBVIEW2_MOUSE_EVENT_KIND_WHEEL, keys(modifiers), UINT32(INT32(std::lround(-dy * WHEEL_DELTA))), at);
            if (dx != 0)
                composition_->SendMouseInput(COREWEBVIEW2_MOUSE_EVENT_KIND_HORIZONTAL_WHEEL, keys(modifiers), UINT32(INT32(std::lround(dx * WHEEL_DELTA))), at);
        });
    }
    // (the keys go to WebView2's own window, which has the focus while the page has it)
    void key(const KeyEvent&) override {}
    void focus(bool focused) override {
        if (focused) whenReady([this] { controller_->MoveFocus(COREWEBVIEW2_MOVE_FOCUS_REASON_PROGRAMMATIC); });
        else if (giveFocusBack()) SetFocus(parent_);
    }
    void setJsBridge(const std::string& name) override {
        whenReady([this, name] {
            replaceScript(bridgeScript_, name.empty() ? std::string() : detail::jsBridgeScript(name, post("bridge")));
        });
    }
    void setConsoleCapture(bool capture) override {
        whenReady([this, capture] { replaceScript(consoleScript_, capture ? detail::consoleScript(post("console")) : std::string()); });
    }
    void setIntercepting(bool intercepting) override { intercepting_ = intercepting; }
    void skipNextDecision() override { ownLoads_++; }
    // (WebView2 gives no session to keep: the page's address, shown again with its scroll)
    std::optional<std::vector<uint8_t>> saveState() override {
        if (url_.empty()) return std::nullopt;
        return std::vector<uint8_t>(url_.begin(), url_.end());
    }
    std::pair<int, int> scrollOffset() override { return scroll_; }
    void restoreState(const std::vector<uint8_t>& session, std::pair<int, int> scroll) override {
        std::string url(session.begin(), session.end());
        if (url.empty()) return;
        whenReady([this, url, scroll] {
            scrollBack_ = scroll;
            show(WebContent::Url{url, {}});
        });
    }

private:
    HWND parent_;
    Events events_;
    std::shared_ptr<bool> alive_ = std::make_shared<bool>(true);
    bool ready_ = false, failed_ = false;
    std::vector<std::function<void()>> waiting_;
    ComPtr<ICoreWebView2CompositionController> composition_;
    ComPtr<ICoreWebView2Controller> controller_;
    ComPtr<ICoreWebView2> web_;
    ComPtr<Composition::IVisual> root_, content_;
    ComPtr<Capture::IGraphicsCaptureItem> item_;
    ComPtr<Capture::IDirect3D11CaptureFramePool> pool_;
    ComPtr<Capture::IGraphicsCaptureSession> session_;
    ComPtr<ID3D11Texture2D> staging_;
    EventRegistrationToken frameToken_{};
    ABI::Windows::Graphics::SizeInt32 poolSize_{};
    int width_ = 1, height_ = 1, x_ = 0, y_ = 0, buttons_ = 0;
    float scale_ = 1;
    std::vector<uint8_t> frame_;
    int frameWidth_ = 0, frameHeight_ = 0;
    bool intercepting_ = false, popupsHere_ = false;
    int ownLoads_ = 0;  // navigations of its own coming (loads, history): not asked of the interceptor
    std::wstring bridgeScript_, consoleScript_;  // (the ids of the scripts added for every document)
    std::string url_;
    std::pair<int, int> scroll_{0, 0};
    std::optional<std::pair<int, int>> scrollBack_;
    // HTML given with a base URL: the response to that URL's request (navigated to), once.
    std::optional<std::pair<std::wstring, std::string>> data_;
    std::string dataType_;

    void whenReady(std::function<void()> f) {
        if (ready_) f();
        else if (!failed_) waiting_.push_back(std::move(f));
    }
    void unavailable() {
        failed_ = true;
        waiting_.clear();
        if (events_.error) events_.error(WebViewError{-1, "WebView2 can't show pages here (no capture of visuals)", true});
    }
    void own() { ownLoads_++; }
    bool giveFocusBack() const {
        HWND focused = GetFocus();
        return focused && focused != parent_ && IsChild(parent_, focused);
    }
    static COREWEBVIEW2_MOUSE_EVENT_VIRTUAL_KEYS keys(KeyModifiers m) {
        int k = COREWEBVIEW2_MOUSE_EVENT_VIRTUAL_KEYS_NONE;
        if (m.ctrl) k |= COREWEBVIEW2_MOUSE_EVENT_VIRTUAL_KEYS_CONTROL;
        if (m.shift) k |= COREWEBVIEW2_MOUSE_EVENT_VIRTUAL_KEYS_SHIFT;
        return COREWEBVIEW2_MOUSE_EVENT_VIRTUAL_KEYS(k);
    }
    // A script's postMessage of what it tells, tagged with what it is.
    static std::string post(const char* kind) {
        return std::string("function (message) { window.chrome.webview.postMessage({ kompoz: '") + kind + "', message: message }); }";
    }

    void created(ICoreWebView2CompositionController* made) {
        composition_ = made;
        if (FAILED(made->QueryInterface(IID_ICoreWebView2Controller, &controller_)) || FAILED(controller_->get_CoreWebView2(&web_))) return unavailable();
        Runtime& r = runtime();
        // Its visual: one Kompoz captures, holding the one WebView2 draws into.
        ComPtr<Composition::IContainerVisual> root, content;
        if (FAILED(r.compositor->CreateContainerVisual(&root)) || FAILED(r.compositor->CreateContainerVisual(&content)) || FAILED(root.As(&root_)) ||
            FAILED(content.As(&content_)))
            return unavailable();
        ComPtr<Composition::IVisualCollection> children;
        root->get_Children(&children);
        children->InsertAtTop(content_.Get());
        composition_->put_RootVisualTarget(content_.Get());
        controller_->put_IsVisible(TRUE);
        ComPtr<ICoreWebView2Controller3> c3;
        if (SUCCEEDED(KOMPOZ_AS(controller_, ICoreWebView2Controller3, c3))) {
            c3->put_ShouldDetectMonitorScaleChanges(FALSE);  // (Kompoz's scale)
            c3->put_BoundsMode(COREWEBVIEW2_BOUNDS_MODE_USE_RAW_PIXELS);
        }
        if (FAILED(r.items->CreateFromVisual(root_.Get(), &item_))) return unavailable();
        listen();
        ready_ = true;
        layout();
        for (auto& f : std::exchange(waiting_, {})) f();
    }

    // Where and how big it is: the bounds in the window (its popups and input method there), its
    // visual the size of the image, the capture's frames that size.
    void layout() {
        ComPtr<ICoreWebView2Controller3> c3;
        if (SUCCEEDED(KOMPOZ_AS(controller_, ICoreWebView2Controller3, c3))) c3->put_RasterizationScale(scale_);
        RECT bounds{x_, y_, x_ + width_, y_ + height_};
        controller_->put_Bounds(bounds);
        controller_->NotifyParentWindowPositionChanged();
        root_->put_Size(ABI::Windows::Foundation::Numerics::Vector2{float(width_), float(height_)});
        content_->put_Size(ABI::Windows::Foundation::Numerics::Vector2{float(width_), float(height_)});
        ABI::Windows::Graphics::SizeInt32 size{width_, height_};
        Runtime& r = runtime();
        if (!pool_) {
            if (FAILED(r.pools->Create(r.device.Get(), ABI::Windows::Graphics::DirectX::DirectXPixelFormat_B8G8R8A8UIntNormalized, 2, size, &pool_))) return;
            std::weak_ptr<bool> alive = alive_;
            using Arrived = ABI::Windows::Foundation::ITypedEventHandler<Capture::Direct3D11CaptureFramePool*, IInspectable*>;
            pool_->add_FrameArrived(handler<Arrived>(__uuidof(Arrived),
                                                     [this, alive](Capture::IDirect3D11CaptureFramePool*, IInspectable*) -> HRESULT {
                                                         if (!alive.expired()) frameArrived();
                                                         return S_OK;
                                                     })
                                        .Get(),
                                    &frameToken_);
            if (FAILED(pool_->CreateCaptureSession(item_.Get(), &session_)) || FAILED(session_->StartCapture())) return;
            poolSize_ = size;
        } else if (size.Width != poolSize_.Width || size.Height != poolSize_.Height) {
            pool_->Recreate(r.device.Get(), ABI::Windows::Graphics::DirectX::DirectXPixelFormat_B8G8R8A8UIntNormalized, 2, size);
            poolSize_ = size;
        }
    }

    // A frame of the visual: copied out of the GPU, its rows as premultiplied RGBA (the capture's
    // are BGRA), told when it changed.
    void frameArrived() {
        ComPtr<Capture::IDirect3D11CaptureFrame> frame;
        if (FAILED(pool_->TryGetNextFrame(&frame)) || !frame) return;
        ComPtr<D3D::IDirect3DSurface> surface;
        ComPtr<IDirect3DDxgiInterfaceAccess> access;
        ComPtr<ID3D11Texture2D> texture;
        if (FAILED(frame->get_Surface(&surface)) || FAILED(surface->QueryInterface(kDxgiInterfaceAccess, &access)) ||
            FAILED(access->GetInterface(__uuidof(ID3D11Texture2D), &texture)))
            return;
        D3D11_TEXTURE2D_DESC desc{};
        texture->GetDesc(&desc);
        int w = std::min<int>(int(desc.Width), width_), h = std::min<int>(int(desc.Height), height_);
        Runtime& r = runtime();
        D3D11_TEXTURE2D_DESC have{};
        if (staging_) staging_->GetDesc(&have);
        if (!staging_ || have.Width != desc.Width || have.Height != desc.Height) {
            desc.Usage = D3D11_USAGE_STAGING;
            desc.BindFlags = 0;
            desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
            desc.MiscFlags = 0;
            staging_.Reset();
            if (FAILED(r.d3d->CreateTexture2D(&desc, nullptr, &staging_))) return;
        }
        r.context->CopyResource(staging_.Get(), texture.Get());
        D3D11_MAPPED_SUBRESOURCE mapped{};
        if (FAILED(r.context->Map(staging_.Get(), 0, D3D11_MAP_READ, 0, &mapped))) return;
        std::vector<uint8_t> rgba(size_t(w) * size_t(h) * 4);
        for (int y = 0; y < h; ++y) {
            const uint8_t* from = static_cast<const uint8_t*>(mapped.pData) + size_t(y) * mapped.RowPitch;
            uint8_t* to = rgba.data() + size_t(y) * size_t(w) * 4;
            for (int x = 0; x < w; ++x, from += 4, to += 4) to[0] = from[2], to[1] = from[1], to[2] = from[0], to[3] = from[3];
        }
        r.context->Unmap(staging_.Get(), 0);
        if (w == frameWidth_ && h == frameHeight_ && rgba == frame_) return;  // (frames come unchanged too)
        frame_ = std::move(rgba), frameWidth_ = w, frameHeight_ = h;
        if (events_.frame) events_.frame();
    }

    void listen() {
        std::weak_ptr<bool> alive = alive_;
        EventRegistrationToken token{};
        web_->add_NavigationStarting(KOMPOZ_HANDLER(ICoreWebView2NavigationStartingEventHandler, [this, alive](ICoreWebView2*, ICoreWebView2NavigationStartingEventArgs* args) -> HRESULT {
                                         if (alive.expired()) return S_OK;
                                         BOOL redirect = FALSE;
                                         args->get_IsRedirected(&redirect);
                                         bool own = !redirect && ownLoads_ > 0;
                                         if (own) ownLoads_--;
                                         if (intercepting_ && !own && events_.navigation) {
                                             WebRequest request;
                                             CoString uri;
                                             args->get_Uri(uri.out());
                                             request.url = uri.str();
                                             request.isForMainFrame = true;
                                             request.isRedirect = redirect;
                                             ComPtr<ICoreWebView2HttpRequestHeaders> headers;
                                             ComPtr<ICoreWebView2HttpHeadersCollectionIterator> it;
                                             if (SUCCEEDED(args->get_RequestHeaders(&headers)) && SUCCEEDED(headers->GetIterator(&it))) {
                                                 BOOL more = FALSE;
                                                 for (it->get_HasCurrentHeader(&more); more; it->MoveNext(&more)) {
                                                     CoString name, value;
                                                     if (SUCCEEDED(it->GetCurrentHeader(name.out(), value.out()))) request.headers[name.str()] = value.str();
                                                 }
                                             }
                                             bool allow = true;
                                             events_.navigation(request, [&allow](bool a) { allow = a; });  // (decided as it is asked)
                                             if (!allow) {
                                                 args->put_Cancel(TRUE);
                                                 return S_OK;
                                             }
                                         }
                                         if (events_.loading) events_.loading(LoadingState::Loading{0.1f});
                                         return S_OK;
                                     }).Get(),
                                     &token);
        web_->add_ContentLoading(KOMPOZ_HANDLER(ICoreWebView2ContentLoadingEventHandler, [this, alive](ICoreWebView2*, ICoreWebView2ContentLoadingEventArgs*) -> HRESULT {
                                     if (!alive.expired() && events_.loading) events_.loading(LoadingState::Loading{0.5f});
                                     return S_OK;
                                 }).Get(),
                                 &token);
        ComPtr<ICoreWebView2_2> web2;
        if (SUCCEEDED(KOMPOZ_AS(web_, ICoreWebView2_2, web2)))
            web2->add_DOMContentLoaded(KOMPOZ_HANDLER(ICoreWebView2DOMContentLoadedEventHandler, [this, alive](ICoreWebView2*, ICoreWebView2DOMContentLoadedEventArgs*) -> HRESULT {
                                           if (!alive.expired() && events_.loading) events_.loading(LoadingState::Loading{0.8f});
                                           return S_OK;
                                       }).Get(),
                                       &token);
        web_->add_NavigationCompleted(KOMPOZ_HANDLER(ICoreWebView2NavigationCompletedEventHandler, [this, alive](ICoreWebView2*, ICoreWebView2NavigationCompletedEventArgs* args) -> HRESULT {
                                          if (alive.expired()) return S_OK;
                                          BOOL success = TRUE;
                                          args->get_IsSuccess(&success);
                                          COREWEBVIEW2_WEB_ERROR_STATUS status = COREWEBVIEW2_WEB_ERROR_STATUS_UNKNOWN;
                                          args->get_WebErrorStatus(&status);
                                          // (one the interceptor stopped, or a load replaced by the next: no error)
                                          if (!success && status != COREWEBVIEW2_WEB_ERROR_STATUS_OPERATION_CANCELED && events_.error)
                                              events_.error(WebViewError{int(status), errorText(status), true});
                                          if (events_.loading) events_.loading(LoadingState::Finished{});
                                          if (success && scrollBack_) {
                                              auto [x, y] = *std::exchange(scrollBack_, std::nullopt);
                                              web_->ExecuteScript(wide("window.scrollTo(" + std::to_string(x) + ", " + std::to_string(y) + ")").c_str(), nullptr);
                                          }
                                          return S_OK;
                                      }).Get(),
                                      &token);
        web_->add_SourceChanged(KOMPOZ_HANDLER(ICoreWebView2SourceChangedEventHandler, [this, alive](ICoreWebView2*, ICoreWebView2SourceChangedEventArgs*) -> HRESULT {
                                    if (alive.expired()) return S_OK;
                                    CoString source;
                                    web_->get_Source(source.out());
                                    url_ = source.str();
                                    if (events_.urlChanged) events_.urlChanged(url_);
                                    return S_OK;
                                }).Get(),
                                &token);
        web_->add_DocumentTitleChanged(KOMPOZ_HANDLER(ICoreWebView2DocumentTitleChangedEventHandler, [this, alive](ICoreWebView2*, IUnknown*) -> HRESULT {
                                           if (alive.expired()) return S_OK;
                                           CoString title;
                                           web_->get_DocumentTitle(title.out());
                                           if (events_.titleChanged) events_.titleChanged(title.str());
                                           return S_OK;
                                       }).Get(),
                                       &token);
        web_->add_HistoryChanged(KOMPOZ_HANDLER(ICoreWebView2HistoryChangedEventHandler, [this, alive](ICoreWebView2*, IUnknown*) -> HRESULT {
                                     if (alive.expired()) return S_OK;
                                     BOOL back = FALSE, forward = FALSE;
                                     web_->get_CanGoBack(&back);
                                     web_->get_CanGoForward(&forward);
                                     if (events_.historyChanged) events_.historyChanged(back, forward);
                                     return S_OK;
                                 }).Get(),
                                 &token);
        // What the page's scripts post: the JS bridge's messages, the console's, the scroll.
        web_->add_WebMessageReceived(KOMPOZ_HANDLER(ICoreWebView2WebMessageReceivedEventHandler, [this, alive](ICoreWebView2*, ICoreWebView2WebMessageReceivedEventArgs* args) -> HRESULT {
                                         if (alive.expired()) return S_OK;
                                         CoString json;
                                         if (FAILED(args->get_WebMessageAsJson(json.out()))) return S_OK;
                                         message(json.str());
                                         return S_OK;
                                     }).Get(),
                                     &token);
        web_->AddScriptToExecuteOnDocumentCreated(wide(detail::scrollScript(post("scroll"))).c_str(), nullptr);
        // Popups: none of their own (in the WebView itself when popups are disabled).
        web_->add_NewWindowRequested(KOMPOZ_HANDLER(ICoreWebView2NewWindowRequestedEventHandler, [this, alive](ICoreWebView2*, ICoreWebView2NewWindowRequestedEventArgs* args) -> HRESULT {
                                         if (alive.expired()) return S_OK;
                                         args->put_Handled(TRUE);
                                         CoString uri;
                                         if (popupsHere_ && SUCCEEDED(args->get_Uri(uri.out())) && uri.p && *uri.p) web_->Navigate(uri.p);
                                         return S_OK;
                                     }).Get(),
                                     &token);
        web_->AddWebResourceRequestedFilter(L"*", COREWEBVIEW2_WEB_RESOURCE_CONTEXT_DOCUMENT);
        web_->add_WebResourceRequested(KOMPOZ_HANDLER(ICoreWebView2WebResourceRequestedEventHandler, [this, alive](ICoreWebView2*, ICoreWebView2WebResourceRequestedEventArgs* args) -> HRESULT {
                                           if (alive.expired() || !data_) return S_OK;
                                           ComPtr<ICoreWebView2WebResourceRequest> request;
                                           CoString uri;
                                           if (FAILED(args->get_Request(&request)) || FAILED(request->get_Uri(uri.out())) || !uri.p || data_->first != uri.p) return S_OK;
                                           auto [url, html] = std::move(*std::exchange(data_, std::nullopt));
                                           ComPtr<IStream> body;
                                           body.Attach(SHCreateMemStream(reinterpret_cast<const BYTE*>(html.data()), UINT(html.size())));
                                           ComPtr<ICoreWebView2Environment> environment;
                                           ComPtr<ICoreWebView2WebResourceResponse> response;
                                           ComPtr<ICoreWebView2_2> w2;
                                           if (SUCCEEDED(KOMPOZ_AS(web_, ICoreWebView2_2, w2)) && SUCCEEDED(w2->get_Environment(&environment)) &&
                                               SUCCEEDED(environment->CreateWebResourceResponse(body.Get(), 200, L"OK", wide("Content-Type: " + dataType_).c_str(), &response)))
                                               args->put_Response(response.Get());
                                           return S_OK;
                                       }).Get(),
                                       &token);
        // The cursor over the page, as Kompoz's pointer icon.
        composition_->add_CursorChanged(KOMPOZ_HANDLER(ICoreWebView2CursorChangedEventHandler, [this, alive](ICoreWebView2CompositionController*, IUnknown*) -> HRESULT {
                                            if (alive.expired() || !events_.cursor) return S_OK;
                                            UINT32 id = 0;
                                            composition_->get_SystemCursorId(&id);
                                            events_.cursor(cursorOf(id));
                                            return S_OK;
                                        }).Get(),
                                        &token);
    }

    void message(const std::string& json) {
        detail::json::Value v;
        try {
            v = detail::json::parse(json);
        } catch (const std::invalid_argument&) {
            return;
        }
        std::string kind;
        const detail::json::Value* body = nullptr;
        for (const auto& [key, item] : v.members) {
            if (key == "kompoz") kind = item.text;
            else if (key == "message") body = &item;
        }
        if (!body) return;
        if (kind == "bridge" && events_.jsMessage) events_.jsMessage(body->text);
        else if (kind == "console" && events_.console) {
            if (auto m = detail::consoleMessage(body->text)) events_.console(m->level, m->content, m->sourceId, m->lineNumber);
        } else if (kind == "scroll") {
            for (const auto& [key, item] : body->members) {
                if (key == "x") scroll_.first = std::atoi(item.text.c_str());
                else if (key == "y") scroll_.second = std::atoi(item.text.c_str());
            }
        }
    }

    static Cursor cursorOf(UINT32 id) {
        switch (id) {
        case 32649: return Cursor::Pointer;              // IDC_HAND
        case 32513: return Cursor::Text;                 // IDC_IBEAM
        case 32515: return Cursor::Crosshair;            // IDC_CROSS
        case 32646: return Cursor::Move;                 // IDC_SIZEALL
        case 32644: return Cursor::ResizeHorizontal;     // IDC_SIZEWE
        case 32645: return Cursor::ResizeVertical;       // IDC_SIZENS
        case 32648: return Cursor::NotAllowed;           // IDC_NO
        case 32514:                                      // IDC_WAIT
        case 32650: return Cursor::Wait;                 // IDC_APPSTARTING
        default: return Cursor::Default;
        }
    }

    static std::string errorText(COREWEBVIEW2_WEB_ERROR_STATUS status) {
        switch (status) {
        case COREWEBVIEW2_WEB_ERROR_STATUS_CERTIFICATE_COMMON_NAME_IS_INCORRECT: return "certificate common name is incorrect";
        case COREWEBVIEW2_WEB_ERROR_STATUS_CERTIFICATE_EXPIRED: return "certificate expired";
        case COREWEBVIEW2_WEB_ERROR_STATUS_CLIENT_CERTIFICATE_CONTAINS_ERRORS: return "client certificate contains errors";
        case COREWEBVIEW2_WEB_ERROR_STATUS_CERTIFICATE_REVOKED: return "certificate revoked";
        case COREWEBVIEW2_WEB_ERROR_STATUS_CERTIFICATE_IS_INVALID: return "certificate is invalid";
        case COREWEBVIEW2_WEB_ERROR_STATUS_SERVER_UNREACHABLE: return "server unreachable";
        case COREWEBVIEW2_WEB_ERROR_STATUS_TIMEOUT: return "timeout";
        case COREWEBVIEW2_WEB_ERROR_STATUS_ERROR_HTTP_INVALID_SERVER_RESPONSE: return "invalid server response";
        case COREWEBVIEW2_WEB_ERROR_STATUS_CONNECTION_ABORTED: return "connection aborted";
        case COREWEBVIEW2_WEB_ERROR_STATUS_CONNECTION_RESET: return "connection reset";
        case COREWEBVIEW2_WEB_ERROR_STATUS_DISCONNECTED: return "disconnected";
        case COREWEBVIEW2_WEB_ERROR_STATUS_CANNOT_CONNECT: return "cannot connect";
        case COREWEBVIEW2_WEB_ERROR_STATUS_HOST_NAME_NOT_RESOLVED: return "host name not resolved";
        case COREWEBVIEW2_WEB_ERROR_STATUS_OPERATION_CANCELED: return "operation canceled";
        case COREWEBVIEW2_WEB_ERROR_STATUS_REDIRECT_FAILED: return "redirect failed";
        case COREWEBVIEW2_WEB_ERROR_STATUS_UNEXPECTED_ERROR: return "unexpected error";
        default: return "unknown error";
        }
    }

    // A script for every document (and the page shown now), in place of the one before.
    void replaceScript(std::wstring& id, const std::string& script) {
        if (!id.empty()) web_->RemoveScriptToExecuteOnDocumentCreated(id.c_str());
        id.clear();
        if (script.empty()) return;
        std::weak_ptr<bool> alive = alive_;
        std::wstring* slot = &id;
        web_->AddScriptToExecuteOnDocumentCreated(wide(script).c_str(),
                                                  KOMPOZ_HANDLER(ICoreWebView2AddScriptToExecuteOnDocumentCreatedCompletedHandler,
                                                                 [alive, slot](HRESULT result, LPCWSTR made) -> HRESULT {
                                                                     if (!alive.expired() && SUCCEEDED(result) && made) *slot = made;
                                                                     return S_OK;
                                                                 })
                                                      .Get());
        web_->ExecuteScript(wide(script).c_str(), nullptr);
    }

    void show(const WebContent& content) {
        std::visit(
            [this](const auto& c) {
                using C = std::decay_t<decltype(c)>;
                if constexpr (std::is_same_v<C, WebContent::Url>) {
                    own();
                    navigate(c.url, "GET", c.additionalHttpHeaders, {});
                } else if constexpr (std::is_same_v<C, WebContent::Data>) {
                    own();
                    if (!c.baseUrl || c.baseUrl->empty()) {
                        web_->NavigateToString(wide(c.data).c_str());
                    } else {  // (its URL's request answered with it, so its links resolve against that URL)
                        data_ = std::pair{wide(*c.baseUrl), c.data};
                        dataType_ = c.mimeType.value_or("text/html") + "; charset=" + c.encoding;
                        web_->Navigate(wide(*c.baseUrl).c_str());
                    }
                } else if constexpr (std::is_same_v<C, WebContent::File>) {
                    // (a path as it is, or one in the current folder)
                    wchar_t full[MAX_PATH] = {};
                    std::wstring path = wide(c.fileName);
                    if (PathIsRelativeW(path.c_str()) && GetFullPathNameW(path.c_str(), MAX_PATH, full, nullptr)) path = full;
                    wchar_t url[2084] = {};
                    DWORD length = 2084;
                    if (SUCCEEDED(UrlCreateFromPathW(path.c_str(), url, &length, 0))) {
                        own();
                        web_->Navigate(url);
                    }
                } else if constexpr (std::is_same_v<C, WebContent::Post>) {
                    own();
                    navigate(c.url, "POST", {{"Content-Type", "application/x-www-form-urlencoded"}}, c.postData);
                }
            },
            content.kompoz_value);
    }
    void navigate(const std::string& url, const char* method, const std::map<std::string, std::string>& headers, const std::vector<uint8_t>& body) {
        ComPtr<ICoreWebView2_2> w2;
        ComPtr<ICoreWebView2Environment> environment;
        ComPtr<ICoreWebView2Environment2> e2;
        if (headers.empty() && body.empty()) {
            web_->Navigate(wide(url).c_str());
            return;
        }
        if (FAILED(KOMPOZ_AS(web_, ICoreWebView2_2, w2)) || FAILED(w2->get_Environment(&environment)) || FAILED(KOMPOZ_AS(environment, ICoreWebView2Environment2, e2))) {
            web_->Navigate(wide(url).c_str());
            return;
        }
        std::string lines;
        for (const auto& [k, v] : headers) lines += k + ": " + v + "\r\n";
        ComPtr<IStream> stream;
        if (!body.empty()) stream.Attach(SHCreateMemStream(body.data(), UINT(body.size())));
        ComPtr<ICoreWebView2WebResourceRequest> request;
        if (SUCCEEDED(e2->CreateWebResourceRequest(wide(url).c_str(), wide(method).c_str(), stream.Get(), wide(lines).c_str(), &request)))
            w2->NavigateWithWebResourceRequest(request.Get());
    }

    void apply(const WebSettings& s) {
        ComPtr<ICoreWebView2Settings> settings;
        if (SUCCEEDED(web_->get_Settings(&settings))) {
            settings->put_IsScriptEnabled(s.isJavaScriptEnabled);
            settings->put_IsZoomControlEnabled(s.supportZoom);
            ComPtr<ICoreWebView2Settings2> s2;
            if (s.customUserAgentString && SUCCEEDED(KOMPOZ_AS(settings, ICoreWebView2Settings2, s2))) s2->put_UserAgent(wide(*s.customUserAgentString).c_str());
        }
        controller_->put_ZoomFactor(s.zoomLevel);
        // (WebView2's background is opaque or transparent, nothing between)
        ComPtr<ICoreWebView2Controller2> c2;
        if (SUCCEEDED(KOMPOZ_AS(controller_, ICoreWebView2Controller2, c2))) {
            Color c = s.backgroundColor;
            auto byte = [](float v) { return BYTE(std::lround(std::clamp(v, 0.f, 1.f) * 255)); };
            c2->put_DefaultBackgroundColor(COREWEBVIEW2_COLOR{BYTE(c.alpha() < 0.5f ? 0 : 255), byte(c.red()), byte(c.green()), byte(c.blue())});
        }
        popupsHere_ = s.desktopWebSettings.disablePopupWindows;
    }
};

// ---- Cookies: the profile's (every WebView's), through a WebView of their own ----

class CookieStore final : public detail::WebCookieStore {
public:
    void set(const std::string& url, const Cookie& cookie, std::function<void()> done) override {
        withManager([url, cookie, done](ICoreWebView2CookieManager* m) {
            ComPtr<ICoreWebView2Cookie> c;
            std::string domain = cookie.domain.value_or(hostOf(url)), path = cookie.path.value_or("/");
            HRESULT made = m ? m->CreateCookie(wide(cookie.name).c_str(), wide(cookie.value).c_str(), wide(domain).c_str(), wide(path).c_str(), &c) : E_FAIL;
            if (FAILED(made)) failure("a cookie wasn't made", made);
            if (SUCCEEDED(made)) {
                if (cookie.maxAge) c->put_Expires(unixNow() + double(*cookie.maxAge));
                else if (cookie.expiresDate && !cookie.isSessionOnly) c->put_Expires(double(*cookie.expiresDate));
                if (cookie.isSecure) c->put_IsSecure(*cookie.isSecure);
                if (cookie.isHttpOnly) c->put_IsHttpOnly(*cookie.isHttpOnly);
                if (cookie.sameSite)
                    c->put_SameSite(*cookie.sameSite == Cookie::HTTPCookieSameSitePolicy::NONE  ? COREWEBVIEW2_COOKIE_SAME_SITE_KIND_NONE
                                    : *cookie.sameSite == Cookie::HTTPCookieSameSitePolicy::LAX ? COREWEBVIEW2_COOKIE_SAME_SITE_KIND_LAX
                                                                                                 : COREWEBVIEW2_COOKIE_SAME_SITE_KIND_STRICT);
                if (HRESULT hr = m->AddOrUpdateCookie(c.Get()); FAILED(hr)) failure("a cookie wasn't set", hr);
            }
            // (done once it is there: a read of the URL's cookies after it)
            if (!m || FAILED(m->GetCookies(wide(url).c_str(), KOMPOZ_HANDLER(ICoreWebView2GetCookiesCompletedHandler, [done](HRESULT, ICoreWebView2CookieList*) -> HRESULT {
                                                done();
                                                return S_OK;
                                            }).Get())))
                done();
        });
    }
    void get(const std::string& url, std::function<void(std::vector<Cookie>)> done) override {
        withCookies(url, [done](ICoreWebView2CookieManager*, std::vector<ComPtr<ICoreWebView2Cookie>> list) {
            std::vector<Cookie> out;
            for (auto& c : list) {
                Cookie k;
                CoString name, value, domain, path;
                c->get_Name(name.out()), c->get_Value(value.out()), c->get_Domain(domain.out()), c->get_Path(path.out());
                k.name = name.str(), k.value = value.str(), k.domain = domain.str(), k.path = path.str();
                BOOL session = TRUE, secure = FALSE, httpOnly = FALSE;
                double expires = -1;
                c->get_IsSession(&session), c->get_IsSecure(&secure), c->get_IsHttpOnly(&httpOnly), c->get_Expires(&expires);
                k.isSessionOnly = session;
                if (!session && expires >= 0) k.expiresDate = int64_t(expires);
                k.isSecure = bool(secure), k.isHttpOnly = bool(httpOnly);
                COREWEBVIEW2_COOKIE_SAME_SITE_KIND site = COREWEBVIEW2_COOKIE_SAME_SITE_KIND_LAX;
                if (SUCCEEDED(c->get_SameSite(&site)))
                    k.sameSite = site == COREWEBVIEW2_COOKIE_SAME_SITE_KIND_NONE  ? Cookie::HTTPCookieSameSitePolicy::NONE
                                 : site == COREWEBVIEW2_COOKIE_SAME_SITE_KIND_LAX ? Cookie::HTTPCookieSameSitePolicy::LAX
                                                                                    : Cookie::HTTPCookieSameSitePolicy::STRICT;
                out.push_back(std::move(k));
            }
            done(std::move(out));
        });
    }
    void removeAll(std::function<void()> done) override {
        withManager([done](ICoreWebView2CookieManager* m) {
            if (m) m->DeleteAllCookies();
            done();
        });
    }
    void remove(const std::string& url, std::function<void()> done) override {
        withCookies(url, [done](ICoreWebView2CookieManager* m, std::vector<ComPtr<ICoreWebView2Cookie>> list) {
            for (auto& c : list) m->DeleteCookie(c.Get());
            done();
        });
    }

private:
    HWND window_ = nullptr;
    ComPtr<ICoreWebView2Controller> controller_;
    ComPtr<ICoreWebView2CookieManager> manager_;
    bool starting_ = false, failed_ = false;
    std::vector<std::function<void(ICoreWebView2CookieManager*)>> waiting_;

    // The manager (nullptr when there can't be one), its WebView made the first time.
    void withManager(std::function<void(ICoreWebView2CookieManager*)> then) {
        if (manager_ || failed_) return then(manager_.Get());
        waiting_.push_back(std::move(then));
        if (std::exchange(starting_, true)) return;
        runtime().withEnvironment([this](ICoreWebView2Environment3* environment) {
            window_ = CreateWindowExW(0, L"STATIC", L"", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, GetModuleHandleW(nullptr), nullptr);
            if (!environment || !window_ ||
                FAILED(environment->CreateCoreWebView2CompositionController(  // (as the pages': no window of its own)
                    window_, KOMPOZ_HANDLER(ICoreWebView2CreateCoreWebView2CompositionControllerCompletedHandler,
                                            [this](HRESULT result, ICoreWebView2CompositionController* made) -> HRESULT {
                                                ComPtr<ICoreWebView2> web;
                                                ComPtr<ICoreWebView2_2> web2;
                                                if (FAILED(result)) failure("no WebView for the cookies", result);
                                                if (SUCCEEDED(result) && made && SUCCEEDED(made->QueryInterface(IID_ICoreWebView2Controller, &controller_)) &&
                                                    SUCCEEDED(controller_->get_CoreWebView2(&web)) && SUCCEEDED(KOMPOZ_AS(web, ICoreWebView2_2, web2)))
                                                    web2->get_CookieManager(&manager_);
                                                ready();
                                                return S_OK;
                                            })
                                 .Get())))
                ready();
        });
    }
    void ready() {
        failed_ = !manager_;
        if (failed_) failure("no cookie manager", E_FAIL);
        starting_ = false;
        for (auto& then : std::exchange(waiting_, {})) then(manager_.Get());
    }
    static void failure(const char* what, HRESULT hr) { std::fprintf(stderr, "kompoz: webview: WebView2: %s (0x%08lx)\n", what, static_cast<unsigned long>(hr)); }
    void withCookies(const std::string& url, std::function<void(ICoreWebView2CookieManager*, std::vector<ComPtr<ICoreWebView2Cookie>>)> then) {
        withManager([url, then](ICoreWebView2CookieManager* m) {
            if (!m || FAILED(m->GetCookies(wide(url).c_str(), KOMPOZ_HANDLER(ICoreWebView2GetCookiesCompletedHandler, [m, then](HRESULT result, ICoreWebView2CookieList* list) -> HRESULT {
                                                  if (FAILED(result)) failure("the cookies weren't read", result);
                                                  std::vector<ComPtr<ICoreWebView2Cookie>> cookies;
                                                  UINT count = 0;
                                                  if (list) list->get_Count(&count);
                                                  for (UINT i = 0; i < count; ++i) {
                                                      ComPtr<ICoreWebView2Cookie> c;
                                                      if (SUCCEEDED(list->GetValueAtIndex(i, &c))) cookies.push_back(c);
                                                  }
                                                  then(m, std::move(cookies));
                                                  return S_OK;
                                              }).Get())))
                then(m, {});
        });
    }
};

} // namespace

void init() {
    Runtime& r = runtime();
    if (r.createEnvironment) return;
    HMODULE loader = LoadLibraryW(L"WebView2Loader.dll");
    if (!loader) return;
    auto create = reinterpret_cast<CreateEnvironmentFn>(reinterpret_cast<void*>(GetProcAddress(loader, "CreateCoreWebView2EnvironmentWithOptions")));
    auto version = reinterpret_cast<VersionFn>(reinterpret_cast<void*>(GetProcAddress(loader, "GetAvailableCoreWebView2BrowserVersionString")));
    LPWSTR installed = nullptr;
    if (!create || !version || FAILED(version(nullptr, &installed)) || !installed) {  // (no runtime installed)
        FreeLibrary(loader);
        return;
    }
    CoTaskMemFree(installed);
    r.createEnvironment = create;
    detail::setWebEngineFactory([](WebEngine::Events events, std::function<void(std::function<void()>)>) -> std::unique_ptr<WebEngine> {
        HWND window = runtime().window;
        if (!window) return nullptr;
        return std::make_unique<WebView2Engine>(window, std::move(events));
    });
    detail::setWebCookieStore(std::make_shared<CookieStore>());
}

void setWindow(HWND window) { runtime().window = window; }

} // namespace kompoz::webview2
