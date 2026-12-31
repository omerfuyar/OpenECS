#include "interface/Screen.h"

#include "runtime/Tasks.h"

#include "SDL3/SDL.h"

#if defined(SDL_PLATFORM_WINDOWS)
#include <windows.h>
// after windows.h, whose types it uses
#include <dwmapi.h>
#elif defined(SDL_PLATFORM_LINUX)
#include <errno.h>
#include <poll.h>
#include <sys/eventfd.h>
#include <unistd.h>
#endif

#pragma region Source Only

#if defined(SDL_PLATFORM_LINUX)
/// @brief The desktop portal, and where its answers come.
#define OPENECS_PORTAL_NAME "org.freedesktop.portal.Desktop"
#define OPENECS_PORTAL_PATH "/org/freedesktop/portal/desktop"
#define OPENECS_PORTAL_REQUEST "org.freedesktop.portal.Request"
#define OPENECS_PORTAL_TOKEN "openecs"

/// @brief An answer "cancelled" that comes sooner, in milliseconds, is no person's: it is how some portals say that they have no picker.
#define OPENECS_PORTAL_SOONEST 250

/// @brief Where libdbus reads or writes a message; it is larger than libdbus's own DBusMessageIter, which the core has no header of.
typedef struct ECSIDBusPlace
{
    alignas(16) u8 bytes[256];
} ECSIDBusPlace;

/// @brief Types of D-Bus messages and of the values in them, as libdbus names them.
typedef enum ECSIDBusType
{
    ECSIDBusType_Return = 2,
    ECSIDBusType_Error = 3,
    ECSIDBusType_Array = 'a',
    ECSIDBusType_Double = 'd',
    ECSIDBusType_Entry = 'e',
    ECSIDBusType_Struct = 'r',
    ECSIDBusType_Text = 's',
    ECSIDBusType_Number = 'u',
    ECSIDBusType_Variant = 'v',
} ECSIDBusType;

/// @brief The functions of libdbus, which is loaded when a colour is first picked: every desktop with a portal has it, and SDL uses it the same way.
static struct
{
    SDL_SharedObject *library;
    void *(*BusGetPrivate)(int bus, void *error);
    const char *(*BusGetUniqueName)(void *connection);
    void (*BusAddMatch)(void *connection, const char *rule, void *error);
    void (*ConnectionSetExitOnDisconnect)(void *connection, u32 exit);
    u32 (*ConnectionSend)(void *connection, void *message, u32 *serial);
    void (*ConnectionFlush)(void *connection);
    u32 (*ConnectionGetUnixFd)(void *connection, int *file);
    u32 (*ConnectionReadWrite)(void *connection, int milliseconds);
    void *(*ConnectionPopMessage)(void *connection);
    void (*ConnectionClose)(void *connection);
    void (*ConnectionUnref)(void *connection);
    void *(*MessageNewMethodCall)(const char *name, const char *path, const char *interface, const char *method);
    void (*MessageUnref)(void *message);
    int (*MessageGetType)(void *message);
    u32 (*MessageGetReplySerial)(void *message);
    const char *(*MessageGetPath)(void *message);
    u32 (*MessageIsSignal)(void *message, const char *interface, const char *name);
    void (*MessageIterInitAppend)(void *message, ECSIDBusPlace *place);
    u32 (*MessageIterAppendBasic)(ECSIDBusPlace *place, int type, const void *value);
    u32 (*MessageIterOpenContainer)(ECSIDBusPlace *place, int type, const char *contents, ECSIDBusPlace *inside);
    u32 (*MessageIterCloseContainer)(ECSIDBusPlace *place, ECSIDBusPlace *inside);
    u32 (*MessageIterInit)(void *message, ECSIDBusPlace *place);
    int (*MessageIterGetArgType)(ECSIDBusPlace *place);
    void (*MessageIterGetBasic)(ECSIDBusPlace *place, void *value);
    void (*MessageIterRecurse)(ECSIDBusPlace *place, ECSIDBusPlace *inside);
    u32 (*MessageIterNext)(ECSIDBusPlace *place);
} DBUS = {0};

/// @brief The pick that waits for the desktop portal, on a thread of its own.
static struct
{
    SDL_Thread *thread;
    int wake; // what the thread waits for beside the portal: a write ends it
    ECSIScreenPickFunction Done;
    ECSIScreenPick pick; // the thread's answer, once answered is 1
    ECSColor color;
    SDL_AtomicInt answered;
} SCREEN = {0};

