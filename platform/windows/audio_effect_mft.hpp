#pragma once

// The audio effect every Media Foundation engine of Kompoz's carries (IMFMediaEngineEx::
// InsertAudioEffect), as Nucleus's audio_effect.h: the loudness and the equalizer
// (platform/common/audio_effects.hpp, the same processing as every platform's) and the RMS level of
// what comes out. 32-bit float PCM in and out, processed in place (the topology's loader converts
// around it); flat and unity, it only measures.

#include "../common/audio_effects.hpp"

#include <windows.h>
#include <mfapi.h>
#include <mferror.h>
#include <mftransform.h>
#include <wrl/client.h>

#include <atomic>
#include <mutex>

namespace kompoz::video_mf {

class AudioEffectMft final : public IMFTransform {
public:
    platform::AudioEffects effects;

    // IUnknown
    STDMETHODIMP QueryInterface(REFIID iid, void** out) override {
        if (!out) return E_POINTER;
        if (iid == __uuidof(IUnknown) || iid == __uuidof(IMFTransform)) {
            *out = static_cast<IMFTransform*>(this);
            AddRef();
            return S_OK;
        }
        *out = nullptr;
        return E_NOINTERFACE;
    }
    STDMETHODIMP_(ULONG) AddRef() override { return ++refs_; }
    STDMETHODIMP_(ULONG) Release() override {
        ULONG n = --refs_;
        if (n == 0) delete this;
        return n;
    }

