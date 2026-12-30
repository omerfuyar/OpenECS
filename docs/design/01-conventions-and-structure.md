# OpenECS Design: Conventions, program structure, and main loop

Part of [OpenECS Design](../DESIGN.md). Principles and section map are in [DESIGN.md](../DESIGN.md); user guide is in [GUIDE.md](../GUIDE.md).

## 1. Conventions

### 1.1 Language

- C23 standard is used everywhere. Its forms are preferred to older ones: `nullptr` instead of `NULL`, `static_assert`, `constexpr`, `bool` as a keyword, and enumerations with a fixed type.
- Lua is LuaJIT 2.1, with its extensions (9.6). Lua code writes LuaJIT's syntax where it is shorter or safer:
  - `+=`, `-=`, `*=` and `..=` for a value that changes by itself: `count += 1`, `text ..= line`;
  - `continue` to skip the rest of a loop's pass, in place of nesting the rest in an `if`;
  - `??` for a default that may be `false`, as `or` replaces `false` too: `props.visible ?? true`;
  - `?.` to read through a value that may be nil: `state.selected?.name`;
  - the bit operators `& | ~ << >>` in place of the `bit` library; they work on 32 bits and give signed results, so `0xFF000000 | 0` is negative (11.7);
  - `const` for a local that never changes, such as a table of constants at a file's top: `const SIZES = { ... }`.
- A whole division is `math.floor(a / b)`: LuaJIT has no `//`.
- A Lua plugin's panel type is a class: a table, such as `Canvas`, with `Canvas.__index = Canvas`, whose functions are methods. Its `create` gives the panel's state as an object of the class, `setmetatable({ panel = panel }, Canvas)`, and the type's description names the methods: `draw = Canvas.draw`. The core calls `draw(state, surface, seconds)`, which is `state:draw(surface, seconds)`, so each method takes the state as `self`. The plugin's own functions on a panel are methods too: `self:load(path)`.

  ```lua
  local Canvas = {}
  Canvas.__index = Canvas

  function Canvas.create(panel, saved, version)
    return setmetatable({ panel = panel, strokes = saved or {} }, Canvas)
  end

  function Canvas:draw(surface, seconds)
    surface:fill(0, 0, surface.width, surface.height, "background")
  end

  ecs.panel.registerType({ name = "canvas", title = "Canvas", create = Canvas.create, draw = Canvas.draw, destroy = Canvas.destroy })
  ```

- A class gives methods, and operators where its values are numbers of a kind, as structs' are (10.11). An `__index` that is a function, or a `__newindex`, does work out of sight and breaks principle 4 (0.6): a setting is read with `ecs.setting.get`, not as a field.
- Bytes for C, such as vertices, pixels and samples, are built in an FFI array and given as a string: `ffi.new("float[?]", count)`, then `ffi.string(array, ffi.sizeof(array))`. A string's bytes are read through a pointer: `ffi.cast("const float *", text)`, valid while the string is.

### 1.2 Names

| What                                     | Form                            | Example                                                           |
| ---------------------------------------- | ------------------------------- | ----------------------------------------------------------------- |
| Public type                              | `ECS` + PascalCase              | `ECSPanel`, `ECSSurface`, `ECSPanelTypeDesc`                      |
| Function that belongs to a type          | `ECS<Type>_<Verb>`              | `ECSPanel_SetTitle`, `ECSLayout_Move`, `ECSTimer_Start`           |
| Function that belongs to no type         | `ECS_<Verb>`                    | `ECS_RunInBackground`, `ECS_Log`                                  |
| Enumeration value                        | `<Type>_<Value>`                | `ECSSurfaceType_Gpu`, `ECSZone_Left`                              |
| Internal type                            | `ECSI` + PascalCase             | `ECSIPanel`, `ECSINode`, `ECSIZone`                               |
| Internal function or function-like macro | `ECSI<Type or module>_<Verb>`   | `ECSIValue_Clear`, `ECSILayout_Tidy`, `ECSILua_Call`              |
| Constant: macro or constant table        | `OPENECS_` + UPPER_SNAKE        | `OPENECS_API_VERSION`, `OPENECS_EXPORT`, `OPENECS_CORE_FUNCTIONS` |
| Struct field, parameter, local variable  | camelCase                       | `stateVersion`, `redrawOn`                                        |
| Function pointer field                   | PascalCase                      | `Create`, `Draw`, `SaveState`                                     |
| Function pointer type                    | `ECS` + PascalCase + `Function` | `ECSTimerFunction`, `ECSPanelDrawFunction`                        |
| Output parameter                         | `ret` + name                    | `retPanel`, `retTimer`                                            |
| File                                     | PascalCase                      | `OpenECS.h`, `Layout.c`                                           |
| File-level state                         | one `static` struct, UPPER_CASE | `LAYOUT`, `RENDERER`                                              |

