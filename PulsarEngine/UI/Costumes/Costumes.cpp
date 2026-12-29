#include <kamek.hpp>
#include <PulsarSystem.hpp>
#include <MarioKartWii/Archive/ArchiveMgr.hpp>
#include <MarioKartWii/Race/RaceData.hpp>
#include <MarioKartWii/RKNet/RKNetController.hpp>
#include <MarioKartWii/3D/Model/Menu/MenuDriverModel.hpp>
#include <MarioKartWii/3D/Model/Menu/MenuKartModel.hpp>
#include <MarioKartWii/3D/Model/Menu/MenuModelMgr.hpp>
#include <MarioKartWii/3D/Scn/ScnMgr.hpp>
#include <MarioKartWii/Driver/Toadette.hpp>
#include <MarioKartWii/Scene/GameScene.hpp>
#include <MarioKartWii/UI/Page/Menu/MainMenu.hpp>
#include <MarioKartWii/UI/Page/Other/Message.hpp>
#include <MarioKartWii/UI/Section/SectionMgr.hpp>
#include <Gamemodes/FreeRoam/Switches.hpp>
#include <Settings/Settings.hpp>
#include <UI/Costumes/Costumes.hpp>
#include <core/egg/DVD/DvdRipper.hpp>
#include <core/egg/mem/ExpHeap.hpp>
#include <core/rvl/dvd/dvd.hpp>
#include <core/rvl/gx/GX.hpp>
#include <core/rvl/OS/OSBootInfo.hpp>
#include <core/RK/RKSystem.hpp>

/*The character select part (a second model in its own heap, loaded in the background and shown instead of the character's
normal one) is based on Retro Rewind's custom characters: https://github.com/Retro-Rewind-Team/rr-pulsar,
PulsarEngine/Driver/CustomCharacters.cpp, GPL-3.0*/

//Game functions by symbol (GameSource/symbols.txt), never by address: only symbols are ported to the other regions
extern "C" {
ArchivesHolder* mkwroLoadKartArchive(ArchiveMgr* mgr, u8 playerId, KartId kart, CharacterId character, u32 color, u32 type,
    EGG::Heap* decompressedHeap, EGG::Heap* archiveHeap); //80540e3c
ArchivesHolder* mkwroLoadKartArchive2(ArchiveMgr* mgr, u8 playerId, KartId kart, CharacterId character, u32 color, u32 type,
    EGG::Heap* decompressedHeap, EGG::Heap* archiveHeap); //80540f90
}

