#include "interface/Menus.h"

#include "base/Log.h"
#include "interface/Keys.h"
#include "interface/Layout.h"
#include "interface/Input.h"
#include "interface/Panels.h"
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

/// @brief The setting that names the title bar's menus and their functions.
#define OPENECS_TITLE_MENUS "ecs.titleMenus"

/// @brief The setting that names the title bar's buttons and their functions.
#define OPENECS_TITLE_BUTTONS "ecs.titleButtons"

/// @brief What marks the workspaces' menu in the title bar, after the current workspace's name.
#define OPENECS_DROPDOWN_MARK " \u25BE"

/// @brief Where the title bar's workspaces' menu is among the sources of its items, which are places in settings.
#define OPENECS_WORKSPACES_SOURCE SIZE_MAX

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
    ECSPanel tab;                  // the panel whose tab it shows, or nullptr
    u32 tabID;                     // its id, as a new panel may get the address of one that closed while the menu is open
    struct ECSIMenuEntry *submenu; // stb_ds array of the entries of the submenu it opens, or nullptr
    char *place;                   // an entry that a search found: the labels of the submenus it is in, which it owns, or nullptr
    bool search;                   // the search line of a menu that a search filters, a heading that shows the search
} ECSIMenuEntry;

/// @brief An open menu: the first menu or a submenu. The window shows it and keeps its highlighted entry.
typedef struct ECSIMenuLevel
{
    ECSIMenuEntry *entries; // owned by the first menu's entries
    ECSIMenuRow *rows;      // stb_ds array of what the window shows of each entry
} ECSIMenuLevel;

/// @brief An entry of ecs.titleMenus or ecs.titleButtons, as read from the setting.
typedef struct ECSIMenuSource
{
    const char *function; // the function it runs, registered by a plugin of the tool
    const char *label;    // its own label, or nullptr for the function's
    bool on;              // its setting is true
    bool right;           // a button with side = "right"
    bool field;           // a button with look = "field"
    f32 width;            // a button's width in layout units, or 0 for as wide as its label and keys
} ECSIMenuSource;

static struct
{
    ECSIMenuEntry *entries; // stb_ds array of the panel menu's entries
    char *workspaceLabel;   // the workspaces' menu's label in the title bar
    ECSIMenuLevel *levels;  // stb_ds array of the open menus, the first menu first; while any is open, it gets the pointer and the keys
    ECSPanel panel;         // the panel a plugin's menu is for, which its entries run on, or nullptr for the core's own menus
    u32 panelID;
    SDL_FRect anchor;   // the point the first menu opened at, where it shows again while a search filters it
    bool workspaceMenu; // the first menu is the menu of workspaces, which shows the current one chosen

    // the search typed into the menus (DESIGN 6.8): the first menu shows the entries of every level that match it, in one list
    char *search;         // the text, or nullptr while none is typed
    ECSIMenuEntry *found; // stb_ds array: the search line, then the entries found, which share the menu's texts and own only their places

    // the entry under the pointer, whose tooltip shows once the pointer rested on it
    usz tipLevel;
    usz tipIndex;
    u64 tipSince; // 0 when the pointer is on no entry with a tooltip
    bool tipShown;

    ECSITitleItem *titleItems;  // stb_ds array of the title bar's menus and buttons, made again before each frame
    char **titleKeys;           // stb_ds array of the texts of the fields' keys, freed when the items are made again
    usz *titleSources;          // stb_ds array of where each item is in its setting: a menu in ecs.titleMenus, a button in ecs.titleButtons; or the workspaces' menu
    i64 titleMenu;              // the item whose menu is open, or -1
    ECSIDrawnTitleItem tooltip; // the part of the title bar whose tooltip was made last
    bool tooltipMade;

    struct
    {
        const char *function;
        const char *(*LabelOf)(void);
    } *labels; // stb_ds array of the core functions whose labels change, from ECSIMenus_SetLabelOf
} MENUS = {.titleMenu = -1};

static bool ECSIMenus_IsUsable(usz level, usz index);
static usz ECSIMenus_Step(usz level, usz from, usz step);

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
        ECSIWindow_ShowMenu(level, nullptr, (SDL_FRect){0}, nullptr, 0);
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