- Internal names follow the public ones with `ECSI` in place of `ECS`. An internal enumeration value is `<Type>_<Value>` too: `ECSINodeType_Split`.
- `main.c` and Lua files, such as `manifest.lua` and presets, keep lowercase names.
- A type that tells variants apart ends with `Type`, never `Kind`: `ECSSurfaceType`, `ECSPanelEventType`. Its field is named `type`.
- Lua names use camelCase: `ecs.panel.registerType`, `saveState`, the setting `ecs.keepSession` and the event type `pointerDown`. The core's Lua names live in the `ecs` module (9.6). The core's own settings, events and bindable functions start with `ecs.`, for example the setting `ecs.focus`. A plugin declares its names without its own name before them (9.9).

### 1.3 Types and results

- The core uses `shu.h` for its basic types (`i32`, `u32`, `f32`, `usz` and so on), for `SHUSlice` and `SHUSliceView`, for `SHUResult` and `SHUWUR`, and for `SHU_ReturnResult`.
- The plugin header includes `shu.h`, so plugins use the same types.
- Memory is passed as a `SHUSlice` or `SHUSliceView`, not as a separate pointer and size.
- Every function pointer type has a typedef, which fields, parameters and casts use.
- An object that plugins hold is an opaque handle: `typedef struct ECSIPanel *ECSPanel;`. Its fields stay internal.
- A function that creates an object returns `SHUResult` and writes the new handle to an output parameter, which comes first after the plugin: `SHUResult ECSTimer_Start(ECSPlugin plugin, ECSTimer *retTimer, ...)`. Its `Destroy` or `Stop` takes a pointer to the handle and sets it to `nullptr`.
- Other functions take the object they act on first. Functions that act for a plugin take the plugin first.
- Reading and changing a value use `Get` and `Set`: `ECSPanel_GetTitle`, `ECSPanel_SetTitle`. In Lua, such a value is a field of the handle instead: `panel.title` (11.4).

### 1.4 Errors

Every function, of the core or of a plugin, in C or in Lua, fails in one of two ways.

- **A failure** has a cause outside the caller: a missing file, a lost connection, a shader that the GPU refuses, memory that runs out. The function gives nothing and why, and the caller decides what to do.
  - A core function in C returns a `SHUResult`. `SHUResult_Ok` is zero, so `if (ECSService_GetFunction(...))` checks for failure. Functions whose result must be checked are marked `SHUWUR`. The core logs why (14.3).
  - A core function in Lua gives `nil, message`. When memory runs out, any line of Lua raises an error, as any may allocate, and a core function is one of them.
  - A service gives why as its last result, `out string error` (10.8).
- **A misuse** is a bug of the caller: an argument of the wrong type, a `nullptr` handle, an index out of range, data that does not fit, such as too few pixels for an image's size, a call from the wrong thread, or a registration that is not valid, such as a bad signature or a second one of a name. Each function checks what it is given with `ECS_Check` in C and `ecs.check` in Lua, in every build. A misused call never finishes as asked, and the callback that made it fails (14.2). The check says what is wrong in the caller's words: a Lua function that takes a table names the field, as in "bad field 'surface' in a table given to 'registerType' ("pixels" or "gpu" expected, got "GPU")".
  - Lua code stops at the call: it raises an error at the line that made it.
  - C code cannot be stopped in the middle, so the call returns and gives nothing: `nullptr`, zero, or `SHUResult_ErrAssertion` from a function that returns a `SHUResult`. The code runs on to the end of its callback.
