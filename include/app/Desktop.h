#pragma once

// Desktop: the entries of tools in the system's application launcher (DESIGN 13.9).

#include "app/Session.h"

#pragma region Declarations

/// @brief Writes the desktop entry of a preset's tool, so the system's launcher lists it and offers it to open the file types it takes.
/// @param info What ECSISession_ReadInfo read from the preset.
/// @param presetPath The preset's file.
/// @param presetName The name the command line gave the preset, or nullptr if it gave a path; the entry starts the tool by that name.
/// @param quiet true when an installed tool writes its entry again as it starts (DESIGN 13.9): only a failure is logged.
/// @return SHUResult_Ok, SHUResult_ErrNotFound if there is no folder for desktop entries, SHUResult_ErrAllocation, SHUResult_ErrFile.
SHUWUR SHUResult ECSIDesktop_Install(const ECSIPresetInfo *info, const char *presetPath, const char *presetName, bool quiet);

/// @brief Finds the full path of the tool's icon, app.icon, which the preset names relative to its folder (DESIGN 13.2).
/// @param info What ECSISession_ReadInfo read from the preset.
/// @param presetPath The preset's file.
/// @return The path, which the caller frees with SDL_free, or nullptr if the preset names no icon or it is missing, which is logged.
char *ECSIDesktop_FindIcon(const ECSIPresetInfo *info, const char *presetPath);

/// @brief Tells whether a preset's tool has an entry in the system's launcher: its desktop entry, or on Windows its shortcut in the Start menu.
/// @param info What ECSISession_ReadInfo read from the preset.
/// @return true if it has one.
bool ECSIDesktop_IsInstalled(const ECSIPresetInfo *info);

/// @brief Removes the desktop entry of a preset's tool.
/// @param info What ECSISession_ReadInfo read from the preset.
/// @return SHUResult_Ok, SHUResult_ErrNotFound if the tool has no entry, SHUResult_ErrAllocation, SHUResult_ErrFile.
SHUWUR SHUResult ECSIDesktop_Uninstall(const ECSIPresetInfo *info);

/// @brief Removes the entries of every tool that a preset of the presets folders makes: the first-party presets and the user's (DESIGN 13.6). On Windows the folder of
/// the tools' icons, %LOCALAPPDATA%\OpenECS\, goes too. A tool installed from a preset elsewhere keeps its entry.
/// @param userPresets The user's presets folder, ending with a separator, or nullptr.
/// @return The number of entries removed; each failure is logged.
usz ECSIDesktop_RemoveAll(const char *userPresets);

/// @brief Gives the process the tool's app id as its AppUserModelID on Windows, as its shortcut has, so the taskbar groups the tool's windows under the shortcut; nothing on other systems.
/// @param appID The preset's app.id.
void ECSIDesktop_SetAppID(const char *appID);

#pragma endregion Declarations
