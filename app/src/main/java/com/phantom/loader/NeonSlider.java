package com.phantom.loader;

import android.content.Context;
import android.graphics.Canvas;
import android.graphics.Paint;
import android.graphics.Typeface;
import android.view.MotionEvent;
import android.view.View;

public class NeonSlider extends View {
    public interface OnProgress { void onProgress(int value); }

    private final int min, max;
    private int value;
    private OnProgress listener;
    private final Paint track = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint thumb = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final float d;
    private final float thumbR;

    private static final int C_TRACK = 0xFF1F2536;
    private static final int C_FILL  = 0xFF00E5FF;
    private static final int C_THUMB = 0xFFFFFFFF;

    public NeonSlider(Context c, int min, int max, int value) {
        super(c);
        d = c.getResources().getDisplayMetrics().density;
        this.min = min; this.max = max;
        this.value = Math.max(min, Math.min(max, value));
        thumbR = 9 * d;
        setClickable(true);
        setFocusable(true);
    }

    public int getValue() { return value; }
    public void setOnProgressListener(OnProgress l) { listener = l; }

    @Override protected void onMeasure(int w, int h) {
        int W = MeasureSpec.getMode(w) == MeasureSpec.EXACTLY
                ? MeasureSpec.getSize(w) : (int)(240 * d);
        setMeasuredDimension(W, (int)(36 * d));
    }

    @Override protected void onDraw(Canvas c) {
        float W = getWidth(), H = getHeight(), cy = H / 2f;
        float pad = thumbR + 2 * d;
        float L = pad, R = W - pad, th = 3 * d;

        track.setColor(C_TRACK);
        c.drawRoundRect(L, cy - th / 2, R, cy + th / 2, th / 2, th / 2, track);

        float pct = (value - min) / (float)(max - min);
        float fx = L + pct * (R - L);
        track.setColor(C_FILL);
        c.drawRoundRect(L, cy - th / 2, fx, cy + th / 2, th / 2, th / 2, track);

        track.setColor(0x3300E5FF);
        c.drawCircle(fx, cy, thumbR + 4 * d, track);

        thumb.setColor(C_THUMB);
        c.drawCircle(fx, cy, thumbR, thumb);
        thumb.setColor(C_FILL);
        c.drawCircle(fx, cy, thumbR * 0.55f, thumb);
    }

    @Override public boolean onTouchEvent(MotionEvent e) {
        int act = e.getAction();
        if (act == MotionEvent.ACTION_DOWN || act == MotionEvent.ACTION_MOVE) {
            float W = getWidth();
            float pad = thumbR + 2 * d;
            float L = pad, R = W - pad;
            float pct = (e.getX() - L) / (R - L);
            if (pct < 0) pct = 0;
            if (pct > 1) pct = 1;
            int nv = min + Math.round(pct * (max - min));
            if (nv != value) {
                value = nv;
                invalidate();
                if (listener != null) listener.onProgress(value);
            }
            if (getParent() != null) getParent().requestDisallowInterceptTouchEvent(true);
            return true;
        }
        return super.onTouchEvent(e);
    }
}
