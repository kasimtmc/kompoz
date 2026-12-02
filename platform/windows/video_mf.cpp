// The video player's engine on Windows (videoplayer.hpp): Media Foundation's Media Engine (the one
// behind the browsers' <video>), in frame-server mode: it opens, decodes and plays the sound itself
// (the pitch kept at other speeds), and each new picture is transferred into a WIC bitmap the
// surface's size and handed over as RGBA. The engine lives on a thread of its own (COM's
// multithreaded apartment): the UI thread's calls and Media Foundation's events are queued to it,
// and it tells the UI thread what happened (VideoEngine::Events, through `post`).

#include "video_mf.hpp"

#include "../common/system.hpp"

#include <kompoz/videoplayer.hpp>

#include <mfapi.h>
#include <mferror.h>
#include <mfmediaengine.h>
#include <mfreadwrite.h>
#include <shlwapi.h>
#include <wincodec.h>
#include <wrl/client.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstring>
#include <deque>
#include <functional>
#include <future>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace kompoz::video_mf {

namespace {

using Microsoft::WRL::ComPtr;
using detail::VideoEngine;

// The presentation's MIME type and video bitrate (mfidl.h's MF_PD_MIME_TYPE and
// MF_PD_VIDEO_ENCODING_BITRATE, which MinGW-w64's lacks).
const GUID kPresentationMimeType = {0x6c990d37, 0xbb8e, 0x477a, {0x85, 0x98, 0x0d, 0x5d, 0x96, 0xfc, 0xd8, 0x8a}};
const GUID kPresentationVideoBitrate = {0x6c990d36, 0xbb8e, 0x477a, {0x85, 0x98, 0x0d, 0x5d, 0x96, 0xfc, 0xd8, 0x8a}};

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

// What Windows says of an HRESULT.
std::string describe(HRESULT hr) {
    wchar_t* text = nullptr;
    FormatMessageW(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, nullptr, DWORD(hr), 0,
                   reinterpret_cast<wchar_t*>(&text), 0, nullptr);
    std::string out = narrow(text);
    if (text) LocalFree(text);
    while (!out.empty() && (out.back() == '\n' || out.back() == '\r' || out.back() == ' ')) out.pop_back();
    char code[16];
    std::snprintf(code, sizeof code, "0x%08lX", static_cast<unsigned long>(hr));
    return out.empty() ? std::string(code) : out + " (" + code + ")";
}

bool isNetwork(const std::string& uri) {
    return uri.rfind("http://", 0) == 0 || uri.rfind("https://", 0) == 0 || uri.rfind("rtsp://", 0) == 0;
}

// A local file's path (a path, or a file:// URL's); empty for any other source.
std::wstring localPath(const std::string& source) {
    if (source.find("://") == std::string::npos) return wide(source);
    if (source.rfind("file://", 0) != 0) return {};
    std::vector<wchar_t> buffer(2084);
    DWORD length = DWORD(buffer.size());
    return SUCCEEDED(PathCreateFromUrlW(wide(source).c_str(), buffer.data(), &length, 0)) ? std::wstring(buffer.data()) : std::wstring();
}

// A URI as it is, a path as a file:// URL.
std::wstring urlOf(const std::string& source) {
    std::wstring w = wide(source);
    if (source.find("://") != std::string::npos) return w;
    if (w.size() > 2 && w[1] == L':') std::replace(w.begin(), w.end(), L'/', L'\\');  // (a drive's path, written with /)
    std::vector<wchar_t> buffer(2084);  // (INTERNET_MAX_URL_LENGTH)
    DWORD length = DWORD(buffer.size());
    return SUCCEEDED(UrlCreateFromPathW(w.c_str(), buffer.data(), &length, 0)) ? std::wstring(buffer.data()) : w;
}

// The engine's events, from Media Foundation's threads.
class Notify final : public IMFMediaEngineNotify {
public:
    explicit Notify(std::function<void(DWORD, DWORD_PTR, DWORD)> on) : on_(std::move(on)) {}
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void** out) override {
        if (iid == __uuidof(IUnknown) || iid == __uuidof(IMFMediaEngineNotify)) {
            *out = static_cast<IMFMediaEngineNotify*>(this);
            AddRef();
            return S_OK;
        }
        *out = nullptr;
        return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++refs_; }
    ULONG STDMETHODCALLTYPE Release() override {
        ULONG n = --refs_;
        if (n == 0) delete this;
        return n;
    }
    HRESULT STDMETHODCALLTYPE EventNotify(DWORD event, DWORD_PTR param1, DWORD param2) override {
        std::lock_guard lock(mutex_);
        if (on_) on_(event, param1, param2);
        return S_OK;
    }
    void stop() {  // (no more calls once it returns)
        std::lock_guard lock(mutex_);
        on_ = nullptr;
    }

private:
    std::atomic<ULONG> refs_{1};
    std::mutex mutex_;
    std::function<void(DWORD, DWORD_PTR, DWORD)> on_;
};

