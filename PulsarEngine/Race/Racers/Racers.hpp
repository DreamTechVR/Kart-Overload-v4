#ifndef _MKWRO_RACERS_
#define _MKWRO_RACERS_
#include <kamek.hpp>
#include <MarioKartWii/Race/RaceData.hpp>

//MKWRO: the "Racers" row on the VS rules page
namespace Pulsar {
namespace Racers {

enum {
    MIN_RACERS = 2,
    DEFAULT_RACERS = 12,
    MAX_RACERS_WII = 24,
    MAX_RACERS_DOLPHIN = 100,
    MAX_RACERS_ENGINE = 100
};

u32 GetMaxRacers();
void ApplyCount(RacedataScenario& menus); //before the game sets up a VS race: CPUs past the chosen count are left out

}//namespace Racers
}//namespace Pulsar
#endif
