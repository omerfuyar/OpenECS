#include "runtime/Settings.h"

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
    ECSValue *defaultValue;
    char **choices; // stb_ds array; choice settings only
    bool limited;   // integer and number settings: min and max hold
    f64 min;
    f64 max;
    f64 step;              // integer and number settings; 0 if the description gives none
    const ECSValue *value; // the value in effect: the default, or a value of a layer
    ECSISettingsLayer layer;
    u32 reported; // bits, by layer, of the layers whose value was reported as one the setting does not take, so each is said once
    ECSSettingChangedFunction Changed;
    void *data;
} ECSISetting;

/// @brief Names of the layers, for explanations; the core and plugin layers hold defaults.
static const char *const OPENECS_SETTINGS_LAYER_NAMES[ECSISettingsLayer_Count] = {"default", "default", "theme", "preset", "user", "run"};

/// @brief The theme whose values core settings take as defaults when the core's settings file gives none, and that "system" means when the system prefers no theme.
#define OPENECS_SETTINGS_DEFAULT_THEME "dark"

/// @brief Names of the setting types, for explanations, in the order of ECSSettingType.
static const char *const OPENECS_SETTING_TYPE_NAMES[] = {"bool", "integer", "number", "string", "choice", "key", "list", "table", "color", "path", "folder"};

/// @brief Copies fields of a table into another, while its fields are walked.
typedef struct ECSISettingsCopier
{
    ECSValue *target;
    SHUResult result;
    const char *leftOut; // a field's name that is not copied, or nullptr
} ECSISettingsCopier;

static struct
{
    struct
    {
        char *key; // the setting's own copy of its name
        ECSISetting *value;
    } *settings;                               // stb_ds hash map, in declaration order
    ECSValue *layers[ECSISettingsLayer_Count]; // the core, theme, preset and user layers: tables of setting names and values
    ECSValue *themes;                          // the themes of the settings files, by name: tables of setting names and values
    char *theme;                               // the name of the theme in the theme layer, or nullptr before one is chosen
    char *paths[ECSISettingsLayer_Count];      // the file of each of those layers
    ECSValue *plugins;                         // list of extra plugin names
    ECSValue *keys[ECSISettingsLayer_Count];   // the core's and the user's keys tables
    ECSValue *userFile;                        // the user's settings file for every tool, which ECSSetting_Set changes and writes
    ECSValue *toolFile;                        // the user's settings file for this tool, which wins over userFile in the user layer (DESIGN 12.3)
    char *toolPath;                            // toolFile's path, or nullptr; the user layer's path is userFile's
    bool userFileUnread;                       // the user's settings file is there but cannot be read, so it is never written over
    bool toolFileUnread;                       // so is the tool's
    ECSISetting **changed;                     // stb_ds array of settings whose owners are not told yet
    struct
    {
        char *key; // the theme colour's name, such as "textDim"
        ECSColor value;
    } *colors;        // stb_ds hash map with copied keys: the colour settings, parsed, made again when one changes
    bool colorsStale; // a colour setting changed since colors was made
} SETTINGS = {0};

/// @brief Gets the file that gives a setting its value in a layer: in the user layer, the tool's file when it has the setting (DESIGN 12.3).
/// @return The path, or nullptr if the layer has no file.
static const char *ECSISettings_GetFile(ECSISettingsLayer layer, const char *name)
{
    if (layer == ECSISettingsLayer_User && SETTINGS.toolPath != nullptr && ECSValue_GetTableField(SETTINGS.toolFile, name) != nullptr)
    {
        return SETTINGS.toolPath;
    }

    return SETTINGS.paths[layer];
}

/// @brief Checks that a number is within a setting's limits; every number is when it has none, and none is that is no number, NaN.
static bool ECSISetting_IsWithin(const ECSISetting *setting, const ECSValue *value)
{
    f64 number = ECSValue_GetNumber(value, 0.0);
    return !setting->limited || (number >= setting->min && number <= setting->max);
}

/// @brief Checks that a value has the type of a setting, and is one of its choices or within its limits.
static bool ECSISetting_Check(const ECSISetting *setting, const ECSValue *value)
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
        u32 key = 0;
        u32 modifiers = 0;
        return type == ECSValueType_String && ECSISettings_ParseKey(ECSValue_GetString(value, ""), &key, &modifiers) == SHUResult_Ok;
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

