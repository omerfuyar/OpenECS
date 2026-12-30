#pragma once

// Pointer: what the pointer does with the core's own interface: dividers, tabs, tab rows and grips under it, dragging a divider, a panel or a group, and locking it (DESIGN 4.6, 6.3, 6.7).

#include "interface/Window.h"

#pragma region Declarations

/// @brief A tab as an OS window drew it in its last frame.
struct ECSIDrawnTab
{
    ECSINode *group;
    usz index;       // its panel's, in the group
    SDL_FRect rect;  // in layout units, also where the row does not show it
    SDL_FRect shown; // the part that its row shows, which a press finds; empty for a tab that is scrolled out of the row
    SDL_FRect close; // its close button, or empty in a locked group
};

/// @brief What the pointer marks in an OS window, for Drawing.
typedef struct ECSIPointerMarks
{
    ECSINode *grip;           // the lone group whose grip is under the pointer, or nullptr
    f32 gripX;                // the pointer's x when the grip was placed: a panel with controls shows its grip there
    ECSIDivider dividers[2];  // the dividers under the pointer, or dragged: two where splits meet
    usz dividerCount;         // 0 when no divider is marked
    ECSIDividerSnap snaps[2]; // what each of them lines up with while it is dragged
    bool drops;               // a dragged panel lands in the OS window
    SDL_FRect drop;           // where it lands, in layout units
} ECSIPointerMarks;

/// @brief Lets Layout tell the module when the trees change, so it forgets the nodes that it holds.
void ECSIPointer_Initialize(void);

/// @brief Takes the function back from Layout, and forgets the pointer.
void ECSIPointer_Terminate(void);

/// @brief Keeps where the pointer is at a move or a press, in the event window, for ECSIPointer_GetPlace.
/// @param x Its horizontal position, in layout units.
/// @param y Its vertical position.
void ECSIPointer_SetPlace(f32 x, f32 y);

/// @brief Gets where the pointer was at its last move or press, in the OS window of that event.
/// @param retX Gets its horizontal position, in layout units.
/// @param retY Gets its vertical position.
/// @return false before the pointer moved over a window of the tool.
bool ECSIPointer_GetPlace(f32 *retX, f32 *retY);

/// @brief Locks the pointer to the OS window that shows a panel (DESIGN 4.6): it hides and stays where it is, or in the panel's middle when it was over another OS window, and SDL gives
/// the mouse's moves past the screen's edges too. ECSIPointer_GetPlace gives where it stays, and no part of the core's interface is under it.
/// @return SHUResult_Ok, SHUResult_Err if the pointer is not over the OS window or the window does not have the keyboard, or SHUResult_ErrInternal if the system cannot lock it.
SHUWUR SHUResult ECSIPointer_Lock(ECSPanel panel);

/// @brief Ends the pointer's lock, if it is locked, and shows it where it stayed.
void ECSIPointer_Unlock(void);

/// @brief Checks whether the pointer is locked to the OS window that shows a panel.
bool ECSIPointer_IsLocked(ECSPanel panel);

/// @brief Handles a press of the main button in the event window on the core's interface: the title bar, dividers, tabs, close buttons, tab rows and grips. A press on a tab or a grip can start dragging its panel, and a press on a tab row's empty part its whole group.
/// @param x Horizontal position in layout units.
/// @param y Vertical position in layout units.
/// @return true if the core's interface used the press; false also on a part of the title bar that Menus handles.
bool ECSIPointer_Press(f32 x, f32 y);

/// @brief Handles a move of the pointer in the event window: dragging a divider, a panel or a group, also into other OS windows or out of them, showing grips, and the pointer's shape over dividers.
/// @param x Horizontal position in layout units.
/// @param y Vertical position in layout units.
/// @return true if a divider or a panel is dragged, or the pointer is over a divider or a grip: the move is the core's, and no panel gets it.
bool ECSIPointer_Move(f32 x, f32 y);

/// @brief Handles a release of the main button: a dragged panel or group lands where the pointer is.
void ECSIPointer_Release(void);

/// @brief Notes what of the core's own interface is under the pointer: a part of the title bar or a button of a card, and nothing while a panel is dragged.
/// @param osWindow The OS window under the pointer, or nullptr when a menu or a popup is over it, or none is.
void ECSIPointer_MoveOver(ECSIOSWindow *osWindow, f32 x, f32 y);

/// @brief Notes that the pointer left the event window, so nothing in it stays under the pointer.
void ECSIPointer_Leave(void);

/// @brief Finds the panel whose tab or grip is at a point of the event window, as its last frame drew them.
/// @param x Horizontal position in layout units.
/// @param y Vertical position in layout units.
/// @return The panel, or nullptr.
ECSPanel ECSIPointer_TabAt(f32 x, f32 y);

/// @brief Finds the group whose tab row is at a point of the event window, on a tab or not.
/// @param x Horizontal position in layout units.
/// @param y Vertical position in layout units.
/// @return The group's shown panel, or nullptr.
ECSPanel ECSIPointer_TabRowAt(f32 x, f32 y);

/// @brief Shows the next or the previous tab of the tab row at a point of the event window, for a turn of the wheel; the focus goes with the shown panel when the group has it.
/// @param x Horizontal position in layout units.
/// @param y Vertical position in layout units.
/// @param steps Wheel steps; positive shows the next tab. Parts of a step add up.
/// @return true if the point is on a tab row.
bool ECSIPointer_WheelTabs(f32 x, f32 y, f32 steps);

/// @brief Checks whether the main button holds a divider, or a panel by its tab or grip.
bool ECSIPointer_IsDragging(void);

/// @brief Stops dragging a panel without moving it.
/// @return true if a panel was being dragged.
bool ECSIPointer_CancelDrag(void);

/// @brief Gets how long a panel released outside its OS window still waits for the pointer to enter another one, as on Wayland (DESIGN 6.7).
/// @return The milliseconds, 0 once it is to land, or -1 if none waits.
i32 ECSIPointer_GetDropWait(void);

/// @brief Lands the panel whose wait is over: it pops out.
void ECSIPointer_LandWaiting(void);

/// @brief Gets what the pointer marks in an OS window.
void ECSIPointer_GetMarks(const ECSIOSWindow *osWindow, ECSIPointerMarks *retMarks);

/// @brief Forgets an OS window that closes: the pointer's lock and place in it, and what is under the pointer there.
void ECSIPointer_ForgetWindow(const ECSIOSWindow *osWindow);

#pragma endregion Declarations
