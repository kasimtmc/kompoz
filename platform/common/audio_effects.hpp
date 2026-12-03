#pragma once

// The video player's audio effects (MediaPlaybackState's loudnessGainDb and equalizer), the same
// processing on every platform, as Nucleus's (its audio_effect.h, audio_effects.h and
// EffectsAudioProcessor): one RBJ peaking filter per band (Q 1.41, about an octave) in transposed
// direct form II, then the gain, then the RMS level of what comes out (outputLevelDb). The
// parameters come from any thread, the samples from the platform's audio thread (Core Audio's a
// real-time one): handed over with a try-lock there, never waited for; a buffer that can't take
// them keeps the previous ones.

#include <kompoz/media_playback.hpp>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <optional>
#include <vector>

namespace kompoz::platform {

class AudioEffects {
public:
    static constexpr int kMaxChannels = 16, kMaxBands = 32;

    // Applied from the next buffer on.
    void set(float gainDb, std::vector<EqualizerBand> bands) {
        std::lock_guard l(lock_);
        gainDb_ = gainDb;
        bands_ = std::move(bands);
        ++generation_;
    }
    // A flush (a seek): the filters' history belongs to the media left behind.
    void reset() { flushed_ = true; }
    // The RMS level of the last buffer, in dBFS (-100 for silence); none before any.
    std::optional<float> levelDb() const {
        float level = level_.load();
        return std::isnan(level) ? std::nullopt : std::optional<float>(level);
    }

    // ---- The audio thread's ----

    // Interleaved samples, in place.
    void process(float* samples, size_t frames, int channels, double rate) {
        begin(channels, rate);
        double sum = 0;
        for (int c = 0; c < channels_; ++c) sum += channel(samples + c, frames, size_t(channels), c);
        end(sum, frames * size_t(std::max(channels_, 0)));
    }
    // Interleaved 16-bit samples, in place (clipped).
    void process(int16_t* samples, size_t frames, int channels, double rate) {
        begin(channels, rate);
        double sum = 0;
        size_t n = frames * size_t(std::max(channels_, 0));
        for (size_t i = 0; i < n; ++i) {
            double x = run(samples[i] / 32768.0, int(i % size_t(channels_)));
            sum += x * x;
            samples[i] = int16_t(std::clamp(x * 32768.0, -32768.0, 32767.0));
        }
        end(sum, n);
    }
    // Buffers laid out some other way (Core Audio's, one per channel or interleaved): begin, each
    // channel's samples (`stride` apart) with its sum of squares kept, then end.
    void begin(int channels, double rate) {
        channels = std::clamp(channels, 0, kMaxChannels);
        bool format = channels != channels_ || rate != rate_;
        channels_ = channels, rate_ = rate;
        if (unsigned g = generation_.load(); (g != applied_ || format) && lock_.try_lock()) {
            gain_ = std::pow(10.0, gainDb_ / 20.0);
            filterCount_ = 0;
            for (const EqualizerBand& band : bands_) {
                double hz = band.frequencyHz, db = band.gainDb;
                if (db == 0 || hz <= 0 || hz >= rate / 2 || filterCount_ == kMaxBands) continue;
                double a = std::pow(10.0, db / 40.0), w0 = 2 * 3.14159265358979 * hz / rate, alpha = std::sin(w0) / (2 * 1.41), a0 = 1 + alpha / a;
                Biquad& f = filters_[size_t(filterCount_++)];
                f.b0 = (1 + alpha * a) / a0, f.b1 = -2 * std::cos(w0) / a0, f.b2 = (1 - alpha * a) / a0;
                f.a1 = -2 * std::cos(w0) / a0, f.a2 = (1 - alpha / a) / a0;
                f.reset();
            }
            applied_ = g;
            lock_.unlock();
        } else if (flushed_.exchange(false)) {
            for (int k = 0; k < filterCount_; ++k) filters_[size_t(k)].reset();
        }
    }
    double channel(float* s, size_t frames, size_t stride, int c) {
        double sum = 0;
        if (c >= kMaxChannels) return 0;
        for (size_t i = 0; i < frames; ++i) {
            double x = run(s[i * stride], c);
            s[i * stride] = float(x);
            sum += x * x;
        }
        return sum;
    }
    void end(double sum, size_t samples) {
        if (samples == 0) return;
        double rms = std::sqrt(sum / double(samples));
        level_ = rms > 0 ? float(std::max(-100.0, 20 * std::log10(rms))) : -100.f;
    }

private:
    struct Biquad {
        double b0, b1, b2, a1, a2;
        double z1[kMaxChannels], z2[kMaxChannels];
        void reset() { std::fill(std::begin(z1), std::end(z1), 0.0), std::fill(std::begin(z2), std::end(z2), 0.0); }
    };
    double run(double x, int c) {
        for (int k = 0; k < filterCount_; ++k) {
            Biquad& f = filters_[size_t(k)];
            double y = f.b0 * x + f.z1[c];
            f.z1[c] = f.b1 * x - f.a1 * y + f.z2[c];
            f.z2[c] = f.b2 * x - f.a2 * y;
            x = y;
        }
        return x * gain_;
    }

    std::mutex lock_;  // (the asked-for parameters)
    float gainDb_ = 0;
    std::vector<EqualizerBand> bands_;
    std::atomic<unsigned> generation_{0};
    std::atomic<bool> flushed_{false};
    std::atomic<float> level_{NAN};
    // (the audio thread's)
    unsigned applied_ = ~0u;
    int channels_ = 0;
    double rate_ = 0;
    double gain_ = 1;
    std::array<Biquad, kMaxBands> filters_{};  // (no allocation on the audio thread)
    int filterCount_ = 0;
};

} // namespace kompoz::platform
