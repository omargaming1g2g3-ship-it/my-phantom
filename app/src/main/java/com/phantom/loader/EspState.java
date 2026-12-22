package com.phantom.loader;
public final class EspState {
    public static volatile long cameraAddress = 0, moduleBase = 0;
    public static volatile int localTeam = 0, screenW = 1920, screenH = 1080;
    public static volatile Vec3 cameraPos = new Vec3();
    public static volatile Rot cameraRot = new Rot();
    public static volatile float cameraFov = 90f;
    private static volatile Player[] sPlayers = new Player[0];
    private static volatile Loot[] sLoot = new Loot[0];
    private static volatile Vehicle[] sVehicles = new Vehicle[0];
    public static Player[] snapshotPlayers() { return sPlayers; }
    public static void publishPlayers(Player[] p) { sPlayers = p; }
    public static Loot[] snapshotLoot() { return sLoot; }
    public static void publishLoot(Loot[] l) { sLoot = l; }
    public static Vehicle[] snapshotVehicles() { return sVehicles; }
    public static void publishVehicles(Vehicle[] v) { sVehicles = v; }
    public static final class Vec3 {
        public float x, y, z;
        public Vec3() {}
        public Vec3(float x, float y, float z) { this.x = x; this.y = y; this.z = z; }
    }
    public static final class Rot {
        public float pitch, yaw, roll;
        public Rot() {}
        public Rot(float p, float y, float r) { pitch = p; yaw = y; roll = r; }
    }
    public static final class Player {
        public float screenX, screenY, worldX, worldY, worldZ;
        public float distanceMeters, angleFromCrosshair, deltaX, deltaY;
        public boolean visible;
        public boolean isBot;
        public int health, teamId;
        public String name;
        public float headX, headY, footX, footY;
        public float chestWX, chestWY, chestWZ, chestDX, chestDY;
    }
    public static final class Loot {
        public float screenX, screenY, distanceMeters;
        public int type;
        public String label;
    }
    public static final class Vehicle {
        public float screenX, screenY, distanceMeters;
        public String label;
    }
}
