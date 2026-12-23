package com.phantom.loader;

import android.animation.ValueAnimator;
import android.content.Context;
import android.graphics.Canvas;
import android.graphics.Paint;
import android.util.AttributeSet;
import android.view.View;
import android.view.animation.DecelerateInterpolator;

public class NeonToggle extends View {
    public interface OnChange { void onChanged(boolean checked); }

    private boolean checked;
    private float anim;
    private ValueAnimator animator;
    private OnChange listener;
    private final Paint p = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final float d;

    private static final int C_OFF = 0xFF1F2536;
    private static final int C_ON  = 0xFF00E5FF;
    private static final int C_THUMB = 0xFFFFFFFF;

    public NeonToggle(Context c) { this(c, null); }

    public NeonToggle(Context c, AttributeSet a) {
        super(c, a);
        d = c.getResources().getDisplayMetrics().density;
        setClickable(true);
        setFocusable(true);
        setOnClickListener(v -> toggle());
    }

    public void setChecked(boolean v) {
        if (checked == v) return;
        checked = v;
        slide(v ? 1f : 0f);
    }

    public boolean isChecked() { return checked; }
    public void setOnChangeListener(OnChange l) { listener = l; }

    private void toggle() {
        checked = !checked;
        slide(checked ? 1f : 0f);
        if (listener != null) listener.onChanged(checked);
    }

    private void slide(float t) {
        if (animator != null) animator.cancel();
        animator = ValueAnimator.ofFloat(anim, t);
        animator.setDuration(180);
        animator.setInterpolator(new DecelerateInterpolator());
        animator.addUpdateListener(a -> { anim = (float) a.getAnimatedValue(); invalidate(); });
        animator.start();
    }

    @Override protected void onMeasure(int w, int h) {
        setMeasuredDimension((int)(50 * d), (int)(28 * d));
    }

    @Override protected void onDraw(Canvas c) {
        float W = getWidth(), H = getHeight();
        float r = H / 2f;
        p.setColor(blend(C_OFF, C_ON, anim));
        c.drawRoundRect(0, 0, W, H, r, r, p);

        float pad = 3 * d;
        float td = H - pad * 2;
        float tx = pad + anim * (W - td - pad * 2);
        float tcx = tx + td / 2f;

        if (anim > 0.05f) {
            p.setColor((int)(0x33 * anim) << 24 | 0x00E5FF);
            c.drawCircle(tcx, H / 2f, td / 2f + 5 * d * anim, p);
        }
        p.setColor(C_THUMB);
        c.drawCircle(tcx, H / 2f, td / 2f, p);
    }

    private int blend(int a, int b, float t) {
        int ar = (a >> 16) & 0xFF, ag = (a >> 8) & 0xFF, ab = a & 0xFF;
        int br = (b >> 16) & 0xFF, bg = (b >> 8) & 0xFF, bb = b & 0xFF;
        int rr = (int)(ar + (br - ar) * t);
        int rg = (int)(ag + (bg - ag) * t);
        int rb = (int)(ab + (bb - ab) * t);
        return 0xFF000000 | (rr << 16) | (rg << 8) | rb;
    }
}
