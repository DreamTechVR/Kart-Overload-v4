#include <kamek.hpp>
#include <MarioKartWii/3D/Model/ModelDirector.hpp>
#include <MarioKartWii/Archive/ArchiveMgr.hpp>
#include <MarioKartWii/Input/ControllerHolder.hpp>
#include <MarioKartWii/Item/ItemManager.hpp>
#include <MarioKartWii/Item/Obj/ItemObj.hpp>
#include <MarioKartWii/Kart/KartBody.hpp>
#include <MarioKartWii/Kart/KartPlayer.hpp>
#include <MarioKartWii/Race/RaceData.hpp>
#include <MarioKartWii/RKNet/RKNetController.hpp>
#include <PulsarSystem.hpp>
#include <Race/VR/HandItem.hpp>
#include <Race/VR/HandSync.hpp>

//Items in your hand, for the VR script (DolphinXR's first-person.lua as changed for this pack). The script writes where the
//player's right hand is and when it throws to a fixed place in low memory; without it nothing here does anything (no models are
//loaded, no item behaves differently), so a normal Wii or Dolphin plays exactly as before.
namespace Pulsar {
namespace VR {

struct ItemModel {
    ItemObjId objId;
    const char* brres;
    const char* mdl;
    float radius;   //half its widest side
    float centerY;  //its middle, from its own origin
    float size;     //half its widest side in the hand, meters
};

//Sizes from the models' own bounding boxes. The big ones (Bullet Bill, thundercloud, Blooper, Bowser's Shell) come out as small
//toys, everything else about as big as it looks on the road.
static const ItemModel itemModels[] = {
    { OBJ_GREEN_SHELL,     "koura_green.brres",       "koura_green",       42.0f,   0.0f, 0.10f },
    { OBJ_RED_SHELL,       "koura_red.brres",         "koura_red",         42.0f,   0.0f, 0.10f },
    { OBJ_BANANA,          "banana.brres",            "banana",            44.0f,   5.0f, 0.10f },
    { OBJ_MUSHROOM,        "kinoko.brres",            "kinoko",            29.0f,   0.0f, 0.08f },
    { OBJ_STAR,            "star.brres",              "star",              32.0f,   3.0f, 0.09f },
    { OBJ_BLUE_SHELL,      "togezo_koura.brres",      "togezo_koura",      48.0f,  10.0f, 0.11f },
    { OBJ_LIGHTNING,       "thunder.brres",           "thunder",           49.0f,  25.0f, 0.10f },
    { OBJ_FAKE_ITEM_BOX,   "itemBoxNiseRtpa.brres",   "itemBoxNiseMip",   113.0f,   0.0f, 0.10f },
    { OBJ_MEGA_MUSHROOM,   "big_kinoko.brres",        "big_kinoko",        52.0f,   0.0f, 0.11f },
    { OBJ_BOBOMB,          "bomb.brres",              "bomb",              47.0f,   3.0f, 0.10f },
    { OBJ_BLOOPER,         "gesso.brres",             "gesso",            160.0f,   7.0f, 0.11f },
    { OBJ_POW_BLOCK,       "pow_bloc.brres",          "pow_bloc",          40.0f,   0.0f, 0.09f },
    { OBJ_GOLDEN_MUSHROOM, "kinoko_p.brres",          "kinoko_p",          34.0f,   5.0f, 0.09f },
    { OBJ_BULLET_BILL,     "item_killer.brres",       "item_killer",       50.0f,   0.0f, 0.10f },
    { OBJ_THUNDER_CLOUD,   "kumo.brres",              "kumo",             156.0f,  25.0f, 0.11f },
    { OBJ_NONE,            "koura_koopa.brres",       "koura_koopa",      156.0f, 107.0f, 0.12f } //Bowser's Shell
};
enum { MODEL_COUNT = sizeof(itemModels) / sizeof(ItemModel), BOWSER_MODEL = MODEL_COUNT - 1, NO_MODEL = -1, STALE_FRAMES = 20 };

static ModelDirector* models[MODEL_COUNT];
static s32 shownModel = NO_MODEL;
static u32 lastTick = 0, staleFrames = STALE_FRAMES, lastThrow = 0;

//What the item button does while a throw is on its way
enum Button { BUTTON_YOURS, BUTTON_UP, BUTTON_DOWN };
static const Button singleSteps[] = { BUTTON_UP, BUTTON_DOWN, BUTTON_DOWN, BUTTON_DOWN, BUTTON_UP, BUTTON_UP };
static u32 throwFrame = 0, throwTime = 0; //0 = no throw
static bool isTriple = false;             //a triple has to be taken out first (one press), then the first one goes (another)
static Vec3 throwVelocity;                //in the world, units per frame
enum { TRIPLE_WAIT = 14, THROW_TIMEOUT = 40 };

//The game lets an item hit the one who threw it after 7 to 30 frames; from your hand it starts inside the kart, so that it has
//to be clear of it first
static Item::Obj* ownThrow = nullptr;
static u32 ownThrowAge = 0;
enum { THROWER_IS_SAFE = 0x20000, SAFE_FRAMES = 300 };

static float SquareRoot(float value) {
    if(value <= 0.0f) return 0.0f;
    float inverse = __frsqrte(value);
    for(u32 i = 0; i < 2; ++i) inverse *= 1.5f - 0.5f * value * inverse * inverse;
    return value * inverse;
}

static bool IsOffline() {
    const RKNet::Controller* net = RKNet::Controller::sInstance;
    return net == nullptr || net->roomType == RKNet::ROOMTYPE_NONE;
}

//Online the game tells the others an item's position and speed right after this, whatever they are: they see the same throw.
//Its message holds 254 units per frame sideways, 127 up and down.
static float Limit(float value, float most) { return value > most ? most : value < -most ? -most : value; }
static void FitMessage(Vec3& speed) {
    const float x = speed.x < 0.0f ? -speed.x : speed.x, z = speed.z < 0.0f ? -speed.z : speed.z;
    const float most = x > z ? x : z;
    if(most > 252.0f) { //keeps its direction
        speed.x *= 252.0f / most;
        speed.z *= 252.0f / most;
    }
    speed.y = Limit(speed.y, 126.0f);
}

static bool HasScript() { return GetShared().magic == MAGIC; }
bool IsScriptRunning() { return HasScript() && staleFrames < STALE_FRAMES; }
static bool IsOn() { return staleFrames < STALE_FRAMES && models[0] != nullptr; }

static Item::Player* GetPlayer() {
    Item::Manager* mgr = Item::Manager::sInstance;
    const Racedata* data = Racedata::sInstance;
    if(mgr == nullptr || data == nullptr || data->racesScenario.localPlayerCount != 1) return nullptr;
    const u8 id = data->racesScenario.settings.hudPlayerIds[0];
    if(id >= mgr->playerCount) return nullptr;
    Item::Player& player = mgr->players[id];
    if(!player.isHuman || player.isRemote) return nullptr;
    return &player;
}

static s32 FindModel(ItemObjId objId) {
    for(s32 i = 0; i < BOWSER_MODEL; ++i) if(itemModels[i].objId == objId) return i;
    return NO_MODEL;
}

struct HeldItem {
    s32 model;
    bool isThrowable;
    bool isTriple; //still in the inventory: not around the kart yet
};

static HeldItem GetHeldItem(const Item::Player& player) {
    HeldItem held = { NO_MODEL, false, false };
    const ItemId id = player.inventory.currentItemId;
    if(id != ITEM_NONE && player.inventory.currentItemCount > 0) {
        const Item::Behavior& behavior = NewItems::GetBehavior(id);
        held.model = id == BOWSER_SHELL ? BOWSER_MODEL : FindModel(behavior.objId);
        held.isThrowable = behavior.useType != Item::ITEMUSE_USE;
        held.isTriple = id == TRIPLE_GREEN_SHELL || id == TRIPLE_RED_SHELL || id == TRIPLE_BANANA;
    }
    else { //what is left of a triple
        const Item::PlayerObj& obj = player.playerObj;
        const bool isAround = obj.useType == Item::PlayerObj::TRIPLE_TRAIL || obj.useType == Item::PlayerObj::SPIN;
        if(obj.itemObjId != OBJ_NONE && isAround && obj.activeItemCount > 0 && obj.activeItemCount <= 3) {
            held.model = FindModel(obj.itemObjId);
            held.isThrowable = true;
        }
    }
    return held;
}

static void KeepThrowerSafe(const Item::Player& player) {
    if(ownThrow == nullptr) return;
    const Vec3& kart = player.kartPlayer->GetPosition();
    const float x = ownThrow->position.x - kart.x, y = ownThrow->position.y - kart.y, z = ownThrow->position.z - kart.z;
    const bool isGone = (ownThrow->bitfield74 & 1) != 0 || ownThrow->duration < ownThrowAge; //killed, or already another item
    const bool isClear = x * x + y * y + z * z > SAFE_DISTANCE * SAFE_DISTANCE;
    ownThrowAge = ownThrow->duration;
    if(isGone || isClear || ownThrowAge > SAFE_FRAMES) ownThrow = nullptr;
    else ownThrow->bitfield78 |= THROWER_IS_SAFE;
}

static void Show(s32 idx) {
    if(idx == shownModel) return;
    if(shownModel != NO_MODEL && models[shownModel] != nullptr) models[shownModel]->ToggleVisible(false);
    if(idx != NO_MODEL && models[idx] != nullptr) models[idx]->ToggleVisible(true);
    shownModel = idx;
}

//The hand in the world: the script gives it from the kart's body, so that it stays with the kart this frame
static void GetHand(const Item::Player& player, nw4r::math::MTX34& dest) {
    const volatile Shared& shared = GetShared();
    float hand[3][4];
    for(u32 i = 0; i < 12; ++i) hand[i / 4][i % 4] = shared.hand[i];
    const float (*body)[4] = reinterpret_cast<const float (*)[4]>(reinterpret_cast<const u8*>(player.pointers->kartBody) + 0x1c);
    float (*out)[4] = reinterpret_cast<float (*)[4]>(&dest);
    for(u32 row = 0; row < 3; ++row) for(u32 col = 0; col < 4; ++col) {
        out[row][col] = body[row][0] * hand[0][col] + body[row][1] * hand[1][col] + body[row][2] * hand[2][col] + (col == 3 ? body[row][3] : 0.0f);
    }
}

static void GetThrowVelocity(const Item::Player& player, Vec3& dest) {
    const volatile Shared& shared = GetShared();
    const float v[3] = { shared.velocity[0], shared.velocity[1], shared.velocity[2] };
    const float (*body)[4] = reinterpret_cast<const float (*)[4]>(reinterpret_cast<const u8*>(player.pointers->kartBody) + 0x1c);
    float* out = &dest.x;
    for(u32 row = 0; row < 3; ++row) out[row] = body[row][0] * v[0] + body[row][1] * v[1] + body[row][2] * v[2];
}

static void LoadModels(Item::Manager* mgr) {
    mgr->Init();
    for(u32 i = 0; i < MODEL_COUNT; ++i) models[i] = nullptr;
    shownModel = NO_MODEL;
    staleFrames = STALE_FRAMES;
    throwFrame = 0;
    ownThrow = nullptr;
    const Racedata* data = Racedata::sInstance;
    if(!HasScript() || data == nullptr || data->racesScenario.localPlayerCount != 1) return;
    lastThrow = GetShared().throwCount;
    for(u32 i = 0; i < MODEL_COUNT; ++i) {
        const ItemModel& cur = itemModels[i];
        const bool isFeather = cur.objId == OBJ_BLOOPER && System::sInstance->IsContext(PULSAR_FEATHER);
        nw4r::g3d::ResFile file;
        file.data = nullptr;
        const char* brres = isFeather ? "feather.brres" : cur.brres;
        ModelDirector::BindBRRES(file, ARCHIVE_HOLDER_COMMON, brres);
        if(file.data == nullptr || !ModelDirector::MdlExists(cur.mdl, file)) continue;
        models[i] = new ModelDirector(0, 0);
        models[i]->LoadNoAnm(cur.mdl, file, nullptr);
        models[i]->ToggleVisible(false);
    }
}
kmCall(0x805547e0, LoadModels);

static void Update(Item::Manager* mgr) {
    mgr->Update();
    if(!HasScript()) return;
    volatile Shared& shared = GetShared();
    const u32 tick = shared.tick;
    if(tick != lastTick) staleFrames = 0;
    else if(staleFrames < STALE_FRAMES) ++staleFrames;
    lastTick = tick;

    Item::Player* player = GetPlayer();
    if(player == nullptr || !IsOn()) {
        shared.reply = 0;
        if(models[0] != nullptr) Show(NO_MODEL);
        throwFrame = 0;
        return;
    }
    KeepThrowerSafe(*player);
    const HeldItem held = GetHeldItem(*player);
    shared.reply = held.model == NO_MODEL ? 0 : REPLY_HAS_ITEM | (held.isThrowable ? REPLY_THROWABLE : 0);

    if(throwFrame > 0 && ++throwFrame > throwTime) throwFrame = 0;
    if(shared.throwCount != lastThrow) {
        lastThrow = shared.throwCount;
        if(held.model != NO_MODEL && held.isThrowable && throwFrame == 0) {
            GetThrowVelocity(*player, throwVelocity);
            isTriple = held.isTriple;
            throwTime = THROW_TIMEOUT;
            throwFrame = 1;
        }
    }

    if(held.model == NO_MODEL || (shared.flags & FLAG_HAND_FREE) == 0 || throwFrame > 0) {
        Show(NO_MODEL);
        return;
    }
    Show(held.model);
    ModelDirector* model = models[held.model];
    if(model == nullptr) return;
    const ItemModel& info = itemModels[held.model];
    const float unitsPerMeter = shared.unitsPerMeter;
    const float size = info.size * unitsPerMeter;
    const float scale = size / info.radius;
    nw4r::math::MTX34 mtx;
    GetHand(*player, mtx);
    //On top of the fist: the characters' gloves are big, a lower item disappears in them
    const float up = size * 0.8f + HAND_TOP * unitsPerMeter - info.centerY * scale;
    float (*m)[4] = reinterpret_cast<float (*)[4]>(&mtx);
    for(u32 row = 0; row < 3; ++row) {
        m[row][3] += m[row][1] * up;
        for(u32 col = 0; col < 3; ++col) m[row][col] *= scale;
    }
    for(u32 i = 0; i < 2; ++i) if(model->scnMdlEx[i] != nullptr) model->scnMdlEx[i]->scnObj->SetMtx(nw4r::g3d::ScnObj::MTX_LOCAL, mtx);
}
kmCall(0x80554c68, Update);

//The item button, as Item::Player::Update reads it (only the buttons are read from this copy): pressed for the player's throw
static Button GetButton() {
    if(throwFrame == 0) return BUTTON_YOURS;
    const u32 count = sizeof(singleSteps) / sizeof(Button);
    u32 step = throwFrame - 1;
    if(step < count) return singleSteps[step];
    if(!isTriple || step < TRIPLE_WAIT) return BUTTON_UP;
    step -= TRIPLE_WAIT;
    return step < count ? singleSteps[step] : BUTTON_UP;
}

static const u8* GetItemInput(const Item::Player& player) {
    const u8* input = reinterpret_cast<const u8*>(&player.GetControllerHolder());
    if(throwFrame == 0 || &player != GetPlayer()) return input;
    static u16 copy[0x18];
    enum { BUTTONS = 0x2c, ITEM_BUTTON = 0x4 };
    u16 buttons = *reinterpret_cast<const u16*>(input + BUTTONS);
    if(GetButton() == BUTTON_DOWN) buttons |= ITEM_BUTTON;
    else buttons &= ~ITEM_BUTTON;
    copy[BUTTONS / 2] = buttons;
    return reinterpret_cast<const u8*>(copy);
}
kmCall(0x80797960, GetItemInput);

//The game lets go of an item (replaces its six virtual calls of SetInitialPosition): it leaves from your hand, the way you threw it
static bool Release(Item::Obj* obj, Item::PlayerObj* playerObj) {
    Item::Player* player = GetPlayer();
    if(throwFrame == 0 || player == nullptr || playerObj != &player->playerObj) return obj->SetInitialPosition(*playerObj);

    enum { AHEAD = 0x10, BEHIND = 0x20 };
    const Vec3& v = throwVelocity;
    const float (*body)[4] = reinterpret_cast<const float (*)[4]>(reinterpret_cast<const u8*>(player->pointers->kartBody) + 0x1c);
    const float ahead = v.x * body[0][2] + v.y * body[1][2] + v.z * body[2][2];
    const float speed = SquareRoot(v.x * v.x + v.y * v.y + v.z * v.z);
    const bool isThrown = speed > 0.6f * GetShared().unitsPerMeter / 60.0f; //slower than that it is just let go
    player->bitfield &= ~(AHEAD | BEHIND);
    const bool isShell = obj->itemObjId == OBJ_GREEN_SHELL || obj->itemObjId == OBJ_RED_SHELL;
    const bool isFree = IsOffline() || ONLINE_SYNC;
    const bool isBack = ahead < -0.5f * speed;
    //The game only drops the others behind the kart: its forward throw tells how hard they are to be thrown whichever way
    if(isThrown) player->bitfield |= isBack && (isShell || !isFree) ? BEHIND : AHEAD;
    const bool ret = obj->SetInitialPosition(*playerObj);
    throwFrame = 0;
    if(!isFree || obj->itemObjId == OBJ_BLUE_SHELL) return ret;

    nw4r::math::MTX34 hand;
    GetHand(*player, hand);
    const float (*m)[4] = reinterpret_cast<const float (*)[4]>(&hand);
    obj->position.x = obj->lastPosition.x = m[0][3];
    obj->position.y = obj->lastPosition.y = m[1][3];
    obj->position.z = obj->lastPosition.z = m[2][3];
    ownThrow = obj;
    ownThrowAge = 0;
    if(!isThrown) return ret;

    if(isShell) { //slides along the road: only the way it goes is yours
        const float flat = SquareRoot(v.x * v.x + v.z * v.z);
        if(flat < 0.3f * speed) return ret;
        const float x = v.x / flat, z = v.z / flat;
        float* shell = reinterpret_cast<float*>(reinterpret_cast<u8*>(obj) + 0x1a0); //speed, direction, forward, right
        if(shell[0] < 0.0f) shell[0] = -shell[0]; //the game's own shot backwards: the way it faces, in reverse
        const float shellSpeed = shell[0];
        shell[1] = shell[4] = x; shell[3] = shell[6] = z;
        shell[7] = -z; shell[8] = 0.0f; shell[9] = x;
        obj->speed.x = x * shellSpeed;
        obj->speed.z = z * shellSpeed;
        if(obj->itemObjId == OBJ_GREEN_SHELL) shell[16] = obj->speed.x, shell[17] = obj->speed.y, shell[18] = obj->speed.z; //0x1e0
    }
    else { //flies: with the kart, as far as the game throws it for a normal swing, less or more for a weak or strong one
        const Vec3& kart = playerObj->playerSpeed;
        const float x = obj->speed.x - kart.x, y = obj->speed.y - kart.y, z = obj->speed.z - kart.z;
        const float gameSpeed = SquareRoot(x * x + y * y + z * z);
        float strength = speed * 60.0f / (GetShared().unitsPerMeter * NORMAL_SWING);
        if(strength < 0.4f) strength = 0.4f;
        else if(strength > 1.6f) strength = 1.6f;
        const float scale = gameSpeed * strength / speed;
        obj->speed.x = kart.x + v.x * scale;
        obj->speed.y = kart.y + v.y * scale + 0.5f * y; //half the game's lift, or a level swing goes straight to the road
        if(!IsOffline()) FitMessage(obj->speed);
        obj->speed.z = kart.z + v.z * scale;
    }
    return ret;
}
kmCall(0x80792de8, Release);
kmCall(0x80792f08, Release);
kmCall(0x807930b4, Release);
kmCall(0x80793dd8, Release);
kmCall(0x80794078, Release);
kmCall(0x807949b8, Release);

}//namespace VR
}//namespace Pulsar
