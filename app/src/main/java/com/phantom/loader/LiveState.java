package com.phantom.loader;

import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.util.Map;
import java.util.concurrent.ConcurrentHashMap;

public final class LiveState {
    private static final Map<String, Boolean> bools = new ConcurrentHashMap<>();
    private static final Map<String, Integer> ints  = new ConcurrentHashMap<>();

    public static boolean getBool(String key, boolean def) {
        Boolean v = bools.get(key);
        return v != null ? v : EncryptedPrefs.getBool(key, def);
    }

    public static int getInt(String key, int def) {
        Integer v = ints.get(key);
        return v != null ? v : EncryptedPrefs.getInt(key, def);
    }

    public static void setBool(String key, boolean v) { bools.put(key, v); }
    public static void setInt(String key, int v)      { ints.put(key, v); }

    public static void commitBool(String key) { EncryptedPrefs.putBool(key, getBool(key, false)); }
    public static void commitInt(String key)  { EncryptedPrefs.putInt(key, getInt(key, 0)); }

    /** Called by AgentBridge.parse() for every new PhantomShm frame. */
    public static void update(ByteBuffer b) {
        try {
            b.order(ByteOrder.LITTLE_ENDIAN);
            if (b.getInt(0) != 0x5048414E) return;

            Diag.attached = b.getInt(8) != 0;
            Diag.pid      = b.getInt(12);
            Diag.moduleBase = b.getLong(16);
            Diag.world    = b.getLong(24);
            Diag.pc       = b.getLong(32);
            Diag.cam      = b.getLong(40);

            int pCount = b.getInt(80);
            int lCount = b.getInt(84);
            int vCount = b.getInt(88);
            Diag.players = pCount;
            Diag.loot    = lCount;
            Diag.vehicles = vCount;

            EspState.cameraAddress = b.getLong(40);
            EspState.moduleBase    = b.getLong(16);
            EspState.cameraPos = new EspState.Vec3(
                b.getFloat(48), b.getFloat(52), b.getFloat(56));
            EspState.cameraRot = new EspState.Rot(
                b.getFloat(60), b.getFloat(64), b.getFloat(68));
            EspState.cameraFov = b.getFloat(72);
            EspState.localTeam = b.getInt(76);

            // players at offset 184, stride 152
            if (pCount > 0 && pCount <= 64) {
                EspState.Player[] ps = new EspState.Player[pCount];
                for (int i = 0; i < pCount; i++) {
                    int o = 184 + i * 152;
                    EspState.Player p = new EspState.Player();
                    p.worldX = b.getFloat(o + 8);
                    p.worldY = b.getFloat(o + 12);
                    p.worldZ = b.getFloat(o + 16);
                    p.distanceMeters = b.getFloat(o + 20);
                    p.angleFromCrosshair = b.getFloat(o + 24);
                    p.deltaX = b.getFloat(o + 28);
                    p.deltaY = b.getFloat(o + 32);
                    p.health = b.getInt(o + 36);
                    p.teamId = b.getInt(o + 40);
                    p.visible = b.getInt(o + 44) != 0;
                    p.isBot = b.getInt(o + 48) != 0;
                    byte[] nb = new byte[64];
                    b.position(o + 52);
                    b.get(nb);
                    p.name = parseCString(nb);
                    p.headX = b.getFloat(o + 116);
                    p.headY = b.getFloat(o + 120);
                    p.footX = b.getFloat(o + 124);
                    p.footY = b.getFloat(o + 128);
                    p.chestWX = b.getFloat(o + 132);
                    p.chestWY = b.getFloat(o + 136);
                    p.chestWZ = b.getFloat(o + 140);
                    p.chestDX = b.getFloat(o + 144);
                    p.chestDY = b.getFloat(o + 148);
                    ps[i] = p;
                }
                EspState.publishPlayers(ps);
            } else {
                EspState.publishPlayers(new EspState.Player[0]);
            }

            // loot at 9912, stride 48
            if (lCount > 0 && lCount <= 128) {
                EspState.Loot[] ls = new EspState.Loot[lCount];
                for (int i = 0; i < lCount; i++) {
                    int o = 9912 + i * 48;
                    EspState.Loot l = new EspState.Loot();
                    l.screenX = b.getFloat(o);
                    l.screenY = b.getFloat(o + 4);
                    l.distanceMeters = b.getFloat(o + 8);
                    l.type = b.getInt(o + 12);
                    byte[] lb = new byte[32];
                    b.position(o + 16);
                    b.get(lb);
                    l.label = parseCString(lb);
                    ls[i] = l;
                }
                EspState.publishLoot(ls);
            } else {
                EspState.publishLoot(new EspState.Loot[0]);
            }

            // vehicles at 16056, stride 44
            if (vCount > 0 && vCount <= 32) {
                EspState.Vehicle[] vs = new EspState.Vehicle[vCount];
                for (int i = 0; i < vCount; i++) {
                    int o = 16056 + i * 44;
                    EspState.Vehicle v = new EspState.Vehicle();
                    v.screenX = b.getFloat(o);
                    v.screenY = b.getFloat(o + 4);
                    v.distanceMeters = b.getFloat(o + 8);
                    byte[] lb = new byte[32];
                    b.position(o + 12);
                    b.get(lb);
                    v.label = parseCString(lb);
                    vs[i] = v;
                }
                EspState.publishVehicles(vs);
            } else {
                EspState.publishVehicles(new EspState.Vehicle[0]);
            }
        } catch (Throwable ignored) {}
    }

    private static String parseCString(byte[] buf) {
        int n = 0;
        while (n < buf.length && buf[n] != 0) n++;
        try {
            return new String(buf, 0, n, "UTF-8");
        } catch (Throwable t) {
            return "";
        }
    }
}
