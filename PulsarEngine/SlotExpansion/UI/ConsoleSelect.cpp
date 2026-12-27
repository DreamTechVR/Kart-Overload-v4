#include <SlotExpansion/UI/ConsoleSelect.hpp>
#include <SlotExpansion/UI/ExpCupSelect.hpp>

namespace Pulsar {
namespace UI {

//Image names: /button/timg/console_<tag>.tpl in UIAssets. console_none.tpl is a blank image used when a console has none.
const char* ConsoleSelect::consoleTags[CONSOLE_COUNT] ={
    "all", "snes", "n64", "gba", "gcn", "ds", "wii", "3ds", "wiiu", "switch", "switch2", "tour", "arcade", "custom"
};

ConsoleSelect::ConsoleSelect() {
    hasBackButton = true;
    externControlCount = 0;
    internControlCount = cardCount + 1; //cards + arrows
    extraControlNumber = 0;
    controlSources = 2;
    titleBmg = BMG_CONSOLE_TITLE;
    nextPageId = PAGE_NONE;
    prevPageId = PAGE_CUP_SELECT;
    nextSection = SECTION_NONE;
    movieStartFrame = -1;
    isLocked = false;
    controlCount = 0;
    activePlayerBitfield = 1;
    firstConsole = CONSOLE_COUNT - 1;
    exitOnBack = false;

    onCardClickHandler.subject = this;
    onCardClickHandler.ptmf = &ConsoleSelect::OnCardClick;
    onCardSelectHandler.subject = this;
    onCardSelectHandler.ptmf = &ConsoleSelect::OnCardSelect;
    onCardDeselectHandler.subject = this;
    onCardDeselectHandler.ptmf = &ConsoleSelect::OnCardDeselect;
    onRightArrowSelectHandler.subject = this;
    onRightArrowSelectHandler.ptmf = &ConsoleSelect::OnRightArrowSelect;
    onLeftArrowSelectHandler.subject = this;
    onLeftArrowSelectHandler.ptmf = &ConsoleSelect::OnLeftArrowSelect;

    //back button
    onButtonClickHandler.subject = this;
    onButtonClickHandler.ptmf = &ConsoleSelect::OnBackButtonClick;
    onButtonSelectHandler.subject = this;
    onButtonSelectHandler.ptmf = &ConsoleSelect::OnBackButtonSelect;
    onButtonDeselectHandler.subject = this;
    onButtonDeselectHandler.ptmf = &ConsoleSelect::OnBackButtonDeselect;
    onBackPressHandler.subject = this;
    onBackPressHandler.ptmf = &ConsoleSelect::OnBackPress;

    this->controlsManipulatorManager.Init(1, false);
    this->SetManipulatorManager(controlsManipulatorManager);
    this->controlsManipulatorManager.SetGlobalHandler(BACK_PRESS, onBackPressHandler, false, false);
    onSwitchPressHandler.subject = this;
    onSwitchPressHandler.ptmf = &ConsoleSelect::OnSwitchPress;
    this->controlsManipulatorManager.SetGlobalHandler(SWITCH_PRESS, onSwitchPressHandler, false, false);
}

UIControl* ConsoleSelect::CreateControl(u32 id) {
    if(id > cardCount) return nullptr;
    const u32 count = this->controlCount;
    this->controlCount++;
    if(id < cardCount) {
        char variant[0x10];
        snprintf(variant, 0x10, "Button%d", id);
        PushButton& card = this->cards[id];
        this->AddControl(count, card, 0);
        card.Load(UI::buttonFolder, "PulConsoleCard", variant, 1, 0, false);
        card.buttonId = id;
        card.SetOnClickHandler(this->onCardClickHandler, 0);
        card.SetOnSelectHandler(this->onCardSelectHandler);
        card.SetOnDeselectHandler(this->onCardDeselectHandler);
        return &card;
    }
    this->AddControl(count, this->arrows, 0);
    this->arrows.SetRightArrowHandler(this->onRightArrowSelectHandler);
    this->arrows.SetLeftArrowHandler(this->onLeftArrowSelectHandler);
    this->arrows.Load(UI::buttonFolder, "PulConsoleArrowR", "CupsArrowR", "PulConsoleArrowL", "CupsArrowL", 1, 0, false);
    return &this->arrows;
}

void ConsoleSelect::OnActivate() {
    const Console cur = CupsConfig::sInstance->GetFilterConsole();
    this->firstConsole = (cur + CONSOLE_COUNT - 1) % CONSOLE_COUNT; //current filter in the middle card
    Pages::MenuInteractable::OnActivate();
    this->UpdateCards();
    this->cards[1].SelectInitial(0);
    this->OnCardSelect(this->cards[1], 0);
}

void ConsoleSelect::OnSwitchPress(u32 hudSlotId) {
    CupsConfig::sInstance->SetFilter(CONSOLE_ALL);
    this->LoadPrevPageWithDelay(0.0f);
}

void ConsoleSelect::UpdateCards() {
    char tplName[0x20];
    for(int i = 0; i < cardCount; ++i) {
        const Console console = this->GetCardConsole(i);
        PushButton& card = this->cards[i];
        card.SetMessage(BMG_CONSOLE_NAMES + console);
        snprintf(tplName, 0x20, "console_%s.tpl", consoleTags[console]);
        if(!TryChangeImage(card, tplName)) TryChangeImage(card, "console_none.tpl");
    }
}

void ConsoleSelect::OnCardSelect(PushButton& button, u32 hudSlotId) {
    Text::Info info;
    info.intToPass[0] = CupsConfig::sInstance->CountConsoleTracks(this->GetCardConsole(button.buttonId));
    if(this->bottomText != nullptr) this->bottomText->SetMessage(BMG_CONSOLE_BOTTOM, &info);
}

void ConsoleSelect::Scroll(s32 direction) {
    this->firstConsole = (this->firstConsole + direction + CONSOLE_COUNT) % CONSOLE_COUNT;
    this->UpdateCards();
    for(int i = 0; i < cardCount; ++i) {
        if(this->cards[i].IsSelected()) this->OnCardSelect(this->cards[i], 0);
    }
}

void ConsoleSelect::OnRightArrowSelect(SheetSelectControl& control, u32 hudSlotId) {
    this->Scroll(1);
}

void ConsoleSelect::OnLeftArrowSelect(SheetSelectControl& control, u32 hudSlotId) {
    this->Scroll(-1);
}

void ConsoleSelect::OnCardClick(PushButton& button, u32 hudSlotId) {
    CupsConfig::sInstance->SetFilter(this->GetCardConsole(button.buttonId));
    this->LoadPrevPage(button);
}

//Back returns to cup select; if this menu was opened with Back, cup select then goes straight on to its own previous page
static void PassBackIfNeeded(bool exitOnBack) {
    if(!exitOnBack) return;
    ExpCupSelect* cupPage = static_cast<ExpCupSelect*>(SectionMgr::sInstance->curSection->Get<Pages::CupSelect>());
    if(cupPage != nullptr) cupPage->passBackOnActive = true;
}

void ConsoleSelect::OnBackButtonClick(PushButton& button, u32 hudSlotId) {
    PassBackIfNeeded(this->exitOnBack);
    this->LoadPrevPage(button);
}

void ConsoleSelect::OnBackPress(u32 hudSlotId) {
    PassBackIfNeeded(this->exitOnBack);
    this->LoadPrevPageWithDelay(0.0f);
}

int ConsoleSelect::GetActivePlayerBitfield() const {
    return this->activePlayerBitfield;
}

int ConsoleSelect::GetPlayerBitfield() const {
    return this->playerBitfield;
}

ManipulatorManager& ConsoleSelect::GetManipulatorManager() {
    return this->controlsManipulatorManager;
}

UIControl* ConsoleSelect::CreateExternalControl(u32 id) {
    return nullptr;
}

void ConsoleSelect::SetButtonHandlers(PushButton& button) {
    button.SetOnClickHandler(this->onButtonClickHandler, 0);
    button.SetOnSelectHandler(this->onButtonSelectHandler);
    button.SetOnDeselectHandler(this->onButtonDeselectHandler);
}

}//namespace UI
}//namespace Pulsar
