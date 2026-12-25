#include "interface/Pointer.h"

#include "base/Timers.h"
#include "interface/Cards.h"
#include "interface/Look.h"
#include "interface/TitleBar.h"

#include "SDL3/SDL.h"
#include "stb/stbSDL3.h"

#pragma region Source Only

/// @brief Width of the mark between tabs where a dragged panel is inserted, in layout units.
#define OPENECS_TAB_GAP_WIDTH 3.0f

/// @brief How long a panel dropped outside its OS window waits for the pointer to enter another one, where the system does not tell where windows are.
#define OPENECS_DROP_WAIT SDL_MS_TO_NS(400)

static struct
{
    // where the pointer was at its last move or press
    struct
    {
        ECSIOSWindow *window; // the OS window of that event, or nullptr before the first
        f32 x;                // in layout units; while the pointer is locked, where it stays
        f32 y;
    } place;

    ECSIOSWindow *lockWindow; // the OS window that the pointer is locked to, or nullptr

    // the grip under the pointer
    struct
    {
        ECSIOSWindow *window;
        ECSINode *group; // the lone group whose grip it is, or nullptr
        f32 x;           // the pointer's x when the grip was last placed: a panel with controls shows its grip under it
    } grip;

    // the dividers under the pointer, or dragged, which are highlighted
    struct
    {
        ECSIOSWindow *window;
        ECSIDivider dividers[2]; // two where splits meet
        usz count;               // 0 while the pointer is over no divider
    } under;

    // the dragged dividers
    struct
    {
        ECSIDivider dividers[2];  // two where splits meet
        usz count;                // 0 while no divider is dragged
        ECSIDividerSnap snaps[2]; // what each lines up with, which is marked
        f32 offsetX;              // how far right of the middle of the one across a horizontal split the press was, so it does not jump
        f32 offsetY;              // how far below the middle of the one across a vertical split the press was
    } divide;

    // the dragged panel
    struct
    {
        ECSPanel panel; // pressed on its tab or grip, or nullptr; it is dragged once the pointer moves far enough
        bool group;     // its whole group is dragged, pressed on its tab row
        bool moved;     // the pointer moved far enough
        f32 startX;
        f32 startY;
        ECSIDrop drop;            // where it lands now
        ECSIOSWindow *dropWindow; // the OS window where it lands, or nullptr for a pop-out
        SDL_FRect dropRect;       // the highlight of the drop place
        bool outside;             // the pointer is outside every OS window whose place is known, as on Wayland outside the window it was dragged from
    } drag;

    // on Wayland, which does not tell where windows are, a panel released outside its OS window lands where the pointer enters next
    struct
    {
        ECSPanel panel;     // the released panel, or nullptr
        bool group;         // its whole group was dragged
        ECSIOSWindow *from; // the OS window it was dragged from
        ECSIDrop drop;      // where it lands if no other OS window takes it: a pop-out, or nowhere when it is alone in its OS window already
        u64 until;          // when it lands there
    } pending;

    f32 tabWheel; // the wheel's turn over a tab row that has not shown another tab yet, in steps
} POINTER = {0};

/// @brief A point, and the lone group whose grip it is on, for ECSIPointer_HitGrip.
typedef struct ECSIGripHit
{
    f32 x;
    f32 y;
    ECSINode *group;
} ECSIGripHit;

/// @brief Forgets the nodes that the module points to; Layout calls it after the trees change.
static void ECSIPointer_Forget(void)
{
    (void)ECSIPointer_CancelDrag();
    SDL_zero(POINTER.grip);
    SDL_zero(POINTER.under);
    SDL_zero(POINTER.divide);

    // a drop that waits on Wayland names a panel and nodes that may be gone, so it is dropped too, and the panel stays where it was
    SDL_zero(POINTER.pending);

    // the tabs drawn in the last frame name groups and places in them, so a press finds no tab until the next frame draws them again
    usz count = 0;
    ECSIOSWindow *const *windows = ECSIWindow_GetAll(&count);

    for (usz i = 0; i < count; i++)
    {
        arrsetlen(windows[i]->tabs, 0);
    }
}

#pragma region Dropping

/// @brief Checks whether a height of a group is on its tab row; a group with one panel has none.
static bool ECSIPointer_IsOnTabRow(const ECSINode *group, f32 y)
{
    return arrlenu(group->panels) >= 2 && y < group->y + ECSILayout_GetTabRowHeight();
}

