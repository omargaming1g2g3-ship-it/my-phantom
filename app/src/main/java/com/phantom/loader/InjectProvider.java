package com.phantom.loader;

import android.content.ContentProvider;
import android.content.ContentValues;
import android.content.Context;
import android.database.Cursor;
import android.net.Uri;
import android.util.Log;

import java.io.BufferedReader;
import java.io.FileInputStream;
import java.io.InputStreamReader;
import java.util.Random;

public class InjectProvider extends ContentProvider {

    private static final String TAG          = "sys_sv";
    private static final int    MAX_ATTEMPTS = 40;
    private static final long   POLL_MS      = 700L;
    private static final long   MAX_JITTER   = 4500L;

    private static volatile boolean sTriggered = false;

    @Override
    public boolean onCreate() {
        try {
            if (sTriggered) return true;
            sTriggered = true;

            if (!PhantomApp.isGuestProcessStatic(getContext())) {
                return true;
            }

            final Context appCtx = getContext().getApplicationContext();
            final long jitter = 800L + new Random().nextInt((int) MAX_JITTER);

            new Thread(() -> {
                try { Thread.sleep(jitter); } catch (InterruptedException ie) { return; }

                for (int attempt = 0; attempt < MAX_ATTEMPTS; attempt++) {
                    try {
                        if (libUE4Loaded()) {
                            try {
                                if (!NativeGuard.isSafe()) {
                                    Log.i(TAG, "guard failed — abort");
                                    return;
                                }
                            } catch (Throwable ignored) {}

                            AgentLoader.load(appCtx);
                            return;
                        }
                    } catch (Throwable ignored) {}

                    try { Thread.sleep(POLL_MS); } catch (InterruptedException ie) { return; }
                }
            }, "sys_proc").start();

        } catch (Throwable ignored) {}
        return true;
    }

    private boolean libUE4Loaded() {
        try (BufferedReader r = new BufferedReader(
                new InputStreamReader(new FileInputStream("/proc/self/maps")))) {
            String line;
            while ((line = r.readLine()) != null) {
                if (line.contains("libUE4.so")) return true;
            }
        } catch (Throwable ignored) {}
        return false;
    }

    @Override public Cursor query(Uri u, String[] p, String s, String[] a, String o) { return null; }
    @Override public String getType(Uri u) { return null; }
    @Override public Uri insert(Uri u, ContentValues v) { return null; }
    @Override public int delete(Uri u, String s, String[] a) { return 0; }
    @Override public int update(Uri u, ContentValues v, String s, String[] a) { return 0; }
}
