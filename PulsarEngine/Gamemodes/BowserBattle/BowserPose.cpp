#include <core/nw4r/math.hpp>
#include <Gamemodes/BowserBattle/BowserPose.hpp>

namespace Pulsar {
namespace BowserBattle {

const PoseKey KEY_IDLE   = { 6.0f,   0.0f,   -4.0f,  0.0f,  0.0f,  0.0f,  62.0f, 35.0f,  40.0f, Vec3(-72.0f, 88.0f, 62.0f),  Vec3(-0.10f, 0.80f, -0.60f) };
const PoseKey KEY_RAISED = { -14.0f, -14.0f, 6.0f,   14.0f, 24.0f, 6.0f,  20.0f, 50.0f,  50.0f, Vec3(-62.0f, 176.0f, 14.0f), Vec3(0.18f, 0.86f, -0.48f) };
const PoseKey KEY_SLAM   = { 44.0f,  16.0f,  -26.0f, 26.0f, 45.0f, 10.0f, 40.0f, -35.0f, 20.0f, Vec3(-14.0f, 58.0f, 100.0f), Vec3(0.08f, -0.14f, 0.98f) };

const char* const BONE_NAMES[BONE_COUNT] = {
    "skl_root", "leg_l1", "leg_l2", "ankle_l1", "leg_r1", "leg_r2", "ankle_r1", "spin",
    "arm_l1", "arm_l2", "wrist_l1", "arm_r1", "arm_r2", "wrist_r1", "face_1", "mouth_1", "tail_1", "tail_2"
};
static const s8 PARENTS[BONE_COUNT] = {
    -1, BONE_ROOT, BONE_LEG_L1, BONE_LEG_L2, BONE_ROOT, BONE_LEG_R1, BONE_LEG_R2, BONE_ROOT,
    BONE_SPIN, BONE_ARM_L1, BONE_ARM_L2, BONE_SPIN, BONE_ARM_R1, BONE_ARM_R2, BONE_SPIN, BONE_FACE, BONE_ROOT, BONE_TAIL_1
};

float Root(float value) {
    if(!(value > 0.000001f)) return 0.0f;
    float inverse = __frsqrte(value);
    for(u32 i = 0; i < 2; ++i) inverse *= 1.5f - 0.5f * value * inverse * inverse;
    return value * inverse;
}

void SinCos(float radians, float& sinus, float& cosinus) { nw4r::math::SinCosFIdx(&sinus, &cosinus, radians * (256.0f / 6.2831853f)); }

Vec3 Normalized(const Vec3& v) {
    const float length = Root(Dot(v, v));
    const float k = length > 0.0001f ? 1.0f / length : 0.0f;
    return Vec3(v.x * k, v.y * k, v.z * k);
}

Vec3 Cross(const Vec3& a, const Vec3& b) { return Vec3(a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x); }

Vec3 Rotate(const Mat& m, const Vec3& v) {
    return Vec3(m.r[0][0] * v.x + m.r[0][1] * v.y + m.r[0][2] * v.z, m.r[1][0] * v.x + m.r[1][1] * v.y + m.r[1][2] * v.z,
        m.r[2][0] * v.x + m.r[2][1] * v.y + m.r[2][2] * v.z);
}

static float Mix(float a, float b, float t) { return a + (b - a) * t; }
static Vec3 Mix(const Vec3& a, const Vec3& b, float t) { return Vec3(Mix(a.x, b.x, t), Mix(a.y, b.y, t), Mix(a.z, b.z, t)); }

void MixKeys(PoseKey& dest, const PoseKey& a, const PoseKey& b, float t) {
    const float* from = &a.lean;
    const float* to = &b.lean;
    float* out = &dest.lean;
    for(u32 i = 0; i < 9; ++i) out[i] = Mix(from[i], to[i], t);
    dest.hand = Mix(a.hand, b.hand, t);
    dest.handle = Mix(a.handle, b.handle, t);
}

enum Axis { AXIS_X, AXIS_Y, AXIS_Z };

//m.r = m.r * a turn round one of the axes
static void Turn(Mat& m, Axis axis, float degrees) {
    float s, c;
    SinCos(degrees * (3.14159265f / 180.0f), s, c);
    const u32 i = axis == AXIS_X ? 1 : axis == AXIS_Y ? 2 : 0;
    const u32 k = axis == AXIS_X ? 2 : axis == AXIS_Y ? 0 : 1;
    for(u32 row = 0; row < 3; ++row) {
        const float a = m.r[row][i], b = m.r[row][k];
        m.r[row][i] = a * c + b * s;
        m.r[row][k] = b * c - a * s;
    }
}

//The shortest turn that takes the direction a to b, put in front of m's
static void TurnTo(Mat& m, const Vec3& a, const Vec3& b) {
    const Vec3 v = Cross(a, b);
    const float c = Dot(a, b);
    const float f = 1.0f / (c > -0.999f ? 1.0f + c : 0.001f);
    for(u32 col = 0; col < 3; ++col) {
        const Vec3 x(m.r[0][col], m.r[1][col], m.r[2][col]);
        const Vec3 w = Cross(v, x);
        const Vec3 y = Add(Add(x, w, 1.0f), Cross(v, w), f);
        m.r[0][col] = y.x;
        m.r[1][col] = y.y;
        m.r[2][col] = y.z;
    }
}

static void Multiply(Mat& dest, const Mat& a, const Mat& b) { //dest is neither of them
    for(u32 row = 0; row < 3; ++row) for(u32 col = 0; col < 3; ++col)
        dest.r[row][col] = a.r[row][0] * b.r[0][col] + a.r[row][1] * b.r[1][col] + a.r[row][2] * b.r[2][col];
    dest.t = Add(a.t, Rotate(a, b.t), 1.0f);
}

void MakePose(Mat (&out)[BONE_COUNT], const Mat (&bind)[BONE_COUNT], const PoseKey& key, float walk, float walkAmount, Vec3& grip) {
    float s, c, kneeSin, kneeCos;
    SinCos(walk, s, c);
    SinCos(key.knee * (3.14159265f / 180.0f), kneeSin, kneeCos);
    const float legLength = bind[BONE_LEG_L1].t.y - bind[BONE_ANKLE_L].t.y;
    const float bob = (c < 0.0f ? -c : c) * 5.0f * walkAmount - legLength * (1.0f - kneeCos);

    //What every bone turns, round its own joint, seen from the front as in the standing pose
    Mat turns[BONE_COUNT];
    for(u32 i = 0; i < BONE_COUNT; ++i) for(u32 row = 0; row < 3; ++row) for(u32 col = 0; col < 3; ++col) turns[i].r[row][col] = row == col ? 1.0f : 0.0f;
    Turn(turns[BONE_ROOT], AXIS_Z, s * 3.0f * walkAmount);
    for(u32 side = 0; side < 2; ++side) {
        const float sign = side == 0 ? 1.0f : -1.0f;
        const float swing = s * sign * walkAmount;
        const float bend = c * sign > 0.0f ? c * sign * 45.0f * walkAmount : 0.0f;
        const u32 first = side == 0 ? BONE_LEG_L1 : BONE_LEG_R1;
        Turn(turns[first], AXIS_X, -key.knee - swing * 32.0f - bend * 0.6f);
        Turn(turns[first], AXIS_Z, sign * key.spread);
        Turn(turns[first + 1], AXIS_X, 2.0f * key.knee + bend);
        Turn(turns[first + 2], AXIS_X, -key.knee + swing * 22.0f - bend * 0.3f);
        Turn(turns[first + 2], AXIS_Z, -sign * key.spread);
    }
    Turn(turns[BONE_SPIN], AXIS_Y, key.twist - s * 7.0f * walkAmount);
    Turn(turns[BONE_SPIN], AXIS_X, key.lean);
    Turn(turns[BONE_FACE], AXIS_Y, key.twist * -0.7f);
    Turn(turns[BONE_FACE], AXIS_X, key.face);
    Turn(turns[BONE_MOUTH], AXIS_X, key.mouth);
    Turn(turns[BONE_TAIL_1], AXIS_Y, s * 14.0f * walkAmount);
    Turn(turns[BONE_TAIL_2], AXIS_Y, s * 18.0f * walkAmount);
    Turn(turns[BONE_ARM_L1], AXIS_Y, -key.leftForward - s * 22.0f * walkAmount);
    Turn(turns[BONE_ARM_L1], AXIS_Z, -key.leftDown);
    Turn(turns[BONE_ARM_L2], AXIS_Y, -key.leftBend);

    Mat moved[BONE_COUNT]; //from the standing pose to this one
    for(u32 i = 0; i < BONE_COUNT; ++i) {
        const Vec3& joint = bind[i].t;
        turns[i].t = Add(joint, Rotate(turns[i], joint), -1.0f);
        if(PARENTS[i] < 0) {
            moved[i] = turns[i];
            moved[i].t.y += bob;
        }
        else Multiply(moved[i], moved[PARENTS[i]], turns[i]);
        Multiply(out[i], moved[i], bind[i]);
    }

    //The hammer arm: reaches for the hand's place, the elbow out and down
    const Vec3 shoulder = out[BONE_ARM_R1].t;
    Vec3 upper = Add(out[BONE_ARM_R2].t, shoulder, -1.0f);
    Vec3 lower = Add(out[BONE_WRIST_R].t, out[BONE_ARM_R2].t, -1.0f);
    const float a = Root(Dot(upper, upper)), b = Root(Dot(lower, lower));
    Vec3 way = Add(key.hand, shoulder, -1.0f);
    way.y += bob * 0.5f;
    float distance = Root(Dot(way, way));
    way = Normalized(way);
    const float reach = (a + b) * 0.998f;
    float k = distance / reach;
    if(k < 1.0f) k = 1.0f;
    if(k > 1.25f) k = 1.25f;
    if(distance > reach * k) distance = reach * k;
    const float shortest = (a > b ? a - b : b - a) * 1.02f + 0.5f;
    if(distance < shortest) distance = shortest;
    const Vec3 pole(-1.0f, -0.6f, -0.2f);
    const Vec3 side = Normalized(Add(pole, way, -Dot(pole, way)));
    const float ka = a * k, kb = b * k;
    const float along = (ka * ka - kb * kb + distance * distance) / (2.0f * distance);
    const Vec3 elbow = Add(Vec3(way.x * along, way.y * along, way.z * along), side, Root(ka * ka - along * along));
    const Vec3 wrist(way.x * distance, way.y * distance, way.z * distance);
    const Vec3 forearm = Normalized(Add(wrist, elbow, -1.0f));
    TurnTo(out[BONE_ARM_R1], Normalized(upper), Normalized(elbow));
    TurnTo(out[BONE_ARM_R2], Normalized(lower), forearm);
    out[BONE_ARM_R2].t = Add(shoulder, elbow, 1.0f);

    //The hand: the thumb's side along the handle, the fingers on along the arm
    const Vec3 handle = Normalized(key.handle);
    const Vec3 fingers = Normalized(Add(forearm, handle, -Dot(forearm, handle)));
    const Vec3 up = Cross(fingers, handle);
    Mat hand;
    hand.r[0][0] = -fingers.x; hand.r[0][1] = up.x; hand.r[0][2] = handle.x;
    hand.r[1][0] = -fingers.y; hand.r[1][1] = up.y; hand.r[1][2] = handle.y;
    hand.r[2][0] = -fingers.z; hand.r[2][1] = up.z; hand.r[2][2] = handle.z;
    hand.t = Vec3(0.0f, 0.0f, 0.0f);
    Mat own = bind[BONE_WRIST_R];
    own.t = Vec3(0.0f, 0.0f, 0.0f);
    Multiply(out[BONE_WRIST_R], hand, own);
    out[BONE_WRIST_R].t = Add(shoulder, wrist, 1.0f);
    grip = Add(out[BONE_WRIST_R].t, fingers, 11.0f);
}

}//namespace BowserBattle
}//namespace Pulsar
