package com.phantom.loader;
import android.app.Activity;
import android.app.AlertDialog;
import android.content.Intent;
import android.content.pm.PackageManager;
import android.graphics.Color;
import android.graphics.drawable.GradientDrawable;
import android.net.Uri;
import android.os.Build;
import android.os.Bundle;
import android.provider.Settings;
import android.view.Gravity;
import android.widget.Button;
import android.widget.LinearLayout;
import android.widget.TextView;
import android.widget.Toast;
import java.util.List;
public class MainActivity extends Activity {
    private static final int REQ_OVERLAY = 1001, REQ_NOTIF = 1002;
    private String pendingPkg;
    @Override protected void onCreate(Bundle b) {
        super.onCreate(b);
        LinearLayout root = new LinearLayout(this);
        root.setOrientation(LinearLayout.VERTICAL);
        root.setGravity(Gravity.CENTER);
        root.setPadding(80, 80, 80, 80);
        root.setBackground(new GradientDrawable(GradientDrawable.Orientation.TL_BR,
            new int[]{ 0xFF0A0E14, 0xFF1A1F2E, 0xFF2A1F3D }));
        TextView title = new TextView(this);
        title.setText("PHANTOM");
        title.setTextSize(42f);
        title.setTextColor(0xFF00E5FF);
        title.setGravity(Gravity.CENTER);
        title.setPadding(0, 0, 0, 40);
        root.addView(title);
        Button openGame = makeButton("افتح اللعبة  ·  Open Game");
        openGame.setOnClickListener(v -> pickAndLaunch());
        root.addView(openGame, new LinearLayout.LayoutParams(
            LinearLayout.LayoutParams.MATCH_PARENT, 180));
        setContentView(root);
    }
    private Button makeButton(String text) {
        Button b = new Button(this);
        b.setText(text);
        b.setTextSize(20f);
        b.setTextColor(Color.WHITE);
        b.setAllCaps(false);
        GradientDrawable g = new GradientDrawable();
        g.setCornerRadius(24f);
        g.setColors(new int[]{ 0xFF00E5FF, 0xFF7C4DFF });
        b.setBackground(g);
        return b;
    }
    private void pickAndLaunch() {
        List<String> pkgs = PhantomApp.findAllPubgPackages(this);
        if (pkgs.isEmpty()) { Toast.makeText(this, "PUBG not installed", Toast.LENGTH_SHORT).show(); return; }
        if (pkgs.size() == 1) { pendingPkg = pkgs.get(0); checkPermissions(); return; }
        String[] arr = pkgs.toArray(new String[0]);
        new AlertDialog.Builder(this).setTitle("اختر نسخة اللعبة")
            .setItems(arr, (d, which) -> { pendingPkg = arr[which]; checkPermissions(); }).show();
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
            startActivityForResult(new Intent(Settings.ACTION_MANAGE_OVERLAY_PERMISSION,
                Uri.parse("package:" + getPackageName())), REQ_OVERLAY);
        } else startAndLaunch();
    }
    @Override public void onRequestPermissionsResult(int req, String[] perms, int[] res) {
        super.onRequestPermissionsResult(req, perms, res);
        if (req == REQ_NOTIF) requestOverlayThenLaunch();
    }
    @Override protected void onActivityResult(int req, int res, Intent d) {
        super.onActivityResult(req, res, d);
        if (req != REQ_OVERLAY) return;
        if (Settings.canDrawOverlays(this)) startAndLaunch();
        else Toast.makeText(this, "Overlay permission required", Toast.LENGTH_SHORT).show();
    }
    private void startAndLaunch() {
        if (pendingPkg == null) pendingPkg = PhantomApp.findPubgPackage(this);
        if (pendingPkg == null) { Toast.makeText(this, "PUBG not found", Toast.LENGTH_SHORT).show(); return; }
        Intent svc = new Intent(this, OverlayService.class);
        svc.putExtra("target_pkg", pendingPkg);
        startForegroundService(svc);
        if (!SandboxLauncher.launch(this, pendingPkg)) {
            Toast.makeText(this, "Launch failed: " + pendingPkg, Toast.LENGTH_LONG).show();
            stopService(svc);
        }
    }
}
