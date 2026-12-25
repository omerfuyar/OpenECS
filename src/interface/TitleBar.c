#include "interface/TitleBar.h"

#include "base/Timers.h"
#include "interface/Keys.h"
#include "interface/Look.h"

#include "SDL3/SDL.h"
#include "stb/stbSDL3.h"

#pragma region Source Only

/// @brief Width of a window button, relative to the title bar's height.
#define OPENECS_WINDOW_BUTTON_WIDTH 1.5f

/// @brief How far a part's highlight is from the bar's top and bottom, in layout units.
#define OPENECS_TITLE_ITEM_INSET 3.0f

/// @brief Room left before the window buttons, so a window with many parts in its title bar can still be dragged, in layout units.
#define OPENECS_TITLE_DRAG_ROOM 48.0f

/// @brief How long the pointer stays on a part of the title bar before its tooltip shows.
#define OPENECS_TOOLTIP_DELAY SDL_MS_TO_NS(500)

/// @brief How fast a hint that does not fit slides, in layout units a second.
#define OPENECS_HINT_SPEED 30.0f

/// @brief How long a sliding hint rests at each end.
#define OPENECS_HINT_REST SDL_MS_TO_NS(1500)

/// @brief How far from an OS window's edge the pointer resizes it, in layout units.
#define OPENECS_RESIZE_EDGE 6.0f

static struct
{
    ECSITitleItem *items; // stb_ds array of the title bar's menus and buttons, with texts it owns
    char *hint;           // what the preset tells a new user, or nullptr
    char *shownHint;      // the hint with the keys of the functions that it names, as the title bar shows it
    u64 hintSince;        // when the hint of the focused OS window began to slide, or 0 while no hint slides
    bool hintHeld;        // the hint never slides, as in a test

    // the part under the pointer, with its tooltip
    struct
    {
        ECSIOSWindow *window; // the OS window, or nullptr when the pointer is on no part
        usz part;             // its place in the window's titleItems
        u64 since;            // when the pointer came to it
        bool due;             // the pointer stayed long enough for its tooltip
        bool hidden;          // a press hides the tooltip until the pointer goes to another part
    } hover;
} TITLEBAR = {0};

/// @brief Frees the texts of the title bar's menus and buttons, and empties their list.
static void ECSITitleBar_FreeItems(void)
{
    for (usz i = 0; i < arrlenu(TITLEBAR.items); i++)
    {
        SDL_free((char *)TITLEBAR.items[i].label);
        SDL_free((char *)TITLEBAR.items[i].keys);
    }

    arrsetlen(TITLEBAR.items, 0);
}

/// @brief Checks whether two items look alike.
static bool ECSITitleBar_IsSame(const ECSITitleItem *first, const ECSITitleItem *second)
{
    bool sameKeys = (first->keys == nullptr) == (second->keys == nullptr) && (first->keys == nullptr || SDL_strcmp(first->keys, second->keys) == 0);
    return sameKeys && first->type == second->type && first->on == second->on && first->enabled == second->enabled && first->right == second->right && first->field == second->field &&
           first->width == second->width && SDL_strcmp(first->label, second->label) == 0;
}

/// @brief Gives the edge or corner of an OS window that a point resizes the window by, or SDL_HITTEST_NORMAL away from the edges.
static SDL_HitTestResult ECSITitleBar_HitEdge(f32 x, f32 y, f32 width, f32 height)
{
    f32 edge = ECSILook_Px(OPENECS_RESIZE_EDGE);
    bool left = x < edge;
    bool right = x >= width - edge;
    bool top = y < edge;
    bool bottom = y >= height - edge;

    if (top || bottom)
    {
        return left    ? (top ? SDL_HITTEST_RESIZE_TOPLEFT : SDL_HITTEST_RESIZE_BOTTOMLEFT)
               : right ? (top ? SDL_HITTEST_RESIZE_TOPRIGHT : SDL_HITTEST_RESIZE_BOTTOMRIGHT)
                       : (top ? SDL_HITTEST_RESIZE_TOP : SDL_HITTEST_RESIZE_BOTTOM);
    }

    return left ? SDL_HITTEST_RESIZE_LEFT : right ? SDL_HITTEST_RESIZE_RIGHT
                                                  : SDL_HITTEST_NORMAL;
}

