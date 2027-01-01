#include "app/Test.h"
#include "base/Keyboard.h"
#include "base/Lua.h"
#include "base/Paths.h"
#include "base/Timers.h"
#include "interface/Cards.h"
#include "interface/DialogViews.h"
#include "interface/Dialogs.h"
#include "interface/Frames.h"
#include "interface/Input.h"
#include "interface/Layout.h"
#include "interface/Menus.h"
#include "interface/Panels.h"
#include "interface/PopupViews.h"
#include "interface/Popups.h"
#include "interface/TitleBar.h"
#include "interface/Tooltips.h"
#include "interface/Window.h"
#include "runtime/Plugins.h"
#include "runtime/Services.h"
#include "runtime/Settings.h"

#include "lua/compat-5.3.h"

#include "SDL3/SDL.h"
#include "stb/stbSDL3.h"

#pragma region Source Only

/// @brief Preset of a test that names none.
#define OPENECS_TEST_PRESET "launcher"
/// @brief Pointer moves that test.drag makes between its press and its release.
#define OPENECS_TEST_DRAG_STEPS 4
/// @brief How long test.waitUntil waits at most, in nanoseconds, before it asks a function again that let the program run itself.
#define OPENECS_TEST_ASK_AGAIN SDL_MS_TO_NS(10)

static struct
{
    lua_State *thread;          // the coroutine of the test's run function, or nullptr when no test runs
    int threadReference;        // registry reference that keeps the coroutine alive
    bool started;               // false until the run function is first resumed
    int yielded;                // the values the test's step yielded, which its function gives back when the test goes on
    u64 steps;                  // how often the test went on
    bool failed;                // true when the test failed
    bool resuming;              // the test's own code runs, so a dialog it opens cannot wait for it
    bool ended;                 // the test has ended, so the program stops, even when it ended while a dialog waited
    SDL_Event *events;          // input events the test sent; one goes to the loop in each pass
    SDL_Keymod *eventModifiers; // stb_ds array of the modifiers held during each event, set before it goes to the loop
    SDL_Keymod held;            // modifiers held during the pointer events being sent
    usz nextEvent;              // index of the next event to send
    u64 resumeTicks;            // when the test goes on after test.wait, in nanoseconds
    u64 untilTicks;             // while test.waitUntil waits, when it gives up, in nanoseconds; the test goes on after every pass until then. 0 otherwise
    usz window;                 // the OS window that input events go to, as ECSIWindow_FindByNumber counts them; 0 before test.window chooses one, which is the main window
    f32 pointerX;               // the pointer's last position
    f32 pointerY;
    f64 clock;      // the test's own seconds, which only test.wait moves on, so its clicks count alike on every computer
    f64 pressClock; // the clock at the last press
    f32 pressX;     // where the last press was
    f32 pressY;
    u8 pressButton;                 // the last press's button, 0 before the first
    u8 pressClicks;                 // how many presses in a row the last one made, as the system counts them
    SDL_MouseButtonFlags buttons;   // the buttons held
    SDL_MouseButtonFlags delivered; // the buttons held in the events delivered so far
    SDL_WindowID grabID;            // the window that got the press while buttons are held, as the system keeps the pointer there; 0 for the event's own
    f32 grabX;                      // where that window shows in the event's own, so positions move into it
    f32 grabY;
    SDL_Point *sizes;        // stb_ds array of each OS window's size when the test last went on
    bool externalDrag;       // true while test.dropOver is active before test.dropLeave/dropFiles/dropText
    char **files;            // stb_ds array of the paths that the test's files field names
    char **keptTexts;        // stb_ds array of the files and texts the test drops or types, kept until it ends because their events point to them
    char *presets;           // the folder that the test's presets field names, ending with a separator, or nullptr
    ECSValue *opened;        // the presets that its opened field gives, by name or full path, each with its time, or nullptr
    char *session;           // the session that the test's session field names, which the test starts from in place of its preset, or nullptr
    char **misuses;          // stb_ds array of the misuses that test.misuses did not take; the test fails on them
    bool collecting;         // a test runs, so misuses are kept
    SDL_SpinLock misuseLock; // guards misuses and collecting, as a misuse comes from any thread
} TEST = {0};

/// @brief The functions of the test table that are written in Lua, which the chunk adds to the table it is given:
/// test.match compares by contents and names the path of the first difference; test.choose runs a menu's entry with the keys, as the user does.
static const char OPENECS_TEST_LUA[] =
    "local test, clock, steps, pass = ...\n"
    "local format = string.format\n"
    "local function show(value)\n"
    "  if type(value) == 'string' then return format('%q', value) end\n"
    "  if type(value) == 'table' then return 'a table' end\n"
    "  return tostring(value)\n"
    "end\n"
    "local function path(base, key)\n"
    "  if type(key) == 'string' and key:match('^[%a_][%w_]*$') then return base == '' and key or base .. '.' .. key end\n"
    "  return base .. '[' .. (type(key) == 'string' and format('%q', key) or tostring(key)) .. ']'\n"
    "end\n"
    "local function compare(actual, expected, at)\n"
    "  local name = at == '' and 'the value' or at\n"
    "  if type(expected) ~= 'table' then\n"
    "    if actual ~= expected then return format('%s: expected %s, got %s', name, show(expected), show(actual)) end\n"
    "  elseif type(actual) ~= 'table' then return format('%s: expected a table, got %s', name, show(actual))\n"
    "  elseif #actual ~= #expected then return format('%s: expected %d items, got %d', name, #expected, #actual)\n"
    "  else\n"
    "    for key, value in pairs(expected) do\n"
    "      local difference = compare(actual[key], value, path(at, key))\n"
    "      if difference then return difference end\n"
    "    end\n"
    "  end\n"
    "end\n"
    "function test.match(actual, expected, message)\n"
    "  local difference = compare(actual, expected, '')\n"
    "  if difference then error((message and message .. ': ' or '') .. difference, 2) end\n"
    "end\n"
    "local function find(label)\n"
    "  for index, entry in ipairs(test.menu() or {}) do\n"
    "    if entry.label == label then return index, entry end\n"
    "  end\n"
    "end\n"
    "function test.choose(label)\n"
    "  if type(label) ~= 'string' then error('test.choose takes the label of an entry', 2) end\n"
    "  local entries = test.menu()\n"
    "  if entries == nil then error(format('no menu is open to choose %q', label), 2) end\n"
    "  local index, entry = find(label)\n"
    "  if index == nil then\n"
    "    local labels = {}\n"
    "    for i, other in ipairs(entries) do labels[i] = format('%q', other.label) end\n"
    "    error(format('the menu has no entry %q; it has %s', label, table.concat(labels, ', ')), 2)\n"
    "  end\n"
    "  if not entry.enabled then error(format('the entry %q is not enabled', label), 2) end\n"
    "  for _ = 0, #entries do\n"
    "    if entry.chosen then\n"
    "      test.key('Return')\n"
    "      return\n"
    "    end\n"
    "    test.key('Down')\n"
    "    index, entry = find(label)\n"
    "    if index == nil then error(format('the entry %q went away', label), 2) end\n"
    "  end\n"
    "  error(format('Down does not reach the entry %q', label), 2)\n"
    "end\n"
    "function test.waitUntil(done, seconds, message)\n"
    "  if type(done) ~= 'function' then error('test.waitUntil takes a function', 2) end\n"
    "  seconds = seconds or 10\n"
    "  if type(seconds) ~= 'number' or seconds < 0 then error('test.waitUntil takes seconds that are not negative', 2) end\n"
    "  local deadline, asked = clock() + seconds, steps()\n"
    "  local value = done()\n"
    "  while not value do\n"
    "    if clock() >= deadline then\n"
    "      error(format('%swaited %g seconds in vain', message and message .. ': ' or '', seconds), 2)\n"
    "    end\n"
    "    pass(deadline, steps() ~= asked)\n"
    "    asked = steps()\n"
    "    value = done()\n"
    "  end\n"
    "  return value\n"
    "end\n";

/// @brief Makes an event of the type with every other field zero: a union's initializer sets only the member it names, so a field such as a key's repeat would be what the stack held.
static SDL_Event ECSITest_Event(Uint32 type)
{
    SDL_Event event;
    SDL_zero(event);
    event.type = type;
    return event;
}

