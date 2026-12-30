#include "interface/Frames.h"

#include "base/Profile.h"
#include "base/Timers.h"
#include "interface/Cards.h"
#include "interface/DialogViews.h"
#include "interface/Drawing.h"
#include "interface/Look.h"
#include "interface/MenuViews.h"
#include "interface/Pointer.h"
#include "interface/PopupViews.h"
#include "interface/Popups.h"
#include "interface/TitleBar.h"
#include "runtime/Settings.h"

#include "SDL3/SDL.h"
#include "stb/stbSDL3.h"

#pragma region Source Only

/// @brief Refresh rate assumed when the display's is unknown.
#define OPENECS_FALLBACK_FRAME_RATE 60.0f

/// @brief How far the frame limit is above the refresh rate.
#define OPENECS_FRAME_RATE_MARGIN 1.1f

/// @brief What drawing the panels of an OS window needs.
typedef struct ECSIFrameContext
{
    SDL_Renderer *renderer;
    u64 nowTicks;
} ECSIFrameContext;

static struct
{
    i64 percent;     // the frame rate as a percentage of the refresh rate, from ecs.vsync; 0 for no vsync and no limit
    u64 nanoseconds; // the shortest time between frames, from the display's refresh rate; 0 for no limit
    u64 lastTicks;   // when the last frame began
    u32 focusRoot;   // the root of the focused panel in the last frame, so its OS window comes forward when the focus moves to it

    // the picture that a test read a pixel of last: drawing and reading a whole window for each pixel makes a test that looks at many pixels take minutes
    struct
    {
        SDL_Surface *pixels; // or nullptr
        usz number;          // the number of the OS window that it shows
        f32 scale;           // its pixels in a layout unit
    } picture;
} FRAMES = {0};

#pragma region OS Windows

/// @brief Opens an OS window with its title bar and what its interface is drawn with. It is no larger than the part of its display that the system's bars leave
/// free, when SDL knows it.
/// @param rootID The pop-out root it shows, or 0 for the main window.
/// @param display The display it opens on, or 0 if SDL knows none.
/// @param width Its width in pixels.
/// @param flags SDL's window flags, beside the one that ecs.titleBar asks for.
/// @return The window, or nullptr if it cannot be opened; the reason is logged.
static ECSIOSWindow *ECSIFrames_OpenWindow(u32 rootID, SDL_DisplayID display, f32 width, f32 height, SDL_WindowFlags flags)
{
    SDL_Rect room = {0};

    if (SDL_GetDisplayUsableBounds(display, &room) && !SDL_RectEmpty(&room))
    {
        width = SDL_min(width, (f32)room.w);
        height = SDL_min(height, (f32)room.h);
    }

    i32 wholeWidth = (i32)SDL_max(1.0f, SDL_roundf(width));
    i32 wholeHeight = (i32)SDL_max(1.0f, SDL_roundf(height));
    ECSIOSWindow *osWindow = ECSIWindow_Open(rootID, wholeWidth, wholeHeight, flags | (ECSILook_Get()->titleBar ? SDL_WINDOW_BORDERLESS : 0));

    if (osWindow == nullptr)
    {
        return nullptr;
    }

    if (ECSIDrawing_Open(osWindow))
    {
        ECSIWindow_Close(osWindow);
        return nullptr;
    }

    ECSITitleBar_Apply(osWindow);
    return osWindow;
}

/// @brief Closes an OS window, once every module let go of it.
static void ECSIFrames_CloseWindow(ECSIOSWindow *osWindow)
{
    ECSIPointer_ForgetWindow(osWindow);
    ECSITitleBar_ForgetWindow(osWindow);
    ECSICards_ForgetWindow(osWindow);
    ECSIMenuViews_ForgetWindow(osWindow);
    ECSIDialogViews_ForgetWindow(osWindow);
    ECSIPopupViews_ReleaseIn(osWindow);
    ECSIDrawing_Close(osWindow);
    ECSIWindow_Close(osWindow);
}

