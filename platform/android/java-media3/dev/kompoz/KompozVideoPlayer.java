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
import androidx.media3.common.PlaybackException;
import androidx.media3.common.PlaybackParameters;
import androidx.media3.common.Player;
import androidx.media3.common.Tracks;
import androidx.media3.common.VideoSize;
import androidx.media3.common.util.UnstableApi;
import androidx.media3.database.StandaloneDatabaseProvider;
import androidx.media3.datasource.DefaultDataSource;
import androidx.media3.datasource.cache.CacheDataSource;
import androidx.media3.datasource.cache.LeastRecentlyUsedCacheEvictor;
import androidx.media3.datasource.cache.SimpleCache;
import androidx.media3.exoplayer.DefaultRenderersFactory;
import androidx.media3.exoplayer.ExoPlayer;
import androidx.media3.exoplayer.source.DefaultMediaSourceFactory;

import java.io.File;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.nio.FloatBuffer;

/**
 * The video player's engine on Android (videoplayer.hpp, android_video.cpp): Media3's ExoPlayer, as
 * ComposeMediaPlayer plays on Android. Its pictures are decoded into a SurfaceTexture and drawn, on
 * a thread of their own, into an RGBA texture the surface's size (OpenGL ES: the driver converts
 * whatever the decoder gives, its YUV layouts and compressed tiles, with the video's colors), read
 * back and handed to native code; the rest is on the UI thread (native Kompoz's), its calls and the
 * player's events alike. Its sources are in a folder of their own (platform/android/java-media3):
 * an app that plays videos adds it and Media3's libraries (exoplayer, datasource, database) to its
 * build; without them Kompoz has no player there.
 */
@OptIn(markerClass = UnstableApi.class)
final class KompozVideoPlayer {
    private static final int CODEC = 0, NETWORK = 1, SOURCE = 2, UNKNOWN = 3;  // VideoPlayerError's kinds

    private final long engine;
    private final Context context;
    private final boolean manageFocus;
    private final boolean cacheEnabled;
    private final long cacheBytes;
    private final Handler main = new Handler(Looper.getMainLooper());
    private ExoPlayer player;
    private final HandlerThread framesThread;
    private final Handler frameHandler;
    private final Frames frames = new Frames();
    private volatile boolean alive = true;
    // The picture's size as decoded, and the largest the surface asked for (0: as it is), px: read by the frames' thread.
    private volatile int videoWidth, videoHeight, askedWidth, askedHeight;
    private boolean opened;       // ready once since it was opened (told as opened)
    private boolean seeking;      // a seek not shown yet
    private boolean buffering;    // told as held up
    private boolean hasVideo;
    private boolean lockedWhilePlaying;  // paused as the screen was locked: played again as it is unlocked
    private BroadcastReceiver screen;

    KompozVideoPlayer(KompozActivity activity, long engine, int interruptionMode, boolean cacheEnabled, long cacheBytes) {
        this.engine = engine;
        this.context = activity.getApplicationContext();
        this.manageFocus = interruptionMode == 0;  // InterruptionMode.DoNotMix (as the library: the others leave the focus to others)
        this.cacheEnabled = cacheEnabled;
        this.cacheBytes = cacheBytes;
        framesThread = new HandlerThread("kompoz-video-frames");
        framesThread.start();
        frameHandler = new Handler(framesThread.getLooper());
        build();
        frameHandler.post(frames::start);
        watchTheScreen();
    }

