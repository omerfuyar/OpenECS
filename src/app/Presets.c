#include "app/Presets.h"

#include "app/Session.h"
#include "base/Log.h"
#include "base/Lua.h"

#include "SDL3/SDL.h"
#include "stb/stbSDL3.h"

#pragma region Source Only

static struct
{
    char *folder;     // the user's presets, or nullptr
    char *openedFile; // the opened presets, or nullptr if there is no folder for OpenECS
    ECSValue *opened; // the opened presets of a test, or nullptr
} PRESETS = {0};

/// @brief A file of the list of presets, before it is read.
typedef struct ECSIPresetsFile
{
    char *name; // without .lua, or the full path of a preset that no name finds
    char *path;
} ECSIPresetsFile;

/// @brief Reads the opened presets: a table of each one's name, or full path, with when its tool was opened last, in seconds since 1970. It is read
/// each time, as other tools write it too; one that cannot be read is reported, and is as an empty one.
static SHUResult ECSIPresets_ReadOpened(ECSValue *retOpened)
{
    if (PRESETS.opened != nullptr)
    {
        return ECSValue_Copy(retOpened, PRESETS.opened);
    }

    if (PRESETS.openedFile == nullptr || !SDL_GetPathInfo(PRESETS.openedFile, nullptr) || ECSILua_ReadData(PRESETS.openedFile, retOpened))
    {
        ECSValue_SetTable(retOpened);
    }

    return SHUResult_Ok;
}

/// @brief Writes the opened presets, which a test keeps in memory.
static SHUResult ECSIPresets_WriteOpened(const ECSValue *opened)
{
    if (PRESETS.opened != nullptr)
    {
        return ECSValue_Copy(PRESETS.opened, opened);
    }

    return PRESETS.openedFile == nullptr ? SHUResult_Ok : ECSILua_WriteData(PRESETS.openedFile, opened);
}

/// @brief Adds the .lua files of a folder to a list, unless the list has a file of the same name. A folder that does not exist adds nothing.
static SHUResult ECSIPresets_FindFiles(ECSIPresetsFile **files, const char *folder)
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
        ECSIPresetsFile file = {.name = SDL_strndup(names[i], SDL_strlen(names[i]) - 4)};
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

/// @brief Adds the opened presets that no name finds to a list, but those whose file is gone, such as on a drive that is not there now.
static SHUResult ECSIPresets_AddOpened(ECSIPresetsFile **files, const ECSValue *opened)
{
    for (usz i = 0; i < ECSValue_GetTableFieldCount(opened); i++)
    {
        const char *preset = nullptr;
        (void)ECSValue_GetTableFieldAt(opened, i, &preset);

        if (!ECSISession_IsPresetPath(preset) || !SDL_GetPathInfo(preset, nullptr))
        {
            continue;
        }

        // a preset that another OpenECS opened by its path may be one that a name finds here
        ECSIPresetsFile file = {.name = ECSISession_NamePreset(preset, PRESETS.folder), .path = SDL_strdup(preset)};

        if (file.name != nullptr && file.path != nullptr && ECSISession_IsPresetPath(file.name))
        {
            arrput(*files, file);
            continue;
        }

        bool failed = file.name == nullptr || file.path == nullptr;
        SDL_free(file.name);
        SDL_free(file.path);

        if (failed)
        {
            return SHUResult_ErrAllocation;
        }
    }

    return SHUResult_Ok;
}

static int ECSIPresets_CompareFiles(const void *first, const void *second)
{
    return SDL_strcmp(((const ECSIPresetsFile *)first)->name, ((const ECSIPresetsFile *)second)->name);
}

/// @brief Sets a field of a list entry to a text.
static SHUResult ECSIPresets_SetStringField(ECSValue *entry, const char *name, const char *text)
{
    ECSValue *field = nullptr;
    SHU_ReturnResult(ECSValue_SetTableField(entry, name, &field));
    return ECSValue_SetString(field, text);
}

/// @brief Adds a preset to the list of presets: its name, path, appID and appName, and when its tool was opened last; unless it says listed = false.
static SHUResult ECSIPresets_AddEntry(ECSValue *list, const ECSIPresetsFile *file, const ECSIPresetInfo *info, const ECSValue *opened)
{
    if (!ECSValue_GetBool(ECSValue_GetTableField(info->file, "listed"), true))
    {
        return SHUResult_Ok;
    }

    ECSValue *entry = nullptr;
    SHU_ReturnResult(ECSValue_AddListItem(list, &entry));
    ECSValue_SetTable(entry);
    SHU_ReturnResult(ECSIPresets_SetStringField(entry, "name", file->name));
    SHU_ReturnResult(ECSIPresets_SetStringField(entry, "path", file->path));
    SHU_ReturnResult(ECSIPresets_SetStringField(entry, "appID", info->appID));
    SHU_ReturnResult(ECSIPresets_SetStringField(entry, "appName", info->appName));
    const ECSValue *used = ECSValue_GetTableField(opened, file->name);

    if (used == nullptr)
    {
        return SHUResult_Ok;
    }

    ECSValue *field = nullptr;
    SHU_ReturnResult(ECSValue_SetTableField(entry, "lastUsed", &field));
    ECSValue_SetInteger(field, ECSValue_GetInteger(used, 0));
    return SHUResult_Ok;
}

