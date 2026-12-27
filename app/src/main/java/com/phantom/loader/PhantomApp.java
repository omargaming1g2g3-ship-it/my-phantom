package com.phantom.loader;

import android.app.Application;
import android.content.Context;
import android.content.pm.ApplicationInfo;
import android.content.pm.PackageManager;
import android.util.Log;
import java.util.ArrayList;
import java.util.List;

public class PhantomApp extends Application {

    private static final String TAG = "PhantomApp";

    @Override
    protected void attachBaseContext(Context base) {
        super.attachBaseContext(base);
        try {
            // الطريقة الرسمية لـ BlackBox: doAttachBaseContext(Context, ClientConfiguration)
            top.niunaijun.blackbox.BlackBoxCore.get().doAttachBaseContext(
                    base,
                    new top.niunaijun.blackbox.entity.ClientConfiguration() {
                        @Override
                        public String getHostPackageName() {
                            return base.getPackageName();
                        }
                    }
            );
        } catch (Throwable t) {
            Log.e(TAG, "doAttachBaseContext failed", t);
        }
    }

    @Override
    public void onCreate() {
        super.onCreate();
        try {
            top.niunaijun.blackbox.BlackBoxCore.get().doCreate();
        } catch (Throwable t) {
            Log.e(TAG, "doCreate failed", t);
        }

        try {
            NativeGuard.init();
            Stealth.harden(this);
            EncryptedPrefs.init(this);
            Offsets.init(this);
        } catch (Throwable t) {
            Log.e(TAG, "init failed", t);
        }
    }

    // ... باقي الدوال (isGuestProcessStatic, findAllPubgPackages, ...) تبقى كما هي ...
}

    @Override
    public void onCreate() {
        super.onCreate();
        try {
            top.niunaijun.blackbox.BlackBoxCore.get().doCreate();
        } catch (Throwable ignored) {}
        try { NativeGuard.init(); } catch (Throwable ignored) {}
        try { Stealth.harden(this); } catch (Throwable ignored) {}
        try { EncryptedPrefs.init(this); } catch (Throwable ignored) {}
        try {
            if (!isGuestProcessStatic(this)) Offsets.init(this);
        } catch (Throwable ignored) {}
        // AgentLoader.load is deferred to InjectProvider (waits for libUE4.so + jitter).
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
        String[] known = {
            "com.tencent.ig",
            "com.tencent.igfit",   // PUBG Mobile FLASH
            "com.tencent.iglite",
            "com.pubg.krmobile",
            "com.vng.pubgmobile",
            "com.rekoo.pubgm",
            "com.pubg.imobile",
            "com.pubg.bd"
        };
        PackageManager pm = ctx.getPackageManager();
        for (String p : known) {
            try {
                if (pm.getApplicationInfo(p, 0) != null && !out.contains(p)) out.add(p);
            } catch (PackageManager.NameNotFoundException ignored) {}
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