    // As the library builds it: a decoder fallback, the movie's audio attributes (the focus taken
    // with DoNotMix, then paused as headphones come out and the CPU kept awake while it plays), the
    // network's media through the cache when asked for.
    private void build() {
        DefaultRenderersFactory renderers = new DefaultRenderersFactory(context);
        renderers.setExtensionRendererMode(DefaultRenderersFactory.EXTENSION_RENDERER_MODE_PREFER);
        renderers.setEnableDecoderFallback(true);
        AudioAttributes attributes = new AudioAttributes.Builder().setUsage(C.USAGE_MEDIA).setContentType(C.AUDIO_CONTENT_TYPE_MOVIE).build();
        ExoPlayer.Builder builder = new ExoPlayer.Builder(context)
                                        .setRenderersFactory(renderers)
                                        .setHandleAudioBecomingNoisy(manageFocus)
                                        .setWakeMode(manageFocus ? C.WAKE_MODE_LOCAL : C.WAKE_MODE_NONE)
                                        .setAudioAttributes(attributes, manageFocus)
                                        .setPauseAtEndOfMediaItems(false)
                                        .setReleaseTimeoutMs(2000)
                                        .setLooper(Looper.getMainLooper());
        if (cacheEnabled) {
            CacheDataSource.Factory cached = new CacheDataSource.Factory()
                                                 .setCache(Cache.get(context, cacheBytes))
                                                 .setUpstreamDataSourceFactory(new DefaultDataSource.Factory(context))
                                                 .setFlags(CacheDataSource.FLAG_IGNORE_CACHE_ON_ERROR);
            builder.setMediaSourceFactory(new DefaultMediaSourceFactory(cached));
        }
        player = builder.build();
        player.addListener(listener);
    }

    // ---- From native code (the UI thread) ----------------------------------------------------

    /** A URI (file://, content://, http(s)://, asset:///...) or a path. */
    void open(String uri) {
        if (player == null) return;
        player.stop();
        player.clearMediaItems();
        opened = false;
        seeking = false;
        buffering = false;
        hasVideo = false;
        videoWidth = videoHeight = 0;
        Uri parsed = uri.contains("://") || uri.startsWith("content:") ? Uri.parse(uri) : Uri.fromFile(new File(uri));
        player.setMediaItem(MediaItem.fromUri(parsed));
        player.setPlayWhenReady(false);
        player.prepare();
    }

    void play() {
        if (player == null) return;
        if (player.getPlaybackState() == Player.STATE_IDLE) player.prepare();
        player.play();
        startTicks();
    }

    void pause() {
        if (player != null) player.pause();
    }

    void close() {
        if (player == null) return;
        player.stop();
        player.clearMediaItems();
        opened = seeking = buffering = false;
    }

    void seek(long ms) {
        if (player == null) return;
        seeking = true;
        player.seekTo(Math.max(0, ms));
        // (where nothing has to be decoded again, a sound's: shown once it is ready)
        main.post(this::seekShown);
    }

    void setVolume(float volume) {
        if (player != null) player.setVolume(volume);
    }

    /** The speed, the sound's pitch kept. */
    void setRate(float rate) {
        if (player != null) player.setPlaybackParameters(new PlaybackParameters(rate));
    }

    long position() {
        return player != null ? player.getCurrentPosition() : 0;
    }

    /** The frames' largest size, px (the picture's shape kept by the caller; 0: as decoded). */
    void setOutputSize(int width, int height) {
        askedWidth = width;
        askedHeight = height;
    }

    void clearCache() {
        if (cacheEnabled) Cache.clear(context, cacheBytes);
    }

