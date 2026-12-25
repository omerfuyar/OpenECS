#include "app/Session.h"

#include "base/Log.h"
#include "base/Lua.h"
#include "base/Paths.h"
#include "base/Values.h"
#include "interface/Input.h"
#include "interface/Keys.h"
#include "interface/Layout.h"
#include "interface/Menus.h"
#include "interface/Panels.h"
#include "runtime/Services.h"
#include "runtime/Settings.h"

#include "SDL3/SDL.h"
#include "stb/stbSDL3.h"

#pragma region Source Only

/// @brief Version of the preset and session format that this core writes. A new one goes into the presets of std/ and examples/ too (DESIGN 13.2).
#define OPENECS_SESSION_FORMAT 5

/// @brief Longest path to a part of a file that a problem report names.
#define OPENECS_SESSION_PATH_SIZE 256

/// @brief Size of a pop-out window whose session gives none, in layout units.
#define OPENECS_SESSION_POP_OUT_SIZE 400.0f

/// @brief A tool's last session, in the tool's folder of OpenECS's folder (DESIGN 16).
#define OPENECS_LAST_SESSION_FILE "session.lua"

/// @brief What the fields of a preset or a session must be; a session is a preset that OpenECS wrote, with the state it was saved in.
static const ECSIFieldRule OPENECS_PRESET_RULES[] = {
    {"format", ECSIFieldType_Integer, true},
    {"name", ECSIFieldType_String, true},
    {"version", ECSIFieldType_String, true},
    {"app", ECSIFieldType_Table, true},
    {"depends", ECSIFieldType_Table, true},
    {"pluginsDir", ECSIFieldType_String, false},
    {"open", ECSIFieldType_String, false},
    {"settings", ECSIFieldType_Table, false},
    {"themes", ECSIFieldType_Table, false},
    {"keys", ECSIFieldType_Table, false},
    {"menus", ECSIFieldType_Table, false},
    {"listed", ECSIFieldType_Bool, false},
    {"hint", ECSIFieldType_String, false},
    {"workspaces", ECSIFieldType_Table, true},
    {"currentWorkspace", ECSIFieldType_Integer, false},
    {"pluginState", ECSIFieldType_Table, false},
    {"enabled", ECSIFieldType_Table, false},
    {"disabled", ECSIFieldType_Table, false},
    {"preset", ECSIFieldType_String, false},
    {"presetPanels", ECSIFieldType_Table, false},
};

/// @brief The fields that a session keeps when its preset gives the others again: what the user made, and the name of the preset (DESIGN 13.5).
static const char *const OPENECS_SESSION_USER_FIELDS[] = {"workspaces", "currentWorkspace", "pluginState", "enabled", "disabled", "preset"};

/// @brief What the fields of a preset's app table must be.
static const ECSIFieldRule OPENECS_APP_RULES[] = {
    {"id", ECSIFieldType_String, true},
    {"name", ECSIFieldType_String, true},
    {"icon", ECSIFieldType_String, false},
    {"categories", ECSIFieldType_Table, false},
    {"mimeTypes", ECSIFieldType_Table, false},
};

/// @brief What the fields of a workspace must be.
static const ECSIFieldRule OPENECS_WORKSPACE_RULES[] = {
    {"name", ECSIFieldType_String, true},
    {"number", ECSIFieldType_Integer, false},
    {"windows", ECSIFieldType_Table, true},
    {"keys", ECSIFieldType_Table, false},
    {"focus", ECSIFieldType_Integer, false},
};

/// @brief What the fields of a layout node must be: a split has "split" and its children as list items, a group has "panels".
static const ECSIFieldRule OPENECS_NODE_RULES[] = {
    {"split", ECSIFieldType_String, false},
    {"panels", ECSIFieldType_Table, false},
    {"size", ECSIFieldType_Number, false},
    {"share", ECSIFieldType_Number, false},
    {"shown", ECSIFieldType_Integer, false},
    {"locked", ECSIFieldType_Bool, false},
    {"maximized", ECSIFieldType_Bool, false},
    {"width", ECSIFieldType_Number, false},
    {"height", ECSIFieldType_Number, false},
};

/// @brief What the fields of a panel must be.
static const ECSIFieldRule OPENECS_PANEL_RULES[] = {
    {"type", ECSIFieldType_String, true},
    {"state", ECSIFieldType_Any, false},
    {"stateVersion", ECSIFieldType_Integer, false},
    {"id", ECSIFieldType_Integer, false},
};

static struct
{
    const ECSIPresetInfo *info; // the preset or session in use, which saved sessions are written from
    char *presets;              // the user's presets, or nullptr
    char *tools;                // the folder of the tools' folders, which hold their last sessions, or nullptr
    char *origin;               // the preset, or the session the command line named, that ecs.layout.reset builds the layout from
    char *preset;               // how a saved session names its preset, or nullptr when the session does not know it
    bool canOpen;               // false during a test
    char *next;                 // the session or preset that OpenECS starts again from once it stops, or nullptr
    bool nextIsPreset;          // true when next is a preset
} SESSION = {0};

/// @brief A file of the list of presets, before it is read.
typedef struct ECSISessionFile
{
    char *name; // without .lua, or the whole path of a preset that no name finds
    char *path;
} ECSISessionFile;

/// @brief State while the tools' folders are searched for the presets that their last sessions name.
typedef struct ECSISessionSearch
{
    ECSISessionFile **files;
    SHUResult result;
} ECSISessionSearch;

/// @brief State while the workspaces of a file are built.
typedef struct ECSISessionReader
{
    const char *file;
    char path[OPENECS_SESSION_PATH_SIZE]; // the part being read, such as "workspaces[1].windows[1]"
    i64 focusID;                          // of the workspace being read
    ECSPanel focus;
    ECSINode *maximized;
    bool valid; // while the file is checked: no problem is found yet
} ECSISessionReader;

/// @brief Reports a problem at the part of the file being read.
static OPENECS_PRINTF(2, 3) void ECSISession_Report(const ECSISessionReader *reader, const char *format, ...)
{
    char *message = nullptr;
    va_list arguments;
    va_start(arguments, format);
    int length = SDL_vasprintf(&message, format, arguments);
    va_end(arguments);

    if (length >= 0)
    {
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "'%s', at %s: %s.", reader->file, reader->path[0] != '\0' ? reader->path : "the top", message);
        SDL_free(message);
    }
}

/// @brief Adds a field name or a list position to the path, and returns the old length to restore it.
static usz ECSISession_Enter(ECSISessionReader *reader, const char *field, usz index)
{
    usz length = SDL_strlen(reader->path);
    usz room = sizeof(reader->path) - length;

    if (field != nullptr)
    {
        SDL_snprintf(reader->path + length, room, length == 0 ? "%s" : ".%s", field);
    }
    else
    {
        SDL_snprintf(reader->path + length, room, "[%zu]", index + 1);
    }

    return length;
}

static void ECSISession_Leave(ECSISessionReader *reader, usz length)
{
    reader->path[length] = '\0';
}

/// @brief Checks a table's named fields against rules, and reports the first problem at the part being read.
static bool ECSISession_CheckFields(ECSISessionReader *reader, const ECSValue *table, const ECSIFieldRule *rules, usz count)
{
    char *problem = nullptr;

    if (ECSIValue_CheckFields(table, rules, count, &problem))
    {
        return true;
    }

    ECSISession_Report(reader, "%s", problem != nullptr ? problem : "out of memory");
    SDL_free(problem);
    return false;
}

/// @brief Checks that a field, if it is there, is a list of texts that a desktop entry can hold: no ';' and no line breaks (DESIGN 13.9).
static bool ECSISession_CheckTexts(ECSISessionReader *reader, const ECSValue *table, const char *name)
{
    const ECSValue *list = ECSValue_GetTableField(table, name);

    for (usz i = 0; i < ECSValue_GetListCount(list); i++)
    {
        const char *text = ECSValue_GetString(ECSValue_GetListItem(list, i), nullptr);

        if (text == nullptr || text[0] == '\0' || SDL_strpbrk(text, ";\r\n") != nullptr)
        {
            ECSISession_Report(reader, "'%s' must be a list of texts without ';', such as { \"Graphics\" }", name);
            return false;
        }
    }

    return true;
}

/// @brief Checks that a field, if it is there, is a list of plugins' names, such as { "notes" }.
static bool ECSISession_CheckNames(ECSISessionReader *reader, const ECSValue *table, const char *name)
{
    const ECSValue *list = ECSValue_GetTableField(table, name);

    for (usz i = 0; i < ECSValue_GetListCount(list); i++)
    {
        const char *text = ECSValue_GetString(ECSValue_GetListItem(list, i), nullptr);

        if (text == nullptr || text[0] == '\0')
        {
            ECSISession_Report(reader, "'%s' must be a list of plugins' names, such as { \"notes\" }", name);
            return false;
        }
    }

    return true;
}

