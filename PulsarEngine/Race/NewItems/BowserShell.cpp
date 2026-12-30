#include <kamek.hpp>
#include <Race/Racers/Engine.hpp>
#include <MarioKartWii/Archive/ArchiveMgr.hpp>
#include <MarioKartWii/Item/ItemManager.hpp>
#include <MarioKartWii/Item/ItemPlayer.hpp>
#include <MarioKartWii/Item/Obj/ItemObj.hpp>
#include <MarioKartWii/3D/Model/ModelDirector.hpp>
#include <PulsarSystem.hpp>
#include <IO/IO.hpp>
#include <Race/NewItems/ItemTables.hpp>

//Bowser's Shell look: for now it is thrown as a green shell object, so every green shell object also loads
//the Bowser's Shell model (koura_koopa.brres, in CommonAssets.szs) and swaps to it when the shell came from a
//Bowser's Shell. The object keeps its green ModelDirector (the game's scene, clipping and draw code all go
//through it); only the 3D models inside it (ResMdl + ScnMdlEx) are exchanged with the second director's,
//just before the object is shown, while both are out of the scene.
//Bowser's Shell objects also get a bigger hitbox against karts (BOWSER_RADIUS_SCALE).

//ClipInfoMgr's members are private in the headers; this is its layout (ClipInfoMgr.hpp)
struct RawClipInfoMgr {
    u8 disposer[0x10];
    u8* clipInfoArray; //0x10, ClipInfo is 0x24 bytes
    u32 maxClipInfoCount; //0x14
    u32 clipInfoCount; //0x18
};
//ClipInfoMgr::CreateInstance (8078746c). Its result is kept from the race scene's own call instead of reading
//sInstance (809c2ef8), an address the American region table doesn't cover.
extern "C" RawClipInfoMgr* mkwroCreateClipInfoMgr();
static RawClipInfoMgr* clipInfoMgr = nullptr;
static RawClipInfoMgr* CreateClipInfoMgr() {
    clipInfoMgr = mkwroCreateClipInfoMgr();
    return clipInfoMgr;
}
kmCall(0x8055443c, CreateClipInfoMgr);

