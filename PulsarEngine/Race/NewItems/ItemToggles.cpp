#include <kamek.hpp>
#include <MarioKartWii/Item/ItemManager.hpp>
#include <MarioKartWii/Item/ItemPlayer.hpp>
#include <MarioKartWii/Item/ItemSlot.hpp>
#include <MarioKartWii/System/Random.hpp>
#include <Gamemodes/FreeRoam/FreeRoam.hpp>
#include <Race/NewItems/ItemTables.hpp>
#include <Race/NewItems/ItemToggles.hpp>
#include <Settings/Settings.hpp>
#include <PulsarSystem.hpp>

//Turning items off: ItemTables.cpp takes them out of the odds. This file does the rest: the game gives a Mushroom whenever it
//has nothing else to give, which would be wrong with Mushrooms turned off, and would be the only item left with everything off.

namespace Pulsar {
namespace NewItems {

//The rows of the settings pages, in order (texts: 64000, 66000, 67000 and 68000 in the messages file)
struct TogglePage {
    Settings::UserType type;
    u8 items[Settings::Params::maxRadioCount]; //ITEM_NONE = no row
};
static const TogglePage togglePages[] = {
    { Settings::SETTINGSTYPE_ITEMS, { POW_BLOCK, LIGHTNING, BLOOPER, THUNDER_CLOUD, BLUE_SHELL, BOWSER_SHELL } }, //POW first, as in 2.1's save files
    { Settings::SETTINGSTYPE_ITEMS2, { GREEN_SHELL, TRIPLE_GREEN_SHELL, RED_SHELL, TRIPLE_RED_SHELL, BOBOMB, FAKE_ITEM_BOX } },
    { Settings::SETTINGSTYPE_ITEMS3, { MUSHROOM, TRIPLE_MUSHROOM, GOLDEN_MUSHROOM, MEGA_MUSHROOM, STAR, BULLET_BILL } },
    { Settings::SETTINGSTYPE_ITEMS4, { BANANA, TRIPLE_BANANA, ITEM_NONE, ITEM_NONE, ITEM_NONE, ITEM_NONE } },
};

u32 GetDisabledItemsSetting() {
    const Settings::Mgr& settings = Settings::Mgr::Get();
    u32 mask = 0;
    for(int page = 0; page < sizeof(togglePages) / sizeof(TogglePage); ++page) {
        for(int row = 0; row < Settings::Params::maxRadioCount; ++row) {
            const u32 item = togglePages[page].items[row];
            if(item != ITEM_NONE && settings.GetUserSettingValue(togglePages[page].type, row) == ITEMSSETTING_DISABLED) mask |= 1 << item;
        }
    }
    return mask;
}

bool IsItemDisabled(ItemId id) { return (System::sInstance->disabledItems & (1 << id)) != 0; }

bool CanItemAppear(ItemId id) {
    if(static_cast<u32>(id) >= ITEM_COUNT || id == UNKNOWN_0x13 || id == ITEM_NONE) return false;
    return !IsItemDisabled(id) && !FreeRoam::IsItemExcluded(id);
}

//Too strong to be handed out just because nothing else is left, unless these are the only items turned on
static bool IsStrong(u32 id) {
    return id == BLUE_SHELL || id == LIGHTNING || id == BLOOPER || id == POW_BLOCK || id == THUNDER_CLOUD || id == BULLET_BILL
        || id == GOLDEN_MUSHROOM || id == BOWSER_SHELL;
}

void FillEmptyColumn(u8* weights, u32 cols) {
    for(int strong = 0; strong < 2; ++strong) {
        bool isEmpty = true;
        for(int id = 0; id < ITEM_COUNT; ++id) {
            if(!CanItemAppear(static_cast<ItemId>(id)) || IsStrong(id) != (strong != 0)) continue;
            weights[id * cols] = 10;
            isEmpty = false;
        }
        if(!isEmpty) return;
    }
}

static bool CanAnyItemAppear() {
    for(int id = 0; id < ITEM_COUNT; ++id) if(CanItemAppear(static_cast<ItemId>(id))) return true;
    return false;
}

//What to give when the game would fall back to a Mushroom. ITEM_NONE: nothing can be given now
static ItemId GetFallbackItem(bool checkCapacity) {
    if(CanItemAppear(MUSHROOM)) return MUSHROOM;
    for(int strong = 0; strong < 2; ++strong) {
        u8 items[ITEM_COUNT];
        u32 count = 0;
        for(int id = 0; id < ITEM_COUNT; ++id) {
            const ItemId item = static_cast<ItemId>(id);
            if(!CanItemAppear(item) || IsStrong(id) != (strong != 0)) continue;
            if(checkCapacity && !Item::Manager::IsThereCapacityForItem(item)) continue;
            items[count++] = id;
        }
        if(count != 0) {
            Random random;
            return static_cast<ItemId>(items[random.NextLimited(count)]);
        }
    }
    return ITEM_NONE;
}
static ItemId GetFallbackWithCapacity() { return GetFallbackItem(true); }

//The three "li rX, 4" of the roulette. The registers used here are free at all of them
//Nothing had any odds left (limits, item timers)
asmFunc FallbackDecide() {
    ASM(
        nofralloc;
        stwu r1, -0x10(r1);
        mflr r0;
        stw r0, 0x14(r1);
        bl GetFallbackWithCapacity;
        mr r24, r3;
        lwz r0, 0x14(r1);
        mtlr r0;
        addi r1, r1, 0x10;
        blr;
    )
}
kmCall(0x807bb8b4, FallbackDecide);

//After many boxes the game only gives Mushrooms, and also when there is no room for the item it picked
asmFunc FallbackStart() {
    ASM(
        nofralloc;
        stwu r1, -0x10(r1);
        mflr r0;
        stw r0, 0x14(r1);
        bl GetFallbackWithCapacity;
        lwz r0, 0x14(r1);
        mtlr r0;
        addi r1, r1, 0x10;
        mr r0, r3;
        blr;
    )
}
kmCall(0x807ba138, FallbackStart);
kmCall(0x807ba194, FallbackStart);

//Online, another console said that there is no room for the item: the roulette is already spinning. With nothing else to give,
//it keeps the item it had (skips to 0x807ba49c)
asmFunc FallbackOnline() {
    ASM(
        nofralloc;
        stwu r1, -0x10(r1);
        mflr r0;
        stw r0, 0x14(r1);
        bl GetFallbackWithCapacity;
        lwz r12, 0x14(r1);
        addi r1, r1, 0x10;
        cmpwi r3, 0x14;
        bne hasItem;
        addi r12, r12, 0xc;
        hasItem:;
        mtlr r12;
        mr r0, r3;
        blr;
    )
}
kmCall(0x807ba48c, FallbackOnline);

//Right before the roulette starts to spin (r23): with no item to give it doesn't, and the box was empty (skips to 0x807ba218)
asmFunc CancelEmptyRoulette() {
    ASM(
        nofralloc;
        lwz r0, 0x20(r23);
        cmpwi r0, 0x14;
        beq isEmpty;
        lfs f0, 0(r31);
        blr;
        isEmpty:;
        li r0, 0;
        stb r0, 0x2e(r23); //isItemForcedDueToCapacity
        mflr r12;
        addi r12, r12, 0x70;
        mtlr r12;
        blr;
    )
}
kmCall(0x807ba1a4, CancelEmptyRoulette);

//An item box was hit
static void StartRoulette(Item::PlayerRoulette* roulette, u16 itemBoxType, u8 position, bool isHuman, u32 lotteryType) {
    if(CanAnyItemAppear()) roulette->DecideItem(itemBoxType, position, isHuman, lotteryType);
}
kmCall(0x80798ce0, StartRoulette);

//The pictures the roulette spins through come from the odds; with an empty list the game would read a random picture
static ItemId GetRouletteItem(Item::ItemSlotData* data, u16 itemBoxType, u8 position, ItemId prevItem, bool r7) {
    const ItemId item = data->DecideRouletteItem(itemBoxType, position, prevItem, r7);
    if(CanItemAppear(item)) return item;
    return GetFallbackItem(false);
}
kmCall(0x807ba1e4, GetRouletteItem);
kmCall(0x807ba428, GetRouletteItem);
kmCall(0x807ba598, GetRouletteItem);

//Boxes on the track that drop an item when they break
static bool isDropEmpty = false;
static ItemId DecideDroppedItem(Item::ItemSlotData* data, u16 itemBoxType, u8 position, bool isHuman, bool hasTripleItem, Item::Player* player) {
    ItemId item = data->DecideItem(itemBoxType, position, isHuman, hasTripleItem, player);
    if(!CanItemAppear(item)) item = GetFallbackItem(true);
    isDropEmpty = item == ITEM_NONE;
    return isDropEmpty ? MUSHROOM : item;
}
kmCall(0x8076ef50, DecideDroppedItem);

static void CreateDroppedItem(Item::Manager* mgr, ItemObjId item, const Vec3* pos, Vec3* direction, u32 playerId) {
    if(!isDropEmpty) mgr->CreateItemDirect(item, pos, direction, playerId);
}
kmCall(0x8076efa4, CreateDroppedItem);

//Computer players sometimes get a Banana without an item box
static bool CanCPUGetItem(ItemId id) { return !IsItemDisabled(id) && Item::Manager::IsThereCapacityForItem(id); }
kmCall(0x8072fda4, CanCPUGetItem);

}//namespace NewItems
}//namespace Pulsar
