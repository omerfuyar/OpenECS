#pragma once

// TitleBar: the title bar and the frame that OpenECS draws around an OS window (DESIGN 6.11): its parts and their places, the preset's hint, the part under the pointer and its tooltip, and how a press moves, resizes, minimizes, maximizes or closes the window.

#include "interface/Window.h"

#pragma region Declarations

/// @brief Room on each side of a part's label, and between the bar's edge or parts of different types, in layout units.
#define OPENECS_TITLE_ITEM_PADDING 8.0f

/// @brief What a part of the title bar that OpenECS draws is (DESIGN 6.11).
typedef enum ECSITitleItemType
{
    ECSITitleItemType_Name,      // the tool's name, a label
    ECSITitleItemType_Menu,      // a menu that the preset names, with the items registered for it
    ECSITitleItemType_Button,    // a button registered for ecs.titleBar
    ECSITitleItemType_Workspace, // the workspaces' menu, at the right
    ECSITitleItemType_Window,    // a window button at the right end, an ECSIWindowButton
} ECSITitleItemType;

/// @brief A button at the right end of the title bar that acts on its OS window.
typedef enum ECSIWindowButton
{
    ECSIWindowButton_Minimize,
    ECSIWindowButton_Maximize, // or restore, when the window is maximized
    ECSIWindowButton_Close,
    ECSIWindowButton_Count,
} ECSIWindowButton;

/// @brief A menu or a button of the title bar, as Menus gives it.
typedef struct ECSITitleItem
{
    const char *label;
    ECSITitleItemType type; // ECSITitleItemType_Menu, ECSITitleItemType_Button or ECSITitleItemType_Workspace
    bool on;                // a button whose setting is true, or the menu that is open
    bool enabled;           // false for a button whose function cannot be used now
    bool right;             // a button at the right, before the workspaces' menu
    bool field;             // a button drawn as a field, with its label dimmed at its start and its keys at its end
    const char *keys;       // a field's keys, or nullptr
    f32 width;              // the width its entry gives, in layout units, or 0; a part is at least as wide as its label and keys
} ECSITitleItem;

/// @brief A part of the title bar as an OS window drew it in its last frame.
struct ECSIDrawnTitleItem
{
    ECSITitleItemType type;
    usz index;         // for a menu or a button, its place in the items of ECSITitleBar_SetItems; for a window button, its ECSIWindowButton; 0 for the name
    const char *label; // valid until the items change or the workspace is renamed
    bool on;
    bool enabled;
    SDL_FRect rect;   // in layout units
    bool right;       // placed at the right, before the workspaces' menu
    bool field;       // drawn as a field
    const char *keys; // a field's keys, or nullptr; valid as the label is
};

/// @brief Frees what the module holds. Call it once every OS window is closed.
void ECSITitleBar_Terminate(void);

/// @brief Lets OpenECS draw an OS window's title bar and frame, or leaves them to the system, as ecs.titleBar says now.
void ECSITitleBar_Apply(ECSIOSWindow *osWindow);

/// @brief Gets the height of the title bar that OpenECS draws in its OS windows.
/// @return The height in pixels; 0 when the system draws them.
f32 ECSITitleBar_GetHeight(void);

/// @brief Sets what the preset tells a new user, which the title bar shows after its parts at the left; nullptr or "" shows none. It may name functions in braces, whose keys show.
void ECSITitleBar_SetHint(const char *hint);

/// @brief Puts the keys that run the functions it names now into the hint; the OS windows draw again only when it changed.
/// @param focus The focused panel, whose own keys come first, or nullptr.
void ECSITitleBar_UpdateHint(ECSPanel focus);

/// @brief Keeps the hint at its start, even when it does not fit, as a test needs; it does not slide from now on.
void ECSITitleBar_HoldHint(void);

/// @brief Gets the hint as the title bar shows it.
/// @return The hint, valid until it changes, or nullptr.
const char *ECSITitleBar_GetHint(void);

/// @brief Finds how far the hint of an OS window slides now: a hint that does not fit in its room rests, slides to its end, rests and slides back, while the window has the system's focus;
/// otherwise it shows its start. Call it once in each frame of the window.
/// @param overflow How much longer than its room the hint is, in layout units; 0 or less when it fits.
/// @return How far, in layout units.
f32 ECSITitleBar_SlideHint(ECSIOSWindow *osWindow, f32 overflow);

