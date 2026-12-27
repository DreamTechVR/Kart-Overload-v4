#ifndef _PUL_ITEMRAIN_
#define _PUL_ITEMRAIN_
#include <kamek.hpp>

// MKWRO: offline Item Rain, picked with the "Item Rain" half of the split VS button.
// Spawning logic adapted from Retro Rewind's Item Rain (Retro-Rewind-Team/Pulsar-Engine).
namespace Pulsar {
namespace ItemRain {

extern bool selected;  // set by the single player menu: true after clicking Item Rain, false after any other mode
bool IsActive();       // selected, offline, and the race is a VS race

}  // namespace ItemRain
}  // namespace Pulsar
#endif
