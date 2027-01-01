#include "interface/Input.h"

#include "base/Keyboard.h"
#include "base/Log.h"
#include "interface/Keys.h"
#include "interface/Layout.h"
#include "interface/MenuViews.h"
#include "interface/Menus.h"
#include "interface/Panels.h"
#include "interface/Pointer.h"
#include "interface/PopupViews.h"
#include "interface/Popups.h"
#include "interface/TitleBar.h"
#include "interface/Window.h"
#include "runtime/Events.h"
#include "runtime/Services.h"
#include "runtime/Settings.h"

#include "SDL3/SDL.h"
#include "stb/stbSDL3.h"

#pragma region Source Only

/// @brief Choices of the setting ecs.focus; its value comes from the core's settings file.
static const char *const OPENECS_FOCUS_CHOICES[] = {"click", "hover", nullptr};

static struct
{
    bool prefixActive;
    bool hoverFocus; // the pointer gives a panel the focus as it moves over it, from ecs.focus
    // a panel or popup is kept with its id, as a new one may get a freed one's address
    ECSPanel pointerPanel; // panel that got the press; it gets pointer events until the last held button is released
    u32 pointerPanelID;
    u32 pointerButtons;    // SDL's mask of the buttons whose press the panel got and that are still held
    ECSPopup pointerPopup; // popup that got the press; it gets pointer events until the last held button is released
    u32 pointerPopupID;
    u32 popupButtons;   // SDL's mask of the buttons whose press the popup got and that are still held
    ECSPanel lockPanel; // the panel that the pointer is locked to, which gets all of its events, or nullptr (DESIGN 4.6)
    u32 lockPanelID;
    char *dragType;         // type of the data a panel or a popup drags, or nullptr
    ECSValue *dragValue;    // the dragged data
    u32 dragButtons;        // SDL's mask of the buttons that were held as the drag started and still are; the data drops with the last of them
    ECSPanel dragOverPanel; // the panel that accepts the dragged data and got DragOver last, until it gets DragLeave
    u32 dragOverPanelID;
    bool externalDrag;   // another application is dragging files or text over the window
    char **droppedFiles; // stb_ds array of the files another application drops, until the drop completes
    char *droppedText;   // the text another application drops, until the drop completes, or nullptr
    bool swallowText;    // the last key press ran a binding or the core's keys, so the text it types is dropped
    bool textOn;         // text input is on, for the panel below
    ECSPanel textPanel;
    u32 textPanelID;
    SDL_WindowID textWindow; // the OS window text input is on in, which may be closed by now
    SDL_Rect textArea;       // where the input method shows its window, in the OS window
    ECSPopup textPopup;      // the menu that text input is on for, instead of the panel, or nullptr
    u32 textPopupID;
    // an input method, such as fcitx5, may repeat a held key itself: it sends a release and a press with the first press's time, again and again
    SDL_Keycode releasedKey;          // the key of the last release
    u64 releasedAt;                   // the time of the last release
    SDL_Keycode inputMethodRepeatKey; // the key that the input method repeats now, or SDLK_UNKNOWN
    SDL_Keycode usedKey;              // the key whose last press was the core prefix, the key after it, or one that a panel asked for, or SDLK_UNKNOWN: its repeats do nothing
    struct
    {
        SDL_Keycode key;
        char *value;
    } *keyNames; // stb_ds hash map: the names of the keys that events gave, kept until exit, since SDL's own are temporary
} INPUT = {0};

/// @brief Gives a key's name, as Lua's events give it, such as "Return", in a copy kept until exit; "" if memory runs out.
static const char *ECSIInput_GetKeyName(SDL_Keycode key)
{
    char *name = hmget(INPUT.keyNames, key);

    if (name == nullptr)
    {
        name = SDL_strdup(SDL_GetKeyName(key));

        if (name == nullptr)
        {
            return "";
        }

        hmput(INPUT.keyNames, key, name);
    }

    return name;
}

/// @brief Converts SDL's modifier bits to ECSModifier bits.
static u32 ECSIInput_ConvertModifiers(SDL_Keymod modifiers)
{
    u32 result = ECSModifier_None;

    if (modifiers & SDL_KMOD_SHIFT)
    {
        result |= ECSModifier_Shift;
    }

    if (modifiers & SDL_KMOD_CTRL)
    {
        result |= ECSModifier_Ctrl;
    }

    if (modifiers & SDL_KMOD_ALT)
    {
        result |= ECSModifier_Alt;
    }

    if (modifiers & SDL_KMOD_GUI)
    {
        result |= ECSModifier_Super;
    }

    if (modifiers & SDL_KMOD_MODE)
    {
        result |= ECSModifier_AltGr;
    }

    return result;
}

/// @brief Makes the event of a press or a release of a mouse button, at a position in a panel's or a popup's surface.
/// @param type PointerDown or PointerUp.
static ECSPanelEvent ECSIInput_MakeButtonEvent(ECSPanelEventType type, const SDL_MouseButtonEvent *button, f32 x, f32 y)
{
    return (ECSPanelEvent){
        .type = type,
        .modifiers = ECSIInput_ConvertModifiers(SDL_GetModState()),
        .pointer = {.x = x, .y = y, .button = button->button, .clicks = button->clicks},
    };
}

/// @brief Makes the event of a move of the pointer to a position in a panel's or a popup's surface.
/// @param moved How far it moved since its last move.
static ECSPanelEvent ECSIInput_MakeMoveEvent(f32 x, f32 y, SDL_FPoint moved)
{
    return (ECSPanelEvent){
        .type = ECSPanelEventType_PointerMove,
        .modifiers = ECSIInput_ConvertModifiers(SDL_GetModState()),
        .pointer = {.x = x, .y = y, .moveX = moved.x, .moveY = moved.y},
    };
}

/// @brief Sends a press or a release of a mouse button to a panel, at a position in its OS window.
static void ECSIInput_SendButton(ECSPanel panel, ECSPanelEventType type, const SDL_MouseButtonEvent *button, f32 x, f32 y)
{
    ECSPanelEvent event = ECSIInput_MakeButtonEvent(type, button, x - panel->x, y - panel->y);
    ECSIPanel_PostEvent(panel, &event);
}

/// @brief Sends a move of the pointer to a panel, at a position in its OS window.
static void ECSIInput_SendMove(ECSPanel panel, f32 x, f32 y, SDL_FPoint moved)
{
    ECSPanelEvent event = ECSIInput_MakeMoveEvent(x - panel->x, y - panel->y, moved);
    ECSIPanel_PostEvent(panel, &event);
}

/// @brief Ends the pointer's lock, if it is locked: the pointer shows again where it was, and the panel hears it, unless its code failed or is gone (DESIGN 4.6).
static void ECSIInput_EndLock(void)
{
    ECSPanel panel = INPUT.lockPanel;

    if (panel == nullptr)
    {
        return;
    }

    INPUT.lockPanel = nullptr;
    ECSIPointer_Unlock();

    if (ECSILayout_HasPanel(panel) && panel->id == INPUT.lockPanelID && panel->pointerLock)
    {
        panel->pointerLock = false;
        ECSPanelEvent event = {.type = ECSPanelEventType_PointerUnlocked, .modifiers = ECSIInput_ConvertModifiers(SDL_GetModState())};
        ECSIPanel_PostEvent(panel, &event);
    }
}

/// @brief Checks whether one of the core's menus or a plugin's is open, which needs the pointer and the keys.
static bool ECSIInput_HasMenu(void)
{
    return ECSIMenus_IsOpen() || ECSIPopups_GetMenu() != nullptr;
}

/// @brief Gets the panel that the pointer is locked to, or nullptr. The lock ends here once the panel has no more right to it: it lost the focus, as it does when it is hidden or
/// closed, its code failed or is gone, a menu opened, or its OS window no longer has the lock, as when a message dialog took it or the panel moved to another OS window.
static ECSPanel ECSIInput_GetLockedPanel(void)
{
    ECSPanel panel = INPUT.lockPanel;

    if (panel != nullptr && (ECSILayout_GetFocus() != panel || panel->id != INPUT.lockPanelID || !panel->pointerLock || !ECSIPointer_IsLocked(panel) || ECSIInput_HasMenu()))
    {
        ECSIInput_EndLock();
    }

    return INPUT.lockPanel;
}

/// @brief Gets the direction of the wheel: -1 when the system flips it, so the amounts can be turned back, else 1.
static f32 ECSIInput_GetWheelDirection(const SDL_MouseWheelEvent *wheel)
{
    return wheel->direction == SDL_MOUSEWHEEL_FLIPPED ? -1.0f : 1.0f;
}

/// @brief Makes a wheel event at a position in a panel's or a popup's surface. Positive amounts are away from the user and to the right. A wheel that turns
/// only up and down, with Shift held, scrolls across: towards the user is to the right (7.2).
static ECSPanelEvent ECSIInput_MakeWheelEvent(const SDL_MouseWheelEvent *wheel, f32 x, f32 y)
{
    f32 direction = ECSIInput_GetWheelDirection(wheel);
    SDL_Keymod keys = SDL_GetModState();
    f32 scrollX = wheel->x * direction;
    f32 scrollY = wheel->y * direction;

    if ((keys & SDL_KMOD_SHIFT) != 0 && scrollX == 0.0f)
    {
        scrollX = -scrollY;
        scrollY = 0.0f;
    }

    return (ECSPanelEvent){
        .type = ECSPanelEventType_Wheel,
        .modifiers = ECSIInput_ConvertModifiers(keys),
        .wheel = {.x = x, .y = y, .scrollX = scrollX, .scrollY = scrollY},
    };
}

