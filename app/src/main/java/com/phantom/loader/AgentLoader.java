package com.phantom.loader;

import android.content.Context;
import android.util.Log;
import java.io.InputStream;

public final class AgentLoader {
    private static final String TAG = "AgentLoader";
    private static volatile boolean sLoaded = false;
    private static native boolean nLoadEncrypted(byte[] data, String name);

    public static synchronized void load(Context ctx) {
        if (sLoaded) return;
        try {
            System.loadLibrary("guard");
        } catch (Throwable t) {
            Log.e(TAG, "guard load failed", t);
            return;
        }
        try {
            InputStream is = ctx.getAssets().open("libhwui_ext.enc");
            int size = is.available();
            if (size < 64) { is.close(); return; }
            byte[] data = new byte[size];
            int read = 0, n;
            while (read < size && (n = is.read(data, read, size - read)) > 0) read += n;
            is.close();
            if (read != size) { Log.e(TAG, "short read"); return; }
            if (nLoadEncrypted(data, "libhwui_ext.so")) sLoaded = true;
        } catch (Throwable t) {
            Log.e(TAG, "memfd load failed", t);
        }
    }
}
