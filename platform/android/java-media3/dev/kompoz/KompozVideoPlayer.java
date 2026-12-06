package dev.kompoz;

import android.content.BroadcastReceiver;
import android.content.Context;
import android.content.Intent;
import android.content.IntentFilter;
import android.graphics.SurfaceTexture;
import android.net.Uri;
import android.opengl.EGL14;
import android.opengl.EGLConfig;
import android.opengl.EGLContext;
import android.opengl.EGLDisplay;
import android.opengl.EGLSurface;
import android.opengl.GLES11Ext;
import android.opengl.GLES20;
import android.os.Build;
import android.os.Handler;
import android.os.HandlerThread;
import android.os.Looper;
import android.util.Log;
import android.view.Surface;

import androidx.annotation.OptIn;
import androidx.media3.common.AudioAttributes;
import androidx.media3.common.C;
import androidx.media3.common.Format;
import androidx.media3.common.MediaItem;
import androidx.media3.common.Metadata;
import androidx.media3.common.PlaybackException;
import androidx.media3.common.PlaybackParameters;
import androidx.media3.common.Player;
import androidx.media3.common.Timeline;
import androidx.media3.common.TrackSelectionOverride;
import androidx.media3.common.Tracks;
import androidx.media3.common.VideoSize;
import androidx.media3.common.text.Cue;
import androidx.media3.common.text.CueGroup;
import androidx.media3.common.audio.AudioProcessor;
import androidx.media3.common.audio.BaseAudioProcessor;
import androidx.media3.common.util.UnstableApi;
import androidx.media3.database.StandaloneDatabaseProvider;
import androidx.media3.datasource.DataSource;
import androidx.media3.datasource.DefaultDataSource;
import androidx.media3.datasource.DefaultHttpDataSource;
import androidx.media3.datasource.HttpDataSource;
import androidx.media3.datasource.cache.CacheDataSource;
import androidx.media3.datasource.cache.LeastRecentlyUsedCacheEvictor;
import androidx.media3.datasource.cache.SimpleCache;
import androidx.media3.exoplayer.DefaultLoadControl;
import androidx.media3.exoplayer.DefaultRenderersFactory;
import androidx.media3.exoplayer.ExoPlayer;
import androidx.media3.exoplayer.SeekParameters;
import androidx.media3.exoplayer.analytics.AnalyticsListener;
import androidx.media3.exoplayer.audio.AudioSink;
import androidx.media3.exoplayer.audio.DefaultAudioSink;
import androidx.media3.exoplayer.source.DefaultMediaSourceFactory;
import androidx.media3.exoplayer.upstream.DefaultLoadErrorHandlingPolicy;
import androidx.media3.exoplayer.upstream.LoadErrorHandlingPolicy;
import androidx.media3.extractor.metadata.emsg.EventMessage;
import androidx.media3.extractor.metadata.id3.TextInformationFrame;
import androidx.media3.extractor.metadata.id3.UrlLinkFrame;

import java.io.File;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.nio.FloatBuffer;
import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.HashMap;
import java.util.List;
import java.util.Map;

/**
 * One opened source of the video player on Android (media_playback.hpp's PlaybackSession,
 * android_video.cpp): a Media3 ExoPlayer of its own, as Nucleus's AndroidPlaybackSession. Its pictures
 * are decoded into a SurfaceTexture and drawn, on a thread of their own, into an RGBA texture the
 * surface's size (OpenGL ES: the driver converts whatever the decoder gives, its YUV layouts and
 * compressed tiles, with the video's colors), read back and handed to native code; the rest is on the
 * UI thread (native Kompoz's, the main looper), its calls and the player's events alike. Its sources
 * are in a folder of their own (platform/android/java-media3): an app that plays videos adds it and
 * Media3's libraries (exoplayer, datasource, database) to its build; without them Kompoz has no
 * player there.
 */
@OptIn(markerClass = UnstableApi.class)
final class KompozVideoPlayer {
    private static final int SOURCE = 0, NETWORK = 1, CODEC = 2, UNKNOWN = 3;  // SessionErrorKind's
    private static final int AUDIO = 0, VIDEO = 1, TEXT = 2;                    // TrackType's
    // Start as soon as a little is buffered (ExoPlayer waits for 2.5 s by default), as Nucleus.
    private static final int MIN_BUFFER_MS = 15_000, MAX_BUFFER_MS = 50_000, START_BUFFER_MS = 250, REBUFFER_MS = 1_000;

    private final long session;
    private final Context context;
    private final boolean audioOnly;
    private final Handler main = new Handler(Looper.getMainLooper());
    private ExoPlayer player;
    private final HandlerThread framesThread;
    private final Handler frameHandler;
    private final Frames frames;
    private volatile boolean alive = true;
    // The picture's size as decoded, and the largest the surface asked for (0: as it is), px: read by the frames' thread.
    private volatile int videoWidth, videoHeight, askedWidth, askedHeight;
    // Written by the playback thread (the frames handed to the surface) and the main thread, read on the main thread.
    private volatile long renderedFrames, droppedFrames, presentedMs = -1, lastPresentedUs = -1;
    private volatile float frameRate;
    private boolean ready;            // said ready
    private boolean buffering;        // said held up
    private boolean commandedPlaying; // played by a call (a pause by the player itself is said)
    private boolean lockedWhilePlaying;  // paused as the screen was locked: played again as it is unlocked
    private boolean exactSeeks = true;
    private float rate = 1;
    private boolean preservesPitch = true;
    private BroadcastReceiver screen;