/// @brief Closes the pop-out windows whose roots are gone, shows those of the current workspace and hides the others.
static void ECSIFrames_MatchWindows(void)
{
    usz count = 0;
    (void)ECSIWindow_GetAll(&count);

    // from the last one, as a window that closes leaves the list; the first is the main window
    for (usz i = count; i > 1; i--)
    {
        ECSIOSWindow *osWindow = ECSIWindow_GetAll(&count)[i - 1];
        bool shown = false;

        if (ECSILayout_FindRoot(osWindow->rootID, &shown) == nullptr)
        {
            ECSIFrames_CloseWindow(osWindow);
            continue;
        }

        bool hidden = (SDL_GetWindowFlags(osWindow->window) & SDL_WINDOW_HIDDEN) != 0;

        if (shown && hidden)
        {
            SDL_ShowWindow(osWindow->window);
        }
        else if (!shown && !hidden)
        {
            SDL_HideWindow(osWindow->window);
        }
    }
}

/// @brief Opens an OS window for each pop-out root of the current workspace that has none.
static void ECSIFrames_OpenPopOuts(void)
{
    usz count = 0;
    ECSIRoot *const *roots = ECSILayout_GetRoots(&count);

    for (usz i = 1; i < count; i++)
    {
        if (ECSIWindow_FindByRoot(roots[i]) != nullptr)
        {
            continue;
        }

        // it opens at the pointer; on Wayland, the compositor places it
        f32 x = 0.0f;
        f32 y = 0.0f;
        SDL_GetGlobalMouseState(&x, &y);
        SDL_DisplayID display = SDL_GetDisplayForPoint(&(SDL_Point){(int)x, (int)y});
        ECSIOSWindow *osWindow = ECSIFrames_OpenWindow(roots[i]->id, display, roots[i]->width, roots[i]->height + ECSITitleBar_GetHeight(), SDL_WINDOW_HIDDEN);

        if (osWindow == nullptr)
        {
            continue;
        }

        // only the main window waits for the display, so presenting several windows does not wait once for each
        SDL_SetRenderVSync(osWindow->renderer, SDL_RENDERER_VSYNC_DISABLED);

        SDL_SetWindowPosition(osWindow->window, (int)x, (int)y);
        SDL_ShowWindow(osWindow->window);
    }
}

/// @brief Brings the OS window of the focused panel forward when the focus has moved into it.
static void ECSIFrames_RaiseFocused(void)
{
    const ECSIRoot *root = ECSILayout_RootOf(ECSILayout_GetFocus());
    const ECSIOSWindow *osWindow = ECSIWindow_FindByRoot(root);
    u32 rootID = root == nullptr ? 0 : root->id;

    if (rootID != FRAMES.focusRoot && osWindow != nullptr && (SDL_GetWindowFlags(osWindow->window) & SDL_WINDOW_INPUT_FOCUS) == 0)
    {
        SDL_RaiseWindow(osWindow->window);
    }

    FRAMES.focusRoot = rootID;
}

/// @brief Matches the OS windows to the current workspace's roots, and gives each its title bar and each shown root its window's size.
static void ECSIFrames_Sync(void)
{
    ECSIFrames_MatchWindows();
    ECSIFrames_OpenPopOuts();
    usz count = 0;
    ECSIOSWindow *const *windows = ECSIWindow_GetAll(&count);

    for (usz i = 0; i < count; i++)
    {
        ECSITitleBar_Apply(windows[i]);
        ECSIWindow_ReadSize(windows[i]);
        ECSIRoot *root = ECSIWindow_RootOf(windows[i]);

        if (root != nullptr)
        {
            f32 top = ECSITitleBar_GetHeight();
            top = SDL_min(top, windows[i]->height);
            ECSILayout_SetRootArea(root, top, windows[i]->width, windows[i]->height - top);
        }
    }

    ECSIFrames_RaiseFocused();
}

