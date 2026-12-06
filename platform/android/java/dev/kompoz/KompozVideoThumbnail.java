package dev.kompoz;

import android.content.Context;
import android.content.res.AssetFileDescriptor;
import android.graphics.Bitmap;
import android.media.MediaExtractor;
import android.media.MediaFormat;
import android.media.MediaMetadataRetriever;
import android.net.Uri;
import android.os.Build;

import java.nio.ByteBuffer;
import java.util.HashMap;
import java.util.Map;

// loadVideoThumbnail on Android (as Nucleus's): MediaMetadataRetriever's frame closest to the middle
// of the frame containing the time (the video track's frame rate from MediaExtractor: the container's
// duration includes the sound's), scaled by it to fit the bound; a time past the end, the last frame's.
// Called on a thread of Kompoz's.
final class KompozVideoThumbnail {
    private KompozVideoThumbnail() {}

    // The frame as its width and height (4 bytes each, big-endian) then its RGBA bytes; null when the
    // media can't be read.
    static byte[] grab(Context context, String uri, String[] headers, long positionMs, int maxSize) {
        Map<String, String> h = new HashMap<>();
        for (int i = 0; i + 1 < headers.length; i += 2) h.put(headers[i], headers[i + 1]);
        MediaMetadataRetriever retriever = new MediaMetadataRetriever();
        AssetFileDescriptor asset = null;
        try {
            if (uri.startsWith("http://") || uri.startsWith("https://")) {
                retriever.setDataSource(uri, h);
            } else if (uri.startsWith("asset:///")) {  // (the APK's: a player's assetUri)
                asset = context.getAssets().openFd(uri.substring("asset:///".length()));
                retriever.setDataSource(asset.getFileDescriptor(), asset.getStartOffset(), asset.getLength());
            } else if (uri.startsWith("/")) {
                retriever.setDataSource(uri);
            } else if (uri.startsWith("file://")) {
                retriever.setDataSource(Uri.parse(uri).getPath());
            } else {
                retriever.setDataSource(context, Uri.parse(uri));
            }
            long timeUs = frameMiddleUs(context, uri, h, Math.max(0, positionMs));
            String duration = retriever.extractMetadata(MediaMetadataRetriever.METADATA_KEY_DURATION);
            if (duration != null) {
                try {
                    timeUs = Math.min(timeUs, Long.parseLong(duration) * 1000 - 1000);
                } catch (NumberFormatException e) {
                    // (no duration: the time as it is)
                }
            }
            timeUs = Math.max(0, timeUs);
            Bitmap frame;
            if (Build.VERSION.SDK_INT >= 27) {
                frame = retriever.getScaledFrameAtTime(timeUs, MediaMetadataRetriever.OPTION_CLOSEST, maxSize, maxSize);
            } else {
                frame = retriever.getFrameAtTime(timeUs, MediaMetadataRetriever.OPTION_CLOSEST);
            }
            if (frame == null) return null;
            if (frame.getConfig() != Bitmap.Config.ARGB_8888) frame = frame.copy(Bitmap.Config.ARGB_8888, false);
            int w = frame.getWidth(), height = frame.getHeight();
            ByteBuffer out = ByteBuffer.allocate(8 + w * height * 4);
            out.putInt(w).putInt(height);
            frame.copyPixelsToBuffer(out);  // (ARGB_8888 is RGBA in memory)
            return out.array();
        } catch (Exception e) {
            return null;  // (not a media it reads: none)
        } finally {
            try {
                retriever.release();
                if (asset != null) asset.close();
            } catch (Exception e) {
                // (released as it could)
            }
        }
    }

    // OPTION_CLOSEST takes the frame nearest a time: aimed at the middle of the frame containing the
    // time, that one. Without the video's frame rate, the time itself.
    private static long frameMiddleUs(Context context, String uri, Map<String, String> headers, long positionMs) {
        MediaExtractor extractor = new MediaExtractor();
        AssetFileDescriptor asset = null;
        try {
            if (uri.startsWith("http://") || uri.startsWith("https://")) {
                extractor.setDataSource(uri, headers);
            } else if (uri.startsWith("asset:///")) {
                asset = context.getAssets().openFd(uri.substring("asset:///".length()));
                extractor.setDataSource(asset.getFileDescriptor(), asset.getStartOffset(), asset.getLength());
            } else if (uri.startsWith("/")) {
                extractor.setDataSource(uri);
            } else if (uri.startsWith("file://")) {
                extractor.setDataSource(Uri.parse(uri).getPath());
            } else {
                extractor.setDataSource(context, Uri.parse(uri), headers);
            }
            for (int i = 0; i < extractor.getTrackCount(); ++i) {
                MediaFormat format = extractor.getTrackFormat(i);
                String mime = format.getString(MediaFormat.KEY_MIME);
                if (mime == null || !mime.startsWith("video/") || !format.containsKey(MediaFormat.KEY_FRAME_RATE)) continue;
                double fps;
                try {
                    fps = format.getFloat(MediaFormat.KEY_FRAME_RATE);
                } catch (ClassCastException e) {
                    fps = format.getInteger(MediaFormat.KEY_FRAME_RATE);
                }
                if (fps <= 0) break;
                double frame = Math.floor(positionMs * fps / 1000.0 + 1e-6);
                return (long) ((frame + 0.5) / fps * 1_000_000.0);
            }
        } catch (Exception e) {
            // (no frame rate: the time itself)
        } finally {
            extractor.release();
            try {
                if (asset != null) asset.close();
            } catch (Exception e) {
                // (closed as it could)
            }
        }
        return positionMs * 1000;
    }
}