/// @brief Adds an input event for the loop, in the OS window that test.window chose; the main window if that one has closed.
static void ECSITest_Send(SDL_Event event)
{
    const ECSIOSWindow *osWindow = TEST.window > 1 ? ECSIFrames_FindWindow(TEST.window) : nullptr;
    osWindow = osWindow != nullptr ? osWindow : ECSIWindow_GetMain();
    SDL_WindowID id = osWindow != nullptr ? SDL_GetWindowID(osWindow->window) : 0;

    switch (event.type)
    {
    case SDL_EVENT_KEY_DOWN:
    case SDL_EVENT_KEY_UP:
        event.key.windowID = id;
        break;
    case SDL_EVENT_MOUSE_MOTION:
        event.motion.windowID = id;
        break;
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
    case SDL_EVENT_MOUSE_BUTTON_UP:
        event.button.windowID = id;
        break;
    case SDL_EVENT_MOUSE_WHEEL:
        event.wheel.windowID = id;
        break;
    case SDL_EVENT_TEXT_INPUT:
        event.text.windowID = id;
        break;
    case SDL_EVENT_DROP_BEGIN:
    case SDL_EVENT_DROP_POSITION:
    case SDL_EVENT_DROP_FILE:
    case SDL_EVENT_DROP_TEXT:
    case SDL_EVENT_DROP_COMPLETE:
        event.drop.windowID = id;
        break;
    case SDL_EVENT_WINDOW_CLOSE_REQUESTED:
        event.window.windowID = id;
        break;
    default:
        break;
    }

    arrput(TEST.events, event);
    arrput(TEST.eventModifiers, event.type == SDL_EVENT_KEY_DOWN || event.type == SDL_EVENT_KEY_UP ? event.key.mod : TEST.held);
}

/// @brief Sends a pointer event to the SDL popup window under it, in the popup's positions, as the system does; the test's positions are in the OS window.
/// While buttons are held, events go to the window that got the press. A popup that closed in between gives them back to the OS window.
static void ECSITest_Route(SDL_Event *event)
{
    SDL_WindowID *id = nullptr;
    f32 *x = nullptr;
    f32 *y = nullptr;

    switch (event->type)
    {
    case SDL_EVENT_MOUSE_MOTION:
        id = &event->motion.windowID;
        x = &event->motion.x;
        y = &event->motion.y;
        break;
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
    case SDL_EVENT_MOUSE_BUTTON_UP:
        id = &event->button.windowID;
        x = &event->button.x;
        y = &event->button.y;
        break;
    case SDL_EVENT_MOUSE_WHEEL:
        id = &event->wheel.windowID;
        x = &event->wheel.mouse_x;
        y = &event->wheel.mouse_y;
        break;
    default:
        return;
    }

    bool grabbed = TEST.delivered != 0 && (TEST.grabID == 0 || SDL_GetWindowFromID(TEST.grabID) != nullptr);
    SDL_FRect rect = {0};

    if (!grabbed)
    {
        SDL_Window *popup = ECSIPopupViews_WindowAt(SDL_GetWindowFromID(*id), *x, *y, &rect);
        TEST.grabID = popup != nullptr ? SDL_GetWindowID(popup) : 0;
        TEST.grabX = rect.x;
        TEST.grabY = rect.y;
    }

    if (TEST.grabID != 0)
    {
        *id = TEST.grabID;
        *x -= TEST.grabX;
        *y -= TEST.grabY;
    }

    if (event->type == SDL_EVENT_MOUSE_BUTTON_DOWN)
    {
        TEST.delivered |= SDL_BUTTON_MASK(event->button.button);
    }
    else if (event->type == SDL_EVENT_MOUSE_BUTTON_UP)
    {
        TEST.delivered &= ~SDL_BUTTON_MASK(event->button.button);
    }
}

/// @brief Waits until the system has applied what each OS window asked for, such as its size.
/// @return true if a window's size changed since the last call, so the loop handles it before the test goes on.
static bool ECSITest_SyncWindows(void)
{
    bool changed = false;
    usz count = 0;
    const ECSIOSWindow *osWindow = nullptr;

    while ((osWindow = ECSIFrames_FindWindow(count + 1)) != nullptr)
    {
        SDL_Point size = {0};
        SDL_SyncWindow(osWindow->window);
        SDL_GetWindowSize(osWindow->window, &size.x, &size.y);

        if (count >= arrlenu(TEST.sizes))
        {
            arrput(TEST.sizes, size);
            changed = true;
        }
        else if (TEST.sizes[count].x != size.x || TEST.sizes[count].y != size.y)
        {
            TEST.sizes[count] = size;
            changed = true;
        }

        count++;
    }

    arrsetlen(TEST.sizes, count);
    return changed;
}

/// @brief Reads the modifiers held during pointer events from an optional Lua argument, such as "Shift" or "Ctrl+Shift".
static SDL_Keymod ECSITest_CheckModifiers(lua_State *state, int index)
{
    const char *text = luaL_optstring(state, index, "");
    const char *const names[] = {"Ctrl", "Shift", "Alt", "Super"};
    const SDL_Keymod bits[] = {SDL_KMOD_LCTRL, SDL_KMOD_LSHIFT, SDL_KMOD_LALT, SDL_KMOD_LGUI};
    SDL_Keymod modifiers = SDL_KMOD_NONE;

    for (const char *part = text; *part != '\0';)
    {
        const char *plus = SDL_strchr(part, '+');
        usz length = plus != nullptr ? (usz)(plus - part) : SDL_strlen(part);
        usz i = 0;

        while (i < SDL_arraysize(names) && (SDL_strlen(names[i]) != length || SDL_strncasecmp(part, names[i], length) != 0))
        {
            i++;
        }

        luaL_argcheck(state, i < SDL_arraysize(names), index, "modifiers such as \"Shift\" or \"Ctrl+Shift\" expected");
        modifiers |= bits[i];
        part += length + (part[length] == '+' ? 1 : 0);
    }

    return modifiers;
}

/// @brief Adds a pointer move to a position.
static void ECSITest_SendMove(f32 x, f32 y)
{
    SDL_Event event = ECSITest_Event(SDL_EVENT_MOUSE_MOTION);
    event.motion.x = x;
    event.motion.y = y;
    event.motion.xrel = x - TEST.pointerX;
    event.motion.yrel = y - TEST.pointerY;
    event.motion.state = TEST.buttons;
    ECSITest_Send(event);

    TEST.pointerX = x;
    TEST.pointerY = y;
}

/// @brief Adds a button press or release at a position.
static void ECSITest_SendButton(f32 x, f32 y, u8 button, bool down)
{
    if (down)
    {
        TEST.buttons |= SDL_BUTTON_MASK(button);
    }
    else
    {
        TEST.buttons &= ~SDL_BUTTON_MASK(button);
    }

    // a press counts as the next of a row of clicks as SDL counts them, with its double click time and radius, but on the test's clock, so a
    // slow computer makes no double click a single one
    if (down)
    {
        const char *time = SDL_GetHint(SDL_HINT_MOUSE_DOUBLE_CLICK_TIME);
        const char *radius = SDL_GetHint(SDL_HINT_MOUSE_DOUBLE_CLICK_RADIUS);
        f64 seconds = (time != nullptr ? SDL_atoi(time) : 500) / 1000.0;
        f32 reach = (f32)(radius != nullptr ? SDL_atoi(radius) : 32);
        bool next = TEST.pressButton == button && TEST.clock - TEST.pressClock < seconds && SDL_fabsf(x - TEST.pressX) <= reach &&
                    SDL_fabsf(y - TEST.pressY) <= reach;
        TEST.pressClicks = next && TEST.pressClicks < 255 ? (u8)(TEST.pressClicks + 1) : 1;
        TEST.pressClock = TEST.clock;
        TEST.pressX = x;
        TEST.pressY = y;
        TEST.pressButton = button;
    }

    SDL_Event event = ECSITest_Event(down ? SDL_EVENT_MOUSE_BUTTON_DOWN : SDL_EVENT_MOUSE_BUTTON_UP);
    event.button.button = button;
    event.button.down = down;
    event.button.clicks = TEST.pressButton == button ? TEST.pressClicks : 1;
    event.button.x = x;
    event.button.y = y;
    ECSITest_Send(event);

    TEST.pointerX = x;
    TEST.pointerY = y;
}

/// @brief Reads a position from two Lua arguments.
static void ECSITest_CheckPosition(lua_State *state, int index, f32 *retX, f32 *retY)
{
    *retX = (f32)luaL_checknumber(state, index);
    *retY = (f32)luaL_checknumber(state, index + 1);
}

/// @brief Reads a button from an optional Lua argument: 1 left, 2 middle, 3 right, 4 back (X1), 5 forward (X2).
static u8 ECSITest_CheckButton(lua_State *state, int index)
{
    lua_Integer button = luaL_optinteger(state, index, SDL_BUTTON_LEFT);
    luaL_argcheck(state, button >= SDL_BUTTON_LEFT && button <= SDL_BUTTON_X2, index, "1 (left), 2 (middle), 3 (right), 4 (back) or 5 (forward) expected");
    return (u8)button;
}

