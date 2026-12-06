// The video player's engine on Android (media_playback.hpp's PlaybackEngine, as Nucleus's
// AndroidPlaybackEngine): a session per source, each a dev.kompoz.KompozVideoPlayer, Media3's ExoPlayer
// decoding into a SurfaceTexture. Its frames come from a thread of its own, drawn there (OpenGL ES) as
// RGBA at the surface's size, kept here and the common code told; its commands and its other events
// are on the UI thread (native Kompoz's, the main looper), Java's calls and callbacks alike.
// Where the app isn't built with it (no KompozVideoPlayer class), no engine is set: a surface says
// video can't be played. Picture-in-picture is the activity's (KompozActivity's pip methods).

#include "android_video.hpp"

#include "android_ime.hpp"
#include "../common/audio_effects.hpp"

#include <kompoz/media_downloads.hpp>
#include <kompoz/media_session.hpp>
#include <kompoz/runtime.hpp>
#include <kompoz/videoplayer.hpp>

#include <jni.h>

#include <atomic>
#include <map>
#include <mutex>
#include <thread>

namespace kompoz::android_video {

namespace {

JNIEnv* env() { return static_cast<JNIEnv*>(android_ime::jniEnv()); }

bool failed(JNIEnv* e) {
    if (!e->ExceptionCheck()) return false;
    e->ExceptionDescribe();
    e->ExceptionClear();
    return true;
}

std::string str(JNIEnv* e, jstring s) {
    if (!s) return {};
    const char* c = e->GetStringUTFChars(s, nullptr);
    std::string out = c ? c : "";
    if (c) e->ReleaseStringUTFChars(s, c);
    return out;
}

jobject gActivity = nullptr;
jclass gClass = nullptr;  // KompozVideoPlayer (none: the app isn't built with Media3)
jmethodID gNew, gPlay, gPause, gSeek, gSeekMode, gSetVolume, gSetRate, gPitch, gSkipSilence, gLooping, gQueueNext, gClearNext, gSelect, gClearSelection,
    gPosition, gSeekable, gDisplayed, gStats, gSetOutputSize, gClearCache, gRelease;
jmethodID gPipSupported, gEnterPip, gPipAuto;
jclass gSession = nullptr;  // KompozMediaSession (the system's media controls: Media3's MediaSession)
jmethodID gSessionStart, gSessionUpdate, gSessionRelease;
jclass gThumbnail = nullptr;  // KompozVideoThumbnail (loadVideoThumbnail: MediaMetadataRetriever)
jmethodID gThumbnailGrab;
jclass gDownloads = nullptr;  // KompozMediaDownloads (MediaDownloads: Media3's DownloadManager)
jmethodID gDownloadsStart, gDownloadsDownload, gDownloadsRemove;

// A map as a Java String[] of its names and values in turn.
jobjectArray pairsOf(JNIEnv* e, const std::map<std::string, std::string>& map) {
    jclass stringClass = e->FindClass("java/lang/String");
    jobjectArray pairs = e->NewObjectArray(jsize(map.size() * 2), stringClass, nullptr);
    jsize i = 0;
    for (const auto& [name, value] : map) {
        for (const std::string* text : {&name, &value}) {
            jstring s = e->NewStringUTF(text->c_str());
            e->SetObjectArrayElement(pairs, i++, s);
            e->DeleteLocalRef(s);
        }
    }
    e->DeleteLocalRef(stringClass);
    return pairs;
}

using detail::MediaInfo;
using detail::PlaybackSession;
using detail::SessionErrorKind;
using detail::SessionListener;

class AndroidSession final : public PlaybackSession {
public:
    AndroidSession(const std::string& uri, std::shared_ptr<SessionListener> listener, const std::map<std::string, std::string>& headers,
                   const detail::PlaybackOptions& options)
        : listener_(std::move(listener)) {
        JNIEnv* e = env();
        jobjectArray pairs = pairsOf(e, headers);
        jstring juri = e->NewStringUTF(uri.c_str());
        jint interruption = jint(options.audioMode.interruptionMode);  // (DoNotMix 0, MixWithOthers 1, DuckOthers 2)
        jobject local = e->NewObject(gClass, gNew, gActivity, jlong(reinterpret_cast<intptr_t>(this)), jlong(reinterpret_cast<intptr_t>(&effects_)), juri, pairs, interruption,
                                     jboolean(options.cacheConfig.enabled), jlong(options.cacheConfig.maxCacheSizeBytes), jboolean(options.audioOnly));
        e->DeleteLocalRef(juri);
        e->DeleteLocalRef(pairs);
        if (!failed(e) && local) {
            java_ = e->NewGlobalRef(local);
            e->DeleteLocalRef(local);
        } else {
            listener_->onError(SessionErrorKind::Unknown, "Media3's player couldn't be made");
        }
    }
    ~AndroidSession() override { release(); }

