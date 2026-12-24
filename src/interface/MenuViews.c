#include "interface/MenuViews.h"

#include "interface/Look.h"

#include "SDL3/SDL.h"
#include "stb/stbSDL3.h"

#pragma region Source Only

static struct
{
    ECSIMenuView *menus;  // stb_ds array of the open menus: the first menu, then its submenus, as deep as they go
    ECSIOSWindow *window; // the OS window that shows them
} MENUVIEWS = {0};

/// @brief Measures a text of a menu, in pixels; nullptr takes no room.
static f32 ECSIMenuViews_Measure(const char *text)
{
    int width = 0;

    if (text != nullptr)
    {
        TTF_GetStringSize(ECSILook_Get()->font, text, 0, &width, nullptr);
    }

    return (f32)width;
}

/// @brief Gives how high a menu shows its rows, inside its padding.
static f32 ECSIMenuViews_GetRoom(const ECSIMenuView *menu)
{
    return menu->rect.h - 2.0f * ECSILook_Px(OPENECS_MENU_PADDING);
}

/// @brief Keeps a menu's scroll between its first row and its last.
static void ECSIMenuViews_ClampScroll(ECSIMenuView *menu)
{
    menu->scroll = SDL_max(0.0f, SDL_min(menu->scroll, menu->contentHeight - ECSIMenuViews_GetRoom(menu)));
}

/// @brief Closes the menus from a level on.
static void ECSIMenuViews_CloseFrom(usz level)
{
    for (usz i = level; i < arrlenu(MENUVIEWS.menus); i++)
    {
        arrfree(MENUVIEWS.menus[i].tops);
    }

    arrsetlen(MENUVIEWS.menus, SDL_min(level, arrlenu(MENUVIEWS.menus)));
}

/// @brief Places a menu's rows below each other, and measures how wide the menu has to be for them.
/// @return The width, inside the menu's padding.
static f32 ECSIMenuViews_PlaceRows(ECSIMenuView *menu)
{
    f32 padding = ECSILook_Px(OPENECS_MENU_ITEM_PADDING);
    f32 width = 0.0f;

    for (usz i = 0; i < menu->count; i++)
    {
        // an entry has the padding at both ends, and a gap on each side of the room between its label and its keys; its place has a gap before it
        const ECSIMenuRow *row = &menu->rows[i];
        f32 place = row->place != nullptr ? ECSIMenuViews_Measure(row->place) + padding : 0.0f;
        width = SDL_max(width, ECSIMenuViews_Measure(row->label) + ECSIMenuViews_Measure(row->keys) + place + 4.0f * padding);
        arrput(menu->tops, menu->contentHeight);
        menu->contentHeight += ECSIMenuViews_GetRowHeight(menu, i);
    }

    return width;
}

#pragma endregion Source Only

void ECSIMenuViews_Terminate(void)
{
    ECSIMenuViews_CloseFrom(0);
    arrfree(MENUVIEWS.menus);
    SDL_zero(MENUVIEWS);
}

void ECSIMenuViews_Show(usz level, ECSPanel panel, SDL_FRect anchor, const ECSIMenuRow *rows, usz count)
{
    SDL_assert(rows != nullptr || count == 0);

    // a menu that closes or changes closes its submenus too
    ECSIMenuViews_CloseFrom(level);
    ECSILayout_RequestFrame();

    if (count == 0)
    {
        return;
    }

    // a level whose menu had no entries is kept empty, so the levels stay in step with the menus' own
    while (arrlenu(MENUVIEWS.menus) <= level)
    {
        arrput(MENUVIEWS.menus, (ECSIMenuView){0});
    }

    // the first menu opens in the OS window of its panel, or of the event that opens it; its submenus open beside it
    if (level == 0)
    {
        MENUVIEWS.window = panel != nullptr ? ECSIWindow_GetPanelWindow(panel) : ECSIWindow_GetEventWindow();
    }

    // the menu's size is measured here, so it can be kept inside the OS window; a menu longer than the window is as tall as the window, and scrolls
    f32 windowWidth = MENUVIEWS.window->width;
    f32 windowHeight = MENUVIEWS.window->height;
    f32 padding = ECSILook_Px(OPENECS_MENU_PADDING);
    ECSIMenuView *menu = &MENUVIEWS.menus[level];
    menu->rows = rows;
    menu->count = count;
    menu->itemHeight = (f32)TTF_GetFontHeight(ECSILook_Get()->font) + ECSILook_Px(6.0f);
    f32 width = ECSIMenuViews_PlaceRows(menu) + 2.0f * padding;
    f32 height = SDL_min(menu->contentHeight + 2.0f * padding, windowHeight);

    // it opens to the right of its anchor, or to the left if there is no room
    f32 x = anchor.x + anchor.w + width <= windowWidth ? anchor.x + anchor.w : anchor.x - width;
    f32 y = anchor.y - (level == 0 ? 0.0f : padding);
    menu->rect = (SDL_FRect){
        SDL_max(0.0f, SDL_min(x, windowWidth - width)),
        SDL_max(0.0f, SDL_min(y, windowHeight - height)),
        width,
        height,
    };
}

