#include "interface/PopupViews.h"

#include "SDL3/SDL.h"
#include "stb/stbSDL3.h"

#pragma region Source Only

/// @brief What a popup is shown with, which its view points to: a window of its own, or a texture that its panel's OS window draws.
typedef struct ECSIPopupView
{
    u32 rootID;             // the root of the OS window it belongs to; it is made again if its panel moves to another one
    SDL_Window *window;     // SDL's popup window, or nullptr when it is drawn inside the OS window
    SDL_Renderer *renderer; // the popup window's
    SDL_Texture *texture;   // its pixels, made by the renderer that shows them
    SDL_FRect rect;         // where it shows, in the layout units of its panel's OS window
    bool changed;           // its pixels or its place changed, so its popup window is presented again
} ECSIPopupView;

static struct
{
    ECSPopup eventPopup; // the popup whose window has the event being handled, or nullptr
    bool noPopupWindows; // the video driver has no popup windows, so popups are drawn inside the OS windows
} POPUPVIEWS = {0};

/// @brief Frees what a popup is shown with; Popups calls it before it frees the popup.
static void ECSIPopupViews_Release(ECSPopup popup)
{
    ECSIPopupView *view = popup->view;

    if (view == nullptr)
    {
        return;
    }

    POPUPVIEWS.eventPopup = POPUPVIEWS.eventPopup == popup ? nullptr : POPUPVIEWS.eventPopup;

    if (view->texture != nullptr)
    {
        SDL_DestroyTexture(view->texture);
    }

    if (view->renderer != nullptr)
    {
        SDL_DestroyRenderer(view->renderer);
    }

    if (view->window != nullptr)
    {
        SDL_DestroyWindow(view->window);
    }

    // one that is drawn inside its OS window is gone once that one is drawn again, also while a dialog waits, when only what changed is
    usz count = 0;
    ECSIOSWindow *const *windows = ECSIWindow_GetAll(&count);

    for (usz i = 0; view->window == nullptr && i < count; i++)
    {
        windows[i]->changed = windows[i]->changed || windows[i]->rootID == view->rootID;
    }

    SDL_free(view);
    popup->view = nullptr;
}

/// @brief Finds where a popup shows in its panel's OS window: below its anchor, or above it if there is no room below. One opened from another popup
/// shows beside that popup, with its top at the anchor's: right of it, or left of it if there is no room on the right.
static SDL_FRect ECSIPopupViews_Place(ECSPopup popup, const ECSIOSWindow *osWindow)
{
    ECSPanel panel = popup->panel;
    const ECSPopupDesc *desc = &popup->desc;
    f32 scale = ECSIPanels_GetScale();
    const ECSIPopupView *parent = popup->parent != nullptr ? popup->parent->view : nullptr;

    if (parent != nullptr)
    {
        SDL_FRect beside = {parent->rect.x + parent->rect.w, parent->rect.y + desc->anchorY, desc->width * scale, desc->height * scale};
        f32 left = parent->rect.x - beside.w;
        beside.x = beside.x + beside.w > osWindow->width && left >= 0.0f ? left : beside.x;
        return beside;
    }

    SDL_FRect rect = {panel->x + desc->anchorX, panel->y + desc->anchorY + desc->anchorHeight, desc->width * scale, desc->height * scale};
    f32 above = panel->y + desc->anchorY - rect.h;

    if (rect.y + rect.h > osWindow->height && above >= 0.0f)
    {
        rect.y = above;
    }

    return rect;
}

/// @brief Makes what a popup is shown with: an SDL popup window with its renderer, or nothing more when the video driver has none.
static ECSIPopupView *ECSIPopupViews_Make(ECSPopup popup, const ECSIOSWindow *osWindow, SDL_FRect rect)
{
    ECSIPopupView *view = SDL_calloc(1, sizeof(ECSIPopupView));

    if (view == nullptr)
    {
        return nullptr;
    }

    view->rootID = osWindow->rootID;
    popup->view = view;

    if (POPUPVIEWS.noPopupWindows)
    {
        return view;
    }

    SDL_WindowFlags flags = popup->desc.type == ECSPopupType_Menu ? SDL_WINDOW_POPUP_MENU : SDL_WINDOW_TOOLTIP;
    view->window = SDL_CreatePopupWindow(osWindow->window, (int)rect.x, (int)rect.y, (int)rect.w, (int)rect.h, flags | SDL_WINDOW_TRANSPARENT);
    view->renderer = view->window == nullptr ? nullptr : ECSIWindow_CreateRenderer(view->window);

    // a driver without popup windows, such as the offscreen driver, gets them drawn inside the OS windows from now on
    if (view->renderer == nullptr)
    {
        SDL_LogDebug(SDL_LOG_CATEGORY_APPLICATION, "Popups are drawn inside the OS windows: %s", SDL_GetError());
        POPUPVIEWS.noPopupWindows = view->window == nullptr;

        if (view->window != nullptr)
        {
            SDL_DestroyWindow(view->window);
            view->window = nullptr;
        }
    }
    else
    {
        SDL_SetRenderVSync(view->renderer, SDL_RENDERER_VSYNC_DISABLED);
    }

    return view;
}

