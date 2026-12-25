package com.phantom.loader;

import android.content.Context;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.Paint;
import android.view.View;

public class RadarView extends View {
    private static volatile RadarView sInstance;
    private final Paint ring = new Paint(), me = new Paint(), enemy = new Paint();

    public RadarView(Context ctx) {
        super(ctx);
        setWillNotDraw(false);
        ring.setColor(0x8800E5FF); ring.setStyle(Paint.Style.STROKE); ring.setStrokeWidth(3f);
        me.setColor(Color.GREEN); enemy.setColor(Color.RED);
        sInstance = this;
    }

    public static void forceInvalidate() { if (sInstance != null) sInstance.postInvalidate(); }

    @Override protected void onDraw(Canvas c) {
        super.onDraw(c);
        if (LiveState.getBool("stealth_hidden", false)) return;
        if (!LiveState.getBool("radar", false)) return;
        int meters = LiveState.getInt("radar_range", 400);
        if (meters < 50) meters = 50;
        if (meters > 800) meters = 800;
        float rangeCm = meters * 100f;
        float cx = getWidth() / 2f, cy = getHeight() / 2f, r = Math.min(cx, cy) - 6f;
        c.drawCircle(cx, cy, r, ring);
        c.drawCircle(cx, cy, 8f, me);
        EspState.Player[] ps = EspState.snapshotPlayers();
        if (ps == null) return;
        float ang = (float) Math.toRadians(EspState.cameraRot.yaw);
        float ca = (float) Math.cos(ang), sa = (float) Math.sin(ang);
        for (EspState.Player p : ps) {
            float dx = p.worldX - EspState.cameraPos.x;
            float dy = p.worldY - EspState.cameraPos.y;
            float rx = dx * ca + dy * sa;
            float ry = -dx * sa + dy * ca;
            float px = cx + (rx / rangeCm) * r;
            float py = cy - (ry / rangeCm) * r;
            if (px * px + py * py <= r * r) c.drawCircle(px, py, 7f, enemy);
        }
        postInvalidateDelayed(33);
    }
}
