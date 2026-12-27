#include "interface/Popups.h"

#include "base/Log.h"
#include "runtime/Events.h"
#include "runtime/Services.h"

#include "SDL3/SDL.h"
#include "stb/stbSDL3.h"

#pragma region Source Only

/// @brief Marks the start of a popup's callback: it is its panel's (DESIGN 14.2). A popup of a placeholder, whose plugin is gone, and the core's own are not entered.
static void ECSIPopup_Enter(ECSICallback *callback, ECSPopup popup, ECSICallbackType type)
{
    callback->plugin = popup->panel->type != nullptr && !popup->core ? popup->panel->type->plugin : nullptr;

    if (callback->plugin != nullptr)
    {
        ECSIPlugin_Enter(callback, callback->plugin, popup->panel, type);
    }
}

/// @brief Marks the end of a popup's callback that ECSIPopup_Enter started.
static void ECSIPopup_Leave(ECSICallback *callback)
{
    if (callback->plugin != nullptr)
    {
        (void)ECSIPlugin_Leave(callback);
    }
}

static struct
{
    ECSPopup *open;   // stb_ds array, the oldest first
    ECSPopup *closed; // stb_ds array of the popups waiting to be freed
    ECSIPopupReleaseFunction Release;
    ECSIPopupCloseFunction Close; // Tooltips', or nullptr
    u32 lastID;
} POPUPS = {0};

/// @brief Frees the entries a menu said it shows.
static void ECSIPopup_FreeItems(ECSPopup popup)
{
    for (usz i = 0; i < arrlenu(popup->items); i++)
    {
        SDL_free((char *)popup->items[i].label);
        SDL_free((char *)popup->items[i].keys);
    }

    arrfree(popup->items);
}

/// @brief Frees a popup and what the window shows it with.
static void ECSIPopup_Free(ECSPopup popup)
{
    if (POPUPS.Release != nullptr)
    {
        POPUPS.Release(popup);
    }

    ECSIPopup_FreeItems(popup);
    SDL_DestroySurface(popup->pixels);
    SDL_free(popup);
}

static void ECSIPopup_DeliverEvent(void *target, const ECSPanelEvent *event)
{
    ECSPopup popup = target;

    if (!popup->closed && popup->desc.Event != nullptr)
    {
        ECSICallback callback;
        ECSIPopup_Enter(&callback, popup, ECSICallbackType_Panel);
        popup->desc.Event(popup->desc.data, event);
        ECSIPopup_Leave(&callback);
    }
}

/// @brief Runs a closed popup's Closed function; then it can be freed.
static void ECSIPopup_DeliverClosed(void *target, const ECSPanelEvent *event)
{
    (void)event;
    ECSPopup popup = target;

    if (popup->desc.Closed != nullptr)
    {
        ECSICallback callback;
        ECSIPopup_Enter(&callback, popup, ECSICallbackType_Quiet);
        popup->desc.Closed(popup->desc.data);
        ECSIPopup_Leave(&callback);
    }

    popup->released = true;
}

#pragma endregion Source Only

void ECSIPopups_SetRelease(ECSIPopupReleaseFunction function)
{
    POPUPS.Release = function;
}

void ECSIPopups_SetClose(ECSIPopupCloseFunction function)
{
    POPUPS.Close = function;
}

void ECSIPopups_Terminate(void)
{
    ECSPanelEvent event = {0};

    // the Closed functions run now, while the panels and plugins live
    while (arrlenu(POPUPS.open) > 0)
    {
        ECSPopup popup = arrpop(POPUPS.open);
        popup->closed = true;
        arrput(POPUPS.closed, popup);
    }

    for (usz i = 0; i < arrlenu(POPUPS.closed); i++)
    {
        if (!POPUPS.closed[i]->released)
        {
            ECSIPopup_DeliverClosed(POPUPS.closed[i], &event);
        }

        ECSIPopup_Free(POPUPS.closed[i]);
    }

    arrfree(POPUPS.open);
    arrfree(POPUPS.closed);
    SDL_zero(POPUPS);
}

