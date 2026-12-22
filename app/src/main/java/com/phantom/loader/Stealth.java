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
        try {
            if (NativeGuard.hasTaskTrace()) { sSafe = false; return false; }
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
