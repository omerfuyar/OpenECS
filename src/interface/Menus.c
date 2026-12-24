#include "interface/Menus.h"

#include "base/Keyboard.h"
#include "base/Log.h"
#include "base/Timers.h"
#include "interface/Cards.h"
#include "interface/Keys.h"
#include "interface/Layout.h"
#include "interface/MenuViews.h"
#include "interface/Panels.h"
#include "interface/Pointer.h"
#include "interface/TitleBar.h"
#include "interface/Tooltips.h"
#include "interface/Window.h"
#include "runtime/Plugins.h"
#include "runtime/Services.h"
#include "runtime/Settings.h"

#include "SDL3/SDL.h"
#include "stb/stbSDL3.h"

#pragma region Source Only

/// @brief What a menu entry that opens a submenu shows instead of keys.
#define OPENECS_SUBMENU_MARK "\u203A"

/// @brief What an entry that is on shows in place of its keys, such as the shown tab or the current workspace.
#define OPENECS_SHOWN_MARK "\u2022"

/// @brief What joins the labels of the submenus that an entry a search found is in.
#define OPENECS_PLACE_JOIN " \u203A "

/// @brief What a search that finds no entry shows below it, as a heading.
static char OPENECS_NO_MATCH[] = "No entry matches";

/// @brief How long the pointer rests on a menu's entry before its tooltip shows.
#define OPENECS_MENU_TOOLTIP_DELAY SDL_MS_TO_NS(500)

/// @brief How far from the focused panel's corner a menu that keys open is, in layout units.
#define OPENECS_MENU_OFFSET 24.0f

/// @brief The menu of every panel, whose items the core and plugins register (DESIGN 6.11).
#define OPENECS_PANEL_MENU "ecs.panel"

/// @brief The title bar's buttons, which the core and plugins register as items of a menu (DESIGN 6.11).
#define OPENECS_TITLE_BAR "ecs.titleBar"

/// @brief What marks the workspaces' menu in the title bar, after the current workspace's name.
#define OPENECS_DROPDOWN_MARK " \u25BE"

/// @brief Where the title bar's workspaces' menu is among the sources of its items, which are places in settings.
#define OPENECS_WORKSPACES_SOURCE SIZE_MAX

/// @brief Which entries a pass of the menus' search finds, in the order the list shows them (DESIGN 6.8).
typedef enum ECSIMenuPass
{
    ECSIMenuPass_Starts = 0, // those whose labels start with the search
    ECSIMenuPass_Holds,      // those whose labels hold it elsewhere
    ECSIMenuPass_Words,      // those whose labels hold each of its words, in any order
    ECSIMenuPass_Place,      // those that hold each word in their labels or the labels of the submenus they are in
    ECSIMenuPass_Tooltip,    // those that hold each word in those or in their tooltips, which say what they do
    ECSIMenuPass_Letters,    // those whose labels hold its letters in its order, others between them, such as "tws" in "tweens"
    ECSIMenuPass_Count,
} ECSIMenuPass;

/// @brief An entry of a menu: it runs a function or a plugin's Click, shows a tab or opens a submenu; or a heading or a line sets entries apart.
typedef struct ECSIMenuEntry
{
    char *label;
    bool heading;                  // it only names the entries below it, which a line sets apart
    bool line;                     // a line between entries
    bool disabled;                 // shown dimmed; it runs nothing
    bool checked;                  // it is on, and shows a mark in place of its keys
    char *keys;                    // text of the keys that run it, or nullptr
    char *tooltip;                 // what its tooltip says, such as why it cannot be used now, or nullptr
    char *function;                // the function it runs on the menu's panel, or the focused one, or nullptr
    char *panelType;               // the panel type whose panel it shows, as the menu Panel does, or nullptr
    ECSMenuClickFunction Click;    // what a plugin's entry runs instead, or nullptr
    void *data;                    // passed to Click
    ECSPlugin plugin;              // the plugin whose Click it runs, as a registered item's entries are, or nullptr for the menu's panel's plugin
    ECSPanel tab;                  // the panel whose tab it shows, or nullptr
    u32 tabID;                     // its id, as a new panel may get the address of one that closed while the menu is open
    struct ECSIMenuEntry *submenu; // stb_ds array of the entries of the submenu it opens, or nullptr
    char *place;                   // an entry that a search found: the labels of the submenus it is in, which it owns, or nullptr
    bool search;                   // the search line of a menu that a search filters, a heading that shows the search
    bool named;                    // it makes something that the search names: a search's list shows it first, with the search as its place
} ECSIMenuEntry;

/// @brief An open menu: the first menu or a submenu. The window shows it and keeps its highlighted entry.
typedef struct ECSIMenuLevel
{
    ECSIMenuEntry *entries; // owned by the first menu's entries
    ECSIMenuRow *rows;      // stb_ds array of what the window shows of each entry
} ECSIMenuLevel;

/// @brief Builds the entries of one of the core's own items, which it puts in place of the item, for the panel a menu is for.
typedef void (*ECSIMenuBuildFunction)(ECSIMenuEntry **entries, ECSPanel panel);

/// @brief An item that the core or a plugin registered into a menu (DESIGN 6.11), with its texts copied.
typedef struct ECSIMenuItem
{
    ECSPlugin plugin; // nullptr for the core's
    char *menu;
    char *function; // nullptr for an item of Entries or Build
    char *label;    // nullptr for the function's
    char *group;    // nullptr for the group without a name
    i32 order;
    usz added; // how many items were added before it, which keeps the order of items of one order
    ECSMenuItemEnabledFunction Enabled;
    ECSMenuItemLabelFunction Label;
    ECSMenuItemCheckedFunction Checked;
    ECSMenuItemEntriesFunction Entries;
    void *data;
    void (*Destroy)(void *data); // frees the data when the item goes, as the Lua bindings' items need, or nullptr
    ECSIMenuBuildFunction Build; // the core's own entries in place of the item, or nullptr
    bool right;
    bool field;
    f32 width;
} ECSIMenuItem;

static struct
{
    ECSIMenuEntry *entries; // stb_ds array of the panel menu's entries
    char *workspaceLabel;   // the workspaces' menu's label in the title bar
    ECSIMenuItem **items;   // stb_ds array of the registered items, each allocated, so a pointer to one stays valid until it is removed
    usz added;              // how many items were ever added
    char **menus;           // stb_ds array of the title bar's menus that the preset names, in order
    u64 generation;         // counts the menus that opened, so the Lua bindings know when an entry's functions are no longer needed
    ECSIMenuLevel *levels;  // stb_ds array of the open menus, the first menu first; while any is open, it gets the pointer and the keys
    ECSPanel panel;         // the panel a plugin's menu is for, which its entries run on, or nullptr for the core's own menus
    u32 panelID;
    SDL_FRect anchor;   // the point the first menu opened at, where it shows again while a search filters it
    bool workspaceMenu; // the first menu is the menu of workspaces, which shows the current one chosen

    // the search typed into the menus (DESIGN 6.8): the first menu shows the entries of every level that match it, in one list
    char *search;         // the text, or nullptr while none is typed
    const char *ran;      // the search of the entry that runs, kept while it runs after the menus closed, empty when nothing was typed; nullptr when none runs
    ECSIMenuEntry *found; // stb_ds array: the search line, then the entries found, which share the menu's texts and own only their places

    // the entry under the pointer, whose tooltip shows once the pointer rested on it
    usz tipLevel;
    usz tipIndex;
    u64 tipSince; // 0 when the pointer is on no entry with a tooltip
    bool tipShown;

    ECSITitleItem *titleItems;   // stb_ds array of the title bar's menus and buttons, made again before each frame
    char **titleKeys;            // stb_ds array of the texts of the fields' keys, freed when the items are made again
    usz *titleSources;           // stb_ds array of where each item comes from: a menu's place in menus, a button's in titleButtons, or the workspaces' menu
    ECSIMenuItem **titleButtons; // stb_ds array of the buttons that the title bar shows, made again with its items
    i64 titleMenu;               // the item whose menu is open, or -1
    ECSIDrawnTitleItem tooltip;  // the part of the title bar whose tooltip was made last
    bool tooltipMade;

    struct
    {
        const char *function;
        const char *(*LabelOf)(void);
    } *labels; // stb_ds array of the core functions whose labels change, from ECSIMenus_SetLabelOf
} MENUS = {.titleMenu = -1};

static bool ECSIMenus_IsUsable(usz level, usz index);
static usz ECSIMenus_Step(usz level, usz from, usz step);
static void ECSIMenus_BuildItems(ECSIMenuEntry **entries, const char *menu, ECSPanel panel);
static SHUResult ECSIMenus_PutItem(ECSPlugin plugin, const ECSMenuItemDesc *desc, void (*Destroy)(void *data), void (*Build)(struct ECSIMenuEntry **entries, ECSPanel panel));

static void ECSIMenus_FreeEntries(ECSIMenuEntry **entries)
{
    for (usz i = 0; i < arrlenu(*entries); i++)
    {
        SDL_free((*entries)[i].label);
        SDL_free((*entries)[i].keys);
        SDL_free((*entries)[i].tooltip);
        SDL_free((*entries)[i].function);
        SDL_free((*entries)[i].panelType);
        ECSIMenus_FreeEntries(&(*entries)[i].submenu);
    }

    arrfree(*entries);
}

/// @brief Frees the list of entries that a search found, which shares their texts with the menu's entries.
static void ECSIMenus_FreeFound(void)
{
    for (usz i = 0; i < arrlenu(MENUS.found); i++)
    {
        SDL_free(MENUS.found[i].place);
    }

    arrfree(MENUS.found);
}

/// @brief Forgets the entry whose tooltip waits or shows, and hides the tooltip.
static void ECSIMenus_ForgetTip(void)
{
    if (MENUS.tipShown)
    {
        ECSITooltips_HideCore();
    }

    MENUS.tipSince = 0;
    MENUS.tipShown = false;
}

/// @brief Closes the menus from a level on. Level 0 closes the first menu and frees its entries.
static void ECSIMenus_CloseFrom(usz level)
{
    if (MENUS.tipSince != 0 && MENUS.tipLevel >= level)
    {
        ECSIMenus_ForgetTip();
    }

    for (usz i = level; i < arrlenu(MENUS.levels); i++)
    {
        arrfree(MENUS.levels[i].rows);
    }

    if (level < arrlenu(MENUS.levels))
    {
        arrsetlen(MENUS.levels, level);
        ECSIMenuViews_Show(level, nullptr, (SDL_FRect){0}, nullptr, 0);
    }

    if (level == 0)
    {
        arrfree(MENUS.levels);
        ECSIMenus_FreeEntries(&MENUS.entries);
        ECSIMenus_FreeFound();
        SDL_free(MENUS.search);
        MENUS.search = nullptr;
        MENUS.workspaceMenu = false;
        MENUS.titleMenu = -1;
        MENUS.panel = nullptr;
        MENUS.panelID = 0;
    }
}

/// @brief Adds an entry to a menu. The texts are copied.
/// @param keys Text of the keys that run it, made for the menu and taken over, or nullptr.
/// @param function The function it runs, or nullptr.
/// @return The entry, valid until the next entry is added.
static ECSIMenuEntry *ECSIMenus_Add(ECSIMenuEntry **entries, const char *label, char *keys, const char *function)
{
    ECSIMenuEntry entry = {.label = SDL_strdup(label), .keys = keys, .function = function == nullptr ? nullptr : SDL_strdup(function)};
    arrput(*entries, entry);
    return &arrlast(*entries);
}

/// @brief Gives the text of the keys that run a function: after the prefix, or bound for a panel's type or the whole tool.
/// @return The text, which the caller frees, or nullptr.
static char *ECSIMenus_KeysOf(const char *function, ECSPanel panel)
{
    char *keys = ECSIKeys_PrefixTextOf(function);
    return keys == nullptr ? ECSIKeys_BoundTextOf(panel != nullptr ? panel->typeName : nullptr, function) : keys;
}

/// @brief Adds an entry that runs a function, with the keys that run it; one that cannot be used now is dimmed, with why in its tooltip.
/// @param label Its label, or nullptr for the function's label.
/// @return The entry, valid until the next entry is added.
static ECSIMenuEntry *ECSIMenus_AddFunction(ECSIMenuEntry **entries, const char *function, const char *label, ECSPanel panel)
{
    const char *why = ECSIMenus_WhyNot(function, panel);
    ECSIMenuEntry *entry = ECSIMenus_Add(entries, label != nullptr ? label : ECSIMenus_LabelOf(function, panel), ECSIMenus_KeysOf(function, panel), function);
    entry->disabled = why != nullptr;
    entry->tooltip = why != nullptr ? SDL_strdup(why) : nullptr;
    return entry;
}

/// @brief Adds an entry that opens a submenu, unless the submenu is empty. The submenu is taken over.
static void ECSIMenus_AddSubmenu(ECSIMenuEntry **entries, const char *label, ECSIMenuEntry *submenu)
{
    if (arrlenu(submenu) > 0)
    {
        ECSIMenus_Add(entries, label, nullptr, nullptr)->submenu = submenu;
    }
    else
    {
        arrfree(submenu);
    }
}

