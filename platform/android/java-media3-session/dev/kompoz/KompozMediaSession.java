package dev.kompoz;

import android.content.ComponentName;
import android.content.Context;
import android.content.Intent;
import android.content.pm.PackageManager;
import android.net.Uri;
import android.os.Handler;
import android.os.Looper;

import androidx.annotation.NonNull;
import androidx.annotation.OptIn;
import androidx.media3.common.C;
import androidx.media3.common.MediaItem;
import androidx.media3.common.MediaMetadata;
import androidx.media3.common.Player;
import androidx.media3.common.SimpleBasePlayer;
import androidx.media3.common.util.UnstableApi;
import androidx.media3.session.MediaSession;

import com.google.common.collect.ImmutableList;
import com.google.common.util.concurrent.Futures;
import com.google.common.util.concurrent.ListenableFuture;

// The system's media controls on Android (as Nucleus's media-session): a Media3 MediaSession (the
// notification, the lock screen, a headset, Android Auto) over a player of its own that shows the
// state Kompoz gives (the item playing as a playlist of at most three: before, it, after, so the
// controls show next and previous only where there is one) and turns the controls' commands into
// Kompoz's. KompozPlaybackService, declared in the app's manifest, publishes it: the notification,
// and playback going on in the background. Everything on the main thread.
@OptIn(markerClass = UnstableApi.class)
final class KompozMediaSession {
    // The session the service publishes: the latest one started.
    static volatile MediaSession current;

    private final Handler main = new Handler(Looper.getMainLooper());
    private final Context context;
    private final long id;
    private SessionPlayer player;
    private MediaSession session;

    private KompozMediaSession(Context context, long id) {
        this.context = context.getApplicationContext();
        this.id = id;
    }

    static KompozMediaSession start(KompozActivity activity, long id) {
        KompozMediaSession s = new KompozMediaSession(activity, id);
        s.main.post(() -> {
            s.player = new SessionPlayer(id);
            s.session = new MediaSession.Builder(s.context, s.player).setId("kompoz-media-session-" + id).build();
            current = s.session;
            KompozPlaybackService service = KompozPlaybackService.running;
            if (service != null) service.addSession(s.session);
            else s.startServiceIfDeclared();
        });
        return s;
    }

    void update(String title, String artist, String artworkUri, boolean playing, long positionMs, long durationMs, boolean hasNext,
                boolean hasPrevious) {
        main.post(() -> {
            if (player != null) player.show(new Shown(title, artist, artworkUri, playing, positionMs, durationMs, hasNext, hasPrevious));
        });
    }

    void release() {
        main.post(() -> {
            if (session != null) {
                if (current == session) current = null;
                session.release();
                session = null;
            }
            if (player != null) player.release();
            player = null;
        });
    }

    private void startServiceIfDeclared() {
        ComponentName service = new ComponentName(context, KompozPlaybackService.class);
        try {
            context.getPackageManager().getServiceInfo(service, PackageManager.GET_META_DATA);
            context.startService(new Intent(context, KompozPlaybackService.class));
        } catch (Exception e) {
            // (not declared: the session without its notification)
        }
    }

    private static final class Shown {
        final String title, artist, artworkUri;
        final boolean playing, hasNext, hasPrevious;
        final long positionMs, durationMs;
        Shown(String title, String artist, String artworkUri, boolean playing, long positionMs, long durationMs, boolean hasNext, boolean hasPrevious) {
            this.title = title;
            this.artist = artist;
            this.artworkUri = artworkUri;
            this.playing = playing;
            this.positionMs = positionMs;
            this.durationMs = durationMs;
            this.hasNext = hasNext;
            this.hasPrevious = hasPrevious;
        }
    }

    // The player Media3 sees.
    private static final class SessionPlayer extends SimpleBasePlayer {
        private final long id;
        private Shown shown;

        SessionPlayer(long id) {
            super(Looper.getMainLooper());
            this.id = id;
        }

        void show(Shown s) {
            shown = s;
            invalidateState();
        }

        private int currentIndex() { return shown != null && shown.hasPrevious ? 1 : 0; }

        @NonNull
        @Override
        protected State getState() {
            State.Builder builder = new State.Builder().setAvailableCommands(new Player.Commands.Builder()
                                                                                  .addAll(COMMAND_PLAY_PAUSE, COMMAND_STOP, COMMAND_SEEK_IN_CURRENT_MEDIA_ITEM,
                                                                                          COMMAND_SEEK_TO_NEXT, COMMAND_SEEK_TO_NEXT_MEDIA_ITEM,
                                                                                          COMMAND_SEEK_TO_PREVIOUS, COMMAND_SEEK_TO_PREVIOUS_MEDIA_ITEM,
                                                                                          COMMAND_SEEK_BACK, COMMAND_SEEK_FORWARD,
                                                                                          COMMAND_GET_CURRENT_MEDIA_ITEM, COMMAND_GET_METADATA,
                                                                                          COMMAND_GET_TIMELINE)
                                                                                  .build());
            Shown s = shown;
            if (s == null) return builder.setPlaybackState(STATE_IDLE).build();
            ImmutableList.Builder<MediaItemData> items = ImmutableList.builder();
            if (s.hasPrevious) items.add(placeholder("previous"));
            MediaMetadata.Builder metadata = new MediaMetadata.Builder().setTitle(s.title).setArtist(s.artist);
            if (s.artworkUri != null) metadata.setArtworkUri(Uri.parse(s.artworkUri));
            items.add(new MediaItemData.Builder("current")
                          .setMediaItem(new MediaItem.Builder().setMediaId("current").build())
                          .setMediaMetadata(metadata.build())
                          .setDurationUs(s.durationMs > 0 ? s.durationMs * 1000 : C.TIME_UNSET)
                          .setIsSeekable(s.durationMs > 0)
                          .build());
            if (s.hasNext) items.add(placeholder("next"));
            return builder.setPlaylist(items.build())
                .setCurrentMediaItemIndex(currentIndex())
                .setPlaybackState(STATE_READY)
                .setPlayWhenReady(s.playing, PLAY_WHEN_READY_CHANGE_REASON_USER_REQUEST)
                .setContentPositionMs(s.positionMs)
                .build();
        }

        private static MediaItemData placeholder(String id) {
            return new MediaItemData.Builder(id).setMediaItem(new MediaItem.Builder().setMediaId(id).build()).build();
        }

        @NonNull
        @Override
        protected ListenableFuture<?> handleSetPlayWhenReady(boolean playWhenReady) {
            nativeCommand(id, playWhenReady ? 0 : 1, 0);
            return Futures.immediateVoidFuture();
        }

        @NonNull
        @Override
        protected ListenableFuture<?> handleStop() {
            nativeCommand(id, 2, 0);
            return Futures.immediateVoidFuture();
        }

        @NonNull
        @Override
        protected ListenableFuture<?> handleSeek(int mediaItemIndex, long positionMs, int seekCommand) {
            int current = currentIndex();
            if (mediaItemIndex > current) nativeCommand(id, 3, 0);
            else if (mediaItemIndex < current || seekCommand == COMMAND_SEEK_TO_PREVIOUS) nativeCommand(id, 4, 0);
            else nativeCommand(id, 5, Math.max(0, positionMs));
            return Futures.immediateVoidFuture();
        }

        @NonNull
        @Override
        protected ListenableFuture<?> handleRelease() {
            return Futures.immediateVoidFuture();
        }
    }

    // Kinds: 0 play, 1 pause, 2 stop, 3 next, 4 previous, 5 seek to (ms).
    private static native void nativeCommand(long id, int kind, long value);
}
