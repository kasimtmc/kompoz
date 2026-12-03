// HLS on the web (kompoz::media_hls, as Nucleus's media-hls): hls.js over MSE, the same in every
// browser that has it (Chrome's own HLS has no usable live support, Firefox has none); the element
// plays it itself where there is no MSE (Safari's iOS). Linked before Kompoz's code (--pre-js),
// after hls.min.js: registered with the video player's engine (platform/web/video_html.cpp), which
// gives it the session's <video> for an .m3u8.
//
// A stream says what happens through `events`: unsupported() (play it natively), error(kind,
// message) (kind: 0 the source's, 1 the network's, 2 the coding's, 3 unknown), tracks(encoded: one
// per line, "<v|a|t>:<index>", label, language, width, height, bitrate, selected), cues(texts),
// id3(frameId, description, text, timeMs).
(Module.kompozStreaming = Module.kompozStreaming || []).push({
    handles: url => /\.m3u8$/i.test(url.split('#')[0].split('?')[0]),
    attach: (video, url, headers, events) => {
        const Hls = globalThis.Hls;
        if (!Hls || !Hls.isSupported()) {
            events.unsupported();
            return null;
        }
        // A live playlist has no end: its duration Infinity, as a native live stream's. Subtitles are
        // loaded, not drawn by the browser (the element isn't in the page): their cues go to Kompoz.
        const hls = new Hls({
            liveDurationInfinity: true,
            subtitleDisplay: false,
            xhrSetup: xhr => headers.forEach(([name, value]) => xhr.setRequestHeader(name, value)),
        });
        let released = false;
        const tracks = () => {
            if (released) return;
            const lines = [], playing = hls.currentLevel >= 0 ? hls.currentLevel : hls.loadLevel;
            (hls.levels || []).forEach((l, i) => lines.push(['v:' + i, l.name || '', '', l.width || 0, l.height || 0, l.bitrate || 0, i === playing ? 1 : 0].join('\t')));
            (hls.audioTracks || []).forEach((t, i) => lines.push(['a:' + i, t.name || '', t.lang || '', 0, 0, 0, i === hls.audioTrack ? 1 : 0].join('\t')));
            (hls.subtitleTracks || []).forEach((t, i) => lines.push(['t:' + i, t.name || '', t.lang || '', 0, 0, 0, i === hls.subtitleTrack ? 1 : 0].join('\t')));
            events.tracks(lines.join('\n'));
        };
        // The active cues of the selected subtitle track, from the TextTrack hls.js made for it.
        const cues = () => {
            if (released) return;
            const texts = [];
            if (hls.subtitleTrack >= 0) {
                for (const tt of video.textTracks) {
                    if (tt.mode === 'disabled') tt.mode = 'hidden';
                    if (!tt.activeCues || tt.kind === 'metadata') continue;
                    for (const cue of tt.activeCues) if (cue.text) texts.push(cue.text);
                }
            }
            events.cues(texts);
        };
        [Hls.Events.MANIFEST_PARSED, Hls.Events.LEVEL_SWITCHED, Hls.Events.AUDIO_TRACK_SWITCHED, Hls.Events.SUBTITLE_TRACK_SWITCH,
         Hls.Events.AUDIO_TRACKS_UPDATED, Hls.Events.SUBTITLE_TRACKS_UPDATED].forEach(e => hls.on(e, tracks));
        hls.on(Hls.Events.SUBTITLE_FRAG_PROCESSED, cues);
        const onTime = () => cues();
        video.addEventListener('timeupdate', onTime);
        video.addEventListener('seeked', onTime);
        // Timed ID3: the samples hls.js extracts (an emsg-wrapped or in-band tag and its time),
        // decoded here (text frames, TXXX with its description); said as playback crosses its time
        // between two time updates, a seek starting over from where it lands (Nucleus's, ExoPlayer's).
        const samples = [];
        let lastTime = 0;
        const syncsafe = (b, i) => (b[i] << 21) | (b[i + 1] << 14) | (b[i + 2] << 7) | b[i + 3];
        const decode = (bytes, encoding) => {
            try {
                return new TextDecoder(encoding === 1 ? 'utf-16' : encoding === 2 ? 'utf-16be' : encoding === 3 ? 'utf-8' : 'latin1').decode(bytes);
            } catch (x) {
                return '';
            }
        };
        const frames = b => {
            const out = [];
            if (!b || b.length < 10 || b[0] !== 0x49 || b[1] !== 0x44 || b[2] !== 0x33) return out;
            const version = b[3], end = Math.min(b.length, 10 + syncsafe(b, 6));
            for (let i = 10; i + 10 <= end;) {
                const id = String.fromCharCode(b[i], b[i + 1], b[i + 2], b[i + 3]);
                const size = version >= 4 ? syncsafe(b, i + 4) : ((b[i + 4] << 24) | (b[i + 5] << 16) | (b[i + 6] << 8) | b[i + 7]);
                if (!size || id.charCodeAt(0) === 0) break;
                const body = b.subarray(i + 10, Math.min(end, i + 10 + size));
                if (id[0] === 'T' && body.length) {
                    let text = decode(body.subarray(1), body[0]).replace(/\0+$/, ''), info = '';
                    if (id === 'TXXX') {
                        const cut = text.indexOf('\0');
                        info = cut < 0 ? '' : text.substring(0, cut);
                        text = cut < 0 ? text : text.substring(cut + 1);
                    }
                    out.push([id, info, text]);
                }
                i += 10 + size;
            }
            return out;
        };
        hls.on(Hls.Events.FRAG_PARSING_METADATA, (event, data) => {
            (data.samples || []).forEach(sample => {
                const time = typeof sample.pts === 'number' ? sample.pts : sample.dts;
                if (typeof time === 'number') frames(sample.data).forEach(frame => samples.push({time, frame}));
            });
            samples.sort((x, y) => x.time - y.time);
        });
        const onSeeked = () => { lastTime = video.currentTime; };
        const onUpdate = () => {
            const now = video.currentTime;
            if (now > lastTime && !released)
                samples.forEach(s => { if (s.time > lastTime && s.time <= now) events.id3(s.frame[0], s.frame[1], s.frame[2], Math.round(s.time * 1000)); });
            lastTime = now;
        };
        video.addEventListener('seeked', onSeeked);
        video.addEventListener('timeupdate', onUpdate);
        hls.on(Hls.Events.ERROR, (event, data) => {
            const status = data.response && typeof data.response.code === 'number' ? data.response.code : 0;
            // (an HTTP 4xx is final, as on every engine: hls.js would retry a missing segment for minutes)
            const refused = data.type === Hls.ErrorTypes.NETWORK_ERROR && status >= 400 && status < 500;
            if ((!data.fatal && !refused) || released) return;
            const kind = data.type === Hls.ErrorTypes.MEDIA_ERROR ? 2 : status >= 400 ? 0 : data.type === Hls.ErrorTypes.NETWORK_ERROR ? 1 : 3;
            hls.destroy();
            events.error(kind, 'HLS ' + data.details + (status > 0 ? ' (HTTP ' + status + ')' : ''));
        });
        hls.loadSource(url);
        hls.attachMedia(video);
        return {
            release: () => {
                if (released) return;
                released = true;
                video.removeEventListener('timeupdate', onTime);
                video.removeEventListener('seeked', onTime);
                video.removeEventListener('seeked', onSeeked);
                video.removeEventListener('timeupdate', onUpdate);
                hls.destroy();
            },
            // (kind v: a level, -1 adaptive; a: an audio track, -1 the default; t: subtitles, -1 none)
            select: (kind, index) => {
                if (kind === 'v') hls.currentLevel = index;
                else if (kind === 'a') {
                    if (index >= 0) hls.audioTrack = index;
                    else {
                        const d = (hls.audioTracks || []).findIndex(t => t.default);
                        hls.audioTrack = d < 0 ? 0 : d;
                    }
                } else hls.subtitleTrack = index;
                tracks();
                cues();
            },
        };
    },
});