/// @brief Reports a value that a setting does not take.
/// @param file The file that gave the value, or nullptr if a plugin did.
static void ECSISetting_ReportValue(const ECSISetting *setting, const char *file)
{
    char rule[OPENECS_SETTING_RULE_SIZE];
    ECSISetting_WriteRule(setting, cs(rule, sizeof(rule)));

    SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "Setting '%s'%s%s%s must be %s; that value is ignored.", setting->name, file == nullptr ? "" : " in '", file == nullptr ? "" : file, file == nullptr ? "" : "'", rule);
}

/// @brief Finds the value in effect of a setting: the highest layer that sets it to a value it takes, or the default.
static void ECSISetting_Resolve(ECSISetting *setting)
{
    SETTINGS.colorsStale = SETTINGS.colorsStale || setting->type == ECSSettingType_Color;

    for (i32 layer = ECSISettingsLayer_Run; layer >= ECSISettingsLayer_Theme; layer--)
    {
        const ECSValue *value = ECSValue_GetTableField(SETTINGS.layers[layer], setting->name);

        if (value == nullptr)
        {
            continue;
        }

        if (ECSISetting_Check(setting, value))
        {
            setting->value = value;
            setting->layer = (ECSISettingsLayer)layer;
            return;
        }

        // said once, as every value in effect is found again whenever a setting is set
        if ((setting->reported & (1U << layer)) == 0)
        {
            setting->reported |= 1U << layer;
            ECSISetting_ReportValue(setting, ECSISettings_GetFile((ECSISettingsLayer)layer, setting->name));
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
    SDL_free(setting);
}

/// @brief Sets a new setting's default from its description.
static SHUResult ECSISetting_SetDefault(ECSISetting *setting, const ECSSettingDesc *desc)
{
    SHU_ReturnResult(ECSValue_Create(&setting->defaultValue));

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
        return ECSValue_SetString(setting->defaultValue, desc->defaultString == nullptr ? "" : desc->defaultString);
    case ECSSettingType_Key:
    case ECSSettingType_Color:
        SHU_ReturnResult(ECSValue_SetString(setting->defaultValue, desc->defaultString == nullptr ? "" : desc->defaultString));

        // a core setting's default comes from the core's settings file, and is checked there
        if (desc->defaultString != nullptr && !ECSISetting_Check(setting, setting->defaultValue))
        {
            (void)ECS_Check(nullptr, false, "The default of setting '%s' must be %s.", desc->name, OPENECS_SETTING_TYPE_TEXTS[desc->type]);
            return SHUResult_ErrAssertion;
        }

        return SHUResult_Ok;
    case ECSSettingType_Choice:
        for (const char *const *choice = desc->choices; *choice != nullptr; choice++)
        {
            char *copy = SDL_strdup(*choice);

            if (copy == nullptr)
            {
                return SHUResult_ErrAllocation;
            }

            arrput(setting->choices, copy);
        }

        // the first choice is the default if the description names none
        SHU_ReturnResult(ECSValue_SetString(setting->defaultValue, desc->defaultString == nullptr ? setting->choices[0] : desc->defaultString));

        if (!ECSISetting_Check(setting, setting->defaultValue))
        {
            (void)ECS_Check(nullptr, false, "The default of setting '%s' is not one of its choices.", desc->name);
            return SHUResult_ErrAssertion;
        }

        return SHUResult_Ok;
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

/// @brief Finds what is wrong with the limits and the step of a setting's description (DESIGN 12.1).
/// @return The problem, for a message, or nullptr if there is none.
static const char *ECSISettings_FindLimitProblem(const ECSSettingDesc *desc)
{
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
/// @param defaultValue The default as a value, or nullptr to take it from the description.
static SHUResult ECSISettings_Declare(ECSPlugin owner, const ECSSettingDesc *desc, const ECSValue *defaultValue)
{
    if (desc->type > ECSSettingType_Folder || (desc->type == ECSSettingType_Choice && (desc->choices == nullptr || desc->choices[0] == nullptr)))
    {
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "Setting '%s' has an invalid type or no choices.", desc->name);
        return SHUResult_ErrBadData;
    }

    const char *problem = ECSISettings_FindLimitProblem(desc);

    if (problem != nullptr)
    {
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "Setting '%s' is not declared: %s.", desc->name, problem);
        return SHUResult_ErrBadData;
    }

    if (shget(SETTINGS.settings, desc->name) != nullptr)
    {
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "Setting '%s' is already declared.", desc->name);
        return SHUResult_ErrBadData;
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
    setting->Changed = desc->Changed;
    setting->data = desc->data;

    if (setting->name == nullptr || setting->description == nullptr)
    {
        ECSISetting_Free(setting);
        return SHUResult_ErrAllocation;
    }

    SHU_ReturnResult(ECSISetting_SetDefault(setting, desc), ECSISetting_Free(setting););

    // a number's default from the description is checked too, as one that gives none is 0, which the limits may leave out
    if ((defaultValue != nullptr || setting->limited) && !ECSISetting_Check(setting, defaultValue != nullptr ? defaultValue : setting->defaultValue))
    {
        char rule[OPENECS_SETTING_RULE_SIZE];
        ECSISetting_WriteRule(setting, cs(rule, sizeof(rule)));
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "The default of setting '%s' must be %s.", desc->name, rule);
        ECSISetting_Free(setting);
        return SHUResult_ErrBadData;
    }

    if (defaultValue != nullptr)
    {
        SHU_ReturnResult(ECSValue_Copy(setting->defaultValue, defaultValue), ECSISetting_Free(setting););
    }

    shput(SETTINGS.settings, setting->name, setting);
    ECSISetting_Resolve(setting);
    return SHUResult_Ok;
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

/// @brief Copies a field of a settings file if its name is a setting's: plugin or core name, a dot, local name.
static void ECSISettings_CopySetting(const char *name, const ECSValue *field, void *userData)
{
    if (SDL_strchr(name, '.') != nullptr)
    {
        ECSISettings_CopyField(name, field, userData);
    }
}

/// @brief Copies the settings of a part of a settings file into a layer: the whole file, or its part for this tool.
static SHUResult ECSISettings_CopySettings(ECSISettingsLayer layer, const ECSValue *part)
{
    ECSISettingsCopier copier = {.target = SETTINGS.layers[layer], .result = SHUResult_Ok};
    ECSIValue_TableForEachField(part, ECSISettings_CopySetting, &copier);
    return copier.result;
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

/// @brief Builds the user layer: the settings of the file for every tool, then those of the tool's file, which win.
static SHUResult ECSISettings_BuildUserLayer(void)
{
    SHU_ReturnResult(ECSISettings_ClearLayer(ECSISettingsLayer_User));
    SHU_ReturnResult(ECSISettings_CopySettings(ECSISettingsLayer_User, SETTINGS.userFile));
    return ECSISettings_CopySettings(ECSISettingsLayer_User, SETTINGS.toolFile);
}

/// @brief Merges a field of a keys table into another keys table, while its fields are walked: a table of keys, such as prefix, merges field by field, and anything else replaces the field.
static void ECSISettings_MergeKey(const char *name, const ECSValue *field, void *userData)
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
    ECSIValue_TableForEachField(themes, ECSISettings_MergeKey, &copier);
    return copier.result;
}

/// @brief Adds the themes a part of a settings file names to the themes: a theme of the same name gets its values, which win.
static SHUResult ECSISettings_ReadThemes(const ECSValue *part)
{
    return ECSISettings_MergeThemes(ECSValue_GetTableField(part, "themes"));
}

/// @brief Merges the keys table of a part of a settings file into a layer's keys.
static SHUResult ECSISettings_ReadKeys(ECSISettingsLayer layer, const ECSValue *part)
{
    if (SETTINGS.keys[layer] == nullptr)
    {
        SHU_ReturnResult(ECSValue_Create(&SETTINGS.keys[layer]));
        ECSValue_SetTable(SETTINGS.keys[layer]);
    }

    ECSISettingsCopier copier = {.target = SETTINGS.keys[layer], .result = SHUResult_Ok};
    ECSIValue_TableForEachField(ECSValue_GetTableField(part, "keys"), ECSISettings_MergeKey, &copier);
    return copier.result;
}

/// @brief Reads a settings file: its settings go into a layer, its keys into the layer's keys, and its plugins and themes add to the others.
static SHUResult ECSISettings_ReadPart(ECSISettingsLayer layer, const ECSValue *part)
{
    SHU_ReturnResult(ECSISettings_CopySettings(layer, part));
    SHU_ReturnResult(ECSISettings_ReadKeys(layer, part));
    SHU_ReturnResult(ECSISettings_ReadPlugins(part));
    return ECSISettings_ReadThemes(part);
}

/// @brief Reads a user's settings file. A missing file, or one that cannot be read, gives an empty table; one that cannot be read is reported, and
/// marked so it is never written over.
/// @param path The file.
/// @param retUnread Set when the file is there but cannot be read.
/// @param retFile The whole file, which the caller keeps.
static SHUResult ECSISettings_ReadFile(const char *path, bool *retUnread, ECSValue **retFile)
{
    SHU_ReturnResult(ECSValue_Create(retFile));
    SHUResult result = SDL_GetPathInfo(path, nullptr) ? ECSILua_ReadData(path, *retFile) : SHUResult_Ok;

    // a file that cannot be read is already reported, and skipped; it is kept as it is, for the user to fix
    if (result == SHUResult_ErrFile || result == SHUResult_ErrBadData)
    {
        *retUnread = true;
        result = SHUResult_Ok;
    }

    if (ECSValue_GetType(*retFile) != ECSValueType_Table)
    {
        ECSValue_SetTable(*retFile);
    }

    return result;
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
    ECSValue *coreFile = nullptr;
    SHUResult result = ECSValue_Create(&coreFile);
    result = result ? result : ECSILua_ReadData(corePath, coreFile);
    result = result ? result : ECSISettings_ClearLayer(ECSISettingsLayer_Core);
    result = result ? result : ECSISettings_ReadPart(ECSISettingsLayer_Core, coreFile);
    ECSValue_Destroy(&coreFile);
    SHU_ReturnResult(result);
    SHU_ReturnResult(ECSISettings_SetPreset(presetSettings, presetThemes, presetPath));

    if (userFolder == nullptr)
    {
        return SHUResult_Ok;
    }

    if (SDL_asprintf(&SETTINGS.paths[ECSISettingsLayer_User], "%s%s", userFolder, OPENECS_SETTINGS_USER_FILE) < 0 ||
        (toolFolder != nullptr && SDL_asprintf(&SETTINGS.toolPath, "%s%s", toolFolder, OPENECS_SETTINGS_USER_FILE) < 0))
    {
        return SHUResult_ErrAllocation;
    }

    // the tool's file comes second, so it wins
    SHU_ReturnResult(ECSISettings_ReadFile(SETTINGS.paths[ECSISettingsLayer_User], &SETTINGS.userFileUnread, &SETTINGS.userFile));
    SHU_ReturnResult(SETTINGS.toolPath == nullptr ? ECSValue_Create(&SETTINGS.toolFile) : ECSISettings_ReadFile(SETTINGS.toolPath, &SETTINGS.toolFileUnread, &SETTINGS.toolFile));
    ECSValue_SetTable(SETTINGS.toolFile);
    SHU_ReturnResult(ECSISettings_ClearLayer(ECSISettingsLayer_User));
    SHU_ReturnResult(ECSISettings_ReadPart(ECSISettingsLayer_User, SETTINGS.userFile));
    return ECSISettings_ReadPart(ECSISettingsLayer_User, SETTINGS.toolFile);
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
    SHU_ReturnResult(SETTINGS.userFile == nullptr ? SHUResult_Ok : ECSISettings_ReadThemes(SETTINGS.userFile));
    SHU_ReturnResult(SETTINGS.toolFile == nullptr ? SHUResult_Ok : ECSISettings_ReadThemes(SETTINGS.toolFile));
    return SETTINGS.paths[ECSISettingsLayer_Preset] == nullptr ? SHUResult_ErrAllocation : SHUResult_Ok;
}

SHUResult ECSISettings_ParseKey(const char *text, u32 *retKey, u32 *retModifiers)
{
    SDL_assert(text != nullptr);
    SDL_assert(retKey != nullptr);
    SDL_assert(retModifiers != nullptr);

    *retKey = SDLK_UNKNOWN;
    *retModifiers = ECSModifier_None;

    // the modifiers come first, each followed by +, and the rest is the key's name, which may hold a + itself, as "Ctrl++" and "Ctrl+Keypad +" do
    const struct
    {
        const char *name;
        u32 modifier;
    } modifiers[] = {{"Ctrl", ECSModifier_Ctrl}, {"Shift", ECSModifier_Shift}, {"Alt", ECSModifier_Alt}, {"Super", ECSModifier_Super}};
    const char *key = text;

    for (bool found = true; found;)
    {
        found = false;

        for (usz i = 0; i < SDL_arraysize(modifiers); i++)
        {
            usz length = SDL_strlen(modifiers[i].name);

            if (SDL_strncasecmp(key, modifiers[i].name, length) == 0 && key[length] == '+' && key[length + 1] != '\0')
            {
                *retModifiers |= modifiers[i].modifier;
                key += length + 1;
                found = true;
            }
        }
    }

    // a word before a + that is not a modifier, as in "Ctlr+A", names no key, so the text is not valid
    if (SDL_strcasecmp(key, "MouseBack") == 0)
    {
        *retKey = OPENECS_KEY_MOUSE_BACK;
        return SHUResult_Ok;
    }

    if (SDL_strcasecmp(key, "MouseForward") == 0)
    {
        *retKey = OPENECS_KEY_MOUSE_FORWARD;
        return SHUResult_Ok;
    }

    *retKey = SDL_GetKeyFromName(key);

    return *retKey == SDLK_UNKNOWN ? SHUResult_ErrBadData : SHUResult_Ok;
}

void ECSISettings_FormatKey(u32 key, u32 modifiers, SHUSlice retText)
{
    SDL_assert(retText.data != nullptr);

    const char *name = key == OPENECS_KEY_MOUSE_BACK      ? "MouseBack"
                       : key == OPENECS_KEY_MOUSE_FORWARD ? "MouseForward"
                                                          : SDL_GetKeyName(key);

    // the modifiers in the order that the keys' texts use, as in "Ctrl+Shift+P"
    SDL_snprintf(retText.data, retText.size, "%s%s%s%s%s", (modifiers & ECSModifier_Ctrl) != 0 ? "Ctrl+" : "", (modifiers & ECSModifier_Shift) != 0 ? "Shift+" : "",
                 (modifiers & ECSModifier_Alt) != 0 ? "Alt+" : "", (modifiers & ECSModifier_Super) != 0 ? "Super+" : "", name);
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
    const ECSISettingsLayer layers[] = {ECSISettingsLayer_Run, ECSISettingsLayer_User, ECSISettingsLayer_Preset, ECSISettingsLayer_Core};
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

    // the settings whose value came from the old theme, or comes from the new one, may have changed
    for (usz i = 0; i < shlenu(SETTINGS.settings); i++)
    {
        ECSISetting *setting = SETTINGS.settings[i].value;
        bool wasThemed = setting->layer == ECSISettingsLayer_Theme;
        ECSISetting_Resolve(setting);

        if (wasThemed || setting->layer == ECSISettingsLayer_Theme)
        {
            arrput(SETTINGS.changed, setting);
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

void ECSISettings_Terminate(void)
{
    for (usz i = 0; i < shlenu(SETTINGS.settings); i++)
    {
        ECSISetting_Free(SETTINGS.settings[i].value);
    }

    for (usz i = 0; i < ECSISettingsLayer_Count; i++)
    {
        ECSValue_Destroy(&SETTINGS.layers[i]);
        ECSValue_Destroy(&SETTINGS.keys[i]);
        SDL_free(SETTINGS.paths[i]);
    }

    shfree(SETTINGS.settings);
    shfree(SETTINGS.colors);
    arrfree(SETTINGS.changed);
    ECSValue_Destroy(&SETTINGS.plugins);
    ECSValue_Destroy(&SETTINGS.themes);
    SDL_free(SETTINGS.theme);
    ECSValue_Destroy(&SETTINGS.userFile);
    ECSValue_Destroy(&SETTINGS.toolFile);
    SDL_free(SETTINGS.toolPath);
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

    return ECSISettings_Declare(nullptr, desc, value);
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

    return SETTINGS.keys[layer];
}

bool ECSISettings_DeliverChanges(void)
{
    bool changed = arrlenu(SETTINGS.changed) > 0;

    // an owner may set settings again; those are told in this call too
    for (usz i = 0; i < arrlenu(SETTINGS.changed); i++)
    {
        ECSISetting *setting = SETTINGS.changed[i];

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
        // the user layer is reported by its files, so each field is named with the file that has it
        if (i != ECSISettingsLayer_User)
        {
            ECSIValue_TableForEachField(SETTINGS.layers[i], ECSISettings_ReportField, SETTINGS.paths[i]);
        }
    }

    ECSIValue_TableForEachField(SETTINGS.userFile, ECSISettings_ReportField, SETTINGS.paths[ECSISettingsLayer_User]);
    ECSIValue_TableForEachField(SETTINGS.toolFile, ECSISettings_ReportField, SETTINGS.toolPath);
}

const ECSValue *ECSISettings_GetPlugins(void)
{
    return SETTINGS.plugins;
}

SHUResult ECSSetting_Declare(ECSPlugin plugin, const ECSSettingDesc *desc)
{
    ECSILog_Check(plugin != nullptr, SHUResult_ErrAssertion);
    ECSILog_Check(desc != nullptr, SHUResult_ErrAssertion);

    return ECSISettings_DeclarePlugin(plugin, desc, nullptr);
}

SHUResult ECSISettings_DeclarePlugin(ECSPlugin plugin, const ECSSettingDesc *desc, const ECSValue *defaultValue)
{
    SDL_assert(plugin != nullptr);
    SDL_assert(desc != nullptr);

    // the description gives the local name, and the setting is known by its full name
    char *name = nullptr;
    SHU_ReturnResult(ECSIPlugin_MakeFullName(plugin, desc->name, &name));

    ECSSettingDesc named = *desc;
    named.name = name;
    SHUResult result = ECSISettings_Declare(plugin, &named, defaultValue);
    SDL_free(name);
    return result;
}

const ECSValue *ECSSetting_Get(const char *name)
{
    ECSILog_Check(name != nullptr, nullptr);

    ECSISetting *setting = ECSISettings_Find(name);
    return setting == nullptr ? nullptr : setting->value;
}

/// @brief Copies a field of a table into another table, while its fields are walked, unless it is the field to leave out.
static void ECSISettings_CopyOtherField(const char *name, const ECSValue *field, void *userData)
{
    ECSISettingsCopier *copier = userData;

    if (SDL_strcmp(name, copier->leftOut) != 0)
    {
        ECSISettings_CopyField(name, field, copier);
    }
}

/// @brief Removes a field from a table, if the table has it.
/// @param table A table, or nullptr.
static SHUResult ECSISettings_RemoveField(ECSValue *table, const char *name)
{
    if (ECSValue_GetTableField(table, name) == nullptr)
    {
        return SHUResult_Ok;
    }

    // a value's table has no removal, so the other fields are copied into a new table, which replaces it
    ECSValue *kept = nullptr;
    SHU_ReturnResult(ECSValue_Create(&kept));
    ECSValue_SetTable(kept);
    ECSISettingsCopier copier = {.target = kept, .result = SHUResult_Ok, .leftOut = name};
    ECSIValue_TableForEachField(table, ECSISettings_CopyOtherField, &copier);
    SHUResult result = copier.result ? copier.result : ECSValue_Copy(table, kept);
    ECSValue_Destroy(&kept);
    return result;
}

SHUResult ECSISettings_DropInvalid(ECSValue *settings)
{
    SDL_assert(settings != nullptr);

    for (usz i = 0; i < shlenu(SETTINGS.settings); i++)
    {
        const ECSISetting *setting = SETTINGS.settings[i].value;
        const ECSValue *value = ECSValue_GetTableField(settings, setting->name);

        if (value != nullptr && !ECSISetting_Check(setting, value))
        {
            SHU_ReturnResult(ECSISettings_RemoveField(settings, setting->name));
        }
    }

    return SHUResult_Ok;
}

/// @brief Writes one of the user's settings files after a change. Without a folder for OpenECS, the change lasts until the program exits; so it does
/// when the file could not be read, as writing it would lose what the user wrote.
/// @param tool true for the tool's file, false for the file for every tool.
/// @param what What changed, such as a setting's name, for the warning.
static SHUResult ECSISettings_WriteUserFile(bool tool, const char *what)
{
    const char *path = tool ? SETTINGS.toolPath : SETTINGS.paths[ECSISettingsLayer_User];

    if (tool ? SETTINGS.toolFileUnread : SETTINGS.userFileUnread)
    {
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "'%s' could not be read, so '%s' is not saved in it and lasts until OpenECS exits. Correct the file first.", path, what);
        return SHUResult_Ok;
    }

    // the tool's folder may not be there yet
    if (path != nullptr && tool)
    {
        char *folder = SDL_strndup(path, (usz)(ECSPath_FindLastSeparator(path) - path));
        bool made = folder != nullptr && SDL_CreateDirectory(folder);
        SDL_free(folder);

        if (!made)
        {
            SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "Cannot make the folder of '%s': %s", path, SDL_GetError());
        }
    }

    return path != nullptr ? ECSILua_WriteData(path, tool ? SETTINGS.toolFile : SETTINGS.userFile) : SHUResult_Ok;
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

/// @brief Makes the user's files empty tables when there are none, as in a test, so a change lasts until the program exits.
static SHUResult ECSISettings_MakeUserFiles(void)
{
    ECSValue **files[] = {&SETTINGS.userFile, &SETTINGS.toolFile};

    for (usz i = 0; i < SDL_arraysize(files); i++)
    {
        if (*files[i] == nullptr)
        {
            SHU_ReturnResult(ECSValue_Create(files[i]));
            ECSValue_SetTable(*files[i]);
        }
    }

    return SHUResult_Ok;
}

SHUResult ECSSetting_Set(const char *name, const ECSValue *value)
{
    ECSILog_Check(name != nullptr, SHUResult_ErrAssertion);

    ECSISetting *setting = ECSISettings_Find(name);

    if (setting == nullptr)
    {
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "Setting '%s' is not declared.", name);
        return SHUResult_ErrNotFound;
    }

    // nil takes the user's value away, so the value of the layers below applies
    bool reset = ECSValue_GetType(value) == ECSValueType_Nil;

    if (!reset && !ECSISetting_Check(setting, value))
    {
        ECSISetting_ReportValue(setting, nullptr);
        return SHUResult_ErrBadData;
    }

    SHU_ReturnResult(ECSISettings_MakeUserFiles());

    // the value in effect is kept, to tell the owner only about a real change
    ECSValue *old = nullptr;
    SHU_ReturnResult(ECSValue_Create(&old));
    SHUResult result = ECSValue_Copy(old, setting->value);

    // the tool's file wins over the file for every tool, so a setting it already has is changed there; a reset takes it from both
    bool inTool = ECSValue_GetTableField(SETTINGS.toolFile, name) != nullptr;
    ECSValue *part = inTool ? SETTINGS.toolFile : SETTINGS.userFile;
    ECSValue *field = nullptr;

    if (reset)
    {
        result = result ? result : ECSISettings_RemoveField(SETTINGS.toolFile, name);
        result = result ? result : ECSISettings_RemoveField(SETTINGS.userFile, name);
    }
    else
    {
        result = result ? result : ECSValue_SetTableField(part, name, &field);
        result = result ? result : ECSValue_Copy(field, value);
    }

    result = result ? result : ECSISettings_BuildUserLayer();

    // the layer was rebuilt, so every value in effect is found again
    for (usz i = 0; i < shlenu(SETTINGS.settings); i++)
    {
        ECSISetting_Resolve(SETTINGS.settings[i].value);
    }

    if (!result && !ECSIValue_Equal(old, setting->value))
    {
        arrput(SETTINGS.changed, setting);
    }

    ECSValue_Destroy(&old);
    // a change is written to the file that has it, and a reset to both
    result = result ? result : ECSISettings_WriteUserFile(inTool, name);
    return result || !reset || !inTool ? result : ECSISettings_WriteUserFile(false, name);
}

SHUResult ECSSetting_SetForRun(const char *name, const ECSValue *value)
{
    ECSILog_Check(name != nullptr, SHUResult_ErrAssertion);

    ECSISetting *setting = ECSISettings_Find(name);

    if (setting == nullptr)
    {
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "Setting '%s' is not declared.", name);
        return SHUResult_ErrNotFound;
    }

    // nil takes the run's value away, so the value of the layers below applies
    bool reset = ECSValue_GetType(value) == ECSValueType_Nil;

    if (!reset && !ECSISetting_Check(setting, value))
    {
        ECSISetting_ReportValue(setting, nullptr);
        return SHUResult_ErrBadData;
    }

    if (SETTINGS.layers[ECSISettingsLayer_Run] == nullptr)
    {
        SHU_ReturnResult(ECSISettings_ClearLayer(ECSISettingsLayer_Run));
    }

    // the value in effect is kept, to tell the owner only about a real change
    ECSValue *old = nullptr;
    SHU_ReturnResult(ECSValue_Create(&old));
    SHUResult result = ECSValue_Copy(old, setting->value);
    ECSValue *field = nullptr;

    if (reset)
    {
        result = result ? result : ECSISettings_RemoveField(SETTINGS.layers[ECSISettingsLayer_Run], name);
    }
    else
    {
        result = result ? result : ECSValue_SetTableField(SETTINGS.layers[ECSISettingsLayer_Run], name, &field);
        result = result ? result : ECSValue_Copy(field, value);
    }

    // adding or removing a field may move the layer's other fields, which other settings point at, so all resolve again
    for (usz i = 0; i < shlenu(SETTINGS.settings); i++)
    {
        ECSISetting_Resolve(SETTINGS.settings[i].value);
    }

    if (!result && !ECSIValue_Equal(old, setting->value))
    {
        arrput(SETTINGS.changed, setting);
    }

    ECSValue_Destroy(&old);
    return result;
}

SHUResult ECSISettings_SetKey(const char *scope, const char *key, const ECSValue *value)
{
    SDL_assert(key != nullptr);

    SHU_ReturnResult(ECSISettings_MakeUserFiles());

    // the keys of a scope: the keys table itself for the whole tool, or its table named after the scope
    ECSValue *tool = SETTINGS.toolFile;
    ECSValue *toolKeys = (ECSValue *)ECSValue_GetTableField(tool, "keys");
    const ECSValue *toolScope = scope == nullptr ? toolKeys : ECSValue_GetTableField(toolKeys, scope);
    bool reset = ECSValue_GetType(value) == ECSValueType_Nil;
    SHUResult result = SHUResult_Ok;

    // the tool's file wins over the file for every tool, so a key it already has is changed there; a reset takes it from both
    if (reset)
    {
        ECSValue *keys[] = {toolKeys, (ECSValue *)ECSValue_GetTableField(SETTINGS.userFile, "keys")};

        for (usz i = 0; !result && i < SDL_arraysize(keys); i++)
        {
            ECSValue *table = scope == nullptr ? keys[i] : (ECSValue *)ECSValue_GetTableField(keys[i], scope);
            result = table == nullptr ? SHUResult_Ok : ECSISettings_RemoveField(table, key);
        }
    }
    else
    {
        ECSValue *part = ECSValue_GetTableField(toolScope, key) != nullptr ? tool : SETTINGS.userFile;
        ECSValue *table = nullptr;
        ECSValue *field = nullptr;
        result = ECSISettings_GetOrMakeTable(part, "keys", &table);

        if (!result && scope != nullptr)
        {
            result = ECSISettings_GetOrMakeTable(table, scope, &table);
        }

        result = result ? result : ECSValue_SetTableField(table, key, &field);
        result = result ? result : ECSValue_Copy(field, value);
    }

    // the user's keys are merged again: those for every tool, then the tool's own, which win
    ECSValue_Destroy(&SETTINGS.keys[ECSISettingsLayer_User]);
    result = result ? result : ECSISettings_ReadKeys(ECSISettingsLayer_User, SETTINGS.userFile);
    result = result ? result : ECSISettings_ReadKeys(ECSISettingsLayer_User, SETTINGS.toolFile);
    result = result ? result : ECSISettings_WriteUserFile(false, key);
    return result ? result : ECSISettings_WriteUserFile(true, key);
}

SHUResult ECSSetting_List(ECSValue *retList)
{
    ECSILog_Check(retList != nullptr, SHUResult_ErrAssertion);

    ECSValue_SetTable(retList);

    for (usz i = 0; i < shlenu(SETTINGS.settings); i++)
    {
        ECSValue *item = nullptr;
        SHU_ReturnResult(ECSValue_AddListItem(retList, &item));
        SHU_ReturnResult(ECSValue_SetString(item, SETTINGS.settings[i].key));
    }

    return SHUResult_Ok;
}

SHUResult ECSSetting_Explain(const char *name, ECSValue *retExplanation)
{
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

    const char *file = ECSISettings_GetFile(setting->layer, setting->name);

    if (file != nullptr)
    {
        SHU_ReturnResult(ECSISettings_ExplainText(retExplanation, "file", file));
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