/// @brief Gives the text of the keys that run a function: after the prefix, or bound for a panel's type.
/// @return The text, which the caller frees, or nullptr.
static char *ECSIMenus_KeysOf(const char *function, ECSPanel panel)
{
    char *keys = ECSIKeys_PrefixTextOf(function);
    return keys == nullptr && panel != nullptr ? ECSIKeys_BoundTextOf(panel->typeName, function) : keys;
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
        ECSIMenuRowKind kind = entry->search ? ECSIMenuRowKind_Search : entry->line  ? ECSIMenuRowKind_Line
                                                                    : entry->heading ? ECSIMenuRowKind_Heading
                                                                                     : ECSIMenuRowKind_Entry;
        ECSIMenuRow row = {.label = entry->label != nullptr ? entry->label : "", .place = entry->place, .keys = kind == ECSIMenuRowKind_Entry ? keys : nullptr, .kind = kind, .disabled = entry->disabled};
        arrput(level.rows, row);
    }

    arrput(MENUS.levels, level);
    usz shown = arrlenu(MENUS.levels) - 1;
    ECSIWindow_ShowMenu(shown, panel, anchor, level.rows, arrlenu(entries));

    // the first entry that can be chosen is highlighted
    if (arrlenu(entries) > 0 && !ECSIMenus_IsUsable(shown, 0))
    {
        ECSIWindow_SelectMenuItem(shown, ECSIMenus_Step(shown, 0, 1));
    }
}

/// @brief Adds the entries of a panel's type, with the keys its plugin bound to the same functions for the type, under a heading with the plugin's name.
static void ECSIMenus_AddTypeEntries(ECSIMenuEntry **entries, ECSPanel panel)
{
    usz count = 0;
    const char *const *functions = ECSIPanel_GetMenuEntries(panel, &count);

    if (count > 0)
    {
        ECSIMenus_Add(entries, ECSIPlugin_GetName(panel->type->plugin), nullptr, nullptr)->heading = true;
    }

    for (usz i = 0; i < count; i++)
    {
        ECSIMenus_Add(entries, ECSIMenus_LabelOf(functions[i], panel), ECSIKeys_BoundTextOf(panel->typeName, functions[i]), functions[i]);
    }
}

/// @brief Builds a panel's menu: what acts on the panel and its group, the submenus that show a tab and move the panel, then its type's entries.
/// A group of one panel leaves out its tabs and closing the group, which closing the panel does.
/// @return stb_ds array of the entries.
static ECSIMenuEntry *ECSIMenus_BuildPanelMenu(ECSPanel panel)
{
    ECSIMenuEntry *entries = nullptr;
    ECSIMenuEntry *tabs = nullptr;
    ECSIMenuEntry *move = nullptr;
    ECSIMenuEntry *workspaces = nullptr;
    usz count = 0;
    usz shown = 0;
    const ECSPanel *panels = ECSILayout_GetGroup(panel, &count, &shown);

    ECSIMenus_AddFunction(&entries, "ecs.layout.close", nullptr, panel);

    if (count > 1)
    {
        ECSIMenus_AddFunction(&entries, "ecs.layout.closeGroup", nullptr, panel);

        for (usz i = 0; i < count; i++)
        {
            ECSIMenuEntry *entry = ECSIMenus_Add(&tabs, panels[i]->title, nullptr, nullptr);
            entry->checked = i == shown;
            entry->tab = panels[i];
            entry->tabID = panels[i]->id;
        }
    }

    ECSIMenus_AddFunction(&entries, "ecs.panel.restart", nullptr, panel);
    ECSIMenus_AddFunction(&entries, "ecs.panel.reloadPlugin", nullptr, panel);
    ECSIMenus_AddFunction(&entries, "ecs.layout.maximize", nullptr, panel);
    ECSIMenus_AddFunction(&entries, "ecs.layout.popOut", nullptr, panel);
    ECSIMenus_AddFunction(&entries, "ecs.layout.lock", nullptr, panel);
    ECSIMenus_AddFunction(&entries, "ecs.layout.reopen", nullptr, panel);
    ECSIMenus_AddSubmenu(&entries, "Tabs", tabs);

    ECSIMenus_AddFunction(&move, "ecs.layout.moveLeft", "Left", panel);
    ECSIMenus_AddFunction(&move, "ecs.layout.moveRight", "Right", panel);
    ECSIMenus_AddFunction(&move, "ecs.layout.moveUp", "Up", panel);
    ECSIMenus_AddFunction(&move, "ecs.layout.moveDown", "Down", panel);
    ECSIMenus_AddSubmenu(&entries, "Move", move);

    // one entry for each other workspace, by number and name, then a new one; the numbers may have gaps (6.5)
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
    ECSIMenus_AddSubmenu(&entries, "To workspace", workspaces);
    ECSIMenus_AddTypeEntries(&entries, panel);
    return entries;
}