    KompozVideoPlayer(KompozActivity activity, long session, long effects, String uri, String[] headers, int interruptionMode, boolean cacheEnabled,
                      long cacheBytes, boolean audioOnly) {
        this.session = session;
        this.context = activity.getApplicationContext();
        this.audioOnly = audioOnly;
        boolean manageFocus = interruptionMode == 0;  // InterruptionMode.DoNotMix (the others leave the focus to others)
        Map<String, String> requestHeaders = new HashMap<>();
        for (int i = 0; i + 1 < headers.length; i += 2) requestHeaders.put(headers[i], headers[i + 1]);
        DefaultRenderersFactory renderers = new EffectsRenderersFactory(context, new Effects(effects));
        renderers.setExtensionRendererMode(DefaultRenderersFactory.EXTENSION_RENDERER_MODE_PREFER);
        renderers.setEnableDecoderFallback(true);
        AudioAttributes attributes = new AudioAttributes.Builder().setUsage(C.USAGE_MEDIA).setContentType(C.AUDIO_CONTENT_TYPE_MOVIE).build();
        // Every HTTP request of the session (the media, playlists, segments) carries the headers; a
        // request the server refused (4xx) isn't tried again: the source's error.
        DataSource.Factory upstream = new DefaultDataSource.Factory(
            context, new DefaultHttpDataSource.Factory().setAllowCrossProtocolRedirects(true).setDefaultRequestProperties(requestHeaders));
        if (cacheEnabled) {
            upstream = new CacheDataSource.Factory()
                           .setCache(Cache.get(context, cacheBytes))
                           .setUpstreamDataSourceFactory(upstream)
                           .setFlags(CacheDataSource.FLAG_IGNORE_CACHE_ON_ERROR);
        }
        upstream = KompozMediaDownloads.readThrough(context, upstream);  // (MediaDownloads' stored copies first)
        player = new ExoPlayer.Builder(context)
                     .setRenderersFactory(renderers)
                     .setHandleAudioBecomingNoisy(manageFocus)
                     .setWakeMode(manageFocus ? C.WAKE_MODE_LOCAL : C.WAKE_MODE_NONE)
                     .setAudioAttributes(attributes, manageFocus)
                     .setPauseAtEndOfMediaItems(false)
                     .setReleaseTimeoutMs(2000)
                     .setLooper(Looper.getMainLooper())
                     .setMediaSourceFactory(new DefaultMediaSourceFactory(upstream).setLoadErrorHandlingPolicy(new NoRetryOnRefusal()))
                     .setLoadControl(new DefaultLoadControl.Builder().setBufferDurationsMs(MIN_BUFFER_MS, MAX_BUFFER_MS, START_BUFFER_MS, REBUFFER_MS).build())
                     .build();
        player.setTrackSelectionParameters(player.getTrackSelectionParameters()
                                               .buildUpon()
                                               // The stream's default audio plays, as on every platform: not the one in
                                               // the phone's languages ExoPlayer would prefer.
                                               .setPreferredAudioLanguages()
                                               // An audio player: the picture never decoded.
                                               .setTrackTypeDisabled(C.TRACK_TYPE_VIDEO, audioOnly)
                                               .build());
        // The frame handed to the surface (the paused position's), and an unknown frame rate learnt from them.
        player.setVideoFrameMetadataListener((presentationTimeUs, releaseTimeNs, format, mediaFormat) -> {
            renderedFrames++;
            presentedMs = (presentationTimeUs + 999) / 1000;
            if (format.frameRate > 0) {
                frameRate = format.frameRate;
            } else {
                long delta = presentationTimeUs - lastPresentedUs;
                if (lastPresentedUs >= 0 && delta >= 1 && delta <= 100_000 && 1_000_000f / delta > frameRate) frameRate = 1_000_000f / delta;
            }
            lastPresentedUs = presentationTimeUs;
        });
        player.addAnalyticsListener(new AnalyticsListener() {
            @Override
            public void onDroppedVideoFrames(EventTime eventTime, int dropped, long elapsedMs) {
                droppedFrames += dropped;
            }
        });
        player.setRepeatMode(Player.REPEAT_MODE_OFF);  // (looping is the common code's)
        player.addListener(listener);
        player.setMediaItem(MediaItem.fromUri(parse(uri)));
        player.setPlayWhenReady(false);
        player.prepare();
        if (audioOnly) {
            framesThread = null;
            frameHandler = null;
            frames = null;
        } else {
            framesThread = new HandlerThread("kompoz-video-frames");
            framesThread.start();
            frameHandler = new Handler(framesThread.getLooper());
            frames = new Frames();
            frameHandler.post(frames::start);
        }
        watchTheScreen();
    }

    private static Uri parse(String uri) {
        return uri.contains("://") || uri.startsWith("content:") ? Uri.parse(uri) : Uri.fromFile(new File(uri));
    }

    // ---- From native code (the UI thread) ----------------------------------------------------

    void play() {
        if (player == null) return;
        commandedPlaying = true;
        if (player.getPlaybackState() == Player.STATE_IDLE) player.prepare();
        player.play();
    }

    void pause() {
        if (player == null) return;
        commandedPlaying = false;
        player.pause();
    }

    void seekTo(long ms) {
        if (player != null) player.seekTo(exactSeeks ? frameAlignedTarget(ms) : ms);
    }

    void setSeekMode(boolean exact) {
        exactSeeks = exact;
        if (player != null) player.setSeekParameters(exact ? SeekParameters.EXACT : SeekParameters.CLOSEST_SYNC);
    }

