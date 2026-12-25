#include "interface/Window.h"

#include "base/Log.h"

#include "SDL3/SDL.h"
#include "stb/stbSDL3.h"

#pragma region Source Only

/// @brief The GPU device that every OS window's renderer and every GPU panel shares. An offscreen renderer owns it, so it outlives the OS windows and the plugins, which release their GPU objects first.
typedef struct ECSIGpu
{
    bool asked;             // the device was asked for, so it is there, or cannot be made
    SDL_Renderer *owner;    // the offscreen GPU renderer that made the device
    SDL_GPUDevice *device;  // nullptr without a GPU renderer
    bool cannotPresentSaid; // the warning that an OS window cannot present on the GPU was logged
} ECSIGpu;

static struct
{
    ECSIOSWindow **windows;    // stb_ds array: the main window, then the pop-out windows
    ECSIOSWindow *eventWindow; // the OS window of the event being handled; the main window before the first
    ECSIGpu gpu;               // kept from ECSIWindow_Terminate to ECSIWindow_DestroyDevice
    char *title;               // of every OS window
    SDL_Surface *icon;         // of every OS window, from the preset's app.icon, or nullptr for the system's default
    bool iconRefusedSaid;      // the system took no window's icon, which is said once
    u64 raises;                // counts the OS windows' openings and focus changes, so the one in front is known (ECSIOSWindow.raised)
} WINDOW = {0};

/// @brief Gets the GPU device that every renderer and GPU panel shares, which it makes the first time. It comes from an offscreen renderer, which sets it up as SDL's GPU renderer needs it.
/// @return The device, or nullptr without a GPU renderer, which is said once.
static SDL_GPUDevice *ECSIWindow_GetDevice(void)
{
    if (WINDOW.gpu.asked)
    {
        return WINDOW.gpu.device;
    }

    WINDOW.gpu.asked = true;
    WINDOW.gpu.owner = SDL_CreateGPURenderer(nullptr, nullptr);
    WINDOW.gpu.device = WINDOW.gpu.owner == nullptr ? nullptr : SDL_GetGPURendererDevice(WINDOW.gpu.owner);

    if (WINDOW.gpu.device == nullptr)
    {
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "No GPU device (%s); GPU panels show placeholders.", SDL_GetError());
    }

    return WINDOW.gpu.device;
}

/// @brief Gives an OS window the tool's icon, if it has one (DESIGN 13.2).
static void ECSIWindow_ApplyIcon(ECSIOSWindow *osWindow)
{
    if (WINDOW.icon == nullptr || osWindow->iconGiven)
    {
        return;
    }

    osWindow->iconGiven = true;

    // said once and only for debugging: many Wayland compositors take no window's icon, and show the desktop entry's
    if (!SDL_SetWindowIcon(osWindow->window, WINDOW.icon) && !WINDOW.iconRefusedSaid)
    {
        SDL_LogDebug(SDL_LOG_CATEGORY_APPLICATION, "The system takes no window's icon (%s); it shows its own.", SDL_GetError());
        WINDOW.iconRefusedSaid = true;
    }
}

/// @brief Finds the first group's shown panel, for ECSIWindow_ShownPanelOf. userData is where the panel goes.
static void ECSIWindow_FindShownPanel(ECSINode *group, void *userData)
{
    ECSPanel *found = userData;

    if (*found == nullptr && arrlenu(group->panels) > 0 && group->panels[group->shown]->visible)
    {
        *found = group->panels[group->shown];
    }
}

#pragma endregion Source Only

SHUResult ECSIWindow_Initialize(const char *title)
{
    SDL_assert(title != nullptr);

    WINDOW.title = SDL_strdup(title);
    return WINDOW.title == nullptr ? SHUResult_ErrAllocation : SHUResult_Ok;
}

void ECSIWindow_Terminate(void)
{
    SDL_assert(arrlenu(WINDOW.windows) == 0);

    arrfree(WINDOW.windows);
    SDL_free(WINDOW.title);
    SDL_DestroySurface(WINDOW.icon);

    // the GPU device outlives the OS windows, as the plugins may still hold its objects
    ECSIGpu gpu = WINDOW.gpu;
    SDL_zero(WINDOW);
    WINDOW.gpu = gpu;
}