/// @brief Puts a popup's pixels in its view's texture when they were drawn, or when the texture is new: one of the pixels' size, for the renderer that shows it.
static void ECSIPopupViews_Upload(ECSIPopupView *view, SDL_Renderer *renderer, const SDL_Surface *pixels, bool drawn)
{
    if (view->texture != nullptr && (view->texture->w != pixels->w || view->texture->h != pixels->h || SDL_GetRendererFromTexture(view->texture) != renderer))
    {
        SDL_DestroyTexture(view->texture);
        view->texture = nullptr;
    }

    if (view->texture == nullptr)
    {
        // a popup's pixels have premultiplied alpha, so what it leaves out shows what is below
        view->texture = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING, pixels->w, pixels->h);
        SDL_SetTextureBlendMode(view->texture, SDL_BLENDMODE_BLEND_PREMULTIPLIED);
        drawn = true;
    }

    if (drawn && view->texture != nullptr)
    {
        SDL_UpdateTexture(view->texture, nullptr, pixels->pixels, pixels->pitch);
    }
}

/// @brief Places an open popup, draws its pixels if it needs it, and puts them in its texture.
static void ECSIPopupViews_UpdateOne(ECSPopup popup)
{
    ECSIOSWindow *osWindow = ECSIWindow_FindByPanel(popup->panel);
    ECSIPopupView *view = popup->view;

    if (osWindow == nullptr)
    {
        return;
    }

    // a popup whose panel moved to another OS window is shown there anew
    if (view != nullptr && view->rootID != osWindow->rootID)
    {
        ECSIPopupViews_Release(popup);
        view = nullptr;
    }

    SDL_FRect rect = ECSIPopupViews_Place(popup, osWindow);
    bool made = view == nullptr;
    view = view != nullptr ? view : ECSIPopupViews_Make(popup, osWindow, rect);

    if (view == nullptr)
    {
        return;
    }

    // it is kept inside the OS window, drawn there or as a popup window alike: a compositor that has to fit a popup window
    // that sticks out may move it, or shrink it so its pixels are squeezed
    rect.x = SDL_max(0.0f, SDL_min(rect.x, osWindow->width - rect.w));
    rect.y = SDL_max(0.0f, SDL_min(rect.y, osWindow->height - rect.h));

    // its corner is on a whole pixel, so its pixels show one to one, as a panel's do
    rect.x = SDL_roundf(rect.x);
    rect.y = SDL_roundf(rect.y);
    bool moved = made || rect.x != view->rect.x || rect.y != view->rect.y || rect.w != view->rect.w || rect.h != view->rect.h;

    if (view->window != nullptr && moved)
    {
        SDL_SetWindowPosition(view->window, (int)rect.x, (int)rect.y);
        SDL_SetWindowSize(view->window, (int)rect.w, (int)rect.h);
    }

    view->rect = rect;
    SDL_Renderer *renderer = view->renderer != nullptr ? view->renderer : osWindow->renderer;
    ECSILayout_SetFrozen(true);
    bool drawn = ECSIPopup_Draw(popup);
    ECSILayout_SetFrozen(false);

    // its Draw asked with a message dialog, which took it off the screen, so it shows anew at the next frame
    if (popup->view == nullptr)
    {
        return;
    }

    if (popup->pixels != nullptr)
    {
        ECSIPopupViews_Upload(view, renderer, popup->pixels, drawn);
    }

    // a popup window is presented again only when it changed; one drawn inside the OS window changes that window
    view->changed = view->changed || drawn || moved;

    if (view->window == nullptr && view->changed)
    {
        osWindow->changed = true;
        view->changed = false;
    }
}

#pragma endregion Source Only

void ECSIPopupViews_Initialize(void)
{
    ECSIPopups_SetRelease(ECSIPopupViews_Release);
}

void ECSIPopupViews_Terminate(void)
{
    ECSIPopups_SetRelease(nullptr);
    SDL_zero(POPUPVIEWS);
}

