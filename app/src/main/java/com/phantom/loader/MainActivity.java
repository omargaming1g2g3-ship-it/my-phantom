// language: Java, file: app/src/main/java/com/phantom/loader/MainActivity.java
package com.phantom.loader;

import android.app.Activity;
import android.app.AlertDialog;
import android.content.Intent;
import android.content.pm.PackageManager;
import android.content.res.ColorStateList;
import android.graphics.Color;
import android.graphics.Typeface;
import android.graphics.drawable.GradientDrawable;
import android.graphics.drawable.RippleDrawable;
import android.net.Uri;
import android.os.Build;
import android.os.Bundle;
import android.provider.Settings;
import android.view.Gravity;
import android.widget.Button;
import android.widget.FrameLayout;
import android.widget.LinearLayout;
import android.widget.TextView;
import android.widget.Toast;

import java.util.List;

public class MainActivity extends Activity {
    private static final int REQ_OVERLAY = 1001, REQ_NOTIF = 1002;
    private String pendingPkg;
    private float d;

    private static final String PKG_GLOBAL = "com.tencent.ig";
    private static final String PKG_FLASH  = "com.tencent.igfit";

    private int dp(float v) { return (int)(v * d + 0.5f); }

    @Override protected void onCreate(Bundle b) {
        super.onCreate(b);
        try {
            d = getResources().getDisplayMetrics().density;
            buildFullUi();
        } catch (Throwable t) {
            android.util.Log.e("PhantomMain", "UI build failed", t);
            showFallbackUi(t);
        }
    }

    private void buildFullUi() {
        FrameLayout root = new FrameLayout(this);
        root.setBackgroundColor(0xFF05070B);

        android.view.View glow = new android.view.View(this);
        GradientDrawable gd = new GradientDrawable();
        gd.setGradientType(GradientDrawable.RADIAL_GRADIENT);
        gd.setColors(new int[]{0x2A00E5FF, 0x0000E5FF});
        gd.setGradientRadius(dp(400));
        glow.setBackground(gd);
        FrameLayout.LayoutParams glp = new FrameLayout.LayoutParams(dp(700), dp(700));
        glp.gravity = Gravity.CENTER;
        root.addView(glow, glp);

        LinearLayout col = new LinearLayout(this);
        col.setOrientation(LinearLayout.VERTICAL);
        col.setGravity(Gravity.CENTER_HORIZONTAL);

        TextView logo = new TextView(this);
        logo.setText("PHANTOM");
        logo.setTextColor(0xFFE8ECF5);
        logo.setTextSize(56f);
        logo.setLetterSpacing(0.35f);
        logo.setTypeface(Typeface.create("sans-serif-light", Typeface.NORMAL));
        logo.setShadowLayer(dp(18), 0, 0, 0xFF00E5FF);
        col.addView(logo);

        android.view.View line = new android.view.View(this);
        GradientDrawable lg = new GradientDrawable(
                GradientDrawable.Orientation.LEFT_RIGHT,
                new int[]{0x0000E5FF, 0xFF00E5FF, 0x0000E5FF});
        line.setBackground(lg);
        LinearLayout.LayoutParams llp = new LinearLayout.LayoutParams(dp(240), dp(2));
        llp.topMargin = dp(6);
        col.addView(line, llp);

        TextView sub = new TextView(this);
        sub.setText("SELECT VERSION");
        sub.setTextColor(0xFF4A5468);
        sub.setTextSize(11f);
        sub.setLetterSpacing(0.6f);
        sub.setPadding(0, dp(14), 0, dp(50));
        col.addView(sub);

        Button global = makeButton("Global  ·  العالمية");
        global.setOnClickListener(v -> launchSpecific(PKG_GLOBAL));
        LinearLayout.LayoutParams gLp = new LinearLayout.LayoutParams(dp(260), dp(60));
        gLp.bottomMargin = dp(16);
        col.addView(global, gLp);

        Button flash = makeButton("FLASH  ·  الفلاش");
        flash.setOnClickListener(v -> launchSpecific(PKG_FLASH));
        col.addView(flash, new LinearLayout.LayoutParams(dp(260), dp(60)));

        TextView foot = new TextView(this);
        foot.setText("v1.0  ·  forged by Kai");
        foot.setTextColor(0xFF4A5468);
        foot.setTextSize(10f);
        foot.setPadding(0, dp(34), 0, 0);
        col.addView(foot);

        root.addView(col, new FrameLayout.LayoutParams(
                FrameLayout.LayoutParams.WRAP_CONTENT,
                FrameLayout.LayoutParams.WRAP_CONTENT,
                Gravity.CENTER));
        setContentView(root);
    }

