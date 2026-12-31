#ifndef _PUL_BOWSERPOSE_
#define _PUL_BOWSERPOSE_
#include <kamek.hpp>

//The giant Bowser's body: poses the bones of his driver model (made for sitting in a kart) by hand, so that he can stand, walk
//and swing. Model units: his feet are at the origin, he looks at +z and is about 200 tall
namespace Pulsar {
namespace BowserBattle {

struct Mat { //world = r * local + t
    float r[3][3];
    Vec3 t;
};

struct PoseKey {
    float lean, twist, face, mouth, knee, spread; //degrees
    float leftDown, leftForward, leftBend; //the empty hand's arm
    Vec3 hand; //where the hammer hand goes
    Vec3 handle; //the way the handle points out of it
};
extern const PoseKey KEY_IDLE, KEY_RAISED, KEY_SLAM;
void MixKeys(PoseKey& dest, const PoseKey& a, const PoseKey& b, float t);

enum Bone {
    BONE_ROOT, BONE_LEG_L1, BONE_LEG_L2, BONE_ANKLE_L, BONE_LEG_R1, BONE_LEG_R2, BONE_ANKLE_R, BONE_SPIN,
    BONE_ARM_L1, BONE_ARM_L2, BONE_WRIST_L, BONE_ARM_R1, BONE_ARM_R2, BONE_WRIST_R, BONE_FACE, BONE_MOUTH, BONE_TAIL_1, BONE_TAIL_2,
    BONE_COUNT
};
extern const char* const BONE_NAMES[BONE_COUNT];

//bind: the model's own standing pose. walk: radians, half a turn per step. grip: where the handle sits in the hand
void MakePose(Mat (&out)[BONE_COUNT], const Mat (&bind)[BONE_COUNT], const PoseKey& key, float walk, float walkAmount, Vec3& grip);

float Root(float value);
void SinCos(float radians, float& sinus, float& cosinus);
Vec3 Normalized(const Vec3& v);
Vec3 Cross(const Vec3& a, const Vec3& b);
inline float Dot(const Vec3& a, const Vec3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline Vec3 Add(const Vec3& a, const Vec3& b, float k) { return Vec3(a.x + b.x * k, a.y + b.y * k, a.z + b.z * k); }
Vec3 Rotate(const Mat& m, const Vec3& v);

}//namespace BowserBattle
}//namespace Pulsar
#endif
