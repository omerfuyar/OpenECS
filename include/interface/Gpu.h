#pragma once

// Gpu: the GPU device that every OS window's renderer and every GPU panel shares, what plugins make on it, and their draws into GPU surfaces (DESIGN 5.5).

#include "OpenECS.h"

#include "SDL3/SDL_gpu.h"
#include "SDL3/SDL_render.h"

#pragma region Declarations

/// @brief What a GPU panel draws into. Zero before it is made.
typedef struct ECSIGpuTarget
{
    SDL_GPUTexture *color;       // the picture, ARGB8888, which the renderers sample; nullptr before it is made
    SDL_GPUTexture *depth;       // how near each pixel is, made by the first draw that asks for depth, or nullptr
    SDL_GPUTransferBuffer *copy; // where the picture is downloaded to, for a renderer without the device; else nullptr
    i32 width;                   // in pixels
    i32 height;
} ECSIGpuTarget;

/// @brief Gets the GPU device, which it makes the first time. It comes from an offscreen renderer, which sets it up as SDL's GPU renderer needs it.
/// @return The device, or nullptr without a GPU renderer, which is said once.
SDL_GPUDevice *ECSIGpu_GetDevice(void);

/// @brief Makes a target of a size, in place of the one it held.
/// @param target The target, whose picture has no pixels yet.
/// @param width The width in pixels, at least 1.
/// @param height The height in pixels, at least 1.
/// @param copied Whether a renderer without the device shows it, by ECSIGpu_CopyTarget.
/// @return false if it cannot be made, which is logged; the target is empty then.
bool ECSIGpu_MakeTarget(ECSIGpuTarget *target, i32 width, i32 height, bool copied);

/// @brief Frees a target's textures, and leaves it empty.
void ECSIGpu_ReleaseTarget(ECSIGpuTarget *target);

/// @brief Copies a target's picture into the texture of a renderer without the device: the GPU downloads it, which is waited for, and the renderer uploads it.
/// @param target A target that was made to be copied.
/// @param texture The renderer's texture, of the target's size, in ARGB8888.
void ECSIGpu_CopyTarget(const ECSIGpuTarget *target, SDL_Texture *texture);

/// @brief Lets plugins draw into a GPU surface, until ECSIGpu_EndSurface. One surface is drawn into at a time.
/// @param surface The surface that a Draw gets.
/// @param target What it draws into.
void ECSIGpu_BeginSurface(ECSSurface *surface, ECSIGpuTarget *target);

/// @brief Sends what was drawn into the surface to the GPU, before what the renderers do after.
void ECSIGpu_EndSurface(void);

/// @brief Frees what a plugin made on the GPU and did not free itself. Its Destroy ran.
void ECSIGpu_ForgetPlugin(ECSPlugin plugin);

/// @brief Destroys the GPU device, with what is left on it, after the OS windows and the plugins.
void ECSIGpu_Terminate(void);

#pragma endregion Declarations
