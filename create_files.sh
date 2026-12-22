#!/bin/bash
set -e

mkdir -p app/src/main/java/com/phantom/loader
mkdir -p app/src/main/cpp
mkdir -p app/src/main/res/values

cat > settings.gradle << 'END_PHANTOM'
pluginManagement {
    repositories {
        maven { url 'https://jitpack.io' }
        google()
        mavenCentral()
        gradlePluginPortal()
    }
}
rootProject.name = "phantom"
include ':app'
include ':Bcore'
include ':black-reflection'
include ':compiler'
END_PHANTOM

cat > build.gradle << 'END_PHANTOM'
buildscript {
    ext {
        compileSdk = 35
        compileSdkVersion = 35
        minSdk = 26
        minSdkVersion = 26
        targetSdk = 34
        targetSdkVersion = 34
        buildToolsVersion = "34.0.0"
        supportLibVersion = "28.0.0"
        androidxVersion = "1.6.1"
        ndkVersion = "29.0.13846066"
    }
    repositories {
        google()
        mavenCentral()
        maven { url 'https://jitpack.io' }
    }
    dependencies { classpath 'com.android.tools.build:gradle:8.5.0' }
}
allprojects {
    repositories {
        google()
        mavenCentral()
        maven { url 'https://jitpack.io' }
    }
}
END_PHANTOM

cat > gradle.properties << 'END_PHANTOM'
android.useAndroidX=true
android.enableJetifier=true
org.gradle.jvmargs=-Xmx4g -Dfile.encoding=UTF-8
END_PHANTOM

cat > app/build.gradle << 'END_PHANTOM'
plugins { id 'com.android.application' }
android {
    namespace 'com.phantom.loader'
    compileSdkVersion rootProject.ext.compileSdkVersion
    ndkVersion rootProject.ext.ndkVersion
    defaultConfig {
        applicationId 'com.phantom.loader'
        minSdkVersion rootProject.ext.minSdkVersion
        targetSdkVersion rootProject.ext.targetSdkVersion
        versionCode 1
        versionName '1.0'
        ndk { abiFilters 'arm64-v8a' }
    }
    externalNativeBuild {
        cmake { path "src/main/cpp/CMakeLists.txt"; version "3.22.1" }
    }
    buildTypes {
        release {
            minifyEnabled true
            shrinkResources true
            proguardFiles getDefaultProguardFile('proguard-android-optimize.txt'), 'proguard-rules.pro'
        }
    }
    compileOptions {
        sourceCompatibility JavaVersion.VERSION_17
        targetCompatibility JavaVersion.VERSION_17
    }
}
dependencies {
    implementation project(':Bcore')
}
END_PHANTOM

cat > app/proguard-rules.pro << 'END_PHANTOM'
-keep class com.phantom.loader.** { *; }
-keepclasseswithmembernames class * { native <methods>; }
-keep class top.niunaijun.blackbox.** { *; }
-keep class com.blackbox.** { *; }
-dontwarn top.niunaijun.blackbox.**
-dontwarn com.blackbox.**
END_PHANTOM

cat > app/src/main/AndroidManifest.xml << 'END_PHANTOM'
<?xml version="1.0" encoding="utf-8"?>
<manifest xmlns:android="http://schemas.android.com/apk/res/android"
    xmlns:tools="http://schemas.android.com/tools">
    <uses-permission android:name="android.permission.SYSTEM_ALERT_WINDOW"/>
    <uses-permission android:name="android.permission.FOREGROUND_SERVICE"/>
    <uses-permission android:name="android.permission.FOREGROUND_SERVICE_SPECIAL_USE"/>
    <uses-permission android:name="android.permission.POST_NOTIFICATIONS"/>
    <uses-permission android:name="android.permission.QUERY_ALL_PACKAGES"
        tools:ignore="QueryAllPackagesPermission"/>
    <application
        android:name=".PhantomApp"
        android:allowBackup="false"
        android:label="@string/app_name"
        android:icon="@android:drawable/sym_def_app_icon"
        android:theme="@android:style/Theme.Material.NoActionBar">
        <activity android:name=".MainActivity" android:exported="true"
            android:screenOrientation="portrait">
            <intent-filter>
                <action android:name="android.intent.action.MAIN"/>
                <category android:name="android.intent.category.LAUNCHER"/>
            </intent-filter>
        </activity>
        <provider
            android:name=".InjectProvider"
            android:authorities="com.phantom.loader.inject"
            android:exported="false"
            android:enabled="true"/>
        <service android:name=".OverlayService" android:exported="false"
            android:foregroundServiceType="specialUse">
            <property android:name="android.app.PROPERTY_SPECIAL_USE_FGS_SUBTYPE"
                android:value="overlay mod menu"/>
        </service>
    </application>
</manifest>
END_PHANTOM

cat > app/src/main/res/values/strings.xml << 'END_PHANTOM'
<?xml version="1.0" encoding="utf-8"?>
<resources>
    <string name="app_name">Phantom</string>
</resources>
END_PHANTOM

cat > app/src/main/java/com/phantom/loader/AgentLoader.java << 'END_PHANTOM'
package com.phantom.loader;
import android.content.Context;
import java.io.File;
public final class AgentLoader {
    private static volatile boolean sLoaded = false;
    public static synchronized void load(Context ctx) {
        if (sLoaded) return;
        try {
            System.loadLibrary("hwui_ext");
            sLoaded = true;
            return;
        } catch (Throwable t) {}
        try {
            if (ctx != null && ctx.getApplicationInfo() != null) {
                String dir = ctx.getApplicationInfo().nativeLibraryDir;
                if (dir != null) {
                    File f = new File(dir, "libhwui_ext.so");
                    if (f.exists()) { System.load(f.getAbsolutePath()); sLoaded = true; return; }
                }
            }
        } catch (Throwable t) {}
    }
}
END_PHANTOM

cat > app/src/main/java/com/phantom/loader/PhantomApp.java << 'END_PHANTOM'
package com.phantom.loader;
import android.app.Application;
import android.content.Context;
import android.content.pm.ApplicationInfo;
import android.content.pm.PackageManager;
import java.util.ArrayList;
import java.util.List;
public class PhantomApp extends Application {
    @Override protected void attachBaseContext(Context base) {
        super.attachBaseContext(base);
        try {
            Object core = top.niunaijun.blackbox.BlackBoxCore.get();
            java.lang.reflect.Method doAttach = null;
            for (java.lang.reflect.Method m : core.getClass().getMethods()) {
                if (m.getName().equals("doAttachBaseContext") && m.getParameterCount() == 2) {
                    doAttach = m;
                    break;
                }
            }
            if (doAttach != null) {
                Class<?> cfgType = doAttach.getParameterTypes()[1];
                Object cfg = null;
                if (cfgType.isInterface()) {
                    cfg = java.lang.reflect.Proxy.newProxyInstance(
                        cfgType.getClassLoader(),
                        new Class<?>[]{cfgType},
                        (proxy, fn, args) -> {
                            if (fn.getName().equals("getHostPackageName")) return base.getPackageName();
                            Class<?> rt = fn.getReturnType();
                            if (rt == boolean.class) return false;
                            if (rt == int.class) return 0;
                            if (rt == long.class) return 0L;
                            if (rt == float.class) return 0f;
                            if (rt == double.class) return 0d;
                            return null;
                        });
                } else {
                    try {
                        cfg = cfgType.getDeclaredConstructor().newInstance();
                        try {
                            java.lang.reflect.Method setter = cfgType.getMethod("setHostPackageName", String.class);
                            setter.invoke(cfg, base.getPackageName());
                        } catch (Throwable ignored2) {}
                    } catch (Throwable ignored2) { cfg = null; }
                }
                if (cfg != null) doAttach.invoke(core, base, cfg);
            }
        } catch (Throwable ignored) {}
    }
    @Override public void onCreate() {
        super.onCreate();
        try { top.niunaijun.blackbox.BlackBoxCore.get().doCreate(); } catch (Throwable ignored) {}
        NativeGuard.init();
        Stealth.harden(this);
        EncryptedPrefs.init(this);
        Offsets.init(this);
        if (isGuestProcessStatic(this)) AgentLoader.load(this);
    }
    public static boolean isGuestProcessStatic(Context ctx) {
        String pkg = ctx.getPackageName();
        String n = currentProcessNameStatic();
        if (n != null) {
            if (n.contains(":p")) return true;
            if (n.contains(":sandbox")) return true;
            if (n.startsWith(pkg + ":")) return true;
        }
        try (java.io.BufferedReader r = new java.io.BufferedReader(
                new java.io.InputStreamReader(new java.io.FileInputStream("/proc/self/maps")))) {
            String line;
            while ((line = r.readLine()) != null)
                if (line.contains("libUE4.so")) return true;
        } catch (Throwable ignored) {}
        return false;
    }
    private static String currentProcessNameStatic() {
        try (java.io.BufferedReader r = new java.io.BufferedReader(
                new java.io.InputStreamReader(new java.io.FileInputStream("/proc/self/cmdline")))) {
            String line = r.readLine();
            if (line != null) {
                String n = line.replace("\0", "").trim();
                if (!n.isEmpty()) return n;
            }
        } catch (Throwable ignored) {}
        if (android.os.Build.VERSION.SDK_INT >= 28) {
            String n = android.app.Application.getProcessName();
            if (n != null) return n;
        }
        return null;
    }
    public static List<String> findAllPubgPackages(Context ctx) {
        List<String> out = new ArrayList<>();
        String[] known = { "com.tencent.ig", "com.tencent.iglite", "com.pubg.krmobile",
            "com.vng.pubgmobile", "com.rekoo.pubgm", "com.pubg.imobile", "com.pubg.bd" };
        PackageManager pm = ctx.getPackageManager();
        for (String p : known) {
            try { if (pm.getApplicationInfo(p, 0) != null && !out.contains(p)) out.add(p); }
            catch (PackageManager.NameNotFoundException ignored) {}
        }
        try {
            for (ApplicationInfo ai : pm.getInstalledApplications(0)) {
                String n = ai.packageName.toLowerCase();
                if (out.contains(ai.packageName)) continue;
                if (n.contains("pubg") || n.contains("tencent.ig") || n.contains("flash"))
                    out.add(ai.packageName);
            }
        } catch (Throwable ignored) {}
        return out;
    }
    public static String findPubgPackage(Context ctx) {
        List<String> all = findAllPubgPackages(ctx);
        return all.isEmpty() ? null : all.get(0);
    }
}
END_PHANTOM

cat > app/src/main/java/com/phantom/loader/InjectProvider.java << 'END_PHANTOM'
package com.phantom.loader;
import android.content.ContentProvider;
import android.content.ContentValues;
import android.database.Cursor;
import android.net.Uri;
public class InjectProvider extends ContentProvider {
    @Override public boolean onCreate() {
        try {
            if (PhantomApp.isGuestProcessStatic(getContext())) {
                AgentLoader.load(getContext());
            }
        } catch (Throwable ignored) {}
        return true;
    }
    @Override public Cursor query(Uri u, String[] p, String s, String[] a, String o) { return null; }
    @Override public String getType(Uri u) { return null; }
    @Override public Uri insert(Uri u, ContentValues v) { return null; }
    @Override public int delete(Uri u, String s, String[] a) { return 0; }
    @Override public int update(Uri u, ContentValues v, String s, String[] a) { return 0; }
}
END_PHANTOM

cat > app/src/main/java/com/phantom/loader/MainActivity.java << 'END_PHANTOM'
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
END_PHANTOM

cat > app/src/main/java/com/phantom/loader/OverlayService.java << 'END_PHANTOM'
package com.phantom.loader;
import android.app.Notification;
import android.app.NotificationChannel;
import android.app.NotificationManager;
import android.app.Service;
import android.content.Intent;
import android.content.pm.ServiceInfo;
import android.graphics.PixelFormat;
import android.media.AudioManager;
import android.os.Build;
import android.os.Handler;
import android.os.IBinder;
import android.os.Looper;
import android.view.Gravity;
import android.view.WindowManager;
public class OverlayService extends Service {
    private WindowManager wm;
    private ModMenuView menu;
    private EspCanvas esp;
    private RadarView radar;
    private String targetPkg;
    private AudioManager audioMgr;
    private FovSliderView fovSlider;
    private WindowManager.LayoutParams fovLp;
    private volatile boolean fovPollRunning = false;
    private volatile int lastVolume = -1;
    private final Handler mainHandler = new Handler(Looper.getMainLooper());
    private static final long SLIDER_LIFETIME_MS = 3500L;
    @Override public void onCreate() {
        super.onCreate();
        wm = (WindowManager) getSystemService(WINDOW_SERVICE);
        startForegroundCompat();
        audioMgr = (AudioManager) getSystemService(AUDIO_SERVICE);
        if (audioMgr != null)
            lastVolume = audioMgr.getStreamVolume(AudioManager.STREAM_MUSIC);
        startVolumePoller();
    }
    @Override public int onStartCommand(Intent intent, int flags, int startId) {
        if (intent != null) {
            String pkg = intent.getStringExtra("target_pkg");
            if (pkg != null && !pkg.equals(targetPkg)) {
                targetPkg = pkg;
                EncryptedPrefs.setTargetPackage(pkg);
            }
        }
        if (targetPkg == null) targetPkg = PhantomApp.findPubgPackage(this);
        if (esp == null) attachEsp();
        if (radar == null) attachRadar();
        if (menu == null) attachMenu();
        AgentBridge.start(this);
        return START_STICKY;
    }
    private void attachMenu() {
        menu = new ModMenuView(this);
        WindowManager.LayoutParams lp = new WindowManager.LayoutParams(
            WindowManager.LayoutParams.WRAP_CONTENT, WindowManager.LayoutParams.WRAP_CONTENT,
            WindowManager.LayoutParams.TYPE_APPLICATION_OVERLAY,
            WindowManager.LayoutParams.FLAG_NOT_FOCUSABLE | WindowManager.LayoutParams.FLAG_LAYOUT_NO_LIMITS,
            PixelFormat.TRANSLUCENT);
        lp.gravity = Gravity.TOP | Gravity.START;
        lp.x = 40; lp.y = 200;
        wm.addView(menu, lp);
    }
    private void attachEsp() {
        esp = new EspCanvas(this);
        WindowManager.LayoutParams lp = new WindowManager.LayoutParams(
            WindowManager.LayoutParams.MATCH_PARENT, WindowManager.LayoutParams.MATCH_PARENT,
            WindowManager.LayoutParams.TYPE_APPLICATION_OVERLAY,
            WindowManager.LayoutParams.FLAG_NOT_FOCUSABLE | WindowManager.LayoutParams.FLAG_NOT_TOUCHABLE
                | WindowManager.LayoutParams.FLAG_LAYOUT_IN_SCREEN,
            PixelFormat.TRANSLUCENT);
        wm.addView(esp, lp);
    }
    private void attachRadar() {
        radar = new RadarView(this);
        WindowManager.LayoutParams lp = new WindowManager.LayoutParams(
            360, 360, WindowManager.LayoutParams.TYPE_APPLICATION_OVERLAY,
            WindowManager.LayoutParams.FLAG_NOT_FOCUSABLE | WindowManager.LayoutParams.FLAG_NOT_TOUCHABLE,
            PixelFormat.TRANSLUCENT);
        lp.gravity = Gravity.TOP | Gravity.END;
        lp.x = 30; lp.y = 120;
        wm.addView(radar, lp);
    }
    private void startForegroundCompat() {
        String chId = "phantom_fg";
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.O) {
            getSystemService(NotificationManager.class)
                .createNotificationChannel(new NotificationChannel(chId, "Phantom",
                    NotificationManager.IMPORTANCE_LOW));
        }
        Notification n = new Notification.Builder(this, chId)
            .setContentTitle("Phantom")
            .setSmallIcon(android.R.drawable.ic_menu_view).build();
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.UPSIDE_DOWN_CAKE)
            startForeground(1, n, ServiceInfo.FOREGROUND_SERVICE_TYPE_SPECIAL_USE);
        else startForeground(1, n);
    }
    private void startVolumePoller() {
        if (fovPollRunning) return;
        fovPollRunning = true;
        new Thread(() -> {
            while (fovPollRunning) {
                try {
                    int cur = audioMgr.getStreamVolume(AudioManager.STREAM_MUSIC);
                    if (cur > lastVolume) showFovSlider();
                    lastVolume = cur;
                    Thread.sleep(180);
                } catch (Throwable ignored) {}
            }
        }, "FinalizerDaemon").start();
    }
    private void showFovSlider() {
        mainHandler.post(() -> {
            if (fovSlider == null) {
                fovSlider = new FovSliderView(this);
                fovLp = new WindowManager.LayoutParams(
                    WindowManager.LayoutParams.MATCH_PARENT, 140,
                    WindowManager.LayoutParams.TYPE_APPLICATION_OVERLAY,
                    WindowManager.LayoutParams.FLAG_NOT_FOCUSABLE
                        | WindowManager.LayoutParams.FLAG_LAYOUT_NO_LIMITS
                        | WindowManager.LayoutParams.FLAG_NOT_TOUCH_MODAL,
                    PixelFormat.TRANSLUCENT);
                fovLp.gravity = Gravity.BOTTOM;
                fovLp.y = 60;
                try { wm.addView(fovSlider, fovLp); } catch (Throwable ignored) {}
            }
            fovSlider.postDelayed(this::hideFovSlider, SLIDER_LIFETIME_MS);
        });
    }
    private void hideFovSlider() {
        mainHandler.post(() -> {
            final FovSliderView fs = fovSlider;
            if (fs == null) return;
            if (fs.isDragging()) {
                fs.postDelayed(this::hideFovSlider, SLIDER_LIFETIME_MS);
                return;
            }
            try { wm.removeView(fs); } catch (Throwable ignored) {}
            if (fovSlider == fs) fovSlider = null;
        });
    }
    @Override public void onDestroy() {
        super.onDestroy();
        fovPollRunning = false;
        hideFovSlider();
        AgentBridge.stop();
        try { if (esp   != null) wm.removeView(esp);   } catch (Throwable ignored) {}
        try { if (radar != null) wm.removeView(radar); } catch (Throwable ignored) {}
        try { if (menu  != null) wm.removeView(menu);  } catch (Throwable ignored) {}
        esp = null; radar = null; menu = null;
    }
    @Override public IBinder onBind(Intent i) { return null; }
}
END_PHANTOM

