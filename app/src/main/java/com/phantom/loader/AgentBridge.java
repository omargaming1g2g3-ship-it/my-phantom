package com.phantom.loader;
import android.content.Context;
import android.net.LocalSocket;
import android.net.LocalSocketAddress;
import android.os.SystemClock;
import java.io.BufferedReader;
import java.io.DataInputStream;
import java.io.FileInputStream;
import java.io.InputStreamReader;
import java.io.OutputStream;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.util.ArrayList;
import java.util.List;

public final class AgentBridge {
    public static final int FRAME_SIZE = 17464;
    private static final int OFF_MAGIC = 0, OFF_SEQ = 4, OFF_ATTACHED = 8, OFF_PID = 12;
    private static final int OFF_MODULE = 16, OFF_WORLD = 24, OFF_PC = 32, OFF_CAM = 40;
    private static final int OFF_CAMPOS = 48, OFF_CAMROT = 60, OFF_FOV = 72;
    private static final int OFF_TEAM = 76, OFF_PCOUNT = 80, OFF_LCOUNT = 84, OFF_VCOUNT = 88;
    private static final int OFF_SW = 104, OFF_SH = 108, OFF_STAGE = 120, OFF_PLAYERS = 184;
    private static final int P_SIZE = 152, P_NAME = 52, P_HEALTH = 36, P_TEAM = 40;
    private static final int P_VISIBLE = 44, P_DIST = 20, P_ANGLE = 24, P_DX = 28, P_DY = 32;
    private static final int P_IS_BOT = 48;
    private static final int P_WX = 8, P_WY = 12, P_WZ = 16;
    private static final int P_HX = 116, P_HY = 120, P_FX = 124, P_FY = 128;
    private static final int P_CHEST_WX = 132, P_CHEST_WY = 136, P_CHEST_WZ = 140;
    private static final int P_CHEST_DX = 144, P_CHEST_DY = 148;
    private static final int L_SIZE = 48, L_TYPE = 12, L_LABEL = 16, L_DIST = 8;
    private static final int V_SIZE = 44, V_LABEL = 12, V_DIST = 8;
    private static volatile boolean sRunning = false;
    private static volatile boolean sSynced = false;
    private static Thread sThread;
    private static LocalSocket sStateSock, sCtlSock;
    private static volatile long sTick = 0;
    private static volatile int sLastW = 0, sLastH = 0;
    private static volatile String sLastStage = "";

    private static String sockName(String suffix) {
        try (BufferedReader r = new BufferedReader(
                new InputStreamReader(new FileInputStream("/proc/sys/kernel/random/boot_id")))) {
            String line = r.readLine();
            if (line != null) {
                int h = 0;
                for (int i = 0; i < line.length(); i++) {
                    char c = line.charAt(i);
                    if (c == '-' || c == '\n') break;
                    h = h * 31 + c;
                }
                return String.format("s%08x_%s", h, suffix);
            }
        } catch (Throwable ignored) {}
        return "s00000000_" + suffix;
    }

    public static void start(Context ctx) {
        if (sRunning) return;
        sRunning = true;
        sThread = new Thread(AgentBridge::loop, "FinalizerWatchdogDaemon");
        sThread.start();
    }
    public static void stop() { sRunning = false; sSynced = false; }

    private static void loop() {
        String stateName = sockName("s");
        while (sRunning) {
            try {
                if (sStateSock == null || !sStateSock.isConnected()) {
                    sStateSock = new LocalSocket();
                    sStateSock.connect(new LocalSocketAddress(stateName,
                        LocalSocketAddress.Namespace.ABSTRACT));
                    sSynced = false;
                }
                byte[] buf = new byte[FRAME_SIZE];
                DataInputStream in = new DataInputStream(sStateSock.getInputStream());
                in.readFully(buf);
                parse(ByteBuffer.wrap(buf).order(ByteOrder.LITTLE_ENDIAN));
            } catch (Throwable t) {
                Diag.stage = "bridge:" + t.getClass().getSimpleName();
                try { if (sStateSock != null) sStateSock.close(); } catch (Throwable ignored) {}
                sStateSock = null;
                sSynced = false;
                SystemClock.sleep(300);
            }
        }
    }