/// @brief Shows a menu at the next level, with its first entry highlighted.
/// @param panel For the panel menu: the panel whose OS window shows it, or nullptr for the OS window of the event that opens it.
/// @param anchor The point the panel menu opens at, or the entry a submenu opens beside.
static void ECSIMenus_OpenLevel(ECSIMenuEntry *entries, ECSPanel panel, SDL_FRect anchor)
{
    ECSIMenuLevel level = {.entries = entries};

    // an entry that opens a submenu shows an arrow instead of keys, one that is on a mark, and a heading, a line or the search none
    for (usz i = 0; i < arrlenu(entries); i++)
    {
        const ECSIMenuEntry *entry = &entries[i];
        const char *keys = entry->submenu != nullptr ? OPENECS_SUBMENU_MARK : entry->checked ? OPENECS_SHOWN_MARK
                                                                                             : entry->keys;
        ECSIMenuRowType type = entry->search ? ECSIMenuRowType_Search : entry->line  ? ECSIMenuRowType_Line
                                                                    : entry->heading ? ECSIMenuRowType_Heading
                                                                                     : ECSIMenuRowType_Entry;
        ECSIMenuRow row = {.label = entry->label != nullptr ? entry->label : "", .place = entry->place, .keys = type == ECSIMenuRowType_Entry ? keys : nullptr, .type = type, .disabled = entry->disabled};
        arrput(level.rows, row);
    }

    arrput(MENUS.levels, level);
    usz shown = arrlenu(MENUS.levels) - 1;
    ECSIMenuViews_Show(shown, panel, anchor, level.rows, arrlenu(entries));

    // the first entry that can be chosen is highlighted
    if (arrlenu(entries) > 0 && !ECSIMenus_IsUsable(shown, 0))
    {
        ECSIMenuViews_Select(shown, ECSIMenus_Step(shown, 0, 1));
    }
}

/// @brief The core's item of the panel menu that closes the panel's group, in a group of two or more panels.
static void ECSIMenus_BuildCloseGroup(ECSIMenuEntry **entries, ECSPanel panel)
{
    usz count = 0;
    usz shown = 0;
    (void)ECSILayout_GetGroup(panel, &count, &shown);

    if (count > 1)
    {
        ECSIMenus_AddFunction(entries, "ecs.layout.closeGroup", nullptr, panel);
    }
}

/// @brief The core's item of the panel menu that shows a tab of the panel's group, in a group of two or more panels.
static void ECSIMenus_BuildTabs(ECSIMenuEntry **entries, ECSPanel panel)
{
    ECSIMenuEntry *tabs = nullptr;
    usz count = 0;
    usz shown = 0;
    const ECSPanel *panels = ECSILayout_GetGroup(panel, &count, &shown);

    for (usz i = 0; count > 1 && i < count; i++)
    {
        ECSIMenuEntry *entry = ECSIMenus_Add(&tabs, panels[i]->title, nullptr, nullptr);
        entry->checked = i == shown;
        entry->tab = panels[i];
        entry->tabID = panels[i]->id;
    }

    ECSIMenus_AddSubmenu(entries, "Tabs", tabs);
}

/// @brief The core's item of the panel menu that moves the panel beside its neighbours.
static void ECSIMenus_BuildMove(ECSIMenuEntry **entries, ECSPanel panel)
{
    ECSIMenuEntry *move = nullptr;
    ECSIMenus_AddFunction(&move, "ecs.layout.moveLeft", "Left", panel);
    ECSIMenus_AddFunction(&move, "ecs.layout.moveRight", "Right", panel);
    ECSIMenus_AddFunction(&move, "ecs.layout.moveUp", "Up", panel);
    ECSIMenus_AddFunction(&move, "ecs.layout.moveDown", "Down", panel);
    ECSIMenus_AddSubmenu(entries, "Move", move);
}

/// @brief The core's item of the panel menu that moves the panel to another workspace: one entry for each, by number and name, then a new one;
/// the numbers may have gaps (6.5).
static void ECSIMenus_BuildToWorkspace(ECSIMenuEntry **entries, ECSPanel panel)
{
    ECSIMenuEntry *workspaces = nullptr;

    for (usz number = 1; number <= OPENECS_WORKSPACE_LIMIT; number++)
    {
        char function[32];
        char label[256];

        if (number != ECSWorkspace_GetCurrent() && ECSWorkspace_GetName(number) != nullptr)
        {
            SDL_snprintf(function, sizeof(function), "ecs.layout.moveToWorkspace%zu", number);
            SDL_snprintf(label, sizeof(label), "%zu: %s", number, ECSWorkspace_GetName(number));
            ECSIMenus_AddFunction(&workspaces, function, label, panel);
        }
    }

    ECSIMenus_AddFunction(&workspaces, "ecs.layout.moveToNewWorkspace", "New workspace", panel);
    ECSIMenus_AddSubmenu(entries, "To workspace", workspaces);
}

/// @brief Builds a panel's menu (DESIGN 6.11): the items of every panel's menu, the core's and the plugins', then the items of the panel's type
/// under a heading with its plugin's name.
/// @return stb_ds array of the entries.
static ECSIMenuEntry *ECSIMenus_BuildPanelMenu(ECSPanel panel)
{
    ECSIMenuEntry *entries = nullptr;
    ECSIMenuEntry *own = nullptr;
    ECSIMenus_BuildItems(&entries, OPENECS_PANEL_MENU, panel);
    ECSIMenus_BuildItems(&own, panel->typeName, panel);

    if (arrlenu(own) > 0 && panel->type != nullptr)
    {
        ECSIMenus_Add(&entries, ECSIPlugin_GetName(panel->type->plugin), nullptr, nullptr)->heading = true;
    }

    for (usz i = 0; i < arrlenu(own); i++)
    {
        arrput(entries, own[i]);
    }

    arrfree(own);
    return entries;
}

/// @brief Highlights an entry, and closes the submenus of the other entries.
static void ECSIMenus_Select(usz level, usz index)
{
    ECSIMenus_CloseFrom(level + 1);
    ECSIMenuViews_Select(level, index);
}

/// @brief Highlights the current workspace's entry in the open menu of workspaces, so Down goes to the next one.
static void ECSIMenus_SelectCurrentWorkspace(void)
{
    // the menu holds the workspaces in the order of their numbers, so the current one's entry is at its position
    usz current = ECSILayout_GetCurrentIndex();
    MENUS.workspaceMenu = true;

    if (current < arrlenu(MENUS.entries))
    {
        ECSIMenus_Select(0, current);
    }
}

/// @brief Builds the menu of workspaces: each one by number and name, with the current one marked; an entry switches to it.
/// @return stb_ds array of the entries.
static ECSIMenuEntry *ECSIMenus_BuildWorkspaceMenu(void)
{
    ECSIMenuEntry *entries = nullptr;

    for (usz number = 1; number <= OPENECS_WORKSPACE_LIMIT; number++)
    {
        char function[32];
        char label[256];

        if (ECSWorkspace_GetName(number) == nullptr)
        {
            continue;
        }

        SDL_snprintf(function, sizeof(function), "ecs.workspace.switch%zu", number);
        SDL_snprintf(label, sizeof(label), "%zu: %s", number, ECSWorkspace_GetName(number));
        ECSIMenus_Add(&entries, label, ECSIKeys_PrefixTextOf(function), function)->checked = number == ECSWorkspace_GetCurrent();
    }

    return entries;
}

/// @brief Highlights an entry and opens its submenu beside it, if it has one.
static void ECSIMenus_SelectAndOpen(usz level, usz index)
{
    ECSIMenus_Select(level, index);
    const ECSIMenuEntry *entry = &MENUS.levels[level].entries[index];

    if (entry->submenu != nullptr)
    {
        ECSIMenus_OpenLevel(entry->submenu, nullptr, ECSIMenuViews_GetItemRect(level, index));
    }
}

/// @brief Gives the panel a plugin's menu is for, while it is open and shown, or nullptr.
static ECSPanel ECSIMenus_GetPanel(void)
{
    ECSPanel panel = MENUS.panel;
    return panel != nullptr && ECSILayout_HasPanel(panel) && panel->id == MENUS.panelID && !panel->closed && panel->visible ? panel : nullptr;
}

/// @brief Runs a plugin's entry, as the panel's plugin.
static void ECSIMenus_Click(ECSPanel panel, ECSMenuClickFunction Click, void *data)
{
    ECSICallback callback;
    ECSPlugin plugin = panel->type != nullptr ? panel->type->plugin : nullptr;

    if (plugin != nullptr)
    {
        ECSIPlugin_Enter(&callback, plugin, panel, ECSICallbackType_Panel);
        Click(data);
        (void)ECSIPlugin_Leave(&callback);
    }
}

/// @brief Shows a panel of a type, as an entry of the menu Panel does: the type's own open function, or the open panel of the type, or a new one where the core puts it.
static void ECSIMenus_ShowPanelType(const char *name)
{
    ECSIPanelType *type = ECSIPanels_FindType(name);

    // the plugin may have gone while the menu was open
    if (type == nullptr)
    {
        return;
    }

    if (type->desc.open != nullptr && ECSIServices_GetDescription(type->desc.open) != nullptr)
    {
        (void)ECSIServices_CallBound(type->desc.open, ECSILayout_GetFocus());
        return;
    }

    ECSPanel panel = nullptr;

    if (ECSLayout_OpenOrFocus(type->plugin, &panel, name))
    {
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "The menu Panel did not open a panel of type '%s'.", name);
    }
}

/// @brief Uses an entry: opens its submenu, shows its tab, or closes the menus and runs its function or its Click, on the menu's panel or the focused one.
static void ECSIMenus_Run(usz level, usz index)
{
    const ECSIMenuEntry *entry = &MENUS.levels[level].entries[index];

    if (entry->heading || entry->line || entry->disabled)
    {
        return;
    }

    if (entry->submenu != nullptr)
    {
        ECSIMenus_SelectAndOpen(level, index);
        return;
    }

    // closing the menus frees the entry, so what it does is copied first
    ECSPanel tab = entry->tab != nullptr && ECSILayout_HasPanel(entry->tab) && entry->tab->id == entry->tabID ? entry->tab : nullptr;
    char *function = entry->function == nullptr ? nullptr : SDL_strdup(entry->function);
    char *panelType = entry->panelType == nullptr ? nullptr : SDL_strdup(entry->panelType);
    ECSMenuClickFunction Click = entry->Click;
    void *data = entry->data;
    ECSPlugin owner = entry->plugin;
    ECSPanel panel = ECSIMenus_GetPanel();
    bool plugins = MENUS.panel != nullptr;
    // the search outlives the menus while the entry runs, so ECSMenu_GetSearch gives the name of what an entry with named makes; one entry runs at a time, as
    // the menus get no input while a message dialog of the entry's waits
    SDL_assert(MENUS.ran == nullptr);
    char *search = MENUS.search != nullptr ? SDL_strdup(MENUS.search) : nullptr;
    ECSIMenus_CloseFrom(0);
    MENUS.ran = search != nullptr ? search : "";

    if (tab != nullptr)
    {
        ECSLayout_Focus(tab);
    }

    // a plugin's entry runs only while its panel is shown
    if (function != nullptr && (!plugins || panel != nullptr))
    {
        ECSIServices_CallBound(function, plugins ? panel : ECSILayout_GetFocus());
    }

    // a registered item's entry runs as its plugin, which stays while the menu is open (ECSIMenus_RemovePlugin)
    if (Click != nullptr && owner != nullptr)
    {
        ECSICallback callback;
        ECSIPlugin_Enter(&callback, owner, nullptr, ECSICallbackType_Plugin);
        Click(data);
        (void)ECSIPlugin_Leave(&callback);
    }
    else if (Click != nullptr && panel != nullptr)
    {
        ECSIMenus_Click(panel, Click, data);
    }

    if (panelType != nullptr)
    {
        ECSIMenus_ShowPanelType(panelType);
    }

    MENUS.ran = nullptr;
    SDL_free(search);
    SDL_free(function);
    SDL_free(panelType);
}

const char *ECSMenu_GetSearch(void)
{
    ECSILog_CheckMainThread(nullptr);

    return MENUS.ran;
}

/// @brief Closes the open menus, and shows a menu at a point with its first entry highlighted. The menu's entries are taken over.
/// @param panel The panel whose OS window shows the menu and has the point, or nullptr for the OS window of the event that opens it.
static void ECSIMenus_Show(ECSIMenuEntry *entries, ECSPanel panel, f32 x, f32 y)
{
    ECSIMenus_CloseFrom(0);
    ECSITooltips_Hide();
    MENUS.generation++;
    MENUS.entries = entries;

    // the core's own menus open without a panel too, but a headless run has no window for them
    if (ECSILayout_IsHeadless())
    {
        ECSIMenus_CloseFrom(0);
        return;
    }

    MENUS.anchor = (SDL_FRect){x, y, 0.0f, 0.0f};
    ECSIMenus_OpenLevel(entries, panel, MENUS.anchor);
}

static SHUResult ECSIMenus_CopyEntries(ECSIMenuEntry **retEntries, const ECSMenuEntry *entries, usz count, ECSPanel panel);

