#pragma once

// Window: the OS windows: opening and closing them, their renderers and the GPU device that these share, their icon, and finding one by its root, its number or a point.

#include "interface/Layout.h"

#include "SDL3/SDL_render.h"
#include "SDL3/SDL_video.h"

#pragma region Declarations

/// @brief What a later module keeps in an OS window: a part of the title bar, a tab and a button of a card, as the last frame drew them, and what Drawing lays out and draws with.
typedef struct ECSIDrawnTitleItem ECSIDrawnTitleItem;
typedef struct ECSIDrawnTab ECSIDrawnTab;
typedef struct ECSIDrawnCardButton ECSIDrawnCardButton;
typedef struct ECSIDrawing ECSIDrawing;

/// @brief An OS window: the main window, or a pop-out window (DESIGN 6.10).
typedef struct ECSIOSWindow
{
    u32 rootID; // the pop-out root it shows; 0 for the main window, which shows the current workspace's main root
    SDL_Window *window;
    SDL_Renderer *renderer;
    f32 width; // in layout units
    f32 height;
    u64 raised;      // when it last opened or got the focus, counted across the OS windows; the highest is in front
    bool iconGiven;  // the core gave it the tool's icon; else it has the system's default
    bool framed;     // OpenECS draws its title bar and frame, not the system
    bool changed;    // what it shows changed, so it is drawn and presented in the next frame
    bool hintSlides; // the title bar's hint slid in its last frame, so frames follow
    ECSIDrawing *drawing;

    // what its last frame drew, which the pointer and the tests find; empty for what it did not draw
    ECSIDrawnTitleItem *titleItems; // stb_ds array
    ECSIDrawnTab *tabs;             // stb_ds array
    ECSIDrawnCardButton *cards;     // stb_ds array
    SDL_FRect grip;                 // the grip under the pointer
    SDL_FRect *dialogButtons;       // stb_ds array, in the order of the message dialog's buttons
    const char *dialogMessage;      // the message dialog's message, with a line break inside each word wider than its box
} ECSIOSWindow;

/// @brief Keeps the OS windows' title. The GPU device that every renderer and GPU panel shares comes with the first of them, or when a plugin asks for it first.
/// @param title Title of every OS window. Copied.
/// @return SHUResult_Ok, or SHUResult_ErrAllocation.
SHUWUR SHUResult ECSIWindow_Initialize(const char *title);

/// @brief Frees what the module holds, once every OS window is closed. The GPU device stays.
void ECSIWindow_Terminate(void);

/// @brief Destroys the GPU device, after the plugins that may hold its objects. ECSIWindow_Terminate leaves it, so it outlives the OS windows.
void ECSIWindow_DestroyDevice(void);

/// @brief Gives every OS window of the tool its icon, those open and those that open later (DESIGN 13.2). Called once.
/// @param path The PNG file of the preset's app.icon, or nullptr for none: the system's default icon.
void ECSIWindow_SetIcon(const char *path);

/// @brief Opens an OS window with its renderer, and adds it to the list.
/// @param rootID The pop-out root it shows, or 0 for the main window.
/// @param flags SDL's window flags; a pop-out window opens hidden, so it can be placed first.
/// @return The window, or nullptr if it cannot be opened; the reason is logged.
ECSIOSWindow *ECSIWindow_Open(u32 rootID, i32 width, i32 height, SDL_WindowFlags flags);

/// @brief Takes an OS window from the list, closes it and frees it. The later modules let go of it first.
void ECSIWindow_Close(ECSIOSWindow *osWindow);

/// @brief Creates a window's renderer: a GPU renderer on the shared GPU device, so all windows share one device; else SDL's default renderer.
/// The device stays without a window's GPU renderer, as when the GPU cannot present to the window: GPU panels draw on it, and that window shows copies (DESIGN 5.3).
/// @return The renderer, or nullptr if SDL fails.
SDL_Renderer *ECSIWindow_CreateRenderer(SDL_Window *window);

/// @brief Gets the title of every OS window, which is the tool's name.
/// @return The title, valid until ECSIWindow_Terminate.
const char *ECSIWindow_GetTitle(void);

/// @brief Gets the OS windows: the main window, then the pop-out windows, those of other workspaces too.
/// @param retCount Gets how many there are.
/// @return The windows, valid until one opens or closes.
ECSIOSWindow *const *ECSIWindow_GetAll(usz *retCount);

/// @brief Gets the main OS window.
/// @return The window, or nullptr when none is open.
ECSIOSWindow *ECSIWindow_GetMain(void);