/// @brief test.key(combination): presses and releases a key combination.
static int ECSITest_Key(lua_State *state)
{
    const char *text = luaL_checkstring(state, 1);
    ECSIKey key = {0};

    if (ECSIKeyboard_Read(text, &key))
    {
        return luaL_error(state, "'%s' is not a key combination", text);
    }

    SDL_Keymod sdlModifiers = SDL_KMOD_NONE;
    sdlModifiers |= (key.modifiers & (u32)ECSModifier_Shift) ? SDL_KMOD_LSHIFT : 0;
    sdlModifiers |= (key.modifiers & (u32)ECSModifier_Ctrl) ? SDL_KMOD_LCTRL : 0;
    sdlModifiers |= (key.modifiers & (u32)ECSModifier_Alt) ? SDL_KMOD_LALT : 0;
    sdlModifiers |= (key.modifiers & (u32)ECSModifier_Super) ? SDL_KMOD_LGUI : 0;

    if (key.code == OPENECS_KEY_MOUSE_BACK || key.code == OPENECS_KEY_MOUSE_FORWARD)
    {
        u8 button = key.code == OPENECS_KEY_MOUSE_BACK ? SDL_BUTTON_X1 : SDL_BUTTON_X2;
        SDL_Keymod previous = TEST.held;
        TEST.held = sdlModifiers;
        ECSITest_SendButton(TEST.pointerX, TEST.pointerY, button, true);
        ECSITest_SendButton(TEST.pointerX, TEST.pointerY, button, false);
        TEST.held = previous;
        return lua_yield(state, 0);
    }

    SDL_Event event = ECSITest_Event(SDL_EVENT_KEY_DOWN);
    event.key.key = key.code;
    event.key.scancode = (SDL_Scancode)ECSIKeyboard_GetPlace(key.code);
    event.key.mod = sdlModifiers;
    event.key.down = true;
    ECSITest_Send(event);

    event.type = SDL_EVENT_KEY_UP;
    event.key.down = false;
    ECSITest_Send(event);

    return lua_yield(state, 0);
}

/// @brief test.keyEvent(combination, down, milliseconds, repeat): sends one press or release of a key as SDL gives it, with its time in milliseconds and whether it is SDL's repeat, as an input method's own repeat gives them.
static int ECSITest_KeyEvent(lua_State *state)
{
    const char *text = luaL_checkstring(state, 1);
    bool down = lua_toboolean(state, 2);
    lua_Number milliseconds = luaL_checknumber(state, 3);
    bool repeat = lua_toboolean(state, 4);
    ECSIKey key = {0};

    if (ECSIKeyboard_Read(text, &key) || key.modifiers != 0)
    {
        return luaL_error(state, "'%s' is not a key without modifiers", text);
    }

    SDL_Event event = ECSITest_Event(down ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP);
    event.key.timestamp = (Uint64)(SDL_max(milliseconds, 0.0) * (lua_Number)SDL_NS_PER_MS);
    event.key.key = key.code;
    event.key.scancode = (SDL_Scancode)ECSIKeyboard_GetPlace(key.code);
    event.key.down = down;
    event.key.repeat = repeat;
    ECSITest_Send(event);
    return lua_yield(state, 0);
}

/// @brief test.layout(keys): changes what keys type by themselves, as a change of the user's keyboard layout does: a table of characters by the key that types each, as a US
/// keyboard labels it. Without one, every key types what the system's layout has again.
static int ECSITest_Layout(lua_State *state)
{
    (void)ECSIKeyboard_ReplaceKey(nullptr, nullptr);

    if (!lua_isnoneornil(state, 1))
    {
        luaL_checktype(state, 1, LUA_TTABLE);

        for (lua_pushnil(state); lua_next(state, 1) != 0; lua_pop(state, 1))
        {
            if (lua_type(state, -2) != LUA_TSTRING || lua_type(state, -1) != LUA_TSTRING || !ECSIKeyboard_ReplaceKey(lua_tostring(state, -2), lua_tostring(state, -1)))
            {
                return luaL_error(state, "a layout gives keys, as a US keyboard labels them, one character each, such as { Y = \"z\", Z = \"y\" }");
            }
        }
    }

    ECSITest_Send(ECSITest_Event(SDL_EVENT_KEYMAP_CHANGED));
    return lua_yield(state, 0);
}

/// @brief test.move(x, y): moves the pointer.
static int ECSITest_Move(lua_State *state)
{
    f32 x = 0.0f;
    f32 y = 0.0f;
    ECSITest_CheckPosition(state, 1, &x, &y);
    ECSITest_SendMove(x, y);
    return lua_yield(state, 0);
}

/// @brief test.press(x, y, button, modifiers): presses a button.
static int ECSITest_Press(lua_State *state)
{
    f32 x = 0.0f;
    f32 y = 0.0f;
    ECSITest_CheckPosition(state, 1, &x, &y);
    u8 button = ECSITest_CheckButton(state, 3);
    TEST.held = ECSITest_CheckModifiers(state, 4);
    ECSITest_SendButton(x, y, button, true);
    TEST.held = SDL_KMOD_NONE;
    return lua_yield(state, 0);
}

/// @brief test.release(x, y, button, modifiers): releases a button.
static int ECSITest_Release(lua_State *state)
{
    f32 x = 0.0f;
    f32 y = 0.0f;
    ECSITest_CheckPosition(state, 1, &x, &y);
    u8 button = ECSITest_CheckButton(state, 3);
    TEST.held = ECSITest_CheckModifiers(state, 4);
    ECSITest_SendButton(x, y, button, false);
    TEST.held = SDL_KMOD_NONE;
    return lua_yield(state, 0);
}

/// @brief test.click(x, y, button, modifiers): presses and releases a button.
static int ECSITest_Click(lua_State *state)
{
    f32 x = 0.0f;
    f32 y = 0.0f;
    ECSITest_CheckPosition(state, 1, &x, &y);
    u8 button = ECSITest_CheckButton(state, 3);
    TEST.held = ECSITest_CheckModifiers(state, 4);
    ECSITest_SendButton(x, y, button, true);
    ECSITest_SendButton(x, y, button, false);
    TEST.held = SDL_KMOD_NONE;
    return lua_yield(state, 0);
}

/// @brief test.drag(x, y, toX, toY, modifiers): presses the left button, moves in steps and releases it.
static int ECSITest_Drag(lua_State *state)
{
    f32 x = 0.0f;
    f32 y = 0.0f;
    f32 toX = 0.0f;
    f32 toY = 0.0f;
    ECSITest_CheckPosition(state, 1, &x, &y);
    ECSITest_CheckPosition(state, 3, &toX, &toY);
    TEST.held = ECSITest_CheckModifiers(state, 5);

    ECSITest_SendMove(x, y);
    ECSITest_SendButton(x, y, SDL_BUTTON_LEFT, true);

    for (i32 i = 1; i <= OPENECS_TEST_DRAG_STEPS; i++)
    {
        f32 part = (f32)i / (f32)OPENECS_TEST_DRAG_STEPS;
        ECSITest_SendMove(x + (toX - x) * part, y + (toY - y) * part);
    }

    ECSITest_SendButton(toX, toY, SDL_BUTTON_LEFT, false);
    TEST.held = SDL_KMOD_NONE;
    return lua_yield(state, 0);
}

/// @brief test.wheel(x, y, amount, modifiers): turns the wheel; a positive amount is away from the user.
static int ECSITest_Wheel(lua_State *state)
{
    f32 x = 0.0f;
    f32 y = 0.0f;
    ECSITest_CheckPosition(state, 1, &x, &y);

    SDL_Event event = ECSITest_Event(SDL_EVENT_MOUSE_WHEEL);
    event.wheel.y = (f32)luaL_checknumber(state, 3);
    event.wheel.direction = SDL_MOUSEWHEEL_NORMAL;
    event.wheel.mouse_x = x;
    event.wheel.mouse_y = y;
    TEST.held = ECSITest_CheckModifiers(state, 4);
    ECSITest_Send(event);
    TEST.held = SDL_KMOD_NONE;

    return lua_yield(state, 0);
}

/// @brief test.close(): asks the OS window that test.window chose to close, as its close button does.
static int ECSITest_Close(lua_State *state)
{
    SDL_Event event = ECSITest_Event(SDL_EVENT_WINDOW_CLOSE_REQUESTED);
    ECSITest_Send(event);
    return lua_yield(state, 0);
}

/// @brief Adds a drop from another application at a position: its begin, a file or text event for each string, and its end.
static void ECSITest_SendDrop(f32 x, f32 y, Uint32 type, const char *const *texts, usz count)
{
    SDL_Event event = ECSITest_Event(SDL_EVENT_DROP_BEGIN);
    ECSITest_Send(event);

    for (usz i = 0; i < count; i++)
    {
        char *copy = SDL_strdup(texts[i]);

        if (copy != nullptr)
        {
            arrput(TEST.keptTexts, copy);
            event = (SDL_Event){.type = type};
            event.drop.x = x;
            event.drop.y = y;
            event.drop.data = copy;
            ECSITest_Send(event);
        }
    }

    event = (SDL_Event){.type = SDL_EVENT_DROP_COMPLETE};
    event.drop.x = x;
    event.drop.y = y;
    ECSITest_Send(event);
}

