#ifndef _PUL_NEWITEMS_TABLES_
#define _PUL_NEWITEMS_TABLES_
#include <kamek.hpp>
#include <MarioKartWii/Item/ItemBehaviour.hpp>

//Room for item IDs past the game's 19. The game keeps 0x13 unused and 0x14 as "no item",
//so new items start at 0x15 (BOWSER_SHELL in Identifiers.hpp).
namespace Pulsar {
namespace NewItems {

enum {
    VANILLA_ITEM_COUNT = 0x13,
    ITEM_COUNT = 0x16, //0x00-0x12 vanilla, 0x13 unused, 0x14 ITEM_NONE, 0x15 BOWSER_SHELL
};

//The behaviour table the game uses instead of Item::Behavior::behaviourTable (refilled every race)
Item::Behavior& GetBehavior(ItemId id);

//BowserShell.cpp: clears its per-race lists (called when the item tables are refilled)
void ResetBowserShell();

//Uncomment for a test build: item boxes give Bowser's Shell nearly every time and BowserDebug.txt is written.
//The normal odds are bowserOdds in ItemTables.cpp.
//#define BOWSER_TEST

}//namespace NewItems
}//namespace Pulsar

#endif
