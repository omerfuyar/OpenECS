#pragma once

// Presets: the list of the presets that OpenECS knows, and which of them were opened, and when.

#include "base/Values.h"

#pragma region Declarations

/// @brief Function called for the path of each opened preset that no name finds, by ECSIPresets_ForEachPath.
/// @param path The preset's full path; its file may be gone.
/// @param userData The user data that ECSIPresets_ForEachPath got.
typedef void (*ECSIPresetsPathFunction)(const char *path, void *userData);

/// @brief Keeps where the presets and the file of the opened ones are.
/// @param folder The user's presets folder, ending with a separator, or nullptr.
/// @param openedFile The file that holds the opened presets, opened.lua in OpenECS's folder (DESIGN 16), or nullptr if there is no folder for OpenECS.
/// @param opened For a test, the presets that stand for the opened ones, a table of each one's name or full path with its time, which stay in memory; else nullptr.
/// @return SHUResult_Ok, or SHUResult_ErrAllocation.
SHUWUR SHUResult ECSIPresets_Initialize(const char *folder, const char *openedFile, const ECSValue *opened);

/// @brief Keeps that a preset's tool was opened now, so the list says when, and holds the preset wherever its file is (DESIGN 13.7). A failure is reported.
/// @param preset The preset, as ECSISession_NamePreset gives it: its name, or its full path if no name finds it.
void ECSIPresets_Note(const char *preset);

/// @brief Calls a function for the path of each opened preset that no name finds.
/// @param function The function.
/// @param userData Passed to the function.
void ECSIPresets_ForEachPath(ECSIPresetsPathFunction function, void *userData);

/// @brief Frees what the Presets module holds.
void ECSIPresets_Terminate(void);

#pragma endregion Declarations