/// @brief test.text(text): types text, as an input method gives it, to the focused panel.
static int ECSITest_Text(lua_State *state)
{
    char *copy = SDL_strdup(luaL_checkstring(state, 1));

    if (copy == nullptr)
    {
        return luaL_error(state, "out of memory");
    }

    // the event points to the text, so the test keeps it until it ends
    arrput(TEST.keptTexts, copy);
    SDL_Event event = ECSITest_Event(SDL_EVENT_TEXT_INPUT);
    event.text.text = copy;
    ECSITest_Send(event);
    return lua_yield(state, 0);
}

/// @brief test.dropFiles(x, y, paths): drops files from another application at a position.
static int ECSITest_DropFiles(lua_State *state)
{
    f32 x = 0.0f;
    f32 y = 0.0f;
    ECSITest_CheckPosition(state, 1, &x, &y);
    luaL_checktype(state, 3, LUA_TTABLE);

    // the table keeps its strings alive while they are copied
    const char **paths = nullptr;

    for (int i = 1; lua_rawgeti(state, 3, i) == LUA_TSTRING; i++)
    {
        arrput(paths, lua_tostring(state, -1));
        lua_pop(state, 1);
    }

    lua_pop(state, 1);
    TEST.externalDrag = false;
    ECSITest_SendDrop(x, y, SDL_EVENT_DROP_FILE, paths, arrlenu(paths));
    arrfree(paths);
    return lua_yield(state, 0);
}

/// @brief test.dropText(x, y, text): drops text from another application at a position.
static int ECSITest_DropText(lua_State *state)
{
    f32 x = 0.0f;
    f32 y = 0.0f;
    ECSITest_CheckPosition(state, 1, &x, &y);
    const char *text = luaL_checkstring(state, 3);
    TEST.externalDrag = false;
    ECSITest_SendDrop(x, y, SDL_EVENT_DROP_TEXT, &text, 1);
    return lua_yield(state, 0);
}

/// @brief test.dropOver(x, y): simulates hovering an external file/text drag from another application over a position.
static int ECSITest_DropOver(lua_State *state)
{
    f32 x = 0.0f;
    f32 y = 0.0f;
    ECSITest_CheckPosition(state, 1, &x, &y);

    if (!TEST.externalDrag)
    {
        SDL_Event begin = ECSITest_Event(SDL_EVENT_DROP_BEGIN);
        ECSITest_Send(begin);
        TEST.externalDrag = true;
    }

    SDL_Event pos = ECSITest_Event(SDL_EVENT_DROP_POSITION);
    pos.drop.x = x;
    pos.drop.y = y;
    ECSITest_Send(pos);
    TEST.pointerX = x;
    TEST.pointerY = y;
    return lua_yield(state, 0);
}

/// @brief test.dropLeave(): ends an external hover simulated by test.dropOver without dropping.
static int ECSITest_DropLeave(lua_State *state)
{
    if (TEST.externalDrag)
    {
        SDL_Event complete = ECSITest_Event(SDL_EVENT_DROP_COMPLETE);
        complete.drop.x = TEST.pointerX;
        complete.drop.y = TEST.pointerY;
        ECSITest_Send(complete);
        TEST.externalDrag = false;
    }

    return lua_yield(state, 0);
}

/// @brief test.call(name, ...): runs a bound function with the focused panel; with values, runs a function with them and gives its results.
static int ECSITest_Call(lua_State *state)
{
    const char *name = luaL_checkstring(state, 1);
    int count = lua_gettop(state) - 1;

    // a function that a key can run runs as a key would; any other, such as one that gives a value, runs as a Lua plugin calls it
    if (count == 0 && ECSIServices_IsBindable(name))
    {
        if (ECSIServices_CallBound(name, ECSILayout_GetFocus()))
        {
            return luaL_error(state, "'%s' cannot be called; see the log", name);
        }

        return lua_yield(state, 0);
    }

    int results = 0;
    SHUResult result = ECSIServices_CallWithValues(state, name, count, &results);

    if (result == SHUResult_ErrNotFound)
    {
        return luaL_error(state, "no function is named '%s'", name);
    }

    // the call's error is on top of the stack
    if (result)
    {
        return lua_error(state);
    }

    // the results come back when the test goes on, after the call's events are delivered
    return lua_yield(state, results);
}

/// @brief test.wait(seconds): lets the program run.
static int ECSITest_Wait(lua_State *state)
{
    lua_Number seconds = luaL_optnumber(state, 1, 0.0);
    luaL_argcheck(state, seconds >= 0.0, 1, "seconds must not be negative");

    TEST.resumeTicks = SDL_GetTicksNS() + (u64)(seconds * (lua_Number)SDL_NS_PER_SECOND);
    TEST.clock += (f64)seconds;
    return lua_yield(state, 0);
}

/// @brief clock(), for test.waitUntil: the seconds since SDL started, as the loop counts them.
static int ECSITest_Clock(lua_State *state)
{
    lua_pushnumber(state, (lua_Number)SDL_GetTicksNS() / (lua_Number)SDL_NS_PER_SECOND);
    return 1;
}

/// @brief steps(), for test.waitUntil: how often the test went on, so a change tells that the function it asked let the program run itself.
static int ECSITest_Steps(lua_State *state)
{
    lua_pushnumber(state, (lua_Number)TEST.steps);
    return 1;
}

/// @brief pass(deadline, soon), for test.waitUntil: lets the program run one pass of the loop, which runs when something happens, such as input, a
/// timer or finished background work, or at the deadline, a time of clock(). With soon, it runs in OPENECS_TEST_ASK_AGAIN at the latest.
static int ECSITest_Pass(lua_State *state)
{
    lua_Number deadline = luaL_checknumber(state, 1);
    // never 0, which means that the test does not wait until something
    u64 until = SDL_max((u64)(deadline * (lua_Number)SDL_NS_PER_SECOND), (u64)1);

    // what test.call gives is from before the pass that it lets run, and what happened in that pass does not wake the loop again
    TEST.untilTicks = lua_toboolean(state, 2) ? SDL_min(until, SDL_GetTicksNS() + OPENECS_TEST_ASK_AGAIN) : until;
    return lua_yield(state, 0);
}

/// @brief test.session(): the session that quitting would save now.
static int ECSITest_Session(lua_State *state)
{
    ECSValue *session = nullptr;

    if (ECSValue_Create(&session) || ECSISession_Build(session))
    {
        ECSValue_Destroy(&session);
        return luaL_error(state, "the session cannot be built; see the log");
    }

    // values are pushed onto the main state, and the test runs in its own thread
    ECSILua_PushValue(ECSILua_GetState(), session);
    lua_xmove(ECSILua_GetState(), state, 1);
    ECSValue_Destroy(&session);
    return 1;
}

/// @brief Pushes a rectangle as a table: x, y, width and height.
static void ECSITest_PushRect(lua_State *state, SDL_FRect rect)
{
    lua_createtable(state, 0, 5);
    lua_pushnumber(state, (lua_Number)rect.x);
    lua_setfield(state, -2, "x");
    lua_pushnumber(state, (lua_Number)rect.y);
    lua_setfield(state, -2, "y");
    lua_pushnumber(state, (lua_Number)rect.w);
    lua_setfield(state, -2, "width");
    lua_pushnumber(state, (lua_Number)rect.h);
    lua_setfield(state, -2, "height");
}

/// @brief Finds the panel whose id a Lua argument gives.
/// @return The panel, or nullptr if no open panel has the id.
static ECSPanel ECSITest_FindPanel(lua_State *state, int index)
{
    lua_Integer id = luaL_checkinteger(state, index);
    return id > 0 && id <= UINT32_MAX ? ECSLayout_FindPanel((u32)id) : nullptr;
}

/// @brief test.rect(id): the rectangle of a shown panel, and the number of its OS window.
static int ECSITest_Rect(lua_State *state)
{
    ECSPanel panel = ECSITest_FindPanel(state, 1);

    if (panel == nullptr)
    {
        return luaL_error(state, "no panel has the id %d", (int)luaL_checkinteger(state, 1));
    }

    // a hidden panel keeps the rectangle it had when it was last shown
    if (!panel->visible)
    {
        return luaL_error(state, "the panel %d is not shown", (int)panel->id);
    }

    ECSITest_PushRect(state, (SDL_FRect){panel->x, panel->y, panel->width, panel->height});
    lua_pushinteger(state, (lua_Integer)ECSIWindow_NumberOf(ECSILayout_RootOf(panel)));
    lua_setfield(state, -2, "window");
    return 1;
}

/// @brief Puts a list of the buttons of the card in a panel's place on the stack, as they were drawn last.
static void ECSITest_PushCard(lua_State *state, ECSPanel panel)
{
    const ECSIDrawnCardButton *drawn = nullptr;
    lua_newtable(state);

    for (usz i = 0; (drawn = ECSICards_GetButton(panel, i)) != nullptr; i++)
    {
        lua_createtable(state, 0, 4);
        lua_pushstring(state, drawn->button.label);
        lua_setfield(state, -2, "label");
        lua_pushstring(state, drawn->button.keys);
        lua_setfield(state, -2, "keys");
        lua_pushboolean(state, drawn->button.enabled);
        lua_setfield(state, -2, "enabled");
        ECSITest_PushRect(state, drawn->rect);
        lua_setfield(state, -2, "rect");
        lua_rawseti(state, -2, (int)i + 1);
    }
}

