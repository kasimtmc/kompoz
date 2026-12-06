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

#include "kompoz/media_downloads.hpp"
#include "kompoz/media_session.hpp"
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
    if (p.downloaded) p.downloaded.forEach(u => URL.revokeObjectURL(u));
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
    // A stored download (MediaDownloads) plays from the device: its object URLs, no request made.
    const downloads = Module.kompozDownloads;
    if (downloads && downloads.stored(source)) {
        downloads.source(source).then(stored => {
            if (stored && p.released) return stored.urls.forEach(u => URL.revokeObjectURL(u));
            if (stored) p.downloaded = stored.urls;
            open(stored ? stored.url : source, stored ? '' : lines);
        });
        return;
    }
    open(source, lines);
    // `src` the URL played, `source`'s own (a stored stream's playlist: an object URL).
    function open(src, lines) {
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
        p.stream = streaming.attach(p.video, src, pairs, {
            unsupported: () => attach(src),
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
    if (!lines) return attach(src);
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
    }
});
EM_JS_DEPS(vp_open, "$UTF8ToString,$stringToNewUTF8");

// MediaDownloads on the web (as Nucleus's): each media's files in Cache Storage (the cache
// "kompoz-media-downloads", keyed https://kompoz-offline.invalid/<id>/<name>), the list in
// localStorage; two downloads at a time, an HLS stream's playlists and resources stored under local
// names (p<n>.m3u8, r<n><ext>) with its playlists rewritten to them. A stored media plays from object
// URLs (source(uri)): the file's, or a stream's playlists rewritten to the object URLs of what they
// name. The list goes to Kompoz (_kompoz_media_downloads: a line per download, "state\tbytes\ttotal
// \terror\turi", state 0 queued, 1 downloading, 2 completed, 3 failed).
EM_JS(void, md_install, (), {
    if (Module.kompozDownloads) return;
    const CACHE = 'kompoz-media-downloads', INDEX = 'kompoz-media-downloads', ORIGIN = 'https://kompoz-offline.invalid';
    const ENTRY = 'index.m3u8';
    const storage = () => { try { return typeof localStorage === 'undefined' ? null : localStorage; } catch (e) { return null; } };
    const pathOf = url => url.split('#')[0].split('?')[0];
    // (no regular expression literals here: the C preprocessor that hands this code over mangles them)
    const isHls = url => pathOf(url).toLowerCase().endsWith('.m3u8');
    const smooth = new RegExp('^.*\\.isml?(/manifest(\\(.+\\))?)?$');
    const unstorable = url => { const p = pathOf(url).toLowerCase(); return p.endsWith('.mpd') || smooth.test(p); };
    const lines = text => text.split('\r\n').join('\n').split('\r').join('\n').split('\n');
    const oneLine = t => lines(t || '').join(' ').split('\t').join(' ');
    const uriAttribute = () => new RegExp('URI="([^"]*)"', 'g');
    const extensionOf = url => {
        const segment = pathOf(url).split('/').pop(), dot = segment.lastIndexOf('.');
        const ext = dot < 0 ? '' : segment.substring(dot);
        const alnum = c => (c >= '0' && c <= '9') || (c.toLowerCase() >= 'a' && c.toLowerCase() <= 'z');
        return ext.length >= 2 && ext.length <= 6 && Array.from(ext.substring(1)).every(alnum) ? ext.toLowerCase() : '';
    };
    const idOf = uri => {  // (FNV-1a, 64 bits, over the URI's UTF-8: the desktops' directory name)
        let h = 0xcbf29ce484222325n;
        for (const b of new TextEncoder().encode(uri)) h = BigInt.asUintN(64, (h ^ BigInt(b)) * 0x100000001b3n);
        return h.toString(16).padStart(16, '0');
    };
    const keyOf = (id, name) => ORIGIN + '/' + id + '/' + name;
    // The URIs a playlist names (Nucleus's HlsPlaylists): variants and renditions, init segments, keys, segments.
    const references = text => {
        const out = [];
        let variantNext = false;
        for (const raw of lines(text)) {
            const line = raw.trim();
            if (!line) continue;
            if (line.startsWith('#EXT-X-STREAM-INF')) { variantNext = true; continue; }
            if (line.startsWith('#')) {
                const m = uriAttribute().exec(line);
                if (!m || m[1].startsWith('skd:') || m[1].startsWith('data:')) continue;
                if (line.startsWith('#EXT-X-MEDIA:') || line.startsWith('#EXT-X-I-FRAME-STREAM-INF:')) out.push({uri: m[1], playlist: true});
                else if (line.startsWith('#EXT-X-MAP:') || line.startsWith('#EXT-X-KEY:') || line.startsWith('#EXT-X-SESSION-KEY:')) out.push({uri: m[1], playlist: false});
                continue;
            }
            out.push({uri: line, playlist: variantNext || isHls(line)});
            variantNext = false;
        }
        return out;
    };
    const rewrite = (text, replace) => lines(text).map(raw => {
        const line = raw.trim();
        if (!line) return raw;
        if (line.startsWith('#')) return raw.replace(uriAttribute(), (all, uri) => 'URI="' + replace(uri) + '"');
        return replace(line);
    }).join('\n');
    const d = Module.kompozDownloads = {list: [], entries: {}, running: new Map(), queue: [], active: 0, started: false};
    const publish = () => {
        const text = d.list.map(x => [x.state, x.bytes, x.total, oneLine(x.error), x.uri].join('\t')).join('\n');
        const made = stringToNewUTF8(text);
        _kompoz_media_downloads(made);
        _free(made);
    };
    const save = () => {
        const s = storage();
        if (!s) return;
        try {
            s.setItem(INDEX, d.list.filter(x => x.state >= 2).map(x => [x.state, x.bytes, x.total, d.entries[x.uri] || '', oneLine(x.error), x.uri].join('\t')).join('\n'));
        } catch (e) {}
    };
    const put = x => {
        const i = d.list.findIndex(y => y.uri === x.uri);
        if (i < 0) d.list.push(x); else d.list[i] = x;
        if (x.state !== 1) save();
        publish();
    };
    const find = uri => d.list.find(x => x.uri === uri);
    const deleteStored = id => caches.open(CACHE).then(c => c.keys().then(keys =>
        Promise.all(keys.filter(k => k.url.startsWith(keyOf(id, ''))).map(k => c.delete(k))))).catch(() => {});
    // MediaDownloads.downloads' first read: the list of earlier runs (one that was running: failed).
    d.start = () => {
        if (d.started) return;
        d.started = true;
        const s = storage(), text = s ? s.getItem(INDEX) : null;
        for (const line of (text || '').split('\n')) {
            const f = line.split('\t');
            if (f.length < 6) continue;
            const stored = f[0] === '2';
            if (stored) d.entries[f[5]] = f[3];
            d.list.push({uri: f[5], state: stored ? 2 : 3, bytes: Number(f[1]) || 0, total: stored ? Number(f[2]) : -1, error: stored ? null : (f[4] || 'interrupted')});
        }
        publish();
    };
    const run = job => {
        const {uri, headers} = job, id = idOf(uri);
        const current = () => d.running.get(uri) === job && !job.cancelled;
        let stored = 0, total = -1, counter = 0, reported = 0;
        const progress = force => {
            const now = Date.now();
            if (!current() || (!force && now - reported < 100)) return;
            reported = now;
            put({uri, state: 1, bytes: stored, total, error: null});
        };
        const get = url => fetch(url, {headers, signal: job.abort.signal, cache: 'no-store'}).then(r => {
            if (!r.ok) throw new Error('HTTP ' + r.status + ' for ' + url);
            return r;
        }, e => { throw job.cancelled ? e : new Error('couldn\'t reach ' + url); });
        const store = (url, name, file) => get(url).then(r => {
            const length = Number(r.headers.get('Content-Length'));
            if (file && length > 0) total = length;
            const reader = r.body.getReader(), chunks = [];
            const pump = () => reader.read().then(({done, value}) => {
                if (done) return;
                chunks.push(value);
                stored += value.length;
                progress(false);
                return pump();
            });
            return pump().then(() => caches.open(CACHE)).then(c => {
                const blob = new Blob(chunks, {type: r.headers.get('Content-Type') || 'application/octet-stream'});
                return c.put(keyOf(id, name), new Response(blob, {headers: {'Content-Type': blob.type}}));
            });
        });
        const putText = (name, text) => caches.open(CACHE).then(c => c.put(keyOf(id, name), new Response(text, {headers: {'Content-Type': 'application/vnd.apple.mpegurl'}})));
        const playlist = (url, name) => get(url).then(r => r.text()).then(text => {
            const names = {};
            let chain = Promise.resolve();
            for (const ref of references(text)) {
                if (names[ref.uri] !== undefined) continue;
                const absolute = new URL(ref.uri, url).href;
                const local = ref.playlist ? 'p' + (++counter) + '.m3u8' : 'r' + (++counter) + extensionOf(absolute);
                names[ref.uri] = local;
                chain = chain.then(() => ref.playlist ? playlist(absolute, local) : store(absolute, local, false));
            }
            return chain.then(() => putText(name, rewrite(text, u => names[u] || u)));
        });
        const media = () => {
            if (unstorable(uri)) return Promise.reject(new Error('DASH and Smooth Streaming downloads need the platform\'s downloader (Android\'s)'));
            const absolute = new URL(uri, location.href).href;
            if (!isHls(uri)) {
                const name = 'media' + extensionOf(uri);
                return store(absolute, name, true).then(() => name);
            }
            return playlist(absolute, ENTRY).then(() => ENTRY);
        };
        return deleteStored(id).then(() => {
            if (!current()) return;
            put({uri, state: 1, bytes: 0, total: -1, error: null});
            return media().then(entry => {
                if (!current()) return deleteStored(id);
                d.entries[uri] = entry;
                put({uri, state: 2, bytes: stored, total: stored, error: null});
            }, e => {
                if (!current()) return deleteStored(id);
                return deleteStored(id).then(() => put({uri, state: 3, bytes: 0, total: -1, error: e.message || String(e)}));
            });
        });
    };
    const next = () => {
        while (d.active < 2 && d.queue.length) {
            const job = d.queue.shift();
            if (job.cancelled) continue;
            d.active++;
            run(job).catch(() => {}).then(() => {
                d.active--;
                if (d.running.get(job.uri) === job) d.running.delete(job.uri);
                next();
            });
        }
    };
    // (headers: "name\tvalue" lines)
    d.download = (uri, lines) => {
        d.start();
        const existing = find(uri);
        if (existing && existing.state !== 3) return;
        const headers = {};
        lines.split('\n').forEach(l => { const i = l.indexOf('\t'); if (i > 0) headers[l.substring(0, i)] = l.substring(i + 1); });
        const job = {uri, headers, cancelled: false, abort: new AbortController()};
        d.running.set(uri, job);
        d.queue.push(job);
        put({uri, state: 0, bytes: 0, total: -1, error: null});
        next();
    };
    d.remove = uri => {
        d.start();
        const job = d.running.get(uri);
        if (job) {
            job.cancelled = true;
            job.abort.abort();
            d.running.delete(uri);
        }
        delete d.entries[uri];
        d.list = d.list.filter(x => x.uri !== uri);
        save();
        publish();
        deleteStored(idOf(uri));
    };
    d.stored = uri => { d.start(); const x = find(uri); return !!(x && x.state === 2 && d.entries[uri]); };
    // A stored media's object URL ({url, urls: every one made, to revoke}), or null where its files
    // are gone: the file's; a stream's playlists bottom up, each rewritten to what it names' URLs.
    d.source = uri => {
        const id = idOf(uri), entry = d.entries[uri], urls = [];
        const blobUrl = (name, type) => caches.open(CACHE).then(c => c.match(keyOf(id, name))).then(r => r ? r.blob() : null).then(b => {
            if (!b) return null;
            const url = URL.createObjectURL(b.type ? b : new Blob([b], {type}));
            urls.push(url);
            return url;
        });
        const playlistUrl = name => caches.open(CACHE).then(c => c.match(keyOf(id, name))).then(r => r ? r.text() : null).then(text => {
            if (text === null) return null;
            const made = {};
            let chain = Promise.resolve(true);
            for (const ref of references(text)) {
                if (made[ref.uri] !== undefined) continue;
                made[ref.uri] = null;
                chain = chain.then(ok => ok && (ref.playlist ? playlistUrl(ref.uri) : blobUrl(ref.uri, 'application/octet-stream')).then(url => {
                    made[ref.uri] = url;
                    return url !== null;
                }));
            }
            return chain.then(ok => {
                if (!ok) return null;
                const url = URL.createObjectURL(new Blob([rewrite(text, u => made[u] || u)], {type: 'application/vnd.apple.mpegurl'}));
                urls.push(url);
                return url;
            });
        });
        const made = entry === ENTRY ? playlistUrl(ENTRY) : blobUrl(entry, 'video/mp4');
        return made.then(url => {
            if (url) return {url, urls};
            urls.forEach(u => URL.revokeObjectURL(u));
            return null;
        }, () => { urls.forEach(u => URL.revokeObjectURL(u)); return null; });
    };
});
EM_JS_DEPS(md_install, "$stringToNewUTF8");