/// @brief Finds the group whose tab row is at a point of an OS window.
static ECSINode *ECSIPointer_TabRowGroupAt(const ECSIOSWindow *osWindow, f32 x, f32 y)
{
    ECSINode *group = ECSILayout_GroupAt(ECSIWindow_RootOf(osWindow), x, y);
    return group != nullptr && ECSIPointer_IsOnTabRow(group, y) ? group : nullptr;
}

/// @brief Finds the gap between a group's tabs nearest to a point, from the tabs drawn in the OS window's last frame.
static ECSIDrop ECSIPointer_FindTabGap(const ECSIOSWindow *osWindow, ECSINode *group, f32 x, SDL_FRect *retRect)
{
    ECSIDrop drop = {.zone = ECSIZone_Tabs, .root = ECSIWindow_RootOf(osWindow), .group = group, .index = 0};
    f32 gapX = group->x;

    for (usz i = 0; i < arrlenu(osWindow->tabs); i++)
    {
        const ECSIDrawnTab *tab = &osWindow->tabs[i];

        if (tab->group != group)
        {
            continue;
        }

        if (x > tab->rect.x + tab->rect.w / 2.0f)
        {
            drop.index = tab->index + 1;
            gapX = tab->rect.x + tab->rect.w;
        }
        else if (tab->index == drop.index)
        {
            gapX = tab->rect.x;
        }
    }

    // a gap beside a tab that its row cuts shows at the row's edge
    f32 width = ECSILook_Px(OPENECS_TAB_GAP_WIDTH);
    f32 left = SDL_clamp(gapX - width / 2.0f, group->x, SDL_max(group->x, group->x + group->width - width));
    *retRect = (SDL_FRect){left, group->y, width, ECSILayout_GetTabRowHeight()};
    return drop;
}

/// @brief Gives the edge of the layout that a point is near enough to dock a panel along, or ECSIZone_None away from the edges.
static ECSIZone ECSIPointer_WindowEdgeAt(const ECSIRoot *root, f32 x, f32 y)
{
    f32 edge = ECSILook_Get()->dockEdge;

    if (x < edge)
    {
        return ECSIZone_WindowLeft;
    }

    if (x >= root->width - edge)
    {
        return ECSIZone_WindowRight;
    }

    if (y < root->top + edge)
    {
        return ECSIZone_WindowTop;
    }

    if (y >= root->top + root->height - edge)
    {
        return ECSIZone_WindowBottom;
    }

    return ECSIZone_None;
}

/// @brief Gives the quarter of the layout that a panel docked along an edge of it takes.
static SDL_FRect ECSIPointer_GetWindowEdgeRect(const ECSIRoot *root, ECSIZone edge)
{
    f32 top = root->top;
    f32 width = root->width;
    f32 height = root->height;

    switch (edge)
    {
    case ECSIZone_WindowLeft:
        return (SDL_FRect){0.0f, top, width / 4.0f, height};
    case ECSIZone_WindowRight:
        return (SDL_FRect){width * 0.75f, top, width / 4.0f, height};
    case ECSIZone_WindowTop:
        return (SDL_FRect){0.0f, top, width, height / 4.0f};
    default:
        return (SDL_FRect){0.0f, top + height * 0.75f, width, height / 4.0f};
    }
}

/// @brief Gives the edge band of a panel that a point is in: the nearest band wins, and ECSIZone_Center is outside every band.
/// Edge bands are a quarter of the panel deep at most, so the centre keeps at least half of it.
static ECSIZone ECSIPointer_PanelBandAt(ECSPanel panel, f32 x, f32 y)
{
    f32 depth = ECSILook_Get()->splitDepth;
    f32 bandX = SDL_min(panel->width / 4.0f, depth);
    f32 bandY = SDL_min(panel->height / 4.0f, depth);
    const f32 distances[] = {
        (x - panel->x) / bandX,
        (panel->x + panel->width - x) / bandX,
        (y - panel->y) / bandY,
        (panel->y + panel->height - y) / bandY,
    };

    // distances are relative to the band, so 1 is its inner edge
    ECSIZone zone = ECSIZone_Center;
    f32 nearest = 1.0f;

    for (usz i = 0; i < SDL_arraysize(distances); i++)
    {
        if (distances[i] < nearest)
        {
            nearest = distances[i];
            zone = (ECSIZone)(ECSIZone_Left + (i32)i);
        }
    }

    return zone;
}