    // IMFTransform: one input, one output stream, the input's sample processed in place as the output.
    STDMETHODIMP GetStreamLimits(DWORD* inMin, DWORD* inMax, DWORD* outMin, DWORD* outMax) override {
        *inMin = *inMax = *outMin = *outMax = 1;
        return S_OK;
    }
    STDMETHODIMP GetStreamCount(DWORD* in, DWORD* out) override {
        *in = *out = 1;
        return S_OK;
    }
    STDMETHODIMP GetStreamIDs(DWORD, DWORD*, DWORD, DWORD*) override { return E_NOTIMPL; }
    STDMETHODIMP GetInputStreamInfo(DWORD id, MFT_INPUT_STREAM_INFO* info) override {
        if (id != 0) return MF_E_INVALIDSTREAMNUMBER;
        *info = {};
        return S_OK;
    }
    STDMETHODIMP GetOutputStreamInfo(DWORD id, MFT_OUTPUT_STREAM_INFO* info) override {
        if (id != 0) return MF_E_INVALIDSTREAMNUMBER;
        *info = {};
        info->dwFlags = MFT_OUTPUT_STREAM_PROVIDES_SAMPLES | MFT_OUTPUT_STREAM_WHOLE_SAMPLES;
        return S_OK;
    }
    STDMETHODIMP GetAttributes(IMFAttributes**) override { return E_NOTIMPL; }
    STDMETHODIMP GetInputStreamAttributes(DWORD, IMFAttributes**) override { return E_NOTIMPL; }
    STDMETHODIMP GetOutputStreamAttributes(DWORD, IMFAttributes**) override { return E_NOTIMPL; }
    STDMETHODIMP DeleteInputStream(DWORD) override { return E_NOTIMPL; }
    STDMETHODIMP AddInputStreams(DWORD, DWORD*) override { return E_NOTIMPL; }
    STDMETHODIMP GetInputAvailableType(DWORD id, DWORD index, IMFMediaType** type) override {
        if (id != 0) return MF_E_INVALIDSTREAMNUMBER;
        if (index > 0) return MF_E_NO_MORE_TYPES;
        std::lock_guard l(lock_);
        return availableType(out_, type);
    }
    STDMETHODIMP GetOutputAvailableType(DWORD id, DWORD index, IMFMediaType** type) override {
        if (id != 0) return MF_E_INVALIDSTREAMNUMBER;
        if (index > 0) return MF_E_NO_MORE_TYPES;
        std::lock_guard l(lock_);
        return availableType(in_, type);
    }
    STDMETHODIMP SetInputType(DWORD id, IMFMediaType* type, DWORD flags) override {
        if (id != 0) return MF_E_INVALIDSTREAMNUMBER;
        std::lock_guard l(lock_);
        if (pending_) return MF_E_TRANSFORM_CANNOT_CHANGE_MEDIATYPE_WHILE_PROCESSING;
        if (type && (!isFloatAudio(type) || (out_ && !sameFormat(type, out_.Get())))) return MF_E_INVALIDMEDIATYPE;
        if (flags & MFT_SET_TYPE_TEST_ONLY) return S_OK;
        in_ = type;
        if (type) {
            channels_ = int(MFGetAttributeUINT32(type, MF_MT_AUDIO_NUM_CHANNELS, 0));
            rate_ = double(MFGetAttributeUINT32(type, MF_MT_AUDIO_SAMPLES_PER_SECOND, 0));
        }
        return S_OK;
    }
    STDMETHODIMP SetOutputType(DWORD id, IMFMediaType* type, DWORD flags) override {
        if (id != 0) return MF_E_INVALIDSTREAMNUMBER;
        std::lock_guard l(lock_);
        if (pending_) return MF_E_TRANSFORM_CANNOT_CHANGE_MEDIATYPE_WHILE_PROCESSING;
        if (type && (!isFloatAudio(type) || (in_ && !sameFormat(type, in_.Get())))) return MF_E_INVALIDMEDIATYPE;
        if (flags & MFT_SET_TYPE_TEST_ONLY) return S_OK;
        out_ = type;
        return S_OK;
    }
    STDMETHODIMP GetInputCurrentType(DWORD id, IMFMediaType** type) override {
        if (id != 0) return MF_E_INVALIDSTREAMNUMBER;
        std::lock_guard l(lock_);
        if (!in_) return MF_E_TRANSFORM_TYPE_NOT_SET;
        *type = in_.Get();
        (*type)->AddRef();
        return S_OK;
    }
    STDMETHODIMP GetOutputCurrentType(DWORD id, IMFMediaType** type) override {
        if (id != 0) return MF_E_INVALIDSTREAMNUMBER;
        std::lock_guard l(lock_);
        if (!out_) return MF_E_TRANSFORM_TYPE_NOT_SET;
        *type = out_.Get();
        (*type)->AddRef();
        return S_OK;
    }
    STDMETHODIMP GetInputStatus(DWORD id, DWORD* flags) override {
        if (id != 0) return MF_E_INVALIDSTREAMNUMBER;
        std::lock_guard l(lock_);
        *flags = pending_ ? 0 : MFT_INPUT_STATUS_ACCEPT_DATA;
        return S_OK;
    }
    STDMETHODIMP GetOutputStatus(DWORD* flags) override {
        std::lock_guard l(lock_);
        *flags = pending_ ? MFT_OUTPUT_STATUS_SAMPLE_READY : 0;
        return S_OK;
    }
    STDMETHODIMP SetOutputBounds(LONGLONG, LONGLONG) override { return E_NOTIMPL; }
    STDMETHODIMP ProcessEvent(DWORD, IMFMediaEvent*) override { return E_NOTIMPL; }
    STDMETHODIMP ProcessMessage(MFT_MESSAGE_TYPE message, ULONG_PTR) override {
        std::lock_guard l(lock_);
        if (message == MFT_MESSAGE_COMMAND_FLUSH) {
            pending_.Reset();
            effects.reset();
        }
        return S_OK;
    }
    STDMETHODIMP ProcessInput(DWORD id, IMFSample* sample, DWORD) override {
        if (id != 0) return MF_E_INVALIDSTREAMNUMBER;
        if (!sample) return E_POINTER;
        std::lock_guard l(lock_);
        if (!in_ || !out_ || pending_) return MF_E_NOTACCEPTING;
        pending_ = sample;
        return S_OK;
    }
    STDMETHODIMP ProcessOutput(DWORD, DWORD count, MFT_OUTPUT_DATA_BUFFER* buffers, DWORD* status) override {
        if (count != 1 || !buffers) return E_INVALIDARG;
        std::lock_guard l(lock_);
        *status = 0;
        if (!pending_) return MF_E_TRANSFORM_NEED_MORE_INPUT;
        Microsoft::WRL::ComPtr<IMFMediaBuffer> buffer;
        if (SUCCEEDED(pending_->ConvertToContiguousBuffer(&buffer))) {
            BYTE* data = nullptr;
            DWORD length = 0;
            if (SUCCEEDED(buffer->Lock(&data, nullptr, &length))) {
                if (channels_ > 0) effects.process(reinterpret_cast<float*>(data), length / sizeof(float) / DWORD(channels_), channels_, rate_);
                buffer->Unlock();
            }
        }
        buffers[0].pSample = pending_.Detach();  // (the caller's reference now)
        buffers[0].dwStatus = 0;
        return S_OK;
    }

private:
    static bool isFloatAudio(IMFMediaType* t) {
        GUID major = GUID_NULL, sub = GUID_NULL;
        return SUCCEEDED(t->GetGUID(MF_MT_MAJOR_TYPE, &major)) && major == MFMediaType_Audio && SUCCEEDED(t->GetGUID(MF_MT_SUBTYPE, &sub)) &&
               sub == MFAudioFormat_Float && MFGetAttributeUINT32(t, MF_MT_AUDIO_BITS_PER_SAMPLE, 32) == 32;
    }
    static bool sameFormat(IMFMediaType* a, IMFMediaType* b) {
        return MFGetAttributeUINT32(a, MF_MT_AUDIO_NUM_CHANNELS, 0) == MFGetAttributeUINT32(b, MF_MT_AUDIO_NUM_CHANNELS, 0) &&
               MFGetAttributeUINT32(a, MF_MT_AUDIO_SAMPLES_PER_SECOND, 0) == MFGetAttributeUINT32(b, MF_MT_AUDIO_SAMPLES_PER_SECOND, 0);
    }
    // The other side's type once set (out = in), else a partial float PCM type.
    static HRESULT availableType(const Microsoft::WRL::ComPtr<IMFMediaType>& other, IMFMediaType** type) {
        if (other) {
            *type = other.Get();
            (*type)->AddRef();
            return S_OK;
        }
        Microsoft::WRL::ComPtr<IMFMediaType> t;
        HRESULT hr = MFCreateMediaType(&t);
        if (SUCCEEDED(hr)) hr = t->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio);
        if (SUCCEEDED(hr)) hr = t->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_Float);
        if (SUCCEEDED(hr)) *type = t.Detach();
        return hr;
    }

    std::atomic<ULONG> refs_{1};
    std::mutex lock_;
    Microsoft::WRL::ComPtr<IMFMediaType> in_, out_;
    Microsoft::WRL::ComPtr<IMFSample> pending_;
    int channels_ = 0;
    double rate_ = 0;
};

} // namespace kompoz::video_mf
