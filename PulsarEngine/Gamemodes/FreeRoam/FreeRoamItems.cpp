#include <kamek.hpp>
#include <MarioKartWii/System/Random.hpp>
#include <MarioKartWii/Item/ItemSlot.hpp>
#include <MarioKartWii/Objects/ObjectsMgr.hpp>
#include <Gamemodes/FreeRoam/FreeRoam.hpp>
#include <Race/NewItems/ItemTables.hpp>

//Item boxes in Free Roam, for the maps that have them (Map::items). Free Roam runs as a Time Trial, where the
//game creates no item boxes, never starts the roulette, turns item collisions off and hands out three mushrooms.
//All of that hangs on two "is Time Trial" flags, set once per race load; both are cleared here for such a map only, so every
//real Time Trial (normal, feather, 200cc) and every other mode keeps the game's own values.
namespace Item {
void InitModeFlags();          //807bd1d0: fills the item code's mode flags from the race's gamemode
u8 GetPlayerPlace(u8 playerId); //807bd374: race position, 1-12
}
extern "C" u8 mkwroItemModeIsTT; //809c38bc
extern "C" u8 mkwroItemModeIsVS; //809c38ba
extern "C" ObjectsMgr* mkwroObjectsMgrCtor(ObjectsMgr* mgr); //8082a38c

namespace Pulsar {
namespace FreeRoam {

static void InitItemModeFlags() {
    Item::InitModeFlags();
    if(!HasItems()) return;
    mkwroItemModeIsTT = 0;
    mkwroItemModeIsVS = 1; //only picks the VS odds instead of the Grand Prix ones
}
kmCall(0x8078cac0, InitItemModeFlags);

//ObjectsMgr + 0x55 "Time Trial": CreateAllObjects (8082757c) then skips every kind of item box
static ObjectsMgr* CreateObjectsMgr(ObjectsMgr* mgr) {
    ObjectsMgr* ret = mkwroObjectsMgrCtor(mgr);
    if(HasItems()) reinterpret_cast<u8*>(ret)[0x55] = 0;
    return ret;
}
kmCall(0x8082a7b4, CreateObjectsMgr);

//A lone player is always 1st, which would only ever give 1st place items: each box rolls for a random place
static u8 GetItemPlace(u8 playerId) {
    if(!HasItems()) return Item::GetPlayerPlace(playerId);
    Random random;
    return random.NextLimited(12) + 1;
}
kmCall(0x80798cc4, GetItemPlace);

//Items that only hit the driver or do nothing with nobody else around, and Bullet Bill, which would drive off
//along the enemy path of the outer road from anywhere on the map
static const u8 excluded[] = { BLUE_SHELL, LIGHTNING, BLOOPER, POW_BLOCK, THUNDER_CLOUD, BULLET_BILL };
bool IsItemExcluded(ItemId id) {
    if(!HasItems()) return false;
    for(int i = 0; i < sizeof(excluded); ++i) if(excluded[i] == id) return true;
    return false;
}

//The odds are squeezed into as many columns as there are players: keep all 12, then drop the items above
static void ProcessOdds(Item::ItemSlotData* data, Item::ItemSlotData::Probabilities* odds) {
    if(!HasItems()) {
        data->PostProcessVSTable(odds);
        return;
    }
    const u32 players = data->playerCount;
    data->playerCount = 12;
    data->PostProcessVSTable(odds);
    data->playerCount = players;
    for(int place = 0; place < 12; ++place) {
        u16* column = &odds->probabilities[place * NewItems::ITEM_COUNT];
        for(int i = 0; i < sizeof(excluded); ++i) column[excluded[i]] = 0;
    }
}
kmCall(0x807bb1ac, ProcessOdds);
kmCall(0x807bb1b8, ProcessOdds);

}//namespace FreeRoam
}//namespace Pulsar