/// @brief Gives the half of a panel that a panel dropped on its side takes, or the whole panel for its centre.
static SDL_FRect ECSIPointer_GetPanelZoneRect(ECSPanel panel, ECSIZone zone)
{
    f32 halfWidth = panel->width / 2.0f;
    f32 halfHeight = panel->height / 2.0f;

    switch (zone)
    {
    case ECSIZone_Left:
        return (SDL_FRect){panel->x, panel->y, halfWidth, panel->height};
    case ECSIZone_Right:
        return (SDL_FRect){panel->x + halfWidth, panel->y, halfWidth, panel->height};
    case ECSIZone_Top:
        return (SDL_FRect){panel->x, panel->y, panel->width, halfHeight};
    case ECSIZone_Bottom:
        return (SDL_FRect){panel->x, panel->y + halfHeight, panel->width, halfHeight};
    default:
        return (SDL_FRect){panel->x, panel->y, panel->width, panel->height};
    }
}

/// @brief Finds where a panel dragged to a point lands, the OS window it lands in, and the rectangle to highlight there. The checks follow DESIGN 6.7.
/// @param x Horizontal position in the event window, in layout units.
/// @param y Vertical position in the event window, in layout units.
static ECSIDrop ECSIPointer_FindDrop(f32 x, f32 y, ECSIOSWindow **retWindow, SDL_FRect *retRect)
{
    *retRect = (SDL_FRect){0};
    ECSIOSWindow *osWindow = ECSIWindow_FindAt(x, y, &x, &y);
    ECSIRoot *root = ECSIWindow_RootOf(osWindow);
    *retWindow = osWindow;

    // outside every OS window, the panel pops out into a new one
    if (osWindow == nullptr || root == nullptr)
    {
        *retWindow = nullptr;
        return (ECSIDrop){.zone = ECSIZone_PopOut};
    }

    // an empty window takes the panel whole; the layout fills the OS window below the title bar
    if (root->tree == nullptr)
    {
        *retRect = (SDL_FRect){0.0f, root->top, root->width, root->height};
        return (ECSIDrop){.zone = ECSIZone_Center, .root = root};
    }

    ECSIZone edge = ECSIPointer_WindowEdgeAt(root, x, y);

    if (edge != ECSIZone_None)
    {
        *retRect = ECSIPointer_GetWindowEdgeRect(root, edge);
        return (ECSIDrop){.zone = edge, .root = root};
    }

    ECSINode *group = ECSILayout_GroupAt(root, x, y);

    if (group == nullptr || arrlenu(group->panels) == 0)
    {
        return (ECSIDrop){0};
    }

    // a locked group accepts no dropped panels
    if (ECSIPointer_IsOnTabRow(group, y))
    {
        return group->locked ? (ECSIDrop){0} : ECSIPointer_FindTabGap(osWindow, group, x, retRect);
    }

    ECSPanel panel = group->panels[group->shown];
    ECSIZone zone = ECSIPointer_PanelBandAt(panel, x, y);

    // a locked group takes no panel into its tabs
    if (zone == ECSIZone_Center && group->locked)
    {
        return (ECSIDrop){0};
    }

    *retRect = ECSIPointer_GetPanelZoneRect(panel, zone);
    return (ECSIDrop){.zone = zone, .root = root, .group = group};
}

/// @brief Checks whether dropping the dragged panel, or its group, at a place would change the layout.
static bool ECSIPointer_DropChanges(const ECSIDrop *drop)
{
    ECSINode *source = ECSILayout_GroupOf(POINTER.drag.panel);
    ECSIRoot *sourceRoot = ECSILayout_RootOf(POINTER.drag.panel);

    if (source == nullptr || drop->zone == ECSIZone_None)
    {
        return false;
    }

    // a whole group moves when the group is dragged or holds only the dragged panel; a group that fills its window stays in it
    bool whole = POINTER.drag.group || arrlenu(source->panels) == 1;

    if (drop->zone == ECSIZone_PopOut)
    {
        return !whole || sourceRoot->tree != source;
    }

    if (drop->group == nullptr)
    {
        return !whole || drop->root->tree != source;
    }

    if (drop->group != source)
    {
        return true;
    }

    if (whole || drop->zone == ECSIZone_Center)
    {
        return false;
    }

    // a gap next to the panel's own tab leaves it where it is
    if (drop->zone == ECSIZone_Tabs)
    {
        usz index = ECSILayout_IndexOf(source, POINTER.drag.panel);
        return drop->index != index && drop->index != index + 1;
    }

    return true;
}