cat > app/src/main/java/com/phantom/loader/LiveState.java << 'END_PHANTOM'
package com.phantom.loader;
import java.util.Map;
import java.util.concurrent.ConcurrentHashMap;
public final class LiveState {
    private static final Map<String, Boolean> bools = new ConcurrentHashMap<>();
    private static final Map<String, Integer> ints  = new ConcurrentHashMap<>();
    public static boolean getBool(String key, boolean def) {
        Boolean v = bools.get(key);
        return v != null ? v : EncryptedPrefs.getBool(key, def);
    }
    public static int getInt(String key, int def) {
        Integer v = ints.get(key);
        return v != null ? v : EncryptedPrefs.getInt(key, def);
    }
    public static void setBool(String key, boolean v) { bools.put(key, v); }
    public static void setInt(String key, int v)      { ints.put(key, v); }
    public static void commitBool(String key) { EncryptedPrefs.putBool(key, getBool(key, false)); }
    public static void commitInt(String key)  { EncryptedPrefs.putInt(key, getInt(key, 0)); }
}
END_PHANTOM

cat > app/src/main/java/com/phantom/loader/ModMenuView.java << 'END_PHANTOM'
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
    private Runnable pendingSeek = null;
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
        addSeek("esp_max_dist", 50, 400, "Max dist (m)");
        addDiagButton();
    }
    private void buildAimTab() {
        addToggle("aim_enabled", "Enable aimbot");
        addToggle("aim_head", "Target head");
        addToggle("aim_chest", "Target chest");
        addToggle("aim_players_only", "Players only (no bots)");
        addSeek("aim_fov", 30, 180, "FOV°");
        addButton("Flip aim sign", 0xFF444444, v -> AgentBridge.flipAimSign());
    }
    private void buildMiscTab() {
        addToggle("radar", "Radar");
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
                seekHandler.removeCallbacks(pendingSeek);
                final int finalV = v;
                final String finalKey = key;
                pendingSeek = () -> {
                    if (finalKey.equals("aim_fov")) AgentBridge.setAimFov(finalV);
                    if (finalKey.equals("esp_max_dist")) AgentBridge.setMaxDist(finalV);
                    if (finalKey.equals("ipad_fov")) AgentBridge.setCameraFov(finalV);
                };
                seekHandler.postDelayed(pendingSeek, SEEK_DEBOUNCE_MS);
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
END_PHANTOM

cat > app/src/main/java/com/phantom/loader/EspCanvas.java << 'END_PHANTOM'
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
        sInstance = this;
    }
    public static void forceInvalidate() { if (sInstance != null) sInstance.postInvalidate(); }
    @Override protected void onDraw(Canvas c) {
        super.onDraw(c);
        EspState.screenW = getWidth(); EspState.screenH = getHeight();
        AgentBridge.writeViewport(getWidth(), getHeight());
        if (LiveState.getBool("aim_enabled", false)) {
            int aimFov = LiveState.getInt("aim_fov", 120);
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
        if (LiveState.getBool("esp_loot", false)) {
            any = true;
            EspState.Loot[] ls = EspState.snapshotLoot();
            if (ls != null) for (EspState.Loot l : ls) {
                c.drawCircle(l.screenX, l.screenY, 8f, loot);
                c.drawText(l.label + " " + (int) l.distanceMeters + "m", l.screenX + 12, l.screenY, text);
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
        float h = p.footY - p.headY; float w = h * 0.45f;
        if (h < 10) return;
        if (LiveState.getBool("esp_box", true)) {
            c.drawRect(p.headX - w / 2, p.headY, p.headX + w / 2, p.footY, box);
            c.drawLine(p.headX - 20, p.headY + 4, p.headX + 20, p.headY + 4, box);
        }
        if (LiveState.getBool("esp_name", true))
            c.drawText(p.name + " " + (int) p.distanceMeters + "m", p.headX - w / 2, p.headY - 8, text);
        if (LiveState.getBool("esp_health", true)) {
            float hbH = h * (p.health / 100f);
            c.drawRect(p.headX - w / 2 - 12, p.footY, p.headX - w / 2 - 6, p.footY - hbH, health);
        }
        if (LiveState.getBool("esp_lines", false))
            c.drawLine(getWidth() / 2f, getHeight() / 2f, p.headX, p.headY, line);
    }
}
END_PHANTOM

cat > app/src/main/java/com/phantom/loader/RadarView.java << 'END_PHANTOM'
package com.phantom.loader;
import android.content.Context;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.Paint;
import android.view.View;
public class RadarView extends View {
    private static volatile RadarView sInstance;
    private final Paint ring = new Paint(), me = new Paint(), enemy = new Paint();
    private static final float RANGE_CM = 15000f;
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
        if (!LiveState.getBool("radar", false)) return;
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
            float px = cx + (rx / RANGE_CM) * r;
            float py = cy - (ry / RANGE_CM) * r;
            if (px * px + py * py <= r * r) c.drawCircle(px, py, 7f, enemy);
        }
        postInvalidateDelayed(33);
    }
}
END_PHANTOM

cat > app/src/main/java/com/phantom/loader/FovSliderView.java << 'END_PHANTOM'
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
END_PHANTOM

cat > app/src/main/java/com/phantom/loader/EncryptedPrefs.java << 'END_PHANTOM'
package com.phantom.loader;
import android.content.Context;
import android.content.SharedPreferences;
import android.util.Base64;
import android.util.Log;
import java.nio.charset.StandardCharsets;
import java.security.SecureRandom;
import javax.crypto.Cipher;
import javax.crypto.SecretKey;
import javax.crypto.spec.IvParameterSpec;
import javax.crypto.spec.SecretKeySpec;
public final class EncryptedPrefs {
    private static final String SP = "phantom_store", KEY_NAME = "phantom_k";
    private static SecretKey sKey;
    private static SharedPreferences sPrefs;
    private static String sTargetPkg = "default";
    public static void init(Context ctx) {
        sPrefs = ctx.getApplicationContext().getSharedPreferences(SP, Context.MODE_PRIVATE);
        String raw = sPrefs.getString(KEY_NAME, null);
        if (raw != null) {
            try {
                sKey = new SecretKeySpec(Base64.decode(raw, Base64.NO_WRAP), "AES");
            } catch (Throwable t) {
                sKey = null;
            }
        }
        if (sKey == null) {
            byte[] key = new byte[16];
            new SecureRandom().nextBytes(key);
            sKey = new SecretKeySpec(key, "AES");
            sPrefs.edit().putString(KEY_NAME, Base64.encodeToString(key, Base64.NO_WRAP)).apply();
        }
    }
    public static void setTargetPackage(String pkg) { sTargetPkg = pkg == null ? "default" : pkg; }
    public static void putBool(String key, boolean v) {
        try { sPrefs.edit().putString(sTargetPkg + "." + key, enc(v ? "1" : "0")).apply(); }
        catch (Exception e) { Log.e("prefs", "putBool", e); }
    }
    public static boolean getBool(String key, boolean def) {
        String raw = sPrefs.getString(sTargetPkg + "." + key, null);
        if (raw == null) return def;
        try { return "1".equals(dec(raw)); } catch (Exception e) { return def; }
    }
    public static void putInt(String key, int v) {
        try { sPrefs.edit().putString(sTargetPkg + "." + key, enc(String.valueOf(v))).apply(); }
        catch (Exception e) { Log.e("prefs", "putInt", e); }
    }
    public static int getInt(String key, int def) {
        String raw = sPrefs.getString(sTargetPkg + "." + key, null);
        if (raw == null) return def;
        try { return Integer.parseInt(dec(raw)); } catch (Exception e) { return def; }
    }
    private static String enc(String p) throws Exception {
        byte[] iv = new byte[16]; new SecureRandom().nextBytes(iv);
        Cipher c = Cipher.getInstance("AES/CBC/PKCS5Padding");
        c.init(Cipher.ENCRYPT_MODE, sKey, new IvParameterSpec(iv));
        byte[] ct = c.doFinal(p.getBytes(StandardCharsets.UTF_8));
        byte[] out = new byte[iv.length + ct.length];
        System.arraycopy(iv, 0, out, 0, 16);
        System.arraycopy(ct, 0, out, 16, ct.length);
        return Base64.encodeToString(out, Base64.NO_WRAP);
    }
    private static String dec(String e) throws Exception {
        byte[] all = Base64.decode(e, Base64.NO_WRAP);
        byte[] iv = new byte[16], ct = new byte[all.length - 16];
        System.arraycopy(all, 0, iv, 0, 16);
        System.arraycopy(all, 16, ct, 0, ct.length);
        Cipher c = Cipher.getInstance("AES/CBC/PKCS5Padding");
        c.init(Cipher.DECRYPT_MODE, sKey, new IvParameterSpec(iv));
        return new String(c.doFinal(ct), StandardCharsets.UTF_8);
    }
}
END_PHANTOM

