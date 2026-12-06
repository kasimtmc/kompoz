package dev.kompoz;

import android.content.Context;
import android.net.Uri;
import android.os.Handler;
import android.os.Looper;

import androidx.annotation.OptIn;
import androidx.media3.common.MimeTypes;
import androidx.media3.common.util.UnstableApi;
import androidx.media3.database.StandaloneDatabaseProvider;
import androidx.media3.datasource.DataSource;
import androidx.media3.datasource.DefaultHttpDataSource;
import androidx.media3.datasource.ResolvingDataSource;
import androidx.media3.datasource.cache.CacheDataSource;
import androidx.media3.datasource.cache.NoOpCacheEvictor;
import androidx.media3.datasource.cache.SimpleCache;
import androidx.media3.exoplayer.offline.Download;
import androidx.media3.exoplayer.offline.DownloadCursor;
import androidx.media3.exoplayer.offline.DownloadManager;
import androidx.media3.exoplayer.offline.DownloadRequest;
import androidx.media3.exoplayer.scheduler.Requirements;

import java.io.File;
import java.util.ArrayList;
import java.util.HashMap;
import java.util.List;
import java.util.Map;
import java.util.concurrent.ConcurrentHashMap;
import java.util.concurrent.Executors;
import java.util.regex.Pattern;

// MediaDownloads on Android (as Nucleus's): Media3's DownloadManager into a cache of its own that
// nothing evicts, HLS, DASH and Smooth Streaming downloaded whole by their modules' downloaders. The
// players read through that cache (readThrough), so a stored URI plays from the device. Everything
// runs on the main thread, which hears the manager; the list goes to Kompoz with nativeDownloads,
// the running downloads' bytes polled four times a second.
@OptIn(markerClass = UnstableApi.class)
final class KompozMediaDownloads {
    private static final long POLL_MS = 250;
    private static final Pattern SMOOTH = Pattern.compile(".*\\.isml?(/manifest(\\(.+\\))?)?");
    private static final Handler main = new Handler(Looper.getMainLooper());
    // The headers of each download, by the origin its requests go to (its segments' too).
    private static final Map<String, Map<String, String>> headersByOrigin = new ConcurrentHashMap<>();
    private static Context context;
    private static StandaloneDatabaseProvider database;
    private static SimpleCache cache;
    private static DownloadManager manager;
    private static boolean polling;

    private KompozMediaDownloads() {}

    private static File directory(Context c) { return new File(c.getFilesDir(), "kompoz_media_downloads"); }

    private static synchronized SimpleCache cache(Context c) {
        if (cache == null) {
            context = c.getApplicationContext();
            database = new StandaloneDatabaseProvider(context);
            cache = new SimpleCache(directory(context), new NoOpCacheEvictor(), database);
        }
        return cache;
    }

    private static void onMain(Runnable r) {
        if (Looper.myLooper() == Looper.getMainLooper()) r.run();
        else main.post(r);
    }

    // The manager, made on the main thread (it lists the downloads of earlier runs as it starts).
    private static DownloadManager manager(Context c) {
        if (manager != null) return manager;
        SimpleCache shared = cache(c);
        DataSource.Factory upstream = new ResolvingDataSource.Factory(new DefaultHttpDataSource.Factory().setAllowCrossProtocolRedirects(true), spec -> {
            Map<String, String> headers = headersByOrigin.get(originOf(spec.uri));
            return headers == null ? spec : spec.withAdditionalHeaders(headers);
        });
        manager = new DownloadManager(context, database, shared, upstream, Executors.newFixedThreadPool(2));
        manager.setRequirements(new Requirements(0));  // (any network, a local server's too: the app decides when)
        manager.resumeDownloads();  // (it starts paused for its DownloadService to resume: there is none here)
        manager.addListener(new DownloadManager.Listener() {
            @Override
            public void onInitialized(DownloadManager m) { publish(); }
            @Override
            public void onDownloadChanged(DownloadManager m, Download d, Exception finalException) { publish(); }
            @Override
            public void onDownloadRemoved(DownloadManager m, Download d) { publish(); }
        });
        return manager;
    }

    // MediaDownloads.downloads' first read: the stored ones listed.
    static void start(KompozActivity activity) {
        Context c = activity.getApplicationContext();
        onMain(() -> {
            manager(c);
            publish();
        });
    }