/// @brief Marks the entries that a registered item's Entries gave, with their submenus', as the item's plugin's, whose Click runs as that plugin.
static void ECSIMenus_SetPlugin(ECSIMenuEntry *entries, ECSPlugin plugin)
{
    for (usz i = 0; i < arrlenu(entries); i++)
    {
        entries[i].plugin = plugin;
        ECSIMenus_SetPlugin(entries[i].submenu, plugin);
    }
}

/// @brief Starts a call of a registered item's functions, as its plugin's code; the core's items need none.
static void ECSIMenus_EnterItem(ECSICallback *callback, const ECSIMenuItem *item)
{
    if (item->plugin != nullptr)
    {
        ECSIPlugin_Enter(callback, item->plugin, nullptr, ECSICallbackType_Plugin);
    }
}

/// @brief Ends the call that ECSIMenus_EnterItem started.
static void ECSIMenus_LeaveItem(ECSICallback *callback, const ECSIMenuItem *item)
{
    if (item->plugin != nullptr)
    {
        (void)ECSIPlugin_Leave(callback);
    }
}

/// @brief Adds the entry of an item that runs a function: its label now, its keys, dimmed with why when it cannot be used, and marked when it is on.
static void ECSIMenus_AddItemEntry(ECSIMenuEntry **entries, const ECSIMenuItem *item, ECSPanel panel)
{
    ECSICallback callback;
    const char *label = item->label;
    const char *why = nullptr;
    bool enabled = true;
    bool checked = false;
    ECSIMenus_EnterItem(&callback, item);

    if (item->Label != nullptr)
    {
        const char *given = item->Label(panel, item->data);
        label = given != nullptr ? given : label;
    }

    if (item->Enabled != nullptr)
    {
        enabled = item->Enabled(panel, item->data, &why);
    }

    if (item->Checked != nullptr)
    {
        checked = item->Checked(panel, item->data);
    }

    ECSIMenus_LeaveItem(&callback, item);

    // the item's own state first, then what the core knows of the function, such as a locked group's
    why = enabled ? ECSIMenus_WhyNot(item->function, panel) : why;
    ECSIMenuEntry *entry = ECSIMenus_Add(entries, label != nullptr ? label : ECSIMenus_LabelOf(item->function, panel), ECSIMenus_KeysOf(item->function, panel), item->function);
    entry->disabled = !enabled || why != nullptr;
    entry->checked = checked;
    entry->tooltip = why != nullptr ? SDL_strdup(why) : nullptr;
}

/// @brief Adds the entries of an item of Entries or Build: in its place, or in a submenu under its label.
static void ECSIMenus_AddItemEntries(ECSIMenuEntry **entries, const ECSIMenuItem *item, ECSPanel panel)
{
    ECSIMenuEntry *built = nullptr;
    const char *label = item->label;

    if (item->Build != nullptr)
    {
        item->Build(&built, panel);
    }
    else
    {
        ECSICallback callback;
        const ECSMenuEntry *given = nullptr;
        ECSIMenus_EnterItem(&callback, item);
        usz count = item->Entries(panel, item->data, &given);

        if (item->Label != nullptr)
        {
            const char *now = item->Label(panel, item->data);
            label = now != nullptr ? now : label;
        }

        // the entries are copied while they are valid, before the plugin's code can run again
        SHUResult result = given != nullptr ? ECSIMenus_CopyEntries(&built, given, count, panel) : SHUResult_Ok;
        ECSIMenus_LeaveItem(&callback, item);

        if (result)
        {
            SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "An item of the menu '%s' gave an entry without a label or a function, or memory ran out.", item->menu);
            ECSIMenus_FreeEntries(&built);
        }

        ECSIMenus_SetPlugin(built, item->plugin);
    }

    if (label != nullptr)
    {
        ECSIMenus_AddSubmenu(entries, label, built);
        return;
    }

    for (usz i = 0; i < arrlenu(built); i++)
    {
        arrput(*entries, built[i]);
    }

    arrfree(built);
}

/// @brief An item with the places of its group, by which a menu's items are sorted.
typedef struct ECSISortedItem
{
    ECSIMenuItem *item;
    i32 groupOrder; // the lowest order in its group
    usz groupAdded; // when its group's first item was added
} ECSISortedItem;

static bool ECSIMenus_SameGroup(const ECSIMenuItem *one, const ECSIMenuItem *other)
{
    return (one->group == nullptr && other->group == nullptr) || (one->group != nullptr && other->group != nullptr && SDL_strcmp(one->group, other->group) == 0);
}

static int SDLCALL ECSIMenus_CompareItems(const void *first, const void *second)
{
    const ECSISortedItem *one = first;
    const ECSISortedItem *other = second;

    if (one->groupOrder != other->groupOrder)
    {
        return one->groupOrder < other->groupOrder ? -1 : 1;
    }

    if (one->groupAdded != other->groupAdded)
    {
        return one->groupAdded < other->groupAdded ? -1 : 1;
    }

    if (one->item->order != other->item->order)
    {
        return one->item->order < other->item->order ? -1 : 1;
    }

    return one->item->added < other->item->added ? -1 : one->item->added > other->item->added ? 1
                                                                                              : 0;
}

/// @brief Gives a menu's items in their order: the groups by the lowest order in each, then by when they came, and each group's items by their order.
/// @return stb_ds array, which the caller frees.
static ECSISortedItem *ECSIMenus_ItemsOf(const char *menu)
{
    ECSISortedItem *sorted = nullptr;

    for (usz i = 0; i < arrlenu(MENUS.items); i++)
    {
        if (SDL_strcmp(MENUS.items[i]->menu, menu) == 0)
        {
            ECSISortedItem entry = {.item = MENUS.items[i], .groupOrder = MENUS.items[i]->order, .groupAdded = MENUS.items[i]->added};
            arrput(sorted, entry);
        }
    }

    for (usz i = 0; i < arrlenu(sorted); i++)
    {
        for (usz j = 0; j < arrlenu(sorted); j++)
        {
            if (ECSIMenus_SameGroup(sorted[i].item, sorted[j].item))
            {
                sorted[i].groupOrder = SDL_min(sorted[i].groupOrder, sorted[j].item->order);
                sorted[i].groupAdded = SDL_min(sorted[i].groupAdded, sorted[j].item->added);
            }
        }
    }

    if (arrlenu(sorted) > 1)
    {
        SDL_qsort(sorted, arrlenu(sorted), sizeof(ECSISortedItem), ECSIMenus_CompareItems);
    }

    return sorted;
}

/// @brief Checks whether an item can show: one that runs a function needs the function, which goes when its plugin stops.
static bool ECSIMenus_ItemShows(const ECSIMenuItem *item)
{
    return item->function == nullptr || ECSIServices_GetDescription(item->function) != nullptr;
}

/// @brief Adds the entries of a menu's items, for the panel the menu is for, with a line between their groups.
static void ECSIMenus_BuildItems(ECSIMenuEntry **entries, const char *menu, ECSPanel panel)
{
    ECSISortedItem *sorted = ECSIMenus_ItemsOf(menu);
    const ECSIMenuItem *previous = nullptr;

    for (usz i = 0; i < arrlenu(sorted); i++)
    {
        const ECSIMenuItem *item = sorted[i].item;

        if (!ECSIMenus_ItemShows(item))
        {
            continue;
        }

        if (previous != nullptr && !ECSIMenus_SameGroup(previous, item) && arrlenu(*entries) > 0 && !arrlast(*entries).line)
        {
            ECSIMenuEntry line = {.line = true};
            arrput(*entries, line);
        }

        previous = item;

        if (item->function != nullptr)
        {
            ECSIMenus_AddItemEntry(entries, item, panel);
        }
        else
        {
            ECSIMenus_AddItemEntries(entries, item, panel);
        }
    }

    // a group that gave no entries leaves no line at the end
    if (arrlenu(*entries) > 0 && arrlast(*entries).line)
    {
        arrsetlen(*entries, arrlenu(*entries) - 1);
    }

    arrfree(sorted);
}

/// @brief Checks whether a menu has an item that shows, so the title bar shows the menu.
static bool ECSIMenus_HasItems(const char *menu)
{
    for (usz i = 0; i < arrlenu(MENUS.items); i++)
    {
        if (SDL_strcmp(MENUS.items[i]->menu, menu) == 0 && ECSIMenus_ItemShows(MENUS.items[i]))
        {
            return true;
        }
    }

    return false;
}

/// @brief Builds the entries of a menu of the title bar, for the focused panel.
/// @return stb_ds array of the entries.
static ECSIMenuEntry *ECSIMenus_BuildTitleMenu(const char *menu, ECSPanel focus)
{
    ECSIMenuEntry *entries = nullptr;
    ECSIMenus_BuildItems(&entries, menu, focus);
    return entries;
}

/// @brief A panel type of the menu Panel, with the place of its plugin's folder and its category (DESIGN 6.8).
typedef struct ECSIMenuPanelType
{
    ECSIPanelType *type;
    usz folder;           // the place of its plugin's folder, in the menu's order
    const char *label;    // that folder's label, or nullptr for a plugin of none
    const char *category; // its category, or nullptr for Other
} ECSIMenuPanelType;

/// @brief Orders the menu Panel's types: by their plugin's folder, then by category, Other last, then by title.
static int SDLCALL ECSIMenus_ComparePanelTypes(const void *firstElement, const void *secondElement)
{
    const ECSIMenuPanelType *first = firstElement;
    const ECSIMenuPanelType *second = secondElement;

    if (first->folder != second->folder)
    {
        return first->folder < second->folder ? -1 : 1;
    }

    if ((first->category == nullptr) != (second->category == nullptr))
    {
        return first->category == nullptr ? 1 : -1;
    }

    int categories = first->category == nullptr ? 0 : SDL_strcmp(first->category, second->category);
    int titles = SDL_strcmp(first->type->desc.title, second->type->desc.title);
    return categories != 0 ? categories : titles != 0 ? titles
                                                      : SDL_strcmp(first->type->desc.name, second->type->desc.name);
}

/// @brief Builds the core's item of the menu Panel: a submenu for each plugins' folder, the tool's, std and the user's, each with a
/// submenu for each category, Other last, of the types by title, each marked when open in the current workspace (DESIGN 6.8).
static void ECSIMenus_BuildPanelTypes(ECSIMenuEntry **entries, ECSPanel panel)
{
    (void)panel;
    usz count = 0;
    ECSIPanelType **types = ECSIPanels_ListTypes(&count);
    ECSIMenuPanelType *listed = count == 0 ? nullptr : SDL_malloc(count * sizeof(ECSIMenuPanelType));

    for (usz i = 0; listed != nullptr && i < count; i++)
    {
        listed[i] = (ECSIMenuPanelType){.type = types[i], .category = types[i]->desc.category};
        listed[i].folder = ECSIPlugin_GetMenuFolder(types[i]->plugin, &listed[i].label);
    }

    if (listed != nullptr)
    {
        SDL_qsort(listed, count, sizeof(ECSIMenuPanelType), ECSIMenus_ComparePanelTypes);
    }

    for (usz i = 0; listed != nullptr && i < count;)
    {
        usz folder = listed[i].folder;
        // a plugin of no known folder, as one that a test loads from its own, is listed under other
        const char *label = listed[i].label != nullptr ? listed[i].label : "other";
        ECSIMenuEntry *categories = nullptr;

        while (i < count && listed[i].folder == folder)
        {
            const char *category = listed[i].category;
            ECSIMenuEntry *submenu = nullptr;

            for (; i < count && listed[i].folder == folder && (listed[i].category == category || (listed[i].category != nullptr && category != nullptr && SDL_strcmp(listed[i].category, category) == 0)); i++)
            {
                ECSIMenuEntry *entry = ECSIMenus_Add(&submenu, listed[i].type->desc.title, nullptr, nullptr);
                entry->panelType = SDL_strdup(listed[i].type->desc.name);
                entry->checked = ECSILayout_FindByTypeInCurrent(listed[i].type->desc.name) != nullptr;
            }

            ECSIMenus_AddSubmenu(&categories, category != nullptr ? category : "Other", submenu);
        }

        ECSIMenus_AddSubmenu(entries, label, categories);
    }

    SDL_free(listed);
    SDL_free(types);
}

/// @brief Opens a menu of the title bar below its part: a menu that the preset names, or the workspaces.
/// @param item The item's place among the title bar's items.
static void ECSIMenus_OpenTitleMenu(usz item, SDL_FRect rect)
{
    // the item was drawn in the last frame, and may be gone now
    if (item >= arrlenu(MENUS.titleItems))
    {
        return;
    }

    usz source = MENUS.titleSources[item];
    ECSPanel focus = ECSILayout_GetFocus();
    ECSIMenuEntry *entries = source == OPENECS_WORKSPACES_SOURCE ? ECSIMenus_BuildWorkspaceMenu() : source < arrlenu(MENUS.menus) ? ECSIMenus_BuildTitleMenu(MENUS.menus[source], focus)
                                                                                                                                  : nullptr;

    // the window keeps the menu inside it, so the workspaces' menu at the right opens to the left
    ECSIMenus_Show(entries, nullptr, rect.x, rect.y + rect.h);
    MENUS.titleMenu = (i64)item;

    if (source == OPENECS_WORKSPACES_SOURCE)
    {
        ECSIMenus_SelectCurrentWorkspace();
    }
}

