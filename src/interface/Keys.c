#include "interface/Keys.h"

#include "base/Keyboard.h"
#include "base/Log.h"
#include "interface/Layout.h"
#include "interface/Popups.h"
#include "runtime/Plugins.h"
#include "runtime/Services.h"
#include "runtime/Settings.h"

#include "SDL3/SDL.h"
#include "stb/stbSDL3.h"

#pragma region Source Only

/// @brief The field of a keys table that holds the keys after the core prefix, and their scope.
#define OPENECS_KEYS_PREFIX "prefix"

/// @brief The setting that holds the core prefix, which a text may name as it names a function.
#define OPENECS_KEYS_PREFIX_SETTING "ecs.prefix"

/// @brief Room for a key combination as the user's keyboard labels it.
#define OPENECS_KEY_TEXT_SIZE 128

/// @brief A default key that a plugin bound for the whole tool, for one of its panel types, for all of them, or after the prefix.
typedef struct ECSIPanelBinding
{
    ECSPlugin plugin;
    char *scope; // nullptr for the whole tool, the panel type it works for, the plugin's name for all of its panel types, or "prefix" for a key after the prefix
    char *text;  // the key as the plugin wrote it
    ECSIKey key; // and as the user's keyboard has it
    char *function;
} ECSIPanelBinding;

/// @brief The layers of keys tables, lowest first (DESIGN 7.8).
typedef enum ECSIKeysLayer
{
    ECSIKeysLayer_Default = 0,
    ECSIKeysLayer_Preset,
    ECSIKeysLayer_User,
    ECSIKeysLayer_Tool,
} ECSIKeysLayer;

/// @brief How specific a binding is; within one layer, a more specific binding wins: a panel type's, a plugin's, then the whole tool's, and of
/// each, the current workspace's over the preset's own.
typedef enum ECSIBindingScope
{
    ECSIBindingScope_Tool = 0,
    ECSIBindingScope_Workspace,
    ECSIBindingScope_Plugin,
    ECSIBindingScope_WorkspacePlugin,
    ECSIBindingScope_PanelType,
    ECSIBindingScope_WorkspacePanelType,
    ECSIBindingScope_Count,
} ECSIBindingScope;

/// @brief A binding of a keys table in effect, or a plugin's default. The tables and the plugins' defaults own its texts.
typedef struct ECSIBinding
{
    ECSIKey key;
    const char *text;     // the key as it is written
    const char *function; // nullptr when false removes the key
    const char *scope;    // the panel type or the plugin it works for, "prefix" for a key after the prefix, or nullptr for the whole tool
    ECSIKeysLayer layer;
    bool workspace; // from the current workspace's table
    bool clash;     // another plugin binds its key in its scope too, so neither runs
    u32 rank;       // of the bindings of a key, the one of the highest rank wins, and of one rank the first
} ECSIBinding;

/// @brief Checks whether a binding's scope is among the scopes asked for.
typedef bool (*ECSIScopeFunction)(const char *scope, const char *asked);

static struct
{
    ECSIKey prefix;
    bool prefixDirty;                    // ecs.prefix or the keyboard layout changed, so the prefix is read again at the next key press
    ECSIBinding *bindings;               // stb_ds array of every binding in effect, from the lowest layer to the highest
    ECSIKeyBinding *prefixKeys;          // stb_ds array of those after the prefix that run a function
    bool tablesDirty;                    // the keys tables, the plugins' defaults or the keyboard layout changed, so all bindings are read again
    usz tablesWorkspace;                 // the workspace whose keys they include
    const ECSValue *tablesWorkspaceKeys; // and its keys table then; a table at a freed one's address comes from ECSIKeys_SetWorkspace, which sets tablesDirty
    ECSIPanelBinding *panelBindings;     // stb_ds array of the plugins' defaults, in the order they were bound
    ECSValue *presetKeys;                // the preset's keys table, or nullptr
    char *text;                          // the last text that ECSKey_GetText gave
    char *label;                         // and the last label of ECSKey_GetLabel
} KEYS = {0};

/// @brief Marks the bindings to be read again, and draws every panel and popup again, as each may show a key.
static void ECSIKeys_Changed(void)
{
    KEYS.tablesDirty = true;
    ECSIPanels_RedrawAll();
    ECSIPopups_RedrawAll();
    ECSILayout_RequestFrame();
}

/// @brief Reads the core prefix from the setting ecs.prefix if it may have changed. Its value is always a key combination, because key settings take nothing else.
static void ECSIKeys_ReadPrefix(void)
{
    if (!KEYS.prefixDirty)
    {
        return;
    }

    KEYS.prefixDirty = false;
    SHUResult result = ECSIKeyboard_Read(ECSValue_GetString(ECSSetting_Get(OPENECS_KEYS_PREFIX_SETTING), ""), &KEYS.prefix);
    SDL_assert(result == SHUResult_Ok);
    (void)result;
}

/// @brief Checks whether two scopes are the same one; nullptr is the whole tool.
static bool ECSIKeys_IsScope(const char *scope, const char *asked)
{
    return scope == nullptr || asked == nullptr ? scope == asked : SDL_strcmp(scope, asked) == 0;
}

