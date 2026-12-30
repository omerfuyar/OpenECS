#include "app/App.h"
#include "app/Bindings.h"
#include "app/Calls.h"
#include "app/Desktop.h"
#include "app/Presets.h"
#include "app/Session.h"
#include "app/Test.h"
#include "app/Workers.h"
#include "base/Keyboard.h"
#include "base/Log.h"
#include "base/Lua.h"
#include "base/Paths.h"
#include "base/Profile.h"
#include "base/Sanitizers.h"
#include "base/Timers.h"
#include "interface/Clipboard.h"
#include "interface/ColorPick.h"
#include "interface/Dialogs.h"
#include "interface/Frames.h"
#include "interface/Gpu.h"
#include "interface/Input.h"
#include "interface/Keys.h"
#include "interface/Layout.h"
#include "interface/Look.h"
#include "interface/MenuViews.h"
#include "interface/Menus.h"
#include "interface/Panels.h"
#include "interface/Pointer.h"
#include "interface/PopupViews.h"
#include "interface/Popups.h"
#include "interface/TitleBar.h"
#include "interface/Tooltips.h"
#include "interface/Window.h"
#include "runtime/Definitions.h"
#include "runtime/Events.h"
#include "runtime/Offers.h"
#include "runtime/Plugins.h"
#include "runtime/Services.h"
#include "runtime/Settings.h"
#include "runtime/Tasks.h"

#include "SDL3/SDL.h"
#include "stb/stbSDL3.h"

#pragma region Source Only

/// @brief The core's settings file, relative to the executable.
#define OPENECS_CORE_SETTINGS_FILE "resources/settings.lua"

/// @brief The log file, in OpenECS's folder. Each start writes it anew.
#define OPENECS_LOG_FILE "OpenECS.log"

/// @brief The setting that keeps the tool's session between runs.
#define OPENECS_KEEP_SESSION "ecs.keepSession"
#define OPENECS_PROFILE "ecs.profile"

/// @brief The settings of reloading plugins (DESIGN 9.11).
#define OPENECS_RELOAD_PLUGINS "ecs.reloadPlugins"
#define OPENECS_RELOAD_INTERVAL "ecs.reloadInterval"

/// @brief The folders in OpenECS's folder (DESIGN 16): the user's presets, the user's plugins, and a folder for each tool, which holds its settings,
/// its last session and its data.
#define OPENECS_PRESETS_FOLDER "presets/"
#define OPENECS_PLUGINS_FOLDER "plugins/"
#define OPENECS_TOOLS_FOLDER "tools/"
#define OPENECS_DATA_FOLDER "data/"

/// @brief The file in OpenECS's folder that holds the presets that were opened, and when (DESIGN 13.7).
#define OPENECS_OPENED_FILE "opened.lua"

/// @brief The user's settings file for one tool, in its folder; one of another version that the user sets aside is renamed settings-<version>.lua.
#define OPENECS_TOOL_SETTINGS_FILE "settings"

/// @brief The room for windows on the display of a test, in pixels: x, y, width and height, as SDL's hint takes them. The window of a test has the size that its
/// preset gives, on each computer.
#define OPENECS_TEST_DISPLAY "0,0,3840,2160"

/// @brief How long the loop of a headless run waits at most before it looks for SDL's events, such as the system's request to quit, in milliseconds.
#define OPENECS_HEADLESS_WAIT 100

static struct
{
    ECSIPresetInfo preset; // identity and contents of the preset, or of the session that replaced it
    char *presetPath;
    char *sessionPath;       // nullptr when OpenECS starts from the preset
    char *joinedPreset;      // the preset that the session takes its menus, keys and settings from again (DESIGN 13.5), or nullptr
    char *savedPreset;       // how a saved session names the preset: a name, or a full path; nullptr when the session does not know its preset
    char *lastSession;       // where the session is saved on quit, in the tool's folder, or nullptr if there is none
    char *folder;            // OpenECS's folder: the user's settings, presets and plugins, the log and the tools' folders; nullptr if there is none, as in a test
    char *presetsFolder;     // the user's presets, or nullptr if there is no folder for OpenECS
    char *toolFolder;        // the tool's folder: its settings, its last session and its data; nullptr if there is none
    char *testHome;          // the test's own home, an empty folder that is removed at quit (DESIGN 17.5); nullptr if no test runs
    bool test;               // true when the program runs a test: no user files, no last session, nothing saved
    bool headless;           // true without windows and panels, for --headless and --definitions: no log file and no last session either (DESIGN 13.6)
    bool definitions;        // true when the program only writes definition files; it is headless
    bool services;           // true when the program only prints the functions that the tool offers; it is headless
    bool fresh;              // true for --fresh: OpenECS's folder is an empty temporary one, removed at quit (DESIGN 13.6)
    char *userPlugins;       // the user's plugin folder, or nullptr
    char *logFile;           // the log file, in OpenECS's folder, or nullptr
    char *firstPartyPlugins; // the first-party plugins shipped with OpenECS
    char *examplesFolder;    // the examples beside the program, once they are asked for, whether they are there or not
    bool pluginsEnded;       // a plugin failed or was disabled, and what its Lua code held is not freed yet
    const char *pluginFolders[3];
    const char *pluginOrigins[3]; // for each folder, where its plugins come from: "tool", "user" or "openecs"
    usz pluginFolderCount;
    struct
    {
        char *name;
        bool enable;
        bool reload;   // reload it, with the plugins that depend on it; enable is false
        char *misuse;  // for a plugin disabled because it misused a function, what the misuse said; nullptr when it was asked for
    } *pluginRequests; // stb_ds array of plugins to enable, disable or reload when the current pass of the main loop ends
    struct
    {
        char *name;
        char **group;  // stb_ds array: it and the plugins that depend on it, the last loaded first
    } *waiting;        // stb_ds array of plugins that a reload failed to start, with the plugins that the reload disabled with them
    bool watch;        // ecs.reloadPlugins: plugins reload when their files change
    u64 watchInterval; // ecs.reloadInterval, in nanoseconds
    u64 nextWatch;     // when the plugins' files are checked next, in SDL's ticks
} APP = {0};

static void ECSIApp_ReadReloadSettings(void *data);
static void ECSIApp_EnablePlugin(const char *name, bool noted);

static void ECSIApp_ReadProfileSetting(void *data)
{
    (void)data;
    ECSIProfile_SetOn(ECSValue_GetBool(ECSSetting_Get(OPENECS_PROFILE), false));
}

/// @brief Declares the program's own settings: whether the session is kept, how plugins reload, and whether the time is measured.
static SHUResult ECSIApp_DeclareSettings(void)
{
    const ECSSettingDesc settings[] = {
        {.name = OPENECS_KEEP_SESSION, .type = ECSSettingType_Bool, .description = "Restore the previous session layout and panel state on startup"},
        {.name = OPENECS_RELOAD_PLUGINS, .type = ECSSettingType_Bool, .description = "Automatically reload a plugin when its files change on disk", .Changed = ECSIApp_ReadReloadSettings},
        {.name = OPENECS_RELOAD_INTERVAL, .type = ECSSettingType_Number, .description = "Interval in seconds to poll plugin files when ecs.reloadPlugins is enabled", .min = 0.1, .max = 3600.0, .step = 0.1, .Changed = ECSIApp_ReadReloadSettings},
        {.name = OPENECS_PROFILE, .type = ECSSettingType_Bool, .description = "Collect frame, plugin, panel, and Lua profiling timings", .Changed = ECSIApp_ReadProfileSetting},
    };

    for (usz i = 0; i < SDL_arraysize(settings); i++)
    {
        SHU_ReturnResult(ECSISettings_DeclareCore(&settings[i]));
    }

    ECSIApp_ReadReloadSettings(nullptr);
    ECSIProfile_SetPluginFinder(ECSIPlugin_FindByFile);
    ECSIApp_ReadProfileSetting(nullptr);
    return SHUResult_Ok;
}

/// @brief Finds OpenECS's folder, which holds everything of the user's (DESIGN 16): $XDG_DATA_HOME/OpenECS/, or ~/.local/share/OpenECS/ if the variable
/// is not set; on Windows, SDL's pref path, %APPDATA%\OpenECS\. A test's is in its own home.
/// @return The folder, ending with a separator, or nullptr if neither the variable nor HOME is set. Free it with SDL_free.
static char *ECSIApp_FindFolder(void)
{
    if (APP.testHome != nullptr)
    {
        char *own = nullptr;
        return SDL_asprintf(&own, "%sdata/OpenECS/", APP.testHome) < 0 ? nullptr : own;
    }

#if defined(SDL_PLATFORM_WINDOWS)
    char *prefPath = SDL_GetPrefPath(nullptr, "OpenECS");

    if (prefPath == nullptr)
    {
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "OpenECS has no folder: %s", SDL_GetError());
    }

    return prefPath;
#else
    const char *base = SDL_getenv("XDG_DATA_HOME");
    const char *home = SDL_getenv("HOME");
    char *folder = nullptr;

    if (base != nullptr && base[0] != '\0')
    {
        SDL_asprintf(&folder, "%s/OpenECS/", base);
    }
    else if (home != nullptr)
    {
        SDL_asprintf(&folder, "%s/.local/share/OpenECS/", home);
    }
    else
    {
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "Neither XDG_DATA_HOME nor HOME is set, so OpenECS has no folder.");
    }

    return folder;
#endif
}

/// @brief Frees what a worker or pool thread kept, as it ends.
static void ECSIApp_EndThread(void)
{
    ECSIServices_EndThread();
    ECSIPlugins_EndThread();
}

/// @brief Stops a plugin's code that runs apart from the main loop: its workers, and its background work, whose done functions run now.
static void ECSIApp_StopPluginCode(ECSPlugin plugin)
{
    ECSIWorkers_StopPlugin(plugin);
    ECSIPlugin_StopWork(plugin);
    ECSITasks_ForgetPlugin(plugin);
    ECSIOffers_EndCallsOf(plugin);
    ECSIDialogs_StopPlugin(plugin);
    ECSIColorPick_StopPlugin(plugin);
}

