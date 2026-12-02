// Playback with no UI (media_playback.hpp): Nucleus's MediaPlaybackState, the one state machine
// every rule of its contract lives in, here on Kompoz's UI thread (its "serialized context": the
// public calls record the intent and post a reconcile there, the sessions' events are posted there
// in order). A platform gives a PlaybackEngine; one that gives only the simpler VideoEngine gets
// sessions over it (LegacySession, below).

#include "media_playback_data.hpp"

#include <kompoz/filekit.hpp>
#include <kompoz/videoplayer.hpp>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <mutex>
#include <numeric>
#include <random>
#include <thread>

namespace kompoz {
namespace detail {


// A session's events (Nucleus's Listener): from any thread, posted to the UI thread, taken only
// while its session is the current one of the open it belongs to (a newer open silences it).
struct Listener final : SessionListener {
    std::weak_ptr<MediaPlaybackData> data;
    PlaybackSession* session = nullptr;  // set as open returns (events posted before it then still match)
    int generation = 0;
    std::atomic<bool> framePosted{false};

    std::weak_ptr<Listener> self;  // (its own: set as it is made)

    void post(std::function<void(MediaPlaybackData&, Listener&)> block) {
        runOnUiThread([weak = data, self = self, block = std::move(block)] {
            auto d = weak.lock();
            auto l = self.lock();
            if (d && l && !d->disposed) block(*d, *l);
        });
    }
    bool isCurrent(const MediaPlaybackData& d) const { return generation == d.openRequest && session && session == d.session.get(); }
    bool isPrepared(const MediaPlaybackData& d) const {
        return generation == d.openRequest && d.prepared && !d.prepared->queued && session && d.prepared->session.get() == session;
    }
    void current(std::function<void(MediaPlaybackData&)> block) {
        post([block = std::move(block)](MediaPlaybackData& d, Listener& l) {
            if (l.isCurrent(d)) block(d);
        });
    }

    void onReady(MediaInfo info) override {
        post([info](MediaPlaybackData& d, Listener& l) {
            if (l.isPrepared(d)) d.prepared->info = info;
            else if (l.isCurrent(d)) d.ready_(info);
        });
    }
    void onBuffering(bool buffering) override {
        current([buffering](MediaPlaybackData& d) {
            if (d.ready) d.isLoading.set(buffering);
        });
    }
    void onSeekCompleted(int64_t positionMs) override {
        current([positionMs](MediaPlaybackData& d) {
            // The position after a seek is the one asked for, to the millisecond (engines land within a
            // frame and say it differently); a newer seek still waiting owns it.
            if (d.pendingSeek != kNoSeek) return;
            d.seekHoldTicks = 0;
            bool keyFrame = d.appliedSeekMode == SeekMode::CLOSEST_SYNC && d.session && d.session->seeksToKeyFrames();
            if (!d.userDragging.peek()) d.publishPosition(keyFrame ? positionMs : d.seekTargetMs);
        });
    }
    void onEnded() override {
        current([](MediaPlaybackData& d) { d.ended_(); });
    }
    void onItemTransition(MediaInfo info) override {
        current([info](MediaPlaybackData& d) { d.itemTransition(info); });
    }
    void onTracks(std::vector<MediaTrack> tracks) override {
        current([tracks = std::move(tracks)](MediaPlaybackData& d) { d.tracks.set(tracks); });
    }
    void onCues(std::vector<std::string> cues) override {
        current([cues = std::move(cues)](MediaPlaybackData& d) { d.cues.set(cues); });
    }
    void onTimedMetadata(TimedMetadata metadata) override {
        current([metadata](MediaPlaybackData& d) {
            if (d.onTimedMetadata) d.onTimedMetadata(metadata);
        });
    }
    void onLooped() override {
        current([](MediaPlaybackData& d) { d.looped(); });
    }
    void onPausedByEngine() override {
        current([](MediaPlaybackData& d) {
            if (!d.ready || d.ended) return;
            d.wantPlaying = false;
            d.appliedPlaying = false;
            d.isPlaying.set(false);
        });
    }
    void onVideoSize(int width, int height) override {
        current([width, height](MediaPlaybackData& d) { d.videoSize(width, height); });
    }
    void onError(SessionErrorKind kind, std::string message) override {
        post([kind, message](MediaPlaybackData& d, Listener& l) {
            if (l.isPrepared(d)) d.dropPrepared();  // (its turn comes: opened again then, its error said then)
            else if (l.isCurrent(d)) d.fail(kind, message);
        });
    }
    void onFrame() override {
        if (framePosted.exchange(true)) return;  // (one told at a time: the latest read)
        post([](MediaPlaybackData& d, Listener& l) {
            l.framePosted = false;
            if (l.isCurrent(d) && d.frameListener) d.frameListener();
        });
    }

};

// ---- The clock ----

namespace {
struct Ticker {
    std::mutex lock;
    std::condition_variable wake;
    std::vector<std::weak_ptr<MediaPlaybackData>> players;
    bool manual = false, running = false, tickPosted = false;
    std::thread thread;