/// @brief Makes a key event of a type: KeyDown or KeyUp.
static ECSPanelEvent ECSIInput_MakeKeyEvent(ECSPanelEventType type, const SDL_KeyboardEvent *key)
{
    return (ECSPanelEvent){
        .type = type,
        .modifiers = ECSIInput_ConvertModifiers(key->mod),
        .key = {.name = ECSIInput_GetKeyName(key->key), .place = SDL_GetScancodeName(key->scancode)},
    };
}

/// @brief Checks whether a key is a modifier itself, such as Ctrl or AltGr.
static bool ECSIInput_IsModifierKey(SDL_Keycode key)
{
    return (key >= SDLK_LCTRL && key <= SDLK_RGUI) || key == SDLK_MODE;
}

/// @brief Gets the panel that got the pointer press, unless code closed it since.
static ECSPanel ECSIInput_PointerPanel(void)
{
    if (INPUT.pointerPanel != nullptr && (!ECSILayout_HasPanel(INPUT.pointerPanel) || INPUT.pointerPanel->id != INPUT.pointerPanelID))
    {
        INPUT.pointerPanel = nullptr;
    }

    return INPUT.pointerPanel;
}

/// @brief Gets the popup that got the pointer press, unless it has closed since. A popup in the open list lives, so its id can be read.
static ECSPopup ECSIInput_PointerPopup(void)
{
    usz count = 0;
    ECSPopup *popups = ECSIPopups_GetOpen(&count);
    bool open = false;

    for (usz i = 0; i < count; i++)
    {
        open = open || (popups[i] == INPUT.pointerPopup && popups[i]->id == INPUT.pointerPopupID);
    }

    INPUT.pointerPopup = open ? INPUT.pointerPopup : nullptr;
    return INPUT.pointerPopup;
}

/// @brief Gives the popup under a point of a window, and the point in its units, or nullptr when no popup is open there.
static ECSPopup ECSIInput_PopupAt(f32 windowX, f32 windowY, f32 *retX, f32 *retY)
{
    usz count = 0;
    ECSIPopups_GetOpen(&count);
    return count == 0 ? nullptr : ECSIPopupViews_PopupAt(windowX, windowY, retX, retY);
}

/// @brief Gives a press to the popup that holds the pointer, as a panel gets the press of another button (DESIGN 7.2), or else to the popup under the
/// pointer. A press outside every popup, while a menu is open, closes them.
/// @return true if a popup got the press, or a menu was open, so the press goes nowhere else.
static bool ECSIInput_PressPopups(const SDL_MouseButtonEvent *button)
{
    f32 x = 0.0f;
    f32 y = 0.0f;
    ECSPopup popup = ECSIInput_PointerPopup();

    if (popup != nullptr)
    {
        ECSIPopupViews_ToPopup(popup, button->x, button->y, &x, &y);
    }
    else
    {
        popup = ECSIInput_PopupAt(button->x, button->y, &x, &y);
        INPUT.popupButtons = 0;
    }

    if (popup != nullptr)
    {
        INPUT.pointerPopup = popup;
        INPUT.pointerPopupID = popup->id;
        INPUT.popupButtons |= SDL_BUTTON_MASK(button->button);
        ECSPanelEvent event = ECSIInput_MakeButtonEvent(ECSPanelEventType_PointerDown, button, x, y);
        ECSIPopup_PostEvent(popup, &event);
        return true;
    }

    // a press beside a tooltip goes on, as the tooltip takes none
    if (ECSIPopups_GetMenu() == nullptr)
    {
        return false;
    }

    ECSIPopups_CloseAll();
    return true;
}

/// @brief Gives a move of the pointer to the popup that got the press, also outside it, or else to the popup under the pointer.
/// @return true if a popup got the move.
static bool ECSIInput_MovePopupPointer(const SDL_MouseMotionEvent *motion)
{
    f32 x = 0.0f;
    f32 y = 0.0f;
    ECSPopup popup = ECSIInput_PointerPopup();

    if (popup != nullptr)
    {
        ECSIPopupViews_ToPopup(popup, motion->x, motion->y, &x, &y);
    }
    else
    {
        popup = ECSIInput_PopupAt(motion->x, motion->y, &x, &y);
    }

    if (popup != nullptr)
    {
        ECSPanelEvent event = ECSIInput_MakeMoveEvent(x, y, (SDL_FPoint){motion->xrel, motion->yrel});
        ECSIPopup_PostEvent(popup, &event);
    }

    return popup != nullptr;
}

/// @brief Gives a release of a button to the popup that got its press. The popup keeps the pointer until the last button it got is released.
/// @return true if a popup got the release.
static bool ECSIInput_ReleasePopupPointer(const SDL_MouseButtonEvent *button)
{
    ECSPopup popup = ECSIInput_PointerPopup();

    if (popup == nullptr || (INPUT.popupButtons & SDL_BUTTON_MASK(button->button)) == 0)
    {
        return false;
    }

    INPUT.popupButtons &= ~SDL_BUTTON_MASK(button->button);
    INPUT.pointerPopup = INPUT.popupButtons == 0 ? nullptr : popup;

    f32 x = 0.0f;
    f32 y = 0.0f;
    ECSIPopupViews_ToPopup(popup, button->x, button->y, &x, &y);
    ECSPanelEvent event = ECSIInput_MakeButtonEvent(ECSPanelEventType_PointerUp, button, x, y);
    ECSIPopup_PostEvent(popup, &event);
    return true;
}

/// @brief Gives a turn of the mouse wheel to the popup under the pointer.
/// @return true if a popup got the turn.
static bool ECSIInput_TurnPopupWheel(const SDL_MouseWheelEvent *wheel)
{
    f32 x = 0.0f;
    f32 y = 0.0f;
    ECSPopup popup = ECSIInput_PopupAt(wheel->mouse_x, wheel->mouse_y, &x, &y);

    if (popup != nullptr)
    {
        ECSPanelEvent event = ECSIInput_MakeWheelEvent(wheel, x, y);
        ECSIPopup_PostEvent(popup, &event);
    }

    return popup != nullptr;
}

/// @brief While a menu is open, gives a key to the newest menu; Escape closes it.
/// @return true if a menu got the key.
static bool ECSIInput_SendMenuKey(const SDL_KeyboardEvent *key)
{
    ECSPopup menu = ECSIPopups_GetMenu();

    if (menu != nullptr && key->type == SDL_EVENT_KEY_DOWN && key->key == SDLK_ESCAPE)
    {
        ECSPopup_Close(&menu);
    }
    else if (menu != nullptr)
    {
        ECSPanelEvent event = ECSIInput_MakeKeyEvent(key->type == SDL_EVENT_KEY_DOWN ? ECSPanelEventType_KeyDown : ECSPanelEventType_KeyUp, key);
        ECSIPopup_PostEvent(menu, &event);
    }

    // a key that goes to a menu types no text, but one without Ctrl, Alt or Super types text into a menu that accepts it; there, as in a
    // panel, a key's release ends what it swallowed, so text that comes after it, such as an input method's, is typed
    bool accepts = menu != nullptr && menu->textInput;
    bool typing = accepts && (ECSIInput_ConvertModifiers(key->mod) & (ECSModifier_Ctrl | ECSModifier_Alt | ECSModifier_Super)) == 0;
    INPUT.swallowText = accepts && key->type == SDL_EVENT_KEY_UP ? false : typing ? false
                                                                                  : INPUT.swallowText || menu != nullptr;
    return menu != nullptr;
}

static void ECSIInput_MoveDataDrag(f32 x, f32 y, SDL_FPoint moved);
static void ECSIInput_EndDataDrag(void);
static void ECSIInput_ReleaseData(f32 x, f32 y, u8 button);

/// @brief Handles an event while a popup drags data: a move moves the data, a release may drop it and goes to the popup, and Escape cancels it.
/// @return true if the event was used.
static bool ECSIInput_DragFromPopup(const SDL_Event *event)
{
    switch (event->type)
    {
    case SDL_EVENT_MOUSE_MOTION:
    {
        f32 x = event->motion.x;
        f32 y = event->motion.y;
        ECSIPopupViews_EventToWindow(&x, &y);
        ECSIPointer_SetPlace(x, y);
        ECSIInput_MoveDataDrag(x, y, (SDL_FPoint){event->motion.xrel, event->motion.yrel});
        return true;
    }

    case SDL_EVENT_MOUSE_BUTTON_UP:
    {
        f32 x = event->button.x;
        f32 y = event->button.y;
        ECSIPopupViews_EventToWindow(&x, &y);
        ECSIInput_ReleaseData(x, y, event->button.button);
        return ECSIInput_ReleasePopupPointer(&event->button);
    }

    case SDL_EVENT_KEY_DOWN:
        if (event->key.key == SDLK_ESCAPE)
        {
            ECSIInput_EndDataDrag();
        }

        return true;

    case SDL_EVENT_MOUSE_BUTTON_DOWN:
    case SDL_EVENT_MOUSE_WHEEL:
    case SDL_EVENT_KEY_UP:
        return true;

    default:
        return false;
    }
}

