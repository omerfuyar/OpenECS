#include "runtime/Settings.h"

#include "base/Keyboard.h"
#include "base/Log.h"
#include "base/Lua.h"
#include "runtime/Events.h"

#include "SDL3/SDL.h"
#include "stb/stbSDL3.h"

#pragma region Source Only

/// @brief The user's settings files, in OpenECS's folder for every tool and in the tool's folder for the tool (DESIGN 12.3, 16).
#define OPENECS_SETTINGS_USER_FILE "settings.lua"

/// @brief Room for what a setting's value must be, in a message; a longer list of choices is cut.
#define OPENECS_SETTING_RULE_SIZE 320

/// @brief What a value of each setting type must be, for messages.
static const char *const OPENECS_SETTING_TYPE_TEXTS[] = {
    [ECSSettingType_Bool] = "true or false",
    [ECSSettingType_Integer] = "a whole number",
    [ECSSettingType_Number] = "a number",
    [ECSSettingType_String] = "a text",
    [ECSSettingType_Choice] = "one of these texts:",
    [ECSSettingType_Key] = "a key combination, such as \"Ctrl+Shift+P\"",
    [ECSSettingType_List] = "a list",
    [ECSSettingType_Table] = "a table",
    [ECSSettingType_Color] = "a colour, such as \"#18191C\" or \"#18191CFF\"",
    [ECSSettingType_Path] = "a text that names a file",
    [ECSSettingType_Folder] = "a text that names a folder",
};

/// @brief A declared setting.
typedef struct ECSISetting
{
    char *name;
    char *description;
    ECSSettingType type;
    bool hidden;
    ECSPlugin owner; // nullptr for the core
    u64 order;       // the order of its declaration among all, as the map loses it when a plugin's settings are removed
    ECSValue *defaultValue;
    char **choices; // stb_ds array; choice settings only
    bool limited;   // integer and number settings: min and max hold
    f64 min;
    f64 max;
    f64 step;              // integer and number settings; 0 if the description gives none
    const ECSValue *value; // the value in effect: the default, or a value of a layer
    ECSISettingsLayer layer;
    u32 reported;  // bits, by layer, of the layers whose value was reported as one the setting does not take, so each is said once
    char *refused; // why the highest value of a layer above the one in effect is not taken, or nullptr
    ECSSettingCheckFunction Check;
    ECSSettingChangedFunction Changed;
    void *data;
} ECSISetting;

/// @brief Names of the layers, for explanations; the core and plugin layers hold defaults.
static const char *const OPENECS_SETTINGS_LAYER_NAMES[ECSISettingsLayer_Count] = {"default", "default", "theme", "preset", "user", "tool", "run"};

/// @brief The theme whose values core settings take as defaults when the core's settings file gives none, and that "system" means when the system prefers no theme.
#define OPENECS_SETTINGS_DEFAULT_THEME "dark"

/// @brief Names of the setting types, for explanations, in the order of ECSSettingType.
static const char *const OPENECS_SETTING_TYPE_NAMES[] = {"bool", "integer", "number", "string", "choice", "key", "list", "table", "color", "path", "folder"};

/// @brief Copies fields of a table into another, while its fields are walked.
typedef struct ECSISettingsCopier
{
    ECSValue *target;
    SHUResult result;
} ECSISettingsCopier;

static struct
{
    struct
    {
        char *key; // the setting's own copy of its name
        ECSISetting *value;
    } *settings;                               // stb_ds hash map
    u64 declared;                              // how many settings were declared, those removed too
    ECSValue *layers[ECSISettingsLayer_Count]; // tables of setting names and values; the core's, the user's and the tool's are their files' whole tables
    char *paths[ECSISettingsLayer_Count];      // the file of each of those layers, or nullptr
    bool unread[ECSISettingsLayer_Count];      // the user's or the tool's file is there but cannot be read, so it is never written over
    ECSValue *themes;                          // the themes of the settings files, by name: tables of setting names and values
    char *theme;                               // the name of the theme in the theme layer, or nullptr before one is chosen
    ECSValue *plugins;                         // list of extra plugin names
    ECSISetting **changed;                     // stb_ds array of settings whose owners are not told yet
    struct
    {
        char *key; // the theme colour's name, such as "textDim"
        ECSColor value;
    } *colors;        // stb_ds hash map with copied keys: the colour settings, parsed, made again when one changes
    bool colorsStale; // a colour setting changed since colors was made
    char *refusal;    // why a setting was last not set to a value, or nullptr
    bool checking;    // a setting's Check runs
} SETTINGS = {0};

/// @brief Compares two settings by when they were declared, for SDL_qsort.
static int SDLCALL ECSISetting_CompareOrder(const void *left, const void *right)
{
    u64 first = (*(ECSISetting *const *)left)->order;
    u64 second = (*(ECSISetting *const *)right)->order;
    return (first > second) - (first < second);
}

/// @brief Checks that a number is within a setting's limits; every number is when it has none, and none is that is no number, NaN.
static bool ECSISetting_IsWithin(const ECSISetting *setting, const ECSValue *value)
{
    f64 number = ECSValue_GetNumber(value, 0.0);
    return !setting->limited || (number >= setting->min && number <= setting->max);
}

/// @brief Checks that a value has the type of a setting, and is one of its choices or within its limits.
static bool ECSISetting_KeepsRule(const ECSISetting *setting, const ECSValue *value)
{
    ECSValueType type = ECSValue_GetType(value);

    switch (setting->type)
    {
    case ECSSettingType_Bool:
        return type == ECSValueType_Bool;
    case ECSSettingType_Integer:
        return ECSIValue_IsInteger(value) && ECSISetting_IsWithin(setting, value);
    case ECSSettingType_Number:
        return (type == ECSValueType_Integer || type == ECSValueType_Number) && ECSISetting_IsWithin(setting, value);
    case ECSSettingType_String:
    case ECSSettingType_Path:
    case ECSSettingType_Folder:
        return type == ECSValueType_String;
    case ECSSettingType_Key:
    {
        ECSIKey key = {0};
        return type == ECSValueType_String && ECSIKeyboard_Read(ECSValue_GetString(value, ""), &key) == SHUResult_Ok;
    }
    case ECSSettingType_Color:
    {
        u32 color = 0;
        return type == ECSValueType_String && ECSIColor_ParseHex(ECSValue_GetString(value, ""), &color);
    }
    case ECSSettingType_Choice:
        for (usz i = 0; type == ECSValueType_String && i < arrlenu(setting->choices); i++)
        {
            if (SDL_strcmp(setting->choices[i], ECSValue_GetString(value, "")) == 0)
            {
                return true;
            }
        }

        return false;
    case ECSSettingType_List:
    case ECSSettingType_Table:
        return type == ECSValueType_Table;
    }

    return false;
}

