# OpenECS Design: Events, plugins, services, and Lua

Part of [OpenECS Design](../DESIGN.md). Principles and section map are in [DESIGN.md](../DESIGN.md); user guide is in [GUIDE.md](../GUIDE.md).

## 8. Events

A plugin can declare its own events, such as `canvas.selectionChanged`, and emit them; other plugins subscribe to them. So data that several panels show can live in a service (10), and its panels hear when it changes.

### 8.1 Types

- A panel gets the events about itself (`ECSPanelEvent`): input (key, pointer, wheel, text, drag and drop), focus, and whether it is shown, hidden or resized.
- Named events carry a value (10.3). The core emits its own (8.4), and plugins declare and emit theirs (8.3).
- Events are notifications. Handlers return nothing and cannot cancel anything.
- A panel gets `Shown` when it becomes visible and `Hidden` when another tab, workspace or maximized group hides it, and `Resized` when its size changes while it is visible. `Shown` and `Resized` carry the size in layout units. The layout checks after each pass, so a panel that was never visible gets no `Hidden`.
- A panel's event is a tagged union, `ECSPanelEvent`: its type chooses which member is set, `pointer`, `wheel`, `key`, `size`, `drop` or `text`. Every input event carries the modifiers held when it happened. A pointer press and its release carry `clicks`, the press's place in a row of quick presses at one spot, as SDL counts them with the system's double click time and distance, 500 ms and 32 pixels where the system tells none: 2 for a double click. A panel makes double clicks from it, not from a timer of its own, so they follow the system and count alike on a slow computer and in a test (17.5). A wheel amount is positive away from the user, even when the system flips the wheel.

### 8.2 Delivery

- Events are queued and delivered on the main thread after the current callback returns, never inside another event handler.
- An event that a handler emits waits for the next delivery, which follows at once, so handlers that emit when they hear one cannot hold the main loop. What a handler does to a panel or a popup, such as giving a panel the focus, reaches it in the same delivery, after the events that wait.
- An event goes to its subscriptions in the order they were made. A subscription made in a handler hears the next event, not the one being delivered.
- Changes take effect immediately; only the notification waits. A closed panel leaves the layout at once, but its `Destroy` runs after the current delivery finishes, so no handler meets a destroyed panel.

### 8.3 Named events

- A plugin declares the named events it emits by their local names: `ECSEvent_Declare(plugin, "selectionChanged", description)` declares `canvas.selectionChanged`, whose name starts with the plugin's name. Only the declaring plugin emits it: `ECSEvent_Emit(plugin, name, value)`. The value may be `NULL`; the core copies it.
- `ECSEvent_Subscribe(plugin, &subscription, name, fn, data)` calls `fn(data, name, value)` for each emission; `ECSEvent_Unsubscribe` ends it. A subscriber hears the core's events, its own, and those of plugins its manifest depends on. The event must be declared first, so a plugin subscribes after its dependencies have loaded.
- Emissions are queued like every other event (8.2).
- A panel type that names an event in `redrawOn` draws its panels again at each emission, without a subscription (4.3).
- When a plugin fails, its events, its subscriptions and the subscriptions to its events are removed.
- Lua: `ecs.event.declare(name, description)`, `ecs.event.emit(name, value)` and `ecs.event.subscribe(name, callback)`, which returns a subscription with `unsubscribe()`. `callback` gets the name and the value.

### 8.4 The core's named events

Panels are named by their id (`ECSPanel_GetID`, `panel:getId()`); `ECSLayout_FindPanel(id)` and `ecs.layout.findPanel(id)` find them. `ECSLayout_FindByType(type)` and `ecs.layout.findByType(type)` find an open panel of a type, one in the current workspace first, so a menu entry that shows a panel focuses the open one rather than opening another. `ECSLayout_OpenOrFocus(plugin, &panel, type)`, in Lua `ecs.layout.openOrFocus(type)`, does that in one call: it focuses the open panel of the type, or opens one in the default zone, and gives the panel. `ECSPanel_GetWorkspace(panel)`, in Lua `panel.workspace`, is the number of the workspace that a panel is in, so such an entry can open one in the current workspace when the open one is in another, as the sketch example's showCanvas does.

| Event                   | Value                                                                                                                                                                                                                       | When                                                                      |
| ----------------------- | --------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------- | ------------------------------------------------------------------------- |
| `ecs.panelOpened`       | `{ panel = id, type = name }`                                                                                                                                                                                               | A panel enters the layout, also when a session is built                   |
| `ecs.panelClosed`       | `{ panel = id, type = name }`                                                                                                                                                                                               | A panel leaves the layout                                                 |
| `ecs.focusChanged`      | `{ panel = id }`, or `{}` for none                                                                                                                                                                                          | Another panel gets the focus                                              |
| `ecs.workspaceSwitched` | `{ workspace = number }`                                                                                                                                                                                                    | Another workspace is shown                                                |
| `ecs.layoutChanged`     | nil                                                                                                                                                                                                                         | Panels are moved, grouped, closed, maximized or locked                    |
| `ecs.settingChanged`    | `{ name = full name }`                                                                                                                                                                                                      | A setting's value in effect changes                                       |
| `ecs.pluginsChanged`    | nil                                                                                                                                                                                                                         | Plugins were enabled or disabled (9.10)                                   |
| `ecs.logged`            | `{ time = "12:30:05.123", level = "debug"\|"info"\|"warn"\|"error", plugin = name or "ecs", message = text }`                                                                                                               | A line was logged, by the core, a plugin or SDL, on any thread (14.4)     |
| `ecs.prefix`            | `{ waiting = true, panel = id, keys = { { key = "M", ["function"] = name, text = what it does now, why = why it cannot now }, ... } }`, then `{ waiting = false }`, or `{ waiting = false, panel = id, key = "X", why = "The group is locked." }` when the key that came ran nothing | The core waits for the key after the prefix, and then waits no more (7.5). A `key` is as the user's keyboard labels it (7.3) |

## 9. Plugins

- A **native plugin** is compiled C code in a shared library; a **Lua plugin** is a script. They are interchangeable: a service written in Lua is called from C and the other way round, with no glue code written by hand.
- A plugin is a folder with its manifest and its code. OpenECS finds plugins in a folder the preset may name, the user's plugin folder, and the first-party plugins shipped with it (9.3).
- At start-up, OpenECS reads the manifests, works out the order from the dependencies, and loads the plugins the preset needs with those they depend on. Missing and circular dependencies are reported clearly. The user enables and disables plugins while OpenECS runs, and the session remembers it (9.10).
- What a plugin may do depends on what it touches: it receives input and binds keys only for its own panels; only a panel's own plugin sees or changes its state; any plugin may open, move, resize, focus or close any panel, and observe layout events, as the arrangement belongs to the user; and everything it registers starts with its name, such as `canvas.new`, so names cannot collide (9.9). This is not a security boundary: it keeps plugins out of each other's way by accident. Native plugins run with full access to the program.

### 9.1 On disk

``` text
plugins/
  canvas/
    manifest.lua   -- description and dependencies
    libcanvas.so   -- native code, for type = "native"
    init.lua       -- Lua code, for type = "lua"
```

- A plugin's code is of one kind. A native plugin's library is `lib<name>.so` on Linux (`<name>.dll` on Windows, `lib<name>.dylib` on Apple systems), and a Lua plugin's code starts in `init.lua`. Both are in the plugin's folder.