/// @brief Closes the popup whose own window the system takes away, as a Wayland compositor may when another window gets the focus. Data that is dragged from it,
/// or from one that closes with it, is dropped nowhere, as the release may never come.
/// @return true if the event's window is a popup's.
static bool ECSIInput_DismissPopup(void)
{
    ECSPopup popup = ECSIPopupViews_GetEventPopup();

    if (popup == nullptr)
    {
        return false;
    }

    bool dragged = INPUT.dragType != nullptr && ECSIInput_PointerPopup() != nullptr;
    ECSPopup_Close(&popup);

    if (dragged && ECSIInput_PointerPopup() == nullptr)
    {
        ECSIInput_EndDataDrag();
    }

    return true;
}

/// @brief Handles a pointer or key event for the popups: one under the pointer, or the one that got the press, gets it. A press outside every popup, while a menu
/// is open, closes them and does nothing else.
/// @return true if the popups used the event.
static bool ECSIInput_HandlePopups(const SDL_Event *event)
{
    if (event->type == SDL_EVENT_WINDOW_CLOSE_REQUESTED)
    {
        return ECSIInput_DismissPopup();
    }

    // data that a popup drags moves over the panels, lands at the release, which the popup still gets, and Escape cancels it (4.6)
    if (INPUT.dragType != nullptr && ECSIInput_PointerPopup() != nullptr)
    {
        return ECSIInput_DragFromPopup(event);
    }

    switch (event->type)
    {
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
        return ECSIInput_PressPopups(&event->button);

    case SDL_EVENT_MOUSE_MOTION:
        return ECSIInput_MovePopupPointer(&event->motion);

    case SDL_EVENT_MOUSE_BUTTON_UP:
        return ECSIInput_ReleasePopupPointer(&event->button);

    case SDL_EVENT_MOUSE_WHEEL:
        return ECSIInput_TurnPopupWheel(&event->wheel);

    case SDL_EVENT_KEY_DOWN:
    case SDL_EVENT_KEY_UP:
        return ECSIInput_SendMenuKey(&event->key);

    default:
        return false;
    }
}

/// @brief Sends DragLeave to the panel that got DragOver last, unless it has closed since.
static void ECSIInput_LeaveDragOver(void)
{
    if (INPUT.dragOverPanel != nullptr && ECSILayout_HasPanel(INPUT.dragOverPanel) && INPUT.dragOverPanel->id == INPUT.dragOverPanelID)
    {
        ECSPanelEvent event = {.type = ECSPanelEventType_DragLeave, .modifiers = ECSIInput_ConvertModifiers(SDL_GetModState())};
        ECSIPanel_PostEvent(INPUT.dragOverPanel, &event);
    }

    INPUT.dragOverPanel = nullptr;
}

/// @brief Moves dragged data to a position of the event window: the panel under the pointer gets the move unless it started the drag, and gets
/// DragOver if it accepts the type, even if it started the drag, so it marks where the data lands; the panel the data left gets DragLeave. The
/// focus stays.
/// @param moved How far the pointer moved.
static void ECSIInput_MoveDataDrag(f32 x, f32 y, SDL_FPoint moved)
{
    ECSPanel over = ECSIWindow_PanelAt(x, y, &x, &y);
    ECSIPanels_SetPointer(over);

    if (over != nullptr && over != ECSIInput_PointerPanel())
    {
        ECSIInput_SendMove(over, x, y, moved);
    }

    over = over != nullptr && ECSIPanel_Accepts(over, INPUT.dragType) ? over : nullptr;

    if (over != INPUT.dragOverPanel)
    {
        ECSIInput_LeaveDragOver();
    }

    if (over != nullptr)
    {
        INPUT.dragOverPanel = over;
        INPUT.dragOverPanelID = over->id;
        ECSIPanel_PostDrop(over, ECSPanelEventType_DragOver, x - over->x, y - over->y, INPUT.dragType, INPUT.dragValue, ECSIInput_ConvertModifiers(SDL_GetModState()));
    }
}

/// @brief Moves an external drop from another application over the window so accepting panels can mark where it would land.
static void ECSIInput_MoveExternalDrag(f32 x, f32 y)
{
    ECSPanel over = ECSIWindow_PanelAt(x, y, &x, &y);
    const char *type = nullptr;

    if (over != nullptr)
    {
        if (ECSIPanel_Accepts(over, "file-list"))
        {
            type = "file-list";
        }
        else if (ECSIPanel_Accepts(over, "text"))
        {
            type = "text";
        }
    }

    if (type == nullptr)
    {
        over = nullptr;
    }

    if (over != INPUT.dragOverPanel)
    {
        ECSIInput_LeaveDragOver();
    }

    if (over == nullptr)
    {
        return;
    }

    ECSValue *value = nullptr;

    if (ECSValue_Create(&value) != SHUResult_Ok)
    {
        return;
    }

    SHUResult result = SDL_strcmp(type, "file-list") == 0 ? (ECSValue_SetTable(value), SHUResult_Ok) : ECSValue_SetString(value, "");

    if (!result)
    {
        INPUT.dragOverPanel = over;
        INPUT.dragOverPanelID = over->id;
        ECSIPanel_PostDrop(over, ECSPanelEventType_DragOver, x - over->x, y - over->y, type, value, ECSIInput_ConvertModifiers(SDL_GetModState()));
    }

    ECSValue_Destroy(&value);
}

/// @brief Ends dragging data, with or without dropping it.
static void ECSIInput_EndDataDrag(void)
{
    ECSIInput_LeaveDragOver();
    SDL_free(INPUT.dragType);
    ECSValue_Destroy(&INPUT.dragValue);
    INPUT.dragType = nullptr;
}

/// @brief Drops data on the panel at a position of the event window, or of another OS window under it, if the panel accepts its type.
static void ECSIInput_Drop(f32 x, f32 y, const char *type, const ECSValue *value)
{
    ECSPanel panel = ECSIWindow_PanelAt(x, y, &x, &y);

    if (panel != nullptr && ECSIPanel_Accepts(panel, type))
    {
        ECSIPanel_PostDrop(panel, ECSPanelEventType_Drop, x - panel->x, y - panel->y, type, value, ECSIInput_ConvertModifiers(SDL_GetModState()));
    }
    else
    {
        SDL_LogDebug(SDL_LOG_CATEGORY_APPLICATION, "No panel takes the dropped data of type '%s'.", type);
    }
}

/// @brief Lets go of dragged data with one of the buttons that hold it: the data lands on the panel under the pointer, after its DragLeave, with the last of them.
static void ECSIInput_ReleaseData(f32 x, f32 y, u8 button)
{
    INPUT.dragButtons &= ~SDL_BUTTON_MASK(button);

    if (INPUT.dragType != nullptr && INPUT.dragButtons == 0)
    {
        ECSIInput_LeaveDragOver();
        ECSIInput_Drop(x, y, INPUT.dragType, INPUT.dragValue);
        ECSIInput_EndDataDrag();
    }
}

/// @brief Forgets what another application dropped.
static void ECSIInput_ForgetDropped(void)
{
    for (usz i = 0; i < arrlenu(INPUT.droppedFiles); i++)
    {
        SDL_free(INPUT.droppedFiles[i]);
    }

    arrfree(INPUT.droppedFiles);
    SDL_free(INPUT.droppedText);
    INPUT.droppedText = nullptr;
}

/// @brief Delivers what another application dropped: its files as a file-list, and its text as text.
static void ECSIInput_CompleteDrop(f32 x, f32 y)
{
    ECSValue *value = nullptr;

    if (arrlenu(INPUT.droppedFiles) > 0 && ECSValue_Create(&value) == SHUResult_Ok)
    {
        SHUResult result = SHUResult_Ok;
        ECSValue_SetTable(value);

        for (usz i = 0; !result && i < arrlenu(INPUT.droppedFiles); i++)
        {
            ECSValue *item = nullptr;
            result = ECSValue_AddListItem(value, &item);
            result = result ? result : ECSValue_SetString(item, INPUT.droppedFiles[i]);
        }

        if (!result)
        {
            ECSIInput_Drop(x, y, "file-list", value);
        }

        ECSValue_Destroy(&value);
    }

    if (INPUT.droppedText != nullptr && ECSValue_Create(&value) == SHUResult_Ok)
    {
        if (ECSValue_SetString(value, INPUT.droppedText) == SHUResult_Ok)
        {
            ECSIInput_Drop(x, y, "text", value);
        }

        ECSValue_Destroy(&value);
    }

    ECSIInput_ForgetDropped();
}

/// @brief Orders two keys after the prefix by the order of their functions among the core's, then by their key texts. userData is the keys.
static int SDLCALL ECSIInput_CompareKeys(void *userData, const void *first, const void *second)
{
    const ECSIKeyBinding *keys = userData;
    const ECSIKeyBinding *firstBinding = &keys[*(const usz *)first];
    const ECSIKeyBinding *secondBinding = &keys[*(const usz *)second];
    usz orderA = ECSIMenus_GetOrder(firstBinding->function);
    usz orderB = ECSIMenus_GetOrder(secondBinding->function);
    return orderA != orderB ? (orderA < orderB ? -1 : 1) : SDL_strcmp(firstBinding->text, secondBinding->text);
}

