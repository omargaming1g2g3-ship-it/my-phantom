package com.phantom.loader;

import android.app.Activity;
import android.app.AlertDialog;
import android.content.Context;
import android.content.pm.ApplicationInfo;
import android.content.pm.PackageInfo;
import android.content.pm.PackageManager;
import android.util.Log;

import top.niunaijun.blackbox.BlackBoxCore;

import java.lang.reflect.Method;
import java.util.List;

public final class SandboxLauncher {
    private static final String TAG = "phantom_sandbox";
    private static final StringBuilder LOG = new StringBuilder();

    private static void log(String s) {
        Log.i(TAG, s);
        LOG.append(s).append('\n');
    }

    private static void showLog(Context ctx) {
        String text = LOG.toString();
        if (text.length() > 4500) text = text.substring(0, 4500) + "\n...(truncated)";
        try {
            if (ctx instanceof Activity && !((Activity) ctx).isFinishing()) {
                new AlertDialog.Builder(ctx)
                        .setTitle("Launch diagnostics")
                        .setMessage(text)
                        .setPositiveButton("OK", null)
                        .show();
            }
        } catch (Throwable ignored) {}
    }

    private static boolean okResult(Object r) {
        if (r instanceof Boolean) return (Boolean) r;
        if (r instanceof Integer) return ((Integer) r) >= 0;
        return true;
    }

    private static String pkgOf(Object o) {
        if (o instanceof ApplicationInfo) return ((ApplicationInfo) o).packageName;
        if (o instanceof PackageInfo) return ((PackageInfo) o).packageName;
        return null;
    }

    private static String[] splitsOf(Object o) {
        if (o instanceof ApplicationInfo) {
            return ((ApplicationInfo) o).splitSourceDirs;
        }
        if (o instanceof PackageInfo) {
            PackageInfo pi = (PackageInfo) o;
            return pi.applicationInfo != null ? pi.applicationInfo.splitSourceDirs : null;
        }
        return null;
    }

    private static String srcOf(Object o) {
        if (o instanceof ApplicationInfo) return ((ApplicationInfo) o).sourceDir;
        if (o instanceof PackageInfo) {
            PackageInfo pi = (PackageInfo) o;
            return pi.applicationInfo != null ? pi.applicationInfo.sourceDir : null;
        }
        return null;
    }

    private static String natOf(Object o) {
        if (o instanceof ApplicationInfo) return ((ApplicationInfo) o).nativeLibraryDir;
        if (o instanceof PackageInfo) {
            PackageInfo pi = (PackageInfo) o;
            return pi.applicationInfo != null ? pi.applicationInfo.nativeLibraryDir : null;
        }
        return null;
    }

    public static boolean launch(Context ctx, String pkg) {
        LOG.setLength(0);
        log("launch(" + pkg + ")");

        try {
            BlackBoxCore core = BlackBoxCore.get();

            try {
                PackageManager pm = ctx.getPackageManager();
                ApplicationInfo phoneAi = pm.getApplicationInfo(pkg, 0);
                int phoneSplits = phoneAi.splitSourceDirs == null ? 0 : phoneAi.splitSourceDirs.length;
                log("phone: base=" + phoneAi.sourceDir);
                log("phone: splits=" + phoneSplits);
                if (phoneSplits > 0) {
                    for (String s : phoneAi.splitSourceDirs) log("  split: " + s);
                }
            } catch (Throwable t) {
                log("phone ai read: " + t);
            }

            boolean installed = false;
            try {
                List<?> list = core.getInstalledPackages(0, 0);
                log("installedCount=" + (list == null ? -1 : list.size()));
                if (list != null) {
                    for (Object o : list) {
                        if (o == null) continue;
                        if (pkg.equals(pkgOf(o))) {
                            installed = true;
                            String[] sp = splitsOf(o);
                            log("sandbox ai: splits=" + (sp == null ? 0 : sp.length)
                                    + " src=" + srcOf(o)
                                    + " nat=" + natOf(o));
                            break;
                        }
                    }
                }
            } catch (Throwable t) {
                log("getInstalledPackages: " + t);
            }
            log("installed=" + installed);

            if (!installed) {
                boolean called = false;
                for (Method m : core.getClass().getMethods()) {
                    if (!m.getName().startsWith("install")) continue;
                    Class<?>[] pt = m.getParameterTypes();
                    try {
                        if (pt.length == 2 && pt[0] == String.class && pt[1] == int.class) {
                            Object r = m.invoke(core, pkg, 0);
                            log("call " + m.getName() + "(String,int) -> " + r);
                            called = true;
                        } else if (pt.length == 1 && pt[0] == String.class) {
                            Object r = m.invoke(core, pkg);
                            log("call " + m.getName() + "(String) -> " + r);
                            called = true;
                        }
                    } catch (Throwable t) {
                        log("call " + m.getName() + " failed: " + t);
                    }
                }
                log("installCalled=" + called);

                for (int attempt = 0; attempt < 3 && !installed; attempt++) {
                    try { Thread.sleep(400); } catch (Throwable ignored) {}
                    try {
                        List<?> list = core.getInstalledPackages(0, 0);
                        if (list != null) {
                            for (Object o : list) {
                                if (o == null) continue;
                                if (pkg.equals(pkgOf(o))) {
                                    installed = true;
                                    String[] sp = splitsOf(o);
                                    log("after-install ai: splits=" + (sp == null ? 0 : sp.length)
                                            + " src=" + srcOf(o)
                                            + " nat=" + natOf(o));
                                    break;
                                }
                            }
                        }
                    } catch (Throwable t) { log("recheck: " + t); }
                }
                log("installedAfter=" + installed);
            }

            if (!installed) {
                log("RESULT: not installed in sandbox");
                showLog(ctx);
                return false;
            }

            boolean launched = false;
            boolean tried = false;
            for (Method m : core.getClass().getMethods()) {
                String name = m.getName();
                if (!name.equals("launchApk") && !name.equals("launchApp")) continue;
                Class<?>[] pt = m.getParameterTypes();
                try {
                    if (pt.length == 2 && pt[0] == String.class && pt[1] == int.class) {
                        Object r = m.invoke(core, pkg, 0);
                        log("call " + name + "(String,int) -> " + r);
                        tried = true;
                        if (okResult(r)) launched = true;
                    } else if (pt.length == 1 && pt[0] == String.class) {
                        Object r = m.invoke(core, pkg);
                        log("call " + name + "(String) -> " + r);
                        tried = true;
                        if (okResult(r)) launched = true;
                    }
                } catch (Throwable t) {
                    log("call " + name + " failed: " + t);
                }
            }
            log("triedLaunch=" + tried + " launched=" + launched);

            if (!launched) {
                showLog(ctx);
                return false;
            }
            return true;

        } catch (Throwable t) {
            log("FATAL: " + t);
            showLog(ctx);
            return false;
        }
    }
}