/// @brief Finds the part of an OS window's title bar at a horizontal position, as its last frame drew it. The tool's name is a label, so it is none.
/// @return The part's place in osWindow->titleItems, or -1.
static i64 ECSITitleBar_FindPart(const ECSIOSWindow *osWindow, f32 x)
{
    for (usz i = 0; i < arrlenu(osWindow->titleItems); i++)
    {
        const ECSIDrawnTitleItem *part = &osWindow->titleItems[i];

        if (part->type != ECSITitleItemType_Name && x >= part->rect.x && x < part->rect.x + part->rect.w)
        {
            return (i64)i;
        }
    }

    return -1;
}

/// @brief Checks whether a height of an OS window is on the title bar that OpenECS draws.
static bool ECSITitleBar_IsOnBar(const ECSIOSWindow *osWindow, f32 y)
{
    return osWindow != nullptr && osWindow->framed && y >= 0.0f && y < ECSILook_Get()->titleBarHeight;
}

/// @brief Tells SDL which part of an OS window moves or resizes it, when OpenECS draws its title bar: the edges resize it, and the title bar moves it, the tool's name too, apart from the parts that are clicked.
static SDL_HitTestResult SDLCALL ECSITitleBar_HitTest(SDL_Window *window, const SDL_Point *point, void *data)
{
    const ECSIOSWindow *osWindow = data;
    int width = 0;
    int height = 0;
    SDL_GetWindowSize(window, &width, &height);
    f32 x = (f32)point->x;
    f32 y = (f32)point->y;

    // a maximized or fullscreen window has no edges to resize it by
    bool resizable = (SDL_GetWindowFlags(window) & (SDL_WINDOW_MAXIMIZED | SDL_WINDOW_FULLSCREEN)) == 0;
    SDL_HitTestResult edge = resizable ? ECSITitleBar_HitEdge(x, y, (f32)width, (f32)height) : SDL_HITTEST_NORMAL;

    if (edge != SDL_HITTEST_NORMAL)
    {
        return edge;
    }

    return ECSITitleBar_IsOnBar(osWindow, y) && ECSITitleBar_FindPart(osWindow, x) < 0 ? SDL_HITTEST_DRAGGABLE : SDL_HITTEST_NORMAL;
}

/// @brief Gives the width of an item's part, in pixels: its label with padding on both sides, and a field's keys after a gap, or the width that its entry gives, when that is wider.
static f32 ECSITitleBar_WidthOf(const ECSITitleItem *item)
{
    f32 padding = ECSILook_Px(OPENECS_TITLE_ITEM_PADDING);
    f32 width = ECSILook_TextWidth(item->label) + 2.0f * padding + (item->keys != nullptr ? 2.0f * padding + ECSILook_TextWidth(item->keys) : 0.0f);
    return SDL_max(width, ECSILook_Px(item->width));
}

/// @brief Puts the part of an item in an OS window's title bar, from a horizontal position on.
/// @param index The item's place in the items, or 0 for the tool's name.
static void ECSITitleBar_Put(ECSIOSWindow *osWindow, const ECSITitleItem *item, usz index, f32 x, f32 width)
{
    f32 inset = ECSILook_Px(OPENECS_TITLE_ITEM_INSET);
    ECSIDrawnTitleItem part = {
        .type = item->type,
        .index = index,
        .label = item->label,
        .on = item->on,
        .enabled = item->enabled,
        .rect = {x, inset, width, ECSILook_Get()->titleBarHeight - 2.0f * inset},
        .right = item->right,
        .field = item->field,
        .keys = item->keys,
    };
    arrput(osWindow->titleItems, part);
}