/// @brief Sets a list to the keys after the prefix with what they do now, and why when they cannot now, in the order of the core's functions, whatever
/// order the settings files give them in.
static SHUResult ECSIInput_ListPrefixKeys(ECSValue *list, ECSPanel focus)
{
    const ECSIKeyBinding *keys = ECSIKeys_GetPrefixKeys();
    usz *order = nullptr;
    arrsetlen(order, arrlenu(keys));

    for (usz i = 0; i < arrlenu(order); i++)
    {
        order[i] = i;
    }

    SDL_qsort_r(order, arrlenu(order), sizeof(usz), ECSIInput_CompareKeys, (void *)keys);
    ECSValue_SetTable(list);
    SHUResult result = SHUResult_Ok;

    for (usz position = 0; !result && position < arrlenu(order); position++)
    {
        const ECSIKeyBinding *binding = &keys[order[position]];
        const char *why = ECSIMenus_WhyNot(binding->function, focus);
        ECSValue *item = nullptr;
        ECSValue *field = nullptr;

        result = ECSValue_AddListItem(list, &item);
        result = result ? result : ECSValue_SetTableField(item, "key", &field);
        result = result ? result : ECSValue_SetString(field, binding->text);
        result = result ? result : ECSValue_SetTableField(item, "function", &field);
        result = result ? result : ECSValue_SetString(field, binding->function);
        result = result ? result : ECSValue_SetTableField(item, "text", &field);
        result = result ? result : ECSValue_SetString(field, ECSIMenus_LabelOf(binding->function, focus));

        if (!result && why != nullptr)
        {
            result = ECSValue_SetTableField(item, "why", &field);
            result = result ? result : ECSValue_SetString(field, why);
        }
    }

    arrfree(order);
    return result;
}

/// @brief Emits ecs.prefix (DESIGN 7.5): while the core waits for the key after the prefix, the focused panel and the keys with what they do now, for a plugin
/// to list them; then that it waits no more, with the focused panel, the key and why if that key ran nothing.
/// @param key The text of the key after the prefix that ran nothing, or nullptr.
/// @param why Why it ran nothing; read only with a key.
static void ECSIInput_EmitPrefix(bool waiting, const char *key, const char *why)
{
    ECSValue *value = nullptr;
    ECSValue *field = nullptr;

    if (ECSValue_Create(&value) != SHUResult_Ok)
    {
        return;
    }

    ECSValue_SetTable(value);
    ECSPanel focus = ECSILayout_GetFocus();
    SHUResult result = ECSValue_SetTableField(value, "waiting", &field);

    if (!result)
    {
        ECSValue_SetBool(field, waiting);
    }

    if (!result && (waiting || key != nullptr) && focus != nullptr)
    {
        result = ECSValue_SetTableField(value, "panel", &field);
        ECSValue_SetInteger(field, ECSPanel_GetID(focus));
    }

    if (!result && waiting)
    {
        result = ECSValue_SetTableField(value, "keys", &field);
        result = result ? result : ECSIInput_ListPrefixKeys(field, focus);
    }

    if (!result && key != nullptr)
    {
        result = ECSValue_SetTableField(value, "key", &field);
        result = result ? result : ECSValue_SetString(field, key);
        result = result ? result : ECSValue_SetTableField(value, "why", &field);
        result = result ? result : ECSValue_SetString(field, why);
    }

    if (!result)
    {
        ECSIEvents_EmitCore("ecs.prefix", value);
    }

    ECSValue_Destroy(&value);
}

/// @brief Ends waiting for the key after the prefix.
/// @param key The text of the key that came and runs nothing, or nullptr.
/// @param why Why it runs nothing; read only with a key.
static void ECSIInput_EndPrefix(const char *key, const char *why)
{
    INPUT.prefixActive = false;
    ECSIInput_EmitPrefix(false, key, why);
}

/// @brief Starts waiting for the key after the prefix, closing open menus and giving a locked pointer back first (DESIGN 4.6, 6.8, 7.4).
static void ECSIInput_StartPrefix(void)
{
    ECSIInput_EndLock();
    ECSIMenus_CloseAll();
    ECSIPopups_CloseMenus();
    INPUT.prefixActive = true;
    ECSIInput_EmitPrefix(true, nullptr, nullptr);
}

/// @brief Runs the function of the key pressed after the core prefix. Escape cancels. A key without a function, or whose function cannot run now, ends the prefix and
/// runs nothing, and ecs.prefix says why (DESIGN 7.5).
static void ECSIInput_RunPrefixKey(SDL_Keycode key, u32 modifiers)
{
    const ECSIKeyBinding *keys = ECSIKeys_GetPrefixKeys();
    ECSPanel focus = ECSILayout_GetFocus();

    for (usz i = 0; key != SDLK_ESCAPE && i < arrlenu(keys); i++)
    {
        if (keys[i].key == key && keys[i].modifiers == modifiers)
        {
            const char *why = ECSIMenus_WhyNot(keys[i].function, focus);
            ECSIInput_EndPrefix(why != nullptr ? keys[i].text : nullptr, why);

            if (why == nullptr)
            {
                ECSIServices_CallBound(keys[i].function, focus);
            }

            return;
        }
    }

    char text[128] = "";

    if (key != SDLK_ESCAPE)
    {
        ECSIKeyboard_Write(&(ECSIKey){.code = key, .modifiers = modifiers}, cs(text, sizeof(text)));
    }

    ECSIInput_EndPrefix(key != SDLK_ESCAPE ? text : nullptr, "No function has that key.");
}

/// @brief Asks the user whether a pop-out window closes although it holds locked groups, whose panels the user cannot close one by one (DESIGN 6.4).
/// @param panels The panels of the window, those of a group together.
/// @return true if no group is locked, or if the user answers that they close; false when the question cannot show.
static bool ECSIInput_ConfirmLocked(const ECSPanel *panels, usz count)
{
    const ECSINode *last = nullptr;
    char *groups = nullptr; // the titles of each locked group's panels, one group a line
    usz locked = 0;

    for (usz i = 0; i < count; i++)
    {
        const ECSINode *group = ECSILayout_GroupOf(panels[i]);

        if (!group->locked)
        {
            continue;
        }

        char *next = nullptr;
        SDL_asprintf(&next, "%s%s%s", groups == nullptr ? "" : groups, group == last ? ", " : locked == 0 ? ""
                                                                                                          : "\n- ",
                     panels[i]->title);
        SDL_free(groups);
        groups = next;
        locked += group == last ? 0 : 1;
        last = group;
    }

    if (locked == 0)
    {
        return true;
    }

    const char *const buttons[] = {"Unlock and close", "Cancel"};
    char *message = nullptr;
    SDL_asprintf(&message, locked == 1 ? "It holds a locked group: %s." : "It holds locked groups:\n- %s", groups == nullptr ? "" : groups);
    SDL_free(groups);

    usz answer = 1;
    bool answered = ECSDialog_ShowMessage("Close this window?", message == nullptr ? "It holds a locked group." : message, buttons, SDL_arraysize(buttons), &answer) == SHUResult_Ok;
    SDL_free(message);
    return answered && answer == 0;
}

/// @brief Handles the close button of an OS window. A pop-out window closes its panels, after asking about locked groups and unsaved work; Cancel keeps it. Closing the main window quits.
/// @return false if the program quits.
static bool ECSIInput_CloseWindow(SDL_WindowID windowID)
{
    const ECSIOSWindow *osWindow = ECSIWindow_FindByID(windowID);

    // a window that is gone already, such as a popup's that closed since the system asked
    if (osWindow == nullptr)
    {
        return true;
    }

    if (osWindow == ECSIWindow_GetMain())
    {
        return !ECSILayout_ConfirmCloseAll(true);
    }

    const ECSIRoot *root = ECSIWindow_RootOf(osWindow);
    ECSPanel *panels = root == nullptr ? nullptr : ECSILayout_GetRootPanels(root);

    if (ECSIInput_ConfirmLocked(panels, arrlenu(panels)) && ECSIPanels_ConfirmClose(panels, arrlenu(panels), false))
    {
        for (usz i = 0; i < arrlenu(panels); i++)
        {
            ECSILayout_ClosePanel(panels[i]);
        }
    }

    arrfree(panels);
    return true;
}

/// @brief Gives the focus to the panel focused last in an OS window, when the window gets the system's focus.
static void ECSIInput_FocusWindow(SDL_WindowID windowID)
{
    ECSIOSWindow *osWindow = ECSIWindow_FindByID(windowID);
    ECSIRoot *root = ECSIWindow_RootOf(osWindow);

    if (osWindow != nullptr)
    {
        ECSIWindow_Focused(osWindow);
    }

    if (root != nullptr)
    {
        ECSILayout_FocusRoot(root);
    }
}

