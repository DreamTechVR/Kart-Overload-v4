#include <kamek.hpp>
#include <MarioKartWii/Kart/KartCollision.hpp>
#include <MarioKartWii/Item/ItemManager.hpp>
#include <MarioKartWii/Item/ItemBehaviour.hpp>
#include <Gamemodes/ItemRain/ItemRain.hpp>

// Ground-collision handlers for item objects that never lie on the ground in a normal race.
// During Item Rain, driving into one of them gives you that item and uses it right away.
// Originally by Brawlboxgaming, adapted for Retro Rewind's Item Rain, then for MKWRO.
// (The Blooper/Feather slot, 0x808b54e8, stays with Race/Feather.cpp.)
namespace Pulsar {
namespace ItemRain {

static int UseItem(Kart::Collision* kartCollision, ItemId id) {
    if (IsActive()) {
        Item::Player& player = Item::Manager::sInstance->players[kartCollision->GetPlayerIdx()];
        player.inventory.currentItemCount++;
        Item::Behavior::behaviourTable[id].useFunction(player);
    }
    return -1;
}

static int ShockCanLand(Kart::Collision* c) { return UseItem(c, LIGHTNING); }
static int MegaCanLand(Kart::Collision* c) { return UseItem(c, MEGA_MUSHROOM); }
static int POWCanLand(Kart::Collision* c) { return UseItem(c, POW_BLOCK); }
static int GoldenCanLand(Kart::Collision* c) { return UseItem(c, MUSHROOM); }
static int BulletCanLand(Kart::Collision* c) { return UseItem(c, BULLET_BILL); }

kmWritePointer(0x808b54b8, ShockCanLand);
kmWritePointer(0x808b54d0, MegaCanLand);
kmWritePointer(0x808b54f4, POWCanLand);
kmWritePointer(0x808b5500, GoldenCanLand);
kmWritePointer(0x808b550c, BulletCanLand);

}  // namespace ItemRain
}  // namespace Pulsar