// What the engine's thread shares with the UI thread: the latest frame, and the events (told while
// the engine is there: `alive`).
struct Shared {
    VideoEngine::Events events;
    std::function<void(std::function<void()>)> post;
    std::mutex frameLock;
    std::vector<uint8_t> frame;
    int frameWidth = 0, frameHeight = 0;
    std::atomic<bool> framePosted{false}, tickPosted{false}, alive{true};

    void tell(std::function<void(Shared&)> f, const std::shared_ptr<Shared>& self) {
        std::weak_ptr<Shared> weak = self;
        post([weak, f = std::move(f)] {
            auto s = weak.lock();
            if (s && s->alive) f(*s);
        });
    }
};

class MfEngine final : public VideoEngine {
public:
    MfEngine(Events events, std::function<void(std::function<void()>)> post) : shared_(std::make_shared<Shared>()) {
        shared_->events = std::move(events);
        shared_->post = std::move(post);
        std::promise<bool> started;
        std::future<bool> ready = started.get_future();
        thread_ = std::thread([this, &started] { run(started); });
        ok_ = ready.get();
    }
    ~MfEngine() override {
        shared_->alive = false;
        {
            std::lock_guard lock(queueLock_);
            stopping_ = true;
        }
        wake_.notify_one();
        if (thread_.joinable()) thread_.join();
    }
    bool ok() const { return ok_; }

    void open(const std::string& uri) override {
        command([this, uri] { load(uri); });
    }
    void openAsset(const std::string& fileName) override { open(platform::programDirectory() + fileName); }
    void play() override {
        command([this] {
            if (!engine_) return;
            playing_ = true;
            engine_->Play();
            engine_->SetPlaybackRate(double(rate_));
        });
    }
    void pause() override {
        command([this] {
            if (!engine_) return;
            playing_ = false;
            engine_->Pause();
        });
    }
    void close() override {
        command([this] { unload(); });
        std::lock_guard lock(shared_->frameLock);
        shared_->frame.clear();
        shared_->frameWidth = shared_->frameHeight = 0;
    }
    void seek(double seconds) override {
        command([this, seconds] {
            if (!engine_ || !loaded_) return;
            seeking_ = true;
            if (FAILED(engine_->SetCurrentTime(std::max(0.0, seconds)))) {
                seeking_ = false;
                shared_->tell([](Shared& s) { if (s.events.seeked) s.events.seeked(); }, shared_);
            }
        });
    }
    void setVolume(float volume) override {
        command([this, volume] {
            if (engine_) engine_->SetVolume(double(volume));
        });
    }
    void setRate(float rate) override {
        command([this, rate] {
            rate_ = rate;
            if (!engine_) return;
            engine_->SetDefaultPlaybackRate(double(rate));  // (what playing goes back to, as a <video>'s)
            engine_->SetPlaybackRate(double(rate));
        });
    }
    double position() override { return position_.load(); }
    void setOutputSize(int width, int height) override {
        outWidth_ = width;
        outHeight_ = height;
        newSize_ = true;  // (the paused picture again, at the new size)
    }
    bool lastFrame(std::vector<uint8_t>& rgba, int& width, int& height) override {
        std::lock_guard lock(shared_->frameLock);
        if (shared_->frame.empty()) return false;
        rgba = shared_->frame;
        width = shared_->frameWidth, height = shared_->frameHeight;
        return true;
    }

private:
    void command(std::function<void()> f) {
        {
            std::lock_guard lock(queueLock_);
            queue_.push_back(std::move(f));
        }
        wake_.notify_one();
    }