void ECSIWindow_DestroyDevice(void)
{
    if (WINDOW.gpu.owner != nullptr)
    {
        SDL_DestroyRenderer(WINDOW.gpu.owner);
    }

    SDL_zero(WINDOW.gpu);
}

void *ECSGpu_GetDevice(void)
{
    ECSILog_CheckMainThread(nullptr);

    return ECSIWindow_GetDevice();
}

void ECSIWindow_SetIcon(const char *path)
{
    SDL_assert(WINDOW.icon == nullptr);

    WINDOW.icon = path == nullptr ? nullptr : SDL_LoadPNG(path);

    if (path != nullptr && WINDOW.icon == nullptr)
    {
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "Cannot read the icon '%s' as a PNG; the windows show the system's default: %s", path, SDL_GetError());
    }

    for (usz i = 0; i < arrlenu(WINDOW.windows); i++)
    {
        ECSIWindow_ApplyIcon(WINDOW.windows[i]);
    }
}

bool ECSIWindow_GetIconSize(const ECSIOSWindow *osWindow, i32 *retWidth, i32 *retHeight)
{
    SDL_assert(osWindow != nullptr && retWidth != nullptr && retHeight != nullptr);

    const SDL_Surface *icon = osWindow->iconGiven ? WINDOW.icon : nullptr;
    *retWidth = icon == nullptr ? 0 : icon->w;
    *retHeight = icon == nullptr ? 0 : icon->h;
    return icon != nullptr;
}

ECSIOSWindow *ECSIWindow_Open(u32 rootID, i32 width, i32 height, SDL_WindowFlags flags)
{
    ECSIOSWindow *osWindow = SDL_calloc(1, sizeof(ECSIOSWindow));

    if (osWindow == nullptr)
    {
        return nullptr;
    }

    osWindow->rootID = rootID;
    osWindow->raised = ++WINDOW.raises;
    osWindow->window = SDL_CreateWindow(WINDOW.title, width, height, SDL_WINDOW_RESIZABLE | flags);

    if (osWindow->window == nullptr)
    {
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "Cannot open a window: %s", SDL_GetError());
        SDL_free(osWindow);
        return nullptr;
    }

    ECSIWindow_ApplyIcon(osWindow);
    osWindow->renderer = ECSIWindow_CreateRenderer(osWindow->window);

    if (osWindow->renderer == nullptr)
    {
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "Cannot create a renderer: %s", SDL_GetError());
        SDL_DestroyWindow(osWindow->window);
        SDL_free(osWindow);
        return nullptr;
    }

    ECSIWindow_ReadSize(osWindow);
    arrput(WINDOW.windows, osWindow);
    WINDOW.eventWindow = WINDOW.eventWindow == nullptr ? osWindow : WINDOW.eventWindow;
    return osWindow;
}

void ECSIWindow_Close(ECSIOSWindow *osWindow)
{
    SDL_assert(osWindow != nullptr);

    for (usz i = 0; i < arrlenu(WINDOW.windows); i++)
    {
        if (WINDOW.windows[i] == osWindow)
        {
            arrdel(WINDOW.windows, i);
            break;
        }
    }

    WINDOW.eventWindow = WINDOW.eventWindow == osWindow ? ECSIWindow_GetMain() : WINDOW.eventWindow;

    // the renderer frees the textures made with it, so the panels shown in this window must not keep them
    ECSPanel *panels = ECSILayout_GetPanels();

    for (usz i = 0; i < arrlenu(panels); i++)
    {
        if (panels[i]->texture != nullptr && SDL_GetRendererFromTexture(panels[i]->texture) == osWindow->renderer)
        {
            ECSIPanel_ReleaseTexture(panels[i]);
        }
    }

    arrfree(panels);
    SDL_DestroyRenderer(osWindow->renderer);
    SDL_DestroyWindow(osWindow->window);
    SDL_free(osWindow);
}