namespace Pulsar {
namespace NewItems {

enum { MAX_SHELLS = 48, CLIP_INFO_SIZE = 0x24, MAX_GREEN_IDX = 256 };
static const float BOWSER_RADIUS_SCALE = 4.0f; //the model is 4x a green shell too (koura_koopa.brres)
static const char bowserMdl[] = "koura_koopa";
static const char bowserBrres[] = "koura_koopa.brres";

struct ShellModels {
    Item::Obj* obj;
    ModelDirector* green;
    ModelDirector* bowser; //only ever holds whichever models the object isn't using
    bool swapped; //green director currently holds the Bowser's Shell models
};
static ShellModels shells[MAX_SHELLS];
static u32 shellCount = 0;
static s32 hasModel = -1; //-1 unknown this race
static ItemId lastItem[Racers::MAX_ENGINE_RACERS];
static const Item::PlayerObj* usingPlayerObj = nullptr; //set while PlayerObj::UseItem runs
//Hitbox multiplier per green shell object, indexed by Obj::idx; read by the kart collision stubs below
float bowserRadiusScale[MAX_GREEN_IDX];

#ifdef BOWSER_TEST
//Test builds write what happened to BowserDebug.txt in the mod folder
static struct {
    u32 loadCalls, noModel, noRoom, loaded, spawns, bowserSpawns;
    bool summaryDone;
} dbg;
alignas(0x20) static char dbgText[0x1000];
static u32 dbgLen = 0;
//Room left in dbgText, keeping a margin; the caller snprintf's there and then calls DebugAdvance
static u32 DebugRoom() { return dbgLen < sizeof(dbgText) - 0x100 ? sizeof(dbgText) - 0x100 - dbgLen : 0; }
static void DebugAdvance(int n) { if(n > 0) dbgLen += n; if(dbgLen > sizeof(dbgText) - 0x100) dbgLen = sizeof(dbgText) - 0x100; }
static void DebugWrite() {
    IO* io = IO::sInstance;
    const System* system = System::sInstance;
    if(io == nullptr || system == nullptr) return;
    char path[IOS::ipcMaxPath];
    snprintf(path, IOS::ipcMaxPath, "%s/BowserDebug.txt", system->GetModFolder());
    if(io->CreateAndOpen(path, FILE_MODE_READ_WRITE)) {
        io->Overwrite((dbgLen + 0x1F) & ~0x1F, dbgText);
        io->Close();
    }
}
#endif

void ResetBowserShell() {
    shellCount = 0;
    hasModel = -1;
    usingPlayerObj = nullptr;
    for(int i = 0; i < Racers::MAX_ENGINE_RACERS; ++i) lastItem[i] = ITEM_NONE;
    for(int i = 0; i < MAX_GREEN_IDX; ++i) bowserRadiusScale[i] = 1.0f;
#ifdef BOWSER_TEST
    memset(&dbg, 0, sizeof(dbg));
    memset(dbgText, 0, sizeof(dbgText));
    dbgLen = 0;
    DebugAdvance(snprintf(dbgText, DebugRoom(), "Bowser's Shell debug (new race)\r\n"));
#endif
}

static bool HasBowserModel() {
    if(hasModel < 0) {
        const ArchiveMgr* mgr = ArchiveMgr::sInstance;
        hasModel = mgr != nullptr && mgr->GetFile(ARCHIVE_HOLDER_COMMON, bowserBrres, nullptr) != nullptr;
    }
    return hasModel == 1;
}

//Replaces both LoadGraphicsImplicitBRRESNoFunc calls in ObjKouraGreen::InitSelf
static void LoadGreenShellGraphics(Item::Obj* obj, const char* mdlName, const char* shadowSrc, Item::Obj::AnmParam* anmParam,
    g3d::ScnMdl::BufferOption option, u32 directorBitfield) {
    obj->LoadGraphicsImplicitBRRESNoFunc(mdlName, shadowSrc, anmParam, option, directorBitfield);
#ifdef BOWSER_TEST
    ++dbg.loadCalls;
#endif
    RawClipInfoMgr* clipMgr = clipInfoMgr;
    if(shellCount >= MAX_SHELLS || obj->modelDirector == nullptr || clipMgr == nullptr) return;
    if(!HasBowserModel()) {
#ifdef BOWSER_TEST
        ++dbg.noModel;
#endif
        return;
    }
    if(clipMgr->clipInfoCount + 2 >= clipMgr->maxClipInfoCount) { //loading always inserts a ClipInfo; keep one spare
#ifdef BOWSER_TEST
        ++dbg.noRoom;
#endif
        return;
    }

    ModelDirector* const green = obj->modelDirector;
    ClipInfo* const greenClip = obj->clipInfo;
    ShadowModelDirector* const shadow = obj->shadowMdlDirector;

    obj->LoadGraphicsImplicitBRRESNoFunc(bowserMdl, nullptr, nullptr, option, directorBitfield);
    ModelDirector* const bowser = obj->modelDirector;

    //The second model keeps the ClipInfo it inserted (it tracks this same object's position). Handing it back
    //made the next object reuse the slot, so the Bowser's Shell model showed or hid by another object's clipping.
    if(bowser != nullptr && bowser != green) {
        bowser->ToggleVisible(false);
        ShellModels& entry = shells[shellCount++];
        entry.obj = obj;
        entry.green = green;
        entry.bowser = bowser;
        entry.swapped = false;
#ifdef BOWSER_TEST
        ++dbg.loaded;
#endif
    }
    obj->modelDirector = green;
    obj->clipInfo = greenClip;
    obj->shadowMdlDirector = shadow;
}
kmCall(0x807aeff0, LoadGreenShellGraphics); //team races
kmCall(0x807af01c, LoadGreenShellGraphics);

//PlayerObj::UseItem stores the used item's ID in PlayerObj::itemId and then spawns its object. Both callers
//(local 0x80797f94, remote 0x80795764) go through here so a spawn can tell which use it belongs to.
static void UseItemWrapper(Item::PlayerObj* playerObj, bool isRemote) {
    usingPlayerObj = playerObj;
    playerObj->UseItem(isRemote);
    usingPlayerObj = nullptr;
}
kmCall(0x80797f94, UseItemWrapper);
kmCall(0x80795764, UseItemWrapper);

static bool CameFromBowserShell(const Item::Obj* obj) {
    const Item::Manager* mgr = Item::Manager::sInstance;
    const u8 playerId = obj->playerUsedItemId;
    if(mgr == nullptr || playerId >= mgr->playerCount || playerId >= Racers::MAX_ENGINE_RACERS) return false;
    const Item::Player& player = mgr->players[playerId];
    //Spawned by this player's item use: the used item is in PlayerObj::itemId
    if(usingPlayerObj == &player.playerObj) return player.playerObj.itemId == BOWSER_SHELL;
    return false; //anything else (item boxes dropping items, Item Rain, ...) is a plain green shell
}

//A director remembers the draw/calc options it last gave its models (clipping, draw on/off) and only sets them
//again when its answer changes. Models moving to another director must therefore arrive with the options the
//outgoing ones had, or they stay hidden until the shell goes off screen and back. This exchanges them.
static void SwapScnOptions(EGG::ScnMdlEx* a, EGG::ScnMdlEx* b) {
    if(a == nullptr || b == nullptr || a->scnObj == nullptr || b->scnObj == nullptr) return;
    for(u32 opt = g3d::ScnObj::OPTID_DISABLE_GATHER_DRAW_SCNOBJ; opt <= g3d::ScnObj::OPTID_ENABLE_CULLING; ++opt) {
        u32 va, vb;
        if(!a->scnObj->GetScnObjOption(opt, &va) || !b->scnObj->GetScnObjOption(opt, &vb)) continue;
        a->scnObj->SetScnObjOption(opt, vb);
        b->scnObj->SetScnObjOption(opt, va);
    }
}

//Exchanges the 3D models of two directors. Both must be out of the scene (ToggleVisible(false)).
static void SwapModels(ModelDirector* a, ModelDirector* b) {
    for(int i = 0; i < 2; ++i) if(a->scnMdlEx[i] != b->scnMdlEx[i]) SwapScnOptions(a->scnMdlEx[i], b->scnMdlEx[i]);
    const g3d::ResMdl rawMdl = a->rawMdl; a->rawMdl = b->rawMdl; b->rawMdl = rawMdl;
    EGG::ScnMdlEx* cur = a->curScnMdlEx; a->curScnMdlEx = b->curScnMdlEx; b->curScnMdlEx = cur;
    for(int i = 0; i < 2; ++i) {
        EGG::ScnMdlEx* ex = a->scnMdlEx[i]; a->scnMdlEx[i] = b->scnMdlEx[i]; b->scnMdlEx[i] = ex;
    }
}

//Replaces the base SpawnModel call in ObjKouraGreen::SpawnModel
static void GreenShellSpawnModel(Item::Obj* obj) {
    const bool isBowser = CameFromBowserShell(obj);
    if(obj->idx < MAX_GREEN_IDX) bowserRadiusScale[obj->idx] = isBowser ? BOWSER_RADIUS_SCALE : 1.0f;
    bool found = false;
    bool changed = false;
    ModelDirector* green = nullptr;
    for(int i = 0; i < shellCount; ++i) {
        ShellModels& entry = shells[i];
        if(entry.obj != obj) continue;
        found = true;
        green = entry.green;
        if(obj->modelDirector != green) break; //something else replaced it; leave it alone
        if(entry.swapped != isBowser) {
            green->ToggleVisible(false);
            entry.bowser->ToggleVisible(false);
            SwapModels(green, entry.bowser);
            entry.swapped = isBowser;
            changed = true;
        }
        break;
    }
    obj->Item::Obj::SpawnModel();
#ifdef BOWSER_TEST
    ++dbg.spawns;
    if(isBowser) ++dbg.bowserSpawns;
    if(dbg.spawns <= 20) {
        const Item::Manager* mgr = Item::Manager::sInstance;
        const u8 p = obj->playerUsedItemId;
        const bool valid = mgr != nullptr && p < mgr->playerCount && p < Racers::MAX_ENGINE_RACERS;
        u32 optBits = 0; //bit n = ScnObj option n (1 gather off, 2-5 calc off, 6/7 draw off, 9 culling)
        const ModelDirector* d = obj->modelDirector;
        if(d != nullptr && d->scnMdlEx[0] != nullptr && d->scnMdlEx[0]->scnObj != nullptr) {
            for(u32 opt = 1; opt <= 9; ++opt) {
                u32 v = 0;
                if(d->scnMdlEx[0]->scnObj->GetScnObjOption(opt, &v) && v != 0) optBits |= 1 << opt;
            }
        }
        if(DebugRoom()) DebugAdvance(snprintf(&dbgText[dbgLen], DebugRoom(), "spawn #%u obj idx %u player %u: using=%d playerObj.itemId=%d inventory=%d -> %s, model entry %s, swap needed %d, director bits %08x, model options %03x\r\n",
            dbg.spawns, obj->idx, p, usingPlayerObj != nullptr, valid ? mgr->players[p].playerObj.itemId : -1,
            valid ? mgr->players[p].inventory.currentItemId : -1,
            isBowser ? "BOWSER" : "green", found ? "found" : "MISSING", changed, obj->modelDirector ? obj->modelDirector->bitfield : 0, optBits));
        DebugWrite();
    }
#endif
}
kmCall(0x807af114, GreenShellSpawnModel);

//Item::Obj::CheckKartCollision compares the kart's distance with (kart radius + obj radius at 0xb8).
//Its three "lfs f0, 0xb8(r29)" (r29 = obj) are replaced with this, which scales Bowser's Shell objects.
//Free here: r0, r12, f13, cr0.
asmFunc BowserKartRadius() {
    ASM(
        nofralloc;
        lfs f0, 0xb8(r29);
        lwz r0, 0x4(r29);       //itemObjId
        cmpwi r0, 0;            //OBJ_GREEN_SHELL
        bnelr;
        lhz r0, 0x8(r29);       //idx
        cmplwi r0, 256;         //MAX_GREEN_IDX
        bgelr;
        lis r12, bowserRadiusScale@ha;
        addi r12, r12, bowserRadiusScale@l;
        slwi r0, r0, 2;
        lfsx f13, r12, r0;
        fmuls f0, f0, f13;
        blr;
    )
}
kmCall(0x807a1584, BowserKartRadius);
kmCall(0x807a15dc, BowserKartRadius);
kmCall(0x807a1644, BowserKartRadius);

static void RememberItems() {
    const Item::Manager* mgr = Item::Manager::sInstance;
    if(mgr == nullptr) return;
    for(int i = 0; i < mgr->playerCount && i < Racers::MAX_ENGINE_RACERS; ++i) lastItem[i] = mgr->players[i].inventory.currentItemId;
#ifdef BOWSER_TEST
    if(dbg.loadCalls != 0 && !dbg.summaryDone) { //once per race, after the objects are set up
        dbg.summaryDone = true;
        const RawClipInfoMgr* clipMgr = clipInfoMgr;
        if(DebugRoom()) DebugAdvance(snprintf(&dbgText[dbgLen], DebugRoom(), "green shell objects: %u, model file found: %d, no model: %u, no ClipInfo room: %u, Bowser models loaded: %u, ClipInfo %u/%u\r\n",
            dbg.loadCalls, hasModel, dbg.noModel, dbg.noRoom, dbg.loaded,
            clipMgr ? clipMgr->clipInfoCount : 0, clipMgr ? clipMgr->maxClipInfoCount : 0));
        DebugWrite();
    }
#endif
}
static RaceFrameHook BowserShellItems(RememberItems);

}//namespace NewItems
}//namespace Pulsar