/// @brief Checks whether a scope's keys work while a panel of a type has focus, or while none has: the scope is the whole tool, the type, or the plugin that owns it. A
/// plugin's name has no dot, and a panel type's has one after its plugin's name (DESIGN 9.9).
static bool ECSIKeys_WorksFor(const char *scope, const char *panelType)
{
    if (scope == nullptr || panelType == nullptr)
    {
        return scope == nullptr;
    }

    usz length = SDL_strlen(scope);
    return SDL_strchr(scope, '.') == nullptr ? SDL_strncmp(scope, panelType, length) == 0 && panelType[length] == '.' : SDL_strcmp(scope, panelType) == 0;
}

/// @brief Checks whether a binding runs its function when its key is pressed and no other binding wins.
static bool ECSIKeys_Runs(const ECSIBinding *binding)
{
    return binding->function != nullptr && !binding->clash;
}

/// @brief Finds the binding of a key that wins among those of the scopes asked for: the one of the highest layer, and within it the most specific one (DESIGN 7.8). Where
/// the layout puts two keys of the bindings on one, the binding whose key types its character wins over one that is there by its place, unless it only removes the key
/// from the layers below (7.3).
static const ECSIBinding *ECSIKeys_FindBinding(const ECSIKey *key, ECSIScopeFunction IsAsked, const char *asked)
{
    const ECSIBinding *typed = nullptr;
    const ECSIBinding *placed = nullptr;

    for (usz i = 0; i < arrlenu(KEYS.bindings); i++)
    {
        const ECSIBinding *binding = &KEYS.bindings[i];
        const ECSIBinding **best = binding->key.placed ? &placed : &typed;

        if (ECSIKeyboard_IsSame(&binding->key, key) && IsAsked(binding->scope, asked) && (*best == nullptr || binding->rank > (*best)->rank))
        {
            *best = binding;
        }
    }

    bool byPlace = typed == nullptr || (placed != nullptr && !ECSIKeys_Runs(typed) && placed->rank > typed->rank);
    return byPlace ? placed : typed;
}

/// @brief Finds the binding whose key is shown for a function among those of the scopes asked for: the one of the highest layer, and within it the most specific one,
/// whose key runs the function.
static const ECSIBinding *ECSIKeys_FindFunction(const char *function, ECSIScopeFunction IsAsked, const char *asked)
{
    const ECSIBinding *best = nullptr;

    for (usz i = 0; i < arrlenu(KEYS.bindings); i++)
    {
        const ECSIBinding *binding = &KEYS.bindings[i];

        if (ECSIKeys_Runs(binding) && SDL_strcmp(binding->function, function) == 0 && IsAsked(binding->scope, asked) && (best == nullptr || binding->rank > best->rank) &&
            ECSIKeys_FindBinding(&binding->key, IsAsked, asked) == binding)
        {
            best = binding;
        }
    }

    return best;
}

/// @brief Checks whether another plugin binds a plugin's key in the same scope too, so neither runs until a higher layer binds the key (DESIGN 7.8).
static bool ECSIKeys_Clashes(const ECSIPanelBinding *binding)
{
    for (usz i = 0; i < arrlenu(KEYS.panelBindings); i++)
    {
        const ECSIPanelBinding *other = &KEYS.panelBindings[i];

        if (other->plugin != binding->plugin && other->key.placed == binding->key.placed && ECSIKeyboard_IsSame(&other->key, &binding->key) &&
            ECSIKeys_IsScope(other->scope, binding->scope))
        {
            return true;
        }
    }

    return false;
}

/// @brief Adds a binding whose key is read, with its rank.
static void ECSIKeys_AddBinding(ECSIBinding binding)
{
    ECSIBindingScope scope = binding.scope == nullptr                    ? ECSIBindingScope_Tool
                             : SDL_strchr(binding.scope, '.') == nullptr ? ECSIBindingScope_Plugin
                                                                         : ECSIBindingScope_PanelType;
    binding.rank = (u32)binding.layer * ECSIBindingScope_Count + (u32)scope + (binding.workspace ? 1 : 0);
    arrput(KEYS.bindings, binding);
}

/// @brief Adds a field of a keys table to the bindings: a key with a function's name or false, or the table of the keys of a scope. A key text that is not a key
/// combination is left out; it is reported when its table is checked. The data is a binding with what all of the table's have.
static void ECSIKeys_ReadField(const char *name, const ECSValue *field, void *userData)
{
    ECSIBinding binding = *(const ECSIBinding *)userData;
    ECSValueType type = ECSValue_GetType(field);

    if (type == ECSValueType_Table && binding.scope == nullptr)
    {
        binding.scope = name;
        ECSIValue_TableForEachField(field, ECSIKeys_ReadField, &binding);
    }
    else if ((type == ECSValueType_String || (type == ECSValueType_Bool && !ECSValue_GetBool(field, true))) && !ECSIKeyboard_Read(name, &binding.key))
    {
        binding.text = name;
        binding.function = ECSValue_GetString(field, nullptr);
        ECSIKeys_AddBinding(binding);
    }
}

