#include "interface/DialogViews.h"

#include "interface/Panels.h"
#include "interface/Pointer.h"

#include "SDL3/SDL.h"
#include "stb/stbSDL3.h"

#pragma region Source Only

static struct
{
    const ECSIDialogView *dialog; // the message dialog that shows, or nullptr
    ECSIOSWindow *window;         // the OS window that shows it, or nullptr when none is left
    bool picking;                 // the user picks a colour
    ECSILens lens;                // the lens beside the pointer
    ECSIOSWindow *lensWindow;     // the OS window that shows it, or nullptr when none does
} DIALOGVIEWS = {0};

/// @brief Pixels of the picture that the lens shows on each side of the one under the pointer.
#define OPENECS_LENS_REACH 5

/// @brief Size of each of the lens's pixels, in layout units at ecs.scale 1.
#define OPENECS_LENS_CELL 12.0f

/// @brief Distance of the lens from the pointer, in layout units at ecs.scale 1.
#define OPENECS_LENS_GAP 20.0f

/// @brief Gives the rectangles of the dialog's buttons, as the last frame of its OS window drew them.
/// @param retCount Gets how many there are; 0 without a dialog, or before its first frame.
static const SDL_FRect *ECSIDialogViews_GetButtons(usz *retCount)
{
    const SDL_FRect *buttons = DIALOGVIEWS.dialog != nullptr && DIALOGVIEWS.window != nullptr ? DIALOGVIEWS.window->dialogButtons : nullptr;
    *retCount = arrlenu(buttons);
    return buttons;
}

/// @brief Finds the picture's pixel under a lens's pointer.
static SDL_Point ECSIDialogViews_LensPixel(const ECSILens *lens)
{
    return (SDL_Point){(int)SDL_floorf(lens->x * (f32)lens->picture->w / lens->width), (int)SDL_floorf(lens->y * (f32)lens->picture->h / lens->height)};
}

/// @brief Draws a frame of one unit around a rectangle, outside it.
static void ECSIDialogViews_DrawFrame(SDL_Renderer *renderer, SDL_FRect rect, Uint8 grey)
{
    SDL_FRect around = {rect.x - 1.0f, rect.y - 1.0f, rect.w + 2.0f, rect.h + 2.0f};
    SDL_SetRenderDrawColor(renderer, grey, grey, grey, 255);
    SDL_RenderRect(renderer, &around);
}

#pragma endregion Source Only

const ECSIOSWindow *ECSIDialogViews_Show(const ECSIDialogView *dialog)
{
    SDL_assert(dialog != nullptr);

    // the dialog shows over the OS window of the event that asks, such as a pop-out window's close button, and comes forward
    ECSIOSWindow *eventWindow = ECSIWindow_GetEventWindow();
    ECSIOSWindow *osWindow = eventWindow != nullptr && ECSIWindow_IsShown(eventWindow) ? eventWindow : ECSIWindow_GetMain();

    if (osWindow == nullptr)
    {
        return nullptr;
    }

    // the dialog's buttons need the pointer; Input tells the panel that it was locked to once the dialog is answered
    ECSIPointer_Unlock();
    DIALOGVIEWS.dialog = dialog;
    DIALOGVIEWS.window = osWindow;
    ECSILayout_RequestFrame();
    SDL_RaiseWindow(osWindow->window);
    return osWindow;
}

void ECSIDialogViews_Hide(void)
{
    DIALOGVIEWS.dialog = nullptr;
    DIALOGVIEWS.window = nullptr;
    ECSILayout_RequestFrame();
}

const ECSIDialogView *ECSIDialogViews_Get(ECSIOSWindow **retWindow)
{
    SDL_assert(retWindow != nullptr);

    *retWindow = DIALOGVIEWS.window;
    return DIALOGVIEWS.dialog;
}

i32 ECSIDialogViews_ButtonAt(f32 x, f32 y)
{
    usz count = 0;
    const SDL_FRect *buttons = ECSIDialogViews_GetButtons(&count);

    for (usz i = 0; i < count; i++)
    {
        if (ECSILayout_Contains(buttons[i], x, y))
        {
            return (i32)i;
        }
    }

    return -1;
}

const char *ECSIDialogViews_GetMessage(void)
{
    return DIALOGVIEWS.dialog != nullptr && DIALOGVIEWS.window != nullptr ? DIALOGVIEWS.window->dialogMessage : nullptr;
}

bool ECSIDialogViews_GetButtonRect(usz index, SDL_FRect *retRect)
{
    SDL_assert(retRect != nullptr);

    usz count = 0;
    const SDL_FRect *buttons = ECSIDialogViews_GetButtons(&count);
    *retRect = index < count ? buttons[index] : (SDL_FRect){0};
    return index < count;
}

