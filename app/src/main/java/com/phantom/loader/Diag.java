package com.phantom.loader;

import java.util.Map;
import java.util.concurrent.ConcurrentHashMap;

public final class Diag {
    public static volatile boolean attached = false;
    public static volatile int pid = 0, players = 0, loot = 0, vehicles = 0;
    public static volatile long moduleBase = 0, world = 0, pc = 0, cam = 0;
    public static volatile String stage = "idle";

    private static final Map<String, String> notes = new ConcurrentHashMap<>();

    public static void set(String key, String value) {
        if (key == null) return;
        if (value == null) notes.remove(key); else notes.put(key, value);
    }

    public static void clear(String key) {
        if (key != null) notes.remove(key);
    }

    public static String status() {
        StringBuilder sb = new StringBuilder();
        sb.append("in-process=").append(attached)
          .append(" | pid=").append(pid)
          .append(" | base=0x").append(Long.toHexString(moduleBase))
          .append(" | pc=0x").append(Long.toHexString(pc))
          .append(" | cam=0x").append(Long.toHexString(cam))
          .append(" | players=").append(players)
          .append(" | stage=").append(stage)
          .append(AgentBridge.alive() ? "" : " | BRIDGE-STALE");
        if (!notes.isEmpty()) {
            sb.append("\n");
            for (Map.Entry<String, String> e : notes.entrySet())
                sb.append(e.getKey()).append("=").append(e.getValue()).append("  ");
        }
        return sb.toString();
    }
}
