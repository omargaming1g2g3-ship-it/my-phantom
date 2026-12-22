package com.phantom.loader;
public final class NativeGuard {
    static { System.loadLibrary("guard"); }
    public static native void init();
    public static native boolean isSafe();
    public static native boolean hasFrida();
    public static native boolean hasDebugger();
    public static native boolean hasXposed();
    public static native boolean hasEmulator();
    public static native boolean libcHooked();
    public static native boolean hasTaskTrace();
    public static native String deviceFingerprint();
}