/// @brief Reads the presets' files, sorted by name, and adds an entry for each to the list. A file that cannot be read is reported and left out.
static SHUResult ECSIPresets_FillList(ECSValue *retList, ECSIPresetsFile *files, const ECSValue *opened)
{
    SDL_qsort(files, arrlenu(files), sizeof(*files), ECSIPresets_CompareFiles);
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
            result = ECSIPresets_AddEntry(retList, &files[i], &info, opened);
        }

        ECSISession_FreeInfo(&info);
    }

    return result;
}

static void ECSIPresets_FreeFiles(ECSIPresetsFile **files)
{
    for (usz i = 0; i < arrlenu(*files); i++)
    {
        SDL_free((*files)[i].name);
        SDL_free((*files)[i].path);
    }

    arrfree(*files);
}

#pragma endregion Source Only

SHUResult ECSIPresets_Initialize(const char *folder, const char *openedFile, const ECSValue *opened)
{
    PRESETS.folder = folder == nullptr ? nullptr : SDL_strdup(folder);
    PRESETS.openedFile = openedFile == nullptr ? nullptr : SDL_strdup(openedFile);

    if ((folder != nullptr && PRESETS.folder == nullptr) || (openedFile != nullptr && PRESETS.openedFile == nullptr))
    {
        return SHUResult_ErrAllocation;
    }

    if (opened == nullptr)
    {
        return SHUResult_Ok;
    }

    SHU_ReturnResult(ECSValue_Create(&PRESETS.opened));
    return ECSValue_Copy(PRESETS.opened, opened);
}

void ECSIPresets_Note(const char *preset)
{
    SDL_assert(preset != nullptr);

    if (PRESETS.opened == nullptr && PRESETS.openedFile == nullptr)
    {
        return;
    }

    ECSValue *opened = nullptr;
    ECSValue *time = nullptr;
    SDL_Time now = 0;
    (void)SDL_GetCurrentTime(&now);
    SHUResult result = ECSValue_Create(&opened);
    result = result ? result : ECSIPresets_ReadOpened(opened);
    result = result ? result : ECSValue_SetTableField(opened, preset, &time);

    if (!result)
    {
        ECSValue_SetInteger(time, now / (SDL_Time)SDL_NS_PER_SECOND);
        result = ECSIPresets_WriteOpened(opened);
    }

    if (result)
    {
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "That '%s' was opened is not kept, so the launcher does not say so (%s).", preset, SHUResult_String(result));
    }

    ECSValue_Destroy(&opened);
}

void ECSIPresets_ForEachPath(ECSIPresetsPathFunction function, void *userData)
{
    SDL_assert(function != nullptr);

    ECSValue *opened = nullptr;
    SHUResult result = ECSValue_Create(&opened);
    result = result ? result : ECSIPresets_ReadOpened(opened);

    for (usz i = 0; !result && i < ECSValue_GetTableFieldCount(opened); i++)
    {
        const char *preset = nullptr;
        (void)ECSValue_GetTableFieldAt(opened, i, &preset);

        if (ECSISession_IsPresetPath(preset))
        {
            function(preset, userData);
        }
    }

    ECSValue_Destroy(&opened);
}

void ECSIPresets_Terminate(void)
{
    SDL_free(PRESETS.folder);
    SDL_free(PRESETS.openedFile);
    ECSValue_Destroy(&PRESETS.opened);
    SDL_zero(PRESETS);
}

SHUResult ECSSession_ListPresets(ECSValue *retList)
{
    ECSILog_CheckMainThread(SHUResult_ErrAssertion);
    ECSILog_Check(retList != nullptr, SHUResult_ErrAssertion);

    // the user's presets first, so they win over first-party presets of the same name
    ECSIPresetsFile *files = nullptr;
    char *firstParty = nullptr;
    ECSValue *opened = nullptr;
    SHUResult result = SDL_asprintf(&firstParty, "%spresets/", SDL_GetBasePath()) < 0 ? SHUResult_ErrAllocation : ECSValue_Create(&opened);
    result = result ? result : ECSIPresets_ReadOpened(opened);
    result = result ? result : ECSIPresets_FindFiles(&files, PRESETS.folder);
    result = result ? result : ECSIPresets_FindFiles(&files, firstParty);
    result = result ? result : ECSIPresets_AddOpened(&files, opened);
    result = result ? result : ECSIPresets_FillList(retList, files, opened);

    ECSIPresets_FreeFiles(&files);
    ECSValue_Destroy(&opened);
    SDL_free(firstParty);
    return result;
}

SHUResult ECSSession_ForgetPreset(const char *nameOrPath)
{
    ECSILog_CheckMainThread(SHUResult_ErrAssertion);
    ECSILog_Check(nameOrPath != nullptr, SHUResult_ErrAssertion);

    char *path = nullptr;
    char *preset = nullptr;
    ECSValue *opened = nullptr;
    SHUResult result = ECSISession_FindPreset(&path, nameOrPath, PRESETS.folder);
    preset = result ? nullptr : ECSISession_NamePreset(path, PRESETS.folder);
    result = result || preset != nullptr ? result : SHUResult_ErrAllocation;
    result = result ? result : ECSValue_Create(&opened);
    result = result ? result : ECSIPresets_ReadOpened(opened);

    if (!result && ECSValue_GetTableField(opened, preset) == nullptr)
    {
        result = SHUResult_ErrNotFound;
    }
    else if (!result)
    {
        ECSIValue_RemoveTableField(opened, preset);
        result = ECSIPresets_WriteOpened(opened);
    }

    ECSValue_Destroy(&opened);
    SDL_free(preset);
    SDL_free(path);
    return result;
}
