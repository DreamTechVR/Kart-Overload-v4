#ifndef _PUL_NEWITEMS_TOGGLES_
#define _PUL_NEWITEMS_TOGGLES_
#include <kamek.hpp>
#include <MarioKartWii/System/Identifiers.hpp>

//The Items settings pages: every item can be turned off on its own. Offline the player's own settings count, in friend
//rooms the host's, in public rooms nothing is turned off. Masks have one bit per ItemId.
namespace Pulsar {
namespace NewItems {

u32 GetDisabledItemsSetting();         //the player's own settings
bool IsItemDisabled(ItemId id);        //in the current race
bool CanItemAppear(ItemId id);         //not disabled, and not left out by Free Roam

//Fills an empty odds column (one u8 per item, cols apart) with the items that can appear
void FillEmptyColumn(u8* weights, u32 cols);

}//namespace NewItems
}//namespace Pulsar

#endif