/// @brief Writes what a setting's value must be for a message, with its choices or its limits, such as "a number from 0.5 to 3".
static void ECSISetting_WriteRule(const ECSISetting *setting, SHUSlice retText)
{
    SDL_strlcpy(retText.data, OPENECS_SETTING_TYPE_TEXTS[setting->type], retText.size);

    for (usz i = 0; i < arrlenu(setting->choices); i++)
    {
        SDL_strlcat(retText.data, i == 0 ? " " : ", ", retText.size);
        SDL_strlcat(retText.data, setting->choices[i], retText.size);
    }

    // 14 digits show a limit as it was written, such as 0.1 or 1000000
    char limits[64] = "";

    if (setting->limited && SDL_isinf(setting->max))
    {
        (void)SDL_snprintf(limits, sizeof(limits), ", %.14g or more", setting->min);
    }
    else if (setting->limited && SDL_isinf(setting->min))
    {
        (void)SDL_snprintf(limits, sizeof(limits), ", %.14g or less", setting->max);
    }
    else if (setting->limited)
    {
        (void)SDL_snprintf(limits, sizeof(limits), " from %.14g to %.14g", setting->min, setting->max);
    }

    SDL_strlcat(retText.data, limits, retText.size);
}

/// @brief Checks that a setting takes a value: that it keeps the setting's rule, and then the owner's own check (DESIGN 12.1).
/// @param retWhy Why the setting does not take it, to free with SDL_free; nullptr when it does, or without memory.
static bool ECSISetting_Takes(const ECSISetting *setting, const ECSValue *value, char **retWhy)
{
    *retWhy = nullptr;

    if (!ECSISetting_KeepsRule(setting, value))
    {
        char rule[OPENECS_SETTING_RULE_SIZE];
        ECSISetting_WriteRule(setting, cs(rule, sizeof(rule)));
        (void)SDL_asprintf(retWhy, "it must be %s", rule);
        return false;
    }

    if (setting->Check == nullptr)
    {
        return true;
    }

    const char *why = nullptr;
    ECSICallback callback;
    SETTINGS.checking = true;
    ECSIPlugin_Enter(&callback, setting->owner, nullptr, ECSICallbackType_Plugin);
    bool taken = setting->Check(value, setting->data, &why);
    (void)ECSIPlugin_Leave(&callback);
    SETTINGS.checking = false;

    if (!taken)
    {
        *retWhy = SDL_strdup(why != nullptr ? why : "it is not one that the setting takes");
    }

    return taken;
}

/// @brief Reports a value that a setting does not take.
/// @param file The file that gave the value, or nullptr if a plugin did.
/// @param why Why the setting does not take it, or nullptr without memory.
static void ECSISetting_ReportValue(const ECSISetting *setting, const char *file, const char *why)
{
    SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "The value of '%s'%s%s%s is ignored: %s.", setting->name, file == nullptr ? "" : " in '", file == nullptr ? "" : file, file == nullptr ? "" : "'", why == nullptr ? "out of memory" : why);
}

/// @brief Finds the value in effect of a setting: the highest layer that sets it to a value it takes, or the default.
static void ECSISetting_Resolve(ECSISetting *setting)
{
    SETTINGS.colorsStale = SETTINGS.colorsStale || setting->type == ECSSettingType_Color;
    SDL_free(setting->refused);
    setting->refused = nullptr;

    for (i32 layer = ECSISettingsLayer_Run; layer >= ECSISettingsLayer_Theme; layer--)
    {
        const ECSValue *value = ECSValue_GetTableField(SETTINGS.layers[layer], setting->name);

        if (value == nullptr)
        {
            continue;
        }

        char *why = nullptr;

        if (ECSISetting_Takes(setting, value, &why))
        {
            setting->value = value;
            setting->layer = (ECSISettingsLayer)layer;
            return;
        }

        // said once, as every value in effect is found again whenever a setting is set
        if ((setting->reported & (1U << layer)) == 0)
        {
            setting->reported |= 1U << layer;
            ECSISetting_ReportValue(setting, SETTINGS.paths[layer], why);
        }

        if (setting->refused == nullptr)
        {
            setting->refused = why;
        }
        else
        {
            SDL_free(why);
        }
    }

    setting->value = setting->defaultValue;
    setting->layer = setting->owner == nullptr ? ECSISettingsLayer_Core : ECSISettingsLayer_Plugin;
}

static void ECSISetting_Free(ECSISetting *setting)
{
    for (usz i = 0; i < arrlenu(setting->choices); i++)
    {
        SDL_free(setting->choices[i]);
    }

    arrfree(setting->choices);
    ECSValue_Destroy(&setting->defaultValue);
    SDL_free(setting->name);
    SDL_free(setting->description);
    SDL_free(setting->refused);
    SDL_free(setting);
}

/// @brief Sets a new setting's default from its description, whose choices the setting has already.
static SHUResult ECSISetting_SetDefault(ECSISetting *setting, const ECSSettingDesc *desc)
{
    SHU_ReturnResult(ECSValue_Create(&setting->defaultValue));

    if (desc->defaultValue != nullptr)
    {
        return ECSValue_Copy(setting->defaultValue, desc->defaultValue);
    }

    switch (desc->type)
    {
    case ECSSettingType_Bool:
        ECSValue_SetBool(setting->defaultValue, desc->defaultBool);
        return SHUResult_Ok;
    case ECSSettingType_Integer:
        ECSValue_SetInteger(setting->defaultValue, desc->defaultInteger);
        return SHUResult_Ok;
    case ECSSettingType_Number:
        ECSValue_SetNumber(setting->defaultValue, desc->defaultNumber);
        return SHUResult_Ok;
    case ECSSettingType_String:
    case ECSSettingType_Path:
    case ECSSettingType_Folder:
    case ECSSettingType_Key:
    case ECSSettingType_Color:
        return ECSValue_SetString(setting->defaultValue, desc->defaultString == nullptr ? "" : desc->defaultString);
    case ECSSettingType_Choice:
        // the first choice is the default if the description names none
        return ECSValue_SetString(setting->defaultValue, desc->defaultString == nullptr ? setting->choices[0] : desc->defaultString);
    case ECSSettingType_List:
    case ECSSettingType_Table:
        ECSValue_SetTable(setting->defaultValue);
        return SHUResult_Ok;
    }

    return SHUResult_ErrBadData;
}

/// @brief Checks whether a setting's description gives limits: both 0 are none, and so are two open sides, which are infinite.
static bool ECSISettings_IsLimited(const ECSSettingDesc *desc)
{
    return (desc->min != 0.0 || desc->max != 0.0) && !(SDL_isinf(desc->min) && SDL_isinf(desc->max));
}

