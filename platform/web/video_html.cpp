// The video player's engine on the web (videoplayer.hpp): a <video> element of the browser's, not
// in the page: it loads, decodes and plays the sound itself (the pitch kept at other speeds), and
// each new picture is drawn into a canvas the surface's size and read back as RGBA, drawn as any
// other content (as Nucleus's web player draws its video into the scene, not over it). The app's
// own files (its assets, a picked file: in Emscripten's file system) are given to it as blobs.
//
// The browser lets a picture of another origin be read only where its server allows it (CORS):
// such a video is asked for anonymously (crossOrigin), and one whose server doesn't allow it
// can't be loaded so; the error says why.

#include "video_html.hpp"

#include "../common/system.hpp"

#include "kompoz/videoplayer.hpp"

#include <emscripten.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstring>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace {

// ---- The page's side ----

EM_JS(void, vp_install, (), {
    if (Module.kompozVideos) return;
    Module.kompozVideos = {};
});

// A player: its <video>, the canvas its pictures are drawn into, what it tells (kompoz_video_event:
// 1 opened, 2 more known of it, 3 waiting for the network, 4 going on, 5 a seek done, 6 at its end,
// 7 time going on, 8 playing refused by the browser).
EM_JS(void, vp_create, (int id), {
    const v = document.createElement('video');
    v.preload = 'auto';
    v.playsInline = true;
    v.crossOrigin = 'anonymous';
    v.preservesPitch = true;
    const p = {video: v, canvas: null, context: null, width: 0, height: 0, drawn: -1, frame: 0, ticked: 0, blob: null, opening: false,
               failed: false, target: null};
    Module.kompozVideos[id] = p;
    const tell = what => { if (Module.kompozVideos[id] === p) _kompoz_video_event(id, what); };
    const error = (kind, message) => {
        if (Module.kompozVideos[id] !== p || p.failed) return;
        p.failed = true;
        const text = stringToNewUTF8(message);
        _kompoz_video_error(id, kind, text);
        _free(text);
    };
    // The picture now into the canvas (the asked size, not bigger than the picture's), to native code.
    p.draw = force => {
        if (!v.videoWidth || v.readyState < 2) return;
        if (!force && v.currentTime === p.drawn) return;
        p.drawn = v.currentTime;
        let w = v.videoWidth, h = v.videoHeight;
        if (p.width > 0 && p.height > 0 && p.width < w && p.height < h) w = p.width, h = p.height;
        if (!p.canvas) {
            p.canvas = document.createElement('canvas');
            p.context = p.canvas.getContext('2d', {willReadFrequently: true});
        }
        if (p.canvas.width !== w || p.canvas.height !== h) p.canvas.width = w, p.canvas.height = h;
        p.context.drawImage(v, 0, 0, w, h);
        let pixels;
        try {
            pixels = p.context.getImageData(0, 0, w, h).data;
        } catch (e) {  // (another origin's, its server not allowing it to be read)
            error(2, 'The video\'s pictures can\'t be read here: its server doesn\'t allow other sites to (CORS)');
            return;
        }
        const at = _malloc(pixels.length);
        HEAPU8.set(pixels, at);
        _kompoz_video_frame(id, at, w, h);
        _free(at);
    };
    // While it plays: each new picture at the display's pace, time going on ten times a second.
    const loop = () => {
        p.frame = 0;
        if (Module.kompozVideos[id] !== p || v.paused || v.ended) return;
        p.draw(false);
        const now = performance.now();
        if (now - p.ticked >= 100) p.ticked = now, tell(7);
        p.frame = requestAnimationFrame(loop);
    };
    v.addEventListener('play', () => { if (!p.frame) p.frame = requestAnimationFrame(loop); });
    v.addEventListener('loadeddata', () => {
        if (!p.opening) return;
        p.opening = false;
        tell(1);
        p.draw(true);
    });
    v.addEventListener('durationchange', () => { if (!p.opening) tell(2); });
    v.addEventListener('resize', () => { if (!p.opening) tell(2), p.draw(true); });
    v.addEventListener('waiting', () => tell(3));
    v.addEventListener('playing', () => tell(4));
    v.addEventListener('canplay', () => tell(4));
    // (a seek of ours once it is there: the browser seeks by itself too, its own seeked not ours)
    v.addEventListener('seeked', () => {
        p.draw(true);
        if (p.target == null) return;
        const target = isFinite(v.duration) ? Math.min(p.target, v.duration) : p.target;
        if (Math.abs(v.currentTime - target) > 0.05) return;
        p.target = null;
        tell(5);
    });
    v.addEventListener('ended', () => tell(6));
    // Why it failed: the network's; what isn't media the coding's; not there (or not allowed) the source's.
    v.addEventListener('error', () => {
        const e = v.error;
        if (!e || e.code === 1 || !v.getAttribute('src')) return;  // (aborted: another opened, or closed)
        const message = e.message || ["", "aborted", "network error", "decoding failed", "not supported"][e.code];
        if (e.code === 2) return error(1, 'Network error: ' + message);
        if (e.code === 3 || p.blob) return error(0, 'Decoder error: ' + message);
        fetch(v.src, {method: 'HEAD'})
            .then(r => r.ok ? error(0, 'Not a video the browser plays: ' + message)
                            : error(2, 'Not there: ' + r.status + ' ' + r.statusText))
            .catch(() => error(/^https?:/.test(v.src) && new URL(v.src).origin !== location.origin ? 1 : 2,
                               'Can\'t be loaded: the network, or its server not allowing other sites to read it (CORS)'));
    });
});
EM_JS_DEPS(vp_create, "$stringToNewUTF8");