/// @brief Makes the tooltip of the part of the title bar whose tooltip is due: what its function does, and the keys that run it.
static void ECSIMenus_MakeTooltip(void)
{
    ECSIDrawnTitleItem item = {0};

    // no tooltip covers an open menu; the one made hides once its part of the title bar is pressed or the pointer leaves it
    if (arrlenu(MENUS.levels) > 0 || !ECSITitleBar_GetDueTooltip(&item))
    {
        if (MENUS.tooltipMade)
        {
            ECSITooltips_HideCore();
        }

        MENUS.tooltipMade = false;
        return;
    }

    if (MENUS.tooltipMade && item.type == MENUS.tooltip.type && item.index == MENUS.tooltip.index)
    {
        return;
    }

    MENUS.tooltip = item;
    MENUS.tooltipMade = true;
    const char *function = nullptr;

    if (item.type == ECSITitleItemType_Workspace)
    {
        function = "ecs.workspace.menu";
    }
    else if (item.type == ECSITitleItemType_Button && item.index < arrlenu(MENUS.titleSources) && MENUS.titleSources[item.index] < arrlenu(MENUS.titleButtons))
    {
        function = MENUS.titleButtons[MENUS.titleSources[item.index]]->function;
    }

    ECSPanel focus = ECSILayout_GetFocus();
    const char *label = function != nullptr && ECSIServices_GetDescription(function) != nullptr ? ECSIMenus_LabelOf(function, focus) : nullptr;
    ECSPanel panel = nullptr;
    f32 x = 0.0f;
    f32 y = 0.0f;
    f32 height = 0.0f;

    if (label == nullptr || !ECSITitleBar_GetTooltipPlace(&panel, &x, &y, &height))
    {
        ECSITooltips_HideCore();
        return;
    }

    // the keys after the prefix, or the key bound for the focused panel's type
    char *keys = ECSIMenus_KeysOf(function, focus);
    ECSITooltips_ShowCore(panel, x, y, height, label, keys);
    SDL_free(keys);
}

#pragma region Core Functions

static void ECSIMenus_FocusLeft(void)
{
    ECSILayout_SetFocus(ECSILayout_FindNeighbour(-1, 0));
}

static void ECSIMenus_FocusRight(void)
{
    ECSILayout_SetFocus(ECSILayout_FindNeighbour(1, 0));
}

static void ECSIMenus_FocusUp(void)
{
    ECSILayout_SetFocus(ECSILayout_FindNeighbour(0, -1));
}

static void ECSIMenus_FocusDown(void)
{
    ECSILayout_SetFocus(ECSILayout_FindNeighbour(0, 1));
}

static void ECSIMenus_MoveLeft(void)
{
    ECSILayout_MoveFocus(-1, 0);
}

static void ECSIMenus_MoveRight(void)
{
    ECSILayout_MoveFocus(1, 0);
}

static void ECSIMenus_MoveUp(void)
{
    ECSILayout_MoveFocus(0, -1);
}

static void ECSIMenus_MoveDown(void)
{
    ECSILayout_MoveFocus(0, 1);
}

static void ECSIMenus_NextTab(void)
{
    ECSILayout_SetFocus(ECSILayout_NextTab());
}

/// @brief The user's close: the focused panel, unless its group is locked.
static void ECSIMenus_Close(void)
{
    ECSPanel focus = ECSILayout_GetFocus();

    if (focus != nullptr && ECSILayout_IsLocked(focus))
    {
        SDL_Log("'%s' is locked; unlock it to close it.", focus->title);
    }
    else if (focus != nullptr)
    {
        ECSLayout_Close(focus);
    }
}

static void ECSIMenus_CloseGroup(void)
{
    ECSPanel focus = ECSILayout_GetFocus();
    usz count = 0;
    usz shown = 0;
    const ECSPanel *group = ECSILayout_GetGroup(focus, &count, &shown);

    if (count > 0 && ECSILayout_IsLocked(focus))
    {
        SDL_Log("The group of '%s' is locked; unlock it to close it.", focus->title);
        return;
    }

    // the group changes while its panels close, so they are copied first
    ECSPanel *panels = nullptr;

    for (usz i = 0; i < count; i++)
    {
        arrput(panels, group[i]);
    }

    if (count > 0 && ECSIPanels_ConfirmClose(panels, count, false))
    {
        for (usz i = 0; i < count; i++)
        {
            if (ECSILayout_HasPanel(panels[i]))
            {
                ECSILayout_ClosePanel(panels[i]);
            }
        }
    }

    arrfree(panels);
}

static void ECSIMenus_Restart(void)
{
    ECSPanel focus = ECSILayout_GetFocus();

    if (focus != nullptr && ECSIPanel_CanRestart(focus) && ECSIPanel_Restart(focus))
    {
        ECSILayout_RequestFrame();
    }
}

/// @brief Reloads the plugin of the focused panel, or of the placeholder whose plugin a reload failed to start (DESIGN 9.11).
static void ECSIMenus_ReloadPlugin(void)
{
    ECSPanel focus = ECSILayout_GetFocus();
    char *name = focus == nullptr ? nullptr : SDL_strdup(focus->typeName);
    char *dot = name == nullptr ? nullptr : SDL_strchr(name, '.');

    // a panel type's name starts with its plugin's name
    if (dot != nullptr)
    {
        *dot = '\0';

        if (ECSPlugins_Reload(name))
        {
            SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "Plugin '%s' is not reloaded: out of memory.", name);
        }
    }

    SDL_free(name);
}

/// @brief Builds the tool's menu as one menu: the title bar's menus, each as a submenu.
static ECSIMenuEntry *ECSIMenus_BuildToolMenu(void)
{
    ECSIMenuEntry *entries = nullptr;
    ECSPanel focus = ECSILayout_GetFocus();

    for (usz i = 0; i < arrlenu(MENUS.titleItems); i++)
    {
        if (MENUS.titleItems[i].type == ECSITitleItemType_Menu)
        {
            usz source = MENUS.titleSources[i];
            ECSIMenuEntry *submenu = source < arrlenu(MENUS.menus) ? ECSIMenus_BuildTitleMenu(MENUS.menus[source], focus) : nullptr;
            ECSIMenus_AddSubmenu(&entries, MENUS.titleItems[i].label, submenu);
        }
    }

    return entries;
}

/// @brief Opens the title bar's menu beside the open one, or the first, when the focused panel's OS window shows all of the title bar's menus.
/// @param step 1 for the next menu, -1 for the one before, 0 for the first.
/// @return false if the title bar does not show them all.
static bool ECSIMenus_OpenTitleMenuBeside(i64 step)
{
    usz count = 0;
    const ECSIDrawnTitleItem *drawn = ECSITitleBar_GetDrawn(ECSIWindow_GetPanelWindow(ECSILayout_GetFocus()), &count);
    i64 *menus = nullptr;
    usz wanted = 0;

    for (usz i = 0; i < arrlenu(MENUS.titleItems); i++)
    {
        wanted += MENUS.titleItems[i].type == ECSITitleItemType_Menu ? 1 : 0;
    }

    for (usz i = 0; i < count; i++)
    {
        if (drawn[i].type == ECSITitleItemType_Menu)
        {
            arrput(menus, (i64)i);
        }
    }

    bool shown = wanted > 0 && arrlenu(menus) == wanted;

    if (shown)
    {
        i64 current = 0;

        for (usz i = 0; i < arrlenu(menus); i++)
        {
            current = (i64)drawn[menus[i]].index == MENUS.titleMenu ? (i64)i : current;
        }

        i64 next = step == 0 ? 0 : (current + step + (i64)arrlenu(menus)) % (i64)arrlenu(menus);
        const ECSIDrawnTitleItem *item = &drawn[menus[next]];
        ECSIMenus_OpenTitleMenu(item->index, item->rect);
    }

    arrfree(menus);
    return shown;
}

/// @brief Opens the tool's menu: the title bar's first menu, or, when the title bar does not show them all, one menu with them as submenus near the top
/// left of the focused panel, or of the window without one.
static void ECSIMenus_ShowTool(void)
{
    if (ECSIMenus_OpenTitleMenuBeside(0))
    {
        return;
    }

    ECSPanel focus = ECSILayout_GetFocus();
    f32 x = (focus != nullptr ? focus->x : 0.0f) + OPENECS_MENU_OFFSET * ECSIPanels_GetScale();
    f32 y = (focus != nullptr ? focus->y : 0.0f) + OPENECS_MENU_OFFSET * ECSIPanels_GetScale();
    ECSIMenus_Show(ECSIMenus_BuildToolMenu(), focus, x, y);
}

/// @brief Shows the menu of workspaces near the top left of the focused panel, or of the window without one, with the current workspace highlighted.
static void ECSIMenus_ShowWorkspaces(void)
{
    ECSPanel focus = ECSILayout_GetFocus();
    f32 x = (focus != nullptr ? focus->x : 0.0f) + OPENECS_MENU_OFFSET * ECSIPanels_GetScale();
    f32 y = (focus != nullptr ? focus->y : 0.0f) + OPENECS_MENU_OFFSET * ECSIPanels_GetScale();
    ECSIMenus_Show(ECSIMenus_BuildWorkspaceMenu(), focus, x, y);
    ECSIMenus_SelectCurrentWorkspace();
}

/// @brief Why a function that acts on the focused panel and its group cannot now: no panel has the focus, or the group is locked.
static const char *ECSIMenus_WhyNotPanel(ECSPanel panel)
{
    return panel == nullptr ? "No panel has the focus." : ECSILayout_IsLocked(panel) ? "The group is locked."
                                                                                     : nullptr;
}

/// @brief Why switching to a workspace number cannot run now. A number that no workspace has makes one (DESIGN 6.5).
static const char *ECSIMenus_WhyNotSwitch(usz number)
{
    return number == ECSWorkspace_GetCurrent() ? "Already on that workspace." : nullptr;
}

/// @brief Why moving the focused panel to a workspace number cannot run now. A number that no workspace has makes one (DESIGN 6.5).
static const char *ECSIMenus_WhyNotMoveTo(usz number, ECSPanel panel)
{
    const char *why = ECSIMenus_WhyNotPanel(panel);
    return why != nullptr ? why : number == ECSWorkspace_GetCurrent() ? "The panel is already on that workspace."
                                                                      : nullptr;
}

/// @brief Defines the core's functions for a workspace number: switching to the workspace, moving the focused panel to it, and why each cannot run now.
#define ECSIMenus_WorkspaceFunctions(number)                          \
    static void ECSIMenus_Workspace##number(void)                     \
    {                                                                 \
        ECSWorkspace_Switch(number);                                  \
    }                                                                 \
                                                                      \
    static const char *ECSIMenus_WhyNotSwitch##number(ECSPanel panel) \
    {                                                                 \
        (void)panel;                                                  \
        return ECSIMenus_WhyNotSwitch(number);                        \
    }                                                                 \
                                                                      \
    static void ECSIMenus_MoveToWorkspace##number(void)               \
    {                                                                 \
        ECSILayout_MoveToWorkspace(number);                           \
    }                                                                 \
                                                                      \
    static const char *ECSIMenus_WhyNotMoveTo##number(ECSPanel panel) \
    {                                                                 \
        return ECSIMenus_WhyNotMoveTo(number, panel);                 \
    }

// clang-format off
ECSIMenus_WorkspaceFunctions(1)
ECSIMenus_WorkspaceFunctions(2)
ECSIMenus_WorkspaceFunctions(3)
ECSIMenus_WorkspaceFunctions(4)
ECSIMenus_WorkspaceFunctions(5)
ECSIMenus_WorkspaceFunctions(6)
ECSIMenus_WorkspaceFunctions(7)
ECSIMenus_WorkspaceFunctions(8)
ECSIMenus_WorkspaceFunctions(9)
ECSIMenus_WorkspaceFunctions(10)
// clang-format on

static const char *ECSIMenus_WhyNotRestart(ECSPanel panel)
{
    return panel == nullptr ? "No panel has the focus." : ECSIPanel_CanRestart(panel) ? nullptr
                                                                                      : "Only a panel that failed restarts.";
}

/// @brief The panel's menu offers a reload while plugins reload, as a plugin's author works then.
static const char *ECSIMenus_WhyNotReload(ECSPanel panel)
{
    return panel == nullptr ? "No panel has the focus." : ECSValue_GetBool(ECSSetting_Get("ecs.reloadPlugins"), false) ? nullptr
                                                                                                                       : "Plugins reload only while the setting ecs.reloadPlugins is on.";
}

/// @brief A panel alone in its OS window stays.
static const char *ECSIMenus_WhyNotPopOut(ECSPanel panel)
{
    const char *why = ECSIMenus_WhyNotPanel(panel);
    return why != nullptr ? why : ECSILayout_CanPopOut(panel) ? nullptr
                                                              : "The panel is alone in its window.";
}

static const char *ECSIMenus_WhyNotReopen(ECSPanel panel)
{
    (void)panel;
    return ECSILayout_CanReopen() ? nullptr : "No panel was closed.";
}

/// @brief A tool has as many workspaces as their functions.
static const char *ECSIMenus_WhyNotNewWorkspace(ECSPanel panel)
{
    const char *why = ECSIMenus_WhyNotPanel(panel);
    return why != nullptr ? why : ECSWorkspace_GetCount() < OPENECS_WORKSPACE_LIMIT ? nullptr
                                                                                    : "The tool has as many workspaces as it can.";
}

