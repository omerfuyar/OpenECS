#include "base/Paths.h"

#include "base/Log.h"

#include "SDL3/SDL.h"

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

SHUResult ECSIPath_SetData(const char *folder)
{
    ECSIPath_Terminate();

    if (folder == nullptr)
    {
        return SHUResult_Ok;
    }

    return ECSPath_GetFull(&PATHS.data, folder);
}

void ECSIPath_Terminate(void)
{
    ECSPath_Free(PATHS.data);
    SDL_zero(PATHS);
}

const char *ECSPath_GetData(void)
{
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
