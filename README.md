# Mario Kart Wii: Retro Overload

Source code for the game engine of [Mario Kart Wii: Retro Overload](https://www.mkwiiki.org/wiki/Mario_Kart_Wii:_Retro_Overload) (MKWRO) v2.1. It is built on [Pulsar](https://github.com/MelgMKW/Pulsar) 2.0.1 by MelgMKW. Tracks, models and music are not included.

## Added on top of Pulsar

- **Free Roam:** drive freely around large maps, with no laps or opponents (`PulsarEngine/Gamemodes/FreeRoam`)
- **P Switches:** challenges in Free Roam that unlock costumes (`PulsarEngine/Gamemodes/FreeRoam/Switches.cpp`)
- **Costumes:** alternate outfits for characters, chosen on the character select screen, offline only (`PulsarEngine/UI/Costumes`)
- **Item Rain:** items fall during offline VS races, with its own settings page (`PulsarEngine/Gamemodes/ItemRain`)
- **Bowser's Shell:** a new item in its own slot, so no existing item is replaced (`PulsarEngine/Race/NewItems`)
- **Item settings:** every item can be turned off on its own (`PulsarEngine/Race/NewItems/ItemToggles.cpp`)
- **Languages:** the mod's own text in German, French, Spanish and Japanese (Japanese is not finished or tested on a Japanese disc), chosen by the console's language, with English as backup (`System::LoadLanguage` in `PulsarEngine/PulsarSystem.cpp`)
- **Console filter** for choosing cups in VS and Time Trials (`PulsarEngine/SlotExpansion/ConsoleFilter.cpp`)
- **Bowser Battle:** a third battle mode where you are a giant Bowser on foot and smash every kart with a hammer (`PulsarEngine/Gamemodes/BowserBattle`). Offline, one arena and Bowser's side only for now. It needs its own models, button and messages in the pack, which are not included here. Not tested on a real Wii yet
- **Racers:** choose 2 to 24 racers for offline VS races, or up to 100 in Dolphin (`PulsarEngine/Race/Racers`). Place numbers from 13th on need the pack file `Assets/PlaceFont.bin`, which is not included here. 24 racers has not been tested on a real Wii yet
- **VR on a PC:** steer with your own hands on the wheel, and hold and throw items with your right hand, using [DolphinXR](https://github.com/iChris4/dolphinXR) v0.6.6. The game's part is in `PulsarEngine/Race/VR`; the setup wizard and the cockpit script are in `VR/Overload VR Setup`. Tested with a Quest 3S through SteamVR. Showing other players your hands online is built but switched off (`ONLINE_SYNC` in `HandSync.hpp`)
- Settings and crash fixes

## Building

You need Windows and CodeWarrior for Wii 1.7 (`mwcceppc.exe`), which is not included. Keep this repository in a folder path without spaces.

1. Set the `MWCC` environment variable to the path of `mwcceppc.exe`. Put quotes around the path if it has spaces in it.
2. Run `BuildMKWRO.bat`.
3. The result is `build/Code.pul`. It goes in the pack's `Binaries` folder.

## Credits

- [MelgMKW](https://github.com/MelgMKW/Pulsar) for Pulsar
- [Retro Rewind Team](https://github.com/Retro-Rewind-Team/rr-pulsar) and ZPL for the Item Rain code that MKWRO's version is adapted from
- [Retro Rewind Team](https://github.com/Retro-Rewind-Team/rr-pulsar) for the custom characters code that the costumes on the character select screen are based on
- vinichenzo279-wq for [MKW100](https://github.com/vinichenzo279-wq/mkw100) (GPL-3.0), whose research the Racers setting is based on
- [iChris4](https://github.com/iChris4/dolphinXR) for DolphinXR and its first-person cockpit script, which the VR script is a changed version of
- Everyone credited in Pulsar's own README below

## License

Pulsar is under the MIT License (see `LICENSE`). Item Rain and part of the costume code are adapted from Retro Rewind, and the Racers code uses address lists from MKW100. Both are under the GNU GPL v3, so MKWRO as a whole is released under the GNU GPL v3 (see `LICENSE-GPL-3.0.txt`). The VR script `first-person.lua` is under the GNU GPL v2 or later (see `VR/Overload VR Setup/files/GPL-2.0-or-later.txt`).

---

The original Pulsar README follows.

# Pulsar

Pulsar is a Mario Kart Wii Kamek-Based engine to create CT distributions. It comes with its own [software](../main/PulsarPackCreator/Executable) to aid in building custom distributions, and multiple quality of life features:

Core:
- Cup select expansion
- Settings that are directly modifiable in-game, including in friend rooms
- Up to four time-trial modes (150cc, 150cc feather, 200cc and 200cc feather)
- Ghost saving on all tracks and all four modes (on the SD on console and on the NAND on dolphin)
- Support for staff ghosts should the creator make them
- KO mode
- OnlineTT mode
- LEX support
- [XPF support](https://github.com/Gabriela-Orzechowska/LE-CODE-XPF) (from Gabriela)
- [USB GCN Support](https://github.com/Gabriela-Orzechowska/MKW-Cosmos/blob/main/code/System/WUP028.hpp) (from Gabriela)


UI:
- A speedometer that is flush with the game UI
- In-game crediting of track authors
- Between Races Change Combo, which has its own UI along with a randomize button
- Team selection, where the host of a room can manually set the team of each player. Moreover, team VS has been edited to play exactly as normal VS while keeping the coloured minimap icons and the scoreboard after races.
- Boot in wiimmfi directly
- Better ghost replay which allows multi ghost watching and point-of-view switching
- Added toggable items


Sound:
- BRSAR entry size patch to make all brstms loop normally
- Conditionnal channel switches; the game will only switch channel (on Koopa Cape for example) if the currently playing brstm has at least as many channels as the brsar entry requires.
- BRSTM Volume, much like it works in CTGP by editing byte 0x3F of any BRSTM
- BRSTM expansion
- Optional Music speedUp on final lap (the music is sped up when you cross the line instead of switching to the fast lap version)


Gameplay:
- 200cc support
- Ultra Mini-Turbos
- Mega TCs
- CLF78 and stebler's feather
- Support for custom CC distribution
- COOB (both kHacker35000vr's and Riidefi's versions)

AI Usage
- 2.0 and up has code written by Opus 5

Network:
- Rooms that can only be joined by people on the same pack (including the same version)
- A much faster Host Always Wins where the host selects the next track directly in the race.
- Worldwides that work as on vanilla
- The features that impact gameplay the most (200cc, UMTs, feather, mega TCs) can be turned off in the software when making your distribution. Pulsar can also be used as a base to add your own features. CTTP is such an example. The software only outputs the tracks and a config file, but the code binaries can be modified to fit your needs.


Credits:
- Treeki for [Kamek](https://github.com/Treeki/Kamek/tree/master). The engine has been ever so slightly modified to create a new output format which combines the usual 4 binaries. 