void ECSIPopupViews_Update(void)
{
    // a popup's Draw may open or close popups, so the list is read again for each one
    for (usz i = 0;; i++)
    {
        usz count = 0;
        ECSPopup *popups = ECSIPopups_GetOpen(&count);

        if (i >= count)
        {
            break;
        }

        ECSIPopupViews_UpdateOne(popups[i]);
    }
}

void ECSIPopupViews_ShowIn(const ECSIOSWindow *osWindow)
{
    SDL_assert(osWindow != nullptr);

    usz count = 0;
    ECSPopup *popups = ECSIPopups_GetOpen(&count);

    for (usz i = 0; i < count; i++)
    {
        const ECSIPopupView *view = popups[i]->view;

        if (view != nullptr && view->window == nullptr && view->texture != nullptr && view->rootID == osWindow->rootID && ECSIWindow_FindByPanel(popups[i]->panel) == osWindow)
        {
            // one to one, as panels show
            SDL_FRect rect = {view->rect.x, view->rect.y, 0.0f, 0.0f};
            SDL_GetTextureSize(view->texture, &rect.w, &rect.h);
            SDL_RenderTexture(osWindow->renderer, view->texture, nullptr, &rect);
        }
    }
}

void ECSIPopupViews_Present(void)
{
    usz count = 0;
    ECSPopup *popups = ECSIPopups_GetOpen(&count);

    for (usz i = 0; i < count; i++)
    {
        ECSIPopupView *view = popups[i]->view;

        if (view != nullptr && view->renderer != nullptr && view->texture != nullptr && view->changed)
        {
            view->changed = false;
            SDL_SetRenderDrawColor(view->renderer, 0, 0, 0, 0);
            SDL_RenderClear(view->renderer);
            // at its own size, so a window that the system sized otherwise cuts it rather than stretching it
            SDL_FRect whole = {0.0f, 0.0f, (f32)view->texture->w, (f32)view->texture->h};
            SDL_RenderTexture(view->renderer, view->texture, nullptr, &whole);
            SDL_RenderPresent(view->renderer);
        }
    }
}

void ECSIPopupViews_ReleaseIn(const ECSIOSWindow *osWindow)
{
    SDL_assert(osWindow != nullptr);

    usz count = 0;
    ECSPopup *popups = ECSIPopups_GetOpen(&count);

    for (usz i = 0; i < count; i++)
    {
        const ECSIPopupView *view = popups[i]->view;

        if (view != nullptr && (view->rootID == osWindow->rootID || (view->texture != nullptr && SDL_GetRendererFromTexture(view->texture) == osWindow->renderer)))
        {
            ECSIPopupViews_Release(popups[i]);
        }
    }
}

void ECSIPopupViews_SetEventWindow(SDL_WindowID id)
{
    // what is of no window, or of a popup's own, counts as the main window's
    ECSIOSWindow *osWindow = ECSIWindow_FindByID(id);
    ECSIWindow_SetEventWindow(osWindow != nullptr ? osWindow : ECSIWindow_GetMain());
    POPUPVIEWS.eventPopup = nullptr;

    // a popup window's events go to its popup, with positions in it
    usz count = 0;
    ECSPopup *popups = ECSIPopups_GetOpen(&count);

    for (usz i = 0; i < count; i++)
    {
        const ECSIPopupView *view = popups[i]->view;

        if (view != nullptr && view->window != nullptr && SDL_GetWindowID(view->window) == id)
        {
            POPUPVIEWS.eventPopup = popups[i];
        }
    }
}

ECSPopup ECSIPopupViews_GetEventPopup(void)
{
    return POPUPVIEWS.eventPopup;
}

void ECSIPopupViews_EventToWindow(f32 *x, f32 *y)
{
    SDL_assert(x != nullptr && y != nullptr);

    const ECSIPopupView *view = POPUPVIEWS.eventPopup != nullptr ? POPUPVIEWS.eventPopup->view : nullptr;

    if (view == nullptr)
    {
        return;
    }

    // a popup window's events are in its positions, and its place is in its OS window, which takes the point
    *x += view->rect.x;
    *y += view->rect.y;
    usz count = 0;
    ECSIOSWindow *const *windows = ECSIWindow_GetAll(&count);

    for (usz i = 0; i < count; i++)
    {
        if (windows[i]->rootID == view->rootID)
        {
            ECSIWindow_SetEventWindow(windows[i]);
        }
    }
}

