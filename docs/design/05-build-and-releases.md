# OpenECS Design: Build, platforms, releases, standard plugins, and Glossary

Part of [OpenECS Design](../DESIGN.md). Principles and section map are in [DESIGN.md](../DESIGN.md); user guide is in [GUIDE.md](../GUIDE.md).

## 17. Build and dependencies

### 17.1 Dependencies

| Library                     | Status                                                                                                                                                                                                                               |
| --------------------------- | ------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------ |
| SDL3                        | core                                                                                                                                                                                                                                 |
| SDL3_ttf                    | core: text in the core's interface                                                                                                                                                                                                   |
| Clay                        | core: the core's own interface                                                                                                                                                                                                       |
| LuaJIT                      | core: Lua                                                                                                                                                                                                                            |
| lua-compat-5.3              | core: the C API's Lua 5.3 forms, and `utf8` (9.6)                                                                                                                                                                                    |
| libffi                      | core: calls by signature                                                                                                                                                                                                             |
| shu                         | core: basic types and results                                                                                                                                                                                                        |
| stb (`stb_ds.h`)            | core: dynamic arrays and hash maps                                                                                                                                                                                                   |
| JetBrains Mono              | core: the font of the interface, `resources/JetBrainsMono-Regular.ttf` from JetBrains' release 2.304, under the SIL Open Font License 1.1 in `resources/JetBrainsMono-LICENSE.txt`; draw's monospace font too (OpenECS-std DESIGN 2) |
| Roboto                      | core: `resources/Roboto-Regular.ttf`, a proportional font that `ecs.font` can name, under the Apache License 2.0 in `resources/Roboto-LICENSE.txt`                                                                                   |
| SDL3_image                  | not used; the core loads PNG files with `SDL_LoadPNG`                                                                                                                                                                                |
| SDL3_mixer, SDL3_net, cgltf | not core; plugins may compile them in (20.1)                                                                                                                                                                                         |

### 17.2 Linking

- Every dependency is linked statically into the executable: SDL3, SDL3_ttf with FreeType, HarfBuzz and PlutoSVG, LuaJIT, lua-compat-5.3, Clay, libffi and stb. So the program needs no library beside it but the system's.
- SDL is the core's: a plugin that uses SDL brings its own (std DESIGN 1.5). The core's has windows, events, the GPU, its renderer and dialogs, and is built without what the core does not use: sound, cameras, gamepads, sensors, the battery, trays and notifications.
- LuaJIT is built as its `src/Makefile` builds it, and writes what it generates into the build's folder: the build compiles its host tools `minilua` and `buildvm`, reads its architecture from its `lj_arch.h`, makes the virtual machine with DynASM and `buildvm`, and compiles `ljamalg.c` with `LUAJIT_ENABLE_LUA52COMPAT`. Debug builds add LuaJIT's checks of the C API and its assertions. Errors unwind with the system's unwinder, through the C frames between a protected call and the error. The modules of `jit/`, such as `jit.p`, go next to the executable.
- lua-compat-5.3's C functions and its `utf8` library are compiled into LuaJIT's library under their own prefix. The core reaches Lua through lua-compat-5.3's header, which gives it the C API of Lua 5.3, such as `lua_getfield` that gives the type.
- libffi is compiled without its configure script. Its configuration is a glue header for Linux on x86_64 and aarch64 and Windows on x86_64, `dependencies/other/libffi/fficonfig.h`, and the build makes `ffi.h` from libffi's template. An update of libffi compares it with what its configure script finds.
- The other glue in `dependencies/other/` is Clay's renderer for SDL, `clay/`, from Clay's own example, which an update of Clay compares with it, and `stb/`, which sets stb_ds to use SDL's allocator and assertions.
- The executable exports the functions marked `OPENECS_EXPORT` and nothing else. The core is compiled with hidden symbols by default, and with `OPENECS_CORE` defined, so `OPENECS_EXPORT` exports.
- The build writes what people use into `build/<type>/`: the program, its plugins, presets and resources in `bin/`, the plugin interface in `include/` (10.10), and on Windows OpenECS's import library in `lib/`. What only the build uses, such as the dependencies' headers and libraries, stays in `.shu/<type>/`.
- `-o`, `--output` names another folder in place of `build/`, such as `../out/`, which then holds `Debug/` and the other types' folders. The folder is named from OpenECS's folder, as shuild names every path, so a path from the root of the disk is refused. The cache in `.shu/` and `compile_commands.json` stay in OpenECS's folder.
- Native plugins are shared libraries, built against `include/` only. On Linux they do not link against the core; their calls to it are resolved when they are loaded. A DLL on Windows cannot call into the executable without its import library, so there the executable writes `lib/libOpenECS.a`, and plugins link it.
- No plugin sees OpenECS's dependencies: neither their headers nor their import libraries are in `include/` or `lib/`, and a plugin that uses a library brings it itself, compiled into it. The executable exports none of their functions either, so a plugin that calls one does not load.
- A plugin's own functions that the core calls, such as `ECSPlugin_Init`, are marked `OPENECS_PLUGIN`, which exports them from the plugin's library.
- A first-party plugin is built from every C file in its folder, so the build needs no settings for each plugin. Its Lua files and its folders, which hold its Lua modules (9.6), are copied.
- OpenECS-std and OpenECS-examples build their plugins this way, with their own builds (17.7).

### 17.3 Compiler

