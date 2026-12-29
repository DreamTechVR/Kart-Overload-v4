#include <kamek.hpp>
#include <PulsarSystem.hpp>
#include <Config.hpp>
#include <Settings/SettingsParam.hpp>

namespace Pulsar {

namespace Settings {

u8 Params::radioCount[Params::pageCount] ={
    3, 5, 3, 5, 2, //menu, race, host, OTT, KO
    6, 1, 1 //MKWRO: Item Rain, Items, Free Roam

};
u8 Params::scrollerCount[Params::pageCount] ={ 1, 1, 1, 0, 2, 0, 0, 0 }; //menu, race, host, OTT, KO, Item Rain, Items, Free Roam

u8 Params::buttonsPerPagePerRow[Params::pageCount][Params::maxRadioCount] = //first row is PulsarSettingsType, 2nd is rowIdx of radio
{
    { 2, 2, 3, 0, 0, 0 }, //Menu 
    { 2, 2, 2, 2, 3, 0 }, //Race
    { 2, 4, 2, 0, 0, 0 }, //Host
    { 3, 3, 2, 2, 2, 0 }, //OTT
    { 2, 2, 0, 0, 0, 0 }, //KO
    { 4, 2, 2, 2, 2, 2 }, //MKWRO: Item Rain (frequency, harmful items, blue shells, bullets, megas, stars)
    { 2, 0, 0, 0, 0, 0 }, //MKWRO: Items (POW Block)
    { 2, 0, 0, 0, 0, 0 }, //MKWRO: Free Roam (P Switches)
};

u8 Params::optionsPerPagePerScroller[Params::pageCount][Params::maxScrollerCount] =
{
    { 5, 7, 0, 0, 0}, //Menu 
    { 4, 0, 0, 0, 0}, //Race
    { 7, 0, 0, 0, 0}, //Host
    { 0, 0, 0, 0, 0}, //OTT
    { 4, 4, 0, 0, 0}, //KO
    { 0, 0, 0, 0, 0}, //MKWRO: Item Rain
    { 0, 0, 0, 0, 0}, //MKWRO: Items
    { 0, 0, 0, 0, 0}, //MKWRO: Free Roam
};

}//namespace Settings
}//namespace Pulsar