### 9.2 Manifest

```lua
return {
  name = "canvas",              -- unique, the folder's name; the prefix of everything it registers
  version = "1.2.0",            -- semantic version
  api = 10,                      -- plugin API version it was built for
  type = "native",              -- "native" or "lua"
  description = "Paint canvas", -- optional
  depends = { ui = "1.0" },     -- optional; plugin name = minimum version
}
```

- `name`, `version`, `api` and `type` are required, and `name` must be the folder's name, without a dot, as the names a plugin registers start with it and a dot (9.9). It must not be `prefix`, as a plugin's name is the scope of its keys for all its panels, and `prefix` the scope of the keys after the prefix (7.8). A field of the wrong type, or a field the manifest does not know, is an error too.
- Versions follow semantic versioning. A dependency's version means "this version, or a later one with the same major number": `"1.2"` accepts 1.2.0 up to, but not including, 2.0.0.
- Manifests are read as data, without running plugin code (11.2).
- A manifest describes the plugin to the core. It holds no build settings.
- Presets follow the same rules as manifests: they name the plugins they depend on.

### 9.3 Search path and load order

- Search order: the preset's directory, the user's plugin directory, then the first-party plugins shipped with OpenECS (16). The first plugin found with a given name wins, so a user can replace a first-party plugin.
- The load order is a topological order of the dependencies. A plugin that is missing, or whose version or API version does not match, is skipped, and its panels are placeholders (14.2).
- A mistake in the structure of a manifest or a preset stops the start with an error that names the file and the field, such as `workspaces[1].windows[1].panels[2].type`: a missing or wrong field, or dependencies in a cycle. Such files are wrong, not missing, so placeholders would hide the mistake.

### 9.4 Native plugin interface

- The plugin API version in the manifest is checked before the plugin's library is loaded.
- A native plugin calls the core's functions directly: `ECSPanel_SetTitle(panel, "main.c")`. The calls are resolved when the plugin's library is loaded, against the functions that the executable exports (17.2).
- A native plugin exports `ECSPlugin_Init`:

```c
/// @brief Every native plugin defines this function. The core calls it once, after it loads the plugin's library.
OPENECS_PLUGIN SHUResult ECSPlugin_Init(ECSPlugin plugin);
```

- `ECSPlugin_Init` receives the plugin's handle. Functions that act for the plugin take it first, so the core knows who is calling.
- A plugin registers things only inside `ECSPlugin_Init`.
- A plugin describes its own life, apart from its panels, as a panel type describes its panels' lives: `ECSPlugin_Register(plugin, &desc)` with an `ECSPluginDesc`, once. Its `SaveState` and `RestoreState` keep the plugin's state in sessions (13.2), and its `Destroy` runs before the program exits (2.4), in reverse load order, or when the plugin is disabled (9.10). Each gets the description's `data`. Lua: `ecs.plugin.register({ stateVersion = 1, saveState = fn, restoreState = fn, destroy = fn })`.
- A plugin whose `ECSPlugin_Init` fails is not destroyed, so it frees what it made before it returns.
- Plugins are loaded with `SDL_LoadObject` and `SDL_LoadFunction`.

### 9.5 ABI rules

- Within one plugin API version, the public types and functions, including those from `shu.h`, do not change. A change raises `OPENECS_API_VERSION`, and the core refuses plugins made for another version (14.2).
- Adding a function, or a value at the end of an enumeration, needs no new version.
- Plain C only: no C++ exceptions and no `longjmp` across the boundary.

### 9.6 Lua plugins