void ECSIDialogViews_ShowLens(ECSIOSWindow *osWindow, const ECSILens *lens)
{
    SDL_assert((osWindow == nullptr) == (lens == nullptr) && (lens == nullptr || (lens->width > 0.0f && lens->height > 0.0f)));

    // the window that it leaves is drawn again without it
    if (DIALOGVIEWS.lensWindow != nullptr)
    {
        DIALOGVIEWS.lensWindow->changed = true;
    }

    DIALOGVIEWS.lensWindow = osWindow;
    DIALOGVIEWS.lens = lens != nullptr ? *lens : (ECSILens){0};

    if (osWindow != nullptr)
    {
        osWindow->changed = true;
    }
}

void ECSIDialogViews_DrawLensIn(const ECSIOSWindow *osWindow)
{
    SDL_assert(osWindow != nullptr);

    if (DIALOGVIEWS.lensWindow == osWindow)
    {
        ECSIDialogViews_DrawLens(osWindow->renderer, &DIALOGVIEWS.lens);
    }
}

void ECSIDialogViews_DrawLens(SDL_Renderer *renderer, const ECSILens *lens)
{
    SDL_assert(renderer != nullptr && lens != nullptr && lens->picture != nullptr);

    f32 scale = ECSIPanels_GetScale();
    f32 cell = SDL_max(1.0f, SDL_roundf(OPENECS_LENS_CELL * scale));
    f32 gap = SDL_roundf(OPENECS_LENS_GAP * scale);
    f32 size = cell * (f32)(2 * OPENECS_LENS_REACH + 1);
    SDL_Point pixel = ECSIDialogViews_LensPixel(lens);

    // below and right of the pointer, or on its other side near the window's edges
    f32 left = SDL_floorf(lens->x) + gap;
    f32 top = SDL_floorf(lens->y) + gap;
    left = left + size + 2.0f > lens->width ? SDL_floorf(lens->x) - gap - size : left;
    top = top + size + 2.0f > lens->height ? SDL_floorf(lens->y) - gap - size : top;
    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_NONE);

    for (int row = -OPENECS_LENS_REACH; row <= OPENECS_LENS_REACH; row++)
    {
        for (int column = -OPENECS_LENS_REACH; column <= OPENECS_LENS_REACH; column++)
        {
            Uint8 red = 0;
            Uint8 green = 0;
            Uint8 blue = 0;
            SDL_FRect rect = {left + cell * (f32)(column + OPENECS_LENS_REACH), top + cell * (f32)(row + OPENECS_LENS_REACH), cell, cell};

            // past the picture's edges it is black
            (void)SDL_ReadSurfacePixel(lens->picture, pixel.x + column, pixel.y + row, &red, &green, &blue, nullptr);
            SDL_SetRenderDrawColor(renderer, red, green, blue, 255);
            SDL_RenderFillRect(renderer, &rect);
        }
    }

    // black in white shows on every colour
    SDL_FRect whole = {left, top, size, size};
    SDL_FRect middle = {left + cell * OPENECS_LENS_REACH, top + cell * OPENECS_LENS_REACH, cell, cell};
    SDL_FRect around = {middle.x - 1.0f, middle.y - 1.0f, middle.w + 2.0f, middle.h + 2.0f};
    SDL_FRect outer = {whole.x - 1.0f, whole.y - 1.0f, whole.w + 2.0f, whole.h + 2.0f};
    ECSIDialogViews_DrawFrame(renderer, middle, 0);
    ECSIDialogViews_DrawFrame(renderer, around, 255);
    ECSIDialogViews_DrawFrame(renderer, whole, 0);
    ECSIDialogViews_DrawFrame(renderer, outer, 255);
}

bool ECSIDialogViews_ReadLens(const ECSILens *lens, ECSColor *retColor)
{
    SDL_assert(lens != nullptr && lens->picture != nullptr && retColor != nullptr);

    SDL_Point pixel = ECSIDialogViews_LensPixel(lens);
    Uint8 red = 0;
    Uint8 green = 0;
    Uint8 blue = 0;
    bool read = SDL_ReadSurfacePixel(lens->picture, pixel.x, pixel.y, &red, &green, &blue, nullptr);
    *retColor = 0xFF000000 | ((ECSColor)red << 16) | ((ECSColor)green << 8) | blue;
    return read;
}

void ECSIDialogViews_SetPicking(bool picking)
{
    // a pick needs the pointer, as a dialog's buttons do
    ECSIPointer_Unlock();
    ECSIDialogViews_ShowLens(nullptr, nullptr);
    DIALOGVIEWS.picking = picking;
    ECSILayout_RequestFrame();
}

bool ECSIDialogViews_IsWaiting(void)
{
    return DIALOGVIEWS.dialog != nullptr || DIALOGVIEWS.picking;
}

void ECSIDialogViews_ForgetWindow(const ECSIOSWindow *osWindow)
{
    if (DIALOGVIEWS.lensWindow == osWindow)
    {
        DIALOGVIEWS.lensWindow = nullptr;
    }

    if (DIALOGVIEWS.window == osWindow)
    {
        ECSIOSWindow *main = ECSIWindow_GetMain();
        DIALOGVIEWS.window = main != osWindow ? main : nullptr;
    }
}
