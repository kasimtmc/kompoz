// The video player's engine on Windows (media_playback.hpp's PlaybackEngine, as Nucleus's
// WindowsPlaybackEngine): a session per source, each Media Foundation's Media Engine (the one behind
// the browsers' <video>) in frame-server mode: it opens, decodes and plays the sound itself (the
// pitch kept at other speeds), loops by itself, and each new picture is transferred into a WIC
// bitmap the surface's size and handed over as RGBA. A session's engine lives on a thread of its own
// (COM's multithreaded apartment): the UI thread's calls and Media Foundation's events are queued
// to it, and it says what happened (the session's listener, from that thread). Request headers go
// through the loopback proxy (header_proxy.hpp): the Media Engine sends none of an app's.

#include "video_mf.hpp"

#include "../common/header_proxy.hpp"
#include "../common/system.hpp"

#include <kompoz/videoplayer.hpp>

#include "audio_effect_mft.hpp"  // (after Kompoz's headers: rpcndr.h defines `small`)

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
#include <map>
#include <optional>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace kompoz::video_mf {

namespace {

using Microsoft::WRL::ComPtr;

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

// The presentation's and the streams' attributes MinGW-w64's mfidl.h lacks.
const GUID kPresentationAudioBitrate = {0x6c990d35, 0xbb8e, 0x477a, {0x85, 0x98, 0x0d, 0x5d, 0x96, 0xfc, 0xd8, 0x8a}};

using detail::MediaInfo;
using detail::PlaybackSession;
using detail::SessionErrorKind;
using detail::SessionListener;

// A seek the engine doesn't answer with SEEKED (some containers): over once it no longer seeks.
constexpr auto kSeekSettle = std::chrono::milliseconds(250);
// A paused seek is over once the frame at its target is shown; if none comes, it is issued again
// (through another position: the same time again does nothing), a few times (Nucleus's).
constexpr auto kFrameRetry = std::chrono::milliseconds(300);
constexpr int kFrameRetries = 3;
constexpr int64_t kFrameTolerance = 250, kDetour = 1000;

std::string attributeString(IMFMediaEngineEx* ex, DWORD stream, REFGUID key) {
    PROPVARIANT v;
    PropVariantInit(&v);
    std::string out;
    HRESULT hr = stream == MAXDWORD ? ex->GetPresentationAttribute(key, &v) : ex->GetStreamAttribute(stream, key, &v);
    if (SUCCEEDED(hr) && v.vt == VT_LPWSTR && v.pwszVal) out = narrow(v.pwszVal);
    PropVariantClear(&v);
    return out;
}
uint64_t attributeNumber(IMFMediaEngineEx* ex, DWORD stream, REFGUID key) {
    PROPVARIANT v;
    PropVariantInit(&v);
    uint64_t out = 0;
    HRESULT hr = stream == MAXDWORD ? ex->GetPresentationAttribute(key, &v) : ex->GetStreamAttribute(stream, key, &v);
    if (SUCCEEDED(hr)) {
        if (v.vt == VT_UI8) out = v.uhVal.QuadPart;
        else if (v.vt == VT_UI4) out = v.ulVal;
    }
    PropVariantClear(&v);
    return out;
}
bool isMajor(IMFMediaEngineEx* ex, DWORD stream, REFGUID major) {
    PROPVARIANT v;
    PropVariantInit(&v);
    bool out = SUCCEEDED(ex->GetStreamAttribute(stream, MF_MT_MAJOR_TYPE, &v)) && v.vt == VT_CLSID && v.puuid && *v.puuid == major;
    PropVariantClear(&v);
    return out;
}

// What kind of error it is (Nucleus's classify): not there, not readable or not recognised, and a
// server's refusal, the source's; what is recognised but can't be decoded, the coding's; the
// connection's, the network's.
SessionErrorKind classify(MF_MEDIA_ENGINE_ERR code, HRESULT hr) {
    switch (hr) {
    case HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND):
    case HRESULT_FROM_WIN32(ERROR_PATH_NOT_FOUND):
    case HRESULT_FROM_WIN32(ERROR_ACCESS_DENIED):
    case HRESULT_FROM_WIN32(ERROR_INVALID_NAME):
    case MF_E_UNSUPPORTED_SCHEME:
    case MF_E_UNSUPPORTED_BYTESTREAM_TYPE:
    case MF_E_INVALID_FILE_FORMAT: return SessionErrorKind::Source;
    case MF_E_TOPO_CODEC_NOT_FOUND:
    case MF_E_UNSUPPORTED_FORMAT:
    case MF_E_INVALIDMEDIATYPE:
    case MF_E_TRANSFORM_NOT_POSSIBLE_FOR_CURRENT_MEDIATYPE_COMBINATION: return SessionErrorKind::Codec;
    default: break;
    }
    if (hr == HRESULT(0xC00D0035)) return SessionErrorKind::Network;  // (NS_E_SERVER_NOT_FOUND: a host that refuses or doesn't answer)
    if ((ULONG(hr) & 0xFFFF0000) == 0x80190000) return SessionErrorKind::Source;  // (HTTP_E_STATUS_*: the server answered)
    if ((ULONG(hr) & 0xFFFF0000) == 0x80072000 || hr == MF_E_NET_TIMEOUT || hr == MF_E_NETWORK_RESOURCE_FAILURE)
        return SessionErrorKind::Network;  // (WinINet's and WinHTTP's: the connection)
    switch (code) {
    case MF_MEDIA_ENGINE_ERR_NETWORK: return SessionErrorKind::Network;
    case MF_MEDIA_ENGINE_ERR_DECODE: return SessionErrorKind::Codec;
    case MF_MEDIA_ENGINE_ERR_SRC_NOT_SUPPORTED: return SessionErrorKind::Source;
    default: return SessionErrorKind::Unknown;
    }
}