    // ExoPlayer shows the first frame at or after the seek's position; the contract wants the frame
    // containing it: aimed 1 ms before that frame's start (as Nucleus).
    private long frameAlignedTarget(long ms) {
        float fps = frameRate;
        if (fps <= 0 && player != null && player.getVideoFormat() != null) fps = player.getVideoFormat().frameRate;
        if (fps <= 0) return ms;
        double frame = Math.floor(ms * fps / 1000.0 + 1e-6);
        if (frame <= 0) return 0;
        return Math.max(0, (long) Math.floor(frame * 1000.0 / fps) - 1);
    }

    void setVolume(float volume) {
        if (player != null) player.setVolume(volume);
    }

    void setRate(float value) {
        rate = value;
        applySpeed();
    }

    void setPreservesPitch(boolean preserves) {
        preservesPitch = preserves;
        applySpeed();
    }

    private void applySpeed() {
        if (player != null) player.setPlaybackParameters(new PlaybackParameters(rate, preservesPitch ? 1f : rate));
    }

    void setSkipSilence(boolean skip) {
        if (player != null) player.setSkipSilenceEnabled(skip);
    }

    void setLooping(boolean looping) {
        if (player != null) player.setRepeatMode(looping ? Player.REPEAT_MODE_ONE : Player.REPEAT_MODE_OFF);
    }

    /** The next item, played on without a gap (the session's headers its requests'). */
    void queueNext(String uri) {
        if (player == null) return;
        clearQueued();
        player.addMediaItem(MediaItem.fromUri(parse(uri)));
    }

    void clearNext() {
        if (player != null) clearQueued();
    }

    private void clearQueued() {
        int after = player.getCurrentMediaItemIndex() + 1;
        if (player.getMediaItemCount() > after) player.removeMediaItems(after, player.getMediaItemCount());
    }

    /** A track id is "<group>:<track>" in the player's current tracks. */
    void selectTrack(String id) {
        if (player == null) return;
        String[] parts = id.split(":");
        if (parts.length != 2) return;
        int gi, ti;
        try {
            gi = Integer.parseInt(parts[0]);
            ti = Integer.parseInt(parts[1]);
        } catch (NumberFormatException e) {
            return;
        }
        List<Tracks.Group> groups = player.getCurrentTracks().getGroups();
        if (gi < 0 || gi >= groups.size()) return;
        Tracks.Group group = groups.get(gi);
        if (ti < 0 || ti >= group.length) return;
        player.setTrackSelectionParameters(player.getTrackSelectionParameters()
                                               .buildUpon()
                                               .setTrackTypeDisabled(group.getType(), false)
                                               .setOverrideForType(new TrackSelectionOverride(group.getMediaTrackGroup(), ti))
                                               .build());
    }

    /** The type's choice given back to the player; the subtitles' turned off. */
    void clearTrackSelection(int type) {
        if (player == null) return;
        int c = type == AUDIO ? C.TRACK_TYPE_AUDIO : type == VIDEO ? C.TRACK_TYPE_VIDEO : C.TRACK_TYPE_TEXT;
        player.setTrackSelectionParameters(player.getTrackSelectionParameters()
                                               .buildUpon()
                                               .clearOverridesOfType(c)
                                               .setTrackTypeDisabled(c, type == TEXT || (type == VIDEO && audioOnly))
                                               .build());
        if (type == TEXT && alive) nativeCues(session, new String[0]);
    }

    long position() {
        return player != null ? player.getCurrentPosition() : 0;
    }

    /** A live stream's seekable window ({start, end} ms), or null. */
    long[] seekable() {
        if (player == null || !player.isCurrentMediaItemLive() || !player.isCurrentMediaItemSeekable()) return null;
        Timeline.Window window = player.getCurrentTimeline().getWindow(player.getCurrentMediaItemIndex(), new Timeline.Window());
        long d = window.getDurationMs();
        return d != C.TIME_UNSET && d > 0 ? new long[] {0, d} : null;
    }

    /** The frame shown's start, ms (-1: none yet). */
    long displayedFrame() {
        return presentedMs;
    }

    /** {rendered, dropped, buffered ahead ms}. */
    long[] stats() {
        return new long[] {renderedFrames, droppedFrames, player != null ? player.getTotalBufferedDuration() : 0};
    }

    /** The frames' largest size, px (the picture's shape kept by the caller; 0: as decoded). */
    void setOutputSize(int width, int height) {
        askedWidth = width;
        askedHeight = height;
    }

    static void clearCache(KompozActivity activity, long cacheBytes) {
        Cache.clear(activity.getApplicationContext(), cacheBytes);
    }

    /** Gone (before native code lets its session go): nothing said from here on. */
    void release() {
        alive = false;
        main.removeCallbacksAndMessages(null);
        if (screen != null) {
            try {
                context.unregisterReceiver(screen);
            } catch (RuntimeException ignored) {
            }
            screen = null;
        }
        if (player != null) {
            player.removeListener(listener);
            player.clearVideoSurface();
            player.release();
            player = null;
        }
        if (framesThread == null) return;
        // (the frames' thread done with what it was drawing before the session goes, its GL let go)
        frameHandler.post(frames::stop);
        framesThread.quitSafely();
        try {
            framesThread.join();
        } catch (InterruptedException e) {
            Thread.currentThread().interrupt();
        }
    }

    // ---- The picture -------------------------------------------------------------------------

    private static final String VERTEX = "attribute vec2 position;\n"
                                         + "uniform mat4 transform;\n"
                                         + "varying vec2 uv;\n"
                                         + "void main() {\n"
                                         + "    gl_Position = vec4(position, 0.0, 1.0);\n"
                                         // (the picture's top at the texture's first row: read back top first)
                                         + "    vec2 t = position * 0.5 + 0.5;\n"
                                         + "    uv = (transform * vec4(t.x, 1.0 - t.y, 0.0, 1.0)).xy;\n"
                                         + "}\n";
    private static final String FRAGMENT = "#extension GL_OES_EGL_image_external : require\n"
                                           + "precision mediump float;\n"
                                           + "varying vec2 uv;\n"
                                           + "uniform samplerExternalOES frame;\n"
                                           + "void main() { gl_FragColor = vec4(texture2D(frame, uv).rgb, 1.0); }\n";