/// @brief Stops a failed or disabled plugin's code, then removes everything it registered: its panel types, functions, settings, timers, events,
/// keys, and closes its open menu.
static void ECSIApp_RemoveRegistrations(ECSPlugin plugin)
{
    // a plugin whose start fails may have started workers and background work before it failed
    ECSIApp_StopPluginCode(plugin);
    APP.pluginsEnded = true;
    ECSIPanels_RemovePlugin(plugin);
    ECSIOffers_RemovePlugin(plugin);
    ECSIServices_RemovePlugin(plugin);
    ECSISettings_RemovePlugin(plugin);
    ECSIEvents_StopTimersOfPlugin(plugin);
    ECSIEvents_RemovePlugin(plugin);
    ECSIKeys_RemovePlugin(plugin);
    ECSIMenus_RemovePlugin(plugin);
    ECSIGpu_ForgetPlugin(plugin);
    ECSIBindings_RemovePlugin(plugin);
}

/// @brief Frees what the Lua code of the plugins that failed or were disabled held, such as a server, whose port the plugin's next start listens on again.
/// Lua's collector would come to it only as Lua makes new objects.
static void ECSIApp_FreeEndedPlugins(void)
{
    if (APP.pluginsEnded)
    {
        APP.pluginsEnded = false;
        ECSILua_Collect();
    }
}

/// @brief Removes the test's home with what the test left in it.
static void ECSIApp_RemoveTestHome(void)
{
    if (APP.testHome != nullptr)
    {
        (void)ECSIPath_RemoveTree(APP.testHome);
        SDL_free(APP.testHome);
        APP.testHome = nullptr;
    }
}

/// @brief Removes the folder of a fresh run, with its log file, which is closed first, as Windows removes no open file.
static void ECSIApp_RemoveFreshFolder(void)
{
    if (APP.fresh && APP.folder != nullptr)
    {
        ECSILog_CloseFile();
        (void)ECSIPath_RemoveTree(APP.folder);
    }
}

/// @brief Stops the program if a start-up step failed. The dialog names the step, its file, the last error and where the log is.
/// @param file The file the step reads, or nullptr.
static void ECSIApp_ExitOnFailure(SHUResult result, const char *step, const char *file)
{
    if (!result)
    {
        return;
    }

    const char *error = ECSILog_GetLastError();
    const char *log = APP.fresh ? nullptr : ECSILog_GetPath(); // a fresh run's goes with its folder
    char *message = nullptr;
    SDL_asprintf(&message, "Start-up failed while %s%s%s%s (%s).\n\n%s%s%s%s", step, file != nullptr ? " '" : "", file != nullptr ? file : "", file != nullptr ? "'" : "",
                 SHUResult_String(result), error != nullptr ? error : "", error != nullptr ? "\n\n" : "", log != nullptr ? "The log is in " : "The log went to standard error.", log != nullptr ? log : "");
    SDL_LogCritical(SDL_LOG_CATEGORY_APPLICATION, "%s", message == nullptr ? step : message);

    // a test and a headless run have no display, so their failure goes to the log only
    if (!APP.test && !APP.headless)
    {
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "OpenECS", message == nullptr ? step : message, nullptr);
    }

    SDL_free(message);

    ECSIApp_RemoveFreshFolder();
    ECSIApp_RemoveTestHome();
    SDL_Quit();
    exit((int)result);
}

/// @brief Makes the test's own home, an empty folder in test-home/ of the program's folder, and points XDG_DATA_HOME at data/ in it, so what a
/// plugin under test writes there, such as what fs moves to the trash or what it keeps in the tool's data folder, stays out of the user's
/// folders and out of the other tests' (DESIGN 17.5). Beside the program it is on the disk of a test's files, which the trash needs; where the
/// program's folder cannot be written, it is among the system's temporary files. Called before any thread starts.
static void ECSIApp_SetTestHome(void)
{
    char *base = nullptr;
    char *data = nullptr;

    if (SDL_asprintf(&base, "%stest-home/", SDL_GetBasePath()) >= 0)
    {
        APP.testHome = ECSIPath_MakeTemporary(base, "");
    }

    SDL_free(base);
    APP.testHome = APP.testHome != nullptr ? APP.testHome : ECSIPath_MakeTemporary(nullptr, "OpenECS-test-");
    ECSIApp_ExitOnFailure(APP.testHome == nullptr ? SHUResult_ErrFile : SHUResult_Ok, "making the test's home", nullptr);

#if !defined(SDL_PLATFORM_WINDOWS)
    if (SDL_asprintf(&data, "%sdata", APP.testHome) >= 0)
    {
        (void)SDL_setenv_unsafe("XDG_DATA_HOME", data, 1);
    }
#endif

    SDL_free(data);
}

/// @brief Lists every plugin in some folders of plugins: each folder in them that holds a manifest.
static SHUResult ECSIApp_FindPlugins(const char *const *folders, usz folderCount, ECSValue *retList)
{
    ECSValue_SetTable(retList);

    for (usz i = 0; i < folderCount; i++)
    {
        int count = 0;
        char **manifests = SDL_GlobDirectory(folders[i], "*/manifest.lua", 0, &count);

        for (int j = 0; j < count; j++)
        {
            // the folder's name is the plugin's: "ui/manifest.lua" is the plugin ui
            const char *slash = manifests[j];

            while (*slash != '\0' && !ECSPath_IsSeparator(*slash))
            {
                slash++;
            }

            slash = *slash == '\0' ? nullptr : slash;
            char *name = slash == nullptr ? nullptr : SDL_strndup(manifests[j], (usz)(slash - manifests[j]));
            ECSValue *item = nullptr;
            SHUResult result = name == nullptr ? SHUResult_ErrAllocation : ECSValue_AddListItem(retList, &item);
            result = result ? result : ECSValue_SetString(item, name);
            SDL_free(name);
            SHU_ReturnResult(result, SDL_free(manifests););
        }

        SDL_free(manifests);
    }

    return SHUResult_Ok;
}

/// @brief Gives the file that the preset's fields, such as its settings and plugins, come from: the preset that a session takes them from again, the session, or the preset.
static const char *ECSIApp_GetPresetSource(void)
{
    if (APP.joinedPreset != nullptr)
    {
        return APP.joinedPreset;
    }

    return APP.sessionPath != nullptr ? APP.sessionPath : APP.presetPath;
}

/// @brief Names the file that asks for the preset's plugins, for reports: the tool's last session, a session or the preset.
/// @return The name, which the caller frees, or nullptr when it cannot be allocated.
static char *ECSIApp_NamePluginsSource(bool lastSession)
{
    const char *source = "the preset";

    if (APP.joinedPreset == nullptr && lastSession)
    {
        source = "the tool's last session";
    }
    else if (APP.joinedPreset == nullptr && APP.sessionPath != nullptr)
    {
        source = "the session";
    }

    char *name = nullptr;

    if (SDL_asprintf(&name, "%s '%s'", source, ECSIApp_GetPresetSource()) < 0)
    {
        return nullptr;
    }

    return name;
}

/// @brief Loads every plugin in some folders of plugins, for writing the definitions.
static SHUResult ECSIApp_LoadEveryPlugin(const char *const *folders, usz folderCount)
{
    ECSValue *every = nullptr;
    SHUResult result = ECSValue_Create(&every);
    result = result ? result : ECSIApp_FindPlugins(folders, folderCount, every);
    result = result ? result : ECSIPlugins_Load(folders, folderCount, every, "writing the definitions");
    ECSValue_Destroy(&every);
    return result;
}

/// @brief Loads the plugin of a function that the command line calls, if the tool does not load it: its name comes before the function's first dot. A plugin that
/// is nowhere is not reported, as the call says that nothing offers the function.
static void ECSIApp_LoadPluginOf(const char *function)
{
    const char *end = SDL_strchr(function, '.');
    char *name = end == nullptr || end == function ? nullptr : SDL_strndup(function, (usz)(end - function));
    bool found = name == nullptr || ECSIPlugins_Get(name) != nullptr;

    for (usz i = 0; !found && i < APP.pluginFolderCount; i++)
    {
        char *manifest = nullptr;
        found = SDL_asprintf(&manifest, "%s%s/manifest.lua", APP.pluginFolders[i], name) >= 0 && SDL_GetPathInfo(manifest, nullptr);
        SDL_free(manifest);

        if (found)
        {
            ECSIApp_EnablePlugin(name, false);
        }
    }

    SDL_free(name);
}