#pragma endregion OS Windows

#pragma region Drawing

/// @brief Draws a group's shown panel into its texture. userData is the ECSIFrameContext.
static void ECSIFrames_DrawGroup(ECSINode *group, void *userData)
{
    const ECSIFrameContext *context = userData;

    if (arrlenu(group->panels) > 0)
    {
        ECSIPanel_Draw(group->panels[group->shown], context->renderer, context->nowTicks);
    }
}

/// @brief Puts a group's shown panel on screen. userData is the OS window's renderer.
static void ECSIFrames_ShowGroup(ECSINode *group, void *userData)
{
    if (arrlenu(group->panels) > 0)
    {
        ECSIPanel_Show(group->panels[group->shown], userData);
    }
}

/// @brief Puts an OS window's picture together from what the panels drew, without presenting it: the background, the panels' pixels, the core's interface, then the popups drawn inside the window.
static void ECSIFrames_Compose(ECSIOSWindow *osWindow)
{
    SDL_Color background = ECSILook_Get()->colors[ECSIColor_Background];
    SDL_SetRenderDrawColor(osWindow->renderer, background.r, background.g, background.b, background.a);
    SDL_RenderClear(osWindow->renderer);
    ECSILayout_ForEachGroup(ECSIWindow_RootOf(osWindow), ECSIFrames_ShowGroup, osWindow->renderer);
    ECSIDrawing_Draw(osWindow);
    ECSIPopupViews_ShowIn(osWindow);
    ECSIDialogViews_DrawLensIn(osWindow);
}

/// @brief Draws a frame of an OS window without presenting it. The layout is updated before.
static void ECSIFrames_DrawWindow(ECSIOSWindow *osWindow, u64 nowTicks)
{
    ECSIFrameContext context = {osWindow->renderer, nowTicks};

    // panels draw first, as their Draw may change a title, which the interface shows
    ECSIProfileStep step = ECSIProfile_SetStep(ECSIProfileStep_Panels);
    ECSILayout_SetFrozen(true);
    ECSILayout_ForEachGroup(ECSIWindow_RootOf(osWindow), ECSIFrames_DrawGroup, &context);
    ECSILayout_SetFrozen(false);
    (void)ECSIProfile_SetStep(ECSIProfileStep_Interface);
    ECSIFrames_Compose(osWindow);
    (void)ECSIProfile_SetStep(step);
}

/// @brief Sets the shortest time between frames: some drivers accept vsync but do not wait for it, so frames are limited a little above the rate that ecs.vsync asks for. A working vsync still sets the pace.
static void ECSIFrames_SetPace(void)
{
    const SDL_DisplayMode *mode = SDL_GetCurrentDisplayMode(SDL_GetDisplayForWindow(ECSIWindow_GetMain()->window));
    f32 rate = mode != nullptr && mode->refresh_rate > 0.0f ? mode->refresh_rate : OPENECS_FALLBACK_FRAME_RATE;
    f64 limit = (f64)rate * (f64)FRAMES.percent / 100.0 * (f64)OPENECS_FRAME_RATE_MARGIN;
    FRAMES.nanoseconds = FRAMES.percent == 0 ? 0 : (u64)((f64)SDL_NS_PER_SECOND / limit);
}

/// @brief Checks whether an OS window can be seen: it is neither hidden, minimized nor covered by other windows.
static bool ECSIFrames_IsVisible(const ECSIOSWindow *osWindow)
{
    return (SDL_GetWindowFlags(osWindow->window) & (SDL_WINDOW_HIDDEN | SDL_WINDOW_MINIMIZED | SDL_WINDOW_OCCLUDED)) == 0;
}

