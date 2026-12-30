#include <Race/Racers/Engine.hpp>
#include <Race/Racers/Racers.hpp>
#include <Race/NewItems/ItemTables.hpp>
#include <MarioKartWii/Race/RaceInfo/RaceInfo.hpp>
#include <MarioKartWii/Kart/KartManager.hpp>
#include <MarioKartWii/UI/Page/Leaderboard/GPVSLeaderboardTotal.hpp>
#include <MarioKartWii/UI/Ctrl/CtrlRace/CtrlRaceResult.hpp>
#include <core/rvl/OS/OS.hpp>
#include <core/rvl/OS/OSCache.hpp>

//MKWRO: see Engine.hpp. Up to 12 racers every function here hands over to the game's own one
extern "C" {
extern u32 mkwroE_copyScenario[];   //805305ac
extern u32 mkwroE_playerCounts[];   //8052f788
extern u32 mkwroE_scenarioInit[];   //8052fb90
extern u32 mkwroE_initRace[];       //805302c4
extern u32 mkwroE_updatePoints[];   //8052e950
extern u32 mkwroE_initAwards[];     //80530864
extern u32 mkwroE_rankCPUs[];       //80742584
extern u32 mkwroE_rankHumans[];     //807426e4
extern u32 mkwroE_rankParams[];     //8073ac88
extern u32 mkwroE_linkKarts[];      //80739f4c
extern u32 mkwroE_driverUpdate[];   //8078d824
extern u32 mkwroE_driverDtor[];     //8078ce24
extern u32 mkwroE_finishType[];     //8078cfa4
extern u32 mkwroE_positions[];      //805336d8
extern u32 mkwroE_itemRemap[];      //807bad20
extern u32 mkwroE_roulette[];       //807bb8d0
extern u32 mkwroE_effectsInit[];    //8067b580
extern u32 mkwroE_soundSort[];      //80712b58
extern u32 mkwroE_startPos[];       //80514b24
extern u32 mkwroE_introCamera[];    //805acf5c
extern u32 mkwroE_respawnPos[];     //8051896c
extern u32 mkwroE_applyBlooper[];   //807a972c
extern u32 mkwroE_actorsInit[];     //8086817c
extern u32 mkwroE_actorsReset[];    //808683e0
extern u32 mkwroE_actorsClear[];    //80868554
extern u32 mkwroE_totalRows[];      //8085cae8
extern u32 mkwroE_sceneEnter[];     //8051ab58
extern u32 mkwroE_loadKart[];       //80540e3c
extern u32 mkwroE_expAlloc[];       //80198d88
extern u32 mkwroE_expFree[];        //80199038
extern u32 mkwroE_expFreeAll[];     //80226ebc
extern u32 mkwroE_visitedMask[];    //80511518 mr r24, r4
extern u32 mkwroE_unrolled1[];      //8052f0a8 ble 8052f194
extern u32 mkwroE_unrolled2[];      //8052fcdc ble 8052fdc8
extern u32 mkwroE_count1[];         //8078cbd8 the seven below: lbz of the racer count
extern u32 mkwroE_count2[];         //8078d928
extern u32 mkwroE_count3[];         //807f14cc
extern u32 mkwroE_count4[];         //807b1df8
extern u32 mkwroE_count5[];         //807b1f10
extern u32 mkwroE_count6[];         //807b2110
extern u32 mkwroE_count7[];         //807b23f4
extern u32 mkwroE_effectMgr[];      //80386e30 EGG::EffectManager*
extern u32 mkwroE_effectSystem[];   //802ab4f8 nw4r::ef::EffectSystem

void mkwroE_controllerCtor(void*);                      //805234a0
void mkwroE_archivesCtor(void*);                        //8053ff14
void mkwroE_deleteDriverModel(void*);                   //807d2784
void mkwroE_effectGroupCtor(void*, u32);                //80224348
void* mkwroE_scnGroup(void*, u32*, u32);                //8006e390
void* mkwroE_scnRoot(void*, u32*, u32, u32, u32, u32);  //8006f1a0
void mkwroE_playPlace(void*, s16);                      //80717c48
void* mkwroE_acquireLight();                            //80565630
int mkwroE_compareTotals(const void*, const void*);     //8085cc84
void mkwroE_animateRow(void*, const char*);             //8063deec
}