/// @brief Loads the plugins a preset names. Search order: the preset's plugins folder, the user's plugins, the first-party plugins.
static void ECSIApp_LoadPlugins(const ECSIPresetInfo *preset)
{
    if (APP.folder != nullptr && SDL_asprintf(&APP.userPlugins, "%s%s", APP.folder, OPENECS_PLUGINS_FOLDER) < 0)
    {
        APP.userPlugins = nullptr;
    }

    if (SDL_asprintf(&APP.firstPartyPlugins, "%splugins/", SDL_GetBasePath()) < 0)
    {
        APP.firstPartyPlugins = nullptr;
    }

    // the folders are kept, as plugins are enabled later too
    // the menu Panel lists the plugins by folder: the tool's, named as its preset is, then OpenECS's own, then the user's (DESIGN 6.8)
    const char *menuFolders[] = {preset->pluginsFolder, APP.firstPartyPlugins, APP.userPlugins};
    const char *menuLabels[] = {preset->name != nullptr ? preset->name : "tool", "std", "user"};
    ECSIPlugins_SetMenuFolders(menuFolders, menuLabels, SDL_arraysize(menuFolders));
    const char *const *folders = APP.pluginFolders;
    const char *candidates[] = {preset->pluginsFolder, APP.userPlugins, APP.firstPartyPlugins};
    const char *origins[] = {"tool", "user", "openecs"};

    for (usz i = 0; i < SDL_arraysize(candidates); i++)
    {
        if (candidates[i] != nullptr)
        {
            APP.pluginOrigins[APP.pluginFolderCount] = origins[i];
            APP.pluginFolders[APP.pluginFolderCount++] = candidates[i];
        }
    }

    usz folderCount = APP.pluginFolderCount;

    // the plugins that the session disabled start disabled, and those that it enabled load after the preset's
    const ECSValue *disabled = ECSValue_GetTableField(preset->file, "disabled");
    const char **disabledNames = nullptr;

    for (usz i = 0; i < ECSValue_GetListCount(disabled); i++)
    {
        arrput(disabledNames, ECSValue_GetString(ECSValue_GetListItem(disabled, i), ""));
    }

    ECSIPlugins_SetDisabled(disabledNames, arrlenu(disabledNames));

    // reports name the file that asks for a plugin
    bool lastSession = APP.sessionPath != nullptr && APP.lastSession != nullptr && SDL_strcmp(APP.sessionPath, APP.lastSession) == 0;
    char *neededBy = ECSIApp_NamePluginsSource(lastSession);

    // the preset's plugins first, then the plugins that the settings files name for every tool; a test loads only what its preset names, and writing definitions loads every plugin it finds
    SHUResult result = ECSIPlugins_Load(folders, folderCount, ECSValue_GetTableField(preset->file, "depends"), neededBy != nullptr ? neededBy : "the preset");
    SHUResult enabledResult = ECSIPlugins_Load(folders, folderCount, ECSValue_GetTableField(preset->file, "enabled"), "the plugins the session enabled");
    result = result ? result : enabledResult;
    SHUResult extraResult = APP.test ? SHUResult_Ok : ECSIPlugins_Load(folders, folderCount, ECSISettings_GetPlugins(), "the settings files");
    ECSIPlugins_SetDisabled(nullptr, 0);
    arrfree(disabledNames);

    if (APP.definitions)
    {
        SHUResult everyResult = ECSIApp_LoadEveryPlugin(folders, folderCount);
        extraResult = extraResult ? extraResult : everyResult;
    }

    if (result == SHUResult_Err || extraResult == SHUResult_Err)
    {
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "Some plugins failed to load; their panels are shown as placeholders.");
    }

    // a last session that does not know its preset keeps the plugins it was saved with, even when the preset has changed since
    if (result && lastSession && APP.joinedPreset == nullptr)
    {
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "The last session keeps the plugins it was saved with. --fresh tries the preset '%s' in a run that keeps nothing.", APP.presetPath);
    }

    SDL_free(neededBy);

    // a manifest that is not valid, or a cycle of dependencies, is a mistake in the tool's files, so it stops the start; a missing or failed plugin only loses its panels
    ECSIApp_ExitOnFailure(result == SHUResult_ErrBadData || extraResult == SHUResult_ErrBadData ? SHUResult_ErrBadData : SHUResult_Ok, "loading the plugins", nullptr);
}

/// @brief Passes files to the function that the preset or session names in open, one call for each file, with its full path: a relative one starts at the current folder.
static void ECSIApp_OpenFiles(char **files, usz count)
{
    const char *open = ECSValue_GetString(ECSValue_GetTableField(APP.preset.file, "open"), nullptr);

    if (count > 0 && open == nullptr)
    {
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "The preset names no function to open files with, so %s not opened.", count == 1 ? "the file is" : "the files are");
        return;
    }

    for (usz i = 0; i < count; i++)
    {
        char *full = ECSIPath_GetFromOutside(files[i]);

        if (full == nullptr)
        {
            SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "Out of memory while opening '%s'.", files[i]);
        }
        else
        {
            (void)ECSIServices_CallOpen(open, full);
        }

        SDL_free(full);
    }
}

/// @brief Prepares the call that the command line asks for, which the loop's first pass makes: its function's plugin is loaded, and the log does not say again
/// what the call says of a service that fails (DESIGN 10.8).
static void ECSIApp_AskForCall(const ECSIArguments *arguments)
{
    ECSIApp_LoadPluginOf(arguments->call);
    ECSValue *off = nullptr;
    SHUResult result = ECSValue_Create(&off);
    ECSValue_SetBool(off, false);
    result = result ? result : ECSSetting_SetForRun(OPENECS_LOG_SERVICE_ERRORS, off);
    ECSValue_Destroy(&off);
    ECSIApp_ExitOnFailure(result, "preparing the call", arguments->call);
    ECSICalls_Ask(arguments->call, arguments->callArguments, arguments->callArgumentCount);
}

/// @brief Gives the shorter of two waits in milliseconds, where -1 means no wait.
static i32 ECSIApp_ShorterWait(i32 first, i32 second)
{
    return first < 0 || (second >= 0 && second < first) ? second : first;
}

/// @brief Gets how long the loop may wait before the window is drawn again, or a menu's entry's tooltip is due, which asks for the frame that shows it.
static i32 ECSIApp_GetFrameWait(void)
{
    i32 menuWait = ECSIMenus_GetWait();
    return ECSIApp_ShorterWait(menuWait, ECSIFrames_GetWait());
}

/// @brief Starts from a session in place of the preset: the session's identity wins, so it may name another tool. A session that names its preset takes the
/// preset's fields from it again, such as its settings and keys, and keeps what the user made (DESIGN 13.5).
static void ECSIApp_UseSession(const char *path)
{
    APP.sessionPath = SDL_strdup(path);
    ECSISession_FreeInfo(&APP.preset);
    SDL_free(APP.savedPreset);
    APP.savedPreset = nullptr;
    ECSIApp_ExitOnFailure(APP.sessionPath == nullptr ? SHUResult_ErrAllocation : ECSISession_ReadInfo(APP.sessionPath, &APP.preset), "reading the session", path);
    ECSIApp_ExitOnFailure(ECSISession_JoinPreset(APP.sessionPath, &APP.preset, APP.presetsFolder, &APP.joinedPreset, &APP.savedPreset), "reading the session's preset", path);
}

/// @brief Tells whether the tool's last session can be read. One that cannot is reported and moved aside, so the tool starts from its preset now and at the next start.
static bool ECSIApp_CheckLastSession(void)
{
    ECSIPresetInfo info = {0};
    SHUResult result = ECSISession_ReadInfo(APP.lastSession, &info);
    ECSISession_FreeInfo(&info);

    if (result)
    {
        char *aside = nullptr;
        bool moved = SDL_asprintf(&aside, "%s.unreadable", APP.lastSession) >= 0 && ECSIPath_Rename(APP.lastSession, aside);
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "The last session '%s' cannot be read (%s), so the tool starts from its preset.%s", APP.lastSession, SHUResult_String(result),
                    moved ? " The file is kept beside it, with '.unreadable' after its name." : "");
        SDL_free(aside);
    }

    return !result;
}

/// @brief Finds OpenECS's folder, opens the log file in it and finds the folder of the user's presets (DESIGN 16).
/// A test has no folders of the user; its presets field names the one that stands for theirs. A headless run, which may run beside the user's tool,
/// leaves the log file to it.
static void ECSIApp_FindUserFolders(void)
{
    if (APP.test)
    {
        APP.presetsFolder = ECSITest_GetPresetsFolder() == nullptr ? nullptr : SDL_strdup(ECSITest_GetPresetsFolder());
        return;
    }

    // a fresh run never reads or writes the real folder: its folder starts empty, and goes at quit (DESIGN 13.6)
    APP.folder = APP.fresh ? ECSIPath_MakeTemporary(nullptr, "OpenECS-fresh-") : ECSIApp_FindFolder();

    if (APP.fresh)
    {
        ECSIApp_ExitOnFailure(APP.folder == nullptr ? SHUResult_ErrFile : SHUResult_Ok, "making the fresh run's folder", nullptr);
        SDL_Log("A fresh run: OpenECS's folder is '%s', removed at quit.", APP.folder);
    }

    // the lines logged so far went to standard error only; from here, a failed start can name the log file
    char *logPath = nullptr;

    if (APP.folder != nullptr && !APP.headless && SDL_CreateDirectory(APP.folder) && SDL_asprintf(&logPath, "%s%s", APP.folder, OPENECS_LOG_FILE) >= 0)
    {
        ECSILog_OpenFile(logPath);
        APP.logFile = logPath;
    }

    if (APP.folder != nullptr && SDL_asprintf(&APP.presetsFolder, "%s%s", APP.folder, OPENECS_PRESETS_FOLDER) < 0)
    {
        ECSIApp_ExitOnFailure(SHUResult_ErrAllocation, "finding OpenECS's folder", nullptr);
    }
}

/// @brief Starts the list of presets, with the file that holds those that were opened, or a test's own.
static SHUResult ECSIApp_StartPresets(void)
{
    char *openedFile = nullptr;

    if (APP.folder != nullptr && SDL_asprintf(&openedFile, "%s%s", APP.folder, OPENECS_OPENED_FILE) < 0)
    {
        return SHUResult_ErrAllocation;
    }

    SHUResult result = ECSIPresets_Initialize(APP.presetsFolder, openedFile, APP.test ? ECSITest_GetOpened() : nullptr);
    SDL_free(openedFile);
    return result;
}

/// @brief Finds the tool's folder, by its app id, once its identity is known: its last session, its settings and its data folder, which
/// ECSPath_GetData gives (DESIGN 16). A test has no tool's folder, but its data folder is in the test's home, so a plugin under test keeps
/// its data there.
static void ECSIApp_FindToolFolder(void)
{
    char *testFolder = APP.test ? ECSIApp_FindFolder() : nullptr;
    const char *root = APP.test ? testFolder : APP.folder;
    char *toolFolder = nullptr;
    char *dataFolder = nullptr;

    if (root != nullptr && (SDL_asprintf(&toolFolder, "%s%s%s/", root, OPENECS_TOOLS_FOLDER, APP.preset.appID) < 0 || SDL_asprintf(&dataFolder, "%s%s", toolFolder, OPENECS_DATA_FOLDER) < 0))
    {
        ECSIApp_ExitOnFailure(SHUResult_ErrAllocation, "finding the tool's folder", nullptr);
    }

    ECSIApp_ExitOnFailure(ECSIPath_SetData(dataFolder), "finding the tool's data folder", dataFolder);
    SDL_free(dataFolder);
    SDL_free(testFolder);

    if (APP.test)
    {
        SDL_free(toolFolder);
        return;
    }

    APP.toolFolder = toolFolder;
    APP.lastSession = ECSISession_GetLastPath(APP.toolFolder);
}