    void play() override { call(gPlay); }
    void pause() override { call(gPause); }
    void seekTo(int64_t positionMs) override { call(gSeek, jlong(positionMs)); }
    void setSeekMode(SeekMode mode) override { call(gSeekMode, jboolean(mode == SeekMode::EXACT)); }
    bool seeksToKeyFrames() const override { return true; }
    void setVolume(float volume) override { call(gSetVolume, jfloat(volume)); }
    void setRate(float rate) override { call(gSetRate, jfloat(rate)); }
    void setPreservesPitch(bool preserves) override { call(gPitch, jboolean(preserves)); }
    bool skipsSilence() const override { return true; }
    void setSkipSilence(bool skip) override { call(gSkipSilence, jboolean(skip)); }
    void setAudioEffects(float loudnessGainDb, const std::vector<EqualizerBand>& bands) override { effects_.set(loudnessGainDb, bands); }
    std::optional<float> outputLevelDb() const override { return effects_.levelDb(); }
    bool loopsNatively() const override { return true; }
    void setLooping(bool looping) override { call(gLooping, jboolean(looping)); }
    bool queuesNext() const override { return true; }
    void queueNext(const std::string& uri) override { callString(gQueueNext, uri); }
    void clearNext() override { call(gClearNext); }
    void selectTrack(const std::string& id) override { callString(gSelect, id); }
    void clearTrackSelection(TrackType type) override { call(gClearSelection, jint(type)); }  // (AUDIO 0, VIDEO 1, TEXT 2)
    int64_t positionMs() override {
        if (!java_) return 0;
        JNIEnv* e = env();
        jlong ms = e->CallLongMethod(java_, gPosition);
        return failed(e) ? 0 : int64_t(ms);
    }
    std::optional<std::pair<int64_t, int64_t>> seekableMs() override {
        jlongArray window = longs(gSeekable);
        if (!window) return std::nullopt;
        jlong v[2] = {};
        env()->GetLongArrayRegion(window, 0, 2, v);
        env()->DeleteLocalRef(window);
        return std::pair<int64_t, int64_t>{v[0], v[1]};
    }
    std::optional<int64_t> displayedFrameMs() override {
        if (!java_) return std::nullopt;
        JNIEnv* e = env();
        jlong ms = e->CallLongMethod(java_, gDisplayed);
        if (failed(e) || ms < 0) return std::nullopt;
        return int64_t(ms);
    }
    PlaybackStats stats() override {
        PlaybackStats out;
        if (jlongArray values = longs(gStats)) {
            jlong v[3] = {};
            env()->GetLongArrayRegion(values, 0, 3, v);
            env()->DeleteLocalRef(values);
            out.renderedFrames = v[0], out.droppedFrames = v[1], out.bufferedAheadMs = v[2];
        }
        return out;
    }
    void setOutputSize(int width, int height) override { call(gSetOutputSize, jint(width), jint(height)); }
    bool lastFrame(std::vector<uint8_t>& rgba, int& width, int& height) override {
        std::lock_guard lock(frameLock_);
        if (frame_.empty()) return false;
        rgba = frame_;
        width = frameWidth_, height = frameHeight_;
        return true;
    }
    void release() override {
        if (!java_) return;
        JNIEnv* e = env();
        e->CallVoidMethod(java_, gRelease);  // (its frames' thread done: nothing said after it)
        failed(e);
        e->DeleteGlobalRef(java_);
        java_ = nullptr;
    }