/// @brief Remembers a press on a panel's tab or grip, or on its group's tab row; the panel is dragged once the pointer moves far enough.
/// @param group The whole group is dragged.
static void ECSIPointer_ArmDrag(ECSPanel panel, bool group, f32 x, f32 y)
{
    (void)ECSIPointer_CancelDrag();
    POINTER.drag.panel = panel;
    POINTER.drag.group = group;
    POINTER.drag.startX = x;
    POINTER.drag.startY = y;
}

/// @brief Lands a released panel, or its group, at a place, which is copied, since the trees that change make the module forget it.
static void ECSIPointer_Land(ECSPanel panel, bool group, ECSIDrop drop)
{
    ECSILayout_Drop(panel, group, &drop);
}

/// @brief Finds where the dragged panel lands with the pointer at a point of the event window, and marks it. A drop that changes nothing is not marked.
static void ECSIPointer_FindDragDrop(f32 x, f32 y)
{
    ECSIDrop drop = ECSIPointer_FindDrop(x, y, &POINTER.drag.dropWindow, &POINTER.drag.dropRect);
    POINTER.drag.outside = drop.zone == ECSIZone_PopOut;
    POINTER.drag.drop = ECSIPointer_DropChanges(&drop) ? drop : (ECSIDrop){0};
    ECSILayout_RequestFrame();
}

#pragma endregion Dropping

#pragma region Dividers

/// @brief Starts dragging the dividers at a point of the event window, if there are any.
/// @return true if a divider is dragged now.
static bool ECSIPointer_PressDividers(f32 x, f32 y)
{
    SDL_zero(POINTER.divide);
    POINTER.divide.count = ECSILayout_DividersAt(ECSIWindow_RootOf(ECSIWindow_GetEventWindow()), x, y, POINTER.divide.dividers);

    for (usz i = 0; i < POINTER.divide.count; i++)
    {
        SDL_FRect gap = ECSILayout_DividerRect(POINTER.divide.dividers[i]);

        if (POINTER.divide.dividers[i].split->vertical)
        {
            POINTER.divide.offsetY = y - (gap.y + gap.h / 2.0f);
        }
        else
        {
            POINTER.divide.offsetX = x - (gap.x + gap.w / 2.0f);
        }
    }

    return POINTER.divide.count > 0;
}

/// @brief Drags the dragged dividers to the pointer, lining each up with a divider near it, so edges meet, or with equal sizes of its split, and
/// keeps what each lines up with, which is marked.
static void ECSIPointer_DragDividers(f32 x, f32 y)
{
    const ECSIRoot *root = ECSIWindow_RootOf(ECSIWindow_GetEventWindow());
    const ECSIDivider *dividers = POINTER.divide.dividers;
    usz count = POINTER.divide.count;
    f32 middleX = x - POINTER.divide.offsetX;
    f32 middleY = y - POINTER.divide.offsetY;

    for (usz i = 0; i < count; i++)
    {
        bool across = dividers[i].split->vertical;
        f32 snappedX = across ? middleX : ECSILayout_SnapDivider(root, dividers, count, false, middleX, &POINTER.divide.snaps[i]);
        f32 snappedY = across ? ECSILayout_SnapDivider(root, dividers, count, true, middleY, &POINTER.divide.snaps[i]) : middleY;
        ECSILayout_MoveDivider(dividers[i].split, dividers[i].index, snappedX, snappedY);
    }

    ECSILayout_RequestFrame();
}