- `SDL_assert` checks only the core's own invariants, which hold whatever plugins do; a failed one is a bug of OpenECS. Release builds turn these assertions off.

### 1.5 Files

- Headers are in `include/`, source files in `src/`.
- `include/OpenECS.h` is the one header that plugins include, with `shu.h`, which it includes. It holds every public type and function, with documentation. The build copies these two and `include/ecs.lua` (9.6) to the build's `include/` folder, beside the plugins' definition files (10.10), and plugins are built against that folder alone, so they never see the core's headers or its dependencies'.
- Each module (2.1) is a pair of files in its group's folder: `include/<group>/<Module>.h` with the module's declarations and their documentation, and `src/<group>/<Module>.c` with the definitions. Includes name the folder: `#include "base/Values.h"`.
- `src/main.c` only reads the command line and runs the App module.
- A module includes only the modules listed before it in 2.1, so modules never depend on each other in a cycle. So a group includes only its own folder and the groups before it. `.github/scripts/check.sh` checks every include of the core against that order.
- When a module must call a later one, the later one gives it the function when it starts, and takes it back when it stops: Tooltips gives Popups the function that hides the tooltip of a popup that closes, and Dialogs gives Panels the one that asks about unsaved work.
- A source file includes its own header first, then the core's other headers sorted by path, then the dependencies' headers.
- Headers hold declarations only: types, function declarations and macros. Function and variable definitions, including `static inline` functions, are in source files.
- Headers start with `#pragma once` and group their contents with `#pragma region`. A source file keeps its internal elements in a `Source Only` region. Each repository's `shuild.c` groups its parts in regions too, such as `Setup`, `Main` and `Tests`.
- Functions used by only one source file are `static`.
- First-party plugins and presets are in OpenECS-std, in `std/` (17.7).
- Examples are in OpenECS-examples, in `examples/` (17.6). They are the tests too (17.5).

### 1.6 Style

- Documentation comments use `///` with `@brief`, `@param`, `@return` and `@note`, on every public declaration. They say what a thing does and what it takes, not which modules or plugins use it, as that changes without the thing changing. Each `@return` names the `SHUResult` values the function can return. A public function's comment ends with `@lua` (11.5).
- Allman braces and four spaces for indentation. clang-format formats the code as `.clang-format` says, and clang-tidy checks names (1.2), the length of names, how hard a function is to follow, and common bugs as `.clang-tidy` says.
- A variable or parameter name has at least three letters; only `i`, `j`, `k`, `x`, `y`, `z`, `w`, `h` and `id` are shorter.
- A function that grows long or nested is split into functions that each do one job and say it in their names.
- An unused parameter is marked `(void)name;`.
- Plain comments are short and lowercase; `// todo` marks unfinished work and `//!` marks something important.
- Compiler attributes are used through macros, never written out: `OPENECS_EXPORT`, `OPENECS_PRINTF`, `SHUWUR`.

### 1.7 Dependencies

- Before writing a function, check that no dependency already has it.
- The core calls SDL directly, without wrappers, for memory, text, files and paths, shared libraries, logging and assertions: `SDL_malloc`, `SDL_strdup`, `SDL_asprintf`, `SDL_GetPrefPath`, `SDL_LoadObject`, `SDL_Log`, `SDL_assert`.
- Dynamic arrays and hash maps come from `stb_ds.h`. The core includes it through the glue header `stb/stbSDL3.h`, which sets it to use SDL's allocator and assertions. The core has no fixed limits on counts, such as the number of plugins or panels.
- Each job has one implementation, used everywhere. For example, all logging goes through SDL's log, C code takes its memory from SDL's allocator, and Lua's objects, which are many and small, are in the memory that LuaJIT's own allocator keeps.

## 2. Program structure

### 2.1 Modules

In order: a module includes only the modules above it (1.5). The modules are in four groups, each in its own folder.

