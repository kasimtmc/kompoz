package dev.kompoz;

import androidx.annotation.OptIn;
import androidx.media3.common.util.UnstableApi;
import androidx.media3.session.MediaSession;
import androidx.media3.session.MediaSessionService;

// Publishes the media session (KompozMediaSession's latest) to the system: its notification, and
// playback going on in the background. Declared in the app's manifest:
//   <service android:name="dev.kompoz.KompozPlaybackService" android:foregroundServiceType="mediaPlayback"
//            android:exported="true">
//       <intent-filter><action android:name="androidx.media3.session.MediaSessionService" /></intent-filter>
//   </service>
// with the FOREGROUND_SERVICE and FOREGROUND_SERVICE_MEDIA_PLAYBACK permissions.
@OptIn(markerClass = UnstableApi.class)
public class KompozPlaybackService extends MediaSessionService {
    static volatile KompozPlaybackService running;  // (a session started later added to it)

    @Override
    public void onCreate() {
        super.onCreate();
        running = this;
        MediaSession session = KompozMediaSession.current;
        if (session != null) addSession(session);
    }

    @Override
    public void onDestroy() {
        if (running == this) running = null;
        super.onDestroy();
    }

    @Override
    public MediaSession onGetSession(MediaSession.ControllerInfo controllerInfo) {
        return KompozMediaSession.current;
    }
}