    private Button makeButton(String text) {
        Button b = new Button(this);
        b.setText(text);
        b.setTextColor(Color.WHITE);
        b.setTextSize(15f);
        b.setAllCaps(false);
        b.setLetterSpacing(0.05f);
        b.setTypeface(Typeface.create("sans-serif-medium", Typeface.NORMAL));

        GradientDrawable g = new GradientDrawable(
                GradientDrawable.Orientation.LEFT_RIGHT,
                new int[]{0xFF00E5FF, 0xFF7C4DFF});
        g.setCornerRadius(dp(18));

        RippleDrawable rd = new RippleDrawable(
                ColorStateList.valueOf(0x44FFFFFF), g, null);
        b.setBackground(rd);
        b.setElevation(dp(8));
        return b;
    }

    private void launchSpecific(String pkg) {
        if (!isInstalled(pkg)) {
            Toast.makeText(this, "Not installed: " + pkg, Toast.LENGTH_LONG).show();
            return;
        }
        pendingPkg = pkg;
        checkPermissions();
    }

    private boolean isInstalled(String pkg) {
        try {
            getPackageManager().getApplicationInfo(pkg, 0);
            return true;
        } catch (Throwable t) {
            return false;
        }
    }

    private void checkPermissions() {
        if (Build.VERSION.SDK_INT >= 33) {
            if (checkSelfPermission("android.permission.POST_NOTIFICATIONS")
                    != PackageManager.PERMISSION_GRANTED) {
                requestPermissions(new String[]{"android.permission.POST_NOTIFICATIONS"}, REQ_NOTIF);
                return;
            }
        }
        requestOverlayThenLaunch();
    }

    private void requestOverlayThenLaunch() {
        if (!Settings.canDrawOverlays(this)) {
            startActivityForResult(new Intent(
                    Settings.ACTION_MANAGE_OVERLAY_PERMISSION,
                    Uri.parse("package:" + getPackageName())), REQ_OVERLAY);
        } else startAndLaunch();
    }

    @Override public void onRequestPermissionsResult(int req, String[] p, int[] r) {
        super.onRequestPermissionsResult(req, p, r);
        if (req == REQ_NOTIF) requestOverlayThenLaunch();
    }

    @Override protected void onActivityResult(int req, int res, Intent data) {
        super.onActivityResult(req, res, data);
        if (req != REQ_OVERLAY) return;
        if (Settings.canDrawOverlays(this)) startAndLaunch();
        else Toast.makeText(this, "Overlay permission required", Toast.LENGTH_SHORT).show();
    }

    private void startAndLaunch() {
        if (pendingPkg == null) {
            Toast.makeText(this, "No version selected", Toast.LENGTH_SHORT).show();
            return;
        }
        try {
            Intent svc = new Intent(this, OverlayService.class);
            svc.putExtra("target_pkg", pendingPkg);
            startForegroundService(svc);
            if (!SandboxLauncher.launch(this, pendingPkg)) {
                Toast.makeText(this, "Launch failed: " + pendingPkg, Toast.LENGTH_LONG).show();
                stopService(svc);
            }
        } catch (Throwable t) {
            Toast.makeText(this,
                "Launch error: " + t.getClass().getSimpleName(),
                Toast.LENGTH_LONG).show();
        }
    }

    private void showFallbackUi(Throwable t) {
        try {
            TextView tv = new TextView(this);
            tv.setText("PHANTOM\n\nInit error:\n" + t.getClass().getSimpleName()
                    + "\n" + String.valueOf(t.getMessage()));
            tv.setTextColor(Color.WHITE);
            tv.setBackgroundColor(Color.BLACK);
            tv.setTextSize(16f);
            tv.setPadding(48, 48, 48, 48);
            setContentView(tv);
        } catch (Throwable ignored) {}
    }
}
