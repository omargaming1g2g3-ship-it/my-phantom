// language: Java, file: app/src/main/java/com/phantom/loader/ModMenuView.java
package com.phantom.loader;

import android.content.Context;
import android.graphics.Color;
import android.graphics.Typeface;
import android.graphics.drawable.GradientDrawable;
import android.os.Handler;
import android.os.Looper;
import android.view.Gravity;
import android.view.MotionEvent;
import android.view.View;
import android.view.WindowManager;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;

public class ModMenuView extends LinearLayout {

    private static final int C_BG        = 0xF5070A0F;
    private static final int C_BG2       = 0xF50A0E14;
    private static final int C_CARD      = 0xFF0E1118;
    private static final int C_CARD_LINE = 0xFF1F2536;
    private static final int C_CYAN      = 0xFF00E5FF;
    private static final int C_PURPLE    = 0xFF7C4DFF;
    private static final int C_TEXT      = 0xFFE8ECF5;
    private static final int C_TEXT2     = 0xFF8A93A6;
    private static final int C_TEXT3     = 0xFF4A5468;
    private static final int C_SUCCESS   = 0xFF00E676;
    private static final int C_DANGER    = 0xFFFF3D5A;

    private static final long FADE_DELAY    = 30_000L;
    private static final long SEEK_DEBOUNCE = 50L;
    private static final int  FADE_ALPHA    = 40;

    private final WindowManager wm;
    private final float d;
    private WindowManager.LayoutParams lp;
    private LinearLayout content;
    private LinearLayout bubble;
    private boolean minimized = false;
    private int currentTab = 0;

    private final TextView[] tabLabels = new TextView[3];
    private final View[] tabLines = new View[3];
    private final String[] tabs = {"ESP", "AIM", "MISC"};

    private TextView statusDot;
    private TextView statusText;

    private final Handler ui = new Handler(Looper.getMainLooper());
    private final Runnable fadeRunnable =
            () -> animate().alpha(FADE_ALPHA / 255f).setDuration(400).start();

    private final Handler seekHandler = new Handler(Looper.getMainLooper());
    private String pendingKey;
    private int pendingVal;
    private final Runnable sendRunnable = () -> {
        String k = pendingKey;
        int v = pendingVal;
        pendingKey = null;
        if (k == null) return;
        switch (k) {
            case "aim_fov":       AgentBridge.setAimFov(v); break;
            case "esp_max_dist":  AgentBridge.setMaxDist(v); break;
            case "esp_loot_dist": AgentBridge.setLootDist(v); break;
            case "esp_veh_dist":  AgentBridge.setVehDist(v); break;
            case "aim_max_dist":  AgentBridge.setAimMaxDist(v); break;
            case "ipad_fov":      AgentBridge.setCameraFov(v); break;
            case "radar_range":
                AgentBridge.setRadarRange(v);
                RadarView.forceInvalidate();
                break;
        }
    };

    private final Runnable diagUpdater = new Runnable() {
        @Override public void run() {
            if (statusText == null) return;
            boolean ok = Diag.attached;
            statusText.setText(ok ? "attached · " + Diag.players + " players · " + Diag.stage
                                  : "waiting for game · " + Diag.stage);
            statusText.setTextColor(ok ? C_SUCCESS : C_TEXT3);
            if (statusDot != null) statusDot.setTextColor(ok ? C_SUCCESS : C_DANGER);
            ui.postDelayed(this, 800);
        }
    };

    private int dp(float v) { return (int)(v * d + 0.5f); }

    private boolean defaultFor(String key) {
        switch (key) {
            case "aim_head":
            case "aim_enabled":
            case "esp_players":
            case "esp_box":
            case "esp_name":
            case "esp_health":
                return true;
            default:
                return false;
        }
    }

    public ModMenuView(Context ctx) {
        super(ctx);
        this.d = ctx.getResources().getDisplayMetrics().density;
        this.wm = (WindowManager) ctx.getSystemService(Context.WINDOW_SERVICE);

        setOrientation(VERTICAL);
        setPadding(dp(12), dp(12), dp(12), dp(10));

        GradientDrawable bg = new GradientDrawable(
                GradientDrawable.Orientation.TOP_BOTTOM,
                new int[]{C_BG2, C_BG});
        bg.setCornerRadius(dp(20));
        bg.setStroke(dp(1), C_CARD_LINE);
        setBackground(bg);
        setElevation(dp(10));

        addView(buildHeader());
        addView(buildTabs());

        ScrollView sv = new ScrollView(ctx);
        sv.setVerticalScrollBarEnabled(false);
        content = new LinearLayout(ctx);
        content.setOrientation(VERTICAL);
        content.setPadding(0, dp(4), 0, dp(4));
        sv.addView(content);
        LayoutParams svLp = new LayoutParams(dp(300), dp(400));
        svLp.topMargin = dp(6);
        addView(sv, svLp);

        addView(buildFooter());

        switchTab(0);
        scheduleFade();
        ui.post(diagUpdater);
    }

