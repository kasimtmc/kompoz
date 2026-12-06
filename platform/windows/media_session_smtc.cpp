// The System Media Transport Controls (media_session_smtc.hpp), through WinRT's ABI (no C++/WinRT:
// MSVC's and MinGW's headers alike): each session a thread of its own with a hidden window, the
// controls got for it (ISystemMediaTransportControlsInterop), their buttons and seek requests turned
// into the session's commands (on WinRT's threads), its states shown there (on its own thread: the
// UI thread posts them).

#include "media_session_smtc.hpp"

#include <kompoz/media_session.hpp>

#include <windows.h>
#include <roapi.h>
#include <systemmediatransportcontrolsinterop.h>
#include <windows.foundation.h>
#include <windows.media.h>
#include <windows.storage.streams.h>
#include <winstring.h>
#include <wrl/client.h>

#include <atomic>
#include <functional>
#include <future>
#include <mutex>
#include <optional>
#include <string>
#include <thread>

namespace kompoz::smtc {

namespace {

using Microsoft::WRL::ComPtr;
namespace media = ABI::Windows::Media;
namespace foundation = ABI::Windows::Foundation;

std::wstring wide(const std::string& s) {
    if (s.empty()) return {};
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), nullptr, 0);
    std::wstring out(size_t(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), out.data(), n);
    return out;
}

// A WinRT string for the length of a call.
struct HString {
    HSTRING h = nullptr;
    explicit HString(const std::wstring& s) { WindowsCreateString(s.c_str(), UINT32(s.size()), &h); }
    ~HString() {
        if (h) WindowsDeleteString(h);
    }
    HString(const HString&) = delete;
    HString& operator=(const HString&) = delete;
};

foundation::TimeSpan span(int64_t ms) {
    foundation::TimeSpan t{};
    t.Duration = ms * 10000;  // (100 ns)
    return t;
}

// An event handler of WinRT's (TypedEventHandler<Sender, Args>): `f` called with its arguments, on
// whichever thread WinRT calls it (agile).
template <class Handler, class Sender, class Args>
struct EventHandler final : Handler, IAgileObject {
    std::atomic<ULONG> refs{1};
    std::function<void(Args*)> f;
    explicit EventHandler(std::function<void(Args*)> fn) : f(std::move(fn)) {}
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void** out) override {
        if (iid == __uuidof(IUnknown) || iid == __uuidof(Handler)) *out = static_cast<Handler*>(this);
        else if (iid == __uuidof(IAgileObject)) *out = static_cast<IAgileObject*>(this);
        else return *out = nullptr, E_NOINTERFACE;
        AddRef();
        return S_OK;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++refs; }
    ULONG STDMETHODCALLTYPE Release() override {
        ULONG n = --refs;
        if (n == 0) delete this;
        return n;
    }
    HRESULT STDMETHODCALLTYPE Invoke(Sender*, Args* args) override {
        if (f && args) f(args);
        return S_OK;
    }
};
using ButtonHandler = EventHandler<foundation::ITypedEventHandler<media::SystemMediaTransportControls*, media::SystemMediaTransportControlsButtonPressedEventArgs*>,
                                   media::ISystemMediaTransportControls, media::ISystemMediaTransportControlsButtonPressedEventArgs>;
using PositionHandler =
    EventHandler<foundation::ITypedEventHandler<media::SystemMediaTransportControls*, media::PlaybackPositionChangeRequestedEventArgs*>,
                 media::ISystemMediaTransportControls, media::IPlaybackPositionChangeRequestedEventArgs>;

constexpr UINT kShow = WM_APP + 1;  // (the session's thread: show the state)
constexpr const wchar_t* kClass = L"KompozMediaSession";

class SmtcSession final : public PlatformMediaSession {
public:
    ~SmtcSession() override { release(); }

    void start(std::function<void(SessionCommand)> onCommand) override {
        if (thread_.joinable() || released_) return;
        send_ = std::make_shared<std::function<void(SessionCommand)>>(std::move(onCommand));
        std::promise<void> ready;
        std::future<void> started = ready.get_future();
        thread_ = std::thread([this, &ready] { run(ready); });
        started.wait();
    }

    void update(const SessionState& state) override {
        {
            std::lock_guard lock(mutex_);
            pending_ = state;
        }
        if (window_) PostMessageW(window_, kShow, 0, 0);
    }