/// @brief Finds what is wrong with the type, the choices, the limits and the step of a setting's description (DESIGN 12.1).
/// @return The problem, for a message, or nullptr if there is none.
static const char *ECSISettings_FindProblem(const ECSSettingDesc *desc)
{
    if ((u32)desc->type > ECSSettingType_Folder)
    {
        return "its type is none of ECSSettingType's";
    }

    bool hasChoices = desc->choices != nullptr && desc->choices[0] != nullptr;

    if ((desc->type == ECSSettingType_Choice) != hasChoices)
    {
        return hasChoices ? "only a choice has choices" : "a choice needs choices";
    }

    bool limited = ECSISettings_IsLimited(desc);

    if (desc->type != ECSSettingType_Integer && desc->type != ECSSettingType_Number)
    {
        return limited || desc->step != 0.0 ? "only an integer or a number has a min, a max and a step" : nullptr;
    }

    // written so that a NaN, which compares as false, is a problem too
    if (limited && !(desc->min < desc->max))
    {
        return "its min must be below its max";
    }

    if (!(desc->step >= 0.0))
    {
        return "its step must be above 0";
    }

    bool whole = SDL_floor(desc->min) == desc->min && SDL_floor(desc->max) == desc->max && SDL_floor(desc->step) == desc->step;
    return desc->type == ECSSettingType_Integer && !whole ? "an integer's min, max and step must be whole numbers" : nullptr;
}

/// @brief Declares a setting for the core or a plugin; the caller has checked the name.
static SHUResult ECSISettings_Declare(ECSPlugin owner, const ECSSettingDesc *desc)
{
    if (!ECS_Check(nullptr, !SETTINGS.checking, "Setting '%s' is not declared: a setting's check declares none.", desc->name))
    {
        return SHUResult_ErrAssertion;
    }

    if (!ECS_Check(nullptr, shget(SETTINGS.settings, desc->name) == nullptr, "Setting '%s' is already declared.", desc->name))
    {
        return SHUResult_ErrAssertion;
    }

    const char *problem = ECSISettings_FindProblem(desc);

    if (problem != nullptr)
    {
        (void)ECS_Check(nullptr, false, "Setting '%s' is not declared: %s.", desc->name, problem);
        return SHUResult_ErrAssertion;
    }

    ECSISetting *setting = SDL_calloc(1, sizeof(ECSISetting));

    if (setting == nullptr)
    {
        return SHUResult_ErrAllocation;
    }

    setting->name = SDL_strdup(desc->name);
    setting->description = SDL_strdup(desc->description == nullptr ? "" : desc->description);
    setting->type = desc->type;
    setting->hidden = desc->hidden;
    setting->limited = ECSISettings_IsLimited(desc);
    setting->min = desc->min;
    setting->max = desc->max;
    setting->step = desc->step;
    setting->owner = owner;
    setting->order = SETTINGS.declared++;
    setting->Check = desc->Check;
    setting->Changed = desc->Changed;
    setting->data = desc->data;

    if (setting->name == nullptr || setting->description == nullptr)
    {
        ECSISetting_Free(setting);
        return SHUResult_ErrAllocation;
    }

    for (usz i = 0; desc->choices != nullptr && desc->choices[i] != nullptr; i++)
    {
        char *choice = SDL_strdup(desc->choices[i]);

        if (choice == nullptr)
        {
            ECSISetting_Free(setting);
            return SHUResult_ErrAllocation;
        }

        arrput(setting->choices, choice);
    }

    SHU_ReturnResult(ECSISetting_SetDefault(setting, desc), ECSISetting_Free(setting););

    // a key or a colour without a default is empty, which is neither; a number without one is 0, which its limits may leave out
    bool empty = desc->defaultValue == nullptr && desc->defaultString == nullptr && (desc->type == ECSSettingType_Key || desc->type == ECSSettingType_Color);

    if (!empty && !ECSISetting_KeepsRule(setting, setting->defaultValue))
    {
        char rule[OPENECS_SETTING_RULE_SIZE];
        ECSISetting_WriteRule(setting, cs(rule, sizeof(rule)));
        (void)ECS_Check(nullptr, false, "The default of setting '%s' must be %s.", desc->name, rule);
        ECSISetting_Free(setting);
        return SHUResult_ErrAssertion;
    }

    shput(SETTINGS.settings, setting->name, setting);
    ECSISetting_Resolve(setting);
    return SHUResult_Ok;
}

/// @brief Adds a setting to those whose owners are told of a change. It is there once, however often it changes until then.
static void ECSISettings_AddChanged(ECSISetting *setting)
{
    for (usz i = 0; i < arrlenu(SETTINGS.changed); i++)
    {
        if (SETTINGS.changed[i] == setting)
        {
            return;
        }
    }

    arrput(SETTINGS.changed, setting);
}

static void ECSISettings_CopyField(const char *name, const ECSValue *field, void *userData)
{
    ECSISettingsCopier *copier = userData;
    ECSValue *copy = nullptr;

    if (!copier->result)
    {
        copier->result = ECSValue_SetTableField(copier->target, name, &copy);
        copier->result = copier->result ? copier->result : ECSValue_Copy(copy, field);
    }
}

/// @brief Makes a layer an empty table.
static SHUResult ECSISettings_ClearLayer(ECSISettingsLayer layer)
{
    ECSValue_Destroy(&SETTINGS.layers[layer]);
    SHU_ReturnResult(ECSValue_Create(&SETTINGS.layers[layer]));
    ECSValue_SetTable(SETTINGS.layers[layer]);
    return SHUResult_Ok;
}

/// @brief Adds the plugins that a part of a user file names.
static SHUResult ECSISettings_ReadPlugins(const ECSValue *part)
{
    const ECSValue *plugins = ECSValue_GetTableField(part, "plugins");

    for (usz i = 0; i < ECSValue_GetListCount(plugins); i++)
    {
        const char *name = ECSValue_GetString(ECSValue_GetListItem(plugins, i), nullptr);
        ECSValue *item = nullptr;

        if (name != nullptr)
        {
            SHU_ReturnResult(ECSValue_AddListItem(SETTINGS.plugins, &item));
            SHU_ReturnResult(ECSValue_SetString(item, name));
        }
    }

    return SHUResult_Ok;
}

/// @brief Merges a theme into the themes, while the themes of a settings file are walked: a theme of the same name gets the fields of the new one, which win.
static void ECSISettings_MergeTheme(const char *name, const ECSValue *field, void *userData)
{
    ECSISettingsCopier *copier = userData;
    ECSValue *target = (ECSValue *)ECSValue_GetTableField(copier->target, name);

    if (copier->result)
    {
        return;
    }

    if (ECSValue_GetType(field) == ECSValueType_Table && ECSValue_GetType(target) == ECSValueType_Table)
    {
        ECSISettingsCopier inner = {.target = target, .result = SHUResult_Ok};
        ECSIValue_TableForEachField(field, ECSISettings_CopyField, &inner);
        copier->result = inner.result;
        return;
    }

    ECSISettings_CopyField(name, field, copier);
}

/// @brief Merges a table of themes into the themes: a theme of the same name gets its values, which win.
static SHUResult ECSISettings_MergeThemes(const ECSValue *themes)
{
    if (SETTINGS.themes == nullptr)
    {
        SHU_ReturnResult(ECSValue_Create(&SETTINGS.themes));
        ECSValue_SetTable(SETTINGS.themes);
    }

    ECSISettingsCopier copier = {.target = SETTINGS.themes, .result = SHUResult_Ok};
    ECSIValue_TableForEachField(themes, ECSISettings_MergeTheme, &copier);
    return copier.result;
}