/// @brief Updates the layout and draws a frame of the OS windows that need one, without presenting them: every visible one after a request for a frame, which may come from a change
/// anywhere, and otherwise those whose panels or popups changed.
/// @param all Whether every shown window draws, so its picture can be read.
static void ECSIFrames_Draw(u64 nowTicks, bool all)
{
    ECSIFrames_SetPace();
    FRAMES.lastTicks = nowTicks;
    (void)ECSIProfile_SetStep(ECSIProfileStep_Layout);
    ECSIFrames_Sync();
    bool requested = ECSILayout_IsFrameRequested();
    ECSILayout_Update();

    // the popups are off the screen while the core waits for the user, also in the picture that a test takes then
    if (!ECSIDialogViews_IsWaiting())
    {
        ECSIPopupViews_Update();
    }

    usz count = 0;
    ECSIOSWindow *const *windows = ECSIWindow_GetAll(&count);

    for (usz i = 0; i < count; i++)
    {
        ECSIOSWindow *osWindow = windows[i];
        bool needed = requested || osWindow->changed || ECSILayout_RootWantsFrame(ECSIWindow_RootOf(osWindow));

        if (ECSIWindow_IsShown(osWindow) && (all || (needed && ECSIFrames_IsVisible(osWindow))))
        {
            ECSIFrames_DrawWindow(osWindow, nowTicks);
            osWindow->changed = true;
        }
    }
}

/// @brief Presents the frame of each OS window and popup window that drew one.
static void ECSIFrames_Present(void)
{
    (void)ECSIProfile_SetStep(ECSIProfileStep_Present);
    ECSIPopupViews_Present();
    usz count = 0;
    ECSIOSWindow *const *windows = ECSIWindow_GetAll(&count);

    for (usz i = 0; i < count; i++)
    {
        if (windows[i]->changed && ECSIWindow_IsShown(windows[i]))
        {
            SDL_RenderPresent(windows[i]->renderer);
        }

        windows[i]->changed = false;
    }
}

/// @brief Reads ecs.vsync and sets the main window's vsync. Also the Changed function of ecs.vsync.
static void ECSIFrames_ReadVsync(void *data)
{
    (void)data;

    // a headless run has no window to pace
    const ECSIOSWindow *main = ECSIWindow_GetMain();

    if (main == nullptr)
    {
        return;
    }

    SDL_Renderer *renderer = main->renderer;
    i64 percent = ECSValue_GetInteger(ECSSetting_Get("ecs.vsync"), 0);
    FRAMES.percent = percent;
    ECSILayout_RequestFrame();

    // on Wayland, the compositor shows whole frames already, and a window it hides gets no refreshes, so waiting for one would stop the program; the core limits the frame rate
    // elsewhere, a whole fraction of the refresh rate, such as 50%, lets the display wait for every second refresh; other rates wait for every refresh and are limited by the core
    if (percent == 0 || ECSIWindow_OnWayland())
    {
        SDL_SetRenderVSync(renderer, SDL_RENDERER_VSYNC_DISABLED);
    }
    else if (100 % percent != 0 || !SDL_SetRenderVSync(renderer, (int)(100 / percent)))
    {
        SDL_SetRenderVSync(renderer, 1);
    }
}

/// @brief Draws a frame while the user moves or resizes an OS window. On Windows, the system runs its own loop then, so the main loop waits until the user lets go; SDL sends an expose event
/// with data1 1 from that loop, which an event watch sees at once.
static bool SDLCALL ECSIFrames_WatchLiveResize(void *data, SDL_Event *event)
{
    (void)data;

    if (event->type != SDL_EVENT_WINDOW_EXPOSED || event->window.data1 != 1 || ECSIWindow_GetMain() == nullptr)
    {
        return true;
    }

    // the core waits for the user in a loop of its own, and draws only a dialog or a lens over the last frame
    if (ECSIDialogViews_IsWaiting())
    {
        ECSIFrames_RenderDialog();
    }
    else
    {
        ECSILayout_RequestFrame();
        ECSIFrames_Render(SDL_GetTicksNS());
    }

    return true;
}

