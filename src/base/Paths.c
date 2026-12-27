#include "base/Paths.h"

#include "base/Log.h"

#include "SDL3/SDL.h"

#if defined(_WIN32)
#include <windows.h>
#else
#include <sys/stat.h>
#endif

/// @brief The tool's data folder, full and ending with /, or nullptr; made is true once it was made (DESIGN 16).
static struct
{
    char *data;
    bool made;
} PATHS = {0};

bool ECSPath_IsSeparator(char character)
{
#if defined(_WIN32)
    return character == '/' || character == '\\';
#else
    return character == '/';
#endif
}

bool ECSPath_IsAbsolute(const char *path)
{
    ECSILog_Check(path != nullptr, false);

#if defined(_WIN32)
    bool letter = (path[0] >= 'A' && path[0] <= 'Z') || (path[0] >= 'a' && path[0] <= 'z');

    if (letter && path[1] == ':' && ECSPath_IsSeparator(path[2]))
    {
        return true;
    }
#endif

    return ECSPath_IsSeparator(path[0]);
}

const char *ECSPath_FindLastSeparator(const char *path)
{
    ECSILog_Check(path != nullptr, nullptr);

    const char *last = nullptr;

    for (const char *character = path; *character != '\0'; character++)
    {
        if (ECSPath_IsSeparator(*character))
        {
            last = character;
        }
    }

    return last;
}

/// @brief The length of a path's root, which stays as it is: "/", a drive such as "C:/", or on Windows the "//" of a share, such as "//server/share".
static usz ECSIPath_GetRootLength(const char *path)
{
#if defined(_WIN32)
    if (path[0] == '/' && path[1] == '/')
    {
        return 2;
    }
#endif

    if (path[0] == '/')
    {
        return 1;
    }

    return path[0] != '\0' && path[1] == ':' && path[2] == '/' ? 3 : 0;
}

/// @brief Adds a name of a path to what is written of it: a name, after a separator, goes on; . stays; .. goes back to the folder above, but
/// never above the root. A separator goes before each name after the root's, so the path never grows past what was read.
static usz ECSIPath_AddName(char *path, usz root, usz write, usz read, usz size)
{
    if (size == 0 || (size == 1 && path[read] == '.'))
    {
        return write;
    }

    if (size == 2 && path[read] == '.' && path[read + 1] == '.')
    {
        while (write > root && path[write - 1] != '/')
        {
            write--;
        }

        return write > root ? write - 1 : root;
    }

    if (write > root)
    {
        path[write++] = '/';
    }

    SDL_memmove(path + write, path + read, size);
    return write + size;
}

/// @brief Writes an absolute path again in place, as ECSPath_GetFull gives it: with / between folders, without the . and .. it passes
/// through, and with a / at its end only when it had a separator there (DESIGN 16).
static void ECSIPath_Normalize(char *path)
{
    usz length = SDL_strlen(path);
    bool folder = length > 0 && ECSPath_IsSeparator(path[length - 1]);

    for (char *character = path; *character != '\0'; character++)
    {
        *character = ECSPath_IsSeparator(*character) ? '/' : *character;
    }

    usz root = ECSIPath_GetRootLength(path);
    usz write = root;
    usz read = root;

    while (path[read] != '\0')
    {
        usz end = read;

        while (path[end] != '\0' && path[end] != '/')
        {
            end++;
        }

        write = ECSIPath_AddName(path, root, write, read, end - read);
        read = path[end] == '\0' ? end : end + 1;
    }

    if (folder && write > root)
    {
        path[write++] = '/';
    }

    path[write] = '\0';
}

SHUResult ECSPath_GetFull(char **retFullPath, const char *path)
{
    ECSILog_Check(retFullPath != nullptr, SHUResult_ErrAssertion);
    ECSILog_Check(path != nullptr, SHUResult_ErrAssertion);

    if (SDL_asprintf(retFullPath, "%s%s", ECSPath_IsAbsolute(path) ? "" : SDL_GetBasePath(), path) < 0)
    {
        *retFullPath = nullptr;
        return SHUResult_ErrAllocation;
    }

    ECSIPath_Normalize(*retFullPath);
    return SHUResult_Ok;
}

void ECSPath_Free(char *path)
{
    SDL_free(path);
}