    void release() override {
        if (released_.exchange(true)) return;
        if (window_) PostMessageW(window_, WM_CLOSE, 0, 0);
        if (thread_.joinable()) thread_.join();
    }

private:
    // The session's thread: its window, the controls, then its messages until it closes.
    void run(std::promise<void>& ready) {
        HRESULT ro = RoInitialize(RO_INIT_SINGLETHREADED);
        WNDCLASSEXW c{};
        c.cbSize = sizeof c, c.lpfnWndProc = DefWindowProcW, c.hInstance = GetModuleHandleW(nullptr), c.lpszClassName = kClass;
        RegisterClassExW(&c);
        window_ = CreateWindowExW(0, kClass, L"", WS_OVERLAPPED, 0, 0, 0, 0, nullptr, nullptr, c.hInstance, nullptr);
        if (window_) open();
        ready.set_value();
        MSG m;
        while (window_ && GetMessageW(&m, nullptr, 0, 0) > 0) {
            if (m.hwnd == window_ && m.message == kShow) {
                show();
            } else if (m.hwnd == window_ && m.message == WM_CLOSE) {
                close();
                DestroyWindow(window_);
                window_ = nullptr;
            } else {
                TranslateMessage(&m);
                DispatchMessageW(&m);
            }
        }
        if (SUCCEEDED(ro)) RoUninitialize();
    }

    void open() {
        ComPtr<ISystemMediaTransportControlsInterop> interop;
        HString name(L"Windows.Media.SystemMediaTransportControls");
        if (FAILED(RoGetActivationFactory(name.h, IID_PPV_ARGS(&interop)))) return;
        if (FAILED(interop->GetForWindow(window_, IID_PPV_ARGS(&controls_)))) return;
        controls_->put_IsEnabled(TRUE);
        controls_->put_IsPlayEnabled(TRUE);
        controls_->put_IsPauseEnabled(TRUE);
        controls_->put_IsStopEnabled(TRUE);
        auto send = send_;
        auto* buttons = new ButtonHandler([send](media::ISystemMediaTransportControlsButtonPressedEventArgs* args) {
            media::SystemMediaTransportControlsButton b;
            if (FAILED(args->get_Button(&b))) return;
            switch (b) {
            case media::SystemMediaTransportControlsButton_Play: return (*send)(SessionCommand::Play{});
            case media::SystemMediaTransportControlsButton_Pause: return (*send)(SessionCommand::Pause{});
            case media::SystemMediaTransportControlsButton_Stop: return (*send)(SessionCommand::Stop{});
            case media::SystemMediaTransportControlsButton_Next: return (*send)(SessionCommand::Next{});
            case media::SystemMediaTransportControlsButton_Previous: return (*send)(SessionCommand::Previous{});
            case media::SystemMediaTransportControlsButton_FastForward: return (*send)(SessionCommand::SeekBy{10000});
            case media::SystemMediaTransportControlsButton_Rewind: return (*send)(SessionCommand::SeekBy{-10000});
            default: return;
            }
        });
        controls_->add_ButtonPressed(buttons, &buttonsToken_);
        buttons->Release();
        if (SUCCEEDED(controls_.As(&controls2_))) {
            auto* position = new PositionHandler([send](media::IPlaybackPositionChangeRequestedEventArgs* args) {
                foundation::TimeSpan at{};
                if (SUCCEEDED(args->get_RequestedPlaybackPosition(&at))) (*send)(SessionCommand::SeekTo{std::max<int64_t>(0, at.Duration / 10000)});
            });
            controls2_->add_PlaybackPositionChangeRequested(position, &positionToken_);
            position->Release();
        }
    }