ECSPopup ECSIPopupViews_PopupAt(f32 x, f32 y, f32 *retX, f32 *retY)
{
    SDL_assert(retX != nullptr && retY != nullptr);

    *retX = x;
    *retY = y;

    if (POPUPVIEWS.eventPopup != nullptr)
    {
        return POPUPVIEWS.eventPopup;
    }

    // the newest popup drawn inside the event window that holds the point; a tooltip takes no events, as SDL's tooltip windows take none
    const ECSIOSWindow *eventWindow = ECSIWindow_GetEventWindow();
    usz count = 0;
    ECSPopup *popups = ECSIPopups_GetOpen(&count);

    for (usz i = count; i > 0; i--)
    {
        const ECSIPopupView *view = popups[i - 1]->view;

        if (view != nullptr && view->window == nullptr && popups[i - 1]->desc.type != ECSPopupType_Tooltip && eventWindow != nullptr && view->rootID == eventWindow->rootID &&
            ECSILayout_Contains(view->rect, x, y))
        {
            *retX = x - view->rect.x;
            *retY = y - view->rect.y;
            return popups[i - 1];
        }
    }

    return nullptr;
}

void ECSIPopupViews_ToPopup(ECSPopup popup, f32 x, f32 y, f32 *retX, f32 *retY)
{
    SDL_assert(popup != nullptr);
    SDL_assert(retX != nullptr && retY != nullptr);

    // a popup window's own events are in its positions already
    const ECSIPopupView *view = popup->view;
    bool inside = view != nullptr && view->window == nullptr && popup != POPUPVIEWS.eventPopup;
    *retX = inside ? x - view->rect.x : x;
    *retY = inside ? y - view->rect.y : y;
}

bool ECSIPopupViews_GetRect(ECSPopup popup, SDL_FRect *retRect, usz *retWindow)
{
    SDL_assert(popup != nullptr);
    SDL_assert(retRect != nullptr && retWindow != nullptr);

    const ECSIPopupView *view = popup->view;

    if (view == nullptr)
    {
        return false;
    }

    *retRect = view->rect;
    *retWindow = ECSIWindow_NumberOf(ECSILayout_RootOf(popup->panel));
    return true;
}

SDL_Window *ECSIPopupViews_GetWindow(ECSPopup popup)
{
    SDL_assert(popup != nullptr);

    const ECSIPopupView *view = popup->view;
    return view != nullptr ? view->window : nullptr;
}

SDL_Window *ECSIPopupViews_WindowAt(SDL_Window *window, f32 x, f32 y, SDL_FRect *retRect)
{
    SDL_assert(retRect != nullptr);

    usz count = 0;
    ECSPopup *popups = ECSIPopups_GetOpen(&count);

    // the newest popup is on top; a tooltip's window takes no pointer
    for (usz i = count; i > 0; i--)
    {
        const ECSIPopupView *view = popups[i - 1]->view;

        if (view != nullptr && view->window != nullptr && popups[i - 1]->desc.type != ECSPopupType_Tooltip && SDL_GetWindowParent(view->window) == window &&
            (SDL_GetWindowFlags(view->window) & SDL_WINDOW_HIDDEN) == 0 && ECSILayout_Contains(view->rect, x, y))
        {
            *retRect = view->rect;
            return view->window;
        }
    }

    return nullptr;
}

bool ECSIPopupViews_ReadPixel(usz number, f32 x, f32 y, ECSColor *retColor)
{
    SDL_assert(retColor != nullptr);

    usz count = 0;
    ECSPopup *popups = ECSIPopups_GetOpen(&count);

    for (usz i = count; i > 0; i--)
    {
        ECSPopup popup = popups[i - 1];
        const ECSIPopupView *view = popup->view;

        if (view != nullptr && view->window != nullptr && popup->pixels != nullptr && ECSIWindow_NumberOf(ECSILayout_RootOf(popup->panel)) == number && ECSILayout_Contains(view->rect, x, y))
        {
            f32 scale = view->rect.w > 0.0f ? (f32)popup->pixels->w / view->rect.w : 1.0f;
            Uint8 red = 0;
            Uint8 green = 0;
            Uint8 blue = 0;
            Uint8 alpha = 0;
            bool read = SDL_ReadSurfacePixel(popup->pixels, (int)((x - view->rect.x) * scale), (int)((y - view->rect.y) * scale), &red, &green, &blue, &alpha);
            *retColor = ((ECSColor)alpha << 24) | ((ECSColor)red << 16) | ((ECSColor)green << 8) | blue;
            return read;
        }
    }

    return false;
}
