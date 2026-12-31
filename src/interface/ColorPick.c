#include "interface/ColorPick.h"

#include "base/Log.h"
#include "interface/DialogViews.h"
#include "interface/Dialogs.h"
#include "interface/Frames.h"
#include "interface/Layout.h"
#include "interface/Panels.h"
#include "interface/Screen.h"
#include "interface/Window.h"
#include "runtime/Plugins.h"
#include "runtime/Tasks.h"

#include "SDL3/SDL.h"
#include "stb/stbSDL3.h"

#pragma region Source Only

/// @brief A colour that a plugin asked the user for, until the plugin is told.
typedef struct ECSIColorPick
{
    ECSPlugin plugin;
    ECSDialogColorFunction Done; // nullptr once it was told
    void *data;
    ECSColor color;
    bool picked;
} ECSIColorPick;

static struct
{
    ECSIColorPick **open;   // stb_ds array of the picks whose plugins were not told yet
    ECSIColorPick *waiting; // the one that the user answers, the last that was asked for, or nullptr
    bool asked;             // the waiting one starts at the end of this pass of the main loop
    bool inWindows;         // the desktop has no picker, so it starts in the tool's windows
    bool stopped;           // the program exits, so no pick starts any more
} COLORPICK = {0};

/// @brief A window in which the user picks: one of the tool's, or one that covers a display with its picture.
typedef struct ECSIPickWindow
{
    SDL_WindowID id;
    SDL_Surface *picture; // what it shows
    SDL_Window *cover;    // nullptr for one of the tool's windows
    SDL_Renderer *renderer;
    SDL_Texture *texture;
} ECSIPickWindow;

/// @brief A pick in windows of the program, while the core waits for the user.
typedef struct ECSIPicking
{
    const ECSIColorPick *pick; // only to compare: it ends the wait when it is no longer the one that the user answers
    ECSIPickWindow *windows;   // stb_ds array: the covers, or those of the tool's windows that the pointer came to
    ECSILens lens;
    SDL_WindowID pointed; // the window under the pointer, which shows the lens, or 0
    u8 button;            // the button that is held since its press, or 0
    bool covers;
    bool changed; // the covers are drawn again
    bool picked;
    bool left; // the user went to another program, which keeps the keyboard
    ECSColor color;
} ECSIPicking;

/// @brief Tells who asked for a colour what the user picked, once.
/// @param type ECSICallbackType_Quiet for a plugin whose code stops.
static void ECSIColorPick_Tell(ECSIColorPick *pick, ECSICallbackType type)
{
    ECSDialogColorFunction Done = pick->Done;
    pick->Done = nullptr;

    if (Done != nullptr)
    {
        ECSICallback callback;
        ECSIPlugin_Enter(&callback, pick->plugin, nullptr, type);
        Done(pick->data, pick->picked ? &pick->color : nullptr);
        (void)ECSIPlugin_Leave(&callback);
    }
}

/// @brief Gives the answer to who asked, and frees the pick.
static void ECSIColorPick_Finish(void *data)
{
    ECSIColorPick *pick = data;

    for (usz i = 0; i < arrlenu(COLORPICK.open); i++)
    {
        if (COLORPICK.open[i] == pick)
        {
            arrdel(COLORPICK.open, i);
            ECSIColorPick_Tell(pick, ECSICallbackType_Plugin);
            SDL_free(pick);
            return;
        }
    }
}

/// @brief Ends the waiting pick without a colour: its plugin hears it after the current callback.
static void ECSIColorPick_Cancel(void)
{
    ECSITasks_RunOnMainThread(ECSIColorPick_Finish, COLORPICK.waiting);
    COLORPICK.waiting = nullptr;
}

/// @brief Ends the waiting pick with the user's answer, which its plugin hears at once, as no callback runs.
/// @param color The picked colour, or nullptr for none.
static void ECSIColorPick_Answer(const ECSColor *color)
{
    ECSIColorPick *pick = COLORPICK.waiting;
    COLORPICK.waiting = nullptr;
    pick->picked = color != nullptr;
    pick->color = color != nullptr ? *color : 0;
    ECSIColorPick_Finish(pick);
}

#pragma region Picking in windows of the program