- Warnings: `-Wall -Wextra -Wpedantic -Wconversion -Wshadow`.
- Debug builds of the core and of plugins add the static analyzer (`-fanalyzer`) and the address, leak and undefined-behaviour sanitizers (`-fsanitize=address,undefined`). Dependencies get neither.
- The Sanitizers module sets the sanitizers' options and hides leaks inside the system libraries that the program loads: graphics drivers, display servers, input methods, audio systems, which a plugin's SDL loads, and D-Bus. In other builds its functions do nothing.
- Debug builds keep every library loaded until the program exits, but a disabled plugin's, so a leak inside one is matched by its name: the executable's `dlclose` does nothing, and comes before the system's. Graphics drivers are otherwise unloaded when SDL or Vulkan's loader is done with them, and their leaks would show an unknown module. A disabled plugin's library goes as in a Release build (9.10), so a test finds what still calls its code.
- Debug builds check for leaks at shutdown, after OpenECS has freed its memory and before `SDL_Quit`.
- Release builds set `SDL_ASSERT_LEVEL` to 0, so they have no assertions. Debug builds set it to 2.

### 17.4 Dependency versions

- Every dependency is a git submodule at a fixed commit: the latest commit of its development branch, or of a release tag when the branch lacks files that its release makes. LuaJIT's is its branch `v2.1`, from which it releases; its release number is the time of that commit. An update moves each submodule to its newest such commit, and passes the checks (19.3) like any change.
- SDL_ttf brings FreeType, HarfBuzz and PlutoSVG as its own submodules, at the commits SDL_ttf names.

### 17.5 Tests

