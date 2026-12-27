#include <core/nw4r/ut/Misc.hpp>
#include <MarioKartWii/UI/Page/Menu/CourseSelect.hpp>
#include <SlotExpansion/CupsConfig.hpp>
#include <SlotExpansion/UI/ExpCupSelect.hpp>
#include <UI/UI.hpp>
#include <Settings/Settings.hpp>
#include <SlotExpansion/UI/ConsoleSelect.hpp>
#include <SlotExpansion/UI/ExpansionUIMisc.hpp>




//Create
namespace Pulsar {
namespace UI {

ExpCupSelect::ExpCupSelect() {
    internControlCount += 2;
    onRightArrowSelectHandler.subject = this;
    onRightArrowSelectHandler.ptmf = &ExpCupSelect::OnRightArrowSelect;
    onLeftArrowSelectHandler.subject = this;
    onLeftArrowSelectHandler.ptmf = &ExpCupSelect::OnLeftArrowSelect;
    onStartPressHandler.subject = this;
    onStartPressHandler.subject = this;
    onStartPressHandler.ptmf = &ExpCupSelect::OnStartPress;
    onBackPressHandler.subject = this;
    onBackPressHandler.ptmf = &ExpCupSelect::OnBackPress;
    randomizedId = PULSARID_NONE;
    this->controlsManipulatorManager.SetGlobalHandler(START_PRESS, onStartPressHandler, false, false);
    onSwitchPressHandler.subject = this;
    onSwitchPressHandler.ptmf = &ExpCupSelect::OnSwitchPress;
    this->controlsManipulatorManager.SetGlobalHandler(SWITCH_PRESS, onSwitchPressHandler, false, false);
    this->defaultNextPageId = this->nextPageId;
    this->passBackOnActive = false;
    onButtonClickHandler.subject = this; //the back button
    onButtonClickHandler.ptmf = &ExpCupSelect::OnBackButtonClick;

    CupsConfig* cupsConfig = CupsConfig::sInstance;
    cupsConfig->ToggleCTs(System::sInstance->IsContext(PULSAR_CT));
    if (cupsConfig->GetTotalCupCount() <= 8) {
        this->arrows.leftArrow.manipulator.inaccessible = true;
        this->arrows.leftArrow.isHidden = true;
        this->arrows.rightArrow.manipulator.inaccessible = true;
        this->arrows.rightArrow.isHidden = true;
    }
}

void ExpCupSelect::OnActivate() {
    this->randomizedId = PULSARID_NONE;
    this->nextPageId = this->defaultNextPageId; //the console menu changes it
    RefreshCupButtons(this->ctrlMenuCupSelectCup, false); //the console filter may have changed the cups
    this->UpdateArrows();
    Pages::CupSelect::OnActivate();
}

//MKWRO: arrows only when there are more than 8 cups (the console filter can leave fewer)
void ExpCupSelect::UpdateArrows() {
    const bool hidden = CupsConfig::sInstance->GetTotalCupCount() <= 8;
    this->arrows.leftArrow.manipulator.inaccessible = hidden;
    this->arrows.leftArrow.isHidden = hidden;
    this->arrows.rightArrow.manipulator.inaccessible = hidden;
    this->arrows.rightArrow.isHidden = hidden;
}

void ExpCupSelect::OnSwitchPress(u32 hudSlotId) {
    this->OpenConsoleMenu(false);
}

//viaBack: Back on filtered cups goes to the console menu (instead of the drift page), and Back there then leaves
bool ExpCupSelect::OpenConsoleMenu(bool viaBack) {
    if (!CupsConfig::IsFilterMode() || this->randomizedId != PULSARID_NONE) return false;
    ConsoleSelect* consolePage = ExpSection::GetSection()->GetPulPage<ConsoleSelect>();
    if (consolePage == nullptr) return false;
    consolePage->exitOnBack = viaBack;
    this->nextPageId = static_cast<PageId>(ConsoleSelect::id);
    this->EndStateAnimated(viaBack ? 1 : 0, 0.0f);
    return true;
}

void ExpCupSelect::OnBackButtonClick(PushButton& button, u32 hudSlotId) {
    if (CupsConfig::sInstance->IsFilterActive() && this->OpenConsoleMenu(true)) return;
    this->randomizedId = PULSARID_NONE;
    CupSelect::OnButtonClick(button, hudSlotId);
}


//Patch distance func to remove horizontal wrapping
static void CupSelectDistanceFunc(ControlsManipulatorManager* manipulator, u32 type) {
    if (CupsConfig::sInstance->GetCtsTrackCount() != 0) type = 1;
    manipulator->SetDistanceFunc(type);
}
kmCall(0x80841248, CupSelectDistanceFunc);
//SheetSelect
UIControl* ExpCupSelect::CreateControl(u32 controlId) {
    if (controlId == 2) {
        this->AddControl(2, this->arrows, 0);
        arrows.SetRightArrowHandler(this->onRightArrowSelectHandler);
        arrows.SetLeftArrowHandler(this->onLeftArrowSelectHandler);
        const char* rightArrow = "CupsArrowR";
        const char* leftArrow = "CupsArrowL";
        arrows.Load(UI::buttonFolder, rightArrow, rightArrow, leftArrow, leftArrow, 1, 0, false);
        ++this->controlCount;
        return &this->arrows;
    }
    else if (controlId == 3) {
        this->AddControl(3, this->randomControl, 0);
        ControlLoader loader(&this->randomControl);
        loader.Load(UI::controlFolder, "PULInstruction", "RandomCup", nullptr);
        this->randomControl.SetMessage(BMG_RANDOM_CUP);
        return &this->randomControl;
    }
    else return CupSelect::CreateControl(controlId);
}

void ExpCupSelect::OnRightArrowSelect(SheetSelectControl& control, u32 hudSlotId) {
    this->OnArrowSelect(2);
}

void ExpCupSelect::OnLeftArrowSelect(SheetSelectControl& control, u32 hudSlotId) {
    this->OnArrowSelect(-2);
}

void ExpCupSelect::OnArrowSelect(s32 direction) {
    const CupsConfig* cupsConfig = CupsConfig::sInstance;
    CtrlMenuCupSelectCup& cups = this->ctrlMenuCupSelectCup;
    cups.curCupID = cupsConfig->GetNextCupId(static_cast<PulsarCupId>(cups.curCupID), direction);
    this->ctrlMenuCupSelectCourse.UpdateTrackList(cups.curCupID);
    PushButton** buttons = reinterpret_cast<PushButton**>(cups.childrenGroup.controlArray);
    for (int i = 0; i < 8; ++i) {
        const PulsarCupId nextId = cupsConfig->GetNextCupId(static_cast<PulsarCupId>(buttons[i]->buttonId), direction);
        buttons[i]->buttonId = nextId;
        this->UpdateCupData(nextId, *buttons[i]);
    }

}

void ExpCupSelect::OnStartPress(u32 hudSlotId) {
    const GameMode gamemode = Racedata::sInstance->menusScenario.settings.gamemode;
    const bool isValid = gamemode == MODE_TIME_TRIAL || gamemode == MODE_VS_RACE;
    if (isValid && this->randomizedId == -1) {
        const CupsConfig* cupsConfig = CupsConfig::sInstance;
        //MKWRO: with a console filter, pick from the filtered tracks; the id is then a position in the filtered cups (0x100 + index)
        if (cupsConfig->IsFilterActive()) {
            Random random;
            this->randomizedId = static_cast<PulsarId>(PULSARID_FIRSTCT + random.NextLimited(cupsConfig->GetFilterCount()));
        }
        else this->randomizedId = cupsConfig->RandomizeTrack();
        for (int i = 0; i < 8; ++i) reinterpret_cast<PushButton**>(this->ctrlMenuCupSelectCup.childrenGroup.controlArray)[i]->manipulator.inaccessible = true;
        this->arrows.leftArrow.manipulator.inaccessible = true;
        this->arrows.rightArrow.manipulator.inaccessible = true;
        this->backButton.Select(0);
    }
}

void ExpCupSelect::AfterControlUpdate() {
    if (this->passBackOnActive) { //Back on the console menu (opened with Back): continue to the page before cup select
        this->passBackOnActive = false;
        this->randomizedId = PULSARID_NONE;
        CupSelect::OnBackPress(0);
        return;
    }
    CupSelect::AfterControlUpdate();
    CupsConfig* cupsConfig = CupsConfig::sInstance;
    const GameMode gamemode = Racedata::sInstance->menusScenario.settings.gamemode;
    const bool isValid = gamemode == MODE_TIME_TRIAL || gamemode == MODE_VS_RACE;
    if (!isValid) {
        this->randomControl.isHidden = true;
    }
    else {
        this->randomControl.isHidden = false;
        PushButton** buttons = reinterpret_cast<PushButton**>(this->ctrlMenuCupSelectCup.childrenGroup.controlArray);
        if (this->randomizedId != PULSARID_NONE && cupsConfig->IsFilterActive()) {
            //MKWRO: filtered cups: find the button showing the random track's cup, otherwise scroll towards it
            const PulsarCupId target = CupsConfig::ConvertCup_PulsarTrackToCup(this->randomizedId);
            s32 found = -1;
            for (int i = 0; i < 8; ++i) if (!buttons[i]->isHidden && buttons[i]->buttonId == target) found = i;
            if (found < 0) this->arrows.rightArrow.HandleScroll(0, -1);
            else {
                buttons[found]->Select(0);
                buttons[found]->HandleClick(0, 0);
                Pages::CourseSelect* coursePage = SectionMgr::sInstance->curSection->Get<Pages::CourseSelect>();
                CourseButton& courseButton = coursePage->CtrlMenuCourseSelectCourse.courseButtons[this->randomizedId % 4];
                cupsConfig->SaveSelectedCourse(courseButton);
                courseButton.Select(0);
                this->randomizedId = PULSARID_NONE;
                for (int i = 0; i < 8; ++i) buttons[i]->manipulator.inaccessible = buttons[i]->isHidden;
                this->UpdateArrows();
            }
        }
        else if (this->randomizedId != PULSARID_NONE) {
            SheetSelectControl::SheetSelectButton* arrow;
            const u32 subtraHend = !cupsConfig->HasRegs() * 8;
            const u32 randomizedCupButtonIdx = CupsConfig::ConvertCup_PulsarIdToIdx(CupsConfig::ConvertCup_PulsarTrackToCup(this->randomizedId)) - subtraHend;
            const u32 button0Idx = CupsConfig::ConvertCup_PulsarIdToIdx(static_cast<PulsarCupId>(buttons[0]->buttonId)) - subtraHend;
            const u32 button7Idx = CupsConfig::ConvertCup_PulsarIdToIdx(static_cast<PulsarCupId>(buttons[7]->buttonId)) - subtraHend;
            const u32 cupCount = cupsConfig->GetTotalCupCount();

            bool isCurOnScreen = false;
            for (int i = 0; i < 8; ++i) {
                u32 cupIdx = (button0Idx + i) % cupCount;
                if (cupIdx == randomizedCupButtonIdx) isCurOnScreen = true;
            }
            u32 low = nw4r::ut::Abs<s32>(randomizedCupButtonIdx - button0Idx);
            low = nw4r::ut::Min(low, cupCount - low);
            u32 high = nw4r::ut::Abs<s32>(randomizedCupButtonIdx - button7Idx);
            high = nw4r::ut::Min(high, cupCount - high);
            if (!isCurOnScreen) {
                if (high <= low) arrow = &this->arrows.rightArrow;
                else arrow = &this->arrows.leftArrow;
                arrow->HandleScroll(0, -1);
            }
            else {

                u32 finalButtonIdx = nw4r::ut::Abs<s32>(randomizedCupButtonIdx - button7Idx);
                finalButtonIdx = 7 - nw4r::ut::Min(finalButtonIdx, cupCount - finalButtonIdx);
                buttons[finalButtonIdx]->Select(0);
                buttons[finalButtonIdx]->HandleClick(0, 0);
                Pages::CourseSelect* coursePage = SectionMgr::sInstance->curSection->Get<Pages::CourseSelect>();
                CourseButton& courseButton = coursePage->CtrlMenuCourseSelectCourse.courseButtons[this->randomizedId % 4];
                cupsConfig->SaveSelectedCourse(courseButton);
                courseButton.Select(0);
                //coursePage->CtrlMenuCourseSelectCourse.courseButtons[this->randomizedId % 4].HandleClick(0, -1);
                this->randomizedId = PULSARID_NONE;
                for (int i = 0; i < 8; ++i) buttons[i]->manipulator.inaccessible = false;
                this->arrows.leftArrow.manipulator.inaccessible = cupsConfig->GetCtsTrackCount() == 0; //keep the arrows inaccessible if there are no cts
                this->arrows.rightArrow.manipulator.inaccessible = cupsConfig->GetCtsTrackCount() == 0; //keep the arrows inaccessible if there are no cts

            }

        }
    }
}

void ExpCupSelect::OnBackPress(u32 hudSlotId) {
    if (this->randomizedId == PULSARID_NONE && CupsConfig::sInstance->IsFilterActive() && this->OpenConsoleMenu(true)) return;
    this->randomizedId = PULSARID_NONE;
    CupSelect::OnBackPress(hudSlotId);
}

//Disable movies
void ExpCupSelect::OnMoviesActivate(u32 r4) {}

kmWrite32(0x808404f8, 0x60000000);

//brlyt TPL stuff
const char* regCupNames[8] ={ "kinoko", "koura", "flower", "banana", "star", "konoha", "oukan", "thunder" };



void ExpCupSelect::UpdateCupData(PulsarCupId pulsarCupId, LayoutUIControl& control) {
    u32 bmgId;
    char tplName[0x20];
    Text::Info info;
    CupsConfig* cupsConfig = CupsConfig::sInstance;
    if (cupsConfig->IsFilterActive() && !CupsConfig::IsRegCup(pulsarCupId)) {
        //MKWRO console filter: "<console> Cup <n>", with the console's image or else the icon of the first track's cup
        const Console console = cupsConfig->GetFilterConsole();
        const u32 cupIdx = pulsarCupId - PULSARCUPID_FIRSTCT;
        info.bmgToPass[0] = BMG_CONSOLE_NAMES + console;
        info.intToPass[0] = cupIdx + 1;
        control.SetMessage(BMG_CONSOLE_CUP, &info);
        snprintf(tplName, 0x20, "console_%s.tpl", ConsoleSelect::consoleTags[console]);
        if (TryChangeImage(control, tplName)) return;
        const PulsarId first = cupsConfig->GetFilteredTrack(cupIdx * 4);
        const PulsarCupId firstCup = CupsConfig::ConvertCup_PulsarTrackToCup(first);
        const u32 realCupId = CupsConfig::ConvertCup_PulsarIdToRealId(firstCup);
        if (CupsConfig::IsRegCup(firstCup)) snprintf(tplName, 0x20, "tt_cup_icon_%s_00.tpl", &cupTPLs[realCupId][8]);
        else snprintf(tplName, 0x20, "icon_%03d.tpl", realCupId % System::sInstance->GetInfo().GetCupIconCount());
        ChangeImage(control, "icon", tplName);
        ChangeImage(control, "icon_light_01", tplName);
        ChangeImage(control, "icon_light_02", tplName);
        return;
    }
    u32 realCupId = CupsConfig::ConvertCup_PulsarIdToRealId(pulsarCupId);
    if (CupsConfig::IsRegCup(pulsarCupId)) {
        snprintf(tplName, 0x20, "tt_cup_icon_%s_00.tpl", &cupTPLs[realCupId][8]);
        bmgId = BMG_REGCUPS;
    }
    else {
        u32 tplId = realCupId;
        u16 iconCount = System::sInstance->GetInfo().GetCupIconCount();
        if (realCupId > iconCount - 1) {
            wchar_t cupName[0x20];
            swprintf(cupName, 0x20, L"Cup %d", realCupId);
            info.strings[0] = cupName;
            tplId = tplId % iconCount;
            realCupId = 0;
            bmgId = BMG_TEXT;
        }
        else bmgId = BMG_CUPS;
        snprintf(tplName, 0x20, "icon_%03d.tpl", tplId);
    }
    control.SetMessage(bmgId + realCupId, &info);
    ChangeImage(control, "icon", tplName);
    ChangeImage(control, "icon_light_01", tplName);
    ChangeImage(control, "icon_light_02", tplName);
}



}//namespace UI
}//namespace Pulsar