    static void download(KompozActivity activity, String uri, String[] headers) {
        Context c = activity.getApplicationContext();
        if (headers.length > 1) {
            Map<String, String> map = new HashMap<>();
            for (int i = 0; i + 1 < headers.length; i += 2) map.put(headers[i], headers[i + 1]);
            headersByOrigin.put(originOf(Uri.parse(uri)), map);
        }
        onMain(() -> {
            DownloadManager m = manager(c);
            Download existing = find(m, uri);
            if (existing != null && existing.state != Download.STATE_FAILED && existing.state != Download.STATE_REMOVING) return;
            if (existing != null) m.removeDownload(uri);  // (a failed one starts over)
            m.addDownload(new DownloadRequest.Builder(uri, Uri.parse(uri)).setMimeType(mimeTypeOf(uri)).build());
            publish();
        });
    }

    static void remove(KompozActivity activity, String uri) {
        Context c = activity.getApplicationContext();
        onMain(() -> {
            manager(c).removeDownload(uri);
            publish();
        });
    }

    // A player's sources: read through the downloads (a stored URI's playlists and segments from the
    // device, anything else from `upstream`), never written by playback; `upstream` as it is where
    // nothing was ever downloaded.
    static DataSource.Factory readThrough(Context c, DataSource.Factory upstream) {
        if (cache == null && !directory(c).exists()) return upstream;
        return new CacheDataSource.Factory()
            .setCache(cache(c))
            .setUpstreamDataSourceFactory(upstream)
            .setCacheWriteDataSinkFactory(null)
            .setFlags(CacheDataSource.FLAG_IGNORE_CACHE_ON_ERROR);
    }

    private static Download find(DownloadManager m, String uri) {
        for (Download d : m.getCurrentDownloads())
            if (d.request.id.equals(uri)) return d;
        try {
            return m.getDownloadIndex().getDownload(uri);
        } catch (java.io.IOException e) {
            return null;
        }
    }

    // The list to Kompoz: the index's, the running ones with their fresh bytes.
    private static void publish() {
        DownloadManager m = manager;
        if (m == null) return;
        List<Download> all = new ArrayList<>();
        try (DownloadCursor cursor = m.getDownloadIndex().getDownloads()) {
            while (cursor.moveToNext()) all.add(cursor.getDownload());
        } catch (java.io.IOException e) {
            // (the index unreadable: the running ones only)
        }
        for (Download d : m.getCurrentDownloads()) {
            boolean replaced = false;
            for (int i = 0; i < all.size(); ++i) {
                if (all.get(i).request.id.equals(d.request.id)) {
                    all.set(i, d);
                    replaced = true;
                }
            }
            if (!replaced) all.add(d);
        }
        all.removeIf(d -> d.state == Download.STATE_REMOVING);
        int n = all.size();
        String[] uris = new String[n], errors = new String[n];
        int[] states = new int[n];
        long[] bytes = new long[n], totals = new long[n];
        boolean running = false;
        for (int i = 0; i < n; ++i) {
            Download d = all.get(i);
            uris[i] = d.request.id;
            states[i] = d.state == Download.STATE_DOWNLOADING ? 1 : d.state == Download.STATE_COMPLETED ? 2 : d.state == Download.STATE_FAILED ? 3 : 0;
            bytes[i] = d.getBytesDownloaded();
            totals[i] = d.state == Download.STATE_COMPLETED ? d.getBytesDownloaded() : d.contentLength > 0 ? d.contentLength : -1;
            errors[i] = d.state == Download.STATE_FAILED ? "download failed (reason " + d.failureReason + ")" : null;
            running |= states[i] < 2;
        }
        nativeDownloads(uris, states, bytes, totals, errors);
        if (running && !polling) {
            polling = true;
            main.postDelayed(() -> {
                polling = false;
                publish();
            }, POLL_MS);
        }
    }

    private static String mimeTypeOf(String uri) {
        String path = uri.split("#", 2)[0].split("\\?", 2)[0].toLowerCase(java.util.Locale.ROOT);
        if (path.endsWith(".m3u8")) return MimeTypes.APPLICATION_M3U8;
        if (path.endsWith(".mpd")) return MimeTypes.APPLICATION_MPD;
        if (SMOOTH.matcher(path).matches()) return MimeTypes.APPLICATION_SS;
        return null;
    }

    private static String originOf(Uri u) { return u.getScheme() + "://" + u.getEncodedAuthority(); }

    private static native void nativeDownloads(String[] uris, int[] states, long[] bytes, long[] totals, String[] errors);
}
