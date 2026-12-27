// language: Java, file: app/src/main/java/com/phantom/loader/AgentBridge.java
package com.phantom.loader;

import android.content.Context;
import android.net.LocalSocket;
import android.net.LocalSocketAddress;
import android.os.SystemClock;

import java.io.BufferedReader;
import java.io.FileInputStream;
import java.io.InputStream;
import java.io.InputStreamReader;
import java.io.OutputStream;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.List;

public final class AgentBridge {
    public static final int FRAME_SIZE = 17464;
    private static final int MAGIC = 0x5048414E;

    private static final int OFF_MAGIC = 0, OFF_SEQ = 4, OFF_ATTACHED = 8, OFF_PID = 12;
    private static final int OFF_MODULE = 16, OFF_WORLD = 24, OFF_PC = 32, OFF_CAM = 40;
    private static final int OFF_CAMPOS = 48, OFF_CAMROT = 60, OFF_FOV = 72;
    private static final int OFF_TEAM = 76, OFF_PCOUNT = 80, OFF_LCOUNT = 84, OFF_VCOUNT = 88;
    private static final int OFF_STAGE = 120, OFF_PLAYERS = 184;
    private static final int P_SIZE = 152;
    private static final int P_WX = 8, P_WY = 12, P_WZ = 16;
    private static final int P_DIST = 20, P_ANGLE = 24, P_DX = 28, P_DY = 32;
    private static final int P_HEALTH = 36, P_TEAM = 40, P_VISIBLE = 44, P_IS_BOT = 48;
    private static final int P_NAME = 52;
    private static final int P_HX = 116, P_HY = 120, P_FX = 124, P_FY = 128;
    private static final int P_CHEST_WX = 132, P_CHEST_WY = 136, P_CHEST_WZ = 140;
    private static final int P_CHEST_DX = 144, P_CHEST_DY = 148;
    private static final int L_SIZE = 48, L_DIST = 8, L_TYPE = 12, L_LABEL = 16;
    private static final int V_SIZE = 44, V_DIST = 8, V_LABEL = 12;

    private static LocalSocket sStateSock, sCtlSock;
    private static OutputStream sCtlOut;
    private static volatile boolean sStarted;
    private static volatile boolean sRunning = true;
    private static volatile int sLastSeq = -1;
    private static volatile long sLastFrameMs = 0L;
    private static volatile long sLastCtlTryMs = 0L;
    private static volatile long sLastViewportMs = 0L;
    private static volatile long sLastSyncMs = 0L;
    private static volatile boolean sNeedSync = true;
    private static volatile String sCtlPath = null;

    private AgentBridge() {}

    public static void start(Context ctx) {
        if (sStarted) return;
        sStarted = true;
        try {
            int h = hashBootPrefix(readBootPrefix());
            final String statePath = String.format("s%08x_s", h);
            final String ctlPath = String.format("s%08x_c", h);
            sCtlPath = ctlPath;
            Thread t = new Thread(() -> runLoop(statePath, ctlPath), "bg-worker-1");
            t.setDaemon(true);
            t.start();
            Diag.set("bridge", "started");
        } catch (Throwable t) {
            Diag.set("bridge", "start_failed:" + t.getClass().getSimpleName());
        }
    }

    public static void stop() {
        sRunning = false;
        try { if (sStateSock != null) sStateSock.close(); } catch (Throwable ignored) {}
        try { if (sCtlSock != null) sCtlSock.close(); } catch (Throwable ignored) {}
        sStateSock = null;
        sCtlSock = null;
        sCtlOut = null;
    }

    public static boolean alive() {
        return sLastFrameMs != 0L &&
               (SystemClock.elapsedRealtime() - sLastFrameMs) < 2000L;
    }

    private static void runLoop(String statePath, String ctlPath) {
        sCtlPath = ctlPath;
        byte[] buf = new byte[FRAME_SIZE];
        while (sRunning) {
            if (sCtlOut == null) tryConnectCtl();
            try {
                if (sStateSock == null || !sStateSock.isConnected()) {
                    sStateSock = new LocalSocket();
                    sStateSock.connect(new LocalSocketAddress(statePath,
                            LocalSocketAddress.Namespace.ABSTRACT));
                }
                InputStream is = sStateSock.getInputStream();
                int got = readFull(is, buf, FRAME_SIZE);
                if (got == FRAME_SIZE) {
                    parse(ByteBuffer.wrap(buf).order(ByteOrder.LITTLE_ENDIAN));
                    sLastFrameMs = SystemClock.elapsedRealtime();
                    if (sNeedSync && sCtlOut != null) pushConfig();
                } else {
                    closeState();
                    Thread.sleep(100);
                }
            } catch (Throwable t) {
                Diag.set("bridge", t.getClass().getSimpleName());
                closeState();
                sNeedSync = true;
                try { Thread.sleep(150); } catch (InterruptedException ignored) {}
            }
        }
    }

