#pragma once

// Session: reading presets and sessions, building the workspaces they describe, and saving sessions.

#include "base/Values.h"
#include "runtime/Plugins.h"

#pragma region Declarations

/// @brief What a preset says about its tool before anything starts.
typedef struct ECSIPresetInfo
{
    char *name;
    char *appID;
    char *appName;
    char *pluginsFolder; // nullptr if the preset names none; ends with a separator
    ECSValue *file;      // the whole file; its depends field names the plugins it needs
} ECSIPresetInfo;

/// @brief Folders of the files that presets and sessions are read from and written to. Each ends with a separator, or is nullptr if there is none.
typedef struct ECSISessionFolders
{
    const char *presets; // the user's presets
    const char *tools;   // the folder of the tools' folders, tools/ in OpenECS's folder, which hold each tool's last session
    const char *origin;  // the preset, or the session the command line named, that ecs.layout.reset builds the layout from
    const char *preset;  // how a saved session names its preset: a name, or an absolute path; nullptr when the session does not know its preset
} ECSISessionFolders;

/// @brief Tells whether a preset is named by its path rather than by its name: a path has a folder or ends with .lua.
/// @param nameOrPath The preset's name or path.
/// @return true if it is a path.
bool ECSISession_IsPresetPath(const char *nameOrPath);

/// @brief Finds a preset's file.
/// @param retPath The path. Free it with SDL_free.
/// @param nameOrPath A preset name, looked up in the user's presets, then in the presets shipped with OpenECS; or a path, which has a '/' or ends with .lua.
/// @param userFolder The user's presets folder, ending with a separator, or nullptr.
/// @return SHUResult_Ok, or SHUResult_ErrAllocation.
SHUWUR SHUResult ECSISession_FindPreset(char **retPath, const char *nameOrPath, const char *userFolder);

/// @brief Names a preset as a saved session and a desktop entry name it (DESIGN 13.4): by its name, when ECSISession_FindPreset finds this file by it, so it is found when
/// OpenECS moves, or else by its absolute path, so it is found from any folder.
/// @param path The preset's path.
/// @param userFolder The user's presets folder, ending with a separator, or nullptr.
/// @return The name or the path, or nullptr if memory ran out. Free it with SDL_free.
char *ECSISession_NamePreset(const char *path, const char *userFolder);

/// @brief Finds a tool's last session file, session.lua in the tool's folder (DESIGN 16).
/// @param toolsFolder The folder of the tools' folders, ending with a separator, or nullptr.
/// @param appID The tool's app id.
/// @return The path, or nullptr if there is no folder of tools. Free it with SDL_free.
char *ECSISession_GetLastPath(const char *toolsFolder, const char *appID);

/// @brief Reads a preset's identity and the plugins it needs.
/// @param path Path of the preset.
/// @param retInfo What the preset says. Free it with ECSISession_FreeInfo, also after a failure.
/// @return SHUResult_Ok, SHUResult_ErrAllocation, or the error of the Lua module.
SHUWUR SHUResult ECSISession_ReadInfo(const char *path, ECSIPresetInfo *retInfo);

/// @brief Frees what ECSISession_ReadInfo read.
/// @param info What the preset said.
void ECSISession_FreeInfo(ECSIPresetInfo *info);

/// @brief Gives a session the fields of the preset that it names again: the session keeps its workspaces, the plugins' state and the plugins the user
/// enabled and disabled, and the preset gives the rest, such as its settings and keys (DESIGN 13.5). A session that names no preset is kept as it is, and so is
/// one whose preset cannot be read, which is reported.
/// @param path Path of the session, which a preset's relative path starts from.
/// @param session What ECSISession_ReadInfo read from the session. It becomes the joined file, with the preset's identity and plugins folder.
/// @param presetsFolder The user's presets folder, ending with a separator, or nullptr; a preset's name is looked up in it first.
/// @param retPresetPath The path of the preset, or nullptr when nothing is joined. Free it with SDL_free.
/// @param retPreset How a saved session names the preset again, as ECSISession_NamePreset gives it; nullptr when nothing is joined. Free it with SDL_free.
/// @return SHUResult_Ok, or SHUResult_ErrAllocation.
SHUWUR SHUResult ECSISession_JoinPreset(const char *path, ECSIPresetInfo *session, const char *presetsFolder, char **retPresetPath, char **retPreset);

/// @brief Builds the workspaces that a preset or session describes, creates their panels, and shows the current workspace. A bad part of the file is reported with its path, such as workspaces[1].windows[1], and skipped. A headless run gets the keys, the menus and the plugins' state alone.
/// @param path Path of the file, for reports.
/// @param info What ECSISession_ReadInfo read from the file.
/// @return SHUResult_Ok, SHUResult_ErrBadData if the file has no workspaces, or SHUResult_ErrAllocation.
SHUWUR SHUResult ECSISession_Apply(const char *path, const ECSIPresetInfo *info);

/// @brief Builds a session: the file that ECSISession_Apply applied, with the current workspaces, panels and their saved state.
/// @param retSession The value to fill.
/// @return SHUResult_Ok, or SHUResult_ErrAllocation.
SHUWUR SHUResult ECSISession_Build(ECSValue *retSession);

/// @brief Keeps the folders, and registers the core's function ecs.layout.reset for keys and menus.
/// @param folders The folders.
/// @param canOpen false during a test, which starts from its preset alone, and in a headless run: neither can restart; ECSSession_Open and ECSSession_OpenPreset then refuse.
/// @return SHUResult_Ok, or SHUResult_ErrAllocation.
SHUWUR SHUResult ECSISession_Initialize(const ECSISessionFolders *folders, bool canOpen);

/// @brief Gets the session or preset that ECSSession_Open or ECSSession_OpenPreset chose, which OpenECS starts again from once it stops.
/// @return The file's path, or nullptr. Valid until ECSISession_Terminate.
const char *ECSISession_GetNext(void);

/// @brief Gets the command-line option that names the file ECSISession_GetNext gives.
/// @return "--session" or "--preset".
const char *ECSISession_GetNextOption(void);

/// @brief Frees what the Session module holds.
void ECSISession_Terminate(void);

#pragma endregion Declarations