/// @brief Shows the pointer's shape over the dividers and while something is dragged, highlights the dividers under the pointer, and drags the
/// dragged ones.
/// @return true if the dividers take the move, so no panel gets it.
static bool ECSIPointer_MoveOverDividers(f32 x, f32 y)
{
    ECSIOSWindow *osWindow = ECSIWindow_GetEventWindow();
    const ECSIRoot *root = ECSIWindow_RootOf(osWindow);

    // the pointer shows a divider can be dragged, four ways where splits meet, and while a panel is dragged
    ECSIDivider dividers[2] = {POINTER.divide.dividers[0], POINTER.divide.dividers[1]};
    usz count = POINTER.divide.count;

    if (count == 0 && POINTER.drag.panel == nullptr)
    {
        count = ECSILayout_DividersAt(root, x, y, dividers);
    }

    // elsewhere, the panel under the pointer chooses its shape (ECSPanel_SetCursor)
    ECSPanel panel = count == 0 && !POINTER.drag.moved ? ECSILayout_PanelAt(root, x, y) : nullptr;
    ECSIPanels_ShowCursor(count == 2           ? ECSCursor_Move
                          : count == 1         ? (dividers[0].split->vertical ? ECSCursor_ResizeY : ECSCursor_ResizeX)
                          : POINTER.drag.moved ? ECSCursor_Move
                          : panel != nullptr   ? panel->cursor
                                               : ECSCursor_Default);

    // the dividers under the pointer, or dragged, are highlighted
    if (count != POINTER.under.count || POINTER.under.window != osWindow || SDL_memcmp(dividers, POINTER.under.dividers, count * sizeof(ECSIDivider)) != 0)
    {
        SDL_memcpy(POINTER.under.dividers, dividers, sizeof(dividers));
        POINTER.under.count = count;
        POINTER.under.window = osWindow;
        ECSILayout_RequestFrame();
    }

    if (POINTER.divide.count > 0)
    {
        ECSIPointer_DragDividers(x, y);
    }

    // a divider takes the move, so the panel it reaches into does not get it
    return count > 0;
}

#pragma endregion Dividers

#pragma region Tabs and Grips

/// @brief Finds the tab at a point of an OS window, as its last frame drew it.
/// @return The tab, valid until the trees change or the next frame, or nullptr.
static const ECSIDrawnTab *ECSIPointer_FindTab(const ECSIOSWindow *osWindow, f32 x, f32 y)
{
    for (usz i = 0; osWindow != nullptr && i < arrlenu(osWindow->tabs); i++)
    {
        if (ECSILayout_Contains(osWindow->tabs[i].shown, x, y))
        {
            return &osWindow->tabs[i];
        }
    }

    return nullptr;
}

/// @brief Finds a lone group whose grip shows with the pointer at a point: near its top edge. userData is the ECSIGripHit.
static void ECSIPointer_HitGrip(ECSINode *group, void *userData)
{
    ECSIGripHit *hit = userData;

    if (arrlenu(group->panels) != 1 || !ECSILayout_Contains((SDL_FRect){group->x, group->y, group->width, ECSILook_Get()->gripZone}, hit->x, hit->y))
    {
        return;
    }

    // no grip over the panel's own controls, so a press there works the control (ECSPanel_SetControls)
    ECSPanel panel = group->panels[0];

    for (usz i = 0; i < arrlenu(panel->controls); i++)
    {
        ECSRect control = panel->controls[i];

        if (ECSILayout_Contains((SDL_FRect){panel->x + control.x, panel->y + control.y, control.width, control.height}, hit->x, hit->y))
        {
            return;
        }
    }

    hit->group = group;
}

/// @brief Checks whether a point of the event window is on the grip that shows there, as its last frame drew it.
static bool ECSIPointer_IsOnGrip(f32 x, f32 y)
{
    const ECSIOSWindow *osWindow = ECSIWindow_GetEventWindow();
    return POINTER.grip.group != nullptr && POINTER.grip.window == osWindow && ECSILayout_Contains(osWindow->grip, x, y);
}

/// @brief Shows the grip of the lone group whose top edge the pointer is near, and hides the one before.
static void ECSIPointer_ShowGrip(f32 x, f32 y)
{
    ECSIOSWindow *osWindow = ECSIWindow_GetEventWindow();
    ECSIGripHit hit = {x, y, nullptr};
    ECSILayout_ForEachGroup(ECSIWindow_RootOf(osWindow), ECSIPointer_HitGrip, &hit);

    // a panel with controls shows its grip under the pointer, so it follows the pointer along the edge
    bool follows = hit.group != nullptr && arrlenu(hit.group->panels[0]->controls) > 0 && x != POINTER.grip.x;

    if (hit.group != POINTER.grip.group || POINTER.grip.window != osWindow || follows)
    {
        POINTER.grip.x = x;
        POINTER.grip.group = hit.group;
        POINTER.grip.window = osWindow;
        ECSILayout_RequestFrame();
    }
}