/// @brief Checks whether the hint of an OS window slides, so its next frame follows.
bool ECSITitleBar_IsHintSliding(void);

/// @brief Sets the menus and buttons that the title bar shows after the tool's name. The texts are copied; the OS windows draw again only when they changed.
/// @param items The menus, then the buttons.
void ECSITitleBar_SetItems(const ECSITitleItem *items, usz count);

/// @brief Places the parts of an OS window's title bar for the frame that is drawn, in osWindow->titleItems: the tool's name, the menus and the buttons from the left, the buttons with
/// side = "right" at the right, then the workspaces' menu, before the window buttons. Those at the left that do not fit are left out, from the last; those at the right go when the parts at
/// the left leave them no room, from the first; the workspaces' menu goes when the name leaves it no room.
void ECSITitleBar_Place(ECSIOSWindow *osWindow);

/// @brief Gets the parts of an OS window's title bar as its last frame drew them.
/// @param osWindow The window, or nullptr.
/// @param retCount Gets how many there are.
/// @return The parts, valid until the next frame, or nullptr when the window shows no title bar.
const ECSIDrawnTitleItem *ECSITitleBar_GetDrawn(const ECSIOSWindow *osWindow, usz *retCount);

/// @brief Finds the part of the title bar at a point of the event window that Menus handles: a menu, a button or the workspaces' menu. A part takes the whole height of the bar, so a click
/// above or below its highlight is on it too.
/// @param retItem Gets the part, as its OS window drew it.
/// @return true if a part is at the point.
bool ECSITitleBar_ItemAt(f32 x, f32 y, ECSIDrawnTitleItem *retItem);

/// @brief Tells whether a point of the event window is on the title bar that OpenECS draws, apart from the window buttons.
/// @return false elsewhere, or when the system draws the title bar.
bool ECSITitleBar_Contains(f32 x, f32 y);

/// @brief Handles a press of the main button in the event window: a window button minimizes, maximizes or restores, or closes the window; the rest of the bar moves it, which the system does.
/// @param retUsed Gets false on a part that Menus handles, else true.
/// @return true if the press is on the title bar that OpenECS draws.
bool ECSITitleBar_Press(f32 x, f32 y, bool *retUsed);

/// @brief Notes which part of the title bar is under the pointer, for its highlight and its tooltip.
/// @param osWindow The OS window under the pointer, or nullptr when no part is, as while a panel is dragged.
void ECSITitleBar_Hover(ECSIOSWindow *osWindow, f32 x, f32 y);

/// @brief Checks whether a part of an OS window's title bar is under the pointer.
/// @param index Its place in osWindow->titleItems.
bool ECSITitleBar_IsUnder(const ECSIOSWindow *osWindow, usz index);

/// @brief Gets how long until the tooltip of the part under the pointer is due, so the main loop wakes for it. Once it is due, it asks for a frame, which shows it.
/// @return The milliseconds, or -1 if none waits or it is due.
i32 ECSITitleBar_GetWait(void);

/// @brief Gets the part of the title bar whose tooltip is due: the pointer has been on it for half a second.
/// @param retItem Gets the part.
/// @return true if a tooltip is due.
bool ECSITitleBar_GetDueTooltip(ECSIDrawnTitleItem *retItem);

/// @brief Gets where the due tooltip shows: below its part of the title bar, a little apart, with a shown panel of its OS window, which it goes with.
/// @param retPanel Gets the panel: the focused one, or the first group's.
/// @param retX Gets the part's left edge, in the panel's surface pixels.
/// @param retY Gets its top.
/// @param retHeight Gets its height, and the gap below it.
/// @return true if a tooltip is due and its OS window shows a panel.
bool ECSITitleBar_GetTooltipPlace(ECSPanel *retPanel, f32 *retX, f32 *retY, f32 *retHeight);

/// @brief Forgets an OS window that closes.
void ECSITitleBar_ForgetWindow(const ECSIOSWindow *osWindow);

#pragma endregion Declarations