/// @brief Highlights an entry, and closes the submenus of the other entries.
static void ECSIMenus_Select(usz level, usz index)
{
    ECSIMenus_CloseFrom(level + 1);
    ECSIWindow_SelectMenuItem(level, index);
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
        ECSIMenus_OpenLevel(entry->submenu, nullptr, ECSIWindow_MenuItemRect(level, index));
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

    ECSPanel panel = ECSLayout_FindByType(name);

    if (panel != nullptr)
    {
        ECSLayout_Focus(panel);
        return;
    }

    if (ECSLayout_Open(type->plugin, &panel, name, nullptr, nullptr, ECSZone_Default))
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
    ECSPanel panel = ECSIMenus_GetPanel();
    bool plugins = MENUS.panel != nullptr;
    ECSIMenus_CloseFrom(0);

    if (tab != nullptr)
    {
        ECSLayout_Focus(tab);
    }

    // a plugin's entry runs only while its panel is shown
    if (function != nullptr && (!plugins || panel != nullptr))
    {
        ECSIServices_CallBound(function, plugins ? panel : ECSILayout_GetFocus());
    }

    if (Click != nullptr && panel != nullptr)
    {
        ECSIMenus_Click(panel, Click, data);
    }

    if (panelType != nullptr)
    {
        ECSIMenus_ShowPanelType(panelType);
    }

    SDL_free(function);
    SDL_free(panelType);
}

/// @brief Closes the open menus, and shows a menu at a point with its first entry highlighted. The menu's entries are taken over.
/// @param panel The panel whose OS window shows the menu and has the point, or nullptr for the OS window of the event that opens it.
static void ECSIMenus_Show(ECSIMenuEntry *entries, ECSPanel panel, f32 x, f32 y)
{
    ECSIMenus_CloseFrom(0);
    ECSITooltips_Hide();
    MENUS.entries = entries;
    MENUS.anchor = (SDL_FRect){x, y, 0.0f, 0.0f};
    ECSIMenus_OpenLevel(entries, panel, MENUS.anchor);
}

/// @brief Reads an entry of ecs.titleMenus or ecs.titleButtons: a function's name, or a table with the function's name first, and its label and setting.
/// @return false if the entry names no function that a plugin of the tool registered.
static bool ECSIMenus_ReadSource(const ECSValue *entry, ECSIMenuSource *retSource)
{
    const char *setting = ECSValue_GetString(ECSValue_GetTableField(entry, "setting"), nullptr);
    retSource->function = ECSValue_GetString(entry, nullptr);
    retSource->function = retSource->function != nullptr ? retSource->function : ECSValue_GetString(ECSValue_GetListItem(entry, 0), nullptr);
    retSource->label = ECSValue_GetString(ECSValue_GetTableField(entry, "label"), nullptr);
    retSource->on = setting != nullptr && ECSValue_GetBool(ECSSetting_Get(setting), false);
    const char *side = ECSValue_GetString(ECSValue_GetTableField(entry, "side"), nullptr);
    const char *look = ECSValue_GetString(ECSValue_GetTableField(entry, "look"), nullptr);
    retSource->right = side != nullptr && SDL_strcmp(side, "right") == 0;
    retSource->field = look != nullptr && SDL_strcmp(look, "field") == 0;
    retSource->width = (f32)SDL_max(ECSValue_GetNumber(ECSValue_GetTableField(entry, "width"), 0.0), 0.0);
    return retSource->function != nullptr && ECSIServices_GetDescription(retSource->function) != nullptr;
}

/// @brief Builds the entries of a menu of ecs.titleMenus: the functions it names, those that cannot be used now dimmed, an entry that is on marked.
/// @return stb_ds array of the entries.
/// @brief Says whether a menu of ecs.titleMenus lists the panel types, with panels = true.
static bool ECSIMenus_ListsPanels(const ECSValue *menu)
{
    return ECSValue_GetBool(ECSValue_GetTableField(menu, "panels"), false);
}

static ECSIMenuEntry *ECSIMenus_BuildTitleMenu(const ECSValue *menu, ECSPanel focus)
{
    ECSIMenuEntry *entries = nullptr;

    for (usz i = 0; i < ECSValue_GetListCount(menu); i++)
    {
        ECSIMenuSource source = {0};

        if (ECSIMenus_ReadSource(ECSValue_GetListItem(menu, i), &source))
        {
            ECSIMenus_AddFunction(&entries, source.function, source.label, focus)->checked = source.on;
        }
    }

    // a menu with panels = true lists every panel type after its functions, in a submenu for each plugin of several (DESIGN 6.8)
    if (ECSIMenus_ListsPanels(menu))
    {
        usz count = 0;
        ECSIPanelType **types = ECSIPanels_ListTypes(&count);

        for (usz i = 0; i < count;)
        {
            ECSPlugin plugin = types[i]->plugin;
            ECSIMenuEntry *submenu = nullptr;

            for (; i < count && types[i]->plugin == plugin; i++)
            {
                ECSIMenus_Add(&submenu, types[i]->desc.title, nullptr, nullptr)->panelType = SDL_strdup(types[i]->desc.name);
            }

            // a plugin of one panel type gives its entry alone, as Panel > console rather than Panel > console > Console
            if (arrlenu(submenu) == 1)
            {
                arrput(entries, submenu[0]);
                arrfree(submenu);
            }
            else
            {
                ECSIMenus_AddSubmenu(&entries, ECSIPlugin_GetName(plugin), submenu);
            }
        }

        SDL_free(types);
    }

    return entries;
}

