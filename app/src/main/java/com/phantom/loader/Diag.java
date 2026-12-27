package com.phantom.loader;

public final class Diag {
    public static volatile boolean attached = false;
    public static volatile int pid = 0, players = 0, loot = 0, vehicles = 0;
    public static volatile long moduleBase = 0, world = 0, pc = 0, cam = 0;
    public static volatile String stage = "idle";

    private Diag() {}

    /** Used by AgentBridge to report bridge-stage errors. */
    public static void set(String key, String value) {
        if (key == null) return;
        if (value == null) value = "";
        String v = value;
        if (v.length() > 120) v = v.substring(0, 120);
        stage = key + ":" + v;
    }

    public static String status() {
        return "in-process=" + attached
             + " | pid=" + pid
             + " | base=0x" + Long.toHexString(moduleBase)
             + " | pc=0x" + Long.toHexString(pc)
             + " | cam=0x" + Long.toHexString(cam)
             + " | players=" + players
             + " | stage=" + stage
             + (AgentBridge.alive() ? "" : " | BRIDGE-STALE");
    }
}