/// @brief Renames a file of the tool's folder aside, with the version it belongs to in its name, such as settings-0.1.0.lua.
/// @return true if it is renamed, or there was no file.
static bool ECSIApp_SetAside(const char *name, const char *version)
{
    char *path = nullptr;
    char *aside = nullptr;
    bool done = SDL_asprintf(&path, "%s%s.lua", APP.toolFolder, name) >= 0 && SDL_asprintf(&aside, "%s%s-%s.lua", APP.toolFolder, name, version) >= 0 &&
                (!SDL_GetPathInfo(path, nullptr) || ECSIPath_Rename(path, aside));

    if (!done)
    {
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "Cannot set '%s' aside: %s", path != nullptr ? path : name, SDL_GetError());
    }

    SDL_free(path);
    SDL_free(aside);
    return done;
}

/// @brief Gives the version of the tool, which its preset has to name.
static const char *ECSIApp_GetVersion(void)
{
    return ECSValue_GetString(ECSValue_GetTableField(APP.preset.file, "version"), "0");
}

/// @brief Compares the version of the tool that wrote its last session with the version of the tool now (DESIGN 13.4). On a new version, the tool
/// starts its layout from its preset, and asks once whether to keep the user's settings of the tool; the settings for every tool are kept. The last
/// session, and the tool's settings that the user does not keep, are set aside with the old version in their names. Called before the settings are read.
/// A headless run, which asks nothing, leaves it to the tool's next start.
static void ECSIApp_CheckVersion(void)
{
    if (APP.headless || APP.lastSession == nullptr || !SDL_GetPathInfo(APP.lastSession, nullptr))
    {
        return;
    }

    // a last session that cannot be read is dealt with when it is opened
    ECSIPresetInfo info = {0};
    SHUResult result = ECSISession_ReadInfo(APP.lastSession, &info);
    const char *saved = ECSValue_GetString(ECSValue_GetTableField(info.file, "version"), "0");
    const char *current = ECSIApp_GetVersion();

    if (result || SDL_strcmp(saved, current) == 0)
    {
        ECSISession_FreeInfo(&info);
        return;
    }

    char *message = nullptr;
    SDL_asprintf(&message,
                 "%s is now version %s, and its last session is of version %s, so it starts with the layout of its preset.\n\n"
                 "Keep your settings of %s? Your settings for every tool are kept either way.",
                 APP.preset.appName, current, saved, APP.preset.appName);
    const SDL_MessageBoxButtonData buttons[] = {
        {SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT, 1, "Keep them"},
        {SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT, 0, "Set them aside"},
    };
    const SDL_MessageBoxData data = {.flags = SDL_MESSAGEBOX_INFORMATION, .title = APP.preset.appName, .message = message != nullptr ? message : "A new version of the tool starts.", .numbuttons = (int)SDL_arraysize(buttons), .buttons = buttons};

    // a system that cannot ask keeps the settings
    int chosen = 1;

    if (!SDL_ShowMessageBox(&data, &chosen))
    {
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "Cannot ask whether to keep the settings of the tool, so they are kept: %s", SDL_GetError());
        chosen = 1;
    }

    if (chosen == 0 && ECSIApp_SetAside(OPENECS_TOOL_SETTINGS_FILE, saved))
    {
        SDL_Log("The settings of %s %s are set aside as %s-%s.lua in '%s'.", APP.preset.appName, saved, OPENECS_TOOL_SETTINGS_FILE, saved, APP.toolFolder);
    }

    if (ECSIApp_SetAside("session", saved))
    {
        SDL_Log("%s is now version %s, so it starts from its preset; the last session of version %s is kept as session-%s.lua.", APP.preset.appName, current, saved, saved);
    }

    SDL_free(message);
    ECSISession_FreeInfo(&info);
}

/// @brief Gets the preset that the tool's entry in the system's launcher starts: the preset's path, and its name if it was named by one.
/// @param retName The name, or nullptr when the preset is named by its path.
/// @return The preset's path, or nullptr when the session names no preset.
static const char *ECSIApp_GetLauncherPreset(const char **retName)
{
    *retName = APP.savedPreset != nullptr && !ECSISession_IsPresetPath(APP.savedPreset) ? APP.savedPreset : nullptr;
    return APP.sessionPath == nullptr ? APP.presetPath : APP.joinedPreset;
}

/// @brief The Window menu's label of ecs.app.toggleLauncher: what it would do now.
static const char *ECSIApp_LauncherLabel(void)
{
    return ECSIDesktop_IsInstalled(&APP.preset) ? "Remove from launcher" : "Add to launcher";
}

/// @brief What the Window menu runs as ecs.app.toggleLauncher: it adds the tool to the system's launcher, as --install does, or removes it when it is
/// there, as --uninstall does (DESIGN 13.9).
static void ECSIApp_ToggleLauncher(void)
{
    const char *name = nullptr;
    const char *path = ECSIApp_GetLauncherPreset(&name);

    if (APP.test)
    {
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "A test does not change the system's launcher.");
    }
    else if (ECSIDesktop_IsInstalled(&APP.preset))
    {
        if (ECSIDesktop_Uninstall(&APP.preset))
        {
            SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "'%s' is not removed from the system's launcher.", APP.preset.appName);
        }
    }
    else if (path == nullptr)
    {
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "The session names no preset, so the launcher would have nothing to start.");
    }
    else if (ECSIDesktop_Install(&APP.preset, path, name, false))
    {
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "Cannot add '%s' to the system's launcher.", APP.preset.appName);
    }
}

/// @brief Writes an installed tool's entry in the system's launcher again, so a tool whose program moved, or was unpacked anew, fixes its entry
/// by starting once (DESIGN 13.9).
static void ECSIApp_RefreshLauncher(void)
{
    const char *name = nullptr;
    const char *path = ECSIApp_GetLauncherPreset(&name);

    if (!APP.test && !APP.headless && path != nullptr && ECSIDesktop_IsInstalled(&APP.preset) && ECSIDesktop_Install(&APP.preset, path, name, true))
    {
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "The entry of '%s' in the system's launcher is not written again.", APP.preset.appName);
    }
}

/// @brief Starts SDL's video. A test, and writing definitions, need no display; the environment variables still choose another driver.
static void ECSIApp_StartSDL(void)
{
    if (APP.test || APP.definitions)
    {
        SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "offscreen");
        SDL_SetHint(SDL_HINT_RENDER_DRIVER, "software");
        // the offscreen driver's display is smaller than most windows, which open no larger than their display
        SDL_SetHint(SDL_HINT_DISPLAY_USABLE_BOUNDS, OPENECS_TEST_DISPLAY);
    }

    // a headless run opens nothing on a display, also when the user's environment names the driver that their tools use
    if (APP.headless)
    {
        SDL_SetHintWithPriority(SDL_HINT_VIDEO_DRIVER, "offscreen", SDL_HINT_OVERRIDE);
    }

    // the core quits when the main window closes, after asking about unsaved work; SDL's own quit for the last window would come with the close and answer that question
    SDL_SetHint(SDL_HINT_QUIT_ON_LAST_WINDOW_CLOSE, "0");

    // a locked pointer moves as far as a free one, with the speed that the user set in their system, so a drag does not change its speed when it locks it
    SDL_SetHint(SDL_HINT_MOUSE_RELATIVE_SYSTEM_SCALE, "1");

    if (!SDL_Init(SDL_INIT_VIDEO))
    {
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "SDL failed to start: %s", SDL_GetError());
        ECSIApp_ExitOnFailure(SHUResult_ErrInternal, "starting SDL", nullptr);
    }

    // not every system tells of the layout that it starts with
    (void)ECSIKeyboard_ReadLayout();
}

/// @brief Writes the definition files of a plugin into the folder that the data names.
static SHUResult ECSIApp_WritePluginDefinitions(ECSPlugin plugin, void *data)
{
    return ECSIDefinitions_WritePlugin(plugin, data);
}

/// @brief Gives the folder of the examples beside the program (DESIGN 16); nullptr if it is not there, as OpenECS may come without it.
static const char *ECSIApp_FindExamples(void)
{
    if (APP.examplesFolder == nullptr && SDL_asprintf(&APP.examplesFolder, "%sexamples/", SDL_GetBasePath()) < 0)
    {
        APP.examplesFolder = nullptr;
    }

    SDL_PathInfo info;
    bool found = APP.examplesFolder != nullptr && SDL_GetPathInfo(APP.examplesFolder, &info) && info.type == SDL_PATHTYPE_DIRECTORY;
    return found ? APP.examplesFolder : nullptr;
}

#pragma endregion Source Only

const char *ECSPath_GetKnown(ECSKnownPath path)
{
    ECSILog_CheckMainThread(nullptr);
    ECSILog_Check(path >= 0 && path < ECSKnownPath_Count, nullptr);

    switch (path)
    {
    case ECSKnownPath_OpenECS:
        return APP.folder;
    case ECSKnownPath_Presets:
        return APP.presetsFolder;
    case ECSKnownPath_Plugins:
        return APP.userPlugins;
    case ECSKnownPath_Tool:
        return APP.toolFolder;
    case ECSKnownPath_Install:
        return SDL_GetBasePath();
    case ECSKnownPath_Log:
        return APP.logFile;
    case ECSKnownPath_Examples:
        return ECSIApp_FindExamples();
    default:
        return nullptr;
    }
}

SHUResult ECSApp_OpenURL(const char *url)
{
    ECSILog_CheckMainThread(SHUResult_ErrAssertion);
    ECSILog_Check(url != nullptr, SHUResult_ErrAssertion);

    // a test opens no program of the system's, which would outlive it
    if (APP.test)
    {
        SDL_LogInfo(SDL_LOG_CATEGORY_APPLICATION, "A test opens no URL: '%s'.", url);
        return SHUResult_Ok;
    }

    if (!SDL_OpenURL(url))
    {
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "Cannot open '%s': %s", url, SDL_GetError());
        return SHUResult_ErrInternal;
    }

    return SHUResult_Ok;
}

void ECSApp_Quit(void)
{
    ECSILog_CheckMainThread();

    // the main loop asks about unsaved work, as when the system or the main window's close button asks to quit
    SDL_Event event = {.type = SDL_EVENT_QUIT};
    SDL_PushEvent(&event);
}

/// @brief Asks on the main thread for a plugin that misused a function to be disabled. data is the request, which this takes.
static void ECSIApp_RequestMisusedPlugin(void *data)
{
    typeof(*APP.pluginRequests) *request = data;
    arrput(APP.pluginRequests, *request);
    SDL_free(request);
}