class MfSession final : public PlaybackSession {
public:
    MfSession(const std::string& uri, std::shared_ptr<SessionListener> listener, const std::map<std::string, std::string>& headers, bool audioOnly)
        : listener_(std::move(listener)), uri_(uri), audioOnly_(audioOnly) {
        // A local file that isn't there: said before the engine sees it (it would say less).
        if (std::wstring path = localPath(uri); !path.empty() && GetFileAttributesW(path.c_str()) == INVALID_FILE_ATTRIBUTES) {
            listener_->onError(SessionErrorKind::Source, "No such file: " + uri);
            return;
        }
        std::string source = platform::proxiedUri(uri, headers);
        std::promise<bool> started;
        std::future<bool> ready = started.get_future();
        thread_ = std::thread([this, &started, source] { run(started, source); });
        ready.get();
    }
    ~MfSession() override { release(); }

    void play() override {
        command([this] {
            playing_ = true;
            frameWanted_ = -1;
            engine_->Play();
            engine_->SetPlaybackRate(double(rate_));  // (as the default rate: play went back to 1x)
        });
    }
    void pause() override {
        command([this] {
            playing_ = false;
            engine_->Pause();
        });
    }
    void seekTo(int64_t positionMs) override {
        position_ = positionMs;
        command([this, positionMs] {
            if (seekPending_) queuedSeek_ = positionMs;  // (issued once the one in flight lands: the engine drops one issued mid-seek)
            else issueSeek(positionMs);
        });
    }
    void setVolume(float volume) override {
        command([this, volume] { engine_->SetVolume(double(volume)); });
    }
    void setRate(float rate) override {
        command([this, rate] {
            rate_ = rate;
            engine_->SetDefaultPlaybackRate(double(rate));  // (what playing goes back to, as a <video>'s)
            engine_->SetPlaybackRate(double(rate));
        });
    }
    bool loopsNatively() const override { return true; }
    void setLooping(bool looping) override {
        command([this, looping] {
            looping_ = looping;
            engine_->SetLoop(looping);  // (it wraps by itself, without a gap)
        });
    }
    // "a:<stream>": that sound stream. The picture's is the engine's; no text tracks are offered
    // (IMFTimedText proved unreliable to Nucleus).
    void selectTrack(const std::string& id) override {
        if (id.size() < 3 || id.rfind("a:", 0) != 0) return;
        DWORD chosen = DWORD(std::strtoul(id.c_str() + 2, nullptr, 10));
        command([this, chosen] { selectAudio(chosen); });
    }
    void clearTrackSelection(TrackType type) override {
        if (type == TrackType::AUDIO) command([this] { selectAudio(defaultAudio_); });
    }
    void setAudioEffects(float loudnessGainDb, const std::vector<EqualizerBand>& bands) override {
        command([this, loudnessGainDb, bands] {
            gainDb_ = loudnessGainDb, bands_ = bands;
            if (effect_) effect_->effects.set(loudnessGainDb, bands);
        });
    }
    std::optional<float> outputLevelDb() const override {
        std::lock_guard lock(effectLock_);
        return effectLevel_;
    }
    int64_t positionMs() override { return position_; }
    std::optional<std::pair<int64_t, int64_t>> seekableMs() override {
        int64_t a = seekableStart_, b = seekableEnd_;
        if (a < 0 || b <= a) return std::nullopt;
        return std::pair{a, b};
    }
    std::optional<int64_t> displayedFrameMs() override {
        int64_t at = presented_;
        return at >= 0 ? std::optional<int64_t>(at) : std::nullopt;
    }
    PlaybackStats stats() override { return {.renderedFrames = rendered_, .droppedFrames = dropped_, .bufferedAheadMs = bufferedAhead_}; }
    void setOutputSize(int width, int height) override {
        outWidth_ = width;
        outHeight_ = height;
        newSize_ = true;  // (the paused picture again, at the new size)
    }
    bool lastFrame(std::vector<uint8_t>& rgba, int& width, int& height) override {
        std::lock_guard lock(frameLock_);
        if (frame_.empty()) return false;
        rgba = frame_;
        width = frameWidth_, height = frameHeight_;
        return true;
    }
    void release() override {
        {
            std::lock_guard lock(queueLock_);
            if (stopping_) return;
            stopping_ = true;
        }
        wake_.notify_one();
        if (thread_.joinable()) thread_.join();  // (nothing said once it is done)
    }

private:
    void command(std::function<void()> f) {
        {
            std::lock_guard lock(queueLock_);
            if (stopping_) return;
            queue_.push_back([this, f = std::move(f)] {
                if (engine_) f();
            });
        }
        wake_.notify_one();
    }

    // ---- The engine's thread ----

