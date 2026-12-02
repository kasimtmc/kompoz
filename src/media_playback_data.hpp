#pragma once

// The inside of a MediaPlaybackState (media_playback.cpp), shared with the video player's
// (videoplayer.cpp: its picture, read from the current session).

#include <kompoz/media_playback.hpp>
#include <kompoz/runtime.hpp>
#include <kompoz/state.hpp>

#include <algorithm>
#include <numeric>
#include <random>

namespace kompoz::detail {

namespace {
constexpr float kSliderMax = 1000.f;
constexpr int64_t kNoSeek = -1;
constexpr int kSeekHoldTicks = 30;     // 3 s of ticks: how long an unanswered seek holds the position back
constexpr int kPauseSettleTicks = 2;   // reads after a pause before the position freezes
constexpr int64_t kPreloadMs = 3000;   // the next item opened this long before the end of this one
constexpr float kUnset = -1.f;
} // namespace

struct Listener;

// A playlist's items and the order they play in (Nucleus's PlayOrder): in order, or shuffled (each
// once per pass, the current one first).
struct PlayOrder {
    std::vector<MediaItem> items;
    int index = -1;
    std::vector<int> order;

    void set(std::vector<MediaItem> list, int start, bool shuffle) {
        items = std::move(list);
        index = start;
        order = orderOf(int(items.size()), start, shuffle);
    }
    void reorder(bool shuffle) { order = orderOf(int(items.size()), index, shuffle); }
    int next(int from, RepeatMode repeat) const {
        auto at = std::find(order.begin(), order.end(), from);
        if (at == order.end()) return -1;
        if (at + 1 != order.end()) return *(at + 1);
        return repeat == RepeatMode::ALL ? order.front() : -1;
    }
    int previous(int from, RepeatMode repeat) const {
        auto at = std::find(order.begin(), order.end(), from);
        if (at == order.end()) return -1;
        if (at != order.begin()) return *(at - 1);
        return repeat == RepeatMode::ALL ? order.back() : -1;
    }
    static std::vector<int> orderOf(int size, int first, bool shuffle) {
        std::vector<int> all(size_t(std::max(0, size)));
        std::iota(all.begin(), all.end(), 0);
        if (!shuffle || size <= 1) return all;
        std::vector<int> rest;
        for (int i : all)
            if (i != first) rest.push_back(i);
        static std::mt19937 random{std::random_device{}()};
        std::shuffle(rest.begin(), rest.end(), random);
        if (first >= 0 && first < size) rest.insert(rest.begin(), first);
        return rest;
    }
};

struct Listener;

struct MediaPlaybackData : std::enable_shared_from_this<MediaPlaybackData> {
    std::unique_ptr<PlaybackEngine> engine;
    bool preview = false;  // (a PreviewableVideoPlayerState's: what it was given, its calls doing nothing)
    bool disposed = false;

    // ---- Intent: written by the public calls and by engine events ----
    bool wantPlaying = false;
    int64_t pendingSeek = kNoSeek;
    bool reconcileQueued = false;

    // ---- What the engine was told ----
    std::unique_ptr<PlaybackSession> session;
    std::shared_ptr<Listener> listener;  // the session's
    bool ready = false, ended = false, appliedPlaying = false;
    float appliedVolume = kUnset, appliedRate = kUnset;
    std::optional<SeekMode> appliedSeekMode;
    std::optional<bool> appliedPreservesPitch, appliedSkipSilence;
    std::optional<std::pair<float, std::vector<EqualizerBand>>> appliedEffects;
    bool appliedLooping = false;
    int64_t engineDurationMs = 0;
    std::optional<std::pair<int64_t, int64_t>> liveWindow;
    int seekHoldTicks = 0;
    int64_t seekTargetMs = 0;
    int pauseSettleTicks = 0;
    struct Prepared {
        int index = -1;
        std::unique_ptr<PlaybackSession> session;  // (null when queued in the current one)
        std::shared_ptr<Listener> listener;
        bool queued = false;
        std::optional<MediaInfo> info;
    };
    std::optional<Prepared> prepared;
    PlayOrder queue;
    int openRequest = 0;