// loadVideoThumbnail on the web (as Nucleus's): a <video> of its own (never in the page), muted,
// loaded, sought to the time (the frame containing it, past the end the last one), drawn into a canvas
// fitted to the bound and read back; a stored download from its object URL, a file with request
// headers fetched first. Not HLS or DASH (their modules play them into the element: none). Its RGBA
// goes to _kompoz_video_thumbnail(id, w, h, pixels), or zeros where the media can't be read.
EM_JS(void, vt_grab, (int id, const char* url, double seconds, int maxSize, const char* headers), {
    const source = UTF8ToString(url), lines = UTF8ToString(headers);
    const path = source.split('#')[0].split('?')[0].toLowerCase();
    const give = (w, h, data) => {
        if (!data) return _kompoz_video_thumbnail(id, 0, 0, 0);
        const p = _malloc(data.length);
        HEAPU8.set(data, p);
        _kompoz_video_thumbnail(id, w, h, p);
        _free(p);
    };
    if (path.endsWith('.m3u8') || path.endsWith('.mpd')) return give(0, 0, null);
    const v = document.createElement('video');
    v.muted = true;
    v.preload = 'auto';
    v.crossOrigin = 'anonymous';
    let urls = [], finished = false;
    const finish = (w, h, data) => {
        if (finished) return;
        finished = true;
        v.removeAttribute('src');
        v.load();
        urls.forEach(u => URL.revokeObjectURL(u));
        give(w, h, data);
    };
    v.addEventListener('error', () => finish(0, 0, null));
    // The picture now, fitted to the bound: its size, pixels and a sum of them.
    const shoot = () => {
        const vw = v.videoWidth, vh = v.videoHeight;
        if (!vw || !vh) return null;
        const k = Math.min(1, maxSize / Math.max(vw, vh));
        const w = Math.max(1, Math.round(vw * k)), h = Math.max(1, Math.round(vh * k));
        const c = document.createElement('canvas');
        c.width = w;
        c.height = h;
        const g = c.getContext('2d');
        g.drawImage(v, 0, 0, w, h);
        let data;
        try { data = g.getImageData(0, 0, w, h).data; } catch (e) { return null; }
        let sum = 0;
        for (let i = 0; i < data.length; i += 4) sum = (sum * 31 + data[i] + 7 * data[i + 1] + 13 * data[i + 2]) | 0;
        return {w, h, data, sum};
    };
    // After the seek, drawn until it settles (as the player's own pictures: at 'seeked' the element
    // may still show the one before): changed and then the same three times, or the same for eight
    // draws; twenty at most.
    const settle = () => {
        let last = null, same = 0, changed = false, rounds = 0;
        const step = () => {
            if (finished) return;
            const shot = shoot();
            if (!shot) return finish(0, 0, null);
            if (last && shot.sum === last.sum) ++same;
            else {
                if (last) changed = true;
                same = 0;
            }
            last = shot;
            if ((same >= 3 && (changed || rounds >= 7)) || ++rounds >= 20) return finish(shot.w, shot.h, shot.data);
            setTimeout(step, 30);
        };
        step();
    };
    // Loaded: sought to the time, where the element can seek there; where it can't (a server that
    // doesn't answer byte ranges: the element seeks only within what it has), the file fetched whole
    // first and played from a blob (always seekable).
    let whole = false;
    const fetchWhole = () => {
        whole = true;
        const h = {};
        lines.split('\n').forEach(l => { const i = l.indexOf('\t'); if (i > 0) h[l.substring(0, i)] = l.substring(i + 1); });
        fetch(source, {headers: h}).then(r => {
            if (!r.ok) throw new Error(String(r.status));
            return r.blob();
        }).then(b => { const u = URL.createObjectURL(b); urls.push(u); play(u); }, () => finish(0, 0, null));
    };
    const loaded = () => {
        const end = isFinite(v.duration) && v.duration > 0 ? v.duration - 0.001 : seconds;
        const at = Math.max(0, Math.min(seconds, end));
        let seekable = at === 0;
        for (let i = 0; i < v.seekable.length; ++i) seekable = seekable || (v.seekable.start(i) <= at && at <= v.seekable.end(i));
        if (!seekable && !whole && !source.startsWith('blob:') && !source.startsWith('data:')) return fetchWhole();
        v.addEventListener('seeked', settle, {once: true});
        v.currentTime = at;
    };
    const play = src => {
        v.addEventListener('loadeddata', loaded, {once: true});
        v.src = src;
    };
    const fetched = () => (lines ? fetchWhole() : play(source));
    const d = Module.kompozDownloads;
    if (d && d.stored(source)) {
        d.source(source).then(stored => {
            if (!stored) return fetched();
            urls = urls.concat(stored.urls);
            play(stored.url);
        });
        return;
    }
    fetched();
});
EM_JS_DEPS(vt_grab, "$UTF8ToString,malloc,free");

