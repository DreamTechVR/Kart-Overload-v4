#include <SlotExpansion/CupsConfig.hpp>
#include <SlotExpansion/UI/ExpansionUIMisc.hpp>
#include <UI/UI.hpp>

//MKWRO: console filter for TT/VS cup select.
//A track's console comes from the start of its in-game name ("GCN Baby Park" -> GCN), so a new track sorts itself
//when it is named that way. Tracks without a console tag go to Custom. The 32 regular tracks use a fixed table.

namespace Pulsar {

//Regular tracks in PulsarId order (Mushroom, Shell, Flower, Banana, Star, Leaf, Special, Lightning)
static const u8 regConsoles[32] ={
    CONSOLE_WII, CONSOLE_WII, CONSOLE_WII, CONSOLE_WII,     //LC MMM MG TF
    CONSOLE_GCN, CONSOLE_DS,  CONSOLE_SNES, CONSOLE_N64,    //rPB rYF rGV2 rMR
    CONSOLE_WII, CONSOLE_WII, CONSOLE_WII, CONSOLE_WII,     //MC CM DKS WGM
    CONSOLE_N64, CONSOLE_GBA, CONSOLE_DS,  CONSOLE_GCN,     //rSL SGB rDS rWS
    CONSOLE_WII, CONSOLE_WII, CONSOLE_WII, CONSOLE_WII,     //DC KC MT GV
    CONSOLE_DS,  CONSOLE_GBA, CONSOLE_N64, CONSOLE_GCN,     //rDH BC3 rDK rMC
    CONSOLE_WII, CONSOLE_WII, CONSOLE_WII, CONSOLE_WII,     //DDR MH BC RR
    CONSOLE_SNES, CONSOLE_DS, CONSOLE_GCN, CONSOLE_N64      //MC3 rPG DKM rBC
};

struct ConsolePrefix {
    const wchar_t* prefix;
    u8 console;
};

//Checked in order: "Wii U " must come before "Wii "
static const ConsolePrefix prefixes[] ={
    { L"SNES ", CONSOLE_SNES },
    { L"N64 ", CONSOLE_N64 },
    { L"GBA ", CONSOLE_GBA },
    { L"GCN ", CONSOLE_GCN },
    { L"DS ", CONSOLE_DS },
    { L"Wii U ", CONSOLE_WIIU },
    { L"Wii ", CONSOLE_WII },
    { L"3DS ", CONSOLE_3DS },
    { L"NS1 ", CONSOLE_SWITCH },
    { L"SW1 ", CONSOLE_SWITCH },
    { L"SW ", CONSOLE_SWITCH },
    { L"NS2 ", CONSOLE_SWITCH2 },
    { L"SW2 ", CONSOLE_SWITCH2 },
    { L"Tour ", CONSOLE_TOUR },
    { L"ArcadeGP ", CONSOLE_ARCADE },
    { L"GP ", CONSOLE_ARCADE },
};

static bool StartsWith(const wchar_t* name, const wchar_t* prefix) {
    while (*prefix != 0) {
        if (*name != *prefix) return false;
        ++name;
        ++prefix;
    }
    return true;
}

static Console ConsoleFromName(const wchar_t* name) {
    if (name == nullptr) return CONSOLE_CUSTOM;
    while (*name == 0x1A) { //skip escape sequences (colours etc.) at the start of the name
        const u8* escape = reinterpret_cast<const u8*>(name);
        if (escape[2] < 4) return CONSOLE_CUSTOM;
        name = reinterpret_cast<const wchar_t*>(escape + escape[2]);
    }
    for (int i = 0; i < sizeof(prefixes) / sizeof(ConsolePrefix); ++i) {
        if (StartsWith(name, prefixes[i].prefix)) return static_cast<Console>(prefixes[i].console);
    }
    return CONSOLE_CUSTOM;
}

static u32 GetRealCtCount(u32 definedCupCount, bool hasOddCups) {
    return (definedCupCount - hasOddCups) * 4;
}

void CupsConfig::ClassifyTracks() {
    if (this->trackConsoles[0] != 0xFF) return; //already done
    for (int i = 0; i < 32; ++i) this->trackConsoles[i] = regConsoles[i];
    const u32 ctCount = GetRealCtCount(this->definedCTsCupCount, this->hasOddCups);
    for (int i = 0; i < ctCount; ++i) {
        const PulsarId id = static_cast<PulsarId>(PULSARID_FIRSTCT + i);
        const wchar_t* name = UI::GetCustomMsg(UI::GetTrackBMGId(id, true));
        if (name == nullptr) name = UI::GetCustomMsg(UI::BMG_TRACKS + i);
        this->trackConsoles[32 + i] = ConsoleFromName(name);
    }
}

Console CupsConfig::GetTrackConsole(PulsarId id) {
    this->ClassifyTracks();
    if (IsReg(id)) return id < 32 ? static_cast<Console>(this->trackConsoles[id]) : CONSOLE_CUSTOM;
    const u32 idx = id - PULSARID_FIRSTCT;
    if (idx >= GetRealCtCount(this->definedCTsCupCount, this->hasOddCups)) return CONSOLE_CUSTOM;
    return static_cast<Console>(this->trackConsoles[32 + idx]);
}

u32 CupsConfig::CountConsoleTracks(Console console) {
    this->ClassifyTracks();
    const u32 ctCount = GetRealCtCount(this->definedCTsCupCount, this->hasOddCups);
    const bool withRegs = this->regsMode > 0;
    if (console == CONSOLE_ALL) return ctCount + withRegs * 32;
    u32 count = 0;
    if (withRegs) for (int i = 0; i < 32; ++i) if (this->trackConsoles[i] == console) ++count;
    for (int i = 0; i < ctCount; ++i) if (this->trackConsoles[32 + i] == console) ++count;
    return count;
}

void CupsConfig::SetFilter(Console console) {
    this->ClassifyTracks();
    const u32 ctCount = GetRealCtCount(this->definedCTsCupCount, this->hasOddCups);
    const bool withRegs = this->regsMode > 0;
    u32 count = 0;
    if (console != CONSOLE_ALL) {
        if (withRegs) for (int i = 0; i < 32; ++i) if (this->trackConsoles[i] == console) this->filterView[count++] = i;
        for (int i = 0; i < ctCount; ++i) if (this->trackConsoles[32 + i] == console) this->filterView[count++] = PULSARID_FIRSTCT + i;
    }
    if (count == 0) console = CONSOLE_ALL;
    this->filterConsole = console;
    this->filterCount = count;
    this->filterCupCount = (count + 3) / 4;

    if (this->IsFilterActive()) {
        this->lastSelectedCup = PULSARCUPID_NONE; //forces SanitizeFilterCup to place the cursor on the selected track
        this->SanitizeFilterCup();
    }
    else { //back to every track: go to the cup that has the selected track
        const PulsarId selected = this->selectedCourse;
        PulsarCupId cup = PULSARCUPID_FIRSTCT;
        if (IsReg(selected)) {
            if (this->HasRegs() && selected < 32) cup = static_cast<PulsarCupId>(selected / 4);
        }
        else {
            u32 idx = selected - PULSARID_FIRSTCT;
            if (idx < ctCount) {
                if (this->isAlphabeticalLayout) idx = this->invertedAlphabeticalArray[idx];
                cup = static_cast<PulsarCupId>(PULSARCUPID_FIRSTCT + idx / 4);
            }
            else this->selectedCourse = this->ConvertTrack_PulsarCupToTrack(cup, 0);
        }
        this->lastSelectedCup = cup;
        this->lastSelectedCupButtonIdx = this->GetTotalCupCount() > 8 ? (CupsConfig::ConvertCup_PulsarIdToIdx(cup) & 1) : 0;
    }
}

void CupsConfig::SanitizeFilterCup() {
    if (!this->IsFilterActive()) return;
    u32 idx = 0xFFFFFFFF;
    for (int i = 0; i < this->filterCount; ++i) {
        if (this->filterView[i] == this->selectedCourse) {
            idx = i;
            break;
        }
    }
    if (idx == 0xFFFFFFFF) {
        idx = 0;
        this->selectedCourse = static_cast<PulsarId>(this->filterView[0]);
    }
    const u32 cupIdx = idx / 4;
    const PulsarCupId cup = static_cast<PulsarCupId>(PULSARCUPID_FIRSTCT + cupIdx);
    const u32 buttonIdx = this->filterCupCount <= 8 ? cupIdx : (cupIdx & 1);
    const bool buttonIdxValid = this->filterCupCount <= 8 ? this->lastSelectedCupButtonIdx == cupIdx : this->lastSelectedCupButtonIdx < 8;
    if (this->lastSelectedCup != cup || !buttonIdxValid) {
        this->lastSelectedCup = cup;
        this->lastSelectedCupButtonIdx = buttonIdx;
    }
}

PulsarId CupsConfig::RandomizeFilteredTrack() const {
    Random random;
    return static_cast<PulsarId>(this->filterView[random.NextLimited(this->filterCount)]);
}

}//namespace Pulsar