    private View buildHeader() {
        LinearLayout h = new LinearLayout(getContext());
        h.setOrientation(HORIZONTAL);
        h.setGravity(Gravity.CENTER_VERTICAL);
        h.setPadding(dp(6), dp(4), dp(4), dp(4));

        TextView title = new TextView(getContext());
        title.setText("PHANTOM");
        title.setTextColor(C_TEXT);
        title.setTextSize(17f);
        title.setLetterSpacing(0.28f);
        title.setTypeface(Typeface.create("sans-serif-medium", Typeface.NORMAL));
        h.addView(title, new LayoutParams(0, LayoutParams.WRAP_CONTENT, 1f));

        TextView ver = new TextView(getContext());
        ver.setText("v3.4");
        ver.setTextColor(C_TEXT3);
        ver.setTextSize(10f);
        ver.setPadding(dp(6), dp(2), dp(6), dp(2));
        GradientDrawable vb = new GradientDrawable();
        vb.setCornerRadius(dp(6));
        vb.setColor(0xFF141824);
        vb.setStroke(dp(1), C_CARD_LINE);
        ver.setBackground(vb);
        LayoutParams vlp = new LayoutParams(LayoutParams.WRAP_CONTENT, LayoutParams.WRAP_CONTENT);
        vlp.rightMargin = dp(8);
        h.addView(ver, vlp);

        TextView close = new TextView(getContext());
        close.setText("—");
        close.setTextColor(C_TEXT2);
        close.setTextSize(16f);
        close.setGravity(Gravity.CENTER);
        GradientDrawable cb = new GradientDrawable();
        cb.setCornerRadius(dp(8));
        cb.setColor(0xFF141824);
        close.setBackground(cb);
        LayoutParams clp = new LayoutParams(dp(32), dp(28));
        h.addView(close, clp);
        close.setOnClickListener(v -> minimize());

        installDrag(title);
        return h;
    }

    private View buildTabs() {
        LinearLayout bar = new LinearLayout(getContext());
        bar.setOrientation(HORIZONTAL);
        bar.setPadding(0, dp(6), 0, dp(2));

        for (int i = 0; i < tabs.length; i++) {
            final int idx = i;
            LinearLayout tab = new LinearLayout(getContext());
            tab.setOrientation(VERTICAL);
            tab.setGravity(Gravity.CENTER_HORIZONTAL);
            tab.setClickable(true);

            TextView tv = new TextView(getContext());
            tv.setText(tabs[i]);
            tv.setTextSize(12.5f);
            tv.setLetterSpacing(0.15f);
            tv.setTypeface(Typeface.create("sans-serif-medium", Typeface.NORMAL));
            tv.setPadding(0, dp(8), 0, dp(8));
            tab.addView(tv);

            View line = new View(getContext());
            LayoutParams llp = new LayoutParams(LayoutParams.MATCH_PARENT, dp(2));
            llp.leftMargin = dp(8);
            llp.rightMargin = dp(8);
            tab.addView(line, llp);

            tab.setOnClickListener(v -> switchTab(idx));
            tabLabels[i] = tv;
            tabLines[i] = line;
            bar.addView(tab, new LayoutParams(0, LayoutParams.WRAP_CONTENT, 1f));
        }
        return bar;
    }

    private View buildFooter() {
        LinearLayout f = new LinearLayout(getContext());
        f.setOrientation(HORIZONTAL);
        f.setGravity(Gravity.CENTER_VERTICAL);
        f.setPadding(dp(8), dp(6), dp(8), dp(6));

        GradientDrawable fg = new GradientDrawable();
        fg.setCornerRadius(dp(10));
        fg.setColor(0xFF0A0E14);
        fg.setStroke(dp(1), C_CARD_LINE);
        f.setBackground(fg);

        statusDot = new TextView(getContext());
        statusDot.setText("●");
        statusDot.setTextSize(9f);
        statusDot.setTextColor(C_TEXT3);
        statusDot.setPadding(0, 0, dp(6), 0);
        f.addView(statusDot);

        statusText = new TextView(getContext());
        statusText.setText("booting…");
        statusText.setTextColor(C_TEXT3);
        statusText.setTextSize(10.5f);
        statusText.setTypeface(Typeface.MONOSPACE);
        statusText.setSingleLine(true);
        statusText.setEllipsize(android.text.TextUtils.TruncateAt.END);
        f.addView(statusText, new LayoutParams(0, LayoutParams.WRAP_CONTENT, 1f));

        f.setOnClickListener(v ->
            android.widget.Toast.makeText(getContext(), Diag.status(),
                android.widget.Toast.LENGTH_LONG).show());

        return f;
    }

