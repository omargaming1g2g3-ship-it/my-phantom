package com.phantom.loader;

import android.content.Context;
import android.net.LocalSocket;
import android.net.LocalSocketAddress;
import java.io.InputStream;
import java.io.OutputStream;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.nio.file.Files;
import java.nio.file.Paths;

public final class AgentBridge {
    public static final int FRAME_SIZE = 17464;
    private static final int MAGIC = 0x5048414E;

    private static LocalSocket sStateSock;
    private static LocalSocket sCtlSock;
    private static OutputStream sCtlOut;
    private static volatile boolean sStarted;
    private static volatile int sLastSeq = -1;
    private static volatile long sLastViewportMs = 0;

    private AgentBridge() {}

    public static void start(Context ctx) {
        if (sStarted) return;
        sStarted = true;
        try {
            String prefix = readBootPrefix();
            int h = hashBootPrefix(prefix);
            String statePath = String.format("s%08x_s", h);
            String ctlPath   = String.format("s%08x_c", h);
            Thread t = new Thread(() -> runLoop(statePath, ctlPath), "bg-worker-1");
            t.setDaemon(true);
            t.start();
        } catch (Throwable t) {
            Diag.set("bridge.start", String.valueOf(t));
        }
    }

    public static boolean alive() {
        try {
            return sStarted && sStateSock != null && sStateSock.isConnected();
        } catch (Throwable t) {
            return false;
        }
    }

    public static void stop() {
        try { if (sStateSock != null) sStateSock.close(); } catch (Throwable ignored) {}
        try { if (sCtlSock != null) sCtlSock.close(); } catch (Throwable ignored) {}
        sStateSock = null;
        sCtlSock = null;
        sCtlOut = null;
        sStarted = false;
    }

    private static void runLoop(String statePath, String ctlPath) {
        try { Thread.currentThread().setName(Stealth.nextThreadName()); } catch (Throwable ignored) {}

        for (int attempt = 0; attempt < 30 && sCtlOut == null; attempt++) {
            try {
                sCtlSock = new LocalSocket();
                sCtlSock.connect(new LocalSocketAddress(ctlPath, LocalSocketAddress.Namespace.ABSTRACT));
                sCtlOut = sCtlSock.getOutputStream();
            } catch (Throwable t) {
                try { Thread.sleep(200); } catch (InterruptedException ignored) {}
                try { if (sCtlSock != null) sCtlSock.close(); } catch (Throwable ignored) {}
                sCtlSock = null;
                sCtlOut = null;
            }
        }
        if (sCtlOut == null) Diag.set("bridge.ctl", "connect_failed");

        byte[] buf = new byte[FRAME_SIZE];
        while (true) {
            try {
                if (sStateSock == null || !sStateSock.isConnected()) {
                    sStateSock = new LocalSocket();
                    sStateSock.connect(new LocalSocketAddress(statePath, LocalSocketAddress.Namespace.ABSTRACT));
                }
                InputStream is = sStateSock.getInputStream();
                int got = readFull(is, buf, FRAME_SIZE);
                if (got == FRAME_SIZE) {
                    parse(ByteBuffer.wrap(buf).order(ByteOrder.LITTLE_ENDIAN));
                } else {
                    try { sStateSock.close(); } catch (Throwable ignored) {}
                    sStateSock = null;
                    try { Thread.sleep(100); } catch (InterruptedException ignored) {}
                }
            } catch (Throwable t) {
                try { if (sStateSock != null) sStateSock.close(); } catch (Throwable ignored) {}
                sStateSock = null;
                try { Thread.sleep(150); } catch (InterruptedException ignored) {}
            }
        }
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
        int magic = b.getInt(0);
        if (magic != MAGIC) return;
        int seq = b.getInt(4);
        if (seq == sLastSeq) return;
        sLastSeq = seq;
        try {
            LiveState.update(b);
        } catch (Throwable ignored) {}
    }

    private static void send(int cmd, float value) {
        if (sCtlOut == null) return;
        try {
            ByteBuffer pkt = ByteBuffer.allocate(8).order(ByteOrder.LITTLE_ENDIAN);
            pkt.putInt(cmd);
            pkt.putFloat(value);
            sCtlOut.write(pkt.array());
        } catch (Throwable ignored) {}
    }

    public static void setAim(boolean on)              { send(AgentCmd.AIM_ENABLE, on ? 1f : 0f); }
    public static void setAimFov(float f)              { send(AgentCmd.AIM_FOV, f); }
    public static void setAimTarget(int t)             { send(AgentCmd.AIM_TARGET, t); }
    public static void setMaxDist(float m)             { send(AgentCmd.MAX_DIST, m); }
    public static void setLootDist(float m)            { send(AgentCmd.LOOT_DIST, m); }
    public static void setVehDist(float m)             { send(AgentCmd.VEH_DIST, m); }
    public static void setAimMaxDist(float m)          { send(AgentCmd.AIM_MAX_DIST, m); }
    public static void flipAimSign()                   { send(AgentCmd.FLIP_SIGN, 0f); }
    public static void dumpOffsets()                   { send(AgentCmd.DUMP, 0f); }
    public static void setCameraFov(float f)           { send(AgentCmd.CAM_FOV, f); }
    public static void setCameraFovEnabled(boolean on) { send(AgentCmd.CAM_FOV_ENABLE, on ? 1f : 0f); }
    public static void setAimPlayersOnly(boolean on)   { send(AgentCmd.AIM_PLAYERS_ONLY, on ? 1f : 0f); }

    public static void writeViewport(int w, int h) {
        long now = System.currentTimeMillis();
        if (now - sLastViewportMs < 500) return;
        sLastViewportMs = now;
        if (w > 100 && w < 10000) send(AgentCmd.SET_W, (float) w);
        if (h > 100 && h < 10000) send(AgentCmd.SET_H, (float) h);
    }

    private static String readBootPrefix() {
        try {
            byte[] raw = Files.readAllBytes(Paths.get("/proc/sys/kernel/random/boot_id"));
            String full = new String(raw, java.nio.charset.StandardCharsets.UTF_8).trim();
            int dash = full.indexOf('-');
            return dash >= 0 ? full.substring(0, dash) : full;
        } catch (Throwable t) {
            return "";
        }
    }

    private static int hashBootPrefix(String s) {
        if (s == null) return 0;
        int h = 0;
        for (int i = 0; i < s.length(); i++) {
            char c = s.charAt(i);
            if (c == '-' || c == '\n') break;
            h = h * 31 + c;
        }
        return h;
    }
}