ECSPopup *ECSIPopups_GetOpen(usz *retCount)
{
    SDL_assert(retCount != nullptr);

    *retCount = arrlenu(POPUPS.open);
    return POPUPS.open;
}

ECSPopup ECSIPopups_GetMenu(void)
{
    for (usz i = arrlenu(POPUPS.open); i > 0; i--)
    {
        if (POPUPS.open[i - 1]->desc.type == ECSPopupType_Menu)
        {
            return POPUPS.open[i - 1];
        }
    }

    return nullptr;
}

void ECSIPopups_CloseAll(void)
{
    while (arrlenu(POPUPS.open) > 0)
    {
        ECSPopup popup = arrlast(POPUPS.open);
        ECSPopup_Close(&popup);
    }
}

void ECSIPopups_CloseMenus(void)
{
    ECSPopup menu = nullptr;

    while ((menu = ECSIPopups_GetMenu()) != nullptr)
    {
        ECSPopup_Close(&menu);
    }
}

void ECSIPopups_CloseHidden(void)
{
    for (usz i = arrlenu(POPUPS.open); i > 0; i--)
    {
        ECSPopup popup = POPUPS.open[i - 1];
        ECSPanel panel = popup->panel;

        if (panel->closed || panel->fault != nullptr || !panel->visible)
        {
            ECSPopup_Close(&popup);
        }
    }
}

void ECSIPopups_DestroyClosed(void)
{
    for (usz i = 0; i < arrlenu(POPUPS.closed);)
    {
        if (POPUPS.closed[i]->released)
        {
            ECSIPopup_Free(POPUPS.closed[i]);
            arrdel(POPUPS.closed, i);
            continue;
        }

        i++;
    }
}

void ECSIPopups_HideAll(void)
{
    if (POPUPS.Release == nullptr)
    {
        return;
    }

    for (usz i = 0; i < arrlenu(POPUPS.open); i++)
    {
        POPUPS.Release(POPUPS.open[i]);
    }

    for (usz i = 0; i < arrlenu(POPUPS.closed); i++)
    {
        POPUPS.Release(POPUPS.closed[i]);
    }
}

void ECSIPopups_RedrawAll(void)
{
    for (usz i = 0; i < arrlenu(POPUPS.open); i++)
    {
        POPUPS.open[i]->needsDraw = true;
    }
}

bool ECSIPopups_WantsFrame(void)
{
    for (usz i = 0; i < arrlenu(POPUPS.open); i++)
    {
        if (POPUPS.open[i]->needsDraw)
        {
            return true;
        }
    }

    return false;
}

bool ECSIPopup_Draw(ECSPopup popup)
{
    SDL_assert(popup != nullptr);

    f32 scale = ECSIPanels_GetScale();
    i32 width = ECSIPanel_ToPixels(popup->desc.width * scale);
    i32 height = ECSIPanel_ToPixels(popup->desc.height * scale);
    bool resized = popup->pixels == nullptr || popup->pixels->w != width || popup->pixels->h != height;

    if (!popup->needsDraw && !resized)
    {
        return false;
    }

    if (resized)
    {
        SDL_DestroySurface(popup->pixels);
        popup->pixels = SDL_CreateSurface(width, height, SDL_PIXELFORMAT_ARGB8888);

        if (popup->pixels == nullptr)
        {
            SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "Cannot make the %dx%d pixels of a popup: %s", width, height, SDL_GetError());
            return false;
        }
    }

    // a popup draws every pixel; what it leaves is transparent
    SDL_ClearSurface(popup->pixels, 0.0f, 0.0f, 0.0f, 0.0f);
    ECSSurface surface = {
        .type = ECSSurfaceType_Pixels,
        .width = width,
        .height = height,
        .scale = scale,
        .pixels = cs(popup->pixels->pixels, (usz)popup->pixels->pitch * (usz)height),
        .pitch = popup->pixels->pitch,
    };

    popup->needsDraw = false;
    ECSICallback callback;
    ECSIPopup_Enter(&callback, popup, ECSICallbackType_Panel);
    popup->desc.Draw(popup->desc.data, &surface);

    // the services that drew into the surface finish, as a part of the draw, and its Lua handle goes
    ECSIServices_EndSurface(&surface);
    ECSIPopup_Leave(&callback);
    return true;
}