/// @brief Opens a menu of the title bar below its part: a menu of ecs.titleMenus, or the workspaces.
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
    ECSIMenuEntry *entries = source == OPENECS_WORKSPACES_SOURCE ? ECSIMenus_BuildWorkspaceMenu() : ECSIMenus_BuildTitleMenu(ECSValue_GetListItem(ECSSetting_Get(OPENECS_TITLE_MENUS), source), focus);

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

    // no tooltip covers an open menu
    if (arrlenu(MENUS.levels) > 0 || !ECSIWindow_GetDueTooltip(&item))
    {
        MENUS.tooltipMade = false;
        return;
    }

    if (MENUS.tooltipMade && item.kind == MENUS.tooltip.kind && item.index == MENUS.tooltip.index)
    {
        return;
    }

    MENUS.tooltip = item;
    MENUS.tooltipMade = true;
    ECSIMenuSource source = {0};
    const char *function = nullptr;

    if (item.kind == ECSITitleKind_Workspace)
    {
        function = "ecs.workspace.menu";
    }
    else if (item.kind == ECSITitleKind_Button && ECSIMenus_ReadSource(ECSValue_GetListItem(ECSSetting_Get(OPENECS_TITLE_BUTTONS), MENUS.titleSources[item.index]), &source))
    {
        function = source.function;
    }

    if (function == nullptr || ECSIServices_GetDescription(function) == nullptr)
    {
        ECSIWindow_SetTooltip(nullptr, nullptr);
        return;
    }

    // the keys after the prefix, or the key bound for the focused panel's type
    ECSPanel focus = ECSILayout_GetFocus();
    char *keys = ECSIMenus_KeysOf(function, focus);
    ECSIWindow_SetTooltip(ECSIMenus_LabelOf(function, focus), keys);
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

    if (focus != nullptr && ECSIPanel_Restart(focus))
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
        if (MENUS.titleItems[i].kind == ECSITitleKind_Menu)
        {
            usz source = MENUS.titleSources[i];
            ECSIMenuEntry *submenu = ECSIMenus_BuildTitleMenu(ECSValue_GetListItem(ECSSetting_Get(OPENECS_TITLE_MENUS), source), focus);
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
    const ECSIDrawnTitleItem *drawn = ECSIWindow_GetDrawnTitle(ECSILayout_GetFocus(), &count);
    i64 *menus = nullptr;
    usz wanted = 0;

    for (usz i = 0; i < arrlenu(MENUS.titleItems); i++)
    {
        wanted += MENUS.titleItems[i].kind == ECSITitleKind_Menu ? 1 : 0;
    }

    for (usz i = 0; i < count; i++)
    {
        if (drawn[i].kind == ECSITitleKind_Menu)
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

/// @brief Defines the core's two functions for a workspace number: switching to the workspace, and moving the focused panel to it.
#define ECSIMenus_WorkspaceFunctions(number)            \
    static void ECSIMenus_Workspace##number(void)       \
    {                                                   \
        ECSWorkspace_Switch(number);                    \
    }                                                   \
                                                        \
    static void ECSIMenus_MoveToWorkspace##number(void) \
    {                                                   \
        ECSILayout_MoveToWorkspace(number);             \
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

/// @brief The entries of the core function table for a workspace number.
#define ECSIMenus_WorkspaceEntries(number)                                                               \
    {"ecs.workspace.switch" #number, ECSIMenus_Workspace##number, "Workspace " #number},                 \
    {                                                                                                    \
        "ecs.layout.moveToWorkspace" #number, ECSIMenus_MoveToWorkspace##number, "To workspace " #number \
    }

/// @brief The core's bindable functions, in the order lists show them (DESIGN 7.5): name, function and description. A function that its own
/// module registers, such as the session's, has no function or description here, only its place in the order.
static const struct
{
    const char *name;
    ECSFunction Function;
    const char *description;
} OPENECS_CORE_FUNCTIONS[] = {
    {"ecs.layout.focusLeft", ECSIMenus_FocusLeft, "Focus left"},
    {"ecs.layout.focusRight", ECSIMenus_FocusRight, "Focus right"},
    {"ecs.layout.focusUp", ECSIMenus_FocusUp, "Focus up"},
    {"ecs.layout.focusDown", ECSIMenus_FocusDown, "Focus down"},
    {"ecs.layout.moveLeft", ECSIMenus_MoveLeft, "Move left"},
    {"ecs.layout.moveRight", ECSIMenus_MoveRight, "Move right"},
    {"ecs.layout.moveUp", ECSIMenus_MoveUp, "Move up"},
    {"ecs.layout.moveDown", ECSIMenus_MoveDown, "Move down"},
    {"ecs.layout.nextTab", ECSIMenus_NextTab, "Next tab"},
    {"ecs.layout.maximize", ECSILayout_ToggleMaximize, "Maximize"},
    {"ecs.layout.popOut", ECSILayout_PopOut, "Pop out"},
    {"ecs.layout.close", ECSIMenus_Close, "Close"},
    {"ecs.layout.closeGroup", ECSIMenus_CloseGroup, "Close group"},
    {"ecs.layout.lock", ECSILayout_ToggleLock, "Lock"},
    {"ecs.layout.reopen", ECSILayout_Reopen, "Reopen closed"},
    {"ecs.panel.restart", ECSIMenus_Restart, "Restart"},
    {"ecs.panel.reloadPlugin", ECSIMenus_ReloadPlugin, "Reload plugin"},
    {"ecs.layout.reset", nullptr, nullptr},
    {"ecs.app.quit", nullptr, nullptr},
    {"ecs.app.toggleLauncher", nullptr, nullptr},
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
    {"ecs.layout.moveToNewWorkspace", ECSILayout_MoveToNewWorkspace, "To a new workspace"},
    {"ecs.workspace.menu", ECSIMenus_ShowWorkspaces, "Workspaces"},
    {"ecs.app.menu", ECSIMenus_ShowTool, "Menus"},
};

#pragma endregion Core Functions

#pragma endregion Source Only

SHUResult ECSIMenus_Initialize(void)
{
    const ECSSettingDesc settings[] = {
        {.name = OPENECS_TITLE_MENUS, .type = ECSSettingType_List, .description = "The menus of the title bar, such as { label = \"File\", \"ecs.session.open\" }: each entry is a function's name, or { \"name\", label = \"Label\", setting = \"bool setting that marks it on\" }"},
        {.name = OPENECS_TITLE_BUTTONS, .type = ECSSettingType_List, .description = "The tool's buttons in the title bar, after the menus: each is a function's name, or { \"name\", label = \"Label\", setting = \"bool setting that shows it on\", side = \"right\", look = \"field\", width = 260 }; width, in layout units, makes a button wider than its label and keys"},
    };

    for (usz i = 0; i < SDL_arraysize(settings); i++)
    {
        SHU_ReturnResult(ECSISettings_DeclareCore(&settings[i]));
    }

    for (usz i = 0; i < SDL_arraysize(OPENECS_CORE_FUNCTIONS); i++)
    {
        if (OPENECS_CORE_FUNCTIONS[i].Function == nullptr)
        {
            continue;
        }

        SHU_ReturnResult(ECSIServices_RegisterCore(OPENECS_CORE_FUNCTIONS[i].name, OPENECS_CORE_FUNCTIONS[i].Function, "void()", OPENECS_CORE_FUNCTIONS[i].description));
    }

    return SHUResult_Ok;
}

void ECSIMenus_Terminate(void)
{
    ECSIMenus_CloseFrom(0);
    arrfree(MENUS.titleItems);
    arrfree(MENUS.titleSources);
    SDL_free(MENUS.workspaceLabel);

    for (usz i = 0; i < arrlenu(MENUS.titleKeys); i++)
    {
        SDL_free(MENUS.titleKeys[i]);
    }

    arrfree(MENUS.titleKeys);

    arrfree(MENUS.labels);
    SDL_zero(MENUS);
    MENUS.titleMenu = -1;
}

/// @brief Adds a menu of the title bar, which is on while it is open.
/// @param source Its place in its setting, or OPENECS_WORKSPACES_SOURCE.
static void ECSIMenus_PutTitleItem(const char *label, ECSITitleKind kind, usz source)
{
    // arrput grows the list before it reads the item, so the item's place is read first
    ECSITitleItem item = {.label = label, .kind = kind, .on = MENUS.titleMenu == (i64)arrlenu(MENUS.titleItems), .enabled = true};
    arrput(MENUS.titleItems, item);
    arrput(MENUS.titleSources, source);
}

/// @brief Adds the tool's buttons of the title bar, from the setting ecs.titleButtons.
static void ECSIMenus_PutTitleButtons(const ECSValue *buttons, ECSPanel focus)
{
    // a button stays where it is while its function cannot be used, dimmed
    for (usz i = 0; i < ECSValue_GetListCount(buttons); i++)
    {
        ECSIMenuSource source = {0};

        if (ECSIMenus_ReadSource(ECSValue_GetListItem(buttons, i), &source))
        {
            const char *label = source.label != nullptr ? source.label : ECSIMenus_LabelOf(source.function, focus);
            // a field shows the keys that run its function, as its tooltip names them: after the prefix, or bound for the focused panel's type
            char *keys = source.field ? ECSIMenus_KeysOf(source.function, focus) : nullptr;

            if (keys != nullptr)
            {
                arrput(MENUS.titleKeys, keys);
            }

            arrput(MENUS.titleItems, ((ECSITitleItem){.label = label, .kind = ECSITitleKind_Button, .on = source.on, .enabled = ECSIMenus_Offers(source.function, focus), .right = source.right, .field = source.field, .keys = keys, .width = source.width}));
            arrput(MENUS.titleSources, i);
        }
    }
}

void ECSIMenus_UpdateTitleBar(void)
{
    arrsetlen(MENUS.titleItems, 0);
    arrsetlen(MENUS.titleSources, 0);
    ECSPanel focus = ECSILayout_GetFocus();

    for (usz i = 0; i < arrlenu(MENUS.titleKeys); i++)
    {
        SDL_free(MENUS.titleKeys[i]);
    }

    arrsetlen(MENUS.titleKeys, 0);
    const ECSValue *menus = ECSSetting_Get(OPENECS_TITLE_MENUS);
    const ECSValue *buttons = ECSSetting_Get(OPENECS_TITLE_BUTTONS);

    // a menu shows when it names a function that a plugin of the tool registered, or lists the panel types; what cannot be used now is dimmed in it
    for (usz i = 0; i < ECSValue_GetListCount(menus); i++)
    {
        const ECSValue *menu = ECSValue_GetListItem(menus, i);
        const char *label = ECSValue_GetString(ECSValue_GetTableField(menu, "label"), nullptr);
        bool offered = label != nullptr && ECSIMenus_ListsPanels(menu);

        for (usz j = 0; label != nullptr && !offered && j < ECSValue_GetListCount(menu); j++)
        {
            ECSIMenuSource source = {0};
            offered = ECSIMenus_ReadSource(ECSValue_GetListItem(menu, j), &source);
        }

        if (offered)
        {
            ECSIMenus_PutTitleItem(label, ECSITitleKind_Menu, i);
        }
    }

    ECSIMenus_PutTitleButtons(buttons, focus);

    // the workspaces' menu shows the current one's name, when there are two or more
    if (ECSWorkspace_GetCount() >= 2)
    {
        const char *name = ECSWorkspace_GetName(ECSWorkspace_GetCurrent());
        SDL_free(MENUS.workspaceLabel);

        if (SDL_asprintf(&MENUS.workspaceLabel, "%s" OPENECS_DROPDOWN_MARK, name != nullptr && name[0] != '\0' ? name : "?") < 0)
        {
            MENUS.workspaceLabel = nullptr;
        }

        ECSIMenus_PutTitleItem(MENUS.workspaceLabel != nullptr ? MENUS.workspaceLabel : "?", ECSITitleKind_Workspace, OPENECS_WORKSPACES_SOURCE);
    }

    ECSIWindow_SetTitleItems(MENUS.titleItems, arrlenu(MENUS.titleItems));
    ECSIMenus_MakeTooltip();
}

bool ECSIMenus_PressTitle(f32 x, f32 y)
{
    ECSIDrawnTitleItem item = {0};

    if (!ECSIWindow_TitleItemAt(x, y, &item))
    {
        return false;
    }

    // the items are made again before each frame, so a part drawn in the last frame may be gone
    if (item.index >= arrlenu(MENUS.titleItems))
    {
        return true;
    }

    ECSIMenuSource source = {0};

    switch (item.kind)
    {
    case ECSITitleKind_Menu:
    case ECSITitleKind_Workspace:
        ECSIMenus_OpenTitleMenu(item.index, item.rect);
        break;
    case ECSITitleKind_Button:
        if (ECSIMenus_ReadSource(ECSValue_GetListItem(ECSSetting_Get(OPENECS_TITLE_BUTTONS), MENUS.titleSources[item.index]), &source) && ECSIMenus_Offers(source.function, ECSILayout_GetFocus()))
        {
            ECSIServices_CallBound(source.function, ECSILayout_GetFocus());
        }
        break;
    default:
        break;
    }

    return true;
}

void ECSIMenus_RemovePlugin(ECSPlugin plugin)
{
    // the plugin's menu runs its code, so it closes with it
    if (MENUS.panel != nullptr && ECSIMenus_GetPanel() != nullptr && MENUS.panel->type != nullptr && MENUS.panel->type->plugin == plugin)
    {
        ECSIMenus_CloseFrom(0);
    }
}

bool ECSPanel_FindTitleButton(ECSPanel panel, const char *function, f32 *retX, f32 *retY, f32 *retWidth, f32 *retHeight)
{
    ECSILog_Check(panel != nullptr && function != nullptr && retX != nullptr && retY != nullptr && retWidth != nullptr && retHeight != nullptr, false);

    ECSPanelPlace place = {0};
    ECSPanel_GetPlace(panel, &place);
    usz count = 0;
    const ECSIDrawnTitleItem *drawn = ECSIWindow_GetDrawnTitle(panel, &count);

    // the panel's OS window drew the title bar in its last frame, which a hidden panel has none of
    for (usz i = 0; place.windowWidth > 0.0f && i < count; i++)
    {
        ECSIMenuSource source = {0};

        if (drawn[i].kind == ECSITitleKind_Button && drawn[i].index < arrlenu(MENUS.titleSources) &&
            ECSIMenus_ReadSource(ECSValue_GetListItem(ECSSetting_Get(OPENECS_TITLE_BUTTONS), MENUS.titleSources[drawn[i].index]), &source) && SDL_strcmp(source.function, function) == 0)
        {
            *retX = drawn[i].rect.x - place.x;
            *retY = drawn[i].rect.y - place.y;
            *retWidth = drawn[i].rect.w;
            *retHeight = drawn[i].rect.h;
            return true;
        }
    }

    return false;
}

const char *ECSIMenus_WhyNot(const char *function, ECSPanel panel)
{
    SDL_assert(function != nullptr);

    bool acts = SDL_strcmp(function, "ecs.panel.restart") == 0 || SDL_strcmp(function, "ecs.panel.reloadPlugin") == 0 || SDL_strcmp(function, "ecs.layout.popOut") == 0 ||
                SDL_strcmp(function, "ecs.layout.close") == 0 || SDL_strcmp(function, "ecs.layout.closeGroup") == 0 || SDL_strncmp(function, "ecs.layout.move", SDL_strlen("ecs.layout.move")) == 0;

    if (acts && panel == nullptr)
    {
        return "No panel has the focus.";
    }

    if (SDL_strcmp(function, "ecs.panel.restart") == 0)
    {
        return ECSIPanel_CanRestart(panel) ? nullptr : "Only a panel that failed restarts.";
    }

    if (SDL_strcmp(function, "ecs.layout.reopen") == 0)
    {
        return ECSILayout_CanReopen() ? nullptr : "No panel was closed.";
    }

    // the panel's menu offers a reload while plugins reload, as a plugin's author works then
    if (SDL_strcmp(function, "ecs.panel.reloadPlugin") == 0)
    {
        return ECSValue_GetBool(ECSSetting_Get("ecs.reloadPlugins"), false) ? nullptr : "Plugins reload only while the setting ecs.reloadPlugins is on.";
    }

    // the functions that move or close panels; the user cannot do that to a locked group
    if (acts && ECSILayout_IsLocked(panel))
    {
        return "The group is locked.";
    }

    // a panel alone in its OS window stays
    if (SDL_strcmp(function, "ecs.layout.popOut") == 0)
    {
        return ECSILayout_CanPopOut(panel) ? nullptr : "The panel is alone in its window.";
    }

    // a tool has as many workspaces as their functions
    if (SDL_strcmp(function, "ecs.layout.moveToNewWorkspace") == 0 && ECSWorkspace_GetCount() >= OPENECS_WORKSPACE_LIMIT)
    {
        return "The tool has as many workspaces as it can.";
    }

    // a plugin's function that is gone, as when its plugin stopped
    return ECSIServices_GetDescription(function) != nullptr ? nullptr : "Its plugin is not running.";
}

bool ECSIMenus_Offers(const char *function, ECSPanel panel)
{
    return ECSIMenus_WhyNot(function, panel) == nullptr;
}

const char *ECSIMenus_LabelOf(const char *function, ECSPanel panel)
{
    if (SDL_strcmp(function, "ecs.layout.maximize") == 0)
    {
        return ECSILayout_IsMaximized(panel) ? "Restore" : "Maximize";
    }

    if (SDL_strcmp(function, "ecs.layout.lock") == 0)
    {
        return ECSILayout_IsLocked(panel) ? "Unlock" : "Lock";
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

    usz position = 0;

    while (position < SDL_arraysize(OPENECS_CORE_FUNCTIONS) && SDL_strcmp(OPENECS_CORE_FUNCTIONS[position].name, function) != 0)
    {
        position++;
    }

    return position;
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

    if (MENUS.titleMenu >= 0 && ECSIWindow_TitleItemAt(x, y, &item) && (item.kind == ECSITitleKind_Menu || item.kind == ECSITitleKind_Workspace) &&
        (i64)item.index != MENUS.titleMenu && item.index < arrlenu(MENUS.titleItems))
    {
        ECSIMenus_OpenTitleMenu(item.index, item.rect);
        return;
    }

    usz level = 0;
    usz index = 0;
    bool over = ECSIWindow_MenuItemAt(x, y, &level, &index);

    // a dimmed entry is not highlighted, but its tooltip shows, which may say why it is dimmed
    if (over && ECSIMenus_IsUsable(level, index))
    {
        bool hasSubmenu = MENUS.levels[level].entries[index].submenu != nullptr;

        if (ECSIWindow_GetSelectedMenuItem(level) != index || arrlenu(MENUS.levels) != level + (hasSubmenu ? 2 : 1))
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

/// @brief Adds the entries of a menu and its submenus that match the search to the entries found, each with the submenus it is in. Headings, lines
/// and the entries that open submenus are not found.
/// @param place The labels of the submenus the menu is in, or nullptr for the first menu.
/// @param starts true for the entries whose labels start with the search, false for those that hold it elsewhere.
/// @return SHUResult_Ok, or SHUResult_ErrAllocation.
static SHUResult ECSIMenus_Find(const ECSIMenuEntry *entries, const char *place, bool starts)
{
    usz length = SDL_strlen(MENUS.search);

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

            SHUResult result = ECSIMenus_Find(entry->submenu, inner, starts);
            SDL_free(inner);
            SHU_ReturnResult(result);
            continue;
        }

        // case does not matter, by SDL's folding of UTF-8
        bool prefix = SDL_strncasecmp(entry->label, MENUS.search, length) == 0;

        if (starts ? prefix : !prefix && SDL_strcasestr(entry->label, MENUS.search) != nullptr)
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
    ECSPanel panel = ECSIWindow_MenuPanel();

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

    // those whose labels start with the search come first, then those that hold it, each in the menu's order
    ECSIMenuEntry line = {.label = MENUS.search, .heading = true, .search = true};
    arrput(MENUS.found, line);

    if (ECSIMenus_Find(MENUS.entries, nullptr, true) || ECSIMenus_Find(MENUS.entries, nullptr, false))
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
    usz selected = ECSIWindow_GetSelectedMenuItem(deepest);
    usz level = 0;
    usz index = 0;

    switch (event->type)
    {
    case SDL_EVENT_MOUSE_MOTION:
        ECSIMenus_Point(event->motion.x, event->motion.y);
        return true;

    case SDL_EVENT_MOUSE_BUTTON_DOWN:
        // a press outside the menus only closes them
        if (ECSIWindow_MenuItemAt(event->button.x, event->button.y, &level, &index))
        {
            if (event->button.button == SDL_BUTTON_LEFT)
            {
                ECSIMenus_Run(level, index);
            }
        }
        else if (!ECSIWindow_MenuContains(event->button.x, event->button.y))
        {
            ECSIMenus_CloseFrom(0);
        }

        return true;

    case SDL_EVENT_MOUSE_WHEEL:
        // the wheel scrolls the menu under the pointer, when it is longer than its window
        if (ECSIWindow_MenuItemAt(event->wheel.mouse_x, event->wheel.mouse_y, &level, &index))
        {
            ECSIMenus_ForgetTip();
            ECSIMenus_CloseFrom(level + 1);
            ECSIWindow_ScrollMenu(level, event->wheel.y > 0.0f ? -3 : event->wheel.y < 0.0f ? 3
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
        SDL_FRect rect = ECSIWindow_MenuItemRect(MENUS.tipLevel, MENUS.tipIndex);
        ECSPanel panel = ECSIWindow_MenuPanel();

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

    u64 due = MENUS.tipSince + OPENECS_MENU_TOOLTIP_DELAY;
    u64 now = SDL_GetTicksNS();
    return now >= due ? 0 : (i32)((due - now + SDL_NS_PER_MS - 1) / SDL_NS_PER_MS);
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
    char *keys = source->keys != nullptr ? SDL_strdup(source->keys) : source->function != nullptr && !source->heading ? ECSIMenus_KeysOf(source->function, panel)
                                                                                                                      : nullptr;
    const char *tooltip = source->tooltip != nullptr ? source->tooltip : why;
    ECSIMenuEntry *entry = ECSIMenus_Add(retEntries, label, keys, source->function);
    entry->heading = source->heading;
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
    else if (ECSIInput_GetPointer(&pointerX, &pointerY) && ECSIWindow_PanelAt(pointerX, pointerY, &pointerX, &pointerY) == panel)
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
    return ECSIMenus_OpenForPanel(panel, entries, count, false, 0.0f, 0.0f);
}

SHUResult ECSPanel_OpenMenuAt(ECSPanel panel, const ECSMenuEntry *entries, usz count, f32 x, f32 y)
{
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
    usz selected = ECSIWindow_GetSelectedMenuItem(deepest);
    ECSIWindow_MenuRect(deepest, retRect, retWindow);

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
