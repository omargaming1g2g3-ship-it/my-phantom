package com.phantom.loader;
public final class AimService {
    public static void start() {
        AgentBridge.setAim(true);
        AgentBridge.setAimFov(LiveState.getInt("aim_fov", 120));
        boolean head = LiveState.getBool("aim_head", true);
        boolean chest = LiveState.getBool("aim_chest", false);
        int tgt = (head && chest) ? 2 : (chest ? 1 : (head ? 0 : -1));
        AgentBridge.setAimTarget(tgt);
        AgentBridge.setAimPlayersOnly(LiveState.getBool("aim_players_only", false));
    }
    public static void stop() { AgentBridge.setAim(false); }
}