    // ---- The engine's thread ----

    void run(std::promise<bool>& started) {
        HRESULT com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        bool mf = SUCCEEDED(MFStartup(MF_VERSION));
        bool ok = mf && create();
        started.set_value(ok);  // (`started` gone from here on)
        auto lastTick = std::chrono::steady_clock::now();
        while (true) {
            std::deque<std::function<void()>> now;
            {
                std::unique_lock lock(queueLock_);
                wake_.wait_for(lock, std::chrono::milliseconds(8), [&] { return !queue_.empty() || stopping_; });
                if (stopping_) break;
                now.swap(queue_);
            }
            for (auto& f : now) f();
            if (!engine_ || !loaded_) continue;
            position_ = engine_->GetCurrentTime();
            // A new picture (playing, or a seek's while paused), or the last one again at a new size.
            LONGLONG pts = 0;
            bool fresh = engine_->OnVideoStreamTick(&pts) == S_OK;
            hasFrame_ |= fresh;
            if (fresh || (newSize_.exchange(false) && hasFrame_)) transfer();  // (none before the decoder gives one)
            // Ten times a second while it plays: the slider and the times move without frames too, a song's.
            auto time = std::chrono::steady_clock::now();
            if (playing_ && !buffering_ && time - lastTick >= std::chrono::milliseconds(100) && !shared_->tickPosted.exchange(true)) {
                lastTick = time;
                shared_->tell(
                    [](Shared& s) {
                        s.tickPosted = false;
                        if (s.events.tick) s.events.tick();
                    },
                    shared_);
            }
        }
        if (notify_) notify_->stop();
        if (engine_) engine_->Shutdown();
        engine_.Reset();
        bitmap_.Reset();
        wic_.Reset();
        if (notify_) notify_->Release();
        if (mf) MFShutdown();
        if (SUCCEEDED(com)) CoUninitialize();
    }