static const char *ECSIMenus_LabelMaximize(ECSPanel panel)
{
    return ECSILayout_IsMaximized(panel) ? "Restore" : "Maximize";
}

static const char *ECSIMenus_LabelLock(ECSPanel panel)
{
    return ECSILayout_IsLocked(panel) ? "Unlock" : "Lock";
}

/// @brief The entries of the core function table for a workspace number.
#define ECSIMenus_WorkspaceEntries(number)                                                                                                        \
    {"ecs.workspace.switch" #number, ECSIMenus_Workspace##number, "Workspace " #number, ECSIMenus_WhyNotSwitch##number, nullptr},                 \
    {                                                                                                                                             \
        "ecs.layout.moveToWorkspace" #number, ECSIMenus_MoveToWorkspace##number, "To workspace " #number, ECSIMenus_WhyNotMoveTo##number, nullptr \
    }

/// @brief The core's bindable functions, in the order lists show them (DESIGN 7.5): name, function, description, why it cannot act now, and its
/// label now, when they depend on the panel. A function that its own module registers, such as the session's, has no function or description here,
/// only its place in the order.
static const struct
{
    const char *name;
    ECSFunction Function;
    const char *description;
    const char *(*WhyNot)(ECSPanel panel);
    const char *(*Label)(ECSPanel panel);
} OPENECS_CORE_FUNCTIONS[] = {
    {"ecs.layout.focusLeft", ECSIMenus_FocusLeft, "Focus left", nullptr, nullptr},
    {"ecs.layout.focusRight", ECSIMenus_FocusRight, "Focus right", nullptr, nullptr},
    {"ecs.layout.focusUp", ECSIMenus_FocusUp, "Focus up", nullptr, nullptr},
    {"ecs.layout.focusDown", ECSIMenus_FocusDown, "Focus down", nullptr, nullptr},
    {"ecs.layout.moveLeft", ECSIMenus_MoveLeft, "Move left", ECSIMenus_WhyNotPanel, nullptr},
    {"ecs.layout.moveRight", ECSIMenus_MoveRight, "Move right", ECSIMenus_WhyNotPanel, nullptr},
    {"ecs.layout.moveUp", ECSIMenus_MoveUp, "Move up", ECSIMenus_WhyNotPanel, nullptr},
    {"ecs.layout.moveDown", ECSIMenus_MoveDown, "Move down", ECSIMenus_WhyNotPanel, nullptr},
    {"ecs.layout.nextTab", ECSIMenus_NextTab, "Next tab", nullptr, nullptr},
    {"ecs.layout.maximize", ECSILayout_ToggleMaximize, "Maximize", nullptr, ECSIMenus_LabelMaximize},
    {"ecs.layout.popOut", ECSILayout_PopOut, "Pop out", ECSIMenus_WhyNotPopOut, nullptr},
    {"ecs.layout.close", ECSIMenus_Close, "Close", ECSIMenus_WhyNotPanel, nullptr},
    {"ecs.layout.closeGroup", ECSIMenus_CloseGroup, "Close group", ECSIMenus_WhyNotPanel, nullptr},
    {"ecs.layout.lock", ECSILayout_ToggleLock, "Lock", nullptr, ECSIMenus_LabelLock},
    {"ecs.layout.reopen", ECSILayout_Reopen, "Reopen closed", ECSIMenus_WhyNotReopen, nullptr},
    {"ecs.panel.restart", ECSIMenus_Restart, "Restart", ECSIMenus_WhyNotRestart, nullptr},
    {"ecs.panel.reloadPlugin", ECSIMenus_ReloadPlugin, "Reload plugin", ECSIMenus_WhyNotReload, nullptr},
    {"ecs.layout.reset", nullptr, nullptr, nullptr, nullptr},
    {"ecs.app.quit", nullptr, nullptr, nullptr, nullptr},
    {"ecs.app.toggleLauncher", nullptr, nullptr, nullptr, nullptr},
    ECSIMenus_WorkspaceEntries(1),
    ECSIMenus_WorkspaceEntries(2),
    ECSIMenus_WorkspaceEntries(3),
    ECSIMenus_WorkspaceEntries(4),
    ECSIMenus_WorkspaceEntries(5),
    ECSIMenus_WorkspaceEntries(6),
    ECSIMenus_WorkspaceEntries(7),
    ECSIMenus_WorkspaceEntries(8),
    ECSIMenus_WorkspaceEntries(9),
    ECSIMenus_WorkspaceEntries(10),
    {"ecs.layout.moveToNewWorkspace", ECSILayout_MoveToNewWorkspace, "To a new workspace", ECSIMenus_WhyNotNewWorkspace, nullptr},
    {"ecs.workspace.menu", ECSIMenus_ShowWorkspaces, "Workspaces", nullptr, nullptr},
    {"ecs.app.menu", ECSIMenus_ShowTool, "Menus", nullptr, nullptr},
};

/// @brief The core's own items (DESIGN 6.11): every panel's menu, and the title bar's menus File, Panel and Window, which a preset shows by naming
/// them. They are registered as a plugin's are, with the functions' states from the table above.
static const struct
{
    const char *menu;
    const char *function;
    const char *label;
    const char *group;
    i32 order;
    ECSIMenuBuildFunction Build;
} OPENECS_CORE_ITEMS[] = {
    {OPENECS_PANEL_MENU, "ecs.layout.close", nullptr, nullptr, 10, nullptr},
    {OPENECS_PANEL_MENU, nullptr, nullptr, nullptr, 20, ECSIMenus_BuildCloseGroup},
    {OPENECS_PANEL_MENU, "ecs.panel.restart", nullptr, nullptr, 30, nullptr},
    {OPENECS_PANEL_MENU, "ecs.panel.reloadPlugin", nullptr, nullptr, 40, nullptr},
    {OPENECS_PANEL_MENU, "ecs.layout.maximize", nullptr, nullptr, 50, nullptr},
    {OPENECS_PANEL_MENU, "ecs.layout.popOut", nullptr, nullptr, 60, nullptr},
    {OPENECS_PANEL_MENU, "ecs.layout.lock", nullptr, nullptr, 70, nullptr},
    {OPENECS_PANEL_MENU, "ecs.layout.reopen", nullptr, nullptr, 80, nullptr},
    {OPENECS_PANEL_MENU, nullptr, nullptr, nullptr, 90, ECSIMenus_BuildTabs},
    {OPENECS_PANEL_MENU, nullptr, nullptr, nullptr, 100, ECSIMenus_BuildMove},
    {OPENECS_PANEL_MENU, nullptr, nullptr, nullptr, 110, ECSIMenus_BuildToWorkspace},
    {"File", "ecs.app.quit", "Quit", "quit", 1000, nullptr},
    {"Panel", nullptr, nullptr, nullptr, 0, ECSIMenus_BuildPanelTypes},
    {"Window", "ecs.layout.reopen", nullptr, "panel", 10, nullptr},
    {"Window", "ecs.layout.maximize", nullptr, "panel", 20, nullptr},
    {"Window", "ecs.layout.popOut", nullptr, "panel", 30, nullptr},
    {"Window", "ecs.layout.lock", nullptr, "panel", 40, nullptr},
    {"Window", "ecs.layout.moveToNewWorkspace", nullptr, "panel", 50, nullptr},
    {"Window", "ecs.layout.reset", nullptr, "panel", 60, nullptr},
    {"Window", "ecs.app.toggleLauncher", nullptr, "panel", 70, nullptr},
};

/// @brief What the buttons of the card in a panel's place run (DESIGN 14.2), in their order.
static const char *const OPENECS_CARD_FUNCTIONS[OPENECS_CARD_BUTTONS] = {"ecs.panel.restart", "ecs.layout.close"};

/// @brief Gives the buttons of the card in a panel's place, for Cards: Restart when the panel failed, as nothing else restarts, and Close.
static usz ECSIMenus_ListCard(ECSPanel panel, ECSICardButton *retButtons)
{
    usz first = ECSIPanel_CanRestart(panel) ? 0 : 1;

    for (usz i = first; i < OPENECS_CARD_BUTTONS; i++)
    {
        const char *function = OPENECS_CARD_FUNCTIONS[i];
        retButtons[i - first] = (ECSICardButton){
            .function = function, .label = ECSIMenus_LabelOf(function, panel), .keys = ECSIMenus_KeysOf(function, panel), .enabled = ECSIMenus_WhyNot(function, panel) == nullptr};
    }

    return OPENECS_CARD_BUTTONS - first;
}

#pragma endregion Core Functions

#pragma endregion Source Only

/// @brief Sets the title bar's menus to the core's own, as a preset without menus has them.
static void ECSIMenus_SetDefaultMenus(void)
{
    static const char *const DEFAULT_MENUS[] = {"File", "Panel", "Window"};

    for (usz i = 0; i < SDL_arraysize(DEFAULT_MENUS); i++)
    {
        arrput(MENUS.menus, SDL_strdup(DEFAULT_MENUS[i]));
    }
}

static void ECSIMenus_FreeMenus(void)
{
    for (usz i = 0; i < arrlenu(MENUS.menus); i++)
    {
        SDL_free(MENUS.menus[i]);
    }

    arrfree(MENUS.menus);
}

static void ECSIMenus_FreeItem(ECSIMenuItem *item)
{
    if (item->Destroy != nullptr)
    {
        item->Destroy(item->data);
    }

    SDL_free(item->menu);
    SDL_free(item->function);
    SDL_free(item->label);
    SDL_free(item->group);
    SDL_free(item);
}

SHUResult ECSIMenus_Initialize(void)
{
    for (usz i = 0; i < SDL_arraysize(OPENECS_CORE_FUNCTIONS); i++)
    {
        if (OPENECS_CORE_FUNCTIONS[i].Function == nullptr)
        {
            continue;
        }

        SHU_ReturnResult(ECSIServices_RegisterCore(OPENECS_CORE_FUNCTIONS[i].name, OPENECS_CORE_FUNCTIONS[i].Function, "void()", OPENECS_CORE_FUNCTIONS[i].description));
    }

    for (usz i = 0; i < SDL_arraysize(OPENECS_CORE_ITEMS); i++)
    {
        ECSMenuItemDesc desc = {
            .menu = OPENECS_CORE_ITEMS[i].menu, .function = OPENECS_CORE_ITEMS[i].function, .label = OPENECS_CORE_ITEMS[i].label, .group = OPENECS_CORE_ITEMS[i].group, .order = OPENECS_CORE_ITEMS[i].order};
        SHU_ReturnResult(ECSIMenus_PutItem(nullptr, &desc, nullptr, OPENECS_CORE_ITEMS[i].Build));
    }

    ECSIMenus_SetDefaultMenus();
    ECSICards_SetFunction(ECSIMenus_ListCard);
    return SHUResult_Ok;
}

void ECSIMenus_Terminate(void)
{
    ECSICards_SetFunction(nullptr);
    ECSIMenus_CloseFrom(0);
    arrfree(MENUS.titleItems);
    arrfree(MENUS.titleSources);
    arrfree(MENUS.titleButtons);
    SDL_free(MENUS.workspaceLabel);

    for (usz i = 0; i < arrlenu(MENUS.titleKeys); i++)
    {
        SDL_free(MENUS.titleKeys[i]);
    }

    for (usz i = 0; i < arrlenu(MENUS.items); i++)
    {
        ECSIMenus_FreeItem(MENUS.items[i]);
    }

    arrfree(MENUS.items);
    ECSIMenus_FreeMenus();
    arrfree(MENUS.titleKeys);
    arrfree(MENUS.labels);
    SDL_zero(MENUS);
    MENUS.titleMenu = -1;
}

SHUResult ECSIMenus_SetPreset(const ECSValue *menus)
{
    ECSIMenus_FreeMenus();

    if (menus == nullptr)
    {
        ECSIMenus_SetDefaultMenus();
        return SHUResult_Ok;
    }

    for (usz i = 0; i < ECSValue_GetListCount(menus); i++)
    {
        const char *name = ECSValue_GetString(ECSValue_GetListItem(menus, i), nullptr);
        char *copy = name != nullptr ? SDL_strdup(name) : nullptr;

        if (copy == nullptr)
        {
            return SHUResult_ErrAllocation;
        }

        arrput(MENUS.menus, copy);
    }

    return SHUResult_Ok;
}

/// @brief Adds an item, the core's or a plugin's, whose texts are copied.
static SHUResult ECSIMenus_PutItem(ECSPlugin plugin, const ECSMenuItemDesc *desc, void (*Destroy)(void *data), ECSIMenuBuildFunction Build)
{
    SDL_assert(desc != nullptr && desc->menu != nullptr);

    ECSIMenuItem *item = SDL_calloc(1, sizeof(ECSIMenuItem));

    if (item == nullptr)
    {
        return SHUResult_ErrAllocation;
    }

    *item = (ECSIMenuItem){
        .plugin = plugin,
        .menu = SDL_strdup(desc->menu),
        .function = desc->function != nullptr ? SDL_strdup(desc->function) : nullptr,
        .label = desc->label != nullptr ? SDL_strdup(desc->label) : nullptr,
        .group = desc->group != nullptr ? SDL_strdup(desc->group) : nullptr,
        .order = desc->order,
        .added = MENUS.added++,
        .Enabled = desc->Enabled,
        .Label = desc->Label,
        .Checked = desc->Checked,
        .Entries = desc->Entries,
        .data = desc->data,
        .Destroy = Destroy,
        .Build = Build,
        .right = desc->right,
        .field = desc->field,
        .width = SDL_max(desc->width, 0.0f),
    };

    if (item->menu == nullptr || (desc->function != nullptr && item->function == nullptr) || (desc->label != nullptr && item->label == nullptr) ||
        (desc->group != nullptr && item->group == nullptr))
    {
        item->Destroy = nullptr;
        ECSIMenus_FreeItem(item);
        return SHUResult_ErrAllocation;
    }

    arrput(MENUS.items, item);
    return SHUResult_Ok;
}

SHUResult ECSIMenus_AddItem(ECSPlugin plugin, const ECSMenuItemDesc *desc, void (*Destroy)(void *data))
{
    ECSILog_Check(plugin != nullptr && desc != nullptr, SHUResult_ErrAssertion);
    ECSILog_CheckMainThread(SHUResult_ErrAssertion);

    if (!ECS_Check(nullptr, desc->menu != nullptr && desc->menu[0] != '\0', "A menu's item names its menu.") ||
        !ECS_Check(nullptr, (desc->function != nullptr) != (desc->Entries != nullptr), "An item of the menu '%s' runs a function or gives entries, one of the two.", desc->menu))
    {
        return SHUResult_ErrAssertion;
    }

    // a name with a dot, but the core's, is a panel type, and a plugin adds items only to its own types' menus
    bool core = SDL_strcmp(desc->menu, OPENECS_PANEL_MENU) == 0 || SDL_strcmp(desc->menu, OPENECS_TITLE_BAR) == 0;

    if (!core && SDL_strchr(desc->menu, '.') != nullptr && !ECSIPlugin_OwnsName(plugin, desc->menu))
    {
        (void)ECS_Check(nullptr, false, "Plugin '%s' adds an item to the menu of '%s', which is not one of its panel types.", ECSIPlugin_GetName(plugin), desc->menu);
        return SHUResult_ErrAssertion;
    }

    if (!ECS_Check(nullptr, SDL_strcmp(desc->menu, OPENECS_TITLE_BAR) != 0 || desc->function != nullptr, "A button of the title bar runs a function."))
    {
        return SHUResult_ErrAssertion;
    }

    return ECSIMenus_PutItem(plugin, desc, Destroy, nullptr);
}

SHUResult ECSMenu_Add(ECSPlugin plugin, const ECSMenuItemDesc *desc)
{
    ECSILog_CheckMainThread(SHUResult_ErrAssertion);

    return ECSIMenus_AddItem(plugin, desc, nullptr);
}

u64 ECSIMenus_GetGeneration(void)
{
    return MENUS.generation;
}

/// @brief Adds a menu of the title bar, which is on while it is open.
/// @param source Its place in menus, or OPENECS_WORKSPACES_SOURCE.
static void ECSIMenus_PutTitleItem(const char *label, ECSITitleItemType type, usz source)
{
    // arrput grows the list before it reads the item, so the item's place is read first
    ECSITitleItem item = {.label = label, .type = type, .on = MENUS.titleMenu == (i64)arrlenu(MENUS.titleItems), .enabled = true};
    arrput(MENUS.titleItems, item);
    arrput(MENUS.titleSources, source);
}

/// @brief Checks whether a button of the title bar can run its function now, for the focused panel.
static bool ECSIMenus_ButtonOffers(const ECSIMenuItem *item, ECSPanel focus)
{
    ECSICallback callback;
    const char *why = nullptr;
    bool enabled = true;

    if (item->Enabled != nullptr)
    {
        ECSIMenus_EnterItem(&callback, item);
        enabled = item->Enabled(focus, item->data, &why);
        ECSIMenus_LeaveItem(&callback, item);
    }

    return enabled && ECSIMenus_WhyNot(item->function, focus) == nullptr;
}

/// @brief Adds the buttons of the title bar, the items of "ecs.titleBar" in their order.
static void ECSIMenus_PutTitleButtons(ECSPanel focus)
{
    ECSISortedItem *sorted = ECSIMenus_ItemsOf(OPENECS_TITLE_BAR);

    // a button stays where it is while its function cannot be used, dimmed
    for (usz i = 0; i < arrlenu(sorted); i++)
    {
        ECSIMenuItem *button = sorted[i].item;

        if (!ECSIMenus_ItemShows(button))
        {
            continue;
        }

        ECSICallback callback;
        const char *label = button->label;
        bool checked = false;
        ECSIMenus_EnterItem(&callback, button);

        if (button->Label != nullptr)
        {
            const char *given = button->Label(focus, button->data);
            label = given != nullptr ? given : label;
        }

        checked = button->Checked != nullptr && button->Checked(focus, button->data);
        ECSIMenus_LeaveItem(&callback, button);

        // the label that a function gave is kept with the keys' texts, as it is valid only until the next call
        char *kept = label != nullptr ? SDL_strdup(label) : nullptr;

        if (kept != nullptr)
        {
            arrput(MENUS.titleKeys, kept);
        }

        // a field shows the keys that run its function, as its tooltip names them
        char *keys = button->field ? ECSIMenus_KeysOf(button->function, focus) : nullptr;

        if (keys != nullptr)
        {
            arrput(MENUS.titleKeys, keys);
        }

        ECSITitleItem item = {.label = kept != nullptr ? kept : ECSIMenus_LabelOf(button->function, focus),
                              .type = ECSITitleItemType_Button,
                              .on = checked,
                              .enabled = ECSIMenus_ButtonOffers(button, focus),
                              .right = button->right,
                              .field = button->field,
                              .keys = keys,
                              .width = button->width};
        arrput(MENUS.titleItems, item);
        arrput(MENUS.titleSources, arrlenu(MENUS.titleButtons));
        arrput(MENUS.titleButtons, button);
    }

    arrfree(sorted);
}

void ECSIMenus_UpdateTitleBar(void)
{
    arrsetlen(MENUS.titleItems, 0);
    arrsetlen(MENUS.titleSources, 0);
    arrsetlen(MENUS.titleButtons, 0);
    ECSPanel focus = ECSILayout_GetFocus();

    for (usz i = 0; i < arrlenu(MENUS.titleKeys); i++)
    {
        SDL_free(MENUS.titleKeys[i]);
    }

    arrsetlen(MENUS.titleKeys, 0);

    // a menu that the preset names shows when it has an item that can show; what cannot be used now is dimmed in it
    for (usz i = 0; i < arrlenu(MENUS.menus); i++)
    {
        if (ECSIMenus_HasItems(MENUS.menus[i]))
        {
            ECSIMenus_PutTitleItem(MENUS.menus[i], ECSITitleItemType_Menu, i);
        }
    }

    ECSIMenus_PutTitleButtons(focus);

    // the workspaces' menu shows the current one's name, when there are two or more
    if (ECSWorkspace_GetCount() >= 2)
    {
        const char *name = ECSWorkspace_GetName(ECSWorkspace_GetCurrent());
        SDL_free(MENUS.workspaceLabel);

        if (SDL_asprintf(&MENUS.workspaceLabel, "%s" OPENECS_DROPDOWN_MARK, name != nullptr && name[0] != '\0' ? name : "?") < 0)
        {
            MENUS.workspaceLabel = nullptr;
        }

        ECSIMenus_PutTitleItem(MENUS.workspaceLabel != nullptr ? MENUS.workspaceLabel : "?", ECSITitleItemType_Workspace, OPENECS_WORKSPACES_SOURCE);
    }

    ECSITitleBar_SetItems(MENUS.titleItems, arrlenu(MENUS.titleItems));
    ECSIMenus_MakeTooltip();
}

bool ECSIMenus_PressTitle(f32 x, f32 y)
{
    ECSIDrawnTitleItem item = {0};

    if (!ECSITitleBar_ItemAt(x, y, &item))
    {
        return false;
    }

    // the items are made again before each frame, so a part drawn in the last frame may be gone
    if (item.index >= arrlenu(MENUS.titleItems))
    {
        return true;
    }

    usz source = MENUS.titleSources[item.index];
    ECSPanel focus = ECSILayout_GetFocus();

    switch (item.type)
    {
    case ECSITitleItemType_Menu:
    case ECSITitleItemType_Workspace:
        ECSIMenus_OpenTitleMenu(item.index, item.rect);
        break;
    case ECSITitleItemType_Button:
        if (source < arrlenu(MENUS.titleButtons) && ECSIMenus_ButtonOffers(MENUS.titleButtons[source], focus))
        {
            ECSIServices_CallBound(MENUS.titleButtons[source]->function, focus);
        }
        break;
    default:
        break;
    }

    return true;
}

bool ECSIMenus_PressCard(ECSPanel panel, f32 x, f32 y)
{
    SDL_assert(panel != nullptr);

    const char *function = ECSICards_FunctionAt(panel, x, y);

    if (function == nullptr)
    {
        return false;
    }

    // the functions act on the focused panel
    ECSILayout_SetFocus(panel);

    if (ECSIMenus_WhyNot(function, panel) == nullptr)
    {
        ECSIServices_CallBound(function, panel);
    }

    return true;
}

void ECSIMenus_RemovePlugin(ECSPlugin plugin)
{
    // the plugin's menu runs its code, and so may any open menu's entries that its items gave, so the menus close with it
    if (arrlenu(MENUS.levels) > 0)
    {
        ECSIMenus_CloseFrom(0);
    }

    // the title bar's buttons are made again before the next frame
    arrsetlen(MENUS.titleButtons, 0);
    arrsetlen(MENUS.titleItems, 0);
    arrsetlen(MENUS.titleSources, 0);
    ECSITitleBar_SetItems(MENUS.titleItems, 0);

    for (usz i = arrlenu(MENUS.items); i > 0; i--)
    {
        if (MENUS.items[i - 1]->plugin == plugin)
        {
            ECSIMenus_FreeItem(MENUS.items[i - 1]);
            arrdel(MENUS.items, i - 1);
        }
    }
}

bool ECSPanel_FindTitleButton(ECSPanel panel, const char *function, f32 *retX, f32 *retY, f32 *retWidth, f32 *retHeight)
{
    ECSILog_CheckMainThread(false);
    ECSILog_Check(panel != nullptr && function != nullptr && retX != nullptr && retY != nullptr && retWidth != nullptr && retHeight != nullptr, false);

    ECSPanelPlace place = {0};
    ECSPanel_GetPlace(panel, &place);
    usz count = 0;
    const ECSIDrawnTitleItem *drawn = ECSITitleBar_GetDrawn(ECSIWindow_GetPanelWindow(panel), &count);

    // the panel's OS window drew the title bar in its last frame, which a hidden panel has none of
    for (usz i = 0; place.windowWidth > 0.0f && i < count; i++)
    {
        usz source = drawn[i].index < arrlenu(MENUS.titleSources) ? MENUS.titleSources[drawn[i].index] : SIZE_MAX;

        if (drawn[i].type == ECSITitleItemType_Button && source < arrlenu(MENUS.titleButtons) && SDL_strcmp(MENUS.titleButtons[source]->function, function) == 0)
        {
            *retX = drawn[i].rect.x - place.x;
            *retY = drawn[i].rect.y - place.y;
            *retWidth = drawn[i].rect.w;
            *retHeight = drawn[i].rect.h;
            return true;
        }
    }

    *retX = 0.0f;
    *retY = 0.0f;
    *retWidth = 0.0f;
    *retHeight = 0.0f;
    return false;
}

/// @brief Finds a function among the core's.
/// @return Its place in OPENECS_CORE_FUNCTIONS, or the table's size.
static usz ECSIMenus_FindCore(const char *function)
{
    usz position = 0;

    while (position < SDL_arraysize(OPENECS_CORE_FUNCTIONS) && SDL_strcmp(OPENECS_CORE_FUNCTIONS[position].name, function) != 0)
    {
        position++;
    }

    return position;
}

const char *ECSIMenus_WhyNot(const char *function, ECSPanel panel)
{
    SDL_assert(function != nullptr);

    usz core = ECSIMenus_FindCore(function);

    if (core < SDL_arraysize(OPENECS_CORE_FUNCTIONS) && OPENECS_CORE_FUNCTIONS[core].WhyNot != nullptr)
    {
        return OPENECS_CORE_FUNCTIONS[core].WhyNot(panel);
    }

    // a plugin's function that is gone, as when its plugin stopped
    return ECSIServices_GetDescription(function) != nullptr ? nullptr : "Its plugin is not running.";
}

const char *ECSIMenus_LabelOf(const char *function, ECSPanel panel)
{
    usz core = ECSIMenus_FindCore(function);

    if (core < SDL_arraysize(OPENECS_CORE_FUNCTIONS) && OPENECS_CORE_FUNCTIONS[core].Label != nullptr)
    {
        return OPENECS_CORE_FUNCTIONS[core].Label(panel);
    }

    for (usz i = 0; i < arrlenu(MENUS.labels); i++)
    {
        if (SDL_strcmp(function, MENUS.labels[i].function) == 0)
        {
            return MENUS.labels[i].LabelOf();
        }
    }

    const char *description = ECSIServices_GetDescription(function);
    return description != nullptr ? description : function;
}

SHUResult ECSIMenus_SetLabelOf(const char *function, const char *(*LabelOf)(void))
{
    SDL_assert(function != nullptr && LabelOf != nullptr);

    usz count = arrlenu(MENUS.labels);
    arrsetlen(MENUS.labels, count + 1);
    MENUS.labels[count].function = function;
    MENUS.labels[count].LabelOf = LabelOf;
    return SHUResult_Ok;
}

usz ECSIMenus_GetOrder(const char *function)
{
    SDL_assert(function != nullptr);
    return ECSIMenus_FindCore(function);
}

void ECSIMenus_OpenPanelMenu(ECSPanel panel, f32 x, f32 y)
{
    ECSILayout_SetFocus(panel);
    ECSIMenus_Show(ECSIMenus_BuildPanelMenu(panel), nullptr, x, y);
}

/// @brief Checks whether an entry can be chosen: it is no heading or line, and is not dimmed.
static bool ECSIMenus_IsUsable(usz level, usz index)
{
    const ECSIMenuEntry *entry = &MENUS.levels[level].entries[index];
    return !entry->heading && !entry->line && !entry->disabled;
}

/// @brief Notes the entry under the pointer, whose tooltip shows once the pointer rested on it; another entry, or none, hides it.
static void ECSIMenus_PointTip(bool over, usz level, usz index)
{
    over = over && MENUS.levels[level].entries[index].tooltip != nullptr;

    if (over && MENUS.tipSince != 0 && MENUS.tipLevel == level && MENUS.tipIndex == index)
    {
        return;
    }

    ECSIMenus_ForgetTip();

    if (over)
    {
        MENUS.tipLevel = level;
        MENUS.tipIndex = index;
        MENUS.tipSince = SDL_GetTicksNS();
    }
}

/// @brief Handles a move of the pointer while a menu is open: pointing at another menu of the title bar opens it, and pointing at an entry highlights it and opens its submenu.
static void ECSIMenus_Point(f32 x, f32 y)
{
    ECSIDrawnTitleItem item = {0};

    if (MENUS.titleMenu >= 0 && ECSITitleBar_ItemAt(x, y, &item) && (item.type == ECSITitleItemType_Menu || item.type == ECSITitleItemType_Workspace) &&
        (i64)item.index != MENUS.titleMenu && item.index < arrlenu(MENUS.titleItems))
    {
        ECSIMenus_OpenTitleMenu(item.index, item.rect);
        return;
    }

    usz level = 0;
    usz index = 0;
    bool over = ECSIMenuViews_ItemAt(x, y, &level, &index);

    // a dimmed entry is not highlighted, but its tooltip shows, which may say why it is dimmed
    if (over && ECSIMenus_IsUsable(level, index))
    {
        bool hasSubmenu = MENUS.levels[level].entries[index].submenu != nullptr;

        if (ECSIMenuViews_GetSelected(level) != index || arrlenu(MENUS.levels) != level + (hasSubmenu ? 2 : 1))
        {
            ECSIMenus_SelectAndOpen(level, index);
        }
    }

    // opening a submenu may have closed the level of the entry
    ECSIMenus_PointTip(over && level < arrlenu(MENUS.levels), level, index);
}

/// @brief Finds the entry a step away from another, passing over headings, lines and dimmed entries.
/// @param step 1 for the next entry, or the count less 1 for the one before.
/// @return The entry, or the one it started from when no other can be chosen.
static usz ECSIMenus_Step(usz level, usz from, usz step)
{
    usz count = arrlenu(MENUS.levels[level].entries);
    usz index = (from + step) % count;

    while (!ECSIMenus_IsUsable(level, index) && index != from)
    {
        index = (index + step) % count;
    }

    return index;
}

bool ECSIMenus_IsOpen(void)
{
    return arrlenu(MENUS.levels) > 0;
}

void ECSIMenus_CloseAll(void)
{
    ECSIMenus_CloseFrom(0);
}

/// @brief Whether every word of the search, the parts between its spaces, is in one of the texts, case-insensitive, by SDL's folding of UTF-8.
/// @param texts The texts that a word may be in; a nullptr one holds nothing.
static bool ECSIMenus_HoldsWords(const char *const *texts, usz count)
{
    const char *word = MENUS.search;

    while (*word != '\0')
    {
        while (*word == ' ')
        {
            word++;
        }

        const char *space = SDL_strchr(word, ' ');
        usz length = space != nullptr ? (usz)(space - word) : SDL_strlen(word);

        if (length == 0)
        {
            break;
        }

        char *part = SDL_strndup(word, length);
        bool held = false;

        for (usz i = 0; part != nullptr && i < count && !held; i++)
        {
            held = texts[i] != nullptr && SDL_strcasestr(texts[i], part) != nullptr;
        }

        SDL_free(part);

        if (!held)
        {
            return false;
        }

        word += length;
    }

    return true;
}

/// @brief Whether two characters are one letter in any case, as SDL_strcasestr folds them: "ö" is "Ö" too.
static bool ECSIMenus_IsSameLetter(u32 first, u32 second)
{
    char firstText[5] = {0};
    char secondText[5] = {0};
    (void)SDL_UCS4ToUTF8(first, firstText);
    (void)SDL_UCS4ToUTF8(second, secondText);
    return first == second || SDL_strcasecmp(firstText, secondText) == 0;
}

/// @brief Whether a label holds the search's letters, its spaces left out, in their order, with others between them, case-insensitive. A
/// search of fewer than three letters does not, as most labels would.
static bool ECSIMenus_HoldsLetters(const char *label)
{
    const char *search = MENUS.search;
    usz letters = 0;
    u32 want = 0;

    while ((want = SDL_StepUTF8(&search, nullptr)) == ' ')
    {
    }

    while (want != 0)
    {
        u32 have = SDL_StepUTF8(&label, nullptr);

        if (have == 0)
        {
            return false;
        }

        if (ECSIMenus_IsSameLetter(have, want))
        {
            letters++;

            while ((want = SDL_StepUTF8(&search, nullptr)) == ' ')
            {
            }
        }
    }

    return letters >= 3;
}

/// @brief The first pass of the search that finds an entry, from its label, the labels of the submenus it is in and its tooltip, or
/// ECSIMenuPass_Count when none does. The passes go from the closest match to the loosest, so the list shows the closest first.
static ECSIMenuPass ECSIMenus_PassOf(const char *label, const char *place, const char *tooltip)
{
    if (SDL_strncasecmp(label, MENUS.search, SDL_strlen(MENUS.search)) == 0)
    {
        return ECSIMenuPass_Starts;
    }

    if (SDL_strcasestr(label, MENUS.search) != nullptr)
    {
        return ECSIMenuPass_Holds;
    }

    const char *texts[] = {label, place, tooltip};

    if (ECSIMenus_HoldsWords(texts, 1))
    {
        return ECSIMenuPass_Words;
    }

    if (ECSIMenus_HoldsWords(texts, 2))
    {
        return ECSIMenuPass_Place;
    }

    if (ECSIMenus_HoldsWords(texts, 3))
    {
        return ECSIMenuPass_Tooltip;
    }

    return ECSIMenus_HoldsLetters(label) ? ECSIMenuPass_Letters : ECSIMenuPass_Count;
}

/// @brief Adds the entries of a menu and its submenus that match the search to the entries found, each with the submenus it is in. Headings, lines
/// and the entries that open submenus are not found.
/// @param place The labels of the submenus the menu is in, or nullptr for the first menu.
/// @param pass Which entries: those that this pass finds first (ECSIMenuPass).
/// @return SHUResult_Ok, or SHUResult_ErrAllocation.
static SHUResult ECSIMenus_Find(const ECSIMenuEntry *entries, const char *place, ECSIMenuPass pass)
{
    for (usz i = 0; i < arrlenu(entries); i++)
    {
        const ECSIMenuEntry *entry = &entries[i];

        if (entry->line || entry->heading || entry->label == nullptr)
        {
            continue;
        }

        if (entry->submenu != nullptr)
        {
            char *inner = nullptr;

            if ((place != nullptr ? SDL_asprintf(&inner, "%s" OPENECS_PLACE_JOIN "%s", place, entry->label) : SDL_asprintf(&inner, "%s", entry->label)) < 0)
            {
                return SHUResult_ErrAllocation;
            }

            SHUResult result = ECSIMenus_Find(entry->submenu, inner, pass);
            SDL_free(inner);
            SHU_ReturnResult(result);
            continue;
        }

        if (!entry->named && ECSIMenus_PassOf(entry->label, place, entry->tooltip) == pass)
        {
            ECSIMenuEntry found = *entry;
            found.place = place != nullptr ? SDL_strdup(place) : nullptr;

            if (place != nullptr && found.place == nullptr)
            {
                return SHUResult_ErrAllocation;
            }

            arrput(MENUS.found, found);
        }
    }

    return SHUResult_Ok;
}

/// @brief Adds the entries of a menu and its submenus that make something named by the search to the entries found, each with the search,
/// quoted, as its place.
/// @return SHUResult_Ok, or SHUResult_ErrAllocation.
static SHUResult ECSIMenus_FindNamed(const ECSIMenuEntry *entries)
{
    for (usz i = 0; i < arrlenu(entries); i++)
    {
        const ECSIMenuEntry *entry = &entries[i];
        SHU_ReturnResult(entry->submenu != nullptr ? ECSIMenus_FindNamed(entry->submenu) : SHUResult_Ok);

        if (entry->named)
        {
            ECSIMenuEntry found = *entry;
            found.place = nullptr;

            if (SDL_asprintf(&found.place, "\u201C%s\u201D", MENUS.search) < 0)
            {
                return SHUResult_ErrAllocation;
            }

            arrput(MENUS.found, found);
        }
    }

    return SHUResult_Ok;
}

/// @brief Shows the first menu again, at the point it opened at, with its submenus closed: the entries that match the search in one list below
/// it, or the menu's own entries when the search is empty.
static void ECSIMenus_ShowSearch(void)
{
    ECSIMenus_CloseFrom(1);
    ECSIMenus_ForgetTip();
    arrfree(MENUS.levels[0].rows);
    arrsetlen(MENUS.levels, 0);
    ECSIMenus_FreeFound();
    // the window that shows the menus keeps them, through one of its panels
    ECSPanel panel = ECSIMenuViews_GetPanel();

    if (MENUS.search == nullptr)
    {
        bool workspaces = MENUS.workspaceMenu;
        ECSIMenus_OpenLevel(MENUS.entries, panel, MENUS.anchor);

        if (workspaces)
        {
            ECSIMenus_SelectCurrentWorkspace();
        }

        return;
    }

    // the closest matches come first, pass by pass, each in the menu's order: those whose labels start with the search, then hold it, then
    // hold its words, then those whose submenus hold the rest of its words, so a search for a package's name finds what it holds, then those
    // whose tooltips do, then those that hold its letters (DESIGN 6.8)
    ECSIMenuEntry line = {.label = MENUS.search, .heading = true, .search = true};
    arrput(MENUS.found, line);

    for (ECSIMenuPass pass = ECSIMenuPass_Starts; pass < ECSIMenuPass_Count; pass++)
    {
        if (ECSIMenus_Find(MENUS.entries, nullptr, pass))
        {
            SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "The menu's search is not complete: out of memory.");
            break;
        }
    }

    // an entry that makes something named by the search comes after what the search finds, so Return still takes the closest one, with
    // the search, quoted, as its place (ecs.MenuEntry's named)
    if (ECSIMenus_FindNamed(MENUS.entries))
    {
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "The menu's search is not complete: out of memory.");
    }

    if (arrlenu(MENUS.found) == 1)
    {
        ECSIMenuEntry none = {.label = OPENECS_NO_MATCH, .heading = true};
        arrput(MENUS.found, none);
    }

    ECSIMenus_OpenLevel(MENUS.found, panel, MENUS.anchor);
}

