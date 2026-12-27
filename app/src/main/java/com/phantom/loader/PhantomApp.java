// language: Java, file: app/src/main/java/com/phantom/loader/PhantomApp.java
package com.phantom.loader;

import android.app.Application;
import android.content.Context;
import android.content.pm.ApplicationInfo;
import android.content.pm.PackageManager;
import android.util.Log;

import java.lang.reflect.Method;
import java.lang.reflect.Proxy;
import java.util.ArrayList;
import java.util.List;

public class PhantomApp extends Application {

    private static final String TAG = "PhantomApp";

    @Override
    protected void attachBaseContext(Context base) {
        super.attachBaseContext(base);
        try {
            Object core = top.niunaijun.blackbox.BlackBoxCore.get();
            Method doAttach = null;
            for (Method m : core.getClass().getMethods()) {
                if (m.getName().equals("doAttachBaseContext") && m.getParameterCount() == 2) {
                    doAttach = m;
                    break;
                }
            }
            if (doAttach == null) return;

            Class<?> cfgType = doAttach.getParameterTypes()[1];
            Object cfg;
            if (cfgType.isInterface()) {
                cfg = Proxy.newProxyInstance(
                        cfgType.getClassLoader(),
                        new Class<?>[]{cfgType},
                        (proxy, method, args) -> {
                            if ("getHostPackageName".equals(method.getName()))
                                return base.getPackageName();
                            Class<?> rt = method.getReturnType();
                            if (rt == boolean.class) return false;
                            if (rt == int.class) return 0;
                            if (rt == long.class) return 0L;
                            if (rt == float.class) return 0f;
                            if (rt == double.class) return 0d;
                            return null;
                        });
            } else {
                cfg = cfgType.getDeclaredConstructor().newInstance();
                try {
                    Method setter = cfgType.getMethod("setHostPackageName", String.class);
                    setter.invoke(cfg, base.getPackageName());
                } catch (Throwable ignored) {}
            }
            doAttach.invoke(core, base, cfg);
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

        try { NativeGuard.init(); } catch (Throwable t) { Log.e(TAG, "NativeGuard", t); }
        try { Stealth.harden(this); } catch (Throwable t) { Log.e(TAG, "Stealth", t); }
        try { EncryptedPrefs.init(this); } catch (Throwable t) { Log.e(TAG, "Prefs", t); }
        try {
            if (!isGuestProcessStatic(this)) Offsets.init(this);
        } catch (Throwable t) {
            Log.e(TAG, "Offsets", t);
        }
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
                new java.io.InputStreamReader(
                        new java.io.FileInputStream("/proc/self/maps")))) {
            String line;
            while ((line = r.readLine()) != null) {
                if (line.contains("libUE4.so")) return true;
            }
        } catch (Throwable ignored) {}
        return false;
    }

    private static String currentProcessNameStatic() {
        try (java.io.BufferedReader r = new java.io.BufferedReader(
                new java.io.InputStreamReader(
                        new java.io.FileInputStream("/proc/self/cmdline")))) {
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
                "com.tencent.igfit",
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
                if (pm.getApplicationInfo(p, 0) != null && !out.contains(p))
                    out.add(p);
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
