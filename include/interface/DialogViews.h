#pragma once

// DialogViews: how a message dialog shows (DESIGN 4.5, 7.7): the OS window that it is over, and its buttons as the last frame drew them.

#include "interface/Window.h"

#pragma region Declarations

/// @brief A message dialog that the core draws over an OS window while Dialogs waits for its answer.
typedef struct ECSIDialogView
{
    const char *title;
    const char *message;
    const char *const *buttons;
    usz count;
    usz selected; // the button that Return presses
    i32 hover;    // the button under the pointer, or -1
} ECSIDialogView;

/// @brief Shows a message dialog over the OS window of the event being handled, or over the main window. A locked pointer is unlocked, for the dialog's buttons.
/// @param dialog The dialog, which lives until ECSIDialogViews_Hide.
/// @return The OS window that shows it, or nullptr when none is open.
const ECSIOSWindow *ECSIDialogViews_Show(const ECSIDialogView *dialog);

/// @brief Hides the message dialog.
void ECSIDialogViews_Hide(void);

/// @brief Gets the message dialog that shows.
/// @param retWindow Gets the OS window that shows it.
/// @return The dialog, or nullptr.
const ECSIDialogView *ECSIDialogViews_Get(ECSIOSWindow **retWindow);

/// @brief Finds the dialog's button at a point of its OS window, as its last frame drew it.
/// @return The button's index, or -1 if no button is there.
i32 ECSIDialogViews_ButtonAt(f32 x, f32 y);

/// @brief Gives the dialog's message as its last frame showed it, with a line break inside each word wider than its box.
/// @return The text, which the dialog's OS window keeps until its next frame, or nullptr if no dialog has been drawn.
const char *ECSIDialogViews_GetMessage(void);

/// @brief Gives the rectangle of a button of the dialog as its last frame drew it, in its OS window's layout units.
/// @return false if no dialog shows, or it has not drawn the button.
bool ECSIDialogViews_GetButtonRect(usz index, SDL_FRect *retRect);

/// @brief Shows the dialog in the main window from now on, when the OS window that shows it closes.
void ECSIDialogViews_ForgetWindow(const ECSIOSWindow *osWindow);

#pragma endregion Declarations
