#pragma once
#include <cstdint>
#include <cstddef>
#define PHANTOM_SHM_MAGIC 0x5048414E
#define MAX_PLAYERS 64
#define MAX_LOOT    128
#define MAX_VEH     32
typedef struct {
    float screenX, screenY, worldX, worldY, worldZ;
    float distance, angle, deltaX, deltaY;
    int32_t health, teamId, visible, isBot;
    char name[64];
    float headX, headY, footX, footY;
    float chestWX, chestWY, chestWZ, chestDX, chestDY;
} PhantomPlayer;
typedef struct {
    float screenX, screenY, distance;
    int32_t type;
    char label[32];
} PhantomLoot;
typedef struct {
    float screenX, screenY, distance;
    char label[32];
} PhantomVehicle;
typedef struct {
    uint32_t magic, seq;
    int32_t attached, agentPid;
    uint64_t moduleBase, world, pc, cam;
    float camPos[3], camRot[3], fov;
    int32_t localTeam, playerCount, lootCount, vehicleCount;
    int32_t aimEnabled;
    float aimFov;
    int32_t aimSign, screenW, screenH;
    float maxDist;
    int32_t aimPlayersOnly;
    char stage[64];
    PhantomPlayer players[MAX_PLAYERS];
    PhantomLoot loot[MAX_LOOT];
    PhantomVehicle vehicles[MAX_VEH];
} PhantomShm;
#ifdef __cplusplus
static_assert(offsetof(PhantomPlayer, isBot)   == 48,  "p.isBot");
static_assert(offsetof(PhantomPlayer, name)    == 52,  "p.name");
static_assert(offsetof(PhantomPlayer, headX)   == 116, "p.headX");
static_assert(offsetof(PhantomPlayer, chestWX) == 132, "p.chestWX");
static_assert(sizeof(PhantomPlayer)            == 152, "p.size");
static_assert(offsetof(PhantomLoot, type)      == 12,  "l.type");
static_assert(offsetof(PhantomLoot, label)     == 16,  "l.label");
static_assert(sizeof(PhantomLoot)              == 48,  "l.size");
static_assert(offsetof(PhantomShm, aimPlayersOnly) == 116, "shm.aimPlayersOnly");
static_assert(offsetof(PhantomShm, players)    == 184, "shm.players");
static_assert(offsetof(PhantomShm, loot)       == 9912, "shm.loot");
static_assert(offsetof(PhantomShm, vehicles)   == 16056, "shm.veh");
static_assert(sizeof(PhantomShm)               == 17464, "shm.total");
#endif
