#ifndef _PUL_BOWSERBATTLE_
#define _PUL_BOWSERBATTLE_
#include <kamek.hpp>

class RacedataScenario;

//MKWRO Bowser Battle: one player is a giant Bowser on foot, with a hammer; everybody else has to survive until the time is up.
//A battle underneath. Offline for now, the player is Bowser.
namespace Pulsar {
namespace BowserBattle {

extern bool selected; //set by the battle mode page: true after clicking Bowser Battle, false after any other mode
bool IsSelectedOffline(); //selected, one player, and the next (or current) race is an offline battle
bool IsActive(); //the same, in the race
void SetScenario(RacedataScenario& menus); //the player gets Bowser, nobody else does; from FreeRoam.cpp, which owns the hook
void CreateObjects(); //from Switches.cpp, which owns the hook
void PlaceBones(); //after the scene's world matrices; from HandSync.cpp, which owns the hook

}//namespace BowserBattle
}//namespace Pulsar
#endif