void ECSIMenus_Type(const char *text)
{
    SDL_assert(text != nullptr);

    // a search starts with no space, so Space with nothing typed runs the chosen entry, and types nothing
    while (MENUS.search == nullptr && text[0] == ' ')
    {
        text++;
    }

    if (arrlenu(MENUS.levels) == 0 || text[0] == '\0')
    {
        return;
    }

    char *search = nullptr;

    if (SDL_asprintf(&search, "%s%s", MENUS.search != nullptr ? MENUS.search : "", text) < 0)
    {
        return;
    }

    SDL_free(MENUS.search);
    MENUS.search = search;
    ECSIMenus_ShowSearch();
}

/// @brief Takes the last character off the search, in UTF-8; the search goes when nothing is left.
static void ECSIMenus_EraseSearch(void)
{
    usz length = SDL_strlen(MENUS.search);

    // a character's other bytes are 10xxxxxx
    while (length > 0 && ((u8)MENUS.search[length - 1] & 0xC0) == 0x80)
    {
        length--;
    }

    if (length <= 1)
    {
        SDL_free(MENUS.search);
        MENUS.search = nullptr;
    }
    else
    {
        MENUS.search[length - 1] = '\0';
    }

    ECSIMenus_ShowSearch();
}

/// @brief Takes the last word off the search, and the spaces after it, as Ctrl+Backspace does in a text field; the search goes when nothing is left.
static void ECSIMenus_EraseSearchWord(void)
{
    usz length = SDL_strlen(MENUS.search);

    while (length > 0 && MENUS.search[length - 1] == ' ')
    {
        length--;
    }

    while (length > 0 && MENUS.search[length - 1] != ' ')
    {
        length--;
    }

    if (length == 0)
    {
        SDL_free(MENUS.search);
        MENUS.search = nullptr;
    }
    else
    {
        MENUS.search[length] = '\0';
    }

    ECSIMenus_ShowSearch();
}

