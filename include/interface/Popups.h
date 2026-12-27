#pragma once

// Popups: popups, the pixels each popup draws, and its events (DESIGN 4.6).

#include "interface/Layout.h"

#pragma region Declarations

/// @brief A popup of a panel.
struct ECSIPopup
{
    ECSPanel panel;
    ECSPopup parent; // the popup it opened from, beside its anchor, such as a submenu's menu, or nullptr
    u32 id;          // no other popup since the start had it, so a pointer kept to a freed popup does not match a new one at its address
    ECSPopupDesc desc;
    SDL_Surface *pixels; // what it drew last, or nullptr before it is first drawn
    bool needsDraw;
    bool closed;         // out of the list of open popups, waiting for its Closed function and ECSIPopups_DestroyClosed; it gets no more events
    bool released;       // its Closed function has run, so ECSIPopups_DestroyClosed frees it
    void *view;          // how the window shows it, or nullptr
    ECSPopupItem *items; // stb_ds array of the entries a menu says it shows, with texts it owns, for tests
    bool textInput;      // a menu that accepts typed text while it is the newest
    SDL_FRect textArea;  // its text cursor's rectangle, in its surface pixels
    bool core;           // the core's own, such as the tooltip: its functions are the core's, not its panel's plugin's
};

/// @brief Function that frees what the window shows a popup with, before the popup is freed.
typedef void (*ECSIPopupReleaseFunction)(ECSPopup popup);

/// @brief Sets the function that frees what the window shows a popup with.
/// @param function The function, or nullptr.
void ECSIPopups_SetRelease(ECSIPopupReleaseFunction function);

/// @brief Function that runs as a popup closes, before its Closed function, such as one that hides the tooltip the popup showed.
typedef void (*ECSIPopupCloseFunction)(ECSPopup popup);

/// @brief Sets the function that runs as a popup closes.
/// @param function The function, or nullptr.
void ECSIPopups_SetClose(ECSIPopupCloseFunction function);

/// @brief Closes every popup, runs the Closed functions that have not run, and frees the popups. Call it before the panels and the window are terminated.
void ECSIPopups_Terminate(void);

/// @brief Gets the open popups, the oldest first.
/// @param retCount Gets the number of popups.
/// @return The popups, valid until a popup opens or closes.
ECSPopup *ECSIPopups_GetOpen(usz *retCount);

/// @brief Gets the newest open menu, which takes the key presses.
/// @return The menu, or nullptr if no menu is open.
ECSPopup ECSIPopups_GetMenu(void);

/// @brief Opens a popup of the core's own on a panel, such as the tooltip, whose functions are the core's; it closes as a plugin's popup does.
/// @return SHUResult_Ok, SHUResult_ErrNotFound if the panel is not shown, or SHUResult_ErrAllocation.
SHUWUR SHUResult ECSIPopup_OpenCore(ECSPanel panel, ECSPopup *retPopup, const ECSPopupDesc *desc);

/// @brief Closes every open popup, as a press outside them does.
void ECSIPopups_CloseAll(void);

/// @brief Closes every open menu popup, as the core prefix does before waiting for its key.
void ECSIPopups_CloseMenus(void);

/// @brief Closes the popups whose panel closed, failed or is hidden. Call it before closed panels are destroyed, then deliver the events, so their Closed functions run while the panels live.
void ECSIPopups_CloseHidden(void);

/// @brief Frees the closed popups whose Closed function has run.
void ECSIPopups_DestroyClosed(void);

/// @brief Takes every popup off the screen, also one that closed and is not freed yet, while a message dialog waits. An open popup shows again at the next frame that updates the popups' views.
void ECSIPopups_HideAll(void);

/// @brief Checks whether an open popup needs to be drawn.
bool ECSIPopups_WantsFrame(void);

/// @brief Draws every open popup again, as a setting that changed may change how it looks.
void ECSIPopups_RedrawAll(void);

/// @brief Draws a popup into its pixels if it needs it.
/// @param popup The popup.
/// @return true if its pixels changed.
bool ECSIPopup_Draw(ECSPopup popup);

/// @brief Queues an event for a popup. It is delivered after the current callback returns, unless the popup closes first.
/// @param popup The popup.
/// @param event The event, with positions in the popup's surface pixels. The queue keeps a copy.
void ECSIPopup_PostEvent(ECSPopup popup, const ECSPanelEvent *event);

/// @brief Queues typed text for a popup, as a Text event; the queue keeps a copy of the text.
/// @param popup The popup.
/// @param text The text, in UTF-8.
/// @param modifiers The modifiers held, as ECSModifier bits.
void ECSIPopup_PostText(ECSPopup popup, const char *text, u32 modifiers);

#pragma endregion Declarations
