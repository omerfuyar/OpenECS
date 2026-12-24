#pragma once

// Cards: the buttons of the card that the core shows in the place of a panel that failed, whose plugin is disabled or whose type is missing (DESIGN 14.2): Menus gives them, Drawing draws them, and a press finds them.

#include "interface/Window.h"

#pragma region Declarations

/// @brief The most buttons of the card in a panel's place.
#define OPENECS_CARD_BUTTONS 2

/// @brief A button of a card, as Menus gives it.
typedef struct ECSICardButton
{
    const char *function; // the function it runs for the panel, a text that lives as long as the program
    const char *label;    // as function
    char *keys;           // the keys that run the function, which the caller frees, or nullptr
    bool enabled;         // false when the function cannot run now
} ECSICardButton;

/// @brief A button of a card as an OS window drew it in its last frame.
struct ECSIDrawnCardButton
{
    u32 panelID;           // the panel in whose place the card is
    usz index;             // among the card's buttons
    ECSICardButton button; // its keys are the OS window's, valid until its next frame
    SDL_FRect rect;        // where the card shows it, in layout units: the card cuts off a button wider than its room
};

/// @brief Gives the buttons of the card in a panel's place, for ECSICards_SetFunction.
/// @param retButtons Gets up to OPENECS_CARD_BUTTONS buttons.
/// @return How many it gives.
typedef usz (*ECSICardFunction)(ECSPanel panel, ECSICardButton *retButtons);

/// @brief Sets the function that gives the buttons of the cards in panels' places. Menus gives it as it starts, and takes it back with nullptr; without it, a card has none.
void ECSICards_SetFunction(ECSICardFunction List);

/// @brief Gets the buttons of the card in a panel's place, for the frame that is drawn.
/// @param retButtons Gets up to OPENECS_CARD_BUTTONS buttons, whose keys the caller frees.
/// @return How many there are.
usz ECSICards_List(ECSPanel panel, ECSICardButton *retButtons);

/// @brief Finds the button of a card at a point of the event window, as the window drew it in its last frame.
/// @param panel The panel in whose place the card is.
/// @return The function that the button runs, or nullptr when no button of the card is there.
const char *ECSICards_FunctionAt(ECSPanel panel, f32 x, f32 y);

/// @brief Gets a button of the card in a panel's place, as its OS window drew it in its last frame.
/// @param index The button's place among the card's.
/// @return The button, valid until the window's next frame, or nullptr when the card has no such button.
const ECSIDrawnCardButton *ECSICards_GetButton(ECSPanel panel, usz index);

/// @brief Notes which button of a card is under the pointer, for its highlight.
/// @param osWindow The OS window under the pointer, or nullptr when no button is, as while a panel is dragged.
void ECSICards_Hover(ECSIOSWindow *osWindow, f32 x, f32 y);

/// @brief Checks whether a button of the card in a panel's place is under the pointer.
/// @param index The button's place among the card's.
bool ECSICards_IsUnder(ECSPanel panel, usz index);

/// @brief Stops the highlight of the button under the pointer when its OS window closes.
void ECSICards_ForgetWindow(const ECSIOSWindow *osWindow);

#pragma endregion Declarations
