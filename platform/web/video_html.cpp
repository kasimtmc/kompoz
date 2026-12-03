// The video player's engine on the web (media_playback.hpp's PlaybackEngine, as Nucleus's
// WebPlaybackEngine): a session per source, each a <video> element of the browser's (an <audio> for
// a sound-only player), never in the page: it loads, decodes and plays the sound itself, loops by
// itself, and each new picture is drawn into a canvas the surface's size and read back as RGBA,
// drawn as any other content (as Nucleus's web player draws its video into the scene, not over it).
// The app's own files (its assets, a picked file: in Emscripten's file system) are given to it as
// blobs; a file asked for with request headers is fetched with them first (an element sends none of
// an app's) and played from a blob too.
//
// The browser lets a picture of another origin be read only where its server allows it (CORS):
// such a video is asked for anonymously (crossOrigin), and one whose server doesn't allow it can't
// be loaded so; the error says why.

#include "video_html.hpp"

#include "../common/system.hpp"

#include "kompoz/videoplayer.hpp"

#include <emscripten.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <cstring>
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

// A session's element and the canvas its pictures are drawn into; what it says
// (kompoz_video_event: 1 ready, 2 waiting for the network, 3 going on, 4 a seek of ours done (its
// position), 5 at its end, 6 looped by itself, 7 paused by the browser, 8 the picture's new size).
EM_JS(void, vp_create, (int id, int audioOnly), {
    const v = document.createElement(audioOnly ? 'audio' : 'video');
    v.preload = 'auto';
    v.autoplay = false;
    v.loop = false;  // (setLooping's)
    v.playsInline = true;
    v.crossOrigin = 'anonymous';
    v.preservesPitch = true;
    const p = {video: v, audioOnly: !!audioOnly, canvas: null, context: null, width: 0, height: 0, drawn: -1, sum: -1, frame: 0, settling: 0,
               blob: null, failed: false, ready: false, buffering: false, playing: false, ownSeeks: 0, released: false};
    Module.kompozVideos[id] = p;
    const live = () => Module.kompozVideos[id] === p && !p.released;
    const tell = (what, value) => { if (live()) _kompoz_video_event(id, what, value || 0); };
    p.error = (kind, message) => {  // (kind: 0 source, 1 network, 2 coding, 3 unknown)
        if (!live() || p.failed) return;
        p.failed = true;
        const text = stringToNewUTF8(message);
        _kompoz_video_error(id, kind, text);
        _free(text);
    };
    // The picture now into the canvas (the asked size, not bigger than the picture's), to native
    // code: only when it is another (the browser may hand over a frame not decoded yet: drawn again
    // on the next animation frames while it settles).
    p.draw = force => {
        if (p.audioOnly || !v.videoWidth || v.readyState < 2) return;
        if (!force && v.currentTime === p.drawn) return;
        p.drawn = v.currentTime;
        let w = v.videoWidth, h = v.videoHeight;
        if (p.width > 0 && p.height > 0 && p.width < w && p.height < h) w = p.width, h = p.height;
        if (!p.canvas) {
            p.canvas = document.createElement('canvas');
            p.context = p.canvas.getContext('2d', {willReadFrequently: true});
        }
        if (p.canvas.width !== w || p.canvas.height !== h) p.canvas.width = w, p.canvas.height = h, p.sum = -1;
        p.context.drawImage(v, 0, 0, w, h);
        let pixels;
        try {
            pixels = p.context.getImageData(0, 0, w, h).data;
        } catch (e) {  // (another origin's, its server not allowing it to be read)
            p.error(0, 'The video\'s pictures can\'t be read here: its server doesn\'t allow other sites to (CORS)');
            return;
        }
        let sum = w * 31 + h;
        for (let i = 0; i < pixels.length; i += 4 * 97) sum = (sum * 31 + pixels[i] + 7 * pixels[i + 1] + 13 * pixels[i + 2]) | 0;
        if (sum === p.sum) return;
        p.sum = sum;
        const at = _malloc(pixels.length);
        HEAPU8.set(pixels, at);
        _kompoz_video_frame(id, at, w, h);
        _free(at);
    };
    // While it plays: each new picture at the display's pace; paused, a few frames after the
    // picture changed (opened, sought, resized), until it settles.
    const loop = () => {
        p.frame = 0;
        if (!live()) return;
        const playing = !v.paused && !v.ended;
        p.draw(!playing);
        if (!playing && --p.settling <= 0) return;
        p.frame = requestAnimationFrame(loop);
    };
    p.settle = () => {
        p.settling = 12;
        if (!p.frame) p.frame = requestAnimationFrame(loop);
    };
    const listen = (type, f) => v.addEventListener(type, e => { if (live()) f(e); });
    const ready = () => {
        if (p.ready) return;
        p.ready = true;
        tell(1);
        p.draw(true);
        p.settle();
    };
    const buffering = value => {
        if (!p.ready || p.buffering === value) return;
        p.buffering = value;
        tell(value ? 2 : 3);
    };
    listen('loadeddata', ready);
    listen('canplay', () => { ready(); buffering(false); p.settle(); });
    listen('waiting', () => buffering(true));
    listen('playing', () => { buffering(false); if (!p.frame) p.frame = requestAnimationFrame(loop); });
    listen('seeked', () => {
        p.settle();
        if (!p.ready) return;
        if (p.ownSeeks > 0) {
            p.ownSeeks--;
            tell(4, v.currentTime * 1000);
        } else if (v.loop) {
            tell(6);  // (the element's own loop seeks back to 0: a wrap, not a seek)
        }
    });
    listen('ended', () => { if (p.ready) tell(5); });
    listen('resize', () => { if (p.ready && v.videoWidth > 0) tell(8), p.settle(); });
    listen('pause', () => {
        // (ours were said first; the end of the media is "ended")
        if (p.ready && p.playing && !v.ended) p.playing = false, tell(7);
    });
    // Why it failed (Nucleus's contract): the network's; a decoder's the coding's; anything that
    // fails before the metadata (a refused connection, an HTTP error, a container not known) is
    // told apart by a HEAD request: answered, the source's; not, the network's.
    listen('error', () => {
        const e = v.error;
        if (!e || e.code === 1 || !v.getAttribute('src')) return;  // (aborted: released)
        const message = e.message || ['', 'aborted', 'network error', 'decoding failed', 'not supported'][e.code];
        if (e.code === 2) return p.error(1, 'Network error: ' + message);
        if (e.code === 3) return p.error(2, 'Decoder error: ' + message);
        if (e.code !== 4) return p.error(3, 'Playback error: ' + message);
        if (p.blob || !/^https?:/.test(v.src)) return p.error(0, 'Not a media the browser plays: ' + message);
        fetch(v.src, {method: 'HEAD', mode: 'no-cors', cache: 'no-store'})
            .then(() => p.error(0, 'Not a media the browser plays, not there, or its server doesn\'t let other sites read it (CORS): ' + message),
                  () => p.error(1, 'The server can\'t be reached: ' + message));
    });
});
EM_JS_DEPS(vp_create, "$stringToNewUTF8");

