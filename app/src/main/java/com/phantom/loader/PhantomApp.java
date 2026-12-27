// language: Java, file: app/src/main/java/com/phantom/loader/PhantomApp.java
package com.phantom.loader;

import android.app.Application;
import android.content.Context;
import android.content.pm.ApplicationInfo;
import android.content.pm.PackageManager;
import java.util.ArrayList;
import java.util.List;

public class PhantomApp extends Application {

    @Override
    protected void attachBaseContext(Context base) {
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
                        cfgType.getClassLoader(), new Class<?>[]{cfgType},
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
