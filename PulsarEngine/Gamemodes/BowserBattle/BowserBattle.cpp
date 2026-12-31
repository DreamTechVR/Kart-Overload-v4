#include <kamek.hpp>
#include <core/nw4r/math.hpp>
#include <MarioKartWii/3D/Camera/CameraMgr.hpp>
#include <MarioKartWii/Input/InputManager.hpp>
#include <MarioKartWii/3D/Model/ModelDirector.hpp>
#include <MarioKartWii/Archive/ArchiveMgr.hpp>
#include <MarioKartWii/CourseMgr.hpp>
#include <MarioKartWii/Item/ItemManager.hpp>
#include <MarioKartWii/Kart/KartManager.hpp>
#include <MarioKartWii/Kart/KartPlayer.hpp>
#include <MarioKartWii/Race/RaceData.hpp>
#include <MarioKartWii/Race/RaceInfo/RaceInfo.hpp>
#include <MarioKartWii/RKNet/RKNetController.hpp>
#include <MarioKartWii/UI/Page/Menu/BattleModeSelect.hpp>
#include <MarioKartWii/UI/Page/RaceHUD/RaceHUD.hpp>
#include <MarioKartWii/UI/Section/SectionMgr.hpp>
#include <MarioKartWii/System/random.hpp>
#include <PulsarSystem.hpp>
#include <Gamemodes/BowserBattle/BowserBattle.hpp>
#include <Gamemodes/BowserBattle/BowserPose.hpp>
#include <Gamemodes/FreeRoam/FreeRoam.hpp>
#include <Gamemodes/ItemRain/ItemRain.hpp>
#include <UI/CtrlRaceBase/CustomCtrlRaceBase.hpp>

extern "C" void mkwroUpdateAllCameras(); //CameraLink::UpdateAllCameras
extern "C" void* mkwroFallingPiece(void* piece, const void* gobjHolder); //VolcanoPiece::VolcanoPiece
extern "C" int mkwroBattleClick(Pages::BattleModeSelect*, PushButton&, u32); //BattleModeSelect::OnButtonClick
extern "C" void mkwroBattleSelect(Pages::BattleModeSelect*, PushButton&, u32); //BattleModeSelect::OnExternalButtonSelect
extern "C" int mkwroBalloonCanEnd(GMDataBalloonBattle*);
extern "C" void mkwroSetMovieRect(PushButton*, const char* pane, float left, float right, float top, float bottom);

namespace Pulsar {
namespace BowserBattle {

bool selected = false;

enum { MAX_KARTS = 12, FPS = 60, ROUND_SECONDS = 120 };
enum { BUTTON_BOWSER = 3, BMG_BUTTON = 0x2970, BMG_BOTTOM = 0x2971, BMG_COUNT = 0x2972, BMG_WON = 0x2973, BMG_LOST = 0x2974, BMG_HOW = 0x2975 };
enum {
    SOUND_STEP = 0x241,     //SE_CC_DOSSUN_MV_GND
    SOUND_SLAM = 0x243,     //SE_CC_DOSSUN_GND
    SOUND_SLAM_BIG = 0x11d, //SE_ITM_POW_1
    SOUND_HIT = 0x1a4,      //SE_VCL_DMG_PRESS
    SOUND_WON = 0xdd,       //SE_RSLT_NEW_RECORD
    SOUND_LOST = 0xe4,      //SE_RC_ITEM_DECIDE_MISS
    VOICE_SWING = 0xcdb,    //VO_KP_ATK
    VOICE_HIT = 0xce4,      //VO_KP_JP_ACT
    VOICE_MISS = 0xcf6      //VO_KP_STR_FAIL
};

//Sizes. Bowser's model is about 200 tall, a kart about 200 wide
static const float SCALE = 10.0f;
static const float REACH = 235.0f * SCALE;       //from his feet to the middle of the hammer's head when it lands
static const float RADIUS_SMALL = 58.0f * SCALE; //what the hammer hits: straight away, and raised for as long as it grows
static const float RADIUS_BIG = 88.0f * SCALE;
static const float HAMMER_RADIUS = 54.0f;        //of the model
static const float HAMMER_HALF = 44.0f;
static const float KART_RADIUS = 60.0f;
static const float TARGET_SPEED = 150.0f;        //units per frame; a kart does about 80
static const float TARGET_SPEED_RAISED = 95.0f;
static const float WALK_SPEED = 135.0f;
static const float CAMERA_AHEAD = 0.75f;         //it looks at this part of the way from him to the target
static const float PARK_HEIGHT = 30000.0f;       //the player's own kart waits above the arena, out of sight
static const float AWAY = 200000.0f;             //smashed karts

enum State { STATE_WAIT, STATE_WALK, STATE_RAISE, STATE_SLAM, STATE_STUCK, STATE_OVER };
enum { GROW_FRAMES = 60, SLAM_FRAMES = 9, MISS_FRAMES = 60, HIT_FRAMES = 30, MIN_RAISE_FRAMES = 10, SMASHED_FRAMES = 80, WAVE_FRAMES = 18, HOW_FRAMES = 8 * FPS };

struct Battle {
    State state;
    u32 stateFrames;
    u32 framesLeft;
    u32 raceFrames;
    u32 clock;
    u32 smashed, runners;
    u8 smashedFrames[MAX_KARTS]; //0 = still driving
    bool isWon;
    bool isLeaving;
    u16 lastButtons;