/// @brief Loads libdbus, once.
static bool ECSIScreen_LoadDBus(void)
{
    if (DBUS.library != nullptr)
    {
        return true;
    }

    const struct
    {
        const char *name;
        void *function; // where its pointer goes
    } functions[] = {
        {"dbus_bus_get_private", (void *)&DBUS.BusGetPrivate},
        {"dbus_bus_get_unique_name", (void *)&DBUS.BusGetUniqueName},
        {"dbus_bus_add_match", (void *)&DBUS.BusAddMatch},
        {"dbus_connection_set_exit_on_disconnect", (void *)&DBUS.ConnectionSetExitOnDisconnect},
        {"dbus_connection_send", (void *)&DBUS.ConnectionSend},
        {"dbus_connection_flush", (void *)&DBUS.ConnectionFlush},
        {"dbus_connection_get_unix_fd", (void *)&DBUS.ConnectionGetUnixFd},
        {"dbus_connection_read_write", (void *)&DBUS.ConnectionReadWrite},
        {"dbus_connection_pop_message", (void *)&DBUS.ConnectionPopMessage},
        {"dbus_connection_close", (void *)&DBUS.ConnectionClose},
        {"dbus_connection_unref", (void *)&DBUS.ConnectionUnref},
        {"dbus_message_new_method_call", (void *)&DBUS.MessageNewMethodCall},
        {"dbus_message_unref", (void *)&DBUS.MessageUnref},
        {"dbus_message_get_type", (void *)&DBUS.MessageGetType},
        {"dbus_message_get_reply_serial", (void *)&DBUS.MessageGetReplySerial},
        {"dbus_message_get_path", (void *)&DBUS.MessageGetPath},
        {"dbus_message_is_signal", (void *)&DBUS.MessageIsSignal},
        {"dbus_message_iter_init_append", (void *)&DBUS.MessageIterInitAppend},
        {"dbus_message_iter_append_basic", (void *)&DBUS.MessageIterAppendBasic},
        {"dbus_message_iter_open_container", (void *)&DBUS.MessageIterOpenContainer},
        {"dbus_message_iter_close_container", (void *)&DBUS.MessageIterCloseContainer},
        {"dbus_message_iter_init", (void *)&DBUS.MessageIterInit},
        {"dbus_message_iter_get_arg_type", (void *)&DBUS.MessageIterGetArgType},
        {"dbus_message_iter_get_basic", (void *)&DBUS.MessageIterGetBasic},
        {"dbus_message_iter_recurse", (void *)&DBUS.MessageIterRecurse},
        {"dbus_message_iter_next", (void *)&DBUS.MessageIterNext},
    };

    SDL_SharedObject *library = SDL_LoadObject("libdbus-1.so.3");

    for (usz i = 0; library != nullptr && i < SDL_arraysize(functions); i++)
    {
        SDL_FunctionPointer function = SDL_LoadFunction(library, functions[i].name);
        SDL_memcpy(functions[i].function, &function, sizeof(function));

        if (function == nullptr)
        {
            SDL_UnloadObject(library);
            library = nullptr;
        }
    }

    DBUS.library = library;
    return library != nullptr;
}

/// @brief Makes the call that asks the portal for a colour, with the token that names its answer.
/// @return The message, or nullptr without memory for it.
static void *ECSIScreen_MakeCall(void)
{
    void *message = DBUS.MessageNewMethodCall(OPENECS_PORTAL_NAME, OPENECS_PORTAL_PATH, "org.freedesktop.portal.Screenshot", "PickColor");

    if (message == nullptr)
    {
        return nullptr;
    }

    const char *parent = "";
    const char *key = "handle_token";
    const char *token = OPENECS_PORTAL_TOKEN;
    ECSIDBusPlace arguments;
    ECSIDBusPlace options;
    ECSIDBusPlace entry;
    ECSIDBusPlace value;
    DBUS.MessageIterInitAppend(message, &arguments);

    // each fails only without memory, which leaves the message of no use
    bool made = DBUS.MessageIterAppendBasic(&arguments, ECSIDBusType_Text, (const void *)&parent) != 0 && DBUS.MessageIterOpenContainer(&arguments, ECSIDBusType_Array, "{sv}", &options) != 0;
    made = made && DBUS.MessageIterOpenContainer(&options, ECSIDBusType_Entry, nullptr, &entry) != 0 && DBUS.MessageIterAppendBasic(&entry, ECSIDBusType_Text, (const void *)&key) != 0;
    made = made && DBUS.MessageIterOpenContainer(&entry, ECSIDBusType_Variant, "s", &value) != 0 && DBUS.MessageIterAppendBasic(&value, ECSIDBusType_Text, (const void *)&token) != 0;
    made = made && DBUS.MessageIterCloseContainer(&entry, &value) != 0 && DBUS.MessageIterCloseContainer(&options, &entry) != 0 && DBUS.MessageIterCloseContainer(&arguments, &options) != 0;

    if (!made)
    {
        DBUS.MessageUnref(message);
        return nullptr;
    }

    return message;
}

