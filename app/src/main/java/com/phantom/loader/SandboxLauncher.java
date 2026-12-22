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