/// @brief Checks the number fields of a node that must not be negative.
static bool ECSISession_CheckSizes(ECSISessionReader *reader, const ECSValue *node)
{
    const char *const names[] = {"size", "share", "width", "height"};

    for (usz i = 0; i < SDL_arraysize(names); i++)
    {
        if (ECSValue_GetNumber(ECSValue_GetTableField(node, names[i]), 0.0) < 0.0)
        {
            ECSISession_Report(reader, "'%s' must not be negative", names[i]);
            return false;
        }
    }

    return true;
}

/// @brief Checks a layout node: a split with "split" and at least one part as list items, or a group with a list of panels.
static bool ECSISession_CheckNode(ECSISessionReader *reader, const ECSValue *node)
{
    if (!ECSISession_CheckFields(reader, node, OPENECS_NODE_RULES, SDL_arraysize(OPENECS_NODE_RULES)) || !ECSISession_CheckSizes(reader, node))
    {
        return false;
    }

    const char *split = ECSValue_GetString(ECSValue_GetTableField(node, "split"), nullptr);
    const ECSValue *panels = ECSValue_GetTableField(node, "panels");
    usz parts = ECSValue_GetListCount(node);
    bool valid = true;

    if (split != nullptr)
    {
        if (SDL_strcmp(split, "horizontal") != 0 && SDL_strcmp(split, "vertical") != 0)
        {
            ECSISession_Report(reader, "'split' must be \"horizontal\" or \"vertical\"");
            return false;
        }

        if (panels != nullptr || parts == 0)
        {
            ECSISession_Report(reader, "a split has its parts as list items, at least one, and no 'panels'");
            return false;
        }

        for (usz i = 0; valid && i < parts; i++)
        {
            usz length = ECSISession_Enter(reader, nullptr, i);
            valid = ECSISession_CheckNode(reader, ECSValue_GetListItem(node, i));
            ECSISession_Leave(reader, length);
        }

        return valid;
    }

    if (parts > 0)
    {
        ECSISession_Report(reader, "a group has no list items; a node with parts needs 'split'");
        return false;
    }

    usz panelsLength = ECSISession_Enter(reader, "panels", 0);
    valid = panels == nullptr || ECSISession_CheckFields(reader, panels, nullptr, 0);

    for (usz i = 0; valid && i < ECSValue_GetListCount(panels); i++)
    {
        usz length = ECSISession_Enter(reader, nullptr, i);
        valid = ECSISession_CheckFields(reader, ECSValue_GetListItem(panels, i), OPENECS_PANEL_RULES, SDL_arraysize(OPENECS_PANEL_RULES));
        ECSISession_Leave(reader, length);
    }

    ECSISession_Leave(reader, panelsLength);
    return valid;
}

/// @brief Checks a list of tables with no named fields, at least one long, and each of its items with a function.
static bool ECSISession_CheckList(ECSISessionReader *reader, const char *field, const ECSValue *list, bool (*CheckItem)(ECSISessionReader *, const ECSValue *))
{
    usz listLength = ECSISession_Enter(reader, field, 0);
    bool valid = ECSISession_CheckFields(reader, list, nullptr, 0);

    if (valid && ECSValue_GetListCount(list) == 0)
    {
        ECSISession_Report(reader, "it needs at least one item");
        valid = false;
    }

    for (usz i = 0; valid && i < ECSValue_GetListCount(list); i++)
    {
        usz length = ECSISession_Enter(reader, nullptr, i);
        valid = CheckItem(reader, ECSValue_GetListItem(list, i));
        ECSISession_Leave(reader, length);
    }

    ECSISession_Leave(reader, listLength);
    return valid;
}

/// @brief Checks a workspace and the layout tree of each of its windows.
static bool ECSISession_CheckWorkspace(ECSISessionReader *reader, const ECSValue *workspace)
{
    return ECSISession_CheckFields(reader, workspace, OPENECS_WORKSPACE_RULES, SDL_arraysize(OPENECS_WORKSPACE_RULES)) &&
           ECSISession_CheckList(reader, "windows", ECSValue_GetTableField(workspace, "windows"), ECSISession_CheckNode);
}

/// @brief Checks a dependency of a preset: a plugin's name with the lowest version it accepts.
static void ECSISession_CheckDependency(const char *name, const ECSValue *field, void *userData)
{
    ECSISessionReader *reader = userData;

    if (reader->valid && !ECSIValue_IsVersion(ECSValue_GetString(field, nullptr)))
    {
        ECSISession_Report(reader, "the version of '%s' must be a version text, such as \"0.1\"", name);
        reader->valid = false;
    }
}

/// @brief Checks the structure of a preset or a session (DESIGN 13.2), and reports the first problem with the part of the file it is in.
static bool ECSISession_Check(const char *path, const ECSValue *file)
{
    ECSISessionReader reader = {.file = path, .valid = true};

    if (!ECSISession_CheckFields(&reader, file, OPENECS_PRESET_RULES, SDL_arraysize(OPENECS_PRESET_RULES)))
    {
        return false;
    }

    i64 format = ECSValue_GetInteger(ECSValue_GetTableField(file, "format"), 0);

    if (format < 1 || format > OPENECS_SESSION_FORMAT)
    {
        ECSISession_Report(&reader, "'format' is %" SDL_PRIs64 ", but this OpenECS reads format %d", format, OPENECS_SESSION_FORMAT);
        return false;
    }

    if (!ECSIValue_IsVersion(ECSValue_GetString(ECSValue_GetTableField(file, "version"), nullptr)))
    {
        ECSISession_Report(&reader, "'version' must be a version text, such as \"1.0.0\"");
        return false;
    }

    if (!ECSISession_CheckTexts(&reader, file, "menus"))
    {
        return false;
    }

    usz length = ECSISession_Enter(&reader, "app", 0);
    const ECSValue *app = ECSValue_GetTableField(file, "app");
    reader.valid = ECSISession_CheckFields(&reader, app, OPENECS_APP_RULES, SDL_arraysize(OPENECS_APP_RULES));
    reader.valid = reader.valid && ECSISession_CheckTexts(&reader, app, "categories") && ECSISession_CheckTexts(&reader, app, "mimeTypes");
    ECSISession_Leave(&reader, length);

    // depends names each plugin with a version
    const ECSValue *depends = ECSValue_GetTableField(file, "depends");
    length = ECSISession_Enter(&reader, "depends", 0);

    if (reader.valid && ECSValue_GetListCount(depends) > 0)
    {
        ECSISession_Report(&reader, "it names each plugin with a version, such as { ui = \"0.1\" }");
        reader.valid = false;
    }

    ECSIValue_TableForEachField(depends, ECSISession_CheckDependency, &reader);
    ECSISession_Leave(&reader, length);
    reader.valid = reader.valid && ECSISession_CheckNames(&reader, file, "enabled") && ECSISession_CheckNames(&reader, file, "disabled");
    return reader.valid && ECSISession_CheckList(&reader, "workspaces", ECSValue_GetTableField(file, "workspaces"), ECSISession_CheckWorkspace);
}

/// @brief Reads a number field that the check made sure is not negative.
static f32 ECSISession_GetNumber(const ECSValue *node, const char *name, f32 fallback)
{
    return (f32)ECSValue_GetNumber(ECSValue_GetTableField(node, name), fallback);
}

/// @brief Gives the id that a file names for a panel, or 0, which keeps the panel's new id, when the file names none, one that another panel has,
/// or one too large for the ids after it. A refused id is reported.
static u32 ECSISession_CheckPanelID(i64 id)
{
    if (id == 0)
    {
        return 0;
    }

    bool taken = id < 0 || id >= SDL_MAX_UINT32 || ECSLayout_FindPanel((u32)id) != nullptr;

    if (taken)
    {
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "The panel id %lld is taken or out of range, so the panel gets a new id.", (long long)id);
    }

    return taken ? 0 : (u32)id;
}