    // On the frames' thread: a context of its own (a 1x1 pbuffer), the decoder's SurfaceTexture, a
    // texture the frames' size drawn into and read back.
    private final class Frames implements SurfaceTexture.OnFrameAvailableListener {
        private EGLDisplay display = EGL14.EGL_NO_DISPLAY;
        private EGLContext context = EGL14.EGL_NO_CONTEXT;
        private EGLSurface pbuffer = EGL14.EGL_NO_SURFACE;
        private int external, program, target, framebuffer, targetWidth, targetHeight;
        private SurfaceTexture texture;
        private Surface surface;
        private ByteBuffer pixels;
        private final float[] transform = new float[16];
        private final FloatBuffer quad = ByteBuffer.allocateDirect(8 * 4).order(ByteOrder.nativeOrder()).asFloatBuffer().put(
            new float[] {-1, -1, 1, -1, -1, 1, 1, 1});

        void start() {
            display = EGL14.eglGetDisplay(EGL14.EGL_DEFAULT_DISPLAY);
            int[] version = new int[2];
            if (!EGL14.eglInitialize(display, version, 0, version, 1)) {
                Log.e("kompoz", "video: no EGL display");
                return;
            }
            int[] attributes = {EGL14.EGL_RED_SIZE, 8, EGL14.EGL_GREEN_SIZE, 8, EGL14.EGL_BLUE_SIZE, 8, EGL14.EGL_ALPHA_SIZE, 8,
                                EGL14.EGL_RENDERABLE_TYPE, EGL14.EGL_OPENGL_ES2_BIT, EGL14.EGL_SURFACE_TYPE, EGL14.EGL_PBUFFER_BIT,
                                EGL14.EGL_NONE};
            EGLConfig[] configs = new EGLConfig[1];
            int[] count = new int[1];
            if (!EGL14.eglChooseConfig(display, attributes, 0, configs, 0, 1, count, 0) || count[0] == 0) {
                Log.e("kompoz", "video: no EGL configuration");
                return;
            }
            context = EGL14.eglCreateContext(display, configs[0], EGL14.EGL_NO_CONTEXT, new int[] {EGL14.EGL_CONTEXT_CLIENT_VERSION, 2, EGL14.EGL_NONE}, 0);
            pbuffer = EGL14.eglCreatePbufferSurface(display, configs[0], new int[] {EGL14.EGL_WIDTH, 1, EGL14.EGL_HEIGHT, 1, EGL14.EGL_NONE}, 0);
            if (context == EGL14.EGL_NO_CONTEXT || pbuffer == EGL14.EGL_NO_SURFACE || !EGL14.eglMakeCurrent(display, pbuffer, pbuffer, context)) {
                Log.e("kompoz", "video: no GL context");
                return;
            }
            int[] ids = new int[1];
            GLES20.glGenTextures(1, ids, 0);
            external = ids[0];
            GLES20.glBindTexture(GLES11Ext.GL_TEXTURE_EXTERNAL_OES, external);
            GLES20.glTexParameteri(GLES11Ext.GL_TEXTURE_EXTERNAL_OES, GLES20.GL_TEXTURE_MIN_FILTER, GLES20.GL_LINEAR);
            GLES20.glTexParameteri(GLES11Ext.GL_TEXTURE_EXTERNAL_OES, GLES20.GL_TEXTURE_MAG_FILTER, GLES20.GL_LINEAR);
            GLES20.glTexParameteri(GLES11Ext.GL_TEXTURE_EXTERNAL_OES, GLES20.GL_TEXTURE_WRAP_S, GLES20.GL_CLAMP_TO_EDGE);
            GLES20.glTexParameteri(GLES11Ext.GL_TEXTURE_EXTERNAL_OES, GLES20.GL_TEXTURE_WRAP_T, GLES20.GL_CLAMP_TO_EDGE);
            program = link();
            texture = new SurfaceTexture(external);
            texture.setOnFrameAvailableListener(this, frameHandler);
            surface = new Surface(texture);
            Surface decoded = surface;
            main.post(() -> {
                if (alive && player != null) player.setVideoSurface(decoded);
            });
        }

        @Override
        public void onFrameAvailable(SurfaceTexture t) {
            if (!alive || texture == null) return;
            texture.updateTexImage();
            texture.getTransformMatrix(transform);
            int width = videoWidth, height = videoHeight;
            if (width <= 0 || height <= 0 || program == 0) return;
            // (no bigger than the surface asked: smaller, the GPU scales it up as it is drawn)
            int askedW = askedWidth, askedH = askedHeight;
            if (askedW > 0 && askedH > 0 && askedW < width && askedH < height) {
                width = askedW;
                height = askedH;
            }
            target(width, height);
            GLES20.glBindFramebuffer(GLES20.GL_FRAMEBUFFER, framebuffer);
            GLES20.glViewport(0, 0, width, height);
            GLES20.glUseProgram(program);
            GLES20.glUniformMatrix4fv(GLES20.glGetUniformLocation(program, "transform"), 1, false, transform, 0);
            GLES20.glActiveTexture(GLES20.GL_TEXTURE0);
            GLES20.glBindTexture(GLES11Ext.GL_TEXTURE_EXTERNAL_OES, external);
            GLES20.glUniform1i(GLES20.glGetUniformLocation(program, "frame"), 0);
            int position = GLES20.glGetAttribLocation(program, "position");
            quad.position(0);
            GLES20.glEnableVertexAttribArray(position);
            GLES20.glVertexAttribPointer(position, 2, GLES20.GL_FLOAT, false, 0, quad);
            GLES20.glDrawArrays(GLES20.GL_TRIANGLE_STRIP, 0, 4);
            pixels.position(0);
            GLES20.glReadPixels(0, 0, width, height, GLES20.GL_RGBA, GLES20.GL_UNSIGNED_BYTE, pixels);
            if (alive) nativeFrame(session, pixels, width, height);
        }