/// @brief Deals with a plugin's callback that misused a function (DESIGN 14.2): its panel faults, or its plugin is disabled when the pass ends.
static void ECSIApp_Misused(const ECSICallback *callback)
{
    if (callback->type == ECSICallbackType_Panel)
    {
        ECSIPanel_Fault(callback->panel, callback->misuse);
        ECSILayout_RequestFrame();
        return;
    }

    typeof(*APP.pluginRequests) *request = SDL_malloc(sizeof(*request));
    char *name = SDL_strdup(ECSIPlugin_GetName(callback->plugin));
    char *misuse = SDL_strdup(callback->misuse);

    if (request == nullptr || name == nullptr || misuse == nullptr)
    {
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "Plugin '%s' misused a function, and cannot be disabled: out of memory.", ECSIPlugin_GetName(callback->plugin));
        SDL_free(request);
        SDL_free(name);
        SDL_free(misuse);
        return;
    }

    *request = (typeof(*request)){.name = name, .enable = false, .misuse = misuse};

    // a worker thread's misuse is sent to the main thread, which changes plugins
    if (SDL_IsMainThread())
    {
        ECSIApp_RequestMisusedPlugin(request);
    }
    else
    {
        ECSITasks_RunOnMainThread(ECSIApp_RequestMisusedPlugin, request);
    }
}

/// @brief Notes a misuse as it happens: a test fails on it.
static void ECSIApp_Misuse(const char *message)
{
    ECSITest_NoteMisuse(message);
}

/// @brief Notes a misuse of a core function, which the Lua module found in an argument from Lua.
static void ECSIApp_NoteLuaMisuse(const char *message)
{
    ECSIPlugin_NoteMisuse(nullptr, message);
}

/// @brief Notes what kind of run the command line asks for (DESIGN 13.6). A test shows its tool's windows and starts from its own folders, whatever else is asked.
static void ECSIApp_SetKind(const ECSIArguments *arguments)
{
    APP.test = arguments->test != nullptr;
    APP.definitions = arguments->definitions != nullptr;
    APP.services = arguments->services && !APP.test;
    bool prints = APP.services || (arguments->call != nullptr && !APP.test);
    APP.headless = prints || (!APP.test && (arguments->headless || APP.definitions));
    APP.fresh = arguments->fresh && !APP.test;

    // a script reads what a call or the list of functions prints, so the log says only what goes wrong
    if (prints)
    {
        SDL_SetLogPriority(SDL_LOG_CATEGORY_APPLICATION, SDL_LOG_PRIORITY_WARN);
    }
}

void ECSIApp_Start(const ECSIArguments *arguments)
{
    SDL_assert(arguments != nullptr);

    ECSIApp_SetKind(arguments);
    SDL_Log("OpenECS %s, plugin API %d.", OPENECS_VERSION, OPENECS_API_VERSION);

    // every path of the program's own files starts here
    ECSIApp_ExitOnFailure(SDL_GetBasePath() == nullptr ? SHUResult_ErrNotFound : SHUResult_Ok, "finding the program's folder", nullptr);

    // read the preset first, because SDL needs the tool's identity before it starts
    ECSIApp_ExitOnFailure(ECSILua_Initialize(), "starting Lua", nullptr);
    ECSIApp_ExitOnFailure(ECSIEvents_Initialize(), "declaring the core's events", nullptr);
    ECSIEvents_SetHeard(ECSIPanels_Hear);
    ECSIApp_ExitOnFailure(ECSITasks_Initialize(ECSIApp_EndThread), "preparing worker threads", nullptr);
    ECSIApp_ExitOnFailure(ECSIServices_Initialize(), "preparing services", nullptr);
    ECSIApp_ExitOnFailure(ECSIServices_RegisterCore("ecs.app.quit", (ECSFunction)ECSApp_Quit, "void()", "Quit"), "registering the core's functions", nullptr);

    // a test names its preset and starts from it alone, without the user's files and folders
    char *testPreset = nullptr;

    if (APP.test)
    {
        ECSIApp_ExitOnFailure(ECSITest_Load(arguments->test, &testPreset), "reading the test", arguments->test);

        // a test's screenshots of one state match, so the hint holds still
        ECSITitleBar_HoldHint();
    }

    if (APP.test)
    {
        ECSIApp_SetTestHome();
    }

    ECSIApp_FindUserFolders();

    const char *presetName = APP.test ? testPreset : arguments->preset;
    ECSIApp_ExitOnFailure(ECSISession_FindPreset(&APP.presetPath, presetName, APP.presetsFolder), "finding the preset", presetName);
    ECSIApp_ExitOnFailure(ECSISession_ReadInfo(APP.presetPath, &APP.preset), "reading the preset", APP.presetPath);

    APP.savedPreset = ECSISession_NamePreset(APP.presetPath, APP.presetsFolder);
    ECSIApp_ExitOnFailure(APP.savedPreset == nullptr ? SHUResult_ErrAllocation : SHUResult_Ok, "naming the preset", presetName);
    SDL_free(testPreset);

    // a session on the command line, or the test's, replaces the preset; its identity wins, so it may name another tool
    const char *session = APP.test ? ECSITest_GetSession() : arguments->session;

    if (session != nullptr)
    {
        ECSIApp_UseSession(session);
    }

    // the tool's identity is known, so its folder is; a new version of the tool sets its last session aside before its settings are read
    ECSIApp_FindToolFolder();
    ECSIApp_CheckVersion();

    char *coreSettingsPath = nullptr;
    ECSIApp_ExitOnFailure(SDL_asprintf(&coreSettingsPath, "%s%s", SDL_GetBasePath(), OPENECS_CORE_SETTINGS_FILE) < 0 ? SHUResult_ErrAllocation : SHUResult_Ok, "finding the core's settings", nullptr);
    ECSIApp_ExitOnFailure(ECSISettings_Initialize(coreSettingsPath, ECSValue_GetTableField(APP.preset.file, "settings"), ECSValue_GetTableField(APP.preset.file, "themes"), ECSIApp_GetPresetSource(), APP.folder, APP.toolFolder), "reading the settings", nullptr);
    SDL_free(coreSettingsPath);

    // with ecs.keepSession, the tool's last session replaces the preset; a fresh run's folder has none, and a headless run leaves it to the user's tool
    if (APP.sessionPath == nullptr && !APP.headless && ECSISettings_PeekBool(OPENECS_KEEP_SESSION, false) && APP.lastSession != nullptr && SDL_GetPathInfo(APP.lastSession, nullptr) && ECSIApp_CheckLastSession())
    {
        ECSIApp_UseSession(APP.lastSession);
        ECSIApp_ExitOnFailure(ECSISettings_SetPreset(ECSValue_GetTableField(APP.preset.file, "settings"), ECSValue_GetTableField(APP.preset.file, "themes"), ECSIApp_GetPresetSource()), "reading the session's settings", APP.sessionPath);
    }

    const char *sourcePath = APP.sessionPath != nullptr ? APP.sessionPath : APP.presetPath;

    SDL_SetAppMetadata(APP.preset.appName, nullptr, APP.preset.appID);
    ECSIDesktop_SetAppID(APP.preset.appID);

    ECSIApp_StartSDL();

    // the system's theme is known once SDL has started
    ECSISettings_ApplyTheme();

    // the settings window lists the core's settings in this order: what most users look for first, and the colours, which are many, last
    ECSIApp_ExitOnFailure(ECSILook_DeclareSettings(), "declaring the interface's settings", nullptr);
    ECSIApp_ExitOnFailure(ECSILayout_Initialize(APP.headless), "declaring the layout settings", nullptr);
    ECSIApp_ExitOnFailure(ECSIFrames_DeclareSettings(), "declaring the frames' settings", nullptr);
    ECSIApp_ExitOnFailure(ECSIInput_Initialize(), "declaring the input settings", nullptr);
    ECSIApp_ExitOnFailure(ECSIKeys_Initialize(), "reading the keys", nullptr);
    ECSIApp_ExitOnFailure(ECSIApp_DeclareSettings(), "declaring the program's settings", nullptr);
    ECSIApp_ExitOnFailure(ECSIServices_DeclareSettings(), "declaring the services' settings", nullptr);
    ECSIApp_ExitOnFailure(ECSILook_Initialize(), "reading the interface's settings and font", nullptr);

    ECSIApp_ExitOnFailure(ECSIWindow_Initialize(APP.preset.appName), "preparing the window", nullptr);
    ECSIPopupViews_Initialize();
    ECSIPointer_Initialize();
    ECSIApp_ExitOnFailure(ECSIFrames_Initialize(), "opening the window", nullptr);
    ECSITitleBar_SetHint(ECSValue_GetString(ECSValue_GetTableField(APP.preset.file, "hint"), nullptr));
    // the icon's path is relative to the file whose app table gave it: the preset, or a session's preset, else the session (DESIGN 13.2)
    const char *iconSource = APP.presetPath;
    if (APP.sessionPath != nullptr)
    {
        iconSource = APP.joinedPreset != nullptr ? APP.joinedPreset : APP.sessionPath;
    }
    char *icon = ECSIDesktop_FindIcon(&APP.preset, iconSource);
    ECSIWindow_SetIcon(icon);
    SDL_free(icon);
    ECSITooltips_Initialize();
    ECSIApp_ExitOnFailure(ECSIMenus_Initialize(), "registering the core's functions", nullptr);
    ECSIDialogs_Initialize();

    // the layout is reset from the preset, or from the session the command line or the test named
    const char *origin = session != nullptr ? session : APP.presetPath;
    ECSISessionFolders folders = {.presets = APP.presetsFolder, .origin = origin, .preset = APP.savedPreset};
    ECSIApp_ExitOnFailure(ECSISession_Initialize(&folders, !APP.test && !APP.headless), "registering the session functions", nullptr);
    ECSIApp_ExitOnFailure(ECSIApp_StartPresets(), "preparing the list of presets", nullptr);
    ECSIApp_ExitOnFailure(ECSIServices_RegisterCore("ecs.app.toggleLauncher", (ECSFunction)ECSIApp_ToggleLauncher, "void()", "Add to launcher"), "registering the core's functions", nullptr);
    ECSIApp_ExitOnFailure(ECSIMenus_SetLabelOf("ecs.app.toggleLauncher", ECSIApp_LauncherLabel), "registering the core's functions", nullptr);
    ECSIApp_RefreshLauncher();

    ECSIBindings_Initialize();
    ECSIWorkers_Initialize();
    ECSIPluginHooks hooks = {.StartLua = ECSIBindings_StartPlugin, .RemoveRegistrations = ECSIApp_RemoveRegistrations, .Misused = ECSIApp_Misused, .Misuse = ECSIApp_Misuse};
    ECSIPlugins_SetHooks(&hooks);
    ECSILua_SetMisuseFunction(ECSIApp_NoteLuaMisuse);

    ECSIApp_LoadPlugins(&APP.preset);
    ECSIApp_ExitOnFailure(ECSISession_Apply(sourcePath, &APP.preset), "building the layout", nullptr);

    // the tool has started, so the launcher finds it again; a headless run, such as a script's, is no use of the user's
    if (!APP.headless && APP.savedPreset != nullptr && ECSValue_GetBool(ECSValue_GetTableField(APP.preset.file, "listed"), true))
    {
        ECSIPresets_Note(APP.savedPreset);
    }

    // misspelt names change nothing, so they are reported once everything is registered
    ECSISettings_ReportUndeclared();
    ECSIKeys_ReportUnknownFunctions(ECSValue_GetString(ECSValue_GetTableField(APP.preset.file, "hint"), nullptr));

    usz fileCount = APP.definitions ? 0 : arguments->fileCount;
    char **files = APP.test ? ECSITest_GetFiles(&fileCount) : arguments->files;
    ECSIApp_OpenFiles(files, fileCount);

    if (APP.headless && arguments->call != nullptr)
    {
        ECSIApp_AskForCall(arguments);
    }
}

