package com.phantom.loader;
import android.content.Context;
import android.graphics.Color;
import android.graphics.drawable.GradientDrawable;
import android.os.Handler;
import android.os.Looper;
import android.view.Gravity;
import android.view.MotionEvent;
import android.view.WindowManager;
import android.widget.Button;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.SeekBar;
import android.widget.Switch;
import android.widget.TextView;
import android.widget.Toast;
import java.util.Map;
import java.util.concurrent.ConcurrentHashMap;
public class ModMenuView extends LinearLayout {
    private static final long FADE_DELAY_MS = 30_000L;
    private static final float FADE_ALPHA = 0.15f;
    private static final long SEEK_DEBOUNCE_MS = 50L;
    private float downX, downY;
    private int startX, startY;
    private final WindowManager wm;
    private WindowManager.LayoutParams lp;
    private final String[] tabs = { "ESP", "AIM", "MISC" };
    private LinearLayout content, bubble;
    private boolean minimized = false;
    private final Handler fadeHandler = new Handler(Looper.getMainLooper());
    private final Runnable fadeRunnable = () -> animate().alpha(FADE_ALPHA).setDuration(400).start();
    private final Handler seekHandler = new Handler(Looper.getMainLooper());
    private final Map<String, Runnable> pendingSeeks = new ConcurrentHashMap<>();
    public ModMenuView(Context ctx) {
        super(ctx);
        this.wm = (WindowManager) ctx.getSystemService(Context.WINDOW_SERVICE);
        setOrientation(VERTICAL);
        setPadding(18, 18, 18, 18);
        GradientDrawable bg = new GradientDrawable(GradientDrawable.Orientation.TL_BR,
            new int[]{ 0xF00A0E14, 0xF01A1F2E, 0xF02A1F3D });
        bg.setCornerRadius(28f);
        bg.setStroke(2, 0xFF00E5FF);
        setBackground(bg);
        LinearLayout header = new LinearLayout(ctx);
        header.setOrientation(HORIZONTAL);
        header.setGravity(Gravity.CENTER_VERTICAL);
        TextView title = new TextView(ctx);
        title.setText("PHANTOM");
        title.setTextColor(0xFF00E5FF);
        title.setTextSize(22f);
        title.setPadding(10, 8, 10, 8);
        header.addView(title, new LinearLayout.LayoutParams(0, LayoutParams.WRAP_CONTENT, 1f));
        Button close = new Button(ctx);
        close.setText("X");
        close.setTextColor(Color.WHITE);
        close.setBackgroundColor(0xFFAA0000);
        close.setOnClickListener(v -> minimize());
        header.addView(close, new LinearLayout.LayoutParams(84, 84));
        addView(header);
        installDrag(title);
        LinearLayout tabBar = new LinearLayout(ctx);
        tabBar.setOrientation(HORIZONTAL);
        for (int i = 0; i < tabs.length; i++) {
            final int idx = i;
            Button b = new Button(ctx);
            b.setText(tabs[i]);
            b.setTextColor(Color.WHITE);
            b.setBackgroundColor(0xFF222A3A);
            b.setOnClickListener(v -> switchTab(idx));
            tabBar.addView(b, new LinearLayout.LayoutParams(0, 92, 1f));
        }
        addView(tabBar);
        ScrollView sv = new ScrollView(ctx);
        content = new LinearLayout(ctx);
        content.setOrientation(VERTICAL);
        sv.addView(content);
        addView(sv, new LinearLayout.LayoutParams(680, 900));
        switchTab(0);
        scheduleFade();
    }
    @Override protected void onAttachedToWindow() {
        super.onAttachedToWindow();
        lp = (WindowManager.LayoutParams) getLayoutParams();
    }
    @Override public boolean dispatchTouchEvent(MotionEvent ev) {
        if (ev.getAction() == MotionEvent.ACTION_DOWN) {
            animate().alpha(1f).setDuration(150).start();
            scheduleFade();
        }
        return super.dispatchTouchEvent(ev);
    }
    private void scheduleFade() {
        fadeHandler.removeCallbacks(fadeRunnable);
        fadeHandler.postDelayed(fadeRunnable, FADE_DELAY_MS);
    }
    private void minimize() {
        if (minimized) return;
        minimized = true;
        setVisibility(GONE);
        showBubble();
    }
    private void restore() {
        if (!minimized) return;
        minimized = false;
        removeBubble();
        setVisibility(VISIBLE);
        animate().alpha(1f).setDuration(150).start();
        scheduleFade();
    }
    private void showBubble() {
        if (bubble != null) return;
        Context ctx = getContext();
        bubble = new LinearLayout(ctx);
        GradientDrawable g = new GradientDrawable();
        g.setCornerRadius(40f);
        g.setColor(0xCC00E5FF);
        bubble.setBackground(g);
        bubble.setPadding(24, 24, 24, 24);
        TextView t = new TextView(ctx);
        t.setText("P");
        t.setTextColor(Color.BLACK);
        t.setTextSize(20f);
        bubble.addView(t);
        bubble.setOnClickListener(v -> restore());
        WindowManager.LayoutParams blp = new WindowManager.LayoutParams(
            WindowManager.LayoutParams.WRAP_CONTENT, WindowManager.LayoutParams.WRAP_CONTENT,
            WindowManager.LayoutParams.TYPE_APPLICATION_OVERLAY,
            WindowManager.LayoutParams.FLAG_NOT_FOCUSABLE | WindowManager.LayoutParams.FLAG_LAYOUT_NO_LIMITS,
            android.graphics.PixelFormat.TRANSLUCENT);
        blp.gravity = Gravity.TOP | Gravity.START;
        blp.x = 40; blp.y = 200;
        wm.addView(bubble, blp);
    }
    private void removeBubble() {
        if (bubble == null) return;
        try { wm.removeView(bubble); } catch (Throwable ignored) {}
        bubble = null;
    }
    @Override protected void onDetachedFromWindow() {
        fadeHandler.removeCallbacks(fadeRunnable);
        seekHandler.removeCallbacksAndMessages(null);
        pendingSeeks.clear();
        removeBubble();
        super.onDetachedFromWindow();
    }
    private void installDrag(TextView handle) {
        handle.setOnTouchListener((v, ev) -> {
            switch (ev.getAction()) {
                case MotionEvent.ACTION_DOWN:
                    downX = ev.getRawX(); downY = ev.getRawY();
                    if (lp != null) { startX = lp.x; startY = lp.y; }
                    return true;
                case MotionEvent.ACTION_MOVE:
                    if (lp != null) {
                        lp.x = startX + (int) (ev.getRawX() - downX);
                        lp.y = startY + (int) (ev.getRawY() - downY);
                        wm.updateViewLayout(this, lp);
                    }
                    return true;
            }
            return false;
        });
    }
    private void switchTab(int idx) {
        content.removeAllViews();
        if (idx == 0) buildEspTab();
        else if (idx == 1) buildAimTab();
        else buildMiscTab();
    }
    private void buildEspTab() {
        addToggle("esp_players", "Players ESP");
        addToggle("esp_box", "Box");
        addToggle("esp_name", "Name");
        addToggle("esp_health", "Health bar");
        addToggle("esp_lines", "Snag lines");
        addToggle("esp_loot", "Loot ESP");
        addToggle("esp_vehicles", "Vehicles ESP");
        addSeek("esp_max_dist", 50, 800, "Players dist (m)");
        addSeek("esp_loot_dist", 50, 400, "Loot dist (m)");
        addSeek("esp_veh_dist", 50, 400, "Vehicles dist (m)");
        addDiagButton();
    }
    private void buildAimTab() {
        addToggle("aim_enabled", "Enable aimbot");
        addToggle("aim_head", "Target head");
        addToggle("aim_chest", "Target chest");
        addToggle("aim_players_only", "Players only (no bots)");
        addSeek("aim_max_dist", 50, 400, "Aim max dist (m)");
        addSeek("aim_fov", 30, 180, "FOV°");
        addButton("Flip aim sign", 0xFF444444, v -> AgentBridge.flipAimSign());
    }
    private void buildMiscTab() {
        addToggle("radar", "Radar");
        addSeek("radar_range", 50, 800, "Radar range (m)");
        addSeek("ipad_fov", 60, 120, "Camera FOV");
        addButton("Dump Offsets", 0xFF0066AA, v -> AgentBridge.dumpOffsets());
        addDiagButton();
    }
    private void addToggle(String key, String label) {
        LinearLayout row = new LinearLayout(getContext());
        row.setOrientation(HORIZONTAL);
        row.setGravity(Gravity.CENTER_VERTICAL);
        TextView tv = new TextView(getContext());
        tv.setText(label);
        tv.setTextColor(Color.WHITE);
        tv.setTextSize(15f);
        row.addView(tv, new LinearLayout.LayoutParams(0, LayoutParams.WRAP_CONTENT, 1f));
        Switch sw = new Switch(getContext());
        sw.setChecked(LiveState.getBool(key, false));
        sw.setOnCheckedChangeListener((b, on) -> { LiveState.setBool(key, on); applyFeature(key, on); });
        row.addView(sw);
        Button save = new Button(getContext());
        save.setText("S");
        save.setTextColor(Color.WHITE);
        save.setBackgroundColor(0xFF00AA00);
        save.setOnClickListener(v -> { LiveState.commitBool(key); Toast.makeText(getContext(), "saved", Toast.LENGTH_SHORT).show(); });
        row.addView(save, new LinearLayout.LayoutParams(60, 60));
        content.addView(row);
    }
    private void addSeek(String key, int min, int max, String label) {
        LinearLayout row = new LinearLayout(getContext());
        row.setOrientation(VERTICAL);
        LinearLayout top = new LinearLayout(getContext());
        top.setOrientation(HORIZONTAL);
        top.setGravity(Gravity.CENTER_VERTICAL);
        TextView tv = new TextView(getContext());
        tv.setText(label + ": " + LiveState.getInt(key, min));
        tv.setTextColor(Color.WHITE);
        top.addView(tv, new LinearLayout.LayoutParams(0, LayoutParams.WRAP_CONTENT, 1f));
        SeekBar sb = new SeekBar(getContext());
        sb.setMax(max - min);
        sb.setProgress(LiveState.getInt(key, min) - min);
        Button save = new Button(getContext());
        save.setText("S");
        save.setTextColor(Color.WHITE);
        save.setBackgroundColor(0xFF00AA00);
        save.setOnClickListener(v -> { LiveState.commitInt(key); Toast.makeText(getContext(), "saved", Toast.LENGTH_SHORT).show(); });
        top.addView(save, new LinearLayout.LayoutParams(60, 60));
        sb.setOnSeekBarChangeListener(new SeekBar.OnSeekBarChangeListener() {
            public void onProgressChanged(SeekBar s, int p, boolean u) {
                int v = p + min;
                tv.setText(label + ": " + v);
                LiveState.setInt(key, v);
                Runnable prev = pendingSeeks.remove(key);
                if (prev != null) seekHandler.removeCallbacks(prev);
                final int finalV = v;
                final String finalKey = key;
                Runnable r = () -> {
                    pendingSeeks.remove(finalKey);
                    if (finalKey.equals("aim_fov")) AgentBridge.setAimFov(finalV);
                    if (finalKey.equals("esp_max_dist")) AgentBridge.setMaxDist(finalV);
                    if (finalKey.equals("esp_loot_dist")) AgentBridge.setLootDist(finalV);
                    if (finalKey.equals("esp_veh_dist")) AgentBridge.setVehDist(finalV);
                    if (finalKey.equals("aim_max_dist")) AgentBridge.setAimMaxDist(finalV);
                    if (finalKey.equals("ipad_fov")) AgentBridge.setCameraFov(finalV);
                    if (finalKey.equals("radar_range")) RadarView.forceInvalidate();
                };
                pendingSeeks.put(key, r);
                seekHandler.postDelayed(r, SEEK_DEBOUNCE_MS);
            }
            public void onStartTrackingTouch(SeekBar s) {}
            public void onStopTrackingTouch(SeekBar s) {}
        });
        row.addView(top);
        row.addView(sb);
        content.addView(row);
    }
    private void addButton(String label, int color, android.view.View.OnClickListener l) {
        Button b = new Button(getContext());
        b.setText(label);
        b.setBackgroundColor(color);
        b.setTextColor(Color.WHITE);
        b.setOnClickListener(l);
        content.addView(b, new LinearLayout.LayoutParams(LinearLayout.LayoutParams.MATCH_PARENT, 90));
    }
    private void addDiagButton() {
        addButton("Diag", 0xFF444444, v -> Toast.makeText(getContext(), Diag.status(), Toast.LENGTH_LONG).show());
    }
    private void applyFeature(String key, boolean on) {
        if (key.equals("aim_enabled")) AgentBridge.setAim(on);
        if (key.equals("aim_players_only")) AgentBridge.setAimPlayersOnly(on);
        if (key.equals("aim_head") || key.equals("aim_chest")) {
            boolean head = LiveState.getBool("aim_head", true);
            boolean chest = LiveState.getBool("aim_chest", false);
            int tgt = (head && chest) ? 2 : (chest ? 1 : (head ? 0 : -1));
            AgentBridge.setAimTarget(tgt);
        }
        if (key.startsWith("esp_") || key.equals("radar")) {
            EspCanvas.forceInvalidate();
            RadarView.forceInvalidate();
        }
    }
}