/// @brief Places the menus and the buttons at the left, after the tool's name, as many as end before a limit; parts of another type stand apart.
/// @param x Where the name ends.
/// @return Where the last of them ends.
static f32 ECSITitleBar_PlaceLeft(ECSIOSWindow *osWindow, f32 x, f32 limit)
{
    for (usz i = 0; i < arrlenu(TITLEBAR.items); i++)
    {
        const ECSITitleItem *item = &TITLEBAR.items[i];

        if (item->type == ECSITitleItemType_Workspace || item->right)
        {
            continue;
        }

        f32 gap = arrlast(osWindow->titleItems).type != item->type ? ECSILook_Px(OPENECS_TITLE_ITEM_PADDING) : 0.0f;
        f32 width = ECSITitleBar_WidthOf(item);

        if (x + gap + width > limit)
        {
            break;
        }

        ECSITitleBar_Put(osWindow, item, i, x + gap, width);
        x += gap + width;
    }

    return x;
}

/// @brief Places the buttons at the right, up to an end, as many as start after a limit, from the last.
static void ECSITitleBar_PlaceRight(ECSIOSWindow *osWindow, f32 limit, f32 end)
{
    f32 inset = ECSILook_Px(OPENECS_TITLE_ITEM_INSET);
    f32 x = end;
    usz first = arrlenu(TITLEBAR.items);

    for (usz i = arrlenu(TITLEBAR.items); i > 0; i--)
    {
        const ECSITitleItem *item = &TITLEBAR.items[i - 1];

        if (item->type != ECSITitleItemType_Button || !item->right)
        {
            continue;
        }

        f32 width = ECSITitleBar_WidthOf(item) + inset;

        if (x - width < limit)
        {
            break;
        }

        x -= width;
        first = i - 1;
    }

    for (usz i = first; i < arrlenu(TITLEBAR.items); i++)
    {
        const ECSITitleItem *item = &TITLEBAR.items[i];

        if (item->type == ECSITitleItemType_Button && item->right)
        {
            f32 width = ECSITitleBar_WidthOf(item);
            ECSITitleBar_Put(osWindow, item, i, x, width);
            x += width + inset;
        }
    }
}

/// @brief Places the window buttons at the bar's right end, over its whole height, where a press finds them.
static void ECSITitleBar_PlaceWindowButtons(ECSIOSWindow *osWindow, f32 width)
{
    bool maximized = (SDL_GetWindowFlags(osWindow->window) & SDL_WINDOW_MAXIMIZED) != 0;
    const char *const labels[ECSIWindowButton_Count] = {"minimize", maximized ? "restore" : "maximize", "close"};

    for (usz i = 0; i < ECSIWindowButton_Count; i++)
    {
        SDL_FRect rect = {osWindow->width - (f32)(ECSIWindowButton_Count - i) * width, 0.0f, width, ECSILook_Get()->titleBarHeight};
        arrput(osWindow->titleItems, ((ECSIDrawnTitleItem){.type = ECSITitleItemType_Window, .index = i, .label = labels[i], .enabled = true, .rect = rect}));
    }
}

#pragma endregion Source Only

void ECSITitleBar_Terminate(void)
{
    ECSITitleBar_FreeItems();
    arrfree(TITLEBAR.items);
    SDL_free(TITLEBAR.hint);
    SDL_free(TITLEBAR.shownHint);
    SDL_zero(TITLEBAR);
}

void ECSITitleBar_Apply(ECSIOSWindow *osWindow)
{
    SDL_assert(osWindow != nullptr);

    bool framed = ECSILook_Get()->titleBar;

    if (framed == osWindow->framed)
    {
        return;
    }

    osWindow->framed = framed;
    SDL_SetWindowBordered(osWindow->window, !framed);
    SDL_SetWindowHitTest(osWindow->window, framed ? ECSITitleBar_HitTest : nullptr, osWindow);
}

