package io.github.leonardroepcke.quill;

import android.app.Activity;
import android.app.Application;
import android.graphics.Rect;
import android.os.Build;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.os.SystemClock;
import android.util.Log;
import android.view.InputDevice;
import android.view.SurfaceView;
import android.view.View;
import android.view.ViewGroup;

import com.onyx.android.sdk.api.device.epd.EpdController;
import com.onyx.android.sdk.api.device.epd.UpdateMode;
import com.onyx.android.sdk.data.note.TouchPoint;
import com.onyx.android.sdk.pen.RawInputCallback;
import com.onyx.android.sdk.pen.TouchHelper;
import com.onyx.android.sdk.pen.data.TouchPointList;
import com.onyx.android.sdk.rx.RxManager;

import org.lsposed.hiddenapibypass.HiddenApiBypass;

import java.util.ArrayList;
import java.util.Collections;
import java.util.List;

public final class OnyxPen {
    private static final String TAG = "QuillOnyxPen";
    private static final int MODE_CLOSED = 0;
    private static final int MODE_INKING = 2;
    private static final int SAMPLE_BEGIN = 0;
    private static final int SAMPLE_MOVE = 1;
    private static final int SAMPLE_END = 2;
    private static final long HOVER_INTERVAL_MS = 100;
    private static final long SURFACE_RETRY_MS = 200;
    private static final long CLOCK_MATCH_MS = 10000;
    private static final float FALLBACK_MAX_PRESSURE = 4096f;
    private static final UpdateMode GESTURE_MODE = UpdateMode.ANIMATION_QUALITY;
    private static final Rect NO_EXCLUSION = new Rect(0, 0, 1, 1);

    private static OnyxPen instance;

    private final Activity activity;
    private TouchHelper helper;
    private View host;
    private Rect active = new Rect();
    private List<Rect> excluded = Collections.singletonList(NO_EXCLUSION);
    private int strokeStyle = TouchHelper.STROKE_STYLE_FOUNTAIN;
    private float strokeWidth = 1f;
    private int strokeColor = 0xff000000;
    private int mode = MODE_CLOSED;
    private float maxPressure = FALLBACK_MAX_PRESSURE;
    private long lastHoverMs;
    private boolean resumed;
    private boolean focused;
    private boolean broken;

    private OnyxPen(Activity activity) {
        this.activity = activity;
    }

    private static native void sampled(int phase, boolean eraser, float x, float y, float pressure, long timeMs);

    private static native void hovered();

    private static native void availableChanged(boolean available);

    public static boolean isOnyxDevice() {
        return "ONYX".equalsIgnoreCase(Build.MANUFACTURER) || "ONYX".equalsIgnoreCase(Build.BRAND);
    }