/// @brief Adds the themes a part of a settings file names to the themes: a theme of the same name gets its values, which win.
static SHUResult ECSISettings_ReadThemes(const ECSValue *part)
{
    return ECSISettings_MergeThemes(ECSValue_GetTableField(part, "themes"));
}

/// @brief Reads what a layer's file holds beside its settings and its keys, which stay in its table: its plugins and themes add to the others.
static SHUResult ECSISettings_ReadPart(ECSISettingsLayer layer)
{
    SHU_ReturnResult(ECSISettings_ReadPlugins(SETTINGS.layers[layer]));
    return ECSISettings_ReadThemes(SETTINGS.layers[layer]);
}

/// @brief Reads one of the user's settings files into its layer. A missing file, or one that cannot be read, gives an empty layer; one that cannot be read is
/// reported, and marked so it is never written over.
/// @param layer ECSISettingsLayer_User or ECSISettingsLayer_Tool, whose path is known by now, or nullptr when there is no folder for it.
static SHUResult ECSISettings_ReadUserFile(ECSISettingsLayer layer)
{
    const char *path = SETTINGS.paths[layer];
    SHU_ReturnResult(ECSISettings_ClearLayer(layer));

    if (path == nullptr || !SDL_GetPathInfo(path, nullptr))
    {
        return SHUResult_Ok;
    }

    SHUResult result = ECSILua_ReadData(path, SETTINGS.layers[layer]);

    // a file that cannot be read is already reported, and skipped; it is kept as it is, for the user to fix
    if (result == SHUResult_ErrFile || result == SHUResult_ErrBadData)
    {
        SETTINGS.unread[layer] = true;
        return ECSISettings_ClearLayer(layer);
    }

    return result ? result : ECSISettings_ReadPart(layer);
}

/// @brief Adds a field of an explanation, copied from a value.
static SHUResult ECSISettings_ExplainField(ECSValue *explanation, const char *name, const ECSValue *value)
{
    ECSValue *field = nullptr;
    SHU_ReturnResult(ECSValue_SetTableField(explanation, name, &field));
    return ECSValue_Copy(field, value);
}

/// @brief Adds a text field of an explanation.
static SHUResult ECSISettings_ExplainText(ECSValue *explanation, const char *name, const char *text)
{
    ECSValue *field = nullptr;
    SHU_ReturnResult(ECSValue_SetTableField(explanation, name, &field));
    return ECSValue_SetString(field, text);
}

/// @brief Adds a number field of an explanation, if the setting gives it.
static SHUResult ECSISettings_ExplainNumber(ECSValue *explanation, const char *name, bool given, f64 number)
{
    ECSValue *field = nullptr;

    if (given)
    {
        SHU_ReturnResult(ECSValue_SetTableField(explanation, name, &field));
        ECSValue_SetNumber(field, number);
    }

    return SHUResult_Ok;
}

static ECSISetting *ECSISettings_Find(const char *name)
{
    // shget would allocate a map that is missing
    return SETTINGS.settings == nullptr ? nullptr : shget(SETTINGS.settings, name);
}

/// @brief Reports a field of a layer that is not a declared setting; the data is the layer's file.
static void ECSISettings_ReportField(const char *name, const ECSValue *field, void *userData)
{
    (void)field;

    if (ECSISettings_Find(name) == nullptr && ECSIPlugins_OwnerRuns(name))
    {
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "'%s' in '%s' is not a declared setting; it is kept.", name, (const char *)userData);
    }
}

#pragma endregion Source Only

SHUResult ECSISettings_Initialize(const char *corePath, const ECSValue *presetSettings, const ECSValue *presetThemes, const char *presetPath, const char *userFolder, const char *toolFolder)
{
    SDL_assert(corePath != nullptr);
    SDL_assert(presetPath != nullptr);

    SETTINGS.paths[ECSISettingsLayer_Core] = SDL_strdup(corePath);

    if (SETTINGS.paths[ECSISettingsLayer_Core] == nullptr)
    {
        return SHUResult_ErrAllocation;
    }

    SHU_ReturnResult(ECSValue_Create(&SETTINGS.plugins));
    ECSValue_SetTable(SETTINGS.plugins);

    // the core's settings file is required: the core's settings have no other values; like a user file, it may name plugins that every tool loads
    SHU_ReturnResult(ECSISettings_ClearLayer(ECSISettingsLayer_Core));
    SHU_ReturnResult(ECSILua_ReadData(corePath, SETTINGS.layers[ECSISettingsLayer_Core]));
    SHU_ReturnResult(ECSISettings_ReadPart(ECSISettingsLayer_Core));
    SHU_ReturnResult(ECSISettings_SetPreset(presetSettings, presetThemes, presetPath));

    if ((userFolder != nullptr && SDL_asprintf(&SETTINGS.paths[ECSISettingsLayer_User], "%s%s", userFolder, OPENECS_SETTINGS_USER_FILE) < 0) ||
        (toolFolder != nullptr && SDL_asprintf(&SETTINGS.paths[ECSISettingsLayer_Tool], "%s%s", toolFolder, OPENECS_SETTINGS_USER_FILE) < 0))
    {
        return SHUResult_ErrAllocation;
    }

    // without a folder for OpenECS, as in a test, these layers are empty, and a change lasts until the program exits, as the run's do
    SHU_ReturnResult(ECSISettings_ClearLayer(ECSISettingsLayer_Run));
    SHU_ReturnResult(ECSISettings_ReadUserFile(ECSISettingsLayer_User));
    return ECSISettings_ReadUserFile(ECSISettingsLayer_Tool);
}

SHUResult ECSISettings_SetPreset(const ECSValue *presetSettings, const ECSValue *presetThemes, const char *presetPath)
{
    SDL_assert(presetPath != nullptr);
    SDL_assert(shlenu(SETTINGS.settings) == 0);

    ECSValue_Destroy(&SETTINGS.layers[ECSISettingsLayer_Preset]);
    SDL_free(SETTINGS.paths[ECSISettingsLayer_Preset]);
    SETTINGS.paths[ECSISettingsLayer_Preset] = SDL_strdup(presetPath);

    SHU_ReturnResult(ECSValue_Create(&SETTINGS.layers[ECSISettingsLayer_Preset]));
    SHU_ReturnResult(ECSValue_Copy(SETTINGS.layers[ECSISettingsLayer_Preset], presetSettings));
    SHU_ReturnResult(ECSISettings_MergeThemes(presetThemes));
    SHU_ReturnResult(ECSISettings_ReadThemes(SETTINGS.layers[ECSISettingsLayer_User]));
    SHU_ReturnResult(ECSISettings_ReadThemes(SETTINGS.layers[ECSISettingsLayer_Tool]));
    return SETTINGS.paths[ECSISettingsLayer_Preset] == nullptr ? SHUResult_ErrAllocation : SHUResult_Ok;
}