    bool create() {
        ComPtr<IMFMediaEngineClassFactory> factory;
        if (FAILED(CoCreateInstance(CLSID_MFMediaEngineClassFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory)))) {
            platform::log("kompoz: video: no Media Foundation Media Engine here");
            return false;
        }
        notify_ = new Notify([this](DWORD event, DWORD_PTR p1, DWORD p2) { command([this, event, p1, p2] { onEvent(event, p1, p2); }); });
        ComPtr<IMFAttributes> attributes;
        MFCreateAttributes(&attributes, 2);
        attributes->SetUnknown(MF_MEDIA_ENGINE_CALLBACK, notify_);
        attributes->SetUINT32(MF_MEDIA_ENGINE_VIDEO_OUTPUT_FORMAT, 87);  // (DXGI_FORMAT_B8G8R8A8_UNORM: frame-server mode)
        HRESULT hr = factory->CreateInstance(0, attributes.Get(), &engine_);
        if (FAILED(hr)) {
            platform::log("kompoz: video: the Media Engine didn't start: " + describe(hr));
            return false;
        }
        engine_.As(&engineEx_);
        CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wic_));
        return wic_ != nullptr;
    }

    void load(const std::string& uri) {
        if (!engine_) return;
        uri_ = uri;
        opening_ = true;
        loaded_ = true;
        seeking_ = playing_ = buffering_ = false;
        failed_ = hasFrame_ = false;
        position_ = 0;
        std::wstring url = urlOf(uri);
        BSTR source = SysAllocString(url.c_str());
        engine_->Pause();  // (opened paused: the app plays it)
        HRESULT hr = engine_->SetSource(source);  // (loading from there, as a <video>'s src)
        SysFreeString(source);
        if (FAILED(hr)) fail(VideoPlayerError::SourceError{"Can't open " + uri + ": " + describe(hr)});
    }

    void unload() {
        if (!engine_ || !loaded_) return;
        loaded_ = opening_ = seeking_ = playing_ = buffering_ = false;
        engine_->Pause();
        engine_->SetSource(nullptr);  // (what it was reading let go; the errors that follow aren't told)
    }

    void fail(VideoPlayerError error) {
        opening_ = seeking_ = false;
        if (failed_) return;  // (one error an opening: what follows from it isn't told)
        failed_ = true;
        platform::log("kompoz: video: " + error.message());
        shared_->tell([error](Shared& s) { if (s.events.error) s.events.error(error); }, shared_);
    }

    void onEvent(DWORD event, DWORD_PTR param1, DWORD param2) {
        if (!loaded_) return;
        switch (event) {
        case MF_MEDIA_ENGINE_EVENT_CANPLAY:
            if (opening_) {  // opened: what is known of it
                opening_ = false;
                tellInfo();
            }
            break;
        case MF_MEDIA_ENGINE_EVENT_DURATIONCHANGE:
        case MF_MEDIA_ENGINE_EVENT_FORMATCHANGE:
            if (!opening_) tellInfo();
            break;
        case MF_MEDIA_ENGINE_EVENT_WAITING:
        case MF_MEDIA_ENGINE_EVENT_BUFFERINGSTARTED:
            if (!opening_ && !seeking_ && !buffering_) {
                buffering_ = true;
                shared_->tell([](Shared& s) { if (s.events.buffering) s.events.buffering(true); }, shared_);
            }
            break;
        case MF_MEDIA_ENGINE_EVENT_PLAYING:
        case MF_MEDIA_ENGINE_EVENT_BUFFERINGENDED:
        case MF_MEDIA_ENGINE_EVENT_CANPLAYTHROUGH:
            if (buffering_) {
                buffering_ = false;
                shared_->tell([](Shared& s) { if (s.events.buffering) s.events.buffering(false); }, shared_);
            }
            break;
        case MF_MEDIA_ENGINE_EVENT_SEEKED:
            if (seeking_) {
                seeking_ = false;
                position_ = engine_->GetCurrentTime();
                newSize_ = true;  // (its picture, if no new one is said to be there)
                shared_->tell([](Shared& s) { if (s.events.seeked) s.events.seeked(); }, shared_);
            }
            break;
        case MF_MEDIA_ENGINE_EVENT_ENDED:
            playing_ = false;
            position_ = engine_->GetCurrentTime();
            shared_->tell([](Shared& s) { if (s.events.ended) s.events.ended(); }, shared_);
            break;
        case MF_MEDIA_ENGINE_EVENT_ERROR: {
            auto code = static_cast<MF_MEDIA_ENGINE_ERR>(param1);
            HRESULT hr = HRESULT(param2);
            if (code == MF_MEDIA_ENGINE_ERR_ABORTED || code == MF_MEDIA_ENGINE_ERR_NOERROR) break;
            std::string message = describe(hr);
            // Not there (a file's, a server's), the network's, or what it is can't be played.
            std::wstring path = localPath(uri_);
            if (!path.empty() && GetFileAttributesW(path.c_str()) == INVALID_FILE_ATTRIBUTES) {
                fail(VideoPlayerError::SourceError{"No such file: " + uri_ + " (" + message + ")"});
            } else if (code == MF_MEDIA_ENGINE_ERR_NETWORK || HRESULT_FACILITY(hr) == FACILITY_WIN32 || hr == MF_E_NET_NOCONNECTION) {
                if (isNetwork(uri_)) fail(VideoPlayerError::NetworkError{message});
                else fail(VideoPlayerError::SourceError{message});
            } else if (code == MF_MEDIA_ENGINE_ERR_DECODE || code == MF_MEDIA_ENGINE_ERR_SRC_NOT_SUPPORTED) {
                fail(VideoPlayerError::CodecError{message});
            } else {
                fail(VideoPlayerError::UnknownError{message});
            }
            break;
        }
        default: break;
        }
    }

    // What is known of the media: the picture's size (as it shows: its height, the width its
    // aspect ratio gives), the duration, the streams' rate and kind, the sound's channels and rate.
    void tellInfo() {
        Info info;
        DWORD w = 0, h = 0;
        if (SUCCEEDED(engine_->GetNativeVideoSize(&w, &h)) && w > 0 && h > 0) {
            DWORD aspectX = 0, aspectY = 0;
            bool aspect = SUCCEEDED(engine_->GetVideoAspectRatio(&aspectX, &aspectY)) && aspectX > 0 && aspectY > 0;
            info.width = aspect ? int(std::lround(double(h) * aspectX / aspectY)) : int(w);
            info.height = int(h);
        }
        double duration = engine_->GetDuration();
        if (std::isfinite(duration) && duration > 0) info.duration = duration;
        if (engineEx_) {
            PROPVARIANT value;
            PropVariantInit(&value);
            if (SUCCEEDED(engineEx_->GetPresentationAttribute(kPresentationMimeType, &value)) && value.vt == VT_LPWSTR) info.mimeType = narrow(value.pwszVal);
            PropVariantClear(&value);
            if (SUCCEEDED(engineEx_->GetPresentationAttribute(kPresentationVideoBitrate, &value)) && value.vt == VT_UI4) info.bitrate = value.ulVal;
            PropVariantClear(&value);
            DWORD streams = 0;
            engineEx_->GetNumberOfStreams(&streams);
            for (DWORD i = 0; i < streams; ++i) {
                if (SUCCEEDED(engineEx_->GetStreamAttribute(i, MF_MT_FRAME_RATE, &value)) && value.vt == VT_UI8) {
                    UINT32 n = UINT32(value.uhVal.QuadPart >> 32), d = UINT32(value.uhVal.QuadPart);
                    if (n > 0 && d > 0) info.frameRate = float(n) / float(d);
                }
                PropVariantClear(&value);
                if (SUCCEEDED(engineEx_->GetStreamAttribute(i, MF_MT_AUDIO_NUM_CHANNELS, &value)) && value.vt == VT_UI4) info.audioChannels = int(value.ulVal);
                PropVariantClear(&value);
                if (SUCCEEDED(engineEx_->GetStreamAttribute(i, MF_MT_AUDIO_SAMPLES_PER_SECOND, &value)) && value.vt == VT_UI4)
                    info.audioSampleRate = int(value.ulVal);
                PropVariantClear(&value);
            }
        }
        // (a local file's streams as its source reader has them, where the engine doesn't say)
        if (info.frameRate <= 0 || info.audioChannels <= 0) streamsOf(uri_, info);
        shared_->tell([info](Shared& s) { if (s.events.info) s.events.info(info); }, shared_);
        newSize_ = true;  // (the first picture, paused on it)
    }

    // A local file's first video stream's frame rate and first audio stream's channels and rate,
    // from its native media types (Media Foundation's source reader).
    static void streamsOf(const std::string& uri, Info& info) {
        if (localPath(uri).empty()) return;
        ComPtr<IMFSourceReader> reader;
        if (FAILED(MFCreateSourceReaderFromURL(urlOf(uri).c_str(), nullptr, &reader))) return;
        for (DWORD stream = 0;; ++stream) {
            ComPtr<IMFMediaType> type;
            if (FAILED(reader->GetNativeMediaType(stream, 0, &type))) break;
            GUID major{};
            type->GetGUID(MF_MT_MAJOR_TYPE, &major);
            if (major == MFMediaType_Video && info.frameRate <= 0) {
                UINT32 n = 0, d = 0;
                if (SUCCEEDED(MFGetAttributeRatio(type.Get(), MF_MT_FRAME_RATE, &n, &d)) && n > 0 && d > 0) info.frameRate = float(n) / float(d);
            } else if (major == MFMediaType_Audio && info.audioChannels <= 0) {
                info.audioChannels = int(MFGetAttributeUINT32(type.Get(), MF_MT_AUDIO_NUM_CHANNELS, 0));
                info.audioSampleRate = int(MFGetAttributeUINT32(type.Get(), MF_MT_AUDIO_SAMPLES_PER_SECOND, 0));
            }
        }
    }

    // The current picture into a bitmap the asked size (not bigger than the picture: the GPU
    // scales up), handed over as RGBA, the UI thread told once until it reads one.
    void transfer() {
        DWORD w = 0, h = 0;
        if (FAILED(engine_->GetNativeVideoSize(&w, &h)) || w == 0 || h == 0) return;
        int width = int(w), height = int(h);
        int askedW = outWidth_, askedH = outHeight_;
        if (askedW > 0 && askedH > 0 && askedW < width && askedH < height) width = askedW, height = askedH;
        if (!bitmap_ || bitmapWidth_ != width || bitmapHeight_ != height) {
            bitmap_.Reset();
            if (FAILED(wic_->CreateBitmap(UINT(width), UINT(height), GUID_WICPixelFormat32bppBGRA, WICBitmapCacheOnDemand, &bitmap_))) return;
            bitmapWidth_ = width, bitmapHeight_ = height;
        }
        RECT target{0, 0, width, height};
        MFARGB black{0, 0, 0, 255};
        if (FAILED(engine_->TransferVideoFrame(bitmap_.Get(), nullptr, &target, &black))) return;
        WICRect all{0, 0, width, height};
        ComPtr<IWICBitmapLock> lock;
        if (FAILED(bitmap_->Lock(&all, WICBitmapLockRead, &lock))) return;
        UINT stride = 0, size = 0;
        BYTE* pixels = nullptr;
        lock->GetStride(&stride);
        lock->GetDataPointer(&size, &pixels);
        if (!pixels) return;
        {
            std::lock_guard frame(shared_->frameLock);
            shared_->frame.resize(size_t(width) * size_t(height) * 4);
            for (int y = 0; y < height; ++y) {
                const BYTE* in = pixels + size_t(y) * stride;
                uint8_t* out = shared_->frame.data() + size_t(y) * size_t(width) * 4;
                for (int x = 0; x < width; ++x, in += 4, out += 4) out[0] = in[2], out[1] = in[1], out[2] = in[0], out[3] = 255;
            }
            shared_->frameWidth = width, shared_->frameHeight = height;
        }
        if (!shared_->framePosted.exchange(true))
            shared_->tell(
                [](Shared& s) {
                    s.framePosted = false;
                    if (s.events.frame) s.events.frame();
                },
                shared_);
    }

    std::shared_ptr<Shared> shared_;
    std::thread thread_;
    bool ok_ = false;
    std::mutex queueLock_;
    std::condition_variable wake_;
    std::deque<std::function<void()>> queue_;
    bool stopping_ = false;
    std::atomic<double> position_{0};
    std::atomic<int> outWidth_{0}, outHeight_{0};
    std::atomic<bool> newSize_{false};
    // (the engine's thread's)
    ComPtr<IMFMediaEngine> engine_;
    ComPtr<IMFMediaEngineEx> engineEx_;
    ComPtr<IWICImagingFactory> wic_;
    ComPtr<IWICBitmap> bitmap_;
    int bitmapWidth_ = 0, bitmapHeight_ = 0;
    Notify* notify_ = nullptr;
    std::string uri_;
    bool loaded_ = false, opening_ = false, seeking_ = false, playing_ = false, buffering_ = false, failed_ = false;
    bool hasFrame_ = false;  // (the decoder has given a picture since it was opened)
    float rate_ = 1;
};

} // namespace

void init() {
    detail::setVideoEngineFactory(
        [](VideoEngine::Options, VideoEngine::Events events, std::function<void(std::function<void()>)> post) -> std::unique_ptr<VideoEngine> {
            auto engine = std::make_unique<MfEngine>(std::move(events), std::move(post));
            if (!engine->ok()) return nullptr;
            return engine;
        });
}

} // namespace kompoz::video_mf
