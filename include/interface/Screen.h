#pragma once

// Screen: what a system lets the tool do with the whole screen, also outside its own windows (DESIGN 7.7): the user picks a colour there, or the tool reads its pixels.

#include "OpenECS.h"

#include "SDL3/SDL_surface.h"
#include "SDL3/SDL_video.h"

#pragma region Declarations

/// @brief How a pick of a colour with the system's own picker ended.
typedef enum ECSIScreenPick
{
    ECSIScreenPick_Picked = 0,
    ECSIScreenPick_Cancelled, // by the user
    ECSIScreenPick_Unable,    // the desktop has no picker
} ECSIScreenPick;

/// @brief Gets the end of a pick, on the main thread.
/// @param color The colour if it was picked, 0xAARRGGBB, opaque.
typedef void (*ECSIScreenPickFunction)(ECSIScreenPick pick, ECSColor color);

/// @brief Lets the user pick a colour of the screen with the system's own picker: on Linux, the desktop portal's. It does not wait. A pick that has not ended yet ends first, and its Done is not called.
/// @return SHUResult_Ok, SHUResult_ErrNotFound where no system picker can be asked, or SHUResult_ErrInternal.
SHUWUR SHUResult ECSIScreen_PickColor(ECSIScreenPickFunction Done);

/// @brief Ends the pick with the system's picker, if one waits. Its Done is not called.
void ECSIScreen_StopPick(void);

/// @brief Reads what a display shows, on Windows. Linux's desktops let no program do so without asking the user.
/// @return The picture in the display's pixels, to destroy with SDL_DestroySurface, or nullptr where it cannot be read.
SDL_Surface *ECSIScreen_ReadDisplay(SDL_DisplayID display);

#pragma endregion Declarations
