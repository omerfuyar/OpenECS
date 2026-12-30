#pragma once

// Frames: the tool's frames (DESIGN 3.1): opening and closing the OS windows as the workspace's roots ask, drawing and presenting those that changed, how long until the next frame, and pictures of the windows for tests.

#include "interface/Window.h"

#pragma region Declarations

/// @brief Declares ecs.vsync, which ECSIFrames_Initialize reads.
/// @return SHUResult_Ok, SHUResult_ErrBadData if the core's settings file gives it no valid value, or SHUResult_ErrAllocation.
SHUWUR SHUResult ECSIFrames_DeclareSettings(void);

/// @brief Opens the main OS window, with the size that the settings give, unless this is a headless run.
/// @return SHUResult_Ok, or SHUResult_ErrInternal if the window cannot be opened, which is logged.
SHUWUR SHUResult ECSIFrames_Initialize(void);

/// @brief Closes every OS window, the pop-out windows first.
void ECSIFrames_Terminate(void);

/// @brief Gets how long the main loop may wait before a frame is due.
/// @return -1 if no frame is needed or no window can be seen, 0 if a frame is due, or the milliseconds until the frame limit allows the next one, a title bar's tooltip is due or a dragged panel's wait ends.
i32 ECSIFrames_GetWait(void);

/// @brief Draws the current workspace in its OS windows, those that changed and can be seen: panels first, then the core's own interface. Pop-out windows open, close, show and hide to match the workspace's roots.
/// @param nowTicks Current time in nanoseconds.
void ECSIFrames_Render(u64 nowTicks);

/// @brief Draws every shown OS window, so what each keeps of its last frame, such as the parts of its title bar, is what it shows now; for tests.
void ECSIFrames_RenderAll(void);

/// @brief Draws and presents the OS windows that changed while the core waits for the user, such as the one that shows a message dialog, from the panels' last pixels: no panel draws meanwhile.
void ECSIFrames_RenderDialog(void);

/// @brief Reads what an OS window shows, from the panels' last pixels and without popups, while the core waits for the user.
/// @return The picture, to destroy with SDL_DestroySurface, or nullptr if it cannot be read.
SDL_Surface *ECSIFrames_ReadWindow(ECSIOSWindow *osWindow);

/// @brief Finds an OS window of the current workspace by its number, for tests. A root made since the last frame gets its window first.
/// @param number The number, as ECSIWindow_FindByNumber counts them.
/// @return The window, or nullptr if there is none with that number.
ECSIOSWindow *ECSIFrames_FindWindow(usz number);

/// @brief Draws a frame and saves an OS window's picture as a PNG file, for tests.
/// @param path Path of the file.
/// @param number The OS window's number, as ECSIWindow_FindByNumber counts them.
/// @return SHUResult_Ok, or SHUResult_ErrFile if there is no such window, or the picture cannot be read or saved.
SHUWUR SHUResult ECSIFrames_Screenshot(const char *path, usz number);

/// @brief Draws a frame and reads one pixel of what an OS window shows, for tests. The frame's picture is kept, so the pixels that a test reads until it does anything else come from one frame, read once, until ECSIFrames_ForgetPicture.
/// @param number The OS window's number, as ECSIWindow_FindByNumber counts them.
/// @param x Position in the window's layout units.
/// @param y Position in the window's layout units.
/// @param retColor Gets the pixel, 0xAARRGGBB.
/// @return SHUResult_Ok, or SHUResult_ErrBadData if there is no such window or the position is outside it.
SHUWUR SHUResult ECSIFrames_ReadPixel(usz number, f32 x, f32 y, ECSColor *retColor);

/// @brief Lets the picture that ECSIFrames_ReadPixel kept go, so the next pixel is read from a new frame: when a test does anything else, or goes on after a wait.
void ECSIFrames_ForgetPicture(void);

#pragma endregion Declarations