/// @brief Creates the panel that a table describes and adds it to a group.
static SHUResult ECSISession_ReadPanel(ECSISessionReader *reader, const ECSValue *saved, ECSINode *group)
{
    const char *type = ECSValue_GetString(ECSValue_GetTableField(saved, "type"), "");

    const ECSValue *state = ECSValue_GetTableField(saved, "state");
    i64 version = ECSValue_GetInteger(ECSValue_GetTableField(saved, "stateVersion"), 0);
    i64 id = ECSValue_GetInteger(ECSValue_GetTableField(saved, "id"), 0);
    ECSPanel panel = nullptr;

    SHU_ReturnResult(ECSIPanel_Create(&panel, type, state, version >= 0 && version <= SDL_MAX_UINT32 ? (u32)version : 0));
    ECSIPanel_SetID(panel, ECSISession_CheckPanelID(id));
    ECSILayout_GroupAdd(group, panel);

    if (id != 0 && id == reader->focusID)
    {
        reader->focus = panel;
    }

    return SHUResult_Ok;
}

/// @brief Builds the layout node that a table describes: a split if it has "split", a group otherwise.
static SHUResult ECSISession_ReadNode(ECSISessionReader *reader, const ECSValue *saved, ECSINode **retNode)
{
    const ECSValue *split = ECSValue_GetTableField(saved, "split");

    if (split != nullptr)
    {
        SHU_ReturnResult(ECSILayout_SplitCreate(retNode, SDL_strcmp(ECSValue_GetString(split, ""), "vertical") == 0));

        for (usz i = 0; i < ECSValue_GetListCount(saved); i++)
        {
            const ECSValue *savedChild = ECSValue_GetListItem(saved, i);
            usz length = ECSISession_Enter(reader, nullptr, i);
            ECSINode *child = nullptr;
            SHUResult result = ECSISession_ReadNode(reader, savedChild, &child);

            if (child != nullptr)
            {
                ECSILayout_SplitAdd(*retNode, child, ECSISession_GetNumber(savedChild, "size", 0.0f), ECSISession_GetNumber(savedChild, "share", 1.0f));
            }

            ECSISession_Leave(reader, length);
            SHU_ReturnResult(result, ECSILayout_NodeDestroy(retNode););
        }

        return SHUResult_Ok;
    }

    SHU_ReturnResult(ECSILayout_GroupCreate(retNode));

    if (ECSValue_GetBool(ECSValue_GetTableField(saved, "maximized"), false))
    {
        reader->maximized = *retNode;
    }

    ECSILayout_GroupSetLocked(*retNode, ECSValue_GetBool(ECSValue_GetTableField(saved, "locked"), false));

    const ECSValue *panels = ECSValue_GetTableField(saved, "panels");
    usz panelsLength = ECSISession_Enter(reader, "panels", 0);

    for (usz i = 0; i < ECSValue_GetListCount(panels); i++)
    {
        usz length = ECSISession_Enter(reader, nullptr, i);
        SHUResult result = ECSISession_ReadPanel(reader, ECSValue_GetListItem(panels, i), *retNode);
        ECSISession_Leave(reader, length);
        SHU_ReturnResult(result, ECSILayout_NodeDestroy(retNode););
    }

    ECSISession_Leave(reader, panelsLength);
    ECSILayout_GroupShow(*retNode, (usz)SDL_max(1, ECSValue_GetInteger(ECSValue_GetTableField(saved, "shown"), 1)) - 1);
    return SHUResult_Ok;
}

/// @brief Builds the workspace that a table describes: the main window's tree, then a tree for each pop-out window.
static SHUResult ECSISession_ReadWorkspace(ECSISessionReader *reader, const ECSValue *saved)
{
    const ECSValue *windows = ECSValue_GetTableField(saved, "windows");
    usz count = SDL_max(1, ECSValue_GetListCount(windows));
    ECSIRootDesc *roots = SDL_calloc(count, sizeof(ECSIRootDesc));
    SHUResult result = roots == nullptr ? SHUResult_ErrAllocation : SHUResult_Ok;
    usz index = 0;

    reader->focusID = ECSValue_GetInteger(ECSValue_GetTableField(saved, "focus"), 0);
    reader->focus = nullptr;

    for (usz i = 0; !result && i < ECSValue_GetListCount(windows); i++)
    {
        const ECSValue *tree = ECSValue_GetListItem(windows, i);
        usz length = ECSISession_Enter(reader, "windows", 0);
        ECSISession_Enter(reader, nullptr, i);
        reader->maximized = nullptr;
        result = ECSISession_ReadNode(reader, tree, &roots[i].tree);
        roots[i].maximized = reader->maximized;

        // a pop-out window opens with the size it had
        if (i > 0)
        {
            roots[i].width = ECSISession_GetNumber(tree, "width", OPENECS_SESSION_POP_OUT_SIZE);
            roots[i].height = ECSISession_GetNumber(tree, "height", OPENECS_SESSION_POP_OUT_SIZE);
        }

        ECSISession_Leave(reader, length);
    }

    // the workspace takes the trees, also when it fails
    if (!result)
    {
        // a workspace without a number, as a preset's, takes the lowest free one
        i64 number = ECSValue_GetInteger(ECSValue_GetTableField(saved, "number"), 0);
        result = ECSILayout_WorkspaceAdd(ECSValue_GetString(ECSValue_GetTableField(saved, "name"), "workspace"), number > 0 && number <= OPENECS_WORKSPACE_LIMIT ? (usz)number : 0,
                                         roots, count, reader->focus, &index);
    }
    else
    {
        for (usz i = 0; roots != nullptr && i < count; i++)
        {
            if (roots[i].tree != nullptr)
            {
                ECSILayout_NodeDestroy(&roots[i].tree);
            }
        }
    }

    SDL_free(roots);
    SHU_ReturnResult(result);

    // the keys go with the workspace just added, at its position
    return ECSIKeys_SetWorkspace(index, ECSValue_GetTableField(saved, "keys"));
}

/// @brief Builds the workspaces of a checked preset or session.
static SHUResult ECSISession_ReadWorkspaces(const char *path, const ECSValue *file)
{
    ECSISessionReader reader = {.file = path, .path = "workspaces"};
    const ECSValue *workspaces = ECSValue_GetTableField(file, "workspaces");

    for (usz i = 0; i < ECSValue_GetListCount(workspaces); i++)
    {
        usz length = ECSISession_Enter(&reader, nullptr, i);
        SHU_ReturnResult(ECSISession_ReadWorkspace(&reader, ECSValue_GetListItem(workspaces, i)));
        ECSISession_Leave(&reader, length);
    }

    return SHUResult_Ok;
}

/// @brief Gets the position of the workspace a preset or session shows first, starting at 0.
static usz ECSISession_GetCurrentWorkspace(const ECSValue *file)
{
    return (usz)SDL_max(1, ECSValue_GetInteger(ECSValue_GetTableField(file, "currentWorkspace"), 1)) - 1;
}

/// @brief Builds every workspace again from the file the tool started from, once the user has been asked about unsaved work. The plugins keep running, with their state.
static void ECSISession_ResetBound(void)
{
    if (ECSILayout_IsHeadless())
    {
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "A headless run has no layout to reset.");
        return;
    }

    bool confirmed = ECSILayout_ConfirmCloseAll(false);

    // the file is read again, so a preset changed since the start is used; a session's workspaces take their keys from its preset again
    ECSIPresetInfo info = {0};
    char *presetPath = nullptr;
    char *preset = nullptr;

    if (!confirmed || ECSISession_ReadInfo(SESSION.origin, &info) || ECSISession_JoinPreset(SESSION.origin, &info, SESSION.presets, &presetPath, &preset))
    {
        ECSISession_FreeInfo(&info);
        return;
    }

    SDL_free(presetPath);
    SDL_free(preset);

    ECSILayout_Clear();

    if (ECSISession_ReadWorkspaces(SESSION.origin, info.file))
    {
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "The layout cannot be built again from '%s'.", SESSION.origin);
    }

    ECSILayout_ShowFirst(ECSISession_GetCurrentWorkspace(info.file));
    ECSISession_FreeInfo(&info);
    SDL_LogDebug(SDL_LOG_CATEGORY_APPLICATION, "The layout is built again from '%s'.", SESSION.origin);
}

/// @brief Refuses to open a session or a preset during a test and in a headless run, which cannot restart.
static bool ECSISession_CanOpen(void)
{
    if (!SESSION.canOpen)
    {
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "%s, so it cannot open a session or a preset.", ECSILayout_IsHeadless() ? "A headless run ends with the tool it started" : "A test starts from its preset alone");
    }

    return SESSION.canOpen;
}

