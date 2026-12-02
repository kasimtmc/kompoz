// The video player's engine on Android (videoplayer.hpp): dev.kompoz.KompozVideoPlayer, Media3's
// ExoPlayer decoding into a SurfaceTexture. Its frames come from a thread of its own, drawn there
// (OpenGL ES) as RGBA at the surface's size; kept here and the UI thread told. Its controls and its
// other events are on the UI thread (native Kompoz's), Java's calls and callbacks alike.
// Where the app isn't built with it (no KompozVideoPlayer class), no engine is set: a surface says
// video can't be played. Picture-in-picture is the activity's (KompozActivity's pip methods).

#include "android_video.hpp"

#include "android_ime.hpp"

#include <kompoz/runtime.hpp>
#include <kompoz/videoplayer.hpp>

#include <jni.h>

#include <atomic>
#include <cmath>
#include <mutex>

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
jmethodID gNew, gOpen, gPlay, gPause, gClose, gSeek, gSetVolume, gSetRate, gPosition, gSetOutputSize, gClearCache, gDestroy;
jmethodID gPipSupported, gEnterPip, gPipAuto;

using detail::VideoEngine;

// What the frames' thread shares with the engine: the latest frame, and the events (told on the
// UI thread while the engine is there: `alive`).
struct Shared {
    VideoEngine::Events events;
    std::function<void(std::function<void()>)> post;
    std::mutex frameLock;
    std::vector<uint8_t> frame;
    int frameWidth = 0, frameHeight = 0;
    std::atomic<bool> framePosted{false}, alive{true};
};

class AndroidVideoEngine final : public VideoEngine {
public:
    AndroidVideoEngine(const Options& options, Events events, std::function<void(std::function<void()>)> post) : shared_(std::make_shared<Shared>()) {
        shared_->events = std::move(events);
        shared_->post = std::move(post);
        JNIEnv* e = env();
        jint interruption = jint(options.audioMode.interruptionMode);  // (DoNotMix 0, MixWithOthers 1, DuckOthers 2)
        jobject local = e->NewObject(gClass, gNew, gActivity, jlong(reinterpret_cast<intptr_t>(this)), interruption,
                                     jboolean(options.cacheConfig.enabled), jlong(options.cacheConfig.maxCacheSizeBytes));
        if (!failed(e) && local) {
            java_ = e->NewGlobalRef(local);
            e->DeleteLocalRef(local);
        }
    }
    ~AndroidVideoEngine() override {
        shared_->alive = false;
        if (!java_) return;
        JNIEnv* e = env();
        e->CallVoidMethod(java_, gDestroy);  // (its frames' thread done with what it was converting)
        failed(e);
        e->DeleteGlobalRef(java_);
    }
    bool ok() const { return java_ != nullptr; }

    void open(const std::string& uri) override { callString(gOpen, uri); }
    void openAsset(const std::string& fileName) override { callString(gOpen, "asset:///" + fileName); }  // (the APK's, as the library's)
    void play() override { call(gPlay); }
    void pause() override { call(gPause); }
    void close() override {
        call(gClose);
        std::lock_guard lock(shared_->frameLock);
        shared_->frame.clear();
        shared_->frameWidth = shared_->frameHeight = 0;
    }
    void seek(double seconds) override { call(gSeek, jlong(std::llround(seconds * 1000))); }
    void setVolume(float volume) override { call(gSetVolume, jfloat(volume)); }
    void setRate(float rate) override { call(gSetRate, jfloat(rate)); }
    double position() override {
        if (!java_) return 0;
        JNIEnv* e = env();
        jlong ms = e->CallLongMethod(java_, gPosition);
        return failed(e) ? 0 : double(ms) / 1000;
    }
    void setOutputSize(int width, int height) override { call(gSetOutputSize, jint(width), jint(height)); }
    bool lastFrame(std::vector<uint8_t>& rgba, int& width, int& height) override {
        std::lock_guard lock(shared_->frameLock);
        if (shared_->frame.empty()) return false;
        rgba = shared_->frame;
        width = shared_->frameWidth, height = shared_->frameHeight;
        return true;
    }
    void clearCache() override { call(gClearCache); }

    // From Java: a frame on the frames' thread (RGBA rows, width * 4 bytes), the UI thread told once
    // until it reads one.
    void frame(const uint8_t* rgba, int width, int height) {
        {
            std::lock_guard lock(shared_->frameLock);
            shared_->frame.assign(rgba, rgba + size_t(width) * size_t(height) * 4);
            shared_->frameWidth = width, shared_->frameHeight = height;
        }
        if (shared_->framePosted.exchange(true)) return;
        std::weak_ptr<Shared> weak = shared_;
        shared_->post([weak] {
            auto s = weak.lock();
            if (!s) return;
            s->framePosted = false;
            if (s->alive && s->events.frame) s->events.frame();
        });
    }
    Events& events() { return shared_->events; }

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
    std::shared_ptr<Shared> shared_;
    jobject java_ = nullptr;
};