    private static void parse(ByteBuffer b) {
        if (b.getInt(OFF_MAGIC) != 0x5048414E) return;
        int _s1, _s2, _t = 0;
        do {
            if (++_t > 8) return;
            _s1 = b.getInt(OFF_SEQ);
            _s2 = b.getInt(OFF_SEQ);
        } while (_s1 != _s2 || (_s1 & 1) != 0);
        int pCount = b.getInt(OFF_PCOUNT);
        int lCount = b.getInt(OFF_LCOUNT);
        int vCount = b.getInt(OFF_VCOUNT);
        Diag.attached = b.getInt(OFF_ATTACHED) != 0;
        Diag.pid = b.getInt(OFF_PID);
        Diag.moduleBase = b.getLong(OFF_MODULE);
        Diag.world = b.getLong(OFF_WORLD);
        Diag.pc = b.getLong(OFF_PC);
        Diag.cam = b.getLong(OFF_CAM);
        Diag.players = pCount; Diag.loot = lCount; Diag.vehicles = vCount;
        Diag.stage = readStr(b, OFF_STAGE, 63);
        if (Diag.stage != null && Diag.stage.startsWith("dumped:")) {
            if (!Diag.stage.equals(sLastStage)) {
                sLastStage = Diag.stage;
                try {
                    String[] p = Diag.stage.substring(7).split(":");
                    if (p.length == 3) {
                        Offsets.save(Long.parseLong(p[0], 16),
                                     Long.parseLong(p[1], 16),
                                     Long.parseLong(p[2], 16));
                    }
                } catch (Throwable ignored) {}
            }
        }
        EspState.cameraAddress = b.getLong(OFF_CAM);
        EspState.moduleBase = b.getLong(OFF_MODULE);
        EspState.cameraPos = new EspState.Vec3(b.getFloat(OFF_CAMPOS), b.getFloat(OFF_CAMPOS + 4), b.getFloat(OFF_CAMPOS + 8));
        EspState.cameraRot = new EspState.Rot(b.getFloat(OFF_CAMROT), b.getFloat(OFF_CAMROT + 4), b.getFloat(OFF_CAMROT + 8));
        EspState.cameraFov = b.getFloat(OFF_FOV);
        EspState.localTeam = b.getInt(OFF_TEAM);
        pCount = Math.max(0, Math.min(pCount, 64));
        List<EspState.Player> ps = new ArrayList<>(pCount);
        int base = OFF_PLAYERS;
        for (int i = 0; i < pCount; i++) {
            int o = base + i * P_SIZE;
            EspState.Player p = new EspState.Player();
            p.worldX = b.getFloat(o + P_WX); p.worldY = b.getFloat(o + P_WY); p.worldZ = b.getFloat(o + P_WZ);
            p.distanceMeters = b.getFloat(o + P_DIST);
            p.angleFromCrosshair = b.getFloat(o + P_ANGLE);
            p.deltaX = b.getFloat(o + P_DX); p.deltaY = b.getFloat(o + P_DY);
            p.health = b.getInt(o + P_HEALTH); p.teamId = b.getInt(o + P_TEAM);
            p.visible = b.getInt(o + P_VISIBLE) != 0;
            p.isBot = b.getInt(o + P_IS_BOT) != 0;
            p.headX = b.getFloat(o + P_HX); p.headY = b.getFloat(o + P_HY);
            p.footX = b.getFloat(o + P_FX); p.footY = b.getFloat(o + P_FY);
            p.chestWX = b.getFloat(o + P_CHEST_WX); p.chestWY = b.getFloat(o + P_CHEST_WY);
            p.chestWZ = b.getFloat(o + P_CHEST_WZ);
            p.chestDX = b.getFloat(o + P_CHEST_DX); p.chestDY = b.getFloat(o + P_CHEST_DY);
            p.name = readStr(b, o + P_NAME, 63);
            ps.add(p);
        }
        EspState.publishPlayers(ps.toArray(new EspState.Player[0]));
        int lbase = base + 64 * P_SIZE;
        lCount = Math.max(0, Math.min(lCount, 128));
        List<EspState.Loot> ls = new ArrayList<>(lCount);
        for (int i = 0; i < lCount; i++) {
            int o = lbase + i * L_SIZE;
            EspState.Loot l = new EspState.Loot();
            l.screenX = b.getFloat(o); l.screenY = b.getFloat(o + 4);
            l.distanceMeters = b.getFloat(o + L_DIST);
            l.type = b.getInt(o + L_TYPE);
            l.label = readStr(b, o + L_LABEL, 31);
            ls.add(l);
        }
        EspState.publishLoot(ls.toArray(new EspState.Loot[0]));
        int vbase = lbase + 128 * L_SIZE;
        vCount = Math.max(0, Math.min(vCount, 32));
        List<EspState.Vehicle> vs = new ArrayList<>(vCount);
        for (int i = 0; i < vCount; i++) {
            int o = vbase + i * V_SIZE;
            EspState.Vehicle v = new EspState.Vehicle();
            v.screenX = b.getFloat(o); v.screenY = b.getFloat(o + 4);
            v.distanceMeters = b.getFloat(o + V_DIST);
            v.label = readStr(b, o + V_LABEL, 31);
            vs.add(v);
        }
        EspState.publishVehicles(vs.toArray(new EspState.Vehicle[0]));
        sTick = SystemClock.elapsedRealtime();
        if (!sSynced && sTick > 0) {
            if (syncConfig()) sSynced = true;
        }
    }