/// @brief Adds the bindings of a keys table.
static void ECSIKeys_ReadTable(const ECSValue *keys, ECSIKeysLayer layer, bool workspace)
{
    ECSIBinding table = {.layer = layer, .workspace = workspace};
    ECSIValue_TableForEachField(keys, ECSIKeys_ReadField, &table);
}

/// @brief Makes a text of a key combination as the user's keyboard labels it. Free it with SDL_free.
static char *ECSIKeys_TextOf(const ECSIKey *key)
{
    char text[OPENECS_KEY_TEXT_SIZE] = "";
    ECSIKeyboard_Write(key, cs(text, sizeof(text)));
    return SDL_strdup(text);
}

static void ECSIKeys_FreePrefixKeys(void)
{
    for (usz i = 0; i < arrlenu(KEYS.prefixKeys); i++)
    {
        SDL_free(KEYS.prefixKeys[i].text);
        SDL_free(KEYS.prefixKeys[i].function);
    }

    arrfree(KEYS.prefixKeys);
}

/// @brief Lists the bindings after the prefix that run a function: every layer adds its keys to the ones of the layers below.
static void ECSIKeys_ReadPrefixKeys(void)
{
    ECSIKeys_FreePrefixKeys();

    for (usz i = 0; i < arrlenu(KEYS.bindings); i++)
    {
        const ECSIBinding *binding = &KEYS.bindings[i];

        if (!ECSIKeys_IsScope(binding->scope, OPENECS_KEYS_PREFIX) || !ECSIKeys_Runs(binding) || ECSIKeys_FindBinding(&binding->key, ECSIKeys_IsScope, OPENECS_KEYS_PREFIX) != binding)
        {
            continue;
        }

        ECSIKeyBinding key = {.key = binding->key.code, .modifiers = binding->key.modifiers, .text = ECSIKeys_TextOf(&binding->key), .function = SDL_strdup(binding->function)};

        if (key.text != nullptr && key.function != nullptr)
        {
            arrput(KEYS.prefixKeys, key);
            continue;
        }

        SDL_free(key.text);
        SDL_free(key.function);
    }
}

/// @brief Reads every binding again if the keys tables, the plugins' defaults, the current workspace or the keyboard layout changed (DESIGN 7.8).
static void ECSIKeys_ReadBindings(void)
{
    usz workspace = ECSILayout_GetCurrentIndex();
    const ECSValue *workspaceKeys = ECSILayout_GetWorkspaceKeys(workspace);

    // a workspace that goes takes its table with it, so the current one's table may change though its position stays
    if (!KEYS.tablesDirty && workspace == KEYS.tablesWorkspace && workspaceKeys == KEYS.tablesWorkspaceKeys)
    {
        return;
    }

    KEYS.tablesDirty = false;
    KEYS.tablesWorkspace = workspace;
    KEYS.tablesWorkspaceKeys = workspaceKeys;
    arrfree(KEYS.bindings);
    ECSIKeys_ReadTable(ECSISettings_GetKeys(ECSISettingsLayer_Core), ECSIKeysLayer_Default, false);

    // the plugins' keys are defaults too, after the core's file, whose keys win
    for (usz i = 0; i < arrlenu(KEYS.panelBindings); i++)
    {
        const ECSIPanelBinding *bound = &KEYS.panelBindings[i];
        ECSIKeys_AddBinding((ECSIBinding){.key = bound->key, .text = bound->text, .function = bound->function, .scope = bound->scope, .clash = ECSIKeys_Clashes(bound)});
    }

    ECSIKeys_ReadTable(KEYS.presetKeys, ECSIKeysLayer_Preset, false);
    ECSIKeys_ReadTable(workspaceKeys, ECSIKeysLayer_Preset, true);
    ECSIKeys_ReadTable(ECSISettings_GetKeys(ECSISettingsLayer_User), ECSIKeysLayer_User, false);
    ECSIKeys_ReadTable(ECSISettings_GetKeys(ECSISettingsLayer_Tool), ECSIKeysLayer_Tool, false);
    ECSIKeys_ReadPrefixKeys();
}

/// @brief Reports a binding whose key is not a key combination, or whose value is neither a function's name nor false; the data is the place the table comes from.
static void ECSIKeys_CheckInnerField(const char *name, const ECSValue *field, void *userData)
{
    ECSIKey key = {0};
    ECSValueType type = ECSValue_GetType(field);

    if (type != ECSValueType_String && (type != ECSValueType_Bool || ECSValue_GetBool(field, true)))
    {
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "The key '%s' in %s must run a function, by name, or be false.", name, (const char *)userData);
        return;
    }

    if (ECSIKeyboard_Read(name, &key))
    {
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "'%s' in the keys of %s is not a key combination.", name, (const char *)userData);
    }
}

/// @brief Reports a field of a keys table that never works: a bad binding, in the table or in the table of a scope.
static void ECSIKeys_CheckField(const char *name, const ECSValue *field, void *userData)
{
    if (ECSValue_GetType(field) != ECSValueType_Table)
    {
        ECSIKeys_CheckInnerField(name, field, userData);
    }
    else
    {
        ECSIValue_TableForEachField(field, ECSIKeys_CheckInnerField, userData);
    }
}