bool ECSIColor_ParseHex(const char *text, u32 *retColor)
{
    SDL_assert(text != nullptr);
    SDL_assert(retColor != nullptr);

    usz length = SDL_strlen(text);
    u32 parts[4] = {0, 0, 0, 0xFF};

    if ((length != 7 && length != 9) || text[0] != '#')
    {
        return false;
    }

    for (usz i = 1; i < length; i++)
    {
        if (!SDL_isxdigit((unsigned char)text[i]))
        {
            return false;
        }
    }

    for (usz i = 0; 2 * i + 1 < length; i++)
    {
        char pair[3] = {text[2 * i + 1], text[2 * i + 2], '\0'};
        parts[i] = (u32)SDL_strtoul(pair, nullptr, 16);
    }

    *retColor = parts[3] << 24 | parts[0] << 16 | parts[1] << 8 | parts[2];
    return true;
}

/// @brief Adds a theme's name to the array that userData points to.
static void ECSISettings_AddThemeName(const char *name, const ECSValue *value, void *userData)
{
    (void)value;
    const char ***names = userData;
    arrput(*names, name);
}

void ECSISettings_ThemeNames(const char ***names)
{
    ECSIValue_TableForEachField(SETTINGS.themes, ECSISettings_AddThemeName, names);
}

void ECSISettings_ApplyTheme(void)
{
    // ecs.theme comes from the layers above the defaults, as its value in effect does, or else from the core's settings file
    const ECSISettingsLayer layers[] = {ECSISettingsLayer_Run, ECSISettingsLayer_Tool, ECSISettingsLayer_User, ECSISettingsLayer_Preset, ECSISettingsLayer_Core};
    const char *chosen = nullptr;

    for (usz i = 0; i < SDL_arraysize(layers) && chosen == nullptr; i++)
    {
        chosen = ECSValue_GetString(ECSValue_GetTableField(SETTINGS.layers[layers[i]], "ecs.theme"), nullptr);
    }

    // "system", or a name that no theme has, follows the system's theme
    const char *name = SDL_GetSystemTheme() == SDL_SYSTEM_THEME_LIGHT ? "light" : OPENECS_SETTINGS_DEFAULT_THEME;

    if (chosen != nullptr && SDL_strcmp(chosen, "system") != 0 && ECSValue_GetTableField(SETTINGS.themes, chosen) != nullptr)
    {
        name = chosen;
    }

    if (SETTINGS.theme != nullptr && SDL_strcmp(SETTINGS.theme, name) == 0)
    {
        return;
    }

    char *copy = SDL_strdup(name);
    ECSValue *layer = nullptr;

    if (copy == nullptr || ECSValue_Create(&layer) || ECSValue_Copy(layer, ECSValue_GetTableField(SETTINGS.themes, name)))
    {
        SDL_free(copy);
        ECSValue_Destroy(&layer);
        return;
    }

    ECSValue_Destroy(&SETTINGS.layers[ECSISettingsLayer_Theme]);
    SETTINGS.layers[ECSISettingsLayer_Theme] = layer;
    SDL_free(SETTINGS.paths[ECSISettingsLayer_Theme]);
    SETTINGS.paths[ECSISettingsLayer_Theme] = SDL_strdup(SETTINGS.paths[ECSISettingsLayer_Core]);
    SDL_free(SETTINGS.theme);
    SETTINGS.theme = copy;

    // the settings whose value came from the old theme, or comes from the new one, may have changed; one whose value is of a layer above has not
    for (usz i = 0; i < shlenu(SETTINGS.settings); i++)
    {
        ECSISetting *setting = SETTINGS.settings[i].value;
        bool wasThemed = setting->layer == ECSISettingsLayer_Theme;

        if (setting->layer > ECSISettingsLayer_Theme || (!wasThemed && ECSValue_GetTableField(SETTINGS.layers[ECSISettingsLayer_Theme], setting->name) == nullptr))
        {
            continue;
        }

        ECSISetting_Resolve(setting);

        if (wasThemed || setting->layer == ECSISettingsLayer_Theme)
        {
            ECSISettings_AddChanged(setting);
        }
    }
    SDL_LogDebug(SDL_LOG_CATEGORY_APPLICATION, "The theme is '%s'.", name);
}

/// @brief Parses every core colour setting, ecs.colorTextDim as "textDim", into the map of the theme's colours.
static void ECSISettings_ParseColors(void)
{
    shfree(SETTINGS.colors);
    sh_new_strdup(SETTINGS.colors);
    usz prefix = SDL_strlen("ecs.color");

    for (usz i = 0; i < shlenu(SETTINGS.settings); i++)
    {
        const ECSISetting *setting = SETTINGS.settings[i].value;
        const char *name = SETTINGS.settings[i].key;
        ECSColor color = 0;

        if (setting->type != ECSSettingType_Color || SDL_strncmp(name, "ecs.color", prefix) != 0 || name[prefix] == '\0' ||
            !ECSIColor_ParseHex(ECSValue_GetString(setting->value, ""), &color))
        {
            continue;
        }

        char *key = SDL_strdup(name + prefix);

        if (key != nullptr)
        {
            key[0] = (char)SDL_tolower((unsigned char)key[0]);
            shput(SETTINGS.colors, key, color);
            SDL_free(key);
        }
    }

    SETTINGS.colorsStale = false;
}

bool ECSColor_Parse(const char *text, ECSColor *retColor)
{
    ECSILog_CheckMainThread(false);
    ECSILog_Check(text != nullptr, false);
    ECSILog_Check(retColor != nullptr, false);

    if (text[0] == '#')
    {
        return ECSIColor_ParseHex(text, retColor);
    }

    // a colour of the theme is the core's colour setting of that name: "textDim" is ecs.colorTextDim
    // the theme's colours are kept parsed by name, as panels name them at each draw call
    if (SETTINGS.colorsStale || SETTINGS.colors == nullptr)
    {
        ECSISettings_ParseColors();
    }

    ptrdiff_t index = shgeti(SETTINGS.colors, text);

    if (index < 0)
    {
        return false;
    }

    *retColor = SETTINGS.colors[index].value;
    return true;
}

void ECSIColor_Format(ECSColor color, char retText[OPENECS_COLOR_TEXT_SIZE])
{
    SDL_snprintf(retText, OPENECS_COLOR_TEXT_SIZE, "#%02X%02X%02X%02X", (color >> 16) & 0xFF, (color >> 8) & 0xFF, color & 0xFF, color >> 24);
}

ECSColor ECSIColor_Premultiply(ECSColor color)
{
    u32 alpha = color >> 24;
    u32 red = ((color >> 16) & 0xFF) * alpha / 255;
    u32 green = ((color >> 8) & 0xFF) * alpha / 255;
    u32 blue = (color & 0xFF) * alpha / 255;
    return alpha << 24 | red << 16 | green << 8 | blue;
}