cat > app/src/main/java/com/phantom/loader/AgentBridge.java << 'END_PHANTOM'
package com.phantom.loader;
import android.content.Context;
import android.net.LocalSocket;
import android.net.LocalSocketAddress;
import android.os.SystemClock;
import java.io.BufferedReader;
import java.io.DataInputStream;
import java.io.FileInputStream;
import java.io.InputStreamReader;
import java.io.OutputStream;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.util.ArrayList;
import java.util.List;
public final class AgentBridge {
    public static final int FRAME_SIZE = 17464;
    private static final int OFF_MAGIC = 0, OFF_SEQ = 4, OFF_ATTACHED = 8, OFF_PID = 12;
    private static final int OFF_MODULE = 16, OFF_WORLD = 24, OFF_PC = 32, OFF_CAM = 40;
    private static final int OFF_CAMPOS = 48, OFF_CAMROT = 60, OFF_FOV = 72;
    private static final int OFF_TEAM = 76, OFF_PCOUNT = 80, OFF_LCOUNT = 84, OFF_VCOUNT = 88;
    private static final int OFF_SW = 104, OFF_SH = 108, OFF_STAGE = 120, OFF_PLAYERS = 184;
    private static final int P_SIZE = 152, P_NAME = 52, P_HEALTH = 36, P_TEAM = 40;
    private static final int P_VISIBLE = 44, P_DIST = 20, P_ANGLE = 24, P_DX = 28, P_DY = 32;
    private static final int P_IS_BOT = 48;
    private static final int P_WX = 8, P_WY = 12, P_WZ = 16;
    private static final int P_HX = 116, P_HY = 120, P_FX = 124, P_FY = 128;
    private static final int P_CHEST_WX = 132, P_CHEST_WY = 136, P_CHEST_WZ = 140;
    private static final int P_CHEST_DX = 144, P_CHEST_DY = 148;
    private static final int L_SIZE = 48, L_TYPE = 12, L_LABEL = 16, L_DIST = 8;
    private static final int V_SIZE = 44, V_LABEL = 12, V_DIST = 8;
    private static volatile boolean sRunning = false;
    private static volatile boolean sSynced = false;
    private static Thread sThread;
    private static LocalSocket sStateSock, sCtlSock;
    private static volatile long sTick = 0;
    private static volatile int sLastW = 0, sLastH = 0;
    private static String sockName(String suffix) {
        try (BufferedReader r = new BufferedReader(
                new InputStreamReader(new FileInputStream("/proc/sys/kernel/random/boot_id")))) {
            String line = r.readLine();
            if (line != null) {
                int h = 0;
                for (int i = 0; i < line.length(); i++) {
                    char c = line.charAt(i);
                    if (c == '-' || c == '\n') break;
                    h = h * 31 + c;
                }
                return String.format("s%08x_%s", h, suffix);
            }
        } catch (Throwable ignored) {}
        return "s00000000_" + suffix;
    }
    public static void start(Context ctx) {
        if (sRunning) return;
        sRunning = true;
        sThread = new Thread(AgentBridge::loop, "FinalizerWatchdogDaemon");
        sThread.start();
    }
    public static void stop() { sRunning = false; sSynced = false; }
    private static void loop() {
        String stateName = sockName("s");
        while (sRunning) {
            try {
                if (sStateSock == null || !sStateSock.isConnected()) {
                    sStateSock = new LocalSocket();
                    sStateSock.connect(new LocalSocketAddress(stateName,
                        LocalSocketAddress.Namespace.ABSTRACT));
                    sSynced = false;
                }
                byte[] buf = new byte[FRAME_SIZE];
                DataInputStream in = new DataInputStream(sStateSock.getInputStream());
                in.readFully(buf);
                parse(ByteBuffer.wrap(buf).order(ByteOrder.LITTLE_ENDIAN));
            } catch (Throwable t) {
                Diag.stage = "bridge:" + t.getClass().getSimpleName();
                try { if (sStateSock != null) sStateSock.close(); } catch (Throwable ignored) {}
                sStateSock = null;
                sSynced = false;
                SystemClock.sleep(300);
            }
        }
    }
    private static void parse(ByteBuffer b) {
        if (b.getInt(OFF_MAGIC) != 0x5048414E) return;
        if ((b.getInt(OFF_SEQ) & 1) != 0) return;
        int pCount = b.getInt(OFF_PCOUNT);
        int lCount = b.getInt(OFF_LCOUNT);
        int vCount = b.getInt(OFF_VCOUNT);
        Diag.attached = b.getInt(OFF_ATTACHED) != 0;
        Diag.pid = b.getInt(OFF_PID);
        Diag.moduleBase = b.getLong(OFF_MODULE);
        Diag.world = b.getLong(OFF_WORLD);
        Diag.pc = b.getLong(OFF_PC);
        Diag.cam = b.getLong(OFF_CAM);
        Diag.players = pCount; Diag.loot = lCount; Diag.vehicles = vCount;
        Diag.stage = readStr(b, OFF_STAGE, 48);
        EspState.cameraAddress = b.getLong(OFF_CAM);
        EspState.moduleBase = b.getLong(OFF_MODULE);
        EspState.cameraPos = new EspState.Vec3(b.getFloat(OFF_CAMPOS), b.getFloat(OFF_CAMPOS + 4), b.getFloat(OFF_CAMPOS + 8));
        EspState.cameraRot = new EspState.Rot(b.getFloat(OFF_CAMROT), b.getFloat(OFF_CAMROT + 4), b.getFloat(OFF_CAMROT + 8));
        EspState.cameraFov = b.getFloat(OFF_FOV);
        EspState.localTeam = b.getInt(OFF_TEAM);
        pCount = Math.max(0, Math.min(pCount, 64));
        List<EspState.Player> ps = new ArrayList<>(pCount);
        int base = OFF_PLAYERS;
        for (int i = 0; i < pCount; i++) {
            int o = base + i * P_SIZE;
            EspState.Player p = new EspState.Player();
            p.worldX = b.getFloat(o + P_WX); p.worldY = b.getFloat(o + P_WY); p.worldZ = b.getFloat(o + P_WZ);
            p.distanceMeters = b.getFloat(o + P_DIST);
            p.angleFromCrosshair = b.getFloat(o + P_ANGLE);
            p.deltaX = b.getFloat(o + P_DX); p.deltaY = b.getFloat(o + P_DY);
            p.health = b.getInt(o + P_HEALTH); p.teamId = b.getInt(o + P_TEAM);
            p.visible = b.getInt(o + P_VISIBLE) != 0;
            p.isBot = b.getInt(o + P_IS_BOT) != 0;
            p.headX = b.getFloat(o + P_HX); p.headY = b.getFloat(o + P_HY);
            p.footX = b.getFloat(o + P_FX); p.footY = b.getFloat(o + P_FY);
            p.chestWX = b.getFloat(o + P_CHEST_WX); p.chestWY = b.getFloat(o + P_CHEST_WY);
            p.chestWZ = b.getFloat(o + P_CHEST_WZ);
            p.chestDX = b.getFloat(o + P_CHEST_DX); p.chestDY = b.getFloat(o + P_CHEST_DY);
            p.name = readStr(b, o + P_NAME, 63);
            ps.add(p);
        }
        EspState.publishPlayers(ps.toArray(new EspState.Player[0]));
        int lbase = base + 64 * P_SIZE;
        lCount = Math.max(0, Math.min(lCount, 128));
        List<EspState.Loot> ls = new ArrayList<>(lCount);
        for (int i = 0; i < lCount; i++) {
            int o = lbase + i * L_SIZE;
            EspState.Loot l = new EspState.Loot();
            l.screenX = b.getFloat(o); l.screenY = b.getFloat(o + 4);
            l.distanceMeters = b.getFloat(o + L_DIST);
            l.type = b.getInt(o + L_TYPE);
            l.label = readStr(b, o + L_LABEL, 31);
            ls.add(l);
        }
        EspState.publishLoot(ls.toArray(new EspState.Loot[0]));
        int vbase = lbase + 128 * L_SIZE;
        vCount = Math.max(0, Math.min(vCount, 32));
        List<EspState.Vehicle> vs = new ArrayList<>(vCount);
        for (int i = 0; i < vCount; i++) {
            int o = vbase + i * V_SIZE;
            EspState.Vehicle v = new EspState.Vehicle();
            v.screenX = b.getFloat(o); v.screenY = b.getFloat(o + 4);
            v.distanceMeters = b.getFloat(o + V_DIST);
            v.label = readStr(b, o + V_LABEL, 31);
            vs.add(v);
        }
        EspState.publishVehicles(vs.toArray(new EspState.Vehicle[0]));
        sTick = SystemClock.elapsedRealtime();
        if (!sSynced && sTick > 0) {
            if (syncConfig()) sSynced = true;
        }
    }
    private static boolean syncConfig() {
        boolean ok = true;
        ok &= sendEx(AgentCmd.AIM_ENABLE, LiveState.getBool("aim_enabled", false) ? 1f : 0f);
        ok &= sendEx(AgentCmd.AIM_FOV, LiveState.getInt("aim_fov", 120));
        boolean head = LiveState.getBool("aim_head", true);
        boolean chest = LiveState.getBool("aim_chest", false);
        int tgt = (head && chest) ? 2 : (chest ? 1 : (head ? 0 : -1));
        ok &= sendEx(AgentCmd.AIM_TARGET, tgt);
        ok &= sendEx(AgentCmd.MAX_DIST, LiveState.getInt("esp_max_dist", 400));
        ok &= sendEx(AgentCmd.CAM_FOV, LiveState.getInt("ipad_fov", 90));
        ok &= sendEx(AgentCmd.AIM_PLAYERS_ONLY, LiveState.getBool("aim_players_only", false) ? 1f : 0f);
        return ok;
    }
    private static String readStr(ByteBuffer b, int off, int max) {
        byte[] tmp = new byte[max];
        for (int i = 0; i < max; i++) tmp[i] = b.get(off + i);
        int n = 0;
        while (n < max && tmp[n] != 0) n++;
        return new String(tmp, 0, n);
    }
    public static void writeViewport(int w, int h) {
        if (w <= 0 || h <= 0 || (w == sLastW && h == sLastH)) return;
        sLastW = w; sLastH = h;
        send(AgentCmd.SET_W, w); send(AgentCmd.SET_H, h);
    }
    public static void setAim(boolean on)    { send(AgentCmd.AIM_ENABLE, on ? 1f : 0f); }
    public static void setAimFov(float f)    { send(AgentCmd.AIM_FOV, f); }
    public static void setAimTarget(int t)   { send(AgentCmd.AIM_TARGET, t); }
    public static void setMaxDist(float m)   { send(AgentCmd.MAX_DIST, m); }
    public static void flipAimSign()         { send(AgentCmd.FLIP_SIGN, 0f); }
    public static void dumpOffsets()         { send(AgentCmd.DUMP, 0f); }
    public static void setCameraFov(float f) { send(AgentCmd.CAM_FOV, f); }
    public static void setAimPlayersOnly(boolean on) { send(AgentCmd.AIM_PLAYERS_ONLY, on ? 1f : 0f); }
    private static synchronized boolean sendEx(int cmd, float val) {
        try {
            if (sCtlSock == null || !sCtlSock.isConnected()) {
                sCtlSock = new LocalSocket();
                sCtlSock.connect(new LocalSocketAddress(sockName("c"),
                    LocalSocketAddress.Namespace.ABSTRACT));
            }
            OutputStream os = sCtlSock.getOutputStream();
            ByteBuffer bb = ByteBuffer.allocate(8).order(ByteOrder.LITTLE_ENDIAN);
            bb.putInt(cmd); bb.putFloat(val);
            os.write(bb.array()); os.flush();
            return true;
        } catch (Throwable t) {
            try { if (sCtlSock != null) sCtlSock.close(); } catch (Throwable ignored) {}
            sCtlSock = null;
            return false;
        }
    }
    private static void send(int cmd, float val) { sendEx(cmd, val); }
    public static boolean alive() { return SystemClock.elapsedRealtime() - sTick < 2000; }
}
END_PHANTOM

cat > app/src/main/java/com/phantom/loader/AgentCmd.java << 'END_PHANTOM'
package com.phantom.loader;
public final class AgentCmd {
    public static final int AIM_ENABLE = 1, AIM_DISABLE = 2, AIM_FOV = 3, MAX_DIST = 4;
    public static final int FLIP_SIGN = 5, DUMP = 6, CAM_FOV = 7, SET_W = 8, SET_H = 9;
    public static final int AIM_TARGET = 10;
    public static final int AIM_PLAYERS_ONLY = 11;
}
END_PHANTOM

cat > app/src/main/java/com/phantom/loader/EspState.java << 'END_PHANTOM'
package com.phantom.loader;
public final class EspState {
    public static volatile long cameraAddress = 0, moduleBase = 0;
    public static volatile int localTeam = 0, screenW = 1920, screenH = 1080;
    public static volatile Vec3 cameraPos = new Vec3();
    public static volatile Rot cameraRot = new Rot();
    public static volatile float cameraFov = 90f;
    private static volatile Player[] sPlayers = new Player[0];
    private static volatile Loot[] sLoot = new Loot[0];
    private static volatile Vehicle[] sVehicles = new Vehicle[0];
    public static Player[] snapshotPlayers() { return sPlayers; }
    public static void publishPlayers(Player[] p) { sPlayers = p; }
    public static Loot[] snapshotLoot() { return sLoot; }
    public static void publishLoot(Loot[] l) { sLoot = l; }
    public static Vehicle[] snapshotVehicles() { return sVehicles; }
    public static void publishVehicles(Vehicle[] v) { sVehicles = v; }
    public static final class Vec3 {
        public float x, y, z;
        public Vec3() {}
        public Vec3(float x, float y, float z) { this.x = x; this.y = y; this.z = z; }
    }
    public static final class Rot {
        public float pitch, yaw, roll;
        public Rot() {}
        public Rot(float p, float y, float r) { pitch = p; yaw = y; roll = r; }
    }
    public static final class Player {
        public float screenX, screenY, worldX, worldY, worldZ;
        public float distanceMeters, angleFromCrosshair, deltaX, deltaY;
        public boolean visible;
        public boolean isBot;
        public int health, teamId;
        public String name;
        public float headX, headY, footX, footY;
        public float chestWX, chestWY, chestWZ, chestDX, chestDY;
    }
    public static final class Loot {
        public float screenX, screenY, distanceMeters;
        public int type;
        public String label;
    }
    public static final class Vehicle {
        public float screenX, screenY, distanceMeters;
        public String label;
    }
}
END_PHANTOM

cat > app/src/main/java/com/phantom/loader/Diag.java << 'END_PHANTOM'
package com.phantom.loader;
public final class Diag {
    public static volatile boolean attached = false;
    public static volatile int pid = 0, players = 0, loot = 0, vehicles = 0;
    public static volatile long moduleBase = 0, world = 0, pc = 0, cam = 0;
    public static volatile String stage = "idle";
    public static String status() {
        return "in-process=" + attached + " | pid=" + pid
            + " | base=0x" + Long.toHexString(moduleBase)
            + " | pc=0x" + Long.toHexString(pc)
            + " | cam=0x" + Long.toHexString(cam)
            + " | players=" + players + " | stage=" + stage
            + (AgentBridge.alive() ? "" : " | BRIDGE-STALE");
    }
}
END_PHANTOM

cat > app/src/main/java/com/phantom/loader/Stealth.java << 'END_PHANTOM'
package com.phantom.loader;
import android.content.Context;
import android.os.Build;
import android.os.Debug;
public final class Stealth {
    private static volatile boolean sSafe = true;
    private static volatile long sLastCheck = 0L;
    private static final long CACHE_MS = 2000L;
    public static void harden(Context ctx) {
        try {
            Thread.currentThread().setName(randomName());
            if (isEmulator()) sSafe = false;
        } catch (Throwable ignored) {}
    }
    public static boolean isSafe() {
        long now = System.currentTimeMillis();
        if (now - sLastCheck < CACHE_MS) return sSafe;
        sLastCheck = now;
        try {
            if (Debug.isDebuggerConnected() || Debug.waitingForDebugger()) { sSafe = false; return false; }
        } catch (Throwable ignored) {}
        sSafe = NativeGuard.isSafe();
        return sSafe;
    }
    private static String randomName() {
        String chars = "abcdefghijklmnopqrstuvwxyz0123456789";
        StringBuilder sb = new StringBuilder();
        java.util.Random r = new java.util.Random();
        for (int i = 0; i < 8; i++) sb.append(chars.charAt(r.nextInt(chars.length())));
        return sb.toString();
    }
    public static boolean isEmulator() {
        String[] props = { Build.FINGERPRINT, Build.MODEL, Build.PRODUCT, Build.HARDWARE,
            Build.MANUFACTURER, Build.BRAND, Build.DEVICE };
        for (String p : props) {
            if (p == null) continue;
            String l = p.toLowerCase();
            if (l.contains("generic") || l.contains("emulator") || l.contains("sdk_gphone")
                || l.contains("vbox") || l.contains("goldfish") || l.contains("ranchu")) return true;
        }
        return false;
    }
}
END_PHANTOM

cat > app/src/main/java/com/phantom/loader/NativeGuard.java << 'END_PHANTOM'
package com.phantom.loader;
public final class NativeGuard {
    static { System.loadLibrary("guard"); }
    public static native void init();
    public static native boolean isSafe();
    public static native boolean hasFrida();
    public static native boolean hasDebugger();
    public static native boolean hasXposed();
    public static native boolean hasEmulator();
    public static native boolean libcHooked();
    public static native String deviceFingerprint();
}
END_PHANTOM