f32 ECSITitleBar_GetHeight(void)
{
    return ECSILook_Get()->titleBar ? ECSILook_Get()->titleBarHeight : 0.0f;
}

void ECSITitleBar_SetHint(const char *hint)
{
    SDL_free(TITLEBAR.hint);
    TITLEBAR.hint = hint == nullptr || hint[0] == '\0' ? nullptr : SDL_strdup(hint);
}

void ECSITitleBar_UpdateHint(ECSPanel focus)
{
    char *shown = TITLEBAR.hint != nullptr ? ECSIKeys_FillText(TITLEBAR.hint, focus) : nullptr;

    if (SDL_strcmp(shown != nullptr ? shown : "", TITLEBAR.shownHint != nullptr ? TITLEBAR.shownHint : "") == 0)
    {
        SDL_free(shown);
        return;
    }

    SDL_free(TITLEBAR.shownHint);
    TITLEBAR.shownHint = shown;
    ECSILayout_RequestFrame();
}

void ECSITitleBar_HoldHint(void)
{
    TITLEBAR.hintHeld = true;
}

const char *ECSITitleBar_GetHint(void)
{
    return TITLEBAR.shownHint;
}

f32 ECSITitleBar_SlideHint(ECSIOSWindow *osWindow, f32 overflow)
{
    SDL_assert(osWindow != nullptr);

    osWindow->hintSlides = overflow > 0.0f && !TITLEBAR.hintHeld && (SDL_GetWindowFlags(osWindow->window) & SDL_WINDOW_INPUT_FOCUS) != 0;

    if (!osWindow->hintSlides)
    {
        return 0.0f;
    }

    u64 now = SDL_GetTicksNS();
    TITLEBAR.hintSince = TITLEBAR.hintSince == 0 ? now : TITLEBAR.hintSince;
    f64 slide = (f64)overflow / (f64)ECSILook_Px(OPENECS_HINT_SPEED) * 1e9;
    f64 rest = (f64)OPENECS_HINT_REST;
    f64 time = SDL_fmod((f64)(now - TITLEBAR.hintSince), 2.0 * (rest + slide));
    f64 part = time < rest ? 0.0 : time < rest + slide     ? (time - rest) / slide
                               : time < 2.0 * rest + slide ? 1.0
                                                           : 1.0 - (time - 2.0 * rest - slide) / slide;
    return (f32)part * overflow;
}

bool ECSITitleBar_IsHintSliding(void)
{
    usz count = 0;
    ECSIOSWindow *const *windows = ECSIWindow_GetAll(&count);
    bool sliding = false;

    for (usz i = 0; i < count; i++)
    {
        sliding = sliding || windows[i]->hintSlides;
    }

    // the next hint that slides starts at its start
    TITLEBAR.hintSince = sliding ? TITLEBAR.hintSince : 0;
    return sliding;
}

void ECSITitleBar_SetItems(const ECSITitleItem *items, usz count)
{
    SDL_assert(items != nullptr || count == 0);

    bool same = count == arrlenu(TITLEBAR.items);

    for (usz i = 0; same && i < count; i++)
    {
        same = ECSITitleBar_IsSame(&TITLEBAR.items[i], &items[i]);
    }

    if (same)
    {
        return;
    }

    ECSITitleBar_FreeItems();

    for (usz i = 0; i < count; i++)
    {
        ECSITitleItem item = items[i];
        item.label = SDL_strdup(item.label);
        item.keys = item.keys != nullptr ? SDL_strdup(item.keys) : nullptr;

        if (item.label != nullptr)
        {
            arrput(TITLEBAR.items, item);
        }
    }

    ECSILayout_RequestFrame();
}