/// @brief Handles a press on a tab or a tab row: on a tab or grip, the middle button closes the panel and the right button opens its menu; on the rest of a tab row, the right button opens the shown panel's menu.
/// @return true if the press was on a tab or a tab row.
static bool ECSIInput_PressTab(const SDL_MouseButtonEvent *button)
{
    ECSPanel tab = button->button == SDL_BUTTON_LEFT ? nullptr : ECSIPointer_TabAt(button->x, button->y);
    ECSPanel row = tab == nullptr && button->button == SDL_BUTTON_RIGHT ? ECSIPointer_TabRowAt(button->x, button->y) : nullptr;

    if (row != nullptr)
    {
        ECSIMenus_OpenPanelMenu(row, button->x, button->y);
        return true;
    }

    if (tab == nullptr)
    {
        return false;
    }

    if (button->button == SDL_BUTTON_RIGHT)
    {
        ECSIMenus_OpenPanelMenu(tab, button->x, button->y);
    }
    else if (button->button == SDL_BUTTON_MIDDLE && !ECSILayout_IsLocked(tab))
    {
        (void)ECSLayout_Close(tab);
    }

    return true;
}

/// @brief Checks whether a mouse button is the back or the forward button, which keys tables bind as MouseBack and MouseForward (DESIGN 7.3).
static bool ECSIInput_IsMouseKey(const SDL_MouseButtonEvent *button)
{
    return button->button == SDL_BUTTON_X1 || button->button == SDL_BUTTON_X2;
}

/// @brief Runs what the mouse's back or forward button is bound to for the focused panel.
/// @return false if nothing binds it.
static bool ECSIInput_RunMouseKey(const SDL_MouseButtonEvent *button, ECSPanel focus)
{
    u32 key = button->button == SDL_BUTTON_X1 ? OPENECS_KEY_MOUSE_BACK : OPENECS_KEY_MOUSE_FORWARD;
    const char *function = ECSIKeys_Find(key, ECSIInput_ConvertModifiers(SDL_GetModState()), focus);

    if (function != nullptr)
    {
        ECSIServices_CallBound(function, focus);
    }

    return function != nullptr;
}

/// @brief Gives a press of a mouse button to a panel, at a position in its OS window; the panel gets the pointer's events until the last button that it got is released.
static void ECSIInput_PressPanel(ECSPanel panel, const SDL_MouseButtonEvent *button, f32 x, f32 y)
{
    INPUT.pointerButtons = (ECSIInput_PointerPanel() == panel ? INPUT.pointerButtons : 0) | SDL_BUTTON_MASK(button->button);
    INPUT.pointerPanel = panel;
    INPUT.pointerPanelID = panel->id;
    ECSIInput_SendButton(panel, ECSPanelEventType_PointerDown, button, x, y);
}

/// @brief Handles a press of a mouse button: on a tab, a divider or a grip, or else on the panel under the pointer, which gets the focus.
static void ECSIInput_PressPointer(const SDL_MouseButtonEvent *button)
{
    ECSIPointer_SetPlace(button->x, button->y);

    if (INPUT.prefixActive)
    {
        ECSIInput_EndPrefix(nullptr, nullptr);
    }

    // while a button is held on a panel, the press of another goes to that panel too
    if (ECSIInput_PointerPanel() != nullptr)
    {
        ECSIInput_PressPanel(INPUT.pointerPanel, button, button->x, button->y);
        return;
    }

    if (ECSIInput_PressTab(button) || (button->button == SDL_BUTTON_LEFT && ECSIPointer_Press(button->x, button->y)))
    {
        return;
    }

    // the tool's name, the menus and the buttons of the title bar
    if (button->button == SDL_BUTTON_LEFT && ECSIMenus_PressTitle(button->x, button->y))
    {
        return;
    }

    // a right click on the title bar does nothing: its menus are the tool's
    if (button->button == SDL_BUTTON_RIGHT && ECSITitleBar_Contains(button->x, button->y))
    {
        return;
    }

    f32 x = 0.0f;
    f32 y = 0.0f;
    ECSPanel panel = ECSIWindow_PanelAt(button->x, button->y, &x, &y);

    if (ECSIInput_IsMouseKey(button))
    {
        if (panel != nullptr)
        {
            ECSILayout_SetFocus(panel);
        }

        if (ECSIInput_RunMouseKey(button, ECSILayout_GetFocus()))
        {
            return;
        }
    }

    // the card in a panel's place is the core's: a right click on it opens the panel's menu, as one on its tab does
    if (panel != nullptr && ECSIPanel_IsPlaceholder(panel) && button->button == SDL_BUTTON_RIGHT)
    {
        ECSIMenus_OpenPanelMenu(panel, button->x, button->y);
        return;
    }

    if (panel != nullptr && ECSIPanel_IsPlaceholder(panel) && button->button == SDL_BUTTON_LEFT && ECSIMenus_PressCard(panel, button->x, button->y))
    {
        return;
    }

    if (panel != nullptr)
    {
        ECSILayout_SetFocus(panel);
        ECSIInput_PressPanel(panel, button, x, y);
    }
}

/// @brief Handles a move of the pointer: it moves dragged data, moves what the window drags, or goes to a panel.
static void ECSIInput_MovePointer(const SDL_MouseMotionEvent *motion)
{
    ECSIPointer_SetPlace(motion->x, motion->y);

    SDL_FPoint moved = {motion->xrel, motion->yrel};

    if (INPUT.dragType != nullptr)
    {
        ECSIInput_MoveDataDrag(motion->x, motion->y, moved);
        return;
    }

    // a move that the window takes, a drag or one over a grip, leaves the panels; so does one over no panel, such as over a divider or a tab row.
    // A panel that got the press keeps the pointer: the dividers and grips it passes neither take the move nor change the pointer's shape (DESIGN 6.3)
    if (ECSIInput_PointerPanel() == nullptr && ECSIPointer_Move(motion->x, motion->y))
    {
        ECSIPanels_SetPointer(ECSIInput_PointerPanel());
        return;
    }

    // the panel that got the press gets the moves in the OS window of the press, even outside it
    f32 x = motion->x;
    f32 y = motion->y;
    ECSPanel panel = ECSIInput_PointerPanel() != nullptr ? INPUT.pointerPanel : ECSIWindow_PanelAt(motion->x, motion->y, &x, &y);
    ECSIPanels_SetPointer(panel);

    if (panel == nullptr)
    {
        return;
    }

    // in hover mode, only real pointer movement over a panel moves focus; dividers and tab rows are outside every panel
    if (INPUT.pointerPanel == nullptr && INPUT.hoverFocus)
    {
        ECSILayout_SetFocus(panel);
    }

    ECSIInput_SendMove(panel, x, y, moved);
}

/// @brief Handles a release of a mouse button: it drops dragged data, ends what the window drags, and goes to the panel that got the press.
static void ECSIInput_ReleasePointer(const SDL_MouseButtonEvent *button)
{
    // the panel that dragged the data gets its release after the drop
    ECSIInput_ReleaseData(button->x, button->y, button->button);

    if (button->button == SDL_BUTTON_LEFT)
    {
        ECSIPointer_Release();
    }

    ECSPanel panel = ECSIInput_PointerPanel();

    // the panel keeps the pointer until the last button it got is released
    if (panel != nullptr && (INPUT.pointerButtons & SDL_BUTTON_MASK(button->button)) != 0)
    {
        INPUT.pointerButtons &= ~SDL_BUTTON_MASK(button->button);
        INPUT.pointerPanel = INPUT.pointerButtons == 0 ? nullptr : panel;
        ECSIInput_SendButton(panel, ECSPanelEventType_PointerUp, button, button->x, button->y);
    }
}

/// @brief Handles a turn of the mouse wheel: over a tab row it shows the next tab, down and right, or the one before; else it goes to the panel under the pointer.
static void ECSIInput_TurnWheel(const SDL_MouseWheelEvent *wheel)
{
    if (ECSIPointer_WheelTabs(wheel->mouse_x, wheel->mouse_y, (wheel->x - wheel->y) * ECSIInput_GetWheelDirection(wheel)))
    {
        return;
    }

    f32 x = 0.0f;
    f32 y = 0.0f;
    ECSPanel panel = ECSIWindow_PanelAt(wheel->mouse_x, wheel->mouse_y, &x, &y);

    if (panel != nullptr)
    {
        ECSPanelEvent panelWheel = ECSIInput_MakeWheelEvent(wheel, x - panel->x, y - panel->y);
        ECSIPanel_PostEvent(panel, &panelWheel);
    }
}

/// @brief Handles a key that the core uses: Escape while something is dragged.
/// @return true if the core used the key.
static bool ECSIInput_PressCoreKey(const SDL_KeyboardEvent *key)
{
    if (key->key == SDLK_ESCAPE && INPUT.dragType != nullptr)
    {
        ECSIInput_EndDataDrag();
        return true;
    }

    if (key->key == SDLK_ESCAPE && ECSIPointer_CancelDrag())
    {
        return true;
    }

    return false;
}

/// @brief Handles the core prefix and the key after it before open menus and popups (DESIGN 4.6, 7.4).
/// @return true if the event was used.
static bool ECSIInput_HandlePrefix(const SDL_Event *event)
{
    if (event->type == SDL_EVENT_KEY_UP && INPUT.prefixActive)
    {
        INPUT.swallowText = false;
        return true;
    }

    if (event->type != SDL_EVENT_KEY_DOWN)
    {
        return false;
    }

    // AltGr is never part of a key combination, so a key pressed with AltGr held never matches the prefix
    u32 modifiers = ECSIInput_ConvertModifiers(event->key.mod);

    if (INPUT.prefixActive)
    {
        INPUT.swallowText = true;

        if (!ECSIInput_IsModifierKey(event->key.key) && !event->key.repeat)
        {
            INPUT.usedKey = event->key.key;
            ECSIInput_RunPrefixKey(event->key.key, modifiers);
        }

        return true;
    }

    // the prefix is read when a key is pressed, so a changed prefix always wins
    if (ECSIKeys_IsPrefix(event->key.key, modifiers))
    {
        INPUT.swallowText = true;
        INPUT.usedKey = event->key.key;
        ECSIInput_StartPrefix();
        return true;
    }

    return false;
}