/// @brief Frees a window in which the user picked.
static void ECSIColorPick_FreeWindow(ECSIPickWindow *window)
{
    SDL_DestroySurface(window->picture);

    if (window->cover != nullptr)
    {
        SDL_DestroyTexture(window->texture);
        SDL_DestroyRenderer(window->renderer);
        SDL_DestroyWindow(window->cover);
    }
}

/// @brief Finds a window in which the user picks by its SDL id.
static ECSIPickWindow *ECSIColorPick_FindWindow(const ECSIPicking *picking, SDL_WindowID id)
{
    for (usz i = 0; i < arrlenu(picking->windows); i++)
    {
        if (picking->windows[i].id == id)
        {
            return &picking->windows[i];
        }
    }

    return nullptr;
}

/// @brief Hides the lens, as the pointer is in no window of the pick.
static void ECSIColorPick_HideLens(ECSIPicking *picking)
{
    ECSIDialogViews_ShowLens(nullptr, nullptr);
    picking->pointed = 0;
    picking->changed = true;
}

/// @brief Shows the lens at the pointer's place in a window.
static void ECSIColorPick_Point(ECSIPicking *picking, SDL_WindowID id, f32 x, f32 y)
{
    ECSIOSWindow *osWindow = picking->covers ? nullptr : ECSIWindow_FindByID(id);
    ECSIPickWindow *window = ECSIColorPick_FindWindow(picking, id);

    // one of the tool's windows is read when the pointer first comes to it; nothing draws in it meanwhile
    if (window == nullptr && osWindow != nullptr)
    {
        arrput(picking->windows, ((ECSIPickWindow){.id = id, .picture = ECSIFrames_ReadWindow(osWindow)}));
        window = &arrlast(picking->windows);
    }

    // a window that is minimized has no size
    if (window == nullptr || window->picture == nullptr || (osWindow != nullptr && (osWindow->width <= 0.0f || osWindow->height <= 0.0f)))
    {
        ECSIColorPick_HideLens(picking);
        return;
    }

    bool inside = osWindow != nullptr;
    picking->pointed = id;
    picking->changed = true;
    picking->lens = (ECSILens){
        .picture = window->picture,
        .width = inside ? osWindow->width : (f32)window->picture->w,
        .height = inside ? osWindow->height : (f32)window->picture->h,
        .x = x,
        .y = y,
    };

    if (inside)
    {
        ECSIDialogViews_ShowLens(osWindow, &picking->lens);
    }
}

/// @brief Forgets the picture of a window whose size changed, so it is read again.
static void ECSIColorPick_ForgetPicture(ECSIPicking *picking, SDL_WindowID id)
{
    for (usz i = 0; !picking->covers && i < arrlenu(picking->windows); i++)
    {
        if (picking->windows[i].id == id)
        {
            ECSIColorPick_HideLens(picking);
            ECSIColorPick_FreeWindow(&picking->windows[i]);
            arrdel(picking->windows, i);
            return;
        }
    }
}

/// @brief Handles the release of a button: that of the press that picked or cancelled ends the pick, so nothing else gets it.
/// @return true once the user has answered.
static bool ECSIColorPick_Release(ECSIPicking *picking, const SDL_Event *event)
{
    // one that was pressed before the pick is still held for what got its press
    if (event->button.button != picking->button)
    {
        ECSIDialogs_KeepEvent(event);
        return false;
    }

    picking->button = 0;
    return picking->picked || event->button.button != SDL_BUTTON_LEFT;
}