EM_JS(void, vp_release, (int id), {
    const p = Module.kompozVideos[id];
    if (!p) return;
    p.released = true;
    delete Module.kompozVideos[id];
    if (p.frame) cancelAnimationFrame(p.frame);
    if (p.stream) p.stream.release();
    p.video.pause();
    // (detaching the source is what makes the browser let the connection and the decoder go)
    p.video.removeAttribute('src');
    p.video.load();
    if (p.blob) URL.revokeObjectURL(p.blob);
    if (p.graph) p.graph.context.close();
});

// A URL; (`bytes`) the app's own file as a blob of its type; (`headers`: "name\tvalue" lines) a
// URL fetched with them, then played from a blob.
EM_JS(void, vp_open, (int id, const char* url, const uint8_t* bytes, int size, const char* type, const char* headers), {
    const p = Module.kompozVideos[id];
    if (!p) return;
    const source = UTF8ToString(url), lines = UTF8ToString(headers);
    const attach = src => {
        if (p.released) return;
        p.video.src = src;
        p.video.load();
    };
    if (bytes) {
        p.blob = URL.createObjectURL(new Blob([HEAPU8.slice(bytes, bytes + size)], {type: UTF8ToString(type)}));
        return attach(p.blob);
    }
    // A stream a module plays (platform/web/streaming_*.js: hls.js, dash.js), its requests given the
    // headers; natively where the browser can't run it.
    const streaming = (Module.kompozStreaming || []).find(s => s.handles(source));
    if (streaming) {
        const pairs = lines.split('\n').filter(l => l.indexOf('\t') > 0).map(l => [l.substring(0, l.indexOf('\t')), l.substring(l.indexOf('\t') + 1)]);
        const live = () => Module.kompozVideos[id] === p && !p.released;
        const text = (f, ...strings) => {
            const made = strings.map(t => stringToNewUTF8(t));
            f(...made);
            made.forEach(_free);
        };
        p.stream = streaming.attach(p.video, source, pairs, {
            unsupported: () => attach(source),
            error: (kind, message) => p.error(kind, message),
            tracks: encoded => { if (live()) text(t => _kompoz_video_tracks(id, t), encoded); },
            cues: texts => { if (live()) text(t => _kompoz_video_cues(id, t), texts.join('\x01')); },
            id3: (frame, description, value, ms) => {
                if (live()) text((a, b, c, d) => _kompoz_video_metadata(id, a, b, c, d, ms, 0), 'id3', frame, description, value);
            },
            metadata: (scheme, value, eventId, data, ms, duration) => {
                if (live()) text((a, b, c, d) => _kompoz_video_metadata(id, a, b, c, d, ms, duration), scheme, value, eventId, data);
            },
        });
        return;
    }
    if (!lines) return attach(source);
    const h = {};
    lines.split('\n').forEach(line => {
        const i = line.indexOf('\t');
        if (i > 0) h[line.substring(0, i)] = line.substring(i + 1);
    });
    fetch(source, {headers: h, cache: 'no-store'}).then(r => {
        if (!r.ok) return p.error(0, 'HTTP ' + r.status + ' ' + r.statusText);
        return r.blob().then(b => {
            if (p.released) return;
            p.blob = URL.createObjectURL(b);
            attach(p.blob);
        });
    }, () => p.error(1, 'The server can\'t be reached, or it doesn\'t let other sites read it (CORS)'));
});
EM_JS_DEPS(vp_open, "$UTF8ToString,$stringToNewUTF8");