/// @brief Tells whether a key press is a held key's repeat: SDL's, or an input method's, which looks like a press.
static bool ECSIInput_IsRepeat(const SDL_KeyboardEvent *key)
{
    return key->repeat || (key->key != SDLK_UNKNOWN && key->key == INPUT.inputMethodRepeatKey);
}

/// @brief Drops the repeats of a key whose press the core used, or gave to a panel that asked for it: they are not presses of their own, so holding the key runs or types nothing more (DESIGN 7.4).
/// @return true if the event was such a repeat.
static bool ECSIInput_DropUsedRepeat(const SDL_Event *event)
{
    if (event->type != SDL_EVENT_KEY_DOWN)
    {
        return false;
    }

    if (!ECSIInput_IsRepeat(&event->key))
    {
        INPUT.usedKey = SDLK_UNKNOWN;
        return false;
    }

    bool used = INPUT.usedKey != SDLK_UNKNOWN && event->key.key == INPUT.usedKey;
    INPUT.swallowText = INPUT.swallowText || used;
    return used;
}

/// @brief Gives a press to the focused panel alone, before the prefix and the bindings, when the panel asked for the next key press (ECSPanel_TakeNextKey, DESIGN 7.4). The mouse's back and
/// forward buttons are keys here, as in keys tables. An open menu, and the key after the prefix, come first.
/// @return true if the event was used.
static bool ECSIInput_GiveNextKey(const SDL_Event *event)
{
    ECSPanel panel = ECSILayout_GetFocus();
    bool key = event->type == SDL_EVENT_KEY_DOWN;
    bool button = event->type == SDL_EVENT_MOUSE_BUTTON_DOWN && ECSIInput_IsMouseKey(&event->button);

    if (panel == nullptr || !panel->nextKey || panel->fault != nullptr || (!key && !button) || INPUT.prefixActive || ECSIInput_HasMenu())
    {
        return false;
    }

    ECSPanelEvent keyDown = {.type = ECSPanelEventType_KeyDown, .modifiers = ECSIInput_ConvertModifiers(SDL_GetModState())};

    if (button)
    {
        keyDown.key.name = event->button.button == SDL_BUTTON_X1 ? "MouseBack" : "MouseForward";
        keyDown.key.place = "";
    }
    else
    {
        INPUT.swallowText = true;
        keyDown = ECSIInput_MakeKeyEvent(ECSPanelEventType_KeyDown, &event->key);

        // a modifier alone, a key held since before, and one with AltGr, which no key combination has, are not the key that the panel waits for, and go nowhere, so its next KeyDown is that key
        if (ECSIInput_IsModifierKey(event->key.key) || ECSIInput_IsRepeat(&event->key) || (keyDown.modifiers & ECSModifier_AltGr) != 0)
        {
            return true;
        }

        INPUT.usedKey = event->key.key;
    }

    panel->nextKey = false;
    ECSIPanel_PostEvent(panel, &keyDown);
    return true;
}

/// @brief Handles a key press: the core's keys first, then a binding, then the focused panel.
static void ECSIInput_PressKey(const SDL_KeyboardEvent *key)
{
    // AltGr is never part of a key combination, so a key pressed with AltGr held matches neither the prefix nor a binding, and goes to the panel as text
    u32 modifiers = ECSIInput_ConvertModifiers(key->mod);

    // a key that the core or a binding uses types no text; only a key the focused panel gets does
    INPUT.swallowText = true;

    if (ECSIInput_PressCoreKey(key))
    {
        return;
    }

    // a binding wins over the focused panel's own handling of the key, except while the panel takes text input: then a key without Ctrl, Alt or Super is the panel's, so typing never runs a binding
    ECSPanel focus = ECSILayout_GetFocus();
    bool typing = focus != nullptr && focus->textInput && (modifiers & (ECSModifier_Ctrl | ECSModifier_Alt | ECSModifier_Super)) == 0;
    const char *function = ECSIInput_IsModifierKey(key->key) || typing ? nullptr : ECSIKeys_Find(key->key, modifiers, focus);

    if (function != nullptr)
    {
        ECSIServices_CallBound(function, focus);
    }
    else if (focus != nullptr)
    {
        INPUT.swallowText = false;
        ECSPanelEvent keyDown = ECSIInput_MakeKeyEvent(ECSPanelEventType_KeyDown, key);
        ECSIPanel_PostEvent(focus, &keyDown);
    }
}

/// @brief Handles a key release, which goes to the focused panel unless the prefix is active.
static void ECSIInput_ReleaseKey(const SDL_KeyboardEvent *key)
{
    ECSPanel focus = ECSILayout_GetFocus();

    // a key's text comes between its press and its release, so text after the release is not its own, such as what is typed after a key
    // that types none, as Return in a menu, or an input method's, which comes without a key press
    INPUT.swallowText = false;

    if (focus != nullptr && !INPUT.prefixActive)
    {
        ECSPanelEvent keyUp = ECSIInput_MakeKeyEvent(ECSPanelEventType_KeyUp, key);
        ECSIPanel_PostEvent(focus, &keyUp);
    }
}

/// @brief Gives typed text to the focused panel, unless the key that typed it was used.
static void ECSIInput_TypeText(const char *text)
{
    ECSPanel focus = ECSILayout_GetFocus();
    ECSPopup menu = ECSIPopups_GetMenu();

    // the newest menu takes the text while it accepts it
    if (!INPUT.swallowText && menu != nullptr && menu->textInput && text != nullptr)
    {
        ECSIPopup_PostText(menu, text, ECSIInput_ConvertModifiers(SDL_GetModState()));
    }
    else if (!INPUT.swallowText && focus != nullptr && focus->textInput && text != nullptr)
    {
        ECSIPanel_PostText(focus, text, ECSIInput_ConvertModifiers(SDL_GetModState()));
    }

    INPUT.swallowText = false;
}

/// @brief Keeps a file that another application drops, until the drop completes.
static void ECSIInput_AddDroppedFile(const char *path)
{
    char *file = path == nullptr ? nullptr : SDL_strdup(path);

    if (file != nullptr)
    {
        arrput(INPUT.droppedFiles, file);
    }
}

/// @brief Tells the panel that had the pointer that it left, when the pointer left the panels or the core's menus take it.
static void ECSIInput_LeavePanels(bool left)
{
    if (ECSIMenus_IsOpen() || (left && ECSIInput_PointerPanel() == nullptr))
    {
        ECSIPanels_SetPointer(nullptr);
    }
}

/// @brief Notes what of the core's own interface is under a move that the open menus or a popup take: nothing when it is over one of them, so the title of a menu is not lit any more once the
/// menu closes. Another event changes nothing.
static void ECSIInput_PassMove(const SDL_Event *event, bool menusTake)
{
    if (event->type == SDL_EVENT_MOUSE_MOTION)
    {
        bool beside = menusTake && !ECSIMenuViews_Contains(event->motion.x, event->motion.y);
        ECSIPointer_MoveOver(beside ? ECSIWindow_GetEventWindow() : nullptr, event->motion.x, event->motion.y);
    }
}

/// @brief Reads the keys that the bindings name again when the user's keyboard layout changed (DESIGN 7.3).
static void ECSIInput_ChangeLayout(void)
{
    if (ECSIKeyboard_ReadLayout())
    {
        ECSIKeys_LayoutChanged();
    }
}

/// @brief Gives an event of the pointer to the panel that it is locked to, wherever the pointer is: at the place where it stays, and with how far the mouse moved (DESIGN 4.6). The
/// mouse's back and forward buttons run their bindings, as keys do.
/// @return false if the event is none of the pointer's.
static bool ECSIInput_HandleLocked(ECSPanel panel, const SDL_Event *event)
{
    f32 x = 0.0f;
    f32 y = 0.0f;
    (void)ECSIPointer_GetPlace(&x, &y);

    switch (event->type)
    {
    case SDL_EVENT_MOUSE_MOTION:
        ECSIInput_SendMove(panel, x, y, (SDL_FPoint){event->motion.xrel, event->motion.yrel});
        return true;

    case SDL_EVENT_MOUSE_BUTTON_DOWN:
        if (!ECSIInput_IsMouseKey(&event->button) || !ECSIInput_RunMouseKey(&event->button, panel))
        {
            ECSIInput_PressPanel(panel, &event->button, x, y);
        }

        return true;

    case SDL_EVENT_MOUSE_BUTTON_UP:
    {
        SDL_MouseButtonEvent button = event->button;
        button.x = x;
        button.y = y;
        ECSIInput_ReleasePointer(&button);
        return true;
    }

    case SDL_EVENT_MOUSE_WHEEL:
    {
        ECSPanelEvent wheel = ECSIInput_MakeWheelEvent(&event->wheel, x - panel->x, y - panel->y);
        ECSIPanel_PostEvent(panel, &wheel);
        return true;
    }

    case SDL_EVENT_WINDOW_MOUSE_ENTER:
    case SDL_EVENT_WINDOW_MOUSE_LEAVE:
        return true;

    default:
        return false;
    }
}