int ECSIApp_Install(const ECSIArguments *arguments)
{
    SDL_assert(arguments != nullptr);

    SHUResult result = SDL_GetBasePath() == nullptr ? SHUResult_ErrNotFound : ECSILua_Initialize();
    ECSIApp_FindUserFolders();
    result = result ? result : ECSISession_FindPreset(&APP.presetPath, arguments->preset, APP.presetsFolder);
    result = result ? result : ECSISession_ReadInfo(APP.presetPath, &APP.preset);

    // a preset that its name finds keeps working when OpenECS moves its presets
    char *named = result ? nullptr : ECSISession_NamePreset(APP.presetPath, APP.presetsFolder);
    const char *name = named == nullptr || ECSISession_IsPresetPath(named) ? nullptr : named;
    result = result ? result : (arguments->install ? ECSIDesktop_Install(&APP.preset, APP.presetPath, name, false) : ECSIDesktop_Uninstall(&APP.preset));
    SDL_free(named);

    if (result)
    {
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "Could not %s the preset '%s' (%s).", arguments->install ? "install" : "uninstall", arguments->preset, SHUResult_String(result));
    }

    ECSISession_FreeInfo(&APP.preset);
    SDL_free(APP.presetPath);
    SDL_free(APP.folder);
    SDL_free(APP.presetsFolder);
    SDL_free(APP.logFile);
    ECSILua_Terminate();
    ECSISanitizers_CheckLeaks();
    SDL_Quit();
    ECSILog_CloseFile();
    return result ? 1 : 0;
}

int ECSIApp_Clean(const ECSIArguments *arguments)
{
    SDL_assert(arguments != nullptr);

    char *folder = ECSIApp_FindFolder();

    if (folder == nullptr)
    {
        return 1;
    }

    // asked once, unless --yes answers it; a system with no display to ask on needs --yes
    if (!arguments->yes)
    {
        char *message = nullptr;
        const SDL_MessageBoxButtonData buttons[] = {
            {.flags = SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT, .buttonID = 1, .text = "Remove"},
            {.flags = SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT, .buttonID = 0, .text = "Cancel"},
        };
        int answer = 0;

        if (SDL_asprintf(&message,
                         "Remove everything that OpenECS keeps on this computer?\n\nEvery tool's sessions, settings and data, your presets and plugins, and the log, in "
                         "'%s', and the tools' entries in the system's launcher. Your projects and files stay.\n\nThis cannot be undone.",
                         folder) < 0)
        {
            SDL_free(folder);
            return 1;
        }

        SDL_MessageBoxData box = {.flags = SDL_MESSAGEBOX_WARNING, .title = "Clean OpenECS", .message = message, .numbuttons = SDL_arraysize(buttons), .buttons = buttons};
        bool asked = SDL_ShowMessageBox(&box, &answer);
        SDL_free(message);

        if (!asked)
        {
            SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "Cannot ask before cleaning (%s). Run with --clean --yes to clean without the question.", SDL_GetError());
            SDL_free(folder);
            SDL_Quit();
            return 1;
        }

        if (answer != 1)
        {
            SDL_Log("Nothing is removed.");
            SDL_free(folder);
            SDL_Quit();
            return 0;
        }
    }

    // the entries first, since the user's presets, and the list of those that were opened, which name them are in the folder
    char *presets = nullptr;
    char *opened = nullptr;
    bool named = SDL_GetBasePath() != nullptr && SDL_asprintf(&presets, "%s%s", folder, OPENECS_PRESETS_FOLDER) >= 0 && SDL_asprintf(&opened, "%s%s", folder, OPENECS_OPENED_FILE) >= 0;
    SHUResult result = named ? ECSILua_Initialize() : SHUResult_ErrAllocation;
    result = result ? result : ECSIPresets_Initialize(presets, opened, nullptr);
    usz entries = result ? 0 : ECSIDesktop_RemoveAll(presets);
    bool removed = !result && ECSIPath_RemoveTree(folder);

    if (removed)
    {
        SDL_Log("Removed '%s', and %zu of the tools' entries in the system's launcher.", folder, (size_t)entries);
    }
    else
    {
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "OpenECS is not cleaned: '%s' is not removed (%s).", folder, result ? SHUResult_String(result) : "a file stays");
    }

    ECSIPresets_Terminate();
    SDL_free(opened);
    SDL_free(presets);
    SDL_free(folder);

    if (!result)
    {
        ECSILua_Terminate();
    }

    ECSISanitizers_CheckLeaks();
    SDL_Quit();
    return removed ? 0 : 1;
}

const char *ECSApp_GetName(void)
{
    ECSILog_CheckMainThread("");

    return APP.preset.appName;
}

const char *ECSApp_GetID(void)
{
    ECSILog_CheckMainThread("");

    return APP.preset.appID;
}

const char *ECSApp_GetVersion(void)
{
    ECSILog_CheckMainThread("");

    return ECSIApp_GetVersion();
}

bool ECSApp_IsFresh(void)
{
    ECSILog_CheckMainThread(false);

    return APP.fresh;
}

bool ECSApp_IsHeadless(void)
{
    ECSILog_CheckMainThread(false);

    return APP.headless;
}

bool ECSApp_IsTest(void)
{
    ECSILog_CheckMainThread(false);

    return APP.test || APP.definitions;
}

bool ECSApp_IsFocused(void)
{
    ECSILog_CheckMainThread(false);

    return SDL_GetKeyboardFocus() != nullptr;
}

SHUResult ECSIApp_WriteDefinitions(const char *folder)
{
    SDL_assert(folder != nullptr);

    char *path = nullptr;
    usz length = SDL_strlen(folder);

    if (SDL_asprintf(&path, "%s%s", folder, length > 0 && ECSPath_IsSeparator(folder[length - 1]) ? "" : "/") < 0)
    {
        return SHUResult_ErrAllocation;
    }

    if (!SDL_CreateDirectory(path))
    {
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "Cannot make the folder '%s': %s", path, SDL_GetError());
        SDL_free(path);
        return SHUResult_ErrFile;
    }

    // the plugin interface first, so the folder holds everything a plugin's author includes
    SHUResult result = ECSIDefinitions_WriteInterface(path);
    SHUResult written = ECSIPlugins_ForEach(ECSIApp_WritePluginDefinitions, path);
    result = result ? result : written;

    SDL_Log("The plugin interface and the definition files written to '%s'.", path);
    SDL_free(path);
    return result;
}

/// @brief Tells whether a panel's type belongs to one of some plugins.
static bool ECSIApp_PanelOfPlugins(ECSPanel panel, const ECSPlugin *plugins)
{
    for (usz i = 0; panel->type != nullptr && i < arrlenu(plugins); i++)
    {
        if (panel->type->plugin == plugins[i])
        {
            return true;
        }
    }

    return false;
}

/// @brief Sets whether the session names a plugin in its enabled list: a plugin the user enables that the preset does not load.
static void ECSIApp_NoteEnabled(const char *name, bool enabled)
{
    ECSValue *file = APP.preset.file;
    ECSValue *list = nullptr;
    const ECSValue *old = ECSValue_GetTableField(file, "enabled");
    char **kept = nullptr;

    for (usz i = 0; i < ECSValue_GetListCount(old); i++)
    {
        const char *item = ECSValue_GetString(ECSValue_GetListItem(old, i), "");

        if (SDL_strcmp(item, name) != 0)
        {
            arrput(kept, SDL_strdup(item));
        }
    }

    if (enabled && ECSValue_GetTableField(ECSValue_GetTableField(file, "depends"), name) == nullptr)
    {
        arrput(kept, SDL_strdup(name));
    }

    // the list is written again without the name, and with it if it is enabled
    if (!ECSValue_SetTableField(file, "enabled", &list))
    {
        ECSValue_SetTable(list);

        for (usz i = 0; i < arrlenu(kept); i++)
        {
            ECSValue *item = nullptr;

            if (kept[i] != nullptr && (ECSValue_AddListItem(list, &item) || ECSValue_SetString(item, kept[i])))
            {
                SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "The session cannot name the plugin '%s': out of memory.", kept[i]);
            }
        }
    }

    for (usz i = 0; i < arrlenu(kept); i++)
    {
        SDL_free(kept[i]);
    }

    arrfree(kept);
}

