#pragma once

// Menus: the core's bindable functions, such as ecs.layout.close and ecs.layout.lock, and the panel menu that offers them.

#include "interface/Panels.h"

#include "SDL3/SDL_events.h"

#pragma region Declarations

/// @brief Registers the core's bindable functions.
/// @return SHUResult_Ok, SHUResult_ErrAllocation, or SHUResult_ErrBadData if a name of the core is taken.
SHUWUR SHUResult ECSIMenus_Initialize(void);

/// @brief Closes the menus and frees their entries.
void ECSIMenus_Terminate(void);

/// @brief Says why a function cannot act on a panel now, as the tooltip of a dimmed menu entry and the keys after the prefix say it.
/// @param function Name of the function.
/// @param panel The focused panel, or the panel a menu is for, or nullptr.
/// @return Why, a static text, or nullptr if it can.
const char *ECSIMenus_WhyNot(const char *function, ECSPanel panel);

/// @brief Closes a plugin's menu whose panel closed, failed or is hidden, and shows the tooltip of a menu's entry that is due. Call it in each pass of
/// the main loop, after the popups of hidden panels close.
void ECSIMenus_Update(void);

/// @brief Gets how long until the tooltip of a menu's entry is due, so the main loop wakes for it. Once it is due, it asks for a frame, which shows it.
/// Call it before ECSIFrames_GetWait, which then counts that frame.
/// @return The milliseconds, or -1 if none waits or it is due.
i32 ECSIMenus_GetWait(void);

/// @brief Closes the menu of a panel of the plugin, as its entries run the plugin's code.
void ECSIMenus_RemovePlugin(ECSPlugin plugin);

/// @brief Gets the label of a function: what it does to a panel now, or its description.
/// @param function Name of the function.
/// @param panel The focused panel, or nullptr.
/// @return The label, valid while the function is registered.
const char *ECSIMenus_LabelOf(const char *function, ECSPanel panel);

/// @brief Gives a core function's label, which changes with what the function would do now, as the Window menu's launcher entry says Add or Remove.
/// A module above the menus registers it for its own function, which the menus cannot ask about themselves.
/// @param function Name of the function, a literal that outlives the menus.
/// @param LabelOf Gives the label now, a literal.
/// @return SHUResult_Ok.
SHUResult ECSIMenus_SetLabelOf(const char *function, const char *(*LabelOf)(void));

/// @brief Gets a function's position among the core's functions, so lists of them keep one order.
/// @param function Name of the function.
/// @return Its position, starting at 0, or the number of the core's functions if it is not one of them.
usz ECSIMenus_GetOrder(const char *function);

/// @brief Opens a panel's menu at a point. The panel gets the focus.
/// @param panel The panel.
/// @param x Horizontal position in layout units.
/// @param y Vertical position in layout units.
void ECSIMenus_OpenPanelMenu(ECSPanel panel, f32 x, f32 y);

/// @brief Gives the title bar the menus that the preset names and the buttons that are registered, as they are now, and the text of a tooltip that is due.
/// Call it in each pass of the main loop, before a frame is drawn.
void ECSIMenus_UpdateTitleBar(void);

/// @brief Handles a press of the main button on the title bar: a menu opens below its part, and a button runs its function.
/// @param x Horizontal position in layout units, in the event window.
/// @param y Vertical position in layout units.
/// @return true if the press was on one of them.
bool ECSIMenus_PressTitle(f32 x, f32 y);

/// @brief Handles a press of the main button on the card in a panel's place: a button runs its function for the panel, which gets the focus.
/// @param panel The panel.
/// @param x Horizontal position in layout units, in the event window.
/// @param y Vertical position in layout units.
/// @return true if the press was on a button.
bool ECSIMenus_PressCard(ECSPanel panel, f32 x, f32 y);

/// @brief Sets the title bar's menus that a preset names (DESIGN 6.11), in order.
/// @param menus The preset's list of names, or nullptr for the core's own, File, Panel and Window.
/// @return SHUResult_Ok, or SHUResult_ErrAllocation.
SHUWUR SHUResult ECSIMenus_SetPreset(const ECSValue *menus);

/// @brief Adds a plugin's item to a menu, as ECSMenu_Add does, with a function that frees its data when it goes, as the Lua bindings' items need.
/// @param Destroy Frees the item's data, or nullptr.
/// @return As ECSMenu_Add.
SHUWUR SHUResult ECSIMenus_AddItem(ECSPlugin plugin, const ECSMenuItemDesc *desc, void (*Destroy)(void *data));

/// @brief Counts the menus that opened, so the Lua bindings forget the functions of a menu's entries once another one opens.
u64 ECSIMenus_GetGeneration(void);

/// @brief Gives the entries of the deepest open menu, which takes the keys, and where it is, for tests. A heading cannot be chosen, and an entry that opens a submenu has no keys.
/// @param retItems Gets an stb_ds array of the entries, which the caller frees with arrfree. Their texts are valid until a menu opens or closes.
/// @param retPlaces Gets an stb_ds array of each entry's place, the submenus that an entry a search found is in, or nullptr; the caller frees it with arrfree.
/// @param retSearch Gets the search typed into the menus (DESIGN 6.8), or nullptr.
/// @param retRect Gets the menu's rectangle, in the layout units of its OS window.
/// @param retWindow Gets the number of that OS window, as ECSIWindow_FindByNumber counts them.
/// @return true if a menu is open.
bool ECSIMenus_GetItems(ECSPopupItem **retItems, const char ***retPlaces, const char **retSearch, SDL_FRect *retRect, usz *retWindow);

/// @brief Checks whether the core's menus are open, which take every pointer event.
bool ECSIMenus_IsOpen(void);

/// @brief Closes the core's open menus, as the core prefix does before waiting for its key.
void ECSIMenus_CloseAll(void);

/// @brief Types text into the search of the open menus, which shows the entries of every level that match it in one list (DESIGN 6.8). A search
/// starts with no space.
void ECSIMenus_Type(const char *text);

/// @brief Gives an event to the open menus. Pointer and key events go to the menus only; keys go to the deepest one.
/// @param event The event.
/// @return true if the menus used the event.
bool ECSIMenus_Handle(const SDL_Event *event);

#pragma endregion Declarations