ECSColor ECSIColor_Unpremultiply(ECSColor color)
{
    u32 alpha = color >> 24;

    if (alpha == 0 || alpha == 0xFF)
    {
        return color;
    }

    u32 red = SDL_min(((color >> 16) & 0xFF) * 255 / alpha, 255u);
    u32 green = SDL_min(((color >> 8) & 0xFF) * 255 / alpha, 255u);
    u32 blue = SDL_min((color & 0xFF) * 255 / alpha, 255u);
    return alpha << 24 | red << 16 | green << 8 | blue;
}

bool ECSISettings_PeekBool(const char *name, bool fallback)
{
    for (i32 layer = ECSISettingsLayer_Count - 1; layer >= 0; layer--)
    {
        const ECSValue *value = ECSValue_GetTableField(SETTINGS.layers[layer], name);

        if (ECSValue_GetType(value) == ECSValueType_Bool)
        {
            return ECSValue_GetBool(value, fallback);
        }
    }

    return fallback;
}

const char *ECSISettings_GetRefusal(void)
{
    return SETTINGS.refusal;
}

void ECSISettings_Terminate(void)
{
    for (usz i = 0; i < shlenu(SETTINGS.settings); i++)
    {
        ECSISetting_Free(SETTINGS.settings[i].value);
    }

    for (usz i = 0; i < ECSISettingsLayer_Count; i++)
    {
        ECSValue_Destroy(&SETTINGS.layers[i]);
        SDL_free(SETTINGS.paths[i]);
    }

    shfree(SETTINGS.settings);
    shfree(SETTINGS.colors);
    arrfree(SETTINGS.changed);
    ECSValue_Destroy(&SETTINGS.plugins);
    ECSValue_Destroy(&SETTINGS.themes);
    SDL_free(SETTINGS.theme);
    SDL_free(SETTINGS.refusal);
    SDL_zero(SETTINGS);
}

SHUResult ECSISettings_DeclareCore(const ECSSettingDesc *desc)
{
    SDL_assert(desc != nullptr);
    SDL_assert(desc->name != nullptr && SDL_strncmp(desc->name, "ecs.", 4) == 0);

    // the colours of the core's interface have their values in the themes
    const ECSValue *value = ECSValue_GetTableField(SETTINGS.layers[ECSISettingsLayer_Core], desc->name);
    value = value != nullptr ? value : ECSValue_GetTableField(ECSValue_GetTableField(SETTINGS.themes, OPENECS_SETTINGS_DEFAULT_THEME), desc->name);

    if (value == nullptr)
    {
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "The core's settings file '%s' has no value for '%s'.", SETTINGS.paths[ECSISettingsLayer_Core], desc->name);
        return SHUResult_ErrBadData;
    }

    ECSSettingDesc valued = *desc;
    valued.defaultValue = value;
    return ECSISettings_Declare(nullptr, &valued);
}

void ECSISettings_RemovePlugin(ECSPlugin plugin)
{
    SDL_assert(plugin != nullptr);

    // backwards, because shdel moves the last setting into the hole
    for (usz i = shlenu(SETTINGS.settings); i > 0; i--)
    {
        ECSISetting *setting = SETTINGS.settings[i - 1].value;

        if (setting->owner == plugin)
        {
            // a removed setting is not told about changes any more
            for (usz j = arrlenu(SETTINGS.changed); j > 0; j--)
            {
                if (SETTINGS.changed[j - 1] == setting)
                {
                    arrdel(SETTINGS.changed, j - 1);
                }
            }

            (void)shdel(SETTINGS.settings, setting->name);
            ECSISetting_Free(setting);
        }
    }
}

const ECSValue *ECSISettings_GetKeys(ECSISettingsLayer layer)
{
    SDL_assert(layer < ECSISettingsLayer_Count);

    return ECSValue_GetTableField(SETTINGS.layers[layer], "keys");
}

bool ECSISettings_DeliverChanges(void)
{
    bool changed = arrlenu(SETTINGS.changed) > 0;

    // an owner may set settings again, also the one it is told of; those are told in this call too
    while (arrlenu(SETTINGS.changed) > 0)
    {
        ECSISetting *setting = SETTINGS.changed[0];
        arrdel(SETTINGS.changed, 0);

        if (setting->Changed != nullptr)
        {
            ECSICallback callback;
            ECSIPlugin_Enter(&callback, setting->owner, nullptr, ECSICallbackType_Plugin);
            setting->Changed(setting->data);
            (void)ECSIPlugin_Leave(&callback);
        }

        // every plugin may hear it, as the owner is told only of its own settings
        ECSValue *value = nullptr;
        ECSValue *field = nullptr;

        if (ECSValue_Create(&value) == SHUResult_Ok && ECSValue_SetTableField(value, "name", &field) == SHUResult_Ok && ECSValue_SetString(field, setting->name) == SHUResult_Ok)
        {
            ECSIEvents_EmitCore("ecs.settingChanged", value);
        }

        ECSValue_Destroy(&value);
    }

    arrfree(SETTINGS.changed);
    return changed;
}

void ECSISettings_ReportUndeclared(void)
{
    for (usz i = 0; i < ECSISettingsLayer_Count; i++)
    {
        ECSIValue_TableForEachField(SETTINGS.layers[i], ECSISettings_ReportField, SETTINGS.paths[i]);
    }
}

const ECSValue *ECSISettings_GetPlugins(void)
{
    return SETTINGS.plugins;
}

SHUResult ECSSetting_Declare(ECSPlugin plugin, const ECSSettingDesc *desc)
{
    ECSILog_CheckMainThread(SHUResult_ErrAssertion);
    ECSILog_Check(plugin != nullptr, SHUResult_ErrAssertion);
    ECSILog_Check(desc != nullptr, SHUResult_ErrAssertion);

    // the description gives the local name, and the setting is known by its full name
    char *name = nullptr;
    SHU_ReturnResult(ECSIPlugin_MakeFullName(plugin, desc->name, &name));

    ECSSettingDesc named = *desc;
    named.name = name;
    SHUResult result = ECSISettings_Declare(plugin, &named);
    SDL_free(name);
    return result;
}

const ECSValue *ECSSetting_Get(const char *name)
{
    ECSILog_CheckMainThread(nullptr);
    ECSILog_Check(name != nullptr, nullptr);

    ECSISetting *setting = ECSISettings_Find(name);
    return setting == nullptr ? nullptr : setting->value;
}

void ECSISettings_DropInvalid(ECSValue *settings)
{
    SDL_assert(settings != nullptr);

    for (usz i = 0; i < shlenu(SETTINGS.settings); i++)
    {
        const ECSISetting *setting = SETTINGS.settings[i].value;
        const ECSValue *value = ECSValue_GetTableField(settings, setting->name);

        if (value != nullptr && !ECSISetting_KeepsRule(setting, value))
        {
            ECSIValue_RemoveTableField(settings, setting->name);
        }
    }
}