/// @brief Draws a frame and reads what an OS window shows, before it is presented, because presenting may discard it. Present it after.
/// @param retScale Gets how many pixels of the picture a layout unit has.
/// @return The picture, to destroy with SDL_DestroySurface, or nullptr if there is no such window or it cannot be read.
static SDL_Surface *ECSIFrames_Read(usz number, f32 *retScale)
{
    ECSIFrames_Draw(SDL_GetTicksNS(), true);
    const ECSIOSWindow *osWindow = ECSIWindow_FindByNumber(number);
    *retScale = osWindow == nullptr ? 1.0f : SDL_GetWindowPixelDensity(osWindow->window);
    return osWindow == nullptr ? nullptr : SDL_RenderReadPixels(osWindow->renderer, nullptr);
}

#pragma endregion Drawing

#pragma endregion Source Only

SHUResult ECSIFrames_DeclareSettings(void)
{
    const ECSSettingDesc vsync = {
        .name = "ecs.vsync",
        .type = ECSSettingType_Integer,
        .description = "VSync rate as a percentage of display refresh (100 = full, 50 = half, 0 = off)",
        .min = 0.0,
        .max = 100.0,
        .Changed = ECSIFrames_ReadVsync,
    };

    return ECSISettings_DeclareCore(&vsync);
}

SHUResult ECSIFrames_Initialize(void)
{
    // the settings are in layout units, so the window shows as much at each ecs.scale
    f32 width = (f32)ECSValue_GetInteger(ECSSetting_Get("ecs.windowWidth"), 0) * ECSIPanels_GetScale();
    f32 height = (f32)ECSValue_GetInteger(ECSSetting_Get("ecs.windowHeight"), 0) * ECSIPanels_GetScale();

    if (!ECSILayout_IsHeadless() && ECSIFrames_OpenWindow(0, SDL_GetPrimaryDisplay(), width, height, 0) == nullptr)
    {
        return SHUResult_ErrInternal;
    }

    ECSIFrames_ReadVsync(nullptr);
    SDL_AddEventWatch(ECSIFrames_WatchLiveResize, nullptr);
    return SHUResult_Ok;
}

void ECSIFrames_Terminate(void)
{
    ECSIFrames_ForgetPicture();
    SDL_RemoveEventWatch(ECSIFrames_WatchLiveResize, nullptr);
    usz count = 0;
    (void)ECSIWindow_GetAll(&count);

    for (usz i = count; i > 0; i--)
    {
        ECSIFrames_CloseWindow(ECSIWindow_GetAll(&count)[i - 1]);
    }

    SDL_zero(FRAMES);
}

i32 ECSIFrames_GetWait(void)
{
    // a panel waiting to land wakes the loop when its wait ends
    i32 dropWait = ECSIPointer_GetDropWait();

    if (dropWait >= 0)
    {
        return dropWait;
    }

    // a sliding hint asks for the next frame, and a due tooltip for the one that shows it
    if (ECSITitleBar_IsHintSliding())
    {
        ECSILayout_RequestFrame();
    }

    i32 tooltipWait = ECSITitleBar_GetWait();

    if (!ECSILayout_WantsFrame() && !ECSIPopups_WantsFrame())
    {
        return tooltipWait;
    }

    // windows that cannot be seen are not drawn; showing one again asks for a frame
    usz count = 0;
    ECSIOSWindow *const *windows = ECSIWindow_GetAll(&count);
    bool visible = false;

    for (usz i = 0; i < count; i++)
    {
        visible = visible || ECSIFrames_IsVisible(windows[i]);
    }

    return visible ? ECSITimers_GetWaitUntil(FRAMES.lastTicks + FRAMES.nanoseconds) : -1;
}

void ECSIFrames_Render(u64 nowTicks)
{
    // a panel that no other OS window took pops out
    ECSIPointer_LandWaiting();
    ECSIFrames_Draw(nowTicks, false);
    ECSIFrames_Present();
}