namespace Pulsar {
namespace Racers {

typedef u8* Ptr;
static inline u32& U32(void* p, u32 offset) { return *reinterpret_cast<u32*>(reinterpret_cast<u8*>(p) + offset); }
static inline u16& U16(void* p, u32 offset) { return *reinterpret_cast<u16*>(reinterpret_cast<u8*>(p) + offset); }
static inline u8& U8(void* p, u32 offset) { return *(reinterpret_cast<u8*>(p) + offset); }
static inline Ptr& PTR(void* p, u32 offset) { return *reinterpret_cast<Ptr*>(reinterpret_cast<u8*>(p) + offset); }

//Managers with tables of 12. Racer i >= 12 has "window" bytes at size + (i - 12) * window, laid out like the table's part from
//"begin" on: with several tables behind each other the window holds one entry of each
struct ArrayClass {
    u16 size;
    u16 window;
    u16 begin;
};
enum ArrayClassId { AI_MGR = 1, AI_RANK, AI_SUB88, AI_LINKS, INPUT_MGR, ITEM_MGR, GESSO_MGR, DRIVER_MGR, ARCHIVE_MGR, CHAR_ACTORS = 12, ARRAY_CLASSES };
static const ArrayClass arrayClasses[ARRAY_CLASSES] = {
    { 0, 0, 0 },
    { 0x9C, 0x34, 0x24 },
    { 0x194, 8, 0xE8 },
    { 0x38, 4, 4 },
    { 0x34, 4, 4 },
    { 0x415C, 0x180, 0x3B4 },
    { 0x430, 4, 0x18 },
    { 0x54, 4, 0x10 },
    { 0x1F0, 0x174, 0x10 },
    { 0x61C, 0x16C, 8 },
    { 0, 0, 0 }, { 0, 0, 0 },
    { 0x4758, 156, 0x3F58 }
};

static Ptr instances[ARRAY_CLASSES];
static u32 capacity = 0; //0: the engine has not started
static Ptr effectSlots = nullptr;
static Ptr effectLists = nullptr;

//The entry of racer id >= 12 in one of the class's tables, at offset "field" for racer 0
static Ptr Extra(Ptr instance, ArrayClassId id, u32 racer, u32 field) {
    const ArrayClass& c = arrayClasses[id];
    return instance + c.size + (racer - INLINE_RACERS) * c.window + field - c.begin;
}

static u8 likeWhom[MAX_ENGINE_RACERS]; //which of the 12 an extra racer is a copy of
static u32 RacerCount() { return Racedata::sInstance == nullptr ? 0 : Racedata::sInstance->racesScenario.playerCount; }

//--------------------------------------------------------------------------------------------------------------- patching
static const u32 CODE_WORDS = 5120;
static u32 codeStart[CODE_WORDS]; //not from a heap: they are in MEM2, too far for the game's branches
static u32* code = codeStart;

static u32 Branch(const u32* from, const void* to) {
    return 0x48000000 | ((reinterpret_cast<u32>(to) - reinterpret_cast<u32>(from)) & 0x3FFFFFC);
}
static void Emit(u32 instruction) { if(code < codeStart + CODE_WORDS) *code++ = instruction; }
static void EmitBranch(const void* to) { Emit(Branch(code, to)); }
static void Patch(u32* address, u32 instruction) {
    *address = instruction;
    OS::DCStoreRange(address, 4);
    OS::ICInvalidateRange(address, 4);
}
static u32 Lo(u32 value) { return value & 0xFFFF; }
static const u32 BLT_CR7 = 0x419C0000, BEQ_CR7 = 0x419E0000, BLE_CR7 = 0x409D0000; //the game's race code leaves cr7 alone

//rD = rA * 0xF0
static void PatchSlot(u32* site) {
    const u32 d = *site >> 21 & 31, a = *site >> 16 & 31;
    const u32* stub = code;
    Emit(0x2B800000 | a << 16 | INLINE_RACERS); //cmplwi cr7, rA, 12
    Emit(BLT_CR7 | 20);
    Emit(0x1C000000 | d << 21 | a << 16 | SLOT_STRIDE);  //mulli rD, rA
    Emit(0x30000000 | d << 21 | d << 16 | 0x7000);       //addic: addi reads r0 as 0
    Emit(0x30000000 | d << 21 | d << 16 | Lo(SLOT_OFFSET - 0x7000));
    EmitBranch(site + 1);
    Emit(*site);
    EmitBranch(site + 1);
    Patch(site, Branch(site, stub));
}

//rD = index * stride; 0 if it is not that
static u32 GetScale(u32 instruction) {
    if(instruction >> 26 == 7) return instruction & 0xFFFF;
    const u32 shift = instruction >> 11 & 31;
    if(instruction >> 26 == 21 && (instruction & 1) == 0 && (instruction >> 1 & 31) == 31 - shift) return 1 << shift;
    return 0;
}
static u32 GetStep(u32 instruction) { //addi rP, rP, stride
    if(instruction >> 26 != 14 || (instruction >> 21 & 31) != (instruction >> 16 & 31)) return 0;
    return instruction & 0xFFFF;
}

static void PatchScale(u32* site, const ArrayClass& c) {
    const u32 stride = GetScale(*site);
    const u32 d = *site >> 26 == 7 ? *site >> 21 & 31 : *site >> 16 & 31; //rlwinm has its target second
    const u32* stub = code;
    Emit(*site);
    Emit(0x2B800000 | d << 16 | INLINE_RACERS * stride);
    Emit(BLT_CR7 | 12);
    Emit(0x1C000000 | d << 21 | d << 16 | c.window / stride);
    Emit(0x30000000 | d << 21 | d << 16 | Lo(c.size - INLINE_RACERS * c.window - c.begin));
    EmitBranch(site + 1);
    Patch(site, Branch(site, stub));
}

//A pointer that walks through a table: from the 12th entry to the 13th it jumps behind the object
static void PatchStep(u32* site, u32 classId, u32 origin) {
    const ArrayClass& c = arrayClasses[classId];
    const u32 stride = *site & 0xFFFF, p = *site >> 21 & 31, t = p == 11 ? 12 : 11;
    const u32 instance = reinterpret_cast<u32>(&instances[classId]);
    const u32 last = origin + (INLINE_RACERS - 1) * stride, first = origin + c.size - c.begin;
    const u32* stub = code;
    Emit(0x9421FFF0);                                       //stwu r1, -0x10(r1)
    Emit(0x90010008 | t << 21);                             //stw rT, 8(r1)
    Emit(0x3C000000 | t << 21 | (instance + 0x8000) >> 16); //lis rT
    Emit(0x80000000 | t << 21 | t << 16 | Lo(instance));    //lwz rT, instance
    Emit(0x7C000050 | t << 21 | t << 16 | p << 11);         //subf rT, rT, rP
    Emit(0x2B800000 | t << 16 | last);
    Emit(BEQ_CR7 | 24);
    Emit(0x2B800000 | t << 16 | first);
    Emit(BLT_CR7 | 24);
    Emit(0x38000000 | p << 21 | p << 16 | c.window);
    Emit(0x48000014);
    Emit(0x60000000);
    Emit(0x38000000 | p << 21 | p << 16 | Lo(first - last));
    Emit(0x48000008);
    Emit(*site);
    Emit(0x80010008 | t << 21);
    Emit(0x38210010);
    EmitBranch(site + 1);
    Patch(site, Branch(site, stub));
}

static void PatchCountClamp(u32* site) { //lbz rD, count: these loops have room for 12, and the rest is not needed or done below
    const u32 d = *site >> 21 & 31;
    const u32* stub = code;
    Emit(*site);
    Emit(0x2B800000 | d << 16 | INLINE_RACERS);
    Emit(BLE_CR7 | 8);
    Emit(0x38000000 | d << 21 | INLINE_RACERS);
    EmitBranch(site + 1);
    Patch(site, Branch(site, stub));
}

//Sends a function to another one; returns what runs the original
static const void* Hook(u32* function, const void* target) {
    const u32 first = *function;
    const void* original = code;
    if((first & 0xFC000003) == 0x48000000) { //already hooked by a kmBranch
        s32 distance = first & 0x3FFFFFC;
        if(distance & 0x2000000) distance -= 0x4000000;
        original = reinterpret_cast<u8*>(function) + distance;
    }
    else {
        Emit(first);
        EmitBranch(function + 1);
    }
    Patch(function, Branch(function, target));
    return original;
}

//--------------------------------------------------------------------------------------------------------------- Racedata
static bool HasExtras(const RacedataScenario* scenario) {
    const Racedata* racedata = Racedata::sInstance;
    return racedata != nullptr && (scenario == &racedata->racesScenario || scenario == &racedata->menusScenario || scenario == &racedata->awardScenario);
}

//Racedata's constructor makes the 12; the others start as copies of one of them
static void MakeExtras() {
    static bool made = false;
    Racedata* racedata = Racedata::sInstance;
    if(made || racedata == nullptr) return;
    made = true;
    RacedataScenario* scenarios[3] = { &racedata->racesScenario, &racedata->menusScenario, &racedata->awardScenario };
    for(int s = 0; s < 3; ++s) for(u32 i = INLINE_RACERS; i < capacity; ++i) {
        RacedataPlayer& racer = GetRacer(*scenarios[s], i);
        memcpy(&racer, &scenarios[s]->players[INLINE_RACERS - 1], sizeof(RacedataPlayer));
        racer.playerType = PLAYER_NONE;
    }
}

static void CopyExtras(RacedataScenario& to, RacedataScenario& from) {
    if(!HasExtras(&to) || !HasExtras(&from)) return;
    for(u32 i = INLINE_RACERS; i < capacity; ++i) memcpy(&GetRacer(to, i), &GetRacer(from, i), sizeof(RacedataPlayer));
}

void SetExtras(RacedataScenario& menus, u32 count) {
    MakeExtras();
    for(u32 i = INLINE_RACERS; i < capacity; ++i) {
        RacedataPlayer& racer = GetRacer(menus, i);
        if(i >= count) {
            racer.playerType = PLAYER_NONE;
            continue;
        }
        //character, kart and team of one of the 12's CPUs, but its own points and places
        u32 like = 1 + (i - INLINE_RACERS) % (INLINE_RACERS - 1);
        if(menus.players[like].playerType != PLAYER_CPU) like = 4 + i % 8;
        likeWhom[i] = like;
        const RacedataPlayer& other = menus.players[like];
        const u16 previousScore = racer.previousScore, score = racer.score;
        const u8 prevFinishPos = racer.prevFinishPos, finishPos = racer.finishPos, rank = racer.unknown_0xe0;
        memcpy(&racer, &other, sizeof(RacedataPlayer));
        racer.previousScore = previousScore;
        racer.score = score;
        racer.prevFinishPos = prevFinishPos;
        racer.finishPos = finishPos;
        racer.unknown_0xe0 = rank;
        racer.playerType = PLAYER_CPU;
    }
}

typedef RacedataScenario* (*CopyScenarioFunc)(RacedataScenario*, RacedataScenario*);
static CopyScenarioFunc copyScenario;
static RacedataScenario* CopyScenario(RacedataScenario* to, RacedataScenario* from) {
    RacedataScenario* ret = copyScenario(to, from);
    MakeExtras();
    CopyExtras(*to, *from);
    return ret;
}

typedef void (*PlayerCountsFunc)(RacedataScenario*, u8*, u8*, u8*);
static PlayerCountsFunc playerCounts;
static void ComputePlayerCounts(RacedataScenario* scenario, u8* playerCount, u8* screenCount, u8* localPlayerCount) {
    playerCounts(scenario, playerCount, screenCount, localPlayerCount);
    if(!HasExtras(scenario) || scenario->settings.gamemode != MODE_VS_RACE) return;
    MakeExtras();
    for(u32 i = INLINE_RACERS; i < capacity; ++i) if(GetRacer(*scenario, i).playerType != PLAYER_NONE) ++*playerCount;
}

typedef void (*ScenarioInitFunc)(RacedataScenario*, RacedataScenario*);
static ScenarioInitFunc scenarioInit;
static void ScenarioInit(RacedataScenario* scenario, RacedataScenario* previous) {
    MakeExtras();
    const bool hasExtras = HasExtras(scenario);
    if(hasExtras) for(u32 i = INLINE_RACERS; i < capacity; ++i) { //no screen, no controller
        RacedataPlayer& racer = GetRacer(*scenario, i);
        U8(&racer, 5) = 0xFF;
        U8(&racer, 6) = 0xFF;
        if(scenario->settings.raceNumber == 0) racer.previousScore = racer.score = 0;
    }
    scenarioInit(scenario, previous);
    if(!hasExtras || scenario->playerCount <= INLINE_RACERS || scenario->settings.raceNumber == 0) return;
    for(u32 i = 0; i < scenario->playerCount; ++i) {
        RacedataPlayer& racer = GetRacer(*scenario, i);
        racer.previousScore = racer.score;
        racer.prevFinishPos = racer.finishPos;
    }
}

typedef void (*RacedataFunc)(Racedata*);
static RacedataFunc initRace;
static void InitRace(Racedata* racedata) {
    initRace(racedata);
    CopyExtras(racedata->racesScenario, racedata->menusScenario);
}

static u32 GetPoints(u32 place, u32 count) { //the game's 15, 12, 10, then evenly down to 0 for the last one
    if(place <= 1) return 15;
    if(place == 2) return 12;
    if(place == 3) return 10;
    if(place >= count) return 0;
    return (9 * (count - place) + (count - 4) / 2) / (count - 4);
}

typedef void (*UpdatePointsFunc)(RacedataScenario*);
static UpdatePointsFunc updatePoints;
static void UpdatePoints(RacedataScenario* scenario) {
    const u32 count = RacerCount();
    if(count <= INLINE_RACERS || !HasExtras(scenario)) {
        updatePoints(scenario);
        return;
    }
    for(u32 i = 0; i < count; ++i) {
        const u8 place = Raceinfo::sInstance->players[i]->position;
        RacedataPlayer& racer = GetRacer(*scenario, i);
        racer.score = GetRacer(Racedata::sInstance->racesScenario, i).previousScore + GetPoints(place, count);
        racer.finishPos = place;
    }
}

//The award ceremony is made for 12: the 11 best CPUs, and the players with the place they have among them
static RacedataFunc initAwards;
static void InitAwards(Racedata* racedata) {
    RacedataScenario& menus = racedata->menusScenario;
    const u32 count = RacerCount();
    if(count > INLINE_RACERS) {
        for(u32 slot = 0; slot < INLINE_RACERS; ++slot) {
            RacedataPlayer& racer = menus.players[slot];
            if(racer.playerType != PLAYER_CPU) continue;
            u32 best = slot;
            for(u32 i = slot + 1; i < count; ++i) {
                const RacedataPlayer& other = GetRacer(menus, i);
                if(other.playerType == PLAYER_CPU && other.unknown_0xe0 < GetRacer(menus, best).unknown_0xe0) best = i;
            }
            if(best == slot) continue;
            RacedataScenario* scenarios[2] = { &menus, &racedata->racesScenario };
            for(int s = 0; s < 2; ++s) {
                RacedataPlayer& a = GetRacer(*scenarios[s], slot);
                RacedataPlayer& b = GetRacer(*scenarios[s], best);
                u8 swap[sizeof(RacedataPlayer)];
                memcpy(swap, &a, sizeof(swap));
                memcpy(&a, &b, sizeof(swap));
                memcpy(&b, swap, sizeof(swap));
            }
        }
        u8 places[INLINE_RACERS];
        for(u32 i = 0; i < INLINE_RACERS; ++i) {
            places[i] = 1;
            for(u32 k = 0; k < INLINE_RACERS; ++k) if(menus.players[k].unknown_0xe0 < menus.players[i].unknown_0xe0) ++places[i];
        }
        for(u32 i = 0; i < INLINE_RACERS; ++i) {
            menus.players[i].unknown_0xe0 = places[i];
            menus.players[i].finishPos = racedata->racesScenario.players[i].finishPos = places[i];
            RacedataPlayer& racer = menus.players[i]; //the ceremony shows the points from before the last race otherwise
            racer.previousScore = racer.score;
            racedata->racesScenario.players[i].previousScore = racedata->racesScenario.players[i].score = racer.score;
        }
        SetExtras(menus, 0);
        SetExtras(racedata->racesScenario, 0);
        racedata->racesScenario.playerCount = INLINE_RACERS;
    }
    initAwards(racedata);
}

//--------------------------------------------------------------------------------------------------------------- race
typedef void (*ThisFunc)(Ptr);
static ThisFunc trackPositions;
static void TrackPositions(Ptr gmData) {
    Raceinfo* raceinfo = reinterpret_cast<Raceinfo*>(PTR(gmData, 4));
    const u32 count = RacerCount();
    if(count <= INLINE_RACERS) {
        trackPositions(gmData);
        return;
    }
    static u8 ids[MAX_ENGINE_RACERS];
    static float keys[MAX_ENGINE_RACERS]; //finished racers: below 0, by their time; the others by the distance still to go
    for(u32 i = 0; i < count; ++i) {
        const RaceinfoPlayer& racer = *raceinfo->players[i];
        const u32 place = racer.position - 1;
        if(place >= count) return;
        float key = 1000.0f - racer.raceCompletion;
        if(racer.stateFlags & 2) {
            const Timer& timer = *racer.raceFinishTime;
            key = static_cast<float>(static_cast<s32>((timer.minutes * 60 + timer.seconds) * 1000 + timer.milliseconds) - 6000000);
        }
        ids[place] = i;
        keys[place] = key;
    }
    for(u32 i = 1; i < count; ++i) {
        const float key = keys[i];
        const u8 id = ids[i];
        s32 k = i;
        for(; k > 0 && (keys[k - 1] > key || (keys[k - 1] == key && key < 0.0f && ids[k - 1] > id)); --k) {
            keys[k] = keys[k - 1];
            ids[k] = ids[k - 1];
        }
        keys[k] = key;
        ids[k] = id;
    }
    for(u32 i = 0; i < count; ++i) {
        raceinfo->players[ids[i]]->position = i + 1;
        raceinfo->playerIdInEachPosition[i] = ids[i];
    }
}

typedef void (*StartPosFunc)(void*, Vec3*, Vec3*, u32, u32);
static StartPosFunc startPos;
static void GetStartPosition(void* holder, Vec3* position, Vec3* angles, u32 place, u32 count) {
    if(count <= INLINE_RACERS || position == nullptr) {
        startPos(holder, position, angles, place, count);
        return;
    }
    //The grid of 12 has two rows of 6. More racers stand in rows of 6 as well, closer together so that the grid stays about as long
    Vec3 first, seventh;
    startPos(holder, &first, angles, 1, INLINE_RACERS);
    startPos(holder, &seventh, angles, 7, INLINE_RACERS);
    const u32 row = (place - 1) / 6, rows = (count + 5) / 6;
    const float distance = static_cast<float>(row) * (rows <= 5 ? 0.5f : 2.5f / static_cast<float>(rows)); //1 is 2900 units; a kart is 200 long
    startPos(holder, position, angles, (place - 1) % 6 + 1, INLINE_RACERS);
    position->x += (seventh.x - first.x) * distance;
    position->y += (seventh.y - first.y) * distance;
    position->z += (seventh.z - first.z) * distance;
}

typedef void* (*RespawnFunc)(void*, void*, u32);
static RespawnFunc respawnPos;
static void* GetRespawnPosition(void* holder, void* position, u32 id) {
    return respawnPos(holder, position, id < MAX_ENGINE_RACERS ? id % INLINE_RACERS : id);
}

typedef void (*CameraFunc)(void*, Kart::Link*);
static CameraFunc introCamera;
static void SetIntroCamera(void* camera, Kart::Link* kart) {
    if(kart->GetPlayerIdx() < INLINE_RACERS) introCamera(camera, kart);
}

//--------------------------------------------------------------------------------------------------------------- CPUs
//A list of {AI*, the AI in this place} entries, 8 bytes each; an AI has its place at +0x14
static Ptr RankEntry(Ptr ranks, u32 i, u32 field) {
    return i < INLINE_RACERS ? ranks + field + i * 8 : Extra(ranks, AI_RANK, i, field);
}
static void RankAIs(Ptr ranks, u32 count, u32 field, bool renumber) {
    static Ptr inPlace[MAX_ENGINE_RACERS];
    for(u32 i = 0; i < MAX_ENGINE_RACERS; ++i) inPlace[i] = nullptr;
    for(u32 i = 0; i < count; ++i) {
        Ptr ai = PTR(RankEntry(ranks, i, field), 0);
        const s32 place = U32(ai, 0x14);
        if(place > 0 && place <= MAX_ENGINE_RACERS) inPlace[place - 1] = ai;
    }
    u32 found = 0;
    for(u32 i = 0; i < MAX_ENGINE_RACERS; ++i) {
        if(inPlace[i] == nullptr) continue;
        PTR(RankEntry(ranks, found, field), 4) = inPlace[i];
        ++found;
        if(renumber) U32(inPlace[i], 0x14) = found;
    }
}
static ThisFunc rankCPUs;
static void RankCPUs(Ptr ranks) {
    if(RacerCount() <= INLINE_RACERS) rankCPUs(ranks);
    else RankAIs(ranks, U32(ranks, 0x178), 0xE8, true);
}
static ThisFunc rankHumans;
static void RankHumans(Ptr ranks) {
    if(RacerCount() <= INLINE_RACERS) rankHumans(ranks);
    else RankAIs(ranks, U32(ranks, 0x17C), 0x148, false);
}

typedef void* (*RankParamsFunc)(void*, u32);
static RankParamsFunc rankParams;
static void* GetRankParams(void* params, u32 index) { //a table for 12 places
    const u32 count = RacerCount();
    return rankParams(params, count > INLINE_RACERS ? index * INLINE_RACERS / count : index);
}

static ThisFunc linkKarts;
static void LinkKarts(Ptr links) {
    linkKarts(links);
    const u32 count = RacerCount();
    for(u32 i = INLINE_RACERS; i < count; ++i) {
        Ptr link = PTR(Extra(links, AI_LINKS, i, 4), 0);
        if(link == nullptr) continue;
        U32(link, 4) = reinterpret_cast<u32>(Kart::Manager::sInstance->GetKartPlayer(U32(link, 8)));
        const u32 difficulty = U32(instances[AI_MGR], 0x1C);
        if(difficulty < 3) U32(link, 0xC) = 25 * (difficulty + 1);
    }
}

//--------------------------------------------------------------------------------------------------------------- drivers
static ThisFunc driverUpdate;
static void DriverUpdate(Ptr mgr) {
    const u32 count = RacerCount();
    for(u32 i = INLINE_RACERS; i < count; ++i) { //the first loop of the function; the second one runs for all
        Ptr extra = Extra(mgr, DRIVER_MGR, i, 0);
        Ptr model = PTR(extra, 0x10);
        if(model == nullptr) continue;
        if(U32(model, 0x2BC) != 0 && U8(model, 0x2B4) != 0) U32(extra, 0x100) = 0;
        else ++U32(extra, 0x100);
        const s32 timer = U32(extra, 0x130);
        U32(extra, 0x130) = timer - 1;
        Ptr position = PTR(extra, 0xD0);
        if(timer > 0) {
            if(U32(model, 0x2BC) == 2 && position != nullptr) memcpy(model + 0x2A8, position, sizeof(Vec3));
        }
        else if(position != nullptr) {
            PTR(extra, 0xD0) = nullptr;
            if(U32(model, 0x2BC) == 2) U32(model, 0x2BC) = 0;
        }
    }
    driverUpdate(mgr);
}

typedef void* (*DtorFunc)(Ptr, s32);
static DtorFunc driverDtor;
static void* DriverDtor(Ptr mgr, s32 freeIt) {
    if(mgr != nullptr) for(u32 i = INLINE_RACERS; i < capacity; ++i) {
        Ptr& model = PTR(Extra(mgr, DRIVER_MGR, i, 0x10), 0);
        if(model != nullptr) mkwroE_deleteDriverModel(model);
        model = nullptr;
    }
    return driverDtor(mgr, freeIt);
}

typedef u32 (*FinishTypeFunc)(u32);
static FinishTypeFunc finishType;
static u32 GetFinishType(u32 id) { //0 won, 1 good, 2 bad, 4 not known yet
    id &= 0xFF;
    const u32 count = RacerCount();
    Ptr mgr = instances[DRIVER_MGR];
    if(count <= INLINE_RACERS || mgr == nullptr) return finishType(id);
    u32& type = U32(id < INLINE_RACERS ? mgr + 0x178 + id * 4 : Extra(mgr, DRIVER_MGR, id, 0x178), 0);
    if(type == 4) {
        const u32 place = Raceinfo::sInstance->players[id]->position;
        type = place == 1 ? 0 : place <= (5 * count + INLINE_RACERS - 1) / INLINE_RACERS ? 1 : 2;
    }
    return type;
}

//--------------------------------------------------------------------------------------------------------------- items
struct OddsTable {
    u32 columns;
    u16* odds;
};
typedef void (*ItemRemapFunc)(Ptr, OddsTable*);
static ItemRemapFunc itemRemap;
static void RemapItems(Ptr tables, OddsTable* table) { //the places' 12 columns spread over all racers
    const u32 count = U32(tables, 0x44);
    if(count <= INLINE_RACERS) {
        itemRemap(tables, table);
        return;
    }
    const u32 columns = table->columns < INLINE_RACERS ? table->columns : INLINE_RACERS;
    if(columns == 0) return;
    u16* odds = new u16[count * NewItems::ITEM_COUNT];
    for(u32 i = 0; i < count; ++i)
        memcpy(&odds[i * NewItems::ITEM_COUNT], &table->odds[(i * columns / count) * NewItems::ITEM_COUNT], NewItems::ITEM_COUNT * 2);
    delete[] table->odds;
    table->odds = odds;
    table->columns = count;
}

typedef u32 (*RouletteFunc)(void*, u32, u32, u32, u32);
static RouletteFunc roulette;
static u32 GetRouletteItem(void* tables, u32 set, u32 place, u32 previous, u32 isPlayer) {
    const u32 count = RacerCount();
    if(count > INLINE_RACERS && isPlayer != 0 && place != 0) place = (place - 1) * INLINE_RACERS / count + 1;
    return roulette(tables, set, place, previous, isPlayer);
}

typedef void (*BlooperFunc)(Ptr, void*, void*);
static BlooperFunc applyBlooper;
static void ApplyBlooper(Ptr mgr, void* r4, void* r5) {
    for(u32 i = INLINE_RACERS; i < capacity; ++i) U32(Extra(mgr, GESSO_MGR, i, 0x10), 0) = 0;
    applyBlooper(mgr, r4, r5);
}

//--------------------------------------------------------------------------------------------------------------- effects
static const u32 STOCK_EFFECT_GROUPS = 16, LISTS_PER_GROUP = 4, EFFECT_LIST = 0x1C;
typedef void (*EffectsInitFunc)(void*, u32);
static EffectsInitFunc effectsInit;
static void InitEffects(void* effects, u32 type) { //each racer has the effect group id + 2
    const u32 groups = RacerCount() + 2;
    Ptr mgr = reinterpret_cast<Ptr>(mkwroE_effectMgr[0]);
    if(groups <= STOCK_EFFECT_GROUPS || mgr == nullptr || effectSlots == nullptr) {
        effectsInit(effects, type);
        return;
    }
    const u32 slots = U32(mgr, 4);
    if(slots < groups) { //the tables stay big from then on
        if(PTR(mgr, 0x28) != effectSlots) memcpy(effectSlots, PTR(mgr, 0x28), slots * 4);
        PTR(mgr, 0x28) = effectSlots;
        U32(mgr, 4) = capacity + 2;
        U32(mgr, 0) = (capacity + 2) * LISTS_PER_GROUP;
    }
    Ptr system = reinterpret_cast<Ptr>(mkwroE_effectSystem);
    const u32 lists = U32(system, 0xC014), wanted = (capacity + 2) * LISTS_PER_GROUP;
    if(lists < wanted) {
        memset(effectLists, 0, wanted * EFFECT_LIST);
        memcpy(effectLists, PTR(system, 0xC018), lists * EFFECT_LIST);
        for(u32 i = lists; i < wanted; ++i) {
            U16(effectLists, i * EFFECT_LIST + 0xA) = 0x14; //where the lists' links are
            U16(effectLists, i * EFFECT_LIST + 0x16) = 0x14;
        }
        PTR(system, 0xC018) = effectLists;
        U32(system, 0xC014) = wanted;
    }
    effectsInit(effects, type);
    for(u32 id = STOCK_EFFECT_GROUPS; id < groups; ++id) {
        void* group = operator new(0x18);
        if(group != nullptr) mkwroE_effectGroupCtor(group, id);
    }
}

//Models past a scene's limit of 768 are not drawn
static void* MakeScnGroup(void* allocator, u32* size, u32 max) {
    const u32 count = RacerCount();
    if(count > INLINE_RACERS) max = max * 2 * count / INLINE_RACERS;
    return mkwroE_scnGroup(allocator, size, max);
}
kmCall(0x8056245c, MakeScnGroup);
static void* MakeScnRoot(void* allocator, u32* size, u32 max, u32 maxDrawn, u32 r7, u32 r8) {
    const u32 count = RacerCount();
    if(count > INLINE_RACERS) {
        max = max * count / INLINE_RACERS;
        maxDrawn = maxDrawn * count / INLINE_RACERS;
    }
    return mkwroE_scnRoot(allocator, size, max, maxDrawn, r7, r8);
}
kmCall(0x8056225c, MakeScnRoot);

//--------------------------------------------------------------------------------------------------------------- sound
//The function sorts the sounds by kind in tables made for 12 racers: what does not fit is taken out of the list meanwhile
static ThisFunc soundSort;
static void SortSounds(Ptr mgr) {
    static const u16 room[8] = { 300, 300, 300, 60, 12, 12, 12, 10 };
    static const u8 tables[8] = { 0, 0, 0, 3, 4, 5, 5, 7 };
    static const u32 MAX_REMOVED = 512;
    static Ptr removed[MAX_REMOVED], before[MAX_REMOVED];
    if(RacerCount() <= INLINE_RACERS) {
        soundSort(mgr);
        return;
    }
    Ptr list = mgr + 0x78;
    const u32 link = U16(list, 0xA);
    u32 counts[8] = { 0, 0, 0, 0, 0, 0, 0, 0 };
    u32 removedCount = 0;
    Ptr kept = nullptr;
    for(Ptr cur = PTR(list, 0); cur != nullptr;) {
        Ptr next = PTR(cur, link + 4);
        const u32 kind = U32(cur, 0xC);
        if(kind < 8 && ++counts[tables[kind]] > room[kind] && removedCount < MAX_REMOVED) {
            PTR(kept != nullptr ? kept : list, kept != nullptr ? link + 4 : 0) = next;
            PTR(next != nullptr ? next : list, next != nullptr ? link : 4) = kept;
            --U16(list, 8);
            removed[removedCount] = cur;
            before[removedCount++] = kept;
        }
        else kept = cur;
        cur = next;
    }
    soundSort(mgr);
    while(removedCount > 0) {
        Ptr cur = removed[--removedCount], prev = before[removedCount];
        Ptr next = prev != nullptr ? PTR(prev, link + 4) : PTR(list, 0);
        PTR(cur, link) = prev;
        PTR(cur, link + 4) = next;
        PTR(prev != nullptr ? prev : list, prev != nullptr ? link + 4 : 0) = cur;
        PTR(next != nullptr ? next : list, next != nullptr ? link : 4) = cur;
        ++U16(list, 8);
    }
}

static void PlayPlaceSound(void* sounds, s32 betterThan) { //12 - place
    mkwroE_playPlace(sounds, betterThan < 0 ? 0 : betterThan);
}
kmCall(0x80716758, PlayPlaceSound);

static ThisFunc actorsInit;
static void InitActors(Ptr actors) {
    actorsInit(actors);
    for(u32 i = INLINE_RACERS; i < capacity; ++i) memset(Extra(actors, CHAR_ACTORS, i, 0x3F58), 0xFF, arrayClasses[CHAR_ACTORS].window);
    for(u32 i = INLINE_RACERS; i < capacity; ++i) U32(Extra(actors, CHAR_ACTORS, i, 0x3FEC), 0) = 0;
}
static ThisFunc actorsReset;
static void ResetActors(Ptr actors) {
    for(u32 i = INLINE_RACERS; i < capacity; ++i) U32(Extra(actors, CHAR_ACTORS, i, 0x3FEC), 0) = 0;
    actorsReset(actors);
}
static ThisFunc actorsClear;
static void ClearActors(Ptr actors) {
    for(u32 i = INLINE_RACERS; i < capacity; ++i) U32(Extra(actors, CHAR_ACTORS, i, 0x3FEC), 0) = 0;
    actorsClear(actors);
}

//--------------------------------------------------------------------------------------------------------------- past 24 (Dolphin only)
//With the kart files, lights and memory of a race up to 24 racers fit. From the 25th on they share the kart file of the CPU they
//are a copy of and the lights of an earlier racer, and what the race's MEM1 heap has no room for goes into the scene's other heaps
static const u32 FULL_RACERS = 24, HOLDER_SIZE = 0x1C;
static const u16 STRAY_GROUP = 0x4D;
static u8 ownHolders[MAX_ENGINE_RACERS][HOLDER_SIZE];
static bool isSharing[MAX_ENGINE_RACERS];
static Ptr scene = nullptr;

static void StopSharing(u32 id) {
    if(!isSharing[id]) return;
    isSharing[id] = false;
    memcpy(Extra(instances[ARCHIVE_MGR], ARCHIVE_MGR, id, 8), ownHolders[id], HOLDER_SIZE);
}

typedef void* (*LoadKartFunc)(Ptr, u32, u32, u32, u32, u32, void*, void*);
static LoadKartFunc loadKart;
static void* LoadKart(Ptr mgr, u32 id, u32 kart, u32 character, u32 color, u32 type, void* heap, void* archiveHeap) {
    if(id < FULL_RACERS || id >= capacity) return loadKart(mgr, id, kart, character, color, type, heap, archiveHeap);
    StopSharing(id);
    Ptr holder = Extra(mgr, ARCHIVE_MGR, id, 8);
    memcpy(ownHolders[id], holder, HOLDER_SIZE);
    memcpy(holder, mgr + 8 + likeWhom[id] * HOLDER_SIZE, HOLDER_SIZE);
    isSharing[id] = true;
    return holder;
}

static void* karts24Lights[FULL_RACERS][2];
static void* GetKartLight(u32 id, u32 which) {
    if(id >= FULL_RACERS) return karts24Lights[INLINE_RACERS + id % (FULL_RACERS - INLINE_RACERS)][which];
    return karts24Lights[id][which] = mkwroE_acquireLight();
}
static void* GetKartLight1() {
    register Ptr kart;
    asm(mr kart, r28;);
    return GetKartLight(U8(PTR(kart, 0x14), 0x10), 0);
}
kmCall(0x8058e274, GetKartLight1);
static void* GetKartLight2() {
    register Ptr kart;
    asm(mr kart, r28;);
    return GetKartLight(U8(PTR(kart, 0x14), 0x10), 1);
}
kmCall(0x8058e27c, GetKartLight2);

static ThisFunc sceneEnter;
static void SceneEnter(Ptr self) {
    for(u32 i = FULL_RACERS; i < capacity; ++i) StopSharing(i);
    scene = self;
    for(u32 offset = 0xC88; offset <= 0xC90; offset += 4) U32(self, offset) = 0; //until it has made its heaps
    sceneEnter(self);
}

//The scene's heaps for objects: in MEM1, in MEM2, and for debugging (hardly used)
static Ptr GetSceneHeap(u32 i) {
    if(scene == nullptr) return nullptr;
    Ptr heap = PTR(scene, 0xC88 + i * 4);
    if(heap != nullptr) heap = PTR(heap, 0x10);
    return heap;
}

typedef void* (*ExpAllocFunc)(Ptr, u32, s32);
static ExpAllocFunc expAlloc;
static void* ExpAlloc(Ptr heap, u32 size, s32 alignment) {
    void* block = expAlloc(heap, size, alignment);
    if(block != nullptr || RacerCount() <= FULL_RACERS) return block;
    u32 i = 0;
    while(i < 2 && GetSceneHeap(i) != heap) ++i;
    for(++i; i < 3 && block == nullptr; ++i) {
        Ptr other = GetSceneHeap(i);
        if(other == nullptr) continue;
        const u16 group = U16(other, 0x4C);
        U16(other, 0x4C) = STRAY_GROUP; //the blocks keep it
        block = expAlloc(other, size, alignment);
        U16(other, 0x4C) = group;
    }
    return block;
}

typedef void (*ExpFreeFunc)(Ptr, Ptr);
static ExpFreeFunc expFree;
static void ExpFree(Ptr heap, Ptr block) {
    if(block != nullptr && (block < PTR(heap, 0x18) || block >= PTR(heap, 0x1C))) for(u32 i = 0; i < 3; ++i) {
        Ptr other = GetSceneHeap(i);
        if(other != nullptr && block >= PTR(other, 0x18) && block < PTR(other, 0x1C)) {
            heap = other;
            break;
        }
    }
    expFree(heap, block);
}

static ThisFunc expFreeAll;
static void ExpFreeAll(Ptr heap) { //the scene starts over: with its MEM1 heap go the blocks that did not fit into it
    if(scene != nullptr && heap == PTR(scene, 0xC88)) for(u32 i = 1; i < 3; ++i) {
        Ptr other = GetSceneHeap(i);
        if(other == nullptr) continue;
        for(Ptr block = PTR(other, 0x44); block != nullptr;) {
            Ptr next = PTR(block, 0xC);
            if((U16(block, 2) & 0xFF) == STRAY_GROUP) expFree(other, block + 0x10);
            block = next;
        }
    }
    expFreeAll(heap);
}

//--------------------------------------------------------------------------------------------------------------- results
struct TotalEntry {
    s32 total;
    s32 points;
    u8 id;
};
typedef void (*TotalRowsFunc)(Pages::GPVSLeaderboardTotal*);
static TotalRowsFunc totalRows;
static void FillTotalRows(Pages::GPVSLeaderboardTotal* page) { //the best 12 of all racers
    const u32 count = RacerCount();
    if(count <= INLINE_RACERS) {
        totalRows(page);
        return;
    }
    Racedata* racedata = Racedata::sInstance;
    static TotalEntry entries[MAX_ENGINE_RACERS];
    for(u32 i = 0; i < count; ++i) {
        TotalEntry entry;
        entry.id = i;
        entry.total = GetRacer(racedata->menusScenario, i).score;
        entry.points = entry.total - GetRacer(racedata->racesScenario, i).previousScore;
        u32 k = i;
        for(; k > 0 && mkwroE_compareTotals(&entries[k - 1], &entry) > 0; --k) entries[k] = entries[k - 1];
        entries[k] = entry;
    }
    CtrlRaceResult** rows = reinterpret_cast<CtrlRaceResult**>(U32(page, 0x1A0));
    for(u32 i = 0; i < count; ++i) {
        GetRacer(racedata->menusScenario, entries[i].id).unknown_0xe0 = i + 1;
        if(i >= INLINE_RACERS) continue;
        CtrlRaceResult* row = rows[i];
        row->Fill(i + 1, entries[i].id);
        row->FillScore(entries[i].total, 0x521);
        mkwroE_animateRow(row, "get_point");
        row->FillName(entries[i].id);
    }
}

//--------------------------------------------------------------------------------------------------------------- start
static bool AreSitesRight() {
    for(u32 i = 0; i < siteCount; ++i) {
        const Site& site = sites[i];
        const u32 instruction = *site.address;
        bool isRight;
        if(site.type == 0) isRight = (instruction & 0xFC00FFFF) == 0x1C0000F0;
        else {
            const u32 stride = site.isStep ? GetStep(instruction) : GetScale(instruction);
            isRight = stride != 0 && (site.isStep || arrayClasses[site.type].window % stride == 0);
        }
        if(!isRight) {
            OS::Report("[Racers] %p is not what it should be (%08x): 12 racers\n", site.address, instruction);
            return false;
        }
    }
    u32* counts[7] = { mkwroE_count1, mkwroE_count2, mkwroE_count3, mkwroE_count4, mkwroE_count5, mkwroE_count6, mkwroE_count7 };
    for(int i = 0; i < 7; ++i) if(*counts[i] >> 26 != 34) {
        OS::Report("[Racers] %p is not a count (%08x): 12 racers\n", counts[i], *counts[i]);
        return false;
    }
    return mkwroE_visitedMask[0] == 0x7C982378 && mkwroE_unrolled1[0] == 0x408100EC && mkwroE_unrolled2[0] == 0x408100EC;
}

#define HOOK(original, address, function) *reinterpret_cast<const void**>(&original) = Hook(address, reinterpret_cast<const void*>(&function))
static void Start() {
    if(capacity != 0) return;
    capacity = INLINE_RACERS;
    const u32 wanted = GetMaxRacers();
    if(!AreSitesRight()) return;
    effectSlots = new u8[(wanted + 2) * 4];
    effectLists = new u8[(wanted + 2) * LISTS_PER_GROUP * EFFECT_LIST];
    if(effectSlots == nullptr || effectLists == nullptr) return;
    memset(effectSlots, 0, (wanted + 2) * 4);
    capacity = wanted;

    for(u32 i = 0; i < siteCount; ++i) {
        const Site& site = sites[i];
        if(site.type == 0) PatchSlot(site.address);
        else if(site.isStep) PatchStep(site.address, site.type, site.origin);
        else PatchScale(site.address, arrayClasses[site.type]);
    }
    PatchCountClamp(mkwroE_count1);
    PatchCountClamp(mkwroE_count2);
    PatchCountClamp(mkwroE_count3);
    PatchCountClamp(mkwroE_count4);
    PatchCountClamp(mkwroE_count5);
    PatchCountClamp(mkwroE_count6);
    PatchCountClamp(mkwroE_count7);
    Patch(mkwroE_visitedMask, 0x5498073E);  //clrlwi r24, r4, 28: checkpoints have 16 bits for who has visited them
    Patch(mkwroE_unrolled1, 0x480000EC);    //always the loop that goes one by one
    Patch(mkwroE_unrolled2, 0x480000EC);

    HOOK(copyScenario, mkwroE_copyScenario, CopyScenario);
    HOOK(playerCounts, mkwroE_playerCounts, ComputePlayerCounts);
    HOOK(scenarioInit, mkwroE_scenarioInit, ScenarioInit);
    HOOK(initRace, mkwroE_initRace, InitRace);
    HOOK(updatePoints, mkwroE_updatePoints, UpdatePoints);
    HOOK(initAwards, mkwroE_initAwards, InitAwards);
    HOOK(rankCPUs, mkwroE_rankCPUs, RankCPUs);
    HOOK(rankHumans, mkwroE_rankHumans, RankHumans);
    HOOK(rankParams, mkwroE_rankParams, GetRankParams);
    HOOK(linkKarts, mkwroE_linkKarts, LinkKarts);
    HOOK(driverUpdate, mkwroE_driverUpdate, DriverUpdate);
    HOOK(driverDtor, mkwroE_driverDtor, DriverDtor);
    HOOK(finishType, mkwroE_finishType, GetFinishType);
    HOOK(trackPositions, mkwroE_positions, TrackPositions);
    HOOK(itemRemap, mkwroE_itemRemap, RemapItems);
    HOOK(roulette, mkwroE_roulette, GetRouletteItem);
    HOOK(effectsInit, mkwroE_effectsInit, InitEffects);
    HOOK(soundSort, mkwroE_soundSort, SortSounds);
    HOOK(startPos, mkwroE_startPos, GetStartPosition);
    HOOK(introCamera, mkwroE_introCamera, SetIntroCamera);
    HOOK(respawnPos, mkwroE_respawnPos, GetRespawnPosition);
    HOOK(applyBlooper, mkwroE_applyBlooper, ApplyBlooper);
    HOOK(actorsInit, mkwroE_actorsInit, InitActors);
    HOOK(actorsReset, mkwroE_actorsReset, ResetActors);
    HOOK(actorsClear, mkwroE_actorsClear, ClearActors);
    HOOK(totalRows, mkwroE_totalRows, FillTotalRows);
    if(capacity > FULL_RACERS) {
        HOOK(sceneEnter, mkwroE_sceneEnter, SceneEnter);
        HOOK(loadKart, mkwroE_loadKart, LoadKart);
        HOOK(expAlloc, mkwroE_expAlloc, ExpAlloc);
        HOOK(expFree, mkwroE_expFree, ExpFree);
        HOOK(expFreeAll, mkwroE_expFreeAll, ExpFreeAll);
    }

    OS::DCStoreRange(codeStart, (code - codeStart) * 4);
    OS::ICInvalidateRange(codeStart, (code - codeStart) * 4);
    OS::Report("[Racers] up to %d racers, %d words of code\n", capacity, code - codeStart);
}
#undef HOOK

u32 GetCapacity() { return capacity == 0 ? INLINE_RACERS : capacity; }

//--------------------------------------------------------------------------------------------------------------- the longer objects
static Ptr Allocate(u32 size, u32 extraSize) {
    Ptr object = reinterpret_cast<Ptr>(operator new(size + extraSize));
    if(object != nullptr) memset(object + size, 0, extraSize);
    return object;
}

static void* AllocateRacedata(u32 size) {
    Start();
    if(capacity <= INLINE_RACERS || size != RACEDATA_SIZE) {
        if(size != RACEDATA_SIZE) capacity = INLINE_RACERS;
        return operator new(size);
    }
    return Allocate(size, 0x1808 + SLOT_OFFSET + capacity * SLOT_STRIDE - size);
}
kmCall(0x8052fe7c, AllocateRacedata);

static void* AllocateManager(ArrayClassId id, u32 size) {
    Start();
    Ptr object = Allocate(size, (capacity - INLINE_RACERS) * arrayClasses[id].window);
    instances[id] = object;
    if(object == nullptr) return object;
    for(u32 i = INLINE_RACERS; i < capacity; ++i) {
        if(id == INPUT_MGR) mkwroE_controllerCtor(Extra(object, id, i, 0x3B4));
        else if(id == ARCHIVE_MGR) {
            mkwroE_archivesCtor(Extra(object, id, i, 8));
            mkwroE_archivesCtor(Extra(object, id, i, 0x158));
        }
        else if(id == DRIVER_MGR) U32(Extra(object, id, i, 0x178), 0) = 4;
    }
    return object;
}
#define ALLOCATE(address, id) static void* Allocate_##id(u32 size) { return AllocateManager(id, size); } kmCall(address, Allocate_##id);
ALLOCATE(0x80738e70, AI_MGR)
ALLOCATE(0x80739014, AI_RANK)
ALLOCATE(0x8073902c, AI_SUB88)
ALLOCATE(0x80739044, AI_LINKS)
ALLOCATE(0x8052315c, INPUT_MGR)
ALLOCATE(0x80799158, ITEM_MGR)
ALLOCATE(0x807a8f20, GESSO_MGR)
ALLOCATE(0x8078ca08, DRIVER_MGR)
ALLOCATE(0x8053fc6c, ARCHIVE_MGR)
ALLOCATE(0x80867cdc, CHAR_ACTORS)
#undef ALLOCATE

}//namespace Racers
}//namespace Pulsar
