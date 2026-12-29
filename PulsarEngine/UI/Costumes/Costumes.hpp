#ifndef _COSTUMES_
#define _COSTUMES_
#include <kamek.hpp>
#include <MarioKartWii/System/Identifiers.hpp>

//MKWRO costumes: another look for an existing character, picked with - (X / Z) on the character select page.
//Every folder "/Costumes/<Character>/<Costume name>" on the disc (MKWRU/Assets/Costumes in the pack) is one, found at boot:
//nothing has to be registered. The files in it keep the names the game gives them:
//  <vehicle>-<code>.szs (+ _2 and _4: 2 player and 3-4 player split screen): the character in a race, e.g. sa_bike-ys.szs
//  <code>-allkart.szs (+ _BT): the vehicles on the vehicle select page
//  <code>.brres: the model on the character select page, the same file as in Driver.szs. Any model works
//A missing file means the character's normal one is used.
//  unlock.txt: the IDs of the P Switches that have to be pressed for it, e.g. "1, 2" (FreeRoam/switches.txt has them).
//  Without this file the costume can always be picked. Once unlocked it stays unlocked, also when the switches are reset.
namespace Pulsar {
namespace Costumes {

bool Toggle(u8 hudSlotId, CharacterId character); //next costume of that character, then back to normal. false = it has none

/*UNLOCKING. As with the game's own characters, a costume is announced on the next visit of the main menu, not in the race: that
is intended*/
void CheckUnlocks();       //saves every costume whose switches are all pressed as unlocked, and queues its announcement (and the Launch Star's)
bool HasAnnouncement();

}//namespace Costumes
}//namespace Pulsar
#endif