/// @brief Adds the .lua files of a folder to a list, unless the list has a file of the same name. A folder that does not exist adds nothing.
static SHUResult ECSISession_FindFiles(ECSISessionFile **files, const char *folder)
{
    if (folder == nullptr)
    {
        return SHUResult_Ok;
    }

    int count = 0;
    char **names = SDL_GlobDirectory(folder, "*.lua", 0, &count);
    SHUResult result = SHUResult_Ok;

    for (int i = 0; !result && i < count; i++)
    {
        ECSISessionFile file = {.name = SDL_strndup(names[i], SDL_strlen(names[i]) - 4)};
        bool listed = false;

        for (usz j = 0; file.name != nullptr && j < arrlenu(*files); j++)
        {
            listed = listed || SDL_strcmp((*files)[j].name, file.name) == 0;
        }

        if (file.name == nullptr || (!listed && SDL_asprintf(&file.path, "%s%s", folder, names[i]) < 0))
        {
            result = SHUResult_ErrAllocation;
        }

        if (result || listed)
        {
            SDL_free(file.name);
            continue;
        }

        arrput(*files, file);
    }

    SDL_free(names);
    return result;
}

/// @brief Finds the file of the preset that a session names: a name is looked up as --preset looks it up, and a path is relative to the session's folder, unless it is absolute.
static SHUResult ECSISession_FindNamed(char **retPath, const char *session, const char *named, const char *presetsFolder)
{
    if (!ECSISession_IsPresetPath(named))
    {
        return ECSISession_FindPreset(retPath, named, presetsFolder);
    }

    return SDL_asprintf(retPath, "%.*s%s", ECSIPath_GetFolderLength(session, named), session, named) < 0 ? SHUResult_ErrAllocation : SHUResult_Ok;
}

/// @brief Gets the preset that a tool's last session came from.
/// @param retPath The preset's full path, which the caller frees with SDL_free, or nullptr if the session names no preset, or one that is gone.
static SHUResult ECSISession_GetUsedPreset(char **retPath, const char *session)
{
    *retPath = nullptr;
    ECSValue *file = nullptr;
    SHU_ReturnResult(ECSValue_Create(&file));

    // the Lua module reports why a session cannot be read
    char *found = nullptr;
    const char *named = ECSILua_ReadData(session, file) ? nullptr : ECSValue_GetString(ECSValue_GetTableField(file, "preset"), nullptr);
    SHUResult result = named == nullptr ? SHUResult_Ok : ECSISession_FindNamed(&found, session, named, SESSION.presets);

    if (found != nullptr && SDL_GetPathInfo(found, nullptr))
    {
        *retPath = ECSIPath_GetFromOutside(found);
        result = *retPath == nullptr ? SHUResult_ErrAllocation : SHUResult_Ok;
    }

    SDL_free(found);
    ECSValue_Destroy(&file);
    return result;
}

/// @brief Tells whether a list of files has a file, by its full path.
static bool ECSISession_HasFile(const ECSISessionFile *files, const char *path)
{
    bool has = false;

    for (usz i = 0; !has && i < arrlenu(files); i++)
    {
        char *full = ECSIPath_GetFromOutside(files[i].path);
        has = full != nullptr && SDL_strcmp(full, path) == 0;
        SDL_free(full);
    }

    return has;
}

/// @brief Adds the preset of a tool's last session to the files, unless they have it. Called for each entry of the folder of the tools' folders.
static SDL_EnumerationResult SDLCALL ECSISession_AddUsedPreset(void *userData, const char *folder, const char *name)
{
    ECSISessionSearch *search = userData;
    char *session = ECSISession_GetLastPath(folder, name);
    ECSISessionFile file = {0};
    search->result = session == nullptr ? SHUResult_ErrAllocation : SHUResult_Ok;

    if (session != nullptr && SDL_GetPathInfo(session, nullptr))
    {
        search->result = ECSISession_GetUsedPreset(&file.path, session);
    }

    if (file.path != nullptr && !ECSISession_HasFile(*search->files, file.path))
    {
        file.name = SDL_strdup(file.path);
        search->result = file.name == nullptr ? SHUResult_ErrAllocation : SHUResult_Ok;
    }

    if (file.name != nullptr)
    {
        arrput(*search->files, file);
    }
    else
    {
        SDL_free(file.path);
    }

    SDL_free(session);
    return search->result ? SDL_ENUM_FAILURE : SDL_ENUM_CONTINUE;
}

/// @brief Adds the presets that the tools' last sessions name to a list, unless the list has them: those that --preset opened by their paths. A folder that does not exist adds nothing.
static SHUResult ECSISession_FindUsedPresets(ECSISessionFile **files, const char *tools)
{
    ECSISessionSearch search = {.files = files};

    if (tools != nullptr)
    {
        (void)SDL_EnumerateDirectory(tools, ECSISession_AddUsedPreset, &search);
    }

    return search.result;
}

static int ECSISession_CompareFiles(const void *first, const void *second)
{
    return SDL_strcmp(((const ECSISessionFile *)first)->name, ((const ECSISessionFile *)second)->name);
}

/// @brief Sets a field of a list entry to a text.
static SHUResult ECSISession_SetStringField(ECSValue *entry, const char *name, const char *text)
{
    ECSValue *field = nullptr;
    SHU_ReturnResult(ECSValue_SetTableField(entry, name, &field));
    return ECSValue_SetString(field, text);
}

/// @brief Sets a field of a list entry to the time a file was written, in seconds since 1970. A missing file sets nothing.
static SHUResult ECSISession_SetFileTimeField(ECSValue *entry, const char *name, const char *path)
{
    SDL_PathInfo info = {0};

    if (path == nullptr || !SDL_GetPathInfo(path, &info))
    {
        return SHUResult_Ok;
    }

    ECSValue *field = nullptr;
    SHU_ReturnResult(ECSValue_SetTableField(entry, name, &field));
    ECSValue_SetInteger(field, info.modify_time / (SDL_Time)SDL_NS_PER_SECOND);
    return SHUResult_Ok;
}

/// @brief Adds a preset to the list of presets: its name, path, appID and appName, and when its tool's last session was written; unless it says listed = false.
static SHUResult ECSISession_AddPresetEntry(ECSValue *list, const ECSISessionFile *file, const ECSIPresetInfo *info)
{
    if (!ECSValue_GetBool(ECSValue_GetTableField(info->file, "listed"), true))
    {
        return SHUResult_Ok;
    }

    ECSValue *entry = nullptr;
    SHU_ReturnResult(ECSValue_AddListItem(list, &entry));
    ECSValue_SetTable(entry);
    SHU_ReturnResult(ECSISession_SetStringField(entry, "name", file->name));
    SHU_ReturnResult(ECSISession_SetStringField(entry, "path", file->path));
    SHU_ReturnResult(ECSISession_SetStringField(entry, "appID", info->appID));
    SHU_ReturnResult(ECSISession_SetStringField(entry, "appName", info->appName));
    char *lastSession = ECSISession_GetLastPath(SESSION.tools, info->appID);
    SHUResult result = ECSISession_SetFileTimeField(entry, "lastUsed", lastSession);
    SDL_free(lastSession);
    return result;
}

/// @brief Reads the presets' files, sorted by name, and adds an entry for each to the list. A file that cannot be read is reported and left out.
static SHUResult ECSISession_FillList(ECSValue *retList, ECSISessionFile *files)
{
    SDL_qsort(files, arrlenu(files), sizeof(*files), ECSISession_CompareFiles);
    ECSValue_SetTable(retList);
    SHUResult result = SHUResult_Ok;

    for (usz i = 0; !result && i < arrlenu(files); i++)
    {
        ECSIPresetInfo info = {0};
        result = ECSISession_ReadInfo(files[i].path, &info);

        // the Lua module reported why the file cannot be read
        if (result && result != SHUResult_ErrAllocation)
        {
            SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "'%s' is left out of the list of presets.", files[i].path);
            result = SHUResult_Ok;
        }
        else if (!result)
        {
            result = ECSISession_AddPresetEntry(retList, &files[i], &info);
        }

        ECSISession_FreeInfo(&info);
    }

    return result;
}

static void ECSISession_FreeFiles(ECSISessionFile **files)
{
    for (usz i = 0; i < arrlenu(*files); i++)
    {
        SDL_free((*files)[i].name);
        SDL_free((*files)[i].path);
    }

    arrfree(*files);
}