/// @brief Reads the colour of the portal's answer: three numbers from 0 to 1.
/// @param place At the value of the answer's "color".
/// @return false if the value is no colour.
static bool ECSIScreen_ReadColor(ECSIDBusPlace *place, ECSColor *retColor)
{
    ECSIDBusPlace value;
    ECSIDBusPlace part;

    // libdbus ends the program when it is asked for what is not there, so each type is checked before it is read
    if (DBUS.MessageIterGetArgType(place) != ECSIDBusType_Variant)
    {
        return false;
    }

    DBUS.MessageIterRecurse(place, &value);

    if (DBUS.MessageIterGetArgType(&value) != ECSIDBusType_Struct)
    {
        return false;
    }

    DBUS.MessageIterRecurse(&value, &part);
    ECSColor color = 0xFF;

    for (usz i = 0; i < 3; i++)
    {
        f64 number = 0.0;

        if (DBUS.MessageIterGetArgType(&part) != ECSIDBusType_Double)
        {
            return false;
        }

        DBUS.MessageIterGetBasic(&part, &number);
        DBUS.MessageIterNext(&part);
        color = (color << 8) | (u32)SDL_lround(SDL_clamp(number, 0.0, 1.0) * 255.0);
    }

    *retColor = color;
    return true;
}

/// @brief Reads the portal's answer: how the pick ended, 0 for a colour and 1 for the user's cancel, and a table with the colour.
static ECSIScreenPick ECSIScreen_ReadAnswer(void *message, ECSColor *retColor)
{
    ECSIDBusPlace arguments;
    ECSIDBusPlace results;
    u32 response = 2;

    if (!DBUS.MessageIterInit(message, &arguments) || DBUS.MessageIterGetArgType(&arguments) != ECSIDBusType_Number)
    {
        return ECSIScreenPick_Unable;
    }

    DBUS.MessageIterGetBasic(&arguments, &response);

    if (response != 0)
    {
        return response == 1 ? ECSIScreenPick_Cancelled : ECSIScreenPick_Unable;
    }

    if (!DBUS.MessageIterNext(&arguments) || DBUS.MessageIterGetArgType(&arguments) != ECSIDBusType_Array)
    {
        return ECSIScreenPick_Unable;
    }

    DBUS.MessageIterRecurse(&arguments, &results);

    for (; DBUS.MessageIterGetArgType(&results) == ECSIDBusType_Entry; DBUS.MessageIterNext(&results))
    {
        ECSIDBusPlace entry;
        const char *name = "";
        DBUS.MessageIterRecurse(&results, &entry);

        if (DBUS.MessageIterGetArgType(&entry) != ECSIDBusType_Text)
        {
            return ECSIScreenPick_Unable;
        }

        DBUS.MessageIterGetBasic(&entry, (void *)&name);

        if (SDL_strcmp(name, "color") == 0 && DBUS.MessageIterNext(&entry) && ECSIScreen_ReadColor(&entry, retColor))
        {
            return ECSIScreenPick_Picked;
        }
    }

    return ECSIScreenPick_Unable;
}

/// @brief What the portal is waited for with.
typedef struct ECSIPortalCall
{
    void *connection;
    u32 serial;    // the call's
    char *path;    // of the request, whose signal is the answer
    u64 started;   // when it was sent, and then when the portal took it, which may tell so only after its answer
    bool answered; // pick and color are the answer
    ECSIScreenPick pick;
    ECSColor color;
} ECSIPortalCall;

