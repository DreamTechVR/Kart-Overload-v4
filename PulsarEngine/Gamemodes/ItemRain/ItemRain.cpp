#include <kamek.hpp>
#include <Race/Racers/Engine.hpp>
#include <MarioKartWii/Item/ItemManager.hpp>
#include <MarioKartWii/Race/RaceInfo/RaceInfo.hpp>
#include <MarioKartWii/Race/RaceData.hpp>
#include <MarioKartWii/RKNet/RKNetController.hpp>
#include <MarioKartWii/Item/Obj/ItemObj.hpp>
#include <MarioKartWii/Kart/KartPlayer.hpp>
#include <PulsarSystem.hpp>
#include <Gamemodes/ItemRain/ItemRain.hpp>
#include <Race/NewItems/ItemToggles.hpp>
#include <Settings/Settings.hpp>

// Items fall from the sky ahead of each local player during an offline VS race.
// Spawning logic adapted from Retro Rewind's Item Rain (Retro-Rewind-Team/Pulsar-Engine).
namespace Pulsar {
namespace ItemRain {

bool selected = false;

bool IsActive() {
    if (!selected) return false;
    const RKNet::Controller* net = RKNet::Controller::sInstance;
    if (net != nullptr && net->roomType != RKNet::ROOMTYPE_NONE) return false;
    const Racedata* racedata = Racedata::sInstance;
    if (racedata == nullptr) return false;
    return racedata->racesScenario.settings.gamemode == MODE_VS_RACE;
}

static s32 sFrameCounter = 0;

static const float SPAWN_HEIGHT = 1500.0f;
static const float SPAWN_RADIUS = 8000.0f;
static const int DESPAWN_CHECK_INTERVAL = 2;

//Set from the Item Rain settings page when each race loads
static int sSpawnInterval = 6;      //frames between spawns
static int sItemsPerSpawn = 3;      //per human player
static u32 sMaxItemLifetime = 570;  //frames before a fallen item disappears
static bool sAllowHarmful = true;   //green/red shells, bananas, fake item boxes, Bob-ombs
static bool sAllowBlues = true;
static bool sAllowBullets = true;
static bool sAllowMegas = true;
static bool sAllowStars = true;

static u8 GetSetting(u32 setting) {
    return Settings::Mgr::Get().GetUserSettingValue(Settings::SETTINGSTYPE_ITEMRAIN, setting);
}

static void LoadSettings() {
    switch(GetSetting(SETTINGITEMRAIN_RADIO_FREQUENCY)) {
        case ITEMRAINSETTING_FREQUENCY_LIGHT: sSpawnInterval = 12; sItemsPerSpawn = 2; sMaxItemLifetime = 570; break;
        case ITEMRAINSETTING_FREQUENCY_HEAVY: sSpawnInterval = 4; sItemsPerSpawn = 4; sMaxItemLifetime = 450; break;
        case ITEMRAINSETTING_FREQUENCY_STORM: sSpawnInterval = 3; sItemsPerSpawn = 5; sMaxItemLifetime = 300; break;
        default: sSpawnInterval = 6; sItemsPerSpawn = 3; sMaxItemLifetime = 570; break; //Normal, same as Retro Rewind
    }
    sAllowHarmful = GetSetting(SETTINGITEMRAIN_RADIO_HARMFUL) == ITEMRAINSETTING_ENABLED;
    sAllowBlues = sAllowHarmful && GetSetting(SETTINGITEMRAIN_RADIO_BLUES) == ITEMRAINSETTING_ENABLED;
    sAllowBullets = GetSetting(SETTINGITEMRAIN_RADIO_BULLETS) == ITEMRAINSETTING_ENABLED;
    sAllowMegas = GetSetting(SETTINGITEMRAIN_RADIO_MEGAS) == ITEMRAINSETTING_ENABLED;
    sAllowStars = GetSetting(SETTINGITEMRAIN_RADIO_STARS) == ITEMRAINSETTING_ENABLED;
}

static void ResetCounter() {
    sFrameCounter = 0;
    LoadSettings();
}
static RaceLoadHook ResetCounterHook(ResetCounter);

static u32 GetRandom() {
    static u32 counter = 0;
    counter++;
    u32 value = (sFrameCounter * 1103515245 + counter * 12345) ^ (counter << 8);
    return value * 1664525 + 1013904223;
}

static float GetRandomRange(float min, float max) {
    return min + ((GetRandom() & 0xFFFF) / 65535.0f) * (max - min);
}

static ItemObjId GetRandomItem() {
    struct ItemWeight {
        ItemObjId id;
        u32 weight;
        bool allowed;
    };
    const ItemWeight weights[] = {
        {OBJ_MUSHROOM, 20, !NewItems::IsItemDisabled(MUSHROOM)},
        {OBJ_GOLDEN_MUSHROOM, 7, !NewItems::IsItemDisabled(GOLDEN_MUSHROOM)},
        {OBJ_GREEN_SHELL, 10, sAllowHarmful && !NewItems::IsItemDisabled(GREEN_SHELL)},
        {OBJ_BANANA, 15, sAllowHarmful && !NewItems::IsItemDisabled(BANANA)},
        {OBJ_RED_SHELL, 8, sAllowHarmful && !NewItems::IsItemDisabled(RED_SHELL)},
        {OBJ_FAKE_ITEM_BOX, 8, sAllowHarmful && !NewItems::IsItemDisabled(FAKE_ITEM_BOX)},
        {OBJ_BOBOMB, 1, sAllowHarmful && !NewItems::IsItemDisabled(BOBOMB)},
        {OBJ_BLUE_SHELL, 3, sAllowBlues && !NewItems::IsItemDisabled(BLUE_SHELL)},
        {OBJ_STAR, 10, sAllowStars && !NewItems::IsItemDisabled(STAR)},
        {OBJ_MEGA_MUSHROOM, 12, sAllowMegas && !NewItems::IsItemDisabled(MEGA_MUSHROOM)},
        {OBJ_BULLET_BILL, 5, sAllowBullets && !NewItems::IsItemDisabled(BULLET_BILL)},
    };
    const u32 count = sizeof(weights) / sizeof(weights[0]);
    u32 totalWeight = 0;
    for (u32 i = 0; i < count; i++) if (weights[i].allowed) totalWeight += weights[i].weight;
    if (totalWeight == 0) return OBJ_NONE;

    u32 roll = GetRandom() % totalWeight;
    u32 cumulative = 0;
    for (u32 i = 0; i < count; i++) {
        if (!weights[i].allowed) continue;
        cumulative += weights[i].weight;
        if (roll < cumulative) return weights[i].id;
    }
    return OBJ_NONE;
}

static void DespawnItems(bool checkDistance) {
    Item::Manager* mgr = Item::Manager::sInstance;
    u8 playerCount = 0;
    static Vec3 playerPositions[Racers::MAX_ENGINE_RACERS];
    if (checkDistance) {
        playerCount = System::sInstance->nonTTGhostPlayersCount;
        for (int i = 0; i < playerCount && i < Racers::MAX_ENGINE_RACERS; i++) {
            const Kart::Player* kart = mgr->players[i].kartPlayer;
            if (kart) playerPositions[i] = kart->GetPosition();
            else playerPositions[i].x = playerPositions[i].y = playerPositions[i].z = 1.0e9f;
        }
    }
    for (int i = 0; i < 0xF; i++) {
        Item::ObjHolder& holder = mgr->itemObjHolders[i];
        if (holder.itemObjId == OBJ_NONE || holder.bodyCount == 0 || holder.itemObjId == OBJ_THUNDER_CLOUD) continue;
        for (u32 j = 0; j < holder.capacity; j++) {
            Item::Obj* obj = holder.itemObj[j];
            if (!obj || (obj->bitfield74 & 0x1)) continue;
            bool shouldDespawn = obj->duration > sMaxItemLifetime;
            if (checkDistance && obj->duration >= 300) {
                bool farFromAll = true;
                for (int k = 0; k < playerCount && k < Racers::MAX_ENGINE_RACERS && farFromAll; k++) {
                    const float dx = obj->position.x - playerPositions[k].x;
                    const float dy = obj->position.y - playerPositions[k].y;
                    const float dz = obj->position.z - playerPositions[k].z;
                    if (dx * dx + dy * dy + dz * dz < 225000000.0f) farFromAll = false;
                }
                shouldDespawn |= farFromAll;
            }
            if (shouldDespawn) obj->DisappearDueToExcess(true);
        }
    }
}

static void SpawnItemRain() {
    if (!IsActive()) return;
    if (!Raceinfo::sInstance || !Item::Manager::sInstance) return;
    if (!Raceinfo::sInstance->IsAtLeastStage(RACESTAGE_RACE)) return;

    sFrameCounter++;
    if ((sFrameCounter % DESPAWN_CHECK_INTERVAL) == 0) DespawnItems(false);
    if ((sFrameCounter % (DESPAWN_CHECK_INTERVAL * 2)) == 0) DespawnItems(true);

    const u8 playerCount = System::sInstance->nonTTGhostPlayersCount;
    if (playerCount == 0) return;
    if ((sFrameCounter % sSpawnInterval) != 0) return;

    const RacedataScenario& scenario = Racedata::sInstance->racesScenario;
    Vec3 noDirection;
    noDirection.x = 0.0f;
    noDirection.y = 0.0f;
    noDirection.z = 0.0f;

    for (int playerIdx = 0; playerIdx < playerCount && playerIdx < 12; playerIdx++) {
        // only rain around human players; CPUs drive through the same items
        if (scenario.players[playerIdx].playerType != PLAYER_REAL_LOCAL) continue;
        const Kart::Player* kart = Item::Manager::sInstance->players[playerIdx].kartPlayer;
        if (kart == nullptr) continue;

        const Vec3 playerPos = kart->GetPosition();
        const Vec3 forwardDir = kart->GetMovement().dir;
        for (int drop = 0; drop < sItemsPerSpawn; drop++) {
            const float forward = GetRandomRange(1000.0f, 12000.0f);
            const float side = GetRandomRange(-SPAWN_RADIUS, SPAWN_RADIUS);
            Vec3 spawnPos;  // ahead of the kart, spread sideways (side axis = forward rotated 90 degrees around up)
            spawnPos.x = playerPos.x + forwardDir.x * forward + forwardDir.z * side;
            spawnPos.y = playerPos.y + SPAWN_HEIGHT;
            spawnPos.z = playerPos.z + forwardDir.z * forward - forwardDir.x * side;
            const ItemObjId item = GetRandomItem();
            if (item != OBJ_NONE) Item::Manager::sInstance->CreateItemDirect(item, &spawnPos, &noDirection, playerIdx);
        }
    }
}
static RaceFrameHook ItemRainHook(SpawnItemRain);

}  // namespace ItemRain
}  // namespace Pulsar