/// @brief test.panel(id): a panel's title and type, whether it has unsaved work, its badge and the badge's colour, its saved state as the session would save it, what its type's testState gives, and its fault: the error that stopped it, or why its type is missing, with the buttons of the card in its place.
static int ECSITest_Panel(lua_State *state)
{
    ECSPanel panel = ECSITest_FindPanel(state, 1);

    if (panel == nullptr)
    {
        return luaL_error(state, "no panel has the id %d", (int)luaL_checkinteger(state, 1));
    }
    ECSValue *saved = nullptr;
    ECSValue *tested = nullptr;

    if (ECSValue_Create(&saved) || ECSIPanel_Save(panel, saved) || ECSValue_Create(&tested) || ECSIPanel_TestState(panel, tested))
    {
        ECSValue_Destroy(&saved);
        ECSValue_Destroy(&tested);
        return luaL_error(state, "the panel's state cannot be saved or given for the test; see the log");
    }

    lua_createtable(state, 0, 8);
    lua_pushstring(state, panel->title);
    lua_setfield(state, -2, "title");
    lua_pushstring(state, panel->typeName);
    lua_setfield(state, -2, "type");
    lua_pushboolean(state, panel->unsaved);
    lua_setfield(state, -2, "unsaved");

    // the badge after its title, and the badge's colour unless it is the text colour
    if (panel->badge != nullptr)
    {
        char color[OPENECS_COLOR_TEXT_SIZE];
        ECSIColor_Format(panel->badgeColor, color);
        lua_pushstring(state, panel->badge);
        lua_setfield(state, -2, "badge");
        lua_pushstring(state, panel->badgeColor == 0 ? "text" : color);
        lua_setfield(state, -2, "badgeColor");
    }

    // the card in the panel's place (DESIGN 14.2)
    if (ECSIPanel_IsPlaceholder(panel))
    {
        const char *why = panel->fault != nullptr ? panel->fault : ECSIPlugins_GetMisuse(panel->typeName);
        lua_pushstring(state, why != nullptr ? why : "the panel's type is missing");
        lua_setfield(state, -2, "fault");
        ECSITest_PushCard(state, panel);
        lua_setfield(state, -2, "buttons");
    }

    // values are pushed onto the main state, and the test runs in its own thread
    ECSILua_PushValue(ECSILua_GetState(), ECSValue_GetTableField(saved, "state"));
    lua_xmove(ECSILua_GetState(), state, 1);
    lua_setfield(state, -2, "state");
    ECSILua_PushValue(ECSILua_GetState(), tested);
    lua_xmove(ECSILua_GetState(), state, 1);
    lua_setfield(state, -2, "test");
    ECSValue_Destroy(&saved);
    ECSValue_Destroy(&tested);
    return 1;
}

/// @brief Adds the panels of a layout tree of a session to the list on top of the stack, in the tree's order.
static void ECSITest_AddPanels(lua_State *state, const ECSValue *node, usz workspace, usz window)
{
    const ECSValue *panels = ECSValue_GetTableField(node, "panels");

    for (usz i = 0; i < ECSValue_GetListCount(panels); i++)
    {
        const ECSValue *saved = ECSValue_GetListItem(panels, i);
        i64 id = ECSValue_GetInteger(ECSValue_GetTableField(saved, "id"), 0);
        ECSPanel panel = id > 0 && id <= UINT32_MAX ? ECSLayout_FindPanel((u32)id) : nullptr;

        lua_createtable(state, 0, 5);
        lua_pushinteger(state, (lua_Integer)id);
        lua_setfield(state, -2, "id");
        lua_pushstring(state, ECSValue_GetString(ECSValue_GetTableField(saved, "type"), ""));
        lua_setfield(state, -2, "type");
        lua_pushstring(state, panel != nullptr ? panel->title : "");
        lua_setfield(state, -2, "title");
        lua_pushinteger(state, (lua_Integer)workspace);
        lua_setfield(state, -2, "workspace");
        lua_pushinteger(state, (lua_Integer)window);
        lua_setfield(state, -2, "window");
        lua_rawseti(state, -2, (int)lua_rawlen(state, -2) + 1);
    }

    for (usz i = 0; i < ECSValue_GetListCount(node); i++)
    {
        ECSITest_AddPanels(state, ECSValue_GetListItem(node, i), workspace, window);
    }
}

/// @brief test.panels(): every panel, by workspace, then OS window, then its place in the layout tree: its id, type, title, and the numbers of its workspace and OS window.
static int ECSITest_Panels(lua_State *state)
{
    ECSValue *session = nullptr;

    if (ECSValue_Create(&session) || ECSISession_Build(session))
    {
        ECSValue_Destroy(&session);
        return luaL_error(state, "the session cannot be built; see the log");
    }

    const ECSValue *workspaces = ECSValue_GetTableField(session, "workspaces");
    lua_newtable(state);

    for (usz i = 0; i < ECSValue_GetListCount(workspaces); i++)
    {
        const ECSValue *windows = ECSValue_GetTableField(ECSValue_GetListItem(workspaces, i), "windows");

        for (usz j = 0; j < ECSValue_GetListCount(windows); j++)
        {
            ECSITest_AddPanels(state, ECSValue_GetListItem(windows, j), i + 1, j + 1);
        }
    }

    ECSValue_Destroy(&session);
    return 1;
}

/// @brief test.setting(name): a setting's value in effect.
static int ECSITest_Setting(lua_State *state)
{
    const char *name = luaL_checkstring(state, 1);
    const ECSValue *value = ECSSetting_Get(name);

    if (value == nullptr)
    {
        return luaL_error(state, "no setting is named '%s'", name);
    }

    // values are pushed onto the main state, and the test runs in its own thread
    ECSILua_PushValue(ECSILua_GetState(), value);
    lua_xmove(ECSILua_GetState(), state, 1);
    return 1;
}

/// @brief test.setSetting(name, value): changes a setting as the user's settings file does; nil takes the user's value away.
static int ECSITest_SetSetting(lua_State *state)
{
    const char *name = luaL_checkstring(state, 1);
    luaL_checkany(state, 2);
    ECSValue *value = nullptr;
    SHUResult result = ECSValue_Create(&value);
    result = result ? result : ECSILua_GetValue(state, 2, value);
    result = result ? result : ECSSetting_Set(name, value);
    ECSValue_Destroy(&value);

    if (result)
    {
        return luaL_error(state, "the setting '%s' is not set (%s); see the log", name, SHUResult_String(result));
    }

    // the setting's owner hears of the change before the test goes on
    return lua_yield(state, 0);
}

/// @brief test.popup(number): the rectangle of an open popup, the oldest first, in its OS window, and the number of that window.
static int ECSITest_Popup(lua_State *state)
{
    lua_Integer number = luaL_checkinteger(state, 1);
    usz count = 0;
    ECSPopup *popups = ECSIPopups_GetOpen(&count);
    SDL_FRect rect = {0};
    usz window = 0;

    if (number < 1 || (usz)number > count || !ECSIPopupViews_GetRect(popups[number - 1], &rect, &window))
    {
        return luaL_error(state, "there is no shown popup %d", (int)number);
    }

    ECSITest_PushRect(state, rect);
    lua_pushinteger(state, (lua_Integer)window);
    lua_setfield(state, -2, "window");
    return 1;
}

/// @brief test.tooltip(): what the tool's tooltip says, its text and its keys, or nil when none shows.
static int ECSITest_Tooltip(lua_State *state)
{
    const char *text = nullptr;
    const char *keys = nullptr;

    if (!ECSITooltips_Get(&text, &keys))
    {
        lua_pushnil(state);
        return 1;
    }

    lua_createtable(state, 0, 2);
    lua_pushstring(state, text);
    lua_setfield(state, -2, "text");
    lua_pushstring(state, keys);
    lua_setfield(state, -2, "keys");
    return 1;
}

