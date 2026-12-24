#pragma once

// Drawing: the core's own interface, laid out and drawn with Clay: title bars, tab rows, grips, cards, menus, message dialogs, and what the pointer marks (DESIGN 6.9). The only module that calls Clay.

#include "interface/Window.h"

#pragma region Declarations

/// @brief Makes what an OS window's interface is laid out and drawn with: its text engine and Clay's context.
/// @return SHUResult_Ok, SHUResult_ErrInternal if they cannot be made, which is logged, or SHUResult_ErrAllocation.
SHUWUR SHUResult ECSIDrawing_Open(ECSIOSWindow *osWindow);

/// @brief Frees what ECSIDrawing_Open made and what the OS window keeps of its last frame, before its renderer goes. Does nothing for a window without a drawing.
void ECSIDrawing_Close(ECSIOSWindow *osWindow);

/// @brief Lays out the core's interface of an OS window and draws it over what is drawn already. The window keeps where its parts are, which the pointer and the tests find.
void ECSIDrawing_Draw(ECSIOSWindow *osWindow);

#pragma endregion Declarations
