#ifndef _FREEROAMSWITCHES_
#define _FREEROAMSWITCHES_
#include <kamek.hpp>

//MKWRO P Switches: driving over one in Free Roam starts a challenge (coins, rings, flag, catch, speed); done = the switch stays pressed.
//Every switch is described in "/FreeRoam/switches.txt" (MKWRU/FreeRoam/switches.txt), with its own ID, 1 to 128.
//Costumes can ask for pressed switches: see UI/Costumes/Costumes.hpp.
namespace Pulsar {
namespace FreeRoam {

enum { MAX_SWITCH_ID = 128, SWITCH_WORDS = MAX_SWITCH_ID / 32, MAX_UNLOCKED = 32 };
enum { LAUNCH_STAR_SEEN = 0xFFFF }; //in unlockedCostumes: not a costume, the main menu has announced the Launch Star

//What is saved, in the 20 reserved words of Settings::MiscParams: files from before the switches have zeroes there
struct SwitchSave {
    u32 pressed[SWITCH_WORDS]; //bit (ID - 1)
    u16 unlockedCostumes[MAX_UNLOCKED]; //hashes of "<Character>/<Costume name>", 0 = free; kept when the switches are reset
};

SwitchSave& GetSwitchSave();
bool HasLaunchStar(); //every switch is pressed, and switches.txt has a Launch Star
void ResetSwitches(); //from the settings; costumes already unlocked stay unlocked

}//namespace FreeRoam
}//namespace Pulsar
#endif
