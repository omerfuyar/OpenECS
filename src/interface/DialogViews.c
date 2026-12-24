#include "interface/DialogViews.h"

#include "interface/Pointer.h"

#include "SDL3/SDL.h"
#include "stb/stbSDL3.h"

#pragma region Source Only

static struct
{
    const ECSIDialogView *dialog; // the message dialog that shows, or nullptr
    ECSIOSWindow *window;         // the OS window that shows it, or nullptr when none is left
} DIALOGVIEWS = {0};

/// @brief Gives the rectangles of the dialog's buttons, as the last frame of its OS window drew them.
/// @param retCount Gets how many there are; 0 without a dialog, or before its first frame.
static const SDL_FRect *ECSIDialogViews_GetButtons(usz *retCount)
{
    const SDL_FRect *buttons = DIALOGVIEWS.dialog != nullptr && DIALOGVIEWS.window != nullptr ? DIALOGVIEWS.window->dialogButtons : nullptr;
    *retCount = arrlenu(buttons);
    return buttons;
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
    SDL_zero(DIALOGVIEWS);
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

void ECSIDialogViews_ForgetWindow(const ECSIOSWindow *osWindow)
{
    if (DIALOGVIEWS.window == osWindow)
    {
        ECSIOSWindow *main = ECSIWindow_GetMain();
        DIALOGVIEWS.window = main != osWindow ? main : nullptr;
    }
}
