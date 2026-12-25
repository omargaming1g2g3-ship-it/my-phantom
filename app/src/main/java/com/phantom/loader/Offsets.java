package com.phantom.loader;
import android.content.Context;
import java.io.File;
import java.io.FileOutputStream;
import java.nio.file.Files;

public final class Offsets {
    public static volatile long UWORLD_GLOBAL   = 0x10D1B788L;
    public static volatile long GNAMES_GLOBAL   = 0x89750B0L;
    public static volatile long GUOBJECT_GLOBAL = 0xEB04D00L;
    public static String dumpPath;
    private static final int XOR_KEY = 0xA7;

    public static void init(Context ctx) {
        dumpPath = ctx.getFilesDir().getAbsolutePath() + "/offsets.json";
        load();
    }

    public static synchronized void load() {
        try {
            if (dumpPath == null) return;
            File f = new File(dumpPath);
            if (!f.exists()) return;
            byte[] raw = Files.readAllBytes(f.toPath());
            for (int i = 0; i < raw.length; i++) raw[i] ^= XOR_KEY;
            String s = new String(raw, "UTF-8");
            org.json.JSONObject o = new org.json.JSONObject(s);
            long uw = Long.decode(o.optString("UWorld", "0x0"));
            long gn = Long.decode(o.optString("GNames", "0x0"));
            long go = Long.decode(o.optString("GUObject", "0x0"));
            if (uw > 0 && uw < 0x20000000L) UWORLD_GLOBAL = uw;
            if (gn > 0 && gn < 0x20000000L) GNAMES_GLOBAL = gn;
            if (go > 0 && go < 0x20000000L) GUOBJECT_GLOBAL = go;
        } catch (Throwable ignored) {}
    }

    public static synchronized void save(long uw, long gn, long go) {
        try {
            if (uw <= 0 || uw >= 0x20000000L) return;
            if (gn <= 0 || gn >= 0x20000000L) return;
            if (go <= 0 || go >= 0x20000000L) return;
            UWORLD_GLOBAL = uw; GNAMES_GLOBAL = gn; GUOBJECT_GLOBAL = go;
            if (dumpPath == null) return;
            String s = String.format("{\"UWorld\":\"0x%x\",\"GNames\":\"0x%x\",\"GUObject\":\"0x%x\"}",
                    uw, gn, go);
            byte[] b = s.getBytes("UTF-8");
            for (int i = 0; i < b.length; i++) b[i] ^= XOR_KEY;
            try (FileOutputStream fos = new FileOutputStream(dumpPath)) { fos.write(b); }
        } catch (Throwable ignored) {}
    }

    public static void reload() { load(); }
}
