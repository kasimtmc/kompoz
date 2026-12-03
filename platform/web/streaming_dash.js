// DASH, and Smooth Streaming, on the web (kompoz::media_dash, kompoz::media_smoothstreaming, as
// Nucleus's media-dash and media-smoothstreaming): dash.js over MSE (its Smooth Streaming plugin for
// a <name>.ism/Manifest, where linked). Linked before Kompoz's code (--pre-js), after dash.js:
// registered with the video player's engine (platform/web/video_html.cpp), which gives it the
// session's <video>. What a stream says: as streaming_hls.js's.
(Module.kompozStreaming = Module.kompozStreaming || []).push({
    handles: url => {
        const path = url.split('#')[0].split('?')[0];
        return /\.mpd$/i.test(path) || (/\.ism[lc]?\/manifest$/i.test(path) && !!(globalThis.dashjs && globalThis.dashjs.MssHandler));
    },
    attach: (video, url, headers, events) => {
        const dashjs = globalThis.dashjs;
        if (!dashjs || !dashjs.supportsMediaSource()) {
            events.unsupported();
            return null;
        }
        const player = dashjs.MediaPlayer().create();
        let released = false, failed = false;
        const fail = (kind, message) => {
            if (failed || released) return;
            failed = true;
            setTimeout(() => player.reset(), 0);
            events.error(kind, message);
        };
        // Subtitles loaded, not drawn by the browser (the element isn't in the page): their cues go to
        // Kompoz. Off until one is chosen, as everywhere.
        player.updateSettings({streaming: {text: {defaultEnabled: false}}});
        // The request headers on every request (the manifest, the segments).
        player.addRequestInterceptor(request => {
            request.headers = request.headers || {};
            headers.forEach(([name, value]) => { request.headers[name] = value; });
            return Promise.resolve(request);
        });
        // (an HTTP 4xx is final, as on every engine: dash.js would retry it)
        player.addResponseInterceptor(response => {
            const status = response && response.status;
            if (status >= 400 && status < 500) fail(0, 'HTTP ' + status + ' ' + (response.request && response.request.url));
            return Promise.resolve(response);
        });
        const E = dashjs.MediaPlayer.events;
        const label = t => (t.labels && t.labels.length ? t.labels[0].text || t.labels[0] : '');
        const tracks = () => {
            if (released) return;
            const lines = [];
            try {
                const current = player.getCurrentRepresentationForType('video');
                (player.getRepresentationsByType('video') || []).forEach((r, i) =>
                    lines.push(['v:' + i, r.id || '', '', r.width || 0, r.height || 0, r.bandwidth || 0, current && current.id === r.id ? 1 : 0].join('\t')));
                const audio = player.getCurrentTrackFor('audio');
                (player.getTracksFor('audio') || []).forEach((t, i) =>
                    lines.push(['a:' + i, label(t), t.lang || '', 0, 0, 0, audio && audio.id === t.id && audio.index === t.index ? 1 : 0].join('\t')));
                const text = player.getCurrentTextTrackIndex();
                (player.getTracksFor('text') || []).forEach((t, i) => lines.push(['t:' + i, label(t), t.lang || '', 0, 0, 0, i === text ? 1 : 0].join('\t')));
            } catch (e) {
                return;
            }
            events.tracks(lines.join('\n'));
        };
        const cues = () => {
            if (released) return;
            const texts = [];
            if (player.getCurrentTextTrackIndex() >= 0) {
                for (const tt of video.textTracks) {
                    if (tt.mode === 'disabled' || !tt.activeCues || tt.kind === 'metadata') continue;
                    for (const cue of tt.activeCues) if (cue.text) texts.push(cue.text);
                }
            }
            events.cues(texts);
        };
        [E.STREAM_INITIALIZED, E.QUALITY_CHANGE_RENDERED, E.TRACK_CHANGE_RENDERED, E.TEXT_TRACKS_ADDED].forEach(e => { if (e) player.on(e, tracks); });
        [E.CUE_ENTER, E.CUE_EXIT].forEach(e => { if (e) player.on(e, cues); });
        const onTime = () => cues();
        video.addEventListener('timeupdate', onTime);
        video.addEventListener('seeked', onTime);
        // Timed metadata: dash.js dispatches an EventStream's events by scheme, so each scheme of the
        // manifest gets a handler, called as playback reaches the event.
        const schemes = {};
        const reached = e => {
            if (released) return;
            const ev = e.event || {}, stream = ev.eventStream || {};
            let data = ev.messageData;
            if (data && typeof data !== 'string') {
                try {
                    data = new TextDecoder().decode(data);
                } catch (x) {
                    data = '';
                }
            }
            events.metadata(String(stream.schemeIdUri || e.type || ''), String(stream.value || ev.value || ''), ev.id == null ? '' : String(ev.id),
                            String(data || ''), Math.round((ev.calculatedPresentationTime || 0) * 1000), Math.round((ev.duration || 0) * 1000));
        };
        player.on(E.MANIFEST_LOADED, e => {
            let periods = (e.data && (e.data.Period || e.data.Period_asArray)) || [];
            if (!Array.isArray(periods)) periods = [periods];
            periods.forEach(p => {
                let streams = p.EventStream || p.EventStream_asArray || [];
                if (!Array.isArray(streams)) streams = [streams];
                streams.forEach(s => {
                    if (s.schemeIdUri && !schemes[s.schemeIdUri]) {
                        schemes[s.schemeIdUri] = true;
                        player.on(s.schemeIdUri, reached, null, {mode: E.EVENT_MODE_ON_START || 'eventModeOnStart'});
                    }
                });
            });
        });
        player.on(E.ERROR, e => {
            const code = e && e.error && typeof e.error.code === 'number' ? e.error.code : 0;
            const details = (e && e.error && e.error.message) || String(code);
            // (downloads given up on: manifest 25, content 27, initialization 28, no answer; parsing
            // failed 10, no streams 32, the source; MSE refused the media 35, append 22)
            fail(code === 25 || code === 27 || code === 28 ? 1 : code === 10 || code === 32 ? 0 : code === 35 || code === 22 ? 2 : 3, 'DASH ' + details);
        });
        player.initialize(video, url, false);
        return {
            release: () => {
                if (released) return;
                released = true;
                video.removeEventListener('timeupdate', onTime);
                video.removeEventListener('seeked', onTime);
                player.reset();
            },
            select: (kind, index) => {
                if (kind === 'v') {
                    player.updateSettings({streaming: {abr: {autoSwitchBitrate: {video: index < 0}}}});
                    if (index >= 0) player.setRepresentationForTypeByIndex('video', index, true);
                } else if (kind === 'a') {
                    const all = player.getTracksFor('audio') || [];
                    const t = index >= 0 ? all[index] : all.find(x => (x.roles || []).some(r => (r.value || r) === 'main')) || all[0];
                    if (t) player.setCurrentTrack(t);
                } else {
                    player.enableText(index >= 0);
                    if (index >= 0) player.setTextTrack(index);
                }
                tracks();
                cues();
            },
        };
    },
});
