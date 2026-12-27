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

        // radial glow behind logo
        android.view.View glow = new android.view.View(this);
        GradientDrawable gd = new GradientDrawable();
        gd.setGradientType(GradientDrawable.RADIAL_GRADIENT);
        gd.setColors(new int[]{0x2A00E5FF, 0x0000E5FF});
        gd.setGradientRadius(dp(400));
        glow.setBackground(gd);
        FrameLayout.LayoutParams glp = new FrameLayout.LayoutParams(dp(700), dp(700));
        glp.gravity = Gravity.CENTER;
        root.addView(glow, glp);

        // secondary purple glow lower
        android.view.View glow2 = new android.view.View(this);
        GradientDrawable gd2 = new GradientDrawable();
        gd2.setGradientType(GradientDrawable.RADIAL_GRADIENT);
        gd2.setColors(new int[]{0x337C4DFF, 0x007C4DFF});
        gd2.setGradientRadius(dp(320));
        glow2.setBackground(gd2);
        FrameLayout.LayoutParams glp2 = new FrameLayout.LayoutParams(dp(600), dp(600));
        glp2.gravity = Gravity.BOTTOM | Gravity.END;
        glp2.rightMargin = -dp(100);
        glp2.bottomMargin = -dp(100);
        root.addView(glow2, glp2);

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
        sub.setText("NEXT-GEN OVERLAY");
        sub.setTextColor(0xFF4A5468);
        sub.setTextSize(11f);
        sub.setLetterSpacing(0.6f);
        sub.setTypeface(Typeface.create("sans-serif-medium", Typeface.NORMAL));
        sub.setPadding(0, dp(14), 0, 0);
        col.addView(sub);

        android.view.View spacer = new android.view.View(this);
        col.addView(spacer, new LinearLayout.LayoutParams(1, dp(110)));

        Button open = makePrimaryButton("افتح اللعبة  ·  Open Game");
        open.setOnClickListener(v -> pickAndLaunch());
        LinearLayout.LayoutParams obLp = new LinearLayout.LayoutParams(dp(260), dp(60));
        col.addView(open, obLp);

        TextView foot = new TextView(this);
        foot.setText("v1.0  ·  forged by Kai");
        foot.setTextColor(0xFF4A5468);
        foot.setTextSize(10f);
        foot.setLetterSpacing(0.3f);
        foot.setPadding(0, dp(34), 0, 0);
        col.addView(foot);

        root.addView(col, new FrameLayout.LayoutParams(
                FrameLayout.LayoutParams.WRAP_CONTENT,
                FrameLayout.LayoutParams.WRAP_CONTENT,
                Gravity.CENTER));
        setContentView(root);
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
        } catch (Throwable ignored) {
            // Last resort — nothing more we can do
        }
    }

    private Button makePrimaryButton(String text) {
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

    private void pickAndLaunch() {
        List<String> pkgs = PhantomApp.findAllPubgPackages(this);
        if (pkgs.isEmpty()) {
            Toast.makeText(this, "PUBG not installed", Toast.LENGTH_SHORT).show();
            return;
        }
        if (pkgs.size() == 1) {
            pendingPkg = pkgs.get(0);
            checkPermissions();
            return;
        }
        String[] arr = pkgs.toArray(new String[0]);
        new AlertDialog.Builder(this)
                .setTitle("اختر نسخة اللعبة")
                .setItems(arr, (dd, which) -> {
                    pendingPkg = arr[which];
                    checkPermissions();
                }).show();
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
        if (pendingPkg == null) pendingPkg = PhantomApp.findPubgPackage(this);
        if (pendingPkg == null) {
            Toast.makeText(this, "PUBG not found", Toast.LENGTH_SHORT).show();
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
}