/// @brief Opens a session or a preset in place of the current one, once the user has been asked about unsaved work.
static SHUResult ECSISession_OpenFile(const char *path, bool preset)
{
    // the file is checked first, so a file that is not a session never stops OpenECS; a session is a preset that OpenECS wrote with the plugins' state
    ECSIPresetInfo info = {0};
    SHUResult result = ECSISession_ReadInfo(path, &info);
    bool session = ECSValue_GetTableField(info.file, "pluginState") != nullptr;
    ECSISession_FreeInfo(&info);
    SHU_ReturnResult(result);

    if (!preset && !session)
    {
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "'%s' is a preset, not a session; ecs.session.openPreset opens it.", path);
        return SHUResult_ErrBadData;
    }

    // like closing panels, opening a session keeps the unsaved work when the user cannot be asked
    bool confirmed = ECSILayout_ConfirmCloseAll(false);

    if (!confirmed)
    {
        return SHUResult_Err;
    }

    char *next = SDL_strdup(path);

    if (next == nullptr)
    {
        return SHUResult_ErrAllocation;
    }

    SDL_free(SESSION.next);
    SESSION.next = next;
    SESSION.nextIsPreset = preset;
    SDL_Log("OpenECS starts again from the %s '%s'.", preset ? "preset" : "session", path);
    return SHUResult_Ok;
}

/// @brief Copies fields from one table to another, but those it skips.
typedef struct ECSISessionCopy
{
    ECSValue *table;
    const char *const *skipped;
    usz skippedCount;
    SHUResult result;
} ECSISessionCopy;

static void ECSISession_CopyField(const char *name, const ECSValue *field, void *userData)
{
    ECSISessionCopy *copy = userData;

    for (usz i = 0; i < copy->skippedCount; i++)
    {
        if (SDL_strcmp(name, copy->skipped[i]) == 0)
        {
            return;
        }
    }

    ECSValue *target = nullptr;
    copy->result = copy->result ? copy->result : ECSValue_SetTableField(copy->table, name, &target);
    copy->result = copy->result ? copy->result : ECSValue_Copy(target, field);
}

/// @brief Copies the named fields of a table to another, but those it skips.
static SHUResult ECSISession_CopyFields(ECSValue *table, const ECSValue *source, const char *const *skipped, usz skippedCount)
{
    ECSISessionCopy copy = {.table = table, .skipped = skipped, .skippedCount = skippedCount};
    ECSIValue_TableForEachField(source, ECSISession_CopyField, &copy);
    return copy.result;
}

/// @brief Copies a field of a table to another, if the table has it.
static SHUResult ECSISession_CopyNamedField(ECSValue *table, const ECSValue *source, const char *name)
{
    const ECSValue *field = ECSValue_GetTableField(source, name);
    ECSValue *target = nullptr;

    if (field == nullptr)
    {
        return SHUResult_Ok;
    }

    SHU_ReturnResult(ECSValue_SetTableField(table, name, &target));
    return ECSValue_Copy(target, field);
}

/// @brief Finds the first workspace of a file with a name, or nullptr.
static const ECSValue *ECSISession_FindWorkspace(const ECSValue *file, const char *name)
{
    const ECSValue *workspaces = ECSValue_GetTableField(file, "workspaces");

    for (usz i = 0; i < ECSValue_GetListCount(workspaces); i++)
    {
        const ECSValue *workspace = ECSValue_GetListItem(workspaces, i);

        if (SDL_strcmp(ECSValue_GetString(ECSValue_GetTableField(workspace, "name"), ""), name) == 0)
        {
            return workspace;
        }
    }

    return nullptr;
}

/// @brief Counts the panels of each type in a layout node and the nodes inside it, into a table of a count by type.
static SHUResult ECSISession_CountPanels(ECSValue *counts, const ECSValue *node)
{
    const ECSValue *panels = ECSValue_GetTableField(node, "panels");

    for (usz i = 0; i < ECSValue_GetListCount(panels); i++)
    {
        const char *type = ECSValue_GetString(ECSValue_GetTableField(ECSValue_GetListItem(panels, i), "type"), "");
        i64 before = ECSValue_GetInteger(ECSValue_GetTableField(counts, type), 0);
        ECSValue *count = nullptr;
        SHU_ReturnResult(ECSValue_SetTableField(counts, type, &count));
        ECSValue_SetInteger(count, before + 1);
    }

    // a group's panels are its own; a split's are its children's
    for (usz i = 0; panels == nullptr && i < ECSValue_GetListCount(node); i++)
    {
        SHU_ReturnResult(ECSISession_CountPanels(counts, ECSValue_GetListItem(node, i)));
    }

    return SHUResult_Ok;
}

/// @brief Counts the panels of each type in each workspace of a file, by the workspace's name: what a session saves as presetPanels, so the next start
/// tells a panel that its preset added since from one that the user closed (DESIGN 13.5). A second workspace of a name is left out.
static SHUResult ECSISession_CountWorkspaces(ECSValue *retCounts, const ECSValue *file)
{
    const ECSValue *workspaces = ECSValue_GetTableField(file, "workspaces");
    ECSValue_SetTable(retCounts);

    for (usz i = 0; i < ECSValue_GetListCount(workspaces); i++)
    {
        const ECSValue *workspace = ECSValue_GetListItem(workspaces, i);
        const char *name = ECSValue_GetString(ECSValue_GetTableField(workspace, "name"), "");
        const ECSValue *windows = ECSValue_GetTableField(workspace, "windows");
        ECSValue *counts = nullptr;

        if (ECSValue_GetTableField(retCounts, name) != nullptr)
        {
            continue;
        }

        SHU_ReturnResult(ECSValue_SetTableField(retCounts, name, &counts));
        ECSValue_SetTable(counts);

        for (usz j = 0; j < ECSValue_GetListCount(windows); j++)
        {
            SHU_ReturnResult(ECSISession_CountPanels(counts, ECSValue_GetListItem(windows, j)));
        }
    }

    return SHUResult_Ok;
}

/// @brief A panel's place in a layout: its group, its index among the group's panels, and the split that holds the group, with the group's index there.
typedef struct ECSISessionPlace
{
    const ECSValue *group;
    usz index;
    const ECSValue *parent; // nullptr for a window's root
    usz child;
} ECSISessionPlace;

/// @brief Lists the places of a node's panels, in the order the layout holds them: each group's from its first tab, the groups from the first split's
/// first child. Free the list with arrfree.
static void ECSISession_ListPlaces(ECSISessionPlace **places, const ECSValue *node, const ECSValue *parent, usz child)
{
    const ECSValue *panels = ECSValue_GetTableField(node, "panels");

    for (usz i = 0; i < ECSValue_GetListCount(panels); i++)
    {
        ECSISessionPlace place = {.group = node, .index = i, .parent = parent, .child = child};
        arrput(*places, place);
    }

    for (usz i = 0; panels == nullptr && i < ECSValue_GetListCount(node); i++)
    {
        ECSISession_ListPlaces(places, ECSValue_GetListItem(node, i), node, i);
    }
}

/// @brief The type of the panel at a place.
static const char *ECSISession_TypeAt(ECSISessionPlace place)
{
    return ECSValue_GetString(ECSValue_GetTableField(ECSValue_GetListItem(ECSValue_GetTableField(place.group, "panels"), place.index), "type"), "");
}

/// @brief Puts a copy of an item into a table's list, after the item at an index, and keeps the table's named fields.
static SHUResult ECSISession_InsertItem(ECSValue *table, usz after, const ECSValue *added)
{
    ECSValue *copy = nullptr;
    SHU_ReturnResult(ECSValue_Create(&copy));
    ECSValue_SetTable(copy);
    SHUResult result = SHUResult_Ok;

    for (usz i = 0; !result && i < ECSValue_GetTableFieldCount(table); i++)
    {
        const char *name = nullptr;
        const ECSValue *field = ECSValue_GetTableFieldAt(table, i, &name);
        ECSValue *target = nullptr;
        result = ECSValue_SetTableField(copy, name, &target);
        result = result ? result : ECSValue_Copy(target, field);
    }

    for (usz i = 0; !result && i < ECSValue_GetListCount(table); i++)
    {
        ECSValue *item = nullptr;
        result = ECSValue_AddListItem(copy, &item);
        result = result ? result : ECSValue_Copy(item, ECSValue_GetListItem(table, i));

        if (!result && i == after)
        {
            result = ECSValue_AddListItem(copy, &item);
            result = result ? result : ECSValue_Copy(item, added);
        }
    }

    result = result ? result : ECSValue_Copy(table, copy);
    ECSValue_Destroy(&copy);
    return result;
}

/// @brief Puts a copy of a panel into a group of a session's workspace, after the panel at an index, and keeps the tab that the group showed.
static SHUResult ECSISession_InsertPanel(ECSValue *group, usz after, const ECSValue *panel)
{
    SHU_ReturnResult(ECSISession_InsertItem((ECSValue *)ECSValue_GetTableField(group, "panels"), after, panel));

    // shown counts from 1; a tab after the new one moves along
    const ECSValue *shown = ECSValue_GetTableField(group, "shown");

    if (shown != nullptr && ECSValue_GetInteger(shown, 1) - 1 > (i64)after)
    {
        ECSValue_SetInteger((ECSValue *)shown, ECSValue_GetInteger(shown, 1) + 1);
    }

    return SHUResult_Ok;
}