| Group     | Module      | Job                                                                                                                                                            |
| --------- | ----------- | -------------------------------------------------------------------------------------------------------------------------------------------------------------- |
| base      | Log         | Where SDL's log goes, and how its lines look (14.4).                                                                                                           |
|           | Paths       | What a path looks like on each system, and paths relative to the program's folder or to a file.                                                                |
|           | Keyboard    | Key combinations as text, and the keys that they name on the user's keyboard layout (7.3).                                                                     |
|           | Sanitizers  | The sanitizers' settings in Debug builds (17.3).                                                                                                               |
|           | Text        | A text that grows as parts are added.                                                                                                                          |
|           | Values      | Generic values (10.3).                                                                                                                                         |
|           | Lua         | The Lua state. Reads data files (11.2) and runs all Lua code in protected calls.                                                                               |
|           | Timers      | Functions that run on the main thread after a time, once or again and again (3.2).                                                                             |
|           | Profile     | Where the main thread's time goes, by step of the loop, by plugin and by panel (3.5).                                                                          |
| runtime   | Plugins     | Finding, ordering and loading plugins. Logging for plugins.                                                                                                    |
|           | Events      | Core and plugin events, the event queue, the plugins' timers on base/Timers.                                                                                   |
|           | Settings    | Declarations, layers, explanations.                                                                                                                            |
|           | Tasks       | Work on worker threads, and functions that other threads send to the main thread (3.3).                                                                        |
|           | Services    | Function registry, signatures, and calls between C and Lua (10). The only module that calls libffi.                                                            |
|           | Definitions | The definition files of plugins' functions, and the files of the plugin interface (10.10).                                                                     |
|           | Offers      | The functions that plugins offer outside the tool, and the calls of them (10.12).                                                                              |
| interface | Gpu         | The GPU device that the windows share (5.3), what plugins make on it, and the draws into GPU surfaces (5.5).                                                   |
|           | Panels      | Panel types, panels, the pixels each panel draws, and the pointer's shape.                                                                                     |
|           | Layout      | Workspaces and their layout trees: operations, tidying, sizes, focus, closed panels and saving. Each workspace keeps its keys table (7.8).                     |
|           | Popups      | Popups, the pixels each popup draws, and its events (4.6).                                                                                                     |
|           | Keys        | The core prefix and the keys after it, every key binding (7.4, 7.5, 7.8), and the keys in the texts that a tool shows (7.3).                                   |
|           | Look        | What the core's own interface looks like, from the settings: its colours, sizes and font (12).                                                                 |
|           | Window      | The OS windows and their renderers, and finding a window by its root, its number or a point.                                                                   |
|           | PopupViews  | How popups show (4.6): each in a window of its own, or inside its panel's OS window.                                                                           |
|           | TitleBar    | The title bar and the frame that OpenECS draws around an OS window (6.11).                                                                                     |
|           | MenuViews   | How the core's menus show (6.8): their places, their rows, and the entry at a point.                                                                           |
|           | Cards       | The buttons of the card in a panel's place (14.2).                                                                                                             |
|           | Pointer     | What the pointer does with the core's own interface: dividers, tabs and grips, dragging them (6.3, 6.7), and locking it (4.6).                                 |
|           | DialogViews | How a message dialog shows, and the lens while the user picks a colour (7.7).                                                                                  |
|           | Drawing     | The core's own interface, laid out and drawn (6.9). The only module that calls Clay.                                                                           |
|           | Frames      | The frames (3.1): opening and closing the OS windows as the workspace's roots ask, drawing and presenting those that changed, and how long until the next one. |
|           | Tooltips    | The tool's one tooltip, which the core draws for its own parts and for the plugins (4.7).                                                                      |
|           | Clipboard   | Texts and typed data on the system's clipboard.                                                                                                                |
|           | Dialogs     | The system's file dialogs, and the message dialogs that the core draws (7.7).                                                                                  |
|           | Screen      | The system's own picker of a colour, and the pictures of the displays (7.7).                                                                                   |
|           | ColorPick   | The colour that the user picks from the screen for a plugin (7.7).                                                                                             |
|           | Menus       | The core's bindable functions, and the menus that offer them (6.8).                                                                                            |
|           | Input       | SDL's input events, focus, pointer routing, key dispatch, the event of the prefix, text input.                                                                 |
| app       | Session     | Reading presets and sessions, applying them, writing them.                                                                                                     |
|           | Presets     | The list of presets, and which of them were opened, and when (13.7).                                                                                           |
|           | Desktop     | The tools' entries in the system's application launcher (13.9).                                                                                                |
|           | Workers     | Lua scripts on threads of their own, and the messages between them and the main thread (3.4).                                                                  |
|           | Bindings    | The `ecs` module: the plugin interface for Lua plugins (11.3).                                                                                                 |
|           | Test        | Runs a test (17.5).                                                                                                                                            |
|           | Calls       | Calls the offered function that the command line names, and lists the offered ones (13.6).                                                                     |
|           | App         | Start-up, the main loop and shutdown (2.3, 3.1, 2.4).                                                                                                          |