    private static void closeState() {
        try { if (sStateSock != null) sStateSock.close(); } catch (Throwable ignored) {}
        sStateSock = null;
        sNeedSync = true;
    }

    private static int readFull(InputStream is, byte[] buf, int n) {
        int got = 0;
        try {
            while (got < n) {
                int r = is.read(buf, got, n - got);
                if (r <= 0) return got;
                got += r;
            }
        } catch (Throwable t) {
            return got;
        }
        return got;
    }

    private static void parse(ByteBuffer b) {
        if (b.getInt(OFF_MAGIC) != MAGIC) return;
        int s1, s2, tries = 0;
        do {
            if (++tries > 8) return;
            s1 = b.getInt(OFF_SEQ);
            s2 = b.getInt(OFF_SEQ);
        } while (s1 != s2 || (s1 & 1) != 0);
        if (s1 == sLastSeq) return;
        sLastSeq = s1;

        int pCount = b.getInt(OFF_PCOUNT);
        int lCount = b.getInt(OFF_LCOUNT);
        int vCount = b.getInt(OFF_VCOUNT);

        Diag.attached = b.getInt(OFF_ATTACHED) != 0;
        Diag.pid = b.getInt(OFF_PID);
        Diag.moduleBase = b.getLong(OFF_MODULE);
        Diag.world = b.getLong(OFF_WORLD);
        Diag.pc = b.getLong(OFF_PC);
        Diag.cam = b.getLong(OFF_CAM);
        Diag.players = pCount;
        Diag.loot = lCount;
        Diag.vehicles = vCount;
        Diag.stage = readStr(b, OFF_STAGE, 63);

        EspState.cameraAddress = b.getLong(OFF_CAM);
        EspState.moduleBase = b.getLong(OFF_MODULE);
        EspState.cameraPos = new EspState.Vec3(
                b.getFloat(OFF_CAMPOS),
                b.getFloat(OFF_CAMPOS + 4),
                b.getFloat(OFF_CAMPOS + 8));
        EspState.cameraRot = new EspState.Rot(
                b.getFloat(OFF_CAMROT),
                b.getFloat(OFF_CAMROT + 4),
                b.getFloat(OFF_CAMROT + 8));
        EspState.cameraFov = b.getFloat(OFF_FOV);
        EspState.localTeam = b.getInt(OFF_TEAM);

        int pN = Math.max(0, Math.min(pCount, 64));
        List<EspState.Player> ps = new ArrayList<>(pN);
        int base = OFF_PLAYERS;
        for (int i = 0; i < pN; i++) {
            int o = base + i * P_SIZE;
            EspState.Player p = new EspState.Player();
            p.worldX = b.getFloat(o + P_WX);
            p.worldY = b.getFloat(o + P_WY);
            p.worldZ = b.getFloat(o + P_WZ);
            p.distanceMeters = b.getFloat(o + P_DIST);
            p.angleFromCrosshair = b.getFloat(o + P_ANGLE);
            p.deltaX = b.getFloat(o + P_DX);
            p.deltaY = b.getFloat(o + P_DY);
            p.health = b.getInt(o + P_HEALTH);
            p.teamId = b.getInt(o + P_TEAM);
            p.visible = b.getInt(o + P_VISIBLE) != 0;
            p.isBot = b.getInt(o + P_IS_BOT) != 0;
            p.name = readStr(b, o + P_NAME, 63);
            p.headX = b.getFloat(o + P_HX);
            p.headY = b.getFloat(o + P_HY);
            p.footX = b.getFloat(o + P_FX);
            p.footY = b.getFloat(o + P_FY);
            p.chestWX = b.getFloat(o + P_CHEST_WX);
            p.chestWY = b.getFloat(o + P_CHEST_WY);
            p.chestWZ = b.getFloat(o + P_CHEST_WZ);
            p.chestDX = b.getFloat(o + P_CHEST_DX);
            p.chestDY = b.getFloat(o + P_CHEST_DY);
            ps.add(p);
        }
        EspState.publishPlayers(ps.toArray(new EspState.Player[0]));

        int lbase = base + 64 * P_SIZE;
        int lN = Math.max(0, Math.min(lCount, 128));
        List<EspState.Loot> ls = new ArrayList<>(lN);
        for (int i = 0; i < lN; i++) {
            int o = lbase + i * L_SIZE;
            EspState.Loot l = new EspState.Loot();
            l.screenX = b.getFloat(o);
            l.screenY = b.getFloat(o + 4);
            l.distanceMeters = b.getFloat(o + L_DIST);
            l.type = b.getInt(o + L_TYPE);
            l.label = readStr(b, o + L_LABEL, 31);
            ls.add(l);
        }
        EspState.publishLoot(ls.toArray(new EspState.Loot[0]));

        int vbase = lbase + 128 * L_SIZE;
        int vN = Math.max(0, Math.min(vCount, 32));
        List<EspState.Vehicle> vs = new ArrayList<>(vN);
        for (int i = 0; i < vN; i++) {
            int o = vbase + i * V_SIZE;
            EspState.Vehicle v = new EspState.Vehicle();
            v.screenX = b.getFloat(o);
            v.screenY = b.getFloat(o + 4);
            v.distanceMeters = b.getFloat(o + V_DIST);
            v.label = readStr(b, o + V_LABEL, 31);
            vs.add(v);
        }
        EspState.publishVehicles(vs.toArray(new EspState.Vehicle[0]));
    }