    // From Java: a frame on the frames' thread (RGBA rows, width * 4 bytes).
    void frame(const uint8_t* rgba, int width, int height) {
        {
            std::lock_guard lock(frameLock_);
            frame_.assign(rgba, rgba + size_t(width) * size_t(height) * 4);
            frameWidth_ = width, frameHeight_ = height;
        }
        listener_->onFrame();
    }
    SessionListener& listener() { return *listener_; }

private:
    template <class... A>
    void call(jmethodID method, A... args) {
        if (!java_) return;
        JNIEnv* e = env();
        e->CallVoidMethod(java_, method, args...);
        failed(e);
    }
    void callString(jmethodID method, const std::string& text) {
        if (!java_) return;
        JNIEnv* e = env();
        jstring s = e->NewStringUTF(text.c_str());
        e->CallVoidMethod(java_, method, s);
        e->DeleteLocalRef(s);
        failed(e);
    }
    jlongArray longs(jmethodID method) {
        if (!java_) return nullptr;
        JNIEnv* e = env();
        auto values = static_cast<jlongArray>(e->CallObjectMethod(java_, method));
        if (failed(e)) return nullptr;
        return values;
    }
    std::shared_ptr<SessionListener> listener_;
    platform::AudioEffects effects_;  // (ExoPlayer's playback thread processes through it: kept until the player is released)
    jobject java_ = nullptr;
    std::mutex frameLock_;
    std::vector<uint8_t> frame_;
    int frameWidth_ = 0, frameHeight_ = 0;
};

class AndroidEngine final : public detail::PlaybackEngine {
public:
    explicit AndroidEngine(detail::PlaybackOptions options) : options_(std::move(options)) {}
    std::unique_ptr<PlaybackSession> open(const std::string& uri, std::shared_ptr<SessionListener> listener,
                                          const std::map<std::string, std::string>& headers) override {
        return std::make_unique<AndroidSession>(uri, std::move(listener), headers, options_);
    }
    std::optional<std::string> assetUri(const std::string& fileName) override { return "asset:///" + fileName; }  // (the APK's)
    void clearCache() override {
        if (!options_.cacheConfig.enabled) return;
        JNIEnv* e = env();
        e->CallStaticVoidMethod(gClass, gClearCache, gActivity, jlong(options_.cacheConfig.maxCacheSizeBytes));
        failed(e);
    }

private:
    detail::PlaybackOptions options_;
};

// The system's media controls: a KompozMediaSession of Java's each, its commands back through
// nativeCommand by the session's number.
std::mutex& mediaSessionsLock() {
    static std::mutex m;
    return m;
}
std::map<jlong, std::function<void(SessionCommand)>>& mediaSessions() {
    static std::map<jlong, std::function<void(SessionCommand)>> handlers;
    return handlers;
}
class AndroidMediaSession final : public PlatformMediaSession {
public:
    AndroidMediaSession() {
        static std::atomic<jlong> next{0};
        id_ = ++next;
    }
    ~AndroidMediaSession() override { release(); }
    void start(std::function<void(SessionCommand)> onCommand) override {
        if (session_ || released_) return;
        {
            std::lock_guard lock(mediaSessionsLock());
            mediaSessions()[id_] = std::move(onCommand);
        }
        JNIEnv* e = env();
        jobject local = e->CallStaticObjectMethod(gSession, gSessionStart, gActivity, id_);
        if (failed(e) || !local) return;
        session_ = e->NewGlobalRef(local);
        e->DeleteLocalRef(local);
    }
    void update(const SessionState& s) override {
        if (!session_ || released_) return;
        JNIEnv* e = env();
        auto text = [&](const std::optional<std::string>& t) { return t ? e->NewStringUTF(t->c_str()) : nullptr; };
        jstring title = text(s.title), artist = text(s.artist), artwork = text(s.artworkUri);
        e->CallVoidMethod(session_, gSessionUpdate, title, artist, artwork, jboolean(s.playing), jlong(s.positionMs), jlong(s.durationMs),
                          jboolean(s.hasNext), jboolean(s.hasPrevious));
        failed(e);
        for (jstring t : {title, artist, artwork})
            if (t) e->DeleteLocalRef(t);
    }
    void release() override {
        if (released_) return;
        released_ = true;
        {
            std::lock_guard lock(mediaSessionsLock());
            mediaSessions().erase(id_);
        }
        if (!session_) return;
        JNIEnv* e = env();
        e->CallVoidMethod(session_, gSessionRelease);
        failed(e);
        e->DeleteGlobalRef(session_);
        session_ = nullptr;
    }

private:
    jlong id_ = 0;
    jobject session_ = nullptr;
    bool released_ = false;
};

AndroidSession* sessionOf(jlong p) { return reinterpret_cast<AndroidSession*>(p); }

MediaInfo infoOf(JNIEnv* env, jint width, jint height, jlong durationMs, jboolean hasAudio, jfloat frameRate, jstring title, jstring mimeType,
                 jlong bitrate, jint channels, jint sampleRate) {
    MediaInfo info;
    info.width = width, info.height = height;
    info.durationMs = durationMs;
    info.hasAudio = hasAudio;
    if (frameRate > 0) info.frameRate = frameRate;
    if (title) info.title = str(env, title);
    if (mimeType) info.mimeType = str(env, mimeType);
    if (bitrate > 0) info.bitrate = bitrate;
    if (channels > 0) info.audioChannels = channels;
    if (sampleRate > 0) info.audioSampleRate = sampleRate;
    return info;
}

} // namespace

void init(void* envPointer, void* activity) {
    auto* e = static_cast<JNIEnv*>(envPointer);
    if (gActivity) e->DeleteGlobalRef(gActivity);
    gActivity = e->NewGlobalRef(static_cast<jobject>(activity));
    // Picture-in-picture: the activity's.
    if (!gPipSupported) {
        jclass activityClass = e->FindClass("dev/kompoz/KompozActivity");
        gPipSupported = e->GetMethodID(activityClass, "pipSupported", "()Z");
        gEnterPip = e->GetMethodID(activityClass, "enterPip", "(F)Z");
        gPipAuto = e->GetMethodID(activityClass, "setPipAuto", "(ZF)V");
        e->DeleteLocalRef(activityClass);
        failed(e);
    }
    detail::setPictureInPicture({.supported =
                                     [] {
                                         JNIEnv* e = env();
                                         bool yes = e->CallBooleanMethod(gActivity, gPipSupported);
                                         return !failed(e) && yes;
                                     },
                                 .enter =
                                     [](float aspectRatio) {
                                         JNIEnv* e = env();
                                         bool entered = e->CallBooleanMethod(gActivity, gEnterPip, jfloat(aspectRatio));
                                         return !failed(e) && entered;
                                     },
                                 .autoEnter =
                                     [](bool enabled, float aspectRatio) {
                                         JNIEnv* e = env();
                                         e->CallVoidMethod(gActivity, gPipAuto, jboolean(enabled), jfloat(aspectRatio));
                                         failed(e);
                                     }});
    // loadVideoThumbnail: MediaMetadataRetriever (platform/android/java), on a thread of its own.
    if (!gThumbnail) {
        jclass local = e->FindClass("dev/kompoz/KompozVideoThumbnail");
        if (local && !e->ExceptionCheck()) {
            gThumbnail = static_cast<jclass>(e->NewGlobalRef(local));
            gThumbnailGrab = e->GetStaticMethodID(gThumbnail, "grab", "(Landroid/content/Context;Ljava/lang/String;[Ljava/lang/String;JI)[B");
            e->DeleteLocalRef(local);
        }
        if (failed(e) && gThumbnail) {
            e->DeleteGlobalRef(gThumbnail);
            gThumbnail = nullptr;
        }
        e->ExceptionClear();
    }
    if (gThumbnail)
        detail::setVideoFrameGrabber([](const std::string& uri, int64_t positionMs, int maxSize, const std::map<std::string, std::string>& headers,
                                        std::function<void(std::optional<detail::VideoFrame>)> done) {
            std::thread([uri, positionMs, maxSize, headers, done = std::move(done)] {
                std::optional<detail::VideoFrame> frame;
                if (JNIEnv* e = env()) {
                    jstring juri = e->NewStringUTF(uri.c_str());
                    jobjectArray pairs = pairsOf(e, headers);
                    auto bytes = static_cast<jbyteArray>(e->CallStaticObjectMethod(gThumbnail, gThumbnailGrab, gActivity, juri, pairs, jlong(positionMs), jint(maxSize)));
                    if (!failed(e) && bytes) {
                        jsize n = e->GetArrayLength(bytes);
                        std::vector<uint8_t> all(static_cast<size_t>(n));
                        if (n > 0) e->GetByteArrayRegion(bytes, 0, n, reinterpret_cast<jbyte*>(all.data()));
                        if (n >= 8) {
                            int w = (all[0] << 24) | (all[1] << 16) | (all[2] << 8) | all[3], h = (all[4] << 24) | (all[5] << 16) | (all[6] << 8) | all[7];
                            if (w > 0 && h > 0 && size_t(n) == 8 + size_t(w) * size_t(h) * 4)
                                frame = detail::VideoFrame{std::vector<uint8_t>(all.begin() + 8, all.end()), w, h};
                        }
                    }
                    if (bytes) e->DeleteLocalRef(bytes);
                    e->DeleteLocalRef(juri);
                    e->DeleteLocalRef(pairs);
                    android_ime::threadDone();
                }
                done(std::move(frame));
            }).detach();
        });
    // The player: where the app is built with Media3 (platform/android/java-media3).
    if (!gClass) {
        jclass local = e->FindClass("dev/kompoz/KompozVideoPlayer");
        if (!local || e->ExceptionCheck()) {
            e->ExceptionClear();  // (not built with it: no player)
            return;
        }
        gClass = static_cast<jclass>(e->NewGlobalRef(local));
        e->DeleteLocalRef(local);
        gNew = e->GetMethodID(gClass, "<init>", "(Ldev/kompoz/KompozActivity;JJLjava/lang/String;[Ljava/lang/String;IZJZ)V");
        gPlay = e->GetMethodID(gClass, "play", "()V");
        gPause = e->GetMethodID(gClass, "pause", "()V");
        gSeek = e->GetMethodID(gClass, "seekTo", "(J)V");
        gSeekMode = e->GetMethodID(gClass, "setSeekMode", "(Z)V");
        gSetVolume = e->GetMethodID(gClass, "setVolume", "(F)V");
        gSetRate = e->GetMethodID(gClass, "setRate", "(F)V");
        gPitch = e->GetMethodID(gClass, "setPreservesPitch", "(Z)V");
        gSkipSilence = e->GetMethodID(gClass, "setSkipSilence", "(Z)V");
        gLooping = e->GetMethodID(gClass, "setLooping", "(Z)V");
        gQueueNext = e->GetMethodID(gClass, "queueNext", "(Ljava/lang/String;)V");
        gClearNext = e->GetMethodID(gClass, "clearNext", "()V");
        gSelect = e->GetMethodID(gClass, "selectTrack", "(Ljava/lang/String;)V");
        gClearSelection = e->GetMethodID(gClass, "clearTrackSelection", "(I)V");
        gPosition = e->GetMethodID(gClass, "position", "()J");
        gSeekable = e->GetMethodID(gClass, "seekable", "()[J");
        gDisplayed = e->GetMethodID(gClass, "displayedFrame", "()J");
        gStats = e->GetMethodID(gClass, "stats", "()[J");
        gSetOutputSize = e->GetMethodID(gClass, "setOutputSize", "(II)V");
        gClearCache = e->GetStaticMethodID(gClass, "clearCache", "(Ldev/kompoz/KompozActivity;J)V");
        gRelease = e->GetMethodID(gClass, "release", "()V");
        if (failed(e)) {
            e->DeleteGlobalRef(gClass);
            gClass = nullptr;
            return;
        }
    }
    detail::setPlaybackEngineFactory([](detail::PlaybackOptions options) -> std::unique_ptr<detail::PlaybackEngine> {
        return std::make_unique<AndroidEngine>(std::move(options));
    });
    // The system's media controls: Media3's MediaSession (platform/android/java-media3-session, where
    // the app has it).
    if (!gSession) {
        jclass local = e->FindClass("dev/kompoz/KompozMediaSession");
        if (local && !e->ExceptionCheck()) {
            gSession = static_cast<jclass>(e->NewGlobalRef(local));
            e->DeleteLocalRef(local);
            gSessionStart = e->GetStaticMethodID(gSession, "start", "(Ldev/kompoz/KompozActivity;J)Ldev/kompoz/KompozMediaSession;");
            gSessionUpdate = e->GetMethodID(gSession, "update", "(Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;ZJJZZ)V");
            gSessionRelease = e->GetMethodID(gSession, "release", "()V");
            if (failed(e)) {
                e->DeleteGlobalRef(gSession);
                gSession = nullptr;
            }
        }
        e->ExceptionClear();
    }
    if (gSession) detail::setPlatformMediaSessionFactory([] { return std::make_shared<AndroidMediaSession>(); });
    // MediaDownloads: Media3's DownloadManager (KompozMediaDownloads), the players reading its cache.
    if (!gDownloads) {
        jclass local = e->FindClass("dev/kompoz/KompozMediaDownloads");
        if (!local || e->ExceptionCheck()) {
            e->ExceptionClear();
            return;
        }
        gDownloads = static_cast<jclass>(e->NewGlobalRef(local));
        e->DeleteLocalRef(local);
        gDownloadsStart = e->GetStaticMethodID(gDownloads, "start", "(Ldev/kompoz/KompozActivity;)V");
        gDownloadsDownload = e->GetStaticMethodID(gDownloads, "download", "(Ldev/kompoz/KompozActivity;Ljava/lang/String;[Ljava/lang/String;)V");
        gDownloadsRemove = e->GetStaticMethodID(gDownloads, "remove", "(Ldev/kompoz/KompozActivity;Ljava/lang/String;)V");
        if (failed(e)) {
            e->DeleteGlobalRef(gDownloads);
            gDownloads = nullptr;
            return;
        }
    }
    detail::setMediaDownloader({[] {
                                    JNIEnv* e = env();
                                    e->CallStaticVoidMethod(gDownloads, gDownloadsStart, gActivity);
                                    failed(e);
                                },
                                [](const std::string& uri, const std::map<std::string, std::string>& headers) {
                                    JNIEnv* e = env();
                                    jstring juri = e->NewStringUTF(uri.c_str());
                                    jobjectArray pairs = pairsOf(e, headers);
                                    e->CallStaticVoidMethod(gDownloads, gDownloadsDownload, gActivity, juri, pairs);
                                    failed(e);
                                    e->DeleteLocalRef(juri);
                                    e->DeleteLocalRef(pairs);
                                },
                                [](const std::string& uri) {
                                    JNIEnv* e = env();
                                    jstring juri = e->NewStringUTF(uri.c_str());
                                    e->CallStaticVoidMethod(gDownloads, gDownloadsRemove, gActivity, juri);
                                    failed(e);
                                    e->DeleteLocalRef(juri);
                                }});
}

} // namespace kompoz::android_video