    void run(std::promise<bool>& started, const std::string& source) {
        HRESULT com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        bool mf = SUCCEEDED(MFStartup(MF_VERSION));
        std::string failure;
        bool ok = mf && create(failure);
        started.set_value(ok);  // (`started` gone from here on)
        if (!ok) {
            listener_->onError(SessionErrorKind::Unknown, failure.empty() ? "Media Foundation didn't start" : failure);
        } else {
            std::wstring url = urlOf(source);
            BSTR bstr = SysAllocString(url.c_str());
            HRESULT hr = engine_->SetSource(bstr);  // (loading from there, as a <video>'s src)
            SysFreeString(bstr);
            if (FAILED(hr)) fail(SessionErrorKind::Source, "Can't open " + uri_ + ": " + describe(hr));
        }
        auto lastStats = std::chrono::steady_clock::now();
        while (true) {
            std::deque<std::function<void()>> now;
            {
                std::unique_lock lock(queueLock_);
                wake_.wait_for(lock, std::chrono::milliseconds(4), [&] { return !queue_.empty() || stopping_; });
                if (stopping_) break;
                now.swap(queue_);
            }
            for (auto& f : now) f();
            if (!engine_ || !ready_ || failed_) continue;
            step();
            if (auto t = std::chrono::steady_clock::now(); t - lastStats >= std::chrono::milliseconds(100)) {
                lastStats = t;
                updateStats();
            }
        }
        if (notify_) notify_->stop();
        if (engine_) engine_->Shutdown();
        engineEx_.Reset();
        engine_.Reset();
        effect_.Reset();
        bitmap_.Reset();
        wic_.Reset();
        if (notify_) notify_->Release();
        if (mf) MFShutdown();
        if (SUCCEEDED(com)) CoUninitialize();
    }