    private static String readStr(ByteBuffer b, int off, int max) {
        int n = 0;
        while (n < max && b.get(off + n) != 0) n++;
        byte[] tmp = new byte[n];
        for (int i = 0; i < n; i++) tmp[i] = b.get(off + i);
        return new String(tmp, StandardCharsets.UTF_8);
    }

    private static void tryConnectCtl() {
        String ctlPath = sCtlPath;
        if (ctlPath == null) return;
        long now = SystemClock.elapsedRealtime();
        if (now - sLastCtlTryMs < 400L) return;
        sLastCtlTryMs = now;
        try {
            LocalSocket s = new LocalSocket();
            s.connect(new LocalSocketAddress(ctlPath, LocalSocketAddress.Namespace.ABSTRACT));
            sCtlSock = s;
            sCtlOut = s.getOutputStream();
            sNeedSync = true;
            Diag.set("ctl", "connected");
        } catch (Throwable t) {
            try { if (sCtlSock != null) sCtlSock.close(); } catch (Throwable ignored) {}
            sCtlSock = null;
            sCtlOut = null;
        }
    }

    private static void closeCtl() {
        try { if (sCtlSock != null) sCtlSock.close(); } catch (Throwable ignored) {}
        sCtlSock = null;
        sCtlOut = null;
        sNeedSync = true;
    }

    private static boolean sendRaw(int cmd, float value) {
        OutputStream out = sCtlOut;
        if (out == null) return false;
        try {
            ByteBuffer pkt = ByteBuffer.allocate(8).order(ByteOrder.LITTLE_ENDIAN);
            pkt.putInt(cmd);
            pkt.putFloat(value);
            out.write(pkt.array());
            out.flush();
            return true;
        } catch (Throwable t) {
            closeCtl();
            return false;
        }
    }

    private static void send(int cmd, float value) {
        if (sCtlOut == null) tryConnectCtl();
        if (!sendRaw(cmd, value)) return;
        if (sNeedSync && sCtlOut != null) pushConfig();
    }

    private static void pushConfig() {
        if (sCtlOut == null) return;
        long now = SystemClock.elapsedRealtime();
        if (now - sLastSyncMs < 250L) return;
        sLastSyncMs = now;

        boolean ok = true;
        // aim + movement
        ok &= sendRaw(1,  LiveState.getBool("aim_enabled", false) ? 1f : 0f);
        ok &= sendRaw(3,  LiveState.getInt("aim_fov", 15));
        boolean head = LiveState.getBool("aim_head", true);
        boolean chest = LiveState.getBool("aim_chest", false);
        ok &= sendRaw(10, (head && chest) ? 2 : (chest ? 1 : (head ? 0 : -1)));
        ok &= sendRaw(4,  LiveState.getInt("esp_max_dist", 150));
        ok &= sendRaw(12, LiveState.getInt("esp_loot_dist", 150));
        ok &= sendRaw(13, LiveState.getInt("esp_veh_dist", 200));
        ok &= sendRaw(15, LiveState.getInt("aim_max_dist", 60));
        ok &= sendRaw(7,  LiveState.getInt("ipad_fov", 90));
        ok &= sendRaw(11, LiveState.getBool("aim_players_only", false) ? 1f : 0f);
        ok &= sendRaw(16, LiveState.getBool("ipad_fov_enabled", false) ? 1f : 0f);

        // ESP feature flags (for GL overlay)
        ok &= sendRaw(20, LiveState.getBool("esp_players",  true)  ? 1f : 0f);
        ok &= sendRaw(21, LiveState.getBool("esp_box",      true)  ? 1f : 0f);
        ok &= sendRaw(22, LiveState.getBool("esp_name",     true)  ? 1f : 0f);
        ok &= sendRaw(23, LiveState.getBool("esp_health",   true)  ? 1f : 0f);
        ok &= sendRaw(24, LiveState.getBool("esp_lines",    false) ? 1f : 0f);
        ok &= sendRaw(25, LiveState.getBool("esp_loot",     false) ? 1f : 0f);
        ok &= sendRaw(26, LiveState.getBool("esp_egg",      false) ? 1f : 0f);
        ok &= sendRaw(27, LiveState.getBool("esp_vehicles", false) ? 1f : 0f);
        ok &= sendRaw(28, LiveState.getBool("radar",        false) ? 1f : 0f);
        ok &= sendRaw(29, LiveState.getInt("radar_range",   250));
        ok &= sendRaw(30, LiveState.getBool("stealth_hidden", false) ? 1f : 0f);

        sNeedSync = !ok;
        if (ok) Diag.set("sync", "ok");
    }