/// @brief Handles a message that came while the portal is waited for.
static void ECSIScreen_HandleMessage(ECSIPortalCall *call, void *message)
{
    int type = DBUS.MessageGetType(message);

    if (type == ECSIDBusType_Error && DBUS.MessageGetReplySerial(message) == call->serial)
    {
        call->pick = ECSIScreenPick_Unable;
        call->answered = true;
        return;
    }

    if (type == ECSIDBusType_Return && DBUS.MessageGetReplySerial(message) == call->serial)
    {
        call->started = SDL_GetTicks();
        return;
    }

    const char *path = DBUS.MessageGetPath(message);

    if (!DBUS.MessageIsSignal(message, OPENECS_PORTAL_REQUEST, "Response") || path == nullptr || SDL_strcmp(path, call->path) != 0)
    {
        return;
    }

    call->pick = ECSIScreen_ReadAnswer(message, &call->color);
    call->answered = true;

    if (call->pick == ECSIScreenPick_Cancelled && SDL_GetTicks() - call->started < OPENECS_PORTAL_SOONEST)
    {
        call->pick = ECSIScreenPick_Unable;
    }
}

/// @brief Waits for the portal's answer, or for the end of the pick.
static void ECSIScreen_WaitForPortal(ECSIPortalCall *call)
{
    struct pollfd waits[2] = {{.fd = -1, .events = POLLIN}, {.fd = SCREEN.wake, .events = POLLIN}};

    if (!DBUS.ConnectionGetUnixFd(call->connection, &waits[0].fd))
    {
        return;
    }

    bool connected = true;

    while (connected && !call->answered)
    {
        connected = DBUS.ConnectionReadWrite(call->connection, 0) != 0;

        for (void *message = DBUS.ConnectionPopMessage(call->connection); message != nullptr; message = DBUS.ConnectionPopMessage(call->connection))
        {
            if (!call->answered)
            {
                ECSIScreen_HandleMessage(call, message);
            }

            DBUS.MessageUnref(message);
        }

        if (connected && !call->answered && ((poll(waits, 2, -1) < 0 && errno != EINTR) || waits[1].revents != 0))
        {
            return;
        }
    }
}

/// @brief Gives the path of the request that a call with the core's token makes: the portal names it by the connection, as in "/org/freedesktop/portal/desktop/request/1_42/openecs".
static char *ECSIScreen_GetRequestPath(void *connection)
{
    const char *unique = DBUS.BusGetUniqueName(connection);
    char *name = unique == nullptr || unique[0] != ':' ? nullptr : SDL_strdup(unique + 1);
    char *path = nullptr;

    if (name == nullptr)
    {
        return nullptr;
    }

    for (char *character = name; *character != '\0'; character++)
    {
        *character = *character == '.' ? '_' : *character;
    }

    if (SDL_asprintf(&path, OPENECS_PORTAL_PATH "/request/%s/" OPENECS_PORTAL_TOKEN, name) < 0)
    {
        path = nullptr;
    }

    SDL_free(name);
    return path;
}

/// @brief Asks the portal for a colour on a connection, and waits for its answer.
static void ECSIScreen_CallPortal(ECSIPortalCall *call)
{
    char *rule = nullptr;
    void *message = nullptr;
    call->path = ECSIScreen_GetRequestPath(call->connection);

    if (call->path != nullptr && SDL_asprintf(&rule, "type='signal',interface='" OPENECS_PORTAL_REQUEST "',path='%s'", call->path) >= 0)
    {
        // the answer is asked for before the call, so it cannot come too early
        DBUS.BusAddMatch(call->connection, rule, nullptr);
        message = ECSIScreen_MakeCall();
        SDL_free(rule);
    }

    call->started = SDL_GetTicks();

    if (message != nullptr && DBUS.ConnectionSend(call->connection, message, &call->serial))
    {
        DBUS.ConnectionFlush(call->connection);
        ECSIScreen_WaitForPortal(call);
    }

    if (message != nullptr)
    {
        DBUS.MessageUnref(message);
    }

    SDL_free(call->path);
}

/// @brief Tells who asked for a colour how the pick ended.
static void ECSIScreen_FinishPick(void *data)
{
    (void)data;

    // the pick was ended meanwhile, and another one may wait
    if (SCREEN.thread == nullptr || SDL_GetAtomicInt(&SCREEN.answered) == 0)
    {
        return;
    }

    ECSIScreenPickFunction Done = SCREEN.Done;
    ECSIScreen_StopPick();
    Done(SCREEN.pick, SCREEN.color);
}