### 2.2 The boundary

- No header that plugins include, and no function that plugins call, exposes a type from SDL, Lua, Clay or libffi.
- `shu.h` is part of the plugin interface (1.3), as `OpenECS.h` is: it gives C's types short names and says how a call went, and hides no library.
- Plugins get no object of a library that the core uses, and the plugin interface includes no dependency's header: a plugin that uses a library, SDL too, brings it itself (17.2). What a plugin makes on the GPU has types of OpenECS's own (5.5). Inside the core, every module calls SDL directly (1.7).
- Plugins can call only the core functions marked `OPENECS_EXPORT`. Every other function of the core is hidden from them (17.2).

### 2.3 Start-up

1. Read the command line (13.6) and find the preset or session.
2. Start Lua. Read the preset's identity, plugins and settings as data (11.2).
3. Give SDL the tool's identity (name and app id) with `SDL_SetAppMetadata`. This happens before any OS window exists, because SDL needs the identity before it starts.
4. Start SDL, and open the main OS window and its renderer, with the tool's icon (13.2). A headless run opens none (13.6).
5. Find plugins, read their manifests, resolve dependencies and compute the load order (9.3).
6. Load each plugin in order and call its `Init`. Plugins register what they provide.
7. Build the settings layers (12).
8. Restore plugin state, then build the layout and panels, from the preset or, with `ecs.keepSession`, from this tool's last session (13.4). A headless run has no layout (13.6).
9. Report the settings and keys whose names nothing registered (7.8, 12.1).
10. Pass the files of the command line to the `open` function (13.6).
11. Enter the main loop. The call that the command line asks for is made at the end of its first pass, once the events of the start are delivered (13.6).

### 2.4 Shutdown

1. Ask about unsaved work (4.5). The user may cancel.
2. Save the session for the next start (13.4).
3. Tell who asked for a colour, or for a file dialog that is still open, that nothing was chosen (7.7). Destroy the panels, then the objects of handles (10.6).
4. Stop the background work (3.3): running work finishes, waiting work is dropped, and their `done` functions run. Then the calls of offered functions that have not ended end with an error (10.12), and the objects of the handles that all these functions made are destroyed.
5. Destroy the plugins in reverse load order: each plugin's `Destroy` function runs (9.4). Timers, events and the functions of other plugins still work then. Then the functions that the plugins' own threads sent to the main thread until then run (3.3, 9.4).
6. Stop the Lua workers (3.4) and wait for their threads. Forget the handles that plugins made while they shut down, and free the services.
7. Free the timers, then unload the plugins' libraries.
8. Stop SDL and Lua.

## 3. Main loop, timers and threads

### 3.1 The loop

The loop wakes up only when an input event arrives, a timer is due, background work finishes, or a frame is due because a visible panel draws continuously.

One pass of the loop:

1. Wait for one of the reasons above.
2. Handle input: hit testing, focus and key dispatch (7).
3. Run the functions that other threads sent to the main thread (3.3), and the timers that are due.
4. Deliver queued events (8).
5. Recompute the layout if it changed.
6. Draw the visible panels that need it: continuous panels, and panels that asked to be redrawn or changed size or scale.
7. Compose and present the OS windows that changed: every visible one after a change that may show anywhere, such as the layout, a setting or the interface's state, and otherwise those whose own panels or popups drew. A popup window is presented when it drew or moved.

