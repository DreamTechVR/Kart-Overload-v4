#ifndef _PUL_VR_HANDITEM_
#define _PUL_VR_HANDITEM_
#include <kamek.hpp>
#include <Race/NewItems/ItemTables.hpp>

namespace Pulsar {
namespace VR {

//At 0x80003A00, written by the VR script every field, except reply
struct Shared {
    u32 magic;
    u32 tick;             //goes up while the script runs
    u32 flags;
    u32 throwCount;       //goes up when the hand throws
    float hand[12];       //0x10 the right hand in the kart body's frame (rotation, meters already turned into units)
    float velocity[3];    //0x40 at the last throw, same frame, units per frame
    float unitsPerMeter;  //0x4c
    u32 reply;            //0x50 written here
    u32 ownHands;         //0x54 1 left, 2 right: that wrist is where the player's own hand is
    float wrists[2][12];  //0x58 left, right, in the kart body's frame
};
size_assert(Shared, 0xb8);

enum {
    MAGIC = 0x4D4B5652, //MKVR
    FLAG_HAND_FREE = 1,
    REPLY_HAS_ITEM = 1,
    REPLY_THROWABLE = 2
};
inline volatile Shared& GetShared() { return *reinterpret_cast<volatile Shared*>(0x80003A00); }
bool IsScriptRunning(); //wrote its place in the last frames

static const float NORMAL_SWING = 3.0f;    //meters per second
static const float HAND_TOP = 0.11f;       //meters from the middle of the fist to where an item stands on it
static const float SAFE_DISTANCE = 350.0f; //units from the kart

}//namespace VR
}//namespace Pulsar
#endif
