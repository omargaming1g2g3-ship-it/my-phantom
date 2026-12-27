package com.phantom.loader;

public final class AgentCmd {
    public static final int AIM_ENABLE = 1, AIM_DISABLE = 2, AIM_FOV = 3, MAX_DIST = 4;
    public static final int FLIP_SIGN = 5, DUMP = 6, CAM_FOV = 7, SET_W = 8, SET_H = 9;
    public static final int AIM_TARGET = 10;
    public static final int AIM_PLAYERS_ONLY = 11;
    public static final int LOOT_DIST = 12;
    public static final int VEH_DIST = 13;
    public static final int AIM_MAX_DIST = 14;   // matches agent.cpp case 14
    public static final int CAM_FOV_ENABLE = 15; // matches agent.cpp case 15
    public static final int SET_OFFS = 16;       // unused, reserved
}
