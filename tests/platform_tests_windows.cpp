// Tests of the Windows platform code that runs without the app's window: the UI Automation bridge,
// on a window of the tests' own, asked through UI Automation's own client (IUIAutomation), as
// Narrator asks; WebView2; the video player's engine on Media Foundation.

#include "test_http_server.hpp"  // (winsock2.h before windows.h)
#include "test_session_listener.hpp"

#include "../platform/common/system.hpp"
#include "../platform/windows/uia_bridge.hpp"
#include "../platform/windows/media_session_smtc.hpp"
#include "../platform/windows/video_mf.hpp"
#include "kompoz/media_session.hpp"
#include "kompoz/videoplayer.hpp"

#include "../platform/windows/audio_effect_mft.hpp"

#include <mfapi.h>
#include <mmdeviceapi.h>
#if KOMPOZ_WEBVIEW2
#include "../platform/windows/webview2.hpp"
#include "kompoz/webview.hpp"
#endif

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <ole2.h>
#include <uiautomation.h>
#include <roapi.h>
#include <systemmediatransportcontrolsinterop.h>
#include <windows.media.h>
#include <winstring.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

using namespace kompoz;

namespace {

int checks = 0, failures = 0;
#define CHECK(c)                                                       \
    do {                                                               \
        ++checks;                                                      \
        if (!(c)) {                                                    \
            ++failures;                                                \
            std::printf("  %s:%d: CHECK(%s) failed\n", __FILE__, __LINE__, #c); \
        }                                                              \
    } while (0)

std::string narrow(BSTR s) {
    if (!s) return {};
    int n = WideCharToMultiByte(CP_UTF8, 0, s, int(SysStringLen(s)), nullptr, 0, nullptr, nullptr);
    std::string out(size_t(n), '\0');
    WideCharToMultiByte(CP_UTF8, 0, s, int(SysStringLen(s)), out.data(), n, nullptr, nullptr);
    SysFreeString(s);
    return out;
}

template <class T>
struct Ref {  // a COM reference, released when it goes
    T* p = nullptr;
    Ref() = default;
    Ref(const Ref&) = delete;
    Ref& operator=(const Ref&) = delete;
    ~Ref() {
        if (p) p->Release();
    }
    T** out() { return &p; }
    T* operator->() const { return p; }
    explicit operator bool() const { return p != nullptr; }
};

// Messages for `ms` milliseconds, or until `done` (UI Automation sends the window some).
bool pump(int ms, const std::function<bool()>& done = {}) {
    auto end = std::chrono::steady_clock::now() + std::chrono::milliseconds(ms);
    while (std::chrono::steady_clock::now() < end) {
        if (done && done()) return true;
        MSG msg;
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    return done && done();
}

std::vector<SemanticsNode> testTree() {
    std::vector<SemanticsNode> nodes(13);
    nodes[0] = {.id = 1, .bounds = {10, 20, 30, 40}, .label = "OK", .clickable = true};
    nodes[1] = {.id = 2, .bounds = {0, 70, 24, 24}, .label = "Agree", .role = SemanticsRole::Checkbox, .clickable = true, .checked = false};
    nodes[2] = {.id = 3, .bounds = {0, 100, 200, 56}, .label = "Name", .value = "héllo", .editable = true};
    nodes[3] = {.id = 4, .bounds = {0, 160, 200, 40}, .label = "Volume", .stateDescription = "3", .role = SemanticsRole::Slider,
                .range = ProgressBarRangeInfo{3, 0, 10, 4}, .settable = true};
    nodes[4] = {.id = 5, .bounds = {0, 200, 200, 100}, .label = "List", .scrollable = true};
    nodes[5] = {.id = 6, .parent = 5, .bounds = {0, 210, 200, 20}, .label = "Item"};
    nodes[6] = {.id = 7, .bounds = {0, 300, 200, 56}, .label = "Password", .value = "abc", .editable = true, .password = true};
    nodes[7] = {.id = 8, .bounds = {0, 0, 100, 20}, .label = "Tab", .role = SemanticsRole::Tab, .clickable = true, .checked = false};
    nodes[8] = {.id = 9, .bounds = {0, 360, 100, 20}, .label = "Title", .heading = true};
    nodes[9] = {.id = 10, .parent = 9, .bounds = {0, 380, 100, 20}, .label = "Subtitle"};
    nodes[10] = {.id = 11, .bounds = {200, 0, 100, 100}, .label = "Card"};
    nodes[11] = {.id = 12, .parent = 11, .bounds = {200, 0, 100, 20}, .label = "Inside"};
    nodes[12] = {.id = 13, .parent = 5, .bounds = {0, 230, 200, 20}, .label = "Item 2"};
    return nodes;
}

// What an event handler heard, as "kind id what".
struct Heard {
    std::mutex mutex;
    std::vector<std::string> lines;
    void add(std::string line) {
        std::lock_guard lock(mutex);
        lines.push_back(std::move(line));
    }
    bool has(const std::string& line) {
        std::lock_guard lock(mutex);
        return std::find(lines.begin(), lines.end(), line) != lines.end();
    }
};
std::string idOf(IUIAutomationElement* e) {  // its name (Wine doesn't give clients the automation id)
    BSTR name = nullptr;
    e->get_CurrentName(&name);
    return narrow(name);
}

class Handler final : public IUIAutomationEventHandler,
                      public IUIAutomationPropertyChangedEventHandler,
                      public IUIAutomationStructureChangedEventHandler,
                      public IUIAutomationFocusChangedEventHandler {
public:
    explicit Handler(Heard& heard) : heard_(heard) {}
    ULONG STDMETHODCALLTYPE AddRef() override { return ++refs_; }
    ULONG STDMETHODCALLTYPE Release() override {
        ULONG n = --refs_;
        if (n == 0) delete this;
        return n;
    }
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** out) override {
        *out = nullptr;
        if (riid == __uuidof(IUnknown) || riid == __uuidof(IUIAutomationEventHandler)) *out = static_cast<IUIAutomationEventHandler*>(this);
        else if (riid == __uuidof(IUIAutomationPropertyChangedEventHandler))
            *out = static_cast<IUIAutomationPropertyChangedEventHandler*>(this);
        else if (riid == __uuidof(IUIAutomationStructureChangedEventHandler))
            *out = static_cast<IUIAutomationStructureChangedEventHandler*>(this);
        else if (riid == __uuidof(IUIAutomationFocusChangedEventHandler)) *out = static_cast<IUIAutomationFocusChangedEventHandler*>(this);
        else return E_NOINTERFACE;
        AddRef();
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE HandleAutomationEvent(IUIAutomationElement* sender, EVENTID event) override {
        heard_.add("event " + idOf(sender) + " " + std::to_string(event));
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE HandlePropertyChangedEvent(IUIAutomationElement* sender, PROPERTYID property, VARIANT value) override {
        std::string v = value.vt == VT_BSTR ? narrow(SysAllocString(value.bstrVal))
                      : value.vt == VT_BOOL ? (value.boolVal ? "true" : "false")
                      : value.vt == VT_I4   ? std::to_string(value.lVal)
                      : value.vt == VT_R8   ? std::to_string(int(value.dblVal))
                                            : "?";
        heard_.add("property " + idOf(sender) + " " + std::to_string(property) + " " + v);
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE HandleStructureChangedEvent(IUIAutomationElement* sender, StructureChangeType type, SAFEARRAY*) override {
        heard_.add("structure " + idOf(sender) + " " + std::to_string(int(type)));
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE HandleFocusChangedEvent(IUIAutomationElement* sender) override {
        heard_.add("focus " + idOf(sender));
        return S_OK;
    }

private:
    Heard& heard_;
    std::atomic<ULONG> refs_{1};
};

void uiaBridgeServesTheTree() {
    WNDCLASSW wc{};
    wc.lpfnWndProc = DefWindowProcW;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = L"KompozPlatformTests";
    RegisterClassW(&wc);
    HWND hwnd = CreateWindowExW(0, wc.lpszClassName, L"Main", WS_OVERLAPPEDWINDOW, 100, 50, 400, 300, nullptr, nullptr, wc.hInstance, nullptr);
    CHECK(hwnd != nullptr);
    std::atomic<int> notified{0};
    platform::UiaBridge bridge(hwnd, {.notify = [&] { ++notified; }});
    CHECK(bridge.listening() && !bridge.active());

    Ref<IUIAutomation> uia;
    CHECK(SUCCEEDED(CoCreateInstance(CLSID_CUIAutomation, nullptr, CLSCTX_INPROC_SERVER, IID_IUIAutomation,
                                     reinterpret_cast<void**>(uia.out()))));
    if (!uia) return;
    bridge.publish(testTree(), 2);
    Ref<IUIAutomationElement> window;
    CHECK(SUCCEEDED(uia->ElementFromHandle(hwnd, window.out())) && window);
    if (!window) return;
    CHECK(bridge.active() && bridge.takeTreeRequest() && !bridge.takeTreeRequest());  // asked for: the tree wanted
    CHECK(notified > 0);  // the main loop woken to publish it
    notified = 0;
    CHECK(narrow([&] { BSTR b = nullptr; window->get_CurrentName(&b); return b; }()) == "Main");  // the HWND's own

    Ref<IUIAutomationCondition> all;
    uia->CreateTrueCondition(all.out());
    Ref<IUIAutomationTreeWalker> walker;  // the raw view (Wine has no RawViewWalker)
    CHECK(all && SUCCEEDED(uia->CreateTreeWalker(all.p, walker.out())) && walker);
    if (!walker) return;
    auto childIds = [&](IUIAutomationElement* parent) {
        std::vector<std::string> ids;
        if (!parent) return ids;
        IUIAutomationElement* child = nullptr;
        walker->GetFirstChildElement(parent, &child);
        while (child) {
            ids.push_back(idOf(child));
            IUIAutomationElement* next = nullptr;
            walker->GetNextSiblingElement(child, &next);
            child->Release();
            child = next;
        }
        return ids;
    };
    {
        // The window's own frame (its title bar, on Windows) aside.
        std::vector<std::string> ids;
        IUIAutomationElement* child = nullptr;
        walker->GetFirstChildElement(window.p, &child);
        while (child) {
            CONTROLTYPEID type = 0;
            child->get_CurrentControlType(&type);
            if (type != UIA_TitleBarControlTypeId && type != UIA_MenuBarControlTypeId) ids.push_back(idOf(child));
            IUIAutomationElement* next = nullptr;
            walker->GetNextSiblingElement(child, &next);
            child->Release();
            child = next;
        }
        CHECK((ids == std::vector<std::string>{"OK", "Agree", "Name", "Volume", "List", "Password", "Tab", "Title", "Card"}));
        if (ids.size() != 9)
            for (const auto& id : ids) std::printf("    child: [%s]\n", id.c_str());
    }
    // Each node by its name, walked to (Wine has no FindFirst).
    std::function<IUIAutomationElement*(IUIAutomationElement*, const std::string&)> search = [&](IUIAutomationElement* parent,
                                                                                                 const std::string& wanted) {
        IUIAutomationElement* child = nullptr;
        walker->GetFirstChildElement(parent, &child);
        while (child) {
            if (idOf(child) == wanted) return child;
            if (IUIAutomationElement* inside = search(child, wanted)) {
                child->Release();
                return inside;
            }
            IUIAutomationElement* next = nullptr;
            walker->GetNextSiblingElement(child, &next);
            child->Release();
            child = next;
        }
        return static_cast<IUIAutomationElement*>(nullptr);
    };
    auto find = [&](const char* name) { return search(window.p, name); };
    auto withElement = [&](const char* id, const std::function<void(IUIAutomationElement*)>& f) {
        IUIAutomationElement* e = find(id);
        CHECK(e != nullptr);
        if (!e) return;
        f(e);
        e->Release();
    };
    auto controlType = [](IUIAutomationElement* e) {
        CONTROLTYPEID type = 0;
        e->get_CurrentControlType(&type);
        return type;
    };
    auto name = [](IUIAutomationElement* e) {
        BSTR b = nullptr;
        e->get_CurrentName(&b);
        return narrow(b);
    };
    auto property = [](IUIAutomationElement* e, PROPERTYID id) {
        VARIANT v;
        VariantInit(&v);
        e->GetCurrentPropertyValue(id, &v);
        long out = v.vt == VT_I4 ? v.lVal : v.vt == VT_BOOL ? (v.boolVal ? 1 : 0) : -1;
        VariantClear(&v);
        return out;
    };
    auto requests = [&] { return bridge.takeRequests(); };
    auto requested = [&](int id, SemanticsAction action) {
        auto all = requests();
        return all.size() == 1 && all[0].id == id && all[0].action == action;
    };

    withElement("Item", [&](IUIAutomationElement* e) { CHECK(name(e) == "Item" && controlType(e) == UIA_TextControlTypeId); });
    {
        IUIAutomationElement* list = find("List");
        CHECK((childIds(list) == std::vector<std::string>{"Item", "Item 2"}));
        if (list) list->Release();
    }
    // A button: where it is (dp to pixels, on the screen).
    withElement("OK", [&](IUIAutomationElement* e) {
        CHECK(name(e) == "OK" && controlType(e) == UIA_ButtonControlTypeId);
        RECT r{};
        e->get_CurrentBoundingRectangle(&r);
        POINT origin{0, 0};
        ClientToScreen(hwnd, &origin);
        CHECK(r.left == origin.x + 20 && r.top == origin.y + 40 && r.right - r.left == 60 && r.bottom - r.top == 80);
    });
    withElement("Agree", [&](IUIAutomationElement* e) { CHECK(controlType(e) == UIA_CheckBoxControlTypeId); });
    withElement("Tab", [&](IUIAutomationElement* e) { CHECK(controlType(e) == UIA_TabItemControlTypeId); });
    withElement("Name", [&](IUIAutomationElement* e) { CHECK(controlType(e) == UIA_EditControlTypeId); });
    withElement("Volume", [&](IUIAutomationElement* e) { CHECK(controlType(e) == UIA_SliderControlTypeId); });
    withElement("List", [&](IUIAutomationElement* e) { CHECK(controlType(e) == UIA_PaneControlTypeId); });

    // The providers themselves, as UI Automation gets them from the window: their patterns and
    // properties (Wine's client has none of those but names and types).
    Ref<IRawElementProviderSimple> root;
    *root.out() = static_cast<IRawElementProviderSimple*>(bridge.rootProvider());
    auto stringOf = [](IRawElementProviderSimple* p, PROPERTYID id) {
        VARIANT v;
        VariantInit(&v);
        p->GetPropertyValue(id, &v);
        std::string out = v.vt == VT_BSTR ? narrow(SysAllocString(v.bstrVal)) : std::string{};
        VariantClear(&v);
        return out;
    };
    auto numberOf = [](IRawElementProviderSimple* p, PROPERTYID id) {
        VARIANT v;
        VariantInit(&v);
        p->GetPropertyValue(id, &v);
        long out = v.vt == VT_I4 ? v.lVal : v.vt == VT_BOOL ? (v.boolVal ? 1 : 0) : -1;
        VariantClear(&v);
        return out;
    };
    // A provider by its name, walked to with Navigate.
    std::function<IRawElementProviderSimple*(IRawElementProviderFragment*, const std::string&)> walk =
        [&](IRawElementProviderFragment* parent, const std::string& wanted) -> IRawElementProviderSimple* {
        IRawElementProviderFragment* child = nullptr;
        parent->Navigate(NavigateDirection_FirstChild, &child);
        while (child) {
            IRawElementProviderSimple* simple = nullptr;
            child->QueryInterface(IID_IRawElementProviderSimple, reinterpret_cast<void**>(&simple));
            if (simple && stringOf(simple, UIA_NamePropertyId) == wanted) {
                child->Release();
                return simple;
            }
            if (simple) simple->Release();
            if (IRawElementProviderSimple* inside = walk(child, wanted)) {
                child->Release();
                return inside;
            }
            IRawElementProviderFragment* next = nullptr;
            child->Navigate(NavigateDirection_NextSibling, &next);
            child->Release();
            child = next;
        }
        return nullptr;
    };
    Ref<IRawElementProviderFragment> rootFragment;
    root->QueryInterface(IID_IRawElementProviderFragment, reinterpret_cast<void**>(rootFragment.out()));
    CHECK(rootFragment);
    if (!rootFragment) return;
    auto withProvider = [&](const char* name, const std::function<void(IRawElementProviderSimple*)>& f) {
        IRawElementProviderSimple* p = walk(rootFragment.p, name);
        CHECK(p != nullptr);
        if (!p) return;
        f(p);
        p->Release();
    };
    auto pattern = [](IRawElementProviderSimple* p, PATTERNID id, REFIID iid) {
        IUnknown* provider = nullptr;
        void* out = nullptr;
        p->GetPatternProvider(id, &provider);
        if (provider) provider->QueryInterface(iid, &out), provider->Release();
        return out;
    };
    // A button: invoked; found from a point in it.
    withProvider("OK", [&](IRawElementProviderSimple* p) {
        CHECK(numberOf(p, UIA_IsEnabledPropertyId) == 1 && numberOf(p, UIA_IsKeyboardFocusablePropertyId) == 1);  // Tab goes to it
        CHECK(stringOf(p, UIA_AutomationIdPropertyId) == "1" && stringOf(p, UIA_FrameworkIdPropertyId) == "Kompoz");
        auto* invoke = static_cast<IInvokeProvider*>(pattern(p, UIA_InvokePatternId, IID_IInvokeProvider));
        CHECK(invoke && SUCCEEDED(invoke->Invoke()));
        if (invoke) invoke->Release();
        CHECK(pattern(p, UIA_TogglePatternId, IID_IToggleProvider) == nullptr);  // nothing to toggle
        Ref<IRawElementProviderFragmentRoot> fragmentRoot;
        root->QueryInterface(IID_IRawElementProviderFragmentRoot, reinterpret_cast<void**>(fragmentRoot.out()));
        POINT origin{0, 0};
        ClientToScreen(hwnd, &origin);
        IRawElementProviderFragment* at = nullptr;
        if (fragmentRoot) fragmentRoot->ElementProviderFromPoint(origin.x + 30, origin.y + 50, &at);
        IRawElementProviderSimple* atSimple = nullptr;
        if (at) at->QueryInterface(IID_IRawElementProviderSimple, reinterpret_cast<void**>(&atSimple)), at->Release();
        CHECK(atSimple && stringOf(atSimple, UIA_NamePropertyId) == "OK");
        if (atSimple) atSimple->Release();
        at = nullptr;  // in the list, on its item: the item
        if (fragmentRoot) fragmentRoot->ElementProviderFromPoint(origin.x + 20, origin.y + 425, &at);
        atSimple = nullptr;
        if (at) at->QueryInterface(IID_IRawElementProviderSimple, reinterpret_cast<void**>(&atSimple)), at->Release();
        CHECK(atSimple && stringOf(atSimple, UIA_NamePropertyId) == "Item");
        if (atSimple) atSimple->Release();
    });
    CHECK(requested(1, SemanticsAction::Click));
    // Focus: on a button, which Tab goes to; not on a label.
    auto setFocus = [&](const char* name) {
        withProvider(name, [&](IRawElementProviderSimple* p) {
            Ref<IRawElementProviderFragment> fragment;
            p->QueryInterface(IID_IRawElementProviderFragment, reinterpret_cast<void**>(fragment.out()));
            CHECK(fragment && SUCCEEDED(fragment->SetFocus()));
        });
    };
    setFocus("OK");
    CHECK(requested(1, SemanticsAction::Focus));
    setFocus("Item");
    CHECK(requests().empty());
    withProvider("Item", [&](IRawElementProviderSimple* p) { CHECK(numberOf(p, UIA_IsKeyboardFocusablePropertyId) == 0); });
    CHECK(notified > 0);  // the main loop woken
    // A checkbox: toggled.
    withProvider("Agree", [&](IRawElementProviderSimple* p) {
        auto* toggle = static_cast<IToggleProvider*>(pattern(p, UIA_TogglePatternId, IID_IToggleProvider));
        CHECK(toggle);
        if (!toggle) return;
        ToggleState state = ToggleState_On;
        toggle->get_ToggleState(&state);
        CHECK(state == ToggleState_Off && SUCCEEDED(toggle->Toggle()));
        toggle->Release();
        CHECK(pattern(p, UIA_InvokePatternId, IID_IInvokeProvider) == nullptr);
    });
    CHECK(requested(2, SemanticsAction::Click));
    // A tab: selected.
    withProvider("Tab", [&](IRawElementProviderSimple* p) {
        auto* item = static_cast<ISelectionItemProvider*>(pattern(p, UIA_SelectionItemPatternId, IID_ISelectionItemProvider));
        CHECK(item);
        if (!item) return;
        BOOL selected = TRUE;
        item->get_IsSelected(&selected);
        CHECK(!selected && SUCCEEDED(item->Select()));
        item->Release();
    });
    CHECK(requested(8, SemanticsAction::Click));
    // A text field: its value, set; focused.
    withProvider("Name", [&](IRawElementProviderSimple* p) {
        CHECK(numberOf(p, UIA_IsKeyboardFocusablePropertyId) == 1 && numberOf(p, UIA_IsPasswordPropertyId) == 0);
        auto* value = static_cast<IValueProvider*>(pattern(p, UIA_ValuePatternId, IID_IValueProvider));
        CHECK(value);
        if (!value) return;
        BSTR text = nullptr;
        value->get_Value(&text);
        CHECK(narrow(text) == "héllo");
        BOOL readOnly = TRUE;
        value->get_IsReadOnly(&readOnly);
        CHECK(!readOnly && SUCCEEDED(value->SetValue(L"süt")));
        value->Release();
        auto all = requests();
        CHECK(all.size() == 1 && all[0].id == 3 && all[0].action == SemanticsAction::SetText && all[0].text == "süt");
        Ref<IRawElementProviderFragment> fragment;
        p->QueryInterface(IID_IRawElementProviderFragment, reinterpret_cast<void**>(fragment.out()));
        CHECK(fragment && SUCCEEDED(fragment->SetFocus()));
        CHECK(requested(3, SemanticsAction::Focus));
    });
    // A password field: what is typed isn't told.
    withProvider("Password", [&](IRawElementProviderSimple* p) {
        CHECK(numberOf(p, UIA_IsPasswordPropertyId) == 1);
        auto* value = static_cast<IValueProvider*>(pattern(p, UIA_ValuePatternId, IID_IValueProvider));
        BSTR text = nullptr;
        if (value) value->get_Value(&text), value->Release();
        CHECK(narrow(text) == "•••");
    });
    // A slider: its range, set.
    withProvider("Volume", [&](IRawElementProviderSimple* p) {
        CHECK(stringOf(p, UIA_ItemStatusPropertyId) == "3");
        auto* range = static_cast<IRangeValueProvider*>(pattern(p, UIA_RangeValuePatternId, IID_IRangeValueProvider));
        CHECK(range);
        if (!range) return;
        double value = 0, maximum = 0, small = 0;
        BOOL readOnly = TRUE;
        range->get_Value(&value), range->get_Maximum(&maximum), range->get_SmallChange(&small), range->get_IsReadOnly(&readOnly);
        CHECK(value == 3 && maximum == 10 && small == 2 && !readOnly);
        CHECK(SUCCEEDED(range->SetValue(7.0)));
        CHECK(FAILED(range->SetValue(11.0)));  // out of its range
        range->Release();
    });
    {
        auto all = requests();
        CHECK(all.size() == 1 && all[0].id == 4 && all[0].action == SemanticsAction::SetProgress && all[0].argument == 7);
    }
    // A list: scrolled.
    withProvider("List", [&](IRawElementProviderSimple* p) {
        auto* scroll = static_cast<IScrollProvider*>(pattern(p, UIA_ScrollPatternId, IID_IScrollProvider));
        CHECK(scroll && SUCCEEDED(scroll->Scroll(ScrollAmount_NoAmount, ScrollAmount_LargeDecrement)));
        if (scroll) scroll->Release();
    });
    CHECK(requested(5, SemanticsAction::ScrollBackward));
    // Up, and to the one before.
    auto neighbour = [&](const char* name, NavigateDirection direction) {
        std::string out;
        withProvider(name, [&](IRawElementProviderSimple* p) {
            Ref<IRawElementProviderFragment> fragment, other;
            p->QueryInterface(IID_IRawElementProviderFragment, reinterpret_cast<void**>(fragment.out()));
            if (fragment) fragment->Navigate(direction, other.out());
            Ref<IRawElementProviderSimple> simple;
            if (other) other->QueryInterface(IID_IRawElementProviderSimple, reinterpret_cast<void**>(simple.out()));
            out = simple ? stringOf(simple.p, UIA_NamePropertyId) : "(none)";
        });
        return out;
    };
    CHECK(neighbour("Item", NavigateDirection_Parent) == "List");
    CHECK(neighbour("Agree", NavigateDirection_PreviousSibling) == "OK");
    CHECK(neighbour("OK", NavigateDirection_PreviousSibling) == "(none)");
    CHECK(neighbour("Title", NavigateDirection_NextSibling) == "Card" && neighbour("Card", NavigateDirection_NextSibling) == "(none)");
    CHECK(neighbour("List", NavigateDirection_LastChild) == "Item 2");
    CHECK(neighbour("List", NavigateDirection_FirstChild) == "Item");
    withProvider("Title", [&](IRawElementProviderSimple* p) {
        CHECK(numberOf(p, UIA_HeadingLevelPropertyId) == 80051 && numberOf(p, UIA_ControlTypePropertyId) == UIA_TextControlTypeId);
    });
    // A label with something in it: a group.
    withProvider("Card", [&](IRawElementProviderSimple* p) { CHECK(numberOf(p, UIA_ControlTypePropertyId) == UIA_GroupControlTypeId); });

    // What changed is raised.
    Heard heard;
    auto* handler = new Handler(heard);
    PROPERTYID properties[] = {UIA_NamePropertyId, UIA_ToggleToggleStatePropertyId, UIA_ValueValuePropertyId,
                               UIA_RangeValueValuePropertyId, UIA_IsEnabledPropertyId, UIA_SelectionItemIsSelectedPropertyId};
    SAFEARRAY* propertyArray = SafeArrayCreateVector(VT_I4, 0, 6);
    for (LONG i = 0; i < 6; ++i) SafeArrayPutElement(propertyArray, &i, &properties[i]);
    HRESULT registered[] = {
        uia->AddPropertyChangedEventHandler(window.p, TreeScope_Subtree, nullptr, handler, propertyArray),
        uia->AddAutomationEventHandler(UIA_LiveRegionChangedEventId, window.p, TreeScope_Subtree, nullptr, handler),
        uia->AddFocusChangedEventHandler(nullptr, handler),
        uia->AddStructureChangedEventHandler(window.p, TreeScope_Subtree, nullptr, handler),
        uia->AddAutomationEventHandler(UIA_SelectionItem_ElementSelectedEventId, window.p, TreeScope_Subtree, nullptr, handler),
    };
    SafeArrayDestroy(propertyArray);
    // Wine has no property-changed or structure-changed handlers: those events are heard on Windows.
    bool propertyEvents = registered[0] != E_NOTIMPL, structureEvents = registered[3] != E_NOTIMPL;
    if (!propertyEvents || !structureEvents) std::printf("  (no property or structure handlers here: those events aren't heard)\n");
    for (HRESULT r : registered) CHECK(SUCCEEDED(r) || r == E_NOTIMPL);
    IRawElementProviderSimple* item = walk(rootFragment.p, "Item");
    auto next = testTree();
    next[0].label = "Done", next[0].liveRegion = LiveRegionMode::Polite;
    next[1].checked = true;
    next[2].value = "süt", next[2].focused = true;
    next[3].range->current = 5;
    next[7].checked = true;
    next[1].enabled = false;
    next.erase(next.begin() + 5);  // the list's item
    bridge.publish(next, 2);
    std::vector<std::string> expected = {"property Done 30005 Done", "event Done 20024", "property Agree 30086 1",
                                         "property Name 30045 süt", "property Volume 30047 5", "property Tab 30079 true",
                                         "event Tab 20012", "focus Name", "structure List 2", "property Agree 30010 false"};
    pump(2000, [&] {
        for (const auto& line : expected)
            if (!heard.has(line)) return false;
        return true;
    });
    std::erase_if(expected, [&](const std::string& line) {
        return (!propertyEvents && line.starts_with("property")) || (!structureEvents && line.starts_with("structure"));
    });
    for (const auto& line : expected) {
        CHECK(heard.has(line));
        if (!heard.has(line)) std::printf("    not heard: %s\n", line.c_str());
    }
    // Focus where the tree has it; a tab already selected, a checkbox disabled: nothing asked.
    {
        Ref<IRawElementProviderFragmentRoot> fragmentRoot;
        root->QueryInterface(IID_IRawElementProviderFragmentRoot, reinterpret_cast<void**>(fragmentRoot.out()));
        Ref<IRawElementProviderFragment> focused;
        if (fragmentRoot) fragmentRoot->GetFocus(focused.out());
        Ref<IRawElementProviderSimple> simple;
        if (focused) focused->QueryInterface(IID_IRawElementProviderSimple, reinterpret_cast<void**>(simple.out()));
        CHECK(simple && stringOf(simple.p, UIA_NamePropertyId) == "Name");
    }
    withProvider("Tab", [&](IRawElementProviderSimple* p) {
        auto* item = static_cast<ISelectionItemProvider*>(pattern(p, UIA_SelectionItemPatternId, IID_ISelectionItemProvider));
        CHECK(item && SUCCEEDED(item->Select()));
        if (item) item->Release();
    });
    withProvider("Agree", [&](IRawElementProviderSimple* p) {
        CHECK(numberOf(p, UIA_IsEnabledPropertyId) == 0 && numberOf(p, UIA_IsKeyboardFocusablePropertyId) == 0);
        auto* toggle = static_cast<IToggleProvider*>(pattern(p, UIA_TogglePatternId, IID_IToggleProvider));
        CHECK(toggle && toggle->Toggle() == HRESULT(UIA_E_ELEMENTNOTENABLED));
        if (toggle) toggle->Release();
    });
    CHECK(requests().empty());
    // A node gone: what was held of it says so.
    CHECK(item != nullptr);
    if (item) {
        VARIANT gone;
        VariantInit(&gone);
        CHECK(item->GetPropertyValue(UIA_NamePropertyId, &gone) == HRESULT(UIA_E_ELEMENTNOTAVAILABLE));
        item->Release();
    }
    uia->RemoveAllEventHandlers();
    handler->Release();
}

#if KOMPOZ_WEBVIEW2
// WebView's engine on Edge WebView2, in a window of the test's: a page drawn into the frames at the
// image's own corner wherever the WebView is in the window (its colors where the page has them),
// its title, a click on it, a script run, the JS bridge's message, a navigation the interceptor
// stops, cookies set, read and removed.
void webView2ShowsPages() {
    std::printf("WebView2\n");
    WNDCLASSW wc{};
    wc.lpfnWndProc = DefWindowProcW;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = L"KompozWebViewTest";
    RegisterClassW(&wc);
    HWND hwnd = CreateWindowExW(0, wc.lpszClassName, L"WebView", WS_OVERLAPPEDWINDOW, 100, 50, 500, 400, nullptr, nullptr, wc.hInstance, nullptr);
    ShowWindow(hwnd, SW_SHOW);
    webview2::init();
    webview2::setWindow(hwnd);
    std::string title, jsMessage, console;
    std::vector<std::string> asked;
    int frames = 0;
    bool finished = false;
    detail::WebEngine* engine = nullptr;
    detail::WebEngine::Events events{
        .frame = [&] { frames++; },
        .loading = [&](LoadingState s) { finished = s.isFinished(); },
        .titleChanged = [&](std::string t) { title = std::move(t); },
        .jsMessage = [&](std::string m) { jsMessage = std::move(m); },
        .console = [&](std::string level, std::string content, std::optional<std::string>, int) { console = level + " " + content; },
        .navigation =
            [&](WebRequest request, std::function<void(bool)> decide) {
                asked.push_back(request.url);
                decide(request.url.find("blocked") == std::string::npos);
            },
    };
    auto made = detail::makeWebEngine(events, [](std::function<void()> f) { f(); });
    CHECK(made != nullptr);
    if (!made) return;
    engine = made.get();
    // (100 px across the image's left, red past it, a button on the red: at 30, 20 in the window)
    engine->resize(200, 100, 1);
    engine->place(30, 20);
    engine->load(WebContent::Data{.data = "<html><head><title>Kompoz</title></head>"
                                          "<body style='margin:0;background:#ff0000'><div style='width:100px;height:100px;background:#0000ff'></div>"
                                          "<button style='position:absolute;left:120px;top:10px;width:60px;height:40px' "
                                          "onclick=\"document.title='clicked'\">x</button>"
                                          "<input id=i style='position:absolute;left:110px;top:55px;width:80px;height:25px'></body></html>",
                                  .baseUrl = "https://kompoz.test/page"});
    auto pixel = [&](int x, int y) {
        std::vector<uint8_t> rgba;
        int w = 0, h = 0;
        if (!engine->lastFrame(rgba, w, h) || x >= w || y >= h) return std::array<int, 3>{-1, -1, -1};
        const uint8_t* p = rgba.data() + (size_t(y) * size_t(w) + size_t(x)) * 4;
        return std::array<int, 3>{p[0], p[1], p[2]};
    };
    auto alike = [](std::array<int, 3> a, std::array<int, 3> b) {
        return std::abs(a[0] - b[0]) < 24 && std::abs(a[1] - b[1]) < 24 && std::abs(a[2] - b[2]) < 24;
    };
    bool drawn = pump(30000, [&] { return title == "Kompoz" && alike(pixel(50, 50), {0, 0, 255}) && alike(pixel(190, 95), {255, 0, 0}); });
    std::printf("  frames %d, title '%s', (50, 50) %d %d %d, (190, 95) %d %d %d\n", frames, title.c_str(), pixel(50, 50)[0], pixel(50, 50)[1],
                pixel(50, 50)[2], pixel(190, 95)[0], pixel(190, 95)[1], pixel(190, 95)[2]);
    CHECK(drawn);
    CHECK(alike(pixel(2, 2), {0, 0, 255}));  // (the page's corner at the image's)
    // A click on the button.
    engine->pointer(detail::WebEngine::PointerKind::Move, 150, 30, 1, {}, 0);
    engine->pointer(detail::WebEngine::PointerKind::Press, 150, 30, 1, {}, 1);
    engine->pointer(detail::WebEngine::PointerKind::Release, 150, 30, 1, {}, 1);
    CHECK(pump(10000, [&] { return title == "clicked"; }));
    // A script's value, as JSON.
    std::string value;
    engine->evaluateJavaScript("1 + 2", [&](std::string v) { value = std::move(v); });
    CHECK(pump(10000, [&] { return value == "3"; }));
    // Typing: the field clicked, keys typed into the window that has the focus (WebView2's own).
    SetForegroundWindow(hwnd);
    engine->pointer(detail::WebEngine::PointerKind::Press, 150, 67, 1, {}, 1);
    engine->pointer(detail::WebEngine::PointerKind::Release, 150, 67, 1, {}, 1);
    pump(1000);
    for (WORD key : {WORD('K'), WORD('Z')}) {
        INPUT in[2]{};
        in[0].type = in[1].type = INPUT_KEYBOARD;
        in[0].ki.wVk = in[1].ki.wVk = key;
        in[1].ki.dwFlags = KEYEVENTF_KEYUP;
        SendInput(2, in, sizeof(INPUT));
    }
    std::string typed;
    CHECK(pump(10000, [&] {
        engine->evaluateJavaScript("document.getElementById('i').value", [&](std::string v) { typed = std::move(v); });
        return typed == "\"kz\"";
    }));
    std::printf("  typed %s (focus %p, window %p)\n", typed.c_str(), static_cast<void*>(GetFocus()), static_cast<void*>(hwnd));
    // The console's messages.
    engine->setConsoleCapture(true);
    engine->evaluateJavaScript("console.log('merhaba', 2)", {});
    CHECK(pump(10000, [&] { return console == "log merhaba 2"; }));
    // Its page kept for the saved state.
    CHECK(engine->saveState().has_value());
    // The JS bridge's message.
    engine->setJsBridge("kmpJsBridge");
    engine->evaluateJavaScript("window.kmpJsBridge.callNative('Greet', 'hi', function () {})", {});
    CHECK(pump(10000, [&] { return jsMessage.find("\"methodName\":\"Greet\"") != std::string::npos; }));
    // A navigation the interceptor stops: asked, and the page stays.
    engine->setIntercepting(true);
    engine->evaluateJavaScript("location.href = 'https://example.com/blocked'", {});
    CHECK(pump(10000, [&] { return std::find(asked.begin(), asked.end(), "https://example.com/blocked") != asked.end(); }));
    pump(1000);
    CHECK(title == "clicked");
    // Cookies: set, read, removed.
    auto store = detail::webCookieStore();
    CHECK(store != nullptr);
    if (store) {
        bool set = false;
        std::optional<std::vector<Cookie>> got, left;
        store->set("https://example.com", Cookie{.name = "kompoz", .value = "1"}, [&] { set = true; });
        CHECK(pump(20000, [&] { return set; }));
        store->get("https://example.com", [&](std::vector<Cookie> c) { got = std::move(c); });
        CHECK(pump(10000, [&] { return got.has_value(); }));
        if (got)
            for (const Cookie& c : *got) std::printf("  cookie %s=%s %s %s\n", c.name.c_str(), c.value.c_str(), c.domain.value_or("").c_str(), c.path.value_or("").c_str());
        CHECK(got && got->size() == 1 && (*got)[0].name == "kompoz" && (*got)[0].value == "1");
        bool removed = false;
        store->remove("https://example.com", [&] { removed = true; });
        CHECK(pump(10000, [&] { return removed; }));
        store->get("https://example.com", [&](std::vector<Cookie> c) { left = std::move(c); });
        CHECK(pump(10000, [&] { return left.has_value(); }));
        CHECK(left && left->empty());
    }
    made.reset();
    DestroyWindow(hwnd);
}
#endif

// Whether Windows has a sound output (a default render endpoint).
bool hasSoundOutput() {
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    Microsoft::WRL::ComPtr<IMMDeviceEnumerator> devices;
    Microsoft::WRL::ComPtr<IMMDevice> device;
    bool has = SUCCEEDED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, IID_PPV_ARGS(&devices))) &&
               SUCCEEDED(devices->GetDefaultAudioEndpoint(eRender, eConsole, &device));
    CoUninitialize();
    return has;
}

} // namespace
// (the shared checks at file scope: they include standard headers; they use this file's CHECK)
#include "test_offline_downloads.hpp"
#include "test_video_thumbnails.hpp"
namespace {

// The media player's engine on Media Foundation's Media Engine: a little H.264 and AAC movie
// (tests/data/red.mp4: red, 64x48, 24 fps, two seconds, stereo at 44.1 kHz) opened (what is known
// of it, its first frame red), scaled, sought, looped by the engine, played to its end at twice the
// speed; over HTTP with request headers (through the proxy); tests/data/tracks.mp4's two sound
// tracks (eng, tur) listed and chosen; a file that isn't media, and one that isn't there, said so.
void videoIsPlayedByMediaFoundation() {
    std::printf("video played by Media Foundation\n");
    namespace fs = std::filesystem;
    video_mf::init();
    std::unique_ptr<detail::PlaybackEngine> engine = detail::makePlaybackEngine({});
    CHECK(engine != nullptr);
    if (!engine) return;
    CHECK(engine->assetUri("v.mp4") == platform::programDirectory() + "v.mp4");
    auto heard = std::make_shared<SessionHeard>();
    std::unique_ptr<detail::PlaybackSession> session = engine->open(KOMPOZ_TEST_DATA "red.mp4", heard, {});
    std::vector<uint8_t> rgba;
    int w = 0, h = 0;
    // Opened: paused on its first frame, what it is told.
    CHECK(heard->until([&] { return heard->info && heard->frames > 0; }, 10));
    if (heard->info) {
        const detail::MediaInfo& i = *heard->info;
        std::printf("  %dx%d, %lld ms, %.1f fps, %d channels at %d Hz, %s\n", i.width, i.height, (long long)i.durationMs, i.frameRate.value_or(0),
                    i.audioChannels.value_or(0), i.audioSampleRate.value_or(0), i.mimeType.value_or("?").c_str());
        CHECK(i.width == 64 && i.height == 48 && std::abs(i.durationMs - 2000) < 100 && i.hasAudio);
        CHECK(i.frameRate && std::abs(*i.frameRate - 24) < 0.01f && i.audioChannels == 2 && i.audioSampleRate == 44100);
    }
    CHECK(session->lastFrame(rgba, w, h) && w == 64 && h == 48 && rgba.size() == 64u * 48 * 4);
    if (rgba.size() >= 4) CHECK(rgba[0] > 200 && rgba[1] < 60 && rgba[2] < 60 && rgba[3] == 255);  // (red, opaque)
    {
        std::lock_guard l(heard->lock);
        CHECK(heard->tracks.size() == 2 && heard->tracks[0].type == TrackType::VIDEO && heard->tracks[1].type == TrackType::AUDIO &&
              heard->tracks[1].selected);
    }
    // Scaled down for a smaller surface, played: its frames that size, counted.
    session->setOutputSize(32, 24);
    session->play();
    CHECK(heard->until([&] { return session->lastFrame(rgba, w, h) && w == 32 && h == 24; }, 3));
    // Sought while paused: there once it says so, the frame shown that one's.
    session->pause();
    session->seekTo(1000);
    CHECK(heard->until([&] { return heard->seeks > 0; }, 5));
    CHECK(heard->until([&] { return std::abs(session->positionMs() - 1000) < 50; }, 1));
    CHECK(heard->until([&] { auto at = session->displayedFrameMs(); return at && std::abs(*at - 1000) <= 42; }, 2));
    CHECK(session->stats().renderedFrames > 0);
    // Looped by the engine: from near its end around to the start, said as a loop, not an end.
    session->setLooping(true);
    session->seekTo(1800);
    CHECK(heard->until([&] { return heard->seeks > 1; }, 5));
    session->play();
    CHECK(heard->until([&] { return heard->loops > 0; }, 5));
    CHECK(heard->ends == 0);
    session->pause();
    session->setLooping(false);
    // From the start at twice the speed: at its end in about a second.
    int seeks = heard->seeks;
    session->seekTo(0);
    CHECK(heard->until([&] { return heard->seeks > seeks; }, 5));
    session->setRate(2);
    auto start = std::chrono::steady_clock::now();
    session->play();
    CHECK(heard->until([&] { return heard->ends > 0; }, 5));
    double took = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    std::printf("  at its end in %.2f s at twice the speed\n", took);
    CHECK(took < 1.6);
    CHECK(!heard->error);
    session->release();
    // The audio effects, on a 440 Hz tone: the effect every engine carries, given the tone itself
    // (it needs no sound output; CI's Windows has none), and a session's own on the movie's tone
    // where there is one: the level measured after them; +6 dB of loudness 6 dB up, a -12 dB band
    // on 440 Hz 12 dB down, the same band on 5 kHz nothing.
    {
        MFStartup(MF_VERSION);
        auto effectLevel = [](float gainDb, std::vector<EqualizerBand> bands) {
            Microsoft::WRL::ComPtr<video_mf::AudioEffectMft> effect;
            effect.Attach(new video_mf::AudioEffectMft());
            effect->effects.set(gainDb, std::move(bands));
            Microsoft::WRL::ComPtr<IMFMediaType> type;
            MFCreateMediaType(&type);
            type->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio);
            type->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_Float);
            type->SetUINT32(MF_MT_AUDIO_NUM_CHANNELS, 2);
            type->SetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, 44100);
            type->SetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE, 32);
            type->SetUINT32(MF_MT_AUDIO_BLOCK_ALIGNMENT, 8);
            type->SetUINT32(MF_MT_AUDIO_AVG_BYTES_PER_SECOND, 44100 * 8);
            if (FAILED(effect->SetInputType(0, type.Get(), 0)) || FAILED(effect->SetOutputType(0, type.Get(), 0))) return -300.f;
            for (int chunk = 0, at = 0; chunk < 10; ++chunk) {  // (a second, in tenths)
                Microsoft::WRL::ComPtr<IMFMediaBuffer> buffer;
                MFCreateMemoryBuffer(4410 * 8, &buffer);
                BYTE* data = nullptr;
                buffer->Lock(&data, nullptr, nullptr);
                auto* s = reinterpret_cast<float*>(data);
                for (int i = 0; i < 4410; ++i, ++at) s[2 * i] = s[2 * i + 1] = float(0.1 * std::sin(2 * 3.14159265358979 * 440 * at / 44100));
                buffer->Unlock();
                buffer->SetCurrentLength(4410 * 8);
                Microsoft::WRL::ComPtr<IMFSample> sample;
                MFCreateSample(&sample);
                sample->AddBuffer(buffer.Get());
                if (FAILED(effect->ProcessInput(0, sample.Get(), 0))) return -400.f;
                MFT_OUTPUT_DATA_BUFFER output{};
                DWORD status = 0;
                if (FAILED(effect->ProcessOutput(0, 1, &output, &status))) return -500.f;
                if (output.pSample) output.pSample->Release();
            }
            return effect->effects.levelDb().value_or(-200);
        };
        float flat = effectLevel(0, {}), louder = effectLevel(6, {}), cut = effectLevel(0, {{440, -12}}), away = effectLevel(0, {{5000, -12}});
        std::printf("  the effect's level %.2f dB; +6 dB loudness %.2f, -12 dB at 440 Hz %.2f, at 5 kHz %.2f\n", flat, louder, cut, away);
        CHECK(flat > -40 && flat < 0);
        CHECK(std::abs(louder - flat - 6) < 0.3 && std::abs(cut - flat + 12) < 0.5 && std::abs(away - flat) < 0.3);
        MFShutdown();
    }
    if (!hasSoundOutput()) {
        std::printf("  (no sound output here: a session's effects not measured)\n");
    } else {
        auto effectsHeard = std::make_shared<SessionHeard>();
        session = engine->open(KOMPOZ_TEST_DATA "red.mp4", effectsHeard, {});
        CHECK(effectsHeard->until([&] { return effectsHeard->info.has_value(); }, 10));
        session->setLooping(true);
        session->setAudioEffects(0, {});
        session->play();
        auto level = [&] {
            std::this_thread::sleep_for(std::chrono::milliseconds(400));  // (buffers through the new ones)
            return session->outputLevelDb().value_or(-200);
        };
        level();  // (the sound settled first: its first buffers start it)
        float flat = level();
        session->setAudioEffects(6, {});
        float louder = level();
        session->setAudioEffects(0, {{440, -12}});
        float cut = level();
        session->setAudioEffects(0, {{5000, -12}});
        float away = level();
        std::printf("  level %.2f dB; +6 dB loudness %.2f, -12 dB at 440 Hz %.2f, at 5 kHz %.2f\n", flat, louder, cut, away);
        CHECK(flat > -40 && flat < 0);
        CHECK(std::abs(louder - flat - 6) < 0.3 && std::abs(cut - flat + 12) < 0.5 && std::abs(away - flat) < 0.3);
        session->release();
    }
    // Over HTTP with request headers: through the proxy, the server given them.
    {
        std::ifstream in(KOMPOZ_TEST_DATA "red.mp4", std::ios::binary);
        TestHttpServer server(std::string(std::istreambuf_iterator<char>(in), {}));
        auto overHttp = std::make_shared<SessionHeard>();
        session = engine->open(server.url("/movies/red.mp4"), overHttp, {{"Authorization", "Bearer k"}});
        CHECK(overHttp->until([&] { return overHttp->info && overHttp->frames > 0; }, 10));
        CHECK(server.header("authorization") == "Bearer k" && !overHttp->error);
        session->release();
    }
    // HLS and DASH (tests/data/hls, tests/data/dash: red.mp4's movie in segments of a second) over
    // HTTP with request headers (through the proxy: the playlists and the segments given them): what
    // is known of it, its first frame red, played to its end.
    {
        auto files = TestHttpServer::folder(KOMPOZ_TEST_DATA "hls", "/hls");
        files.merge(TestHttpServer::folder(KOMPOZ_TEST_DATA "dash", "/dash"));
        TestHttpServer server(std::move(files));
        for (const char* manifest : {"/hls/master.m3u8", "/dash/red.mpd"}) {
            auto streamHeard = std::make_shared<SessionHeard>();
            session = engine->open(server.url(manifest), streamHeard, {{"X-Kompoz", "1"}});
            CHECK(streamHeard->until([&] { return (streamHeard->info && streamHeard->frames > 0) || streamHeard->error; }, 10));
            if (streamHeard->error) std::printf("  %s: %s\n", manifest, streamHeard->error->second.c_str());
            if (streamHeard->info) {
                std::printf("  %s: %dx%d, %lld ms\n", manifest, streamHeard->info->width, streamHeard->info->height, (long long)streamHeard->info->durationMs);
                // (Media Foundation makes an HLS stream's decoder, and the size it says, 1920x1080 here:
                // its variants' own size not told)
                bool hls = std::string(manifest).ends_with(".m3u8");
                CHECK((hls ? streamHeard->info->width > 0 && streamHeard->info->height > 0 : streamHeard->info->width == 64 && streamHeard->info->height == 48) &&
                      std::abs(streamHeard->info->durationMs - 2000) < 150);
            }
            CHECK(streamHeard->until([&] { return session->lastFrame(rgba, w, h) && rgba.size() >= 4 && rgba[0] > 200 && rgba[1] < 60 && rgba[2] < 60; }, 3));
            session->play();
            CHECK(streamHeard->until([&] { return streamHeard->ends > 0; }, 6));
            CHECK(!streamHeard->error);
            session->release();
        }
        std::vector<std::string> paths = server.paths();
        for (const std::string& path : paths) std::printf("  asked %s\n", path.c_str());
        CHECK(std::count(paths.begin(), paths.end(), std::string("/hls/red1.ts")) > 0);
        CHECK(server.header("x-kompoz") == "1");
    }
    downloadsArePlayedOffline(*engine, fs::temp_directory_path() / "kompoz-downloads-test");  // (WinINet downloading)
    thumbnailsAreTheFramesAtTheirTimes(pollUntil);
    // The system's media controls (SMTC, on the session's hidden window): the state read back from
    // the controls of that window, closed once released.
    {
        smtc::init();
        std::shared_ptr<PlatformMediaSession> media = platformMediaSession();
        media->start([](SessionCommand) {});
        media->update({.title = "Sintel", .artist = "Blender", .playing = true, .positionMs = 12000, .durationMs = 52000, .hasNext = true});
        HWND window = static_cast<HWND>(smtc::windowOf(*media));
        CHECK(window != nullptr);
        Microsoft::WRL::ComPtr<ISystemMediaTransportControlsInterop> interop;
        Microsoft::WRL::ComPtr<ABI::Windows::Media::ISystemMediaTransportControls> controls;
        HSTRING name = nullptr;
        WindowsCreateString(L"Windows.Media.SystemMediaTransportControls", 42, &name);
        bool got = window && SUCCEEDED(RoGetActivationFactory(name, IID_PPV_ARGS(&interop))) && SUCCEEDED(interop->GetForWindow(window, IID_PPV_ARGS(&controls)));
        WindowsDeleteString(name);
        if (!got) std::printf("  (no System Media Transport Controls here)\n");
        if (got) {
            auto status = [&] {
                ABI::Windows::Media::MediaPlaybackStatus st{};
                controls->get_PlaybackStatus(&st);
                return int(st);
            };
            auto title = [&] {
                Microsoft::WRL::ComPtr<ABI::Windows::Media::ISystemMediaTransportControlsDisplayUpdater> display;
                Microsoft::WRL::ComPtr<ABI::Windows::Media::IVideoDisplayProperties> video;
                HSTRING t = nullptr;
                std::wstring out;
                if (SUCCEEDED(controls->get_DisplayUpdater(&display)) && SUCCEEDED(display->get_VideoProperties(&video)) && SUCCEEDED(video->get_Title(&t))) {
                    UINT32 n = 0;
                    const wchar_t* raw = WindowsGetStringRawBuffer(t, &n);
                    out.assign(raw, n);
                    WindowsDeleteString(t);
                }
                return out;
            };
            CHECK(pollUntil([&] { return status() == ABI::Windows::Media::MediaPlaybackStatus_Playing && title() == L"Sintel"; }, 5));
            boolean next = FALSE, previous = TRUE;
            controls->get_IsNextEnabled(&next);
            controls->get_IsPreviousEnabled(&previous);
            std::printf("  SMTC: status %d, title shown %d, next %d, previous %d\n", status(), int(title() == L"Sintel"), int(next), int(previous));
            CHECK(next && !previous);
            media->update({.title = "Sintel", .playing = false, .positionMs = 20000, .durationMs = 52000});
            CHECK(pollUntil([&] { return status() == ABI::Windows::Media::MediaPlaybackStatus_Paused; }, 5));
        }
        media->release();
        if (got) CHECK(pollUntil([&] {
            ABI::Windows::Media::MediaPlaybackStatus st{};
            controls->get_PlaybackStatus(&st);
            return st == ABI::Windows::Media::MediaPlaybackStatus_Closed;
        }, 5));
    }
    // Tracks: two sound tracks, the engine's default playing, the other chosen, then the default again.
    auto tracksHeard = std::make_shared<SessionHeard>();
    session = engine->open(KOMPOZ_TEST_DATA "tracks.mp4", tracksHeard, {});
    auto audio = [&] {
        std::vector<MediaTrack> out;
        for (const MediaTrack& t : tracksHeard->tracks)
            if (t.type == TrackType::AUDIO) out.push_back(t);
        return out;
    };
    CHECK(tracksHeard->until([&] { return tracksHeard->info && audio().size() == 2; }, 10));
    std::string second;
    size_t first = 0;
    {
        std::lock_guard l(tracksHeard->lock);
        for (const MediaTrack& t : tracksHeard->tracks)
            std::printf("  track %s %s %s%s\n", t.id.c_str(), t.label.value_or("").c_str(), t.language.value_or("").c_str(), t.selected ? " (selected)" : "");
        std::vector<MediaTrack> a = audio();
        if (a.size() == 2) {
            CHECK(a[0].selected != a[1].selected);
            first = a[0].selected ? 0 : 1;
            second = a[1 - first].id;
        }
    }
    session->selectTrack(second);
    CHECK(tracksHeard->until([&] { auto a = audio(); return a.size() == 2 && !a[first].selected && a[1 - first].selected; }, 5));
    session->clearTrackSelection(TrackType::AUDIO);
    CHECK(tracksHeard->until([&] { auto a = audio(); return a.size() == 2 && a[first].selected && !a[1 - first].selected; }, 5));
    session->release();
    // Not media: the source's error (not recognised); not there: the source's too.
    fs::path dir = fs::temp_directory_path() / ("kompoz-video-" + std::to_string(GetCurrentProcessId()));
    fs::create_directories(dir);
    fs::path text = dir / "notes.txt";
    std::ofstream(text) << "not a video at all, just some words";
    auto notMedia = std::make_shared<SessionHeard>();
    session = engine->open(text.string(), notMedia, {});
    CHECK(notMedia->until([&] { return notMedia->error.has_value(); }, 5));
    CHECK(notMedia->error && notMedia->error->first == detail::SessionErrorKind::Source);
    if (notMedia->error) std::printf("  not media: %s\n", notMedia->error->second.c_str());
    session->release();
    auto missing = std::make_shared<SessionHeard>();
    session = engine->open((dir / "missing.mp4").string(), missing, {});
    CHECK(missing->until([&] { return missing->error.has_value(); }, 5));
    CHECK(missing->error && missing->error->first == detail::SessionErrorKind::Source);
    session.reset();
    fs::remove_all(dir);
}

} // namespace

int main() {
    setvbuf(stdout, nullptr, _IOLBF, 0);  // what failed seen before a crash
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    uiaBridgeServesTheTree();
    CoUninitialize();
    videoIsPlayedByMediaFoundation();
#if KOMPOZ_WEBVIEW2
    // (WebView2 on a thread of its own, single-threaded COM's, as a UI thread)
    std::thread([] {
        OleInitialize(nullptr);
        webView2ShowsPages();
        OleUninitialize();
    }).join();
#endif
    std::printf("%d checks, %d failed\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