/// @brief Counts a panel of the preset's workspace among those of its type, and tells whether it is new: whether the preset holds more of its type than
/// seen counts, up to it.
static SHUResult ECSISession_CountNew(ECSValue *counts, const ECSValue *seen, const char *type, bool *retNew)
{
    i64 count = ECSValue_GetInteger(ECSValue_GetTableField(counts, type), 0) + 1;
    ECSValue *field = nullptr;
    SHU_ReturnResult(ECSValue_SetTableField(counts, type, &field));
    ECSValue_SetInteger(field, count);
    *retNew = count > ECSValue_GetInteger(ECSValue_GetTableField(seen, type), 0);
    return SHUResult_Ok;
}

/// @brief Finds the first panel of a session's workspace whose type is the type of a panel of the preset's.
static bool ECSISession_FindHeld(const ECSISessionPlace *held, ECSISessionPlace wanted, ECSISessionPlace *retPlace)
{
    for (usz h = 0; h < arrlenu(held); h++)
    {
        if (SDL_strcmp(ECSISession_TypeAt(held[h]), ECSISession_TypeAt(wanted)) == 0)
        {
            *retPlace = held[h];
            return true;
        }
    }

    return false;
}

/// @brief Finds the nearest neighbour in the preset of its panel at an index that the session's workspace holds: a tab of its group there, then a panel
/// before it, the nearest first, then one after it.
static bool ECSISession_FindNeighbour(const ECSISessionPlace *wanted, usz index, const ECSISessionPlace *held, ECSISessionPlace *retPlace)
{
    for (usz j = 0; j < arrlenu(wanted); j++)
    {
        if (j != index && wanted[j].group == wanted[index].group && ECSISession_FindHeld(held, wanted[j], retPlace))
        {
            return true;
        }
    }

    for (usz j = index; j-- > 0;)
    {
        if (ECSISession_FindHeld(held, wanted[j], retPlace))
        {
            return true;
        }
    }

    for (usz j = index + 1; j < arrlenu(wanted); j++)
    {
        if (ECSISession_FindHeld(held, wanted[j], retPlace))
        {
            return true;
        }
    }

    return false;
}

/// @brief Puts a new panel of the preset's into a session's workspace, beside its neighbour there: alone in its group in the preset, such as a bar, as
/// that group beside the neighbour's in a split that goes the same way as the preset's; else as a tab after the neighbour; or, without one, as the last
/// tab of the workspace's first group.
static SHUResult ECSISession_AddPanel(ECSISessionPlace wanted, ECSISessionPlace beside, bool found)
{
    const ECSValue *panels = ECSValue_GetTableField(wanted.group, "panels");
    const char *wantedWay = ECSValue_GetString(ECSValue_GetTableField(wanted.parent, "split"), nullptr);
    const char *heldWay = ECSValue_GetString(ECSValue_GetTableField(beside.parent, "split"), nullptr);

    if (found && ECSValue_GetListCount(panels) == 1 && wantedWay != nullptr && heldWay != nullptr && SDL_strcmp(wantedWay, heldWay) == 0)
    {
        return ECSISession_InsertItem((ECSValue *)beside.parent, beside.child, wanted.group);
    }

    usz after = found ? beside.index : ECSValue_GetListCount(ECSValue_GetTableField(beside.group, "panels")) - 1;
    return ECSISession_InsertPanel((ECSValue *)beside.group, after, ECSValue_GetListItem(panels, wanted.index));
}

/// @brief Adds to a session's workspace the panels that its preset's workspace of the same name added since the session was saved (DESIGN 13.5): a
/// panel of a type that the preset holds more of than seen counts, each beside its neighbour (ECSISession_AddPanel). A panel that the user closed was
/// seen, so it stays closed.
static SHUResult ECSISession_MergeWorkspace(ECSValue *workspace, const ECSValue *preset, const ECSValue *seen)
{
    ECSISessionPlace *wanted = nullptr;
    ECSISessionPlace *held = nullptr;
    ECSValue *counts = nullptr;
    const ECSValue *presetWindows = ECSValue_GetTableField(preset, "windows");
    const ECSValue *windows = ECSValue_GetTableField(workspace, "windows");
    SHU_ReturnResult(ECSValue_Create(&counts));
    ECSValue_SetTable(counts);
    SHUResult result = SHUResult_Ok;

    for (usz i = 0; i < ECSValue_GetListCount(presetWindows); i++)
    {
        ECSISession_ListPlaces(&wanted, ECSValue_GetListItem(presetWindows, i), nullptr, 0);
    }

    for (usz i = 0; !result && i < arrlenu(wanted); i++)
    {
        bool added = false;
        result = ECSISession_CountNew(counts, seen, ECSISession_TypeAt(wanted[i]), &added);

        // the session's panels now, with the ones added before this one, which the places of a change leave behind
        arrsetlen(held, 0);

        for (usz j = 0; added && j < ECSValue_GetListCount(windows); j++)
        {
            ECSISession_ListPlaces(&held, ECSValue_GetListItem(windows, j), nullptr, 0);
        }

        if (!result && arrlenu(held) > 0)
        {
            ECSISessionPlace beside = held[0];
            bool found = ECSISession_FindNeighbour(wanted, i, held, &beside);
            result = ECSISession_AddPanel(wanted[i], beside, found);
        }
    }

    arrfree(wanted);
    arrfree(held);
    ECSValue_Destroy(&counts);
    return result;
}

/// @brief Adds whole the workspaces of a preset that a session did not see, after the session's (DESIGN 13.5).
static SHUResult ECSISession_AddWorkspaces(ECSValue *workspaces, const ECSValue *session, const ECSValue *preset, const ECSValue *seen)
{
    const ECSValue *presetWorkspaces = ECSValue_GetTableField(preset, "workspaces");

    for (usz i = 0; i < ECSValue_GetListCount(presetWorkspaces); i++)
    {
        const ECSValue *added = ECSValue_GetListItem(presetWorkspaces, i);
        const char *name = ECSValue_GetString(ECSValue_GetTableField(added, "name"), "");
        ECSValue *workspace = nullptr;

        if (ECSValue_GetTableField(seen, name) == nullptr && ECSISession_FindWorkspace(session, name) == nullptr)
        {
            SHU_ReturnResult(ECSValue_AddListItem(workspaces, &workspace));
            SHU_ReturnResult(ECSValue_Copy(workspace, added));
        }
    }

    return SHUResult_Ok;
}

/// @brief Copies a session's workspaces, each with the keys of the preset's workspace of the same name. A workspace that the preset does not have keeps its own keys.
static SHUResult ECSISession_JoinWorkspaces(ECSValue *retWorkspaces, const ECSValue *session, const ECSValue *preset)
{
    const char *const keys[] = {"keys"};
    const ECSValue *workspaces = ECSValue_GetTableField(session, "workspaces");
    ECSValue_SetTable(retWorkspaces);

    // what the preset held when the session was saved; a session saved before presetPanels counts its own panels, so only what it lacks is new
    ECSValue *ownCounts = nullptr;
    const ECSValue *seen = ECSValue_GetTableField(session, "presetPanels");

    if (seen == nullptr)
    {
        SHU_ReturnResult(ECSValue_Create(&ownCounts));
        SHUResult counted = ECSISession_CountWorkspaces(ownCounts, session);
        SHU_ReturnResult(counted, ECSValue_Destroy(&ownCounts););
        seen = ownCounts;
    }

    SHUResult result = SHUResult_Ok;

    for (usz i = 0; !result && i < ECSValue_GetListCount(workspaces); i++)
    {
        const ECSValue *saved = ECSValue_GetListItem(workspaces, i);
        const char *name = ECSValue_GetString(ECSValue_GetTableField(saved, "name"), "");
        const ECSValue *named = ECSISession_FindWorkspace(preset, name);
        ECSValue *workspace = nullptr;

        result = ECSValue_AddListItem(retWorkspaces, &workspace);

        if (!result)
        {
            ECSValue_SetTable(workspace);
        }

        result = result ? result : ECSISession_CopyFields(workspace, saved, keys, SDL_arraysize(keys));
        result = result ? result : ECSISession_CopyNamedField(workspace, named != nullptr ? named : saved, "keys");

        // the panels that the preset added since, beside their neighbours; a workspace of the session's own has none (DESIGN 13.5)
        if (!result && named != nullptr)
        {
            const ECSValue *seenCounts = ECSValue_GetTableField(seen, name);
            result = seenCounts == nullptr ? SHUResult_Ok : ECSISession_MergeWorkspace(workspace, named, seenCounts);
        }
    }

    // a workspace that the preset added since, which the session did not see, comes whole after the session's
    result = result ? result : ECSISession_AddWorkspaces(retWorkspaces, session, preset, seen);
    ECSValue_Destroy(&ownCounts);
    return result;
}