/// @brief Handles a press on a tab: its close button closes its panel; else its panel shows and gets the focus, and can be dragged.
static void ECSIPointer_PressTab(const ECSIDrawnTab *tab, f32 x, f32 y)
{
    // the tabs of the last frame are not used after a call that may change the trees
    ECSPanel panel = tab->group->panels[tab->index];
    bool locked = tab->group->locked;

    if (ECSILayout_Contains(tab->close, x, y))
    {
        ECSLayout_Close(panel);
        return;
    }

    ECSLayout_Focus(panel);

    // a locked panel cannot be dragged, but its tab still shows it
    if (!locked)
    {
        ECSIPointer_ArmDrag(panel, false, x, y);
    }
}

/// @brief Handles a press on the empty part of a tab row, or on a lone group's grip: its shown panel gets the focus, and can be dragged unless its group is locked.
/// @param whole The whole group is dragged.
static void ECSIPointer_PressGroup(const ECSINode *group, bool whole, f32 x, f32 y)
{
    ECSPanel panel = group->panels[group->shown];
    bool locked = group->locked;
    ECSILayout_SetFocus(panel);

    if (!locked)
    {
        ECSIPointer_ArmDrag(panel, whole, x, y);
    }
}

/// @brief Notes what is under the pointer in the event window: a part of the title bar or a button of a card, and nothing while a panel is dragged.
static void ECSIPointer_Hover(ECSIOSWindow *osWindow, f32 x, f32 y)
{
    osWindow = POINTER.drag.panel == nullptr ? osWindow : nullptr;
    ECSITitleBar_Hover(osWindow, x, y);
    ECSICards_Hover(osWindow, x, y);
}

#pragma endregion Tabs and Grips

#pragma endregion Source Only

void ECSIPointer_Initialize(void)
{
    ECSILayout_SetForget(ECSIPointer_Forget);
}

void ECSIPointer_Terminate(void)
{
    ECSILayout_SetForget(nullptr);
    SDL_zero(POINTER);
}

void ECSIPointer_SetPlace(f32 x, f32 y)
{
    POINTER.place.window = ECSIWindow_GetEventWindow();
    POINTER.place.x = x;
    POINTER.place.y = y;
}

bool ECSIPointer_GetPlace(f32 *retX, f32 *retY)
{
    SDL_assert(retX != nullptr && retY != nullptr);

    *retX = POINTER.place.x;
    *retY = POINTER.place.y;
    return POINTER.place.window != nullptr;
}

SHUResult ECSIPointer_Lock(ECSPanel panel)
{
    SDL_assert(panel != nullptr);

    ECSIOSWindow *osWindow = ECSIWindow_FindByPanel(panel);

    // without a mouse, as in a test, which sends the pointer's events itself, the system may have no pointer to lock
    bool mouse = SDL_HasMouse();

    // SDL would lock it later, once the pointer comes over the window
    if (osWindow == nullptr || (mouse && (SDL_GetMouseFocus() != osWindow->window || SDL_GetKeyboardFocus() != osWindow->window)))
    {
        return SHUResult_Err;
    }

    if (!SDL_SetWindowRelativeMouseMode(osWindow->window, true) && mouse)
    {
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "The pointer cannot be locked: %s", SDL_GetError());
        return SHUResult_ErrInternal;
    }

    if (POINTER.place.window != osWindow)
    {
        POINTER.place.window = osWindow;
        POINTER.place.x = panel->x + panel->width / 2.0f;
        POINTER.place.y = panel->y + panel->height / 2.0f;
    }

    POINTER.lockWindow = osWindow;
    ECSIPointer_Leave();
    return SHUResult_Ok;
}

void ECSIPointer_Unlock(void)
{
    const ECSIOSWindow *osWindow = POINTER.lockWindow;

    if (osWindow == nullptr)
    {
        return;
    }

    POINTER.lockWindow = nullptr;

    // SDL shows the pointer where the moves would have taken it, so it is told where it stays. When the window lost the keyboard, SDL has shown it already
    if (SDL_GetWindowRelativeMouseMode(osWindow->window) && SDL_GetKeyboardFocus() == osWindow->window)
    {
        SDL_WarpMouseInWindow(osWindow->window, POINTER.place.x, POINTER.place.y);
    }

    (void)SDL_SetWindowRelativeMouseMode(osWindow->window, false);

    // it shows again with the shape of the panel under it, before its next move
    ECSPanel panel = ECSILayout_PanelAt(ECSIWindow_RootOf(osWindow), POINTER.place.x, POINTER.place.y);
    ECSIPanels_ShowCursor(panel != nullptr ? panel->cursor : ECSCursor_Default);
}