        // The texture drawn into, the frames' size.
        private void target(int width, int height) {
            if (target != 0 && width == targetWidth && height == targetHeight) return;
            int[] ids = new int[1];
            if (target == 0) {
                GLES20.glGenTextures(1, ids, 0);
                target = ids[0];
                GLES20.glGenFramebuffers(1, ids, 0);
                framebuffer = ids[0];
            }
            GLES20.glBindTexture(GLES20.GL_TEXTURE_2D, target);
            GLES20.glTexImage2D(GLES20.GL_TEXTURE_2D, 0, GLES20.GL_RGBA, width, height, 0, GLES20.GL_RGBA, GLES20.GL_UNSIGNED_BYTE, null);
            GLES20.glTexParameteri(GLES20.GL_TEXTURE_2D, GLES20.GL_TEXTURE_MIN_FILTER, GLES20.GL_LINEAR);
            GLES20.glTexParameteri(GLES20.GL_TEXTURE_2D, GLES20.GL_TEXTURE_MAG_FILTER, GLES20.GL_LINEAR);
            GLES20.glBindFramebuffer(GLES20.GL_FRAMEBUFFER, framebuffer);
            GLES20.glFramebufferTexture2D(GLES20.GL_FRAMEBUFFER, GLES20.GL_COLOR_ATTACHMENT0, GLES20.GL_TEXTURE_2D, target, 0);
            targetWidth = width;
            targetHeight = height;
            pixels = ByteBuffer.allocateDirect(width * height * 4).order(ByteOrder.nativeOrder());
        }

        private int link() {
            int vertex = shader(GLES20.GL_VERTEX_SHADER, VERTEX), fragment = shader(GLES20.GL_FRAGMENT_SHADER, FRAGMENT);
            int p = GLES20.glCreateProgram();
            GLES20.glAttachShader(p, vertex);
            GLES20.glAttachShader(p, fragment);
            GLES20.glLinkProgram(p);
            int[] linked = new int[1];
            GLES20.glGetProgramiv(p, GLES20.GL_LINK_STATUS, linked, 0);
            GLES20.glDeleteShader(vertex);
            GLES20.glDeleteShader(fragment);
            if (linked[0] == 0) {
                Log.e("kompoz", "video: " + GLES20.glGetProgramInfoLog(p));
                GLES20.glDeleteProgram(p);
                return 0;
            }
            return p;
        }

        private int shader(int type, String source) {
            int s = GLES20.glCreateShader(type);
            GLES20.glShaderSource(s, source);
            GLES20.glCompileShader(s);
            return s;
        }

        void stop() {
            if (texture != null) {
                texture.setOnFrameAvailableListener(null);
                texture.release();
                texture = null;
            }
            if (surface != null) {
                surface.release();
                surface = null;
            }
            if (display == EGL14.EGL_NO_DISPLAY) return;
            if (context != EGL14.EGL_NO_CONTEXT) {
                int[] ids = {external, target};
                GLES20.glDeleteTextures(2, ids, 0);
                if (framebuffer != 0) GLES20.glDeleteFramebuffers(1, new int[] {framebuffer}, 0);
                if (program != 0) GLES20.glDeleteProgram(program);
                EGL14.eglMakeCurrent(display, EGL14.EGL_NO_SURFACE, EGL14.EGL_NO_SURFACE, EGL14.EGL_NO_CONTEXT);
                EGL14.eglDestroyContext(display, context);
            }
            if (pbuffer != EGL14.EGL_NO_SURFACE) EGL14.eglDestroySurface(display, pbuffer);
            EGL14.eglReleaseThread();
            display = EGL14.EGL_NO_DISPLAY;
        }
    }

    // ---- What the player says (Nucleus's SessionListener) --------------------------------------