/// @brief Disables plugins, the last loaded first, and makes their panels placeholders that keep their state.
/// @param affected The panels of the plugins.
/// @param misuse What a misuse said, or nullptr.
/// @param noted The session notes the plugins as disabled; a reload, which enables them again, does not.
static void ECSIApp_UnloadPlugins(ECSPlugin *plugins, ECSPanel *affected, const char *misuse, bool noted)
{
    // popups may belong to the plugins' panels, so every popup closes, and their Closed functions run while the plugins' code is loaded
    ECSIPopups_CloseAll();
    ECSIEvents_Deliver();
    ECSIPopups_DestroyClosed();

    for (usz i = 0; i < arrlenu(plugins); i++)
    {
        for (usz j = 0; j < arrlenu(affected); j++)
        {
            if (affected[j]->type != nullptr && affected[j]->type->plugin == plugins[i])
            {
                ECSIPanel_Unload(affected[j]);
            }
        }

        ECSIApp_StopPluginCode(plugins[i]);
        ECSIServices_DestroyHandlesOfPlugin(plugins[i]);

        if (noted)
        {
            ECSIApp_NoteEnabled(ECSIPlugin_GetName(plugins[i]), false);
        }

        ECSIPlugins_Disable(plugins[i], misuse);
    }

    ECSIApp_FreeEndedPlugins();
    ECSIEvents_EmitCore("ecs.pluginsChanged", nullptr);
    ECSILayout_RequestFrame();
}

/// @brief Disables a plugin that no enabled plugin depends on, after asking about the unsaved work of its panels, which become placeholders.
/// A plugin that misused a function is disabled without asking, with the plugins that depend on it (DESIGN 9.10).
/// @param misuse What the misuse said, or nullptr when the disable was asked for.
static void ECSIApp_DisablePlugin(const char *name, const char *misuse)
{
    ECSPlugin target = ECSIPlugins_Get(name);

    if (target == nullptr)
    {
        // a plugin that misused a function twice in a pass is disabled once
        if (misuse == nullptr)
        {
            SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "Plugin '%s' is not enabled, so it is not disabled.", name);
        }

        return;
    }

    ECSPlugin *plugins = ECSIPlugins_GetDependents(target);

    // the last loaded goes first, so the first one depends on the plugin when any does
    if (misuse == nullptr && arrlenu(plugins) > 1)
    {
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "Plugin '%s' is not disabled, as the enabled plugin '%s' depends on it. Disable that one first.", name,
                    ECSIPlugin_GetName(plugins[0]));
        arrfree(plugins);
        return;
    }

    ECSPanel *panels = ECSILayout_GetPanels();
    ECSPanel *affected = nullptr;

    for (usz i = 0; i < arrlenu(panels); i++)
    {
        if (ECSIApp_PanelOfPlugins(panels[i], plugins))
        {
            arrput(affected, panels[i]);
        }
    }

    // Cancel keeps every plugin enabled; a misuse is not asked about, and each panel keeps its state in its placeholder
    if (misuse != nullptr)
    {
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "Plugin '%s' is disabled, with the plugins that depend on it, because it misused a function.", name);
    }

    if (misuse != nullptr || ECSIPanels_ConfirmClose(affected, arrlenu(affected), false))
    {
        ECSIApp_UnloadPlugins(plugins, affected, misuse, true);
    }

    arrfree(affected);
    arrfree(panels);
    arrfree(plugins);
}

/// @brief Enables a plugin and the plugins it depends on, and creates again the placeholders of their panels.
/// @param noted Whether the tool's list of enabled plugins gets it, as when the user enables it; not for a reload, which leaves the list as it is.
static void ECSIApp_EnablePlugin(const char *name, bool noted)
{
    if (ECSIPlugins_Get(name) != nullptr)
    {
        return;
    }

    // a plugin that was disabled in this pass, as for a reload, loads its library anew: the one that waits to be unloaded goes first, after the
    // functions that the plugin's threads sent
    ECSITasks_RunMain();
    ECSIPlugins_UnloadDisabled();

    if (ECSIPlugins_Enable(APP.pluginFolders, APP.pluginFolderCount, name))
    {
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "Plugin '%s' could not be enabled.", name);
        return;
    }

    if (noted)
    {
        ECSIApp_NoteEnabled(name, true);
    }

    ECSPanel *panels = ECSILayout_GetPanels();

    // the placeholders of the panel types that now run come back, from the state they kept; panels that failed stay as they are
    for (usz i = 0; i < arrlenu(panels); i++)
    {
        if (panels[i]->type == nullptr && panels[i]->fault == nullptr && ECSIPlugins_OwnerRuns(panels[i]->typeName))
        {
            (void)ECSIPanel_Restart(panels[i]);
        }
    }

    arrfree(panels);
    ECSIEvents_EmitCore("ecs.pluginsChanged", nullptr);
    ECSILayout_RequestFrame();
}

/// @brief Frees a list of plugins' names.
static void ECSIApp_FreeNames(char **names)
{
    for (usz i = 0; i < arrlenu(names); i++)
    {
        SDL_free(names[i]);
    }

    arrfree(names);
}

/// @brief Reloads a plugin and the plugins that depend on it (DESIGN 9.11): disables them without asking, as their panels keep their state, and enables them again.
/// A plugin that a reload failed to start waits, disabled, for the next change of its files, which enables it and the plugins disabled with it.
static void ECSIApp_ReloadPlugin(const char *name)
{
    ECSPlugin target = ECSIPlugins_Get(name);
    char **names = nullptr;

    if (target != nullptr)
    {
        ECSPlugin *plugins = ECSIPlugins_GetDependents(target);
        ECSPanel *panels = ECSILayout_GetPanels();
        ECSPanel *affected = nullptr;

        for (usz i = 0; i < arrlenu(plugins); i++)
        {
            arrput(names, SDL_strdup(ECSIPlugin_GetName(plugins[i])));
        }

        for (usz i = 0; i < arrlenu(panels); i++)
        {
            if (ECSIApp_PanelOfPlugins(panels[i], plugins))
            {
                arrput(affected, panels[i]);
            }
        }

        if (arrlenu(plugins) > 1)
        {
            SDL_LogDebug(SDL_LOG_CATEGORY_APPLICATION, "Plugin '%s' reloads, with the %zu plugins that depend on it.", name, arrlenu(plugins) - 1);
        }
        else
        {
            SDL_LogDebug(SDL_LOG_CATEGORY_APPLICATION, "Plugin '%s' reloads.", name);
        }

        ECSIApp_UnloadPlugins(plugins, affected, nullptr, false);
        arrfree(affected);
        arrfree(panels);
        arrfree(plugins);
    }
    else
    {
        for (usz i = 0; i < arrlenu(APP.waiting); i++)
        {
            if (SDL_strcmp(APP.waiting[i].name, name) == 0)
            {
                names = APP.waiting[i].group;
                SDL_free(APP.waiting[i].name);
                arrdel(APP.waiting, i);
                break;
            }
        }

        if (names == nullptr)
        {
            SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "Plugin '%s' is not enabled, so it is not reloaded.", name);
            return;
        }
    }

    // the plugin first, then the plugins that depend on it, in the order they loaded
    for (usz i = arrlenu(names); i-- > 0;)
    {
        if (names[i] != nullptr)
        {
            ECSIApp_EnablePlugin(names[i], false);
        }
    }

    if (ECSIPlugins_Get(name) != nullptr)
    {
        ECSIApp_FreeNames(names);
        return;
    }

    char *copy = SDL_strdup(name);

    if (copy == nullptr)
    {
        ECSIApp_FreeNames(names);
        return;
    }

    SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "Plugin '%s' could not be reloaded; it starts again when its files change.", name);
    ECSIPlugins_SetWaiting(name, true);
    arrput(APP.waiting, ((typeof(*APP.waiting)){.name = copy, .group = names}));
}

/// @brief Frees requests to change plugins, once they are carried out, or when the program ends before that.
static void ECSIApp_FreePluginRequests(typeof(APP.pluginRequests) requests)
{
    for (usz i = 0; i < arrlenu(requests); i++)
    {
        SDL_free(requests[i].name);
        SDL_free(requests[i].misuse);
    }

    arrfree(requests);
}

/// @brief Makes the changes to plugins that were asked for during the pass, now that no plugin's code runs.
static void ECSIApp_ChangePlugins(void)
{
    // a change runs plugins' code, whose misuse asks for more; those wait for the next pass
    typeof(APP.pluginRequests) requests = APP.pluginRequests;
    APP.pluginRequests = nullptr;

    for (usz i = 0; i < arrlenu(requests); i++)
    {
        if (requests[i].reload)
        {
            ECSIApp_ReloadPlugin(requests[i].name);
        }
        else if (requests[i].enable)
        {
            ECSIApp_EnablePlugin(requests[i].name, true);
        }
        else
        {
            ECSIApp_DisablePlugin(requests[i].name, requests[i].misuse);
        }
    }

    ECSIApp_FreePluginRequests(requests);

    // a plugin whose code failed, as the program started or now
    ECSIApp_FreeEndedPlugins();
}

/// @brief Asks for a plugin to be enabled, disabled or reloaded when the current pass of the main loop ends.
static SHUResult ECSIApp_RequestPlugin(const char *name, bool enable, bool reload)
{
    SDL_assert(name != nullptr);

    char *copy = SDL_strdup(name);

    if (copy == nullptr)
    {
        return SHUResult_ErrAllocation;
    }

    arrput(APP.pluginRequests, ((typeof(*APP.pluginRequests)){.name = copy, .enable = enable, .reload = reload}));
    return SHUResult_Ok;
}

SHUResult ECSPlugins_Enable(const char *name)
{
    ECSILog_CheckMainThread(SHUResult_ErrAssertion);
    ECSILog_Check(name != nullptr, SHUResult_ErrAssertion);

    return ECSIApp_RequestPlugin(name, true, false);
}

SHUResult ECSPlugins_Disable(const char *name)
{
    ECSILog_CheckMainThread(SHUResult_ErrAssertion);
    ECSILog_Check(name != nullptr, SHUResult_ErrAssertion);

    return ECSIApp_RequestPlugin(name, false, false);
}

SHUResult ECSPlugins_Reload(const char *name)
{
    ECSILog_CheckMainThread(SHUResult_ErrAssertion);
    ECSILog_Check(name != nullptr, SHUResult_ErrAssertion);

    return ECSIApp_RequestPlugin(name, false, true);
}