bool ECSIPointer_IsLocked(ECSPanel panel)
{
    SDL_assert(panel != nullptr);

    return POINTER.lockWindow != nullptr && POINTER.lockWindow == ECSIWindow_FindByPanel(panel);
}

bool ECSIPointer_Press(f32 x, f32 y)
{
    const ECSIOSWindow *osWindow = ECSIWindow_GetEventWindow();
    bool used = false;

    if (ECSITitleBar_Press(x, y, &used))
    {
        return used;
    }

    if (ECSIPointer_PressDividers(x, y))
    {
        return true;
    }

    const ECSIDrawnTab *tab = ECSIPointer_FindTab(osWindow, x, y);

    if (tab != nullptr)
    {
        ECSIPointer_PressTab(tab, x, y);
        return true;
    }

    // the empty part of a tab row drags the whole group
    const ECSINode *group = ECSIPointer_TabRowGroupAt(osWindow, x, y);

    if (group != nullptr)
    {
        ECSIPointer_PressGroup(group, true, x, y);
        return true;
    }

    // a press on a grip only focuses and drags its panel: a right click opens its menu
    if (ECSIPointer_IsOnGrip(x, y))
    {
        ECSIPointer_PressGroup(POINTER.grip.group, false, x, y);
        return true;
    }

    return false;
}

bool ECSIPointer_Move(f32 x, f32 y)
{
    ECSIOSWindow *eventWindow = ECSIWindow_GetEventWindow();
    ECSIPointer_Hover(eventWindow, x, y);

    // a panel released outside its OS window lands where the pointer enters another one
    if (POINTER.pending.panel != nullptr && eventWindow != POINTER.pending.from)
    {
        SDL_FRect rect = {0};
        ECSIOSWindow *osWindow = nullptr;
        ECSIPointer_Land(POINTER.pending.panel, POINTER.pending.group, ECSIPointer_FindDrop(x, y, &osWindow, &rect));
        SDL_zero(POINTER.pending);
        return true;
    }

    // a press on a tab or grip becomes a drag once the pointer moves far enough
    if (POINTER.drag.panel != nullptr && SDL_fabsf(x - POINTER.drag.startX) + SDL_fabsf(y - POINTER.drag.startY) >= ECSILook_Get()->dragThreshold)
    {
        POINTER.drag.moved = true;
    }

    if (ECSIPointer_MoveOverDividers(x, y))
    {
        return true;
    }

    if (POINTER.drag.panel != nullptr)
    {
        if (POINTER.drag.moved)
        {
            ECSIPointer_FindDragDrop(x, y);
        }

        return true;
    }

    // the grip is the core's, so the panel below it does not get the move
    ECSIPointer_ShowGrip(x, y);
    return ECSIPointer_IsOnGrip(x, y);
}

void ECSIPointer_Release(void)
{
    // on Wayland, a panel released outside the OS window it was dragged from waits briefly for the pointer to enter another one
    if (POINTER.drag.moved && POINTER.drag.outside && ECSIWindow_OnWayland())
    {
        POINTER.pending.panel = POINTER.drag.panel;
        POINTER.pending.group = POINTER.drag.group;
        POINTER.pending.from = ECSIWindow_GetEventWindow();
        POINTER.pending.drop = POINTER.drag.drop;
        POINTER.pending.until = SDL_GetTicksNS() + OPENECS_DROP_WAIT;
    }
    else if (POINTER.drag.moved)
    {
        ECSIPointer_Land(POINTER.drag.panel, POINTER.drag.group, POINTER.drag.drop);
    }

    (void)ECSIPointer_CancelDrag();
    SDL_zero(POINTER.divide);
    ECSIPanels_ShowCursor(ECSCursor_Default);
}

void ECSIPointer_Leave(void)
{
    ECSIPointer_Hover(nullptr, 0.0f, 0.0f);

    // what is dragged stays marked, also outside the window
    if (!ECSIPointer_IsDragging() && (POINTER.grip.group != nullptr || POINTER.under.count > 0))
    {
        SDL_zero(POINTER.grip);
        SDL_zero(POINTER.under);
        ECSILayout_RequestFrame();
    }
}