    static Ticker& get() {
        static Ticker* t = new Ticker;  // (never destroyed: its thread may outlive static destruction)
        return *t;
    }
    void add(const std::shared_ptr<MediaPlaybackData>& d) {
        std::lock_guard l(lock);
        players.push_back(d);
        if (!manual && !running) {
            running = true;
            thread = std::thread([this] { run(); });
            thread.detach();
        }
        wake.notify_one();
    }
    void run() {
        std::unique_lock l(lock);
        while (true) {
            wake.wait_for(l, std::chrono::milliseconds(100));
            players.erase(std::remove_if(players.begin(), players.end(), [](auto& w) { return w.expired(); }), players.end());
            if (players.empty() || manual) {
                running = false;
                return;
            }
            if (tickPosted) continue;  // (the UI thread hasn't taken the last one yet)
            tickPosted = true;
            runOnUiThread([this] { fire(); });
        }
    }
    void fire() {
        std::vector<std::shared_ptr<MediaPlaybackData>> live;
        {
            std::lock_guard l(lock);
            tickPosted = false;
            for (auto& w : players)
                if (auto d = w.lock()) live.push_back(std::move(d));
        }
        for (auto& d : live)
            if (!d->disposed && d->session) d->tick();
    }
};
} // namespace

void setManualPlaybackTicks(bool manual) {
    std::lock_guard l(Ticker::get().lock);
    Ticker::get().manual = manual;
}
void tickPlayback() { Ticker::get().fire(); }

// ---- Opening ----

void MediaPlaybackData::openIndex(int target) {
    MediaItem item = queue.items[size_t(target)];
    queue.index = target;
    currentIndex.set(target);
    ++openRequest;
    resetForOpen();
    pendingSeek = kNoSeek;
    int request = openRequest;
    post([item, request](MediaPlaybackData& d) {
        if (request != d.openRequest) return;  // (a newer open took its place)
        d.dropPrepared();
        d.openOnSerial(item);
    });
}

void MediaPlaybackData::resetForOpen() {
    error.set(std::nullopt);
    isLoading.set(true);
    hasMedia.set(false);
    isPlaying.set(false);
    sliderPos.set(0);
    currentTime.set(0);
    duration.set(0);
    videoWidth.set(0);
    videoHeight.set(0);
    tracks.set({});
    cues.set({});
    isLive.set(false);
    seekableStart.set(0);
    seekableEnd.set(0);
    metadata = VideoMetadata();
}

std::unique_ptr<PlaybackSession> MediaPlaybackData::openSession(const MediaItem& item, std::shared_ptr<Listener>& listenerOut) {
    auto l = std::make_shared<Listener>();
    l->self = l;
    l->data = weak_from_this();
    l->generation = openRequest;
    std::unique_ptr<PlaybackSession> s = engine->open(item.uri, l, item.headers);
    l->session = s.get();
    listenerOut = l;
    return s;
}

void MediaPlaybackData::openOnSerial(const MediaItem& item) {
    closeSession();
    if (!engine) return fail(SessionErrorKind::Unknown, "No media player on this platform");
    session = openSession(item, listener);
    if (!session) return fail(SessionErrorKind::Unknown, "The player couldn't open " + item.uri);
    applyOutputSize();
    Ticker::get().add(shared_from_this());
}

void MediaPlaybackData::dropPrepared() {
    if (!prepared) return;
    Prepared p = std::move(*prepared);
    prepared.reset();
    if (p.queued) {
        if (session) session->clearNext();
    } else if (p.session) {
        p.session->release();
    }
}

void MediaPlaybackData::prepareNext() {
    if (loopState() || prepared) return;  // (looping: the item is its own next one)
    int next = nextIndex(index());
    if (next < 0 || next == index() || !session || !engine) return;
    const MediaItem& item = queue.items[size_t(next)];
    // Queued in the current session only with the same headers: its requests share them.
    if (session->queuesNext() && item.headers == queue.items[size_t(index())].headers) {
        session->queueNext(item.uri);
        prepared = Prepared{next, nullptr, nullptr, true, std::nullopt};
        return;
    }
    Prepared p;
    p.index = next;
    p.session = openSession(item, p.listener);
    if (!p.session) return;
    p.session->setOutputSize(outputWidth, outputHeight);
    prepared = std::move(p);
}

// At the end of an item: the prepared session swapped in when it is that item (ready: no loading in
// between), else that item opened.
void MediaPlaybackData::advanceTo(int next) {
    std::optional<Prepared> p;
    if (prepared && prepared->index == next && !prepared->queued) p = std::move(prepared), prepared.reset();
    else dropPrepared();
    closeSession();
    queue.index = next;
    currentIndex.set(next);
    sliderPos.set(0);
    currentTime.set(0);
    wantPlaying = true;
    if (!p) {
        resetForOpen();
        openOnSerial(queue.items[size_t(next)]);
    } else {
        session = std::move(p->session);
        listener = p->listener;
        Ticker::get().add(shared_from_this());
        if (p->info) {
            metadata = VideoMetadata();
            ready_(*p->info);
        } else {
            resetForOpen();
        }
    }
    if (onItemChanged) onItemChanged(next);
}

void MediaPlaybackData::closeSession() {
    if (session) session->release();
    session.reset();
    listener.reset();
    ready = ended = appliedPlaying = false;
    appliedVolume = appliedRate = kUnset;
    appliedSeekMode.reset();
    appliedPreservesPitch.reset();
    appliedSkipSilence.reset();
    appliedEffects.reset();
    appliedLooping = false;
    engineDurationMs = 0;
    liveWindow.reset();
    seekHoldTicks = 0;
}

// ---- Transport: the engine brought to the intent (pause first, then the seek, then play) ----

void MediaPlaybackData::reconcile() {
    reconcileQueued = false;
    PlaybackSession* s = session.get();
    if (!s || !ready) return;
    if (float v = volume.peek(); appliedVolume != v) s->setVolume(v), appliedVolume = v;
    if (float r = speed.peek(); appliedRate != r) s->setRate(r), appliedRate = r;
    if (bool p = preservesPitch.peek(); appliedPreservesPitch != p) s->setPreservesPitch(p), appliedPreservesPitch = p;
    if (bool k = skipSilence.peek(); appliedSkipSilence != k) s->setSkipSilence(k), appliedSkipSilence = k;
    if (auto e = std::make_pair(loudness.peek(), equalizer.peek()); appliedEffects != e) s->setAudioEffects(e.first, e.second), appliedEffects = e;
    if (SeekMode m = seekMode.peek(); appliedSeekMode != m) s->setSeekMode(m), appliedSeekMode = m;
    if (bool looping = loopState(); s->loopsNatively() && appliedLooping != looping) s->setLooping(looping), appliedLooping = looping;
    bool play = wantPlaying;
    if (!play && appliedPlaying) {
        s->pause();
        appliedPlaying = false;
        pauseSettleTicks = kPauseSettleTicks;
    }
    if (int64_t seek = pendingSeek; seek != kNoSeek) {
        pendingSeek = kNoSeek;
        if (engineDurationMs > 0 || liveWindow) {
            ended = false;
            seekOnSerial(seek);
        }
    }
    if (play && !appliedPlaying) {
        if (ended) {  // (play at the end: from the start)
            ended = false;
            seekOnSerial(0);
            sliderPos.set(0);
            currentTime.set(0);
        }
        s->play();
        appliedPlaying = true;
    }
    isPlaying.set(appliedPlaying);
}

void MediaPlaybackData::seekOnSerial(int64_t positionMs) {
    if (!session) return;
    seekHoldTicks = kSeekHoldTicks;
    pauseSettleTicks = 0;
    if (engineDurationMs <= 0 && liveWindow) seekTargetMs = std::clamp(positionMs, liveWindow->first, liveWindow->second);
    else seekTargetMs = std::clamp(positionMs, int64_t(0), std::max(engineDurationMs, int64_t(0)));
    session->seekTo(seekTargetMs);
}

void MediaPlaybackData::seekTo(float value) {
    if (disposed || preview || !hasMedia.peek()) return;
    float v = std::clamp(value, 0.f, kSliderMax);
    if (engineDurationMs <= 0) {  // (a live stream: within its window, the slider spanning it; without one, not at all)
        if (liveWindow)
            seekToMillis(liveWindow->first + std::llround(double(liveWindow->second - liveWindow->first) * v / kSliderMax));
        return;
    }
    sliderPos.set(v);
    int64_t target = std::llround(double(engineDurationMs) * v / kSliderMax);
    currentTime.set(double(target) / 1000);  // (the position from now on: it doesn't move when the engine answers)
    pendingSeek = target;
    requestReconcile();
}

void MediaPlaybackData::seekToMillis(int64_t positionMs) {
    if (disposed || preview || !hasMedia.peek()) return;
    if (engineDurationMs <= 0) {
        if (!liveWindow) return;
        int64_t target = std::clamp(positionMs, liveWindow->first, liveWindow->second);
        currentTime.set(double(target) / 1000);
        sliderPos.set(windowSlider(target, *liveWindow));
        pendingSeek = target;
        requestReconcile();
        return;
    }
    int64_t target = std::clamp(positionMs, int64_t(0), engineDurationMs);
    currentTime.set(double(target) / 1000);
    sliderPos.set(std::clamp(float(target) / float(engineDurationMs) * kSliderMax, 0.f, kSliderMax));
    pendingSeek = target;
    requestReconcile();
}

// ---- The engine's events ----

void MediaPlaybackData::ready_(const MediaInfo& info) {
    if (ready) return;
    ready = true;
    applyInfo(info);
    if (engineDurationMs <= 0 && session) updateLiveWindow(*session);
    reconcile();  // (before hasMedia: whoever sees the media ready sees its playing with it)
    isLoading.set(false);
    hasMedia.set(true);
}

void MediaPlaybackData::itemTransition(const MediaInfo& info) {
    int next = prepared && prepared->queued ? prepared->index : nextIndex(index());
    prepared.reset();
    if (next < 0) return;
    queue.index = next;
    currentIndex.set(next);
    ended = false;
    seekHoldTicks = pauseSettleTicks = 0;
    metadata = VideoMetadata();
    applyInfo(info);
    publishPosition(0);
    if (onItemChanged) onItemChanged(next);
}

void MediaPlaybackData::applyInfo(const MediaInfo& info) {
    engineDurationMs = std::max(info.durationMs, int64_t(0));
    duration.set(double(engineDurationMs) / 1000);
    metadata.setTitle(info.title);
    metadata.setDuration(engineDurationMs > 0 ? std::optional<int64_t>(engineDurationMs) : std::nullopt);
    metadata.setMimeType(info.mimeType);
    metadata.setBitrate(info.bitrate);
    metadata.setFrameRate(info.frameRate);
    metadata.setAudioChannels(info.audioChannels);
    metadata.setAudioSampleRate(info.audioSampleRate);
    videoSize(info.width, info.height);
}

void MediaPlaybackData::videoSize(int width, int height) {
    metadata.setWidth(width > 0 ? std::optional<int>(width) : std::nullopt);
    metadata.setHeight(height > 0 ? std::optional<int>(height) : std::nullopt);
    videoWidth.set(std::max(width, 0));
    videoHeight.set(std::max(height, 0));
    if (sizeListener && width > 0 && height > 0) sizeListener();
}

void MediaPlaybackData::looped() {
    if (!ready) return;
    seekHoldTicks = 0;
    publishPosition(0);
    if (onRestart) onRestart();
}

void MediaPlaybackData::ended_() {
    if (!ready || ended) return;
    int next = loopState() ? -1 : nextIndex(index());
    if (next >= 0 && next != index()) return advanceTo(next);
    if (loopState() || next == index()) {  // (again from the start)
        seekOnSerial(0);
        if (session) session->play();
        sliderPos.set(0);
        currentTime.set(0);
        wantPlaying = appliedPlaying = true;
        isPlaying.set(true);
        if (onRestart) onRestart();
    } else {  // paused at the end, the last picture shown
        ended = true;
        wantPlaying = false;
        if (session) session->pause();
        appliedPlaying = false;
        isPlaying.set(false);
        sliderPos.set(kSliderMax);
        currentTime.set(duration.peek());
        if (onPlaybackEnded) onPlaybackEnded();
    }
}

void MediaPlaybackData::fail(SessionErrorKind kind, const std::string& message) {
    closeSession();
    wantPlaying = false;
    // The other states first: whoever sees the error sees the final state with it.
    isLoading.set(false);
    isPlaying.set(false);
    hasMedia.set(false);
    VideoPlayerError failure = kind == SessionErrorKind::Source    ? VideoPlayerError(VideoPlayerError::SourceError{message})
                               : kind == SessionErrorKind::Network ? VideoPlayerError(VideoPlayerError::NetworkError{message})
                               : kind == SessionErrorKind::Codec   ? VideoPlayerError(VideoPlayerError::CodecError{message})
                                                                   : VideoPlayerError(VideoPlayerError::UnknownError{message});
    error.set(failure);
    if (onError) onError(failure);
}

// ---- The position: read ten times a second while it plays ----

void MediaPlaybackData::tick() {
    PlaybackSession* s = session.get();
    if (!s) return;
    if (seekHoldTicks > 0) {
        --seekHoldTicks;
    } else if (!ready || ended || userDragging.peek()) {
    } else if (appliedPlaying) {
        if (engineDurationMs <= 0) updateLiveWindow(*s);
        int64_t position = s->positionMs();
        publishPosition(position);
        if (engineDurationMs > 0 && engineDurationMs - position <= kPreloadMs) prepareNext();
    } else if (pauseSettleTicks > 0) {
        --pauseSettleTicks;
        publishPosition(s->displayedFrameMs().value_or(s->positionMs()));  // (paused: the frame shown's)
    }
}

void MediaPlaybackData::updateLiveWindow(PlaybackSession& s) {
    auto window = s.seekableMs();
    if (window && window->second <= window->first) window.reset();
    liveWindow = window;
    isLive.set(true);
    seekableStart.set(window ? window->first : 0);
    seekableEnd.set(window ? window->second : 0);
}

void MediaPlaybackData::publishPosition(int64_t positionMs) {
    if (engineDurationMs <= 0 && liveWindow) {
        currentTime.set(double(positionMs) / 1000);
        sliderPos.set(windowSlider(positionMs, *liveWindow));
        return;
    }
    int64_t pos = std::clamp(positionMs, int64_t(0), engineDurationMs > 0 ? engineDurationMs : INT64_MAX);
    currentTime.set(double(pos) / 1000);
    sliderPos.set(engineDurationMs > 0 ? std::clamp(float(pos) / float(engineDurationMs) * kSliderMax, 0.f, kSliderMax) : 0.f);
}

// ---- Sessions over the simpler VideoEngine ----

namespace {
struct LegacySession final : PlaybackSession {
    std::unique_ptr<VideoEngine> engine;
    std::shared_ptr<SessionListener> listener;
    std::shared_ptr<std::atomic<bool>> released = std::make_shared<std::atomic<bool>>(false);
    double seekTarget = 0;