/// @brief Reports what a keys table holds that never works.
static void ECSIKeys_CheckKeys(const ECSValue *keys, const char *place)
{
    ECSIValue_TableForEachField(keys, ECSIKeys_CheckField, (void *)place);
}

/// @brief Reports a binding that runs a function its owner does not have, though the owner runs; recurses into tables of keys.
static void ECSIKeys_ReportField(const char *name, const ECSValue *field, void *userData)
{
    const char *function = ECSValue_GetString(field, nullptr);

    if (ECSValue_GetType(field) == ECSValueType_Table)
    {
        ECSIValue_TableForEachField(field, ECSIKeys_ReportField, userData);
    }
    else if (function != nullptr && ECSIServices_GetDescription(function) == nullptr && ECSIPlugins_OwnerRuns(function))
    {
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "The key '%s' in %s runs '%s', which does not exist.", name, (const char *)userData, function);
    }
}

/// @brief Checks whether a text may name something in braces for its key: a function that a key can run, or the core prefix.
static bool ECSIKeys_MayHaveKey(const char *name)
{
    return SDL_strcmp(name, OPENECS_KEYS_PREFIX_SETTING) == 0 || ECSIServices_IsBindable(name);
}

/// @brief Copies what stands in braces at a place of a text, such as canvas.clear of "{canvas.clear}".
/// @param retLength Gets its length in the text, with the braces.
/// @return The copy, which the caller frees, or nullptr if no braces start there.
static char *ECSIKeys_CopyBraced(const char *text, usz *retLength)
{
    const char *end = text[0] == '{' ? SDL_strchr(text, '}') : nullptr;
    *retLength = end != nullptr ? (usz)(end - text) + 1 : 0;
    return end != nullptr ? SDL_strndup(text + 1, *retLength - 2) : nullptr;
}

/// @brief Reports each name in braces of the preset's hint that is not a function a key can run, though its owner runs.
static void ECSIKeys_ReportHint(const char *hint)
{
    for (const char *open = SDL_strchr(hint, '{'); open != nullptr; open = SDL_strchr(open + 1, '{'))
    {
        usz length = 0;
        char *name = ECSIKeys_CopyBraced(open, &length);

        if (name != nullptr && !ECSIKeys_MayHaveKey(name) && ECSIPlugins_OwnerRuns(name))
        {
            SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "The preset's hint names '%s', which is not a function that a key can run.", name);
        }

        SDL_free(name);
    }
}

/// @brief Checks whether a scope's keys work where those of another scope do: the scope's own, the whole tool's, and in a panel type its plugin's.
static bool ECSIKeys_WorksWhere(const char *scope, const char *asked)
{
    return ECSIKeys_IsScope(scope, asked) || ECSIKeys_WorksFor(scope, asked);
}

/// @brief Makes the text of the key that a text shows for a function, or for the core prefix: the one that the menus show for the panel, else one that runs the function while a panel of another
/// type has focus.
/// @return The text, which the caller frees, or nullptr if no key runs the function.
static char *ECSIKeys_KeyOf(const char *name, ECSPanel panel)
{
    if (SDL_strcmp(name, OPENECS_KEYS_PREFIX_SETTING) == 0)
    {
        ECSIKeys_ReadPrefix();
        return ECSIKeys_TextOf(&KEYS.prefix);
    }

    char *text = ECSIKeys_PrefixTextOf(name);
    text = text != nullptr ? text : ECSIKeys_BoundTextOf(panel != nullptr ? panel->typeName : nullptr, name);
    const ECSIBinding *best = nullptr;

    for (usz i = 0; text == nullptr && i < arrlenu(KEYS.bindings); i++)
    {
        const ECSIBinding *binding = &KEYS.bindings[i];

        if (ECSIKeys_Runs(binding) && SDL_strcmp(binding->function, name) == 0 && (best == nullptr || binding->rank > best->rank) &&
            ECSIKeys_FindBinding(&binding->key, ECSIKeys_WorksWhere, binding->scope) == binding)
        {
            best = binding;
        }
    }

    return best != nullptr ? ECSIKeys_TextOf(&best->key) : text;
}

/// @brief Adds a part to a text, an stb_ds array.
static void ECSIKeys_AddText(char **text, const char *part)
{
    for (const char *rest = part; *rest != '\0'; rest++)
    {
        arrput(*text, *rest);
    }
}

/// @brief Adds what a text shows for a function that no key runs: its description, in quotes, as the menus and the list of keys name it.
static void ECSIKeys_AddKeyless(char **text, const char *function)
{
    const char *description = ECSIServices_GetDescription(function);
    ECSIKeys_AddText(text, "\"");
    ECSIKeys_AddText(text, description != nullptr ? description : function);
    ECSIKeys_AddText(text, "\"");
}

static void ECSIKeys_FreePanelBinding(ECSIPanelBinding *binding)
{
    SDL_free(binding->scope);
    SDL_free(binding->text);
    SDL_free(binding->function);
}

