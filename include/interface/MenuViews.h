#pragma once

// MenuViews: how the core's menus show in their OS window (DESIGN 6.8): where each is, its rows and how far they are scrolled, its highlighted entry, and the entry at a point.

#include "interface/Window.h"

#pragma region Declarations

/// @brief What a row of a menu is: an entry, a heading that names the entries below it, a line between entries, or the search typed into the menu.
typedef enum ECSIMenuRowType
{
    ECSIMenuRowType_Entry = 0,
    ECSIMenuRowType_Heading,
    ECSIMenuRowType_Line,
    ECSIMenuRowType_Search,
} ECSIMenuRowType;

/// @brief What a menu shows of an entry.
typedef struct ECSIMenuRow
{
    const char *label;
    const char *place; // what an entry that a search found shows dimmed after its label: the submenus it is in; nullptr for none
    const char *keys;  // what an entry shows at its end: its keys, the mark of one that is on, or a submenu's arrow; nullptr for none
    ECSIMenuRowType type;
    bool disabled; // an entry shown dimmed, which is not highlighted
} ECSIMenuRow;

/// @brief A menu as it shows.
typedef struct ECSIMenuView
{
    const ECSIMenuRow *rows; // nullptr for a level whose menu has no entries
    usz count;
    usz selected;
    SDL_FRect rect;    // the menu's rectangle, kept inside its OS window
    f32 itemHeight;    // an entry's and a heading's height; a line's is less
    f32 *tops;         // stb_ds array of each row's top, from the top of the first
    f32 contentHeight; // all rows' height, which may be more than the menu shows
    f32 scroll;        // how far the rows are scrolled up, when they do not fit
} ECSIMenuView;

/// @brief Hides the menus and frees what the module holds.
void ECSIMenuViews_Terminate(void);

/// @brief Shows, changes or hides a menu: the first menu at level 0, and its submenus at the next levels. The menus at deeper levels close. It is kept
/// inside the OS window, and a menu longer than the window is as tall as the window, and scrolls.
/// @param level The menu's level, below 4.
/// @param panel At level 0: the panel whose OS window shows the menu, for a menu that a function or a plugin opens, or nullptr for the OS window of the event that opens it.
/// @param anchor In layout units: the point the first menu opens at, or the entry a submenu opens beside.
/// @param rows What each entry shows. They must stay valid while they are shown.
/// @param count Number of rows; 0 hides the menu. The first row is highlighted.
void ECSIMenuViews_Show(usz level, ECSPanel panel, SDL_FRect anchor, const ECSIMenuRow *rows, usz count);

/// @brief Scrolls a shown menu by rows, up for a negative count, as far as its rows go.
void ECSIMenuViews_Scroll(usz level, i32 rows);

/// @brief Highlights an entry of a shown menu, and scrolls it into view.
void ECSIMenuViews_Select(usz level, usz index);

/// @brief Gets the highlighted entry of a shown menu.
usz ECSIMenuViews_GetSelected(usz level);

/// @brief Gets the menus shown in an OS window, for Drawing: the first menu, then its submenus.
/// @param retCount Gets how many there are.
/// @return The menus, valid until one is shown or hidden, or nullptr when none shows in the window.
const ECSIMenuView *ECSIMenuViews_GetIn(const ECSIOSWindow *osWindow, usz *retCount);

/// @brief Gives the height of a menu's row, in layout units: a line's is less than an entry's.
f32 ECSIMenuViews_GetRowHeight(const ECSIMenuView *menu, usz index);

/// @brief Gives the OS window that shows the menus, which takes the text typed into them.
/// @return The window, or nullptr when no menu shows.
ECSIOSWindow *ECSIMenuViews_GetWindow(void);

/// @brief Gives a shown panel of the OS window that shows the menus, which a tooltip of a menu's entry goes with.
/// @return The panel, or nullptr.
ECSPanel ECSIMenuViews_GetPanel(void);

/// @brief Gets where a shown menu's entry is, to open a submenu beside it.
/// @return The entry's rectangle, in the layout units of the menus' OS window.
SDL_FRect ECSIMenuViews_GetItemRect(usz level, usz index);

/// @brief Gets where a shown menu is, for tests.
/// @param level The menu's level, below 4.
/// @param retRect Gets its rectangle, in the layout units of its OS window.
/// @param retWindow Gets the number of that OS window, as ECSIWindow_FindByNumber counts them.
void ECSIMenuViews_GetRect(usz level, SDL_FRect *retRect, usz *retWindow);

/// @brief Finds the menu's row at a point of the event window, in the deepest menu that holds it; a row scrolled out of view is on none.
/// @return true if there is an entry at the point.
bool ECSIMenuViews_ItemAt(f32 x, f32 y, usz *retLevel, usz *retIndex);

/// @brief Checks whether a point of the event window is on any shown menu.
bool ECSIMenuViews_Contains(f32 x, f32 y);

/// @brief Shows the menus in the main window from now on, when the OS window that shows them closes.
void ECSIMenuViews_ForgetWindow(const ECSIOSWindow *osWindow);

#pragma endregion Declarations