    public static boolean isSupported() {
        if (!isOnyxDevice()) {
            return false;
        }
        try {
            if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.R) {
                HiddenApiBypass.addHiddenApiExemptions("");
            }
            return EpdController.getMaxTouchPressure() > 0;
        } catch (Throwable problem) {
            Log.w(TAG, "Onyx SDK is not usable", problem);
            return false;
        }
    }

    public static void start(Activity activity) {
        activity.runOnUiThread(() -> {
            instance = new OnyxPen(activity);
            instance.attach();
        });
    }

    public static void setRegion(int[] active, int[] excluded) {
        post(pen -> pen.applyRegion(rects(active).get(0), rects(excluded)));
    }

    public static void setStyle(boolean highlighter, float width, int color) {
        post(pen -> pen.applyStyle(highlighter, width, color));
    }

    public static void setMode(int mode) {
        post(pen -> pen.applyMode(mode));
    }

    public static void setFastRefresh(boolean fast) {
        post(pen -> pen.applyFastRefresh(fast));
    }

    public static void refresh() {
        post(OnyxPen::applyRefresh);
    }

    private interface Action {
        void run(OnyxPen pen);
    }

    private static void post(Action action) {
        new Handler(Looper.getMainLooper()).post(() -> {
            if (instance != null) {
                instance.guarded(() -> action.run(instance));
            }
        });
    }

    private void guarded(Runnable action) {
        if (broken) {
            return;
        }
        try {
            action.run();
        } catch (Throwable problem) {
            Log.e(TAG, "Raw drawing failed, falling back to Qt input", problem);
            broken = true;
            closeQuietly();
            availableChanged(false);
        }
    }

    private static List<Rect> rects(int[] edges) {
        List<Rect> result = new ArrayList<>();
        for (int i = 0; i + 3 < edges.length; i += 4) {
            result.add(new Rect(edges[i], edges[i + 1], edges[i + 2], edges[i + 3]));
        }
        return result;
    }

    private void attach() {
        guarded(() -> RxManager.Builder.initAppContext(activity.getApplicationContext()));
        View decor = activity.getWindow().getDecorView();
        decor.getViewTreeObserver().addOnWindowFocusChangeListener(this::focusChanged);
        activity.getApplication().registerActivityLifecycleCallbacks(new Lifecycle());
        resumed = true;
        focusChanged(decor.hasWindowFocus());
    }

    private void focusChanged(boolean hasFocus) {
        focused = hasFocus;
        reportAvailability();
    }

    private void resumedChanged(boolean isResumed) {
        resumed = isResumed;
        reportAvailability();
    }

    private void reportAvailability() {
        boolean available = resumed && focused && !broken;
        if (!available) {
            mode = MODE_CLOSED;
            guarded(this::close);
        }
        availableChanged(available);
    }

    private void applyRegion(Rect region, List<Rect> holes) {
        active = region;
        excluded = holes.isEmpty() ? Collections.singletonList(NO_EXCLUSION) : holes;
        if (helper != null) {
            helper.setLimitRect(active, excluded);
        }
    }

    private void applyStyle(boolean highlighter, float width, int color) {
        strokeStyle = highlighter ? TouchHelper.STROKE_STYLE_MARKER : TouchHelper.STROKE_STYLE_FOUNTAIN;
        strokeWidth = width;
        strokeColor = color;
        if (helper != null) {
            pushStyle();
        }
    }

    private void pushStyle() {
        helper.setStrokeStyle(strokeStyle).setStrokeWidth(strokeWidth).setStrokeColor(strokeColor);
    }

    private void applyMode(int next) {
        mode = next;
        if (next == MODE_CLOSED) {
            if (helper != null) {
                helper.setRawDrawingEnabled(false);
            }
            return;
        }
        if (!resumed || !focused) {
            return;
        }
        if (!open()) {
            retryMode();
            return;
        }
        helper.setRawInputReaderEnable(true);
        helper.setRawDrawingRenderEnabled(next == MODE_INKING);
    }

    private void retryMode() {
        activity.getWindow().getDecorView().postDelayed(() -> guarded(() -> {
            if (mode != MODE_CLOSED && helper == null) {
                applyMode(mode);
            }
        }), SURFACE_RETRY_MS);
    }

    private boolean open() {
        View surface = largestSurface(activity.getWindow().getDecorView(), null);
        if (surface == null) {
            return false;
        }
        if (helper != null && surface == host) {
            return true;
        }
        close();
        host = surface;
        requestUnbufferedStylus(surface);
        helper = TouchHelper.create(surface, TouchHelper.FEATURE_SF_TOUCH_RENDER, new Callback());
        helper.setPenUpRefreshEnabled(false);
        helper.setPostInputEvent(false);
        helper.setLimitRect(active, excluded);
        helper.openRawDrawing();
        helper.enableSideBtnErase(true);
        helper.resetPenDefaultRawDrawing();
        pushStyle();
        float reported = EpdController.getMaxTouchPressure();
        maxPressure = reported > 0 ? reported : FALLBACK_MAX_PRESSURE;
        return true;
    }

    private void close() {
        if (helper == null) {
            return;
        }
        TouchHelper closing = helper;
        helper = null;
        host = null;
        closing.setRawDrawingEnabled(false);
        closing.closeRawDrawing();
    }

    private void closeQuietly() {
        try {
            close();
        } catch (Throwable problem) {
            Log.w(TAG, "Raw drawing did not close cleanly", problem);
        }
    }

    private void applyFastRefresh(boolean fast) {
        if (fast) {
            EpdController.applyTransientUpdate(GESTURE_MODE);
            return;
        }
        EpdController.clearTransientUpdate(true);
    }

    private void applyRefresh() {
        View surface = host != null ? host : largestSurface(activity.getWindow().getDecorView(), null);
        if (surface == null) {
            return;
        }
        EpdController.refreshScreen(surface, EpdController.supportRegal() ? UpdateMode.REGAL : UpdateMode.GU);
    }

    private static void requestUnbufferedStylus(View view) {
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.R) {
            view.requestUnbufferedDispatch(InputDevice.SOURCE_STYLUS);
        }
    }

    private static long area(View view) {
        return view == null ? 0 : (long) view.getWidth() * view.getHeight();
    }

    private static View largestSurface(View view, View best) {
        if (view.getVisibility() != View.VISIBLE) {
            return best;
        }
        if (view instanceof SurfaceView) {
            return area(view) > area(best) ? view : best;
        }
        if (!(view instanceof ViewGroup)) {
            return best;
        }
        ViewGroup group = (ViewGroup) view;
        View found = best;
        for (int i = 0; i < group.getChildCount(); ++i) {
            found = largestSurface(group.getChildAt(i), found);
        }
        return found;
    }

    private void forward(int phase, boolean eraser, TouchPoint point) {
        float pressure = Math.max(0f, Math.min(1f, point.pressure / maxPressure));
        sampled(phase, eraser, point.x, point.y, pressure, uptimeOf(point.timestamp));
    }

    private static long uptimeOf(long timestamp) {
        long uptime = SystemClock.uptimeMillis();
        for (long now : new long[] {uptime, SystemClock.elapsedRealtime(), System.currentTimeMillis()}) {
            if (Math.abs(now - timestamp) < CLOCK_MATCH_MS) {
                return uptime - now + timestamp;
            }
        }
        return uptime;
    }

    private final class Callback extends RawInputCallback {
        @Override
        public void onBeginRawDrawing(boolean shortcut, TouchPoint point) {
            forward(SAMPLE_BEGIN, false, point);
        }

        @Override
        public void onEndRawDrawing(boolean outside, TouchPoint point) {
            forward(SAMPLE_END, false, point);
        }

        @Override
        public void onRawDrawingTouchPointMoveReceived(TouchPoint point) {
            forward(SAMPLE_MOVE, false, point);
        }

        @Override
        public void onRawDrawingTouchPointListReceived(TouchPointList points) {
        }

        @Override
        public void onBeginRawErasing(boolean shortcut, TouchPoint point) {
            forward(SAMPLE_BEGIN, true, point);
        }

        @Override
        public void onEndRawErasing(boolean outside, TouchPoint point) {
            forward(SAMPLE_END, true, point);
        }

        @Override
        public void onRawErasingTouchPointMoveReceived(TouchPoint point) {
            forward(SAMPLE_MOVE, true, point);
        }

        @Override
        public void onRawErasingTouchPointListReceived(TouchPointList points) {
        }

        @Override
        public void onPenActive(TouchPoint point) {
            long now = SystemClock.uptimeMillis();
            if (now - lastHoverMs < HOVER_INTERVAL_MS) {
                return;
            }
            lastHoverMs = now;
            hovered();
        }
    }

    private final class Lifecycle implements Application.ActivityLifecycleCallbacks {
        @Override
        public void onActivityResumed(Activity changed) {
            if (changed == activity) {
                resumedChanged(true);
            }
        }

        @Override
        public void onActivityPaused(Activity changed) {
            if (changed == activity) {
                resumedChanged(false);
            }
        }

        @Override
        public void onActivityDestroyed(Activity changed) {
            if (changed != activity) {
                return;
            }
            closeQuietly();
            activity.getApplication().unregisterActivityLifecycleCallbacks(this);
            instance = null;
        }

        @Override
        public void onActivityCreated(Activity changed, Bundle state) {
        }

        @Override
        public void onActivityStarted(Activity changed) {
        }

        @Override
        public void onActivityStopped(Activity changed) {
        }

        @Override
        public void onActivitySaveInstanceState(Activity changed, Bundle state) {
        }
    }
}
