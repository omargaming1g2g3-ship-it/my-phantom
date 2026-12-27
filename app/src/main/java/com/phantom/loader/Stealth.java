package com.phantom.loader;

import android.content.Context;
import android.os.Build;
import android.os.Debug;
import java.util.Random;

public final class Stealth {
    private static volatile boolean sSafe = true;
    private static volatile long sLastCheck = 0L;
    private static final long CACHE_MS = 2000L;
    private static final Random R = new Random();

    private static final String[] THREAD_POOL = {
        "AsyncTask #1", "AsyncTask #2", "AsyncTask #3",
        "pool-worker-1", "pool-worker-2", "pool-worker-3",
        "Binder:1_1", "Binder:1_2", "Binder:1_3",
        "FinalizerDaemon", "FinalizerWatchdogDaemon",
        "GLThread", "RenderThread", "hwuiTask0"
    };

    private Stealth() {}

    public static void harden(Context ctx) {
        try {
            Thread.currentThread().setName(randomName());
            if (isEmulator()) sSafe = false;
        } catch (Throwable ignored) {}
    }

    /** Used by AgentBridge for background thread names. */
    public static String nextThreadName() {
        return THREAD_POOL[R.nextInt(THREAD_POOL.length)];
    }

    public static boolean isSafe() {
        long now = System.currentTimeMillis();
        if (now - sLastCheck < CACHE_MS) return sSafe;
        sLastCheck = now;
        try {
            if (Debug.isDebuggerConnected() || Debug.waitingForDebugger()) {
                sSafe = false;
                return false;
            }
        } catch (Throwable ignored) {}
        try {
            if (NativeGuard.hasTaskTrace()) {
                sSafe = false;
                return false;
            }
        } catch (Throwable ignored) {}
        sSafe = NativeGuard.isSafe();
        return sSafe;
    }

    private static String randomName() {
        String chars = "abcdefghijklmnopqrstuvwxyz0123456789";
        StringBuilder sb = new StringBuilder();
        for (int i = 0; i < 8; i++) sb.append(chars.charAt(R.nextInt(chars.length())));
        return sb.toString();
    }

    public static boolean isEmulator() {
        String[] props = {
            Build.FINGERPRINT, Build.MODEL, Build.PRODUCT,
            Build.HARDWARE, Build.MANUFACTURER, Build.BRAND, Build.DEVICE
        };
        for (String p : props) {
            if (p == null) continue;
            String l = p.toLowerCase();
            if (l.contains("generic") || l.contains("emulator") ||
                l.contains("sdk_gphone") || l.contains("vbox") ||
                l.contains("goldfish") || l.contains("ranchu")) return true;
        }
        return false;
    }
}
