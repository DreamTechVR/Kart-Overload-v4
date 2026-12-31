#include <kamek.hpp>
#include <PulsarSystem.hpp>
#include <MarioKartWii/3D/Model/ModelDirector.hpp>
#include <MarioKartWii/Archive/ArchiveMgr.hpp>
#include <MarioKartWii/Item/ItemManager.hpp>
#include <MarioKartWii/Kart/KartPlayer.hpp>
#include <MarioKartWii/KMP/KMPManager.hpp>
#include <MarioKartWii/Objects/ObjectsMgr.hpp>
#include <MarioKartWii/Race/RaceInfo/RaceInfo.hpp>
#include <MarioKartWii/UI/Page/RaceHUD/RaceHUD.hpp>
#include <Gamemodes/BowserBattle/BowserBattle.hpp>
#include <Gamemodes/FreeRoam/FreeRoam.hpp>
#include <Gamemodes/FreeRoam/Switches.hpp>
#include <Settings/Settings.hpp>
#include <UI/Costumes/Costumes.hpp>
#include <UI/CtrlRaceBase/CustomCtrlRaceBase.hpp>
#include <core/rvl/dvd/dvd.hpp>
#include <core/RK/RKSystem.hpp>
#include <core/egg/mem/Heap.hpp>

namespace Pulsar {
namespace FreeRoam {

/*THE LIST, read once at boot (a blocking disc read while a section is being built hangs the game)*/
enum { MAX_SWITCHES = 64, MAX_POINTS = 1024, MAX_ZONE_SWITCHES = 16, MAX_COINS = 24, MAX_SWITCH_POINTS = 100, ZONE_NAME_SIZE = 12, FPS = 60 };

enum Kind {
    KIND_COINS, //collect every point, any order
    KIND_RINGS, //drive through every point, in order
    KIND_FLAG,  //get to the point
    KIND_CATCH, //catch the big coin before it gets to the last point
    KIND_SPEED, //don't go slower than the speed; no points
    KIND_LAPS,  //through every point in order, and round again; the first point is the finish line
    KIND_GOOMBAS, //run into every Goomba near the switch with a Star; no points
    KIND_BOSS,  //slam Spiky Topman into the barrier; the point is the middle of the arena
    KIND_BRIDGE, //along the points to the last one, without leaving the road; one Mushroom
    KIND_COUNT
};

struct Switch {
    u8 id;
    u8 map;
    u8 kind;
    u8 pointCount;
    u16 seconds;
    u16 speed; //KIND_SPEED: the lowest allowed; KIND_CATCH: the coin's; KIND_LAPS: laps; KIND_BOSS: radius of the arena / 100; KIND_BRIDGE: half its width
    u16 bmgId; //its own text while it runs, 0 = the kind's
    u16 firstPoint; //in points
    char zone[ZONE_NAME_SIZE]; //the track file's name, as in GetZoneFile
    Vec3 position;
};
static Switch switches[MAX_SWITCHES];
static Vec3 points[MAX_POINTS];
static u32 switchCount = 0;

//The Launch Star: there once every switch is pressed, shoots the kart into the sky (the track's first cannon point) and into another track
static Switch launch; //only its map, zone and position; map 0 = none in the file
static char launchTo[ZONE_NAME_SIZE];
static u32 pointCount = 0;

struct Reader {
    const char* text;
    static bool IsSpace(char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == ',' || c == ':'; }