SDL_Renderer *ECSIWindow_CreateRenderer(SDL_Window *window)
{
    SDL_assert(window != nullptr);

    SDL_GPUDevice *device = ECSIWindow_GetDevice();
    SDL_Renderer *renderer = device != nullptr ? SDL_CreateGPURenderer(device, window) : nullptr;

    // said once: each popup is a transparent window, which SDL's GPU API cannot present to, so a tool would say it at every tooltip
    if (renderer == nullptr && device != nullptr && !WINDOW.gpu.cannotPresentSaid)
    {
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "The GPU cannot present to a window (%s); it uses SDL's default renderer, and shows copies of GPU panels.", SDL_GetError());
        WINDOW.gpu.cannotPresentSaid = true;
    }

    return renderer != nullptr ? renderer : SDL_CreateRenderer(window, nullptr);
}

const char *ECSIWindow_GetTitle(void)
{
    return WINDOW.title;
}

ECSIOSWindow *const *ECSIWindow_GetAll(usz *retCount)
{
    SDL_assert(retCount != nullptr);

    *retCount = arrlenu(WINDOW.windows);
    return WINDOW.windows;
}

ECSIOSWindow *ECSIWindow_GetMain(void)
{
    return arrlenu(WINDOW.windows) > 0 ? WINDOW.windows[0] : nullptr;
}

void ECSIWindow_ReadSize(ECSIOSWindow *osWindow)
{
    SDL_assert(osWindow != nullptr);

    int width = 0;
    int height = 0;
    SDL_GetWindowSize(osWindow->window, &width, &height);
    osWindow->width = (f32)width;
    osWindow->height = (f32)height;
}

ECSIRoot *ECSIWindow_RootOf(const ECSIOSWindow *osWindow)
{
    if (osWindow == nullptr)
    {
        return nullptr;
    }

    if (osWindow->rootID == 0)
    {
        usz count = 0;
        ECSIRoot *const *roots = ECSILayout_GetRoots(&count);
        return count > 0 ? roots[0] : nullptr;
    }

    bool shown = false;
    ECSIRoot *root = ECSILayout_FindRoot(osWindow->rootID, &shown);
    return shown ? root : nullptr;
}

ECSIOSWindow *ECSIWindow_FindByRoot(const ECSIRoot *root)
{
    for (usz i = 0; root != nullptr && i < arrlenu(WINDOW.windows); i++)
    {
        if (ECSIWindow_RootOf(WINDOW.windows[i]) == root)
        {
            return WINDOW.windows[i];
        }
    }

    return nullptr;
}

ECSIOSWindow *ECSIWindow_FindByPanel(ECSPanel panel)
{
    return ECSIWindow_FindByRoot(ECSILayout_RootOf(panel));
}

ECSIOSWindow *ECSIWindow_GetPanelWindow(ECSPanel panel)
{
    ECSIOSWindow *osWindow = ECSIWindow_FindByPanel(panel);
    return osWindow != nullptr ? osWindow : ECSIWindow_GetMain();
}

ECSIOSWindow *ECSIWindow_FindByID(SDL_WindowID id)
{
    for (usz i = 0; i < arrlenu(WINDOW.windows); i++)
    {
        if (SDL_GetWindowID(WINDOW.windows[i]->window) == id)
        {
            return WINDOW.windows[i];
        }
    }

    return ECSIWindow_GetMain();
}

ECSIOSWindow *ECSIWindow_FindByNumber(usz number)
{
    usz count = 0;
    ECSIRoot *const *roots = ECSILayout_GetRoots(&count);
    return number >= 1 && number <= count ? ECSIWindow_FindByRoot(roots[number - 1]) : nullptr;
}

usz ECSIWindow_NumberOf(const ECSIRoot *root)
{
    usz count = 0;
    ECSIRoot *const *roots = ECSILayout_GetRoots(&count);

    for (usz i = 0; root != nullptr && i < count; i++)
    {
        if (roots[i] == root)
        {
            return i + 1;
        }
    }

    return 0;
}