    private final Player.Listener listener = new Player.Listener() {
        @Override
        public void onPlaybackStateChanged(int state) {
            if (!alive || player == null) return;
            switch (state) {
                case Player.STATE_READY:
                    if (!ready) {
                        ready = true;
                        info(false);
                        tracks();
                    } else if (buffering) {
                        buffering = false;
                        nativeBuffering(session, false);
                    }
                    break;
                case Player.STATE_BUFFERING:
                    if (ready && !buffering) {
                        buffering = true;
                        nativeBuffering(session, true);
                    }
                    break;
                case Player.STATE_ENDED:
                    if (buffering) {
                        buffering = false;
                        nativeBuffering(session, false);
                    }
                    nativeEnded(session);
                    break;
                default:
                    break;
            }
        }

        // Only the player's own pauses (the sound's focus lost, headphones out): ours are calls.
        @Override
        public void onPlayWhenReadyChanged(boolean playWhenReady, int reason) {
            if (!alive || playWhenReady || !commandedPlaying) return;
            if (reason == Player.PLAY_WHEN_READY_CHANGE_REASON_USER_REQUEST || reason == Player.PLAY_WHEN_READY_CHANGE_REASON_END_OF_MEDIA_ITEM) return;
            commandedPlaying = false;
            nativePausedByEngine(session);
        }

        @Override
        public void onPositionDiscontinuity(Player.PositionInfo oldPosition, Player.PositionInfo newPosition, int reason) {
            if (!alive || player == null) return;
            if (reason == Player.DISCONTINUITY_REASON_SEEK || reason == Player.DISCONTINUITY_REASON_SEEK_ADJUSTMENT) {
                nativeSeekCompleted(session, newPosition.positionMs);
            } else if (reason == Player.DISCONTINUITY_REASON_AUTO_TRANSITION) {
                if (newPosition.mediaItemIndex == oldPosition.mediaItemIndex) {
                    nativeLooped(session);  // (REPEAT_MODE_ONE wrapped, without a gap)
                } else {
                    // The queued item started, without a gap: the one played dropped from the list.
                    presentedMs = -1;
                    lastPresentedUs = -1;
                    frameRate = 0;
                    info(true);
                    main.post(() -> {
                        if (alive && player != null && player.getCurrentMediaItemIndex() > 0) player.removeMediaItems(0, player.getCurrentMediaItemIndex());
                    });
                }
            }
        }

        // A DASH EventStream event, or an ID3 text frame (HLS's timed ID3): said at its time.
        @Override
        public void onMetadata(Metadata metadata) {
            if (!alive || player == null) return;
            long now = player.getCurrentPosition();
            for (int i = 0; i < metadata.length(); i++) {
                Metadata.Entry entry = metadata.get(i);
                if (entry instanceof EventMessage) {
                    EventMessage e = (EventMessage) entry;
                    nativeTimedMetadata(session, e.schemeIdUri, e.value, Long.toString(e.id), new String(e.messageData, StandardCharsets.UTF_8), now,
                                        e.durationMs != C.TIME_UNSET ? e.durationMs : 0);
                } else if (entry instanceof TextInformationFrame) {
                    TextInformationFrame f = (TextInformationFrame) entry;
                    StringBuilder values = new StringBuilder();  // (String.join: Android 8)
                    for (String v : f.values) values.append(values.length() > 0 ? "\n" : "").append(v);
                    nativeTimedMetadata(session, "id3", f.id, f.description != null ? f.description : "", values.toString(), now, 0);
                } else if (entry instanceof UrlLinkFrame) {
                    UrlLinkFrame f = (UrlLinkFrame) entry;
                    nativeTimedMetadata(session, "id3", f.id, f.description != null ? f.description : "", f.url, now, 0);
                }
            }
        }

        @Override
        public void onVideoSizeChanged(VideoSize size) {
            if (!alive || size.width <= 0 || size.height <= 0) return;
            videoWidth = size.width;
            videoHeight = size.height;
            if (!ready) return;
            tracks();
            nativeVideoSize(session, displayedWidth(size), displayedHeight(size));
        }

        @Override
        public void onTracksChanged(Tracks t) {
            if (!alive) return;
            for (Tracks.Group group : t.getGroups()) {
                if (group.getType() != C.TRACK_TYPE_VIDEO) continue;
                for (int i = 0; i < group.length; i++) {
                    Format format = group.getTrackFormat(i);
                    // (its size before the decoder says it: the first frames drawn at it)
                    if (group.isTrackSelected(i) && format.width > 0 && format.height > 0 && videoWidth == 0) {
                        videoWidth = format.width;
                        videoHeight = format.height;
                    }
                }
            }
            if (ready) tracks();
        }

        @Override
        public void onCues(CueGroup cueGroup) {
            if (!alive) return;
            List<String> texts = new ArrayList<>();
            for (Cue cue : cueGroup.cues) {
                if (cue.text != null && cue.text.toString().trim().length() > 0) texts.add(cue.text.toString());
            }
            nativeCues(session, texts.toArray(new String[0]));
        }

        @Override
        public void onPlayerError(PlaybackException error) {
            if (!alive) return;
            nativeError(session, classify(error), error.getErrorCodeName() + ": " + error.getMessage());
        }
    };

    private static int classify(PlaybackException e) {
        switch (e.errorCode) {
            case PlaybackException.ERROR_CODE_IO_FILE_NOT_FOUND:
            case PlaybackException.ERROR_CODE_IO_NO_PERMISSION:
            case PlaybackException.ERROR_CODE_IO_BAD_HTTP_STATUS:
            case PlaybackException.ERROR_CODE_IO_INVALID_HTTP_CONTENT_TYPE:
            case PlaybackException.ERROR_CODE_IO_READ_POSITION_OUT_OF_RANGE:
            case PlaybackException.ERROR_CODE_PARSING_CONTAINER_MALFORMED:
            case PlaybackException.ERROR_CODE_PARSING_CONTAINER_UNSUPPORTED:
            case PlaybackException.ERROR_CODE_PARSING_MANIFEST_MALFORMED:
            case PlaybackException.ERROR_CODE_PARSING_MANIFEST_UNSUPPORTED:
                return SOURCE;
            case PlaybackException.ERROR_CODE_IO_NETWORK_CONNECTION_FAILED:
            case PlaybackException.ERROR_CODE_IO_NETWORK_CONNECTION_TIMEOUT:
            case PlaybackException.ERROR_CODE_IO_CLEARTEXT_NOT_PERMITTED:
                return NETWORK;
            case PlaybackException.ERROR_CODE_DECODER_INIT_FAILED:
            case PlaybackException.ERROR_CODE_DECODER_QUERY_FAILED:
            case PlaybackException.ERROR_CODE_DECODING_FAILED:
            case PlaybackException.ERROR_CODE_DECODING_FORMAT_EXCEEDS_CAPABILITIES:
            case PlaybackException.ERROR_CODE_DECODING_FORMAT_UNSUPPORTED:
                return CODEC;
            default:
                return UNKNOWN;
        }
    }