void ECSIPopup_PostEvent(ECSPopup popup, const ECSPanelEvent *event)
{
    SDL_assert(popup != nullptr);
    SDL_assert(event != nullptr);

    ECSIEvents_Post(ECSIPopup_DeliverEvent, nullptr, popup, nullptr, event);
}

/// @brief Typed text for a popup, which the queue holds until it is delivered.
typedef struct ECSIPopupText
{
    ECSPopup popup;
    char text[];
} ECSIPopupText;

/// @brief Delivers typed text to its popup, and frees it.
static void ECSIPopup_DeliverText(void *target, const ECSPanelEvent *event)
{
    ECSIPopupText *typed = target;
    ECSIPopup_DeliverEvent(typed->popup, event);
    SDL_free(typed);
}

void ECSIPopup_PostText(ECSPopup popup, const char *text, u32 modifiers)
{
    SDL_assert(popup != nullptr);
    SDL_assert(text != nullptr);

    usz size = SDL_strlen(text) + 1;
    ECSIPopupText *typed = SDL_malloc(sizeof(ECSIPopupText) + size);

    if (typed == nullptr)
    {
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "Typed text is lost: out of memory.");
        return;
    }

    typed->popup = popup;
    SDL_memcpy(typed->text, text, size);

    ECSPanelEvent event = {.type = ECSPanelEventType_Text, .modifiers = modifiers, .text = {.text = typed->text}};
    ECSIEvents_Post(ECSIPopup_DeliverText, SDL_free, typed, nullptr, &event);
}

void ECSPopup_SetTextInput(ECSPopup popup, bool accept, f32 x, f32 y, f32 width, f32 height)
{
    ECSILog_CheckMainThread();
    ECSILog_Check(popup != nullptr);

    popup->textInput = accept && popup->desc.type == ECSPopupType_Menu;
    popup->textArea = (SDL_FRect){x, y, width, height};
}

/// @brief Opens a popup of a panel, from another popup or from the panel itself.
static SHUResult ECSIPopup_Open(ECSPanel panel, ECSPopup parent, ECSPopup *retPopup, const ECSPopupDesc *desc)
{
    *retPopup = nullptr;

    if (desc->Draw == nullptr || desc->width <= 0.0f || desc->height <= 0.0f)
    {
        (void)ECS_Check(nullptr, false, "A popup needs a Draw function and a size.");
        return SHUResult_ErrAssertion;
    }

    if (panel->closed || !panel->visible || (parent != nullptr && parent->closed))
    {
        return SHUResult_ErrNotFound;
    }

    ECSPopup popup = SDL_calloc(1, sizeof(struct ECSIPopup));

    if (popup == nullptr)
    {
        return SHUResult_ErrAllocation;
    }

    popup->panel = panel;
    popup->parent = parent;
    popup->id = ++POPUPS.lastID;
    popup->desc = *desc;
    popup->needsDraw = true;
    arrput(POPUPS.open, popup);
    ECSILayout_RequestFrame();
    *retPopup = popup;
    return SHUResult_Ok;
}

SHUResult ECSIPopup_OpenCore(ECSPanel panel, ECSPopup *retPopup, const ECSPopupDesc *desc)
{
    SDL_assert(panel != nullptr && retPopup != nullptr && desc != nullptr);

    SHUResult result = ECSIPopup_Open(panel, nullptr, retPopup, desc);

    if (result == SHUResult_Ok)
    {
        (*retPopup)->core = true;
    }

    return result;
}