void ECSIFrames_RenderAll(void)
{
    ECSIFrames_Draw(SDL_GetTicksNS(), true);
    ECSIFrames_Present();
}

void ECSIFrames_RenderDialog(void)
{
    if (!ECSIDialogViews_IsWaiting())
    {
        return;
    }

    ECSIOSWindow *dialogWindow = nullptr;

    if (ECSIDialogViews_Get(&dialogWindow) != nullptr && dialogWindow != nullptr)
    {
        dialogWindow->changed = true;
    }

    // a popup, such as the one that asks, is above its OS window, so it would cover the dialog; an open one shows again at the first frame after the answer
    ECSIPopups_HideAll();
    usz count = 0;
    ECSIOSWindow *const *windows = ECSIWindow_GetAll(&count);

    for (usz i = 0; i < count; i++)
    {
        if (windows[i]->changed && ECSIWindow_IsShown(windows[i]))
        {
            ECSIWindow_ReadSize(windows[i]);
            ECSIFrames_Compose(windows[i]);
            SDL_RenderPresent(windows[i]->renderer);
        }

        windows[i]->changed = false;
    }
}

SDL_Surface *ECSIFrames_ReadWindow(ECSIOSWindow *osWindow)
{
    SDL_assert(osWindow != nullptr);

    ECSIPopups_HideAll();
    ECSIWindow_ReadSize(osWindow);
    ECSIFrames_Compose(osWindow);
    osWindow->changed = true;
    return SDL_RenderReadPixels(osWindow->renderer, nullptr);
}

ECSIOSWindow *ECSIFrames_FindWindow(usz number)
{
    ECSIFrames_Sync();
    return ECSIWindow_FindByNumber(number);
}

SHUResult ECSIFrames_Screenshot(const char *path, usz number)
{
    SDL_assert(path != nullptr);

    f32 scale = 1.0f;
    SDL_Surface *picture = ECSIFrames_Read(number, &scale);
    bool saved = picture != nullptr && SDL_SavePNG(picture, path);

    if (!saved)
    {
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "Cannot save a screenshot of window %zu to '%s': %s", number, path, SDL_GetError());
    }

    SDL_DestroySurface(picture);
    ECSIFrames_Present();
    return saved ? SHUResult_Ok : SHUResult_ErrFile;
}

void ECSIFrames_ForgetPicture(void)
{
    SDL_DestroySurface(FRAMES.picture.pixels);
    SDL_zero(FRAMES.picture);
}

SHUResult ECSIFrames_ReadPixel(usz number, f32 x, f32 y, ECSColor *retColor)
{
    SDL_assert(retColor != nullptr);

    if (FRAMES.picture.pixels == nullptr || FRAMES.picture.number != number)
    {
        ECSIFrames_ForgetPicture();
        FRAMES.picture.pixels = ECSIFrames_Read(number, &FRAMES.picture.scale);
        FRAMES.picture.number = number;
        ECSIFrames_Present();
    }

    // a popup with a window of its own covers the OS window where it shows
    if (FRAMES.picture.pixels != nullptr && ECSIPopupViews_ReadPixel(number, x, y, retColor))
    {
        return SHUResult_Ok;
    }

    Uint8 red = 0;
    Uint8 green = 0;
    Uint8 blue = 0;
    Uint8 alpha = 0;
    f32 scale = FRAMES.picture.scale;
    bool read = FRAMES.picture.pixels != nullptr && SDL_ReadSurfacePixel(FRAMES.picture.pixels, (int)(x * scale), (int)(y * scale), &red, &green, &blue, &alpha);
    *retColor = ((ECSColor)alpha << 24) | ((ECSColor)red << 16) | ((ECSColor)green << 8) | blue;

    if (!read)
    {
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "Cannot read the pixel at %g, %g of window %zu: %s", (double)x, (double)y, number, SDL_GetError());
    }

    return read ? SHUResult_Ok : SHUResult_ErrBadData;
}
