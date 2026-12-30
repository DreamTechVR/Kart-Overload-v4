#include <Race/Racers/Racers.hpp>
#include <Race/Racers/Engine.hpp>
#include <MarioKartWii/UI/Page/Menu/VSSettings.hpp>
#include <MarioKartWii/UI/Section/SectionMgr.hpp>
#include <core/rvl/OS/OSCache.hpp>
#include <IO/IO.hpp>
#include <UI/UI.hpp>

//MKWRO: a "Racers" row under "Races" on the VS rules page (Pages::VSSettings). It loads the race count row's own layout
//files. Where the row goes on the page was learned from MKW100 by vinichenzo279-wq (GPL-3.0).
extern "C" UIControl* mkwroVSCreateControl(Pages::VSSettings* page, u32 id);         //808530b8
extern "C" UIControl* mkwroVSCreateExternalControl(Pages::VSSettings* page, u32 id); //80853028
extern "C" u32 mkwroVSSettingsCtor[]; //806284c8

namespace Pulsar {
namespace Racers {

static u32 racerCount = DEFAULT_RACERS;

static bool IsDolphin() {
    static s32 isDolphin = -1;
    if(isDolphin < 0) {
        const s32 fd = IO::OpenFix("/dev/dolphin", IOS::MODE_NONE);
        if(fd >= 0) IOS::Close(fd);
        isDolphin = fd >= 0;
    }
    return isDolphin != 0;
}

u32 GetMaxRacers() {
    const u32 max = IsDolphin() ? MAX_RACERS_DOLPHIN : MAX_RACERS_WII;
    return max < MAX_RACERS_ENGINE ? max : MAX_RACERS_ENGINE;
}

void ApplyCount(RacedataScenario& menus) {
    const RacedataSettings& settings = menus.settings;
    //The course intro before the first race is a CPU race too, and loads the karts for that race; the title screen's demo is none of ours
    const bool isDemo = settings.gametype == GAMETYPE_CPU_RACE && SectionMgr::sInstance->nextSectionId != SECTION_VS_RACE_INTRO;
    if(settings.gamemode != MODE_VS_RACE || isDemo || settings.cpuMode == CPU_NONE) {
        SetExtras(menus, 0);
        return;
    }
    for(u32 i = 0; i < INLINE_RACERS; ++i) {
        PlayerType& type = menus.players[i].playerType;
        if(type == PLAYER_CPU || type == PLAYER_NONE) type = i < racerCount ? PLAYER_CPU : PLAYER_NONE;
    }
    SetExtras(menus, racerCount);
}

//Only used to give the row's controls other handlers; never constructed
class RacersUpDown : public UpDownControl {
public:
    void OnRight(u32 hudSlotId, u32 childId) {
        if(this->curSelectedOption + 1 >= this->optionsCount) this->PlaySound(SOUND_ID_CANNOT, hudSlotId);
        else this->HandleRightPress(hudSlotId, childId);
    }
    void OnLeft(u32 hudSlotId, u32 childId) {
        if(this->curSelectedOption == 0) this->PlaySound(SOUND_ID_CANNOT, hudSlotId);
        else this->HandleLeftPress(hudSlotId, childId);
    }
    void OnClick(u32 hudSlotId, u32 childId) { //with the pointer, child 0 is the right arrow and 1 the left one
        if((childId == 0 && this->curSelectedOption + 1 >= this->optionsCount) || (childId == 1 && this->curSelectedOption == 0)) this->PlaySound(SOUND_ID_CANNOT, hudSlotId);
        else this->HandleClick(hudSlotId, childId);
    }
private:
    static const u32 SOUND_ID_CANNOT = 0xe; //SE_UI_TAB_OK_NONE
};

//The row's own page handlers; the page is their subject
class RacersPage : public Pages::VSSettings {
public:
    void OnRacersText(TextUpDownValueControl::TextControl& control, u32 optionId) {
        racerCount = optionId + MIN_RACERS;
        Text::Info info;
        info.intToPass[0] = racerCount;
        control.SetMessage(UI::BMG_RACERS_VALUE, &info);
    }
    void OnRacersSelect(UpDownControl& control, u32 hudSlotId) {
        this->bottomText->SetMessage(UI::BMG_RACERS_BOTTOM);
    }
};

struct Row {
    UpDownControl upDown;
    TextUpDownValueControl value;
    PtmfHolder_2A<Page, void, TextUpDownValueControl::TextControl&, u32> onTextChange;
    PtmfHolder_2A<Page, void, UpDownControl&, u32> onSelect;
};

static const u32 ROW_ID = 6; //5 radio rows and the race count come first
static const float ROW_STEP = 20.0f;

static void MoveDown(UIControl& control, float distance) {
    for(int i = 0; i < 4; ++i) control.positionAndscale[i].position.y -= distance;
}

//The arrows and the value have positions of their own
static void MoveDownWithChildren(UIControl& control, float distance) {
    MoveDown(control, distance);
    ControlGroup& children = control.childrenGroup;
    for(u32 i = 0; i < children.controlCount; ++i) {
        UIControl* child = children.GetControl(i);
        if(child != nullptr) MoveDownWithChildren(*child, distance);
    }
}

static UIControl* CreateRow(Pages::VSSettings& page) {
    Row* row = new Row;
    UpDownControl& upDown = row->upDown;
    TextUpDownValueControl& value = row->value;

    row->onTextChange.subject = &page;
    row->onTextChange.ptmf = &RacersPage::OnRacersText;
    row->onSelect.subject = &page;
    row->onSelect.ptmf = &RacersPage::OnRacersSelect;

    page.AddControl(page.controlCount++, upDown, 0);
    const u32 max = GetMaxRacers();
    if(racerCount > max) racerCount = max;
    upDown.Load(max - MIN_RACERS + 1, racerCount - MIN_RACERS, UI::controlFolder, "VSSettingUpDownBase", "UpDownRaceNum",
        "VSSettingUpDownButtonR", "RightButton", "VSSettingUpDownButtonL", "LeftButton", &value, 1, 0, false, true, true);
    upDown.SetOnClickHandler(*page.upDownClickHandler);
    upDown.SetOnSelectHandler(row->onSelect);
    upDown.id = 1;
    upDown.onRightPressHandler.ptmf = &RacersUpDown::OnRight;
    upDown.onLeftPressHandler.ptmf = &RacersUpDown::OnLeft;
    upDown.onClickHandlerObj.ptmf = &RacersUpDown::OnClick;
    upDown.SetMessage(UI::BMG_RACERS);

    value.Load(UI::controlFolder, "VSSettingUpDownValue", "Value", "VSSettingUpDownText", "Text");
    value.SetOnTextChangeHandler(row->onTextChange);

    MoveDownWithChildren(upDown, ROW_STEP);
    return &upDown;
}

static UIControl* CreateControl(Pages::VSSettings* page, u32 id) {
    if(id == ROW_ID) return CreateRow(*page);
    return mkwroVSCreateControl(page, id);
}

static UIControl* CreateExternalControl(Pages::VSSettings* page, u32 id) { //the OK button makes room for the row
    UIControl* ok = mkwroVSCreateExternalControl(page, id);
    if(ok != nullptr) {
        MoveDown(*ok, 12.0f);
        for(int i = 0; i < 4; ++i) ok->positionAndscale[i].scale.z *= 0.85f;
    }
    return ok;
}

//The page's vtable (808da3c8) has no US address in versions.txt. The page's constructor has one, so the address is taken from
//its "lis r4, high; addi r4, r4, low", right in every region. Without them there is no Racers row
static void AddRacersRow() {
    const u32 lis = mkwroVSSettingsCtor[41], addi = mkwroVSSettingsCtor[44];
    if((lis >> 16) != 0x3C80 || (addi >> 16) != 0x3884 || mkwroVSSettingsCtor[31] != 0x38800006) return;
    u32* vtable = reinterpret_cast<u32*>((lis << 16) + static_cast<s16>(addi & 0xFFFF));
    vtable[0x84 / 4] = reinterpret_cast<u32>(&CreateExternalControl);
    vtable[0x88 / 4] = reinterpret_cast<u32>(&CreateControl);
    mkwroVSSettingsCtor[31] = 0x38800007; //7 rows instead of 6
    OS::DCStoreRange(&mkwroVSSettingsCtor[31], 4);
    OS::ICInvalidateRange(&mkwroVSSettingsCtor[31], 4);
}
static BootHook RacersRow(AddRacersRow, 5);

}//namespace Racers
}//namespace Pulsar
