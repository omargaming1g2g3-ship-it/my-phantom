package com.phantom.loader;
import android.content.Context;
public final class Offsets {
    public static String dumpPath;
    public static void init(Context ctx) {
        dumpPath = ctx.getFilesDir().getAbsolutePath() + "/offsets.json";
    }
    public static void reload() {}
}