/// @brief Handles an event while the user picks, for ECSIDialogs_WaitForUser: the left button picks, and any other one or Escape cancels.
static bool ECSIColorPick_Event(void *data, const SDL_Event *event)
{
    ECSIPicking *picking = data;

    switch (event->type)
    {
    case SDL_EVENT_MOUSE_MOTION:
        ECSIColorPick_Point(picking, event->motion.windowID, event->motion.x, event->motion.y);
        return false;

    case SDL_EVENT_MOUSE_BUTTON_DOWN:
        if (picking->button == 0)
        {
            ECSIColorPick_Point(picking, event->button.windowID, event->button.x, event->button.y);
            picking->button = event->button.button;
            picking->picked = picking->button == SDL_BUTTON_LEFT && picking->pointed != 0 && ECSIDialogViews_ReadLens(&picking->lens, &picking->color);
        }

        return false;

    case SDL_EVENT_MOUSE_BUTTON_UP:
        return ECSIColorPick_Release(picking, event);

    case SDL_EVENT_KEY_DOWN:
        picking->picked = picking->picked && event->key.key != SDLK_ESCAPE;
        return event->key.key == SDLK_ESCAPE;

    // the main loop quits or closes the window after the pick
    case SDL_EVENT_QUIT:
        picking->picked = false;
        ECSIDialogs_KeepEvent(event);
        return true;

    case SDL_EVENT_WINDOW_CLOSE_REQUESTED:
        picking->picked = false;

        if (!picking->covers)
        {
            ECSIDialogs_KeepEvent(event);
        }

        return true;

    case SDL_EVENT_WINDOW_MOUSE_LEAVE:
        if (event->window.windowID == picking->pointed)
        {
            ECSIColorPick_HideLens(picking);
        }

        break;

    case SDL_EVENT_WINDOW_RESIZED:
    case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
        ECSIColorPick_ForgetPicture(picking, event->window.windowID);
        break;

    default:
        break;
    }

    bool ofCover = picking->covers && event->type >= SDL_EVENT_WINDOW_FIRST && event->type <= SDL_EVENT_WINDOW_LAST && ECSIColorPick_FindWindow(picking, event->window.windowID) != nullptr;

    if (!ofCover)
    {
        ECSIDialogs_KeepWindowEvent(event);
        return false;
    }

    // the user went to another program, such as with Alt+Tab, so the covers do not stay in its way
    SDL_Window *focused = SDL_GetKeyboardFocus();
    picking->left = event->type == SDL_EVENT_WINDOW_FOCUS_LOST && (focused == nullptr || ECSIColorPick_FindWindow(picking, SDL_GetWindowID(focused)) == nullptr);
    picking->picked = picking->picked && !picking->left;
    return picking->left;
}

/// @brief Tells whether the pick ended without the user, for ECSIDialogs_WaitForUser: its plugin stopped, or another pick took its place, as a running test can do.
static bool ECSIColorPick_IsOver(void *data)
{
    const ECSIPicking *picking = data;
    return picking->pick != COLORPICK.waiting;
}

/// @brief Draws what changed while the user picks, for ECSIDialogs_WaitForUser.
static void ECSIColorPick_Draw(void *data)
{
    ECSIPicking *picking = data;

    if (!picking->covers)
    {
        ECSIFrames_RenderDialog();
        return;
    }

    for (usz i = 0; picking->changed && i < arrlenu(picking->windows); i++)
    {
        const ECSIPickWindow *window = &picking->windows[i];
        SDL_RenderTexture(window->renderer, window->texture, nullptr, nullptr);

        if (window->id == picking->pointed)
        {
            ECSIDialogViews_DrawLens(window->renderer, &picking->lens);
        }

        SDL_RenderPresent(window->renderer);
    }

    picking->changed = false;
}

/// @brief Covers a display with its picture. The window is hidden, with the picture in it.
/// @return false if the window cannot be made.
static bool ECSIColorPick_Cover(ECSIPickWindow *window, SDL_DisplayID display)
{
    SDL_Rect bounds = {0};

    if (!SDL_GetDisplayBounds(display, &bounds))
    {
        return false;
    }

    // it is made on its display, whose scale it then has from the start
    SDL_PropertiesID properties = SDL_CreateProperties();
    SDL_SetStringProperty(properties, SDL_PROP_WINDOW_CREATE_TITLE_STRING, ECSIWindow_GetTitle());
    SDL_SetNumberProperty(properties, SDL_PROP_WINDOW_CREATE_X_NUMBER, bounds.x);
    SDL_SetNumberProperty(properties, SDL_PROP_WINDOW_CREATE_Y_NUMBER, bounds.y);
    SDL_SetNumberProperty(properties, SDL_PROP_WINDOW_CREATE_WIDTH_NUMBER, bounds.w);
    SDL_SetNumberProperty(properties, SDL_PROP_WINDOW_CREATE_HEIGHT_NUMBER, bounds.h);
    SDL_SetNumberProperty(properties, SDL_PROP_WINDOW_CREATE_FLAGS_NUMBER, SDL_WINDOW_BORDERLESS | SDL_WINDOW_ALWAYS_ON_TOP | SDL_WINDOW_UTILITY | SDL_WINDOW_HIDDEN);
    window->cover = SDL_CreateWindowWithProperties(properties);
    SDL_DestroyProperties(properties);
    window->renderer = window->cover == nullptr ? nullptr : ECSIWindow_CreateRenderer(window->cover);
    window->texture = window->renderer == nullptr ? nullptr : SDL_CreateTextureFromSurface(window->renderer, window->picture);

    if (window->texture == nullptr)
    {
        return false;
    }

    // it shows its picture from its first moment on
    window->id = SDL_GetWindowID(window->cover);
    SDL_RenderTexture(window->renderer, window->texture, nullptr, nullptr);
    SDL_RenderPresent(window->renderer);
    return true;
}