    private void setTabActive(int idx) {
        for (int i = 0; i < tabLabels.length; i++) {
            tabLabels[i].setTextColor(i == idx ? C_CYAN : C_TEXT2);
            tabLines[i].setBackgroundColor(i == idx ? C_CYAN : 0x00000000);
        }
    }

    private void switchTab(int idx) {
        currentTab = idx;
        setTabActive(idx);
        content.removeAllViews();
        if (idx == 0) buildEsp();
        else if (idx == 1) buildAim();
        else buildMisc();
    }

    private void section(String title) {
        TextView tv = new TextView(getContext());
        tv.setText(title.toUpperCase());
        tv.setTextColor(C_TEXT3);
        tv.setTextSize(10f);
        tv.setLetterSpacing(0.25f);
        tv.setTypeface(Typeface.create("sans-serif-medium", Typeface.NORMAL));
        tv.setPadding(dp(2), dp(10), dp(2), dp(4));
        content.addView(tv);
    }

    private LinearLayout card() {
        LinearLayout l = new LinearLayout(getContext());
        l.setOrientation(VERTICAL);
        GradientDrawable g = new GradientDrawable();
        g.setCornerRadius(dp(10));
        g.setColor(C_CARD);
        g.setStroke(dp(1), C_CARD_LINE);
        l.setBackground(g);
        l.setPadding(dp(10), dp(8), dp(10), dp(8));
        LayoutParams lp = new LayoutParams(LayoutParams.MATCH_PARENT, LayoutParams.WRAP_CONTENT);
        lp.bottomMargin = dp(6);
        l.setLayoutParams(lp);
        return l;
    }

    private void addToggle(String key, String label, String hint) {
        LinearLayout c = card();
        LinearLayout row = new LinearLayout(getContext());
        row.setOrientation(HORIZONTAL);
        row.setGravity(Gravity.CENTER_VERTICAL);

        LinearLayout left = new LinearLayout(getContext());
        left.setOrientation(VERTICAL);
        TextView t = new TextView(getContext());
        t.setText(label);
        t.setTextColor(C_TEXT);
        t.setTextSize(13f);
        t.setTypeface(Typeface.create("sans-serif-medium", Typeface.NORMAL));
        left.addView(t);

        TextView sub = new TextView(getContext());
        sub.setText(hint);
        sub.setTextColor(C_TEXT2);
        sub.setTextSize(10.5f);
        sub.setPadding(0, dp(1), 0, 0);
        left.addView(sub);

        row.addView(left, new LayoutParams(0, LayoutParams.WRAP_CONTENT, 1f));

        NeonToggle tg = new NeonToggle(getContext());
        tg.setChecked(LiveState.getBool(key, defaultFor(key)));
        tg.setOnChangeListener(on -> {
            LiveState.setBool(key, on);
            applyFeature(key, on);
        });
        LayoutParams tlp = new LayoutParams(LayoutParams.WRAP_CONTENT, LayoutParams.WRAP_CONTENT);
        tlp.leftMargin = dp(8);
        row.addView(tg, tlp);

        row.addView(makeSaveButton(() -> LiveState.commitBool(key)));

        c.addView(row);
        content.addView(c);
    }

    private void addSeek(String key, int min, int max, int def, String label) {
        LinearLayout c = card();

        LinearLayout top = new LinearLayout(getContext());
        top.setOrientation(HORIZONTAL);
        top.setGravity(Gravity.CENTER_VERTICAL);

        TextView t = new TextView(getContext());
        t.setText(label);
        t.setTextColor(C_TEXT);
        t.setTextSize(12.5f);
        top.addView(t, new LayoutParams(0, LayoutParams.WRAP_CONTENT, 1f));

        TextView val = new TextView(getContext());
        int cur = LiveState.getInt(key, def);
        val.setText(String.valueOf(cur));
        val.setTextColor(C_CYAN);
        val.setTextSize(12f);
        val.setTypeface(Typeface.MONOSPACE);
        top.addView(val);

        top.addView(makeSaveButton(() -> LiveState.commitInt(key)));

        c.addView(top);

        NeonSlider sl = new NeonSlider(getContext(), min, max, cur);
        sl.setOnProgressListener(v -> {
            val.setText(String.valueOf(v));
            LiveState.setInt(key, v);
            pendingKey = key;
            pendingVal = v;
            seekHandler.removeCallbacks(sendRunnable);
            seekHandler.postDelayed(sendRunnable, SEEK_DEBOUNCE);
        });
        LayoutParams slp = new LayoutParams(LayoutParams.MATCH_PARENT, LayoutParams.WRAP_CONTENT);
        slp.topMargin = dp(2);
        c.addView(sl, slp);

        content.addView(c);
    }