    // ---- Observed ----
    MutableState<bool> hasMedia{false}, isPlaying{false}, isLoading{false};
    MutableState<std::optional<VideoPlayerError>> error{std::nullopt};
    MutableState<double> currentTime{0}, duration{0};
    VideoMetadata metadata;
    MutableState<int> videoWidth{0}, videoHeight{0};
    MutableState<float> sliderPos{0};
    MutableState<bool> userDragging{false};
    MutableState<RepeatMode> repeat{RepeatMode::OFF};
    MutableState<std::vector<MediaItem>> playlist{{}};
    MutableState<int> currentIndex{-1};
    MutableState<bool> shuffle{false};
    MutableState<std::vector<MediaTrack>> tracks{{}};
    MutableState<std::vector<std::string>> cues{{}};
    MutableState<float> volume{1}, speed{1};
    MutableState<bool> preservesPitch{true}, skipSilence{false};
    MutableState<float> loudness{0};
    MutableState<std::vector<EqualizerBand>> equalizer{{}};
    MutableState<SeekMode> seekMode{SeekMode::EXACT};
    MutableState<bool> isLive{false};
    MutableState<int64_t> seekableStart{0}, seekableEnd{0};
    std::function<void(int)> onItemChanged;
    std::function<void(TimedMetadata)> onTimedMetadata;
    std::function<void()> onPlaybackEnded, onRestart;
    std::function<void(VideoPlayerError)> onError;

    // ---- Kompoz's picture (the video player's) ----
    std::function<void()> frameListener;  // a new picture of the current session
    std::function<void()> sizeListener;   // the picture's size known, or changed
    int outputWidth = 0, outputHeight = 0;

    bool loopState() const { return repeat.peek() == RepeatMode::ONE; }
    int index() const { return queue.index; }
    int nextIndex(int from) const { return queue.next(from, repeat.peek()); }
    int previousIndex(int from) const { return queue.previous(from, repeat.peek()); }

    void post(std::function<void(MediaPlaybackData&)> block) {
        std::weak_ptr<MediaPlaybackData> weak = weak_from_this();
        runOnUiThread([weak, block = std::move(block)] {
            if (auto d = weak.lock(); d && !d->disposed) block(*d);
        });
    }
    void requestReconcile() {
        if (reconcileQueued || preview) return;
        reconcileQueued = true;
        post([](MediaPlaybackData& d) { d.reconcile(); });
    }

    void openIndex(int target);
    void resetForOpen();
    void openOnSerial(const MediaItem& item);
    std::unique_ptr<PlaybackSession> openSession(const MediaItem& item, std::shared_ptr<Listener>& listenerOut);
    void dropPrepared();
    void prepareNext();
    void advanceTo(int next);
    void closeSession();
    void reconcile();
    void seekOnSerial(int64_t positionMs);
    void ready_(const MediaInfo& info);
    void itemTransition(const MediaInfo& info);
    void applyInfo(const MediaInfo& info);
    void videoSize(int width, int height);
    void looped();
    void ended_();
    void fail(SessionErrorKind kind, const std::string& message);
    void tick();
    void updateLiveWindow(PlaybackSession& s);
    float windowSlider(int64_t positionMs, std::pair<int64_t, int64_t> window) const {
        return std::clamp(float(positionMs - window.first) / float(window.second - window.first) * kSliderMax, 0.f, kSliderMax);
    }
    void publishPosition(int64_t positionMs);
    void seekToMillis(int64_t positionMs);
    void seekTo(float value);
    void applyOutputSize() {
        if (session) session->setOutputSize(outputWidth, outputHeight);
    }
};


} // namespace kompoz::detail