/// @brief test.dialog(): the message dialog that waits for an answer, or nil: its title, message and buttons, the chosen button, each button's
/// rectangle in its OS window, and the message as it is shown, a word wider than the box broken into lines.
static int ECSITest_Dialog(lua_State *state)
{
    const ECSIDialogView *dialog = ECSIDialogs_Get();

    if (dialog == nullptr)
    {
        lua_pushnil(state);
        return 1;
    }

    lua_createtable(state, 0, 6);
    lua_pushstring(state, dialog->title);
    lua_setfield(state, -2, "title");
    lua_pushstring(state, dialog->message);
    lua_setfield(state, -2, "message");
    const char *shown = ECSIDialogViews_GetMessage();
    lua_pushstring(state, shown != nullptr ? shown : dialog->message);
    lua_setfield(state, -2, "shown");
    lua_pushinteger(state, (lua_Integer)dialog->selected + 1);
    lua_setfield(state, -2, "selected");
    lua_createtable(state, (int)dialog->count, 0);
    lua_createtable(state, (int)dialog->count, 0);

    for (usz i = 0; i < dialog->count; i++)
    {
        SDL_FRect rect = {0};
        (void)ECSIDialogViews_GetButtonRect(i, &rect);
        lua_pushstring(state, dialog->buttons[i]);
        lua_rawseti(state, -3, (int)i + 1);
        ECSITest_PushRect(state, rect);
        lua_rawseti(state, -2, (int)i + 1);
    }

    lua_setfield(state, -3, "rects");
    lua_setfield(state, -2, "buttons");
    return 1;
}

/// @brief test.menu(): the entries of the open menu that takes the keys, or nil: each one's label, keys, and whether it is enabled and chosen,
/// and the menu's rectangle in its OS window and the number of that window. While a search is typed into the core's menus, the list has the
/// search, and each entry found its place.
/// The core's menus come first; a menu that a plugin draws gives the entries it set with ECSPopup_SetItems.
static int ECSITest_Menu(lua_State *state)
{
    ECSPopupItem *items = nullptr;
    const char **places = nullptr;
    const char *search = nullptr;
    const ECSPopupItem *shown = items;
    usz count = 0;
    SDL_FRect rect = {0};
    usz window = 0;

    if (ECSIMenus_GetItems(&items, &places, &search, &rect, &window))
    {
        shown = items;
        count = arrlenu(items);
    }
    else
    {
        ECSPopup popup = ECSIPopups_GetMenu();

        if (popup == nullptr)
        {
            lua_pushnil(state);
            return 1;
        }

        shown = popup->items;
        count = arrlenu(popup->items);

        // a popup that is not shown yet has no rectangle
        if (!ECSIPopupViews_GetRect(popup, &rect, &window))
        {
            window = 0;
        }
    }

    lua_createtable(state, (int)count, 3);

    if (search != nullptr)
    {
        lua_pushstring(state, search);
        lua_setfield(state, -2, "search");
    }

    if (window > 0)
    {
        ECSITest_PushRect(state, rect);
        lua_setfield(state, -2, "rect");
        lua_pushinteger(state, (lua_Integer)window);
        lua_setfield(state, -2, "window");
    }

    for (usz i = 0; i < count; i++)
    {
        lua_createtable(state, 0, 4);
        lua_pushstring(state, shown[i].label);
        lua_setfield(state, -2, "label");

        if (shown[i].keys != nullptr)
        {
            lua_pushstring(state, shown[i].keys);
            lua_setfield(state, -2, "keys");
        }

        if (i < arrlenu(places) && places[i] != nullptr)
        {
            lua_pushstring(state, places[i]);
            lua_setfield(state, -2, "place");
        }

        lua_pushboolean(state, shown[i].enabled);
        lua_setfield(state, -2, "enabled");
        lua_pushboolean(state, shown[i].chosen);
        lua_setfield(state, -2, "chosen");
        lua_rawseti(state, -2, (int)i + 1);
    }

    arrfree(items);
    arrfree(places);
    return 1;
}

/// @brief Names of the file dialogs' types in Lua, in the order of ECSDialogType, as ecs.dialog.show takes them.
static const char *const OPENECS_TEST_DIALOG_TYPES[] = {"openFile", "saveFile", "openFolder"};

/// @brief test.fileDialog(paths): the oldest file dialog that waits for an answer, or nil: its type, filters, location and many, as ecs.dialog.show took them.
/// With a list of paths, it answers the dialog with them, as the user does, and gives the dialog after its Done function has run; an empty list cancels it.
static int ECSITest_FileDialog(lua_State *state)
{
    const ECSIFileDialogView *dialog = ECSIDialogs_GetFile();
    bool answer = !lua_isnoneornil(state, 1);

    if (answer)
    {
        luaL_checktype(state, 1, LUA_TTABLE);
    }

    if (dialog == nullptr && answer)
    {
        return luaL_error(state, "no file dialog waits for an answer");
    }

    if (dialog == nullptr)
    {
        lua_pushnil(state);
        return 1;
    }

    lua_createtable(state, 0, 4);
    lua_pushstring(state, OPENECS_TEST_DIALOG_TYPES[dialog->type]);
    lua_setfield(state, -2, "type");
    lua_pushstring(state, dialog->location);
    lua_setfield(state, -2, "location");
    lua_pushboolean(state, dialog->many);
    lua_setfield(state, -2, "many");
    lua_createtable(state, (int)dialog->filterCount, 0);

    for (usz i = 0; i < dialog->filterCount; i++)
    {
        lua_createtable(state, 0, 2);
        lua_pushstring(state, dialog->filters[i].name);
        lua_setfield(state, -2, "name");
        lua_pushstring(state, dialog->filters[i].pattern);
        lua_setfield(state, -2, "pattern");
        lua_rawseti(state, -2, (int)i + 1);
    }

    lua_setfield(state, -2, "filters");

    if (!answer)
    {
        return 1;
    }

    // the paths stay alive in the test's table while the dialog copies them
    const char **paths = nullptr;

    for (int i = 1; lua_rawgeti(state, 1, i) != LUA_TNIL; i++)
    {
        if (lua_type(state, -1) != LUA_TSTRING)
        {
            arrfree(paths);
            return luaL_argerror(state, 1, "the paths must be texts");
        }

        arrput(paths, lua_tostring(state, -1));
        lua_pop(state, 1);
    }

    lua_pop(state, 1);
    SHUResult result = ECSIDialogs_AnswerFile(paths, arrlenu(paths));
    arrfree(paths);

    if (result)
    {
        return luaL_error(state, "the file dialog is not answered (%s)", SHUResult_String(result));
    }

    // the plugin gets the paths in the next pass, and the dialog's description comes back after it
    return lua_yield(state, 1);
}

/// @brief test.window(number): chooses the OS window that later input events go to, and that test.screenshot saves: 1 for the main window, then the pop-out windows. Gives the window's position on the screen.
static int ECSITest_Window(lua_State *state)
{
    lua_Integer number = luaL_checkinteger(state, 1);
    const ECSIOSWindow *osWindow = number < 1 ? nullptr : ECSIFrames_FindWindow((usz)number);
    int x = 0;
    int y = 0;

    if (osWindow == nullptr)
    {
        return luaL_error(state, "there is no OS window %d", (int)number);
    }

    TEST.window = (usz)number;
    SDL_GetWindowPosition(osWindow->window, &x, &y);
    lua_pushinteger(state, x);
    lua_pushinteger(state, y);
    return 2;
}

/// @brief test.titleBar(): what the chosen OS window's title bar shows, in order: each part's kind, label and rectangle, whether it is on and
/// enabled, and a button's side and look, with a field's keys.
static int ECSITest_TitleBar(lua_State *state)
{
    static const char *const kinds[] = {"name", "menu", "button", "workspace", "window"};
    usz count = 0;

    // the parts are placed when a frame is drawn
    ECSIFrames_RenderAll();
    const ECSIDrawnTitleItem *items = ECSITitleBar_GetDrawn(ECSIWindow_FindByNumber(TEST.window > 0 ? TEST.window : 1), &count);
    lua_createtable(state, (int)count, 0);

    for (usz i = 0; i < count; i++)
    {
        lua_createtable(state, 0, 5);
        lua_pushstring(state, kinds[items[i].type]);
        lua_setfield(state, -2, "kind");
        lua_pushstring(state, items[i].label);
        lua_setfield(state, -2, "label");
        lua_pushboolean(state, items[i].on);
        lua_setfield(state, -2, "on");
        lua_pushboolean(state, items[i].enabled);
        lua_setfield(state, -2, "enabled");
        ECSITest_PushRect(state, items[i].rect);
        lua_setfield(state, -2, "rect");

        // a button at the right, or drawn as a field with its keys, says so as its setting does
        if (items[i].right)
        {
            lua_pushstring(state, "right");
            lua_setfield(state, -2, "side");
        }

        if (items[i].field)
        {
            lua_pushstring(state, "field");
            lua_setfield(state, -2, "look");
            lua_pushstring(state, items[i].keys);
            lua_setfield(state, -2, "keys");
        }

        lua_rawseti(state, -2, (int)i + 1);
    }

    return 1;
}

/// @brief test.hint(): the preset's hint as the title bar shows it, with the keys of the functions that it names, or nil when it has none.
static int ECSITest_Hint(lua_State *state)
{
    // the hint takes its keys when a frame is due
    ECSIMenus_UpdateTitleBar();
    lua_pushstring(state, ECSITitleBar_GetHint());
    return 1;
}