EM_JS(void, vp_play, (int id), {
    const p = Module.kompozVideos[id];
    if (!p) return;
    p.playing = true;
    // (refused without the user's gesture, the browser's autoplay policy: paused by it, said so)
    p.video.play().catch(e => {
        if (Module.kompozVideos[id] === p && p.playing && p.video.paused) p.playing = false, _kompoz_video_event(id, 7, 0);
    });
});
EM_JS(void, vp_pause, (int id), {
    const p = Module.kompozVideos[id];
    if (!p) return;
    p.playing = false;
    p.video.pause();
});
// A seek of ours (its seeked said with where it landed); to the nearest key frame with fastSeek
// where the browser has it (Firefox, Safari). Where it can't be sought (a server not giving ranges)
// it is done at once, where it is.
EM_JS(void, vp_seek, (int id, double seconds, int fast), {
    const p = Module.kompozVideos[id];
    if (!p) return;
    const v = p.video, ranges = v.seekable;
    let seekable = false;
    for (let i = 0; i < ranges.length; i++) seekable = seekable || (seconds >= ranges.start(i) && seconds <= ranges.end(i) + 0.05);
    if (!seekable && !(isFinite(v.duration) && seconds >= v.duration)) {
        setTimeout(() => { if (Module.kompozVideos[id] === p) _kompoz_video_event(id, 4, v.currentTime * 1000); }, 0);
        return;
    }
    p.ownSeeks++;
    if (fast && typeof v.fastSeek === 'function') v.fastSeek(seconds);
    else v.currentTime = seconds;
});
// A track of a stream a module plays (kind v, a or t; -1: the player's choice, no subtitles).
EM_JS(void, vp_select, (int id, int kind, int index), {
    const p = Module.kompozVideos[id];
    if (p && p.stream) p.stream.select(String.fromCharCode(kind), index);
});
EM_JS(int, vp_has_fast_seek, (int id), {
    const p = Module.kompozVideos[id];
    return p && typeof p.video.fastSeek === 'function' ? 1 : 0;
});
EM_JS(void, vp_volume, (int id, double volume), {
    const p = Module.kompozVideos[id];
    if (p) p.video.volume = volume;
});
EM_JS(void, vp_rate, (int id, double rate), {
    const p = Module.kompozVideos[id];
    if (p) p.video.defaultPlaybackRate = p.video.playbackRate = rate;
});
EM_JS(void, vp_pitch, (int id, int preserves), {
    const p = Module.kompozVideos[id];
    if (p) p.video.preservesPitch = !!preserves;
});
EM_JS(void, vp_loop, (int id, int looping), {
    const p = Module.kompozVideos[id];
    if (p) p.video.loop = !!looping;
});
EM_JS(double, vp_position, (int id), {
    const p = Module.kompozVideos[id];
    return p ? p.video.currentTime * 1000 : 0;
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
    HEAP32[width >> 2] = p.audioOnly ? 0 : p.video.videoWidth;
    HEAP32[height >> 2] = p.audioOnly ? 0 : p.video.videoHeight;
    HEAPF64[duration >> 3] = isFinite(p.video.duration) && p.video.duration > 0 ? p.video.duration : 0;
});
// The element's own counts (an <audio> has none) and how far the buffered range holding the
// position reaches past it (s).
EM_JS(void, vp_stats, (int id, double* total, double* dropped, double* ahead), {
    const p = Module.kompozVideos[id];
    if (!p) return;
    const v = p.video, q = !p.audioOnly && v.getVideoPlaybackQuality ? v.getVideoPlaybackQuality() : null;
    HEAPF64[total >> 3] = q ? q.totalVideoFrames : 0;
    HEAPF64[dropped >> 3] = q ? q.droppedVideoFrames : 0;
    let a = 0;
    const t = v.currentTime, b = v.buffered;
    for (let i = 0; i < b.length; i++)
        if (b.start(i) <= t + 0.001 && t <= b.end(i)) a = b.end(i) - t;
    HEAPF64[ahead >> 3] = a;
});
// The audio effects (Nucleus's WebAudioGraph): the element routed through a WebAudio graph of its
// own (its source, a peaking filter a band at Q 1.41, a gain, an analyser measuring the output),
// made on the first effect asked for that isn't flat (routing an element through WebAudio silences
// another origin's media without CORS); a context made outside a user's gesture starts suspended,
// playing resumes it. `bands`: "hz,dB" separated by ';'.
EM_JS(void, vp_effects, (int id, double gainDb, const char* bands), {
    const p = Module.kompozVideos[id];
    if (!p) return;
    const list = UTF8ToString(bands);
    if (!p.graph) {
        if (gainDb === 0 && !list) return;
        const Context = window.AudioContext || window.webkitAudioContext;
        if (!Context) return;
        const context = new Context();
        const g = {context: context, source: context.createMediaElementSource(p.video), filters: [], gain: context.createGain(),
                   analyser: context.createAnalyser()};
        g.analyser.fftSize = 2048;
        g.gain.connect(g.analyser);
        g.analyser.connect(context.destination);
        p.video.addEventListener('play', () => { if (context.state !== 'running') context.resume(); });
        if (!p.video.paused) context.resume();
        p.graph = g;
    }
    const g = p.graph;
    g.source.disconnect();
    g.filters.forEach(f => f.disconnect());
    g.filters = [];
    let node = g.source;
    list.split(';').forEach(b => {
        if (!b) return;
        const [hz, db] = b.split(',').map(Number);
        const f = g.context.createBiquadFilter();
        f.type = 'peaking';
        f.frequency.value = hz;
        f.Q.value = 1.41;  // (about an octave)
        f.gain.value = db;
        node.connect(f);
        node = f;
        g.filters.push(f);
    });
    node.connect(g.gain);
    g.gain.gain.value = Math.pow(10, gainDb / 20);
});
EM_JS_DEPS(vp_effects, "$UTF8ToString");
// The RMS level of the graph's output now, in dBFS (-100 for silence); NaN without a graph.
EM_JS(double, vp_level, (int id), {
    const p = Module.kompozVideos[id];
    if (!p || !p.graph) return NaN;
    const a = p.graph.analyser, data = new Float32Array(a.fftSize);
    a.getFloatTimeDomainData(data);
    let sum = 0;
    for (let i = 0; i < data.length; i++) sum += data[i] * data[i];
    const rms = Math.sqrt(sum / data.length);
    return rms > 0 ? Math.max(-100, 20 * Math.log10(rms)) : -100;
});
// A live stream's seekable window (s); -1 without one.
EM_JS(void, vp_seekable, (int id, double* start, double* end), {
    const p = Module.kompozVideos[id];
    const s = p ? p.video.seekable : null;
    HEAPF64[start >> 3] = s && s.length ? s.start(0) : -1;
    HEAPF64[end >> 3] = s && s.length ? s.end(s.length - 1) : -1;
});

} // namespace