- All Lua plugins share one Lua state. Each plugin's code runs in its own environment, which reads globals from the shared global table. The core notes the environment of each plugin that runs, so it knows whose code a Lua function is (10.4).
- A plugin gets the core's Lua names from the `ecs` module: `local ecs = require("ecs")`. There is no global `ecs`.
- The environment has its own `require`. For `"ecs"` it gives the plugin's own `ecs` table, whose functions carry the plugin, so the core knows which plugin made an `ecs` call.
- For other names, `require` first looks in the plugin's folder: `require("parts.shapes")` finds `parts/shapes.lua`, or else `parts/shapes/init.lua`. It runs the module once, in the plugin's environment, so the module can also `require("ecs")`, and gives what the module returns, or `true` if it returns nothing. Each plugin has its own modules, so two plugins can have modules of the same name.
- A name that the plugin's folder does not hold, and that is a plugin's name, gives that plugin's functions as a table, by local name: `local draw = require("draw")` gives `draw.fill` for `draw.fill` (10.5).
- Other names go to Lua's `require`.
- Lua plugins run on [LuaJIT](https://luajit.org/) 2.1, at the release that `jit.version` gives, such as `LuaJIT 2.1.1795119671`: Lua 5.1 with a compiler that makes Lua code run at nearly C's speed. It is built with `LUAJIT_ENABLE_LUA52COMPAT`, so plugins have:
  - [Lua 5.1](https://www.lua.org/manual/5.1/)'s language and standard libraries: `string`, `table`, `math`, `coroutine`, `io`, `os`, `package` and `debug`. `io` reads and writes files, and `os` renames and removes them, runs commands and gives the time and the environment.
  - [The extensions from Lua 5.2 and 5.3](https://luajit.org/extensions.html): `goto`, `load` with a mode and an environment, `table.pack`, `table.unpack`, `table.move`, `rawlen`, `__pairs`, `__ipairs`, `__len` on tables, and `xpcall` with arguments.
  - [The syntax that LuaJIT 2.1 takes from LuaJIT 3.0](https://luajit.org/extensions.html#backports): the bit operators `~ & | << >> ~>>`, the compound assignments such as `+=` and `..=`, `continue`, `?.`, `??`, `a ? b : c`, `const`, short functions (`x -> x + 1`), `!`, `&&`, `||`, `!=` and `1_000`. It has no `//`, no metamethods for the bit operators, and no compound assignment that changes its operand in place.
  - LuaJIT's own libraries: [`bit`](https://bitop.luajit.org/api.html), [`ffi`](https://luajit.org/ext_ffi.html), which calls C and makes C data, [`jit`](https://luajit.org/ext_jit.html) with its profiler [`jit.profile`](https://luajit.org/ext_profiler.html), [`string.buffer`](https://luajit.org/ext_buffer.html), [`table.new` and `table.clear`](https://luajit.org/extensions.html). `require("jit.p")`, `jit.v` and `jit.dump` find their modules in `jit/` next to the executable.
  - `utf8` from [lua-compat-5.3](https://github.com/lunarmodules/lua-compat-5.3) 0.15.1, which is Lua 5.3's [`utf8`](https://www.lua.org/manual/5.3/manual.html#6.5).
- LuaJIT's compiler keeps up to 20000 traces, in up to 32 MB of machine code, which it takes as it grows, 64 KB at a time (`jit.opt`'s `maxtrace` and `maxmcode`), for every Lua state of the core, its workers' too. Its own limits, 1000 traces and 2 MB, hold one program's hot code, not a tool's plugins: when they fill, LuaJIT throws every trace away and compiles them all again. In a tool of about a dozen Lua plugins they filled every few clicks, and a click that redraws a few panels took 25 ms, a third of it in the compiler; with this room it takes 15 ms (Release, offscreen).
- LuaJIT has no integers: numbers are doubles, whole up to 2^53, and `math.type` and `string.pack` are missing (11.7). Lua cannot list or make folders, or remove a folder with what it holds; the standard plugin `fs` does all with files and folders (20.2). A plugin never calls `os.exit`, which would quit OpenECS without saving.
- What Lua plugins run on is stated, never hidden: this section names the Lua runtime and every library that comes with OpenECS and that plugins can use, with its project and version, and links to its documentation. A release that changes one says so in its description (19.5).
- `include/ecs.lua` describes the `ecs` module for editors: every function's parameters, results and documentation, in LuaLS annotations. It changes with the bindings.
- It also describes the files plugin authors write: `ecs.Manifest`, `ecs.Preset`, `ecs.Session` and `ecs.SettingsFile`. `---@type ecs.Preset` above a file's `return` gives editors completion and checks for its fields. A plugin's author adds the build's `include/` folder to `workspace.library` in the plugin's `.luarc.json`.
- A Lua plugin's `init.lua` runs once, in a protected call. An error fails the plugin.
- An error and its stack trace name a file by its plugin and its path in the plugin's folder, such as `canvas/parts/shapes.lua:12`, in a worker (3.4) too. LuaJIT shortens a name of 60 characters or more, so a full path in a user's folder would name no file. `ecs.plugins.list` gives each plugin's folder (9.10), where such a name is found.

### 9.7 Lifecycle

- The core records everything each plugin registers. If `ECSPlugin_Init` fails, the plugin's workers and background work stop as when it is disabled (3.3), its registrations are removed and it is marked failed.
- A native plugin's library is unloaded when the plugin is disabled (9.10), and at exit. Its `Destroy` stops the threads it started and waits for them, so none of its code runs after it. The functions that those threads sent with `ECS_RunOnMainThread` run after `Destroy` and before the library is unloaded. A function that the plugin's own code sends from the main thread, such as from its `Destroy`, belongs to the plugin, and is dropped once its library is unloaded.
- A native plugin's variables start anew when its library loads again, unless the system kept the library in memory, as glibc does one with C++ in it. So a `Destroy` empties the variables that the plugin's next start would read, such as a list and its count, but not what the functions that its threads sent still read, such as the plugin's handle.

### 9.8 No plugin is special

- Every plugin is a plugin on disk; the executable contains none, and gives none more than the plugin interface gives all of them. A standard plugin draws, plays sounds and reads files with what any other could use.
- The executable shares no library with plugins. A plugin that reaches the system brings its own library for it, compiled in (17.2), and one that draws with the GPU uses the core's functions (5.5), since the picture goes through the core.

### 9.9 Names

- Everything a plugin registers is named `<plugin name>.<local name>`: functions (`canvas.new`), panel types (`canvas.view`), handle types, events and settings (`canvas.grid`).
- A plugin declares each of them by its local name, and the core adds the plugin's name and a dot: `ecs.setting.declare({ name = "grid", ... })` declares `canvas.grid`. A local name must not start with the plugin's own name and a dot.
- A function's local name may have dots: its parts before the last dot are namespaces, such as `json` in `parse.json.read`. Lua's table of the plugin holds each namespace as a table, so `require("parse").json.read(text)` calls it; C looks it up by its full name, and the plugin's header (10.10) names it `json_read`. A plugin cannot have a function whose name is a namespace of another, such as `parse.json` beside `parse.json.read`.
- Everything else takes full names, because it may name what another plugin declared: looking up, emitting, subscribing, binding keys, presets and settings files.
- Core code never checks a plugin's name to decide what to do, nor asks for what a single plugin has, which is its name in other words: whatever the core asks of a plugin, any other plugin can give, with no change in the core. First-party plugins get no special treatment.

### 9.10 Enabling and disabling plugins

- A plugin that loaded is enabled. While OpenECS runs, `ECSPlugins_Disable(name)` and `ECSPlugins_Enable(name)` disable and enable it, and `ECSPlugins_List` lists every plugin in the plugin folders (9.3), loaded or not, each with its own folder and with where it comes from: the tool's own plugins, the user's or OpenECS's (9.3); a plugin whose manifest is not valid (9.2) is reported in the log and left out. Lua: `ecs.plugins.disable`, `ecs.plugins.enable` and `ecs.plugins.list`.
- The change happens when the current pass of the main loop ends, so no plugin's code is running, and a plugin may disable itself. Then the core emits `ecs.pluginsChanged`.
- A plugin that an enabled plugin depends on is not disabled: the core reports it, and names a plugin that depends on it. So the plugins that use a plugin are disabled before it, and no enabled plugin holds a function or an object of a disabled one.
- The core asks about the unsaved work in the plugin's panels (4.5); Cancel keeps it enabled. Then every popup closes, and:
  1. Each of its panels saves its state, and becomes a placeholder that keeps it (14.2) and says that its plugin is disabled. What its code asked for is forgotten, as for a panel that failed (14.2).
  2. Its Lua workers stop (3.4). Its background work that waits is dropped, its running work finishes, and the `done` function of each runs, with `dropped` for work that never ran; the `done` functions of its work that finished run then too, out of the core's queue (3.3). From now on `ECS_RunInBackground` refuses its work. The calls of offered functions that it made or that wait for its functions end with an error (10.12). Its file dialogs that wait for the user, and the colour that the user picks for it, give it nothing (7.7).
  3. The objects of its handle types are destroyed, and their handles become invalid (10.6).
  4. Its `SaveState` runs, and the core keeps the state. Then its `Destroy` runs (9.4).
  5. Everything it registered is removed, as for a plugin that failed (9.7). Its library is unloaded at the loop's next step, or before a plugin is enabled in the same pass, as for a reload (9.11), after the functions that its threads sent to the main thread ran (3.3). Its handle types and struct types stay without their methods, as other plugins' signatures and Lua's values name them.
  6. What only its Lua code held is freed now, not once Lua's garbage collector comes to it: a server of the plugin net lets its port go, so the plugin listens on the same port when it starts again. The core throws LuaJIT's compiled code away for it, as that keeps the functions it calls, and collects Lua's garbage. What the code of a plugin that failed to start held is freed the same way, when the pass ends.
- Enabling a plugin loads it as at start, after the plugins it depends on, which are enabled too. When it registers its handle types and struct types again, it gets them back; a struct type must have the same fields. It gets back the state it kept. Then the placeholders of its panel types are created again from their saved state. A plugin that cannot be enabled is reported, and stays disabled.
- A plugin that is not loaded, such as one the user installed (16), is enabled the same way.
- A plugin whose callback misused a function (14.2) is disabled the same way, without the question about unsaved work, as the user did not ask for it, and with the plugins that depend on it, first. Its panels keep their state in their placeholders, which show the misuse. Enabling it again brings them back.
- A session keeps the change (13.2): `disabled` lists the disabled plugins, and `enabled` the plugins the user enabled that the preset does not depend on. The next start loads the preset's plugins and `enabled`, and records the plugins of `disabled`, and the plugins that depend on them, without loading their code.

### 9.11 Reloading plugins

- `ECSPlugins_Reload(name)`, and in Lua `ecs.plugins.reload(name)`, reload a plugin when the current pass of the main loop ends. The core disables it and the plugins that depend on it as 9.10 says, without the question about unsaved work, as their panels keep their state in placeholders. Then it enables them again from their files, the plugin first. The function `ecs.panel.reloadPlugin` reloads the plugin of the focused panel's type, and the panel's menu offers it while `ecs.reloadPlugins` is on.
- The setting `ecs.reloadPlugins`, off by default, watches the files of every plugin that runs: every `ecs.reloadInterval` seconds, 1 by default, the core finds the newest change in each plugin's folder, without hidden files. A plugin reloads when its newest change differs from the one its code started with, and stayed the same since the last check, so a build that still writes its files is not loaded half done.
- A plugin that cannot be started again is reported, and its panels stay placeholders. The next change of its files, or `ECSPlugins_Reload`, starts it again, with the plugins that reloaded with it.
- A reload leaves nothing of the old code in memory but what LuaJIT never frees: the few FFI types of the plugin's handles and structs (10.6, 10.11), and those that its own code makes with `ffi`. There is room for thousands of reloads.
- While `ecs.reloadPlugins` is on, a native plugin loads from a copy of its library in its folder, named `.reload-N-` and the library's name, with N counting the copies. So its build can replace the library while it is loaded, which Windows does not allow. Unloading the plugin removes its copy, and loading a plugin removes the copies that a run left behind.

## 10. Services

A plugin offers functions to others by registering a **service**, each function with a **signature**. OpenECS checks the signature when the function is registered, and uses it to call the function from Lua or C alike.

Panels are views: data that several panels share, such as a document, a scene or the selection, lives in a plugin's service, so two panels can show one file, one canvas can appear in two workspaces, and an inspector can show what a 3D view selects. A plugin hears changes through events (8), and saves its own state into the session, which is restored before the panels, so they find their data (13.3).

### 10.1 Registration

- A plain C function can be registered without a hand-written wrapper.
- Each function also has a one-line description, so menus and key-binding editors can show it.
- Lines after the description say what the parameters and the result are, for the definition files (10.10): `@param name text` for a parameter that the signature names, and `@return text` for the result, or an output parameter's `@param`. Menus show the first line only. A line that names no parameter of the signature, or names one twice, is reported and skipped.
- In C, a function of any type is passed as `ECSFunction` and cast back to its real type by the caller.
- A function is registered by its local name (9.9): the plugin `audio` registers `play`, which others look up as `audio.play`.
- Plugins and keys use every function. What is outside the tool, such as a script, uses only those that their plugins offer (10.12).

```c
ECSService_RegisterFunction(plugin, "play", (ECSFunction)AudioPlay, "int(string path, float volume)",
                            "Play a sound file\n@param path The file\n@param volume From 0 to 1\n@return The sound's number");
```

```lua
local ecs = require("ecs")

ecs.service.register({
  play = { sig = "int(string path, float volume)", doc = "Play a sound file\n@param path The file\n@param volume From 0 to 1\n@return The sound's number",
           fn = function(path, volume) ... end },
})
```

### 10.2 Signature types

| Type                 | Meaning                                                                                                |
| -------------------- | ------------------------------------------------------------------------------------------------------ |
| `void`               | no value (return only)                                                                                 |
| `bool`               | true or false                                                                                          |
| `int`, `int64`       | whole numbers (11.7)                                                                                   |
| `float`, `double`    | decimal numbers                                                                                        |
| `color`              | a colour (5.2): an `ECSColor` in C, a text in Lua                                                      |
| `string`             | text ending in a zero byte                                                                             |
| `string<path>`       | a text that is a path, such as of a file; full when it comes from outside the tool (10.12)             |
| `buffer`             | a `SHUSlice`, passed by value                                                                          |
| `handle<name>`       | a typed handle (10.6)                                                                                  |
| `handle<name>?`      | a handle parameter that may be nil, `nullptr` in C (10.6)                                              |
| `struct<name>`       | a struct (10.11): a pointer to it in C, a table in Lua                                                 |
| `value`              | a generic value (10.3): a `const ECSValue *` in C                                                      |
| `value<Type>`        | a generic value whose Lua type is `Type`, such as `value<ui.Props>`; for definition files only (10.10) |
| `fn<signature>`      | a function to call back (10.4)                                                                         |
| `out <type>`         | an output parameter; in Lua, an extra return value                                                     |
| `keep fn<signature>` | a callback that the function keeps after it returns (10.4)                                             |

- A parameter may have a name after its type: `void(string path, float volume)`. Names only document, but for `error`, which says why something failed (10.8); they never change how signatures compare. Definition files use them (10.10).
- A value may name its Lua type: `value<ui.Element>(value<ui.ButtonProps> props)`. Like a name, the type only documents, so `value<ui.Props>` and `value` compare the same, and C still gets an `ECSValue`. The type is a LuaLS type, such as a class, `string[]` or `ui.Rect?`, without `<` or `>` in it; an alias names a type that needs them.
- A text may say that it is a path, `string<path>`, which only documents as well: it compares as `string`, and C and Lua get a text. What is outside the tool goes by it (10.12).
- An object that its provider owns and frees is a handle (10.6). Plain data with fixed fields, which anyone can make, copy and keep, is a struct (10.11).
- In C, an `out` parameter is a pointer to its type. An `out value` is a value that the caller gives and the function fills.
- There is no fixed limit on the number of parameters.

### 10.3 Values

A generic value (`ECSValue` in C) is nil, a boolean, an integer, a number, a string, a buffer, a handle, or a table (a list or named fields). Saved state, settings, plugin events and generic calls use values. From Lua, a whole number is an integer, and any other number a number (11.7).

- A plugin fills a value that the core gives it, with `ECSValue_SetInteger`, `ECSValue_SetTableField` and so on. To pass a value of its own, a plugin makes it with `ECSValue_Create` and destroys it with `ECSValue_Destroy`. `ECSValue_Copy` makes a value a deep copy of another, so a plugin passes on a value it was given, such as dropped data.
- Getters take a fallback, returned when the value has another type or is missing: `ECSValue_GetInteger(ECSValue_GetTableField(state, "document"), 0)`. So saved state from an older or edited file never needs extra checks.
- Each part of a value is allocated on its own with SDL's allocator. Values are small and short-lived, so they need no arena.
- A table is a list and named fields together. From Lua, integer keys from 1 up to the first missing one are the list, and text keys are the fields. Other keys are reported and skipped.
- A buffer is bytes that may hold zeros: `ECSValue_SetBuffer` copies them, and `ECSValue_GetBuffer` reads them, or a string's bytes. From Lua, a string with a zero byte, a `string.buffer` and a cdata array become a buffer, as a buffer argument's bytes do (10.7); to Lua, a buffer is a string.
- A handle names an object of a handle type (10.6) by its type and its object: `ECSValue_SetHandle(value, "ecs.panel", panel)` and `ECSValue_GetHandle(value, "ecs.panel")`. The value does not own the object. When the object is freed while the value waits in an emitted event, is dragged or waits to be dropped, the value gives no object: `nullptr` in C, nil in Lua. To Lua it is the object's handle, which owns the object unless C only lends it (10.6), and a handle from Lua stays one, so an event can name a panel by its handle. A value made from a Lua handle keeps that handle, so the object lives as long as the value.
- Files hold only data (13.4): a buffer is written as a string, and a handle is left out.
- Functions on a table's list have `List` in their names (`ECSValue_GetListCount`, `ECSValue_GetListItem`, `ECSValue_AddListItem`), and functions on its named fields have `Table` (`ECSValue_GetTableField`, `ECSValue_SetTableField`, and `ECSValue_GetTableFieldCount` with `ECSValue_GetTableFieldAt`, which go through every field).

### 10.4 Calls

- **Lua calls C:** the core makes one Lua function for each registered C function: a wrapper, Lua code written from the signature, that checks the arguments, calls the C function through LuaJIT's FFI and converts the results back. The JIT compiles the wrapper with the Lua code that calls it, so the call runs as a C call, without leaving compiled code. The wrapper also does what the core does around a call: it raises a misuse that the C function noted at the caller's line (1.4), turns `out string error` into `nil` and the message (10.8), and gives the call's time to the function's plugin (3.5). Values and structs are converted by the core's C code, which the wrapper calls through the C API. LuaJIT frees no type of its FFI, and has room for 65536 of them, so the core makes the C type of a function's parameters and result once, for every function that has the same.
- Lua cannot run inside a compiled call, so a C function that Lua calls through the FFI calls no Lua. These are called through the C API, as libffi calls: a function with a callback parameter; every function of a plugin whose C code may call Lua outside them, as it keeps callbacks (`keep fn`) or looked up a Lua function or such a plugin's function; and the core's own functions, which may run a plugin's Lua code, such as a panel's `create`. Such a call keeps its storage on the C stack, checks a handle by the type its signature points to, and gives a callback that is not kept the closure that the last call of its parameter left, so only its values allocate. A C function called through the FFI that calls a Lua function anyway, or a core function that runs Lua, such as opening a Lua panel, is a misuse: the Lua code does not run, and C gets zeros or a failure. A plugin's C code looks up the Lua functions it calls in its `Init`: Lua functions that Lua looked up before keep calling its functions through the FFI, and only later lookups get them through the C API.
- **C calls C:** the caller gets the raw function pointer and calls it at full speed.
- **C calls Lua:** the caller also gets a typed C function pointer: a libffi closure that converts the arguments, calls the Lua function in a protected call, and converts the result.
- **Lua calls Lua:** a plain Lua call, because all plugins share one Lua state. Only a function that keeps a callback is called through a few lines of Lua, which the core writes once from its signature, and which guard the callback (below).
- Callbacks (`fn<...>` parameters) work the same way in both directions. In C, a callback is a function pointer of its signature; in Lua, a function. `nil` in Lua is `nullptr` in C.
- A callback is valid only during the call that gives it. C must not keep it; a Lua function that keeps one gets an error when it calls it later.
- A `keep fn<signature>` callback stays valid after the call, so a service can call it later, such as when work in the background is done. The function that took it releases it when it no longer calls it: in C with `ECSService_ReleaseCallback(callback)`, which frees the closure of a Lua function; a Lua function just drops it. Callbacks that are never released are freed when the program exits, and those a failed plugin kept are freed with its registrations. A kept callback is called on the main thread only, as every callback is.
- A callback that a failed or disabled plugin's Lua code gave to another plugin to keep stays valid, but calling it runs nothing and gives zeros, nil in Lua, and an object that it would get as a handle is freed when nothing else holds it (10.6), as when the code ignores its handle.
  - The environment that a function's code runs in tells the core whose it is (9.6), and not who called: a handle's method is one function for every plugin, and a plugin may pass on a function that another gave it. A function that the core made has no such environment, so the core notes whose it is: that of the plugin that it was made for, or whose C code gave it.
  - A function that a plugin's C code gave another's Lua code may be passed on too, to a third plugin. It runs nothing once the plugin that gave it is disabled, nor once the one that it was given to is, whose signature it is called by.
  - The core lets the function go at once, so what only it held goes with its plugin (9.10), such as a connection that it watches. C keeps its closure, which is empty from then on. A Lua function keeps a guard in the callback's place: a function of the core's that calls the callback while the callback's plugin runs.
  - A callback that a C plugin gave to a Lua function runs nothing either, once that plugin fails or is disabled. A C function that keeps another C plugin's callback holds its raw pointer, which the core cannot guard: the plugin that gave it takes it back in its `Destroy`, with the function its provider has for that.
  - What keeps a function asks whether it is gone: `ECSService_IsGone(callback)`, in Lua `ecs.service.isGone(callback)`, is true once the function runs nothing any more. When the core emits `ecs.pluginsChanged` (9.10), a provider takes away what such a function was for, such as a menu's entry, and lets it go, so nobody gives their plugin's name with a function, as the owner chose on 2027-01-01. Not gone are a function that still runs, `nullptr`, a raw pointer that C keeps, which the core does not know, and a function that came another way than by a `keep fn` parameter, such as in a table.
- A callback is a parameter only, never `out` or a result, and its own signature has no callbacks.
- Strings, buffers and values that a Lua function gives to C stay valid until that function returns again.
- When a Lua function called from C raises an error or gives a value of the wrong type, the error is reported (14.2), a callback's in the name of the plugin that gave it, and C gets zeros.

### 10.5 Lookup

- A plugin asks for a function by name and states the signature it expects. The core compares it with the registered signature and refuses a mismatch, so a version mismatch shows up at lookup instead of crashing a call.
- A plugin may look up its own functions, and functions of plugins named in its manifest's dependencies. A provider fails only while it loads, before the plugins that depend on it, and those are skipped (14.2). So a plugin never uses a failed provider.
- C: `ECSService_GetFunction(plugin, &play, "audio.play", "int(string, float)")`. Lua: `ecs.service.get("audio.play", "int(string, float)")`, where the signature may be left out.
- Lua also gets every function of a plugin at once: `local audio = require("audio")` (9.6), with the same rule.
- C gets them at once from the plugin's definition header (10.10): `AudioFunctions audio; AudioFunctions_Get(plugin, &audio)`, then `audio.play(path, 1.0f)`.

### 10.6 Handles

- A handle stands for an object owned by its provider: a pointer plus a type name and a destructor, registered with `ECSHandle_RegisterType(plugin, "sound", Destroy)` by the plugin `audio`. In C, a `handle<audio.sound>` is the object's pointer, as `void *`. A function that takes or gives a handle is written with `void *`, the type its definition file names, as a call through a pointer of another function type is undefined.
- In Lua, a handle is cdata of LuaJIT's FFI: a struct of an FFI type that its handle type has alone, which holds the object's pointer. `ffi.metatype` gives the FFI type the handle type's metatable, with its methods, so a function's wrapper (10.4) checks a handle with `ffi.istype` and reads its object in compiled code. A handle of the wrong type is rejected with a clear error. When Lua no longer uses a handle, its garbage collector calls the destructor.
- The same object always has the same Lua handle. A provider that still uses an object after giving it to Lua counts references, and its destructor drops one.
- A C plugin that keeps an object and shows it to Lua, such as an image of the draw plugin that it draws again at each draw, lends it: `ECSValue_LendHandle(value, "draw.image", image)` makes a value as `ECSValue_SetHandle` does, but Lua's handle of it does not own the object. So the object stays when Lua lets the handle go, and the plugin frees it with its provider's function, such as `draw.freeImage`, which makes Lua's handle invalid. An object that Lua owns already stays Lua's, and one that C gives Lua after it lent it is Lua's from then on. A handle that C gives a function as an argument or a result is always given, not lent.
- A handle that waits for its finalizer is already gone from Lua, so pushing its object again makes a new handle. The destructor runs once, when the object's last handle is collected. It may use Lua, such as to release a kept Lua callback, also when the collector runs right after a C function that Lua calls through the FFI returns and before its wrapper goes on, as LuaJIT runs finalizers only outside compiled code.
- The core's own handle types are `ecs.panel`, Lua's panel handles (11.4), `ecs.popup`, a panel's popups (4.6), and `ecs.surface`, the surface a panel draws into. A surface handle is valid only during the `Draw` call that gives it, so a panel can pass its surface to a service that draws, such as the draw plugin's (20).
- The core's handles' methods and fields are C functions of the core that Lua calls through wrappers of the FFI, as it calls plugins' (10.4), such as a surface's `fill` and `width`. They run no Lua, so the JIT compiles them with their caller. No name finds them: they are not services, and keys do not run them. A panel's methods that take tables or callbacks, such as `openPopup`, are called through the C API.
- A Lua plugin provides a handle type too: `ecs.handle.registerType(name)`, `ecs.handle.new(name, value)` for a handle that stands for a Lua value, and `ecs.handle.value(handle, name)`, which gives the value back to the plugin that owns the type. All three take the type's local name (9.9). Users see such a handle like any other. The core keeps the value until the handle is collected.
- Handles that wait for their finalizer at exit are collected before the handle types are freed.
- A failed plugin's handles become invalid without their destructor. On exit, the objects of handles that Lua still holds are destroyed before plugins are destroyed, but for those that C only lent.
- A provider may free an object before its handles are collected, such as with a plugin's `free` function: `ECSHandle_Forget(object)` makes the object's handles invalid without calling the destructor, so using one raises an error. `ECSHandle_Free(plugin, type, object)` makes them invalid and calls the type's destructor, for a plugin's `free` function.
- A handle parameter refuses nil, so a forgotten handle is an error at the call. A parameter that may be nil says so with `?`, as `void(handle<history.history>? history)`: nil from Lua, or from a generic call such as a test's, gives C `nullptr`, and the definition file names its type `history.history?` (10.10). Only a parameter takes `?`: a result or an `out` handle is nil already when there is no object, so `?` there is a misuse.
- A handle has methods in Lua, so a plugin writes `connection:send(data)` for `net.send(connection, data)`. A provider names them: `ECSHandle_AddMethod(plugin, "connection", "send", "send")` makes its function `send` the method `send` of its type `connection`, and a Lua plugin calls `ecs.handle.addMethod`. The function must be the provider's, and its first parameter a handle of the type. A method is the function with the handle as its first argument, so it is checked and called as the function is (10.4). C calls the functions.
- The core cannot find methods by itself: a function's first parameter does not tell whether the function is about the handle, as `send` is, or only takes it, and the method's name often leaves out the type, as `size` does for `draw.imageSize`.

### 10.7 Buffers

- A buffer argument is valid only during the call. A function that needs it longer copies it.
- In Lua, a buffer argument to a C function is a string, a `string.buffer`, or a cdata array or struct, but not a handle: a handle's fields are read-only, and its bytes are no data. A string is copied, as Lua's strings never change. A `string.buffer` and a cdata give their own bytes, without a copy, and the function may write into them. Memory at a pointer goes as a `string.buffer` that `buffer:set(pointer, length)` makes. A Lua function gets the argument as its caller gave it.
- A returned buffer's lifetime is documented by its function. Lua callers always receive a copy.

### 10.8 Errors in services

- Services follow 1.4. A function that can fail has `out string error` as its last parameter; a signature that has it anywhere else is a misuse. It fills `error` with `nullptr` when it works, and gives nothing else when it fails: `nil`, `false`, zero or an empty buffer.
- Lua gets `nil` for each result of a call that failed, and the message last, whatever the results' types: `local image, error = image.load(path)`. A Lua function that fails returns `nil` for its results and the message last, and C gets zeros for them.
- A callback that tells the end of work follows the same rule: its last parameter is `string error`, as in `keep fn<void(int words, string error)> done`. It is `nullptr` when the work worked, which Lua gives as nil or leaves out. When the work failed, Lua gives nil for everything else, and C gets zeros; what C gives as zeros, Lua gets as nil.
- A C service fails with `ECS_Fail(plugin, retError, format, ...)`, and a Lua one with `return nil, ecs.fail(message)`. Both log the message as a warning, in the plugin's name, while the setting `ecs.logServiceErrors` is on, as it is by default. So a plugin never logs its own failures, and a tool that expects them turns the setting off. The message stays valid until the next `ECS_Fail` on the same thread, so a caller that keeps it copies it.
- A service checks its arguments with `ECS_Check(plugin, condition, format, ...)` in C and `ecs.check(condition, message)` in Lua (1.4). The core checks each argument's type by the signature before the call, so a service checks only what its values mean, such as an image's bytes against its size.
- `ECS_Check` gives `true` when the condition holds. When it does not, it reports the misuse, makes the callback that runs fail (14.2) and gives `false`, and the function returns at once, giving nothing. When Lua made the call, the core raises the error after the C function returns, so the Lua code stops at its line. `ecs.check` raises the error itself.

### 10.9 libffi

- Each function's libffi call description is prepared once, at registration. Its wrapper for the FFI (10.4) is made when a plugin first asks for the function.
- The core cannot check that a C function really matches its declared signature. A wrong declaration is a bug in the plugin and may crash the program.

### 10.10 Definition files

- `OpenECS --definitions FOLDER` writes the plugin interface, `OpenECS.h`, `shu.h` and `ecs.lua`, whose bytes the build puts into the executable so they always match it. Then it loads every plugin it finds, in a headless run (13.6), writes two definition files for each, and exits. With `--preset`, it loads that preset's plugins only.
- The build writes them into `build/<type>/include/`, after the standard plugins and before the examples, so an example's C plugin includes their headers, such as `ui.h`, with that folder alone, as any plugin's author does. A header may have the name of a system's, as `process.h` has on Windows and `regex.h` on Linux, so the builds give the folder with `-iquote`, only for names in quotes: `"process.h"` is the plugin's, and `<process.h>` the system's. An OpenECS built for another system cannot run to write them, so this system's OpenECS of the same type writes them with its own plugins, which have the same interface: build it first, and with the same flags. Without one, the build says so, and the examples' plugins in C do not compile. The build also writes a `.luarc.json` in OpenECS, `std/` and `examples/` that names that folder, so editors complete `require("ui")` there with no setup. A release's archive holds the same `include/`, so plugin authors get everything with it alone, and `--definitions` writes it again from any OpenECS, with the definitions of the plugins installed there.
- `NAME.lua` is a LuaLS meta file. Its functions have the descriptions, parameter names and types of their signatures, with what each parameter and result is (10.1), so an editor that has `FOLDER` in `workspace.library` completes and checks `require("NAME")`. Each namespace (9.9) and each handle type of the plugin is a class there, with its functions or methods; a handle type's class is a kind of `ecs.Handle`, so an annotation that names `ecs.Handle`, as a plugin's `types.lua` does for another plugin's handle, takes it, so an editor completes `parse.json.read` and `connection:send` too.
- `NAME.h` is a C header. Its structure is named after the plugin in PascalCase, such as `SketchCFunctions` for `sketch_c`, and has one typed function pointer for each function, with its description and what each parameter and the result are. `SketchCFunctions_Get(plugin, &functions)` looks them all up with their signatures.
- A parameter without a name is called `arg1`, `arg2` and so on. In C, an output parameter is `ret` and its name with a capital first letter, such as `i32 *retWidth` for `out int width`; in Lua it is a result and keeps its name.
- A plugin's folder may hold `types.lua`, a LuaLS meta file of annotations only, which the plugin never runs. `NAME.lua` ends with it, so the classes that `value<Type>` names are there, such as ui's `ui.ButtonProps` with its fields.
- A plugin's folder may also hold `header.h`, which `NAME.h` ends with. It gives C plugins what the functions alone do not, such as types, inline functions and macros that call the functions, like ui's `UI_COLUMN`. It may use the structure and the functions above it.
- A struct type (10.11) is a class in `NAME.lua`, with its fields, methods and operators, and a structure in `NAME.h`, named after its full name in PascalCase, such as `GeometryVec2` for `geometry.vec2`. Its fields are in their order, so it has the core's layout. A `struct<geometry.vec2>` parameter is `const GeometryVec2 *`, and an `out struct<geometry.vec2>` is `GeometryVec2 *`.
- Types: `int` and `int64` are `integer` in Lua and `i32` and `i64` in C, `float` and `double` are `number` and `f32` and `f64`, `color` is `ecs.Color` and `ECSColor`, `buffer` is `SHUSlice` and, in Lua, `string|string.buffer|ffi.cdata*` as a parameter and `string` as a result, and `value` is `any` and `const ECSValue *`, or the type that `value<Type>` names in Lua. What a callback that tells the end of work gets (10.8) may be nil in Lua, such as `integer?`. The core's handles are `ecs.Panel`, `ecs.Popup` and `ecs.Surface` in Lua and `ECSPanel`, `ECSPopup` and `ECSSurface *` in C; other handles are their type in Lua, such as `net.connection`, and `void *` in C.

### 10.11 Structs

- A struct is plain data with fixed fields, such as a vector or a rectangle. A function takes and gives it by value: a copy goes in and a copy comes out, so nobody owns it and it has no destructor.
- A provider registers a struct type with its fields, before the functions whose signatures name it: `ECSStruct_Register(plugin, "vec2", "float x, float y")` by the plugin `geometry`, which signatures name `struct<geometry.vec2>`. A Lua plugin calls `ecs.struct.register(name, fields)`. Struct types and handle types share their names, so a name is one or the other.
- A field is `bool`, `int`, `int64`, `float`, `double`, `color` or another struct, `struct<name>`. A field may be a list of a fixed length: `float m[16]`. A struct of one list without a name, `"float[16]"`, is that list itself in Lua, such as a matrix.
- In C, a struct is a structure with the fields in their order, laid out as C lays them out, with each field at its natural alignment. A `struct<name>` parameter is a pointer to it, valid only during the call, and an `out struct<name>` a pointer to the struct that the function fills. A struct is never a result, as C returns structures in registers that differ on each system; an `out` parameter gives it.
- In Lua, a struct is cdata of an FFI type that its struct type has alone, laid out as its C structure, so Lua reads and writes its fields as C does: `v.x = 3`. `ffi.metatype` gives it its type's methods and operators. A `bool` field is a boolean, an `int64` field one of LuaJIT's 64-bit integers, and a `color` field the colour's 32-bit number. A list struct is its list, from position 1: `m[13]` and `#m`. `pairs` gives a struct's fields in their order, or a list's positions and values.
- A function takes a struct as it is, by pointer, and gives a new one. It also takes any table with the fields, such as `geometry.length({ x = 3, y = 4 })`, and reads only those fields. A missing field, or one of another type, raises an error that names it.
- `ecs.struct.new(name, fields)` makes a struct from a table of its fields, or a copy of a struct of its type. A struct that Lua code gives as a table, such as a Lua provider's result or a saved state that was read back, stays a table until it goes through a function or `ecs.struct.new`.
- A struct has methods as a handle has (10.6): `ECSStruct_AddMethod(plugin, "vec2", "length", "length")`, or `ecs.struct.addMethod` in Lua, makes the function `length`, whose first parameter is a struct of the type, the method `length`. A method named after one of Lua's operators is that operator too: `add` is `a + b`, `sub` is `a - b`, `mul`, `div`, `mod`, `pow`, `unm`, `concat`, `eq`, `lt`, `le`, `len` and `tostring` likewise. C calls the functions. Without `eq`, a struct is equal only to itself, and `==` with a value that is not a struct of its type is false.
- Values (10.3), saved state and files hold a struct as the table of its fields.

### 10.12 Functions offered outside the tool

- A plugin offers a function outside the tool, so what is not one of the tool's plugins can call it, such as a script, or a program that talks to a server which a plugin runs. In C, `ECSService_OfferOutside(plugin, "addTask")` offers a registered function; in Lua, the field `outside = true` beside `sig` and `fn` does. Nothing outside can call a function that is not offered.
- An offered function takes and gives data that has a name, so any program can write it and read it: a parameter or an output without a name, a name that two of the parameters or two of the outputs have, a handle or a function is a misuse as the function is offered. The function's own result, which a signature does not name, is called `result`.
- A function whose work ends after it returned, such as one that reads a file in the background, takes one function: a last parameter `keep fn<void(...)> done`, before `out string error` if it has one. It calls `done` once, with everything that it gives: `void(string path, keep fn<void(int words, string error)> done)`. The `error` of `done` says why the work failed (10.8), and `out string error` why it did not start.
- `ECSService_ListOffered`, in Lua `ecs.service.listOffered()`, lists the offered functions by name, each with its description, and with the name, type and description of what it takes and gives, and a struct's fields. So whatever lets something outside use a tool can say what the tool offers, and knows no tool itself.
- `ECSService_CallOffered(plugin, name, arguments, Done, data)`, in Lua `ecs.service.callOffered(name, arguments, done)`, calls one. The plugin that calls needs no dependency on the function's plugin (10.5), as what is outside names the function. The arguments are a list in their order, or a table by their names. Each is checked against its type before the function runs, and a table becomes its struct (10.11). As in a call from Lua, a `bool` that is left out is false, and a `value` nil, unless it names a Lua type without `?`; every other argument must be there.
- A path from outside is written from where its writer is, as in a shell, and OpenECS never changes its own folder (16). So a parameter that is a path says so, `string<path>`: a relative path for it starts at the folder where OpenECS was started, and the function gets the full path, with `/` between its folders on every system. A call from another plugin gives the path as it is, and the function reads a relative one from the program's folder, as every function does (16).
- A script calls an offered function with `--call`, and `--services` lists them for a person (13.6).
- A call ends once: `done(result, error)` gets nil when the function gives nothing, the value itself when it gives one, and a table by their names when it gives more; or nil and why the call failed. It may come before the call returns. A call that has not ended when the function's plugin or the caller's is disabled, or when the program exits, ends with an error, so C frees in `Done` what the call holds.
- What comes from outside is nobody's mistake in the tool. A misuse during the call, such as a check of the function's own, makes the call fail with what the check says, and disables no plugin (14.2); so does an error that Lua code raises. A function that is offered still says with `ecs.fail` what a person or a program may get wrong, such as the number of a task that is gone, as its message is what they read.

## 11. Lua

### 11.1 Protected calls

Every call from the core into Lua is a protected call. A caught error becomes an error report (14), never a crash.

### 11.2 Data files

- Manifests, presets, sessions and settings files are read as data. They run without `ecs`, so they cannot call the core or plugins while they are read.
- They are loaded as text only (`load(text, name, "t", env)`). The environment holds Lua's basic functions and the `string`, `table`, `math` and `utf8` libraries; there is no `io`, `os` or `require`. So all of these files can use loops and conditions.

### 11.3 The `ecs` module

| Table                         | Contents                                             |
| ----------------------------- | ---------------------------------------------------- |
| `ecs.panel`                   | panel types and panel functions                      |
| `ecs.layout`                  | layout operations                                    |
| `ecs.workspace`               | workspaces                                           |
| `ecs.key`                     | key bindings                                         |
| `ecs.event`                   | declare, emit and subscribe                          |
| `ecs.handle`                  | handle types of Lua plugins (10.6)                   |
| `ecs.struct`                  | struct types (10.11)                                 |
| `ecs.timer`                   | timers                                               |
| `ecs.worker`                  | Lua scripts on threads of their own (3.4)            |
| `ecs.service`                 | register and look up functions                       |
| `ecs.setting`                 | declare, get, set, list and explain                  |
| `ecs.session`                 | saving, opening and listing sessions and presets     |
| `ecs.plugin`                  | the plugin's own name, version and folder            |
| `ecs.plugins`                 | list, enable, disable and reload plugins (9.10)      |
| `ecs.profile`                 | where the time went (3.5)                            |
| `ecs.app`                     | the tool's name, id, version and menus, and quitting |
| `ecs.clipboard`, `ecs.dialog` | clipboard and dialogs                                |
| `ecs.path`                    | full paths and the tool's data folder (16)           |
| `ecs.log`                     | `debug`, `info`, `warn` and `error`                  |
| `ecs.fail`, `ecs.check`       | a service's failure and a check of misuse (10.8)     |

- `ecs.plugin` holds the plugin's `name`, `version` and `folder`, and `register(desc)`, which describes the plugin's own life (9.4). The `folder` is the full path of the folder the plugin was loaded from, ending with a separator, so the plugin finds its own files, such as images. In C: `ECSPlugin_GetFolder(plugin)`.
- `ecs.app` holds the tool's `name`, `id` and `version`, which its preset gives (13.1), so a plugin that serves any tool can say which one it runs in, to the user by its name and to the system by its id. In C: `ECSApp_GetName()`, `ECSApp_GetID()` and `ECSApp_GetVersion()`.
- A plugin that reaches the system by a library of its own asks the core what only the core knows. `ecs.app.isTest()` tells whether a test runs the tool (17.5), or the definitions are written (10.10): the plugin then leaves the user's own things alone, such as their speakers. `ecs.app.isFocused()` tells whether one of the tool's windows has the keyboard's focus, so what the user does with a device that every program hears, such as a gamepad, is meant for the tool. In C: `ECSApp_IsTest()` and `ECSApp_IsFocused()`. For `isFresh` and `isHeadless`, see 13.6.

### 11.4 Panels in Lua

- A Lua panel type is a table (4.1). The core registers C callbacks that call its Lua functions in protected calls.
- Panels are handles. What a panel is, is a field: `panel.id`, `panel.type`, `panel.workspace`, `panel.title`, `panel.unsaved`, `panel.cursor` and `panel.place` (4.6), of which `title`, `unsaved` and `cursor` can be set: `panel.title = "main.lua"`. What a panel does, is a method: `panel:redraw()`, `panel:setTextInput(...)`, `panel:takeNextKey(take)`, `panel:setControls(rects)`, `panel:acceptDrops(types)`, `panel:startDrag(type, value)`, `panel:openPopup(desc)` and `panel:findTitleButton(function)`. Each has one form only. A handle of a destroyed panel raises an error when it is used.
- `draw(state, surface, seconds)` gets a surface handle (10.6) with `width`, `height` and `scale`, and the methods `fill(x, y, width, height, color)` (5.4), `setPixel(x, y, color)`, `getPixel(x, y)` and `setRow(y, bytes, x)`. Colours are texts (5.2), and `getPixel` gives `"#RRGGBBAA"`; `setRow` takes the row's pixels as a buffer (10.7), ARGB in native byte order. Pixels outside the surface are clipped. A surface is valid only during the call.
- `event(state, event)` gets a table: `type` (such as `"pointerDown"`), the booleans `shift`, `ctrl`, `alt`, `super` and `altGr` (7.3), and the fields of its type: `x` and `y` for pointer and wheel events, `button` and `clicks` (8) for pointer presses, `scrollX` and `scrollY` for the wheel, `key` (SDL's key name) for keys, `width` and `height` for `shown` and `resized`, `x`, `y`, `dataType` and `value` for `dragOver` and `drop` (7.9), and `text` for `text` (4.6).

### 11.5 Parity

- The documentation of each public function in `OpenECS.h` ends with a line that names its Lua counterparts in `include/ecs.lua`, such as `/// @lua panel.title`, or says `none:` and why.
- The functions of values (10.3) have no `@lua` line, because Lua passes its own values.
- `none:` stands for one of two things. Lua may do the same without a function: with a field, such as `ecs.app.name`, or with its garbage collector, which frees what C frees itself. Or the function is raw, a floor for plugins to build on, and is C's alone, as the owner decided; Lua then has what is built on it:

  | C's alone                                                    | In Lua                                                                              |
  | ------------------------------------------------------------ | ----------------------------------------------------------------------------------- |
  | The GPU itself, `ECSGpu_*` (5.5)                             | The standard plugin gpu: shapes, text, textures, and pipelines with shaders in GLSL |
  | A surface's memory, `pixels`, and `ECSSurface_OnDrawn` (5.4) | `surface:setRow`, `setPixel`, `getPixel` and `fill`, and the standard plugin draw   |
  | `ECS_RunInBackground`, `ECS_RunOnMainThread` (3.3)           | Workers, `ecs.worker` (3.4), and services that work in the background               |

  A Lua state runs on one thread, and nothing checks in Lua the bytes and the lifetimes that a raw draw or a pointer takes. A new function is C's alone only when it is of these kinds, and then the core or a standard plugin does the same work for Lua.
- A function of `ecs.lua` that C does not have says `Lua only:` and why in its documentation, or `Keys can run it.` when it is a core function that C runs by name (7.8).
- A change that renames or changes anything plugins use changes both files, and every reference to it in code, presets, examples, settings files and documents, in the same commit.

### 11.6 Keeping Lua values

Lua functions and values that C code keeps are stored in Lua's registry and referenced by a number. They are released when their owner goes away.

### 11.7 Numbers

- LuaJIT's numbers are doubles. A number is an integer when it is whole: `n % 1 == 0`. Doubles hold every whole number up to 2^53 exactly.
- So a setting of type `integer`, an `int` or `int64` parameter and a value's integer (10.3) take a whole number, and refuse one with a fraction. An `int` must fit in 32 bits.
- An `int64` parameter, or struct field, also takes an `int64_t` or `uint64_t` cdata of the FFI, such as `123LL`, for a whole number past 2^53. Results and values give numbers.
- The bit operators work on 32 bits and give signed results: `0xFF000000 | 0` is `-16777216`. Where a result must be positive, `% 2^32` makes it so. An FFI array of `uint32_t` keeps such a number as its 32 bits, so pixels and colours are built there (1.1).
- Files written by the core write a whole number without a fraction, and others in the shortest form that reads back exactly (13.4).