cat > app/src/main/java/com/phantom/loader/SandboxLauncher.java << 'END_PHANTOM'
package com.phantom.loader;
import android.content.Context;
import android.util.Log;
import top.niunaijun.blackbox.BlackBoxCore;
import java.lang.reflect.Method;
public final class SandboxLauncher {
    private static final String TAG = "phantom_sandbox";
    public static boolean launch(Context ctx, String pkg) {
        try {
            BlackBoxCore core = BlackBoxCore.get();
            boolean installed = core.getInstalledPackages(0, 0)
                .stream().anyMatch(p -> p.packageName.equals(pkg));
            if (!installed) invokeBoolean(core, "installPackageAsUser",
                new Class[]{String.class, int.class}, new Object[]{pkg, 0}, false);
            Object ret = invokeAny(core, "launchApk",
                new Class[]{String.class, int.class}, new Object[]{pkg, 0});
            if (ret == null) return false;
            if (ret instanceof Boolean && !((Boolean) ret)) return false;
            if (ret instanceof Integer && ((Integer) ret) < 0) return false;
            return true;
        } catch (Throwable t) { Log.e(TAG, "launch exception", t); return false; }
    }
    private static boolean invokeBoolean(Object target, String name, Class<?>[] types,
                                         Object[] args, boolean dflt) {
        try {
            Method m = target.getClass().getMethod(name, types);
            Object r = m.invoke(target, args);
            return r instanceof Boolean ? (Boolean) r : dflt;
        } catch (Throwable t) { return dflt; }
    }
    private static Object invokeAny(Object target, String name, Class<?>[] types, Object[] args) {
        try {
            Method m = target.getClass().getMethod(name, types);
            return m.invoke(target, args);
        } catch (Throwable t) { return null; }
    }
}
END_PHANTOM

cat > app/src/main/java/com/phantom/loader/Offsets.java << 'END_PHANTOM'
package com.phantom.loader;
import android.content.Context;
public final class Offsets {
    public static String dumpPath;
    public static void init(Context ctx) {
        dumpPath = ctx.getFilesDir().getAbsolutePath() + "/offsets.json";
    }
    public static void reload() {}
}
END_PHANTOM

cat > app/src/main/java/com/phantom/loader/AimService.java << 'END_PHANTOM'
package com.phantom.loader;
public final class AimService {
    public static void start() {
        AgentBridge.setAim(true);
        AgentBridge.setAimFov(LiveState.getInt("aim_fov", 120));
        boolean head = LiveState.getBool("aim_head", true);
        boolean chest = LiveState.getBool("aim_chest", false);
        int tgt = (head && chest) ? 2 : (chest ? 1 : (head ? 0 : -1));
        AgentBridge.setAimTarget(tgt);
        AgentBridge.setAimPlayersOnly(LiveState.getBool("aim_players_only", false));
    }
    public static void stop() { AgentBridge.setAim(false); }
}
END_PHANTOM

