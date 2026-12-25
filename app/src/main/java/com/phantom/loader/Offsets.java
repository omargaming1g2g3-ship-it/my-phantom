package com.phantom.loader;

import android.content.Context;
import android.util.Log;

import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.nio.charset.StandardCharsets;

/**
 * Offsets.java — public, atomic, JSON-backed.
 * Both Java and native (agent.cpp) read/write the same file:
 *   /data/data/com.phantom.loader/files/offsets.json
 */
public final class Offsets {
    private static final String TAG = "phantom_offsets";
    private static final String FILE_NAME = "offsets.json";
    private static final String TMP_NAME  = "offsets.json.tmp";
    private static final int    MAX_BYTES = 4096;

    public static volatile String dumpPath = null;

    // Immutable snapshot — one volatile reference swaps all three atomically
    private static final class Holder {
        final long uw, gn, go;
        Holder(long uw, long gn, long go) {
            this.uw = uw; this.gn = gn; this.go = go;
        }
    }

    private static volatile Holder sCurrent = new Holder(0L, 0L, 0L);
    private static volatile File sFile = null;
    private static volatile File sTmp  = null;

    public static void init(Context ctx) {
        if (ctx == null) return;
        try {
            File dir = ctx.getFilesDir();
            sFile = new File(dir, FILE_NAME);
            sTmp  = new File(dir, TMP_NAME);
            dumpPath = sFile.getAbsolutePath();
            reload();
        } catch (Throwable t) {
            Log.e(TAG, "init failed", t);
        }
    }

    public static long[] snapshot() {
        Holder h = sCurrent;
        return new long[]{ h.uw, h.gn, h.go };
    }

    public static long getUWorld()   { return sCurrent.uw; }
    public static long getGNames()   { return sCurrent.gn; }
    public static long getGObjects() { return sCurrent.go; }

    public static boolean save(long uw, long gn, long go) {
        if (uw <= 0 || gn <= 0 || go <= 0) {
            Log.w(TAG, "save: invalid uw=" + Long.toHexString(uw)
                + " gn=" + Long.toHexString(gn) + " go=" + Long.toHexString(go));
            return false;
        }
        if (sFile == null || sTmp == null) {
            Log.w(TAG, "save: not initialised");
            return false;
        }
        String json = "{\"UWorld\":\"0x" + Long.toHexString(uw)
            + "\",\"GNames\":\"0x" + Long.toHexString(gn)
            + "\",\"GUObject\":\"0x" + Long.toHexString(go) + "\"}";
        byte[] data = json.getBytes(StandardCharsets.UTF_8);
        if (data.length > MAX_BYTES) {
            Log.w(TAG, "save: payload too large (" + data.length + ")");
            return false;
        }
        try (FileOutputStream out = new FileOutputStream(sTmp)) {
            out.write(data);
            out.getFD().sync();
        } catch (Throwable t) {
            Log.e(TAG, "save: temp write failed", t);
            try { sTmp.delete(); } catch (Throwable ignored) {}
            return false;
        }
        try {
            if (sFile.exists()) sFile.delete();
            if (!sTmp.renameTo(sFile)) {
                Log.e(TAG, "save: rename failed");
                try { sTmp.delete(); } catch (Throwable ignored) {}
                return false;
            }
        } catch (Throwable t) {
            Log.e(TAG, "save: rename exception", t);
            return false;
        }
        // swap only after disk is updated
        sCurrent = new Holder(uw, gn, go);
        return true;
    }

    public static boolean reload() {
        if (sFile == null) {
            Log.w(TAG, "reload: not initialised");
            return false;
        }
        if (!sFile.exists()) return false;
        String json;
        try {
            long len = sFile.length();
            if (len <= 0) {
                Log.w(TAG, "reload: empty file");
                return false;
            }
            if (len > MAX_BYTES) {
                Log.w(TAG, "reload: file too large (" + len + ")");
                return false;
            }
            byte[] buf = new byte[(int) len];
            int off = 0;
            try (FileInputStream in = new FileInputStream(sFile)) {
                int n;
                while (off < buf.length && (n = in.read(buf, off, buf.length - off)) > 0) {
                    off += n;
                }
            }
            if (off != buf.length) {
                Log.w(TAG, "reload: short read (" + off + "/" + buf.length + ")");
                return false;
            }
            json = new String(buf, StandardCharsets.UTF_8);
        } catch (Throwable t) {
            Log.e(TAG, "reload: read failed", t);
            return false;
        }
        long uw = parseHex(json, "\"UWorld\":\"0x");
        long gn = parseHex(json, "\"GNames\":\"0x");
        long go = parseHex(json, "\"GUObject\":\"0x");
        if (uw <= 0 || gn <= 0 || go <= 0) {
            Log.w(TAG, "reload: invalid parse uw=" + Long.toHexString(uw)
                + " gn=" + Long.toHexString(gn) + " go=" + Long.toHexString(go));
            return false;
        }
        sCurrent = new Holder(uw, gn, go);
        return true;
    }

    private static long parseHex(String json, String key) {
        int i = json.indexOf(key);
        if (i < 0) return 0L;
        i += key.length();
        int j = i;
        while (j < json.length()) {
            char c = json.charAt(j);
            if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F')))
                break;
            j++;
        }
        if (j == i) return 0L;
        try { return Long.parseUnsignedLong(json.substring(i, j), 16); }
        catch (Throwable t) {
            Log.w(TAG, "parseHex: " + t.getClass().getSimpleName());
            return 0L;
        }
    }
}