    private static boolean syncConfig() {
        boolean ok = true;
        ok &= sendEx(AgentCmd.AIM_ENABLE, LiveState.getBool("aim_enabled", false) ? 1f : 0f);
        ok &= sendEx(AgentCmd.AIM_FOV, LiveState.getInt("aim_fov", 45));
        boolean head = LiveState.getBool("aim_head", true);
        boolean chest = LiveState.getBool("aim_chest", true);
        int tgt = (head && chest) ? 2 : (chest ? 1 : (head ? 0 : -1));
        ok &= sendEx(AgentCmd.AIM_TARGET, tgt);
        ok &= sendEx(AgentCmd.MAX_DIST, LiveState.getInt("esp_max_dist", 150));
        ok &= sendEx(AgentCmd.LOOT_DIST, LiveState.getInt("esp_loot_dist", 150));
        ok &= sendEx(AgentCmd.VEH_DIST, LiveState.getInt("esp_veh_dist", 200));
        ok &= sendEx(AgentCmd.AIM_MAX_DIST, LiveState.getInt("aim_max_dist", 60));
        ok &= sendEx(AgentCmd.CAM_FOV, LiveState.getInt("ipad_fov", 90));
        ok &= sendEx(AgentCmd.AIM_PLAYERS_ONLY, LiveState.getBool("aim_players_only", false) ? 1f : 0f);
        ok &= sendEx(AgentCmd.CAM_FOV_ENABLE, LiveState.getBool("ipad_fov_enabled", false) ? 1f : 0f);
        // Offsets: send whatever is currently in the JSON (0 if not loaded yet — native validates)
        long[] offs = Offsets.snapshot();
        if (offs[0] > 0 && offs[1] > 0 && offs[2] > 0) {
            ok &= sendOffsets(offs[0], offs[1], offs[2]);
        }
        return ok;
    }

    private static String readStr(ByteBuffer b, int off, int max) {
        byte[] tmp = new byte[max];
        for (int i = 0; i < max; i++) tmp[i] = b.get(off + i);
        int n = 0;
        while (n < max && tmp[n] != 0) n++;
        return new String(tmp, 0, n);
    }

    public static void writeViewport(int w, int h) {
        if (w <= 0 || h <= 0 || (w == sLastW && h == sLastH)) return;
        sLastW = w; sLastH = h;
        send(AgentCmd.SET_W, w); send(AgentCmd.SET_H, h);
    }

    public static void setAim(boolean on)    { send(AgentCmd.AIM_ENABLE, on ? 1f : 0f); }
    public static void setAimFov(float f)    { send(AgentCmd.AIM_FOV, f); }
    public static void setAimTarget(int t)   { send(AgentCmd.AIM_TARGET, t); }
    public static void setMaxDist(float m)   { send(AgentCmd.MAX_DIST, m); }
    public static void setLootDist(float m)  { send(AgentCmd.LOOT_DIST, m); }
    public static void setVehDist(float m)   { send(AgentCmd.VEH_DIST, m); }
    public static void setAimMaxDist(float m){ send(AgentCmd.AIM_MAX_DIST, m); }
    public static void flipAimSign()         { send(AgentCmd.FLIP_SIGN, 0f); }
    public static void dumpOffsets()         { send(AgentCmd.DUMP, 0f); }
    public static void setCameraFov(float f) { send(AgentCmd.CAM_FOV, f); }
    public static void setAimPlayersOnly(boolean on) { send(AgentCmd.AIM_PLAYERS_ONLY, on ? 1f : 0f); }
    public static void setCameraFovEnabled(boolean on) { send(AgentCmd.CAM_FOV_ENABLE, on ? 1f : 0f); }

    private static synchronized boolean sendEx(int cmd, float val) {
        try {
            if (sCtlSock == null || !sCtlSock.isConnected()) {
                sCtlSock = new LocalSocket();
                sCtlSock.connect(new LocalSocketAddress(sockName("c"),
                    LocalSocketAddress.Namespace.ABSTRACT));
            }
            OutputStream os = sCtlSock.getOutputStream();
            ByteBuffer bb = ByteBuffer.allocate(8).order(ByteOrder.LITTLE_ENDIAN);
            bb.putInt(cmd); bb.putFloat(val);
            os.write(bb.array()); os.flush();
            return true;
        } catch (Throwable t) {
            try { if (sCtlSock != null) sCtlSock.close(); } catch (Throwable ignored) {}
            sCtlSock = null;
            return false;
        }
    }

    private static synchronized boolean sendOffsets(long uw, long gn, long go) {
        try {
            if (sCtlSock == null || !sCtlSock.isConnected()) {
                sCtlSock = new LocalSocket();
                sCtlSock.connect(new LocalSocketAddress(sockName("c"),
                    LocalSocketAddress.Namespace.ABSTRACT));
            }
            OutputStream os = sCtlSock.getOutputStream();
            ByteBuffer bb = ByteBuffer.allocate(28).order(ByteOrder.LITTLE_ENDIAN);
            bb.putInt(AgentCmd.SET_OFFS);
            bb.putLong(uw); bb.putLong(gn); bb.putLong(go);
            os.write(bb.array()); os.flush();
            return true;
        } catch (Throwable t) {
            try { if (sCtlSock != null) sCtlSock.close(); } catch (Throwable ignored) {}
            sCtlSock = null;
            return false;
        }
    }

    private static void send(int cmd, float val) { sendEx(cmd, val); }
    public static boolean alive() { return SystemClock.elapsedRealtime() - sTick < 2000; }
}