/// @brief Checks whether a binding runs its function somewhere that the keys of a scope work: where both scopes do, which is the narrower one's place, no other binding of the key wins. The keys
/// after the prefix have a place of their own.
static bool ECSIKeys_RunsWhere(const ECSIBinding *binding, const char *scope)
{
    bool prefix = ECSIKeys_IsScope(scope, OPENECS_KEYS_PREFIX);

    if (!ECSIKeys_Runs(binding) || ECSIKeys_IsScope(binding->scope, OPENECS_KEYS_PREFIX) != prefix)
    {
        return false;
    }

    if (prefix)
    {
        return ECSIKeys_FindBinding(&binding->key, ECSIKeys_IsScope, scope) == binding;
    }

    bool wider = ECSIKeys_WorksWhere(binding->scope, scope);
    return (wider || ECSIKeys_WorksWhere(scope, binding->scope)) && ECSIKeys_FindBinding(&binding->key, ECSIKeys_WorksWhere, wider ? scope : binding->scope) == binding;
}

/// @brief Marks ecs.prefix to be read again; the setting's Changed function.
static void ECSIKeys_PrefixChanged(void *data)
{
    (void)data;
    KEYS.prefixDirty = true;
}

/// @brief Fills an item of the list that ECSKey_List gives.
static SHUResult ECSIKeys_FillBinding(ECSValue *item, const ECSIBinding *binding, bool active)
{
    static const char *const LAYERS[] = {"default", "preset", "user", "tool"};
    ECSValue *field = nullptr;
    ECSValue_SetTable(item);
    SHU_ReturnResult(ECSValue_SetTableField(item, "key", &field));
    SHU_ReturnResult(ECSValue_SetString(field, binding->text));
    SHU_ReturnResult(ECSValue_SetTableField(item, "function", &field));

    if (binding->function != nullptr)
    {
        SHU_ReturnResult(ECSValue_SetString(field, binding->function));
    }
    else
    {
        ECSValue_SetBool(field, false);
    }

    if (binding->scope != nullptr)
    {
        SHU_ReturnResult(ECSValue_SetTableField(item, "scope", &field));
        SHU_ReturnResult(ECSValue_SetString(field, binding->scope));
    }

    SHU_ReturnResult(ECSValue_SetTableField(item, "layer", &field));
    SHU_ReturnResult(ECSValue_SetString(field, LAYERS[binding->layer]));
    SHU_ReturnResult(ECSValue_SetTableField(item, "workspace", &field));
    ECSValue_SetBool(field, binding->workspace);
    SHU_ReturnResult(ECSValue_SetTableField(item, "active", &field));
    ECSValue_SetBool(field, active);

    if (binding->clash)
    {
        SHU_ReturnResult(ECSValue_SetTableField(item, "clash", &field));
        ECSValue_SetBool(field, true);
    }

    return SHUResult_Ok;
}

#pragma endregion Source Only

SHUResult ECSIKeys_Initialize(void)
{
    ECSSettingDesc prefix = {
        .name = OPENECS_KEYS_PREFIX_SETTING,
        .type = ECSSettingType_Key,
        .description = "Prefix key chord pressed before core key bindings",
        .Changed = ECSIKeys_PrefixChanged,
    };

    SHU_ReturnResult(ECSISettings_DeclareCore(&prefix));

    KEYS.prefixDirty = true;
    KEYS.tablesDirty = true;
    ECSIKeys_ReadPrefix();
    ECSIKeys_CheckKeys(ECSISettings_GetKeys(ECSISettingsLayer_Core), "the core's settings file");
    ECSIKeys_CheckKeys(ECSISettings_GetKeys(ECSISettingsLayer_User), "the user's settings");
    ECSIKeys_CheckKeys(ECSISettings_GetKeys(ECSISettingsLayer_Tool), "the user's settings for this tool");
    return SHUResult_Ok;
}

SHUResult ECSIKeys_SetPreset(const ECSValue *keys)
{
    ECSValue_Destroy(&KEYS.presetKeys);
    ECSIKeys_CheckKeys(keys, "the preset");
    ECSIKeys_Changed();
    SHU_ReturnResult(ECSValue_Create(&KEYS.presetKeys));
    return ECSValue_Copy(KEYS.presetKeys, keys);
}

SHUResult ECSIKeys_SetWorkspace(usz index, const ECSValue *keys)
{
    if (keys != nullptr)
    {
        ECSIKeys_CheckKeys(keys, "a workspace");
    }

    ECSIKeys_Changed();
    return ECSILayout_SetWorkspaceKeys(index, keys);
}

void ECSIKeys_ReportUnknownFunctions(const char *hint)
{
    ECSIValue_TableForEachField(ECSISettings_GetKeys(ECSISettingsLayer_Core), ECSIKeys_ReportField, "the core's settings file");
    ECSIValue_TableForEachField(KEYS.presetKeys, ECSIKeys_ReportField, "the preset");
    ECSIValue_TableForEachField(ECSISettings_GetKeys(ECSISettingsLayer_User), ECSIKeys_ReportField, "the user's settings");
    ECSIValue_TableForEachField(ECSISettings_GetKeys(ECSISettingsLayer_Tool), ECSIKeys_ReportField, "the user's settings for this tool");

    for (usz i = 0; i < ECSWorkspace_GetCount(); i++)
    {
        ECSIValue_TableForEachField(ECSILayout_GetWorkspaceKeys(i), ECSIKeys_ReportField, "a workspace of the preset");
    }

    if (hint != nullptr)
    {
        ECSIKeys_ReportHint(hint);
    }
}