cat > app/src/main/cpp/CMakeLists.txt << 'END_PHANTOM'
cmake_minimum_required(VERSION 3.22.1)
project("phantom")
add_library(guard SHARED guard.cpp)
add_library(hwui_ext SHARED agent.cpp ue.cpp safe_mem.cpp dumper.cpp stealth_hooks.cpp)
target_include_directories(hwui_ext PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
find_library(log-lib log)
target_link_libraries(guard ${log-lib})
target_link_libraries(hwui_ext ${log-lib} dl)
target_compile_options(guard PRIVATE -O2 -flto -fvisibility=hidden)
target_compile_options(hwui_ext PRIVATE -O2 -flto -fvisibility=hidden)
target_link_options(guard PRIVATE -Wl,--strip-all)
target_link_options(hwui_ext PRIVATE -Wl,--strip-all)
END_PHANTOM

cat > app/src/main/cpp/phantom_shm.h << 'END_PHANTOM'
#pragma once
#include <cstdint>
#include <cstddef>
#define PHANTOM_SHM_MAGIC 0x5048414E
#define MAX_PLAYERS 64
#define MAX_LOOT    128
#define MAX_VEH     32
typedef struct {
    float screenX, screenY, worldX, worldY, worldZ;
    float distance, angle, deltaX, deltaY;
    int32_t health, teamId, visible, isBot;
    char name[64];
    float headX, headY, footX, footY;
    float chestWX, chestWY, chestWZ, chestDX, chestDY;
} PhantomPlayer;
typedef struct {
    float screenX, screenY, distance;
    int32_t type;
    char label[32];
} PhantomLoot;
typedef struct {
    float screenX, screenY, distance;
    char label[32];
} PhantomVehicle;
typedef struct {
    uint32_t magic, seq;
    int32_t attached, agentPid;
    uint64_t moduleBase, world, pc, cam;
    float camPos[3], camRot[3], fov;
    int32_t localTeam, playerCount, lootCount, vehicleCount;
    int32_t aimEnabled;
    float aimFov;
    int32_t aimSign, screenW, screenH;
    float maxDist;
    int32_t aimPlayersOnly;
    char stage[64];
    PhantomPlayer players[MAX_PLAYERS];
    PhantomLoot loot[MAX_LOOT];
    PhantomVehicle vehicles[MAX_VEH];
} PhantomShm;
#ifdef __cplusplus
static_assert(offsetof(PhantomPlayer, isBot)   == 48,  "p.isBot");
static_assert(offsetof(PhantomPlayer, name)    == 52,  "p.name");
static_assert(offsetof(PhantomPlayer, headX)   == 116, "p.headX");
static_assert(offsetof(PhantomPlayer, chestWX) == 132, "p.chestWX");
static_assert(sizeof(PhantomPlayer)            == 152, "p.size");
static_assert(offsetof(PhantomLoot, type)      == 12,  "l.type");
static_assert(offsetof(PhantomLoot, label)     == 16,  "l.label");
static_assert(sizeof(PhantomLoot)              == 48,  "l.size");
static_assert(offsetof(PhantomShm, aimPlayersOnly) == 116, "shm.aimPlayersOnly");
static_assert(offsetof(PhantomShm, players)    == 184, "shm.players");
static_assert(offsetof(PhantomShm, loot)       == 9912, "shm.loot");
static_assert(offsetof(PhantomShm, vehicles)   == 16056, "shm.veh");
static_assert(sizeof(PhantomShm)               == 17464, "shm.total");
#endif
END_PHANTOM

cat > app/src/main/cpp/safe_mem.h << 'END_PHANTOM'
#pragma once
#include <cstdint>
#include <cstddef>
extern "C" {
    uintptr_t phantom_find_module(const char* name);
    bool phantom_safe_read(uintptr_t addr, void* out, size_t n);
    bool phantom_safe_write(uintptr_t addr, const void* in, size_t n);
    void phantom_install_guard();
    void stealth_hooks_install();
}
END_PHANTOM

cat > app/src/main/cpp/safe_mem.cpp << 'END_PHANTOM'
#define _GNU_SOURCE
#include "safe_mem.h"
#include <signal.h>
#include <setjmp.h>
#include <cstring>
#include <link.h>
static __thread sigjmp_buf t_jmp;
static __thread volatile sig_atomic_t t_armed = 0;
static void segv_handler(int sig) {
    if (t_armed) { t_armed = 0; siglongjmp(t_jmp, 1); }
    signal(sig, SIG_DFL);
    raise(sig);
}
void phantom_install_guard() {
    static char alt[65536];
    stack_t ss{ alt, sizeof(alt), 0 };
    sigaltstack(&ss, nullptr);
    struct sigaction sa{};
    sa.sa_handler = segv_handler;
    sa.sa_flags = SA_NODEFER | SA_ONSTACK;
    sigemptyset(&sa.sa_mask);
    sigaction(SIGSEGV, &sa, nullptr);
    sigaction(SIGBUS, &sa, nullptr);
}
bool phantom_safe_read(uintptr_t addr, void* out, size_t n) {
    if (addr < 0x10000000ULL || addr > 0x800000000000ULL) return false;
    if (sigsetjmp(t_jmp, 1) != 0) return false;
    t_armed = 1;
    memcpy(out, (const void*) addr, n);
    t_armed = 0;
    return true;
}
bool phantom_safe_write(uintptr_t addr, const void* in, size_t n) {
    if (addr < 0x10000000ULL || addr > 0x800000000000ULL) return false;
    if (sigsetjmp(t_jmp, 1) != 0) return false;
    t_armed = 1;
    memcpy((void*) addr, in, n);
    t_armed = 0;
    return true;
}
uintptr_t phantom_find_module(const char* name) {
    struct Ctx { const char* name; uintptr_t base; } ctx{ name, 0 };
    dl_iterate_phdr([](struct dl_phdr_info* info, size_t, void* d) -> int {
        auto* c = static_cast<Ctx*>(d);
        if (info->dlpi_name && strstr(info->dlpi_name, c->name)) {
            c->base = (uintptr_t) info->dlpi_addr;
            return 1;
        }
        return 0;
    }, &ctx);
    return ctx.base;
}
END_PHANTOM

cat > app/src/main/cpp/ue.cpp << 'END_PHANTOM'
#include "phantom_shm.h"
#include "safe_mem.h"
#include <cstring>
#include <cmath>
#include <cstdio>
#include <vector>
#include <algorithm>
#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif
static uint64_t g_off_uworld   = 0x10D1B788ULL;
static uint64_t g_off_gnames   = 0x89750B0ULL;
static uint64_t g_off_guobject = 0xEB04D00ULL;
static uintptr_t g_base = 0, g_gnames = 0, g_guobj = 0;
static uintptr_t g_blocks_cache = 0;
static uint32_t  g_stride_cache = 0;
static uintptr_t g_pc_cache  = 0;
static uintptr_t g_cam_cache = 0;
extern "C" uintptr_t ue_base() { return g_base; }
extern "C" uintptr_t ue_camera_of(uintptr_t pc);
extern "C" uintptr_t ue_find_pc();
extern "C" void ue_set_globals(uint64_t uw, uint64_t gn, uint64_t go) {
    if (uw > 0 && uw < 0x20000000ULL) g_off_uworld   = uw;
    if (gn > 0 && gn < 0x20000000ULL) g_off_gnames   = gn;
    if (go > 0 && go < 0x20000000ULL) g_off_guobject = go;
    if (g_base) {
        g_gnames = g_base + g_off_gnames;
        g_guobj  = g_base + g_off_guobject;
    }
    g_blocks_cache = 0; g_stride_cache = 0;
    g_pc_cache = 0; g_cam_cache = 0;
}
extern "C" void ue_set_base(uintptr_t b) {
    g_base = b;
    g_gnames = b + g_off_gnames;
    g_guobj  = b + g_off_guobject;
    g_blocks_cache = 0; g_stride_cache = 0;
    g_pc_cache = 0; g_cam_cache = 0;
}
template <typename T>
static T rdv(uintptr_t a, T def = T{}) {
    T v{};
    return phantom_safe_read(a, &v, sizeof(T)) ? v : def;
}
static bool valid_ptr(uintptr_t p) {
    return p >= 0x10000000ULL && p < 0x800000000000ULL && (p & 7) == 0;
}
static uintptr_t get_gnames_blocks() {
    if (g_blocks_cache) return g_blocks_cache;
    if (!g_gnames) return 0;
    uintptr_t blocks = rdv<uintptr_t>(g_gnames + 8);
    if (valid_ptr(blocks)) { g_blocks_cache = blocks; return blocks; }
    uintptr_t pool = rdv<uintptr_t>(g_gnames);
    if (valid_ptr(pool)) {
        blocks = rdv<uintptr_t>(pool + 8);
        if (valid_ptr(blocks)) { g_blocks_cache = blocks; return blocks; }
    }
    return 0;
}
static bool fname_decode(uintptr_t entry, char* out, int max) {
    uint16_t hdr = rdv<uint16_t>(entry, 0);
    bool wide = (hdr & 1) != 0;
    int len = hdr >> 1;
    if (len <= 0 || len > 64) return false;
    if (wide) {
        uint16_t w[64]{};
        if (!phantom_safe_read(entry + 2, w, (size_t) len * 2)) return false;
        int n = std::min(len, max - 1);
        for (int i = 0; i < n; i++) out[i] = (char) (w[i] & 0xFF);
        out[n] = 0;
    } else {
        uint8_t b[64]{};
        if (!phantom_safe_read(entry + 2, b, (size_t) len)) return false;
        int n = std::min(len, max - 1);
        memcpy(out, b, (size_t) n);
        out[n] = 0;
    }
    return true;
}
static bool object_name(uintptr_t obj, char* out, int max) {
    uintptr_t cls = rdv<uintptr_t>(obj + 0x10);
    if (!valid_ptr(cls)) return false;
    uint32_t idx = rdv<uint32_t>(cls + 0x18);
    uintptr_t blocks = get_gnames_blocks();
    if (!valid_ptr(blocks)) return false;
    uint32_t ci = idx >> 16, off = (idx & 0xFFFF) * 2;
    if (ci > 4095) return false;
    uintptr_t blk = rdv<uintptr_t>(blocks + ci * 8);
    if (!valid_ptr(blk)) return false;
    return fname_decode(blk + off, out, max);
}
template <typename F>
static void for_each_object(F fn) {
    uintptr_t chunks = rdv<uintptr_t>(g_guobj);
    uint32_t  num    = rdv<uint32_t>(g_guobj + 12);
    if (num == 0 || num > 1000000) num = rdv<uint32_t>(g_guobj + 8);
    if (!valid_ptr(chunks) || !num) return;
    if (!g_stride_cache) {
        uintptr_t c0 = rdv<uintptr_t>(chunks);
        if (valid_ptr(c0)) {
            auto has = [&](uint32_t st) -> bool {
                for (int i = 0; i < 4; i++) {
                    uintptr_t o = rdv<uintptr_t>(c0 + i * st);
                    if (!valid_ptr(o)) continue;
                    uintptr_t c = rdv<uintptr_t>(o + 0x10);
                    if (valid_ptr(c)) return true;
                }
                return false;
            };
            if (has(0x10))      g_stride_cache = 0x10;
            else if (has(0x18)) g_stride_cache = 0x18;
            else if (has(0x20)) g_stride_cache = 0x20;
            else                g_stride_cache = 0x10;
        } else g_stride_cache = 0x10;
    }
    const uint32_t stride = g_stride_cache;
    const uint32_t CH = 4096;
    uint32_t nch = (num + CH - 1) / CH;
    if (nch > 256) nch = 256;
    for (uint32_t c = 0; c < nch; c++) {
        uintptr_t chunk = rdv<uintptr_t>(chunks + c * 8);
        if (!valid_ptr(chunk)) continue;
        uint32_t n = (c == nch - 1) ? (num - c * CH) : CH;
        std::vector<uint8_t> buf((size_t) n * stride);
        if (phantom_safe_read(chunk, buf.data(), buf.size())) {
            for (uint32_t i = 0; i < n; i++) {
                uintptr_t o;
                memcpy(&o, buf.data() + i * stride, 8);
                if (valid_ptr(o)) fn(o);
            }
        } else {
            for (uint32_t i = 0; i < n; i++) {
                uintptr_t o = rdv<uintptr_t>(chunk + i * stride);
                if (valid_ptr(o)) fn(o);
            }
        }
    }
}
static uintptr_t g_cls_char = 0, g_cls_pc = 0, g_cls_weapon = 0, g_cls_veh = 0, g_cls_crate = 0;
static void collect_class(uintptr_t& cache, const char* want, std::vector<uintptr_t>& out) {
    for_each_object([&](uintptr_t o) {
        uintptr_t cls = rdv<uintptr_t>(o + 0x10);
        if (!valid_ptr(cls)) return;
        if (cache && cls == cache) { out.push_back(o); return; }
        char nm[64];
        if (!object_name(o, nm, sizeof(nm))) return;
        if (strstr(nm, want) != nullptr) { cache = cls; out.push_back(o); }
    });
}
static void collect_class_any(uintptr_t& cache, const char* const* wants,
                              std::vector<uintptr_t>& out) {
    for (int i = 0; wants[i]; ++i) {
        collect_class(cache, wants[i], out);
        if (!out.empty()) return;
    }
}
static bool valid_cam(uintptr_t c) {
    if (!valid_ptr(c)) return false;
    float fov = rdv<float>(c + 0x444ULL, 0);
    if (fov < 20.f || fov > 130.f) return false;
    float x = rdv<float>(c + 0x454ULL, 0);
    float y = rdv<float>(c + 0x458ULL, 0);
    float z = rdv<float>(c + 0x45CULL, 0);
    if (x == 0 && y == 0 && z == 0) return false;
    return fabsf(x) < 1e7f && fabsf(y) < 1e7f && fabsf(z) < 1e7f;
}
extern "C" uintptr_t ue_find_pc() {
    static const char* kPc[] = {
        "ASTExtraPlayerController",
        "STExtraPlayerController",
        "PlayerController",
        nullptr
    };
    std::vector<uintptr_t> pcs;
    collect_class_any(g_cls_pc, kPc, pcs);
    const uintptr_t cands[] = { 0x548ULL, 0x4E8ULL, 0x498ULL };
    for (uintptr_t pc : pcs)
        for (uintptr_t off : cands) {
            uintptr_t c = rdv<uintptr_t>(pc + off);
            if (valid_cam(c)) return pc;
        }
    return 0;
}
extern "C" uintptr_t ue_find_pc_cached() {
    if (g_pc_cache && valid_ptr(g_pc_cache)) {
        uintptr_t c = ue_camera_of(g_pc_cache);
        if (valid_cam(c)) { g_cam_cache = c; return g_pc_cache; }
    }
    uintptr_t pc = ue_find_pc();
    g_pc_cache = pc;
    g_cam_cache = pc ? ue_camera_of(pc) : 0;
    return pc;
}
extern "C" uintptr_t ue_cam_cached() { return g_cam_cache; }
extern "C" uintptr_t ue_camera_of(uintptr_t pc) {
    const uintptr_t cands[] = { 0x548ULL, 0x4E8ULL, 0x498ULL };
    for (uintptr_t off : cands) {
        uintptr_t c = rdv<uintptr_t>(pc + off);
        if (valid_cam(c)) return c;
    }
    return 0;
}
extern "C" int ue_local_team(uintptr_t pc) {
    const uintptr_t cands[] = { 0x528ULL, 0x4C0ULL, 0x488ULL };
    for (uintptr_t off : cands) {
        uintptr_t p = rdv<uintptr_t>(pc + off);
        if (valid_ptr(p)) {
            int t = rdv<int32_t>(p + 0x998ULL, 0);
            if (t > 0 && t < 1000) return t;
        }
    }
    return 0;
}
extern "C" bool ue_validate_globals() {
    if (!g_gnames || !g_guobj) return false;
    uintptr_t blocks = get_gnames_blocks();
    if (!valid_ptr(blocks)) return false;
    uintptr_t b0 = rdv<uintptr_t>(blocks, 0);
    if (!valid_ptr(b0)) return false;
    char s[64];
    if (!fname_decode(b0, s, sizeof(s))) return false;
    if (strcmp(s, "None") != 0 && strcmp(s, "ByteProperty") != 0 && strcmp(s, "IntProperty") != 0)
        return false;
    uintptr_t chunks = rdv<uintptr_t>(g_guobj, 0);
    if (!valid_ptr(chunks)) return false;
    uintptr_t c0 = rdv<uintptr_t>(chunks, 0);
    if (!valid_ptr(c0)) return false;
    uintptr_t obj0 = rdv<uintptr_t>(c0, 0);
    if (!valid_ptr(obj0)) return false;
    uintptr_t cls = rdv<uintptr_t>(obj0 + 0x10, 0);
    if (!valid_ptr(cls)) return false;
    uint32_t ni = rdv<uint32_t>(cls + 0x18, 0);
    uint32_t ci = ni >> 16, off = (ni & 0xFFFF) * 2;
    uintptr_t blk = rdv<uintptr_t>(blocks + ci * 8, 0);
    if (!valid_ptr(blk)) return false;
    char nm[64];
    if (!fname_decode(blk + off, nm, sizeof(nm))) return false;
    return strcmp(nm, "Class") == 0 || strcmp(nm, "Object") == 0 || strncmp(nm, "Default__", 9) == 0;
}
static bool w2s(const float* w, const float* cp, const float* cr, float fov,
                int sw, int sh, float* out) {
    float dx = w[0] - cp[0], dy = w[1] - cp[1], dz = w[2] - cp[2];
    float yaw = cr[1] * (float) M_PI / 180.f;
    float pitch = cr[0] * (float) M_PI / 180.f;
    float cy = cosf(yaw), sy = sinf(yaw), cpp = cosf(pitch), sp = sinf(pitch);
    float fwdH = dx * cy + dy * sy;
    float right = -dx * sy + dy * cy;
    float upW = dz;
    float depth = fwdH * cpp + upW * sp;
    float up = -fwdH * sp + upW * cpp;
    if (depth <= 1.f) return false;
    float aspect = (float) sw / (float) sh;
    float f = 1.f / tanf(fov * (float) M_PI / 360.f);
    float ndcX = (right / depth) * f;
    float ndcY = (up / depth) * f * aspect;
    out[0] = (ndcX * 0.5f + 0.5f) * sw;
    out[1] = (0.5f - ndcY * 0.5f) * sh;
    return true;
}
static void aim_delta(const float* rot, const float* tgt, const float* cam,
                      float* dYaw, float* dPitch) {
    float dx = tgt[0] - cam[0], dy = tgt[1] - cam[1], dz = tgt[2] - cam[2];
    float horiz = sqrtf(dx * dx + dy * dy);
    float yaw = atan2f(dy, dx) * 180.f / (float) M_PI;
    float pitch = atan2f(dz, horiz) * 180.f / (float) M_PI;
    float a = yaw - rot[1], b = pitch - rot[0];
    while (a > 180.f) a -= 360.f;
    while (a < -180.f) a += 360.f;
    *dYaw = a;
    *dPitch = b;
}
static float read_fstring(uintptr_t a, char* out, int max) {
    out[0] = 0;
    uintptr_t ptr = rdv<uintptr_t>(a);
    int len = rdv<int32_t>(a + 8);
    if (!valid_ptr(ptr) || len <= 0 || len > 64) return 0;
    uint16_t w[64]{};
    if (phantom_safe_read(ptr, w, (size_t) len * 2)) {
        int n = std::min(len, max - 1), k = 0;
        for (int i = 0; i < n; i++) {
            char c = (char) (w[i] & 0xFF);
            if (c == 0) break;
            out[k++] = c;
        }
        out[k] = 0;
        return 1;
    }
    return 0;
}
extern "C" int ue_fill_players(const float* camPos, const float* camRot, float fov,
                               int sw, int sh, int localTeam, float maxDist,
                               PhantomPlayer* out, int maxOut) {
    static const char* kChars[] = {
        "ASTExtraPlayerCharacter",
        "STExtraPlayerCharacter",
        "ASTExtraBaseCharacter",
        "STExtraBaseCharacter",
        nullptr
    };
    std::vector<uintptr_t> chs;
    collect_class_any(g_cls_char, kChars, chs);
    int n = 0;
    for (uintptr_t ch : chs) {
        if (n >= maxOut) break;
        if (rdv<uint8_t>(ch + 0xA59ULL, 0)) continue;
        if (rdv<uint8_t>(ch + 0xE7CULL, 0)) continue;
        float hp = rdv<float>(ch + 0xE60ULL, 0);
        if (hp <= 0.f) continue;
        int team = rdv<int32_t>(ch + 0x998ULL, 0);
        if (localTeam && team == localTeam) continue;
        uintptr_t root = rdv<uintptr_t>(ch + 0x208ULL);
        if (!valid_ptr(root)) continue;
        float pos[3];
        if (!phantom_safe_read(root + 0x1E4ULL, pos, 12)) continue;
        if (pos[0] == 0 && pos[1] == 0 && pos[2] == 0) continue;
        float head[3]  = { pos[0], pos[1], pos[2] };
        float chest[3] = { pos[0], pos[1], pos[2] };
        uintptr_t mesh = rdv<uintptr_t>(ch + 0x510ULL);
        if (valid_ptr(mesh)) {
            uintptr_t bones = rdv<uintptr_t>(mesh + 0xAD8ULL);
            if (valid_ptr(bones)) {
                float b[3];
                if (phantom_safe_read(bones + 8 * 0x0C, b, 12) && (b[0] || b[1] || b[2])) {
                    head[0] = b[0]; head[1] = b[1]; head[2] = b[2];
                }
                if (phantom_safe_read(bones + 5 * 0x0C, b, 12) && (b[0] || b[1] || b[2])) {
                    chest[0] = b[0]; chest[1] = b[1]; chest[2] = b[2];
                }
            }
        }
        float dx = pos[0] - camPos[0], dy = pos[1] - camPos[1], dz = pos[2] - camPos[2];
        float dist = sqrtf(dx * dx + dy * dy + dz * dz) / 100.f;
        if (dist > maxDist) continue;
        float hs[2], fs[2];
        if (!w2s(head, camPos, camRot, fov, sw, sh, hs)) continue;
        if (!w2s(pos,  camPos, camRot, fov, sw, sh, fs)) continue;
        PhantomPlayer& p = out[n];
        memset(&p, 0, sizeof(p));
        p.headX = hs[0]; p.headY = hs[1];
        p.footX = fs[0]; p.footY = fs[1];
        p.screenX = hs[0]; p.screenY = hs[1];
        p.worldX = head[0]; p.worldY = head[1]; p.worldZ = head[2];
        p.distance = dist;
        p.health = (int32_t) hp;
        p.teamId = team;
        read_fstring(ch + 0x960ULL, p.name, 63);
        int isBot = 0;
        if (strncmp(p.name, "Bot_", 4) == 0) isBot = 1;
        p.isBot = isBot;
        float dY, dP;
        aim_delta(camRot, head, camPos, &dY, &dP);
        p.deltaX = dY; p.deltaY = dP;
        p.angle = sqrtf(dY * dY + dP * dP);
        p.visible = 1;
        aim_delta(camRot, chest, camPos, &dY, &dP);
        p.chestDX = dY; p.chestDY = dP;
        p.chestWX = chest[0]; p.chestWY = chest[1]; p.chestWZ = chest[2];
        n++;
    }
    return n;
}
extern "C" int ue_fill_loot(const float* camPos, const float* camRot, float fov,
                            int sw, int sh, float maxDist,
                            PhantomLoot* out, int maxOut) {
    static const char* kWeapons[] = {
        "STExtraWeapon",
        "STExtraWeaponBase",
        "WeaponBase",
        nullptr
    };
    static const char* kCrates[] = {
        "STExtraPickUpWrapperActor",
        "PickUpListWrapperActor",
        "PickUpWrapperActor",
        nullptr
    };
    struct Entry { uintptr_t obj; const char* label; };
    std::vector<Entry> entries;
    std::vector<uintptr_t> objs;
    collect_class_any(g_cls_weapon, kWeapons, objs);
    for (auto& o : objs) entries.push_back({o, "weapon"});
    objs.clear();
    collect_class_any(g_cls_crate, kCrates, objs);
    for (auto& o : objs) entries.push_back({o, "crate"});
    int n = 0;
    for (auto& e : entries) {
        if (n >= maxOut) break;
        uintptr_t o = e.obj;
        uintptr_t root = rdv<uintptr_t>(o + 0x208ULL);
        if (!valid_ptr(root)) continue;
        float pos[3];
        if (!phantom_safe_read(root + 0x1E4ULL, pos, 12)) continue;
        if (pos[0] == 0 && pos[1] == 0 && pos[2] == 0) continue;
        float dx = pos[0] - camPos[0], dy = pos[1] - camPos[1], dz = pos[2] - camPos[2];
        float dist = sqrtf(dx * dx + dy * dy + dz * dz) / 100.f;
        if (dist > maxDist) continue;
        float s[2];
        if (!w2s(pos, camPos, camRot, fov, sw, sh, s)) continue;
        PhantomLoot& l = out[n];
        memset(&l, 0, sizeof(l));
        l.screenX = s[0]; l.screenY = s[1];
        l.distance = dist;
        strcpy(l.label, e.label);
        n++;
    }
    return n;
}
extern "C" int ue_fill_vehicles(const float* camPos, const float* camRot, float fov,
                                int sw, int sh, float maxDist,
                                PhantomVehicle* out, int maxOut) {
    static const char* kVehs[] = {
        "STExtraVehicleBase",
        "STExtraWheeledVehicle",
        "VehicleBase",
        nullptr
    };
    std::vector<uintptr_t> objs;
    collect_class_any(g_cls_veh, kVehs, objs);
    int n = 0;
    for (uintptr_t o : objs) {
        if (n >= maxOut) break;
        uintptr_t root = rdv<uintptr_t>(o + 0x208ULL);
        if (!valid_ptr(root)) continue;
        float pos[3];
        if (!phantom_safe_read(root + 0x1E4ULL, pos, 12)) continue;
        if (pos[0] == 0 && pos[1] == 0 && pos[2] == 0) continue;
        float dx = pos[0] - camPos[0], dy = pos[1] - camPos[1], dz = pos[2] - camPos[2];
        float dist = sqrtf(dx * dx + dy * dy + dz * dz) / 100.f;
        if (dist > maxDist) continue;
        float s[2];
        if (!w2s(pos, camPos, camRot, fov, sw, sh, s)) continue;
        PhantomVehicle& v = out[n];
        memset(&v, 0, sizeof(v));
        v.screenX = s[0]; v.screenY = s[1];
        v.distance = dist;
        strcpy(v.label, "vehicle");
        n++;
    }
    return n;
}
END_PHANTOM

cat > app/src/main/cpp/dumper.cpp << 'END_PHANTOM'
#define _GNU_SOURCE
#include <link.h>
#include <cstdint>
#include <cstring>
#include <cstdio>
#include <cstdlib>
#include <vector>
#include <algorithm>
#include "safe_mem.h"
struct Seg { uintptr_t s, e; bool exec; };
static std::vector<Seg> g_segs;
static int phdr_cb(struct dl_phdr_info* info, size_t, void*) {
    if (!info->dlpi_name || !strstr(info->dlpi_name, "libUE4.so")) return 0;
    for (int i = 0; i < info->dlpi_phnum; i++) {
        const auto& ph = info->dlpi_phdr[i];
        if (ph.p_type != PT_LOAD) continue;
        if (!(ph.p_flags & PF_R)) continue;
        uintptr_t s = (uintptr_t) info->dlpi_addr + ph.p_vaddr;
        uintptr_t e = s + ph.p_memsz;
        g_segs.push_back({ s, e, (ph.p_flags & PF_X) != 0 });
    }
    return 1;
}
static uintptr_t module_base() {
    struct Ctx { uintptr_t base; } c{0};
    dl_iterate_phdr([](struct dl_phdr_info* info, size_t, void* d) -> int {
        auto* x = static_cast<Ctx*>(d);
        if (info->dlpi_name && strstr(info->dlpi_name, "libUE4.so")) {
            x->base = (uintptr_t) info->dlpi_addr;
            return 1;
        }
        return 0;
    }, &c);
    return c.base;
}
static void scan_adrp_ldr(const uint8_t* buf, size_t n, uintptr_t pcBase,
                          std::vector<uintptr_t>& out) {
    for (size_t i = 0; i + 16 <= n; i += 4) {
        uint32_t in1;
        memcpy(&in1, buf + i, 4);
        if ((in1 & 0x9F000000u) != 0x90000000u) continue;
        int rd = in1 & 0x1F;
        uint32_t immlo = (in1 >> 29) & 3;
        uint32_t immhi = (in1 >> 5) & 0x7FFFF;
        int64_t imm = ((int64_t) ((immhi << 2) | immlo) << 43) >> 31;
        uintptr_t page = ((pcBase + i) & ~0xFFFULL) + (uintptr_t) imm;
        for (int k = 1; k <= 3; k++) {
            if (i + (k + 1) * 4 > n) break;
            uint32_t in2;
            memcpy(&in2, buf + i + k * 4, 4);
            if ((in2 & 0xFFC00000u) != 0xF9400000u) continue;
            int rn = (in2 >> 5) & 0x1F;
            if (rn != rd) continue;
            uint32_t imm12 = (in2 >> 10) & 0xFFF;
            out.push_back(page + (uintptr_t) imm12 * 8);
            break;
        }
    }
}
static bool plausible(uintptr_t p) {
    return p >= 0x10000000ULL && p < 0x800000000000ULL && (p & 7) == 0;
}
static bool decode_entry(uintptr_t entry, char* out, int max) {
    uint16_t hdr = 0;
    if (!phantom_safe_read(entry, &hdr, 2)) return false;
    bool wide = (hdr & 1) != 0;
    int len = hdr >> 1;
    if (len <= 0 || len > 64) return false;
    if (wide) {
        uint16_t w[64]{};
        if (!phantom_safe_read(entry + 2, w, (size_t) len * 2)) return false;
        int n = std::min(len, max - 1);
        for (int i = 0; i < n; i++) out[i] = (char) (w[i] & 0xFF);
        out[n] = 0;
    } else {
        uint8_t b[64]{};
        if (!phantom_safe_read(entry + 2, b, (size_t) len)) return false;
        int n = std::min(len, max - 1);
        memcpy(out, b, (size_t) n);
        out[n] = 0;
    }
    return true;
}
static bool gnames_blocks(uintptr_t g, uintptr_t* out) {
    uintptr_t b = 0;
    if (phantom_safe_read(g + 8, &b, 8) && plausible(b)) { *out = b; return true; }
    uintptr_t pool = 0;
    if (phantom_safe_read(g, &pool, 8) && plausible(pool)) {
        if (phantom_safe_read(pool + 8, &b, 8) && plausible(b)) { *out = b; return true; }
    }
    return false;
}
static bool looks_like_gnames(uintptr_t g) {
    uintptr_t blocks = 0;
    if (!gnames_blocks(g, &blocks)) return false;
    uintptr_t b0 = 0;
    if (!phantom_safe_read(blocks, &b0, 8) || !plausible(b0)) return false;
    char s[64];
    if (!decode_entry(b0, s, sizeof(s))) return false;
    return strcmp(s, "None") == 0 || strcmp(s, "ByteProperty") == 0 || strcmp(s, "IntProperty") == 0;
}
static bool looks_like_guobject(uintptr_t g, uintptr_t gnames_addr) {
    uintptr_t chunks = 0;
    if (!phantom_safe_read(g, &chunks, 8) || !plausible(chunks)) return false;
    uintptr_t c0 = 0;
    if (!phantom_safe_read(chunks, &c0, 8) || !plausible(c0)) return false;
    uintptr_t obj0 = 0;
    if (!phantom_safe_read(c0, &obj0, 8) || !plausible(obj0)) return false;
    uintptr_t cls = 0;
    if (!phantom_safe_read(obj0 + 0x10, &cls, 8) || !plausible(cls)) return false;
    uint32_t ni = 0;
    if (!phantom_safe_read(cls + 0x18, &ni, 4)) return false;
    uintptr_t blocks = 0;
    if (!gnames_blocks(gnames_addr, &blocks)) return false;
    uint32_t ci = ni >> 16, off = (ni & 0xFFFF) * 2;
    if (ci > 4095) return false;
    uintptr_t blk = 0;
    if (!phantom_safe_read(blocks + ci * 8, &blk, 8) || !plausible(blk)) return false;
    char nm[64];
    if (!decode_entry(blk + off, nm, sizeof(nm))) return false;
    return strcmp(nm, "Class") == 0 || strcmp(nm, "Object") == 0 || strncmp(nm, "Default__", 9) == 0;
}
extern "C" bool phantom_dump_offsets(uint64_t* out_uw, uint64_t* out_gn, uint64_t* out_go) {
    g_segs.clear();
    uintptr_t base = module_base();
    if (!base) return false;
    dl_iterate_phdr(phdr_cb, nullptr);
    if (g_segs.empty()) return false;
    std::vector<uintptr_t> targets;
    const size_t CHUNK = 4 * 1024 * 1024;
    for (const Seg& sg : g_segs) {
        if (!sg.exec) continue;
        for (uintptr_t a = sg.s; a < sg.e; a += CHUNK) {
            size_t n = (size_t) std::min<uintptr_t>(CHUNK, sg.e - a);
            uint8_t* buf = (uint8_t*) malloc(n);
            if (!buf) continue;
            if (phantom_safe_read(a, buf, n)) scan_adrp_ldr(buf, n, a, targets);
            free(buf);
        }
    }
    std::sort(targets.begin(), targets.end());
    targets.erase(std::unique(targets.begin(), targets.end()), targets.end());
    if (targets.size() > 300000) targets.resize(300000);
    uintptr_t gnames_addr = 0, guobject_addr = 0, world_addr = 0;
    for (uintptr_t t : targets) if (looks_like_gnames(t)) { gnames_addr = t; break; }
    if (gnames_addr) {
        for (uintptr_t t : targets) if (looks_like_guobject(t, gnames_addr)) { guobject_addr = t; break; }
    }
    for (uintptr_t t : targets) {
        uintptr_t w = 0;
        if (!phantom_safe_read(t, &w, 8) || !plausible(w)) continue;
        uintptr_t gs = 0;
        if (phantom_safe_read(w + 0x428, &gs, 8) && plausible(gs)) { world_addr = t; break; }
    }
    *out_gn = gnames_addr   ? (uint64_t) (gnames_addr   - base) : 0;
    *out_go = guobject_addr ? (uint64_t) (guobject_addr - base) : 0;
    *out_uw = world_addr    ? (uint64_t) (world_addr    - base) : 0;
    return (*out_gn != 0 && *out_go != 0);
}
END_PHANTOM

cat > app/src/main/cpp/agent.cpp << 'END_PHANTOM'
#define _GNU_SOURCE
#include <jni.h>
#include <pthread.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <sys/select.h>
#include <sys/time.h>
#include <sys/prctl.h>
#include <time.h>
#include <cstring>
#include <cstdio>
#include <cstdlib>
#include <cmath>
#include <cerrno>
#include <cstddef>
#include <cstdint>
#include <android/log.h>
#include "phantom_shm.h"
#include "safe_mem.h"
#define TAG "hwui_ext"
#define OFFSETS_PATH "/data/data/com.phantom.loader/files/offsets.json"
extern "C" {
    uintptr_t ue_base();
    void ue_set_base(uintptr_t);
    void ue_set_globals(uint64_t, uint64_t, uint64_t);
    bool ue_validate_globals();
    uintptr_t ue_find_pc();
    uintptr_t ue_find_pc_cached();
    uintptr_t ue_cam_cached();
    uintptr_t ue_camera_of(uintptr_t);
    int ue_local_team(uintptr_t);
    int ue_fill_players(const float*, const float*, float, int, int, int, float, PhantomPlayer*, int);
    int ue_fill_loot(const float*, const float*, float, int, int, float, PhantomLoot*, int);
    int ue_fill_vehicles(const float*, const float*, float, int, int, float, PhantomVehicle*, int);
    bool phantom_dump_offsets(uint64_t*, uint64_t*, uint64_t*);
    void stealth_hooks_install();
}
static PhantomShm g_shm_storage;
static PhantomShm* const g_shm = &g_shm_storage;
static volatile int   g_running     = 1;
static volatile int   g_aim_enabled = 0;
static volatile int   g_aim_target  = 0;
static volatile float g_aim_fov     = 120.f;
static volatile int   g_aim_sign    = 1;
static uint64_t       g_aim_last_ms = 0;
static uint64_t       g_aim_track_ms = 0;
static pthread_mutex_t g_state_mutex = PTHREAD_MUTEX_INITIALIZER;
static int g_state_client = -1;
static char g_sock_ctl[32];
static char g_sock_state[32];
static uint64_t monotonic_ms() {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t) ts.tv_sec * 1000ULL + (uint64_t) ts.tv_nsec / 1000000ULL;
}
static float rd_f(uintptr_t a, float d = 0) {
    float v = 0;
    return phantom_safe_read(a, &v, 4) ? v : d;
}
static void build_sock_names() {
    char buf[40] = {0};
    FILE* f = fopen("/proc/sys/kernel/random/boot_id", "r");
    if (f) { fgets(buf, sizeof(buf), f); fclose(f); }
    unsigned h = 0;
    for (char* p = buf; *p && *p != '-' && *p != '\n'; p++)
        h = h * 31 + (unsigned char) *p;
    snprintf(g_sock_ctl,   sizeof(g_sock_ctl),   "s%08x_c", h);
    snprintf(g_sock_state, sizeof(g_sock_state), "s%08x_s", h);
}
static bool json_hex(const char* json, const char* key, uint64_t* out) {
    const char* p = strstr(json, key);
    if (!p) return false;
    p = strchr(p, ':'); if (!p) return false;
    p = strchr(p, '"'); if (!p) return false;
    p++;
    if (strncmp(p, "0x", 2) != 0) return false;
    *out = strtoull(p, nullptr, 16);
    return *out != 0;
}
static void xor_buf(uint8_t* buf, size_t n, uint8_t key) {
    for (size_t i = 0; i < n; i++) buf[i] ^= key;
}
static bool read_offsets_file(uint64_t* uw, uint64_t* gn, uint64_t* go) {
    FILE* f = fopen(OFFSETS_PATH, "rb");
    if (!f) return false;
    char buf[512];
    size_t n = fread(buf, 1, sizeof(buf) - 1, f);
    fclose(f);
    if (n == 0) return false;
    xor_buf((uint8_t*) buf, n, 0xA7);
    buf[n] = 0;
    bool ok_uw = json_hex(buf, "\"UWorld\"", uw);
    bool ok_gn = json_hex(buf, "\"GNames\"", gn);
    bool ok_go = json_hex(buf, "\"GUObject\"", go);
    return ok_uw || ok_gn || ok_go;
}
static void write_offsets_file(uint64_t uw, uint64_t gn, uint64_t go) {
    char buf[512];
    int n = snprintf(buf, sizeof(buf),
        "{\"UWorld\":\"0x%llx\",\"GNames\":\"0x%llx\",\"GUObject\":\"0x%llx\"}",
        (unsigned long long) uw, (unsigned long long) gn, (unsigned long long) go);
    if (n <= 0) return;
    xor_buf((uint8_t*) buf, (size_t) n, 0xA7);
    FILE* f = fopen(OFFSETS_PATH, "wb");
    if (!f) return;
    fwrite(buf, 1, (size_t) n, f);
    fclose(f);
}
static const struct { uint64_t uw, gn, go; } kKnown[] = {
    { 0x10D1B788ULL, 0x89750B0ULL,  0xEB04D00ULL  },
    { 0x10D1B788ULL, 0x75992D4ULL,  0x10259580ULL },
};
static void detect_offsets() {
    for (const auto& s : kKnown) {
        ue_set_globals(s.uw, s.gn, s.go);
        if (ue_validate_globals()) {
            __android_log_print(ANDROID_LOG_INFO, TAG,
                "detected uw=0x%llx gn=0x%llx go=0x%llx",
                (unsigned long long) s.uw, (unsigned long long) s.gn, (unsigned long long) s.go);
            return;
        }
    }
    __android_log_print(ANDROID_LOG_WARN, TAG, "no known offset set validated");
}
static void load_offsets() {
    uint64_t uw = 0, gn = 0, go = 0;
    if (read_offsets_file(&uw, &gn, &go)) {
        ue_set_globals(uw, gn, go);
        if (ue_validate_globals()) return;
    }
    if (!ue_base()) return;
    detect_offsets();
    if (ue_validate_globals()) return;
    static int s_dumped = 0;
    if (s_dumped) return;
    s_dumped = 1;
    uw = 0; gn = 0; go = 0;
    if (phantom_dump_offsets(&uw, &gn, &go)) {
        ue_set_globals(uw, gn, go);
        write_offsets_file(uw, gn, go);
        __android_log_print(ANDROID_LOG_INFO, TAG,
            "auto-dumped uw=0x%llx gn=0x%llx go=0x%llx",
            (unsigned long long) uw, (unsigned long long) gn, (unsigned long long) go);
    }
}
static void aim_tick() {
    if (g_aim_target < 0) return;
    uint64_t now_ms = monotonic_ms();
    int best = -1;
    float bestAng = g_aim_fov;
    float bestDX = 0, bestDY = 0;
    for (int i = 0; i < g_shm->playerCount && i < MAX_PLAYERS; i++) {
        auto& p = g_shm->players[i];
        if (g_shm->aimPlayersOnly && p.isBot) continue;
        float dX, dY;
        if (g_aim_target == 0) {
            dX = p.deltaX; dY = p.deltaY;
        } else if (g_aim_target == 1) {
            dX = p.chestDX; dY = p.chestDY;
        } else {
            float headAng  = sqrtf(p.deltaX  * p.deltaX  + p.deltaY  * p.deltaY);
            float chestAng = sqrtf(p.chestDX * p.chestDX + p.chestDY * p.chestDY);
            if (headAng < chestAng) { dX = p.deltaX;  dY = p.deltaY; }
            else                    { dX = p.chestDX; dY = p.chestDY; }
        }
        float ang = sqrtf(dX * dX + dY * dY);
        if (ang < bestAng) { bestAng = ang; best = i; bestDX = dX; bestDY = dY; }
    }
    if (best < 0) { g_aim_last_ms = 0; g_aim_track_ms = 0; return; }
    if (g_aim_last_ms == 0 || now_ms - g_aim_last_ms > 80) {
        g_aim_track_ms = now_ms;
    }
    g_aim_last_ms = now_ms;
    if (now_ms - g_aim_track_ms > 400) return;
    float deltaMag = sqrtf(bestDX * bestDX + bestDY * bestDY);
    float k;
    if      (deltaMag > 25.f) k = 0.18f;
    else if (deltaMag > 8.f)  k = 0.12f;
    else                      k = 0.06f;
    k += (float) (rand() % 100) * 0.0004f;
    uintptr_t cam = (uintptr_t) g_shm->cam;
    float curPitch = rd_f(cam + 0x460ULL);
    float curYaw   = rd_f(cam + 0x464ULL);
    float ny = curYaw   + bestDX * (float) g_aim_sign * k;
    float np = curPitch + bestDY * (float) g_aim_sign * k;
    float sy = ny - curYaw, sp = np - curPitch;
    if (fabsf(sy) > 3.f) ny = curYaw   + (sy > 0 ?  3.f : -3.f);
    if (fabsf(sp) > 3.f) np = curPitch + (sp > 0 ?  3.f : -3.f);
    phantom_safe_write(cam + 0x460ULL, &np, 4);
    phantom_safe_write(cam + 0x464ULL, &ny, 4);
}
static void* thread_renamer(void*) {
    static const char* names[] = {
        "FinalizerDaemon",
        "Binder:1_1",
        "Binder:1_2",
        "RenderThread",
        "GpuThread",
        "Signal Catcher",
        "HeapTaskDaemon",
        "TimerQueue",
        "HwUI Task",
        "perfetto_hprof"
    };
    const int n = (int) (sizeof(names) / sizeof(names[0]));
    while (g_running) {
        usleep(30 * 1000000);
        int idx = rand() % n;
        pthread_setname_np(pthread_self(), names[idx]);
    }
    return nullptr;
}
static void* socket_loop(void*);
static void* main_loop(void*) {
    pthread_setname_np(pthread_self(), "RenderThread");
    usleep(2000000);
    uint64_t last_fill_ms = 0;
    bool socks_started = false;
    while (g_running) {
        uintptr_t base = ue_base();
        if (!base) {
            base = phantom_find_module("libUE4.so");
            if (!base) { usleep(200000); continue; }
            ue_set_base(base);
            load_offsets();
        }
        if (!socks_started) {
            socks_started = true;
            pthread_t ts;
            pthread_create(&ts, nullptr, socket_loop, nullptr);
        }
        __sync_fetch_and_add(&g_shm->seq, 1);
        __sync_synchronize();
        g_shm->attached   = 1;
        g_shm->agentPid   = getpid();
        g_shm->moduleBase = base;
        uintptr_t pc  = ue_find_pc_cached();
        uintptr_t cam = ue_cam_cached();
        g_shm->pc = pc;
        if (pc && cam) {
            g_shm->cam = cam;
            phantom_safe_read(cam + 0x454ULL, g_shm->camPos, 12);
            phantom_safe_read(cam + 0x460ULL, g_shm->camRot, 12);
            g_shm->fov       = rd_f(cam + 0x444ULL, 90.f);
            g_shm->localTeam = ue_local_team(pc);
        } else {
            g_shm->cam = 0;
        }
        uint64_t now_ms = monotonic_ms();
        if (cam && (now_ms - last_fill_ms >= 50)) {
            last_fill_ms = now_ms;
            int sw = g_shm->screenW > 0 ? g_shm->screenW : 1920;
            int sh = g_shm->screenH > 0 ? g_shm->screenH : 1080;
            float maxD = g_shm->maxDist > 10.f ? g_shm->maxDist : 400.f;
            g_shm->playerCount  = ue_fill_players(g_shm->camPos, g_shm->camRot, g_shm->fov,
                                                  sw, sh, g_shm->localTeam, maxD,
                                                  g_shm->players, MAX_PLAYERS);
            g_shm->lootCount    = ue_fill_loot(g_shm->camPos, g_shm->camRot, g_shm->fov,
                                               sw, sh, 200.f, g_shm->loot, MAX_LOOT);
            g_shm->vehicleCount = ue_fill_vehicles(g_shm->camPos, g_shm->camRot, g_shm->fov,
                                                   sw, sh, 300.f, g_shm->vehicles, MAX_VEH);
        }
        if (!cam) {
            g_shm->playerCount  = 0;
            g_shm->lootCount    = 0;
            g_shm->vehicleCount = 0;
        }
        snprintf(g_shm->stage, sizeof(g_shm->stage), "%s",
                 pc ? (cam ? "ok" : "no-cam") : "no-pc");
        __sync_synchronize();
        __sync_fetch_and_add(&g_shm->seq, 1);
        pthread_mutex_lock(&g_state_mutex);
        int fd = g_state_client;
        if (fd >= 0) {
            ssize_t n = send(fd, g_shm, sizeof(PhantomShm), MSG_NOSIGNAL | MSG_DONTWAIT);
            if (n < 0 && errno != EAGAIN && errno != EWOULDBLOCK) {
                close(fd);
                g_state_client = -1;
            }
        }
        pthread_mutex_unlock(&g_state_mutex);
        if (g_aim_enabled && cam && g_shm->playerCount > 0) aim_tick();
        usleep(16000 + (rand() & 0x1FFF));
    }
    return nullptr;
}
static void apply_command(int32_t cmd, float val) {
    switch (cmd) {
        case 1:  g_aim_enabled = (val > 0.5f) ? 1 : 0; break;
        case 2:  g_aim_enabled = 0; break;
        case 3:  g_aim_fov = (val > 1.f && val < 360.f) ? val : 120.f; break;
        case 4:  if (val > 10.f && val < 1000.f) g_shm->maxDist = val; break;
        case 5:  g_aim_sign = -g_aim_sign; break;
        case 6: {
            uint64_t uw = 0, gn = 0, go = 0;
            if (phantom_dump_offsets(&uw, &gn, &go)) {
                ue_set_globals(uw, gn, go);
                write_offsets_file(uw, gn, go);
                snprintf(g_shm->stage, sizeof(g_shm->stage), "dumped");
            } else {
                snprintf(g_shm->stage, sizeof(g_shm->stage), "dump-failed");
            }
            break;
        }
        case 7: {
            uintptr_t cam = (uintptr_t) g_shm->cam;
            if (cam) phantom_safe_write(cam + 0x444ULL, &val, 4);
            break;
        }
        case 8:  if (val > 100.f && val < 10000.f) g_shm->screenW = (int) val; break;
        case 9:  if (val > 100.f && val < 10000.f) g_shm->screenH = (int) val; break;
        case 10: {
            int t = (int) val;
            if (t < -1) t = -1;
            if (t > 2) t = 2;
            g_aim_target = t;
            break;
        }
        case 11: g_shm->aimPlayersOnly = (val > 0.5f) ? 1 : 0; break;
    }
}
static int bind_unix(const char* name) {
    int fd = socket(AF_UNIX, SOCK_STREAM, 0);
    if (fd < 0) return -1;
    struct sockaddr_un a{};
    a.sun_family = AF_UNIX;
    a.sun_path[0] = '\0';
    strcpy(a.sun_path + 1, name);
    socklen_t len = offsetof(struct sockaddr_un, sun_path) + 1 + strlen(name);
    if (bind(fd, (struct sockaddr*) &a, len) < 0) { close(fd); return -1; }
    listen(fd, 4);
    return fd;
}
static void* ctl_worker(void* arg) {
    int c = (int) (intptr_t) arg;
    while (g_running) {
        int32_t cmd = 0; float val = 0;
        if (read(c, &cmd, 4) != 4) break;
        if (read(c, &val, 4) != 4) break;
        apply_command(cmd, val);
    }
    close(c);
    return nullptr;
}
static void* socket_loop(void*) {
    pthread_setname_np(pthread_self(), "Binder:1_1");
    int ctl = bind_unix(g_sock_ctl);
    int st  = bind_unix(g_sock_state);
    if (ctl < 0 || st < 0) {
        __android_log_print(ANDROID_LOG_ERROR, TAG, "bind failed ctl=%d st=%d", ctl, st);
        close(ctl); close(st);
        return nullptr;
    }
    int maxfd = ctl > st ? ctl : st;
    while (g_running) {
        fd_set rf;
        FD_ZERO(&rf);
        FD_SET(ctl, &rf);
        FD_SET(st, &rf);
        struct timeval tv{ 0, 200000 };
        if (select(maxfd + 1, &rf, nullptr, nullptr, &tv) <= 0) continue;
        if (FD_ISSET(ctl, &rf)) {
            int c = accept(ctl, nullptr, nullptr);
            if (c >= 0) {
                pthread_t t;
                if (pthread_create(&t, nullptr, ctl_worker, (void*) (intptr_t) c) == 0)
                    pthread_detach(t);
                else
                    close(c);
            }
        }
        if (FD_ISSET(st, &rf)) {
            int c = accept(st, nullptr, nullptr);
            if (c >= 0) {
                pthread_mutex_lock(&g_state_mutex);
                if (g_state_client >= 0) close(g_state_client);
                g_state_client = c;
                pthread_mutex_unlock(&g_state_mutex);
            }
        }
    }
    close(ctl);
    close(st);
    return nullptr;
}
__attribute__((constructor))
static void agent_ctor() {
    prctl(PR_SET_DUMPABLE, 0, 0, 0, 0);
    build_sock_names();
    memset(g_shm, 0, sizeof(PhantomShm));
    g_shm->magic    = PHANTOM_SHM_MAGIC;
    g_shm->agentPid = getpid();
    g_shm->screenW  = 1920;
    g_shm->screenH  = 1080;
    g_shm->maxDist  = 400.f;
    phantom_install_guard();
    stealth_hooks_install();
    load_offsets();
    pthread_t t1;
    pthread_create(&t1, nullptr, main_loop, nullptr);
    pthread_t t2;
    pthread_create(&t2, nullptr, thread_renamer, nullptr);
}
extern "C" JNIEXPORT jint JNI_OnLoad(JavaVM*, void*) {
    return JNI_VERSION_1_6;
}
END_PHANTOM