ECSPanel ECSIWindow_ShownPanelOf(const ECSIOSWindow *osWindow)
{
    ECSIRoot *root = ECSIWindow_RootOf(osWindow);
    ECSPanel focus = ECSILayout_GetFocus();
    ECSPanel panel = focus != nullptr && root != nullptr && ECSILayout_RootOf(focus) == root && focus->visible ? focus : nullptr;

    if (root != nullptr && panel == nullptr)
    {
        ECSILayout_ForEachGroup(root, ECSIWindow_FindShownPanel, &panel);
    }

    return panel;
}

void ECSPanel_GetPlace(ECSPanel panel, ECSPanelPlace *retPlace)
{
    ECSILog_CheckMainThread();
    ECSILog_Check(panel != nullptr && retPlace != nullptr);

    *retPlace = (ECSPanelPlace){0};
    ECSIOSWindow *osWindow = ECSIWindow_FindByPanel(panel);

    if (osWindow != nullptr && panel->visible)
    {
        *retPlace = (ECSPanelPlace){panel->x, panel->y, osWindow->width, osWindow->height};
    }
}

bool ECSIWindow_IsShown(const ECSIOSWindow *osWindow)
{
    SDL_assert(osWindow != nullptr);

    return (SDL_GetWindowFlags(osWindow->window) & SDL_WINDOW_HIDDEN) == 0 && ECSIWindow_RootOf(osWindow) != nullptr;
}

bool ECSIWindow_OnWayland(void)
{
    const char *driver = SDL_GetCurrentVideoDriver();
    return driver != nullptr && SDL_strcmp(driver, "wayland") == 0;
}

void ECSIWindow_Focused(ECSIOSWindow *osWindow)
{
    SDL_assert(osWindow != nullptr);

    osWindow->raised = ++WINDOW.raises;
}

void ECSIWindow_SetEventWindow(ECSIOSWindow *osWindow)
{
    WINDOW.eventWindow = osWindow;
}

ECSIOSWindow *ECSIWindow_GetEventWindow(void)
{
    return WINDOW.eventWindow;
}

ECSIOSWindow *ECSIWindow_FindAt(f32 x, f32 y, f32 *retX, f32 *retY)
{
    SDL_assert(retX != nullptr && retY != nullptr);

    ECSIOSWindow *eventWindow = WINDOW.eventWindow;
    *retX = x;
    *retY = y;

    // windows know their places on the screen, except on Wayland, where a point outside the event window falls in none
    if (eventWindow == nullptr || ECSIWindow_OnWayland())
    {
        return eventWindow == nullptr || ECSILayout_Contains((SDL_FRect){0.0f, 0.0f, eventWindow->width, eventWindow->height}, x, y) ? eventWindow : nullptr;
    }

    int eventX = 0;
    int eventY = 0;
    SDL_GetWindowPosition(eventWindow->window, &eventX, &eventY);
    ECSIOSWindow *front = nullptr;

    // where windows overlap, the one in front takes the point; SDL does not tell the windows' order, so the one that last opened or got the focus counts as in front
    for (usz i = 0; i < arrlenu(WINDOW.windows); i++)
    {
        ECSIOSWindow *osWindow = WINDOW.windows[i];
        int left = eventX;
        int top = eventY;

        if (!ECSIWindow_IsShown(osWindow) || (osWindow != eventWindow && !SDL_GetWindowPosition(osWindow->window, &left, &top)))
        {
            continue;
        }

        f32 localX = x + (f32)(eventX - left);
        f32 localY = y + (f32)(eventY - top);

        if (ECSILayout_Contains((SDL_FRect){0.0f, 0.0f, osWindow->width, osWindow->height}, localX, localY) && (front == nullptr || osWindow->raised > front->raised))
        {
            front = osWindow;
            *retX = localX;
            *retY = localY;
        }
    }

    return front;
}

ECSPanel ECSIWindow_PanelAt(f32 x, f32 y, f32 *retX, f32 *retY)
{
    SDL_assert(retX != nullptr && retY != nullptr);

    ECSIOSWindow *osWindow = ECSIWindow_FindAt(x, y, retX, retY);
    return ECSILayout_PanelAt(ECSIWindow_RootOf(osWindow), *retX, *retY);
}