/// @brief Covers every display with its picture, on Windows, so a click anywhere reaches the core.
/// @return false where the displays cannot be read; there are no covers then.
static bool ECSIColorPick_CoverDisplays(ECSIPicking *picking)
{
    int count = 0;
    SDL_DisplayID *displays = SDL_GetDisplays(&count);
    bool covered = displays != nullptr && count > 0;

    // every display is read before one is covered
    for (int i = 0; covered && i < count; i++)
    {
        ECSIPickWindow window = {.picture = ECSIScreen_ReadDisplay(displays[i])};
        covered = window.picture != nullptr;

        if (covered)
        {
            arrput(picking->windows, window);
        }
    }

    for (int i = 0; covered && i < count; i++)
    {
        covered = ECSIColorPick_Cover(&picking->windows[i], displays[i]);
    }

    for (usz i = 0; i < arrlenu(picking->windows); i++)
    {
        if (covered)
        {
            SDL_ShowWindow(picking->windows[i].cover);
        }
        else
        {
            ECSIColorPick_FreeWindow(&picking->windows[i]);
        }
    }

    if (!covered)
    {
        arrsetlen(picking->windows, 0);
    }

    SDL_free(displays);
    picking->covers = covered;
    picking->changed = covered;
    return covered;
}

/// @brief Lets the user pick in windows of the program, and waits: over pictures of the displays, where the system lets a program read them, or else in the
/// tool's windows, as a test always does, so it never reaches the user's screen.
static void ECSIColorPick_PickInWindows(void)
{
    ECSIPicking picking = {.pick = COLORPICK.waiting};
    ECSIDialogWaiter waiter = {.title = "Pick a colour", .Draw = ECSIColorPick_Draw, .Event = ECSIColorPick_Event, .IsOver = ECSIColorPick_IsOver, .data = &picking};
    const ECSIOSWindow *osWindow = ECSIWindow_GetEventWindow();
    ECSIDialogViews_SetPicking(true);
    // the popups go off the screen before the displays are read
    ECSIFrames_RenderDialog();

    if (!ECSIDialogs_HasTest() && ECSIColorPick_CoverDisplays(&picking))
    {
        SDL_LogDebug(SDL_LOG_CATEGORY_APPLICATION, "The user picks a colour over pictures of the displays.");
    }

    ECSIPanels_ShowCursor(ECSCursor_Crosshair);
    bool answered = ECSIDialogs_WaitForUser(&waiter);
    ECSIPanels_ShowCursor(ECSCursor_Default);
    ECSIDialogViews_SetPicking(false);

    for (usz i = 0; i < arrlenu(picking.windows); i++)
    {
        ECSIColorPick_FreeWindow(&picking.windows[i]);
    }

    arrfree(picking.windows);

    // the covers had the keyboard
    if (picking.covers && !picking.left && osWindow != nullptr)
    {
        SDL_RaiseWindow(osWindow->window);
    }

    if (!ECSIColorPick_IsOver(&picking))
    {
        ECSIColorPick_Answer(answered && picking.picked ? &picking.color : nullptr);
    }
}

#pragma endregion Picking in windows of the program