/// @brief Writes a layer's file after a change of its table. Without a folder for OpenECS, the change lasts until the program exits; so it does when the file
/// could not be read, as writing it would lose what the user wrote, and in the run's layer, which has no file.
/// @param what What changed, such as a setting's name, for the warning.
static SHUResult ECSISettings_WriteLayer(ECSISettingsLayer layer, const char *what)
{
    const char *path = SETTINGS.paths[layer];

    if (path == nullptr)
    {
        return SHUResult_Ok;
    }

    if (SETTINGS.unread[layer])
    {
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "'%s' could not be read, so '%s' is not saved in it and lasts until OpenECS exits. Correct the file first.", path, what);
        return SHUResult_Ok;
    }

    return ECSILua_WriteData(path, SETTINGS.layers[layer]);
}

/// @brief Finds a setting to change, and checks that it takes the new value; a name that no setting has, and a value it does not take, are reported.
/// @param value The new value, or nil.
/// @param retSetting The setting.
/// @return SHUResult_Ok, SHUResult_ErrNotFound or SHUResult_ErrBadData.
static SHUResult ECSISettings_FindToChange(const char *name, const ECSValue *value, ECSISetting **retSetting)
{
    if (!ECS_Check(nullptr, !SETTINGS.checking, "Setting '%s' is not set: a setting's check sets none.", name))
    {
        return SHUResult_ErrAssertion;
    }

    ECSISetting *setting = ECSISettings_Find(name);

    if (setting == nullptr)
    {
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "Setting '%s' is not declared.", name);
        return SHUResult_ErrNotFound;
    }

    SDL_free(SETTINGS.refusal);
    SETTINGS.refusal = nullptr;

    if (ECSValue_GetType(value) != ECSValueType_Nil && !ECSISetting_Takes(setting, value, &SETTINGS.refusal))
    {
        ECSISetting_ReportValue(setting, nullptr, SETTINGS.refusal);
        return SHUResult_ErrBadData;
    }

    *retSetting = setting;
    return SHUResult_Ok;
}

/// @brief Sets a field of a table to a copy of a value, which may be the field itself or a part of it.
static SHUResult ECSISettings_SetField(ECSValue *table, const char *name, const ECSValue *value)
{
    ECSValue *copy = nullptr;
    ECSValue *field = nullptr;
    SHU_ReturnResult(ECSValue_Create(&copy));
    SHUResult result = ECSValue_Copy(copy, value);
    result = result ? result : ECSValue_SetTableField(table, name, &field);
    result = result ? result : ECSValue_Copy(field, copy);
    ECSValue_Destroy(&copy);
    return result;
}

/// @brief Changes a setting in a layer, tells its owner if the value in effect really changed, and writes the layer's file.
/// @param layer ECSISettingsLayer_User, ECSISettingsLayer_Tool or ECSISettingsLayer_Run.
/// @param value A value that the setting takes, or nil to take the setting out of the layer, so the value of the layers below applies.
static SHUResult ECSISettings_Change(ECSISetting *setting, ECSISettingsLayer layer, const ECSValue *value)
{
    ECSValue *table = SETTINGS.layers[layer];
    bool reset = ECSValue_GetType(value) == ECSValueType_Nil;

    if (reset && ECSValue_GetTableField(table, setting->name) == nullptr)
    {
        return SHUResult_Ok;
    }

    ECSValue *old = nullptr;
    SHU_ReturnResult(ECSValue_Create(&old));
    SHUResult result = ECSValue_Copy(old, setting->value);

    if (reset)
    {
        ECSIValue_RemoveTableField(table, setting->name);
    }
    else
    {
        result = result ? result : ECSISettings_SetField(table, setting->name, value);
    }

    ECSISetting_Resolve(setting);

    if (!result && !ECSIValue_Equal(old, setting->value))
    {
        ECSISettings_AddChanged(setting);
    }

    ECSValue_Destroy(&old);
    return result ? result : ECSISettings_WriteLayer(layer, setting->name);
}

SHUResult ECSSetting_Set(const char *name, const ECSValue *value)
{
    ECSILog_CheckMainThread(SHUResult_ErrAssertion);
    ECSILog_Check(name != nullptr, SHUResult_ErrAssertion);

    ECSISetting *setting = nullptr;
    SHU_ReturnResult(ECSISettings_FindToChange(name, value, &setting));

    // the tool's file wins over the file for every tool, so a setting it already has is changed there; a reset takes it from both
    bool inTool = ECSValue_GetTableField(SETTINGS.layers[ECSISettingsLayer_Tool], name) != nullptr;

    if (inTool)
    {
        SHU_ReturnResult(ECSISettings_Change(setting, ECSISettingsLayer_Tool, value));
    }

    return inTool && ECSValue_GetType(value) != ECSValueType_Nil ? SHUResult_Ok : ECSISettings_Change(setting, ECSISettingsLayer_User, value);
}

SHUResult ECSSetting_SetForTool(const char *name, const ECSValue *value)
{
    ECSILog_CheckMainThread(SHUResult_ErrAssertion);
    ECSILog_Check(name != nullptr, SHUResult_ErrAssertion);

    ECSISetting *setting = nullptr;
    SHU_ReturnResult(ECSISettings_FindToChange(name, value, &setting));
    return ECSISettings_Change(setting, ECSISettingsLayer_Tool, value);
}

SHUResult ECSSetting_SetForRun(const char *name, const ECSValue *value)
{
    ECSILog_CheckMainThread(SHUResult_ErrAssertion);
    ECSILog_Check(name != nullptr, SHUResult_ErrAssertion);

    ECSISetting *setting = nullptr;
    SHU_ReturnResult(ECSISettings_FindToChange(name, value, &setting));
    return ECSISettings_Change(setting, ECSISettingsLayer_Run, value);
}

/// @brief Gets a table field, and makes it a table first if it is not one.
static SHUResult ECSISettings_GetOrMakeTable(ECSValue *table, const char *name, ECSValue **retTable)
{
    ECSValue *field = (ECSValue *)ECSValue_GetTableField(table, name);

    if (ECSValue_GetType(field) != ECSValueType_Table)
    {
        SHU_ReturnResult(ECSValue_SetTableField(table, name, &field));
        ECSValue_SetTable(field);
    }

    *retTable = field;
    return SHUResult_Ok;
}

/// @brief A key looked for in a table of keys.
typedef struct ECSISettingsKeySearch
{
    ECSIKey key;
    const char *name; // the field's name, once it is found
} ECSISettingsKeySearch;

/// @brief Compares a field of a table of keys with the key looked for, while the fields are walked. A combination may be written in several ways, such as "Shift+Ctrl+S".
static void ECSISettings_CompareKey(const char *name, const ECSValue *field, void *userData)
{
    (void)field;

    ECSISettingsKeySearch *search = userData;
    ECSIKey key = {0};

    if (search->name == nullptr && !ECSIKeyboard_Read(name, &key) && key.placed == search->key.placed && ECSIKeyboard_IsSame(&key, &search->key))
    {
        search->name = name;
    }
}