/// @brief Handles an event that neither the menus nor a popup took.
/// @return false if the event asked to close a window or quit, and that was cancelled.
static bool ECSIInput_HandleEvent(const SDL_Event *event)
{
    switch (event->type)
    {
    case SDL_EVENT_WINDOW_CLOSE_REQUESTED:
        return ECSIInput_CloseWindow(event->window.windowID);

    case SDL_EVENT_QUIT:
        return !ECSILayout_ConfirmCloseAll(true);

    case SDL_EVENT_SYSTEM_THEME_CHANGED:
        ECSISettings_ApplyTheme();
        break;

    case SDL_EVENT_KEYMAP_CHANGED:
        ECSIInput_ChangeLayout();
        break;

    case SDL_EVENT_WINDOW_FOCUS_GAINED:
        ECSIInput_FocusWindow(event->window.windowID);
        break;

    // another window has the keyboard now, so it needs the pointer; when the pointer is locked in another window of the tool, that one got the keyboard and keeps it
    case SDL_EVENT_WINDOW_FOCUS_LOST:
        if (INPUT.lockPanel != nullptr)
        {
            const ECSIOSWindow *left = ECSIWindow_FindByID(event->window.windowID);

            if (left != nullptr && left == ECSIWindow_FindByPanel(INPUT.lockPanel))
            {
                ECSIInput_EndLock();
            }
        }

        break;

    case SDL_EVENT_WINDOW_RESIZED:
    case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
    case SDL_EVENT_WINDOW_EXPOSED:
    case SDL_EVENT_WINDOW_SHOWN:
    case SDL_EVENT_WINDOW_RESTORED:
        ECSILayout_RequestFrame();
        break;

    case SDL_EVENT_MOUSE_BUTTON_DOWN:
        ECSIInput_PressPointer(&event->button);
        break;

    case SDL_EVENT_MOUSE_MOTION:
        ECSIInput_MovePointer(&event->motion);
        break;

    case SDL_EVENT_WINDOW_MOUSE_LEAVE:
        if (INPUT.externalDrag)
        {
            ECSIInput_LeaveDragOver();
        }

        ECSIPointer_Leave();
        break;

    case SDL_EVENT_MOUSE_BUTTON_UP:
        ECSIInput_ReleasePointer(&event->button);
        break;

    case SDL_EVENT_MOUSE_WHEEL:
        ECSIInput_TurnWheel(&event->wheel);
        break;

    case SDL_EVENT_KEY_DOWN:
        ECSIInput_PressKey(&event->key);
        break;

    case SDL_EVENT_KEY_UP:
        ECSIInput_ReleaseKey(&event->key);
        break;

    case SDL_EVENT_TEXT_INPUT:
        ECSIInput_TypeText(event->text.text);
        break;

    // files and text dropped from other applications; SDL gives each file, then completes the drop
    case SDL_EVENT_DROP_BEGIN:
        ECSIInput_LeaveDragOver();
        ECSIInput_ForgetDropped();
        INPUT.externalDrag = true;
        break;

    case SDL_EVENT_DROP_POSITION:
        ECSIInput_MoveExternalDrag(event->drop.x, event->drop.y);
        break;

    case SDL_EVENT_DROP_FILE:
        ECSIInput_AddDroppedFile(event->drop.data);
        break;

    case SDL_EVENT_DROP_TEXT:
        SDL_free(INPUT.droppedText);
        INPUT.droppedText = event->drop.data == nullptr ? nullptr : SDL_strdup(event->drop.data);
        break;

    case SDL_EVENT_DROP_COMPLETE:
        INPUT.externalDrag = false;
        ECSIInput_LeaveDragOver();
        ECSIInput_CompleteDrop(event->drop.x, event->drop.y);
        break;

    default:
        break;
    }

    return true;
}

/// @brief Reads ecs.focus. Also its Changed function.
static void ECSIInput_ReadFocus(void *data)
{
    (void)data;
    INPUT.hoverFocus = SDL_strcmp(ECSValue_GetString(ECSSetting_Get("ecs.focus"), ""), "hover") == 0;
}

#pragma endregion Source Only

SHUResult ECSIInput_Initialize(void)
{
    // a handle in the dragged data gives no object once its object is freed
    ECSIEvents_WatchValue(&INPUT.dragValue);

    ECSSettingDesc focus = {
        .name = "ecs.focus",
        .type = ECSSettingType_Choice,
        .description = "How panel focus follows the pointer (click or hover)",
        .choices = OPENECS_FOCUS_CHOICES,
        .Changed = ECSIInput_ReadFocus,
    };

    SHU_ReturnResult(ECSISettings_DeclareCore(&focus));
    ECSIInput_ReadFocus(nullptr);
    return SHUResult_Ok;
}

void ECSIInput_Terminate(void)
{
    // no panel is left to tell that the drag ends
    INPUT.dragOverPanel = nullptr;
    INPUT.externalDrag = false;
    ECSIInput_EndDataDrag();
    ECSIInput_ForgetDropped();

    for (usz i = 0; i < hmlenu(INPUT.keyNames); i++)
    {
        SDL_free(INPUT.keyNames[i].value);
    }

    hmfree(INPUT.keyNames);
    SDL_zero(INPUT);
}

/// @brief Tells whether a key event is SDL's own repeat of a key that an input method repeats too, which would type the key twice.
/// SDL keeps the stale time of the input method's presses, so when the key is released it sends at once every repeat it thinks it missed.
static bool ECSIInput_IsDoubledRepeat(const SDL_Event *event)
{
    if (event->type == SDL_EVENT_KEY_UP)
    {
        INPUT.releasedKey = event->key.key;
        INPUT.releasedAt = event->key.timestamp;
        INPUT.inputMethodRepeatKey = SDLK_UNKNOWN;
        return false;
    }

    if (event->type != SDL_EVENT_KEY_DOWN)
    {
        return false;
    }

    // a press of the key just released, with the release's own time, is the input method's repeat; a person's new press comes later
    if (!event->key.repeat)
    {
        INPUT.inputMethodRepeatKey = event->key.key == INPUT.releasedKey && event->key.timestamp == INPUT.releasedAt ? event->key.key : SDLK_UNKNOWN;
        return false;
    }

    return INPUT.inputMethodRepeatKey != SDLK_UNKNOWN && event->key.key == INPUT.inputMethodRepeatKey;
}

/// @brief Tells whether an event is the press of a button while another one drags data, a panel or a divider, which does nothing (DESIGN 7.2).
static bool ECSIInput_IsOtherPress(const SDL_Event *event)
{
    u32 dragging = INPUT.dragType != nullptr ? INPUT.dragButtons : ECSIPointer_IsDragging() ? SDL_BUTTON_LMASK
                                                                                            : 0;
    return event->type == SDL_EVENT_MOUSE_BUTTON_DOWN && dragging != 0 && (dragging & SDL_BUTTON_MASK(event->button.button)) == 0;
}

bool ECSIInput_Handle(const SDL_Event *event)
{
    SDL_assert(event != nullptr);

    // the doubled repeat goes nowhere, and neither does the text that SDL sends with it
    if (ECSIInput_IsDoubledRepeat(event))
    {
        INPUT.swallowText = true;
        return true;
    }

    // pointer positions are in the layout units of the event's OS window
    SDL_Window *window = SDL_GetWindowFromEvent(event);

    if (window != nullptr)
    {
        ECSIPopupViews_SetEventWindow(SDL_GetWindowID(window));
    }

    // a panel that asked for the next key press gets it before the core prefix, which comes before open menus and plugin menu popups, closing them (DESIGN 4.6, 6.8, 7.4)
    if (ECSIInput_DropUsedRepeat(event) || ECSIInput_GiveNextKey(event) || ECSIInput_HandlePrefix(event))
    {
        return true;
    }

    // a locked pointer is its panel's: no other panel, popup or part of the core's interface gets its events
    ECSPanel locked = ECSIInput_GetLockedPanel();

    if (locked != nullptr && ECSIInput_HandleLocked(locked, event))
    {
        return true;
    }

    // text typed while the core's menus are open is their search (DESIGN 6.8), unless the key that typed it was used, such as the key that opened them
    if (event->type == SDL_EVENT_TEXT_INPUT && ECSIMenus_IsOpen())
    {
        if (!INPUT.swallowText && event->text.text != nullptr)
        {
            ECSIMenus_Type(event->text.text);
        }

        INPUT.swallowText = false;
        return true;
    }

    // a key that the menus take types into their search while they stay open; one that closes them, as Return does, types nothing into a panel
    bool menusTake = ECSIMenus_Handle(event);

    if (menusTake && event->type == SDL_EVENT_KEY_DOWN)
    {
        INPUT.swallowText = (event->key.repeat && INPUT.swallowText) || !ECSIMenus_IsOpen();
    }
    else if (menusTake && event->type == SDL_EVENT_KEY_UP)
    {
        INPUT.swallowText = false;
    }

    // the menus take a release, but the press it ends still ends, such as the press that opened them: the panel or popup that got it gets its
    // release, so the next press goes where it is (7.2)
    if (menusTake && event->type == SDL_EVENT_MOUSE_BUTTON_UP)
    {
        (void)ECSIInput_ReleasePopupPointer(&event->button);
        ECSIInput_ReleasePointer(&event->button);
    }

    // a move that the menus or a popup take leaves the panels
    if (menusTake || ECSIInput_IsOtherPress(event) || ECSIInput_HandlePopups(event))
    {
        ECSIInput_PassMove(event, menusTake);
        ECSIInput_LeavePanels(event->type == SDL_EVENT_MOUSE_MOTION);
        return true;
    }

    bool result = ECSIInput_HandleEvent(event);
    ECSIInput_LeavePanels(event->type == SDL_EVENT_WINDOW_MOUSE_LEAVE);
    return result;
}