/// @brief Makes the file a session is applied from: the preset's fields, with what the user made from the session (DESIGN 13.5).
static SHUResult ECSISession_JoinFiles(ECSValue *retFile, const ECSValue *session, const ECSValue *preset)
{
    ECSValue *workspaces = nullptr;
    ECSValue_SetTable(retFile);
    SHU_ReturnResult(ECSISession_CopyFields(retFile, preset, OPENECS_SESSION_USER_FIELDS, SDL_arraysize(OPENECS_SESSION_USER_FIELDS)));

    for (usz i = 0; i < SDL_arraysize(OPENECS_SESSION_USER_FIELDS); i++)
    {
        if (SDL_strcmp(OPENECS_SESSION_USER_FIELDS[i], "workspaces") != 0)
        {
            SHU_ReturnResult(ECSISession_CopyNamedField(retFile, session, OPENECS_SESSION_USER_FIELDS[i]));
        }
    }

    SHU_ReturnResult(ECSValue_SetTableField(retFile, "workspaces", &workspaces));
    SHU_ReturnResult(ECSISession_JoinWorkspaces(workspaces, session, preset));

    // the preset's panels now, which the session saves, so the next start adds only what the preset adds after this one
    ECSValue *counts = nullptr;
    SHU_ReturnResult(ECSValue_SetTableField(retFile, "presetPanels", &counts));
    return ECSISession_CountWorkspaces(counts, preset);
}

/// @brief Writes the files that a session names: its plugins folder, resolved because the session lives in another folder, and its preset, which gives
/// the preset's fields again when the session opens (DESIGN 13.5).
static SHUResult ECSISession_WriteFiles(ECSValue *session, const ECSIPresetInfo *info)
{
    if (info->pluginsFolder != nullptr)
    {
        SHU_ReturnResult(ECSISession_SetStringField(session, "pluginsDir", info->pluginsFolder));
    }

    return SESSION.preset != nullptr ? ECSISession_SetStringField(session, "preset", SESSION.preset) : SHUResult_Ok;
}

#pragma endregion Source Only

bool ECSISession_IsPresetPath(const char *nameOrPath)
{
    SDL_assert(nameOrPath != nullptr);

    // a name has no folder and no extension
    usz length = SDL_strlen(nameOrPath);
    return ECSPath_FindLastSeparator(nameOrPath) != nullptr || (length > 4 && SDL_strcmp(nameOrPath + length - 4, ".lua") == 0);
}

SHUResult ECSISession_FindPreset(char **retPath, const char *nameOrPath, const char *userFolder)
{
    SDL_assert(retPath != nullptr);
    SDL_assert(nameOrPath != nullptr);

    if (ECSISession_IsPresetPath(nameOrPath))
    {
        *retPath = SDL_strdup(nameOrPath);
        return *retPath == nullptr ? SHUResult_ErrAllocation : SHUResult_Ok;
    }

    // the user's preset wins over a first-party preset of the same name
    if (userFolder != nullptr)
    {
        if (SDL_asprintf(retPath, "%s%s.lua", userFolder, nameOrPath) < 0)
        {
            return SHUResult_ErrAllocation;
        }

        if (SDL_GetPathInfo(*retPath, nullptr))
        {
            return SHUResult_Ok;
        }

        SDL_free(*retPath);
    }

    return SDL_asprintf(retPath, "%spresets/%s.lua", SDL_GetBasePath(), nameOrPath) < 0 ? SHUResult_ErrAllocation : SHUResult_Ok;
}

char *ECSISession_NamePreset(const char *path, const char *userFolder)
{
    SDL_assert(path != nullptr);

    const char *slash = ECSPath_FindLastSeparator(path);
    const char *file = slash == nullptr ? path : slash + 1;
    const char *ending = SDL_strrchr(file, '.');
    char *name = SDL_strndup(file, ending == nullptr ? SDL_strlen(file) : (usz)(ending - file));
    char *absolute = ECSIPath_GetAbsolute(path);
    char *found = nullptr;
    char *foundAbsolute = nullptr;
    char *foundFull = nullptr;
    char *full = nullptr;

    // the name is the preset's when looking it up gives this very file, and not another preset of the same name
    if (name != nullptr && absolute != nullptr && ECSISession_FindPreset(&found, name, userFolder) == SHUResult_Ok)
    {
        foundAbsolute = ECSIPath_GetAbsolute(found);
    }

    bool same = foundAbsolute != nullptr && ECSPath_GetFull(&foundFull, foundAbsolute) == SHUResult_Ok && ECSPath_GetFull(&full, absolute) == SHUResult_Ok && SDL_strcmp(foundFull, full) == 0;
    SDL_free(found);
    SDL_free(foundAbsolute);
    SDL_free(foundFull);
    SDL_free(full);
    SDL_free(same ? absolute : name);
    return same ? name : absolute;
}

char *ECSISession_GetLastPath(const char *toolsFolder, const char *appID)
{
    SDL_assert(appID != nullptr);

    char *path = nullptr;

    if (toolsFolder != nullptr && SDL_asprintf(&path, "%s%s/%s", toolsFolder, appID, OPENECS_LAST_SESSION_FILE) < 0)
    {
        path = nullptr;
    }

    return path;
}

SHUResult ECSISession_ReadInfo(const char *path, ECSIPresetInfo *retInfo)
{
    SDL_assert(path != nullptr);
    SDL_assert(retInfo != nullptr);

    SDL_zerop(retInfo);
    SHU_ReturnResult(ECSValue_Create(&retInfo->file));
    SHU_ReturnResult(ECSILua_ReadData(path, retInfo->file));

    // a file that is not a valid preset or session never starts a tool
    if (!ECSISession_Check(path, retInfo->file))
    {
        return SHUResult_ErrBadData;
    }

    const ECSValue *file = retInfo->file;
    const ECSValue *app = ECSValue_GetTableField(file, "app");
    const char *appID = ECSValue_GetString(ECSValue_GetTableField(app, "id"), nullptr);
    const char *pluginsFolder = ECSValue_GetString(ECSValue_GetTableField(file, "pluginsDir"), nullptr);

    retInfo->name = SDL_strdup(ECSValue_GetString(ECSValue_GetTableField(file, "name"), ""));
    retInfo->appName = SDL_strdup(ECSValue_GetString(ECSValue_GetTableField(app, "name"), ""));
    retInfo->appID = SDL_strdup(appID);

    // relative to the preset's folder, unless it is absolute; kept absolute, as a session saves it and is opened from another folder, such as the launcher's
    if (pluginsFolder != nullptr)
    {
        char *relative = nullptr;

        if (SDL_asprintf(&relative, "%.*s%s/", ECSIPath_GetFolderLength(path, pluginsFolder), path, pluginsFolder) < 0)
        {
            return SHUResult_ErrAllocation;
        }

        retInfo->pluginsFolder = ECSIPath_GetAbsolute(relative);
        SDL_free(relative);

        if (retInfo->pluginsFolder == nullptr)
        {
            return SHUResult_ErrAllocation;
        }
    }

    if (retInfo->name == nullptr || retInfo->appName == nullptr || retInfo->appID == nullptr)
    {
        return SHUResult_ErrAllocation;
    }

    return SHUResult_Ok;
}

void ECSISession_FreeInfo(ECSIPresetInfo *info)
{
    SDL_assert(info != nullptr);

    SDL_free(info->name);
    SDL_free(info->appID);
    SDL_free(info->appName);
    SDL_free(info->pluginsFolder);
    ECSValue_Destroy(&info->file);
    SDL_zerop(info);
}

