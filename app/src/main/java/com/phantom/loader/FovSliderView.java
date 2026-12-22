package com.phantom.loader;
import android.content.Context;
import android.graphics.Color;
import android.graphics.Paint;
import android.view.MotionEvent;
import android.view.View;
public class FovSliderView extends View {
    private final Paint track = new Paint(), knob = new Paint();
    private float value = 90f;
    private final float min = 60f, max = 120f;
    private volatile boolean dragging = false;
    public FovSliderView(Context ctx) {
        super(ctx);
        track.setColor(0x88FFFFFF); track.setStrokeWidth(8f);
        knob.setColor(0xFF00E5FF); knob.setAntiAlias(true);
        value = LiveState.getInt("ipad_fov", 90);
        setClickable(true);
    }
    public float getFov() { return value; }
    public boolean isDragging() { return dragging; }
    @Override protected void onMeasure(int w, int h) {
        int mw = MeasureSpec.getMode(w) == MeasureSpec.UNSPECIFIED ? 800 : MeasureSpec.getSize(w);
        int mh = MeasureSpec.getMode(h) == MeasureSpec.UNSPECIFIED ? 120 : MeasureSpec.getSize(h);
        setMeasuredDimension(mw, mh);
    }
    @Override protected void onDraw(android.graphics.Canvas c) {
        int y = getHeight() / 2;
        c.drawLine(40, y, getWidth() - 40, y, track);
        float pct = (value - min) / (max - min);
        c.drawCircle(40 + pct * (getWidth() - 80), y, 26f, knob);
    }
    @Override public boolean onTouchEvent(MotionEvent e) {
        if (e.getAction() == MotionEvent.ACTION_DOWN) {
            dragging = true;
            if (getParent() != null) getParent().requestDisallowInterceptTouchEvent(true);
        }
        if (e.getAction() == MotionEvent.ACTION_MOVE && dragging) {
            float pct = (e.getX() - 40) / (getWidth() - 80);
            pct = Math.max(0f, Math.min(1f, pct));
            value = min + pct * (max - min);
            LiveState.setInt("ipad_fov", (int) value);
            AgentBridge.setCameraFov(value);
            invalidate();
            return true;
        }
        if (e.getAction() == MotionEvent.ACTION_UP || e.getAction() == MotionEvent.ACTION_CANCEL) {
            dragging = false;
            if (getParent() != null) getParent().requestDisallowInterceptTouchEvent(false);
        }
        return true;
    }
}