// The system's media controls on the web (as Nucleus's): navigator.mediaSession, one for the page (the
// latest session's). Its actions go to _kompoz_media_command(session, kind, value): 0 play, 1 pause,
// 2 stop, 3 next, 4 previous, 5 seek to (ms), 6 seek by (ms).
EM_JS(void, ms_start, (int id), {
    const s = navigator.mediaSession;
    if (!s) return;
    Module.kompozMediaSession = id;
    const send = (kind, value) => { if (Module.kompozMediaSession === id) _kompoz_media_command(id, kind, value); };
    const on = (action, handler) => { try { s.setActionHandler(action, handler); } catch (e) {} };
    on('play', () => send(0, 0));
    on('pause', () => send(1, 0));
    on('stop', () => send(2, 0));
    on('seekto', d => send(5, Math.round((d.seekTime || 0) * 1000)));
    on('seekbackward', d => send(6, -Math.round((d.seekOffset || 10) * 1000)));
    on('seekforward', d => send(6, Math.round((d.seekOffset || 10) * 1000)));
});
// (the next and previous actions only where there is an item: the browser shows a button for each handler)
EM_JS(void, ms_update, (int id, const char* title, const char* artist, const char* artwork, int playing, double positionMs, double durationMs,
                        int hasNext, int hasPrevious), {
    const s = navigator.mediaSession;
    if (!s || Module.kompozMediaSession !== id) return;
    const text = p => p ? UTF8ToString(p) : '';
    const on = (action, handler) => { try { s.setActionHandler(action, handler); } catch (e) {} };
    const send = (kind, value) => { if (Module.kompozMediaSession === id) _kompoz_media_command(id, kind, value); };
    const art = text(artwork);
    s.metadata = typeof MediaMetadata === 'undefined' ? null :
        new MediaMetadata({title: text(title), artist: text(artist), artwork: art ? [{src: art}] : []});
    s.playbackState = playing ? 'playing' : 'paused';
    on('nexttrack', hasNext ? () => send(3, 0) : null);
    on('previoustrack', hasPrevious ? () => send(4, 0) : null);
    try {
        if (durationMs > 0) s.setPositionState({duration: durationMs / 1000, position: Math.min(positionMs, durationMs) / 1000, playbackRate: 1});
        else s.setPositionState();
    } catch (e) {}
});
EM_JS_DEPS(ms_update, "$UTF8ToString");
EM_JS(void, ms_release, (int id), {
    const s = navigator.mediaSession;
    if (!s || Module.kompozMediaSession !== id) return;
    Module.kompozMediaSession = 0;
    for (const action of ['play', 'pause', 'stop', 'seekto', 'seekbackward', 'seekforward', 'nexttrack', 'previoustrack'])
        try { s.setActionHandler(action, null); } catch (e) {}
    s.metadata = null;
    s.playbackState = 'none';
});