    bool create(std::string& failure) {
        ComPtr<IMFMediaEngineClassFactory> factory;
        if (FAILED(CoCreateInstance(CLSID_MFMediaEngineClassFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory)))) {
            failure = "No Media Foundation Media Engine here";
            return false;
        }
        notify_ = new Notify([this](DWORD event, DWORD_PTR p1, DWORD p2) {
            std::lock_guard lock(queueLock_);
            if (stopping_) return;
            queue_.push_back([this, event, p1, p2] { onEvent(event, p1, p2); });
            wake_.notify_one();
        });
        ComPtr<IMFAttributes> attributes;
        MFCreateAttributes(&attributes, 2);
        attributes->SetUnknown(MF_MEDIA_ENGINE_CALLBACK, notify_);
        attributes->SetUINT32(MF_MEDIA_ENGINE_VIDEO_OUTPUT_FORMAT, 87);  // (DXGI_FORMAT_B8G8R8A8_UNORM: frame-server mode)
        // (an audio player: the sound's streams only, the picture never decoded)
        HRESULT hr = factory->CreateInstance(audioOnly_ ? MF_MEDIA_ENGINE_AUDIOONLY : 0, attributes.Get(), &engine_);
        if (FAILED(hr)) {
            failure = "The Media Engine didn't start: " + describe(hr);
            return false;
        }
        engine_.As(&engineEx_);
        // The audio effects (the loudness, the equalizer, the output's level) in every engine, before
        // its source; optional: a source whose sound can't go through it plays without it.
        if (engineEx_) {
            effect_.Attach(new AudioEffectMft());
            if (FAILED(engineEx_->InsertAudioEffect(effect_.Get(), TRUE))) effect_.Reset();
            else effect_->effects.set(gainDb_, bands_);
        }
        engine_->SetAutoPlay(FALSE);
        engine_->SetLoop(FALSE);  // (setLooping's)
        engine_->SetPreload(MF_MEDIA_ENGINE_PRELOAD_AUTOMATIC);
        CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wic_));
        if (!wic_) failure = "No WIC imaging factory";
        return wic_ != nullptr;
    }

    void fail(SessionErrorKind kind, std::string message) {
        if (failed_) return;  // (one error: what follows from it isn't said)
        failed_ = true;
        platform::log("kompoz: video: " + message);
        listener_->onError(kind, std::move(message));
    }

    void issueSeek(int64_t ms) {
        seekPending_ = true;
        seekIssuedAt_ = std::chrono::steady_clock::now();
        if (!playing_ && !audioOnly_) {
            if (frameWanted_ != ms) frameRetries_ = 0;
            frameWanted_ = ms;
            frameWantedSince_.reset();
        }
        if (engineEx_) engineEx_->SetCurrentTimeEx(double(ms) / 1000, MF_MEDIA_ENGINE_SEEK_MODE_NORMAL);
        else engine_->SetCurrentTime(double(ms) / 1000);
        position_ = ms;
    }

    void selectAudio(DWORD chosen) {
        if (!engineEx_ || chosen == MAXDWORD) return;
        DWORD streams = 0;
        engineEx_->GetNumberOfStreams(&streams);
        if (chosen >= streams || !isMajor(engineEx_.Get(), chosen, MFMediaType_Audio)) return;
        for (DWORD i = 0; i < streams; ++i)
            if (isMajor(engineEx_.Get(), i, MFMediaType_Audio)) engineEx_->SetStreamSelection(i, i == chosen);
        engineEx_->ApplyStreamSelections();
        reportTracks();
    }

    // Each turn of the loop while it is open: the seeks' bookkeeping, a live stream's window, the
    // position, a new picture.
    void step() {
        auto now = std::chrono::steady_clock::now();
        if (seekPending_ && !engine_->IsSeeking() && now - seekIssuedAt_ > kSeekSettle) {
            seekPending_ = false;
            if (queuedSeek_ < 0) listener_->onSeekCompleted(position_);
        }
        if (queuedSeek_ >= 0 && !seekPending_) {
            int64_t queued = queuedSeek_;
            queuedSeek_ = -1;
            issueSeek(queued);
        }
        if (!std::isfinite(engine_->GetDuration())) {  // (a live stream: its seekable window, the DVR's)
            ComPtr<IMFMediaTimeRange> range;
            double a = 0, b = 0;
            if (SUCCEEDED(engine_->GetSeekable(&range)) && range && range->GetLength() > 0 && SUCCEEDED(range->GetStart(0, &a)) &&
                SUCCEEDED(range->GetEnd(range->GetLength() - 1, &b))) {
                seekableStart_ = int64_t(a * 1000), seekableEnd_ = int64_t(b * 1000);
            }
        }
        if (!seekPending_ && queuedSeek_ < 0) {
            double t = engine_->GetCurrentTime();
            if (std::isfinite(t)) position_ = int64_t(std::llround(t * 1000));
        }
        // A new picture (playing, or a seek's while paused), or the last one again at a new size.
        LONGLONG pts = 0;
        bool fresh = !audioOnly_ && engine_->OnVideoStreamTick(&pts) == S_OK;
        bool shown = false;
        if (fresh) {
            hasFrame_ = true;
            if ((shown = transfer())) {
                ++rendered_;
                if (pts >= 0) presented_ = (pts + 9999) / 10000;  // (100 ns units, rounded up: the frame containing it is this one)
            }
        } else if (newSize_.exchange(false) && hasFrame_) {
            transfer();  // (none before the decoder gives one: the first was black)
        }
        if (frameWanted_ >= 0 && (playing_ || (shown && std::llabs(presented_ - frameWanted_) <= kFrameTolerance))) {
            frameWanted_ = -1;
        } else if (frameWanted_ >= 0 && !seekPending_ && queuedSeek_ < 0) {
            if (!frameWantedSince_) {
                frameWantedSince_ = now;
            } else if (now - *frameWantedSince_ > kFrameRetry) {
                if (frameRetries_++ < kFrameRetries) {
                    int64_t detour = frameWanted_ >= kDetour ? 0 : frameWanted_ + kDetour;
                    seekPending_ = true;
                    seekIssuedAt_ = now;
                    queuedSeek_ = frameWanted_;
                    frameWantedSince_.reset();
                    if (engineEx_) engineEx_->SetCurrentTimeEx(double(detour) / 1000, MF_MEDIA_ENGINE_SEEK_MODE_NORMAL);
                    else engine_->SetCurrentTime(double(detour) / 1000);
                } else {
                    frameWanted_ = -1;
                }
            }
        }
    }

    // The frames dropped, and how far the buffered range holding the position reaches past it.
    void updateStats() {
        if (engineEx_) {
            PROPVARIANT v;
            PropVariantInit(&v);
            if (SUCCEEDED(engineEx_->GetStatistics(MF_MEDIA_ENGINE_STATISTIC_FRAMES_DROPPED, &v))) {
                if (v.vt == VT_UI4) dropped_ = int64_t(v.ulVal);
                else if (v.vt == VT_UI8) dropped_ = int64_t(v.uhVal.QuadPart);
            }
            PropVariantClear(&v);
        }
        double now = engine_->GetCurrentTime();
        ComPtr<IMFMediaTimeRange> ranges;
        int64_t ahead = 0;
        if (std::isfinite(now) && SUCCEEDED(engine_->GetBuffered(&ranges)) && ranges) {
            for (DWORD i = 0; i < ranges->GetLength(); ++i) {
                double a = 0, b = 0;
                if (SUCCEEDED(ranges->GetStart(i, &a)) && SUCCEEDED(ranges->GetEnd(i, &b)) && a <= now + 0.001 && now <= b) ahead = int64_t((b - now) * 1000);
            }
        }
        bufferedAhead_ = ahead;
        if (effect_) {
            std::lock_guard lock(effectLock_);
            effectLevel_ = effect_->effects.levelDb();
        }
    }

    void onEvent(DWORD event, DWORD_PTR param1, DWORD param2) {
        if (failed_) return;
        switch (event) {
        case MF_MEDIA_ENGINE_EVENT_CANPLAY:
            if (!ready_) {  // opened: what is known of it, its tracks; its first picture shown
                ready_ = true;
                reportReady();
                reportTracks();
                newSize_ = true;
            }
            break;
        case MF_MEDIA_ENGINE_EVENT_FORMATCHANGE:
            if (ready_) {
                auto [w, h] = shownSize();
                if (w != lastWidth_ || h != lastHeight_) {
                    lastWidth_ = w, lastHeight_ = h;
                    listener_->onVideoSize(w, h);
                    reportTracks();
                }
            }
            break;
        case MF_MEDIA_ENGINE_EVENT_TRACKSCHANGE:
            if (ready_) reportTracks();
            break;
        case MF_MEDIA_ENGINE_EVENT_WAITING:
        case MF_MEDIA_ENGINE_EVENT_BUFFERINGSTARTED:
            if (ready_ && !seekPending_ && !buffering_) {
                buffering_ = true;
                listener_->onBuffering(true);
            }
            break;
        case MF_MEDIA_ENGINE_EVENT_PLAYING:
        case MF_MEDIA_ENGINE_EVENT_BUFFERINGENDED:
        case MF_MEDIA_ENGINE_EVENT_CANPLAYTHROUGH:
            if (buffering_) {
                buffering_ = false;
                listener_->onBuffering(false);
            }
            break;
        case MF_MEDIA_ENGINE_EVENT_SEEKED: {
            // (the engine's own loop wraps by seeking back to 0: a seek none of ours asked for)
            bool ours = seekPending_;
            seekPending_ = false;
            if (ours && queuedSeek_ >= 0) break;  // (a newer one waits: only its SEEKED counts)
            newSize_ = true;                       // (its picture, if no new one is said to be there)
            double t = engine_->GetCurrentTime();
            if (std::isfinite(t) && ready_) position_ = int64_t(std::llround(t * 1000));
            if (!ready_) break;
            if (!ours && looping_) listener_->onLooped();
            else if (ours) listener_->onSeekCompleted(position_);
            break;
        }
        case MF_MEDIA_ENGINE_EVENT_ENDED:
            playing_ = false;
            if (ready_) {
                double t = engine_->GetCurrentTime();
                if (std::isfinite(t)) position_ = int64_t(std::llround(t * 1000));
                listener_->onEnded();
            }
            break;
        case MF_MEDIA_ENGINE_EVENT_ERROR: {
            auto code = static_cast<MF_MEDIA_ENGINE_ERR>(param1);
            HRESULT hr = HRESULT(param2);
            ComPtr<IMFMediaError> error;
            if (SUCCEEDED(engine_->GetError(&error)) && error) code = MF_MEDIA_ENGINE_ERR(error->GetErrorCode()), hr = error->GetExtendedErrorCode();
            if (code == MF_MEDIA_ENGINE_ERR_ABORTED || code == MF_MEDIA_ENGINE_ERR_NOERROR) break;
            fail(classify(code, hr), describe(hr));
            break;
        }
        default: break;
        }
    }

    // The picture's size as it shows: its height, the width its aspect ratio gives.
    std::pair<int, int> shownSize() {
        DWORD w = 0, h = 0;
        if (audioOnly_ || !engine_->HasVideo() || FAILED(engine_->GetNativeVideoSize(&w, &h)) || w == 0 || h == 0) return {0, 0};
        // (an adaptive stream's decoder is made the largest size it may switch to, its aspect ratio
        // that size's, 16:9 for 1920x1080: the selected video stream's own frame size and pixel aspect,
        // where it says them)
        if (engineEx_) {
            DWORD streams = 0;
            engineEx_->GetNumberOfStreams(&streams);
            for (DWORD i = 0; i < streams; ++i) {
                BOOL selected = FALSE;
                if (!isMajor(engineEx_.Get(), i, MFMediaType_Video) || FAILED(engineEx_->GetStreamSelection(i, &selected)) || !selected) continue;
                uint64_t size = attributeNumber(engineEx_.Get(), i, MF_MT_FRAME_SIZE);
                if (DWORD sw = DWORD(size >> 32), sh = DWORD(size); sw > 0 && sh > 0) {
                    uint64_t pixel = attributeNumber(engineEx_.Get(), i, MF_MT_PIXEL_ASPECT_RATIO);
                    DWORD px = DWORD(pixel >> 32), py = DWORD(pixel);
                    return {px > 0 && py > 0 ? int(std::lround(double(sw) * px / py)) : int(sw), int(sh)};
                }
                break;
            }
        }
        DWORD aspectX = 0, aspectY = 0;
        bool aspect = SUCCEEDED(engine_->GetVideoAspectRatio(&aspectX, &aspectY)) && aspectX > 0 && aspectY > 0;
        return {aspect ? int(std::lround(double(h) * aspectX / aspectY)) : int(w), int(h)};
    }

    // What is known of the media: the picture's size, the duration (none for a live stream), the
    // streams' rate, bitrate and kind, the sound's channels and rate.
    void reportReady() {
        MediaInfo info;
        auto [w, h] = shownSize();
        info.width = w, info.height = h;
        lastWidth_ = w, lastHeight_ = h;
        double duration = engine_->GetDuration();
        if (std::isfinite(duration) && duration > 0) info.durationMs = int64_t(std::llround(duration * 1000));
        info.hasAudio = engine_->HasAudio();
        if (engineEx_) {
            if (std::string mime = attributeString(engineEx_.Get(), MAXDWORD, kPresentationMimeType); !mime.empty()) info.mimeType = mime;
            uint64_t bitrate = attributeNumber(engineEx_.Get(), MAXDWORD, kPresentationAudioBitrate) +
                               attributeNumber(engineEx_.Get(), MAXDWORD, kPresentationVideoBitrate);
            if (bitrate > 0) info.bitrate = int64_t(bitrate);
            DWORD streams = 0;
            engineEx_->GetNumberOfStreams(&streams);
            for (DWORD i = 0; i < streams; ++i) {
                BOOL selected = FALSE;
                if (isMajor(engineEx_.Get(), i, MFMediaType_Video)) {
                    uint64_t rate = attributeNumber(engineEx_.Get(), i, MF_MT_FRAME_RATE);
                    UINT32 n = UINT32(rate >> 32), d = UINT32(rate);
                    if (n > 0 && d > 0) info.frameRate = float(n) / float(d);
                } else if (isMajor(engineEx_.Get(), i, MFMediaType_Audio)) {
                    if (defaultAudio_ == MAXDWORD && SUCCEEDED(engineEx_->GetStreamSelection(i, &selected)) && selected) defaultAudio_ = i;
                    if (!info.audioChannels)
                        if (int c = int(attributeNumber(engineEx_.Get(), i, MF_MT_AUDIO_NUM_CHANNELS)); c > 0) info.audioChannels = c;
                    if (!info.audioSampleRate)
                        if (int r = int(attributeNumber(engineEx_.Get(), i, MF_MT_AUDIO_SAMPLES_PER_SECOND)); r > 0) info.audioSampleRate = r;
                }
            }
        }
        // (a local file's streams as its source reader has them, where the engine doesn't say)
        if (!info.frameRate || !info.audioChannels) streamsOf(uri_, info);
        if (info.width == 0) info.frameRate.reset();
        listener_->onReady(info);
    }

    // A local file's first video stream's frame rate and first audio stream's channels and rate,
    // from its native media types (Media Foundation's source reader).
    static void streamsOf(const std::string& uri, MediaInfo& info) {
        if (localPath(uri).empty()) return;
        ComPtr<IMFSourceReader> reader;
        if (FAILED(MFCreateSourceReaderFromURL(urlOf(uri).c_str(), nullptr, &reader))) return;
        for (DWORD stream = 0;; ++stream) {
            ComPtr<IMFMediaType> type;
            if (FAILED(reader->GetNativeMediaType(stream, 0, &type))) break;
            GUID major{};
            type->GetGUID(MF_MT_MAJOR_TYPE, &major);
            if (major == MFMediaType_Video && !info.frameRate) {
                UINT32 n = 0, d = 0;
                if (SUCCEEDED(MFGetAttributeRatio(type.Get(), MF_MT_FRAME_RATE, &n, &d)) && n > 0 && d > 0) info.frameRate = float(n) / float(d);
            } else if (major == MFMediaType_Audio && !info.audioChannels) {
                info.audioChannels = int(MFGetAttributeUINT32(type.Get(), MF_MT_AUDIO_NUM_CHANNELS, 0));
                info.audioSampleRate = int(MFGetAttributeUINT32(type.Get(), MF_MT_AUDIO_SAMPLES_PER_SECOND, 0));
            }
        }
    }

    // The tracks: one picture (the engine adapts a stream's variants by itself and shows none of
    // them), the sound's streams with their names and languages.
    void reportTracks() {
        std::vector<MediaTrack> tracks;
        if (lastWidth_ > 0) tracks.emplace_back("v:0", TrackType::VIDEO, std::nullopt, std::nullopt, lastWidth_, lastHeight_, 0, true);
        if (engineEx_) {
            DWORD streams = 0;
            engineEx_->GetNumberOfStreams(&streams);
            for (DWORD i = 0; i < streams; ++i) {
                if (!isMajor(engineEx_.Get(), i, MFMediaType_Audio)) continue;
                BOOL selected = FALSE;
                engineEx_->GetStreamSelection(i, &selected);
                std::string name = attributeString(engineEx_.Get(), i, MF_SD_STREAM_NAME), language = attributeString(engineEx_.Get(), i, MF_SD_LANGUAGE);
                tracks.emplace_back("a:" + std::to_string(i), TrackType::AUDIO, name.empty() ? std::nullopt : std::optional(name),
                                    language.empty() ? std::nullopt : std::optional(language), 0, 0, 0, bool(selected));
            }
        }
        listener_->onTracks(std::move(tracks));
    }

    // The current picture into a bitmap the asked size (not bigger than the picture: the GPU
    // scales up), kept as RGBA and said.
    bool transfer() {
        DWORD w = 0, h = 0;
        if (FAILED(engine_->GetNativeVideoSize(&w, &h)) || w == 0 || h == 0) return false;
        int width = int(w), height = int(h);
        int askedW = outWidth_, askedH = outHeight_;
        if (askedW > 0 && askedH > 0 && askedW < width && askedH < height) width = askedW, height = askedH;
        if (!bitmap_ || bitmapWidth_ != width || bitmapHeight_ != height) {
            bitmap_.Reset();
            if (FAILED(wic_->CreateBitmap(UINT(width), UINT(height), GUID_WICPixelFormat32bppBGRA, WICBitmapCacheOnDemand, &bitmap_))) return false;
            bitmapWidth_ = width, bitmapHeight_ = height;
        }
        RECT target{0, 0, width, height};
        MFARGB black{0, 0, 0, 255};
        if (FAILED(engine_->TransferVideoFrame(bitmap_.Get(), nullptr, &target, &black))) return false;
        WICRect all{0, 0, width, height};
        ComPtr<IWICBitmapLock> lock;
        if (FAILED(bitmap_->Lock(&all, WICBitmapLockRead, &lock))) return false;
        UINT stride = 0, size = 0;
        BYTE* pixels = nullptr;
        lock->GetStride(&stride);
        lock->GetDataPointer(&size, &pixels);
        if (!pixels) return false;
        {
            std::lock_guard frame(frameLock_);
            frame_.resize(size_t(width) * size_t(height) * 4);
            for (int y = 0; y < height; ++y) {
                const BYTE* in = pixels + size_t(y) * stride;
                uint8_t* out = frame_.data() + size_t(y) * size_t(width) * 4;
                for (int x = 0; x < width; ++x, in += 4, out += 4) out[0] = in[2], out[1] = in[1], out[2] = in[0], out[3] = 255;
            }
            frameWidth_ = width, frameHeight_ = height;
        }
        listener_->onFrame();
        return true;
    }

    std::shared_ptr<SessionListener> listener_;
    std::string uri_;
    bool audioOnly_;
    std::thread thread_;
    std::mutex queueLock_;
    std::condition_variable wake_;
    std::deque<std::function<void()>> queue_;
    bool stopping_ = false;
    std::atomic<int64_t> position_{0}, presented_{-1}, rendered_{0}, dropped_{0}, bufferedAhead_{0}, seekableStart_{-1}, seekableEnd_{-1};
    std::atomic<int> outWidth_{0}, outHeight_{0};
    mutable std::mutex effectLock_;
    std::optional<float> effectLevel_;  // (the effect's last level, read on the engine's thread every 100 ms)
    std::atomic<bool> newSize_{false};
    std::mutex frameLock_;
    std::vector<uint8_t> frame_;
    int frameWidth_ = 0, frameHeight_ = 0;
    // (the engine's thread's)
    ComPtr<IMFMediaEngine> engine_;
    ComPtr<IMFMediaEngineEx> engineEx_;
    ComPtr<AudioEffectMft> effect_;
    float gainDb_ = 0;
    std::vector<EqualizerBand> bands_;
    ComPtr<IWICImagingFactory> wic_;
    ComPtr<IWICBitmap> bitmap_;
    int bitmapWidth_ = 0, bitmapHeight_ = 0;
    Notify* notify_ = nullptr;
    bool ready_ = false, playing_ = false, buffering_ = false, failed_ = false, looping_ = false, seekPending_ = false;
    bool hasFrame_ = false;  // (the decoder has given a picture since it was opened)
    int64_t queuedSeek_ = -1, frameWanted_ = -1;
    int frameRetries_ = 0;
    std::chrono::steady_clock::time_point seekIssuedAt_;
    std::optional<std::chrono::steady_clock::time_point> frameWantedSince_;
    DWORD defaultAudio_ = MAXDWORD;
    int lastWidth_ = 0, lastHeight_ = 0;
    float rate_ = 1;
};