    // --- setters ---
    public static void setEspEnable(boolean on)     { send(1, on ? 1f : 0f); }
    public static void setMaxDist(int m)            { clamp(m, 10, 250); send(4, (float) m); }
    public static void setLootDist(int m)           { clamp(m, 10, 250); send(12, (float) m); }
    public static void setVehDist(int m)            { clamp(m, 10, 250); send(13, (float) m); }

    public static void setAim(boolean on)            { send(1, on ? 1f : 0f); }
    public static void setAimEnable(boolean on)      { setAim(on); }
    public static void setAimFov(float deg)          { clampF(deg, 1f, 360f); send(3, deg); }
    public static void setAimFov(int deg)            { setAimFov((float) deg); }
    public static void setAimTarget(int t)           { clamp(t, -1, 2); send(10, (float) t); }
    public static void setAimPlayersOnly(boolean on) { send(11, on ? 1f : 0f); }
    public static void setAimMaxDist(int m)          { clamp(m, 10, 400); send(15, (float) m); }
    public static void flipAimSign()                 { send(5, 1f); }
    public static void flipSign()                    { send(5, 1f); }

    public static void setCameraFov(int deg)         { clamp(deg, 80, 110); send(7, (float) deg); }
    public static void setCameraFov(float deg)       { clampF(deg, 80f, 110f); send(7, deg); }
    public static void setCamFov(float deg)          { setCameraFov(deg); }
    public static void setCameraFovEnabled(boolean on) { send(16, on ? 1f : 0f); }

    // --- ESP toggles (forwarded to GL overlay) ---
    public static void setEspPlayers(boolean on)     { send(20, on ? 1f : 0f); }
    public static void setEspBox(boolean on)         { send(21, on ? 1f : 0f); }
    public static void setEspName(boolean on)        { send(22, on ? 1f : 0f); }
    public static void setEspHealth(boolean on)      { send(23, on ? 1f : 0f); }
    public static void setEspLines(boolean on)       { send(24, on ? 1f : 0f); }
    public static void setEspLoot(boolean on)        { send(25, on ? 1f : 0f); }
    public static void setEspEgg(boolean on)         { send(26, on ? 1f : 0f); }
    public static void setEspVehicles(boolean on)    { send(27, on ? 1f : 0f); }
    public static void setRadar(boolean on)          { send(28, on ? 1f : 0f); }
    public static void setRadarRange(int m)          { clamp(m, 50, 800); send(29, (float) m); }
    public static void setStealthHidden(boolean on)  { send(30, on ? 1f : 0f); }

    public static void writeViewport(int w, int h) {
        long now = SystemClock.elapsedRealtime();
        if (now - sLastViewportMs < 500L) return;
        sLastViewportMs = now;
        if (w > 100 && w < 10000) send(8, (float) w);
        if (h > 100 && h < 10000) send(9, (float) h);
    }

    public static void dumpOffsets() { send(6, 1f); }

    private static int clamp(int v, int lo, int hi) {
        return v < lo ? lo : (v > hi ? hi : v);
    }
    private static void clampF(float v, float lo, float hi) {
        if (v < lo) v = lo;
        if (v > hi) v = hi;
    }

    private static String readBootPrefix() {
        try (BufferedReader r = new BufferedReader(new InputStreamReader(
                new FileInputStream("/proc/sys/kernel/random/boot_id"),
                StandardCharsets.UTF_8))) {
            String s = r.readLine();
            if (s != null) {
                int dash = s.indexOf('-');
                return dash >= 0 ? s.substring(0, dash) : s.trim();
            }
        } catch (Throwable ignored) {}
        return "";
    }

    private static int hashBootPrefix(String s) {
        int h = 0;
        if (s != null) {
            for (int i = 0; i < s.length(); i++) {
                char c = s.charAt(i);
                if (c == '-' || c == '\n') break;
                h = h * 31 + c;
            }
        }
        return h;
    }
}
