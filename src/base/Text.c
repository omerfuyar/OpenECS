#include "base/Text.h"

#include "SDL3/SDL.h"

void ECSIText_Add(ECSIText *text, const char *format, ...)
{
    if (text->failed)
    {
        return;
    }

    va_list arguments;
    va_start(arguments, format);
    int part = SDL_vsnprintf(nullptr, 0, format, arguments);
    va_end(arguments);
    usz needed = text->length + (usz)SDL_max(part, 0) + 1;

    // the room at least doubles, so a long text is not copied for each part
    if (part >= 0 && needed > text->capacity)
    {
        usz capacity = SDL_max(needed, 2 * text->capacity);
        char *data = SDL_realloc(text->data, capacity);
        text->data = data != nullptr ? data : text->data;
        text->capacity = data != nullptr ? capacity : text->capacity;
    }

    if (part < 0 || needed > text->capacity)
    {
        SDL_free(text->data);
        *text = (ECSIText){.failed = true};
        return;
    }

    va_start(arguments, format);
    (void)SDL_vsnprintf(text->data + text->length, text->capacity - text->length, format, arguments);
    va_end(arguments);
    text->length += (usz)part;
}