/// @brief Handles a key pressed while a menu is open: Up and Down choose, Right opens a submenu or the next title menu, Return runs, Left and
/// Escape close. While a search is typed, Backspace takes its last character, Ctrl+Backspace its last word, Escape clears it, and Space types, as text.
static void ECSIMenus_PressKey(SDL_Keycode key, usz deepest, usz selected, usz count)
{
    if (MENUS.search != nullptr && (key == SDLK_BACKSPACE || key == SDLK_ESCAPE || key == SDLK_SPACE))
    {
        if (key == SDLK_ESCAPE)
        {
            SDL_free(MENUS.search);
            MENUS.search = nullptr;
            ECSIMenus_ShowSearch();
        }
        else if (key == SDLK_BACKSPACE && (SDL_GetModState() & SDL_KMOD_CTRL) != 0)
        {
            ECSIMenus_EraseSearchWord();
        }
        else if (key == SDLK_BACKSPACE)
        {
            ECSIMenus_EraseSearch();
        }

        return;
    }

    switch (key)
    {
    case SDLK_UP:
        ECSIMenus_Select(deepest, ECSIMenus_Step(deepest, selected, count - 1));
        break;
    case SDLK_DOWN:
        ECSIMenus_Select(deepest, ECSIMenus_Step(deepest, selected, 1));
        break;
    case SDLK_RIGHT:
        if (MENUS.levels[deepest].entries[selected].submenu != nullptr)
        {
            ECSIMenus_Run(deepest, selected);
        }
        else if (MENUS.titleMenu >= 0)
        {
            ECSIMenus_OpenTitleMenuBeside(1);
        }
        break;
    case SDLK_RETURN:
    case SDLK_KP_ENTER:
    case SDLK_SPACE:
        ECSIMenus_Run(deepest, selected);
        break;
    case SDLK_LEFT:
        if (deepest > 0)
        {
            ECSIMenus_CloseFrom(deepest);
        }
        else if (MENUS.titleMenu >= 0)
        {
            ECSIMenus_OpenTitleMenuBeside(-1);
        }
        break;
    case SDLK_ESCAPE:
        ECSIMenus_CloseFrom(deepest);
        break;
    default:
        break;
    }
}