using kompoz::android_video::sessionOf;
using kompoz::android_video::str;

#define KOMPOZ_SESSION(name, ...) extern "C" JNIEXPORT void JNICALL Java_dev_kompoz_KompozVideoPlayer_##name([[maybe_unused]] JNIEnv* env, jclass, jlong session, ##__VA_ARGS__)

// (the frames' thread's, while its session is there: KompozVideoPlayer.release waits for it)
KOMPOZ_SESSION(nativeFrame, jobject rgba, jint width, jint height) {
    auto* p = static_cast<const uint8_t*>(env->GetDirectBufferAddress(rgba));
    if (p && width > 0 && height > 0) sessionOf(session)->frame(p, width, height);
}
// (each on the UI thread, while its session is there)
KOMPOZ_SESSION(nativeReady, jint width, jint height, jlong durationMs, jboolean hasAudio, jfloat frameRate, jstring title, jstring mimeType,
               jlong bitrate, jint channels, jint sampleRate) {
    sessionOf(session)->listener().onReady(
        kompoz::android_video::infoOf(env, width, height, durationMs, hasAudio, frameRate, title, mimeType, bitrate, channels, sampleRate));
}
KOMPOZ_SESSION(nativeItemTransition, jint width, jint height, jlong durationMs, jboolean hasAudio, jfloat frameRate, jstring title,
               jstring mimeType, jlong bitrate, jint channels, jint sampleRate) {
    sessionOf(session)->listener().onItemTransition(
        kompoz::android_video::infoOf(env, width, height, durationMs, hasAudio, frameRate, title, mimeType, bitrate, channels, sampleRate));
}
KOMPOZ_SESSION(nativeBuffering, jboolean held) { sessionOf(session)->listener().onBuffering(held); }
KOMPOZ_SESSION(nativeSeekCompleted, jlong positionMs) { sessionOf(session)->listener().onSeekCompleted(positionMs); }
KOMPOZ_SESSION(nativeEnded) { sessionOf(session)->listener().onEnded(); }
KOMPOZ_SESSION(nativeLooped) { sessionOf(session)->listener().onLooped(); }
KOMPOZ_SESSION(nativePausedByEngine) { sessionOf(session)->listener().onPausedByEngine(); }
KOMPOZ_SESSION(nativeVideoSize, jint width, jint height) { sessionOf(session)->listener().onVideoSize(width, height); }
KOMPOZ_SESSION(nativeTracks, jobjectArray ids, jobjectArray labels, jobjectArray languages, jintArray numbers) {
    jsize count = env->GetArrayLength(ids);
    std::vector<jint> n(size_t(count) * 5);
    if (count > 0) env->GetIntArrayRegion(numbers, 0, count * 5, n.data());
    auto text = [&](jobjectArray array, jsize i) -> std::optional<std::string> {
        auto s = static_cast<jstring>(env->GetObjectArrayElement(array, i));
        if (!s) return std::nullopt;
        std::string out = str(env, s);
        env->DeleteLocalRef(s);
        return out;
    };
    std::vector<kompoz::MediaTrack> tracks;
    for (jsize i = 0; i < count; ++i) {
        const jint* t = &n[size_t(i) * 5];
        tracks.emplace_back(text(ids, i).value_or(""), kompoz::TrackType(t[0]), text(labels, i), text(languages, i), t[1], t[2], t[3], t[4] != 0);
    }
    sessionOf(session)->listener().onTracks(std::move(tracks));
}
KOMPOZ_SESSION(nativeCues, jobjectArray cues) {
    std::vector<std::string> texts;
    for (jsize i = 0, n = env->GetArrayLength(cues); i < n; ++i) {
        auto s = static_cast<jstring>(env->GetObjectArrayElement(cues, i));
        texts.push_back(str(env, s));
        env->DeleteLocalRef(s);
    }
    sessionOf(session)->listener().onCues(std::move(texts));
}
KOMPOZ_SESSION(nativeTimedMetadata, jstring scheme, jstring value, jstring id, jstring data, jlong presentationMs, jlong durationMs) {
    sessionOf(session)->listener().onTimedMetadata(
        {.schemeIdUri = str(env, scheme), .value = str(env, value), .id = str(env, id), .data = str(env, data),
         .presentationTimeMs = presentationMs, .durationMs = durationMs});
}
// (ExoPlayer's playback thread's: the sound processed in place)
extern "C" JNIEXPORT void JNICALL Java_dev_kompoz_KompozVideoPlayer_nativeEffects(JNIEnv* env, jclass, jlong effects, jobject pcm, jint bytes,
                                                                                jboolean isFloat, jint channels, jint rate) {
    auto* fx = reinterpret_cast<kompoz::platform::AudioEffects*>(effects);
    void* data = env->GetDirectBufferAddress(pcm);
    if (!fx || !data || channels <= 0) return;
    if (isFloat) fx->process(static_cast<float*>(data), size_t(bytes) / 4 / size_t(channels), channels, rate);
    else fx->process(static_cast<int16_t*>(data), size_t(bytes) / 2 / size_t(channels), channels, rate);
}
extern "C" JNIEXPORT void JNICALL Java_dev_kompoz_KompozVideoPlayer_nativeEffectsReset(JNIEnv*, jclass, jlong effects) {
    if (auto* fx = reinterpret_cast<kompoz::platform::AudioEffects*>(effects)) fx->reset();
}
KOMPOZ_SESSION(nativeError, jint kind, jstring message) {
    // (SOURCE 0, NETWORK 1, CODEC 2, UNKNOWN 3: SessionErrorKind's order)
    sessionOf(session)->listener().onError(kompoz::detail::SessionErrorKind(kind), str(env, message));
}
// The activity into picture-in-picture or out of it: the player that went in follows.
extern "C" JNIEXPORT void JNICALL Java_dev_kompoz_KompozActivity_nativePip(JNIEnv*, jclass, jboolean active) {
    kompoz::detail::pictureInPictureChanged(active);
}