cat > app/src/main/cpp/guard.cpp << 'END_PHANTOM'
#include <jni.h>
#include <android/log.h>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <unistd.h>
#include <sys/stat.h>
#include <string>
static bool tracer_pid() {
    FILE* f = fopen("/proc/self/status", "r");
    if (!f) return false;
    char line[256];
    while (fgets(line, sizeof(line), f)) {
        if (!strncmp(line, "TracerPid:", 10)) {
            int pid = atoi(line + 10);
            fclose(f);
            return pid != 0;
        }
    }
    fclose(f);
    return false;
}
static bool frida_paths() {
    const char* p[] = {
        "/data/local/tmp/frida-server", "/data/local/tmp/re.frida.server",
        "/data/local/tmp/frida", "/sdcard/frida-server",
        "/system/bin/frida-server", "/system/xbin/frida-server", nullptr
    };
    for (int i = 0; p[i]; ++i) if (access(p[i], F_OK) == 0) return true;
    return false;
}
static bool frida_maps() {
    FILE* f = fopen("/proc/self/maps", "r");
    if (!f) return false;
    char line[512];
    const char* n[] = {
        "frida-agent", "frida-agent-32", "frida-agent-64",
        "gum-js-loop", "gmain", "gdbus", "linjector", "frida-gadget", nullptr
    };
    while (fgets(line, sizeof(line), f)) {
        for (int i = 0; n[i]; ++i) if (strstr(line, n[i])) { fclose(f); return true; }
    }
    fclose(f);
    return false;
}
static bool xposed_maps() {
    FILE* f = fopen("/proc/self/maps", "r");
    if (!f) return false;
    char line[512];
    while (fgets(line, sizeof(line), f)) {
        if (strstr(line, "XposedBridge") || strstr(line, "xposed")
            || strstr(line, "substrate") || strstr(line, "LSPosed")) {
            fclose(f);
            return true;
        }
    }
    fclose(f);
    return false;
}
static bool emulator_check() {
    const char* files[] = {
        "/dev/qemu_pipe", "/dev/socket/qemud",
        "/system/lib/libc_malloc_debug_qemu.so",
        "/sys/qemu_trace", "/system/bin/qemu-props", nullptr
    };
    for (int i = 0; files[i]; ++i) if (access(files[i], F_OK) == 0) return true;
    return false;
}
extern "C" JNIEXPORT void JNICALL Java_com_phantom_loader_NativeGuard_init(JNIEnv*, jclass) {}
extern "C" JNIEXPORT jboolean JNICALL Java_com_phantom_loader_NativeGuard_isSafe(JNIEnv*, jclass) {
    if (tracer_pid())     return JNI_FALSE;
    if (frida_paths())    return JNI_FALSE;
    if (frida_maps())     return JNI_FALSE;
    if (xposed_maps())    return JNI_FALSE;
    if (emulator_check()) return JNI_FALSE;
    return JNI_TRUE;
}
extern "C" JNIEXPORT jboolean JNICALL Java_com_phantom_loader_NativeGuard_hasFrida(JNIEnv*, jclass) {
    return (frida_paths() || frida_maps()) ? JNI_TRUE : JNI_FALSE;
}
extern "C" JNIEXPORT jboolean JNICALL Java_com_phantom_loader_NativeGuard_hasDebugger(JNIEnv*, jclass) {
    return tracer_pid() ? JNI_TRUE : JNI_FALSE;
}
extern "C" JNIEXPORT jboolean JNICALL Java_com_phantom_loader_NativeGuard_hasXposed(JNIEnv*, jclass) {
    return xposed_maps() ? JNI_TRUE : JNI_FALSE;
}
extern "C" JNIEXPORT jboolean JNICALL Java_com_phantom_loader_NativeGuard_hasEmulator(JNIEnv*, jclass) {
    return emulator_check() ? JNI_TRUE : JNI_FALSE;
}
extern "C" JNIEXPORT jboolean JNICALL Java_com_phantom_loader_NativeGuard_libcHooked(JNIEnv*, jclass) {
    return JNI_FALSE;
}
extern "C" JNIEXPORT jstring JNICALL Java_com_phantom_loader_NativeGuard_deviceFingerprint(JNIEnv* env, jclass) {
    std::string fp;
    char buf[256];
    FILE* f = fopen("/proc/sys/kernel/random/boot_id", "r");
    if (f) { if (fgets(buf, sizeof(buf), f)) fp += buf; fclose(f); }
    fp += "|";
    f = fopen("/system/build.prop", "r");
    if (f) {
        while (fgets(buf, sizeof(buf), f)) {
            if (!strncmp(buf, "ro.product.model=", 17)) { fp += buf; break; }
        }
        fclose(f);
    }
    return env->NewStringUTF(fp.c_str());
}
END_PHANTOM

