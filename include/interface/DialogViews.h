#pragma once

// DialogViews: what shows while the core waits for the user (DESIGN 4.5, 7.7): a message dialog, with the OS window that it is over and its buttons as the last frame drew them, or the
// lens of a colour that the user picks.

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

/// @brief The pixels around the pointer, shown larger beside it, while the user picks a colour.
typedef struct ECSILens
{
    SDL_Surface *picture; // what the window under the pointer shows
    f32 width;            // the window's size, in the units of the pointer's position
    f32 height;
    f32 x; // the pointer's position in the window
    f32 y;
} ECSILens;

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

/// @brief Shows a lens in an OS window with the next ECSIFrames_RenderDialog.
/// @param osWindow The window, or nullptr to hide the lens.
/// @param lens The lens, which is copied; its picture lives until the lens is hidden.
void ECSIDialogViews_ShowLens(ECSIOSWindow *osWindow, const ECSILens *lens);

/// @brief Draws the lens over an OS window if it shows there.
void ECSIDialogViews_DrawLensIn(const ECSIOSWindow *osWindow);

/// @brief Draws a lens beside the pointer, inside the window: the pixels of its picture around the pointer, with a frame around the one under it.
/// @param renderer The renderer of the window.
void ECSIDialogViews_DrawLens(SDL_Renderer *renderer, const ECSILens *lens);

/// @brief Reads the pixel under a lens's pointer.
/// @param retColor Gets the pixel, 0xAARRGGBB, opaque.
/// @return false when the pointer is outside the picture.
bool ECSIDialogViews_ReadLens(const ECSILens *lens, ECSColor *retColor);

/// @brief Notes that the core starts or stops waiting for the user to pick a colour, so popups are off the screen meanwhile, as while a message dialog waits.
void ECSIDialogViews_SetPicking(bool picking);

/// @brief Tells whether the core waits for the user, with a message dialog or for a colour, so no panel or popup draws.
bool ECSIDialogViews_IsWaiting(void);

/// @brief Shows the dialog in the main window from now on, when the OS window that shows it closes.
void ECSIDialogViews_ForgetWindow(const ECSIOSWindow *osWindow);

#pragma endregion Declarations
