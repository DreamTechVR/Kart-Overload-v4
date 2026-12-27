#ifndef _CONSOLESELECT_
#define _CONSOLESELECT_
#include <kamek.hpp>
#include <MarioKartWii/UI/Page/Menu/Menu.hpp>
#include <MarioKartWii/UI/Ctrl/SheetSelect.hpp>
#include <SlotExpansion/CupsConfig.hpp>
#include <UI/UI.hpp>

//MKWRO: console filter menu. Opened from offline TT/VS cup select with the switch button (- / X / Z).
//Three big cards (copies of the cup button) scroll with the arrows; each card shows /button/timg/console_<tag>.tpl
//from UIAssets when it exists, otherwise just the console name. The card uses its own animations (consol_w010_cup_*)
//so the name stays visible when the card is not highlighted.
namespace Pulsar {
namespace UI {

class ConsoleSelect : public Pages::MenuInteractable {
public:
    static const PulPageId id = PULPAGE_CONSOLESELECT;
    static const u32 cardCount = 3;
    static const char* consoleTags[CONSOLE_COUNT];

    ConsoleSelect();
    void OnActivate() override;
    int GetActivePlayerBitfield() const override;
    int GetPlayerBitfield() const override;
    ManipulatorManager& GetManipulatorManager() override;
    UIControl* CreateExternalControl(u32 id) override;
    UIControl* CreateControl(u32 id) override;
    void SetButtonHandlers(PushButton& button) override;

private:
    void OnCardClick(PushButton& button, u32 hudSlotId);
    void OnCardSelect(PushButton& button, u32 hudSlotId);
    void OnCardDeselect(PushButton& button, u32 hudSlotId) {};
    void OnBackButtonClick(PushButton& button, u32 hudSlotId);
    void OnBackButtonSelect(PushButton& button, u32 hudSlotId) {};
    void OnBackButtonDeselect(PushButton& button, u32 hudSlotId) {};
    void OnBackPress(u32 hudSlotId);
    void OnSwitchPress(u32 hudSlotId); //- / X / Z again: back to All Tracks
    void OnRightArrowSelect(SheetSelectControl& control, u32 hudSlotId);
    void OnLeftArrowSelect(SheetSelectControl& control, u32 hudSlotId);
    void Scroll(s32 direction);
    void UpdateCards();
    Console GetCardConsole(u32 cardIdx) const { return static_cast<Console>((this->firstConsole + cardIdx) % CONSOLE_COUNT); }

    PtmfHolder_2A<ConsoleSelect, void, PushButton&, u32> onCardClickHandler;
    PtmfHolder_2A<ConsoleSelect, void, PushButton&, u32> onCardSelectHandler;
    PtmfHolder_2A<ConsoleSelect, void, PushButton&, u32> onCardDeselectHandler;
    PtmfHolder_2A<ConsoleSelect, void, SheetSelectControl&, u32> onRightArrowSelectHandler;
    PtmfHolder_2A<ConsoleSelect, void, SheetSelectControl&, u32> onLeftArrowSelectHandler;
    PtmfHolder_1A<ConsoleSelect, void, u32> onSwitchPressHandler;
    PushButton cards[cardCount];
    SheetSelectControl arrows;
    u32 firstConsole;
public:
    bool exitOnBack; //opened with Back from filtered cups: Back here leaves cup select as well
};

}//namespace UI
}//namespace Pulsar
#endif
