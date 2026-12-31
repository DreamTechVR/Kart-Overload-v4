#include <kamek.hpp>
#include <core/nw4r/g3d.hpp>
#include <core/egg/3D/Scn.hpp>
#include <MarioKartWii/3D/Model/ModelDirector.hpp>
#include <MarioKartWii/Driver/DriverController.hpp>
#include <MarioKartWii/Kart/KartBody.hpp>
#include <MarioKartWii/Kart/KartManager.hpp>
#include <MarioKartWii/Kart/KartMovement.hpp>
#include <MarioKartWii/Kart/KartPlayer.hpp>
#include <MarioKartWii/Race/RaceData.hpp>
#include <PulsarSystem.hpp>
#include <Gamemodes/BowserBattle/BowserBattle.hpp>
#include <Race/VR/HandItem.hpp>
#include <Race/VR/HandSync.hpp>

//Other players' own hands: their arms are solved again from the shoulder to where the hand is, after the game has posed the
//driver and before it is drawn. The same is done for the player's own driver by the VR script (first-person.lua, solve_arm).
namespace Pulsar {
namespace VR {

typedef float Matrix[3][4];

struct Hand {
    Vec3 position;
    float quat[4]; //x y z w
    bool isMirrored;
};

struct RemoteHands {
    Hand target[2], drawn[2];
    float weight[2];  //0: the game's animation, 1: the player's own
    bool isOwn[2];
    u32 age;          //frames since the last packet
    bool isKnown;     //the arms' matrices have been looked up
    s16 arms[2][2][3];//by model (normal, far away), side, shoulder elbow wrist; -1: not there
};
enum { MAX_PLAYERS = 12, LOST_FRAMES = 60 };
static RemoteHands remotes[MAX_PLAYERS];
static bool isAnyActive = false;

static float Root(float value) {
    if(value <= 0.0f) return 0.0f;
    float inverse = __frsqrte(value);
    for(u32 i = 0; i < 2; ++i) inverse *= 1.5f - 0.5f * value * inverse * inverse;
    return value * inverse;
}
static float Clamp(float value, float low, float high) { return value < low ? low : value > high ? high : value; }
static float ColumnLength(const Matrix& m, u32 col) { return Root(m[0][col] * m[0][col] + m[1][col] * m[1][col] + m[2][col] * m[2][col]); }

static void ResetHands() {
    memset(remotes, 0, sizeof(remotes));
    isAnyActive = false;
}
static RaceLoadHook resetHands(ResetHands);

//---- Packing ----

enum { TEN_BITS = 0x3ff };
static const float POSITION_STEPS = 2.5f;   //per unit
static const float ROTATION_STEPS = 720.0f; //the three smaller parts are never above 0.7072

static u32 ToTenBits(float value) { return static_cast<u32>(Clamp(value + 512.0f, 0.0f, 1023.0f) + 0.5f) & TEN_BITS; }
static float FromTenBits(u32 bits) { return static_cast<float>(static_cast<s32>(bits & TEN_BITS) - 512); }

static void ToQuat(const float (&m)[3][3], float (&q)[4]) {
    const float trace = m[0][0] + m[1][1] + m[2][2];
    if(trace > 0.0f) {
        const float s = Root(trace + 1.0f) * 2.0f;
        q[3] = 0.25f * s; q[0] = (m[2][1] - m[1][2]) / s; q[1] = (m[0][2] - m[2][0]) / s; q[2] = (m[1][0] - m[0][1]) / s;
        return;
    }
    u32 i = 0;
    if(m[1][1] > m[0][0]) i = 1;
    if(m[2][2] > m[i][i]) i = 2;
    const u32 j = (i + 1) % 3, k = (i + 2) % 3;
    const float s = Root(1.0f + m[i][i] - m[j][j] - m[k][k]) * 2.0f;
    q[i] = 0.25f * s; q[j] = (m[j][i] + m[i][j]) / s; q[k] = (m[k][i] + m[i][k]) / s; q[3] = (m[k][j] - m[j][k]) / s;
}

static bool PackHand(const volatile float* src, HandPacket& dest, u32 side) {
    float r[3][3], p[3];
    for(u32 row = 0; row < 3; ++row) {
        for(u32 col = 0; col < 3; ++col) r[row][col] = src[row * 4 + col];
        p[row] = src[row * 4 + 3];
    }
    for(u32 col = 0; col < 3; ++col) {
        const float length = Root(r[0][col] * r[0][col] + r[1][col] * r[1][col] + r[2][col] * r[2][col]);
        if(!(length > 0.001f)) return false; //not a number either
        for(u32 row = 0; row < 3; ++row) r[row][col] /= length;
    }
    const float handed = r[0][0] * (r[1][1] * r[2][2] - r[1][2] * r[2][1]) - r[0][1] * (r[1][0] * r[2][2] - r[1][2] * r[2][0])
        + r[0][2] * (r[1][0] * r[2][1] - r[1][1] * r[2][0]);
    if(handed < 0.0f) {
        dest.flags |= HandPacket::LEFT_MIRRORED << side;
        for(u32 row = 0; row < 3; ++row) r[row][0] = -r[row][0];
    }
    float q[4];
    ToQuat(r, q);
    u32 biggest = 0;
    for(u32 i = 1; i < 4; ++i) if(q[i] * q[i] > q[biggest] * q[biggest]) biggest = i;
    const float sign = q[biggest] < 0.0f ? -1.0f : 1.0f;
    u32 rotation = biggest;
    for(u32 i = 0; i < 4; ++i) if(i != biggest) rotation = rotation << 10 | ToTenBits(q[i] * sign * ROTATION_STEPS);
    u32 position = 0;
    for(u32 i = 0; i < 3; ++i) position = position << 10 | ToTenBits(p[i] * POSITION_STEPS);
    dest.position[side] = position;
    dest.rotation[side] = rotation;
    dest.flags |= HandPacket::LEFT << side;
    return true;
}

static void UnpackHand(const HandPacket& src, u32 side, Hand& dest) {
    const u32 position = src.position[side], rotation = src.rotation[side];
    dest.position.x = FromTenBits(position >> 20) / POSITION_STEPS;
    dest.position.y = FromTenBits(position >> 10) / POSITION_STEPS;
    dest.position.z = FromTenBits(position) / POSITION_STEPS;
    const u32 biggest = rotation >> 30;
    float sum = 0.0f;
    u32 shift = 20;
    for(u32 i = 0; i < 4; ++i) {
        if(i == biggest) continue;
        dest.quat[i] = FromTenBits(rotation >> shift) / ROTATION_STEPS;
        sum += dest.quat[i] * dest.quat[i];
        shift -= 10;
    }
    dest.quat[biggest] = Root(1.0f - sum);
    dest.isMirrored = (src.flags & HandPacket::LEFT_MIRRORED << side) != 0;
}

void FillHandPacket(HandPacket& dest) {
    memset(&dest, 0, sizeof(HandPacket));
    if(!IsScriptRunning()) return;
    const volatile Shared& shared = GetShared();
    const u32 own = shared.ownHands;
    for(u32 side = 0; side < 2; ++side) if(own & 1 << side) PackHand(shared.wrists[side], dest, side);
}

void ReceiveHandPacket(u32 playerId, const HandPacket& packet) {
    if(playerId >= MAX_PLAYERS) return;
    RemoteHands& remote = remotes[playerId];
    remote.age = 0;
    for(u32 side = 0; side < 2; ++side) {
        remote.isOwn[side] = (packet.flags & HandPacket::LEFT << side) != 0;
        if(!remote.isOwn[side]) continue;
        UnpackHand(packet, side, remote.target[side]);
        if(remote.weight[side] <= 0.0f) remote.drawn[side] = remote.target[side];
        isAnyActive = true;
    }
}

//---- Drawing ----

//Between two packets the hand glides to the last one
static void UpdateHands() {
    if(!isAnyActive) return;
    isAnyActive = false;
    for(u32 id = 0; id < MAX_PLAYERS; ++id) {
        RemoteHands& remote = remotes[id];
        if(remote.age < LOST_FRAMES) ++remote.age;
        for(u32 side = 0; side < 2; ++side) {
            const bool isOwn = remote.isOwn[side] && remote.age < LOST_FRAMES;
            remote.weight[side] = Clamp(remote.weight[side] + (isOwn ? 0.125f : -0.125f), 0.0f, 1.0f);
            if(remote.weight[side] <= 0.0f) continue;
            isAnyActive = true;
            Hand& drawn = remote.drawn[side];
            const Hand& target = remote.target[side];
            const float step = 0.4f;
            drawn.position.x += (target.position.x - drawn.position.x) * step;
            drawn.position.y += (target.position.y - drawn.position.y) * step;
            drawn.position.z += (target.position.z - drawn.position.z) * step;
            float dot = 0.0f, sum = 0.0f;
            for(u32 i = 0; i < 4; ++i) dot += drawn.quat[i] * target.quat[i];
            for(u32 i = 0; i < 4; ++i) {
                drawn.quat[i] += ((dot < 0.0f ? -target.quat[i] : target.quat[i]) - drawn.quat[i]) * step;
                sum += drawn.quat[i] * drawn.quat[i];
            }
            const float length = Root(sum);
            if(length > 0.01f) for(u32 i = 0; i < 4; ++i) drawn.quat[i] /= length;
            else drawn = target;
            drawn.isMirrored = target.isMirrored;
        }
    }
}
static RaceFrameHook updateHands(UpdateHands);

//m turned the shortest way from the direction a to b, stretched by k along b, at p
static void Turn(Matrix& m, const Vec3& a, const Vec3& b, float k, const Vec3& p) {
    const Vec3 v(a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x);
    const float c = a.x * b.x + a.y * b.y + a.z * b.z;
    const float f = 1.0f / (c > -0.999f ? 1.0f + c : 0.001f);
    for(u32 col = 0; col < 3; ++col) {
        float x = m[0][col], y = m[1][col], z = m[2][col];
        const float wx = v.y * z - v.z * y, wy = v.z * x - v.x * z, wz = v.x * y - v.y * x;
        x += wx + (v.y * wz - v.z * wy) * f;
        y += wy + (v.z * wx - v.x * wz) * f;
        z += wz + (v.x * wy - v.y * wx) * f;
        const float s = (x * b.x + y * b.y + z * b.z) * (k - 1.0f);
        m[0][col] = x + s * b.x; m[1][col] = y + s * b.y; m[2][col] = z + s * b.z;
    }
    m[0][3] = p.x; m[1][3] = p.y; m[2][3] = p.z;
}

static void SolveArm(Matrix& shoulder, Matrix& elbow, Matrix& wrist, const Matrix& target, float weight) {
    //Where the hand goes, on the way from the animation's place
    Matrix hand;
    for(u32 row = 0; row < 3; ++row) for(u32 col = 0; col < 4; ++col) hand[row][col] = wrist[row][col] + (target[row][col] - wrist[row][col]) * weight;
    for(u32 col = 0; col < 3; ++col) {
        const float have = ColumnLength(hand, col), want = ColumnLength(wrist, col);
        if(!(have > 0.001f)) return;
        for(u32 row = 0; row < 3; ++row) hand[row][col] *= want / have;
    }
    const Vec3 s(shoulder[0][3], shoulder[1][3], shoulder[2][3]);
    Vec3 upper(elbow[0][3] - s.x, elbow[1][3] - s.y, elbow[2][3] - s.z);
    Vec3 lower(wrist[0][3] - elbow[0][3], wrist[1][3] - elbow[1][3], wrist[2][3] - elbow[2][3]);
    Vec3 d(hand[0][3] - s.x, hand[1][3] - s.y, hand[2][3] - s.z);
    const float a = Root(upper.x * upper.x + upper.y * upper.y + upper.z * upper.z);
    const float b = Root(lower.x * lower.x + lower.y * lower.y + lower.z * lower.z);
    float dist = Root(d.x * d.x + d.y * d.y + d.z * d.z);
    if(!(a > 0.5f && b > 0.5f && dist > 0.5f)) return;
    d.x /= dist; d.y /= dist; d.z /= dist;
    //Its reach: stretched a little, then short of the hand; never folded flat
    float k = 1.0f;
    const float reach = (a + b) * 0.998f;
    if(dist > reach) {
        k = Clamp(dist / reach, 1.0f, 1.15f);
        if(dist > reach * k) dist = reach * k;
    }
    const float shortest = (a > b ? a - b : b - a) * 1.02f + 0.5f;
    if(dist < shortest) dist = shortest;
    const float ka = a * k, kb = b * k;
    //The elbow bends to the side it bends in the animation
    const Vec3 line(upper.x + lower.x, upper.y + lower.y, upper.z + lower.z);
    float square = line.x * line.x + line.y * line.y + line.z * line.z;
    if(square < 0.001f) square = 0.001f;
    float t = (upper.x * line.x + upper.y * line.y + upper.z * line.z) / square;
    Vec3 e(upper.x - line.x * t, upper.y - line.y * t, upper.z - line.z * t);
    t = e.x * d.x + e.y * d.y + e.z * d.z;
    e.x -= d.x * t; e.y -= d.y * t; e.z -= d.z * t;
    const float side = Root(e.x * e.x + e.y * e.y + e.z * e.z);
    if(!(side > 0.001f)) return;
    const float along = (ka * ka - kb * kb + dist * dist) / (2.0f * dist);
    const float out = Root(ka * ka - along * along) / side;
    const Vec3 q(d.x * along + e.x * out, d.y * along + e.y * out, d.z * along + e.z * out);
    const Vec3 end(d.x * dist, d.y * dist, d.z * dist);
    upper.x /= a; upper.y /= a; upper.z /= a;
    lower.x /= b; lower.y /= b; lower.z /= b;
    Turn(shoulder, upper, Vec3(q.x / ka, q.y / ka, q.z / ka), k, s);
    Turn(elbow, lower, Vec3((end.x - q.x) / kb, (end.y - q.y) / kb, (end.z - q.z) / kb), k, Vec3(s.x + q.x, s.y + q.y, s.z + q.z));
    for(u32 row = 0; row < 3; ++row) for(u32 col = 0; col < 3; ++col) wrist[row][col] = hand[row][col];
    wrist[0][3] = s.x + end.x; wrist[1][3] = s.y + end.y; wrist[2][3] = s.z + end.z;
}

static void FindArms(ModelDirector* director, s16 (&arms)[2][3]) {
    static const char* names[2][3] = { { "arm_l1", "arm_l2", "wrist_l1" }, { "arm_r1", "arm_r2", "wrist_r1" } };
    for(u32 side = 0; side < 2; ++side) for(u32 i = 0; i < 3; ++i) arms[side][i] = -1;
    if(director == nullptr || director->scnMdlEx[0] == nullptr) return;
    const g3d::ResMdl mdl = director->scnMdlEx[0]->GetResMdl();
    if(mdl.data == nullptr) return;
    for(u32 side = 0; side < 2; ++side) for(u32 i = 0; i < 3; ++i) {
        const g3d::ResNode node = mdl.GetResNode(names[side][i]);
        if(node.data != nullptr) arms[side][i] = node.data->matId;
    }
}

static void PlaceHands(RemoteHands& remote, const Kart::Player& kart) {
    DriverController* driver = kart.pointers.driverController;
    const Kart::Body* kartBody = kart.pointers.kartBody;
    if(driver == nullptr || kartBody == nullptr) return;
    ModelDirector* const directors[2] = { driver->driverModel, driver->driverModel_lod };
    if(!remote.isKnown) {
        for(u32 i = 0; i < 2; ++i) FindArms(directors[i], remote.arms[i]);
        remote.isKnown = true;
    }
    const Matrix& body = *reinterpret_cast<const Matrix*>(reinterpret_cast<const u8*>(kartBody) + 0x1c);
    const Vec3& scale = kart.pointers.kartMovement->scale; //lightning, Mega Mushroom
    for(u32 side = 0; side < 2; ++side) {
        if(remote.weight[side] <= 0.0f) continue;
        const Hand& hand = remote.drawn[side];
        const float x = hand.quat[0], y = hand.quat[1], z = hand.quat[2], w = hand.quat[3];
        const float flip = hand.isMirrored ? -1.0f : 1.0f;
        const float local[3][4] = {
            { (1.0f - 2.0f * (y * y + z * z)) * flip, 2.0f * (x * y - z * w), 2.0f * (x * z + y * w), hand.position.x * scale.x },
            { 2.0f * (x * y + z * w) * flip, 1.0f - 2.0f * (x * x + z * z), 2.0f * (y * z - x * w), hand.position.y * scale.y },
            { 2.0f * (x * z - y * w) * flip, 2.0f * (y * z + x * w), 1.0f - 2.0f * (x * x + y * y), hand.position.z * scale.z }
        };
        for(u32 i = 0; i < 2; ++i) {
            const s16 (&arm)[3] = remote.arms[i][side];
            if(arm[0] < 0 || arm[1] < 0 || arm[2] < 0) continue;
            const EGG::ScnMdlEx* drawn = directors[i]->curScnMdlEx; //one of two, the game changes between them
            if(drawn == nullptr) continue;
            const u8* scnObj = reinterpret_cast<const u8*>(drawn->scnObj);
            Matrix* world = *reinterpret_cast<Matrix* const*>(scnObj + 0xec); //ScnMdlSimple's world matrices
            if(world == nullptr) continue;
            Matrix& wrist = world[arm[2]];
            Matrix target;
            for(u32 row = 0; row < 3; ++row) for(u32 col = 0; col < 4; ++col) {
                target[row][col] = body[row][0] * local[0][col] + body[row][1] * local[1][col] + body[row][2] * local[2][col] + (col == 3 ? body[row][3] : 0.0f);
            }
            for(u32 col = 0; col < 3; ++col) {
                const float length = ColumnLength(wrist, col);
                for(u32 row = 0; row < 3; ++row) target[row][col] *= length;
            }
            SolveArm(world[arm[0]], world[arm[1]], wrist, target, remote.weight[side]);
        }
    }
}

static void CalcWorldThenHands(g3d::ScnRoot* root) {
    root->CalcWorld();
    BowserBattle::PlaceBones();
    if(!isAnyActive) return;
    const Racedata* data = Racedata::sInstance;
    Kart::Manager* karts = Kart::Manager::sInstance;
    if(data == nullptr || karts == nullptr) return;
    for(u32 id = 0; id < data->racesScenario.playerCount && id < MAX_PLAYERS; ++id) {
        RemoteHands& remote = remotes[id];
        if(remote.weight[0] <= 0.0f && remote.weight[1] <= 0.0f) continue;
        const Kart::Player* kart = karts->GetKartPlayer(id);
        if(kart != nullptr) PlaceHands(remote, *kart);
    }
}
kmCall(0x8023c954, CalcWorldThenHands);

}//namespace VR
}//namespace Pulsar
