#pragma once

// PopupViews: how popups show (DESIGN 4.6): each in an SDL popup window of its own, or inside its panel's OS window when the video driver has none, and which popup an event is for.

#include "interface/Popups.h"
#include "interface/Window.h"

#pragma region Declarations

/// @brief Lets Popups free what a popup is shown with, before it frees the popup.
void ECSIPopupViews_Initialize(void);

/// @brief Takes the function back from Popups. Call it once every OS window is closed.
void ECSIPopupViews_Terminate(void);

/// @brief Places each open popup, draws its pixels if it needs it, and puts them in its texture. A popup drawn inside its OS window changes that window; one with a window of its own shows with ECSIPopupViews_Present.
void ECSIPopupViews_Update(void);

/// @brief Draws the popups that are drawn inside an OS window, over everything else in it, the oldest first.
void ECSIPopupViews_ShowIn(const ECSIOSWindow *osWindow);

/// @brief Draws and presents the popup windows that changed.
void ECSIPopupViews_Present(void);

/// @brief Lets go of the windows, renderers and textures of the popups shown in or over an OS window, which closes: SDL destroys a window's popup windows with it. A popup that stays open is shown again where its panel is.
void ECSIPopupViews_ReleaseIn(const ECSIOSWindow *osWindow);

/// @brief Chooses the window of the event being handled: an OS window, which becomes the event window, or a popup's own window, whose events go to the popup, with positions in it.
/// @param id SDL's id of the window; an unknown id, and a popup's window, make the main window the event window.
void ECSIPopupViews_SetEventWindow(SDL_WindowID id);

/// @brief Gives the popup whose own window has the event being handled, or nullptr.
ECSPopup ECSIPopupViews_GetEventPopup(void);

/// @brief Turns a point of the event being handled into a point of its OS window, which becomes the event window: a popup window's events are in the popup's positions, as a drag from a
/// popup needs them in the window's (DESIGN 7.9).
/// @param x The point's x, which it changes.
/// @param y The point's y, which it changes.
void ECSIPopupViews_EventToWindow(f32 *x, f32 *y);

/// @brief Finds the popup under a point of the event being handled: the popup whose window it is, or the newest popup drawn inside the event window that holds the point, other than a tooltip.
/// @param x Horizontal position in layout units.
/// @param y Vertical position in layout units.
/// @param retX Gets the point's position in the popup's surface.
/// @param retY Gets the point's position in the popup's surface.
/// @return The popup, or nullptr.
ECSPopup ECSIPopupViews_PopupAt(f32 x, f32 y, f32 *retX, f32 *retY);

/// @brief Converts a point of the event window to a popup's surface pixels, for the popup that got a press, also outside it.
/// @param popup The popup.
/// @param x Horizontal position in layout units.
/// @param y Vertical position in layout units.
/// @param retX Gets the position in the popup's surface.
/// @param retY Gets the position in the popup's surface.
void ECSIPopupViews_ToPopup(ECSPopup popup, f32 x, f32 y, f32 *retX, f32 *retY);

/// @brief Gets where a popup shows.
/// @param popup The popup.
/// @param retRect Gets its rectangle in the layout units of its panel's OS window.
/// @param retWindow Gets the number of that OS window, as ECSIWindow_FindByNumber counts them.
/// @return false if it has not been shown yet.
bool ECSIPopupViews_GetRect(ECSPopup popup, SDL_FRect *retRect, usz *retWindow);

/// @brief Gives a popup's own window, which SDL may give the keyboard as it shows, as Wayland does for a menu (DESIGN 4.6).
/// @return The window, or nullptr when the popup is drawn inside its panel's OS window, or is not shown.
SDL_Window *ECSIPopupViews_GetWindow(ECSPopup popup);

/// @brief Finds the popup window that shows a point of an OS window, for tests, as the system gives it the pointer.
/// @param window The OS window.
/// @param x Horizontal position in its layout units.
/// @param y Vertical position in its layout units.
/// @param retRect Gets where the popup window shows, in the layout units of the OS window.
/// @return The newest such popup window, or nullptr; never a tooltip's, which takes no pointer.
SDL_Window *ECSIPopupViews_WindowAt(SDL_Window *window, f32 x, f32 y, SDL_FRect *retRect);

/// @brief Reads a pixel of the newest popup with a window of its own that covers a point of an OS window, for tests, as the user sees it above that window. A popup drawn inside the OS window is in the window's own picture.
/// @param number The OS window's number, as ECSIWindow_FindByNumber counts them.
/// @param x Horizontal position in its layout units.
/// @param y Vertical position in its layout units.
/// @param retColor Gets the pixel, 0xAARRGGBB.
/// @return false when no such popup covers the point.
bool ECSIPopupViews_ReadPixel(usz number, f32 x, f32 y, ECSColor *retColor);

#pragma endregion Declarations