    private View makeSaveButton(Runnable onSave) {
        TextView b = new TextView(getContext());
        b.setText("✓");
        b.setTextColor(C_TEXT);
        b.setTextSize(10f);
        b.setGravity(Gravity.CENTER);
        GradientDrawable g = new GradientDrawable();
        g.setShape(GradientDrawable.OVAL);
        g.setColor(0xFF0A5A2A);
        g.setStroke(dp(1), C_SUCCESS);
        b.setBackground(g);
        b.setClickable(true);
        LayoutParams lp = new LayoutParams(dp(26), dp(26));
        lp.leftMargin = dp(8);
        b.setLayoutParams(lp);
        b.setOnClickListener(v -> {
            onSave.run();
            b.animate().scaleX(1.18f).scaleY(1.18f).setDuration(110)
                .withEndAction(() -> b.animate().scaleX(1f).scaleY(1f).setDuration(110).start())
                .start();
        });
        return b;
    }

    private void addAction(String label, int color, View.OnClickListener l) {
        TextView b = new TextView(getContext());
        b.setText(label);
        b.setTextColor(C_TEXT);
        b.setTextSize(12.5f);
        b.setTypeface(Typeface.create("sans-serif-medium", Typeface.NORMAL));
        b.setGravity(Gravity.CENTER);
        b.setLetterSpacing(0.05f);
        GradientDrawable g = new GradientDrawable();
        g.setCornerRadius(dp(10));
        g.setColor(color);
        g.setStroke(dp(1), C_CARD_LINE);
        b.setBackground(g);
        b.setClickable(true);
        b.setOnClickListener(l);
        LayoutParams lp = new LayoutParams(LayoutParams.MATCH_PARENT, dp(44));
        lp.topMargin = dp(4);
        lp.bottomMargin = dp(4);
        content.addView(b, lp);
    }

    private void buildEsp() {
        section("Players");
        addToggle("esp_players",  "Player ESP",        "Master switch for player overlay");
        addToggle("esp_box",      "Box",               "2D bounding box");
        addToggle("esp_name",     "Name",              "Player name + distance");
        addToggle("esp_health",   "Health bar",        "Vertical HP bar");
        addToggle("esp_lines",    "Snag lines",        "Line to crosshair");

        section("World");
        addToggle("esp_loot",     "Loot ESP",          "Weapons and crates");
        addToggle("esp_egg",      "Lv4 Egg ESP",       "Level-4 armor eggs (gold ring)");
        addToggle("esp_vehicles", "Vehicles ESP",      "Cars, bikes, boats");

        section("Ranges");
        addSeek("esp_max_dist",  50, 250, 150, "Players distance (m)");
        addSeek("esp_loot_dist", 50, 250, 150, "Loot distance (m)");
        addSeek("esp_veh_dist",  50, 250, 200, "Vehicle distance (m)");
    }

    private void buildAim() {
        section("Aimbot");
        addToggle("aim_enabled",      "Enable aimbot",     "Pull crosshair to target");
        addToggle("aim_head",         "Target head",       "Bone 8 — head");
        addToggle("aim_chest",        "Target chest",      "Bone 5 — chest");
        addToggle("aim_players_only", "Players only",      "Skip bots");

        section("Tuning");
        addSeek("aim_max_dist", 30, 120, 60, "Aim max distance (m)");
        addSeek("aim_fov",      5, 90, 15, "FOV °");

        section("Calibration");
        addAction("Flip aim sign", 0xFF1A1F2E, v -> AgentBridge.flipAimSign());
    }

    private void buildMisc() {
        section("Radar");
        addToggle("radar", "Radar", "Top-right mini-map");
        addSeek("radar_range", 50, 500, 250, "Radar range (m)");

        section("Stealth");
        addToggle("stealth_hidden", "Panic hide", "Instantly hide ESP + radar");

        section("Camera");
        addToggle("ipad_fov_enabled", "iPad FOV", "Apply custom FOV; off restores default");
        addSeek("ipad_fov", 80, 110, 90, "Camera FOV");

        section("Tools");
        addAction("Dump offsets", 0xFF0A2A5A, v -> AgentBridge.dumpOffsets());
    }