/// @brief test.icon(): the size of the icon that the core gave the chosen OS window, width and height, or nil when it gave none.
static int ECSITest_Icon(lua_State *state)
{
    i32 width = 0;
    i32 height = 0;
    const ECSIOSWindow *osWindow = ECSIFrames_FindWindow(TEST.window > 0 ? TEST.window : 1);

    if (osWindow == nullptr || !ECSIWindow_GetIconSize(osWindow, &width, &height))
    {
        lua_pushnil(state);
        return 1;
    }

    lua_pushinteger(state, width);
    lua_pushinteger(state, height);
    return 2;
}

/// @brief test.screenshot(path): draws a frame and saves the picture of the OS window that test.window chose as a PNG file.
static int ECSITest_Screenshot(lua_State *state)
{
    const char *path = luaL_checkstring(state, 1);

    if (ECSIFrames_Screenshot(path, TEST.window > 0 ? TEST.window : 1))
    {
        return luaL_error(state, "cannot save a screenshot to '%s'", path);
    }

    return 0;
}

/// @brief test.pixel(x, y): the colour that the test's OS window shows at a position, as "#RRGGBB".
static int ECSITest_Pixel(lua_State *state)
{
    f32 x = (f32)luaL_checknumber(state, 1);
    f32 y = (f32)luaL_checknumber(state, 2);
    ECSColor color = 0;

    if (ECSIFrames_ReadPixel(TEST.window > 0 ? TEST.window : 1, x, y, &color))
    {
        return luaL_error(state, "cannot read the pixel at %f, %f", (double)x, (double)y);
    }

    char text[8];
    SDL_snprintf(text, sizeof(text), "#%06X", (unsigned int)(color & 0xFFFFFFU));
    lua_pushstring(state, text);
    return 1;
}

/// @brief test.misuses(): takes the misuses (1.4) since the last call, so the test does not fail on them, as their messages.
static int ECSITest_Misuses(lua_State *state)
{
    SDL_LockSpinlock(&TEST.misuseLock);
    char **misuses = TEST.misuses;
    TEST.misuses = nullptr;
    SDL_UnlockSpinlock(&TEST.misuseLock);

    lua_createtable(state, (int)arrlen(misuses), 0);

    for (usz i = 0; i < arrlenu(misuses); i++)
    {
        lua_pushstring(state, misuses[i]);
        lua_rawseti(state, -2, (int)i + 1);
        SDL_free(misuses[i]);
    }

    arrfree(misuses);
    return 1;
}

/// @brief test.errors(): the errors that plugins reported (14.2) since the program started, each once, as "plugin: message".
static int ECSITest_Errors(lua_State *state)
{
    lua_newtable(state);

    for (usz i = 0; ECSIPlugins_GetError(i) != nullptr; i++)
    {
        lua_pushstring(state, ECSIPlugins_GetError(i));
        lua_rawseti(state, -2, (int)i + 1);
    }

    return 1;
}

static const luaL_Reg OPENECS_TEST_FUNCTIONS[] = {
    {"key", ECSITest_Key},
    {"keyEvent", ECSITest_KeyEvent},
    {"layout", ECSITest_Layout},
    {"move", ECSITest_Move},
    {"press", ECSITest_Press},
    {"release", ECSITest_Release},
    {"click", ECSITest_Click},
    {"drag", ECSITest_Drag},
    {"wheel", ECSITest_Wheel},
    {"text", ECSITest_Text},
    {"dropFiles", ECSITest_DropFiles},
    {"dropText", ECSITest_DropText},
    {"dropOver", ECSITest_DropOver},
    {"dropLeave", ECSITest_DropLeave},
    {"call", ECSITest_Call},
    {"wait", ECSITest_Wait},
    {"session", ECSITest_Session},
    {"rect", ECSITest_Rect},
    {"panel", ECSITest_Panel},
    {"panels", ECSITest_Panels},
    {"setting", ECSITest_Setting},
    {"setSetting", ECSITest_SetSetting},
    {"menu", ECSITest_Menu},
    {"fileDialog", ECSITest_FileDialog},
    {"popup", ECSITest_Popup},
    {"tooltip", ECSITest_Tooltip},
    {"dialog", ECSITest_Dialog},
    {"window", ECSITest_Window},
    {"titleBar", ECSITest_TitleBar},
    {"hint", ECSITest_Hint},
    {"icon", ECSITest_Icon},
    {"close", ECSITest_Close},
    {"screenshot", ECSITest_Screenshot},
    {"pixel", ECSITest_Pixel},
    {"errors", ECSITest_Errors},
    {"misuses", ECSITest_Misuses},
    {nullptr, nullptr},
};

/// @brief Calls a test function, its upvalue, after letting go the frame that test.pixel kept, since the function may change what the
/// window shows: test.pixel's reads until the test does anything else share one frame.
static int ECSITest_ForgetPixelsAndCall(lua_State *state)
{
    ECSIFrames_ForgetPicture();
    return OPENECS_TEST_FUNCTIONS[lua_tointeger(state, lua_upvalueindex(1))].func(state);
}

/// @brief Pushes the test table. It also holds match and choose, which are written in Lua.
static SHUResult ECSITest_PushTable(lua_State *state)
{
    lua_createtable(state, 0, (int)SDL_arraysize(OPENECS_TEST_FUNCTIONS));

    for (usz i = 0; OPENECS_TEST_FUNCTIONS[i].name != nullptr; i++)
    {
        if (OPENECS_TEST_FUNCTIONS[i].func == ECSITest_Pixel)
        {
            lua_pushcfunction(state, ECSITest_Pixel);
        }
        else
        {
            lua_pushinteger(state, (lua_Integer)i);
            lua_pushcclosure(state, ECSITest_ForgetPixelsAndCall, 1);
        }

        lua_setfield(state, -2, OPENECS_TEST_FUNCTIONS[i].name);
    }

    if (luaL_loadbufferx(state, OPENECS_TEST_LUA, sizeof(OPENECS_TEST_LUA) - 1, "=test", "t") != LUA_OK)
    {
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "The test's Lua functions do not load: %s", lua_tostring(state, -1));
        lua_pop(state, 2);
        return SHUResult_ErrInternal;
    }

    lua_pushvalue(state, -2);
    lua_pushcfunction(state, ECSITest_Clock);
    lua_pushcfunction(state, ECSITest_Steps);
    lua_pushcfunction(state, ECSITest_Pass);

    if (ECSILua_Call(state, 4, 0))
    {
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "The test's Lua functions do not load: %s", lua_tostring(state, -1));
        lua_pop(state, 2);
        return SHUResult_ErrInternal;
    }

    return SHUResult_Ok;
}

/// @brief Ends the test and lets the garbage collector take its coroutine.
static void ECSITest_Finish(void)
{
    if (TEST.thread != nullptr)
    {
        TEST.ended = true;
        luaL_unref(ECSILua_GetState(), LUA_REGISTRYINDEX, TEST.threadReference);
        TEST.thread = nullptr;
    }

    arrfree(TEST.events);
    arrfree(TEST.eventModifiers);
    arrfree(TEST.sizes);
    TEST.nextEvent = 0;
}

/// @brief Frees the misuses that the test did not take.
static void ECSITest_FreeMisuses(void)
{
    SDL_LockSpinlock(&TEST.misuseLock);

    for (usz i = 0; i < arrlenu(TEST.misuses); i++)
    {
        SDL_free(TEST.misuses[i]);
    }

    arrfree(TEST.misuses);
    TEST.collecting = false;
    SDL_UnlockSpinlock(&TEST.misuseLock);
}

/// @brief Reads a field of the test table, at -2, that names a folder or a file relative to the test file, and adds an ending, such as a separator after a folder.
static void ECSITest_ReadPath(lua_State *state, const char *field, const char *path, const char *ending, char **retPath)
{
    if (lua_getfield(state, -2, field) == LUA_TSTRING)
    {
        const char *named = lua_tostring(state, -1);

        if (SDL_asprintf(retPath, "%.*s%s%s", ECSIPath_GetFolderLength(path, named), path, named, ending) < 0)
        {
            *retPath = nullptr;
        }
    }

    lua_pop(state, 1);
}

/// @brief Reads the presets that a test's opened field gives: a table of each one's name, or path relative to the test file, with when it was opened.
static SHUResult ECSITest_ReadOpened(lua_State *state, const char *path)
{
    if (lua_getfield(state, -2, "opened") != LUA_TTABLE)
    {
        lua_pop(state, 1);
        return SHUResult_Ok;
    }

    SHUResult result = ECSValue_Create(&TEST.opened);
    ECSValue_SetTable(TEST.opened);
    lua_pushnil(state);

    while (lua_next(state, -2) != 0)
    {
        const char *preset = lua_type(state, -2) == LUA_TSTRING ? lua_tostring(state, -2) : "";
        char *file = nullptr;
        char *full = nullptr;
        ECSValue *time = nullptr;

        if (ECSISession_IsPresetPath(preset) && SDL_asprintf(&file, "%.*s%s", ECSIPath_GetFolderLength(path, preset), path, preset) >= 0)
        {
            full = ECSIPath_GetFromOutside(file);
        }

        result = result ? result : ECSValue_SetTableField(TEST.opened, full != nullptr ? full : preset, &time);

        if (!result)
        {
            ECSValue_SetInteger(time, (i64)lua_tointeger(state, -1));
        }

        SDL_free(full);
        SDL_free(file);
        lua_pop(state, 1);
    }

    lua_pop(state, 1);
    return result;
}

