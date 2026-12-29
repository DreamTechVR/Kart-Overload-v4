#ifndef _FREEROAM_
#define _FREEROAM_
#include <kamek.hpp>
#include <MarioKartWii/System/Identifiers.hpp>
#include <MarioKartWii/UI/Page/Menu/Menu.hpp>

//MKWRO Free Roam: the tracks are linked zones of one open world. Each zone is its own edited .szs in /FreeRoam/<map>/
//(not a track in Config.pul). There are no laps and no CPUs; driving through an exit tunnel loads the next zone
//and puts the kart at the same place in the world, facing the same way.
namespace Pulsar {
namespace FreeRoam {

//One exit, in the zone's own coordinates: crossing the vertical plane through point with outward normal
//(nx, nz), within halfWidth along the tangent and inside the tunnel height, switches to zone "to".
struct Exit {
    u8 to;
    float point[3];
    float nx, nz;
    float tx, tz;
    float halfWidth;
    float height;
};

//World transform of a zone (same maths as the map tools' zone_clip.to_world / to_local):
//world.xz = worldAnchor.xz + R(local.xz - localAnchor.xz); world.y = local.y + worldAnchor.y - localAnchor.y
struct Zone {
    const char* file; //FreeRoam/<map>/<file>.szs
    CourseId slot;    //vanilla course slot it runs in (music, slot-specific objects)
    float cos, sin;
    float worldAnchor[3];
    float localAnchor[3];
    const Exit* exits;
    u32 exitCount;
};

//One world, chosen by "map" in zones.json (map 1 is maps[0]). Its zones only link to each other.
struct Map {
    u32 startZone; //index in zones
    bool items;    //item boxes and the item roulette
};

extern bool selected; //set by the single player menu's Free Roam button

bool IsSelectedOffline(); //chosen, offline, single player VS: used while menus and the race scene load
bool IsActive();          //same, inside the running race
bool IsInstalled();       //"/FreeRoam/zones.json" is on the (Riivolution-patched) disc: else the mode is hidden
u32 GetMap();             //1 or higher: the folder in /FreeRoam
const char* GetZoneFile();
bool HasItems();          //Free Roam is selected and its map has item boxes
bool IsItemExcluded(ItemId id); //HasItems, and the map's item boxes never have this item
void LoadZone(const char* file); //fades out and starts another track of the map at its own start
void StartMap();          //points the next race section at the start of the chosen map
void DriftSelectNext(Pages::Menu& page, PageId id, PushButton& button); //next page after drift select

}//namespace FreeRoam
}//namespace Pulsar
#endif