void ECSIKeys_RemovePlugin(ECSPlugin plugin)
{
    SDL_assert(plugin != nullptr);

    for (usz i = arrlenu(KEYS.panelBindings); i > 0; i--)
    {
        if (KEYS.panelBindings[i - 1].plugin == plugin)
        {
            ECSIKeys_FreePanelBinding(&KEYS.panelBindings[i - 1]);
            arrdel(KEYS.panelBindings, i - 1);
            ECSIKeys_Changed();
        }
    }
}

void ECSIKeys_LayoutChanged(void)
{
    for (usz i = 0; i < arrlenu(KEYS.panelBindings); i++)
    {
        (void)ECSIKeyboard_Read(KEYS.panelBindings[i].text, &KEYS.panelBindings[i].key);
    }

    KEYS.prefixDirty = true;
    ECSIKeys_Changed();
}

void ECSIKeys_Terminate(void)
{
    ECSIKeys_FreePrefixKeys();
    arrfree(KEYS.bindings);

    for (usz i = 0; i < arrlenu(KEYS.panelBindings); i++)
    {
        ECSIKeys_FreePanelBinding(&KEYS.panelBindings[i]);
    }

    arrfree(KEYS.panelBindings);
    ECSValue_Destroy(&KEYS.presetKeys);
    SDL_free(KEYS.text);
    SDL_free(KEYS.label);
    SDL_zero(KEYS);
}

const char *ECSIKeys_Find(u32 key, u32 modifiers, ECSPanel focus)
{
    ECSIKeys_ReadBindings();
    const ECSIBinding *binding = ECSIKeys_FindBinding(&(ECSIKey){.code = key, .modifiers = modifiers}, ECSIKeys_WorksFor, focus != nullptr ? focus->typeName : nullptr);
    return binding != nullptr && ECSIKeys_Runs(binding) ? binding->function : nullptr;
}

bool ECSIKeys_IsPrefix(u32 key, u32 modifiers)
{
    ECSIKeys_ReadPrefix();
    return ECSIKeyboard_IsSame(&KEYS.prefix, &(ECSIKey){.code = key, .modifiers = modifiers});
}

const ECSIKeyBinding *ECSIKeys_GetPrefixKeys(void)
{
    ECSIKeys_ReadBindings();
    return KEYS.prefixKeys;
}

char *ECSIKeys_PrefixTextOf(const char *function)
{
    SDL_assert(function != nullptr);

    ECSIKeys_ReadBindings();
    ECSIKeys_ReadPrefix();
    const ECSIBinding *binding = ECSIKeys_FindFunction(function, ECSIKeys_IsScope, OPENECS_KEYS_PREFIX);
    char *text = nullptr;

    if (binding != nullptr)
    {
        char prefix[OPENECS_KEY_TEXT_SIZE] = "";
        char key[OPENECS_KEY_TEXT_SIZE] = "";
        ECSIKeyboard_Write(&KEYS.prefix, cs(prefix, sizeof(prefix)));
        ECSIKeyboard_Write(&binding->key, cs(key, sizeof(key)));
        (void)SDL_asprintf(&text, "%s, %s", prefix, key);
    }

    return text;
}

char *ECSIKeys_BoundTextOf(const char *panelType, const char *function)
{
    SDL_assert(function != nullptr);

    ECSIKeys_ReadBindings();
    const ECSIBinding *binding = ECSIKeys_FindFunction(function, ECSIKeys_WorksFor, panelType);
    return binding != nullptr ? ECSIKeys_TextOf(&binding->key) : nullptr;
}

char *ECSIKeys_FillText(const char *text, ECSPanel panel)
{
    SDL_assert(text != nullptr);

    char *filled = nullptr; // stb_ds array

    for (const char *rest = text; *rest != '\0';)
    {
        usz length = 0;
        char *name = ECSIKeys_CopyBraced(rest, &length);

        // braces around anything else stay, such as those of a table in a text about code
        if (name == nullptr || !ECSIKeys_MayHaveKey(name))
        {
            SDL_free(name);
            arrput(filled, *rest);
            rest++;
            continue;
        }

        char *key = ECSIKeys_KeyOf(name, panel);
        const char *after = rest + length;

        if (key != nullptr)
        {
            ECSIKeys_AddText(&filled, key);
        }
        else if (rest > text && rest[-1] == '(' && *after == ')')
        {
            // the round brackets around it go too, and the space before them
            arrsetlen(filled, arrlenu(filled) - 1);
            arrsetlen(filled, arrlenu(filled) - (arrlenu(filled) > 0 && arrlast(filled) == ' ' ? 1 : 0));
            after++;
        }
        else if (rest > text || *after != '\0')
        {
            ECSIKeys_AddKeyless(&filled, name);
        }

        SDL_free(key);
        SDL_free(name);
        rest = after;
    }

    arrput(filled, '\0');
    char *made = SDL_strdup(filled);
    arrfree(filled);
    return made;
}