#pragma endregion Source Only

/// @brief Moves the test on while a message dialog waits, so the test can read the dialog and answer it with keys or clicks.
/// @return false when the test cannot answer: it has ended, or the dialog opened inside the test's own step, as test.call can open one.
static bool ECSITest_StepDialog(void)
{
    return !TEST.resuming && TEST.thread != nullptr && ECSITest_Step();
}

SHUResult ECSITest_Load(const char *path, char **retPreset)
{
    SDL_assert(path != nullptr);
    SDL_assert(retPreset != nullptr);
    SDL_assert(TEST.thread == nullptr);

    lua_State *state = ECSILua_GetState();
    int top = lua_gettop(state);
    *retPreset = nullptr;

    if (luaL_loadfilex(state, path, "t") != LUA_OK)
    {
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "Cannot read the test '%s': %s", path, lua_tostring(state, -1));
        lua_settop(state, top);
        return SHUResult_ErrFile;
    }

    // the test runs in its own environment, which reads other globals from the shared global table
    lua_newtable(state);
    lua_createtable(state, 0, 1);
    lua_pushglobaltable(state);
    lua_setfield(state, -2, "__index");
    lua_setmetatable(state, -2);
    lua_setfenv(state, -2);

    if (ECSILua_Call(state, 0, 1))
    {
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "Error in the test '%s': %s", path, lua_tostring(state, -1));
        lua_settop(state, top);
        return SHUResult_ErrBadData;
    }

    if (!lua_istable(state, -1) || lua_getfield(state, -1, "run") != LUA_TFUNCTION)
    {
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "The test '%s' does not return a table with a run function.", path);
        lua_settop(state, top);
        return SHUResult_ErrBadData;
    }

    // a preset path is relative to the test file
    const char *preset = lua_getfield(state, -2, "preset") == LUA_TSTRING ? lua_tostring(state, -1) : OPENECS_TEST_PRESET;
    int folderLength = ECSISession_IsPresetPath(preset) ? ECSIPath_GetFolderLength(path, preset) : 0;

    if (SDL_asprintf(retPreset, "%.*s%s", folderLength, path, preset) < 0)
    {
        *retPreset = nullptr;
        lua_settop(state, top);
        return SHUResult_ErrAllocation;
    }

    lua_pop(state, 1);

    // files are paths relative to the test file too, opened as if the command line named them
    lua_getfield(state, -2, "files");

    for (int i = 1; lua_istable(state, -1) && lua_rawgeti(state, -1, i) == LUA_TSTRING; i++)
    {
        const char *name = lua_tostring(state, -1);
        char *copy = nullptr;

        if (SDL_asprintf(&copy, "%.*s%s", ECSIPath_GetFolderLength(path, name), path, name) >= 0)
        {
            arrput(TEST.files, copy);
        }

        lua_pop(state, 1);
    }

    // the loop leaves the first value that is not a file on the stack, above the table
    lua_pop(state, lua_istable(state, -2) ? 2 : 1);

    // the folder that stands for the user's presets, those that were opened, and the session to start from are relative to the test file too
    ECSITest_ReadPath(state, "presets", path, "/", &TEST.presets);
    SHUResult opened = ECSITest_ReadOpened(state, path);
    ECSITest_ReadPath(state, "session", path, "", &TEST.session);

    // the run function and the test table wait on the coroutine's stack until its first resume
    TEST.thread = lua_newthread(state);
    TEST.threadReference = luaL_ref(state, LUA_REGISTRYINDEX);
    lua_xmove(state, TEST.thread, 1);

    if (opened || ECSITest_PushTable(state))
    {
        ECSITest_Finish();
        SDL_free(*retPreset);
        *retPreset = nullptr;
        lua_settop(state, top);
        return SHUResult_ErrInternal;
    }

    lua_xmove(state, TEST.thread, 1);
    lua_settop(state, top);

    TEST.started = false;
    TEST.yielded = 0;
    TEST.failed = false;
    TEST.ended = false;
    SDL_LockSpinlock(&TEST.misuseLock);
    TEST.collecting = true;
    SDL_UnlockSpinlock(&TEST.misuseLock);
    ECSIDialogs_SetTest(ECSITest_StepDialog, ECSITest_GetWait);
    return SHUResult_Ok;
}

char **ECSITest_GetFiles(usz *retCount)
{
    SDL_assert(retCount != nullptr);

    *retCount = arrlenu(TEST.files);
    return TEST.files;
}

const char *ECSITest_GetPresetsFolder(void)
{
    return TEST.presets;
}

const ECSValue *ECSITest_GetOpened(void)
{
    return TEST.opened;
}

const char *ECSITest_GetSession(void)
{
    return TEST.session;
}

void ECSITest_Terminate(void)
{
    ECSITest_Finish();
    ECSITest_FreeMisuses();
    ECSIDialogs_SetTest(nullptr, nullptr);

    for (usz i = 0; i < arrlenu(TEST.files); i++)
    {
        SDL_free(TEST.files[i]);
    }

    arrfree(TEST.files);

    for (usz i = 0; i < arrlenu(TEST.keptTexts); i++)
    {
        SDL_free(TEST.keptTexts[i]);
    }

    arrfree(TEST.keptTexts);
    SDL_free(TEST.presets);
    ECSValue_Destroy(&TEST.opened);
    SDL_free(TEST.session);
    SDL_zero(TEST);
}

bool ECSITest_IsRunning(void)
{
    return TEST.thread != nullptr;
}

i32 ECSITest_GetWait(void)
{
    if (TEST.thread == nullptr)
    {
        return -1;
    }

    // test.waitUntil goes on after each pass, so the loop waits for something to happen, or for the time it gives up
    return ECSITimers_GetWaitUntil(TEST.untilTicks != 0 ? TEST.untilTicks : TEST.resumeTicks);
}

bool ECSITest_Step(void)
{
    if (TEST.ended)
    {
        return false;
    }

    if (TEST.thread == nullptr || (TEST.untilTicks == 0 && SDL_GetTicksNS() < TEST.resumeTicks))
    {
        return true;
    }

    // each input event gets its own pass of the loop, so it is handled, its events delivered and the window drawn before the next
    if (TEST.nextEvent < arrlenu(TEST.events))
    {
        SDL_SetModState(TEST.eventModifiers[TEST.nextEvent]);
        ECSITest_Route(&TEST.events[TEST.nextEvent]);
        SDL_PushEvent(&TEST.events[TEST.nextEvent++]);
        return true;
    }

    arrfree(TEST.events);
    arrfree(TEST.eventModifiers);
    TEST.nextEvent = 0;

    // the system may still resize a window, as a tiling compositor does, so the test goes on once the layout has the new size
    if (ECSITest_SyncWindows())
    {
        return true;
    }

    lua_State *state = ECSILua_GetState();
    // frames were drawn while the test waited, so its next pixel is read from a new one
    ECSIFrames_ForgetPicture();
    TEST.untilTicks = 0;
    TEST.steps++;
    TEST.resuming = true;
    int status = lua_resume(TEST.thread, state, TEST.started ? TEST.yielded : 1);
    TEST.resuming = false;
    TEST.started = true;

    if (status == LUA_YIELD)
    {
        // the thread's stack holds only what it yielded, which goes back to the test when it goes on
        TEST.yielded = lua_gettop(TEST.thread);
        return true;
    }

    if (status == LUA_OK && arrlen(TEST.misuses) != 0)
    {
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "The test failed: a function was misused; the log has where.");
        TEST.failed = true;
    }
    else if (status == LUA_OK)
    {
        SDL_Log("The test passed.");
    }
    else
    {
        // the thread writes its own trace, as compat-5.3 asks the thread that gets the text for the functions of the other one's stack
        luaL_traceback(TEST.thread, TEST.thread, lua_tostring(TEST.thread, -1), 0);
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "The test failed: %s", lua_tostring(TEST.thread, -1));
        TEST.failed = true;
    }

    ECSITest_Finish();
    return false;
}

int ECSITest_GetStatus(void)
{
    return TEST.failed || TEST.thread != nullptr ? 1 : 0;
}

void ECSITest_NoteMisuse(const char *message)
{
    SDL_LockSpinlock(&TEST.misuseLock);

    if (TEST.collecting)
    {
        arrput(TEST.misuses, SDL_strdup(message != nullptr ? message : ""));
    }

    SDL_UnlockSpinlock(&TEST.misuseLock);
}