The wait uses `SDL_WaitEventTimeout` with the time until the next timer or the next allowed frame, and does not wait while events are queued. A headless run (13.6) has no display to wait for, and SDL would look for its events a thousand times a second there: its wait ends when a timer is due or another thread sends a function to the main thread (3.3), and it looks for SDL's events, such as the system's request to quit, ten times a second.

- Continuous drawing is paced by the display's refresh (vsync). The setting `ecs.vsync` is the frame rate in percent of the refresh rate: 100 (the default) waits for every refresh, 50 for every second one, and 0 turns vsync off with no limit. A percentage that divides 100, such as 50, sets SDL's vsync interval; others keep vsync on and the core limits the frames.
- On Wayland, vsync is off and the core limits the frames to the rate that `ecs.vsync` asks for: the compositor shows whole frames already, and it gives a hidden window no refreshes, so waiting for one would stop the program.
- Some drivers accept vsync without waiting for it, so the core also limits frames to 1.1 times the rate that `ecs.vsync` asks for. A working vsync still sets the pace.
- A hidden, minimized or covered window is not drawn. A screenshot of the tests draws every shown window.
- Panels draw before the core declares its interface, because a panel's `Draw` may change its title, which the interface shows.

### 3.2 Timers

- Plugins ask for timers: once or repeating, with an interval. Timers run on the main thread, in step 3 of the loop.
- `ECSTimer_Start(plugin, &timer, 0.1, true, function, data)` writes a new timer into `timer`; `ECSTimer_Stop(&timer)` stops it. Lua: `ecs.timer.start(0.1, true, callback)` returns a handle, and `handle:stop()` stops it.
- Timers belong to the plugin, as subscriptions do. A panel that starts a timer stops it in its type's `Destroy`.
- A one-shot timer ends when its function runs. Stopping a timer that ended or stopped does nothing, so a panel stops its timers in `Destroy` whether they fired or not. A repeating timer that falls behind skips the calls it missed.
- The core keeps timers in a table of slots, with a free list. A handle names a slot and its generation, which grows when the timer ends or stops, so an old handle names nothing.

### 3.3 Threads

- OS windows, input, layout, event delivery, timers, every call into the plugins' Lua state and every callback that a plugin registers run on the main thread. SDL expects window and event calls there, and a Lua state must not be used by two threads at once.
- Background work posts its result to the main thread, which delivers it.
- `ECS_RunInBackground(plugin, work, done, data)`: `work` runs on a worker thread from a small pool, then `done(data, dropped)` runs on the main thread. `done` runs once for each call: `dropped` is true when the work never ran, so `done` is where the plugin frees `data`. A plugin's Lua code never runs on these threads. A Lua plugin uses services that work in the background, or starts a worker (3.4), which runs a script of its own.
- The pool has one thread for each processor core but one, at most 4. It starts when background work first comes.
- A function that another thread sends to the main thread waits in the core's queue, which the loop empties at one step of each pass (3.1); the functions that come meanwhile wait for the next pass. Message dialogs (7.7) and disabling a plugin (9.10) never empty it, so these functions never run inside other code; disabling takes out only the plugin's own `done` functions, and runs them. A function that the main thread sends to itself runs after the current callback returns, with the queued events (8.2).
- On exit, running work finishes and waiting work does not run; its `done` gets `dropped`. Both happen before the plugins' `Destroy` functions run (2.4), so no work uses what `Destroy` freed.
- The thread-safe functions are: running a function on the main thread (`ECS_RunOnMainThread`, built on `SDL_RunOnMainThread`), `ECS_RunInBackground`, logging, and those that take a path apart or make it absolute, such as `ECSPath_GetFull`. Every other function is for the main thread only: each function documents its thread rule, and a call from another thread is a misuse that says so (1.4).
- Native plugins may create their own threads, under the same rule.

### 3.4 Workers

A worker is a Lua script that runs on a thread of its own, in a Lua state of its own. Lua plugins use workers for long work, such as counting or parsing, while the main thread stays free.

- `ecs.worker.start(desc)` starts a worker and gives its handle, or nil and a message. The description holds:
  - `file`, the script, a path in the plugin's folder;
  - `input`, a value that the script gets as its `...`;
  - `message`, a function that gets each value that the script sends;
  - `done`, a function that gets the end of the script: `true` and the value it returned, or `false` and its error.