void ECSIMenuViews_Scroll(usz level, i32 rows)
{
    SDL_assert(level < arrlenu(MENUVIEWS.menus));

    ECSIMenuView *menu = &MENUVIEWS.menus[level];
    menu->scroll += (f32)rows * menu->itemHeight;
    ECSIMenuViews_ClampScroll(menu);
    ECSILayout_RequestFrame();
}

void ECSIMenuViews_Select(usz level, usz index)
{
    SDL_assert(level < arrlenu(MENUVIEWS.menus));

    ECSIMenuView *menu = &MENUVIEWS.menus[level];
    menu->selected = index;

    // the chosen entry scrolls into view, as keys move it
    if (index < arrlenu(menu->tops))
    {
        f32 room = ECSIMenuViews_GetRoom(menu);
        f32 top = menu->tops[index];
        f32 bottom = top + ECSIMenuViews_GetRowHeight(menu, index);
        menu->scroll = top < menu->scroll ? top : SDL_max(menu->scroll, bottom - room);
        ECSIMenuViews_ClampScroll(menu);
    }

    ECSILayout_RequestFrame();
}

usz ECSIMenuViews_GetSelected(usz level)
{
    SDL_assert(level < arrlenu(MENUVIEWS.menus));

    return MENUVIEWS.menus[level].selected;
}

const ECSIMenuView *ECSIMenuViews_GetIn(const ECSIOSWindow *osWindow, usz *retCount)
{
    SDL_assert(osWindow != nullptr && retCount != nullptr);

    *retCount = MENUVIEWS.window == osWindow ? arrlenu(MENUVIEWS.menus) : 0;
    return *retCount > 0 ? MENUVIEWS.menus : nullptr;
}

f32 ECSIMenuViews_GetRowHeight(const ECSIMenuView *menu, usz index)
{
    SDL_assert(menu != nullptr && index < menu->count);

    return menu->rows[index].type == ECSIMenuRowType_Line ? ECSILook_Px(OPENECS_MENU_PADDING) * 2.0f + 1.0f : menu->itemHeight;
}

ECSIOSWindow *ECSIMenuViews_GetWindow(void)
{
    return arrlenu(MENUVIEWS.menus) > 0 ? MENUVIEWS.window : nullptr;
}

ECSPanel ECSIMenuViews_GetPanel(void)
{
    return ECSIWindow_ShownPanelOf(MENUVIEWS.window);
}

SDL_FRect ECSIMenuViews_GetItemRect(usz level, usz index)
{
    SDL_assert(level < arrlenu(MENUVIEWS.menus));

    const ECSIMenuView *menu = &MENUVIEWS.menus[level];
    f32 padding = ECSILook_Px(OPENECS_MENU_PADDING);
    f32 top = index < arrlenu(menu->tops) ? menu->tops[index] : 0.0f;
    return (SDL_FRect){
        menu->rect.x + padding,
        menu->rect.y + padding + top - menu->scroll,
        menu->rect.w - 2.0f * padding,
        index < menu->count ? ECSIMenuViews_GetRowHeight(menu, index) : menu->itemHeight,
    };
}

void ECSIMenuViews_GetRect(usz level, SDL_FRect *retRect, usz *retWindow)
{
    SDL_assert(level < arrlenu(MENUVIEWS.menus));
    SDL_assert(retRect != nullptr && retWindow != nullptr);

    *retRect = MENUVIEWS.menus[level].rect;
    *retWindow = ECSIWindow_NumberOf(ECSIWindow_RootOf(MENUVIEWS.window));
}

bool ECSIMenuViews_ItemAt(f32 x, f32 y, usz *retLevel, usz *retIndex)
{
    SDL_assert(retLevel != nullptr && retIndex != nullptr);

    // a point in another OS window is on no menu
    if (ECSIWindow_GetEventWindow() != MENUVIEWS.window)
    {
        return false;
    }

    // submenus are drawn over their parents, so the deepest is checked first; a row scrolled out of its menu is on none
    for (usz level = arrlenu(MENUVIEWS.menus); level > 0; level--)
    {
        const ECSIMenuView *menu = &MENUVIEWS.menus[level - 1];
        SDL_FRect room = {menu->rect.x, menu->rect.y + ECSILook_Px(OPENECS_MENU_PADDING), menu->rect.w, ECSIMenuViews_GetRoom(menu)};

        for (usz i = 0; i < menu->count && ECSILayout_Contains(room, x, y); i++)
        {
            if (ECSILayout_Contains(ECSIMenuViews_GetItemRect(level - 1, i), x, y))
            {
                *retLevel = level - 1;
                *retIndex = i;
                return true;
            }
        }
    }

    return false;
}

bool ECSIMenuViews_Contains(f32 x, f32 y)
{
    bool contains = false;

    for (usz level = 0; ECSIWindow_GetEventWindow() == MENUVIEWS.window && level < arrlenu(MENUVIEWS.menus); level++)
    {
        contains = contains || ECSILayout_Contains(MENUVIEWS.menus[level].rect, x, y);
    }

    return contains;
}

void ECSIMenuViews_ForgetWindow(const ECSIOSWindow *osWindow)
{
    if (MENUVIEWS.window == osWindow)
    {
        ECSIOSWindow *main = ECSIWindow_GetMain();
        MENUVIEWS.window = main != osWindow ? main : nullptr;
    }
}
