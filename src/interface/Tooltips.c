#include "interface/Tooltips.h"

#include "base/Log.h"
#include "interface/Keys.h"
#include "interface/Look.h"
#include "interface/PopupViews.h"
#include "interface/Popups.h"

#include "SDL3/SDL.h"

#pragma region Source Only

/// @brief Widest a tooltip's text is, in layout units.
#define OPENECS_TOOLTIP_WIDTH 320.0f

/// @brief Room above and below a tooltip's texts, and the gap between its text and its keys, in layout units.
#define OPENECS_TOOLTIP_PADDING 4.0f
#define OPENECS_TOOLTIP_GAP 2.0f

static struct
{
    ECSPopup popup; // the tooltip's popup, or nullptr when none shows
    bool core;      // a part of the core showed it, not a plugin
    ECSPopup from;  // the popup that showed it, or nullptr; kept with its id, as a new popup may get a freed one's address
    u32 fromID;
    char *text;
    char *keys;
} TOOLTIPS = {0};

/// @brief Gives the size of the tooltip that shows TOOLTIPS.text and TOOLTIPS.keys, in layout units.
static void ECSITooltips_Measure(f32 *retWidth, f32 *retHeight)
{
    TTF_Font *font = ECSILook_Get()->font;
    int textWidth = 0;
    int textHeight = 0;
    int keysWidth = 0;
    int keysHeight = 0;

    if (TOOLTIPS.text != nullptr)
    {
        TTF_GetStringSizeWrapped(font, TOOLTIPS.text, 0, (int)ECSILook_Px(OPENECS_TOOLTIP_WIDTH), &textWidth, &textHeight);
    }

    if (TOOLTIPS.keys != nullptr)
    {
        TTF_GetStringSize(font, TOOLTIPS.keys, 0, &keysWidth, &keysHeight);
    }

    f32 gap = TOOLTIPS.text != nullptr && TOOLTIPS.keys != nullptr ? ECSILook_Px(OPENECS_TOOLTIP_GAP) : 0.0f;
    f32 scale = ECSIPanels_GetScale();
    *retWidth = ((f32)SDL_max(textWidth, keysWidth) + 2.0f * ECSILook_Px(OPENECS_MENU_PADDING)) / scale;
    *retHeight = ((f32)(textHeight + keysHeight) + gap + 2.0f * ECSILook_Px(OPENECS_TOOLTIP_PADDING)) / scale;
}

/// @brief Draws a text into pixels, at a place, blended over what is there.
static void ECSITooltips_DrawText(SDL_Surface *pixels, const char *text, ECSIColor color, int wrap, int x, int y)
{
    SDL_Surface *drawn = TTF_RenderText_Blended_Wrapped(ECSILook_Get()->font, text, 0, ECSILook_Get()->colors[color], wrap);

    if (drawn != nullptr)
    {
        SDL_SetSurfaceBlendMode(drawn, SDL_BLENDMODE_BLEND);
        SDL_BlitSurface(drawn, nullptr, pixels, &(SDL_Rect){x, y, drawn->w, drawn->h});
        SDL_DestroySurface(drawn);
    }
}

/// @brief Rounds the corners of opaque pixels: what lies outside a corner's arc goes, the arc's edge is smoothed, and the frame follows the arc.
/// The pixels' alpha is premultiplied afterwards, as a popup's are.
static void ECSITooltips_RoundCorners(SDL_Surface *pixels, f32 radius, SDL_Color frame)
{
    i32 size = (i32)SDL_ceilf(radius);

    for (i32 y = 0; y < pixels->h; y++)
    {
        Uint32 *row = (Uint32 *)((Uint8 *)pixels->pixels + (usz)y * (usz)pixels->pitch);

        for (i32 x = 0; x < pixels->w; x++)
        {
            // the distance from the centre of the corner's arc, for a pixel in a corner's square
            f32 fromX = x < size ? radius - ((f32)x + 0.5f) : x >= pixels->w - size ? ((f32)x + 0.5f) - ((f32)pixels->w - radius)
                                                                                    : 0.0f;
            f32 fromY = y < size ? radius - ((f32)y + 0.5f) : y >= pixels->h - size ? ((f32)y + 0.5f) - ((f32)pixels->h - radius)
                                                                                    : 0.0f;

            if (fromX <= 0.0f || fromY <= 0.0f)
            {
                continue;
            }

            f32 distance = SDL_sqrtf(fromX * fromX + fromY * fromY);
            f32 cover = SDL_clamp(radius - distance + 0.5f, 0.0f, 1.0f);
            Uint32 pixel = distance > radius - 1.5f ? ((Uint32)frame.r << 16) | ((Uint32)frame.g << 8) | frame.b : row[x] & 0xFFFFFFu;
            Uint32 alpha = (Uint32)(cover * 255.0f + 0.5f);
            Uint32 red = ((pixel >> 16) & 0xFFu) * alpha / 255u;
            Uint32 green = ((pixel >> 8) & 0xFFu) * alpha / 255u;
            Uint32 blue = (pixel & 0xFFu) * alpha / 255u;
            row[x] = (alpha << 24) | (red << 16) | (green << 8) | blue;
        }
    }
}