class MfEngine final : public detail::PlaybackEngine {
public:
    explicit MfEngine(bool audioOnly) : audioOnly_(audioOnly) {}
    std::unique_ptr<PlaybackSession> open(const std::string& uri, std::shared_ptr<SessionListener> listener,
                                          const std::map<std::string, std::string>& headers) override {
        return std::make_unique<MfSession>(uri, std::move(listener), headers, audioOnly_);
    }
    std::optional<std::string> assetUri(const std::string& fileName) override { return platform::programDirectory() + fileName; }

private:
    bool audioOnly_;
};

// loadVideoThumbnail's frame: a source reader of its own over the media (its headers through the
// proxy), its first video stream only, converted to RGB32 by Media Foundation's video processing; set
// at the key frame before the time, read until the frame after it: the last one starting at or
// before the time is the frame containing it (a time past the end: the last frame). Its pixels'
// aspect, where not square, made square.
std::optional<detail::VideoFrame> grabFrame(const std::string& uri, int64_t positionMs, const std::map<std::string, std::string>& headers) {
    ComPtr<IMFAttributes> attributes;
    if (FAILED(MFCreateAttributes(&attributes, 1))) return std::nullopt;
    attributes->SetUINT32(MF_SOURCE_READER_ENABLE_VIDEO_PROCESSING, TRUE);
    std::string source = platform::proxiedUri(uri, headers);
    if (source.find("://") == std::string::npos && GetFileAttributesW(wide(source).c_str()) == INVALID_FILE_ATTRIBUTES) return std::nullopt;
    ComPtr<IMFSourceReader> reader;
    if (FAILED(MFCreateSourceReaderFromURL(urlOf(source).c_str(), attributes.Get(), &reader))) return std::nullopt;
    const DWORD video = DWORD(MF_SOURCE_READER_FIRST_VIDEO_STREAM);
    reader->SetStreamSelection(DWORD(MF_SOURCE_READER_ALL_STREAMS), FALSE);
    if (FAILED(reader->SetStreamSelection(video, TRUE))) return std::nullopt;
    ComPtr<IMFMediaType> rgb;
    MFCreateMediaType(&rgb);
    rgb->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
    rgb->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_RGB32);
    if (FAILED(reader->SetCurrentMediaType(video, nullptr, rgb.Get()))) return std::nullopt;
    ComPtr<IMFMediaType> type;
    if (FAILED(reader->GetCurrentMediaType(video, &type))) return std::nullopt;
    UINT32 width = 0, height = 0;
    MFGetAttributeSize(type.Get(), MF_MT_FRAME_SIZE, &width, &height);
    if (width == 0 || height == 0) return std::nullopt;
    LONG stride = LONG(MFGetAttributeUINT32(type.Get(), MF_MT_DEFAULT_STRIDE, width * 4));
    // (the picture within the decoder's padded frame)
    UINT32 left = 0, top = 0, shownW = width, shownH = height;
    MFVideoArea area{};
    if (SUCCEEDED(type->GetBlob(MF_MT_MINIMUM_DISPLAY_APERTURE, reinterpret_cast<UINT8*>(&area), sizeof area, nullptr)) && area.Area.cx > 0 && area.Area.cy > 0) {
        left = UINT32(std::max<LONG>(0, area.OffsetX.value)), top = UINT32(std::max<LONG>(0, area.OffsetY.value));
        shownW = std::min<UINT32>(UINT32(area.Area.cx), width - left), shownH = std::min<UINT32>(UINT32(area.Area.cy), height - top);
    }
    UINT32 parX = 1, parY = 1;
    MFGetAttributeRatio(type.Get(), MF_MT_PIXEL_ASPECT_RATIO, &parX, &parY);
    LONGLONG target = LONGLONG(positionMs) * 10000;
    PROPVARIANT duration;
    PropVariantInit(&duration);
    if (SUCCEEDED(reader->GetPresentationAttribute(DWORD(MF_SOURCE_READER_MEDIASOURCE), MF_PD_DURATION, &duration)) && duration.vt == VT_UI8 &&
        duration.uhVal.QuadPart > 0)
        target = std::min<LONGLONG>(target, LONGLONG(duration.uhVal.QuadPart) - 10000);
    PropVariantClear(&duration);
    target = std::max<LONGLONG>(0, target);
    PROPVARIANT at;
    PropVariantInit(&at);
    at.vt = VT_I8;
    at.hVal.QuadPart = target;
    reader->SetCurrentPosition(GUID_NULL, at);
    ComPtr<IMFSample> chosen;
    for (int read = 0; read < 100000; ++read) {
        DWORD flags = 0;
        LONGLONG time = 0;
        ComPtr<IMFSample> sample;
        if (FAILED(reader->ReadSample(video, 0, nullptr, &flags, &time, &sample))) break;
        if (flags & MF_SOURCE_READERF_ENDOFSTREAM) break;
        if (!sample) continue;
        if (time > target && chosen) break;
        chosen = sample;
        if (time > target) break;  // (the first after the seek already past it: that one)
    }
    if (!chosen) return std::nullopt;
    ComPtr<IMFMediaBuffer> buffer;
    if (FAILED(chosen->ConvertToContiguousBuffer(&buffer))) return std::nullopt;
    BYTE* data = nullptr;
    DWORD length = 0;
    if (FAILED(buffer->Lock(&data, nullptr, &length))) return std::nullopt;
    LONG pitch = stride < 0 ? -stride : stride;
    if (DWORD(pitch) * height > length) {
        buffer->Unlock();
        return std::nullopt;
    }
    // (RGB32's BGRX rows, bottom up where the stride is negative)
    int outW = parX > 0 && parY > 0 && parX != parY ? std::max(1, int(std::lround(double(shownW) * parX / parY))) : int(shownW);
    detail::VideoFrame f{std::vector<uint8_t>(size_t(outW) * shownH * 4), outW, int(shownH)};
    for (UINT32 y = 0; y < shownH; ++y) {
        UINT32 row = stride < 0 ? height - 1 - (top + y) : top + y;
        const BYTE* in = data + size_t(row) * size_t(pitch);
        uint8_t* out = f.rgba.data() + size_t(y) * size_t(outW) * 4;
        for (int x = 0; x < outW; ++x) {
            const BYTE* p = in + size_t(left + UINT32(int64_t(x) * shownW / outW)) * 4;
            out[x * 4] = p[2], out[x * 4 + 1] = p[1], out[x * 4 + 2] = p[0], out[x * 4 + 3] = 255;
        }
    }
    buffer->Unlock();
    return f;
}

} // namespace

void init() {
    detail::setPlaybackEngineFactory([](detail::PlaybackOptions options) -> std::unique_ptr<detail::PlaybackEngine> {
        return std::make_unique<MfEngine>(options.audioOnly);
    });
    // loadVideoThumbnail's frames, each on a thread of its own (COM and Media Foundation started there).
    detail::setVideoFrameGrabber([](const std::string& uri, int64_t positionMs, int, const std::map<std::string, std::string>& headers,
                                    std::function<void(std::optional<detail::VideoFrame>)> done) {
        std::thread([uri, positionMs, headers, done = std::move(done)] {
            HRESULT com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
            bool mf = SUCCEEDED(MFStartup(MF_VERSION));
            std::optional<detail::VideoFrame> frame = mf ? grabFrame(uri, positionMs, headers) : std::nullopt;
            if (mf) MFShutdown();
            if (SUCCEEDED(com)) CoUninitialize();
            done(std::move(frame));
        }).detach();
    });
}

} // namespace kompoz::video_mf