    Vec3 position;   //his feet
    float faceX, faceZ; //the way he looks
    float walk, walkAmount;
    Vec3 target;     //on the ground
    float charge;    //0 to 1
    float raised, slammed; //of the poses
    float mouth;
    float camX, camZ; //the way the camera looks, flat
    Vec3 focus;
    float shake;
    u32 waveFrames;
    Vec3 wavePosition;
    float waveRadius;
};
static Battle battle;
static bool isReady = false;

static ModelDirector* bowser = nullptr;
static ModelDirector* head = nullptr;
static ModelDirector* handle = nullptr;
static ModelDirector* circle = nullptr;
static ModelDirector* shadow = nullptr;
static ModelDirector* ownShadow = nullptr;
static ModelDirector* wave = nullptr;
static ModelDirector* marks[MAX_KARTS]; //the arrows above the karts still driving
static Mat bind[BONE_COUNT];
static u16 boneIds[BONE_COUNT];
static Mat pose[BONE_COUNT]; //in the world
static bool hasPose = false;

static bool IsScenario(const RacedataScenario& scenario) {
    return scenario.settings.gamemode == MODE_BATTLE && scenario.settings.gametype == GAMETYPE_DEFAULT && scenario.localPlayerCount <= 1;
}

bool IsSelectedOffline() {
    if(!selected) return false;
    const RKNet::Controller* net = RKNet::Controller::sInstance;
    if(net != nullptr && net->roomType != RKNet::ROOMTYPE_NONE) return false;
    const Racedata* racedata = Racedata::sInstance;
    return racedata != nullptr && IsScenario(racedata->menusScenario);
}

bool IsActive() {
    return IsSelectedOffline() && Raceinfo::sInstance != nullptr && IsScenario(Racedata::sInstance->racesScenario);
}

//The button skips the character page, where the game picks the computer players' characters and karts: 11 different ones, not Bowser
static void PickRacers(RacedataScenario& menus) {
    enum { CHARACTERS = 24 };
    static const u8 weights[CHARACTERS] = { 1, 0, 2, 2, 0, 0, 0, 1, 0, 2, 1, 2, 0, 0, 0, 1, 1, 1, 1, 2, 1, 2, 2, 2 }; //Mario to Rosalina: 0 small, 1 medium, 2 large
    Random random;
    u8 order[CHARACTERS];
    u32 count = 0;
    for(u32 i = 0; i < CHARACTERS; ++i) if(i != BOWSER) order[count++] = i;
    for(u32 i = 1; i < MAX_KARTS; ++i) {
        const u32 pick = random.NextLimited(count);
        const u8 character = order[pick];
        order[pick] = order[--count];
        RacedataPlayer& player = menus.players[i];
        player.characterId = static_cast<CharacterId>(character);
        player.kartId = static_cast<KartId>((random.NextLimited(2) == 0 ? STANDARD_KART_S : STANDARD_BIKE_S) + weights[character]); //battles only have these two, in the teams' colours
        player.team = i % 2 == 0 ? TEAM_RED : TEAM_BLUE; //only so that the computer players drive after each other
    }
    menus.players[0].characterId = BOWSER;
    menus.players[0].kartId = STANDARD_KART_L;
    menus.players[0].team = TEAM_RED;
}

void SetScenario(RacedataScenario& menus) {
    if(!IsSelectedOffline()) return;
    PickRacers(menus);
}

/*DRAWING*/
static void SetMatrix(ModelDirector& model, const Mat& m, float x, float y, float z) { //x, y, z: scale
    nw4r::math::MTX34 mtx;
    mtx.n00 = m.r[0][0] * x; mtx.n01 = m.r[0][1] * y; mtx.n02 = m.r[0][2] * z; mtx.n03 = m.t.x;
    mtx.n10 = m.r[1][0] * x; mtx.n11 = m.r[1][1] * y; mtx.n12 = m.r[1][2] * z; mtx.n13 = m.t.y;
    mtx.n20 = m.r[2][0] * x; mtx.n21 = m.r[2][1] * y; mtx.n22 = m.r[2][2] * z; mtx.n23 = m.t.z;
    for(u32 i = 0; i < 2; ++i) if(model.scnMdlEx[i] != nullptr) model.scnMdlEx[i]->scnObj->SetMtx(nw4r::g3d::ScnObj::MTX_LOCAL, mtx);
}

static void Lay(ModelDirector* model, const Vec3& position, float radius) { //flat on the ground; the models have a radius of 100
    if(model == nullptr) return;
    model->ToggleVisible(radius > 0.0f);
    if(radius <= 0.0f) return;
    Mat m;
    for(u32 row = 0; row < 3; ++row) for(u32 col = 0; col < 3; ++col) m.r[row][col] = row == col ? 1.0f : 0.0f;
    m.t = position;
    SetMatrix(*model, m, radius * 0.01f, 1.0f, radius * 0.01f);
}

static ModelDirector* CreateModel(const char* brresName, const char* name) {
    nw4r::g3d::ResFile file;
    file.data = nullptr;
    ModelDirector::BindBRRES(file, ARCHIVE_HOLDER_COMMON, brresName);
    if(file.data == nullptr || !ModelDirector::MdlExists(name, file)) return nullptr;
    ModelDirector* model = new ModelDirector(0, 0);
    model->LoadNoAnm(name, file, nullptr);
    model->ToggleVisible(false);
    return model;
}

//Bowser's own model, from the kart file the player got for being Bowser
static void CreateBowser() {
    const Kart::Manager* karts = Kart::Manager::sInstance;
    if(karts == nullptr) return;
    DriverController* driver = karts->GetKartPlayer(0)->pointers.driverController;
    if(driver == nullptr || driver->driverModelBRRES.data == nullptr) return;
    nw4r::g3d::ResFile file = driver->driverModelBRRES;
    const nw4r::g3d::ResMdl mdl = ModelDirector::GetResMdl("model", file);
    if(mdl.data == nullptr) return;
    for(u32 i = 0; i < BONE_COUNT; ++i) {
        const nw4r::g3d::ResNode node = mdl.GetResNode(BONE_NAMES[i]);
        if(node.data == nullptr) return; //a costume with other bones
        const float* mtx = reinterpret_cast<const float*>(&node.data->modelMtx);
        for(u32 row = 0; row < 3; ++row) for(u32 col = 0; col < 3; ++col) bind[i].r[row][col] = mtx[row * 4 + col];
        bind[i].t = Vec3(mtx[3], mtx[7], mtx[11]);
        boneIds[i] = node.data->matId;
    }
    bowser = new ModelDirector(0, 0);
    bowser->LoadNoAnm("model", file, nullptr);
    bowser->ToggleVisible(false);
}

void CreateObjects() {
    bowser = head = handle = circle = shadow = ownShadow = wave = nullptr;
    for(u32 i = 0; i < MAX_KARTS; ++i) marks[i] = nullptr;
    isReady = false;
    hasPose = false;
    if(!IsSelectedOffline()) return;
    CreateBowser();
    if(bowser == nullptr) return;
    shadow = CreateModel("bb_shadow.brres", "bb_shadow");
    ownShadow = CreateModel("bb_shadow.brres", "bb_shadow");
    circle = CreateModel("bb_circle.brres", "bb_circle");
    wave = CreateModel("bb_wave.brres", "bb_wave");
    head = CreateModel("bb_head.brres", "bb_head");
    handle = CreateModel("bb_handle.brres", "bb_handle");
    const u32 count = Racedata::sInstance->racesScenario.playerCount;
    for(u32 i = 1; i < count && i < MAX_KARTS; ++i) marks[i] = CreateModel("bb_mark.brres", "bb_mark");
}

void PlaceBones() {
    if(!hasPose || bowser == nullptr) return;
    for(u32 i = 0; i < 2; ++i) {
        const EGG::ScnMdlEx* drawn = bowser->scnMdlEx[i];
        if(drawn == nullptr) continue;
        float (*world)[3][4] = *reinterpret_cast<float (**)[3][4]>(reinterpret_cast<u8*>(drawn->scnObj) + 0xec); //ScnMdlSimple's world matrices
        if(world == nullptr) continue;
        for(u32 bone = 0; bone < BONE_COUNT; ++bone) {
            float (&dest)[3][4] = world[boneIds[bone]];
            const Mat& from = pose[bone];
            for(u32 row = 0; row < 3; ++row) for(u32 col = 0; col < 3; ++col) dest[row][col] = from.r[row][col];
            dest[0][3] = from.t.x;
            dest[1][3] = from.t.y;
            dest[2][3] = from.t.z;
        }
    }
}

/*THE BATTLE*/
static void PlaySound(u32 soundId) {
    Pages::RaceHUD* page = Pages::RaceHUD::sInstance;
    if(page != nullptr) page->PlaySound(static_cast<SoundIDs>(soundId), -1);
}

static const u32 FLOORS = 0x3ff | 1 << KCL_MOVING_WATER | 1 << KCL_HALFPIPE | 1 << KCL_MOVING_ROAD | 1 << KCL_STICKY_ROAD | 1 << KCL_ROAD2 | 1 << KCL_ROULETTE_MOVING_ROAD;

//The height of the ground under a point, looking down from a little above
static bool FindGround(float x, float z, float from, float& height) {
    static const float BALL = 100.0f, STEP = 150.0f;
    CourseMgr* course = CourseMgr::sInstance;
    if(course == nullptr) return false;
    Vec3 previous(x, from + 900.0f, z);
    for(u32 i = 0; i < 18; ++i) {
        const Vec3 position(x, previous.y - STEP, z);
        CollisionInfo info; //IsColliding empties it; its own Init would allocate
        info.objInfo = nullptr;
        KCLTypeHolder type;
        if(course->IsColliding(position, previous, static_cast<KCLBitfield>(FLOORS), &info, &type, 0, BALL)) {
            height = position.y - BALL + info.minDistInAllDir.y + info.maxDistInAllDir.y;
            return true;
        }
        previous = position;
    }
    return false;
}

static float Clamp(float value, float low, float high) { return value < low ? low : value > high ? high : value; }

static void SetState(State state) {
    battle.state = state;
    battle.stateFrames = 0;
}

static float GetRadius() { return RADIUS_SMALL + (RADIUS_BIG - RADIUS_SMALL) * battle.charge; }

//Keeps a kart where it is put, with no speed
static void HoldKart(const Kart::Player& kart, const Vec3& position) {
    Kart::Physics& physics = *kart.pointers.kartBody->kartPhysicsHolder->physics;
    const Vec3 zero(0.0f, 0.0f, 0.0f);
    physics.position = position;
    physics.speed0 = zero;
    physics.speed2 = zero;
    physics.speed3 = zero;
    physics.speed = zero;
    physics.engineSpeed = zero;
    kart.pointers.kartMovement->engineSpeed = 0.0f;
}

//The game's own battle underneath never ends by itself. Set in its table from here, without an address: the tables are elsewhere on every disc
static bool CanBattleEnd(GMDataBalloonBattle* data) { return !IsActive() && mkwroBalloonCanEnd(data) != 0; }

static void Start() {
    (*reinterpret_cast<void***>(Raceinfo::sInstance->gamemodeData))[0x8 / 4] = reinterpret_cast<void*>(CanBattleEnd);
    memset(&battle, 0, sizeof(Battle));
    const u32 count = Racedata::sInstance->racesScenario.playerCount;
    Vec3 middle(0.0f, 0.0f, 0.0f);
    u32 karts = 0;
    for(u32 i = 1; i < count && i < MAX_KARTS; ++i) {
        middle = Add(middle, Kart::Manager::sInstance->GetKartPlayer(i)->GetPosition(), 1.0f);
        ++karts;
    }
    battle.runners = karts;
    if(karts != 0) middle = Vec3(middle.x / karts, middle.y / karts, middle.z / karts);
    FindGround(middle.x, middle.z, middle.y, middle.y);
    battle.position = middle;
    battle.faceZ = battle.camZ = -1.0f;
    battle.target = Vec3(middle.x, middle.y, middle.z - REACH);
    FindGround(battle.target.x, battle.target.z, middle.y, battle.target.y);
    battle.focus = Add(middle, Add(battle.target, middle, -1.0f), CAMERA_AHEAD);
    battle.framesLeft = ROUND_SECONDS * FPS;
    SetState(STATE_WAIT);
    isReady = true;
}

static bool IsProtected(const Kart::Player& kart) {
    const Kart::Status& status = *kart.pointers.kartStatus;
    return (status.bitfield1 & 0x80000000) != 0 || (status.bitfield2 & 0x08008000) != 0; //Star, Mega or Bullet
}

static void Slam() {
    const float radius = GetRadius();
    u32 hits = 0;
    for(u32 i = 1; i <= battle.runners; ++i) {
        if(battle.smashedFrames[i] != 0) continue;
        const Kart::Player& kart = *Kart::Manager::sInstance->GetKartPlayer(i);
        const Vec3 way = Add(kart.GetPosition(), battle.target, -1.0f);
        const float reach = radius + KART_RADIUS;
        if(way.x * way.x + way.z * way.z > reach * reach || way.y > 900.0f || way.y < -900.0f) continue;
        if(IsProtected(kart)) continue;
        DamageType applied;
        kart.pointers.kartDamage->SetDamage(SQUISH_THWOMP, 0, true, &applied, 0xc, 0);
        battle.smashedFrames[i] = 1;
        ++battle.smashed;
        ++hits;
    }
    battle.shake = 1.0f;
    battle.waveFrames = WAVE_FRAMES;
    battle.wavePosition = battle.target;
    battle.waveRadius = radius;
    PlaySound(SOUND_SLAM);
    PlaySound(SOUND_SLAM_BIG);
    if(hits != 0) PlaySound(SOUND_HIT);
    PlaySound(hits != 0 ? VOICE_HIT : VOICE_MISS);
    SetState(STATE_STUCK);
    battle.stateFrames = hits != 0 ? MISS_FRAMES - HIT_FRAMES : 0; //a miss leaves the hammer stuck for longer
}

static void MoveTarget(const Input::State& input, float speed) {
    //The stick, seen from the camera
    float x = input.stick.x, z = input.stick.z;
    const float length = Root(x * x + z * z);
    if(length < 0.15f) return;
    if(length > 1.0f) { x /= length; z /= length; }
    const float moveX = (-battle.camZ * x + battle.camX * z) * speed;
    const float moveZ = (battle.camX * x + battle.camZ * z) * speed;
    Vec3 next = battle.target;
    if(FindGround(next.x + moveX, next.z + moveZ, next.y, next.y)) {
        next.x += moveX;
        next.z += moveZ;
    }
    else if(FindGround(next.x + moveX, next.z, next.y, next.y)) next.x += moveX; //along the edge
    else if(FindGround(next.x, next.z + moveZ, next.y, next.y)) next.z += moveZ;
    battle.target = next;
    //The camera comes round slowly, the way the stick goes
    float s, c;
    SinCos(x * 0.014f, s, c);
    const float camX = battle.camX * c - battle.camZ * s;
    battle.camZ = battle.camZ * c + battle.camX * s;
    battle.camX = camX;
}

//He turns to the target and keeps it at the hammer's reach
static void MoveBowser(float speed) {
    Vec3 way = Add(battle.target, battle.position, -1.0f);
    way.y = 0.0f;
    const float distance = Root(Dot(way, way));
    float moved = 0.0f;
    if(distance > 1.0f) {
        const float x = way.x / distance, z = way.z / distance;
        //Turning: at most about 9 degrees per frame
        const float cross = battle.faceZ * x - battle.faceX * z, dot = battle.faceX * x + battle.faceZ * z;
        float angle = dot > 0.0f ? cross : (cross < 0.0f ? -1.0f : 1.0f);
        angle = Clamp(angle * 0.35f, -0.16f, 0.16f);
        float s, c;
        SinCos(angle, s, c);
        const Vec3 face = Normalized(Vec3(battle.faceX * c + battle.faceZ * s, 0.0f, battle.faceZ * c - battle.faceX * s));
        battle.faceX = face.x;
        battle.faceZ = face.z;
        moved = Clamp((distance - REACH) * 0.25f, -speed, speed);
        if(moved > -4.0f && moved < 4.0f) moved = 0.0f;
        battle.position.x += x * moved;
        battle.position.z += z * moved;
        float height;
        if(FindGround(battle.position.x, battle.position.z, battle.position.y, height)) battle.position.y += (height - battle.position.y) * 0.2f;
    }
    const float absolute = moved < 0.0f ? -moved : moved;
    battle.walkAmount += (Clamp(absolute / 60.0f, 0.0f, 1.0f) - battle.walkAmount) * 0.2f;
    if(absolute > 0.0f) {
        const float before = battle.walk;
        battle.walk += moved * (3.14159265f / (72.0f * SCALE));
        if(battle.walk > 6.2831853f) battle.walk -= 6.2831853f;
        if(battle.walk < 0.0f) battle.walk += 6.2831853f;
        //A foot comes down at a quarter and at three quarters
        const float quarter = 1.5707963f;
        if(((before < quarter) != (battle.walk < quarter) || (before < 3.0f * quarter) != (battle.walk < 3.0f * quarter)) && battle.walkAmount > 0.4f) {
            PlaySound(SOUND_STEP);
            if(battle.shake < 0.18f) battle.shake = 0.18f;
        }
    }
    else if(battle.walkAmount < 0.02f) battle.walk = 0.0f;
}

static void Approach(float& value, float to, float step) {
    if(value < to) { value += step; if(value > to) value = to; }
    else { value -= step; if(value < to) value = to; }
}

static void DrawBattle() {
    PoseKey up, key;
    MixKeys(up, KEY_IDLE, KEY_RAISED, battle.raised);
    MixKeys(key, up, KEY_SLAM, battle.slammed);
    Mat local[BONE_COUNT];
    Vec3 grip;
    MakePose(local, bind, key, battle.walk, battle.walkAmount, grip);

    Mat base; //his size, place and direction
    base.r[0][0] = battle.faceZ * SCALE;  base.r[0][1] = 0.0f;  base.r[0][2] = battle.faceX * SCALE;
    base.r[1][0] = 0.0f;                  base.r[1][1] = SCALE; base.r[1][2] = 0.0f;
    base.r[2][0] = -battle.faceX * SCALE; base.r[2][1] = 0.0f;  base.r[2][2] = battle.faceZ * SCALE;
    base.t = battle.position;
    for(u32 i = 0; i < BONE_COUNT; ++i) {
        for(u32 row = 0; row < 3; ++row) for(u32 col = 0; col < 3; ++col)
            pose[i].r[row][col] = base.r[row][0] * local[i].r[0][col] + base.r[row][1] * local[i].r[1][col] + base.r[row][2] * local[i].r[2][col];
        pose[i].t = Add(base.t, Rotate(base, local[i].t), 1.0f);
    }
    SetMatrix(*bowser, base, 1.0f, 1.0f, 1.0f);
    hasPose = true;
    bowser->ToggleVisible(true);

    //The hammer: out of his hand, but it lands exactly on the target
    const float size = GetRadius() / RADIUS_SMALL * (RADIUS_SMALL / HAMMER_RADIUS);
    const Vec3 hand = Add(base.t, Rotate(base, grip), 1.0f);
    const Vec3 way = Normalized(Rotate(base, key.handle));
    Vec3 middle = Add(hand, way, 150.0f * SCALE);
    const Vec3 landing(battle.target.x, battle.target.y + HAMMER_HALF * size, battle.target.z);
    middle = Add(middle, Add(landing, middle, -1.0f), battle.slammed);
    const Vec3 stick = Add(middle, hand, -1.0f);
    const float length = Root(Dot(stick, stick));
    Mat m;
    const Vec3 z = Normalized(stick);
    Vec3 x(battle.faceZ, 0.0f, -battle.faceX); //his left
    x = Normalized(Add(x, z, -Dot(x, z)));
    Vec3 y = Cross(z, x);
    m.r[0][0] = x.x; m.r[0][1] = y.x; m.r[0][2] = z.x;
    m.r[1][0] = x.y; m.r[1][1] = y.y; m.r[1][2] = z.y;
    m.r[2][0] = x.z; m.r[2][1] = y.z; m.r[2][2] = z.z;
    m.t = Add(hand, z, -25.0f * SCALE);
    if(handle != nullptr) {
        SetMatrix(*handle, m, SCALE, SCALE, (length + 25.0f * SCALE) * 0.01f);
        handle->ToggleVisible(true);
    }
    if(head != nullptr) {
        const float flat = battle.slammed * battle.slammed; //level when it lands
        y = Normalized(Add(y, Add(Vec3(0.0f, 1.0f, 0.0f), y, -1.0f), flat));
        const Vec3 forward = Normalized(Add(z, y, -Dot(z, y)));
        x = Cross(y, forward);
        m.r[0][0] = x.x; m.r[0][1] = y.x; m.r[0][2] = forward.x;
        m.r[1][0] = x.y; m.r[1][1] = y.y; m.r[1][2] = forward.y;
        m.r[2][0] = x.z; m.r[2][1] = y.z; m.r[2][2] = forward.z;
        m.t = middle;
        SetMatrix(*head, m, size, size, size);
        head->ToggleVisible(true);
    }

    //The arrows bob and turn above the karts, which are small from up here
    float turn, turnCos;
    SinCos(battle.clock * 0.07f, turn, turnCos);
    for(u32 i = 1; i <= battle.runners; ++i) {
        if(marks[i] == nullptr) continue;
        const bool isShown = battle.smashedFrames[i] == 0;
        marks[i]->ToggleVisible(isShown);
        if(!isShown) continue;
        m.r[0][0] = turnCos; m.r[0][1] = 0.0f; m.r[0][2] = turn;
        m.r[1][0] = 0.0f;    m.r[1][1] = 1.0f; m.r[1][2] = 0.0f;
        m.r[2][0] = -turn;   m.r[2][1] = 0.0f; m.r[2][2] = turnCos;
        m.t = Add(Kart::Manager::sInstance->GetKartPlayer(i)->GetPosition(), Vec3(0.0f, 1.0f, 0.0f), 300.0f + turn * 60.0f);
        SetMatrix(*marks[i], m, 1.8f, 1.8f, 1.8f);
    }

    const bool isAiming = battle.state == STATE_WAIT || battle.state == STATE_WALK || battle.state == STATE_RAISE || battle.state == STATE_SLAM;
    Lay(circle, Add(battle.target, Vec3(0.0f, 1.0f, 0.0f), 35.0f), isAiming ? GetRadius() : 0.0f);
    Lay(ownShadow, Add(battle.position, Vec3(0.0f, 1.0f, 0.0f), 30.0f), 85.0f * SCALE);
    Lay(shadow, Add(battle.target, Vec3(0.0f, 1.0f, 0.0f), 25.0f), battle.raised > 0.05f && battle.state != STATE_OVER ? GetRadius() * battle.raised * 1.1f : 0.0f);
    const float spread = 1.0f - static_cast<float>(battle.waveFrames) / WAVE_FRAMES;
    Lay(wave, Add(battle.wavePosition, Vec3(0.0f, 1.0f, 0.0f), 45.0f), battle.waveFrames != 0 ? battle.waveRadius * (0.8f + spread) : 0.0f);
}

static void Leave(SectionId section) {
    if(battle.isLeaving) return;
    battle.isLeaving = true;
    SectionMgr* sectionMgr = SectionMgr::sInstance;
    sectionMgr->SetNextSection(section, 0);
    sectionMgr->RequestSceneChange(0, 0xFF);
}

static void Finish(bool isWon) {
    battle.isWon = isWon;
    battle.charge = 0.0f;
    SetState(STATE_OVER);
    PlaySound(isWon ? SOUND_WON : SOUND_LOST);
    PlaySound(isWon ? VOICE_HIT : VOICE_MISS);
}

static void Update() {
    if(!IsActive()) { isReady = false; hasPose = false; return; }
    if(bowser == nullptr || Kart::Manager::sInstance == nullptr) return;
    const Raceinfo& raceinfo = *Raceinfo::sInstance;
    if(!isReady) Start();
    Input::State& input = Kart::Manager::sInstance->GetKartPlayer(0)->pointers.kartMovement->GetControllerHolder().inputStates[0];
    //From the controller itself: when the time is up the game stops giving the kart the player's buttons
    const Input::Controller* controller = Input::Manager::sInstance->realControllerHolders[0].curController;
    const u16 buttons = controller != nullptr ? controller->inputState.buttonActions : 0;
    const bool isHeld = (buttons & 1) != 0, isPressed = isHeld && (battle.lastButtons & 1) == 0, isBack = (buttons & 2) != 0 && (battle.lastButtons & 2) == 0;
    battle.lastButtons = buttons;
    ++battle.stateFrames;
    ++battle.clock;

    const bool isStarted = raceinfo.IsAtLeastStage(RACESTAGE_RACE);
    if(battle.state == STATE_WAIT && isStarted) SetState(STATE_WALK);
    if(battle.state != STATE_WAIT && battle.state != STATE_OVER) {
        ++battle.raceFrames;
        if(battle.framesLeft != 0) --battle.framesLeft;
        if(battle.smashed >= battle.runners && battle.state == STATE_STUCK && battle.stateFrames > 40) Finish(true);
        else if(battle.framesLeft == 0 && battle.state != STATE_SLAM) Finish(battle.smashed >= battle.runners);
    }

    switch(battle.state) {
        case STATE_WAIT:
            MoveBowser(0.0f);
            break;
        case STATE_WALK:
            MoveTarget(input, TARGET_SPEED);
            MoveBowser(WALK_SPEED);
            Approach(battle.charge, 0.0f, 0.1f);
            if(isPressed) SetState(STATE_RAISE);
            break;
        case STATE_RAISE:
            MoveTarget(input, TARGET_SPEED_RAISED);
            MoveBowser(WALK_SPEED);
            Approach(battle.charge, 1.0f, 1.0f / GROW_FRAMES);
            if(isBack) SetState(STATE_WALK);
            else if(!isHeld && battle.stateFrames >= MIN_RAISE_FRAMES) {
                SetState(STATE_SLAM);
                PlaySound(VOICE_SWING);
            }
            break;
        case STATE_SLAM:
            MoveBowser(WALK_SPEED * 2.0f);
            if(battle.stateFrames >= SLAM_FRAMES) Slam();
            break;
        case STATE_STUCK:
            MoveBowser(0.0f);
            if(battle.stateFrames >= MISS_FRAMES) SetState(STATE_WALK);
            break;
        case STATE_OVER:
            MoveBowser(0.0f);
            if(battle.stateFrames > FPS) {
                if(isPressed) Leave(SECTION_P1BATTLE);
                else if(isBack) Leave(SECTION_SINGLE_P_FROM_MENU);
            }
            break;
    }
    Approach(battle.raised, battle.state == STATE_RAISE ? 1.0f : battle.state == STATE_OVER && battle.isWon ? 0.8f : battle.state == STATE_SLAM ? battle.raised : 0.0f, 0.1f);
    if(battle.state == STATE_SLAM) {
        const float t = static_cast<float>(battle.stateFrames) / SLAM_FRAMES;
        battle.slammed = t * t;
    }
    else if(battle.state == STATE_STUCK) battle.slammed = battle.stateFrames + 12 > MISS_FRAMES ? battle.slammed - 1.0f / 14 : 1.0f;
    else Approach(battle.slammed, 0.0f, 0.08f);
    if(battle.waveFrames != 0) --battle.waveFrames;
    battle.shake *= 0.86f;

    //The camera looks between him and the target
    const Vec3 between = Add(battle.position, Add(battle.target, battle.position, -1.0f), CAMERA_AHEAD);
    battle.focus = Add(battle.focus, Add(between, battle.focus, -1.0f), 0.12f);

    //The karts: his own waits above him, the smashed ones are taken away
    HoldKart(*Kart::Manager::sInstance->GetKartPlayer(0), Vec3(battle.position.x, battle.position.y + PARK_HEIGHT, battle.position.z));
    input.buttonActions = 0;
    input.buttonRaw = 0;
    input.stick.x = input.stick.z = 0.0f;
    input.motionControlFlick = 0;
    for(u32 i = 1; i <= battle.runners; ++i) {
        u8& frames = battle.smashedFrames[i];
        if(frames == 0) continue;
        if(frames < SMASHED_FRAMES) ++frames;
        else {
            HoldKart(*Kart::Manager::sInstance->GetKartPlayer(i), Vec3(AWAY, PARK_HEIGHT, AWAY + i * 1000.0f));
            Item::PlayerInventory& inventory = Item::Manager::sInstance->players[i].inventory;
            if(inventory.currentItemCount != 0) inventory.ClearAll();
        }
    }
    DrawBattle();
}
static RaceFrameHook UpdateHook(Update);

/*THE CAMERA*/
static void UpdateCameras() {
    mkwroUpdateAllCameras();
    if(!isReady || !IsActive()) return;
    RaceCameraMgr* mgr = RaceCameraMgr::sInstance;
    if(mgr == nullptr || mgr->cameraCount == 0) return;
    RaceCamera* camera = mgr->cameras[0];
    enum { FACE_FRAMES = 70, SWING_FRAMES = 110 };
    const float shake = battle.shake * 170.0f * ((battle.raceFrames & 2) != 0 ? 1.0f : -1.0f);
    //It starts low in front of his face, then swings round behind him
    float t = battle.clock <= FACE_FRAMES ? 0.0f : static_cast<float>(battle.clock - FACE_FRAMES) / SWING_FRAMES;
    if(t > 1.0f) t = 1.0f;
    t = t * t * (3.0f - 2.0f * t);
    const float ahead = 1.0f - 2.0f * t, side = 1.0f - ahead * ahead;
    const float sine = side > 0.0001f ? side * __frsqrte(side) : 0.0f;
    const float dirX = battle.camX * ahead + battle.camZ * sine, dirZ = battle.camZ * ahead - battle.camX * sine;
    const float back = (330.0f + 190.0f * t) * SCALE, up = (150.0f + 450.0f * t) * SCALE, look = (125.0f - 85.0f * t) * SCALE;
    const Vec3 focus = Add(battle.position, Add(battle.focus, battle.position, -1.0f), t);
    camera->position.x = focus.x + dirX * back;
    camera->position.y = focus.y + up + shake;
    camera->position.z = focus.z + dirZ * back;
    camera->targetPosition.x = focus.x;
    camera->targetPosition.y = focus.y + look + shake;
    camera->targetPosition.z = focus.z;
    camera->targetDir.x = 0.0f;
    camera->targetDir.y = 1.0f;
    camera->targetDir.z = 0.0f;
    camera->UpdateMatrix();
}
kmCall(0x8051b484, UpdateCameras);
kmCall(0x8051b5f0, UpdateCameras);
kmCall(0x8051b60c, UpdateCameras);

/*THE GAME'S OWN BATTLE underneath: never ends by itself, no score, two minutes on the clock*/

static u32 GetDuration(const u8* seconds) { return IsSelectedOffline() ? static_cast<u32>(ROUND_SECONDS) : *reinterpret_cast<const u16*>(seconds + 0x10); }
kmCall(0x80532bcc, GetDuration); //Raceinfo's constructor, balloons
kmWrite32(0x80532bd0, 0x5467043E); //its result, instead of the value read there

//Block Plaza's floor is in nine pieces that fall after one and two minutes, with him on them: here they stay
static void* CreateFallingPiece(void* piece, const void* gobjHolder) {
    mkwroFallingPiece(piece, gobjHolder);
    if(IsSelectedOffline()) {
        u32* times = reinterpret_cast<u32*>(static_cast<u8*>(piece) + 0x130); //in frames: shakes, falls, is gone
        times[0] = times[1] = times[2] = 0x3fffffff;
    }
    return piece;
}
kmCall(0x80803d5c, CreateFallingPiece); //bblock's constructor only

static int GetHUDControls() { return IsSelectedOffline() ? 0xe : 0x8ce; } //0x2 timer, 0x4 countdown, 0x8 map; not 0x40 item, 0x80 and 0x800 scores
kmBranch(0x80633940, GetHUDControls);

/*THE TEXT, top of the screen*/
class BowserText : public CtrlRaceBase {
public:
    static u32 Count() { return IsSelectedOffline() ? 1 : 0; }
    static void Create(Page& page, u32 index, u32) {
        BowserText* text = new BowserText;
        page.AddControl(index, *text, 0);
        text->Load();
    }
    nw4r::lyt::Pane* GetPane() const override { return this->textBox; }
    void OnUpdate() override {
        this->UpdatePausePosition();
        u32 bmgId = 0, numbers[2] = { 0, 0 };
        if(isReady && battle.state != STATE_WAIT) {
            if(battle.state == STATE_OVER) {
                bmgId = battle.isWon ? BMG_WON : BMG_LOST;
                numbers[0] = battle.runners - battle.smashed;
            }
            else {
                bmgId = battle.raceFrames < HOW_FRAMES && battle.smashed == 0 ? BMG_HOW : BMG_COUNT;
                numbers[0] = battle.smashed;
                numbers[1] = battle.runners;
            }
        }
        if(bmgId == this->shownId && numbers[0] == this->shown[0] && numbers[1] == this->shown[1]) return;
        if((bmgId == 0) != (this->shownId == 0)) this->SetPaneVisibility("TextBox_00", bmgId != 0);
        this->shownId = bmgId;
        Text::Info info;
        for(u32 i = 0; i < 2; ++i) this->shown[i] = info.intToPass[i] = numbers[i];
        if(bmgId != 0) this->SetMessage(bmgId, &info);
    }
private:
    void Load() {
        this->hudSlotId = 0;
        this->shownId = 0;
        this->shown[0] = this->shown[1] = 0;
        ControlLoader loader(this);
        loader.Load("game_image", "CTInfo", "CTInfo", nullptr);
        for(u32 i = 0; i < 4; ++i) { //top left, next to the clock
            this->positionAndscale[i].position.x = -80.0f;
            this->positionAndscale[i].position.y = 76.0f;
        }
        this->textBox = this->layout.GetPaneByName("TextBox_00");
        this->SetPaneVisibility("TextBox_00", false);
    }
    nw4r::lyt::Pane* textBox;
    u32 shownId;
    u32 shown[2];
};
static UI::CustomCtrlBuilder BowserTextBuilder(BowserText::Count, BowserText::Create);

/*THE BUTTON, on the battle mode page: Balloon Battle (0), Coin Runners (1), settings (2), Bowser Battle (3)*/
kmWrite32(0x80628bac, 0x38000004); //4 buttons instead of 3

static void OnButtonSelect(Pages::BattleModeSelect* page, PushButton& button, u32 hudSlotId) {
    if(button.buttonId != BUTTON_BOWSER) {
        mkwroBattleSelect(page, button, hudSlotId);
        return;
    }
    button.buttonId = 0;
    mkwroBattleSelect(page, button, hudSlotId);
    button.buttonId = BUTTON_BOWSER;
    page->bottomText->SetMessage(BMG_BOTTOM);
}

static void OnButtonClick(Pages::BattleModeSelect* page, PushButton& button, u32 hudSlotId) {
    selected = button.buttonId == BUTTON_BOWSER;
    if(!selected) {
        mkwroBattleClick(page, button, hudSlotId);
        return;
    }
    ItemRain::selected = false;
    FreeRoam::selected = false;
    RacedataScenario& menus = Racedata::sInstance->menusScenario;
    RacedataSettings& settings = menus.settings;
    settings.gamemode = MODE_BATTLE;
    settings.gametype = GAMETYPE_DEFAULT;
    settings.battleType = BATTLE_BALLOON;
    settings.engineClass = CC_50; //as the game's own
    settings.courseId = BLOCK_PLAZA;
    settings.raceNumber = 0;
    settings.modeFlags = (settings.modeFlags | 2) & ~1;
    PickRacers(menus);
    SectionParams* params = SectionMgr::sInstance->sectionParams;
    params->vsRaceNumber = 0;
    params->SetBattleArenas(BLOCK_PLAZA);
    page->ChangeSectionById(SECTION_P1BATTLE, button);
}

static void LoadBattleButton(PushButton& button, const char* folder, const char* ctr, const char* variant, u32 localPlayerField) {
    register u32 id;
    register Pages::BattleModeSelect* page;
    asm(mr id, r28;);
    asm(mr page, r27;);
    //The page's own handlers, set in the page itself: no addresses, the tables are elsewhere on every disc
    (*reinterpret_cast<void***>(page))[0x64 / 4] = reinterpret_cast<void*>(OnButtonSelect);
    reinterpret_cast<void**>(&page->onButtonClickHandler)[4] = reinterpret_cast<void*>(OnButtonClick); //table, page, then the function pointer's three words
    const bool isBowser = id == BUTTON_BOWSER;
    const bool isHidden = isBowser && SectionMgr::sInstance->sectionParams->localPlayerCount > 1;
    button.Load(folder, "PulBattle", isBowser ? "ButtonBowser" : variant, localPlayerField, 0, isHidden);
    if(isHidden) button.isHidden = true;
}
kmCall(0x8083b378, LoadBattleButton);

static void SetMovieRect(PushButton* button, const char* pane, float left, float right, float top, float bottom) {
    if(left >= 1.0f) { left = 0.0f; right = 0.5f; } //the film only has the game's own two modes
    mkwroSetMovieRect(button, pane, left, right, top, bottom);
}
kmCall(0x8083b3cc, SetMovieRect);

}//namespace BowserBattle
}//namespace Pulsar