EM_JS(void, md_start, (), { Module.kompozDownloads.start(); });
EM_JS(void, md_download, (const char* uri, const char* headers), { Module.kompozDownloads.download(UTF8ToString(uri), UTF8ToString(headers)); });
EM_JS(void, md_remove, (const char* uri), { Module.kompozDownloads.remove(UTF8ToString(uri)); });
EM_JS_DEPS(md_download, "$UTF8ToString");
EM_JS_DEPS(md_remove, "$UTF8ToString");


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

// The media sessions' command handlers, by their number.
std::map<int, std::function<void(SessionCommand)>>& mediaSessions() {
    static std::map<int, std::function<void(SessionCommand)>> handlers;
    return handlers;
}

// loadVideoThumbnail's waiting callers, by their grab's number.
std::map<int, std::function<void(std::optional<detail::VideoFrame>)>>& thumbnails() {
    static std::map<int, std::function<void(std::optional<detail::VideoFrame>)>> waiting;
    return waiting;
}

// The page's media session (navigator.mediaSession): the latest one started is the page's.
class WebMediaSession final : public PlatformMediaSession {
public:
    WebMediaSession() {
        static int next = 0;
        id_ = ++next;
    }
    ~WebMediaSession() override { release(); }
    void start(std::function<void(SessionCommand)> onCommand) override {
        if (released_) return;
        mediaSessions()[id_] = std::move(onCommand);
        ms_start(id_);
    }
    void update(const SessionState& s) override {
        if (released_ || !mediaSessions().count(id_)) return;
        ms_update(id_, s.title ? s.title->c_str() : nullptr, s.artist ? s.artist->c_str() : nullptr, s.artworkUri ? s.artworkUri->c_str() : nullptr,
                  s.playing, double(s.positionMs), double(s.durationMs), s.hasNext, s.hasPrevious);
    }
    void release() override {
        if (released_) return;
        released_ = true;
        mediaSessions().erase(id_);
        ms_release(id_);
    }

private:
    int id_ = 0;
    bool released_ = false;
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
    // loadVideoThumbnail: a <video> of its own each (the page's thread: told back through
    // kompoz_video_thumbnail).
    detail::setVideoFrameGrabber([](const std::string& uri, int64_t positionMs, int maxSize, const std::map<std::string, std::string>& headers,
                                    std::function<void(std::optional<detail::VideoFrame>)> done) {
        static int next = 0;
        int id = ++next;
        thumbnails()[id] = std::move(done);
        std::string lines;
        bool http = uri.rfind("http://", 0) == 0 || uri.rfind("https://", 0) == 0;
        if (http)
            for (const auto& [name, value] : headers) lines += name + "\t" + value + "\n";
        vt_grab(id, uri.c_str(), double(positionMs) / 1000, maxSize, lines.c_str());
    });
    // The system's media controls: navigator.mediaSession.
    detail::setPlatformMediaSessionFactory([] { return std::make_shared<WebMediaSession>(); });
    // MediaDownloads: the page's downloader (Cache Storage), the sessions playing what it stored.
    md_install();
    detail::setMediaDownloader({[] { md_start(); },
                                [](const std::string& uri, const std::map<std::string, std::string>& headers) {
                                    std::string lines;
                                    for (const auto& [name, value] : headers) lines += name + "\t" + value + "\n";
                                    md_download(uri.c_str(), lines.c_str());
                                },
                                [](const std::string& uri) { md_remove(uri.c_str()); }});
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
// An action of the page's media session (ms_start's kinds).
EMSCRIPTEN_KEEPALIVE void kompoz_media_command(int id, int kind, double value) {
    auto& handlers = kompoz::videohtml::mediaSessions();
    auto it = handlers.find(id);
    if (it == handlers.end() || !it->second) return;
    using C = kompoz::SessionCommand;
    switch (kind) {
    case 0: return it->second(C::Play{});
    case 1: return it->second(C::Pause{});
    case 2: return it->second(C::Stop{});
    case 3: return it->second(C::Next{});
    case 4: return it->second(C::Previous{});
    case 5: return it->second(C::SeekTo{int64_t(value)});
    case 6: return it->second(C::SeekBy{int64_t(value)});
    default: return;
    }
}
// A thumbnail's frame (vt_grab's), or none (zeros).
EMSCRIPTEN_KEEPALIVE void kompoz_video_thumbnail(int id, int width, int height, const uint8_t* rgba) {
    auto& waiting = kompoz::videohtml::thumbnails();
    auto it = waiting.find(id);
    if (it == waiting.end()) return;
    auto done = std::move(it->second);
    waiting.erase(it);
    if (width <= 0 || height <= 0 || !rgba) return done(std::nullopt);
    done(kompoz::detail::VideoFrame{std::vector<uint8_t>(rgba, rgba + size_t(width) * size_t(height) * 4), width, height});
}
// The page's downloads (md_install's lines): MediaDownloads.downloads.
EMSCRIPTEN_KEEPALIVE void kompoz_media_downloads(const char* encoded) {
    std::vector<kompoz::MediaDownload> list;
    std::string text = encoded;
    for (size_t at = 0; at < text.size();) {
        size_t end = text.find('\n', at);
        std::string line = text.substr(at, end == std::string::npos ? std::string::npos : end - at);
        at = end == std::string::npos ? text.size() : end + 1;
        std::vector<std::string> f;
        for (size_t from = 0, tab; f.size() < 4 && (tab = line.find('\t', from)) != std::string::npos; from = tab + 1) f.push_back(line.substr(from, tab - from));
        if (f.size() < 4) continue;
        size_t uriAt = 0;
        for (int i = 0; i < 4; ++i) uriAt = line.find('\t', uriAt) + 1;
        kompoz::MediaDownload d;
        d.uri = line.substr(uriAt);
        d.state = kompoz::DownloadState(std::atoi(f[0].c_str()));
        d.bytesDownloaded = std::atoll(f[1].c_str()), d.totalBytes = std::atoll(f[2].c_str());
        if (!f[3].empty()) d.error = f[3];
        list.push_back(std::move(d));
    }
    kompoz::detail::publishMediaDownloads(std::move(list));
}
}