SHUResult ECSISession_JoinPreset(const char *path, ECSIPresetInfo *session, const char *presetsFolder, char **retPresetPath, char **retPreset)
{
    SDL_assert(path != nullptr);
    SDL_assert(session != nullptr);
    SDL_assert(retPresetPath != nullptr);
    SDL_assert(retPreset != nullptr);

    *retPresetPath = nullptr;
    *retPreset = nullptr;
    const char *named = ECSValue_GetString(ECSValue_GetTableField(session->file, "preset"), nullptr);

    if (named == nullptr)
    {
        return SHUResult_Ok;
    }

    char *found = nullptr;
    SHU_ReturnResult(ECSISession_FindNamed(&found, path, named, presetsFolder));

    ECSIPresetInfo preset = {0};
    ECSValue *joined = nullptr;
    SHUResult result = SDL_GetPathInfo(found, nullptr) ? ECSISession_ReadInfo(found, &preset) : SHUResult_ErrNotFound;

    // a preset that is gone, or that cannot be read, leaves the session as it was saved
    if (result && result != SHUResult_ErrAllocation)
    {
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "The preset '%s' of the session '%s' cannot be read (%s), so the session keeps the menus, keys and settings it was saved with.", found, path,
                    SHUResult_String(result));
        ECSISession_FreeInfo(&preset);
        SDL_free(found);
        return SHUResult_Ok;
    }

    result = result ? result : ECSValue_Create(&joined);
    result = result ? result : ECSISession_JoinFiles(joined, session->file, preset.file);

    if (!result)
    {
        *retPreset = ECSISession_NamePreset(found, presetsFolder);
        result = *retPreset == nullptr ? SHUResult_ErrAllocation : SHUResult_Ok;
    }

    if (result)
    {
        ECSValue_Destroy(&joined);
        ECSISession_FreeInfo(&preset);
        SDL_free(found);
        SDL_free(*retPreset);
        *retPreset = nullptr;
        return result;
    }

    ECSValue_Destroy(&preset.file);
    preset.file = joined;
    ECSISession_FreeInfo(session);
    *session = preset;
    *retPresetPath = found;
    return SHUResult_Ok;
}

SHUResult ECSISession_Apply(const char *path, const ECSIPresetInfo *info)
{
    SDL_assert(path != nullptr);
    SDL_assert(info != nullptr);

    SESSION.info = info;
    SHU_ReturnResult(ECSIKeys_SetPreset(ECSValue_GetTableField(info->file, "keys")));
    SHU_ReturnResult(ECSIMenus_SetPreset(ECSValue_GetTableField(info->file, "menus")));

    // plugins get their state before panels are created, so panels find their data
    ECSIPlugins_RestoreStates(ECSValue_GetTableField(info->file, "pluginState"));

    if (ECSILayout_IsHeadless())
    {
        return SHUResult_Ok;
    }

    SHU_ReturnResult(ECSISession_ReadWorkspaces(path, info->file));
    ECSILayout_ShowFirst(ECSISession_GetCurrentWorkspace(info->file));
    return SHUResult_Ok;
}

SHUResult ECSISession_Build(ECSValue *retSession)
{
    SDL_assert(SESSION.info != nullptr);
    SDL_assert(retSession != nullptr);

    const ECSIPresetInfo *info = SESSION.info;

    // a copy of the file the session came from, so fields the core does not use are kept
    ECSValue *field = nullptr;
    usz current = 0;
    SHUResult result = ECSValue_Copy(retSession, info->file);
    result = result ? result : ECSValue_SetTableField(retSession, "format", &field);

    if (!result)
    {
        ECSValue_SetInteger(field, OPENECS_SESSION_FORMAT);
    }

    // a value of the wrong type for a setting, which the settings ignore, is not kept
    ECSValue *settings = (ECSValue *)ECSValue_GetTableField(retSession, "settings");

    if (!result && settings != nullptr)
    {
        ECSISettings_DropInvalid(settings);
    }

    result = result ? result : ECSISession_WriteFiles(retSession, info);

    // a tool started from its preset saves the preset's panels, as a joined session does, so its next start adds only what the preset adds since
    if (!result && ECSValue_GetTableField(info->file, "presetPanels") == nullptr)
    {
        result = ECSValue_SetTableField(retSession, "presetPanels", &field);
        result = result ? result : ECSISession_CountWorkspaces(field, info->file);
    }

    result = result ? result : ECSValue_SetTableField(retSession, "pluginState", &field);
    result = result ? result : ECSIPlugins_SaveStates(field);
    result = result ? result : ECSValue_SetTableField(retSession, "disabled", &field);
    result = result ? result : ECSIPlugins_GetDisabled(field);
    result = result ? result : ECSValue_SetTableField(retSession, "workspaces", &field);
    result = result ? result : ECSILayout_Save(field, &current);

    result = result ? result : ECSValue_SetTableField(retSession, "currentWorkspace", &field);

    if (!result)
    {
        ECSValue_SetInteger(field, (i64)current + 1);
    }

    return result;
}

SHUResult ECSISession_Initialize(const ECSISessionFolders *folders, bool canOpen)
{
    SDL_assert(folders != nullptr);

    SESSION.presets = folders->presets == nullptr ? nullptr : SDL_strdup(folders->presets);
    SESSION.tools = folders->tools == nullptr ? nullptr : SDL_strdup(folders->tools);
    SESSION.origin = SDL_strdup(folders->origin);
    SESSION.preset = folders->preset == nullptr ? nullptr : SDL_strdup(folders->preset);
    SESSION.canOpen = canOpen;

    if ((folders->presets != nullptr && SESSION.presets == nullptr) || (folders->tools != nullptr && SESSION.tools == nullptr) ||
        SESSION.origin == nullptr || (folders->preset != nullptr && SESSION.preset == nullptr))
    {
        return SHUResult_ErrAllocation;
    }

    return ECSIServices_RegisterCore("ecs.layout.reset", (ECSFunction)ECSISession_ResetBound, "void()", "Reset layout");
}

const char *ECSISession_GetNext(void)
{
    return SESSION.next;
}

const char *ECSISession_GetNextOption(void)
{
    return SESSION.nextIsPreset ? "--preset" : "--session";
}

void ECSISession_Terminate(void)
{
    SDL_free(SESSION.presets);
    SDL_free(SESSION.tools);
    SDL_free(SESSION.origin);
    SDL_free(SESSION.preset);
    SDL_free(SESSION.next);
    SDL_zero(SESSION);
}

SHUResult ECSSession_Open(const char *path)
{
    ECSILog_CheckMainThread(SHUResult_ErrAssertion);
    ECSILog_Check(path != nullptr, SHUResult_ErrAssertion);

    if (!ECSISession_CanOpen())
    {
        return SHUResult_ErrPrivileges;
    }

    return ECSISession_OpenFile(path, false);
}

SHUResult ECSSession_OpenPreset(const char *nameOrPath)
{
    ECSILog_CheckMainThread(SHUResult_ErrAssertion);
    ECSILog_Check(nameOrPath != nullptr, SHUResult_ErrAssertion);

    if (!ECSISession_CanOpen())
    {
        return SHUResult_ErrPrivileges;
    }

    char *path = nullptr;
    SHU_ReturnResult(ECSISession_FindPreset(&path, nameOrPath, SESSION.presets));
    SHUResult result = ECSISession_OpenFile(path, true);
    SDL_free(path);
    return result;
}

SHUResult ECSSession_ListPresets(ECSValue *retList)
{
    ECSILog_CheckMainThread(SHUResult_ErrAssertion);
    ECSILog_Check(retList != nullptr, SHUResult_ErrAssertion);

    // the user's presets first, so they win over first-party presets of the same name; those that a name finds are not added again by their paths
    ECSISessionFile *files = nullptr;
    char *firstParty = nullptr;
    SHUResult result = SDL_asprintf(&firstParty, "%spresets/", SDL_GetBasePath()) < 0 ? SHUResult_ErrAllocation : SHUResult_Ok;
    result = result ? result : ECSISession_FindFiles(&files, SESSION.presets);
    result = result ? result : ECSISession_FindFiles(&files, firstParty);
    result = result ? result : ECSISession_FindUsedPresets(&files, SESSION.tools);
    result = result ? result : ECSISession_FillList(retList, files);

    ECSISession_FreeFiles(&files);
    SDL_free(firstParty);
    return result;
}

SHUResult ECSSession_Save(const char *path)
{
    ECSILog_CheckMainThread(SHUResult_ErrAssertion);
    ECSILog_Check(path != nullptr, SHUResult_ErrAssertion);

    // a session without a layout would take the place of one that has the user's
    if (ECSILayout_IsHeadless())
    {
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "The session is not saved to '%s', as a headless run has no layout.", path);
        return SHUResult_ErrPrivileges;
    }

    ECSValue *session = nullptr;
    SHU_ReturnResult(ECSValue_Create(&session));
    SHUResult result = ECSISession_Build(session);
    result = result ? result : ECSILua_WriteData(path, session);

    ECSValue_Destroy(&session);
    return result;
}