ECSPanel ECSIPointer_TabAt(f32 x, f32 y)
{
    const ECSIDrawnTab *tab = ECSIPointer_FindTab(ECSIWindow_GetEventWindow(), x, y);

    if (tab != nullptr)
    {
        return tab->group->panels[tab->index];
    }

    return ECSIPointer_IsOnGrip(x, y) ? POINTER.grip.group->panels[0] : nullptr;
}

ECSPanel ECSIPointer_TabRowAt(f32 x, f32 y)
{
    const ECSINode *group = ECSIPointer_TabRowGroupAt(ECSIWindow_GetEventWindow(), x, y);
    return group == nullptr ? nullptr : group->panels[group->shown];
}

bool ECSIPointer_WheelTabs(f32 x, f32 y, f32 steps)
{
    ECSINode *group = ECSIPointer_TabRowGroupAt(ECSIWindow_GetEventWindow(), x, y);

    if (group == nullptr)
    {
        POINTER.tabWheel = 0.0f;
        return false;
    }

    // a touchpad turns the wheel by parts of a step, which add up to one
    POINTER.tabWheel += steps;
    i64 step = POINTER.tabWheel >= 1.0f ? 1 : POINTER.tabWheel <= -1.0f ? -1
                                                                        : 0;

    if (step == 0)
    {
        return true;
    }

    POINTER.tabWheel = 0.0f;
    i64 next = SDL_clamp((i64)group->shown + step, 0, (i64)arrlenu(group->panels) - 1);

    if ((usz)next == group->shown)
    {
        return true;
    }

    // the focus goes with the shown panel when the group has it
    if (ECSILayout_GetFocus() == group->panels[group->shown])
    {
        ECSLayout_Focus(group->panels[next]);
    }
    else
    {
        group->shown = (usz)next;
        ECSILayout_RequestFrame();
    }

    return true;
}

bool ECSIPointer_IsDragging(void)
{
    return POINTER.drag.panel != nullptr || POINTER.divide.count > 0;
}

bool ECSIPointer_CancelDrag(void)
{
    bool moved = POINTER.drag.moved;
    SDL_zero(POINTER.drag);

    if (moved)
    {
        ECSILayout_RequestFrame();
    }

    return moved;
}

i32 ECSIPointer_GetDropWait(void)
{
    return POINTER.pending.panel != nullptr ? ECSITimers_GetWaitUntil(POINTER.pending.until) : -1;
}

void ECSIPointer_LandWaiting(void)
{
    if (ECSIPointer_GetDropWait() == 0)
    {
        ECSIPointer_Land(POINTER.pending.panel, POINTER.pending.group, POINTER.pending.drop);
        SDL_zero(POINTER.pending);
    }
}

void ECSIPointer_GetMarks(const ECSIOSWindow *osWindow, ECSIPointerMarks *retMarks)
{
    SDL_assert(osWindow != nullptr && retMarks != nullptr);

    *retMarks = (ECSIPointerMarks){0};

    if (POINTER.grip.window == osWindow)
    {
        retMarks->grip = POINTER.grip.group;
        retMarks->gripX = POINTER.grip.x;
    }

    if (POINTER.under.window == osWindow)
    {
        retMarks->dividerCount = POINTER.under.count;
        SDL_memcpy(retMarks->dividers, POINTER.under.dividers, sizeof(retMarks->dividers));
        SDL_memcpy(retMarks->snaps, POINTER.divide.snaps, sizeof(retMarks->snaps));
    }

    retMarks->drops = POINTER.drag.moved && POINTER.drag.drop.zone != ECSIZone_None && POINTER.drag.dropWindow == osWindow;
    retMarks->drop = POINTER.drag.dropRect;
}

void ECSIPointer_ForgetWindow(const ECSIOSWindow *osWindow)
{
    if (POINTER.lockWindow == osWindow)
    {
        ECSIPointer_Unlock();
    }

    if (POINTER.place.window == osWindow)
    {
        SDL_zero(POINTER.place);
    }

    if (POINTER.grip.window == osWindow)
    {
        SDL_zero(POINTER.grip);
    }

    if (POINTER.under.window == osWindow)
    {
        SDL_zero(POINTER.under);
    }

    POINTER.drag.dropWindow = POINTER.drag.dropWindow == osWindow ? nullptr : POINTER.drag.dropWindow;
    POINTER.pending.from = POINTER.pending.from == osWindow ? nullptr : POINTER.pending.from;
}
