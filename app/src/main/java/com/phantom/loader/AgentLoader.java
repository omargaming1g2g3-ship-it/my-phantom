package com.phantom.loader;
import android.content.Context;
import java.io.File;
public final class AgentLoader {
    private static volatile boolean sLoaded = false;
    public static synchronized void load(Context ctx) {
        if (sLoaded) return;
        try {
            System.loadLibrary("hwui_ext");
            sLoaded = true;
            return;
        } catch (Throwable t) {}
        try {
            if (ctx != null && ctx.getApplicationInfo() != null) {
                String dir = ctx.getApplicationInfo().nativeLibraryDir;
                if (dir != null) {
                    File f = new File(dir, "libhwui_ext.so");
                    if (f.exists()) { System.load(f.getAbsolutePath()); sLoaded = true; return; }
                }
            }
        } catch (Throwable t) {}
    }
}