/// @brief Reads the size of an OS window from the system.
void ECSIWindow_ReadSize(ECSIOSWindow *osWindow);

/// @brief Gets the root an OS window shows: the main window shows the current workspace's main root, and a pop-out window its own root while its workspace is current.
/// @param osWindow The window, or nullptr.
/// @return The root, or nullptr if the window shows none now.
ECSIRoot *ECSIWindow_RootOf(const ECSIOSWindow *osWindow);

/// @brief Finds the OS window that shows a root of the current workspace.
/// @return The window, or nullptr if none does.
ECSIOSWindow *ECSIWindow_FindByRoot(const ECSIRoot *root);

/// @brief Finds the OS window that shows a panel.
/// @param panel The panel, or nullptr.
/// @return The window, or nullptr if the panel is not in the current workspace.
ECSIOSWindow *ECSIWindow_FindByPanel(ECSPanel panel);

/// @brief Gets the OS window that shows a panel, for what needs one, such as its text input.
/// @param panel The panel, or nullptr.
/// @return The window, or the main window if the panel is not in the current workspace.
ECSIOSWindow *ECSIWindow_GetPanelWindow(ECSPanel panel);

/// @brief Finds an OS window by SDL's id.
/// @return The window; the main window if it is none of them, such as a popup's own window, or nullptr when none is open.
ECSIOSWindow *ECSIWindow_FindByID(SDL_WindowID id);

/// @brief Finds the OS window of the current workspace with a number: 1 for the main window, then the pop-out windows in the order of ECSILayout_GetRoots.
/// @return The window, or nullptr if there is none with that number.
ECSIOSWindow *ECSIWindow_FindByNumber(usz number);

/// @brief Gets the number of the OS window that shows a root, as ECSIWindow_FindByNumber counts them.
/// @param root The root, or nullptr.
/// @return The number, or 0 if the root is not in the current workspace.
usz ECSIWindow_NumberOf(const ECSIRoot *root);

/// @brief Gives a shown panel of an OS window, which a tooltip of the core's in it goes with: the focused one, or the first group's.
/// @param osWindow The window, or nullptr.
/// @return The panel, or nullptr if the window shows none.
ECSPanel ECSIWindow_ShownPanelOf(const ECSIOSWindow *osWindow);

/// @brief Checks whether an OS window is shown.
bool ECSIWindow_IsShown(const ECSIOSWindow *osWindow);

/// @brief Checks whether the windows are on Wayland, which never tells where a window is on the screen, and gives a hidden window no refreshes.
bool ECSIWindow_OnWayland(void);

/// @brief Notes that an OS window got the focus, so it counts as in front of the others when a dragged panel is over windows that overlap.
void ECSIWindow_Focused(ECSIOSWindow *osWindow);

/// @brief Chooses the OS window of the event being handled, the event window. The functions that take a point of it take positions in its layout units.
void ECSIWindow_SetEventWindow(ECSIOSWindow *osWindow);

/// @brief Gets the OS window of the event being handled.
/// @return The window, or nullptr when none is open.
ECSIOSWindow *ECSIWindow_GetEventWindow(void);

/// @brief Finds the shown OS window under a point of the event window: the event window itself, or another one that the point falls in on the screen.
/// @param x Horizontal position in layout units.
/// @param y Vertical position in layout units.
/// @param retX Gets the point's position in the found window.
/// @param retY Gets the point's position in the found window.
/// @return The OS window, or nullptr if the point is outside every one.
ECSIOSWindow *ECSIWindow_FindAt(f32 x, f32 y, f32 *retX, f32 *retY);

/// @brief Finds the visible panel under a point of the event window, or of another OS window that the point falls in on the screen.
/// @param x Horizontal position in layout units.
/// @param y Vertical position in layout units.
/// @param retX Gets the point's position in the OS window of the panel.
/// @param retY Gets the point's position in the OS window of the panel.
/// @return The panel, or nullptr.
ECSPanel ECSIWindow_PanelAt(f32 x, f32 y, f32 *retX, f32 *retY);

/// @brief Gives the size of the icon an OS window shows, for tests.
/// @param retWidth Gets the icon's width in pixels, or 0.
/// @param retHeight Gets its height, or 0.
/// @return true if the core gave the window the tool's icon; false if it has the system's default.
bool ECSIWindow_GetIconSize(const ECSIOSWindow *osWindow, i32 *retWidth, i32 *retHeight);

#pragma endregion Declarations