namespace Pulsar {
namespace Costumes {

enum { CHARACTER_COUNT = 0x18, MAX_COSTUMES = 100, MAX_LOCAL_PLAYERS = 4 };

struct Costume {
    u8 character;
    const char* name; //the folder's name, inside the disc's file table (always in memory)
    bool needsSwitches;
    u32 switches[FreeRoam::SWITCH_WORDS]; //needed P Switches, same bits as in FreeRoam::SwitchSave
};
static Costume costumes[MAX_COSTUMES]; //sorted by character, then name
static u32 costumeCount = 0;
static u8 chosen[MAX_LOCAL_PLAYERS][CHARACTER_COUNT]; //0 = normal look, else index in costumes + 1

//Folder names, in CharacterId order. No dot in Bowser Jr: Windows can't end a folder's name with one
static const char* const characterNames[CHARACTER_COUNT] = {
    "Mario", "Baby Peach", "Waluigi", "Bowser", "Baby Daisy", "Dry Bones", "Baby Mario", "Luigi",
    "Toad", "Donkey Kong", "Yoshi", "Wario", "Baby Luigi", "Toadette", "Koopa Troopa", "Daisy",
    "Peach", "Birdo", "Diddy Kong", "King Boo", "Bowser Jr", "Dry Bowser", "Funky Kong", "Rosalina"
};

/*FINDING THEM: the disc's file table is in memory, so this reads nothing from the disc*/
struct FSTEntry {
    u32 typeAndName; //top byte: 1 = folder, rest: offset in the names
    u32 parentOrOffset;
    u32 nextOrLength; //folder: index of the first entry after its content
    bool IsFolder() const { return (this->typeAndName >> 24) != 0; }
};

static void ReadUnlockFile(Costume& costume) {
    char path[0x100];
    snprintf(path, sizeof(path), "/Costumes/%s/%s/unlock.txt", characterNames[costume.character], costume.name);
    DVD::FileInfo info;
    if(DVD::ConvertPathToEntryNum(path) < 0 || !DVD::Open(path, &info)) return;
    const u32 size = 0x200;
    char* text = nullptr;
    if(info.length > 0) text = EGG::Heap::alloc<char>(size, 0x20, RKSystem::mInstance.EGGSystem);
    if(text != nullptr) {
        const s32 length = info.length < size ? (info.length + 0x1F) & ~0x1F : size;
        if(DVD::ReadPrio(&info, text, length, 0, 2) > 0) {
            text[info.length < size - 1 ? info.length : size - 1] = '\0';
            u32 id = 0;
            for(const char* c = text; ; ++c) {
                if(*c == '#') while(*c != '\0' && *c != '\n') ++c; //comment
                if(*c >= '0' && *c <= '9') {
                    if(id <= FreeRoam::MAX_SWITCH_ID) id = id * 10 + (*c - '0');
                    continue;
                }
                if(id >= 1 && id <= FreeRoam::MAX_SWITCH_ID) {
                    costume.needsSwitches = true;
                    costume.switches[(id - 1) / 32] |= 1 << ((id - 1) % 32);
                }
                id = 0;
                if(*c == '\0') break;
            }
        }
        EGG::Heap::free(text, RKSystem::mInstance.EGGSystem);
    }
    DVD::Close(&info);
}

static void FindCostumes() {
    const FSTEntry* fst = static_cast<const FSTEntry*>(OS::BootInfo::mInstance.FSTLocation);
    if(fst == nullptr) return;
    const char* names = reinterpret_cast<const char*>(&fst[fst[0].nextOrLength]);
    for(u32 character = 0; character < CHARACTER_COUNT; ++character) {
        char path[0x40];
        snprintf(path, sizeof(path), "/Costumes/%s", characterNames[character]);
        const s32 folder = DVD::ConvertPathToEntryNum(path);
        if(folder < 0 || !fst[folder].IsFolder()) continue;
        const u32 first = costumeCount;
        const u32 end = fst[folder].nextOrLength;
        for(u32 i = folder + 1; i < end && costumeCount < MAX_COSTUMES; i = fst[i].IsFolder() ? fst[i].nextOrLength : i + 1) {
            if(!fst[i].IsFolder()) continue;
            const char* name = &names[fst[i].typeAndName & 0xFFFFFF];
            u32 pos = costumeCount++;
            for(; pos > first && strcmp(costumes[pos - 1].name, name) > 0; --pos) costumes[pos] = costumes[pos - 1];
            costumes[pos].character = character;
            costumes[pos].name = name;
        }
    }
    for(u32 i = 0; i < costumeCount; ++i) {
        costumes[i].needsSwitches = false;
        memset(costumes[i].switches, 0, sizeof(costumes[i].switches));
        ReadUnlockFile(costumes[i]);
    }
}
static BootHook FindCostumesAtBoot(FindCostumes, 5);

/*UNLOCKING. Unlocked costumes are saved by name, so adding or removing other ones changes nothing*/
static bool isAnnounced[MAX_COSTUMES]; //queued for the main menu
static u32 announcementCount = 0;
static bool isLaunchStarAnnounced = false; //same: the Launch Star is there, after the costumes

static u16 GetHash(const Costume& costume) {
    u32 hash = 5381;
    for(const char* c = characterNames[costume.character]; *c != '\0'; ++c) hash = hash * 33 + static_cast<u8>(*c);
    hash = hash * 33 + '/';
    for(const char* c = costume.name; *c != '\0'; ++c) hash = hash * 33 + static_cast<u8>(*c);
    const u16 ret = static_cast<u16>(hash ^ (hash >> 16));
    return ret == 0 || ret == FreeRoam::LAUNCH_STAR_SEEN ? 1 : ret; //0 = free slot
}

static bool IsSavedAsUnlocked(const Costume& costume) {
    const FreeRoam::SwitchSave& save = FreeRoam::GetSwitchSave();
    const u16 hash = GetHash(costume);
    for(u32 i = 0; i < FreeRoam::MAX_UNLOCKED; ++i) if(save.unlockedCostumes[i] == hash) return true;
    return false;
}

static bool AreSwitchesPressed(const Costume& costume) {
    const FreeRoam::SwitchSave& save = FreeRoam::GetSwitchSave();
    for(u32 i = 0; i < FreeRoam::SWITCH_WORDS; ++i) if((costume.switches[i] & ~save.pressed[i]) != 0) return false;
    return true;
}

static bool IsUnlocked(const Costume& costume) {
    return !costume.needsSwitches || AreSwitchesPressed(costume) || IsSavedAsUnlocked(costume);
}

//One of the saved slots says that the main menu knows about the Launch Star. It is freed when the star is gone (switches reset, or
//a new one added), so that the next time is announced again
static bool CheckLaunchStar(FreeRoam::SwitchSave& save) {
    const bool isThere = FreeRoam::HasLaunchStar();
    s32 freeSlot = -1;
    for(u32 slot = 0; slot < FreeRoam::MAX_UNLOCKED; ++slot) {
        if(save.unlockedCostumes[slot] == FreeRoam::LAUNCH_STAR_SEEN) {
            if(isThere) return false;
            save.unlockedCostumes[slot] = 0;
            if(isLaunchStarAnnounced) --announcementCount;
            isLaunchStarAnnounced = false;
            return true;
        }
        if(save.unlockedCostumes[slot] == 0 && freeSlot < 0) freeSlot = slot;
    }
    if(!isThere || freeSlot < 0) return false;
    save.unlockedCostumes[freeSlot] = FreeRoam::LAUNCH_STAR_SEEN;
    isLaunchStarAnnounced = true;
    ++announcementCount;
    return true;
}

void CheckUnlocks() {
    FreeRoam::SwitchSave& save = FreeRoam::GetSwitchSave();
    bool hasNew = false;
    for(u32 i = 0; i < costumeCount; ++i) {
        const Costume& cur = costumes[i];
        if(!cur.needsSwitches || !AreSwitchesPressed(cur) || IsSavedAsUnlocked(cur)) continue;
        for(u32 slot = 0; slot < FreeRoam::MAX_UNLOCKED; ++slot) {
            if(save.unlockedCostumes[slot] != 0) continue;
            save.unlockedCostumes[slot] = GetHash(cur);
            hasNew = true;
            isAnnounced[i] = true;
            ++announcementCount;
            break;
        }
    }
    if(CheckLaunchStar(save)) hasNew = true;
    if(hasNew) Settings::Mgr::SaveSwitches();
}

bool HasAnnouncement() { return announcementCount != 0; }

//Pages::MainMenu::AfterControlUpdate, an empty function: one message per costume, the next one once the last is closed
static void AnnounceUnlocks(Pages::MainMenu* page) {
    enum { BMG_COSTUME_UNLOCKED = 0x2929, BMG_MOUNTAINS_OPEN = 0x2958 };
    if(announcementCount == 0 || page->currentState != STATE_ACTIVE) return;
    Pages::MessageBoxTransparent* box = SectionMgr::sInstance->curSection->Get<Pages::MessageBoxTransparent>();
    if(box == nullptr) return; //the next main menu has it: ExpSection::CreatePulPages
    if(SectionMgr::sInstance->curSection->GetTopLayerPage() != page) return; //one at a time: the box twice on top of the menu blocks it for good
    for(u32 i = 0; i < costumeCount; ++i) {
        if(!isAnnounced[i]) continue;
        isAnnounced[i] = false;
        --announcementCount;
        static wchar_t name[0x40]; //the box reads it later
        const char* source = costumes[i].name;
        u32 length = 0;
        for(; source[length] != '\0' && length < 0x3F; ++length) name[length] = static_cast<u8>(source[length]);
        name[length] = 0;
        Text::Info info;
        info.strings[0] = name;
        box->Reset();
        box->SetMessageWindowText(BMG_COSTUME_UNLOCKED, &info);
        page->PlaySound(SOUND_ID_UNLOCKED, -1);
        page->AddPageLayer(PAGE_MESSAGE_BOX_TRANSPARENT, 0);
        return;
    }
    if(!isLaunchStarAnnounced) return;
    isLaunchStarAnnounced = false;
    --announcementCount;
    box->Reset();
    box->SetMessageWindowText(BMG_MOUNTAINS_OPEN);
    page->PlaySound(SOUND_ID_UNLOCKED, -1);
    page->AddPageLayer(PAGE_MESSAGE_BOX_TRANSPARENT, 0);
}
kmBranch(0x80851108, AnnounceUnlocks);

//Offline only: other players don't have the costume choice, and online menus are untested
static bool IsAllowed() {
    const RKNet::Controller* net = RKNet::Controller::sInstance;
    return net == nullptr || net->connectionState == RKNet::CONNECTIONSTATE_SHUTDOWN;
}

//0 = normal look, else index in costumes + 1
static u32 GetCostume(u32 hudSlotId, CharacterId character) {
    if(hudSlotId >= MAX_LOCAL_PLAYERS || static_cast<u32>(character) >= CHARACTER_COUNT || !IsAllowed()) return 0;
    return chosen[hudSlotId][character];
}

bool Toggle(u8 hudSlotId, CharacterId character) {
    if(hudSlotId >= MAX_LOCAL_PLAYERS || static_cast<u32>(character) >= CHARACTER_COUNT || !IsAllowed()) return false;
    const MenuModelMgr* menuModels = MenuModelMgr::sInstance;
    if(menuModels != nullptr && menuModels->driverModels != nullptr) {
        const MenuDriverModel* shown = menuModels->driverModels->players[hudSlotId].playerModel;
        if(shown != nullptr && shown->state != MenuDriverModel::MENUDRIVERMODEL_STATE_IDLE) return false; //already picked
    }
    const u32 cur = chosen[hudSlotId][character];
    u32 next = 0;
    for(u32 i = cur; i < costumeCount && next == 0; ++i) {
        if(costumes[i].character == character && IsUnlocked(costumes[i])) next = i + 1;
    }
    chosen[hudSlotId][character] = next;
    return next != cur;
}

/*RACE AND VEHICLE SELECT: normalPath is the archive the game wants, without extension. If the costume's folder has a file of
that name, path becomes that one. The game copies the path in a 0x40 buffer: a too long costume name counts as missing*/
static bool SetCostumePath(char* path, u32 size, u32 costume, const char* normalPath) {
    if(costume == 0) return false;
    const char* file = normalPath;
    for(const char* c = normalPath; *c != '\0'; ++c) if(*c == '/') file = c + 1;
    char full[0x100];
    const Costume& cur = costumes[costume - 1];
    const u32 length = snprintf(full, sizeof(full), "/Costumes/%s/%s/%s.szs", characterNames[cur.character], cur.name, file) - 5;
    if(length >= size || length >= 0x40 || DVD::ConvertPathToEntryNum(full) < 0) return false;
    memcpy(path, full + 1, length);
    path[length] = '\0';
    return true;
}

//The archive of each player in a race is "Race/Kart/%s%s-%s%s" (vehicle, team colour, character, split screen type)
static u32 raceCostume = 0; //of the player whose archive is being loaded

static u32 GetRaceCostume(u8 playerId) {
    const Racedata* racedata = Racedata::sInstance;
    if(racedata == nullptr || playerId >= 12) return 0;
    const RacedataPlayer& player = racedata->racesScenario.players[playerId];
    if(player.playerType != PLAYER_REAL_LOCAL || player.hudSlotId < 0) return 0; //never CPUs or ghosts
    return GetCostume(player.hudSlotId, player.characterId);
}

static ArchivesHolder* LoadKartArchive(ArchiveMgr* mgr, u8 playerId, KartId kart, CharacterId character, u32 color, u32 type,
    EGG::Heap* decompressedHeap, EGG::Heap* archiveHeap) {
    raceCostume = GetRaceCostume(playerId);
    ArchivesHolder* holder = mkwroLoadKartArchive(mgr, playerId, kart, character, color, type, decompressedHeap, archiveHeap);
    raceCostume = 0;
    return holder;
}
kmCall(0x805540f4, LoadKartArchive);

static ArchivesHolder* LoadKartArchive2(ArchiveMgr* mgr, u8 playerId, KartId kart, CharacterId character, u32 color, u32 type,
    EGG::Heap* decompressedHeap, EGG::Heap* archiveHeap) {
    raceCostume = GetRaceCostume(playerId);
    ArchivesHolder* holder = mkwroLoadKartArchive2(mgr, playerId, kart, character, color, type, decompressedHeap, archiveHeap);
    raceCostume = 0;
    return holder;
}
kmCall(0x80554198, LoadKartArchive2);

static int FormatRacePath(char* path, u32 size, const char* format, const char* vehicle, const char* color,
    const char* character, const char* type) {
    char normalPath[0x80];
    const int ret = snprintf(normalPath, sizeof(normalPath), format, vehicle, color, character, type);
    if(SetCostumePath(path, size, raceCostume, normalPath)) return strlen(path);
    snprintf(path, size, "%s", normalPath);
    return ret;
}
kmCall(0x80540ef4, FormatRacePath);
kmCall(0x80541048, FormatRacePath);

//"Scene/Model/Kart/%s-allkart" (or _BT in battle), loaded once a character is confirmed
static int FormatAllkartPath(char* path, u32 size, const char* format, const char* character) {
    register u32 loaderBase; //ArchiveMgr + 0x18 * hudSlotId, in all four callers
    asm(mr loaderBase, r31;);
    const u32 mgr = reinterpret_cast<u32>(ArchiveMgr::sInstance);
    const u32 hudSlotId = (loaderBase - mgr) / 0x18;
    const CharacterId id = hudSlotId < MAX_LOCAL_PLAYERS //allkartsModelsLoaders[hudSlotId].id
        ? *reinterpret_cast<const CharacterId*>(loaderBase + 0x5bc) : CHARACTER_NONE;
    char normalPath[0x80];
    const int ret = snprintf(normalPath, sizeof(normalPath), format, character);
    if(SetCostumePath(path, size, GetCostume(hudSlotId, id), normalPath)) return strlen(path);
    snprintf(path, size, "%s", normalPath);
    return ret;
}
kmCall(0x80541f60, FormatAllkartPath);
kmCall(0x80541fa0, FormatAllkartPath);
kmCall(0x80542140, FormatAllkartPath);
kmCall(0x80542180, FormatAllkartPath);

/*CHARACTER SELECT: one costume model per local player, in its own heap. It is loaded by ArchiveMgr's thread, so the menu
doesn't stutter; that thread works in order, so the model is always there before the vehicles, which need it, are*/
enum LoadState { LOAD_NONE, LOAD_RUNNING, LOAD_READY };

struct MenuCostume {
    //shown
    MenuDriverModel* model; //nullptr = the character's normal model is used
    ToadetteHair* hair;
    EGG::ExpHeap* heap;
    u8 costume;
    //being loaded
    volatile u8 loadState;
    u8 loadCostume;
    u8 failedCostume; //not tried again until another one is picked
    bool isCancelled;
    EGG::ExpHeap* loadHeap;
    void* loadedFile;
    char path[0x80];
};
static MenuCostume menuCostumes[MAX_LOCAL_PLAYERS];

static void RemoveFromScene(ModelDirector* model) {
    ScnMgr* scnMgr = ScnMgr::sInstance[model->scnMgrIdx];
    if((model->bitfield & 0x100000) == 0 || scnMgr == nullptr) return;
    model->ToggleVisible(false);
    scnMgr->RemoveModelDirector(model);
}

static void Unload(u32 player) {
    MenuCostume& cur = menuCostumes[player];
    if(cur.model == nullptr) return;
    const MenuModelMgr* menuModels = MenuModelMgr::sInstance;
    MenuDriverModelMgr* drivers = menuModels->driverModels;
    MenuDriverModel* normal = &drivers->models[cur.model->id];
    for(u32 i = 0; i < drivers->playerCount; ++i) {
        if(drivers->players[i].playerModel == cur.model) drivers->SetPlayerCharacter(i, drivers->players[i].id);
    }
    const MenuKartModelMgr* karts = menuModels->kartModels;
    for(u32 i = 0; i < karts->playerCount; ++i) {
        if(!karts->players[i].isLocked) continue;
        for(u32 kart = 0; kart < karts->modelCount; ++kart) {
            MenuKartModel& model = karts->players[i].modelsArray[kart];
            if(model.driverModel == cur.model) model.driverModel = normal;
        }
    }
    RemoveFromScene(cur.model->model);
    if(cur.hair != nullptr) RemoveFromScene(cur.hair);
    cur.model = nullptr;
    cur.hair = nullptr;
    cur.costume = 0;
    GX::DrawDone(); //the GPU may still be drawing the last frame with this model
    cur.heap->destroy();
    cur.heap = nullptr;
}

static EGG::ExpHeap* CreateHeap(u32 fileSize) {
    GameScene* scene = const_cast<GameScene*>(GameScene::GetCurrent());
    if(scene == nullptr) return nullptr;
    EGG::Heap* parent = scene->structsHeaps.heaps[0];
    EGG::Heap* mem2 = scene->structsHeaps.heaps[1];
    if(mem2->getAllocatableSize(4) > parent->getAllocatableSize(4)) parent = mem2;
    const u16 flags = parent->dameFlag; //the scene locks its heaps once it is set up
    parent->dameFlag &= ~1;
    EGG::ExpHeap* heap = EGG::ExpHeap::Create(fileSize + 0xe1000, parent, 0); //what isn't used is given back in Bind
    parent->dameFlag = flags;
    return heap;
}

static void LoadInBackground(void* arg) {
    MenuCostume& cur = *static_cast<MenuCostume*>(arg);
    cur.loadedFile = EGG::DvdRipper::LoadToMainRAM(cur.path, nullptr, cur.loadHeap, EGG::DvdRipper::ALLOC_FROM_HEAD, 0,
        nullptr, nullptr);
    cur.loadState = LOAD_READY;
}

static bool StartLoad(u32 player, u32 costume) {
    MenuCostume& cur = menuCostumes[player];
    const Costume& source = costumes[costume - 1];
    const char* code = ArchiveMgr::GetKartArchivePostfix(static_cast<CharacterId>(source.character));
    snprintf(cur.path, sizeof(cur.path), "/Costumes/%s/%s/%s.brres", characterNames[source.character], source.name, code);
    const s32 entryNum = DVD::ConvertPathToEntryNum(cur.path);
    DVD::FileInfo info;
    if(entryNum < 0 || !DVD::FastOpen(entryNum, &info)) return false;
    const u32 fileSize = info.length;
    DVD::Close(&info);

    cur.loadHeap = CreateHeap(fileSize);
    if(cur.loadHeap == nullptr) return false;
    cur.loadedFile = nullptr;
    cur.loadCostume = costume;
    cur.isCancelled = false;
    cur.loadState = LOAD_RUNNING;
    if(ArchiveMgr::sInstance->RequestTask(&LoadInBackground, &cur, 0)) return true;
    cur.loadState = LOAD_NONE;
    cur.loadHeap->destroy();
    return false;
}

static bool Bind(u32 player) {
    MenuCostume& cur = menuCostumes[player];
    if(cur.loadedFile == nullptr) {
        cur.loadHeap->destroy();
        return false;
    }
    const CharacterId character = static_cast<CharacterId>(costumes[cur.loadCostume - 1].character);
    EGG::ExpHeap* heap = cur.loadHeap;
    EGG::Allocator* allocator = new (heap) EGG::Allocator(heap, 0x20);
    ScnMgr* scnMgr = ScnMgr::sInstance[0];
    EGG::Heap* prevSceneHeap = scnMgr->curHeap;
    EGG::Allocator* prevSceneAllocator = scnMgr->curAllocator;
    EGG::Allocator* prevMenuAllocator = menuAllocator;
    scnMgr->curHeap = heap;
    scnMgr->curAllocator = allocator;
    menuAllocator = allocator;
    EGG::Heap* prevHeap = heap->BecomeCurrentHeap();

    MenuDriverModel* driver = new (heap) MenuDriverModel;
    ToadetteHair* hair = nullptr;
    bool loaded;
    {
        MenuModelBRRESHandle handle;
        handle.menuModelBRRES.data = static_cast<g3d::ResFileData*>(cur.loadedFile);
        ModelDirector::BindBRRESImpl(handle.menuModelBRRES, cur.path, nullptr, 0);
        loaded = handle.LoadDriverModel(*driver->model, character);
        if(loaded && character == TOADETTE && ModelDirector::MdlExists("hair", handle.menuModelBRRES)) {
            hair = new (heap) ToadetteHair(handle.menuModelBRRES, driver->model, 1);
        }
    }

    prevHeap->BecomeCurrentHeap();
    scnMgr->curHeap = prevSceneHeap;
    scnMgr->curAllocator = prevSceneAllocator;
    menuAllocator = prevMenuAllocator;
    if(!loaded) {
        RemoveFromScene(driver->model);
        heap->destroy();
        return false;
    }

    driver->id = character;
    driver->state = MenuDriverModel::MENUDRIVERMODEL_STATE_IDLE;
    driver->charSelTransformator = driver->model->modelTransformator;
    driver->onKartTransformator = nullptr;
    driver->Init();
    driver->model->Update(scnMgr->curScnRootIdx);
    if(hair != nullptr) hair->Update(scnMgr->curScnRootIdx);
    heap->adjust();
    cur.model = driver;
    cur.hair = hair;
    cur.heap = heap;
    cur.costume = cur.loadCostume;
    return true;
}

/*The game keeps "picked" (the OK on the character's button) in the shown model. The normal model always gets the same state as
the costume's, so that it doesn't matter which of the two the game changed, or when they are swapped*/
static void SyncState(MenuDriverModelMgr* mgr, u32 player) {
    MenuDriverModel* costume = menuCostumes[player].model;
    if(costume == nullptr) return;
    MenuDriverModel* normal = &mgr->models[costume->id];
    const MenuDriverModel* shown = mgr->players[player].playerModel;
    if(shown == normal) {
        if(costume->state != normal->state && normal->state != MenuDriverModel::MENUDRIVERMODEL_STATE_ONKARTSELECT) {
            costume->SwitchState(-1, normal->state);
        }
    }
    else if(shown == costume && normal->state != costume->state) {
        //the normal model has no on-vehicle animations of its own then
        if(costume->state == MenuDriverModel::MENUDRIVERMODEL_STATE_ONKARTSELECT) normal->state = costume->state;
        else normal->SwitchState(-1, costume->state);
    }
}

//Every frame: the shown model follows the player's character and costume
static void UpdatePlayer(MenuDriverModelMgr* mgr, u32 player) {
    MenuCostume& cur = menuCostumes[player];
    SyncState(mgr, player);
    //On a vehicle: too late to change it. The vehicles stay locked after going back, until a character is picked again
    const MenuDriverModel* shown = mgr->players[player].playerModel;
    if(MenuModelMgr::sInstance->kartModels->players[player].isLocked && shown != nullptr
        && shown->state != MenuDriverModel::MENUDRIVERMODEL_STATE_IDLE) return;
    const u32 wanted = GetCostume(player, mgr->players[player].id);
    if(cur.loadState != LOAD_NONE) cur.isCancelled = cur.loadCostume != wanted;
    if(cur.loadState == LOAD_READY) {
        cur.loadState = LOAD_NONE;
        if(cur.isCancelled) cur.loadHeap->destroy();
        else if(!Bind(player)) cur.failedCostume = wanted;
        else SyncState(mgr, player); //the character may be picked already
    }
    if(wanted != cur.failedCostume) cur.failedCostume = 0;
    if(cur.costume != wanted) {
        Unload(player);
        if(wanted != 0 && cur.loadState == LOAD_NONE && cur.failedCostume == 0 && !StartLoad(player, wanted)) {
            cur.failedCostume = wanted;
        }
    }
    if(cur.model != nullptr) mgr->players[player].playerModel = cur.model;
}

static void UpdateDriverModels(MenuDriverModelMgr* mgr) {
    for(u32 player = 0; player < mgr->playerCount && player < MAX_LOCAL_PLAYERS; ++player) {
        UpdatePlayer(mgr, player);
        MenuCostume& cur = menuCostumes[player];
        if(cur.model == nullptr) continue;
        cur.model->Update();
        cur.model->ToggleVisible(false); //mgr->Update shows the players' models again
        if(cur.hair != nullptr) cur.hair->ToggleVisible(false);
    }
    mgr->Update();
    for(u32 player = 0; player < mgr->playerCount && player < MAX_LOCAL_PLAYERS; ++player) {
        MenuCostume& cur = menuCostumes[player];
        if(cur.hair == nullptr || mgr->players[player].playerModel != cur.model) continue;
        cur.hair->ToggleVisible(true);
        const ModelTransformator* transformator = cur.model->model->modelTransformator;
        bool isLocked = false; //once the "picked" animation is over
        if(cur.model->state == MenuDriverModel::MENUDRIVERMODEL_STATE_ONCHARSELECT && transformator->IsTypeActive(ANMTYPE_CHR)) {
            const AnmHolder* anm = transformator->GetAnmHolderByType(ANMTYPE_CHR);
            isLocked = anm->GetFrameCount() <= anm->GetFrame();
        }
        cur.hair->ToggleLock(isLocked);
    }
}
kmCall(0x8059e4cc, UpdateDriverModels);

/*The vehicles are put together with the driver model that is shown then. Before the next race of a VS the game asks for them right
away, without a character select: they have to wait for the costume, or the driver never shows up*/
static void LoadKartModels(MenuKartModelMgr* mgr) {
    const MenuDriverModelMgr* drivers = MenuModelMgr::sInstance->driverModels;
    for(u32 player = 0; player < mgr->playerCount && player < MAX_LOCAL_PLAYERS; ++player) {
        if(!mgr->players[player].hasLoadRequest || mgr->players[player].isLocked) continue;
        const MenuCostume& cur = menuCostumes[player];
        const u32 wanted = GetCostume(player, drivers->players[player].id);
        if(wanted != cur.costume && wanted != cur.failedCostume) return;
    }
    mgr->Load();
}
kmCall(0x80833020, LoadKartModels);

//There, the game first puts the normal model back and tells that one to sit on the vehicle, which was put together with the costume's
static void SitOnVehicle(MenuDriverModel* model, s32 playerId, MenuDriverModel::State state) {
    if(playerId >= 0 && playerId < MAX_LOCAL_PLAYERS) {
        MenuDriverModel* costume = menuCostumes[playerId].model;
        if(costume != nullptr && costume != model && costume->id == model->id && costume->onKartTransformator != nullptr) {
            memcpy(costume->unknown_0x14, model->unknown_0x14, sizeof(costume->unknown_0x14)); //the vehicle: picks the animations
            MenuModelMgr::sInstance->driverModels->players[playerId].playerModel = costume;
            model = costume;
        }
    }
    model->SwitchState(playerId, state);
}
kmCall(0x805f47c8, SitOnVehicle);
kmCall(0x805f4b9c, SitOnVehicle);

//Every player's view is drawn on its own, with only that player's model turned on
static void DrawDriverModels(MenuDriverModelMgr* mgr, u8 playerId) {
    for(u32 player = 0; player < MAX_LOCAL_PLAYERS; ++player) {
        const MenuCostume& other = menuCostumes[player];
        if(other.model != nullptr) other.model->ToggleTransparent(false);
        if(other.hair != nullptr) other.hair->ToggleTransparent(false);
    }
    mgr->Draw(playerId);
    if(playerId >= MAX_LOCAL_PLAYERS) return;
    const MenuCostume& cur = menuCostumes[playerId];
    const bool isLoading = cur.loadState != LOAD_NONE && !cur.isCancelled;
    if(isLoading) mgr->players[playerId].playerModel->ToggleTransparent(false); //don't flash the normal look first
    const bool isCostume = cur.model != nullptr && mgr->players[playerId].playerModel == cur.model;
    if(isLoading && mgr->bangs != nullptr) mgr->bangs->ToggleTransparent(false);
    if((isLoading || isCostume) && mgr->secondBangs != nullptr) mgr->secondBangs->ToggleTransparent(false);
    if(isCostume && cur.hair != nullptr) cur.hair->ToggleTransparent(mgr->players[playerId].isVisible);
}
kmCall(0x8059e528, DrawDriverModels);

//The menu is being left: its models and heaps go away
static void ResetScnMgr() {
    ArchiveMgr::sInstance->ProcessRequestsAndShutdown(); //waits for a running load; the game does the same right after this
    for(u32 player = 0; player < MAX_LOCAL_PLAYERS; ++player) {
        MenuCostume& cur = menuCostumes[player];
        if(cur.loadState != LOAD_NONE) cur.loadHeap->destroy();
        cur.loadState = LOAD_NONE;
        cur.failedCostume = 0;
        Unload(player);
    }
    ScnMgr::Reset();
}
kmCall(0x8051b118, ResetScnMgr);

}//namespace Costumes
}//namespace Pulsar
