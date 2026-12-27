#include <kamek.hpp>
#include <MarioKartWii/UI/Page/Menu/SinglePlayer.hpp>
#include <MarioKartWii/Item/ItemManager.hpp>
#include <PulsarSystem.hpp>
#include <UI/UI.hpp>
#include <Settings/UI/SettingsPanel.hpp>
#include <Gamemodes/ItemRain/ItemRain.hpp>
#include <Gamemodes/FreeRoam/FreeRoam.hpp>
//Implements 4 TT modes by splitting the "Time Trials" button
//MKWRO: also splits "VS" into VS Race and Item Rain, and "Battle" into Battle and Free Roam


namespace Pulsar {
static void SetCC();
namespace UI {



// MKWRO: the VS button is also split, into "VS Race" (button 2) and "Item Rain" (an extra button).
// Button ids: 0 GP, 1 TT, 2 VS, 3 Battle, 4.. the extra TT modes, then Item Rain, Free Roam, Settings.
// Battle is split the same way, into "Battle" (button 3) and "Free Roam" (PulBFTwo.brctr).
static u32 GetTTExtraCount() {
    const System* system = System::sInstance;
    const bool hasFeather = system->GetInfo().HasFeather();
    const bool has200cc = system->GetInfo().Has200cc();
    return hasFeather + has200cc + (hasFeather && has200cc); //0, 1 or 3
}
static u32 GetItemRainId() { return 4 + GetTTExtraCount(); }
static u32 GetFreeRoamId() { return GetItemRainId() + 1; }
static u32 GetSettingsId() { return GetFreeRoamId() + 1; }
static bool IsTTButton(u32 id) { return id == 1 || (id > 3 && id < GetItemRainId()); }

void CorrectButtonCount(Pages::SinglePlayer* page) {
    page->externControlCount = GetSettingsId() + 1;
    new (page) Page;
}
kmCall(0x806266b8, CorrectButtonCount);
kmWrite32(0x806266d4, 0x60000000);

UIControl* CreateExternalControls(Pages::SinglePlayer* page, u32 id) {
    if(id == GetSettingsId()) {
        PushButton* button = new(PushButton);
        page->AddControl(page->controlCount++, *button, 0);
        const char* name =  "Settings1P";
        button->Load(UI::buttonFolder, name, name, page->activePlayerBitfield, 0, false);
        return button;
    }
    return page->Pages::SinglePlayer::CreateExternalControl(id);

}
kmWritePointer(0x808D9F84, CreateExternalControls);

//kmWrite32(0x8084f080, 0x7F89E378); //get idx in r9
static void LoadCorrectBRCTR(PushButton& button, const char* folder, const char* ctr, const char* variant, u32 localPlayerField) {
    register int idx;
    asm(mr idx, r28;);
    Pages::SinglePlayer* page = button.parentGroup->GetParentPage<Pages::SinglePlayer>();
    const System* system = System::sInstance;
    char newVariant[0x15];

    const u32 ttExtras = GetTTExtraCount();
    if(ttExtras > 0 && IsTTButton(idx)) {
        u32 varId = 0;
        switch(ttExtras) {
            case(1):
                ctr = "PulTTTwo";
                if(idx != 1) {
                    if(system->GetInfo().Has200cc()) varId = 1;
                    else varId = 2;
                }
                break;
            case(3):
                ctr = "PulTTFour";
                if(idx != 1) varId = idx - 3;
                break;
        }
        snprintf(newVariant, 0x15, "%s_%d", ctr, varId);
        variant = newVariant;
    }
    else if(idx == 2 || idx == GetItemRainId()) {
        ctr = "PulVSTwo";
        snprintf(newVariant, 0x15, "%s_%d", ctr, idx == 2 ? 0 : 1);
        variant = newVariant;
    }
    //Free Roam not installed (no /FreeRoam/zones.json): Battle keeps its full-width button and Free Roam is hidden
    else if((idx == 3 && FreeRoam::IsInstalled()) || idx == GetFreeRoamId()) {
        ctr = "PulBFTwo";
        snprintf(newVariant, 0x15, "%s_%d", ctr, idx == 3 ? 0 : 1);
        variant = newVariant;
    }

    const bool hidden = idx == GetFreeRoamId() && !FreeRoam::IsInstalled();
    button.Load(folder, ctr, variant, localPlayerField, 0, hidden);
    if(hidden) button.isHidden = true;
    page->curMovieCount = 0;
}
kmCall(0x8084f084, LoadCorrectBRCTR);


//kmWrite32(0x8084f08c, 0x60000000);
//kmWrite32(0x8084f094, 0x38030001);
//kmWrite32(0x8084f098, 0x60000000);

//Hacky custom CalcDistance so that the navigating the single player menu is intuitive
//Rows from top to bottom: GP (0) | TT (1, 4..) | VS Race (2), Item Rain | Battle (3), Free Roam
static int FixCalcDistance(const ControlManipulator& subject, const ControlManipulator& other, Directions direction) {
    const s32 subId = static_cast<PushButton*>(subject.actionHandlers[0]->subject)->buttonId;
    const s32 destId = static_cast<PushButton*>(other.actionHandlers[0]->subject)->buttonId;
    const s32 itemRainId = GetItemRainId();
    const s32 freeRoamId = GetFreeRoamId();
    const u32 ttExtras = GetTTExtraCount();
    const bool up = direction == DIRECTION_UP;
    const bool down = direction == DIRECTION_DOWN;
    s32 preferred = -1;
    if(subId == 0 && down) preferred = 1;
    else if(IsTTButton(subId)) {
        if(up) preferred = 0;
        else if(down) {
            //left half of the TT row goes to VS Race, right half to Item Rain
            bool isRight = false;
            if(ttExtras == 1) isRight = subId == 4;
            else if(ttExtras == 3) isRight = subId >= 5;
            preferred = isRight ? itemRainId : 2;
        }
    }
    else if(subId == 2 || subId == itemRainId) {
        if(up) {
            if(subId == 2 || ttExtras == 0) preferred = 1;
            else preferred = ttExtras == 1 ? 4 : 5;
        }
        else if(down) preferred = subId == 2 || !FreeRoam::IsInstalled() ? 3 : freeRoamId;
    }
    else if(subId == 3 && up) preferred = 2;
    else if(subId == freeRoamId && up) preferred = itemRainId;
    if(preferred >= 0 && destId == preferred) return 1;
    return subject.CalcDistanceBothWrapping(other, direction);
}

static void SetDistanceFunc(ControlsManipulatorManager& mgr) {
    mgr.distanceFunc = &FixCalcDistance;
}
kmCall(0x8084ef68, SetDistanceFunc);


void OnButtonSelect(Pages::SinglePlayer* page, PushButton& button, u32 hudSlotId) {
    const s32 id = button.buttonId;
    if(id == GetSettingsId()) {
        page->bottomText->SetMessage(BMG_SETTINGSBUTTON_BOTTOM);
        return;
    }
    if(id == GetItemRainId()) {
        button.buttonId = 2;
        page->Pages::SinglePlayer::OnExternalButtonSelect(button, hudSlotId);
        button.buttonId = id;
        page->bottomText->SetMessage(BMG_ITEMRAIN_BOTTOM);
        return;
    }
    if(id == GetFreeRoamId()) {
        button.buttonId = 2;
        page->Pages::SinglePlayer::OnExternalButtonSelect(button, hudSlotId);
        button.buttonId = id;
        page->bottomText->SetMessage(BMG_FREEROAM_BOTTOM);
        return;
    }
    const u32 ttExtras = GetTTExtraCount();
    if(ttExtras > 0 && IsTTButton(id)) {
        button.buttonId = 1;
        page->Pages::SinglePlayer::OnExternalButtonSelect(button, hudSlotId);
        button.buttonId = id;
        u32 bmgId = BMG_TT_MODE_BOTTOM_SINGLE;
        const System* system = System::sInstance;
        switch(ttExtras) {
            case(1):
                if(id > 3) {
                    if(system->GetInfo().Has200cc()) bmgId += 1;
                    else bmgId += 2;
                }
                break;
            case(3):
                if(id > 3) bmgId = bmgId + id - 3;
                break;
        }
        page->bottomText->SetMessage(bmgId);
    }
    else page->Pages::SinglePlayer::OnExternalButtonSelect(button, hudSlotId);
}
kmWritePointer(0x808D9F64, &OnButtonSelect);



//Sets the ttMode based on which button was clicked, and whether Item Rain is on
void OnButtonClick(Pages::SinglePlayer* page, PushButton& button, u32 hudSlotId) {
    const u32 id = button.buttonId;
    if(id == GetSettingsId()) {
        ExpSection::GetSection()->GetPulPage<SettingsPanel>()->prevPageId = PAGE_SINGLE_PLAYER_MENU;
        page->nextPageId = static_cast<PageId>(SettingsPanel::id);
        page->EndStateAnimated(0, button.GetAnimationFrameSize());
        return;
    }

    const bool isTT = IsTTButton(id);
    const bool isItemRain = id == GetItemRainId();
    const bool isFreeRoam = id == GetFreeRoamId();
    if(isFreeRoam && !FreeRoam::IsInstalled()) return; //hidden button: never reachable, but never start it either
    if(isTT || isFreeRoam) button.buttonId = 1; //Free Roam is a Time Trial underneath (one racer)
    else if(isItemRain) button.buttonId = 2;
    page->Pages::SinglePlayer::OnButtonClick(button, hudSlotId);
    button.buttonId = id;
    ItemRain::selected = isItemRain;
    FreeRoam::selected = isFreeRoam;

    System* system = System::sInstance;
    if(isTT) {
        TTMode mode = TTMODE_150;
        switch(GetTTExtraCount()) {
            case(1):
                if(id > 3) {
                    if(system->GetInfo().Has200cc()) mode = TTMODE_200;
                    else mode = TTMODE_150_FEATHER;
                }
                break;
            case(3):
                if(id > 3) mode = (TTMode)(id - 3);
                break;
        }
        system->ttMode = mode;
        SetCC();
    }
}
kmWritePointer(0x808BBED0, OnButtonClick);
}//namespace UI

//Sets the CC (based on the mode) when retrying after setting a time, as racedata's CC is overwritten usually
static void SetCC() {
    const System* system = System::sInstance;
    EngineClass cc = CC_150;
    if(system->ttMode == TTMODE_200 || system->ttMode == TTMODE_200_FEATHER) cc = CC_100;
    Racedata::sInstance->menusScenario.settings.engineClass = cc;
}
kmBranch(0x805e1ef4, SetCC);
kmBranch(0x805e1d58, SetCC);

}//namespace Pulsar