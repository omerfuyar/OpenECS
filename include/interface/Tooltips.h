#pragma once

// Tooltips: the tool's one tooltip, which the core draws for its own parts and for the plugins (DESIGN 4.7).

#include "interface/Layout.h"

#pragma region Declarations

/// @brief Lets Popups hide the tooltip that a popup showed, as the popup closes.
void ECSITooltips_Initialize(void);

/// @brief Shows the tooltip for a part of the core, such as the title bar's buttons or a menu's entry, below a rectangle of a panel's OS window.
/// @param panel A shown panel of the OS window, which the tooltip goes with.
/// @param x The rectangle's left edge, in the panel's surface pixels.
/// @param y Its top.
/// @param height Its height.
/// @param text The text, or nullptr. Copied.
/// @param keys The keys, or nullptr. Copied.
void ECSITooltips_ShowCore(ECSPanel panel, f32 x, f32 y, f32 height, const char *text, const char *keys);

/// @brief Hides the tooltip, if a part of the core showed it.
void ECSITooltips_HideCore(void);

/// @brief Hides the tooltip, whoever showed it, as a menu that opens does.
void ECSITooltips_Hide(void);

/// @brief Hides the tooltip, if a popup showed it, as the popup closes.
void ECSITooltips_PopupClosed(ECSPopup popup);

/// @brief Gets what the shown tooltip says, for tests.
/// @param retText Gets its text, or nullptr; valid until it hides.
/// @param retKeys Gets its keys, or nullptr.
/// @return true if a tooltip shows.
bool ECSITooltips_Get(const char **retText, const char **retKeys);

/// @brief Hides the tooltip and frees its texts. Call it before the popups are terminated.
void ECSITooltips_Terminate(void);

#pragma endregion Declarations