void ECSITitleBar_Place(ECSIOSWindow *osWindow)
{
    SDL_assert(osWindow != nullptr);

    arrsetlen(osWindow->titleItems, 0);
    f32 inset = ECSILook_Px(OPENECS_TITLE_ITEM_INSET);
    f32 room = ECSILook_Px(OPENECS_TITLE_DRAG_ROOM);
    f32 buttonWidth = ECSILook_Get()->titleBarHeight * OPENECS_WINDOW_BUTTON_WIDTH;
    f32 end = osWindow->width - (f32)ECSIWindowButton_Count * buttonWidth;

    // the tool's name always shows
    ECSITitleItem name = {.label = ECSIWindow_GetTitle(), .type = ECSITitleItemType_Name, .enabled = true};
    f32 nameWidth = ECSITitleBar_WidthOf(&name);
    ECSITitleBar_Put(osWindow, &name, 0, inset, nameWidth);
    f32 left = inset + nameWidth;

    // the workspaces' menu is placed before what the menus and the buttons take, but drawn after them
    i64 workspace = -1;

    for (usz i = 0; i < arrlenu(TITLEBAR.items); i++)
    {
        f32 width = ECSITitleBar_WidthOf(&TITLEBAR.items[i]);

        if (TITLEBAR.items[i].type == ECSITitleItemType_Workspace && end - width - inset >= left + room)
        {
            workspace = (i64)i;
            end -= width + inset;
        }
    }

    left = ECSITitleBar_PlaceLeft(osWindow, left, end - room);
    ECSITitleBar_PlaceRight(osWindow, left + room, end);

    if (workspace >= 0)
    {
        const ECSITitleItem *item = &TITLEBAR.items[workspace];
        ECSITitleBar_Put(osWindow, item, (usz)workspace, end, ECSITitleBar_WidthOf(item));
    }

    ECSITitleBar_PlaceWindowButtons(osWindow, buttonWidth);
}

const ECSIDrawnTitleItem *ECSITitleBar_GetDrawn(const ECSIOSWindow *osWindow, usz *retCount)
{
    SDL_assert(retCount != nullptr);

    *retCount = osWindow != nullptr && osWindow->framed ? arrlenu(osWindow->titleItems) : 0;
    return *retCount > 0 ? osWindow->titleItems : nullptr;
}

bool ECSITitleBar_ItemAt(f32 x, f32 y, ECSIDrawnTitleItem *retItem)
{
    SDL_assert(retItem != nullptr);

    const ECSIOSWindow *osWindow = ECSIWindow_GetEventWindow();
    i64 part = ECSITitleBar_IsOnBar(osWindow, y) ? ECSITitleBar_FindPart(osWindow, x) : -1;

    // the window buttons are the window's
    if (part < 0 || osWindow->titleItems[part].type == ECSITitleItemType_Window)
    {
        return false;
    }

    *retItem = osWindow->titleItems[part];
    return true;
}

bool ECSITitleBar_Contains(f32 x, f32 y)
{
    const ECSIOSWindow *osWindow = ECSIWindow_GetEventWindow();

    if (!ECSITitleBar_IsOnBar(osWindow, y))
    {
        return false;
    }

    i64 part = ECSITitleBar_FindPart(osWindow, x);
    return part < 0 || osWindow->titleItems[part].type != ECSITitleItemType_Window;
}

bool ECSITitleBar_Press(f32 x, f32 y, bool *retUsed)
{
    SDL_assert(retUsed != nullptr);

    const ECSIOSWindow *osWindow = ECSIWindow_GetEventWindow();

    if (!ECSITitleBar_IsOnBar(osWindow, y))
    {
        return false;
    }

    TITLEBAR.hover.hidden = true;
    ECSILayout_RequestFrame();
    i64 part = ECSITitleBar_FindPart(osWindow, x);
    *retUsed = part < 0 || osWindow->titleItems[part].type == ECSITitleItemType_Window;

    if (part < 0 || !*retUsed)
    {
        return true;
    }

    SDL_Window *window = osWindow->window;

    switch ((ECSIWindowButton)osWindow->titleItems[part].index)
    {
    case ECSIWindowButton_Minimize:
        SDL_MinimizeWindow(window);
        break;
    case ECSIWindowButton_Maximize:
        (void)((SDL_GetWindowFlags(window) & SDL_WINDOW_MAXIMIZED) != 0 ? SDL_RestoreWindow(window) : SDL_MaximizeWindow(window));
        break;
    default:
    {
        SDL_Event close = {.window = {.type = SDL_EVENT_WINDOW_CLOSE_REQUESTED, .windowID = SDL_GetWindowID(window), .timestamp = SDL_GetTicksNS()}};
        SDL_PushEvent(&close);
        break;
    }
    }

    return true;
}