/// @brief Gives where the input method shows its window, in the OS window: below the first of the core's menus' top row, where their search shows
/// (DESIGN 6.8), or at the text cursor of the popup or the panel that takes text, which is in its surface pixels, one for each layout unit.
static SDL_Rect ECSIInput_TextAreaOf(bool menus, ECSPopup popup, SDL_FRect popupRect, ECSPanel panel)
{
    SDL_FRect rect = menus              ? ECSIMenuViews_GetItemRect(0, 0)
                     : popup != nullptr ? (SDL_FRect){popupRect.x + popup->textArea.x, popupRect.y + popup->textArea.y, popup->textArea.w, popup->textArea.h}
                     : panel != nullptr ? (SDL_FRect){panel->x + panel->textArea.x, panel->y + panel->textArea.y, panel->textArea.w, panel->textArea.h}
                                        : (SDL_FRect){0};
    return (SDL_Rect){(int)SDL_roundf(rect.x), (int)SDL_roundf(rect.y), (int)SDL_roundf(rect.w), (int)SDL_roundf(rect.h)};
}

/// @brief Gives the OS window that takes text: the core's menus' own; else that of the menu that accepts text, or of the focused panel. SDL sends text
/// only to the OS window that has the keyboard, and a menu in a window of its own may take it as it shows, as on Wayland (DESIGN 4.6): then text
/// input is on in the menu's own window, and the input method's place is in the menu's own surface pixels, so its rectangle starts at 0.
static SDL_Window *ECSIInput_TextWindowOf(const ECSIOSWindow *menusWindow, ECSPopup menu, ECSPanel focus, SDL_FRect *popupRect)
{
    if (menusWindow != nullptr)
    {
        return menusWindow->window;
    }

    SDL_Window *own = menu != nullptr ? ECSIPopupViews_GetWindow(menu) : nullptr;

    if (own != nullptr && SDL_GetKeyboardFocus() == own)
    {
        popupRect->x = 0.0f;
        popupRect->y = 0.0f;
        return own;
    }

    const ECSIOSWindow *osWindow = ECSIWindow_GetPanelWindow(menu != nullptr ? menu->panel : focus);
    return osWindow != nullptr ? osWindow->window : nullptr;
}

void ECSIInput_UpdateTextInput(void)
{
    // the core's open menus take text for their search, in their OS window (DESIGN 6.8); else the newest menu that accepts text takes it, in its
    // panel's OS window, which has the keyboard; else the focused panel
    ECSPanel focus = ECSILayout_GetFocus();
    const ECSIOSWindow *menusWindow = ECSIMenuViews_GetWindow();
    ECSPopup menu = menusWindow != nullptr ? nullptr : ECSIPopups_GetMenu();
    SDL_FRect popupRect = {0};
    usz popupWindow = 0;
    bool popupText = menu != nullptr && menu->textInput && ECSIPopupViews_GetRect(menu, &popupRect, &popupWindow);
    SDL_Window *window = ECSIInput_TextWindowOf(menusWindow, popupText ? menu : nullptr, focus, &popupRect);
    bool enable = menusWindow != nullptr || popupText || (focus != nullptr && focus->textInput && focus->fault == nullptr);

    if (window == nullptr)
    {
        return;
    }

    // text input follows the focus into another OS window
    if (INPUT.textOn && INPUT.textWindow != SDL_GetWindowID(window))
    {
        SDL_Window *last = SDL_GetWindowFromID(INPUT.textWindow);

        if (last != nullptr)
        {
            SDL_StopTextInput(last);
        }

        INPUT.textOn = false;
    }

    ECSPanel panel = enable && !popupText && menusWindow == nullptr ? focus : nullptr;
    ECSPopup popup = popupText ? menu : nullptr;
    SDL_Rect area = ECSIInput_TextAreaOf(menusWindow != nullptr, popup, popupRect, panel);

    if (enable == INPUT.textOn && (!enable || (panel == INPUT.textPanel && (panel == nullptr || panel->id == INPUT.textPanelID) && popup == INPUT.textPopup &&
                                               (popup == nullptr || popup->id == INPUT.textPopupID) && SDL_RectsEqual(&area, &INPUT.textArea))))
    {
        return;
    }

    if (enable)
    {
        SDL_SetTextInputArea(window, &area, 0);

        if (!INPUT.textOn)
        {
            SDL_StartTextInput(window);
        }
    }
    else
    {
        SDL_StopTextInput(window);
    }

    INPUT.textOn = enable;
    INPUT.textWindow = SDL_GetWindowID(window);
    INPUT.textPanel = panel;
    INPUT.textPanelID = panel != nullptr ? panel->id : 0;
    INPUT.textPopup = popup;
    INPUT.textPopupID = popup != nullptr ? popup->id : 0;
    INPUT.textArea = area;
}

void ECSIInput_UpdatePointerLock(void)
{
    (void)ECSIInput_GetLockedPanel();
}

/// @brief Starts dragging data, from a panel or a popup that holds the press of the buttons in SDL's mask. The user needs to see the pointer that drags it, so a locked one is unlocked.
static SHUResult ECSIInput_StartDataDrag(const char *type, const ECSValue *value, u32 buttons)
{
    ECSIInput_EndLock();

    // a new drag replaces one started before in the same press
    ECSIInput_EndDataDrag();
    INPUT.dragButtons = buttons;
    INPUT.dragType = SDL_strdup(type);
    SHUResult result = INPUT.dragType == nullptr ? SHUResult_ErrAllocation : ECSValue_Create(&INPUT.dragValue);
    result = result || value == nullptr ? result : ECSValue_Copy(INPUT.dragValue, value);

    if (result)
    {
        ECSIInput_EndDataDrag();
        return result;
    }

    f32 x = 0.0f;
    f32 y = 0.0f;
    (void)ECSIPointer_GetPlace(&x, &y);
    ECSIInput_MoveDataDrag(x, y, (SDL_FPoint){0.0f, 0.0f});
    return SHUResult_Ok;
}

SHUResult ECSPanel_StartDrag(ECSPanel panel, const char *type, const ECSValue *value)
{
    ECSILog_CheckMainThread(SHUResult_ErrAssertion);
    ECSILog_Check(panel != nullptr, SHUResult_ErrAssertion);
    ECSILog_Check(type != nullptr, SHUResult_ErrAssertion);

    return ECSIInput_PointerPanel() != panel ? SHUResult_Err : ECSIInput_StartDataDrag(type, value, INPUT.pointerButtons);
}

SHUResult ECSPopup_StartDrag(ECSPopup popup, const char *type, const ECSValue *value)
{
    ECSILog_CheckMainThread(SHUResult_ErrAssertion);
    ECSILog_Check(popup != nullptr, SHUResult_ErrAssertion);
    ECSILog_Check(type != nullptr, SHUResult_ErrAssertion);

    return ECSIInput_PointerPopup() != popup ? SHUResult_Err : ECSIInput_StartDataDrag(type, value, INPUT.popupButtons);
}

SHUResult ECSPanel_LockPointer(ECSPanel panel)
{
    ECSILog_CheckMainThread(SHUResult_ErrAssertion);
    ECSILog_Check(panel != nullptr, SHUResult_ErrAssertion);

    if (ECSIInput_GetLockedPanel() == panel)
    {
        return SHUResult_Ok;
    }

    // a press on another panel or a popup, a menu, a drag, and the key after the prefix come first
    ECSPanel pressed = ECSIInput_PointerPanel();
    bool taken = (pressed != nullptr && pressed != panel) || ECSIInput_PointerPopup() != nullptr || ECSIInput_HasMenu() || INPUT.dragType != nullptr || ECSIPointer_IsDragging() || INPUT.prefixActive;

    if (ECSILayout_GetFocus() != panel || panel->fault != nullptr || taken)
    {
        return SHUResult_Err;
    }

    SHU_ReturnResult(ECSIPointer_Lock(panel));
    INPUT.lockPanel = panel;
    INPUT.lockPanelID = panel->id;
    panel->pointerLock = true;

    // the panel has the pointer, also when a key locked it over another one, which hears that it left
    ECSIPanels_SetPointer(panel);
    return SHUResult_Ok;
}

void ECSPanel_UnlockPointer(ECSPanel panel)
{
    ECSILog_CheckMainThread();
    ECSILog_Check(panel != nullptr);

    if (ECSIInput_GetLockedPanel() == panel)
    {
        ECSIInput_EndLock();
    }
}
