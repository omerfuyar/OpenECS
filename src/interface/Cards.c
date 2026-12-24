#include "interface/Cards.h"

#include "SDL3/SDL.h"
#include "stb/stbSDL3.h"

#pragma region Source Only

static struct
{
    ECSICardFunction List; // gives the buttons of the card in a panel's place, or nullptr

    // the button under the pointer
    struct
    {
        ECSIOSWindow *window; // its OS window, or nullptr when the pointer is on none
        u32 panelID;          // the panel in whose place its card is
        usz index;            // its place among the card's
    } hover;
} CARDS = {0};

/// @brief Finds the button of a card at a point of an OS window, as its last frame drew it. Only the card in the place of the panel at the point counts, as the layout may have changed since that frame.
static const ECSIDrawnCardButton *ECSICards_Find(const ECSIOSWindow *osWindow, f32 x, f32 y)
{
    ECSPanel panel = ECSILayout_PanelAt(ECSIWindow_RootOf(osWindow), x, y);

    for (usz i = 0; panel != nullptr && i < arrlenu(osWindow->cards); i++)
    {
        if (osWindow->cards[i].panelID == panel->id && ECSILayout_Contains(osWindow->cards[i].rect, x, y))
        {
            return &osWindow->cards[i];
        }
    }

    return nullptr;
}

#pragma endregion Source Only

void ECSICards_SetFunction(ECSICardFunction List)
{
    CARDS.List = List;
}

usz ECSICards_List(ECSPanel panel, ECSICardButton *retButtons)
{
    SDL_assert(panel != nullptr && retButtons != nullptr);

    return CARDS.List != nullptr ? CARDS.List(panel, retButtons) : 0;
}

const char *ECSICards_FunctionAt(ECSPanel panel, f32 x, f32 y)
{
    SDL_assert(panel != nullptr);

    const ECSIDrawnCardButton *drawn = ECSICards_Find(ECSIWindow_GetEventWindow(), x, y);
    return drawn != nullptr && drawn->panelID == panel->id ? drawn->button.function : nullptr;
}

const ECSIDrawnCardButton *ECSICards_GetButton(ECSPanel panel, usz index)
{
    SDL_assert(panel != nullptr);

    const ECSIOSWindow *osWindow = panel->visible ? ECSIWindow_FindByPanel(panel) : nullptr;

    for (usz i = 0; osWindow != nullptr && i < arrlenu(osWindow->cards); i++)
    {
        if (osWindow->cards[i].panelID == panel->id && osWindow->cards[i].index == index)
        {
            return &osWindow->cards[i];
        }
    }

    return nullptr;
}

void ECSICards_Hover(ECSIOSWindow *osWindow, f32 x, f32 y)
{
    const ECSIDrawnCardButton *drawn = osWindow != nullptr ? ECSICards_Find(osWindow, x, y) : nullptr;
    osWindow = drawn != nullptr ? osWindow : nullptr;
    u32 panelID = drawn != nullptr ? drawn->panelID : 0;
    usz index = drawn != nullptr ? drawn->index : 0;

    if (osWindow != CARDS.hover.window || panelID != CARDS.hover.panelID || index != CARDS.hover.index)
    {
        CARDS.hover.window = osWindow;
        CARDS.hover.panelID = panelID;
        CARDS.hover.index = index;
        ECSILayout_RequestFrame();
    }
}

bool ECSICards_IsUnder(ECSPanel panel, usz index)
{
    SDL_assert(panel != nullptr);

    return CARDS.hover.window != nullptr && CARDS.hover.panelID == panel->id && CARDS.hover.index == index;
}

void ECSICards_ForgetWindow(const ECSIOSWindow *osWindow)
{
    if (CARDS.hover.window == osWindow)
    {
        SDL_zero(CARDS.hover);
    }
}