EM_JS(void, vp_destroy, (int id), {
    const p = Module.kompozVideos[id];
    if (!p) return;
    delete Module.kompozVideos[id];
    if (p.frame) cancelAnimationFrame(p.frame);
    p.video.pause();
    p.video.removeAttribute('src');
    p.video.load();
    if (p.blob) URL.revokeObjectURL(p.blob);
});

// A URL, or (`bytes`) the app's own file as a blob of its type.
EM_JS(void, vp_open, (int id, const char* url, const uint8_t* bytes, int size, const char* type), {
    const p = Module.kompozVideos[id];
    if (!p) return;
    if (p.blob) URL.revokeObjectURL(p.blob);
    p.blob = null;
    p.opening = true;
    p.failed = false;
    p.drawn = -1;
    p.target = null;
    let source = UTF8ToString(url);
    if (bytes) {
        p.blob = URL.createObjectURL(new Blob([HEAPU8.slice(bytes, bytes + size)], {type: UTF8ToString(type)}));
        source = p.blob;
    }
    p.video.src = source;
    p.video.load();
});
EM_JS_DEPS(vp_open, "$UTF8ToString");

EM_JS(void, vp_play, (int id), {
    const p = Module.kompozVideos[id];
    if (!p) return;
    // (refused without the user's gesture, the browser's autoplay policy: paused, it says so)
    p.video.play().catch(e => { if (e.name === 'NotAllowedError' && Module.kompozVideos[id] === p) _kompoz_video_event(id, 8); });
});
EM_JS(void, vp_pause, (int id), {
    const p = Module.kompozVideos[id];
    if (p) p.video.pause();
});
EM_JS(void, vp_close, (int id), {
    const p = Module.kompozVideos[id];
    if (!p) return;
    p.opening = false;
    p.video.pause();
    p.video.removeAttribute('src');
    p.video.load();
    if (p.blob) URL.revokeObjectURL(p.blob);
    p.blob = null;
});
EM_JS(void, vp_seek, (int id, double seconds), {
    const p = Module.kompozVideos[id];
    if (!p) return;
    // (where it can't be sought, a server not giving ranges: done at once, where it is)
    const v = p.video, ranges = v.seekable;
    let seekable = false;
    for (let i = 0; i < ranges.length; i++) seekable = seekable || (seconds >= ranges.start(i) && seconds <= ranges.end(i) + 0.05);
    if (!seekable && !(isFinite(v.duration) && seconds >= v.duration)) {
        p.target = null;
        setTimeout(() => { if (Module.kompozVideos[id] === p) _kompoz_video_event(id, 5); }, 0);
        return;
    }
    p.target = seconds;
    v.currentTime = seconds;
});
EM_JS(void, vp_volume, (int id, double volume), {
    const p = Module.kompozVideos[id];
    if (p) p.video.volume = volume;
});
EM_JS(void, vp_rate, (int id, double rate), {
    const p = Module.kompozVideos[id];
    if (p) p.video.defaultPlaybackRate = p.video.playbackRate = rate;
});
EM_JS(double, vp_position, (int id), {
    const p = Module.kompozVideos[id];
    return p ? p.video.currentTime : 0;
});
EM_JS(void, vp_output, (int id, int width, int height), {
    const p = Module.kompozVideos[id];
    if (!p) return;
    p.width = width, p.height = height;
    p.draw(true);
});
// What is known of it: the picture's size, its duration (0: not known, a live stream).
EM_JS(void, vp_info, (int id, int* width, int* height, double* duration), {
    const p = Module.kompozVideos[id];
    if (!p) return;
    HEAP32[width >> 2] = p.video.videoWidth;
    HEAP32[height >> 2] = p.video.videoHeight;
    HEAPF64[duration >> 3] = isFinite(p.video.duration) ? p.video.duration : 0;
});

} // namespace