    //Next word, false at the end of the file; everything after a # on the same line is a comment
    bool NextWord(char* word, u32 size) {
        while(IsSpace(*text) || *text == '#') {
            if(*text == '#') while(*text != '\0' && *text != '\n') ++text;
            else ++text;
        }
        if(*text == '\0') return false;
        u32 length = 0;
        for(; *text != '\0' && !IsSpace(*text) && *text != '#'; ++text) if(length < size - 1) word[length++] = *text;
        word[length] = '\0';
        return true;
    }
    float NextNumber() {
        char word[0x20];
        if(!this->NextWord(word, sizeof(word))) return 0.0f;
        const char* c = word;
        const bool isNegative = *c == '-';
        if(isNegative) ++c;
        float value = 0.0f;
        for(; *c >= '0' && *c <= '9'; ++c) value = value * 10.0f + static_cast<float>(*c - '0');
        if(*c == '.') {
            float digit = 0.1f;
            for(++c; *c >= '0' && *c <= '9'; ++c, digit *= 0.1f) value += static_cast<float>(*c - '0') * digit;
        }
        return isNegative ? -value : value;
    }
    u32 NextHex() { //message IDs
        char word[0x20];
        u32 value = 0;
        if(this->NextWord(word, sizeof(word))) for(const char* c = word; *c != '\0'; ++c) value = value * 16 + (*c <= '9' ? *c - '0' : (*c & 0xDF) - 'A' + 10);
        return value;
    }
    Vec3 NextPosition() {
        Vec3 position;
        position.x = this->NextNumber();
        position.y = this->NextNumber();
        position.z = this->NextNumber();
        return position;
    }
};

static bool IsIdFree(u32 id) {
    if(id < 1 || id > MAX_SWITCH_ID) return false;
    for(u32 i = 0; i < switchCount; ++i) if(switches[i].id == id) return false;
    return true;
}

static u8 GetKind(const char* word) {
    static const char* const names[] = { "coins", "rings", "flag", "catch", "speed", "laps", "goombas", "boss", "bridge" };
    for(u32 i = 0; i < KIND_COUNT; ++i) if(strcmp(word, names[i]) == 0) return i;
    return KIND_COINS;
}

static void ParseSwitches(const char* text) {
    Reader reader;
    reader.text = text;
    char word[0x20];
    Switch* cur = nullptr;
    while(reader.NextWord(word, sizeof(word))) {
        if(strcmp(word, "switch") == 0) {
            const u32 id = static_cast<u32>(reader.NextNumber());
            cur = nullptr; //an ID that is used twice or out of range: its lines are skipped
            if(!IsIdFree(id) || switchCount >= MAX_SWITCHES) continue;
            cur = &switches[switchCount++];
            cur->id = id;
            cur->map = 1;
            cur->kind = KIND_COINS;
            cur->pointCount = 0;
            cur->seconds = 20;
            cur->speed = 60;
            cur->bmgId = 0;
            cur->firstPoint = pointCount;
            cur->zone[0] = '\0';
        }
        else if(strcmp(word, "launchstar") == 0) {
            cur = &launch;
            cur->map = 1;
            cur->zone[0] = '\0';
            launchTo[0] = '\0';
        }
        else if(cur == nullptr) continue;
        else if(strcmp(word, "to") == 0) reader.NextWord(launchTo, sizeof(launchTo));
        else if(strcmp(word, "map") == 0) cur->map = static_cast<u32>(reader.NextNumber());
        else if(strcmp(word, "zone") == 0) reader.NextWord(cur->zone, sizeof(cur->zone));
        else if(strcmp(word, "time") == 0) cur->seconds = static_cast<u32>(reader.NextNumber());
        else if(strcmp(word, "kind") == 0) {
            reader.NextWord(word, sizeof(word));
            cur->kind = GetKind(word);
        }
        else if(strcmp(word, "text") == 0) cur->bmgId = reader.NextHex();
        else if(strcmp(word, "speed") == 0 || strcmp(word, "laps") == 0 || strcmp(word, "radius") == 0 || strcmp(word, "width") == 0) cur->speed = static_cast<u32>(reader.NextNumber());
        else if(strcmp(word, "at") == 0) cur->position = reader.NextPosition();
        else if(strcmp(word, "coin") == 0 || strcmp(word, "point") == 0) {
            const Vec3 position = reader.NextPosition();
            if(cur->pointCount >= (cur->kind == KIND_COINS ? MAX_COINS : MAX_SWITCH_POINTS) || pointCount >= MAX_POINTS) continue;
            points[pointCount++] = position;
            ++cur->pointCount;
        }
    }
}

static void ReadSwitchesAtBoot() {
    DVD::FileInfo info;
    if(!DVD::Open("/FreeRoam/switches.txt", &info)) return;
    const u32 size = (info.length + 0x20) & ~0x1F; //always room for the final 0
    char* text = nullptr;
    if(info.length > 0 && info.length < 0x10000) text = EGG::Heap::alloc<char>(size, 0x20, RKSystem::mInstance.EGGSystem);
    if(text != nullptr) {
        if(DVD::ReadPrio(&info, text, (info.length + 0x1F) & ~0x1F, 0, 2) > 0) {
            text[info.length] = '\0';
            ParseSwitches(text);
        }
        EGG::Heap::free(text, RKSystem::mInstance.EGGSystem);
    }
    DVD::Close(&info);
}
static BootHook ReadSwitches(ReadSwitchesAtBoot, 5);

/*THE SAVE*/
SwitchSave& GetSwitchSave() { return *reinterpret_cast<SwitchSave*>(Settings::Mgr::GetSwitchWords()); }

static bool IsPressed(u32 id) { return (GetSwitchSave().pressed[(id - 1) / 32] >> ((id - 1) % 32)) & 1; }

static u32 CountPressed() {
    u32 count = 0;
    for(u32 i = 0; i < switchCount; ++i) if(IsPressed(switches[i].id)) ++count;
    return count;
}

bool HasLaunchStar() { return launchTo[0] != '\0' && switchCount > 0 && CountPressed() >= switchCount; }

void ResetSwitches() {
    Costumes::CheckUnlocks(); //whatever the switches have earned is kept
    SwitchSave& save = GetSwitchSave();
    for(u32 i = 0; i < SWITCH_WORDS; ++i) save.pressed[i] = 0;
    Costumes::CheckUnlocks(); //the Launch Star is gone
    Settings::Mgr::SaveSwitches();
}

/*THE RACE. Only one challenge runs at a time, so all switches of a zone share the models*/
enum Message { MESSAGE_NONE, MESSAGE_RUNNING, MESSAGE_DONE, MESSAGE_TIME_UP, MESSAGE_TOO_SLOW, MESSAGE_GOT_AWAY, MESSAGE_LEFT_BRIDGE, MESSAGE_LAUNCH_STAR };
static const float SWITCH_RADIUS = 330.0f;
static const float COIN_RADIUS = 330.0f;
static const float FLAT_SCALE = 0.25f; //height of a pressed switch
static const u32 SPIN_FRAMES = 90;     //one turn of a coin
static const float RING_RADIUS = 560.0f;
static const float FLAG_RADIUS = 700.0f;
static const float CATCH_RADIUS = 450.0f;
static const float CATCH_SCALE = 3.0f;
static const float CATCH_FAR = 5000.0f; //the coin waits a little when it is further ahead than this
static const float LAP_RADIUS = 2800.0f; //as wide as Baby Park's road
static const float BRIDGE_FALL = 700.0f; //this far below the road = off the bridge
static const float BRIDGE_BACK = 3500.0f; //turned round: this far before the first point
static const float LAUNCH_RADIUS = 1000.0f;
static const float LAUNCH_HEIGHT = 850.0f; //of the star's middle
static const u32 LAUNCH_FRAMES = 2 * FPS;  //in the air before the screen goes black
static const u32 SPEED_START_FRAMES = 8 * FPS; //to get up to speed
static const u32 SPEED_SLOW_FRAMES = FPS;      //how long one may be too slow

enum { //only sounds the game has loaded in races
    SWITCH_SOUND_PRESS = 0x1f5,   //SE_CC_BALLOON_GET
    SWITCH_SOUND_COIN = 0x1f1,    //SE_CC_COIN_GET
    SWITCH_SOUND_TICK = 0xde,     //SE_RSLT_POINT_UP
    SWITCH_SOUND_DONE = 0xdd,     //SE_RSLT_NEW_RECORD
    SWITCH_SOUND_TIME_UP = 0xe4   //SE_RC_ITEM_DECIDE_MISS
};

struct ZoneSwitch {
    const Switch* data;
    ModelDirector* model;
    float height;       //1 = up, FLAT_SCALE = pressed
    bool mustLeave;     //time ran out with the kart still on it: it has to drive off first
};
static ZoneSwitch zoneSwitches[MAX_ZONE_SWITCHES];
static u32 zoneSwitchCount = 0;
static ModelDirector* coinModels[MAX_COINS];
static u32 coinModelCount = 0;
static ModelDirector* ringModels[2]; //the next one, and a smaller one after it
static ModelDirector* flagModel = nullptr;
static ModelDirector* catchModel = nullptr;
static ModelDirector* bossModel = nullptr;
static ModelDirector* barrierModel = nullptr;
static ModelDirector* launchModel = nullptr;
static bool isLaunchReady = false; //every switch is pressed
static u32 launchFrames = 0;       //left in the air, 0 = not launched

static ZoneSwitch* running = nullptr; //its challenge is on
static u32 framesLeft = 0;
static u32 pointsTaken = 0; //KIND_CATCH: the point it has passed
static bool isTaken[MAX_COINS];
static float catchDone = 0.0f; //how far it is from that point
static Vec3 target; //flag or big coin: for the distance in the text
static float targetDistance = 0.0f;
enum { MAX_GOOMBAS = 8, OBJ_GOOMBA = 0x191 };
static Object* goombas[MAX_GOOMBAS];
static u32 goombaCount = 0;
static s16 goombaRespawnTimes[MAX_GOOMBAS]; //their own, given back at the end; -1 = not up yet since the start
//Objects::Kuribo, after 0xd0 not in its header: flattened (0x136), then gone (0x13c) until the frames at 0x140 are above the respawn time (0xd0)
static s16& GoombaRespawnTime(Object* goomba) { return *reinterpret_cast<s16*>(reinterpret_cast<u8*>(goomba) + 0xd0); }
static u32& GoombaGoneFrames(Object* goomba) { return *reinterpret_cast<u32*>(reinterpret_cast<u8*>(goomba) + 0x140); }
static bool IsGoombaDown(Object* goomba) { const u8* raw = reinterpret_cast<u8*>(goomba); return raw[0x136] != 0 || raw[0x13c] != 0; }
static bool hasMushroom = false; //KIND_BRIDGE: not used yet
static bool isUpToSpeed = false;
static u32 slowFrames = 0;
static u32 spinFrame = 0;
static Message message = MESSAGE_NONE;
static u32 messageFrames = 0;

static void Place(ModelDirector& model, const Vec3& position, float sinus, float cosinus, float height, float width = 1.0f) {
    nw4r::math::MTX34 mtx;
    mtx.n00 = cosinus * width;  mtx.n01 = 0.0f;   mtx.n02 = sinus * width;   mtx.n03 = position.x;
    mtx.n10 = 0.0f;             mtx.n11 = height; mtx.n12 = 0.0f;            mtx.n13 = position.y;
    mtx.n20 = -sinus * width;   mtx.n21 = 0.0f;   mtx.n22 = cosinus * width; mtx.n23 = position.z;
    for(u32 i = 0; i < 2; ++i) {
        if(model.scnMdlEx[i] != nullptr) model.scnMdlEx[i]->scnObj->SetMtx(nw4r::g3d::ScnObj::MTX_LOCAL, mtx);
    }
}

static ModelDirector* CreateModel(const char* brresName, const char* name, ArchiveSource source = ARCHIVE_HOLDER_COMMON) {
    nw4r::g3d::ResFile file;
    file.data = nullptr;
    ModelDirector::BindBRRES(file, source, brresName);
    if(file.data == nullptr || !ModelDirector::MdlExists(name, file)) return nullptr; //an older CommonAssets.szs
    ModelDirector* model = new ModelDirector(0, 0);
    model->LoadNoAnm(name, file, nullptr);
    return model;
}

static ModelDirector* CreateHidden(const char* brresName, const char* name, ArchiveSource source = ARCHIVE_HOLDER_COMMON) {
    ModelDirector* model = CreateModel(brresName, name, source);
    if(model != nullptr) model->ToggleVisible(false);
    return model;
}

static void SetVisible(ModelDirector* model, bool isVisible) { if(model != nullptr) model->ToggleVisible(isVisible); }

static bool IsHere(const Switch& data) { return data.map == GetMap() && strcmp(data.zone, GetZoneFile()) == 0; }

//Right after the track's own objects: their heap, and the race's scene, are ready
static void CreateObjects(ObjectsMgr* mgr, bool isMii) {
    mgr->CreateAllObjects(isMii);
    BowserBattle::CreateObjects();
    zoneSwitchCount = 0;
    coinModelCount = 0;
    ringModels[0] = ringModels[1] = flagModel = catchModel = bossModel = barrierModel = launchModel = nullptr;
    isLaunchReady = false;
    launchFrames = 0;
    running = nullptr;
    message = MESSAGE_NONE;
    if(!IsSelectedOffline()) return;
    u32 coinsNeeded = 0;
    bool isNeeded[KIND_COUNT];
    for(u32 i = 0; i < KIND_COUNT; ++i) isNeeded[i] = false;
    for(u32 i = 0; i < switchCount && zoneSwitchCount < MAX_ZONE_SWITCHES; ++i) {
        const Switch& cur = switches[i];
        if(!IsHere(cur)) continue;
        ModelDirector* model = CreateModel("p_switch.brres", "p_switch");
        if(model == nullptr) return;
        ZoneSwitch& zoneSwitch = zoneSwitches[zoneSwitchCount++];
        zoneSwitch.data = &cur;
        zoneSwitch.model = model;
        zoneSwitch.height = IsPressed(cur.id) ? FLAT_SCALE : 1.0f;
        zoneSwitch.mustLeave = false;
        Place(*model, cur.position, 0.0f, 1.0f, zoneSwitch.height);
        if(IsPressed(cur.id)) continue;
        isNeeded[cur.kind] = true;
        if(cur.kind == KIND_COINS && cur.pointCount > coinsNeeded) coinsNeeded = cur.pointCount;
    }
    if(isNeeded[KIND_RINGS]) for(u32 i = 0; i < 2; ++i) ringModels[i] = CreateHidden("fr_ring.brres", "fr_ring");
    if(isNeeded[KIND_FLAG] || isNeeded[KIND_LAPS] || isNeeded[KIND_BRIDGE]) flagModel = CreateHidden("fr_flag.brres", "fr_flag");
    if(isNeeded[KIND_CATCH]) {
        catchModel = CreateHidden("fr_qcoin.brres", "fr_qcoin", ARCHIVE_HOLDER_COURSE); //the ? Coin, in the track's own file
        if(catchModel == nullptr) catchModel = CreateHidden("fr_coin.brres", "fr_coin");
    }
    if(launch.map != 0 && IsHere(launch)) launchModel = CreateHidden("fr_star.brres", "fr_star", ARCHIVE_HOLDER_COURSE);
    if(isNeeded[KIND_BOSS]) {
        bossModel = CreateHidden("begoman_spike.brres", "begoman", ARCHIVE_HOLDER_COURSE); //in the track's own file
        barrierModel = CreateHidden("fr_barrier.brres", "fr_barrier");
    }
    for(; coinModelCount < coinsNeeded; ++coinModelCount) {
        ModelDirector* model = CreateHidden("fr_coin.brres", "fr_coin");
        if(model == nullptr) return;
        coinModels[coinModelCount] = model;
    }
}
kmCall(0x8082a800, CreateObjects);

static void PlaySound(u32 soundId) {
    Pages::RaceHUD* page = Pages::RaceHUD::sInstance;
    if(page != nullptr) page->PlaySound(static_cast<SoundIDs>(soundId), -1);
}

static bool IsNear(const Vec3& a, const Vec3& b, float radius) {
    const float x = a.x - b.x, y = a.y - b.y, z = a.z - b.z;
    return x * x + z * z < radius * radius && y > -400.0f && y < 400.0f;
}

static void Show(Message next, u32 frames) {
    message = next;
    messageFrames = frames;
}

static float SquareRoot(float value) { //the estimate of the processor, made more precise
    if(value < 0.01f) return 0.0f;
    float inverse = __frsqrte(value);
    for(u32 i = 0; i < 2; ++i) inverse *= 1.5f - 0.5f * value * inverse * inverse;
    return value * inverse;
}

static float GetDistance(const Vec3& a, const Vec3& b) {
    const float x = a.x - b.x, y = a.y - b.y, z = a.z - b.z;
    return SquareRoot(x * x + y * y + z * z);
}

static const Vec3& GetPoint(const Switch& data, u32 idx) { return points[data.firstPoint + idx]; }

//The next ring and the one after it; they face the way the trail goes
static void PlaceRings(const Switch& cur) {
    for(u32 i = 0; i < 2; ++i) {
        if(ringModels[i] == nullptr) continue;
        const u32 idx = pointsTaken + i;
        if(idx >= cur.pointCount) {
            ringModels[i]->ToggleVisible(false);
            continue;
        }
        const Vec3& from = GetPoint(cur, idx > 0 ? idx - 1 : 0);
        const Vec3& to = GetPoint(cur, idx + 1 < cur.pointCount ? idx + 1 : idx);
        const float x = to.x - from.x, z = to.z - from.z, length = SquareRoot(x * x + z * z);
        const float size = i == 0 ? 1.0f : 0.6f;
        if(length > 0.0f) Place(*ringModels[i], GetPoint(cur, idx), x / length, z / length, size, size);
    }
}

static void HideAll() {
    for(u32 i = 0; i < coinModelCount; ++i) coinModels[i]->ToggleVisible(false);
    for(u32 i = 0; i < 2; ++i) SetVisible(ringModels[i], false);
    SetVisible(flagModel, false);
    SetVisible(catchModel, false);
    SetVisible(bossModel, false);
    SetVisible(barrierModel, false);
}

/*THE BOSS. The game's own Spiky Topman only works in an arena in the middle of the world: this is its model with a fight of our own.
It chases the kart and dashes now and then; hitting it pushes it away, and three hard bumps into the barrier beat it. The barrier keeps the kart in too*/
enum BossState { BOSS_CHASE, BOSS_WARN, BOSS_DASH, BOSS_KNOCKED, BOSS_STUNNED, BOSS_BEATEN };
static const u32 BOSS_LIVES = 3;
static const float BOSS_SCALE = 4.5f;      //about 650 high
static const float BOSS_RADIUS = 330.0f;
static const float BOSS_KART_RADIUS = 130.0f;
static const float BOSS_ACCELERATION = 1.1f;
static const float BOSS_DASH_SPEED = 95.0f;
static const float BOSS_SLAM_SPEED = 18.0f; //into the barrier, to count
struct Boss {
    BossState state;
    u32 frames;       //left of the state
    u32 nextDash;     //frames
    u32 touchDelay;   //no second hit right after one
    Vec3 position, speed, lastKart;
    float angle, height;
};
static Boss boss;

static void SetBossState(BossState state, u32 frames) {
    boss.state = state;
    boss.frames = frames;
}

static void StartBoss(const Vec3& kart) {
    const Vec3& centre = target;
    const float x = centre.x - kart.x, z = centre.z - kart.z, distance = SquareRoot(x * x + z * z);
    boss.position = centre;
    if(distance > 1.0f) { //on the other side of the arena
        boss.position.x += x / distance * 4500.0f;
        boss.position.z += z / distance * 4500.0f;
    }
    else boss.position.z += 4500.0f;
    boss.speed.x = boss.speed.y = boss.speed.z = 0.0f;
    boss.lastKart = kart;
    boss.angle = 0.0f;
    boss.height = 0.1f;
    boss.nextDash = 5 * FPS;
    boss.touchDelay = 0;
    SetBossState(BOSS_STUNNED, 90); //it grows out of the ground first
}

static void HoldKart(Kart::Player& player, const Vec3& centre, float radius) {
    Vec3& position = player.pointers.kartBody->kartPhysicsHolder->physics->position;
    const float x = position.x - centre.x, z = position.z - centre.z, distance = SquareRoot(x * x + z * z);
    if(distance <= radius || distance > radius + 3000.0f) return; //further away: Lakitu has it
    position.x = centre.x + x / distance * radius;
    position.z = centre.z + z / distance * radius;
    Kart::Movement& movement = *player.pointers.kartMovement;
    if((x * movement.dir.x + z * movement.dir.z) / distance > 0.4f) movement.engineSpeed *= 0.93f;
}

static Message UpdateBoss(const Switch& cur, Kart::Player& player) {
    const float radius = static_cast<float>(cur.speed) * 100.0f;
    const Vec3& centre = target;
    HoldKart(player, centre, radius - 200.0f);
    const Vec3 kart = player.GetPosition();
    if(boss.frames > 0) --boss.frames;
    if(boss.touchDelay > 0) --boss.touchDelay;
    if(boss.nextDash > 0) --boss.nextDash;

    float spin = 9.0f, height = 1.0f, friction = 0.97f;
    float x = kart.x - boss.position.x, z = kart.z - boss.position.z;
    const float distance = SquareRoot(x * x + z * z);
    if(distance > 1.0f) { x /= distance; z /= distance; }
    switch(boss.state) {
        case BOSS_CHASE:
            boss.speed.x += x * BOSS_ACCELERATION;
            boss.speed.z += z * BOSS_ACCELERATION;
            if(boss.nextDash == 0) SetBossState(BOSS_WARN, 45);
            break;
        case BOSS_WARN: //slows down and stands up
            friction = 0.9f;
            spin = 18.0f;
            height = 1.3f;
            if(boss.frames == 0) {
                boss.speed.x = x * BOSS_DASH_SPEED;
                boss.speed.z = z * BOSS_DASH_SPEED;
                SetBossState(BOSS_DASH, 70);
            }
            break;
        case BOSS_DASH:
            friction = 0.99f;
            spin = 18.0f;
            if(boss.frames == 0) SetBossState(BOSS_STUNNED, 75);
            break;
        case BOSS_KNOCKED:
            friction = 0.988f;
            height = 0.8f;
            if(boss.frames == 0) SetBossState(BOSS_CHASE, 0);
            break;
        case BOSS_STUNNED:
            spin = 3.0f;
            friction = 0.93f;
            if(boss.frames == 0) {
                SetBossState(BOSS_CHASE, 0);
                boss.nextDash = 4 * FPS;
            }
            break;
        case BOSS_BEATEN: //off into the sky
            spin = 18.0f;
            boss.speed.y += 3.0f;
            if(boss.frames == 0) return MESSAGE_DONE;
            break;
    }

    //kart and boss
    const float kartX = kart.x - boss.lastKart.x, kartZ = kart.z - boss.lastKart.z;
    boss.lastKart = kart;
    if(boss.touchDelay == 0 && boss.state != BOSS_BEATEN && distance < BOSS_RADIUS + BOSS_KART_RADIUS && kart.y - boss.position.y < 500.0f) {
        const Kart::Status& status = *player.pointers.kartStatus;
        const bool isStrong = (status.bitfield1 & 0x80000000) != 0 || (status.bitfield2 & 0x08008000) != 0; //Star, Mega or Bullet
        boss.touchDelay = 25;
        PlaySound(SWITCH_SOUND_PRESS);
        if(boss.state == BOSS_DASH && !isStrong) {
            DamageType applied;
            player.pointers.kartDamage->SetDamage(SPINOUT_GOOMBA, 0, false, &applied, 0xc, 0);
            boss.touchDelay = 2 * FPS;
            boss.speed.x = -x * 80.0f; //bounces off, so that it never sits on the kart
            boss.speed.z = -z * 80.0f;
            SetBossState(BOSS_STUNNED, 90);
        }
        else { //pushed the way the kart was going, at least a little
            float push = SquareRoot(kartX * kartX + kartZ * kartZ) * 1.5f;
            if(push > 150.0f) push = 150.0f;
            if(isStrong) push = 150.0f;
            const float towards = -(kartX * x + kartZ * z); //above 0: the kart drove into it
            if(towards < 15.0f) push = 25.0f;
            boss.speed.x = -x * push;
            boss.speed.z = -z * push;
            player.pointers.kartMovement->engineSpeed *= 0.6f;
            SetBossState(BOSS_KNOCKED, push > 60.0f ? 2 * FPS : 40);
        }
    }
    boss.speed.x *= friction;
    boss.speed.z *= friction;
    boss.position.x += boss.speed.x;
    boss.position.y += boss.speed.y;
    boss.position.z += boss.speed.z;

    //boss and barrier
    float outX = boss.position.x - centre.x, outZ = boss.position.z - centre.z;
    const float out = SquareRoot(outX * outX + outZ * outZ), limit = radius - BOSS_RADIUS;
    if(out > limit) {
        outX /= out;
        outZ /= out;
        boss.position.x = centre.x + outX * limit;
        boss.position.z = centre.z + outZ * limit;
        const float slam = boss.speed.x * outX + boss.speed.z * outZ;
        if(slam > 0.0f) {
            boss.speed.x -= outX * slam * 1.6f;
            boss.speed.z -= outZ * slam * 1.6f;
        }
        if(boss.state == BOSS_KNOCKED && slam > BOSS_SLAM_SPEED) {
            if(++pointsTaken >= BOSS_LIVES) {
                boss.speed.x = boss.speed.z = 0.0f;
                SetBossState(BOSS_BEATEN, 80);
            }
            else {
                SetBossState(BOSS_STUNNED, 100);
                boss.touchDelay = 100; //safe while it is dizzy: each slam needs its own run-up
            }
            PlaySound(SWITCH_SOUND_COIN);
        }
        else if(boss.state == BOSS_DASH) SetBossState(BOSS_STUNNED, 75);
    }

    boss.angle += spin;
    if(boss.angle >= 256.0f) boss.angle -= 256.0f;
    boss.height += (height - boss.height) * 0.12f;
    float sinus, cosinus;
    nw4r::math::SinCosFIdx(&sinus, &cosinus, boss.angle);
    if(bossModel != nullptr) Place(*bossModel, boss.position, sinus, cosinus, BOSS_SCALE * boss.height, BOSS_SCALE);
    return MESSAGE_RUNNING;
}

//ObjectsMgr::sInstance has no US address in versions.txt, and the PAL one crashed there. The game's own ObjectsMgr::CreateInstance has one,
//and stores the new manager with "lis r31, high; stw r3, low(r31)": the address is taken from those two instructions, right in every region
extern "C" const u32 mkwroObjectsMgrStore[2]; //8082a7b8
static const ObjectsMgr* GetObjectsMgr() {
    const u32 lis = mkwroObjectsMgrStore[0], stw = mkwroObjectsMgrStore[1];
    if((lis >> 16) != 0x3FE0 || (stw >> 16) != 0x907F) return nullptr;
    return *reinterpret_cast<const ObjectsMgr* const*>((lis << 16) + static_cast<s16>(stw & 0xFFFF));
}

static void FindGoombas(const Vec3& position) {
    goombaCount = 0;
    const ObjectsMgr* mgr = GetObjectsMgr();
    if(mgr == nullptr) return; //the switch does nothing then
    const ObjectArray& objects = mgr->arrays[0];
    for(u32 i = 0; i < objects.count && goombaCount < MAX_GOOMBAS; ++i) {
        Object* object = objects.array[i];
        if(object->objId != OBJ_GOOMBA || GetDistance(object->position, position) > 20000.0f) continue;
        isTaken[goombaCount] = false;
        goombaRespawnTimes[goombaCount] = -1;
        GoombaGoneFrames(object) = 0x7000; //hit just before the start: it comes back right away
        goombas[goombaCount++] = object;
    }
}

static void ReleaseGoombas() { //done or failed: the flattened ones come back
    for(u32 i = 0; i < goombaCount; ++i) {
        if(goombaRespawnTimes[i] < 0) continue;
        GoombaRespawnTime(goombas[i]) = goombaRespawnTimes[i];
        if(isTaken[i]) GoombaGoneFrames(goombas[i]) = 0x7000;
    }
    goombaCount = 0;
}

static void Start(ZoneSwitch& zoneSwitch, const Vec3& kart, Item::Player& items) {
    const Switch& cur = *zoneSwitch.data;
    if(cur.kind == KIND_GOOMBAS) FindGoombas(cur.position);
    if(cur.kind == KIND_GOOMBAS ? goombaCount == 0 : cur.kind != KIND_SPEED && cur.pointCount < (cur.kind == KIND_BRIDGE ? 2 : 1)) return; //a mistake in the file
    running = &zoneSwitch;
    framesLeft = cur.seconds * FPS;
    pointsTaken = 0;
    catchDone = 0.0f;
    targetDistance = 0.0f;
    isUpToSpeed = false;
    slowFrames = 0;
    if(cur.pointCount > 0) target = GetPoint(cur, 0);
    switch(cur.kind) {
        case KIND_COINS:
            for(u32 i = 0; i < cur.pointCount && i < coinModelCount; ++i) {
                isTaken[i] = false;
                coinModels[i]->ToggleVisible(true);
            }
            break;
        case KIND_RINGS:
            for(u32 i = 0; i < 2; ++i) SetVisible(ringModels[i], true);
            PlaceRings(cur);
            break;
        case KIND_BOSS:
            SetVisible(bossModel, true);
            SetVisible(barrierModel, true);
            if(barrierModel != nullptr) Place(*barrierModel, target, 0.0f, 1.0f, 2.2f, static_cast<float>(cur.speed) / 10.0f);
            StartBoss(kart);
            break;
        case KIND_BRIDGE:
            target = GetPoint(cur, cur.pointCount - 1);
            hasMushroom = true;
            items.inventory.SetItem(MUSHROOM, false); //instead of what one has
        case KIND_LAPS:
        case KIND_FLAG:
            SetVisible(flagModel, true);
            if(flagModel != nullptr) Place(*flagModel, target, 0.0f, 1.0f, 1.0f);
            break;
        case KIND_CATCH:
            SetVisible(catchModel, true);
            break;
    }
    Show(MESSAGE_RUNNING, 0);
    PlaySound(SWITCH_SOUND_PRESS);
}

static void End(Message result) {
    const Switch& cur = *running->data;
    HideAll();
    if(cur.kind == KIND_GOOMBAS) ReleaseGoombas();
    if(result == MESSAGE_DONE) {
        GetSwitchSave().pressed[(cur.id - 1) / 32] |= 1 << ((cur.id - 1) % 32);
        Settings::Mgr::SaveSwitches();
        Show(MESSAGE_DONE, 5 * FPS);
        PlaySound(SWITCH_SOUND_DONE);
    }
    else {
        running->mustLeave = true;
        Show(result, 3 * FPS);
        PlaySound(SWITCH_SOUND_TIME_UP);
    }
    running = nullptr;
}

//All of these return what the challenge is now: MESSAGE_RUNNING = it goes on
static Message UpdateCoins(const Switch& cur, const Vec3& kart, float sinus, float cosinus) {
    for(u32 i = 0; i < cur.pointCount && i < coinModelCount; ++i) {
        if(isTaken[i]) continue;
        const Vec3& coin = GetPoint(cur, i);
        if(IsNear(kart, coin, COIN_RADIUS)) {
            isTaken[i] = true;
            ++pointsTaken;
            coinModels[i]->ToggleVisible(false);
            PlaySound(SWITCH_SOUND_COIN);
        }
        else Place(*coinModels[i], coin, sinus, cosinus, 1.0f);
    }
    return pointsTaken >= cur.pointCount ? MESSAGE_DONE : MESSAGE_RUNNING;
}

static Message UpdateRings(const Switch& cur, const Vec3& kart) {
    if(!IsNear(kart, GetPoint(cur, pointsTaken), RING_RADIUS)) return MESSAGE_RUNNING;
    if(++pointsTaken >= cur.pointCount) return MESSAGE_DONE;
    PlaySound(SWITCH_SOUND_COIN);
    PlaceRings(cur);
    return MESSAGE_RUNNING;
}

static Message UpdateFlag(const Vec3& kart) {
    targetDistance = GetDistance(kart, target);
    return IsNear(kart, target, FLAG_RADIUS) ? MESSAGE_DONE : MESSAGE_RUNNING;
}

//One Mushroom, and nothing from the item boxes
static void KeepOneMushroom(Item::Player& items) {
    if(items.inventory.currentItemCount == 0) hasMushroom = false;
    else if(!hasMushroom) items.inventory.RemoveItems(items.inventory.currentItemCount);
    else if(items.inventory.currentItemId != MUSHROOM) items.inventory.SetItem(MUSHROOM, false);
}

//The road is the line through the points. pointsTaken: the part of it the kart is on
static Message UpdateBridge(const Switch& cur, const Vec3& kart) {
    targetDistance = GetDistance(kart, target);
    if(IsNear(kart, target, FLAG_RADIUS * 2.5f)) return MESSAGE_DONE; //the whole road
    for(;;) {
        const Vec3& from = GetPoint(cur, pointsTaken);
        const Vec3& to = GetPoint(cur, pointsTaken + 1);
        const float x = to.x - from.x, z = to.z - from.z, length = SquareRoot(x * x + z * z);
        const float kartX = kart.x - from.x, kartZ = kart.z - from.z;
        const float along = (kartX * x + kartZ * z) / length;
        if(along > length && pointsTaken + 2 < cur.pointCount) {
            ++pointsTaken;
            continue;
        }
        if(along < 0.0f && pointsTaken > 0) { //driving back, or on the outside of a bend: the part before it, next time
            --pointsTaken;
            return MESSAGE_RUNNING;
        }
        if(along < -BRIDGE_BACK) return MESSAGE_LEFT_BRIDGE;
        float side = (kartX * z - kartZ * x) / length;
        if(side < 0.0f) side = -side;
        const float road = from.y + (to.y - from.y) * (along / length);
        const bool isOff = along > 0.0f && (side > static_cast<float>(cur.speed) || kart.y < road - BRIDGE_FALL);
        return isOff ? MESSAGE_LEFT_BRIDGE : MESSAGE_RUNNING;
    }
}

static Message UpdateCatch(const Switch& cur, const Vec3& kart, float sinus, float cosinus) {
    targetDistance = GetDistance(kart, target);
    if(IsNear(kart, target, CATCH_RADIUS)) return MESSAGE_DONE;
    float step = static_cast<float>(cur.speed);
    if(targetDistance > CATCH_FAR) step *= 0.7f;
    catchDone += step;
    for(;;) {
        if(pointsTaken + 1 >= cur.pointCount) return MESSAGE_GOT_AWAY;
        const Vec3& from = GetPoint(cur, pointsTaken);
        const Vec3& to = GetPoint(cur, pointsTaken + 1);
        const float length = GetDistance(from, to);
        if(length <= catchDone) {
            catchDone -= length;
            ++pointsTaken;
            continue;
        }
        const float part = catchDone / length;
        target.x = from.x + (to.x - from.x) * part;
        target.y = from.y + (to.y - from.y) * part;
        target.z = from.z + (to.z - from.z) * part;
        break;
    }
    if(catchModel != nullptr) Place(*catchModel, target, sinus, cosinus, CATCH_SCALE, CATCH_SCALE);
    return MESSAGE_RUNNING;
}

static Message UpdateLaps(const Switch& cur, const Vec3& kart) {
    if(!IsNear(kart, target, LAP_RADIUS)) return MESSAGE_RUNNING;
    if(++pointsTaken > cur.pointCount * cur.speed) return MESSAGE_DONE; //one more than that: back at the first
    target = GetPoint(cur, pointsTaken % cur.pointCount);
    if(flagModel != nullptr) Place(*flagModel, target, 0.0f, 1.0f, 1.0f);
    PlaySound(SWITCH_SOUND_COIN);
    return MESSAGE_RUNNING;
}

static Message UpdateGoombas(Item::Player& items) {
    const bool isStar = (items.kartPlayer->pointers.kartStatus->bitfield1 & 0x80000000) != 0;
    if(!isStar && items.inventory.currentItemCount == 0) items.inventory.SetItem(STAR, false); //always another one
    for(u32 i = 0; i < goombaCount; ++i) {
        if(isTaken[i]) continue;
        const bool isDown = IsGoombaDown(goombas[i]);
        if(goombaRespawnTimes[i] < 0) {
            if(isDown) continue;
            goombaRespawnTimes[i] = GoombaRespawnTime(goombas[i]);
            GoombaRespawnTime(goombas[i]) = 0x7fff; //once flattened it stays away until the challenge is over
        }
        if(!isDown) continue;
        isTaken[i] = true;
        ++pointsTaken;
        PlaySound(SWITCH_SOUND_COIN);
    }
    return pointsTaken >= goombaCount ? MESSAGE_DONE : MESSAGE_RUNNING;
}

//The time only runs while the kart is fast enough
static Message UpdateSpeed(const Switch& cur, float speed) {
    if(speed >= static_cast<float>(cur.speed)) {
        isUpToSpeed = true;
        slowFrames = 0;
        return framesLeft <= 1 ? MESSAGE_DONE : MESSAGE_RUNNING;
    }
    ++framesLeft; //taken off again right after
    return ++slowFrames >= (isUpToSpeed ? SPEED_SLOW_FRAMES : SPEED_START_FRAMES) ? MESSAGE_TOO_SLOW : MESSAGE_RUNNING;
}

static void UpdateRunning(Item::Player& items) {
    Kart::Player& player = *items.kartPlayer;
    const Switch& cur = *running->data;
    const Vec3& kart = player.GetPosition();
    const u32 framesBefore = framesLeft;
    float sinus, cosinus;
    nw4r::math::SinCosFIdx(&sinus, &cosinus, static_cast<float>(spinFrame) * (256.0f / SPIN_FRAMES));
    Message result = MESSAGE_RUNNING;
    switch(cur.kind) {
        case KIND_COINS: result = UpdateCoins(cur, kart, sinus, cosinus); break;
        case KIND_RINGS: result = UpdateRings(cur, kart); break;
        case KIND_FLAG: result = UpdateFlag(kart); break;
        case KIND_CATCH: result = UpdateCatch(cur, kart, sinus, cosinus); break;
        case KIND_SPEED: result = UpdateSpeed(cur, player.pointers.kartMovement->engineSpeed); break;
        case KIND_LAPS: result = UpdateLaps(cur, kart); break;
        case KIND_BRIDGE:
            KeepOneMushroom(items);
            result = UpdateBridge(cur, kart);
            break;
        case KIND_GOOMBAS: result = UpdateGoombas(items); break;
        case KIND_BOSS:
            result = UpdateBoss(cur, player);
            if(boss.state == BOSS_BEATEN) ++framesLeft; //won: the time stands still
            break;
    }
    if(result == MESSAGE_RUNNING && --framesLeft == 0) result = MESSAGE_TIME_UP;
    if(result != MESSAGE_RUNNING) End(result);
    else if(framesLeft != framesBefore && framesLeft <= 5 * FPS && framesLeft % FPS == 0) PlaySound(SWITCH_SOUND_TICK);
}

//Tilted, so that the kart flies through it: its axis (the model's y) is the way the kart goes
static void PlaceLaunchStar(const Vec3& position, const Vec3& aim, float sinus, float cosinus) {
    const float length = GetDistance(aim, position);
    const float upX = (aim.x - position.x) / length, upY = (aim.y - position.y) / length, upZ = (aim.z - position.z) / length;
    const float flat = SquareRoot(upX * upX + upZ * upZ);
    if(flat < 0.01f) return;
    const float sideX = upZ / flat, sideZ = -upX / flat; //level, at a right angle to it
    const float frontX = -sideZ * upY, frontY = sideZ * upX - sideX * upZ, frontZ = sideX * upY;
    nw4r::math::MTX34 mtx;
    mtx.n00 = sideX * cosinus - frontX * sinus; mtx.n01 = upX; mtx.n02 = sideX * sinus + frontX * cosinus; mtx.n03 = position.x;
    mtx.n10 = -frontY * sinus;                  mtx.n11 = upY; mtx.n12 = frontY * cosinus;                 mtx.n13 = position.y;
    mtx.n20 = sideZ * cosinus - frontZ * sinus; mtx.n21 = upZ; mtx.n22 = sideZ * sinus + frontZ * cosinus; mtx.n23 = position.z;
    for(u32 i = 0; i < 2; ++i) {
        if(launchModel->scnMdlEx[i] != nullptr) launchModel->scnMdlEx[i]->scnObj->SetMtx(nw4r::g3d::ScnObj::MTX_LOCAL, mtx);
    }
}

static void UpdateLaunchStar(Kart::Player& player) {
    const KMP::Manager* kmp = KMP::Manager::sInstance;
    if(launchModel == nullptr || kmp->cnptSection == nullptr || kmp->cnptSection->pointCount == 0) return;
    if(launchFrames > 0) {
        if(--launchFrames == 0) LoadZone(launchTo);
        return;
    }
    if(!isLaunchReady) {
        if(CountPressed() < switchCount) return;
        isLaunchReady = true;
        launchModel->ToggleVisible(true);
    }
    float sinus, cosinus;
    nw4r::math::SinCosFIdx(&sinus, &cosinus, static_cast<float>(spinFrame) * (256.0f / SPIN_FRAMES));
    Vec3 star = launch.position;
    star.y += LAUNCH_HEIGHT;
    PlaceLaunchStar(star, kmp->cnptSection->holdersArray[0]->raw->destPos, sinus, cosinus);
    Kart::Status& status = *player.pointers.kartStatus;
    if((status.bitfield0 & 0x10) != 0 || !IsNear(player.GetPosition(), launch.position, LAUNCH_RADIUS)) return;
    status.cnptId = 0;
    status.bitfield1 |= 0x8; //"first frame of cannon": the game does the rest
    launchFrames = LAUNCH_FRAMES;
}

static void UpdateSwitches() {
    if(zoneSwitchCount == 0 || !IsActive()) return;
    if(messageFrames > 0 && --messageFrames == 0) {
        const bool isLast = message == MESSAGE_DONE && launchModel != nullptr && CountPressed() >= switchCount;
        if(isLast) Show(MESSAGE_LAUNCH_STAR, 6 * FPS);
        else message = MESSAGE_NONE;
    }
    if(!Raceinfo::sInstance->IsAtLeastStage(RACESTAGE_RACE)) return;
    Item::Manager* items = Item::Manager::sInstance;
    if(items == nullptr || items->players[0].kartPlayer == nullptr) return;
    const Vec3& kart = items->players[0].kartPlayer->GetPosition();
    if(++spinFrame >= SPIN_FRAMES) spinFrame = 0;

    for(u32 i = 0; i < zoneSwitchCount; ++i) {
        ZoneSwitch& cur = zoneSwitches[i];
        const bool isPressed = IsPressed(cur.data->id);
        const bool isTouched = IsNear(kart, cur.data->position, SWITCH_RADIUS);
        if(!isTouched) cur.mustLeave = false;
        if(running == nullptr && !isPressed && !cur.mustLeave && isTouched) Start(cur, kart, items->players[0]);
        const float wanted = (isPressed || running == &cur) ? FLAT_SCALE : 1.0f;
        if(cur.height == wanted) continue;
        cur.height += wanted < cur.height ? -0.15f : 0.05f;
        const float left = wanted - cur.height;
        if(left > -0.05f && left < 0.05f) cur.height = wanted;
        else if(cur.height < FLAT_SCALE) cur.height = FLAT_SCALE;
        Place(*cur.model, cur.data->position, 0.0f, 1.0f, cur.height);
    }
    if(running != nullptr) UpdateRunning(items->players[0]);
    UpdateLaunchStar(*items->players[0].kartPlayer);
}
static RaceFrameHook UpdateSwitchesHook(UpdateSwitches);

/*THE TEXT, top of the screen*/
class SwitchText : public CtrlRaceBase {
public:
    static u32 Count() { //the page is built before the objects: looks at the list
        if(!IsSelectedOffline()) return 0;
        for(u32 i = 0; i < switchCount; ++i) if(IsHere(switches[i])) return 1;
        return 0;
    }
    static void Create(Page& page, u32 index, u32) {
        SwitchText* text = new SwitchText;
        page.AddControl(index, *text, 0);
        text->Load();
    }
    nw4r::lyt::Pane* GetPane() const override { return this->textBox; } //the game fades it with the race's other controls
    void OnUpdate() override {
        this->UpdatePausePosition();
        u32 numbers[3] = { 0, 0, 0 };
        u32 bmgId = 0;
        if(message == MESSAGE_RUNNING && running != nullptr) {
            const Switch& cur = *running->data;
            bmgId = cur.bmgId != 0 ? cur.bmgId : BMG_KINDS[cur.kind];
            numbers[0] = pointsTaken;
            numbers[1] = cur.pointCount;
            numbers[2] = (framesLeft + FPS - 1) / FPS;
            if(cur.kind == KIND_FLAG || cur.kind == KIND_CATCH || cur.kind == KIND_BRIDGE) numbers[0] = static_cast<u32>(targetDistance / 500.0f) * 5; //in steps of 5
            else if(cur.kind == KIND_SPEED) numbers[0] = cur.speed;
            else if(cur.kind == KIND_GOOMBAS) numbers[1] = goombaCount;
            else if(cur.kind == KIND_BOSS) numbers[1] = BOSS_LIVES;
            else if(cur.kind == KIND_LAPS) {
                numbers[0] = pointsTaken == 0 ? 1 : (pointsTaken - 1) / cur.pointCount + 1;
                numbers[1] = cur.speed;
            }
        }
        else if(message == MESSAGE_DONE) {
            bmgId = BMG_DONE;
            numbers[0] = CountPressed();
            numbers[1] = switchCount;
        }
        else if(message == MESSAGE_TIME_UP) bmgId = BMG_TIME_UP;
        else if(message == MESSAGE_TOO_SLOW) bmgId = BMG_TOO_SLOW;
        else if(message == MESSAGE_GOT_AWAY) bmgId = BMG_GOT_AWAY;
        else if(message == MESSAGE_LEFT_BRIDGE) bmgId = BMG_LEFT_BRIDGE;
        else if(message == MESSAGE_LAUNCH_STAR) bmgId = BMG_LAUNCH_STAR;
        if(bmgId == this->shownId && numbers[0] == this->shown[0] && numbers[1] == this->shown[1] && numbers[2] == this->shown[2]) return;
        if((bmgId == 0) != (this->shownId == 0)) this->SetPaneVisibility("TextBox_00", bmgId != 0);
        this->shownId = bmgId;
        Text::Info info;
        for(u32 i = 0; i < 3; ++i) this->shown[i] = info.intToPass[i] = numbers[i];
        if(bmgId != 0) this->SetMessage(bmgId, &info);
    }
private:
    enum { BMG_DONE = 0x2927, BMG_TIME_UP = 0x2928, BMG_TOO_SLOW = 0x292e, BMG_GOT_AWAY = 0x292f, BMG_LEFT_BRIDGE = 0x2956, BMG_LAUNCH_STAR = 0x2957 };
    static const u16 BMG_KINDS[KIND_COUNT];
    void Load() {
        this->hudSlotId = 0;
        this->shownId = 0;
        for(u32 i = 0; i < 3; ++i) this->shown[i] = 0;
        ControlLoader loader(this);
        loader.Load("game_image", "CTInfo", "CTInfo", nullptr);
        for(u32 i = 0; i < 4; ++i) { //top centre: CTInfo is for the bottom of the screen
            this->positionAndscale[i].position.x = 110.0f;
            this->positionAndscale[i].position.y = 76.0f;
        }
        this->textBox = this->layout.GetPaneByName("TextBox_00");
        this->SetPaneVisibility("TextBox_00", false);
    }
    nw4r::lyt::Pane* textBox;
    u32 shownId;
    u32 shown[3];
};
const u16 SwitchText::BMG_KINDS[KIND_COUNT] = { 0x2926, 0x292a, 0x292b, 0x292c, 0x292d, 0x2950, 0x2951, 0x2952, 0x2955 };
static UI::CustomCtrlBuilder SwitchTextBuilder(SwitchText::Count, SwitchText::Create);

}//namespace FreeRoam
}//namespace Pulsar