    private void applyFeature(String key, boolean on) {
        switch (key) {
            case "aim_enabled":       AgentBridge.setAim(on); break;
            case "aim_players_only":  AgentBridge.setAimPlayersOnly(on); break;
            case "aim_head":
            case "aim_chest": {
                boolean head = LiveState.getBool("aim_head", true);
                boolean chest = LiveState.getBool("aim_chest", false);
                int tgt = (head && chest) ? 2 : (chest ? 1 : (head ? 0 : -1));
                AgentBridge.setAimTarget(tgt);
                break;
            }
            case "ipad_fov_enabled":  AgentBridge.setCameraFovEnabled(on); break;
            case "esp_players":       AgentBridge.setEspPlayers(on); break;
            case "esp_box":           AgentBridge.setEspBox(on); break;
            case "esp_name":          AgentBridge.setEspName(on); break;
            case "esp_health":        AgentBridge.setEspHealth(on); break;
            case "esp_lines":         AgentBridge.setEspLines(on); break;
            case "esp_loot":          AgentBridge.setEspLoot(on); break;
            case "esp_egg":           AgentBridge.setEspEgg(on); break;
            case "esp_vehicles":      AgentBridge.setEspVehicles(on); break;
            case "radar":             AgentBridge.setRadar(on); break;
            case "stealth_hidden":    AgentBridge.setStealthHidden(on); break;
            default: break;
        }
        EspCanvas.forceInvalidate();
        RadarView.forceInvalidate();
    }

    private void installDrag(TextView handle) {
        handle.setOnTouchListener(new OnTouchListener() {
            float downX, downY;
            int startX, startY;
            @Override public boolean onTouch(View v, MotionEvent ev) {
                switch (ev.getAction()) {
                    case MotionEvent.ACTION_DOWN:
                        downX = ev.getRawX(); downY = ev.getRawY();
                        if (lp != null) { startX = lp.x; startY = lp.y; }
                        return true;
                    case MotionEvent.ACTION_MOVE:
                        if (lp != null) {
                            lp.x = startX + (int)(ev.getRawX() - downX);
                            lp.y = startY + (int)(ev.getRawY() - downY);
                            wm.updateViewLayout(ModMenuView.this, lp);
                        }
                        return true;
                }
                return false;
            }
        });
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
        ui.removeCallbacks(fadeRunnable);
        ui.postDelayed(fadeRunnable, FADE_DELAY);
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
        bubble.setGravity(Gravity.CENTER);
        GradientDrawable g = new GradientDrawable();
        g.setShape(GradientDrawable.OVAL);
        g.setColors(new int[]{C_CYAN, C_PURPLE});
        g.setStroke(dp(2), 0xFFFFFFFF);
        bubble.setBackground(g);
        LayoutParams blpInner = new LayoutParams(dp(56), dp(56));
        bubble.setLayoutParams(blpInner);

        TextView t = new TextView(ctx);
        t.setText("P");
        t.setTextColor(Color.WHITE);
        t.setTextSize(20f);
        t.setTypeface(Typeface.create("sans-serif-medium", Typeface.NORMAL));
        t.setGravity(Gravity.CENTER);
        bubble.addView(t, new LayoutParams(LayoutParams.MATCH_PARENT, LayoutParams.MATCH_PARENT));

        bubble.setOnClickListener(v -> restore());

        WindowManager.LayoutParams blp = new WindowManager.LayoutParams(
                WindowManager.LayoutParams.WRAP_CONTENT,
                WindowManager.LayoutParams.WRAP_CONTENT,
                WindowManager.LayoutParams.TYPE_APPLICATION_OVERLAY,
                WindowManager.LayoutParams.FLAG_NOT_FOCUSABLE
                        | WindowManager.LayoutParams.FLAG_LAYOUT_NO_LIMITS,
                android.graphics.PixelFormat.TRANSLUCENT);
        blp.gravity = Gravity.TOP | Gravity.START;
        blp.x = dp(20); blp.y = dp(200);
        wm.addView(bubble, blp);
    }

    private void removeBubble() {
        if (bubble == null) return;
        try { wm.removeView(bubble); } catch (Throwable ignored) {}
        bubble = null;
    }

    @Override protected void onDetachedFromWindow() {
        ui.removeCallbacks(fadeRunnable);
        ui.removeCallbacks(diagUpdater);
        seekHandler.removeCallbacksAndMessages(null);
        removeBubble();
        super.onDetachedFromWindow();
    }
}