namespace kompoz::videohtml {

namespace {

using detail::VideoEngine;

class Engine;
std::map<int, Engine*>& engines() {
    static std::map<int, Engine*> all;
    return all;
}

// A path's media type, as a blob's (the browser looks at the bytes where it can't tell).
std::string typeOf(const std::string& path) {
    size_t dot = path.rfind('.');
    std::string ext = dot == std::string::npos ? "" : path.substr(dot + 1);
    for (char& c : ext) c = char(std::tolower(static_cast<unsigned char>(c)));
    if (ext == "mp4" || ext == "m4v") return "video/mp4";
    if (ext == "webm") return "video/webm";
    if (ext == "ogv" || ext == "ogg") return "video/ogg";
    if (ext == "mov") return "video/quicktime";
    if (ext == "mp3") return "audio/mpeg";
    if (ext == "m4a") return "audio/mp4";
    return "";
}

class Engine final : public VideoEngine {
public:
    explicit Engine(Events events) : events_(std::move(events)) {
        static int next = 0;
        id_ = ++next;
        engines()[id_] = this;
        vp_create(id_);
    }
    ~Engine() override {
        vp_destroy(id_);
        engines().erase(id_);
    }

    void open(const std::string& uri) override {
        frame_.clear();
        // A URL as it is; a path the app's own file (in Emscripten's file system), given as a blob.
        if (uri.find("://") != std::string::npos || uri.rfind("blob:", 0) == 0 || uri.rfind("data:", 0) == 0) {
            vp_open(id_, uri.c_str(), nullptr, 0, "");
            return;
        }
        std::vector<uint8_t> bytes = platform::readFile(uri);
        if (bytes.empty()) {
            if (events_.error) events_.error(VideoPlayerError::SourceError{"No such file: " + uri});
            return;
        }
        std::string type = typeOf(uri);
        vp_open(id_, "", bytes.data(), int(bytes.size()), type.c_str());
    }
    void openAsset(const std::string& fileName) override { open(fileName); }  // (the app's assets: in its file system)
    void play() override { vp_play(id_); }
    void pause() override { vp_pause(id_); }
    void close() override {
        vp_close(id_);
        frame_.clear();
    }
    void seek(double seconds) override {
        seeking_ = true;
        vp_seek(id_, std::max(0.0, seconds));
    }
    void setVolume(float volume) override { vp_volume(id_, volume); }
    void setRate(float rate) override { vp_rate(id_, rate); }
    double position() override { return vp_position(id_); }
    void setOutputSize(int width, int height) override { vp_output(id_, width, height); }
    bool lastFrame(std::vector<uint8_t>& rgba, int& width, int& height) override {
        if (frame_.empty()) return false;
        rgba = frame_;
        width = frameWidth_, height = frameHeight_;
        return true;
    }

    // From the page.
    void frame(const uint8_t* rgba, int width, int height) {
        frame_.assign(rgba, rgba + size_t(width) * size_t(height) * 4);
        frameWidth_ = width, frameHeight_ = height;
        if (events_.frame) events_.frame();
    }
    void event(int what) {
        switch (what) {
        case 1:
        case 2: {
            Info info;
            vp_info(id_, &info.width, &info.height, &info.duration);
            if (events_.info) events_.info(info);
            break;
        }
        case 3:
            if (!seeking_ && !buffering_ && events_.buffering) events_.buffering(buffering_ = true);
            break;
        case 4:
            if (buffering_ && events_.buffering) events_.buffering(buffering_ = false);
            break;
        case 5:
            if (seeking_) {
                seeking_ = false;
                if (events_.seeked) events_.seeked();
            }
            break;
        case 6:
            if (events_.ended) events_.ended();
            break;
        case 7:
            if (events_.tick) events_.tick();
            break;
        case 8:
            if (events_.playing) events_.playing(false);
            break;
        default: break;
        }
    }
    void error(int kind, const char* message) {
        seeking_ = buffering_ = false;
        if (!events_.error) return;
        std::string text = message;
        switch (kind) {
        case 0: events_.error(VideoPlayerError::CodecError{text}); break;
        case 1: events_.error(VideoPlayerError::NetworkError{text}); break;
        case 2: events_.error(VideoPlayerError::SourceError{text}); break;
        default: events_.error(VideoPlayerError::UnknownError{text}); break;
        }
    }

private:
    Events events_;
    int id_ = 0;
    std::vector<uint8_t> frame_;
    int frameWidth_ = 0, frameHeight_ = 0;
    bool seeking_ = false, buffering_ = false;
};

Engine* engine(int id) {
    auto it = engines().find(id);
    return it == engines().end() ? nullptr : it->second;
}

} // namespace

void init() {
    vp_install();
    detail::setVideoEngineFactory([](VideoEngine::Options, VideoEngine::Events events, std::function<void(std::function<void()>)>)
                                      -> std::unique_ptr<VideoEngine> { return std::make_unique<Engine>(std::move(events)); });
}

} // namespace kompoz::videohtml

extern "C" {
using kompoz::videohtml::engine;
EMSCRIPTEN_KEEPALIVE void kompoz_video_frame(int id, const uint8_t* rgba, int width, int height) {
    if (auto* e = engine(id)) e->frame(rgba, width, height);
}
EMSCRIPTEN_KEEPALIVE void kompoz_video_event(int id, int what) {
    if (auto* e = engine(id)) e->event(what);
}
EMSCRIPTEN_KEEPALIVE void kompoz_video_error(int id, int kind, const char* message) {
    if (auto* e = engine(id)) e->error(kind, message);
}
}