// KompozMediaDownloads' list (on the main thread): MediaDownloads.downloads.
extern "C" JNIEXPORT void JNICALL Java_dev_kompoz_KompozMediaDownloads_nativeDownloads(JNIEnv* env, jclass, jobjectArray uris, jintArray states, jlongArray bytes,
                                                                                    jlongArray totals, jobjectArray errors) {
    jsize n = env->GetArrayLength(uris);
    std::vector<jint> state(size_t(n), 0);
    std::vector<jlong> got(size_t(n), 0), total(size_t(n), 0);
    if (n > 0) {
        env->GetIntArrayRegion(states, 0, n, state.data());
        env->GetLongArrayRegion(bytes, 0, n, got.data());
        env->GetLongArrayRegion(totals, 0, n, total.data());
    }
    std::vector<kompoz::MediaDownload> list;
    for (jsize i = 0; i < n; ++i) {
        kompoz::MediaDownload d;
        auto uri = static_cast<jstring>(env->GetObjectArrayElement(uris, i));
        d.uri = str(env, uri);
        env->DeleteLocalRef(uri);
        d.state = kompoz::DownloadState(state[size_t(i)]);  // (QUEUED 0, DOWNLOADING 1, COMPLETED 2, FAILED 3)
        d.bytesDownloaded = got[size_t(i)], d.totalBytes = total[size_t(i)];
        if (auto error = static_cast<jstring>(env->GetObjectArrayElement(errors, i))) {
            d.error = str(env, error);
            env->DeleteLocalRef(error);
        }
        list.push_back(std::move(d));
    }
    kompoz::detail::publishMediaDownloads(std::move(list));
}

// A command from KompozMediaSession's player (0 play, 1 pause, 2 stop, 3 next, 4 previous, 5 seek to).
extern "C" JNIEXPORT void JNICALL Java_dev_kompoz_KompozMediaSession_nativeCommand(JNIEnv*, jclass, jlong id, jint kind, jlong value) {
    using kompoz::SessionCommand;
    std::function<void(SessionCommand)> send;
    {
        std::lock_guard lock(kompoz::android_video::mediaSessionsLock());
        auto& handlers = kompoz::android_video::mediaSessions();
        if (auto it = handlers.find(id); it != handlers.end()) send = it->second;
    }
    if (!send) return;
    switch (kind) {
    case 0: return send(SessionCommand::Play{});
    case 1: return send(SessionCommand::Pause{});
    case 2: return send(SessionCommand::Stop{});
    case 3: return send(SessionCommand::Next{});
    case 4: return send(SessionCommand::Previous{});
    case 5: return send(SessionCommand::SeekTo{int64_t(value)});
    default: return;
    }
}