int ECSIPath_GetFolderLength(const char *file, const char *path)
{
    SDL_assert(file != nullptr);
    SDL_assert(path != nullptr);

    const char *slash = ECSPath_FindLastSeparator(file);
    return slash == nullptr || ECSPath_IsAbsolute(path) ? 0 : (int)(slash - file + 1);
}

char *ECSIPath_GetAbsolute(const char *path)
{
    SDL_assert(path != nullptr);

    if (ECSPath_IsAbsolute(path))
    {
        return SDL_strdup(path);
    }

    char *folder = SDL_GetCurrentDirectory();
    char *full = nullptr;

    if (folder == nullptr || SDL_asprintf(&full, "%s%s", folder, path) < 0)
    {
        full = nullptr;
    }

    SDL_free(folder);
    return full;
}

char *ECSIPath_GetFromOutside(const char *path)
{
    SDL_assert(path != nullptr);

    char *absolute = ECSIPath_GetAbsolute(path);
    char *full = nullptr;

    if (absolute == nullptr || ECSPath_GetFull(&full, absolute))
    {
        full = nullptr;
    }

    SDL_free(absolute);
    return full;
}

SHUResult ECSIPath_SetData(const char *folder)
{
    ECSIPath_Terminate();

    if (folder == nullptr)
    {
        return SHUResult_Ok;
    }

    return ECSPath_GetFull(&PATHS.data, folder);
}

/// @brief Whether a path is a link, a symbolic link or a junction, which a removal must not follow.
static bool ECSIPath_IsLink(const char *path)
{
#if defined(_WIN32)
    wchar_t *wide = (wchar_t *)SDL_iconv_string("UTF-16LE", "UTF-8", path, SDL_strlen(path) + 1);
    DWORD attributes = wide != nullptr ? GetFileAttributesW(wide) : INVALID_FILE_ATTRIBUTES;
    SDL_free(wide);
    return attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0;
#else
    struct stat info;
    return lstat(path, &info) == 0 && S_ISLNK(info.st_mode);
#endif
}

bool ECSIPath_Rename(const char *oldPath, const char *newPath)
{
    ECSILog_Check(oldPath != nullptr && newPath != nullptr, false);

#if defined(_WIN32)
    wchar_t *wideFrom = (wchar_t *)SDL_iconv_string("UTF-16LE", "UTF-8", oldPath, SDL_strlen(oldPath) + 1);
    wchar_t *wideTo = (wchar_t *)SDL_iconv_string("UTF-16LE", "UTF-8", newPath, SDL_strlen(newPath) + 1);
    DWORD error = wideFrom != nullptr && wideTo != nullptr ? ERROR_ACCESS_DENIED : ERROR_NOT_ENOUGH_MEMORY;
    bool inUse = error == ERROR_ACCESS_DENIED;

    for (u32 wait = 0; inUse && wait <= 256; wait = wait == 0 ? 1 : wait * 2)
    {
        SDL_Delay(wait);
        error = MoveFileExW(wideFrom, wideTo, MOVEFILE_REPLACE_EXISTING) ? ERROR_SUCCESS : GetLastError();
        // a file that is open denies the access, as one that is marked read-only, a folder, and a place where the user may not write do, which no wait changes
        DWORD attributes = GetFileAttributesW(wideTo);
        bool replaceable = attributes != INVALID_FILE_ATTRIBUTES && (attributes & (FILE_ATTRIBUTE_READONLY | FILE_ATTRIBUTE_DIRECTORY)) == 0;
        inUse = error == ERROR_SHARING_VIOLATION || error == ERROR_LOCK_VIOLATION || (error == ERROR_ACCESS_DENIED && replaceable);
    }

    SDL_free(wideFrom);
    SDL_free(wideTo);

    if (inUse)
    {
        return SDL_SetError("%s is open in another program", error == ERROR_SHARING_VIOLATION ? oldPath : newPath);
    }

    return error == ERROR_SUCCESS || SDL_SetError("%s cannot take the name %s (error %lu)", oldPath, newPath, error);
#else
    return SDL_RenamePath(oldPath, newPath);
#endif
}

