#pragma once

// Paths: what a path looks like on each system, and paths relative to a file.

#include "OpenECS.h"

#pragma region Declarations

/// @brief Gets how much of a file's path is its folder, to put before a path that is relative to that folder: printf's "%.*s%s" with the file's path and the path.
/// @param file Path of a file, such as a preset.
/// @param path A path relative to the file's folder, or an absolute path.
/// @return The length of the file's folder, with its last separator; 0 if the path is absolute or the file's path has no folder.
int ECSIPath_GetFolderLength(const char *file, const char *path);

/// @brief Gets the absolute path of a path that is relative to the current folder, as the command line's paths are.
/// @param path A path, relative or absolute.
/// @return The absolute path, which the caller frees with SDL_free, or nullptr if there is no memory.
char *ECSIPath_GetAbsolute(const char *path);

/// @brief Gets the full path of a path that a person or a program outside the tool gives, as ECSPath_GetFull writes one: a relative one starts at the current folder.
/// @param path A path, relative or absolute.
/// @return The full path, which the caller frees with SDL_free, or nullptr if there is no memory.
char *ECSIPath_GetFromOutside(const char *path);

/// @brief Keeps the tool's data folder, which ECSPath_GetData gives (DESIGN 16). Called once at start, before any plugin loads.
/// @param folder The folder, ending with a separator, or nullptr if there is none. Paths copies it.
/// @return SHUResult_Ok, or SHUResult_ErrAllocation.
SHUWUR SHUResult ECSIPath_SetData(const char *folder);

/// @brief Makes a new empty folder that no other run has, such as a fresh run's or a test's, named <prefix><random>.
/// @param base The folder to make it in, or nullptr for the system's temporary files: $TMPDIR, %TEMP% or %TMP%, else /tmp.
/// @param prefix What its name starts with, such as "OpenECS-fresh-".
/// @return The folder, ending with a separator, which the caller frees with SDL_free, or nullptr if it cannot be made; the reason is logged.
char *ECSIPath_MakeTemporary(const char *base, const char *prefix);

/// @brief Gives a file another name, over the file that has it. Windows refuses it while a program has either open, as a virus scanner has each new file for a
/// moment, so there it is tried again for up to half a second (DESIGN 13.4).
/// @param oldPath The file.
/// @param newPath Its new path, in the same folder.
/// @return true, or false with SDL's error, and both files as they were.
bool ECSIPath_Rename(const char *oldPath, const char *newPath);

/// @brief Removes a folder and everything in it. A link is removed, never followed, so what a link points at stays.
/// @param folder The folder.
/// @return true if it is gone, or was missing; the first file that cannot be removed is logged.
bool ECSIPath_RemoveTree(const char *folder);

/// @brief Frees what Paths keeps.
void ECSIPath_Terminate(void);

#pragma endregion Declarations