char *ECSIKeys_LabelOf(const char *keys, ECSPanel panel)
{
    SDL_assert(keys != nullptr);

    char *label = nullptr; // stb_ds array

    for (const char *part = keys; part != nullptr;)
    {
        const char *comma = SDL_strstr(part, ", ");
        char *written = SDL_strndup(part, comma != nullptr ? (usz)(comma - part) : SDL_strlen(part));
        char *text = written != nullptr ? ECSIKeys_FillText(written, panel) : nullptr;
        char combination[OPENECS_KEY_TEXT_SIZE] = "";
        ECSIKey key = {0};

        if (text != nullptr && !ECSIKeyboard_Read(text, &key))
        {
            ECSIKeyboard_Write(&key, cs(combination, sizeof(combination)));
        }

        // a function that no key runs leaves no gap among the others
        if (text != nullptr && text[0] != '\0')
        {
            ECSIKeys_AddText(&label, arrlenu(label) > 0 ? ", " : "");
            ECSIKeys_AddText(&label, combination[0] != '\0' ? combination : text);
        }

        SDL_free(written);
        SDL_free(text);
        part = comma != nullptr ? comma + 2 : nullptr;
    }

    arrput(label, '\0');
    char *made = label[0] != '\0' ? SDL_strdup(label) : nullptr;
    arrfree(label);
    return made;
}

SHUResult ECSKey_Bind(ECSPlugin plugin, const char *scope, const char *key, const char *function)
{
    ECSILog_CheckMainThread(SHUResult_ErrAssertion);
    ECSILog_Check(plugin != nullptr, SHUResult_ErrAssertion);
    ECSILog_Check(key != nullptr && function != nullptr, SHUResult_ErrAssertion);

    bool prefix = ECSIKeys_IsScope(scope, OPENECS_KEYS_PREFIX);

    // a plugin binds keys only for its own panel types, or all of them by its own name, and keys for the whole tool and after the prefix only for its own functions
    if (scope == nullptr && !ECSIPlugin_OwnsName(plugin, function))
    {
        (void)ECS_Check(nullptr, false, "Plugin '%s' binds a key for the whole tool to '%s', which is not one of its functions.", ECSIPlugin_GetName(plugin), function);
        return SHUResult_ErrAssertion;
    }

    if (scope != nullptr && !prefix && SDL_strcmp(scope, ECSIPlugin_GetName(plugin)) != 0 && !ECSIPlugin_OwnsName(plugin, scope))
    {
        (void)ECS_Check(nullptr, false, "Plugin '%s' binds a key for '%s', which is neither one of its panel types nor its own name.", ECSIPlugin_GetName(plugin), scope);
        return SHUResult_ErrAssertion;
    }

    if (prefix && !ECSIPlugin_OwnsName(plugin, function))
    {
        (void)ECS_Check(nullptr, false, "Plugin '%s' binds a key after the prefix to '%s', which is not one of its functions.", ECSIPlugin_GetName(plugin), function);
        return SHUResult_ErrAssertion;
    }

    ECSIPanelBinding binding = {.plugin = plugin};

    if (ECSIKeyboard_Read(key, &binding.key))
    {
        (void)ECS_Check(nullptr, false, "'%s' is not a key combination.", key);
        return SHUResult_ErrAssertion;
    }

    ECSIKeys_ReadPrefix();

    if (!prefix && ECSIKeyboard_IsSame(&binding.key, &KEYS.prefix))
    {
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "Plugin '%s' binds '%s', the core prefix; the binding is never triggered.", ECSIPlugin_GetName(plugin), key);
    }

    binding.scope = scope != nullptr ? SDL_strdup(scope) : nullptr;
    binding.text = SDL_strdup(key);
    binding.function = SDL_strdup(function);

    if ((scope != nullptr && binding.scope == nullptr) || binding.text == nullptr || binding.function == nullptr)
    {
        ECSIKeys_FreePanelBinding(&binding);
        return SHUResult_ErrAllocation;
    }

    arrput(KEYS.panelBindings, binding);
    ECSIKeys_Changed();

    // two plugins that give a key in one scope are an error: neither runs, until the preset or the user's settings say which (DESIGN 7.8)
    if (ECSIKeys_Clashes(&binding))
    {
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "Plugin '%s' binds '%s' %s to '%s', and another plugin binds it too; neither runs until the preset or the user's settings bind it.",
                     ECSIPlugin_GetName(plugin), key, prefix ? "after the prefix" : "for the whole tool", function);
    }

    return SHUResult_Ok;
}

SHUResult ECSKey_List(ECSValue *retList)
{
    ECSILog_CheckMainThread(SHUResult_ErrAssertion);
    ECSILog_Check(retList != nullptr, SHUResult_ErrAssertion);

    ECSIKeys_ReadBindings();
    ECSValue_SetTable(retList);

    for (usz i = 0; i < arrlenu(KEYS.bindings); i++)
    {
        const ECSIBinding *binding = &KEYS.bindings[i];
        ECSValue *item = nullptr;
        SHU_ReturnResult(ECSValue_AddListItem(retList, &item));
        SHU_ReturnResult(ECSIKeys_FillBinding(item, binding, !binding->clash && ECSIKeys_FindBinding(&binding->key, ECSIKeys_IsScope, binding->scope) == binding));
    }

    return SHUResult_Ok;
}

