#include <kamek.hpp>
#include <MarioKartWii/Race/RaceData.hpp>
#include <MarioKartWii/Race/RaceInfo/RaceInfo.hpp>
#include <MarioKartWii/RKNet/RKNetController.hpp>
#include <MarioKartWii/Item/ItemManager.hpp>
#include <MarioKartWii/KMP/KMPManager.hpp>
#include <MarioKartWii/Kart/KartPlayer.hpp>
#include <MarioKartWii/Kart/KartMovement.hpp>
#include <MarioKartWii/UI/Section/SectionMgr.hpp>
#include <MarioKartWii/UI/Page/Menu/Menu.hpp>
#include <SlotExpansion/CupsConfig.hpp>
#include <Gamemodes/BowserBattle/BowserBattle.hpp>
#include <Gamemodes/FreeRoam/FreeRoam.hpp>
#include <Gamemodes/FreeRoam/ZoneData.hpp>
#include <Gamemodes/ItemRain/ItemRain.hpp>
#include <PulsarSystem.hpp>
#include <core/rvl/dvd/dvd.hpp>
#include <core/RK/RKSystem.hpp>
#include <Race/Racers/Racers.hpp>
#include <core/egg/mem/Heap.hpp>

//MKWRO Free Roam. Flow:
// single player menu "Free Roam" (Time Trial underneath) -> character, kart, drift -> straight into the start
// zone (SECTION_TT, no cup / course / ghost pages). Time Trial because it is the game's only one-racer mode:
// an offline VS race with fewer than 12 players corrupts Raceinfo's player list. No ghost, lap counting
// stopped after the first crossing of the start line, lap HUD hidden.
// Each race frame the kart is tested against the current zone's exit planes; crossing one reloads the race
// section with the next zone's .szs, and the kart's start position/heading are replaced by where it left.
//Addresses are PAL (RMCP), read from StaticR.rel.
//Game functions by symbol (GameSource/symbols.txt), never by address: only symbols are ported to the other regions
extern "C" {
void mkwroScenarioInit(RacedataScenario* scenario, const RacedataScenario* prev); //8052fb90
void mkwroInitRace(Racedata* racedata);                                           //805302c4
void mkwroEndLap(RaceinfoPlayer* player);                                         //805349b8
void mkwroGetInitialPhysics(Raceinfo* raceinfo, Vec3* position, Vec3* angles, u8 playerId); //805362dc
}

