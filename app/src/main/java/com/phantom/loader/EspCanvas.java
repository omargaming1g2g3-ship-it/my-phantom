// language: Java, file: app/src/main/java/com/phantom/loader/EspCanvas.java
package com.phantom.loader;

import android.content.Context;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.Paint;
import android.view.View;

public class EspCanvas extends View {
    private static volatile EspCanvas sInstance;
    private final Paint box = new Paint(), line = new Paint(), text = new Paint();
    private final Paint health = new Paint(), loot = new Paint(), vehicle = new Paint();
    private final Paint eggRing = new Paint(), eggCore = new Paint(), eggText = new Paint();
    private final Paint fovCircle = new Paint();
    private long lastDraw = 0L;
    private static final long MIN_FRAME_MS = 16L;

    public EspCanvas(Context ctx) {
        super(ctx);
        setWillNotDraw(false);
        box.setColor(Color.RED); box.setStyle(Paint.Style.STROKE); box.setStrokeWidth(2f);
        line.setColor(Color.YELLOW); line.setStrokeWidth(1.5f); line.setStyle(Paint.Style.STROKE);
        text.setColor(Color.WHITE); text.setTextSize(26f);
        health.setColor(Color.GREEN);
        loot.setColor(0xFF00E5FF); loot.setStyle(Paint.Style.STROKE); loot.setStrokeWidth(2f);
        vehicle.setColor(0xFFFFAA00); vehicle.setStyle(Paint.Style.STROKE); vehicle.setStrokeWidth(2f);
        fovCircle.setColor(0x8800E5FF); fovCircle.setStyle(Paint.Style.STROKE); fovCircle.setStrokeWidth(2f);
        eggRing.setColor(0xFFFFD700); eggRing.setStyle(Paint.Style.STROKE); eggRing.setStrokeWidth(3f);
        eggCore.setColor(0xFFFFD700); eggCore.setStyle(Paint.Style.FILL);
        eggText.setColor(0xFFFFD700); eggText.setTextSize(28f);
        sInstance = this;
    }

    public static void forceInvalidate() { if (sInstance != null) sInstance.postInvalidate(); }

    @Override protected void onDraw(Canvas c) {
        super.onDraw(c);
        EspState.screenW = getWidth(); EspState.screenH = getHeight();
        AgentBridge.writeViewport(getWidth(), getHeight());

        if (LiveState.getBool("stealth_hidden", false)) return;

        if (LiveState.getBool("aim_enabled", false)) {
            int aimFov = LiveState.getInt("aim_fov", 15);          // FIX: 120 → 15
            float camFov = EspState.cameraFov;
            if (camFov > 1f && camFov < 179f) {
                float radius = (getWidth() / 2f) * (float) (Math.tan(Math.toRadians(aimFov / 2.0))
                    / Math.tan(Math.toRadians(camFov / 2.0)));
                c.drawCircle(getWidth() / 2f, getHeight() / 2f, radius, fovCircle);
            }
        }

        boolean any = false;

        if (LiveState.getBool("esp_players", false)) {
            any = true;
            EspState.Player[] ps = EspState.snapshotPlayers();
            if (ps != null) for (EspState.Player p : ps) drawBox(c, p);
        }

        boolean lootOn = LiveState.getBool("esp_loot", false);
        boolean eggOn  = LiveState.getBool("esp_egg", false);
        if (lootOn || eggOn) {
            any = true;
            EspState.Loot[] ls = EspState.snapshotLoot();
            if (ls != null) for (EspState.Loot l : ls) {
                boolean isEgg = (l.type == 1);
                if (isEgg && !eggOn) continue;
                if (!isEgg && !lootOn) continue;
                if (isEgg) {
                    c.drawCircle(l.screenX, l.screenY, 16f, eggRing);
                    c.drawCircle(l.screenX, l.screenY, 7f, eggCore);
                    c.drawText("LV4 EGG " + (int) l.distanceMeters + "m",
                            l.screenX + 20, l.screenY, eggText);
                } else {
                    c.drawCircle(l.screenX, l.screenY, 8f, loot);
                    c.drawText(l.label + " " + (int) l.distanceMeters + "m",
                            l.screenX + 12, l.screenY, text);
                }
            }
        }

        if (LiveState.getBool("esp_vehicles", false)) {
            any = true;
            EspState.Vehicle[] vs = EspState.snapshotVehicles();
            if (vs != null) for (EspState.Vehicle v : vs) {
                c.drawRect(v.screenX - 20, v.screenY - 20, v.screenX + 20, v.screenY + 20, vehicle);
                c.drawText(v.label + " " + (int) v.distanceMeters + "m", v.screenX + 24, v.screenY, text);
            }
        }

        if (any) {
            long now = System.currentTimeMillis();
            long dt = now - lastDraw;
            if (dt < MIN_FRAME_MS) postInvalidateDelayed(MIN_FRAME_MS - dt);
            else { lastDraw = now; postInvalidateDelayed(MIN_FRAME_MS); }
        }
    }

    private void drawBox(Canvas c, EspState.Player p) {
        if (!p.visible) return;      // defensive — see note below
        float h = p.footY - p.headY; float w = h * 0.45f;
        if (h < 10) return;
        if (LiveState.getBool("esp_box", true)) {
            c.drawRect(p.headX - w / 2, p.headY, p.headX + w / 2, p.footY, box);
            c.drawLine(p.headX - 20, p.headY + 4, p.headX + 20, p.headY + 4, box);
        }
        if (LiveState.getBool("esp_name", true))
            c.drawText(p.name + " " + (int) p.distanceMeters + "m", p.headX - w / 2, p.headY - 8, text);
        if (LiveState.getBool("esp_health", true)) {
            float pct = p.health / 100f;
            if (pct < 0f) pct = 0f;
            if (pct > 1f) pct = 1f;
            float hbH = h * pct;
            c.drawRect(p.headX - w / 2 - 12, p.footY, p.headX - w / 2 - 6, p.footY - hbH, health);
        }
        if (LiveState.getBool("esp_lines", false))
            c.drawLine(getWidth() / 2f, getHeight() / 2f, p.headX, p.headY, line);
    }
}