/// @brief Gets the answer of the system's own picker; where the desktop has none, the user picks in the tool's windows from the end of this pass on.
static void ECSIColorPick_GetSystemPick(ECSIScreenPick result, ECSColor color)
{
    if (COLORPICK.waiting == nullptr)
    {
        return;
    }

    if (result == ECSIScreenPick_Unable)
    {
        SDL_LogDebug(SDL_LOG_CATEGORY_APPLICATION, "The desktop has no colour picker, so the user picks in the tool's windows.");
        COLORPICK.asked = true;
        COLORPICK.inWindows = true;
        return;
    }

    ECSIColorPick_Answer(result == ECSIScreenPick_Picked ? &color : nullptr);
}

/// @brief Lets the end of this pass start the waiting pick, after the callback that asked for it.
static void ECSIColorPick_Ask(void *data)
{
    COLORPICK.asked = COLORPICK.asked || data == COLORPICK.waiting;
}

#pragma endregion Source Only

void ECSIColorPick_Start(void)
{
    bool asked = COLORPICK.asked;
    bool inWindows = COLORPICK.inWindows || ECSIDialogs_HasTest();
    COLORPICK.asked = false;
    COLORPICK.inWindows = false;

    // its plugin may have stopped in this pass
    if (!asked || COLORPICK.waiting == nullptr)
    {
        return;
    }

    if (inWindows || ECSIScreen_PickColor(ECSIColorPick_GetSystemPick))
    {
        // the pass may have left its frame for later, as frames are paced
        ECSIFrames_RenderAll();
        ECSIColorPick_PickInWindows();
        // the popups, which were off the screen, and what the answer changed
        ECSIFrames_RenderAll();
    }
}

void ECSIColorPick_Terminate(void)
{
    COLORPICK.stopped = true;
    COLORPICK.waiting = nullptr;
    ECSIScreen_StopPick();

    for (usz i = 0; i < arrlenu(COLORPICK.open); i++)
    {
        ECSIColorPick_Tell(COLORPICK.open[i], ECSICallbackType_Quiet);
        SDL_free(COLORPICK.open[i]);
    }

    arrfree(COLORPICK.open);
}

void ECSIColorPick_StopPlugin(ECSPlugin plugin)
{
    SDL_assert(plugin != nullptr);

    for (usz i = 0; i < arrlenu(COLORPICK.open); i++)
    {
        ECSIColorPick *pick = COLORPICK.open[i];

        if (pick->plugin != plugin)
        {
            continue;
        }

        pick->picked = false;
        ECSIColorPick_Tell(pick, ECSICallbackType_Quiet);

        if (pick == COLORPICK.waiting)
        {
            ECSIScreen_StopPick();
            ECSIColorPick_Cancel();
        }
    }
}

SHUResult ECSDialog_PickColor(ECSPlugin plugin, ECSDialogColorFunction Done, void *data)
{
    ECSILog_CheckMainThread(SHUResult_ErrAssertion);
    ECSILog_Check(plugin != nullptr, SHUResult_ErrAssertion);
    ECSILog_Check(Done != nullptr, SHUResult_ErrAssertion);

    if (ECSILayout_IsHeadless())
    {
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "Plugin '%s' lets the user pick a colour, but a headless run shows no windows.", ECSIPlugin_GetName(plugin));
        return SHUResult_ErrPrivileges;
    }

    // nobody would get the answer
    if (COLORPICK.stopped || !ECSIPlugin_TakesWork(plugin))
    {
        return SHUResult_ErrInternal;
    }

    ECSIColorPick *pick = SDL_calloc(1, sizeof(ECSIColorPick));

    if (pick == nullptr)
    {
        return SHUResult_ErrAllocation;
    }

    // the user picks one colour at a time
    if (COLORPICK.waiting != nullptr)
    {
        ECSIScreen_StopPick();
        ECSIColorPick_Cancel();
    }

    *pick = (ECSIColorPick){.plugin = plugin, .Done = Done, .data = data};
    arrput(COLORPICK.open, pick);
    COLORPICK.waiting = pick;
    ECSITasks_RunOnMainThread(ECSIColorPick_Ask, pick);
    return SHUResult_Ok;
}
