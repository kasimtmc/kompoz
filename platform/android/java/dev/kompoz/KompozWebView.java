package dev.kompoz;

import android.annotation.SuppressLint;
import android.graphics.Bitmap;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.PixelFormat;
import android.graphics.PorterDuff;
import android.graphics.Rect;
import android.hardware.HardwareBuffer;
import android.media.Image;
import android.media.ImageReader;
import android.net.Uri;
import android.os.Build;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.os.Parcel;
import android.os.SystemClock;
import android.view.MotionEvent;
import android.view.Surface;
import android.view.View;
import android.view.ViewGroup;
import android.view.ViewParent;
import android.webkit.ConsoleMessage;
import android.webkit.CookieManager;
import android.webkit.JavascriptInterface;
import android.webkit.PermissionRequest;
import android.webkit.WebChromeClient;
import android.webkit.WebResourceError;
import android.webkit.WebResourceRequest;
import android.webkit.WebSettings;
import android.webkit.WebView;
import android.webkit.WebViewClient;
import android.widget.FrameLayout;

import java.nio.ByteBuffer;
import java.util.ArrayList;
import java.util.HashMap;
import java.util.List;
import java.util.Map;

/**
 * A WebView composable's page (webview.hpp; android_webview.cpp is its native side): an
 * android.webkit.WebView in the activity's window, laid out where the composable is (so that its
 * keyboard, selection handles and popups come where the page is shown), but drawing into an
 * ImageReader's surface instead of the screen: each frame goes to native code, which Kompoz
 * draws as any other content (clipped, drawn over). It takes no touches of its own (what Kompoz
 * shows over it takes them): Kompoz hands it the pointer when its composable is pressed. All on
 * the UI thread, as native Kompoz runs.
 */
final class KompozWebView {
    private final long engine;  // the native engine (AndroidWebEngine*)
    private final Host host;
    final WebView web;
    private ImageReader reader;
    private Surface surface;
    private boolean alive = true;
    private final Handler main = new Handler(Looper.getMainLooper());
    private String bridgeName = "";
    private boolean capturing;
    private boolean intercepting;
    private boolean allowProtectedMedia, allowMidiSysexMessages, hideDefaultVideoPoster;
    private long downTime;

