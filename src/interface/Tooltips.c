#include "interface/Tooltips.h"

#include "base/Keyboard.h"
#include "base/Log.h"
#include "interface/Popups.h"
#include "interface/Window.h"

#include "SDL3/SDL.h"

#pragma region Source Only

static struct
{
    ECSPopup popup; // the tooltip's popup, or nullptr when none shows
    bool core;      // a part of the core showed it, not a plugin
    ECSPopup from;  // the popup that showed it, or nullptr; kept with its id, as a new popup may get a freed one's address
    u32 fromID;
    char *text;
    char *keys;
} TOOLTIPS = {0};

static void ECSITooltips_Draw(void *data, ECSSurface *surface)
{
    (void)data;
    ECSIWindow_DrawTooltip(surface, TOOLTIPS.text, TOOLTIPS.keys);
}

static void ECSITooltips_Closed(void *data)
{
    ECSPopup popup = data;

    // a newer tooltip may have taken its place already
    if (TOOLTIPS.popup == popup)
    {
        TOOLTIPS.popup = nullptr;
    }
}

/// @brief Shows the tooltip below an anchor of a panel, in place of the one that shows.
/// @return SHUResult_Ok, SHUResult_ErrNotFound if the panel is not shown, or SHUResult_ErrAllocation.
static SHUResult ECSITooltips_Show(ECSPanel panel, ECSPopup from, f32 x, f32 y, f32 height, const char *text, const char *keys, bool core)
{
    ECSITooltips_Hide();
    TOOLTIPS.from = from;
    TOOLTIPS.fromID = from != nullptr ? from->id : 0;
    SDL_free(TOOLTIPS.text);
    SDL_free(TOOLTIPS.keys);
    TOOLTIPS.text = text != nullptr ? SDL_strdup(text) : nullptr;
    TOOLTIPS.keys = keys != nullptr ? SDL_strdup(ECSIKeyboard_GetLabel(keys)) : nullptr;
    TOOLTIPS.core = core;

    if ((text != nullptr && TOOLTIPS.text == nullptr) || (keys != nullptr && TOOLTIPS.keys == nullptr))
    {
        return SHUResult_ErrAllocation;
    }

    ECSPopupDesc desc = {
        .type = ECSPopupType_Tooltip,
        .anchorX = x,
        .anchorY = y,
        .anchorHeight = height,
        .Draw = ECSITooltips_Draw,
        .Closed = ECSITooltips_Closed,
    };

    ECSIWindow_MeasureTooltip(TOOLTIPS.text, TOOLTIPS.keys, &desc.width, &desc.height);
    ECSPopup popup = nullptr;
    SHUResult result = ECSIPopup_OpenCore(panel, &popup, &desc);

    // the Closed function gets the popup, which is known only once it is open
    if (result == SHUResult_Ok)
    {
        popup->desc.data = popup;
        TOOLTIPS.popup = popup;
    }

    return result;
}

#pragma endregion Source Only

void ECSITooltips_Initialize(void)
{
    // a popup that closes hides the tooltip it showed, which Popups cannot call itself
    ECSIPopups_SetClose(ECSITooltips_PopupClosed);
}

void ECSITooltips_ShowCore(ECSPanel panel, f32 x, f32 y, f32 height, const char *text, const char *keys)
{
    SDL_assert(panel != nullptr);

    if (ECSITooltips_Show(panel, nullptr, x, y, height, text, keys, true) == SHUResult_ErrAllocation)
    {
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "A tooltip does not show: out of memory.");
    }
}

void ECSITooltips_HideCore(void)
{
    if (TOOLTIPS.core)
    {
        ECSITooltips_Hide();
    }
}

void ECSITooltips_Hide(void)
{
    ECSPopup_Close(&TOOLTIPS.popup);
}

bool ECSITooltips_Get(const char **retText, const char **retKeys)
{
    SDL_assert(retText != nullptr);
    SDL_assert(retKeys != nullptr);

    *retText = TOOLTIPS.popup != nullptr ? TOOLTIPS.text : nullptr;
    *retKeys = TOOLTIPS.popup != nullptr ? TOOLTIPS.keys : nullptr;
    return TOOLTIPS.popup != nullptr;
}

void ECSITooltips_Terminate(void)
{
    ECSITooltips_Hide();
    ECSIPopups_SetClose(nullptr);
    SDL_free(TOOLTIPS.text);
    SDL_free(TOOLTIPS.keys);
    SDL_zero(TOOLTIPS);
}

SHUResult ECSPanel_ShowTooltip(ECSPanel panel, f32 x, f32 y, f32 height, const char *text, const char *keys)
{
    ECSILog_CheckMainThread(SHUResult_ErrAssertion);
    ECSILog_Check(panel != nullptr, SHUResult_ErrAssertion);

    if (text == nullptr && keys == nullptr)
    {
        (void)ECS_Check(nullptr, false, "A tooltip needs a text or keys.");
        return SHUResult_ErrAssertion;
    }

    return ECSITooltips_Show(panel, nullptr, x, y, height, text, keys, false);
}

SHUResult ECSPopup_ShowTooltip(ECSPopup popup, f32 x, f32 y, f32 height, const char *text, const char *keys)
{
    ECSILog_CheckMainThread(SHUResult_ErrAssertion);
    ECSILog_Check(popup != nullptr, SHUResult_ErrAssertion);

    if ((text == nullptr && keys == nullptr) || popup->desc.type == ECSPopupType_Tooltip)
    {
        (void)ECS_Check(nullptr, false, "A tooltip needs a text or keys, and a popup that is no tooltip.");
        return SHUResult_ErrAssertion;
    }

    SDL_FRect rect = {0};
    usz window = 0;

    // the popup's place in its OS window is known once it was shown
    if (popup->closed || !ECSIWindow_PopupRect(popup, &rect, &window))
    {
        return SHUResult_ErrNotFound;
    }

    ECSPanel panel = popup->panel;
    return ECSITooltips_Show(panel, popup, rect.x - panel->x + x, rect.y - panel->y + y, height, text, keys, false);
}

void ECSPanel_HideTooltip(ECSPanel panel)
{
    ECSILog_CheckMainThread();
    ECSILog_Check(panel != nullptr);

    if (TOOLTIPS.popup != nullptr && !TOOLTIPS.core && TOOLTIPS.popup->panel == panel)
    {
        ECSITooltips_Hide();
    }
}

void ECSPopup_HideTooltip(ECSPopup popup)
{
    ECSILog_CheckMainThread();
    ECSILog_Check(popup != nullptr);

    ECSITooltips_PopupClosed(popup);
}

void ECSITooltips_PopupClosed(ECSPopup popup)
{
    SDL_assert(popup != nullptr);

    if (TOOLTIPS.popup != nullptr && TOOLTIPS.from == popup && TOOLTIPS.fromID == popup->id)
    {
        ECSITooltips_Hide();
    }
}