namespace Pulsar {
namespace FreeRoam {

bool selected = false;

static u32 curZone = 0; //index in zones; set by SetZone before the race section loads

struct Transfer {
    bool pending;
    Vec3 position; //in the new zone's coordinates
    float yaw;     //degrees, KTPT convention: forward = (sin, 0, cos)
};
static Transfer transfer; //zero-initialised (static)

static const u32 MAX_EXITS = 8;
static float prevSide[MAX_EXITS];
static bool hasPrevSide = false;
static bool switching = false;

static bool IsOffline() {
    const RKNet::Controller* net = RKNet::Controller::sInstance;
    return net == nullptr || net->roomType == RKNet::ROOMTYPE_NONE;
}

static bool IsFreeRoamScenario(const RacedataScenario& scenario) {
    return scenario.settings.gamemode == MODE_TIME_TRIAL && scenario.settings.gametype == GAMETYPE_DEFAULT
        && scenario.localPlayerCount <= 1; //never a replay, demo or ghost race
}

bool IsSelectedOffline() {
    const Racedata* racedata = Racedata::sInstance;
    return selected && racedata != nullptr && IsOffline() && IsFreeRoamScenario(racedata->menusScenario);
}

//The maps ship in MKWRU/FreeRoam/<map number>, which Riivolution maps to /FreeRoam. zones.json, next to those
//folders (otherwise only read by the map tools), is the switch: no file, or "enabled": false at its top, and there
//is no Free Roam button; "map" picks the folder to play. A missing "enabled" counts as on, a missing or unknown
//"map" as 1. It is read once at boot: a blocking disc read while the menu section is being built hangs the game
//(black screen), so the menu only asks the stored answer.
static bool freeRoamEnabled = false;
static u32 curMap = 1;

//The text after "key": in the file, or nullptr
static const char* FindValue(const char* text, const char* key) {
    for(; *text != '\0'; ++text) {
        u32 k = 0;
        while(key[k] != '\0' && text[k] == key[k]) ++k;
        if(key[k] != '\0') continue;
        const char* v = &text[k];
        while(*v == ' ' || *v == '\t' || *v == ':' || *v == '"' || *v == '\r' || *v == '\n') ++v;
        return v;
    }
    return nullptr;
}

static void ReadSettingsAtBoot() {
    DVD::FileInfo info;
    if(!DVD::Open("/FreeRoam/zones.json", &info)) return;
    freeRoamEnabled = true;
    const u32 size = 0x80;
    char* head = EGG::Heap::alloc<char>(size, 0x20, RKSystem::mInstance.EGGSystem); //DVD reads: 32-byte aligned
    if(head != nullptr) {
        const s32 len = info.length < size ? ((info.length + 0x1F) & ~0x1F) : size;
        const s32 read = DVD::ReadPrio(&info, head, len, 0, 2);
        if(read > 0) {
            head[info.length < size - 1 ? info.length : size - 1] = '\0';
            const char* enabled = FindValue(head, "\"enabled\"");
            if(enabled != nullptr) freeRoamEnabled = !(*enabled == 'f' || *enabled == 'F' || *enabled == '0'); //false / 0 = off
            const char* map = FindValue(head, "\"map\"");
            if(map != nullptr) {
                u32 number = 0;
                for(; *map >= '0' && *map <= '9' && number <= mapCount; ++map) number = number * 10 + (*map - '0');
                if(number >= 1 && number <= mapCount) curMap = number;
            }
        }
        EGG::Heap::free(head, RKSystem::mInstance.EGGSystem);
    }
    DVD::Close(&info);
}
static BootHook FreeRoamSwitch(ReadSettingsAtBoot, 5);

bool IsInstalled() { return freeRoamEnabled; }

bool IsActive() {
    const Racedata* racedata = Racedata::sInstance;
    return IsSelectedOffline() && Raceinfo::sInstance != nullptr && IsFreeRoamScenario(racedata->racesScenario);
}

u32 GetMap() { return curMap; }
const char* GetZoneFile() { return zones[curZone].file; }
bool HasItems() { return maps[curMap - 1].items && IsSelectedOffline(); }

//atan2 in degrees (polynomial, ~0.01 degree): avoids depending on the argument order of the game's own
static float Atan2Deg(float y, float x) {
    const float pi = 3.14159265f;
    const float ax = x < 0.0f ? -x : x;
    const float ay = y < 0.0f ? -y : y;
    if(ax < 0.000001f && ay < 0.000001f) return 0.0f;
    const float a = ax > ay ? ay / ax : ax / ay;
    const float s = a * a;
    float r = ((-0.0464964749f * s + 0.15931422f) * s - 0.327622764f) * s * a + a;
    if(ay > ax) r = pi / 2.0f - r;
    if(x < 0.0f) r = pi - r;
    if(y < 0.0f) r = -r;
    return r * (180.0f / pi);
}

//Points the race at zone idx: menu scenario slot (copied into the race by Racedata::InitRace) and Pulsar's
//winning track (music). The track file itself comes from FormatTrackPath (SlotExpansion.cpp).
static void SetZone(u32 idx) {
    curZone = idx;
    const CourseId slot = zones[idx].slot;
    RacedataSettings& settings = Racedata::sInstance->menusScenario.settings;
    settings.courseId = slot;
    CupsConfig::sInstance->SetWinning(CupsConfig::ConvertTrack_RealIdToPulsarId(slot));
}

//Points the next Time Trial section at the start of the chosen map
void StartMap() {
    RacedataSettings& settings = Racedata::sInstance->menusScenario.settings;
    settings.gamemode = MODE_TIME_TRIAL;
    settings.gametype = GAMETYPE_DEFAULT; //else it can still be GAMETYPE_CPU_RACE from the title-screen demo,
                                         //normally reset by the VS rules page this skips
    settings.engineClass = CC_150;
    System::sInstance->ttMode = TTMODE_150; //no feather, 150cc
    settings.cpuMode = CPU_NORMAL;
    settings.lapCount = 3;
    settings.cupId = 0;
    settings.raceNumber = 0;
    settings.modeFlags &= ~1; //no mirror
    transfer.pending = false;
    SetZone(maps[curMap - 1].startZone);
}

//Drift select: instead of the cup select page, go straight into the start zone
//(called from OnlineTT.cpp's FixAfterDrift, which owns the hook at 8084e698)
void DriftSelectNext(Pages::Menu& page, PageId id, PushButton& button) {
    if(!IsSelectedOffline()) {
        page.LoadNextPageById(id, button);
        return;
    }
    StartMap();
    page.ChangeSectionById(SECTION_TT, button);
}

//Racedata::InitRace -> menusScenario.Init(racesScenario): afterwards, nobody else (no ghost)
static void InitScenarioNoCPUs(RacedataScenario* menus, const RacedataScenario* prev) {
    Racers::ApplyCount(*menus); //before the game counts the racers and gives them their starting places
    mkwroScenarioInit(menus, prev);
    BowserBattle::SetScenario(*menus);
    if(!selected || !IsOffline() || !IsFreeRoamScenario(*menus)) return;
    for(int i = 1; i < 12; ++i) menus->players[i].playerType = PLAYER_NONE;
    menus->ComputePlayerCounts(&menus->playerCount, &menus->screenCount, &menus->localPlayerCount);
}
kmCall(0x805302e0, InitScenarioNoCPUs);

//RaceScene::OnEnter -> Racedata::InitRace: afterwards the only player starts 1st. Raceinfo's constructor
//fills its position table (sized by player count) at index prevFinishPos - 1; left over from a 12-player
//race that was e.g. 12th, which wrote past the 1-entry table and corrupted the RaceinfoPlayer list.
static void InitRaceFirstPlace(Racedata* racedata) {
    mkwroInitRace(racedata);
    if(!selected || !IsOffline() || !IsFreeRoamScenario(racedata->racesScenario)) return;
    racedata->racesScenario.players[0].prevFinishPos = 1;
    racedata->racesScenario.players[0].finishPos = 1;
    racedata->menusScenario.players[0].prevFinishPos = 1;
    racedata->menusScenario.players[0].finishPos = 1;
}
kmCall(0x80553c90, InitRaceFirstPlace);

//RaceinfoPlayer::EndLap, from both of its callers: only the first crossing of the start line counts
static void EndLapOnce(RaceinfoPlayer* player) {
    if(IsActive() && player->currentLap >= 1) return;
    mkwroEndLap(player);
}
kmCall(0x80534fbc, EndLapOnce);
kmCall(0x805350d4, EndLapOnce);

//TTHUD::GetEnabledCtrlRaceBases (bits read by RaceHUD::InitCtrlRaceBase 80857cc0): 0x2 timer (CtrlRaceTime),
//0x8 minimap, 0x20 lap counter, 0x40 item window. Free Roam drops the timer and the lap counter; every other
//Time Trial (normal, feather, 200cc) keeps the game's own 0x116e
static int TTHUDControls() {
    return IsSelectedOffline() ? (0x116e & ~(0x2 | 0x20)) : 0x116e;
}
kmBranch(0x80633bb0, TTHUDControls);

//Raceinfo::GetInitialPhysicsValues, from both callers (kart and its camera): start where the last zone was left
static void GetStart(Raceinfo* raceinfo, Vec3* position, Vec3* angles, u8 playerId) {
    mkwroGetInitialPhysics(raceinfo, position, angles, playerId);
    if(playerId != 0 || !transfer.pending || !IsSelectedOffline()) return;
    *position = transfer.position;
    angles->x = 0.0f;
    angles->y = transfer.yaw;
    angles->z = 0.0f;
}
kmCall(0x8058ee78, GetStart);
kmCall(0x805a70e8, GetStart);

static void ToWorld(const Zone& z, float lx, float ly, float lz, float& wx, float& wy, float& wz) {
    const float dx = lx - z.localAnchor[0];
    const float dz = lz - z.localAnchor[2];
    wx = z.worldAnchor[0] + dx * z.cos + dz * z.sin;
    wz = z.worldAnchor[2] - dx * z.sin + dz * z.cos;
    wy = ly + z.worldAnchor[1] - z.localAnchor[1];
}

static void ToLocal(const Zone& z, float wx, float wy, float wz, float& lx, float& ly, float& lz) {
    const float dx = wx - z.worldAnchor[0];
    const float dz = wz - z.worldAnchor[2];
    lx = z.localAnchor[0] + dx * z.cos - dz * z.sin;
    lz = z.localAnchor[2] + dx * z.sin + dz * z.cos;
    ly = wy - (z.worldAnchor[1] - z.localAnchor[1]);
}

static const float SPAWN_PUSH = 1500.0f; //spawn this far past the plane, inside the new zone's tunnel
static const float WALL_MARGIN = 700.0f; //keep the kart this far from the tunnel walls

static void LoadZone(u32 idx) {
    SetZone(idx);
    switching = true;
    SectionMgr* sectionMgr = SectionMgr::sInstance;
    sectionMgr->SetNextSection(SECTION_TT, 0);
    sectionMgr->RequestSceneChange(0, 0xFF);
}

void LoadZone(const char* file) {
    if(switching) return;
    for(u32 i = 0; i < zoneCount; ++i) {
        if(strcmp(zones[i].file, file) != 0) continue;
        transfer.pending = false; //the track's own start
        LoadZone(i);
        return;
    }
}

static void SwitchZone(const Exit& exit, const Vec3& pos, const Vec3& dir) {
    const Zone& src = zones[curZone];
    const Zone& dst = zones[exit.to];

    float wx, wy, wz, lx, ly, lz;
    ToWorld(src, pos.x, pos.y, pos.z, wx, wy, wz);
    ToLocal(dst, wx, wy, wz, lx, ly, lz);

    //heading: local -> world -> new local (rotation only)
    const float wdx = dir.x * src.cos + dir.z * src.sin;
    const float wdz = -dir.x * src.sin + dir.z * src.cos;
    const float ndx = wdx * dst.cos - wdz * dst.sin;
    const float ndz = wdx * dst.sin + wdz * dst.cos;

    //the same tunnel seen from the new zone: its exit back to us nearest the kart
    const Exit* back = nullptr;
    float best = 0.0f;
    for(u32 i = 0; i < dst.exitCount; ++i) {
        const Exit& e = dst.exits[i];
        if(e.to != curZone) continue;
        const float ex = lx - e.point[0];
        const float ez = lz - e.point[2];
        const float d = ex * ex + ez * ez;
        if(back == nullptr || d < best) { back = &e; best = d; }
    }
    if(back != nullptr) {
        //into the zone, and inside the tunnel width
        float ex = lx - back->point[0];
        float ez = lz - back->point[2];
        float lat = ex * back->tx + ez * back->tz;
        const float maxLat = back->halfWidth - WALL_MARGIN;
        if(lat > maxLat) lat = maxLat;
        if(lat < -maxLat) lat = -maxLat;
        lx = back->point[0] + back->tx * lat - back->nx * SPAWN_PUSH;
        lz = back->point[2] + back->tz * lat - back->nz * SPAWN_PUSH;
    }

    transfer.position.x = lx;
    transfer.position.y = ly + 300.0f; //drops onto the floor at the start
    transfer.position.z = lz;
    transfer.yaw = Atan2Deg(ndx, ndz);
    transfer.pending = true;

    LoadZone(exit.to);
}

//Lakitu's wrong-way sign: there is no course direction in Free Roam. Hooked at the start of
//Lakitu::EnableBackwardsAction::EnableAction (80725c98); respawn Lakitu is a different action.
static bool KeepBackwardsLakitu() { return !IsActive(); }
asmFunc BackwardsSkip() { ASM(nofralloc; blr;) }
asmFunc BackwardsEnableAction() {
    ASM(
        nofralloc;
        stwu r1, -0x10(r1);
        mflr r0;
        stw r0, 0x14(r1);
        stw r3, 0x8(r1);
        bl KeepBackwardsLakitu;
        clrlwi. r3, r3, 24;
        lwz r3, 0x8(r1);
        lwz r0, 0x14(r1);
        mtlr r0;
        addi r1, r1, 0x10;
        bne keep;
        b BackwardsSkip;
        keep:
        stwu r1, -0x20(r1); //the replaced instruction
        blr;
    )
}
kmBranch(0x80725c98, BackwardsEnableAction);
kmPatchExitPoint(BackwardsEnableAction, 0x80725c9c);

static void OnRaceLoad() {
    hasPrevSide = false;
    switching = false;
}
static RaceLoadHook OnRaceLoadHook(OnRaceLoad);

//Hand-modelled maps (2 and up) have far more respawn points than checkpoints: Lakitu uses the closest one.
//RaceinfoPlayer::respawn is a signed byte, so at most 127 points.
static void UseNearestRespawn(RaceinfoPlayer& player, const Vec3& pos) {
    const KMP::Manager* kmp = KMP::Manager::sInstance;
    if(kmp == nullptr || kmp->jgptSection == nullptr) return;
    u32 count = kmp->jgptSection->pointCount;
    if(count > 127) count = 127;
    float best = 0.0f;
    u32 bestIdx = 0;
    for(u32 i = 0; i < count; ++i) {
        const Vec3& p = kmp->jgptSection->holdersArray[i]->raw->position;
        const float x = p.x - pos.x, y = p.y - pos.y, z = p.z - pos.z;
        const float dist = x * x + y * y + z * z;
        if(i == 0 || dist < best) {
            best = dist;
            bestIdx = i;
        }
    }
    if(count != 0) player.respawn = bestIdx;
}

static void OnRaceFrame() {
    if(!IsActive()) return;
    Raceinfo* raceinfo = Raceinfo::sInstance;
    if(raceinfo != nullptr && raceinfo->players != nullptr && raceinfo->players[0] != nullptr)
        raceinfo->players[0]->stateFlags &= ~0x4; //"driving the wrong way": nothing is the wrong way here
    if(transfer.pending && Raceinfo::sInstance->IsAtLeastStage(RACESTAGE_COUNTDOWN)) transfer.pending = false;
    if(switching || !Raceinfo::sInstance->IsAtLeastStage(RACESTAGE_RACE)) return;
    const Item::Manager* items = Item::Manager::sInstance;
    if(items == nullptr) return;
    const Kart::Player* kart = items->players[0].kartPlayer;
    if(kart == nullptr) return;

    const Vec3& pos = kart->GetPosition();
    if(curMap >= 2 && raceinfo->players[0] != nullptr) UseNearestRespawn(*raceinfo->players[0], pos);
    const Zone& zone = zones[curZone];
    const u32 count = zone.exitCount < MAX_EXITS ? zone.exitCount : MAX_EXITS;
    for(u32 i = 0; i < count; ++i) {
        const Exit& e = zone.exits[i];
        const float ex = pos.x - e.point[0];
        const float ez = pos.z - e.point[2];
        const float side = ex * e.nx + ez * e.nz;
        const float lat = ex * e.tx + ez * e.tz;
        const float latAbs = lat < 0.0f ? -lat : lat;
        const bool inTunnel = latAbs <= e.halfWidth * 1.5f + 1000.0f
            && pos.y > e.point[1] - 1500.0f && pos.y < e.point[1] + e.height + 2500.0f;
        if(hasPrevSide && prevSide[i] < 0.0f && side >= 0.0f && inTunnel) {
            SwitchZone(e, pos, kart->GetMovement().dir);
            return;
        }
        prevSide[i] = side;
    }
    hasPrevSide = true;
}
static RaceFrameHook OnRaceFrameHook(OnRaceFrame);

}//namespace FreeRoam
}//namespace Pulsar