bool ECSIMenus_Handle(const SDL_Event *event)
{
    if (arrlenu(MENUS.levels) == 0)
    {
        return false;
    }

    usz deepest = arrlenu(MENUS.levels) - 1;
    usz count = arrlenu(MENUS.levels[deepest].entries);
    usz selected = ECSIMenuViews_GetSelected(deepest);
    usz level = 0;
    usz index = 0;

    switch (event->type)
    {
    case SDL_EVENT_MOUSE_MOTION:
        ECSIMenus_Point(event->motion.x, event->motion.y);
        return true;

    case SDL_EVENT_MOUSE_BUTTON_DOWN:
        // a press outside the menus only closes them
        if (ECSIMenuViews_ItemAt(event->button.x, event->button.y, &level, &index))
        {
            if (event->button.button == SDL_BUTTON_LEFT)
            {
                ECSIMenus_Run(level, index);
            }
        }
        else if (!ECSIMenuViews_Contains(event->button.x, event->button.y))
        {
            ECSIMenus_CloseFrom(0);
        }

        return true;

    case SDL_EVENT_MOUSE_WHEEL:
        // the wheel scrolls the menu under the pointer, when it is longer than its window
        if (ECSIMenuViews_ItemAt(event->wheel.mouse_x, event->wheel.mouse_y, &level, &index))
        {
            ECSIMenus_ForgetTip();
            ECSIMenus_CloseFrom(level + 1);
            ECSIMenuViews_Scroll(level, event->wheel.y > 0.0f ? -3 : event->wheel.y < 0.0f ? 3
                                                                                           : 0);
        }

        return true;

    case SDL_EVENT_KEY_DOWN:
        ECSIMenus_PressKey(event->key.key, deepest, selected, count);
        return true;

    case SDL_EVENT_MOUSE_BUTTON_UP:
    case SDL_EVENT_KEY_UP:
    case SDL_EVENT_TEXT_INPUT:
        return true;

    case SDL_EVENT_WINDOW_FOCUS_LOST:
    case SDL_EVENT_WINDOW_RESIZED:
        ECSIMenus_CloseFrom(0);
        return false;

    default:
        return false;
    }
}

void ECSIMenus_Update(void)
{
    // a plugin's menu closes when its panel closes, fails or is hidden, as its popups do
    if (MENUS.panel != nullptr && (ECSIMenus_GetPanel() == nullptr || MENUS.panel->fault != nullptr))
    {
        ECSIMenus_CloseFrom(0);
    }

    // the tooltip of the entry under the pointer shows once the pointer rested on it, right of the pointer's entry
    if (MENUS.tipSince != 0 && !MENUS.tipShown && SDL_GetTicksNS() >= MENUS.tipSince + OPENECS_MENU_TOOLTIP_DELAY && MENUS.tipLevel < arrlenu(MENUS.levels))
    {
        const ECSIMenuEntry *entry = &MENUS.levels[MENUS.tipLevel].entries[MENUS.tipIndex];
        SDL_FRect rect = ECSIMenuViews_GetItemRect(MENUS.tipLevel, MENUS.tipIndex);
        ECSPanel panel = ECSIMenuViews_GetPanel();

        if (panel != nullptr)
        {
            ECSITooltips_ShowCore(panel, rect.x + rect.w / 2.0f - panel->x, rect.y - panel->y, rect.h, entry->tooltip, nullptr);
            MENUS.tipShown = true;
        }
    }
}

i32 ECSIMenus_GetWait(void)
{
    if (MENUS.tipSince == 0 || MENUS.tipShown)
    {
        return -1;
    }

    i32 wait = ECSITimers_GetWaitUntil(MENUS.tipSince + OPENECS_MENU_TOOLTIP_DELAY);

    if (wait == 0)
    {
        ECSILayout_RequestFrame();
        return -1;
    }

    return wait;
}

static SHUResult ECSIMenus_CopyEntries(ECSIMenuEntry **retEntries, const ECSMenuEntry *entries, usz count, ECSPanel panel);

/// @brief Copies an entry of a plugin's menu that is no line, with its submenu.
/// @return SHUResult_Ok, SHUResult_ErrAssertion if it has no label and no function, or SHUResult_ErrAllocation.
static SHUResult ECSIMenus_CopyEntry(ECSIMenuEntry **retEntries, const ECSMenuEntry *source, ECSPanel panel)
{
    if (source->label == nullptr && source->function == nullptr)
    {
        return SHUResult_ErrAssertion;
    }

    // an entry that runs a function shows its label and keys, unless it gives its own, and is dimmed with why when it cannot run now
    const char *why = source->function != nullptr ? ECSIMenus_WhyNot(source->function, panel) : nullptr;
    const char *label = source->label != nullptr ? source->label : ECSIMenus_LabelOf(source->function, panel);
    char *keys = source->keys != nullptr ? SDL_strdup(ECSIKeyboard_GetLabel(source->keys)) : source->function != nullptr && !source->heading ? ECSIMenus_KeysOf(source->function, panel)
                                                                                                                                             : nullptr;
    const char *tooltip = source->tooltip != nullptr ? source->tooltip : why;
    ECSIMenuEntry *entry = ECSIMenus_Add(retEntries, label, keys, source->function);
    entry->heading = source->heading;
    entry->named = source->named && source->entries == nullptr;
    entry->disabled = source->disabled || why != nullptr;
    entry->checked = source->checked;
    entry->tooltip = tooltip != nullptr ? SDL_strdup(tooltip) : nullptr;
    entry->Click = source->Click;
    entry->data = source->data;

    if (entry->label == nullptr || (tooltip != nullptr && entry->tooltip == nullptr) || (source->function != nullptr && entry->function == nullptr))
    {
        return SHUResult_ErrAllocation;
    }

    if (source->count > 0 && source->entries != nullptr)
    {
        SHUResult result = ECSIMenus_CopyEntries(&entry->submenu, source->entries, source->count, panel);

        if (result)
        {
            return result;
        }
    }

    return SHUResult_Ok;
}

/// @brief Copies a plugin's entries into the core's, which it owns.
/// @return SHUResult_Ok, SHUResult_ErrAssertion if an entry has no label and no function, or SHUResult_ErrAllocation.
static SHUResult ECSIMenus_CopyEntries(ECSIMenuEntry **retEntries, const ECSMenuEntry *entries, usz count, ECSPanel panel)
{
    for (usz i = 0; i < count; i++)
    {
        const ECSMenuEntry *source = &entries[i];

        if (source->line)
        {
            ECSIMenuEntry line = {.line = true};
            arrput(*retEntries, line);
            continue;
        }

        SHUResult result = ECSIMenus_CopyEntry(retEntries, source, panel);

        if (result)
        {
            return result;
        }
    }

    return SHUResult_Ok;
}

/// @brief Opens a panel's menu at a place in its OS window, or at the pointer, or near the panel's top left corner, when atPlace is false.
static SHUResult ECSIMenus_OpenForPanel(ECSPanel panel, const ECSMenuEntry *entries, usz count, bool atPlace, f32 placeX, f32 placeY)
{
    ECSILog_Check(panel != nullptr, SHUResult_ErrAssertion);
    ECSILog_Check(entries != nullptr || count == 0, SHUResult_ErrAssertion);

    if (panel->closed || !panel->visible)
    {
        return SHUResult_ErrNotFound;
    }

    ECSIMenuEntry *copied = nullptr;
    SHUResult result = ECSIMenus_CopyEntries(&copied, entries, count, panel);

    if (result)
    {
        ECSIMenus_FreeEntries(&copied);
        (void)(result == SHUResult_ErrAssertion && ECS_Check(nullptr, false, "A menu's entry needs a label or a function."));
        return result;
    }

    // at the pointer when it is over the panel, as after a right click; else near the panel's top left corner, as a menu that keys open
    f32 pointerX = 0.0f;
    f32 pointerY = 0.0f;
    f32 x = panel->x + OPENECS_MENU_OFFSET * ECSIPanels_GetScale();
    f32 y = panel->y + OPENECS_MENU_OFFSET * ECSIPanels_GetScale();

    if (atPlace)
    {
        x = panel->x + placeX;
        y = panel->y + placeY;
    }
    else if (ECSIPointer_GetPlace(&pointerX, &pointerY) && ECSIWindow_PanelAt(pointerX, pointerY, &pointerX, &pointerY) == panel)
    {
        x = pointerX;
        y = pointerY;
    }

    ECSIMenus_Show(copied, panel, x, y);
    MENUS.panel = panel;
    MENUS.panelID = panel->id;
    return SHUResult_Ok;
}

SHUResult ECSPanel_OpenMenu(ECSPanel panel, const ECSMenuEntry *entries, usz count)
{
    ECSILog_CheckMainThread(SHUResult_ErrAssertion);

    return ECSIMenus_OpenForPanel(panel, entries, count, false, 0.0f, 0.0f);
}

SHUResult ECSPanel_OpenMenuAt(ECSPanel panel, const ECSMenuEntry *entries, usz count, f32 x, f32 y)
{
    ECSILog_CheckMainThread(SHUResult_ErrAssertion);

    return ECSIMenus_OpenForPanel(panel, entries, count, true, x, y);
}

bool ECSIMenus_GetItems(ECSPopupItem **retItems, const char ***retPlaces, const char **retSearch, SDL_FRect *retRect, usz *retWindow)
{
    SDL_assert(retItems != nullptr);
    SDL_assert(retPlaces != nullptr);
    SDL_assert(retSearch != nullptr);
    SDL_assert(retRect != nullptr);
    SDL_assert(retWindow != nullptr);

    *retItems = nullptr;
    *retPlaces = nullptr;
    *retSearch = MENUS.search;

    if (arrlenu(MENUS.levels) == 0)
    {
        return false;
    }

    usz deepest = arrlenu(MENUS.levels) - 1;
    const ECSIMenuLevel *level = &MENUS.levels[deepest];
    usz selected = ECSIMenuViews_GetSelected(deepest);
    ECSIMenuViews_GetRect(deepest, retRect, retWindow);

    // a line and the search are no entries; the others show their keys, or the mark of one that is on, and the place of one that a search found
    for (usz i = 0; i < arrlenu(level->entries); i++)
    {
        if (level->entries[i].line || level->entries[i].search)
        {
            continue;
        }

        arrput(*retPlaces, level->entries[i].place);

        ECSPopupItem item = {
            .label = level->rows[i].label,
            .keys = level->entries[i].submenu == nullptr ? level->rows[i].keys : nullptr,
            .enabled = ECSIMenus_IsUsable(deepest, i),
            .chosen = i == selected,
        };
        arrput(*retItems, item);
    }

    return true;
}