SHUResult ECSPopup_Open(ECSPanel panel, ECSPopup *retPopup, const ECSPopupDesc *desc)
{
    ECSILog_CheckMainThread(SHUResult_ErrAssertion);
    ECSILog_Check(panel != nullptr, SHUResult_ErrAssertion);
    ECSILog_Check(retPopup != nullptr, SHUResult_ErrAssertion);
    ECSILog_Check(desc != nullptr, SHUResult_ErrAssertion);

    return ECSIPopup_Open(panel, nullptr, retPopup, desc);
}

SHUResult ECSPopup_OpenFrom(ECSPopup parent, ECSPopup *retPopup, const ECSPopupDesc *desc)
{
    ECSILog_CheckMainThread(SHUResult_ErrAssertion);
    ECSILog_Check(parent != nullptr, SHUResult_ErrAssertion);
    ECSILog_Check(retPopup != nullptr, SHUResult_ErrAssertion);
    ECSILog_Check(desc != nullptr, SHUResult_ErrAssertion);

    return ECSIPopup_Open(parent->panel, parent, retPopup, desc);
}

void ECSPopup_Close(ECSPopup *popup)
{
    ECSILog_CheckMainThread();
    ECSILog_Check(popup != nullptr);

    ECSPopup closing = *popup;
    *popup = nullptr;

    if (closing == nullptr || closing->closed)
    {
        return;
    }

    // the popups opened from it close first, the newest first, as a submenu closes with its menu
    for (usz i = arrlenu(POPUPS.open); i > 0; i--)
    {
        if (i <= arrlenu(POPUPS.open) && POPUPS.open[i - 1]->parent == closing)
        {
            ECSPopup child = POPUPS.open[i - 1];
            ECSPopup_Close(&child);
        }
    }

    for (usz i = 0; i < arrlenu(POPUPS.open); i++)
    {
        if (POPUPS.open[i] == closing)
        {
            arrdel(POPUPS.open, i);
            break;
        }
    }

    // the tooltip it showed goes with it
    if (POPUPS.Close != nullptr)
    {
        POPUPS.Close(closing);
    }

    closing->closed = true;
    arrput(POPUPS.closed, closing);
    ECSILayout_RequestFrame();
    ECSPanelEvent event = {0};
    ECSIEvents_Post(ECSIPopup_DeliverClosed, nullptr, closing, nullptr, &event);
}

void ECSPopup_Redraw(ECSPopup popup)
{
    ECSILog_CheckMainThread();
    ECSILog_Check(popup != nullptr);

    popup->needsDraw = true;
}

void ECSPopup_SetSize(ECSPopup popup, f32 width, f32 height)
{
    ECSILog_CheckMainThread();
    ECSILog_Check(popup != nullptr);

    popup->desc.width = width > 0.0f ? width : popup->desc.width;
    popup->desc.height = height > 0.0f ? height : popup->desc.height;
    popup->needsDraw = true;
}

SHUResult ECSPopup_SetItems(ECSPopup popup, const ECSPopupItem *items, usz count)
{
    ECSILog_CheckMainThread(SHUResult_ErrAssertion);
    ECSILog_Check(popup != nullptr, SHUResult_ErrAssertion);
    ECSILog_Check(items != nullptr || count == 0, SHUResult_ErrAssertion);

    ECSIPopup_FreeItems(popup);

    for (usz i = 0; i < count; i++)
    {
        ECSPopupItem item = items[i];
        item.label = SDL_strdup(items[i].label != nullptr ? items[i].label : "");
        item.keys = items[i].keys != nullptr ? SDL_strdup(items[i].keys) : nullptr;
        arrput(popup->items, item);

        if (item.label == nullptr || (items[i].keys != nullptr && item.keys == nullptr))
        {
            ECSIPopup_FreeItems(popup);
            return SHUResult_ErrAllocation;
        }
    }

    return SHUResult_Ok;
}