namespace kompoz::videohtml {

namespace {

using detail::MediaInfo;
using detail::PlaybackSession;
using detail::SessionErrorKind;
using detail::SessionListener;

class Session;
std::map<int, Session*>& sessions() {
    static std::map<int, Session*> all;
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

class Session final : public PlaybackSession {
public:
    Session(const std::string& uri, std::shared_ptr<SessionListener> listener, const std::map<std::string, std::string>& headers, bool audioOnly)
        : listener_(std::move(listener)) {
        static int next = 0;
        id_ = ++next;
        sessions()[id_] = this;
        vp_create(id_, audioOnly);
        // A URL as it is (fetched first with its headers); a path the app's own file (in
        // Emscripten's file system), given as a blob.
        if (uri.find("://") != std::string::npos || uri.rfind("blob:", 0) == 0 || uri.rfind("data:", 0) == 0) {
            std::string lines;
            bool http = uri.rfind("http://", 0) == 0 || uri.rfind("https://", 0) == 0;
            if (http)
                for (const auto& [name, value] : headers) lines += name + "\t" + value + "\n";
            vp_open(id_, uri.c_str(), nullptr, 0, "", lines.c_str());
            return;
        }
        std::vector<uint8_t> bytes = platform::readFile(uri);
        if (bytes.empty()) {
            error(0, ("No such file: " + uri).c_str());
            return;
        }
        std::string type = typeOf(uri);
        vp_open(id_, "", bytes.data(), int(bytes.size()), type.c_str(), "");
    }
    ~Session() override { release(); }

    void play() override {
        if (!released_) vp_play(id_);
    }
    void pause() override {
        if (!released_) vp_pause(id_);
    }
    void seekTo(int64_t positionMs) override {
        if (!released_) vp_seek(id_, double(positionMs) / 1000, fastSeeks_);
    }
    void setSeekMode(SeekMode mode) override { fastSeeks_ = mode == SeekMode::CLOSEST_SYNC && seeksToKeyFrames(); }
    bool seeksToKeyFrames() const override { return !released_ && vp_has_fast_seek(id_); }  // (Chrome has no fastSeek: it seeks exactly)
    void setVolume(float volume) override {
        if (!released_) vp_volume(id_, volume);
    }
    void setRate(float rate) override {
        if (!released_) vp_rate(id_, rate);
    }
    void setPreservesPitch(bool preserves) override {
        if (!released_) vp_pitch(id_, preserves);
    }
    bool loopsNatively() const override { return true; }
    void setLooping(bool looping) override {
        if (!released_) vp_loop(id_, looping);
    }
    // "<v|a|t>:<index>": a stream's variant, sound track or subtitles (its module's).
    void selectTrack(const std::string& id) override {
        if (released_ || id.size() < 3 || id[1] != ':') return;
        vp_select(id_, id[0], std::atoi(id.c_str() + 2));
    }
    void clearTrackSelection(TrackType type) override {
        if (released_) return;
        vp_select(id_, type == TrackType::VIDEO ? 'v' : type == TrackType::AUDIO ? 'a' : 't', -1);
        if (type == TrackType::TEXT) listener_->onCues({});
    }
    void setAudioEffects(float loudnessGainDb, const std::vector<EqualizerBand>& bands) override {
        if (released_) return;
        std::string list;
        for (const EqualizerBand& b : bands) list += std::to_string(b.frequencyHz) + "," + std::to_string(b.gainDb) + ";";
        vp_effects(id_, loudnessGainDb, list.c_str());
    }
    std::optional<float> outputLevelDb() const override {
        double level = released_ ? NAN : vp_level(id_);
        return std::isnan(level) ? std::nullopt : std::optional<float>(float(level));
    }
    int64_t positionMs() override { return released_ ? 0 : int64_t(vp_position(id_)); }
    std::optional<std::pair<int64_t, int64_t>> seekableMs() override {
        if (released_) return std::nullopt;
        double start = -1, end = -1;
        vp_seekable(id_, &start, &end);
        if (start < 0 || end <= start) return std::nullopt;
        return std::pair{int64_t(start * 1000), int64_t(end * 1000)};
    }
    // (no displayedFrameMs: paused, the element's currentTime is in the frame it shows)
    PlaybackStats stats() override {
        if (released_) return {};
        double total = 0, dropped = 0, ahead = 0;
        vp_stats(id_, &total, &dropped, &ahead);
        return {.renderedFrames = std::max<int64_t>(0, int64_t(total - dropped)), .droppedFrames = int64_t(dropped), .bufferedAheadMs = int64_t(ahead * 1000)};
    }
    void setOutputSize(int width, int height) override {
        if (!released_) vp_output(id_, width, height);
    }
    bool lastFrame(std::vector<uint8_t>& rgba, int& width, int& height) override {
        if (frame_.empty()) return false;
        rgba = frame_;
        width = frameWidth_, height = frameHeight_;
        return true;
    }
    void release() override {
        if (released_) return;
        released_ = true;
        vp_release(id_);
        sessions().erase(id_);
    }

    // From the page.
    void frame(const uint8_t* rgba, int width, int height) {
        frame_.assign(rgba, rgba + size_t(width) * size_t(height) * 4);
        frameWidth_ = width, frameHeight_ = height;
        listener_->onFrame();
    }
    void event(int what, double value) {
        switch (what) {
        case 1: {
            MediaInfo info;
            double duration = 0;
            vp_info(id_, &info.width, &info.height, &duration);
            info.durationMs = int64_t(std::llround(duration * 1000));
            listener_->onReady(info);
            break;
        }
        case 2: listener_->onBuffering(true); break;
        case 3: listener_->onBuffering(false); break;
        case 4: listener_->onSeekCompleted(int64_t(std::llround(value))); break;
        case 5: listener_->onEnded(); break;
        case 6: listener_->onLooped(); break;
        case 7: listener_->onPausedByEngine(); break;
        case 8: {
            MediaInfo info;
            double duration = 0;
            vp_info(id_, &info.width, &info.height, &duration);
            listener_->onVideoSize(info.width, info.height);
            break;
        }
        default: break;
        }
    }
    // "<v|a|t>:<index>\tlabel\tlanguage\twidth\theight\tbitrate\tselected", one a line.
    void tracks(const std::string& encoded) {
        std::vector<MediaTrack> out;
        size_t at = 0;
        while (at < encoded.size()) {
            size_t end = encoded.find('\n', at);
            std::string line = encoded.substr(at, end == std::string::npos ? std::string::npos : end - at);
            at = end == std::string::npos ? encoded.size() : end + 1;
            std::vector<std::string> f;
            for (size_t from = 0;;) {
                size_t tab = line.find('\t', from);
                f.push_back(line.substr(from, tab == std::string::npos ? std::string::npos : tab - from));
                if (tab == std::string::npos) break;
                from = tab + 1;
            }
            if (f.size() < 7 || f[0].size() < 3) continue;
            TrackType type = f[0][0] == 'v' ? TrackType::VIDEO : f[0][0] == 'a' ? TrackType::AUDIO : TrackType::TEXT;
            auto text = [](const std::string& t) { return t.empty() ? std::nullopt : std::optional<std::string>(t); };
            out.emplace_back(f[0], type, text(f[1]), text(f[2]), std::atoi(f[3].c_str()), std::atoi(f[4].c_str()), std::atoi(f[5].c_str()), f[6] == "1");
        }
        listener_->onTracks(std::move(out));
    }
    void cues(const std::string& joined) {
        std::vector<std::string> out;
        for (size_t from = 0; !joined.empty();) {
            size_t cut = joined.find('\x01', from);
            out.push_back(joined.substr(from, cut == std::string::npos ? std::string::npos : cut - from));
            if (cut == std::string::npos) break;
            from = cut + 1;
        }
        listener_->onCues(std::move(out));
    }
    void metadata(TimedMetadata m) { listener_->onTimedMetadata(std::move(m)); }
    void error(int kind, const char* message) {
        std::string text = message;
        platform::log("kompoz: video: " + text);
        listener_->onError(SessionErrorKind(kind), text);  // (Source 0, Network 1, Codec 2, Unknown 3)
    }

private:
    std::shared_ptr<SessionListener> listener_;
    int id_ = 0;
    bool released_ = false, fastSeeks_ = false;
    std::vector<uint8_t> frame_;
    int frameWidth_ = 0, frameHeight_ = 0;
};

class Engine final : public detail::PlaybackEngine {
public:
    explicit Engine(bool audioOnly) : audioOnly_(audioOnly) {}
    std::unique_ptr<PlaybackSession> open(const std::string& uri, std::shared_ptr<SessionListener> listener,
                                          const std::map<std::string, std::string>& headers) override {
        return std::make_unique<Session>(uri, std::move(listener), headers, audioOnly_);
    }
    std::optional<std::string> assetUri(const std::string& fileName) override { return fileName; }  // (the app's assets: in its file system)

private:
    bool audioOnly_;
};

Session* session(int id) {
    auto it = sessions().find(id);
    return it == sessions().end() ? nullptr : it->second;
}

} // namespace

void init() {
    vp_install();
    detail::setPlaybackEngineFactory(
        [](detail::PlaybackOptions options) -> std::unique_ptr<detail::PlaybackEngine> { return std::make_unique<Engine>(options.audioOnly); });
}

} // namespace kompoz::videohtml

extern "C" {
using kompoz::videohtml::session;
EMSCRIPTEN_KEEPALIVE void kompoz_video_frame(int id, const uint8_t* rgba, int width, int height) {
    if (auto* s = session(id)) s->frame(rgba, width, height);
}
EMSCRIPTEN_KEEPALIVE void kompoz_video_event(int id, int what, double value) {
    if (auto* s = session(id)) s->event(what, value);
}
EMSCRIPTEN_KEEPALIVE void kompoz_video_tracks(int id, const char* encoded) {
    if (auto* s = session(id)) s->tracks(encoded);
}
EMSCRIPTEN_KEEPALIVE void kompoz_video_cues(int id, const char* joined) {
    if (auto* s = session(id)) s->cues(joined);
}
EMSCRIPTEN_KEEPALIVE void kompoz_video_metadata(int id, const char* scheme, const char* value, const char* eventId, const char* data, double atMs,
                                                double durationMs) {
    if (auto* s = session(id))
        s->metadata({.schemeIdUri = scheme, .value = value, .id = eventId, .data = data, .presentationTimeMs = int64_t(atMs), .durationMs = int64_t(durationMs)});
}
EMSCRIPTEN_KEEPALIVE void kompoz_video_error(int id, int kind, const char* message) {
    if (auto* s = session(id)) s->error(kind, message);
}
}