    LegacySession(const PlaybackOptions& options, const std::string& uri, std::shared_ptr<SessionListener> l) : listener(std::move(l)) {
        auto told = std::make_shared<bool>(false);
        auto gone = released;
        std::weak_ptr<SessionListener> weak = listener;
        auto say = [gone, weak](auto&& f) {
            if (*gone) return;
            if (auto l = weak.lock()) f(*l);
        };
        auto selfPtr = std::make_shared<VideoEngine*>(nullptr);
        VideoEngine::Events events{
            .frame = [say] { say([](SessionListener& l) { l.onFrame(); }); },
            .info =
                [say, told](VideoEngine::Info info) {
                    say([&](SessionListener& l) {
                        if (*told) return l.onVideoSize(info.width, info.height);
                        *told = true;
                        MediaInfo m;
                        m.durationMs = int64_t(std::llround(info.duration * 1000));
                        m.width = info.width, m.height = info.height;
                        m.title = info.title, m.mimeType = info.mimeType;
                        if (info.bitrate > 0) m.bitrate = info.bitrate;
                        if (info.frameRate > 0) m.frameRate = info.frameRate;
                        if (info.audioChannels > 0) m.audioChannels = info.audioChannels;
                        if (info.audioSampleRate > 0) m.audioSampleRate = info.audioSampleRate;
                        l.onReady(m);
                    });
                },
            .buffering = [say](bool held) { say([&](SessionListener& l) { l.onBuffering(held); }); },
            .seeked =
                [say, selfPtr] {
                    say([&](SessionListener& l) { l.onSeekCompleted(*selfPtr ? int64_t(std::llround((*selfPtr)->position() * 1000)) : 0); });
                },
            .ended = [say] { say([](SessionListener& l) { l.onEnded(); }); },
            .error =
                [say](VideoPlayerError e) {
                    SessionErrorKind kind = std::visit(
                        [](const auto& x) {
                            using X = std::decay_t<decltype(x)>;
                            if constexpr (std::is_same_v<X, VideoPlayerError::SourceError>) return SessionErrorKind::Source;
                            else if constexpr (std::is_same_v<X, VideoPlayerError::NetworkError>) return SessionErrorKind::Network;
                            else if constexpr (std::is_same_v<X, VideoPlayerError::CodecError>) return SessionErrorKind::Codec;
                            else return SessionErrorKind::Unknown;
                        },
                        e.kompoz_value);
                    say([&](SessionListener& l) { l.onError(kind, e.message()); });
                },
            .tick = {},
            .playing = [say](bool playing) {
                if (!playing) say([](SessionListener& l) { l.onPausedByEngine(); });
            },
        };
        engine = makeVideoEngine({options.audioMode, options.cacheConfig}, std::move(events), [](std::function<void()> f) { runOnUiThread(std::move(f)); });
        *selfPtr = engine.get();
        if (!engine) {
            if (auto l = listener) l->onError(SessionErrorKind::Unknown, "No media player on this platform");
            return;
        }
        static const std::string asset = "kompoz-asset:";
        if (uri.rfind(asset, 0) == 0) engine->openAsset(uri.substr(asset.size()));
        else engine->open(uri);
    }
    ~LegacySession() override { release(); }
    void play() override {
        if (engine) engine->play();
    }
    void pause() override {
        if (engine) engine->pause();
    }
    void seekTo(int64_t positionMs) override {
        if (engine) engine->seek(double(positionMs) / 1000);
    }
    void setVolume(float volume) override {
        if (engine) engine->setVolume(volume);
    }
    void setRate(float rate) override {
        if (engine) engine->setRate(rate);
    }
    int64_t positionMs() override { return engine ? int64_t(std::llround(engine->position() * 1000)) : 0; }
    void setOutputSize(int width, int height) override {
        if (engine) engine->setOutputSize(width, height);
    }
    bool lastFrame(std::vector<uint8_t>& rgba, int& width, int& height) override { return engine && engine->lastFrame(rgba, width, height); }
    void release() override {
        if (released->exchange(true)) return;
        if (engine) engine->close();
        engine.reset();
    }
};

struct LegacyEngine final : PlaybackEngine {
    PlaybackOptions options;
    explicit LegacyEngine(PlaybackOptions o) : options(std::move(o)) {}
    std::unique_ptr<PlaybackSession> open(const std::string& uri, std::shared_ptr<SessionListener> listener,
                                          const std::map<std::string, std::string>&) override {
        return std::make_unique<LegacySession>(options, uri, std::move(listener));
    }
    std::optional<std::string> assetUri(const std::string& fileName) override { return "kompoz-asset:" + fileName; }
    void clearCache() override {
        // (the cache is the platform's: a session made only for it)
        if (auto e = makeVideoEngine({options.audioMode, options.cacheConfig}, {}, [](std::function<void()> f) { runOnUiThread(std::move(f)); }))
            e->clearCache();
    }
};

PlaybackEngineFactory& playbackFactory() {
    static PlaybackEngineFactory factory;
    return factory;
}
} // namespace

void setPlaybackEngineFactory(PlaybackEngineFactory factory) { playbackFactory() = std::move(factory); }
std::unique_ptr<PlaybackEngine> makePlaybackEngine(PlaybackOptions options) {
    if (playbackFactory()) return playbackFactory()(std::move(options));
    if (hasVideoEngineFactory()) return std::make_unique<LegacyEngine>(std::move(options));
    return nullptr;
}

} // namespace detail

// ---- MediaPlaybackState ----

using detail::MediaPlaybackData;

MediaPlaybackState::MediaPlaybackState(AudioMode audioMode, CacheConfig cacheConfig, bool audioOnly)
    : data_(std::make_shared<MediaPlaybackData>()) {
    data_->engine = detail::makePlaybackEngine({audioMode, cacheConfig, audioOnly});
}

bool MediaPlaybackState::hasMedia() const { return data_->hasMedia.get(); }
bool MediaPlaybackState::isPlaying() const { return data_->isPlaying.get(); }
bool MediaPlaybackState::isLoading() const { return data_->isLoading.get(); }
std::optional<VideoPlayerError> MediaPlaybackState::error() const { return data_->error.get(); }
double MediaPlaybackState::currentTime() const { return data_->currentTime.get(); }
double MediaPlaybackState::duration() const { return data_->duration.get(); }
VideoMetadata MediaPlaybackState::metadata() const { return data_->metadata; }
int MediaPlaybackState::videoWidth() const { return data_->videoWidth.get(); }
int MediaPlaybackState::videoHeight() const { return data_->videoHeight.get(); }
float MediaPlaybackState::sliderPos() const { return data_->sliderPos.get(); }
void MediaPlaybackState::setSliderPos(float value) const { data_->sliderPos.set(value); }
bool MediaPlaybackState::userDragging() const { return data_->userDragging.get(); }
void MediaPlaybackState::setUserDragging(bool value) const { data_->userDragging.set(value); }
RepeatMode MediaPlaybackState::repeatMode() const { return data_->repeat.get(); }
void MediaPlaybackState::setRepeatMode(RepeatMode mode) const {
    auto& d = *data_;
    d.repeat.set(mode);
    d.post([](MediaPlaybackData& d) { d.dropPrepared(); });
    d.requestReconcile();
}
bool MediaPlaybackState::loop() const { return data_->repeat.get() == RepeatMode::ONE; }
void MediaPlaybackState::setLoop(bool value) const {
    RepeatMode now = data_->repeat.peek();
    setRepeatMode(value ? RepeatMode::ONE : now == RepeatMode::ONE ? RepeatMode::OFF : now);
}
std::vector<MediaItem> MediaPlaybackState::playlist() const { return data_->playlist.get(); }
int MediaPlaybackState::currentIndex() const { return data_->currentIndex.get(); }
bool MediaPlaybackState::shuffle() const { return data_->shuffle.get(); }
void MediaPlaybackState::setShuffle(bool value) const {
    auto& d = *data_;
    if (d.shuffle.peek() == value) return;
    d.shuffle.set(value);
    d.queue.reorder(value);
    d.post([](MediaPlaybackData& d) { d.dropPrepared(); });
}
std::vector<MediaTrack> MediaPlaybackState::tracks() const { return data_->tracks.get(); }
std::vector<std::string> MediaPlaybackState::cues() const { return data_->cues.get(); }
void MediaPlaybackState::selectTrack(const MediaTrack& track) const {
    if (data_->disposed || data_->preview) return;
    std::string id = track.id;
    data_->post([id](MediaPlaybackData& d) {
        if (d.session && d.ready) d.session->selectTrack(id);
    });
}
void MediaPlaybackState::clearTrackSelection(TrackType type) const {
    if (data_->disposed || data_->preview) return;
    if (type == TrackType::TEXT) data_->cues.set({});
    data_->post([type](MediaPlaybackData& d) {
        if (d.session && d.ready) d.session->clearTrackSelection(type);
    });
}
bool MediaPlaybackState::hasNext() const {
    data_->currentIndex.get();  // (observed with it)
    return data_->nextIndex(data_->index()) >= 0;
}
std::function<void(int)> MediaPlaybackState::onItemChanged() const { return data_->onItemChanged; }
void MediaPlaybackState::setOnItemChanged(std::function<void(int)> callback) const { data_->onItemChanged = std::move(callback); }
std::function<void(TimedMetadata)> MediaPlaybackState::onTimedMetadata() const { return data_->onTimedMetadata; }
void MediaPlaybackState::setOnTimedMetadata(std::function<void(TimedMetadata)> callback) const { data_->onTimedMetadata = std::move(callback); }
float MediaPlaybackState::volume() const { return data_->volume.get(); }
void MediaPlaybackState::setVolume(float value) const {
    data_->volume.set(std::clamp(value, 0.f, 1.f));
    data_->requestReconcile();
}
float MediaPlaybackState::playbackSpeed() const { return data_->speed.get(); }
void MediaPlaybackState::setPlaybackSpeed(float value) const {
    data_->speed.set(std::clamp(value, MIN_PLAYBACK_SPEED, MAX_PLAYBACK_SPEED));
    data_->requestReconcile();
}
bool MediaPlaybackState::preservesPitch() const { return data_->preservesPitch.get(); }
void MediaPlaybackState::setPreservesPitch(bool value) const {
    data_->preservesPitch.set(value);
    data_->requestReconcile();
}
bool MediaPlaybackState::skipSilence() const { return data_->skipSilence.get(); }
void MediaPlaybackState::setSkipSilence(bool value) const {
    data_->skipSilence.set(value);
    data_->requestReconcile();
}
float MediaPlaybackState::loudnessGainDb() const { return data_->loudness.get(); }
void MediaPlaybackState::setLoudnessGainDb(float value) const {
    data_->loudness.set(std::clamp(value, 0.f, MAX_LOUDNESS_GAIN_DB));
    data_->requestReconcile();
}
std::vector<EqualizerBand> MediaPlaybackState::equalizer() const { return data_->equalizer.get(); }
void MediaPlaybackState::setEqualizer(std::vector<EqualizerBand> bands) const {
    for (auto& b : bands) b.gainDb = std::clamp(b.gainDb, -MAX_EQUALIZER_GAIN_DB, MAX_EQUALIZER_GAIN_DB);
    data_->equalizer.set(std::move(bands));
    data_->requestReconcile();
}
std::optional<float> MediaPlaybackState::outputLevelDb() const { return data_->session ? data_->session->outputLevelDb() : std::nullopt; }
SeekMode MediaPlaybackState::seekMode() const { return data_->seekMode.get(); }
void MediaPlaybackState::setSeekMode(SeekMode mode) const {
    data_->seekMode.set(mode);
    data_->requestReconcile();
}
std::string MediaPlaybackState::positionText() const { return detail::formatTime(currentTime()); }
std::string MediaPlaybackState::durationText() const { return detail::formatTime(duration()); }
std::function<void()> MediaPlaybackState::onPlaybackEnded() const { return data_->onPlaybackEnded; }
void MediaPlaybackState::setOnPlaybackEnded(std::function<void()> callback) const { data_->onPlaybackEnded = std::move(callback); }
std::function<void()> MediaPlaybackState::onRestart() const { return data_->onRestart; }
void MediaPlaybackState::setOnRestart(std::function<void()> callback) const { data_->onRestart = std::move(callback); }
std::function<void(VideoPlayerError)> MediaPlaybackState::onError() const { return data_->onError; }
void MediaPlaybackState::setOnError(std::function<void(VideoPlayerError)> callback) const { data_->onError = std::move(callback); }
int64_t MediaPlaybackState::positionMs() const { return std::llround(currentTime() * 1000); }
bool MediaPlaybackState::isLive() const { return data_->isLive.get(); }
PlaybackStats MediaPlaybackState::stats() const { return data_->session ? data_->session->stats() : PlaybackStats{}; }
int64_t MediaPlaybackState::seekableStartMs() const { return data_->seekableStart.get(); }
int64_t MediaPlaybackState::seekableEndMs() const { return data_->seekableEnd.get(); }
int64_t MediaPlaybackState::durationMs() const { return std::llround(duration() * 1000); }

void MediaPlaybackState::openUri(std::string uri, InitialPlayerState initializeplayerState) const {
    setPlaylist({MediaItem(std::move(uri))}, 0, initializeplayerState);
}
void MediaPlaybackState::openUri(std::string uri, std::map<std::string, std::string> headers, InitialPlayerState initializeplayerState) const {
    setPlaylist({MediaItem(std::move(uri), std::nullopt, std::nullopt, std::nullopt, std::move(headers))}, 0, initializeplayerState);
}
void MediaPlaybackState::setPlaylist(std::vector<MediaItem> items, int startIndex, InitialPlayerState initializeplayerState) const {
    auto& d = *data_;
    if (d.disposed || d.preview || items.empty()) return;
    int start = std::clamp(startIndex, 0, int(items.size()) - 1);
    d.playlist.set(items);
    d.queue.set(std::move(items), start, d.shuffle.peek());
    d.wantPlaying = initializeplayerState == InitialPlayerState::PLAY;
    d.openIndex(start);
}
void MediaPlaybackState::openFile(const PlatformFile& file, InitialPlayerState initializeplayerState) const {
    openUri(file.path(), initializeplayerState);
}
void MediaPlaybackState::openAsset(std::string fileName, InitialPlayerState initializeplayerState) const {
    std::optional<std::string> uri = data_->engine ? data_->engine->assetUri(fileName) : std::nullopt;
    openUri(uri ? *uri : fileName, initializeplayerState);  // (no engine: its open says there is no player)
}
void MediaPlaybackState::next() const {
    auto& d = *data_;
    if (d.disposed || d.preview) return;
    if (int next = d.nextIndex(d.index()); next >= 0) d.openIndex(next);
}
void MediaPlaybackState::previous() const {
    auto& d = *data_;
    if (d.disposed || d.preview || d.index() < 0) return;
    int previous = d.previousIndex(d.index());
    if (previous < 0 || positionMs() > PREVIOUS_RESTARTS_AFTER_MS) seekToMillis(0);
    else d.openIndex(previous);
}
void MediaPlaybackState::skipTo(int index) const {
    auto& d = *data_;
    if (d.disposed || d.preview || index < 0 || index >= int(d.queue.items.size())) return;
    d.openIndex(index);
}
void MediaPlaybackState::play() const {
    auto& d = *data_;
    if (d.disposed || d.preview) return;
    d.wantPlaying = true;
    if (d.hasMedia.peek()) d.isPlaying.set(true);
    d.requestReconcile();
}
void MediaPlaybackState::pause() const {
    auto& d = *data_;
    if (d.disposed || d.preview) return;
    d.wantPlaying = false;
    d.isPlaying.set(false);
    d.requestReconcile();
}
void MediaPlaybackState::stop() const {
    auto& d = *data_;
    if (d.disposed || d.preview) return;
    d.wantPlaying = false;
    d.isPlaying.set(false);
    if (d.hasMedia.peek()) {
        d.sliderPos.set(0);
        d.currentTime.set(0);
        d.pendingSeek = 0;
    }
    d.requestReconcile();
}
void MediaPlaybackState::seekTo(float value) const { data_->seekTo(value); }
void MediaPlaybackState::seekToMillis(int64_t positionMs) const { data_->seekToMillis(positionMs); }
void MediaPlaybackState::seekStart(float value) const {
    data_->userDragging.set(true);
    data_->sliderPos.set(value);
}
void MediaPlaybackState::seekFinished() const {
    seekTo(data_->sliderPos.peek());
    data_->userDragging.set(false);
}
void MediaPlaybackState::restart() const {
    seekTo(0);
    play();
}
void MediaPlaybackState::clearError() const { data_->error.set(std::nullopt); }
void MediaPlaybackState::clearCache() const {
    if (data_->engine && !data_->preview) data_->engine->clearCache();
}
void MediaPlaybackState::dispose() const {
    auto& d = *data_;
    if (d.disposed) return;
    d.isPlaying.set(false);
    d.dropPrepared();
    d.closeSession();
    d.disposed = true;
}

MediaPlaybackState createMediaPlaybackState(AudioMode audioMode, CacheConfig cacheConfig, bool audioOnly) {
    return MediaPlaybackState(audioMode, cacheConfig, audioOnly);
}

} // namespace kompoz