/// @brief The thread that waits for the portal. The connection is its own, so closing it ends a request that nobody waits for.
static int SDLCALL ECSIScreen_AskPortal(void *data)
{
    (void)data;
    ECSIPortalCall call = {.connection = DBUS.BusGetPrivate(0, nullptr), .pick = ECSIScreenPick_Unable};

    if (call.connection != nullptr)
    {
        DBUS.ConnectionSetExitOnDisconnect(call.connection, 0);
        ECSIScreen_CallPortal(&call);
        DBUS.ConnectionClose(call.connection);
        DBUS.ConnectionUnref(call.connection);
    }

    SCREEN.pick = call.pick;
    SCREEN.color = call.color;
    SDL_SetAtomicInt(&SCREEN.answered, 1);
    ECSITasks_RunOnMainThread(ECSIScreen_FinishPick, nullptr);
    return 0;
}
#endif

#pragma endregion Source Only

#if defined(SDL_PLATFORM_LINUX)
SHUResult ECSIScreen_PickColor(ECSIScreenPickFunction Done)
{
    SDL_assert(SDL_IsMainThread() && Done != nullptr);

    ECSIScreen_StopPick();

    if (!ECSIScreen_LoadDBus())
    {
        return SHUResult_ErrNotFound;
    }

    SCREEN.wake = eventfd(0, EFD_CLOEXEC);

    if (SCREEN.wake < 0)
    {
        return SHUResult_ErrInternal;
    }

    SCREEN.Done = Done;
    SDL_SetAtomicInt(&SCREEN.answered, 0);
    SCREEN.thread = SDL_CreateThread(ECSIScreen_AskPortal, "OpenECS portal", nullptr);

    if (SCREEN.thread == nullptr)
    {
        close(SCREEN.wake);
        return SHUResult_ErrInternal;
    }

    return SHUResult_Ok;
}

void ECSIScreen_StopPick(void)
{
    if (SCREEN.thread == nullptr)
    {
        return;
    }

    u64 one = 1;
    (void)!write(SCREEN.wake, &one, sizeof(one));
    SDL_WaitThread(SCREEN.thread, nullptr);
    close(SCREEN.wake);
    SCREEN.thread = nullptr;
    SCREEN.Done = nullptr;
}
#else
SHUResult ECSIScreen_PickColor(ECSIScreenPickFunction Done)
{
    (void)Done;
    return SHUResult_ErrNotFound;
}

void ECSIScreen_StopPick(void)
{
}
#endif

#if defined(SDL_PLATFORM_WINDOWS)
SDL_Surface *ECSIScreen_ReadDisplay(SDL_DisplayID display)
{
    SDL_Rect bounds = {0};

    // where a window is, and how large a display is, are in pixels on Windows
    if (!SDL_GetDisplayBounds(display, &bounds))
    {
        return nullptr;
    }

    // the desktop shows what the tool drew last, such as without a popup that closed
    DwmFlush();
    BITMAPINFO info = {.bmiHeader = {.biSize = sizeof(BITMAPINFOHEADER), .biWidth = bounds.w, .biHeight = -bounds.h, .biPlanes = 1, .biBitCount = 32, .biCompression = BI_RGB}};
    void *pixels = nullptr;
    HDC screen = GetDC(nullptr);
    HDC memory = CreateCompatibleDC(screen);
    HBITMAP bitmap = CreateDIBSection(screen, &info, DIB_RGB_COLORS, &pixels, nullptr, 0);
    SDL_Surface *picture = nullptr;

    if (memory != nullptr && bitmap != nullptr)
    {
        HGDIOBJ before = SelectObject(memory, bitmap);

        if (BitBlt(memory, 0, 0, bounds.w, bounds.h, screen, bounds.x, bounds.y, SRCCOPY | CAPTUREBLT))
        {
            GdiFlush();
            SDL_Surface *read = SDL_CreateSurfaceFrom(bounds.w, bounds.h, SDL_PIXELFORMAT_XRGB8888, pixels, bounds.w * 4);
            picture = SDL_DuplicateSurface(read);
            SDL_DestroySurface(read);
        }

        SelectObject(memory, before);
    }

    DeleteObject(bitmap);
    DeleteDC(memory);
    ReleaseDC(nullptr, screen);
    return picture;
}
#else
SDL_Surface *ECSIScreen_ReadDisplay(SDL_DisplayID display)
{
    (void)display;
    return nullptr;
}
#endif