/// @brief Removes a file, a link or an empty folder. Windows removes nothing that is marked read-only, such as git's objects, which other systems
/// remove, so there the mark goes first.
static bool ECSIPath_RemoveOne(const char *path)
{
#if defined(_WIN32)
    wchar_t *wide = (wchar_t *)SDL_iconv_string("UTF-16LE", "UTF-8", path, SDL_strlen(path) + 1);
    DWORD attributes = wide != nullptr ? GetFileAttributesW(wide) : INVALID_FILE_ATTRIBUTES;

    if (attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_READONLY) != 0)
    {
        (void)SetFileAttributesW(wide, attributes & ~(DWORD)FILE_ATTRIBUTE_READONLY);
    }

    SDL_free(wide);
#endif
    return SDL_RemovePath(path);
}

/// @brief Removes each file and folder in a folder, folders with what they hold; the data is whether all went so far.
static SDL_EnumerationResult ECSIPath_RemoveEntry(void *data, const char *folder, const char *name)
{
    bool *removed = data;
    char *path = nullptr;
    SDL_PathInfo info;

    if (SDL_asprintf(&path, "%s%s", folder, name) < 0)
    {
        *removed = false;
        return SDL_ENUM_FAILURE;
    }

    if (!ECSIPath_IsLink(path) && SDL_GetPathInfo(path, &info) && info.type == SDL_PATHTYPE_DIRECTORY)
    {
        *removed = ECSIPath_RemoveTree(path);
    }
    else if (!ECSIPath_RemoveOne(path))
    {
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "Cannot remove '%s': %s", path, SDL_GetError());
        *removed = false;
    }

    SDL_free(path);
    return *removed ? SDL_ENUM_CONTINUE : SDL_ENUM_FAILURE;
}

char *ECSIPath_MakeTemporary(const char *base, const char *prefix)
{
    ECSILog_Check(prefix != nullptr, nullptr);
    base = base != nullptr && base[0] != '\0' ? base : SDL_getenv("TMPDIR");
    base = base != nullptr && base[0] != '\0' ? base : SDL_getenv("TEMP");
    base = base != nullptr && base[0] != '\0' ? base : SDL_getenv("TMP");
#if defined(_WIN32)
    base = base != nullptr && base[0] != '\0' ? base : ".";
#else
    base = base != nullptr && base[0] != '\0' ? base : "/tmp";
#endif
    usz length = SDL_strlen(base);
    const char *separator = length > 0 && ECSPath_IsSeparator(base[length - 1]) ? "" : "/";

    // a random name that is not taken; another OpenECS may make one at the same time, so a taken name is tried again
    for (int attempt = 0; attempt < 16; attempt++)
    {
        char *folder = nullptr;

        if (SDL_asprintf(&folder, "%s%s%s%08" SDL_PRIx32 "/", base, separator, prefix, SDL_rand_bits()) < 0)
        {
            return nullptr;
        }

        if (!SDL_GetPathInfo(folder, nullptr) && SDL_CreateDirectory(folder))
        {
            return folder;
        }

        SDL_free(folder);
    }

    SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "Cannot make a temporary folder in '%s': %s", base, SDL_GetError());
    return nullptr;
}

bool ECSIPath_RemoveTree(const char *folder)
{
    ECSILog_Check(folder != nullptr, false);

    if (!SDL_GetPathInfo(folder, nullptr))
    {
        return true;
    }

    // SDL gives each entry with the folder's path ending with a separator
    bool removed = true;

    if (!ECSIPath_IsLink(folder))
    {
        (void)SDL_EnumerateDirectory(folder, ECSIPath_RemoveEntry, &removed);
    }

    if (removed && !ECSIPath_RemoveOne(folder))
    {
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "Cannot remove '%s': %s", folder, SDL_GetError());
        removed = false;
    }

    return removed;
}

void ECSIPath_Terminate(void)
{
    ECSPath_Free(PATHS.data);
    SDL_zero(PATHS);
}

const char *ECSPath_GetData(void)
{
    ECSILog_CheckMainThread(nullptr);

    // the folder is made when it is first asked for, so a tool whose plugins keep nothing has none
    if (PATHS.data != nullptr && !PATHS.made)
    {
        PATHS.made = SDL_CreateDirectory(PATHS.data);

        if (!PATHS.made)
        {
            SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "Cannot make the tool's data folder '%s': %s", PATHS.data, SDL_GetError());
        }
    }

    return PATHS.made ? PATHS.data : nullptr;
}