/// @brief Asks for the plugins whose files changed to be reloaded, when ecs.reloadPlugins is on and the interval has passed.
static void ECSIApp_WatchPlugins(void)
{
    u64 now = SDL_GetTicksNS();

    if (!APP.watch || now < APP.nextWatch)
    {
        return;
    }

    APP.nextWatch = now + APP.watchInterval;
    char **changed = ECSIPlugins_FindChanged();

    for (usz i = 0; i < arrlenu(changed); i++)
    {
        (void)ECSIApp_RequestPlugin(changed[i], false, true);
    }

    ECSIApp_FreeNames(changed);
}

/// @brief Gives how long the main loop may wait before the plugins' files are checked, in milliseconds, or -1 when they are not watched.
static i32 ECSIApp_GetWatchWait(void)
{
    return APP.watch ? ECSITimers_GetWaitUntil(APP.nextWatch) : -1;
}

/// @brief Reads ecs.reloadPlugins and ecs.reloadInterval. Also their Changed function.
static void ECSIApp_ReadReloadSettings(void *data)
{
    (void)data;

    APP.watch = ECSValue_GetBool(ECSSetting_Get(OPENECS_RELOAD_PLUGINS), false);
    f64 seconds = ECSValue_GetNumber(ECSSetting_Get(OPENECS_RELOAD_INTERVAL), 1.0);
    APP.watchInterval = (u64)(seconds * (f64)SDL_NS_PER_SECOND);
    APP.nextWatch = SDL_GetTicksNS() + APP.watchInterval;
    ECSIPlugins_SetCopyLibraries(APP.watch);
}

SHUResult ECSPlugins_List(ECSValue *retList)
{
    ECSILog_CheckMainThread(SHUResult_ErrAssertion);
    ECSILog_Check(retList != nullptr, SHUResult_ErrAssertion);
    return ECSIPlugins_List(APP.pluginFolders, APP.pluginOrigins, APP.pluginFolderCount, retList);
}

/// @brief Waits for the next event, or some time. A headless run has no display to wait for: SDL would look for its events a thousand times a second, so it
/// waits for the functions that other threads send instead, and looks for SDL's events now and then.
/// @param wait The longest wait in milliseconds, or -1 for no limit.
/// @return true if there is an event.
static bool ECSIApp_WaitForEvent(SDL_Event *retEvent, i32 wait)
{
    if (!APP.headless)
    {
        return SDL_WaitEventTimeout(retEvent, wait);
    }

    if (SDL_PollEvent(retEvent))
    {
        return true;
    }

    ECSITasks_Wait(ECSIApp_ShorterWait(wait, OPENECS_HEADLESS_WAIT));
    return SDL_PollEvent(retEvent);
}

int ECSIApp_Run(void)
{
    if (APP.services)
    {
        ECSICalls_PrintOffered();
        return 0;
    }

    // event-driven loop: it waits for input, the next timer, queued events, the next frame, the test's next step or the call that the command line asks for
    bool running = true;

    while (running)
    {
        SDL_Event event;
        i32 wait = ECSIApp_ShorterWait(ECSIEvents_GetWait(), ECSIApp_GetFrameWait());
        wait = ECSIApp_ShorterWait(wait, ECSITest_GetWait());
        wait = ECSIApp_ShorterWait(wait, ECSICalls_GetWait());
        wait = ECSIApp_ShorterWait(wait, ECSIApp_GetWatchWait());
        wait = ECSIApp_ShorterWait(wait, ECSITasks_GetWait());
        (void)ECSIProfile_SetStep(ECSIProfileStep_Wait);
        bool woken = ECSIApp_WaitForEvent(&event, wait);
        (void)ECSIProfile_SetStep(ECSIProfileStep_Input);

        if (woken)
        {
            do
            {
                running = ECSIInput_Handle(&event);
            } while (running && SDL_PollEvent(&event));
        }

        if (!running)
        {
            break;
        }

        // functions that other threads sent run here, then the code of the plugins disabled before them is unloaded
        ECSITasks_RunMain();
        ECSIPlugins_UnloadDisabled();
        (void)ECSIProfile_SetStep(ECSIProfileStep_Timers);
        ECSITimers_Run();
        (void)ECSIProfile_SetStep(ECSIProfileStep_Events);
        ECSIEvents_Deliver();

        // a setting may change how any panel or popup looks, such as a colour of the theme, so all of them draw again
        if (ECSISettings_DeliverChanges())
        {
            ECSIPanels_RedrawAll();
            ECSIPopups_RedrawAll();
            ECSILayout_RequestFrame();
        }

        // popups of closed or hidden panels close, and their Closed functions run before the panels are destroyed; a panel that lost its right to the locked pointer hears it
        ECSIPopups_CloseHidden();
        ECSIMenus_Update();
        ECSIInput_UpdatePointerLock();
        ECSIEvents_Deliver();
        ECSIPanels_DestroyClosed();
        ECSIPopups_DestroyClosed();
        ECSIApp_WatchPlugins();
        ECSIApp_ChangePlugins();

        // closing the last panel quits, as nothing is left to show
        if (ECSILayout_WasEmptied())
        {
            SDL_Log("The last panel is closed, so OpenECS quits.");
            break;
        }

        ECSIInput_UpdateTextInput();

        // the title bar's menus and buttons follow the settings, the plugins and the focused panel
        ECSIMenus_UpdateTitleBar();

        // while a test runs, frames are not paced, so each step of the test sees a drawn window
        i32 frameWait = ECSIApp_GetFrameWait();

        if (frameWait == 0 || (frameWait > 0 && ECSITest_IsRunning()))
        {
            ECSIFrames_Render(SDL_GetTicksNS());
        }

        // after the frame, so the user picks a colour of what the callback that asked for it left, such as without the menu it was chosen in
        ECSIColorPick_Start();
        ECSIProfile_EndPass();

        // a session opened in this pass replaces the program once it stops, and a call ends the run with it
        running = ECSITest_Step() && ECSICalls_Step() && ECSISession_GetNext() == nullptr;
    }

    // a test makes no call
    return SDL_max(ECSITest_GetStatus(), ECSICalls_GetStatus());
}

ECSIRestart ECSIApp_Stop(void)
{
    ECSITest_Terminate();

    // the setting in effect when the tool quits decides; a tool whose panels were all closed starts from its preset the next time
    bool keep = APP.lastSession != nullptr && !APP.headless && ECSValue_GetBool(ECSSetting_Get(OPENECS_KEEP_SESSION), false);

    if (keep && ECSILayout_WasEmptied())
    {
        SDL_RemovePath(APP.lastSession);
    }
    else if (keep && ECSSession_Save(APP.lastSession) == SHUResult_Ok)
    {
        SDL_LogDebug(SDL_LOG_CATEGORY_APPLICATION, "Session saved to '%s'.", APP.lastSession);
    }

    // popups close before their panels; panels are destroyed before the renderer that made their textures and before their types, handles' objects before their plugins shut down, and plugins before they are unloaded
    ECSIInput_Terminate();
    ECSIColorPick_Terminate();
    ECSIDialogs_Terminate();
    ECSIClipboard_Terminate();
    ECSITooltips_Terminate();
    ECSIMenus_Terminate();
    ECSIKeys_Terminate();
    ECSIPopups_Terminate();
    ECSILayout_Terminate();
    ECSIFrames_Terminate();
    ECSIPointer_Terminate();
    ECSIMenuViews_Terminate();
    ECSITitleBar_Terminate();
    ECSIPopupViews_Terminate();
    ECSIWindow_Terminate();
    ECSILook_Terminate();
    ECSIPanels_Terminate();
    ECSIServices_DestroyHandles();

    // no work runs in the background on what the plugins free: running work finishes first, and waiting work is dropped
    ECSITasks_Stop();
    ECSIOffers_EndCallsOf(nullptr);

    // the work that finished may have made handles, such as an image that was read, which their functions still hold
    ECSIServices_DestroyHandles();

    // plugins shut down while timers, events and the functions of other plugins still work, and their code is unloaded later; the GPU device goes after them, since they may hold its objects
    ECSIPlugins_Destroy();

    // what the plugins' own threads sent until their Destroy waited for them still runs, while the core's functions work and their code is loaded
    ECSITasks_End();
    ECSIGpu_Terminate();
    ECSIWorkers_Terminate();
    ECSIOffers_Terminate();
    ECSIServices_Terminate();
    ECSITimers_Terminate();
    ECSIProfile_Terminate();
    ECSITasks_Terminate();
    ECSIEvents_Terminate();
    ECSIPlugins_ReportRepeatedErrors();
    ECSIPlugins_Unload();
    ECSISettings_Terminate();
    ECSIKeyboard_Terminate();
    ECSIPath_Terminate();
    ECSIBindings_Terminate();
    ECSIRestart restart = {.option = ECSISession_GetNextOption(), .fresh = APP.fresh};
    restart.path = ECSISession_GetNext() == nullptr ? nullptr : SDL_strdup(ECSISession_GetNext());
    ECSISession_Terminate();
    ECSIPresets_Terminate();
    ECSISession_FreeInfo(&APP.preset);
    SDL_free(APP.presetPath);
    SDL_free(APP.sessionPath);
    SDL_free(APP.joinedPreset);
    SDL_free(APP.savedPreset);
    SDL_free(APP.lastSession);

    ECSIApp_RemoveFreshFolder();
    ECSIApp_RemoveTestHome();
    SDL_free(APP.folder);
    SDL_free(APP.presetsFolder);
    SDL_free(APP.toolFolder);
    SDL_free(APP.userPlugins);
    SDL_free(APP.logFile);
    SDL_free(APP.firstPartyPlugins);
    SDL_free(APP.examplesFolder);

    ECSIApp_FreePluginRequests(APP.pluginRequests);
    APP.pluginRequests = nullptr;

    for (usz i = 0; i < arrlenu(APP.waiting); i++)
    {
        SDL_free(APP.waiting[i].name);
        ECSIApp_FreeNames(APP.waiting[i].group);
    }

    arrfree(APP.waiting);
    ECSILua_Terminate();

    // the lines that wait for ecs.logged are freed before the check for leaks
    ECSILog_Terminate();

    // Debug builds check for leaks here, when OpenECS has freed its memory but SDL still holds its own
    ECSISanitizers_CheckLeaks();

    SDL_Quit();
    ECSILog_CloseFile();
    return restart;
}
