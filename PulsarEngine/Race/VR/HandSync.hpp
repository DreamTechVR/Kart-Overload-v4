#ifndef _PUL_VR_HANDSYNC_
#define _PUL_VR_HANDSYNC_
#include <kamek.hpp>

namespace Pulsar {
namespace VR {

//Hands (and thrown items, see HandItem.cpp) of VR players for the others in the room. Off until the pack has its own approved
//region: nothing is announced or sent then, and every packet is exactly as before.
static const bool ONLINE_SYNC = false;
enum { SYNC_VERSION = 1 }; //announced to the others in an unused byte of RACEHEADER1. The hands are only sent to those who announce the same

#pragma pack(push, 1)
struct HandPacket {
    enum { LEFT = 1, RIGHT = 2, LEFT_MIRRORED = 4, RIGHT_MIRRORED = 8 };
    u8 flags;         //which hands are the player's own; the others stay on the wheel
    u32 position[2];  //the wrist in the kart body's frame, 3 * 10 bits, 0.4 units each
    u32 rotation[2];  //quaternion, its biggest part left out (2 bits which one, 3 * 10 bits the others)
};
#pragma pack(pop)
size_assert(HandPacket, 0x11);

void FillHandPacket(HandPacket& dest); //the local player's
void ReceiveHandPacket(u32 playerId, const HandPacket& packet);

}//namespace VR
}//namespace Pulsar
#endif