    /** Gone (before native code lets its engine go): no call to it from here on. */
    void destroy() {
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
        // (the frames' thread done with what it was drawing before the engine goes, its GL let go)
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
            if (alive) nativeFrame(engine, pixels, width, height);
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

    // ---- What the player says ----------------------------------------------------------------

    private final Player.Listener listener = new Player.Listener() {
        @Override
        public void onPlaybackStateChanged(int state) {
            if (!alive) return;
            switch (state) {
                case Player.STATE_READY:
                    if (!opened) {
                        opened = true;
                        info();
                    }
                    if (buffering) {
                        buffering = false;
                        nativeBuffering(engine, false);
                    }
                    seekShown();
                    break;
                case Player.STATE_BUFFERING:
                    if (opened && !seeking && !buffering) {
                        buffering = true;
                        nativeBuffering(engine, true);
                    }
                    break;
                case Player.STATE_ENDED:
                    if (buffering) {
                        buffering = false;
                        nativeBuffering(engine, false);
                    }
                    seekShown();
                    nativeEnded(engine);
                    break;
                default:
                    break;
            }
        }

        // Played or paused by the player itself (the focus lost or back, headphones out): told; the
        // app's own calls aren't.
        @Override
        public void onPlayWhenReadyChanged(boolean playWhenReady, int reason) {
            if (!alive) return;
            if (playWhenReady) startTicks();
            if (reason == Player.PLAY_WHEN_READY_CHANGE_REASON_AUDIO_FOCUS_LOSS
                || reason == Player.PLAY_WHEN_READY_CHANGE_REASON_AUDIO_BECOMING_NOISY
                || reason == Player.PLAY_WHEN_READY_CHANGE_REASON_REMOTE)
                nativePlaying(engine, playWhenReady);
        }

        @Override
        public void onVideoSizeChanged(VideoSize size) {
            if (!alive || size.width <= 0 || size.height <= 0) return;
            videoWidth = size.width;
            videoHeight = size.height;
            if (opened) info();
        }

        @Override
        public void onTracksChanged(Tracks tracks) {
            if (!alive) return;
            hasVideo = tracks.isTypeSelected(C.TRACK_TYPE_VIDEO);
            for (Tracks.Group group : tracks.getGroups()) {
                if (group.getType() != C.TRACK_TYPE_VIDEO) continue;
                for (int i = 0; i < group.length; i++) {
                    if (!group.isTrackSelected(i)) continue;
                    Format format = group.getTrackFormat(i);
                    // (its size before the decoder says it: the first frames drawn at it)
                    if (format.width > 0 && format.height > 0 && videoWidth == 0) {
                        videoWidth = format.width;
                        videoHeight = format.height;
                    }
                }
            }
            if (opened) info();
        }

        // A seek's picture shown.
        @Override
        public void onRenderedFirstFrame() {
            if (alive && seeking && player != null && player.getPlaybackState() != Player.STATE_BUFFERING) {
                seeking = false;
                nativeSeeked(engine);
            }
        }

        @Override
        public void onPlayerError(PlaybackException error) {
            if (!alive) return;
            seeking = false;
            String message = error.getMessage() != null ? error.getMessage() : "unknown";
            switch (error.errorCode) {
                case PlaybackException.ERROR_CODE_DECODER_INIT_FAILED:
                case PlaybackException.ERROR_CODE_DECODER_QUERY_FAILED:
                case PlaybackException.ERROR_CODE_DECODING_FAILED:
                case PlaybackException.ERROR_CODE_DECODING_FORMAT_EXCEEDS_CAPABILITIES:
                case PlaybackException.ERROR_CODE_DECODING_FORMAT_UNSUPPORTED:
                case PlaybackException.ERROR_CODE_PARSING_CONTAINER_MALFORMED:
                case PlaybackException.ERROR_CODE_PARSING_CONTAINER_UNSUPPORTED:
                case PlaybackException.ERROR_CODE_PARSING_MANIFEST_MALFORMED:
                case PlaybackException.ERROR_CODE_PARSING_MANIFEST_UNSUPPORTED:
                    nativeError(engine, CODEC, "Decoder error: " + message);
                    break;
                case PlaybackException.ERROR_CODE_IO_NETWORK_CONNECTION_FAILED:
                case PlaybackException.ERROR_CODE_IO_NETWORK_CONNECTION_TIMEOUT:
                    nativeError(engine, NETWORK, "Network error: " + message);
                    break;
                case PlaybackException.ERROR_CODE_IO_INVALID_HTTP_CONTENT_TYPE:
                case PlaybackException.ERROR_CODE_IO_BAD_HTTP_STATUS:
                case PlaybackException.ERROR_CODE_IO_FILE_NOT_FOUND:
                case PlaybackException.ERROR_CODE_IO_NO_PERMISSION:
                case PlaybackException.ERROR_CODE_IO_READ_POSITION_OUT_OF_RANGE:
                    nativeError(engine, SOURCE, "Invalid media source: " + message);
                    break;
                default:
                    nativeError(engine, UNKNOWN, "Playback error: " + message);
                    break;
            }
        }
    };

    // A seek done once the player is ready there; with a picture, once it is shown (onRenderedFirstFrame).
    private void seekShown() {
        if (!alive || !seeking || player == null || hasVideo) return;
        int state = player.getPlaybackState();
        if (state == Player.STATE_READY || state == Player.STATE_ENDED) {
            seeking = false;
            nativeSeeked(engine);
        }
    }

    // What is known of it (the library's extractFormatMetadata): the picture's size, the duration,
    // the tracks' rate, bitrate, kind and the sound's channels, the title.
    private void info() {
        if (player == null) return;
        int width = 0, height = 0, channels = 0, sampleRate = 0;
        float frameRate = 0;
        long bitrate = 0;
        String mime = null;
        VideoSize size = player.getVideoSize();
        if (size.width > 0 && size.height > 0) {
            width = Math.round(size.width * (size.pixelWidthHeightRatio > 0 ? size.pixelWidthHeightRatio : 1));
            height = size.height;
        }
        for (Tracks.Group group : player.getCurrentTracks().getGroups()) {
            for (int i = 0; i < group.length; i++) {
                if (!group.isTrackSelected(i)) continue;
                Format format = group.getTrackFormat(i);
                if (group.getType() == C.TRACK_TYPE_VIDEO) {
                    if (format.frameRate > 0) frameRate = format.frameRate;
                    if (format.bitrate > 0) bitrate = format.bitrate;
                    if (format.sampleMimeType != null) mime = format.sampleMimeType;
                    if (width == 0 && format.width > 0 && format.height > 0) {
                        width = Math.round(format.width * (format.pixelWidthHeightRatio > 0 ? format.pixelWidthHeightRatio : 1));
                        height = format.height;
                    }
                } else if (group.getType() == C.TRACK_TYPE_AUDIO) {
                    if (format.channelCount > 0) channels = format.channelCount;
                    if (format.sampleRate > 0) sampleRate = format.sampleRate;
                    if (mime == null && format.sampleMimeType != null) mime = format.sampleMimeType;
                }
            }
        }
        long duration = player.getDuration();
        CharSequence title = player.getMediaMetadata().title;
        nativeInfo(engine, width, height, duration == C.TIME_UNSET ? 0 : duration, frameRate, title != null ? title.toString() : null, mime, bitrate,
                   channels, sampleRate);
    }

    // Ten times a second while it plays: the slider and the times move without frames too, a song's.
    private final Runnable tick = new Runnable() {
        @Override
        public void run() {
            if (!alive || player == null || !player.getPlayWhenReady()) return;
            nativeTick(engine);
            main.postDelayed(this, 100);
        }
    };

    private void startTicks() {
        main.removeCallbacks(tick);
        main.postDelayed(tick, 100);
    }

    // The screen locked while it plays: paused, and played again once it is unlocked (the library's).
    private void watchTheScreen() {
        screen = new BroadcastReceiver() {
            @Override
            public void onReceive(Context c, Intent intent) {
                if (!alive || player == null) return;
                if (Intent.ACTION_SCREEN_OFF.equals(intent.getAction())) {
                    lockedWhilePlaying = player.getPlayWhenReady();
                    if (lockedWhilePlaying) {
                        player.pause();
                        nativePlaying(engine, false);
                    }
                } else if (Intent.ACTION_SCREEN_ON.equals(intent.getAction()) && lockedWhilePlaying) {
                    lockedWhilePlaying = false;
                    main.postDelayed(() -> {
                        if (!alive || player == null) return;
                        player.play();
                        nativePlaying(engine, true);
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
            for (String key : new java.util.ArrayList<>(c.getKeys())) c.removeResource(key);
        }
    }

    private static native void nativeFrame(long engine, ByteBuffer rgba, int width, int height);
    private static native void nativeInfo(long engine, int width, int height, long durationMs, float frameRate, String title, String mimeType,
                                          long bitrate, int channels, int sampleRate);
    private static native void nativeBuffering(long engine, boolean held);
    private static native void nativeSeeked(long engine);
    private static native void nativeEnded(long engine);
    private static native void nativePlaying(long engine, boolean playing);
    private static native void nativeError(long engine, int kind, String message);
    private static native void nativeTick(long engine);
}