    // What the media turned out to be (Nucleus's info): the picture's size as shown, the duration
    // (none for a live stream), the tracks' rate, bitrate, kind and the sound's channels, the title.
    private void info(boolean transition) {
        if (player == null) return;
        int width = 0, height = 0, channels = 0, sampleRate = 0;
        float rate = 0;
        long bitrate = 0;
        String mime = null;
        boolean hasVideo = false, hasAudio = false;
        for (Tracks.Group group : player.getCurrentTracks().getGroups()) {
            for (int i = 0; i < group.length; i++) {
                Format f = group.getTrackFormat(i);
                if (group.getType() == C.TRACK_TYPE_VIDEO) {
                    hasVideo = true;
                    if (width <= 0 && f.width > 0) width = f.width;
                    if (height <= 0 && f.height > 0) height = f.height;
                    if (f.frameRate > 0) rate = f.frameRate;
                    if (f.bitrate > 0) bitrate = f.bitrate;
                    if (mime == null) mime = f.containerMimeType != null ? f.containerMimeType : f.sampleMimeType;
                } else if (group.getType() == C.TRACK_TYPE_AUDIO) {
                    hasAudio = true;
                    if (f.channelCount > 0) channels = f.channelCount;
                    if (f.sampleRate > 0) sampleRate = f.sampleRate;
                    if (mime == null) mime = f.containerMimeType != null ? f.containerMimeType : f.sampleMimeType;
                }
            }
        }
        // (ExoPlayer's video size is the one shown; a track's format the one stored)
        VideoSize size = player.getVideoSize();
        if (size.width > 0 && size.height > 0) {
            width = displayedWidth(size);
            height = displayedHeight(size);
        } else if (player.getVideoFormat() != null && player.getVideoFormat().rotationDegrees % 180 != 0) {
            int w = width;
            width = height;
            height = w;
        }
        if (audioOnly) hasVideo = false;  // (the picture never decoded: not media it plays)
        if (!hasVideo) width = height = 0;
        long duration = player.getDuration();
        if (duration == C.TIME_UNSET || duration <= 0 || player.isCurrentMediaItemLive()) duration = 0;
        CharSequence title = player.getMediaMetadata().title;
        String t = title != null ? title.toString() : null;
        if (transition) nativeItemTransition(session, width, height, duration, hasAudio, rate, t, mime, bitrate, channels, sampleRate);
        else nativeReady(session, width, height, duration, hasAudio, rate, t, mime, bitrate, channels, sampleRate);
    }

    // The tracks the common code knows: audio, video, text, the supported ones. An adaptive video group
    // selects all its variants: the selected one is the variant on screen.
    private void tracks() {
        if (player == null) return;
        List<String> ids = new ArrayList<>(), labels = new ArrayList<>(), languages = new ArrayList<>();
        List<int[]> numbers = new ArrayList<>();
        Format playing = player.getVideoFormat();
        List<Tracks.Group> groups = player.getCurrentTracks().getGroups();
        for (int gi = 0; gi < groups.size(); gi++) {
            Tracks.Group group = groups.get(gi);
            int type = group.getType() == C.TRACK_TYPE_AUDIO ? AUDIO : group.getType() == C.TRACK_TYPE_VIDEO ? VIDEO
                       : group.getType() == C.TRACK_TYPE_TEXT                                       ? TEXT
                                                                                                    : -1;
            if (type < 0) continue;
            for (int ti = 0; ti < group.length; ti++) {
                if (!group.isTrackSupported(ti)) continue;
                Format f = group.getTrackFormat(ti);
                boolean selected = group.isTrackSelected(ti)
                                   && (type != VIDEO || playing == null || (f.width == playing.width && f.height == playing.height));
                ids.add(gi + ":" + ti);
                labels.add(f.label);
                languages.add(f.language);
                numbers.add(new int[] {type, Math.max(0, f.width), Math.max(0, f.height), f.bitrate > 0 ? f.bitrate : Math.max(0, f.peakBitrate),
                                       selected ? 1 : 0});
            }
        }
        int[] flat = new int[numbers.size() * 5];
        for (int i = 0; i < numbers.size(); i++) System.arraycopy(numbers.get(i), 0, flat, i * 5, 5);
        nativeTracks(session, ids.toArray(new String[0]), labels.toArray(new String[0]), languages.toArray(new String[0]), flat);
    }

    @SuppressWarnings("deprecation")  // (unappliedRotationDegrees: where ExoPlayer says it didn't turn it)
    private static int displayedWidth(VideoSize v) {
        return v.unappliedRotationDegrees % 180 != 0 ? v.height : v.width;
    }

    @SuppressWarnings("deprecation")
    private static int displayedHeight(VideoSize v) {
        return v.unappliedRotationDegrees % 180 != 0 ? v.width : v.height;
    }

    // The screen locked while it plays: paused, and played again once it is unlocked (ComposeMediaPlayer's;
    // the common code still has it playing, as a moment's wait).
    private void watchTheScreen() {
        screen = new BroadcastReceiver() {
            @Override
            public void onReceive(Context c, Intent intent) {
                if (!alive || player == null) return;
                if (Intent.ACTION_SCREEN_OFF.equals(intent.getAction())) {
                    lockedWhilePlaying = player.getPlayWhenReady();
                    if (lockedWhilePlaying) player.pause();
                } else if (Intent.ACTION_SCREEN_ON.equals(intent.getAction()) && lockedWhilePlaying) {
                    lockedWhilePlaying = false;
                    main.postDelayed(() -> {
                        if (alive && player != null && commandedPlaying) player.play();
                    }, 200);
                }
            }
        };
        IntentFilter filter = new IntentFilter();
        filter.addAction(Intent.ACTION_SCREEN_OFF);
        filter.addAction(Intent.ACTION_SCREEN_ON);
        if (Build.VERSION.SDK_INT >= 33) context.registerReceiver(screen, filter, Context.RECEIVER_NOT_EXPORTED);
        else context.registerReceiver(screen, filter);
    }