/// @brief Finds a key in a table of keys.
/// @param table The table, or nullptr.
/// @return The key as the table writes it, or nullptr if the table does not have it.
static const char *ECSISettings_FindKey(const ECSValue *table, const char *key)
{
    ECSISettingsKeySearch search = {0};

    if (!ECSIKeyboard_Read(key, &search.key))
    {
        ECSIValue_TableForEachField(table, ECSISettings_CompareKey, &search);
    }

    return search.name;
}

/// @brief Gets the table of a scope's keys in a layer: the layer's keys table itself for the whole tool, or its table named after the scope.
/// @return The table, or nullptr if the layer has none.
static ECSValue *ECSISettings_GetScopeKeys(ECSISettingsLayer layer, const char *scope)
{
    const ECSValue *keys = ECSISettings_GetKeys(layer);
    return (ECSValue *)(scope == nullptr ? keys : ECSValue_GetTableField(keys, scope));
}

bool ECSISettings_HasKey(ECSISettingsLayer layer, const char *scope, const char *key)
{
    SDL_assert(key != nullptr);
    return ECSISettings_FindKey(ECSISettings_GetScopeKeys(layer, scope), key) != nullptr;
}

SHUResult ECSISettings_SetKey(ECSISettingsLayer layer, const char *scope, const char *key, const ECSValue *value)
{
    SDL_assert(layer == ECSISettingsLayer_User || layer == ECSISettingsLayer_Tool);
    SDL_assert(key != nullptr);

    // a key that the file has already keeps the way it is written there
    ECSValue *table = ECSISettings_GetScopeKeys(layer, scope);
    const char *name = ECSISettings_FindKey(table, key);

    if (ECSValue_GetType(value) == ECSValueType_Nil)
    {
        if (name == nullptr)
        {
            return SHUResult_Ok;
        }

        ECSIValue_RemoveTableField(table, name);
    }
    else
    {
        SHU_ReturnResult(ECSISettings_GetOrMakeTable(SETTINGS.layers[layer], "keys", &table));
        SHU_ReturnResult(scope == nullptr ? SHUResult_Ok : ECSISettings_GetOrMakeTable(table, scope, &table));
        SHU_ReturnResult(ECSISettings_SetField(table, name != nullptr ? name : key, value));
    }

    return ECSISettings_WriteLayer(layer, key);
}

SHUResult ECSSetting_List(ECSValue *retList)
{
    ECSILog_CheckMainThread(SHUResult_ErrAssertion);
    ECSILog_Check(retList != nullptr, SHUResult_ErrAssertion);

    ECSValue_SetTable(retList);
    ECSISetting **settings = nullptr;

    for (usz i = 0; i < shlenu(SETTINGS.settings); i++)
    {
        arrput(settings, SETTINGS.settings[i].value);
    }

    SDL_qsort(settings, arrlenu(settings), sizeof(ECSISetting *), ECSISetting_CompareOrder);

    for (usz i = 0; i < arrlenu(settings); i++)
    {
        ECSValue *item = nullptr;
        SHU_ReturnResult(ECSValue_AddListItem(retList, &item), arrfree(settings););
        SHU_ReturnResult(ECSValue_SetString(item, settings[i]->name), arrfree(settings););
    }

    arrfree(settings);
    return SHUResult_Ok;
}

SHUResult ECSSetting_Explain(const char *name, ECSValue *retExplanation)
{
    ECSILog_CheckMainThread(SHUResult_ErrAssertion);
    ECSILog_Check(name != nullptr, SHUResult_ErrAssertion);
    ECSILog_Check(retExplanation != nullptr, SHUResult_ErrAssertion);

    ECSISetting *setting = ECSISettings_Find(name);

    if (setting == nullptr)
    {
        return SHUResult_ErrNotFound;
    }

    ECSValue_SetTable(retExplanation);
    SHU_ReturnResult(ECSISettings_ExplainText(retExplanation, "name", setting->name));
    SHU_ReturnResult(ECSISettings_ExplainText(retExplanation, "type", OPENECS_SETTING_TYPE_NAMES[setting->type]));
    SHU_ReturnResult(ECSISettings_ExplainText(retExplanation, "description", setting->description));
    SHU_ReturnResult(ECSISettings_ExplainText(retExplanation, "owner", setting->owner == nullptr ? "ecs" : ECSIPlugin_GetName(setting->owner)));
    ECSValue *hiddenField = nullptr;
    SHU_ReturnResult(ECSValue_SetTableField(retExplanation, "hidden", &hiddenField));
    ECSValue_SetBool(hiddenField, setting->hidden);
    SHU_ReturnResult(ECSISettings_ExplainField(retExplanation, "value", setting->value));
    SHU_ReturnResult(ECSISettings_ExplainField(retExplanation, "default", setting->defaultValue));
    SHU_ReturnResult(ECSISettings_ExplainNumber(retExplanation, "min", setting->limited && !SDL_isinf(setting->min), setting->min));
    SHU_ReturnResult(ECSISettings_ExplainNumber(retExplanation, "max", setting->limited && !SDL_isinf(setting->max), setting->max));
    SHU_ReturnResult(ECSISettings_ExplainNumber(retExplanation, "step", setting->step > 0.0, setting->step));
    SHU_ReturnResult(ECSISettings_ExplainText(retExplanation, "layer", OPENECS_SETTINGS_LAYER_NAMES[setting->layer]));

    if (SETTINGS.paths[setting->layer] != nullptr)
    {
        SHU_ReturnResult(ECSISettings_ExplainText(retExplanation, "file", SETTINGS.paths[setting->layer]));
    }

    if (setting->refused != nullptr)
    {
        SHU_ReturnResult(ECSISettings_ExplainText(retExplanation, "refused", setting->refused));
    }

    ECSValue *choices = nullptr;

    for (usz i = 0; i < arrlenu(setting->choices); i++)
    {
        ECSValue *item = nullptr;
        SHU_ReturnResult(choices == nullptr ? ECSValue_SetTableField(retExplanation, "choices", &choices) : SHUResult_Ok);
        SHU_ReturnResult(ECSValue_AddListItem(choices, &item));
        SHU_ReturnResult(ECSValue_SetString(item, setting->choices[i]));
    }

    ECSValue *layers = nullptr;
    SHU_ReturnResult(ECSValue_SetTableField(retExplanation, "layers", &layers));
    ECSValue_SetTable(layers);
    SHU_ReturnResult(ECSISettings_ExplainField(layers, "default", setting->defaultValue));

    for (i32 layer = ECSISettingsLayer_Theme; layer < ECSISettingsLayer_Count; layer++)
    {
        const ECSValue *value = ECSValue_GetTableField(SETTINGS.layers[layer], setting->name);

        if (value != nullptr)
        {
            SHU_ReturnResult(ECSISettings_ExplainField(layers, OPENECS_SETTINGS_LAYER_NAMES[layer], value));
        }
    }

    return SHUResult_Ok;
}
