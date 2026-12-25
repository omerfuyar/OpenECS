#pragma once

// Text: a text that grows as parts are added.

#include "OpenECS.h"

#include "SDL3/SDL_stdinc.h"

#pragma region Declarations

/// @brief Text that grows as parts are added; a failed addition leaves it nullptr, and later additions do nothing.
typedef struct ECSIText
{
    char *data;
    usz length;
    usz capacity; // the bytes that data has room for
    bool failed;
} ECSIText;

/// @brief Adds a part to the end of a text.
/// @param text The text; one that is all zeros is empty. The caller frees its data with SDL_free.
/// @param format printf-style format of the part.
void ECSIText_Add(ECSIText *text, SDL_PRINTF_FORMAT_STRING const char *format, ...) SDL_PRINTF_VARARG_FUNC(2);

#pragma endregion Declarations