AndroidVideoEngine* engineOf(jlong p) { return reinterpret_cast<AndroidVideoEngine*>(p); }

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
    // The player: where the app is built with Media3 (platform/android/java-media3).
    if (!gClass) {
        jclass local = e->FindClass("dev/kompoz/KompozVideoPlayer");
        if (!local || e->ExceptionCheck()) {
            e->ExceptionClear();  // (not built with it: no player)
            return;
        }
        gClass = static_cast<jclass>(e->NewGlobalRef(local));
        e->DeleteLocalRef(local);
        gNew = e->GetMethodID(gClass, "<init>", "(Ldev/kompoz/KompozActivity;JIZJ)V");
        gOpen = e->GetMethodID(gClass, "open", "(Ljava/lang/String;)V");
        gPlay = e->GetMethodID(gClass, "play", "()V");
        gPause = e->GetMethodID(gClass, "pause", "()V");
        gClose = e->GetMethodID(gClass, "close", "()V");
        gSeek = e->GetMethodID(gClass, "seek", "(J)V");
        gSetVolume = e->GetMethodID(gClass, "setVolume", "(F)V");
        gSetRate = e->GetMethodID(gClass, "setRate", "(F)V");
        gPosition = e->GetMethodID(gClass, "position", "()J");
        gSetOutputSize = e->GetMethodID(gClass, "setOutputSize", "(II)V");
        gClearCache = e->GetMethodID(gClass, "clearCache", "()V");
        gDestroy = e->GetMethodID(gClass, "destroy", "()V");
        if (failed(e)) {
            e->DeleteGlobalRef(gClass);
            gClass = nullptr;
            return;
        }
    }
    detail::setVideoEngineFactory(
        [](VideoEngine::Options options, VideoEngine::Events events, std::function<void(std::function<void()>)> post) -> std::unique_ptr<VideoEngine> {
            auto engine = std::make_unique<AndroidVideoEngine>(options, std::move(events), std::move(post));
            if (!engine->ok()) return nullptr;
            return engine;
        });
}

} // namespace kompoz::android_video

using kompoz::android_video::engineOf;

// (the frames' thread's, while its engine is there: KompozVideoPlayer.destroy waits for it)
extern "C" JNIEXPORT void JNICALL Java_dev_kompoz_KompozVideoPlayer_nativeFrame(JNIEnv* e, jclass, jlong engine, jobject rgba, jint width,
                                                                              jint height) {
    auto* p = static_cast<const uint8_t*>(e->GetDirectBufferAddress(rgba));
    if (p && width > 0 && height > 0) engineOf(engine)->frame(p, width, height);
}
// (each on the UI thread, while its engine is there)
extern "C" JNIEXPORT void JNICALL Java_dev_kompoz_KompozVideoPlayer_nativeInfo(JNIEnv* env, jclass, jlong engine, jint width, jint height,
                                                                             jlong durationMs, jfloat frameRate, jstring title, jstring mimeType,
                                                                             jlong bitrate, jint channels, jint sampleRate) {
    auto& events = engineOf(engine)->events();
    if (!events.info) return;
    kompoz::detail::VideoEngine::Info info;
    info.width = width, info.height = height;
    info.duration = double(durationMs) / 1000;
    info.frameRate = frameRate;
    if (title) info.title = kompoz::android_video::str(env, title);
    if (mimeType) info.mimeType = kompoz::android_video::str(env, mimeType);
    info.bitrate = bitrate, info.audioChannels = channels, info.audioSampleRate = sampleRate;
    events.info(info);
}
extern "C" JNIEXPORT void JNICALL Java_dev_kompoz_KompozVideoPlayer_nativeBuffering(JNIEnv*, jclass, jlong engine, jboolean held) {
    if (auto& f = engineOf(engine)->events().buffering) f(held);
}
extern "C" JNIEXPORT void JNICALL Java_dev_kompoz_KompozVideoPlayer_nativeSeeked(JNIEnv*, jclass, jlong engine) {
    if (auto& f = engineOf(engine)->events().seeked) f();
}
extern "C" JNIEXPORT void JNICALL Java_dev_kompoz_KompozVideoPlayer_nativeEnded(JNIEnv*, jclass, jlong engine) {
    if (auto& f = engineOf(engine)->events().ended) f();
}
extern "C" JNIEXPORT void JNICALL Java_dev_kompoz_KompozVideoPlayer_nativePlaying(JNIEnv*, jclass, jlong engine, jboolean playing) {
    if (auto& f = engineOf(engine)->events().playing) f(playing);
}
extern "C" JNIEXPORT void JNICALL Java_dev_kompoz_KompozVideoPlayer_nativeError(JNIEnv* env, jclass, jlong engine, jint kind, jstring message) {
    auto& f = engineOf(engine)->events().error;
    if (!f) return;
    std::string text = kompoz::android_video::str(env, message);
    using E = kompoz::VideoPlayerError;
    switch (kind) {
    case 0: f(E::CodecError{text}); break;
    case 1: f(E::NetworkError{text}); break;
    case 2: f(E::SourceError{text}); break;
    default: f(E::UnknownError{text}); break;
    }
}
extern "C" JNIEXPORT void JNICALL Java_dev_kompoz_KompozVideoPlayer_nativeTick(JNIEnv*, jclass, jlong engine) {
    if (auto& f = engineOf(engine)->events().tick) f();
}
// The activity into picture-in-picture or out of it: the player that went in follows.
extern "C" JNIEXPORT void JNICALL Java_dev_kompoz_KompozActivity_nativePip(JNIEnv*, jclass, jboolean active) {
    kompoz::detail::pictureInPictureChanged(active);
}
