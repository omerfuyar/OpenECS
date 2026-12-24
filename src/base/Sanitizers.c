#if defined(DEBUG) && defined(__linux__)
#define _GNU_SOURCE // dlfcn.h's RTLD_NEXT; it comes before every header
#endif

#include "base/Sanitizers.h"

#include "OpenECS.h"

// MinGW has no sanitizers, so Windows builds keep the empty functions
#if defined(DEBUG) && defined(__linux__)

#include <dlfcn.h>
#include <sanitizer/lsan_interface.h>
#include <string.h>

#pragma region Source Only

/// @brief Whether a library that is closed is unloaded, as without the sanitizers.
static bool OPENECS_SANITIZERS_UNLOADS = false;

// the sanitizers look these functions up by name, and the libraries call dlclose, so the executable exports them
OPENECS_EXPORT const char *__asan_default_options(void);
OPENECS_EXPORT const char *__lsan_default_suppressions(void);
OPENECS_EXPORT int dlclose(void *handle);

const char *__asan_default_options(void)
{
    return "detect_leaks=1:strict_string_checks=1:check_initialization_order=1";
}

/// @brief Leaks inside the system libraries that SDL loads: graphics drivers, display servers, input methods and D-Bus, and SDL's own tray on D-Bus. They are not OpenECS's. The libraries are kept loaded, so their names can be matched.
const char *__lsan_default_suppressions(void)
{
    return "leak:libdbus-1.so\n"
           "leak:libX11.so\n"
           "leak:libXi.so\n"
           "leak:libxkbcommon.so\n"
           "leak:libwayland-client.so\n"
           "leak:libdecor\n"
           "leak:libEGL\n"
           "leak:libGLX\n"
           "leak:libGL.so\n"
           "leak:libGLdispatch.so\n"
           "leak:libgallium\n"
           "leak:libLLVM\n"
           "leak:_dri.so\n"
           "leak:libdrm\n"
           "leak:libvulkan\n"  // the loader and drivers such as libvulkan_radeon.so
           "leak:libVkLayer\n" // Vulkan layers, such as Mesa's device select
           "leak:libnvidia\n"
           "leak:libibus\n"
           "leak:libfcitx\n"
           "leak:libfontconfig.so\n"
           "leak:libasound.so\n" // audio systems, which plugins such as audio start
           "leak:libpulse\n"
           "leak:libpipewire\n"
           // drivers that SDL unloads before the check at exit; also matched by the SDL function that called them
           "leak:SDL_EGL_InitializeOffscreen\n"
           "leak:SDL_EGL_LoadLibrary\n"
           "leak:GL_RunCommandQueue\n"
           // SDL's tray on D-Bus frees neither a tray's D-Bus data nor its entries', where a tray host runs, such as a desktop's bar
           "leak:SDL_dbustray.c\n";
}

/// @brief Replaces the system's dlclose, as the executable's symbols come before the libraries': no library is unloaded until the program exits, but a disabled plugin's,
/// so a leak inside one is matched by its name. Graphics drivers are otherwise unloaded when SDL or Vulkan's loader is done with them, and their leaks would show an unknown module.
int dlclose(void *handle)
{
    if (!OPENECS_SANITIZERS_UNLOADS)
    {
        return 0;
    }

    void *symbol = dlsym(RTLD_NEXT, "dlclose");
    int (*Close)(void *handle) = nullptr;
    memcpy(&Close, &symbol, sizeof(Close));
    return Close == nullptr ? 0 : Close(handle);
}

#pragma endregion Source Only

void ECSISanitizers_SetUnloads(bool unloads)
{
    OPENECS_SANITIZERS_UNLOADS = unloads;
}

void ECSISanitizers_CheckLeaks(void)
{
    __lsan_do_leak_check();
}

#else

void ECSISanitizers_CheckLeaks(void)
{
}

void ECSISanitizers_SetUnloads(bool unloads)
{
    (void)unloads;
}

#endif
