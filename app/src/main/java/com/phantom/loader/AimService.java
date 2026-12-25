// language: Java, file: app/src/main/java/com/phantom/loader/AimService.java
package com.phantom.loader;

public final class AimService {
    private AimService() {}

    public static void start() {
        AgentBridge.setAim(true);
        AgentBridge.setAimFov(LiveState.getInt("aim_fov", 15));   // FIX: 120 → 15
        boolean head  = LiveState.getBool("aim_head", true);
        boolean chest = LiveState.getBool("aim_chest", false);    // FIX: default false
        int tgt = (head && chest) ? 2 : (chest ? 1 : (head ? 0 : -1));
        AgentBridge.setAimTarget(tgt);
        AgentBridge.setAimPlayersOnly(LiveState.getBool("aim_players_only", false));
    }

    public static void stop() {
        AgentBridge.setAim(false);
    }
}