    // The latest state shown: the status, the buttons, the title and artist (its picture where it
    // changed), the timeline.
    void show() {
        std::optional<SessionState> s;
        {
            std::lock_guard lock(mutex_);
            s = std::exchange(pending_, std::nullopt);
        }
        if (!s || !controls_) return;
        bool media = s->title || s->durationMs > 0;
        controls_->put_PlaybackStatus(!media ? media::MediaPlaybackStatus_Stopped : s->playing ? media::MediaPlaybackStatus_Playing : media::MediaPlaybackStatus_Paused);
        controls_->put_IsNextEnabled(s->hasNext);
        controls_->put_IsPreviousEnabled(s->hasPrevious);
        ComPtr<media::ISystemMediaTransportControlsDisplayUpdater> display;
        if (SUCCEEDED(controls_->get_DisplayUpdater(&display))) {
            bool shownBefore = shown_ && shown_->title == s->title && shown_->artist == s->artist && shown_->artworkUri == s->artworkUri;
            if (!shownBefore) {
                display->put_Type(media::MediaPlaybackType_Video);
                ComPtr<media::IVideoDisplayProperties> video;
                if (SUCCEEDED(display->get_VideoProperties(&video))) {
                    HString title(wide(s->title.value_or(""))), artist(wide(s->artist.value_or("")));
                    video->put_Title(title.h);
                    video->put_Subtitle(artist.h);
                }
                display->put_Thumbnail(s->artworkUri ? thumbnail(*s->artworkUri).Get() : nullptr);
                display->Update();
            }
        }
        if (controls2_) {
            ComPtr<IInspectable> made;
            HString name(L"Windows.Media.SystemMediaTransportControlsTimelineProperties");
            ComPtr<media::ISystemMediaTransportControlsTimelineProperties> timeline;
            if (SUCCEEDED(RoActivateInstance(name.h, &made)) && SUCCEEDED(made.As(&timeline))) {
                timeline->put_StartTime(span(0));
                timeline->put_MinSeekTime(span(0));
                timeline->put_EndTime(span(std::max<int64_t>(0, s->durationMs)));
                timeline->put_MaxSeekTime(span(std::max<int64_t>(0, s->durationMs)));
                timeline->put_Position(span(std::min(s->positionMs, std::max<int64_t>(s->durationMs, 0))));
                controls2_->UpdateTimelineProperties(timeline.Get());
            }
        }
        shown_ = s;
    }

    // A picture's reference: its URL (a path as a file:// one).
    ComPtr<ABI::Windows::Storage::Streams::IRandomAccessStreamReference> thumbnail(const std::string& uri) {
        std::wstring text = wide(uri);
        if (text.find(L"://") == std::wstring::npos) {
            for (wchar_t& ch : text)
                if (ch == L'\\') ch = L'/';
            text = L"file:///" + text;
        }
        ComPtr<foundation::IUriRuntimeClassFactory> uris;
        ComPtr<ABI::Windows::Storage::Streams::IRandomAccessStreamReferenceStatics> streams;
        ComPtr<foundation::IUriRuntimeClass> url;
        ComPtr<ABI::Windows::Storage::Streams::IRandomAccessStreamReference> out;
        HString uriClass(L"Windows.Foundation.Uri"), streamClass(L"Windows.Storage.Streams.RandomAccessStreamReference"), value(text);
        if (SUCCEEDED(RoGetActivationFactory(uriClass.h, IID_PPV_ARGS(&uris))) && SUCCEEDED(uris->CreateUri(value.h, &url)) &&
            SUCCEEDED(RoGetActivationFactory(streamClass.h, IID_PPV_ARGS(&streams))))
            streams->CreateFromUri(url.Get(), &out);
        return out;
    }

    void close() {
        if (!controls_) return;
        controls_->remove_ButtonPressed(buttonsToken_);
        if (controls2_) controls2_->remove_PlaybackPositionChangeRequested(positionToken_);
        controls_->put_PlaybackStatus(media::MediaPlaybackStatus_Closed);
        controls_->put_IsEnabled(FALSE);
        ComPtr<media::ISystemMediaTransportControlsDisplayUpdater> display;
        if (SUCCEEDED(controls_->get_DisplayUpdater(&display))) display->ClearAll();
        controls2_.Reset();
        controls_.Reset();
    }

public:
    HWND window() const { return window_; }

private:
    std::shared_ptr<std::function<void(SessionCommand)>> send_;
    std::thread thread_;
    std::atomic<bool> released_{false};
    std::atomic<HWND> window_{nullptr};
    std::mutex mutex_;
    std::optional<SessionState> pending_, shown_;
    ComPtr<media::ISystemMediaTransportControls> controls_;
    ComPtr<media::ISystemMediaTransportControls2> controls2_;
    EventRegistrationToken buttonsToken_{}, positionToken_{};
};

} // namespace

void init() {
    detail::setPlatformMediaSessionFactory([] { return std::make_shared<SmtcSession>(); });
}

void* windowOf(const PlatformMediaSession& session) {
    auto* s = dynamic_cast<const SmtcSession*>(&session);
    return s ? s->window() : nullptr;
}

} // namespace kompoz::smtc