void ECSITitleBar_Hover(ECSIOSWindow *osWindow, f32 x, f32 y)
{
    i64 part = ECSITitleBar_IsOnBar(osWindow, y) ? ECSITitleBar_FindPart(osWindow, x) : -1;
    osWindow = part >= 0 ? osWindow : nullptr;

    if (osWindow != TITLEBAR.hover.window || (osWindow != nullptr && (usz)part != TITLEBAR.hover.part))
    {
        SDL_zero(TITLEBAR.hover);
        TITLEBAR.hover.window = osWindow;
        TITLEBAR.hover.part = part >= 0 ? (usz)part : 0;
        TITLEBAR.hover.since = SDL_GetTicksNS();
        ECSILayout_RequestFrame();
    }
}

bool ECSITitleBar_IsUnder(const ECSIOSWindow *osWindow, usz index)
{
    return TITLEBAR.hover.window != nullptr && TITLEBAR.hover.window == osWindow && TITLEBAR.hover.part == index;
}

i32 ECSITitleBar_GetWait(void)
{
    const ECSIOSWindow *osWindow = TITLEBAR.hover.window;
    bool has = osWindow != nullptr && TITLEBAR.hover.part < arrlenu(osWindow->titleItems) && osWindow->titleItems[TITLEBAR.hover.part].type != ECSITitleItemType_Window;

    if (!has || TITLEBAR.hover.due)
    {
        return -1;
    }

    i32 wait = ECSITimers_GetWaitUntil(TITLEBAR.hover.since + OPENECS_TOOLTIP_DELAY);

    if (wait == 0)
    {
        TITLEBAR.hover.due = true;
        ECSILayout_RequestFrame();
        return -1;
    }

    return wait;
}

bool ECSITitleBar_GetDueTooltip(ECSIDrawnTitleItem *retItem)
{
    SDL_assert(retItem != nullptr);

    const ECSIOSWindow *osWindow = TITLEBAR.hover.window;

    if (osWindow == nullptr || !TITLEBAR.hover.due || TITLEBAR.hover.hidden || TITLEBAR.hover.part >= arrlenu(osWindow->titleItems))
    {
        return false;
    }

    *retItem = osWindow->titleItems[TITLEBAR.hover.part];
    return true;
}

bool ECSITitleBar_GetTooltipPlace(ECSPanel *retPanel, f32 *retX, f32 *retY, f32 *retHeight)
{
    SDL_assert(retPanel != nullptr && retX != nullptr && retY != nullptr && retHeight != nullptr);

    ECSIDrawnTitleItem item = {0};
    ECSPanel panel = ECSITitleBar_GetDueTooltip(&item) ? ECSIWindow_ShownPanelOf(TITLEBAR.hover.window) : nullptr;

    if (panel == nullptr)
    {
        return false;
    }

    *retPanel = panel;
    *retX = item.rect.x - panel->x;
    *retY = item.rect.y - panel->y;
    *retHeight = item.rect.h + ECSILook_Px(2.0f);
    return true;
}

void ECSITitleBar_ForgetWindow(const ECSIOSWindow *osWindow)
{
    if (TITLEBAR.hover.window == osWindow)
    {
        SDL_zero(TITLEBAR.hover);
    }
}