/// @brief Draws the tooltip into its popup's pixels: the text, wrapped, and the keys dimmed below it, in the overlay's colour with a frame.
static void ECSITooltips_Draw(void *data, ECSSurface *surface)
{
    (void)data;
    SDL_assert(surface != nullptr && surface->type == ECSSurfaceType_Pixels);

    SDL_Surface *pixels = SDL_CreateSurfaceFrom(surface->width, surface->height, SDL_PIXELFORMAT_ARGB8888, surface->pixels.data, surface->pitch);

    if (pixels == nullptr)
    {
        return;
    }

    // a frame, a line wide, around the overlay's colour, as the core's menus have; the texts are drawn over them, so the pixels stay opaque
    SDL_Color frame = ECSILook_Get()->colors[ECSIColor_Frame];
    SDL_Color overlay = ECSILook_Get()->colors[ECSIColor_Overlay];
    SDL_FillSurfaceRect(pixels, nullptr, SDL_MapSurfaceRGB(pixels, frame.r, frame.g, frame.b));
    SDL_FillSurfaceRect(pixels, &(SDL_Rect){1, 1, pixels->w - 2, pixels->h - 2}, SDL_MapSurfaceRGB(pixels, overlay.r, overlay.g, overlay.b));

    int x = (int)ECSILook_Px(OPENECS_MENU_PADDING);
    int y = (int)ECSILook_Px(OPENECS_TOOLTIP_PADDING);
    int wrap = (int)ECSILook_Px(OPENECS_TOOLTIP_WIDTH);

    if (TOOLTIPS.text != nullptr)
    {
        int width = 0;
        int height = 0;
        TTF_GetStringSizeWrapped(ECSILook_Get()->font, TOOLTIPS.text, 0, wrap, &width, &height);
        ECSITooltips_DrawText(pixels, TOOLTIPS.text, ECSIColor_Text, wrap, x, y);
        y += height + (int)ECSILook_Px(OPENECS_TOOLTIP_GAP);
    }

    if (TOOLTIPS.keys != nullptr)
    {
        ECSITooltips_DrawText(pixels, TOOLTIPS.keys, ECSIColor_TextDim, 0, x, y);
    }

    ECSITooltips_RoundCorners(pixels, ECSILook_Px(4.0f), frame);
    SDL_DestroySurface(pixels);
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

/// @brief Shows the tooltip below an anchor of a panel, in place of the one that shows. The functions that its texts name in braces show as their keys.
/// @return SHUResult_Ok, SHUResult_ErrNotFound if the panel is not shown, or if the keys, without a text, name only functions that no key runs, or SHUResult_ErrAllocation.
static SHUResult ECSITooltips_Show(ECSPanel panel, ECSPopup from, f32 x, f32 y, f32 height, const char *text, const char *keys, bool core)
{
    ECSITooltips_Hide();
    TOOLTIPS.from = from;
    TOOLTIPS.fromID = from != nullptr ? from->id : 0;
    SDL_free(TOOLTIPS.text);
    SDL_free(TOOLTIPS.keys);
    TOOLTIPS.text = text != nullptr ? ECSIKeys_FillText(text, panel) : nullptr;
    TOOLTIPS.keys = keys != nullptr ? ECSIKeys_LabelOf(keys, panel) : nullptr;
    TOOLTIPS.core = core;

    if (text != nullptr && TOOLTIPS.text == nullptr)
    {
        return SHUResult_ErrAllocation;
    }

    // a text that is only a function's name is empty when no key runs the function
    if (TOOLTIPS.text != nullptr && TOOLTIPS.text[0] == '\0')
    {
        SDL_free(TOOLTIPS.text);
        TOOLTIPS.text = nullptr;
    }

    if (TOOLTIPS.text == nullptr && TOOLTIPS.keys == nullptr)
    {
        return SHUResult_ErrNotFound;
    }

    ECSPopupDesc desc = {
        .type = ECSPopupType_Tooltip,
        .anchorX = x,
        .anchorY = y,
        .anchorHeight = height,
        .Draw = ECSITooltips_Draw,
        .Closed = ECSITooltips_Closed,
    };

    ECSITooltips_Measure(&desc.width, &desc.height);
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
    if (popup->closed || !ECSIPopupViews_GetRect(popup, &rect, &window))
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