/// @brief Reads a key combination of a scope, as a plugin gives them. Anything else is a misuse.
/// @param retKey Gets the key combination.
/// @return Whether they are a key combination and a scope.
static bool ECSIKeys_CheckKey(const char *scope, const char *key, ECSIKey *retKey)
{
    return ECS_Check(nullptr, !ECSIKeyboard_Read(key, retKey), "'%s' is not a key combination, such as \"Ctrl+S\".", key) &&
           ECS_Check(nullptr, scope == nullptr || (scope[0] != '\0' && scope[0] != '.' && scope[SDL_strlen(scope) - 1] != '.'),
                     "A key's scope is nil for the whole tool, \"prefix\", a plugin, such as \"canvas\", or a panel type, such as \"canvas.view\"; not '%s'.",
                     scope != nullptr ? scope : "");
}

SHUResult ECSKey_ListUses(const char *scope, const char *key, ECSValue *retList)
{
    ECSILog_CheckMainThread(SHUResult_ErrAssertion);
    ECSILog_Check(key != nullptr, SHUResult_ErrAssertion);
    ECSILog_Check(retList != nullptr, SHUResult_ErrAssertion);

    ECSIKey pressed = {0};

    if (!ECSIKeys_CheckKey(scope, key, &pressed))
    {
        return SHUResult_ErrAssertion;
    }

    ECSIKeys_ReadBindings();
    ECSValue_SetTable(retList);

    for (usz i = 0; i < arrlenu(KEYS.bindings); i++)
    {
        const ECSIBinding *binding = &KEYS.bindings[i];

        if (ECSIKeyboard_IsSame(&binding->key, &pressed) && ECSIKeys_RunsWhere(binding, scope))
        {
            ECSValue *item = nullptr;
            SHU_ReturnResult(ECSValue_AddListItem(retList, &item));
            SHU_ReturnResult(ECSIKeys_FillBinding(item, binding, true));
        }
    }

    return SHUResult_Ok;
}

/// @brief Checks what a key of the user's is set to: a key combination, a scope and a function's name, false or nil. Anything else is a misuse.
static bool ECSIKeys_CheckSet(const char *scope, const char *key, const ECSValue *function)
{
    ECSIKey read = {0};
    ECSValueType type = ECSValue_GetType(function);

    return ECSIKeys_CheckKey(scope, key, &read) &&
           ECS_Check(nullptr, type == ECSValueType_String || type == ECSValueType_Nil || (type == ECSValueType_Bool && !ECSValue_GetBool(function, true)),
                     "A key is set to a function's name, false to remove it, or nil to take the user's binding away.");
}

SHUResult ECSKey_Set(const char *scope, const char *key, const ECSValue *function)
{
    ECSILog_CheckMainThread(SHUResult_ErrAssertion);
    ECSILog_Check(key != nullptr, SHUResult_ErrAssertion);

    if (!ECSIKeys_CheckSet(scope, key, function))
    {
        return SHUResult_ErrAssertion;
    }

    // the bindings point into the user's keys, so they are made again whatever the result
    ECSIKeys_Changed();

    // the tool's file wins over the file for every tool, so a key it already has is changed there; a reset takes it from both
    bool inTool = ECSISettings_HasKey(ECSISettingsLayer_Tool, scope, key);

    if (inTool)
    {
        SHU_ReturnResult(ECSISettings_SetKey(ECSISettingsLayer_Tool, scope, key, function));
    }

    return inTool && ECSValue_GetType(function) != ECSValueType_Nil ? SHUResult_Ok : ECSISettings_SetKey(ECSISettingsLayer_User, scope, key, function);
}

SHUResult ECSKey_SetForTool(const char *scope, const char *key, const ECSValue *function)
{
    ECSILog_CheckMainThread(SHUResult_ErrAssertion);
    ECSILog_Check(key != nullptr, SHUResult_ErrAssertion);

    if (!ECSIKeys_CheckSet(scope, key, function))
    {
        return SHUResult_ErrAssertion;
    }

    ECSIKeys_Changed();
    return ECSISettings_SetKey(ECSISettingsLayer_Tool, scope, key, function);
}

SHUResult ECSKey_ListFunctions(ECSValue *retList)
{
    ECSILog_CheckMainThread(SHUResult_ErrAssertion);
    ECSILog_Check(retList != nullptr, SHUResult_ErrAssertion);
    return ECSIServices_ListBindable(retList);
}

const char *ECSKey_GetLabel(const char *keys)
{
    ECSILog_CheckMainThread("");
    ECSILog_Check(keys != nullptr, "");

    // the keys may be the label that the last call gave
    char *label = ECSIKeys_LabelOf(keys, ECSIPlugin_GetCallingPanel());
    SDL_free(KEYS.label);
    KEYS.label = label;
    return label != nullptr ? label : "";
}

const char *ECSKey_GetText(const char *text)
{
    ECSILog_CheckMainThread("");
    ECSILog_Check(text != nullptr, "");

    char *filled = ECSIKeys_FillText(text, ECSIPlugin_GetCallingPanel());
    SDL_free(KEYS.text);
    KEYS.text = filled;
    return filled != nullptr ? filled : "";
}