- `worker:send(value)` sends a value to the worker. `worker:stop()` stops it. `worker.running` is whether its script still runs.
- Inside the script, `require("ecs")` gives a small table: `ecs.log`, `ecs.plugin` (`name`, `version` and `folder`), and the worker's own functions:
  - `ecs.worker.receive(seconds)` gives the oldest value that the plugin sent. It waits for one at most `seconds`, or without end if `seconds` is missing. It gives nil when the time runs out.
  - `ecs.worker.send(value)` sends a value to the plugin.
- The script has every Lua library, as plugins do (9.6). Its `require` finds modules in the plugin's folder first. It cannot call the core or other plugins, because they run on the main thread only.
- Values go between the threads as copies: the bytes that LuaJIT's `string.buffer` encodes them to, decoded on the other side. They are nil, booleans, numbers, LuaJIT's 64-bit integers, texts, and tables of them, without their metatables. A function, a handle, a struct or any other userdata or cdata cannot be encoded, so sending one, starting a worker with one in `input`, or returning one from the script is an error. A struct goes as the table of its fields.
- `message` and `done` run on the main thread, between passes of the loop, like a background task's `done` (3.3). An error in them is reported (14). So is an error in the script, which ends it.
- `stop` ends the script at its next `receive` or call of `ecs`; a loop that calls neither runs until it ends, as LuaJIT runs no hooks in the code it compiles. After `stop`, its `message` and `done` are not called again. A script that waits in a C function, such as `io.read`, ends when that function returns.
- A worker runs until its script ends or it is stopped, even when its handle is dropped. On exit, the core stops every worker and waits for it (2.4).
- Lua only: a native plugin runs work with `ECS_RunInBackground`, or on threads of its own (3.3).

### 3.5 Profile

The core measures where the main thread's time goes while the setting `ecs.profile` is on, so a profiler plugin can show it. Off, it measures nothing and costs nothing.

- **Steps.** Each moment of a pass of the loop belongs to one step: `wait`, `input`, `timers`, `events` (the rest of the pass before the frame), `layout`, `panels`, `upload` (the panels' pixels copied to their textures), `interface` (the core's own) and `present`. The core keeps the steps of the last 240 passes.
- **Plugins.** A plugin's time is the time its code runs on the main thread: its callbacks, also those that it gave another plugin (10.4), and its functions that other plugins call through the core, from Lua to C and from C to Lua. A plugin's time leaves out the plugins it calls, so a Lua panel's calls into draw are draw's. Calls that do not pass the core, from C to C by raw pointer and from Lua to Lua, stay the caller's (10.4). The core's own callbacks and services count as `ecs`. Other threads are not measured, as they run beside the frames.
- **Panels.** A panel's time is its `Draw`, with the plugins it calls.
- **Lua functions.** LuaJIT's sampling profiler looks at the main thread's Lua code every millisecond, and counts the Lua function that runs: compiled, interpreted, or in Lua's garbage collector or LuaJIT's compiler. A sample in C code counts toward no function, as the plugin of that C has the time. A function is named by its file, from its plugin's folder, and by its name, or the line where it starts: `init.lua:element`. Its plugin is the one that its file is named by (9.6); the core's own Lua code is `ecs`. LuaJIT has one profiler, so a plugin that starts its own, such as `jit.p`, ends this sampling until `ecs.profile` is turned on again. On Linux and macOS its timer is the signal SIGPROF, and LuaJIT forgets its state before it stops the timer, so a signal between the two would read that state through NULL: the core stops the timer itself first, and discards a signal still pending, before it stops LuaJIT's profiler.
- Plugins' and panels' times are summed over a second: their time, their longest call and their number of calls. The profile gives the last whole second's. So it does for Lua functions: their samples, and their seconds, the samples' milliseconds.
- `ECSProfile_Get(value)` fills a value with the profile, in Lua `ecs.profile.get()`: `passes`, the last passes' steps, the oldest first; `plugins` and `panels`, the last second's times, the most first; and `functions`, the 50 Lua functions that took the most of the last second, each with its `name`, `plugin`, `samples` and `seconds`. It gives nil while `ecs.profile` is off.