    // The audio effects (the loudness and the equalizer) in ExoPlayer's audio chain, processed by
    // native code (platform/common/audio_effects.hpp: the same processing as every platform's, the
    // output's level measured after it); 16-bit or float PCM, interleaved. Not the platform's
    // Equalizer, which imposes the device's bands and runs past any measurement (Nucleus's).
    private static final class Effects extends BaseAudioProcessor {
        private final long effects;

        Effects(long effects) {
            this.effects = effects;
        }

        @Override
        protected AudioFormat onConfigure(AudioFormat input) throws UnhandledAudioFormatException {
            if (input.encoding != C.ENCODING_PCM_16BIT && input.encoding != C.ENCODING_PCM_FLOAT) throw new UnhandledAudioFormatException(input);
            return input;
        }

        private ByteBuffer scratch;  // (the input taken first: the pipeline can hand this processor its own output buffer)

        @Override
        public void queueInput(ByteBuffer input) {
            int size = input.remaining();
            if (scratch == null || scratch.capacity() < size) scratch = ByteBuffer.allocateDirect(size).order(ByteOrder.nativeOrder());
            scratch.clear();
            scratch.put(input);
            scratch.flip();
            nativeEffects(effects, scratch, size, inputAudioFormat.encoding == C.ENCODING_PCM_FLOAT, inputAudioFormat.channelCount,
                          inputAudioFormat.sampleRate);
            ByteBuffer out = replaceOutputBuffer(size).order(ByteOrder.nativeOrder());
            out.put(scratch);
            out.flip();
        }

        @Override
        protected void onFlush() {
            nativeEffectsReset(effects);
        }
    }

    /** ExoPlayer's renderers, its audio sink's chain with the effects in it. */
    private static final class EffectsRenderersFactory extends DefaultRenderersFactory {
        private final Effects effects;

        EffectsRenderersFactory(Context context, Effects effects) {
            super(context);
            this.effects = effects;
        }

        @Override
        protected AudioSink buildAudioSink(Context context, boolean enableFloatOutput, boolean enableAudioTrackPlaybackParams) {
            return new DefaultAudioSink.Builder(context)
                .setEnableFloatOutput(enableFloatOutput)
                .setEnableAudioTrackPlaybackParams(enableAudioTrackPlaybackParams)
                .setAudioProcessors(new AudioProcessor[] {effects})
                .build();
        }
    }

    // The default policy, but an HTTP 4xx answer is final instead of being tried again (Nucleus's).
    private static final class NoRetryOnRefusal extends DefaultLoadErrorHandlingPolicy {
        @Override
        public long getRetryDelayMsFor(LoadErrorHandlingPolicy.LoadErrorInfo info) {
            if (info.exception instanceof HttpDataSource.InvalidResponseCodeException) {
                int code = ((HttpDataSource.InvalidResponseCodeException) info.exception).responseCode;
                if (code >= 400 && code <= 499) return C.TIME_UNSET;
            }
            return super.getRetryDelayMsFor(info);
        }
    }

    // The network's media kept on disk, shared by the players (the library's VideoCache): one
    // cache for a size.
    private static final class Cache {
        private static SimpleCache cache;
        private static long size;

        static synchronized SimpleCache get(Context context, long maxBytes) {
            if (cache != null && size == maxBytes) return cache;
            if (cache != null) cache.release();
            File dir = new File(context.getCacheDir(), "kompoz_video_cache");
            cache = new SimpleCache(dir, new LeastRecentlyUsedCacheEvictor(maxBytes), new StandaloneDatabaseProvider(context));
            size = maxBytes;
            return cache;
        }

        static synchronized void clear(Context context, long maxBytes) {
            SimpleCache c = get(context, maxBytes);
            for (String key : new ArrayList<>(c.getKeys())) c.removeResource(key);
        }
    }

    private static native void nativeFrame(long session, ByteBuffer rgba, int width, int height);
    private static native void nativeReady(long session, int width, int height, long durationMs, boolean hasAudio, float frameRate, String title,
                                           String mimeType, long bitrate, int channels, int sampleRate);
    private static native void nativeItemTransition(long session, int width, int height, long durationMs, boolean hasAudio, float frameRate,
                                                    String title, String mimeType, long bitrate, int channels, int sampleRate);
    private static native void nativeBuffering(long session, boolean held);
    private static native void nativeSeekCompleted(long session, long positionMs);
    private static native void nativeEnded(long session);
    private static native void nativeLooped(long session);
    private static native void nativePausedByEngine(long session);
    private static native void nativeVideoSize(long session, int width, int height);
    private static native void nativeTracks(long session, String[] ids, String[] labels, String[] languages, int[] numbers);
    private static native void nativeCues(long session, String[] cues);
    private static native void nativeTimedMetadata(long session, String scheme, String value, String id, String data, long presentationMs,
                                                   long durationMs);
    private static native void nativeError(long session, int kind, String message);
    private static native void nativeEffects(long effects, ByteBuffer pcm, int bytes, boolean isFloat, int channels, int rate);
    private static native void nativeEffectsReset(long effects);
}