- The examples are the tests (17.6). A test is a Lua file of an example whose name starts with `test`. Every build runs it with `OpenECS --test FILE`: a Debug build checks memory with the sanitizers, and a Release build runs at the speed users get.
- The file returns a table: `preset`, the preset to start from (a name, or a path relative to the test file; `launcher` if left out), `files`, paths relative to the test file that are opened as if the command line named them (13.6), `presets`, a folder relative to the test file that stands for the user's presets (16), `opened`, a table that stands for the presets that the user opened (13.7), of each one's name or path relative to the test file, with when it was opened, in seconds since 1970, `session`, a session relative to the test file that the test starts from in place of its preset, as `--session` does (13.6), and `run`, a function that gets the `test` table.
- The examples teach plugin authors and check that the core and the standard plugins work, with one set of files. A feature of the core or of a standard plugin is checked by the test of the example that shows it.
- Tests run from the build's copy of the examples, `bin/examples/`, so a test reads the build's copies of the plugin header, `ecs.lua` and the core's settings file.
- A test starts from its preset, or its session, alone. It loads only the plugins its preset names, not those that the settings files name for every tool (12.3). It reads none of the user's settings, plugins or sessions, and writes no session and no log file. It has a home of its own, an empty folder in `test-home/` of the program's folder, which the run removes at quit, so what a plugin under test writes there, such as what it keeps in the tool's data folder (16), stays out of the user's folders and out of the other tests', also of those that run at the same time, and nothing that an earlier test left is there. Where the program's folder cannot be written, the home is among the system's temporary files. `XDG_DATA_HOME` is `data/` in it, so what fs moves to the trash is there too; Windows has no such variable, so there a test's trash is the user's Recycle Bin. A test that crashes leaves its home. SDL's offscreen video driver and software renderer are the defaults, so a test needs no display. Its display has 3840 by 2160 pixels free, more than SDL's own, so a window opens at the size that the preset gives on every computer; the variable `SDL_DISPLAY_USABLE_BOUNDS` gives another. The variables `SDL_VIDEO_DRIVER` and `SDL_RENDER_DRIVER` choose others, for example to watch a test. A plugin that reaches the user's own things asks `ECSApp_IsTest` (11.3), so a test makes no sound and sees no real gamepad, only the virtual ones it plugs in (std DESIGN 1.5).
- `run` is a coroutine in the main loop. A function that sends input or waits pauses it. Each input event gets its own pass of the loop, and `run` goes on when the last one is handled, its events are delivered and the window is drawn. While a test runs, frames are not paced (3.1).
- The `test` table:

  | Function                                                             | Does                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                               |
  | -------------------------------------------------------------------- | -------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------- |
  | `key(combination)`                                                   | Presses and releases a key combination, such as `"Alt+W"` (7.3).                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                   |
  | `move(x, y)`                                                         | Moves the pointer. Positions are in layout units of the OS window that `window` chose. While the pointer is locked (4.6), the panel hears how far this place is from the last.                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                     |
  | `press(x, y, button, modifiers)`, `release(x, y, button, modifiers)` | Presses or releases a button: 1 left (the default), 2 middle, 3 right, 4 back, 5 forward. The `modifiers`, such as `"Shift"`, are held during it.                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                  |
  | `click(x, y, button, modifiers)`                                     | Presses and releases a button.                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                     |
  | `drag(x, y, toX, toY, modifiers)`                                    | Presses the left button, moves in steps and releases it.                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                           |
  | `wheel(x, y, amount, modifiers)`                                     | Turns the wheel; a positive amount is away from the user. The `modifiers` are held during it, as for a click.                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                          |
  | `text(text)`                                                         | Types text to the focused panel, or to the search of the core's open menus (6.8), as an input method gives it (4.6).                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                               |
  | `dropFiles(x, y, paths)`, `dropText(x, y, text)`                     | Drops files or text from another application at a position (7.9).                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                  |
  | `dropOver(x, y)`, `dropLeave()`                                      | Simulates hovering an external drag from another application over a position (`DragOver` with empty data), and ending the hover (`DragLeave`).                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                     |
  | `window(number)`                                                     | Chooses the OS window that later input goes to, and that `screenshot` saves: 1 for the main window, then the current workspace's pop-out windows in the order they were made. It is 1 at start. Gives the window's position on the screen, `x, y`.                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                 |
  | `close()`                                                            | Asks the chosen OS window to close, as its close button does.                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                      |
  | `call(name, ...)`                                                    | Runs a bound function (7.8), such as `"ecs.layout.maximize"`, as a key would. With values, or for a function that no key can run, such as one that gives a value, runs it with them, as a Lua plugin calls it (10.4), and gives its results, such as `test.call("tally.addTo", "clicks", 4)` and `test.call("tally.count")`.                                                                                                                                                                                                                                                                                                                                                                                                                       |
  | `keyEvent(combination, down, ms, repeat)`                            | Sends one press or release of a key without modifiers as SDL gives it, with its time in milliseconds and whether it is SDL's repeat, such as an input method's own repeat (4.6).                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                   |
  | `layout(keys)`                                                       | Changes the user's keyboard layout for the test (7.3): `keys` is a table of characters by the key that types each by itself, as a US keyboard labels it, such as `{ Y = "z", Z = "y", ["/"] = "-" }` of a German one. The other keys, and without a table every key, type what the system's layout has.                                                                                                                                                                                                                                                                                                                                                                                                                                            |
  | `wait(seconds)`                                                      | Lets the program run, for timers. Without seconds, it waits one pass of the loop. The test's clicks count a row of quick presses (8) on the test's own clock, which only `wait` moves on, so two clicks at one spot with less than 500 ms of `wait` between them make a double click on every computer, however slowly it runs.                                                                                                                                                                                                                                                                                                                                                                                                                    |
  | `waitUntil(done, seconds, message)`                                  | Lets the program run until `done()` gives a value other than nil and false, and gives that value. It calls `done` at once, then after each pass of the loop, which runs when something happens, such as input, a timer or finished background work (3.1), so the test goes on as soon as it can. What `call` gives is from before the pass that it lets run, so a `done` that uses it, or lets the program run in another way, is called again within 10 ms, also when nothing more happens. After `seconds`, 10 if left out, it fails the test, with `message` before why when it has one. It does not move the test's clock on.                                                                                                                  |
  | `session()`                                                          | The session that quitting would save now, as a Lua table (13.2).                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                   |
  | `rect(id)`                                                           | The rectangle of the shown panel with that id: `x`, `y`, `width` and `height`, and `window`, the number of its OS window.                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                          |
  | `panel(id)`                                                          | The panel with that id: its `title`, `type`, `unsaved` mark, `badge` and `badgeColor`, `"text"` or `"#RRGGBBAA"`, when it has one (4.2), `state`, its saved state as the session would save it, `test`, what its type's `TestState` gives (4.1), and `fault`, the error that stopped it, the misuse that disabled its plugin, or a missing type, with `buttons`, those of the card in its place (14.2) as they were drawn last: each one's `label`, `keys`, `enabled` and `rect`.                                                                                                                                                                                                                                                                                                                                                                                                   |
  | `panels()`                                                           | Every panel, by workspace, OS window and place in the layout tree: its `id`, `type` and `title`, and the numbers of its `workspace` and `window`.                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                  |
  | `setting(name)`                                                      | A setting's value in effect (12), such as a colour of the theme.                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                   |
  | `setSetting(name, value)`                                            | Changes a setting as the user's settings file does (12.2), and goes on once its owner has heard of it; nil takes the user's value away.                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                            |
  | `screenshot(path)`                                                   | Draws a frame and saves the chosen OS window's picture as a PNG file.                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                              |
  | `pixel(x, y)`                                                        | Draws a frame and gives the colour that the chosen OS window shows at a position in its layout units, as `"#RRGGBB"`, such as a GPU panel's (5.4), or an open popup's that covers it, also where the popup is a window of its own (4.6). The pixels that a test reads until it does anything else, another function or a wait, come from one frame, drawn and read once, so a test that looks at thousands of pixels takes no longer than one that looks at one.                                                                                                                                                                                                                                                                                   |
  | `popup(number)`                                                      | An open popup, the oldest first: its rectangle `x`, `y`, `width` and `height` in its OS window, and `window`, the number of that window (4.6).                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                     |
  | `tooltip()`                                                          | The tool's tooltip while it shows (4.7): its `text` and `keys`, either of which may be missing; nil when none shows. The tooltip is also one of the open popups that `popup` gives.                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                |
  | `titleBar()`                                                         | Draws a frame and gives what the chosen OS window's title bar shows (6.11), in order: each item's `kind` (`"name"`, `"menu"`, `"button"`, `"workspace"`, the workspaces' menu, or `"window"`, a window button: `"minimize"`, `"maximize"` or `"restore"`, and `"close"`), `label` and rectangle `rect`, and whether it is `on` and `enabled`; a button at the right has `side = "right"`, and one that looks like a field `look = "field"` and the `keys` it shows. Items cut for a narrow window are left out.                                                                                                                                                                                                                                    |
  | `hint()`                                                             | The preset's hint as the title bar shows it (6.11), with the keys of the functions that it names (7.3), or nil when the preset has none. It does not slide in a test.                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                              |
  | `icon()`                                                             | Gives the size of the icon that the core gave the chosen OS window, `width, height`, from the preset's `app.icon` (13.2), or nil when it gave none.                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                |
  | `menu()`                                                             | The entries of the open menu that takes the keys, or nil: each one's `label`, `keys` if it shows any, and whether it is `enabled` and `chosen`. The core's menus (6.8) come first; a popup menu gives the entries it set with `setItems` (4.6). A heading of the core's menus is not enabled, and an entry that opens a submenu has no keys. While a search is typed into the core's menus (6.8), the list's `search` is its text, and each entry from a submenu has its `place`, as the menu shows it; the search line is not an entry. The list's `rect` is the menu's rectangle `x`, `y`, `width` and `height` in its OS window, and `window` the number of that window, as `popup` gives them; a popup menu that is not shown yet has neither. |
  | `choose(label)`                                                      | Runs the entry with that label in the open menu that takes the keys, as the user does: Down moves the choice to it, and Return runs it. An entry that opens a submenu opens it, and the next `choose` chooses in the submenu. It fails the test when no menu is open, no entry has the label, or the entry is not enabled.                                                                                                                                                                                                                                                                                                                                                                                                                         |
  | `dialog()`                                                           | The message dialog that waits for an answer (7.7), or nil: its `title`, `message` and `buttons`, the number of the `selected` button, `rects`, each button's rectangle in its OS window, and `shown`, the message as the box shows it, each word wider than the box broken into lines. A test answers it with `key` or `click`.                                                                                                                                                                                                                                                                                                                                                                                                                    |
  | `fileDialog(paths)`                                                  | The oldest file dialog that waits for an answer (7.7), or nil: its `type`, `filters`, `location` and `many`, as `ecs.dialog.show` takes them. With a list of paths, it answers the dialog with them, as the user does, and goes on once the dialog's `Done` function has them; an empty list cancels it.                                                                                                                                                                                                                                                                                                                                                                                                                                           |
  | `errors()`                                                           | The errors that plugins reported (14.2) since the program started, each once and in order, as `"plugin: message"`.                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                 |
  | `misuses()`                                                          | Takes the misuses (1.4) since the last call, so the test does not fail on them, and gives what each check says. A test that checks a misuse reads it so.                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                           |
  | `match(actual, expected, message)`                                   | Checks that `actual` has the same number of list items as `expected`, and each item and field it names.                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                            |

- Before `run` goes on, each OS window gets the size the system gives it, as a tiling compositor does, and the layout follows it.
- A pointer event over a shown popup window goes to that popup, in its own positions, as the system gives it, unless it is a tooltip. While a button is held, the events go to the window that got the press.
- `match` leaves out fields that `expected` does not name, so a test checks only what it is about. A difference raises an error that names its path, such as `workspaces[1].windows[1].panels`.
- A Lua error fails the test and logs it with its stack trace. So does a misuse (1.4) by any plugin that `misuses` did not take, while the test goes on to its end. When `run` returns, the program quits without asking about unsaved work.
- While a message dialog waits (7.7), the test goes on, so it can read and answer the dialog. A dialog that the test's own step opens, as `call` can, cannot wait for the test, so it is answered with its last button, and so is one that waits when the test ends.
- While the user picks a colour (7.7), the test goes on too: a `click` in one of the tool's windows takes the colour there, and Escape cancels.
- The exit status is 0 when the test passes, and not 0 when it fails or cannot start.
- OpenECS's build runs the tests with `-t`, `--test`: it builds with the examples, in Debug unless `-b` names another type, then runs every test in `bin/examples/`, or only the tests of the examples named after it, such as `-t c12_sketch`. It runs as many tests at once as the computer has processors, or as `-j`, `--jobs` names, up to 64. The tests of one example run one after another, in order, since they share the example's folder; those of different examples share nothing, as each uses its own files and its own network port. Each test's output goes to its own log, `tests/<example>/<test>.log` in the build's folder, such as `tests/c3_ui/test_c.log`. It prints `pass` or `FAIL` for each test, and fails when one fails. A test fails when the program fails, when its output has a sanitizer's report, `Sanitizer` or `runtime error:`, or when it runs longer than `-l`, `--limit` allows, 300 seconds unless it names another number, 0 for no limit: then it is stopped with all that it started, its process group on Linux and macOS and its job on Windows, so a test that hangs does not hold the checks until their own time runs out. The output of a test that fails is printed with the path of its log. The tests are printed in order, each once it and those before it have ended.
- The checks (19.3) also run them on Wayland, in headless sways that tile the windows. There, popups and pop-out windows are windows of their own. Tests in one compositor would share its screen and its focus, so with the environment variable `TEST_DISPLAYS`, Wayland displays separated by spaces, each test that runs at once gets one of its own as its `WAYLAND_DISPLAY`: `test-wayland.sh` starts as many sways as tests run at once.

### 17.6 Examples

- The examples are in OpenECS-examples (17.7). An example is a folder that shows plugin authors one part of the plugin interface, or one standard plugin. Its name orders the examples from the first steps to the complex ones, so they are read in order: the examples of the plugin interface start with `c` and come first, `c1_hello`, `c2_native` and so on, then those of the standard plugins start with `s`, `s1_terminal` and so on.
- An example holds a preset, `preset.lua`, the folders of its plugins, and its tests, the files whose names start with `test`. The preset names the folder in `pluginsDir`, so the example needs nothing else but the standard plugins.
- Its comments explain how the core behaves: what a statement makes the core do, when it may be called, and a concept the first time it appears. They do not explain the example's own logic or repeat the functions' documentation.
- With the flag `--examples`, the examples' build copies the examples' folders of `examples/`, sources too, to `bin/examples/`, and builds each example's native plugins there. A native plugin includes `OpenECS.h` and the standard plugins' definition headers from the build's `include/` alone (10.10), as any plugin's author does.
- A change that breaks an example changes the example in the same piece of work, so every test passes.

### 17.7 Repositories

- OpenECS holds the core. Two more repositories hold what ships with it:

  | Repository         | Holds                                                                                                                      | Folder in OpenECS |
  | ------------------ | -------------------------------------------------------------------------------------------------------------------------- | ----------------- |
  | `OpenECS-std`      | The standard plugins, the first-party plugins `settings`, `launcher` and `panels`, the preset `launcher`, and their design | `std/`            |
  | `OpenECS-examples` | The examples (17.6)                                                                                                        | `examples/`       |

- Both are git submodules of OpenECS, so one build and one release hold all three (19.4). On OpenECS's `dev`, a submodule names one commit of its repository's `dev`; OpenECS moves it forward in a pull request. A branch of OpenECS may name the head of the repository's branch of the same name, which is merged into the repository's `dev` with a merge commit, so its head stays in `dev`.
- Each repository has a build of its own, `shuild.c`, which OpenECS's build runs. OpenECS's build compiles it with shu and shuild from OpenECS's `dependencies/` into `shuild.ignore` in the repository's folder, because shuild finds every path from the folder of the program it runs in. It runs it there with the build type and OpenECS's build folder as seen from that folder, and gives neither anything else: they build with the plugin interface alone (17.2).
- OpenECS's build builds the standard plugins unless it is given `--no-std`, and the examples when it is given `--examples`:

  | Flag of OpenECS's build | Runs                                                                                            |
  | ----------------------- | ----------------------------------------------------------------------------------------------- |
  | (none)                  | `std/shuild.c`: the standard plugins into `bin/plugins/`, and their presets into `bin/presets/` |
  | `-n`, `--no-std`        | not `std/shuild.c`, so the build holds the core alone                                           |
  | `-e`, `--examples`      | `examples/shuild.c`: the examples into `bin/examples/`                                          |
  | `-t`, `--test`          | a build with the examples, then the examples' tests, or the named examples' (17.5)              |

- A repository that is not checked out is skipped with a warning.
- Each repository has its own checks (19.3). They check out OpenECS's `dev` with its submodules, put the repository's own commit in its folder, build OpenECS with it and the examples, and run the examples' tests. On a pull request, they check out OpenECS's branch of the same name in place of `dev`, and the other repository's branch of the same name in its folder, when there is one, so a change that spans the repositories is checked with all of its branches. A change of documents alone skips the builds and tests, as OpenECS's does.
- Each repository follows OpenECS's conventions and rules for contributors; its `AGENTS.md` and `DESIGN.md` name what is its own.

## 18. Platform notes

The core provides the clipboard (text and other typed data), drag and drop with other applications, file and message dialogs, a colour picked from the screen (7.6, 7.7, 7.9), and adds a tool to the system's application launcher, with the file types it opens (13.9). Plugins provide a tray icon and desktop notifications.

- OpenECS supports X11 and Wayland, through SDL3.
- OpenECS runs on x86_64 and aarch64 processors (17.2).
- On Wayland, a panel dropped outside its window lands where the pointer enters another of the program's windows, and its drop place is not marked there (6.10). The position of a new window cannot be chosen.
- Some Wayland desktops draw no window frames; OpenECS draws its own (6.11).
- Popups are positioned relative to their parent window, which Wayland supports.
- On Linux, a colour is picked from the whole screen only where the desktop portal offers it, as GNOME's, KDE's and Hyprland's do; elsewhere, the user picks in the tool's windows (7.7). libdbus is loaded when the first colour is picked, and OpenECS runs without it.

## 19. Versions and releases

### 19.1 Versions

- OpenECS uses semantic versioning. Its version is `OPENECS_VERSION` in `OpenECS.h`, and `OpenECS --version` prints it (13.6).
- From 1.0.0, a major release breaks something that worked: the plugin interface, the `ecs` module, the names of the core's functions, settings and events, or the files that presets, sessions and settings are read from. A minor release only adds. A patch release only fixes.
- Before 1.0.0, a minor release may also break those things, and a patch release only fixes.
- Between releases, `OPENECS_VERSION` is the next release with `-dev`, such as `0.2.0-dev`. A release candidate ends with `-rc.1`, `-rc.2` and so on.
- Two numbers change on their own: `OPENECS_API_VERSION` when native plugins must be built again (9.5), and the `format` of presets and sessions (13.2) when an older OpenECS cannot read the new files.
- A release is a tag `vMAJOR.MINOR.PATCH`, such as `v0.1.0`, on `main`.

### 19.2 Branches

- `main` holds the releases. It changes only through a pull request from `dev`, or from a branch that fixes a release.
- `dev` is the default branch. Every change reaches it through a pull request from a branch that started from `dev`: `feature/<feature>`, `fix/<bug>`, `refactor/<area>` or `docs/<area>`.
- A fix for a release starts from its tag. It is merged into `main` and released as a patch, then merged into `dev` too.
- Pull requests are merged with a merge commit, never squashed or rebased, so `main` and `dev` share one history.
- The rulesets in `.github/rulesets/` hold these rules; they are imported in the repository's settings. `main` and `dev` cannot be deleted or force-pushed, and a pull request into them needs the checks (19.3) to pass and its conversations resolved. Repository admins may skip the checks through a pull request. Only repository admins create, move or delete release tags.

### 19.3 Checks

- `.github/workflows/checks.yml` runs on every push and pull request to `dev` and `main`:

  | Check             | Does                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                      |
  | ----------------- | ----------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------- |
  | `Changes`         | Tells the other checks whether a file other than a document changed. Documents are the `.md` files of the root, `.agents/` and `.github/`; an `.md` file elsewhere, such as an example's, may be read by code. It answers that code changed for a run by hand, and when git cannot tell.                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                  |
  | `Format`          | Checks that clang-format leaves the core's C files as they are (1.6).                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                     |
  | `Debug (Linux)`   | Builds and runs shuild's example `16_compiler_detection`, so shuild's compiler detection runs; it fails when shuild finds no compiler for the system. Then builds in Debug, which runs the static analyzer (17.3); an error or warning in OpenECS's own files fails it. Then runs the examples' tests (17.5) under the sanitizers, on SDL's offscreen driver and then on Wayland, in headless sways, one for each test at once, as tests in one share its screen and its focus; a failed test or a report fails it. Then adds a tool to the launcher with `--install` and removes it with `--uninstall` (13.9), and checks what each writes and removes. Then writes the definition files of the plugins of the example `c5_services` (10.10) and compiles each C header, and checks that every function of the standard plugins says what each parameter and its result are (10.1).      |
  | `Release (Linux)` | Builds in Release, so code that only Release builds compile or link fails before a release. It runs only for a release.                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                   |
  | `Windows`         | Runs shuild's compiler detection, as `Debug (Linux)` does. Then builds on Windows with LLVM-MinGW: in Debug, then runs the examples' tests, installs and uninstalls a tool, and writes the definition files, as `Debug (Linux)` does; then in Release, only for a release. It has no static analyzer or sanitizers, which MinGW lacks.                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                    |
  | `Lua (LuaLS)`     | Checks every Lua file with LuaLS, so code that misuses the `ecs` module, and mistakes in `ecs.lua`, fail it (9.6). It reads `.github/luarc.json`, as `check.sh` does, so both find the same problems.                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                     |

- The steps are scripts in `.github/scripts/`, for CI. Each builds or tests with shuild, so a contributor runs the same build and tests with `shuild.c`: `-b debug -e`, `-b release -e` and `-t`.
- A new push to a branch or a pull request cancels its older run of the checks.
- The checks for a release are those on a pull request into `main`, a push to `main`, or a run by hand. The others leave out the Release builds, so the checks of each change finish sooner. A skipped check counts as passed.
- A change of documents alone, on a push or a pull request, skips `Debug (Linux)`, `Release (Linux)` and `Windows`. `Format` and `Lua (LuaLS)` always run. When `Changes` fails, the others run.
- The built dependencies, and the C++ libraries that std builds with CMake, are kept between runs until a submodule of `dependencies/` or the build changes. OpenECS's own files are compiled every time, so the analyzer sees all of them.

### 19.4 Releases

- OpenECS, OpenECS-std and OpenECS-examples are released together, with the same version. Each has a `dev` branch, a `main` branch that holds its releases, and a tag `vVERSION` for each release on its `main`.
- `.github/workflows/release.yml` runs when a version tag is pushed. It fails when the tag does not match `OPENECS_VERSION`.
- For each platform, it makes a Release build and packs it into `openecs-VERSION-PLATFORM.tar.gz`: the program with its plugins, presets, examples and resources, `include/` with the plugin interface and the standard plugins' definition files (10.10), `LICENSE.md`, the repository's `README.md` and `GUIDE.md` as they are at the tag, and the licenses of the works it includes. README.md and GUIDE.md link to the other documents on GitHub, on `dev`, so the same files read well in the repository and in the archive. The Windows package is a zip file, which Windows opens itself. Its `lib/` holds OpenECS's import library, which a C plugin links on Windows (17.2).
- It packs the source with every submodule into `openecs-VERSION-source.tar.gz`, because GitHub's own source archives leave the submodules out. `SHA256SUMS` holds the checksums of the archives.
- It makes a draft release with these files. Its description is `.github/release-notes/vVERSION.md`. A version below 1.0.0, or one with a suffix, is marked as a pre-release.
- OpenECS-std and OpenECS-examples make a draft release of their own from their tag, with their source and its submodules, and their own description. For each platform, it also holds their part of OpenECS's Release build of the same version, `openecs-std-VERSION-PLATFORM` and `openecs-examples-VERSION-PLATFORM`: std's plugins, the preset `launcher` and the plugins' definition files, or the examples with their native plugins. Unpacked into an OpenECS folder of that version, their folders join OpenECS's. Their workflows check out OpenECS at the same tag, so OpenECS's tag is pushed first.
- Releases are made for Linux and Windows on x86_64. The workflow also lists the other platforms, commented out. Linux is the priority; each platform needs upkeep, so others are added only when they cost little. Linux on aarch64 waits for the first stable release, 1.0.0.
- Linux builds are made on Ubuntu 24.04, so they need glibc 2.38 or later. Windows builds are made on Windows Server 2025 with LLVM-MinGW's UCRT runtime, which Windows 10 and later have.
- The steps of a release:
  1. In OpenECS-std and OpenECS-examples, write each release's description, and merge `dev` into `main` with a pull request.
  2. On OpenECS's `dev`, move `std/` and `examples/` to those `main` commits, set `OPENECS_VERSION` to the release, and write its description.
  3. Merge OpenECS's `dev` into `main` with a pull request.
  4. Tag the three merge commits `vVERSION` and push the tags, OpenECS's first.
  5. Check the three draft releases, then publish them.
  6. On OpenECS's `dev`, set `OPENECS_VERSION` to the next version with `-dev`.

### 19.5 Release descriptions

- They use plain words and short sentences, for users and plugin authors.
- They say what is new, and what people can do with it.
- They say what breaks after the release: what plugins, presets, settings and sessions must change, and how.
- They name the Lua runtime or a library for plugins that changed (9.6), with its new version.
- They name the small fixes briefly.
- Each repository's description says what changed in that repository. OpenECS's names the others' releases and links to them, so each change is explained in one place.

## 20. Standard plugins

Some plugins are made and shipped together with OpenECS, as the product needs them. They are plugins like any other: they use only the plugin API, the core neither knows nor favours them, and a user can replace any of them with a plugin of the same name.

- Standard plugins, whose services other plugins build on: **draw** draws shapes, lines, triangles, images and text; **ui** gives user-interface elements with layout, such as buttons, sliders, lists and trees; **textgrid** grids of characters for terminals and logs; **image** and **audio** read image and sound files for draw and mixer; **mixer** plays sounds; **net** and **web** give sockets and HTTP that never block; **gltf** and **cglm** serve 3D scenes; **fs** reads, writes, moves, copies, removes and trashes files and folders, and watches them; and more, which OpenECS-std's DESIGN.md lists.
- Panels and windows built on ui: **files**, **viewer** and **console** for a tool's files and output; the **settings** window, the **keys** list, the **panels** list, the **launcher**, the **profiler** and **history**'s History panel.

### 20.1 Rules

- A standard plugin is a first-party plugin whose services other plugins build on. It is built and loaded like a third-party plugin: from its folder in OpenECS-std (17.7), against the plugin interface only (2.2), with a manifest and a version of its own.
- The core's code never refers to a standard plugin, and a user's plugin of the same name replaces it (9.3, 9.9). The core's settings file names the plugins that every tool loads (12.3), and they bind their own keys and menu entries.
- Plugins that use a standard plugin name it in their manifest's `depends`, and look up its functions with the signatures it documents (10.5).
- Each standard plugin has one job, and no two share one. A plugin that runs something, such as draw, which draws, or mixer, which plays sound, is an executor: it knows its primitives. A plugin that reads a file format is a loader: it turns the file into the objects of an executor, as image gives draw's images and audio gives mixer's sounds. A loader may also write those objects back to the format, as image writes draw's images. So a format is handled in one place, and what it gives works wherever the executor does.
- Standard plugins are generic building blocks. Views of one domain, such as a scene's hierarchy or an inspector, belong to the plugins of tools, which build them from the blocks.
- Platform-specific code stays inside the plugins that need it, behind their functions, so porting OpenECS to another system changes those plugins and not the plugins built on them.
- A standard plugin needs nothing but OpenECS: it links no library, and any library it uses is compiled into it (17.2). So copying its folder into a `plugins/` folder installs it.
- A plugin never uses another plugin's libraries (0.6). Two plugins that use one library, such as zlib, each compile their own copy into themselves, and its functions stay hidden inside each. A library that needs another, as libcurl needs zlib for compressed answers, gets it compiled into the same plugin.

### 20.2 OpenECS-std

The standard plugins are in OpenECS-std (17.7). Their design is in [OpenECS-std DESIGN.md](https://github.com/omerfuyar/OpenECS-std/blob/dev/docs/DESIGN.md).

---

## Glossary

**ABI (application binary interface).** The rules for how compiled code fits together: where each field of a structure sits in memory, how large each type is, how functions receive arguments. Code that disagrees about the ABI breaks, even though no compiler complained.

**Action.** A function that makes something happen, such as closing a panel.

**Allman style.** A brace style in which each brace is on its own line.

**AltGr.** A key that many keyboard layouts use to type extra characters, such as @ or {.

**API (application programming interface).** The functions and types that one piece of code offers to another.

**Assertion.** A check of a condition that must always hold. If it fails, the program logs where and stops.

**Binding plugin.** A plugin whose job is to offer a library to other plugins.

**Buffer.** A pointer to memory together with its length.

**Callback.** A function passed to other code so that it can be called later.

**Cdata (LuaJIT).** A value of LuaJIT's FFI that holds C data, such as a number, a pointer or a struct, managed by Lua's garbage collector. Handles are cdata.

**Clay.** A layout library. It computes the sizes and positions of rectangles.

**Closure (libffi).** A small piece of code that libffi generates at run time. It looks like an ordinary C function, but forwards each call to a handler, which here calls a Lua function.

**Compositor.** On Wayland, the program that draws all windows on screen and decides where they go and which one has focus.

**Continuous drawing.** A panel type's request to be drawn every frame while it is visible.

**Core.** OpenECS without plugins.

**Core prefix.** The one key combination reserved for the core. The key pressed after it chooses a core action.

**Coroutine (Lua).** A Lua function that can pause and later go on from where it paused.

**Dependency.** Something that a piece of software needs in order to work.

**Desktop entry.** A `.desktop` file that tells Linux desktops about a program: its name, icon, command and the file types it opens. Application launchers list the programs that have one.

**Destructor.** A function that releases an object when it is no longer needed.

**Docking.** Attaching a panel to a place in the layout, by splitting or grouping.

**Environment (Lua).** The table of global names that a piece of Lua code sees.

**Event.** A notification that something happened.

**Executable.** A program that can be run directly.

**Executor.** A plugin that runs something with its own primitives, such as drawing or playing sound, for other plugins.

**FFI (LuaJIT).** LuaJIT's library that declares C types, makes C data and calls C functions from Lua code, which the JIT compiles as C calls.

**First-party plugin.** A plugin made and shipped together with OpenECS.

**Focus.** The one panel that receives keyboard input.

**Frame.** One pass of drawing and presenting.

**Function pointer.** A value that holds the address of a function, so the function can be called through it.

**glibc.** The C standard library of most Linux systems. A program built against a newer glibc does not start on a system with an older one.

**GPU.** The graphics card.

**GPU device.** The core's object for the graphics card, which SDL makes. Textures and what else is on the GPU belong to it.

**Grip.** A small handle that the core shows on a panel without a tab row, used to move the panel or open its menu.

**Group.** One or more panels that share one place in the layout; one of them is shown at a time.

**Handle.** A token that stands for an object owned by someone else, so it can be passed around without exposing its inside.

**Headless run.** A run of a tool without windows and panels, such as for a script, started with `--headless` or `--call` (13.6).

**Hit testing.** Finding which element is under a point, such as the pointer.

**Input method.** Software that composes characters a keyboard cannot type directly, for languages such as Chinese or Japanese.

**JIT (just-in-time compiler).** LuaJIT's compiler, which turns the Lua code that runs often into machine code while the program runs. It follows the code's path, a trace, through calls; a call through the C API ends a trace, and a call through the FFI does not.

**Keybinding.** A link between a key combination and a function, written in a keys table (7.2).

**Launcher.** The tool that OpenECS shows when it starts without a preset. It lists the tools by their presets, and opens the one that the user chooses.

**Layout tree.** The splits, groups and panels inside one OS window.

**Layout unit.** The unit of positions and sizes in the layout and in a panel. One takes `ecs.scale` pixels in a panel, a popup, a split's fixed size and the sizes that the core's settings give, such as `ecs.tabRowHeight` (5.1, 6.3). An OS window's size in the settings and in a session is in these units too (12). It takes one pixel in the positions in an OS window, such as a panel's place.

**Least authority.** The rule that a plugin can do only what its job needs.

**libffi.** A library that calls a C function when only its signature is known at run time.

**Loader.** A plugin that reads a file format into the objects of an executor, and may write them back.

**Local name.** The part of a name after the plugin's name and a dot, such as `view` in `canvas.view`.

**Lua.** A small scripting language, used for plugins and for presets, sessions, settings and manifests.

**LuaJIT.** A Lua 5.1 that compiles Lua code to machine code while it runs, with extensions of its own, such as the FFI (9.6).

**LuaLS (Lua language server).** The program behind Lua support in editors such as VS Code. It reads annotations in comments, such as `---@param`, to give completion, documentation and warnings.

**Main thread.** The thread on which the program starts. OS windows, input and the Lua code of plugins run there.

**Manifest.** A small file next to a plugin that gives its name, version and dependencies.

**Merge commit.** A commit that joins two branches and keeps the commits of both.

**Metatable (Lua).** A table that defines how a Lua value behaves. For handles, it carries the type name.

**MIME type.** A name for a kind of file, such as `image/png`. Desktops use it to choose the programs that open a file.

**Misuse.** A call that breaks the rules of the function it calls, such as one with a wrong argument. It is a bug of the caller, not of the function.

**Modal editing.** Editing in which the same key does different things depending on the current mode.

**Native plugin.** A plugin made of compiled C code in a shared library.

**Offered function.** A function of a plugin that what is outside the tool may call, such as a script (10.12).

**Offscreen renderer.** A 2D renderer that draws into a texture instead of a window.

**Offscreen video driver.** An SDL video driver that draws OS windows into memory instead of onto a display.

**Opaque handle.** A pointer to a structure whose fields are hidden, so only the functions that own it can change it.

**OS window.** A window of the operating system, with its own title bar. It holds one layout tree.

**Panel.** A rectangular area of the layout whose contents come from a plugin.

**Panel type.** What a kind of panel shows and does. Many panels can share one type.

**Placeholder.** A stand-in panel that the core shows when a panel's type is missing or has failed. It keeps the panel's saved state.

**Plugin.** An add-on module that provides panel types, services, events or settings.

**Plugin API.** The functions and types through which plugins use the core.

**pop out.** Moving a panel into a new OS window.

**Popup.** A small, temporary window, such as a menu or a tooltip, that belongs to a panel.

**Premultiplied alpha.** A way of storing transparent pixels in which the colour is already multiplied by the opacity. Blending is faster and has no edge artifacts.

**Preset.** A hand-written file that describes a tool.

**Protected call (Lua).** A way to call Lua code so that an error is caught and returned, instead of jumping out through the caller.

**Pull request.** A request on GitHub to merge one branch into another, where the change is checked and discussed first.

**Register.** To tell OpenECS, by calling one of its functions, that something exists.

**Registry (Lua).** A table that Lua keeps for C code to store values it needs to keep alive.

**Root.** The top of a layout tree. There is one per OS window.

**Ruleset (GitHub).** A set of rules that GitHub enforces for branches or tags, such as requiring pull requests.

**Sanitizer.** A compiler option that adds checks for memory errors and undefined behaviour while the program runs.

**Scale.** How many screen pixels make one unit of the layout.

**SDL.** A library for OS windows, input, graphics and other system features.

**SDL3_ttf.** SDL's library for drawing text.

**Semantic versioning.** Version numbers of the form MAJOR.MINOR.PATCH, where a new major number means an incompatible change.

**Service.** A named set of functions that a plugin offers to other plugins and scripts.

**Session.** The saved state of OpenECS: plugins, workspaces, panels and their state.

**Setting.** A named, typed value that configures the core or a plugin.

**Shared library.** A compiled code file that a program can load while it runs (`.so` on Linux).

**shu.h.** A header of basic types (`i32`, `u32`, `usz`, `SHUSlice`, `SHUResult`) and macros, shared by the core and plugins.

**SHUResult.** shu's result code. `SHUResult_Ok` (zero) means success; every other value names an error.

**SHUSlice.** A pointer and a size that describe a piece of memory, passed together.

**SHUWUR.** A `shu.h` attribute macro that makes the compiler warn when a function's result is not used.

**Signature.** A short description of what a function takes and returns.

**Split.** A layout node that divides an area horizontally or vertically.

**Standard plugin.** A first-party plugin whose services other plugins build on, such as draw and ui.

**Static analyzer.** A compiler pass that follows the paths through the code and warns about errors it finds, such as a null pointer that is dereferenced, without running the program.

**Struct (structure).** A group of named fields stored together in memory.

**Submodule (git).** Another repository included at a fixed version inside a repository.

**Surface.** The picture a panel draws into.

**Symbol.** A name in a compiled file that other code can look up, such as an exported function.

**Tab row.** The row of tabs that a group with two or more panels shows.

**Tag (git).** A name for one commit, such as `v0.1.0`.

**Texture.** An image stored on the graphics card.

**Theme.** A named set of settings, such as the colours of a dark or a light interface.

**Timer.** A request to run a function after some time, once or repeatedly.

**Title bar.** The strip along the top of a window that shows its name and the buttons that minimize, maximize and close it.

**Topological order.** An order in which every item comes after the items it depends on.

**Unsaved work.** A panel's mark that it has changes that are not saved yet.

**Userdata (Lua).** A block of memory managed by Lua's garbage collector that holds data from C, such as a timer's or a worker's handle in Lua.

**Vsync.** Waiting for the display's refresh before showing a new frame, so drawing matches the screen's rate.

**Wayland.** A display system used on Linux.

**Worker (Lua).** A Lua script that runs on a thread of its own, in a Lua state of its own, and sends values to the plugin that started it (3.4).

**Workflow (GitHub Actions).** A file in `.github/workflows/` that tells GitHub which jobs to run, and when.

**Workspace.** A named arrangement of panels and OS windows that can be switched to instantly.

**X11.** The older display system used on Linux.

**XDG Base Directory specification.** The freedesktop.org rules for where Linux programs keep configuration (`~/.config`), data (`~/.local/share`) and state (`~/.local/state`). OpenECS keeps everything of the user's in its data folder (16).

**xdg-activation.** A Wayland protocol through which an application asks the compositor to focus one of its windows.