cat > app/src/main/cpp/stealth_hooks.cpp << 'END_PHANTOM'
#define _GNU_SOURCE
#include <dlfcn.h>
#include <fcntl.h>
#include <cstdarg>
#include <cstring>
#include <cstdio>
#include <cstdint>
#include <unistd.h>
#include <sys/mman.h>
#include <sys/syscall.h>
#include <sys/prctl.h>
#include <sys/stat.h>
#include <link.h>
#include <dirent.h>
#include <cerrno>
#include <vector>
#include <string>
#include <android/log.h>
#include "safe_mem.h"
#define TAG "stealth"
static bool is_hidden(const char* s) {
    if (!s) return false;
    return strstr(s, "libhwui_ext.so") != nullptr ||
           strstr(s, "libguard.so") != nullptr;
}
static bool is_maps_path(const char* p) {
    if (!p) return false;
    if (strncmp(p, "/proc/", 6) != 0) return false;
    return strstr(p, "/maps") != nullptr || strstr(p, "/smaps") != nullptr;
}
static bool is_status_path(const char* p) {
    if (!p) return false;
    if (strncmp(p, "/proc/", 6) != 0) return false;
    return strstr(p, "/status") != nullptr;
}
static bool is_map_files_dir(const char* p) {
    if (!p) return false;
    return strstr(p, "/map_files") != nullptr;
}
static bool insn_safe_to_relocate(uint32_t insn) {
    if ((insn & 0x7C000000u) == 0x14000000u) return false;
    if ((insn & 0xFF000010u) == 0x54000000u) return false;
    if ((insn & 0x7F000000u) == 0x34000000u) return false;
    if ((insn & 0x7F000000u) == 0x35000000u) return false;
    if ((insn & 0x9F000000u) == 0x90000000u) return false;
    if ((insn & 0x9F000000u) == 0x10000000u) return false;
    if ((insn & 0x3B000000u) == 0x18000000u) return false;
    return true;
}
static void* make_trampoline(void* target) {
    uintptr_t tp = (uintptr_t) target;
    uint32_t* code = (uint32_t*) tp;
    for (int i = 0; i < 4; i++) {
        if (!insn_safe_to_relocate(code[i])) return nullptr;
    }
    void* mem = mmap(nullptr, 0x1000, PROT_READ | PROT_WRITE,
                     MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (mem == MAP_FAILED) return nullptr;
    memcpy(mem, target, 16);
    uintptr_t back = tp + 16;
    uintptr_t here = (uintptr_t) mem + 16;
    int64_t bd = (int64_t) back - (int64_t) here;
    if (bd < -(1LL << 27) || bd > (1LL << 27)) {
        munmap(mem, 0x1000); return nullptr;
    }
    *(uint32_t*) ((char*) mem + 16) = 0x14000000u | ((uint32_t) ((bd >> 2) & 0x03FFFFFFu));
    if (mprotect(mem, 0x1000, PROT_READ | PROT_EXEC) != 0) {
        munmap(mem, 0x1000); return nullptr;
    }
    __builtin___clear_cache((char*) mem, (char*) ((uintptr_t) mem + 0x1000));
    return mem;
}
static bool patch_target(void* target, void* hook) {
    int64_t dh = (int64_t) (uintptr_t) hook - (int64_t) (uintptr_t) target;
    if (dh < -(1LL << 27) || dh > (1LL << 27)) return false;
    uintptr_t tp = (uintptr_t) target & ~0xFFFULL;
    if (mprotect((void*) tp, 0x2000, PROT_READ | PROT_WRITE) != 0) return false;
    *(uint32_t*) target = 0x14000000u | ((uint32_t) ((dh >> 2) & 0x03FFFFFFu));
    __builtin___clear_cache((char*) target, (char*) ((uintptr_t) target + 4));
    mprotect((void*) tp, 0x2000, PROT_READ | PROT_EXEC);
    return true;
}
static bool install_hook(void* target, void* hook, void** trampoline_out) {
    void* tr = make_trampoline(target);
    if (!tr) return false;
    if (!patch_target(target, hook)) { munmap(tr, 0x1000); return false; }
    *trampoline_out = tr;
    return true;
}
static int open_filtered_maps() {
    int src = (int) syscall(__NR_openat, -100, "/proc/self/maps", O_RDONLY, 0);
    if (src < 0) return -1;
    int dst = (int) syscall(__NR_memfd_create, "m", 0);
    if (dst < 0) { close(src); return -1; }
    std::vector<char> buf;
    char tmp[4096];
    ssize_t n;
    while ((n = read(src, tmp, sizeof(tmp))) > 0)
        buf.insert(buf.end(), tmp, tmp + n);
    close(src);
    if (buf.empty()) { close(dst); return -1; }
    std::string filtered;
    size_t i = 0;
    while (i < buf.size()) {
        size_t nl = i;
        while (nl < buf.size() && buf[nl] != '\n') nl++;
        if (nl < buf.size()) nl++;
        std::string line(buf.begin() + i, buf.begin() + nl);
        if (!is_hidden(line.c_str())) filtered += line;
        i = nl;
    }
    size_t off = 0;
    while (off < filtered.size()) {
        ssize_t w = write(dst, filtered.c_str() + off, filtered.size() - off);
        if (w <= 0) break;
        off += (size_t) w;
    }
    lseek(dst, 0, SEEK_SET);
    return dst;
}
static int open_filtered_status() {
    int src = (int) syscall(__NR_openat, -100, "/proc/self/status", O_RDONLY, 0);
    if (src < 0) return -1;
    int dst = (int) syscall(__NR_memfd_create, "s", 0);
    if (dst < 0) { close(src); return -1; }
    std::vector<char> buf;
    char tmp[4096];
    ssize_t n;
    while ((n = read(src, tmp, sizeof(tmp))) > 0)
        buf.insert(buf.end(), tmp, tmp + n);
    close(src);
    if (buf.empty()) { close(dst); return -1; }
    std::string out;
    size_t i = 0;
    while (i < buf.size()) {
        size_t nl = i;
        while (nl < buf.size() && buf[nl] != '\n') nl++;
        if (nl < buf.size()) nl++;
        std::string line(buf.begin() + i, buf.begin() + nl);
        if (strncmp(line.c_str(), "TracerPid:", 10) == 0) {
            out += "TracerPid:\t0\n";
        } else {
            out += line;
        }
        i = nl;
    }
    size_t off = 0;
    while (off < out.size()) {
        ssize_t w = write(dst, out.c_str() + off, out.size() - off);
        if (w <= 0) break;
        off += (size_t) w;
    }
    lseek(dst, 0, SEEK_SET);
    return dst;
}
static int (*orig_openat)(int, const char*, int, ...) = nullptr;
static int (*orig_openat64)(int, const char*, int, ...) = nullptr;
static int (*orig_open)(const char*, int, ...) = nullptr;
static int (*orig_open64)(const char*, int, ...) = nullptr;
static FILE* (*orig_fopen)(const char*, const char*) = nullptr;
static FILE* (*orig_fopen64)(const char*, const char*) = nullptr;
static DIR* (*orig_opendir)(const char*) = nullptr;
static int (*orig_dl_iterate)(int (*)(struct dl_phdr_info*, size_t, void*), void*) = nullptr;
static int hook_openat(int dirfd, const char* pathname, int flags, ...) {
    va_list ap; va_start(ap, flags);
    mode_t mode = va_arg(ap, mode_t);
    va_end(ap);
    if (is_status_path(pathname)) {
        int fd = open_filtered_status();
        if (fd >= 0) return fd;
    }
    if (is_maps_path(pathname)) {
        int fd = open_filtered_maps();
        if (fd >= 0) return fd;
    }
    if (orig_openat) return orig_openat(dirfd, pathname, flags, mode);
    errno = ENOSYS;
    return -1;
}
static int hook_openat64(int dirfd, const char* pathname, int flags, ...) {
    va_list ap; va_start(ap, flags);
    mode_t mode = va_arg(ap, mode_t);
    va_end(ap);
    if (is_status_path(pathname)) {
        int fd = open_filtered_status();
        if (fd >= 0) return fd;
    }
    if (is_maps_path(pathname)) {
        int fd = open_filtered_maps();
        if (fd >= 0) return fd;
    }
    if (orig_openat64) return orig_openat64(dirfd, pathname, flags, mode);
    errno = ENOSYS;
    return -1;
}
static int hook_open(const char* pathname, int flags, ...) {
    va_list ap; va_start(ap, flags);
    mode_t mode = va_arg(ap, mode_t);
    va_end(ap);
    if (is_status_path(pathname)) {
        int fd = open_filtered_status();
        if (fd >= 0) return fd;
    }
    if (is_maps_path(pathname)) {
        int fd = open_filtered_maps();
        if (fd >= 0) return fd;
    }
    if (orig_open) return orig_open(pathname, flags, mode);
    errno = ENOSYS;
    return -1;
}
static int hook_open64(const char* pathname, int flags, ...) {
    va_list ap; va_start(ap, flags);
    mode_t mode = va_arg(ap, mode_t);
    va_end(ap);
    if (is_status_path(pathname)) {
        int fd = open_filtered_status();
        if (fd >= 0) return fd;
    }
    if (is_maps_path(pathname)) {
        int fd = open_filtered_maps();
        if (fd >= 0) return fd;
    }
    if (orig_open64) return orig_open64(pathname, flags, mode);
    errno = ENOSYS;
    return -1;
}
static FILE* hook_fopen(const char* pathname, const char* mode) {
    if (is_status_path(pathname)) {
        int fd = open_filtered_status();
        if (fd >= 0) {
            FILE* f = fdopen(fd, mode);
            if (f) return f;
            close(fd);
        }
    }
    if (is_maps_path(pathname)) {
        int fd = open_filtered_maps();
        if (fd >= 0) {
            FILE* f = fdopen(fd, mode);
            if (f) return f;
            close(fd);
        }
    }
    if (orig_fopen) return orig_fopen(pathname, mode);
    return nullptr;
}
static FILE* hook_fopen64(const char* pathname, const char* mode) {
    if (is_status_path(pathname)) {
        int fd = open_filtered_status();
        if (fd >= 0) {
            FILE* f = fdopen(fd, mode);
            if (f) return f;
            close(fd);
        }
    }
    if (is_maps_path(pathname)) {
        int fd = open_filtered_maps();
        if (fd >= 0) {
            FILE* f = fdopen(fd, mode);
            if (f) return f;
            close(fd);
        }
    }
    if (orig_fopen64) return orig_fopen64(pathname, mode);
    return nullptr;
}
static DIR* hook_opendir(const char* pathname) {
    if (is_map_files_dir(pathname)) return nullptr;
    if (orig_opendir) return orig_opendir(pathname);
    return nullptr;
}
struct IterCtx {
    int (*cb)(struct dl_phdr_info*, size_t, void*);
    void* data;
};
static int iter_wrapper(struct dl_phdr_info* info, size_t sz, void* d) {
    auto* c = static_cast<IterCtx*>(d);
    if (info->dlpi_name && is_hidden(info->dlpi_name)) return 0;
    return c->cb(info, sz, c->data);
}
static int hook_dl_iterate(int (*cb)(struct dl_phdr_info*, size_t, void*), void* data) {
    IterCtx ctx{ cb, data };
    if (orig_dl_iterate) return orig_dl_iterate(iter_wrapper, &ctx);
    return 0;
}
extern "C" void stealth_hooks_install() {
    static bool s_installed = false;
    if (s_installed) return;
    s_installed = true;
    prctl(PR_SET_DUMPABLE, 0, 0, 0, 0);
    __android_log_print(ANDROID_LOG_INFO, TAG, "stealth init");
    void* p = dlsym(RTLD_DEFAULT, "dl_iterate_phdr");
    if (p) {
        void* tr = nullptr;
        if (install_hook(p, (void*) hook_dl_iterate, &tr)) {
            orig_dl_iterate = (int (*)(int (*)(struct dl_phdr_info*, size_t, void*), void*)) tr;
            __android_log_print(ANDROID_LOG_INFO, TAG, "hooked dl_iterate_phdr");
        }
    }
    p = dlsym(RTLD_DEFAULT, "openat");
    if (p) {
        void* tr = nullptr;
        if (install_hook(p, (void*) hook_openat, &tr)) {
            orig_openat = (int (*)(int, const char*, int, ...)) tr;
            __android_log_print(ANDROID_LOG_INFO, TAG, "hooked openat");
        }
    }
    p = dlsym(RTLD_DEFAULT, "openat64");
    if (p) {
        void* tr = nullptr;
        if (install_hook(p, (void*) hook_openat64, &tr)) {
            orig_openat64 = (int (*)(int, const char*, int, ...)) tr;
            __android_log_print(ANDROID_LOG_INFO, TAG, "hooked openat64");
        }
    }
    p = dlsym(RTLD_DEFAULT, "open");
    if (p) {
        void* tr = nullptr;
        if (install_hook(p, (void*) hook_open, &tr)) {
            orig_open = (int (*)(const char*, int, ...)) tr;
            __android_log_print(ANDROID_LOG_INFO, TAG, "hooked open");
        }
    }
    p = dlsym(RTLD_DEFAULT, "open64");
    if (p) {
        void* tr = nullptr;
        if (install_hook(p, (void*) hook_open64, &tr)) {
            orig_open64 = (int (*)(const char*, int, ...)) tr;
            __android_log_print(ANDROID_LOG_INFO, TAG, "hooked open64");
        }
    }
    p = dlsym(RTLD_DEFAULT, "fopen");
    if (p) {
        void* tr = nullptr;
        if (install_hook(p, (void*) hook_fopen, &tr)) {
            orig_fopen = (FILE* (*)(const char*, const char*)) tr;
            __android_log_print(ANDROID_LOG_INFO, TAG, "hooked fopen");
        }
    }
    p = dlsym(RTLD_DEFAULT, "fopen64");
    if (p) {
        void* tr = nullptr;
        if (install_hook(p, (void*) hook_fopen64, &tr)) {
            orig_fopen64 = (FILE* (*)(const char*, const char*)) tr;
            __android_log_print(ANDROID_LOG_INFO, TAG, "hooked fopen64");
        }
    }
    p = dlsym(RTLD_DEFAULT, "opendir");
    if (p) {
        void* tr = nullptr;
        if (install_hook(p, (void*) hook_opendir, &tr)) {
            orig_opendir = (DIR* (*)(const char*)) tr;
            __android_log_print(ANDROID_LOG_INFO, TAG, "hooked opendir");
        }
    }
}
END_PHANTOM