    @SuppressLint("SetJavaScriptEnabled")
    KompozWebView(KompozActivity activity, long engine) {
        this.engine = engine;
        host = new Host(activity);
        web = new WebView(activity);
        host.addView(web, new FrameLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT));
        activity.addContentView(host, new FrameLayout.LayoutParams(1, 1));
        web.setWebViewClient(new Client());
        web.setWebChromeClient(new Chrome());
        web.addJavascriptInterface(new Bridge(), "androidJsBridge");
        web.getSettings().setJavaScriptEnabled(true);
    }

    void destroy() {
        alive = false;
        ViewParent parent = host.getParent();
        if (parent instanceof ViewGroup) ((ViewGroup) parent).removeView(host);
        web.destroy();
        if (reader != null) reader.close();
        if (surface != null) surface.release();
        reader = null;
        surface = null;
    }

    // ---- Where it is, what it draws -------------------------------------------------------------

    /** Its size in px: a reader of that size for its frames. */
    void resize(int width, int height) {
        if (width <= 0 || height <= 0) return;
        if (reader != null && reader.getWidth() == width && reader.getHeight() == height) return;
        if (reader != null) reader.close();
        if (surface != null) surface.release();
        // (read by the CPU: the frame is copied into Kompoz's own image)
        if (Build.VERSION.SDK_INT >= 29)
            reader = ImageReader.newInstance(width, height, PixelFormat.RGBA_8888, 3,
                                             HardwareBuffer.USAGE_CPU_READ_OFTEN | HardwareBuffer.USAGE_GPU_COLOR_OUTPUT);
        else
            reader = ImageReader.newInstance(width, height, PixelFormat.RGBA_8888, 3);
        surface = reader.getSurface();
        reader.setOnImageAvailableListener(this::frame, main);
        ViewGroup.LayoutParams params = host.getLayoutParams();
        params.width = width;
        params.height = height;
        host.setLayoutParams(params);
        host.invalidate();
    }

    /** Where its composable is in the window, px. */
    void place(float x, float y) {
        host.setTranslationX(x);
        host.setTranslationY(y);
    }

    private void frame(ImageReader r) {
        Image image = r.acquireLatestImage();
        if (image == null) return;
        try {
            if (alive) {
                Image.Plane plane = image.getPlanes()[0];
                nativeFrame(engine, plane.getBuffer(), image.getWidth(), image.getHeight(), plane.getRowStride());
            }
        } finally {
            image.close();
        }
    }

    // Its children drawn into the reader's surface; anything in it drawn again redraws it (as
    // Flutter's texture layer hybrid composition does).
    private final class Host extends FrameLayout {
        Host(KompozActivity activity) {
            super(activity);
            setWillNotDraw(false);
        }

        @Override
        public void draw(Canvas ignored) {
            if (surface == null || !surface.isValid()) return;
            Canvas canvas = surface.lockHardwareCanvas();
            try {
                canvas.drawColor(Color.TRANSPARENT, PorterDuff.Mode.CLEAR);
                super.draw(canvas);
            } finally {
                surface.unlockCanvasAndPost(canvas);
            }
        }

        @Override
        public void onDescendantInvalidated(View child, View target) {
            super.onDescendantInvalidated(child, target);
            invalidate();
        }

        @SuppressWarnings("deprecation")
        @Override
        public ViewParent invalidateChildInParent(int[] location, Rect dirty) {
            invalidate();
            return super.invalidateChildInParent(location, dirty);
        }

        // (the window's touches are Kompoz's: the page's come through pointer())
        @Override
        public boolean dispatchTouchEvent(MotionEvent event) {
            return false;
        }

        // What the page asks to be shown (the caret of a field typed in, as the keyboard comes up)
        // goes to Kompoz, whose scrollables bring it into view (as Compose's AndroidView does).
        @Override
        public boolean requestChildRectangleOnScreen(View child, Rect rect, boolean immediate) {
            if (!alive) return false;
            int x = child.getLeft() - child.getScrollX(), y = child.getTop() - child.getScrollY();
            nativeBringIntoView(engine, rect.left + x, rect.top + y, rect.width(), rect.height());
            return true;
        }
    }

    // ---- Input --------------------------------------------------------------------------------

    /** Kompoz's pointer on the page (px from its top left): 0 down, 1 up, 2 move, 3 cancel. */
    void pointer(int action, float x, float y, boolean mouse) {
        long now = SystemClock.uptimeMillis();
        if (action == 0) downTime = now;
        int a = action == 0 ? MotionEvent.ACTION_DOWN : action == 1 ? MotionEvent.ACTION_UP : action == 2 ? MotionEvent.ACTION_MOVE : MotionEvent.ACTION_CANCEL;
        MotionEvent event = MotionEvent.obtain(downTime, now, a, x, y, 0);
        event.setSource(mouse ? android.view.InputDevice.SOURCE_MOUSE : android.view.InputDevice.SOURCE_TOUCHSCREEN);
        web.dispatchTouchEvent(event);
        event.recycle();
    }

    void scroll(float x, float y, float dx, float dy) {
        long now = SystemClock.uptimeMillis();
        MotionEvent.PointerProperties[] properties = {new MotionEvent.PointerProperties()};
        properties[0].id = 0;
        properties[0].toolType = MotionEvent.TOOL_TYPE_MOUSE;
        MotionEvent.PointerCoords[] coords = {new MotionEvent.PointerCoords()};
        coords[0].x = x;
        coords[0].y = y;
        coords[0].setAxisValue(MotionEvent.AXIS_VSCROLL, -dy);  // (a notch down: Android's -1)
        coords[0].setAxisValue(MotionEvent.AXIS_HSCROLL, dx);
        MotionEvent event = MotionEvent.obtain(now, now, MotionEvent.ACTION_SCROLL, 1, properties, coords, 0, 0, 1, 1, 0, 0,
                                               android.view.InputDevice.SOURCE_MOUSE, 0);
        web.dispatchGenericMotionEvent(event);
        event.recycle();
    }

    /** Its composable focused (the keyboard's typing to the page) or not (Kompoz's again). */
    void focus(boolean focused, KompozActivity activity) {
        if (focused) web.requestFocus();
        else if (web.hasFocus() && activity.view != null) activity.view.requestFocus();
    }

    // ---- What it shows ------------------------------------------------------------------------

    void loadUrl(String url, String[] headers) {
        Map<String, String> map = new HashMap<>();
        for (int i = 0; i + 1 < headers.length; i += 2) map.put(headers[i], headers[i + 1]);
        web.loadUrl(url, map);
    }

    void loadData(String data, String baseUrl, String mimeType, String encoding, String historyUrl) {
        web.loadDataWithBaseURL(baseUrl, data, mimeType, encoding, historyUrl);
    }

    void postUrl(String url, byte[] data) {
        web.postUrl(url, data);
    }

    void goBack() {
        web.goBack();
    }

    void goForward() {
        web.goForward();
    }

    void reload() {
        web.reload();
    }

    void stopLoading() {
        web.stopLoading();
    }

    void evaluate(String script, long callback) {
        web.evaluateJavascript(script, callback == 0 ? null : value -> {
            if (alive) nativeJsResult(engine, callback, value);
        });
    }

    // The settings (WebSettings' and androidWebSettings', as compose-webview-multiplatform's Android applies them).
    @SuppressWarnings("deprecation")
    void apply(boolean javaScript, String userAgent, boolean supportZoom, boolean fileAccessFromFileUrls, boolean universalAccessFromFileUrls,
               int backgroundColor, boolean allowFileAccess, int textZoom, boolean useWideViewPort, String standardFontFamily, int defaultFontSize,
               boolean loadsImagesAutomatically, boolean algorithmicDarkening, boolean safeBrowsing, boolean domStorage,
               boolean mediaNeedsGesture, boolean protectedMedia, boolean midiSysex, boolean hideVideoPoster, int layerType) {
        WebSettings s = web.getSettings();
        s.setJavaScriptEnabled(javaScript);
        if (userAgent != null) s.setUserAgentString(userAgent);
        s.setSupportZoom(supportZoom);
        s.setBuiltInZoomControls(supportZoom);
        s.setDisplayZoomControls(false);
        s.setAllowFileAccessFromFileURLs(fileAccessFromFileUrls);
        s.setAllowUniversalAccessFromFileURLs(universalAccessFromFileUrls);
        s.setAllowFileAccess(allowFileAccess);
        s.setTextZoom(textZoom);
        s.setUseWideViewPort(useWideViewPort);
        s.setStandardFontFamily(standardFontFamily);
        s.setDefaultFontSize(defaultFontSize);
        s.setLoadsImagesAutomatically(loadsImagesAutomatically);
        if (Build.VERSION.SDK_INT >= 33) s.setAlgorithmicDarkeningAllowed(algorithmicDarkening);
        if (Build.VERSION.SDK_INT >= 26) s.setSafeBrowsingEnabled(safeBrowsing);
        s.setDomStorageEnabled(domStorage);
        s.setMediaPlaybackRequiresUserGesture(mediaNeedsGesture);
        allowProtectedMedia = protectedMedia;
        allowMidiSysexMessages = midiSysex;
        hideDefaultVideoPoster = hideVideoPoster;
        web.setBackgroundColor(backgroundColor);
        web.setLayerType(layerType, null);
    }

    // ---- The JS bridge, the console, the interceptor ------------------------------------------

    /** The bridge as window[name] (empty: none), in each page as it finishes loading (as the library's Android does). */
    void setBridge(String name) {
        bridgeName = name;
        injectBridge();
    }

    void setConsole(boolean capture) {
        capturing = capture;
    }

    void setIntercepting(boolean on) {
        intercepting = on;
    }

    private void injectBridge() {
        if (bridgeName.isEmpty()) return;
        String quoted = "\"" + bridgeName.replace("\\", "\\\\").replace("\"", "\\\"") + "\"";
        web.evaluateJavascript("(function () { var name = " + quoted + ";\n"
                                   + "if (typeof window[name] === 'undefined') {\n"
                                   + "    var bridge = window[name] = {\n"
                                   + "        callbacks: {},\n"
                                   + "        callbackId: 0,\n"
                                   + "        callNative: function (methodName, params, callback) {\n"
                                   + "            var message = { methodName: methodName, params: params, callbackId: callback ? bridge.callbackId++ : -1 };\n"
                                   + "            if (callback) bridge.callbacks[message.callbackId] = callback;\n"
                                   + "            bridge.postMessage(JSON.stringify(message));\n"
                                   + "        },\n"
                                   + "        onCallback: function (callbackId, data) {\n"
                                   + "            var callback = bridge.callbacks[callbackId];\n"
                                   + "            if (callback) {\n"
                                   + "                callback(data);\n"
                                   + "                delete bridge.callbacks[callbackId];\n"
                                   + "            }\n"
                                   + "        }\n"
                                   + "    };\n"
                                   + "}\n"
                                   + "window[name].postMessage = function (message) { window.androidJsBridge.call(message); };\n"
                                   + "})();",
                               null);
    }

    // (called on the WebView's JavaBridge thread: to the UI thread)
    private final class Bridge {
        @JavascriptInterface
        public void call(String message) {
            main.post(() -> {
                if (alive && !bridgeName.isEmpty()) nativeJsMessage(engine, message);
            });
        }
    }

    // ---- What happens to it -------------------------------------------------------------------

    private final class Client extends WebViewClient {
        @Override
        public void onPageStarted(WebView view, String url, Bitmap favicon) {
            if (alive) nativeLoading(engine, 0, false);
        }

        @Override
        public void onPageFinished(WebView view, String url) {
            if (!alive) return;
            injectBridge();
            nativeLoading(engine, 1, true);
        }

        @Override
        public void doUpdateVisitedHistory(WebView view, String url, boolean isReload) {
            if (!alive) return;
            nativeUrl(engine, url);
            nativeHistory(engine, view.canGoBack(), view.canGoForward());
        }

        @Override
        public void onReceivedError(WebView view, WebResourceRequest request, WebResourceError error) {
            if (alive) nativeError(engine, error.getErrorCode(), String.valueOf(error.getDescription()), request.isForMainFrame());
        }

        // The interceptor: the main frame's navigations the page makes (Android doesn't ask of a subframe's
        // http(s) ones); not of loadUrl's, a Modify's.
        @Override
        public boolean shouldOverrideUrlLoading(WebView view, WebResourceRequest request) {
            if (!alive || !intercepting) return false;
            List<String> headers = new ArrayList<>();
            for (Map.Entry<String, String> h : request.getRequestHeaders().entrySet()) {
                headers.add(h.getKey());
                headers.add(h.getValue());
            }
            return !nativeNavigation(engine, request.getUrl().toString(), headers.toArray(new String[0]), request.isForMainFrame(),
                                     request.isRedirect(), request.getMethod());
        }
    }

    private final class Chrome extends WebChromeClient {
        @Override
        public void onProgressChanged(WebView view, int newProgress) {
            if (alive && newProgress < 100) nativeLoading(engine, newProgress / 100f, false);
        }

        @Override
        public void onReceivedTitle(WebView view, String title) {
            if (alive) nativeTitle(engine, title);
        }

        @Override
        public boolean onConsoleMessage(ConsoleMessage message) {
            if (!alive || !capturing) return false;
            String level;
            switch (message.messageLevel()) {
            case ERROR: level = "error"; break;
            case WARNING: level = "warn"; break;
            case TIP: level = "info"; break;
            case DEBUG: level = "debug"; break;
            default: level = "log";
            }
            nativeConsole(engine, level, message.message(), message.sourceId(), message.lineNumber());
            return true;
        }

        @Override
        public void onPermissionRequest(PermissionRequest request) {
            List<String> granted = new ArrayList<>();
            for (String resource : request.getResources()) {
                if (allowProtectedMedia && PermissionRequest.RESOURCE_PROTECTED_MEDIA_ID.equals(resource)) granted.add(resource);
                if (allowMidiSysexMessages && PermissionRequest.RESOURCE_MIDI_SYSEX.equals(resource)) granted.add(resource);
            }
            if (granted.isEmpty()) request.deny();
            else request.grant(granted.toArray(new String[0]));
        }

        @Override
        public Bitmap getDefaultVideoPoster() {
            return hideDefaultVideoPoster ? Bitmap.createBitmap(1, 1, Bitmap.Config.ARGB_8888) : super.getDefaultVideoPoster();
        }
    }

    // ---- Its saved state ----------------------------------------------------------------------

    byte[] saveState() {
        Bundle bundle = new Bundle();
        if (web.saveState(bundle) == null) return null;
        Parcel parcel = Parcel.obtain();
        try {
            parcel.writeBundle(bundle);
            return parcel.marshall();
        } finally {
            parcel.recycle();
        }
    }

    int[] scrollOffset() {
        return new int[] {web.getScrollX(), web.getScrollY()};
    }

    void restoreState(byte[] bytes, int scrollX, int scrollY) {
        Parcel parcel = Parcel.obtain();
        try {
            parcel.unmarshall(bytes, 0, bytes.length);
            parcel.setDataPosition(0);
            Bundle bundle = parcel.readBundle(getClass().getClassLoader());
            if (bundle != null) web.restoreState(bundle);
        } finally {
            parcel.recycle();
        }
        if (scrollX != 0 || scrollY != 0) web.scrollTo(scrollX, scrollY);
    }

    // ---- Cookies (CookieManager's: every WebView's) -------------------------------------------

    static void setCookie(String url, String cookie, long done) {
        CookieManager.getInstance().setCookie(url, cookie, ok -> nativeCookiesDone(done, null));
    }

    static void getCookies(String url, long done) {
        String cookies = CookieManager.getInstance().getCookie(url);
        new Handler(Looper.getMainLooper()).post(() -> nativeCookiesDone(done, cookies != null ? cookies : ""));
    }

    static void removeAllCookies(long done) {
        CookieManager.getInstance().removeAllCookies(ok -> nativeCookiesDone(done, null));
    }

    // (a URL's: getCookie gives their names only, so each is set expired as every cookie it may be:
    // the host's own or a domain's the host is in, for each path the URL's is in)
    static void removeCookies(String url, long done) {
        CookieManager manager = CookieManager.getInstance();
        String cookies = manager.getCookie(url);
        Uri uri = Uri.parse(url);
        String host = uri.getHost();
        if (cookies != null && host != null) {
            List<String> domains = new ArrayList<>();
            domains.add("");
            for (String d = host; d.indexOf('.') > 0; d = d.substring(d.indexOf('.') + 1)) domains.add("; Domain=" + d);
            List<String> paths = new ArrayList<>();
            paths.add("/");
            String path = uri.getPath();
            if (path != null)
                for (int slash = path.indexOf('/', 1); ; slash = path.indexOf('/', slash + 1)) {
                    String prefix = slash < 0 ? path : path.substring(0, slash);
                    if (prefix.length() > 1 && !paths.contains(prefix)) paths.add(prefix);
                    if (slash < 0) break;
                }
            for (String pair : cookies.split(";")) {
                int eq = pair.indexOf('=');
                String name = (eq >= 0 ? pair.substring(0, eq) : pair).trim();
                if (name.isEmpty()) continue;
                for (String domain : domains)
                    for (String p : paths)
                        manager.setCookie(url, name + "=; Max-Age=0; Expires=Thu, 01 Jan 1970 00:00:00 GMT; Path=" + p + domain);
            }
        }
        manager.flush();
        new Handler(Looper.getMainLooper()).post(() -> nativeCookiesDone(done, null));
    }

    // ---- Native -------------------------------------------------------------------------------

    private static native void nativeFrame(long engine, ByteBuffer pixels, int width, int height, int rowStride);
    private static native void nativeLoading(long engine, float progress, boolean finished);
    private static native void nativeTitle(long engine, String title);
    private static native void nativeUrl(long engine, String url);
    private static native void nativeHistory(long engine, boolean back, boolean forward);
    private static native void nativeError(long engine, int code, String description, boolean mainFrame);
    private static native void nativeJsMessage(long engine, String message);
    private static native void nativeJsResult(long engine, long callback, String value);
    private static native void nativeConsole(long engine, String level, String content, String sourceId, int line);
    private static native boolean nativeNavigation(long engine, String url, String[] headers, boolean mainFrame, boolean redirect, String method);
    private static native void nativeCookiesDone(long done, String cookies);
    private static native void nativeBringIntoView(long engine, int x, int y, int width, int height);
}
