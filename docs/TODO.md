# OpenECS TODO

What is not decided yet, and work that is waiting, for OpenECS and the repositories it ships: OpenECS-std, OpenECS-examples and OpenECS-template. When an item is settled, write the decision into the design of the repository it belongs to, and remove it from here.

## Next

What the owner wants worked on, in no fixed order. Each one is described further below.

- **Linux first.** Linux is the priority. Windows is supported; other platforms are not worked on for now, as each one needs upkeep (DESIGN 19.4).
- **Bugs** that the owner reports from testing.
- **ONLR's order of 2026-12-15:** The owner's feedback of 2026-12-14 (under [Tasks](#tasks)) goes first, in the five batches of ONLR's TODO.md, Next; each batch is a branch of the same name in every repository it touches. The first, `fix/feedback-bugs`, is done.
- **Registration over hardcoded lists**, which the owner asked for on 2026-12-05: the core gives the systems, without bloat, and plugins give the contents. A review of the core and the standard plugins for lists that one plugin keeps and others cannot add to; each change is planned with the owner. Done on 2026-12-05: ui's icons, grids of characters that any plugin registers with `ui.registerIcon` (std DESIGN 5).
- **Ordered work after the 2026-12-14 feedback** (grouped by non-overlapping areas so tasks can be picked up cleanly without conflicts; no backward-compatibility or 1.0 version boundary):
  1. **Core theme, workspace list and interface DAG** (`OpenECS` `src/interface/`, `src/app/Bindings.c`, `resources/settings.lua`): done: the `card` theme colour (DESIGN 12.4); and on 2026-12-16 `ECSWorkspace_List`, in Lua `ecs.workspace.list()`, gives each workspace's number and name (DESIGN 6.5), and `src/interface/` includes its modules in the order of DESIGN 2.1, which `check.sh` checks.
  2. **`std/plugins/ui`: modular Lua split + React-style custom UI components** — done on 2026-12-16: `init.lua` is split into the parts of `plugins/ui/parts/`; `ui.panel()`, `ui.redraw()`, `ui.panelType`'s `afterShow` and `beforeEvent`, and C's `AfterShow` and `BeforeEvent`; `ui.scope` and `UI_SCOPE`; `ui.state`, and in C `UI_STATE`, `UI_SAVED_STATE` and `Ui_State`, with unmount cleanup and `persist`, which `ui.saved` and `ui.restore` keep in a panel's saved state; sections whose body is a function; `disabled` passed down the tree at the show; `fills`; a property's `onDrop` and `onDragOver` across all of it; one prop schema in Lua; and direct dispatch for the clicks of a list's items and a section's heading (std DESIGN 5); tested in OpenECS-examples' `c16_components`; on 2026-12-25 the files panel and the console became panels of `ui.panelType` too. Left: `Panels alike` in `keys` (Review, std: other plugins).
  3. **`std/plugins/viewer`: extensible views** — done on 2026-12-16: `viewer.registerView(plugin, name, load, view, unload, caption)` registers a view from Lua or from C, and a view goes when its plugin stops; a C view describes its elements with ui's new `UI_DESCRIBE`, which `ui.build` makes elements; a kind's `view` names any view. By the owner's choice, the viewer keeps its own `image`, `sound` and `text` views, and so its dependencies on `image`, `audio`, `mixer` and `syntax`, as loaders only load (std DESIGN 5, 10, 30); tested in OpenECS-examples' `s22_viewer`.
  4. **`std/plugins/{fs,web,compress}` shipping robustness** — done on 2026-12-15: `fs.currentFolder`, `fs.isInside`, which takes case into account on Windows, and `fs.setExecutable`; `web`'s `timeout` limits the connection and a stall, not the whole request; `tar.pack` writes a pax header for a name that ustar cannot split, and `tar.unpack` reads pax and GNU long names (std DESIGN).
  5. **CI and test hardening** (`OpenECS`, `OpenECS-std`, `OpenECS-examples`): done on 2026-12-15 and 2026-12-16: the Windows caches are kept apart for Debug and Release, and Release's only for `main` and runs by hand; `shuild.c`'s `-l` stops a test after 300 seconds by default; every job has `timeout-minutes`; the `lua` jobs no longer clone OpenECS's submodules; `test.waitUntil(done, seconds, message)` goes on after each pass of the loop until `done` gives true (DESIGN 17.5), and the examples' tests wait with it in place of their own loops.

## Tasks

- **A tool's services from outside the tool, planned with the owner on 2026-12-19.** So people's scripts, CI and agents use a tool as a user does, through the same functions. A tool is not built around agents: nothing is for them alone. A tool runs without windows (DESIGN 13.6), and its plugins offer functions outside it (DESIGN 10.12). What is left:
  - **`--call SERVICE ARGS...`** calls one offered function in a headless run (DESIGN 13.6), once the tool is built, prints its result and exits, with a status that says whether it failed (DESIGN 10.8). How its arguments are written on the command line, such as JSON for a table, is still to decide.
  - **std's `mcp` plugin** serves the offered functions of the tool as an MCP server, the Model Context Protocol, over the standard input and output that the agent starts the tool with, each with its signature as its schema; and, as resources, files that the preset names, such as a tool's instructions. It knows no tool. Its test in OpenECS-examples calls a service of an example's plugin from C and from Lua alike.
- **Package managers, after the 1.0.0 releases of OpenECS and of ONLR,** as the owner asked on 2026-12-17; ONLR's TODO.md, Tasks, holds the plan. For distributions' own repositories, which build from source, OpenECS needs:
  - shuild's choice to build with the system's libraries, such as SDL3, LuaJIT and libffi, in place of the submodules of `dependencies/`;
  - an install in the system's standard places, the program in `/usr/bin`, its plugins and presets in `/usr/lib` or `/usr/share`, found there and not only next to the executable (DESIGN 16);
  - a package of its own, `openecs`, which its tools, such as ONLR, depend on.

- **The owner's feedback of 2026-12-14**, for the core and the standard plugins; its first batch done on 2026-12-15 (branch `fix/feedback-bugs`); ONLR's TODO.md holds the rest. For each, find the cause and every place that shares it, and fix them all, so every panel looks and acts alike:
  - Done on 2026-12-15:
    - The warning that the icon of `bin/presets/launcher.lua` is missing: a session read its preset's icon from the folder of the preset it was started with, the launcher's. It now reads it from its own preset's folder (DESIGN 13.4, `app.icon`); tested in OpenECS-examples' `c12_sketch`.
    - A dialog's long word or path: a dialog's title and message wrap, and a word longer than the box breaks between its characters (DESIGN 7.7); the test's `dialog()` gives the text as shown, tested in `c8_state`.
    - Add component's search by package, in ONLR: the menu search also lists entries whose submenus' labels hold the text, as a third group (DESIGN 6.8); tested in `c3_ui`.
  - Done on 2026-12-15 (`feature/panels-alike`):
    - Added `ecs.colorCard` (`"card"`) for raised sections/cards, accent-tinted `hover` and `buttonHover` across all 11 built-in themes, and preset-declared `themes` (OpenECS DESIGN 12.4, 13.2).
    - OpenECS-std `ui`: sections use `"card"`, selectable/clickable list rows and foldable headings show uniform hover and press feedback, `files` list items use `"hover"`, and `settings` and `profiler` render pure booleans as ticks (`ecs.titleBar` stays a switch).
  - Done on 2026-12-16 (`feature/files-and-back`):
    - Core external drag tracking (`SDL_EVENT_DROP_POSITION` -> `DragOver`/`DragLeave`), `MouseBack`/`MouseForward` keybindings, and `test.dropOver`/`test.dropLeave` plus mouse buttons 4–5 in `Test.c`.
    - OpenECS-std `files`: rectangle marquee selection, `Ctrl+Click` toggle, `Shift+Click` range, `Ctrl+A`, multi-file drag/delete/undo, external drop target highlights, and folder navigation Back/Forward (`MouseBack`/`MouseForward`, `Alt+Left`/`Alt+Right`, toolbar arrows).
  - Layouts wrap, as a row of tools does, down to one column; no fixed number of columns.
- **SDL's tray closes the D-Bus connection of notifications.** On Linux, SDL's D-Bus tray calls `SDL_DBus_Quit` when its last tray goes, which closes the connection that SDL's notifications share: their clicks stop coming after notify's last tray goes. At exit, `SDL_CleanupNotifications` then removes a filter from a new connection, which libdbus aborts on; the core makes that a warning for its quit (`ECSIApp_QuitSDL`), so the workaround can go once SDL is fixed. It is SDL's bug, still in its `main`, for the owner to report: SDL takes no contributions written by AI.
- **The Wayland tests one at a time.** The checks run the tests on Wayland one at a time (DESIGN 19.3): run at once in one headless sway, about a third of them fail, as their windows share its screen and its focus and sway tiles them to other sizes. That run takes about 3.5 minutes here, and 5 in the checks. A sway for each test that runs at once would let them run together, but each test then needs its own `WAYLAND_DISPLAY`, which shuild's `--test` does not give.
- **Releases for other platforms.** The release workflow has entries for Linux on aarch64 and macOS, commented out; they are not worked on for now, and aarch64 waits for 1.0.0 (DESIGN 19.4). macOS would need libffi's configuration for it, and its own linker flags.

The owner's ideas of 2026-12-01, not chosen or planned yet:

- **The pointer's shape across the tool.** The panel's shape is built on 2026-12-05 (DESIGN 4, `ECSPanel_SetCursor`, `panel.cursor`), and ui shows `resizeX` over a number and a slider. Left: a grab shape while data drags, in the core's own drags too.
- **Turning off the core's highlight of a drop target.** A panel that accepts dropped data is highlighted while data is dragged onto it (7.9); a tool that draws its own marks, such as ONLR's node view and node hierarchy, would turn the core's off, for a panel type or a drag.
- **Reaching another plugin's functions without a signature in C.** A C plugin calls another's functions through `ECSService_GetFunction` with a signature, as std's `Audio.c` does with "The functions of mixer that audio uses"; a header that the build generates for each plugin, as ui's `header.h` is by hand, could hide the lookup behind plain C functions.
- **Where plugins are looked for.** A way to name more plugin folders, such as a setting or a command-line option, besides the preset's `pluginsDir`, the user's folder and the tool's own (DESIGN 16); and a helper that builds a C plugin outside std's build, for a plugin of one's own.
- **Shuild links again when an object is newer.** A module links only when a file of it compiled in this run, or its linked libraries are newer than it (`dependencies/shuild/shuild.h`, `needsLink`); so after a build into another folder with `-o`, the folder built before keeps an old program and old plugins until a file changes (DESIGN 17.2). Shuild would link when one of the module's objects is newer than its output.
- **Tabs a shade apart from the background.** A tab row's tabs, which are not shown, would be a little lighter or darker than the room between panels, so they read as tabs (12.4's `tab` and `background`).

The owner's ideas of 2026-12-03, from ONLR, not chosen or planned yet:

- **The pointer's shape on a number's drag,** asked again: the item above, for a number field that drags, in ui.

What follows comes from an audit of the documents against what the code does, each checked at the lines it names. "Doc" is the side the item recommends changing when it says so.

- **files: the app for each kind of file.** The owner, on 2026-12-02: the user chooses which app opens each kind of file, in place of the system's default (OpenECS-std DESIGN 29).
- **The core's menus show below popup windows.** They are drawn inside the OS window with Clay (DESIGN 4.7), so a plugin's popup that is a window of its own covers a menu opened over it, such as a panel's menu opened while its palette is open. Draw the menus in popup windows of their own, as the tooltip is, when a tool needs a menu over a popup.
- **Data cannot be dropped on a popup.** A drag starts from a popup (DESIGN 7.9), but only panels accept drops, so a palette cannot take a file dragged onto it. Let a popup accept types, as a panel does, when a tool needs it.
- **A pop-out window with a locked group does not close.** DESIGN 6.10 keeps the window and tells the user to unlock the group first; `ECSIInput_CloseWindow` (`src/interface/Input.c:726`) closes every panel of the window. Open: how the core tells it, with a message dialog (7.7) or a notification.

## Standard plugins

The plugins of [OpenECS-std](https://github.com/omerfuyar/OpenECS-std); [its DESIGN.md](https://github.com/omerfuyar/OpenECS-std/blob/dev/docs/DESIGN.md) describes them.

- **fs.** Watching folders on macOS reads each folder again every half second. FSEvents would tell changes as they happen.
- **fs: a file's permissions,** such as whether it runs as a program, for a files panel.
- **fs: the macOS trash has not been run.** `fs.trash` reaches `NSFileManager` through the Objective-C runtime (std DESIGN 10); run it on a Mac, and add macOS to the checks.
- **The hot standard plugins in C.** Std's plugins should be as fast as they can be, so the ones that run in every frame of every tool are written in C, and the high-level panels that a user opens now and then stay in Lua: files, console, settings, keys, profiler, launcher, plugins, panels and viewer. ui comes first: every panel built with it lays out, measures text and paints through it on each frame it draws. Its Lua functions stay as they are for Lua plugins, called through the plugin interface as C plugins' are, so a feature still works from C and from Lua alike. Decide the elements' model first, such as what a label may hold, so the rewrite is done once. Measure a tool's frame with the profiler before and after. Measured on 2026-12-06, offscreen in Release, in a tool of about a dozen Lua plugins: a panel of a tree of eight rows shows in 0.5 to 1 ms in a frame, but in 0.18 ms when shown many times in a row, and the same with LuaJIT's compiler on or off, as ui's closures, made in each show, stop its traces (`NYI: bytecode FNEW` and `UCLO`, in `element`, `elements.tree` and `elements.section`); ui's Lua is about a quarter of such a tool's frame. The rest is the core's present and its copies of GPU panels, offscreen. Measured again on 2026-12-24, in the same way: a tree of 60 rows draws in 0.5 to 0.6 ms of a frame of 2.2 ms, and LuaJIT's profiler counts 75% of it in C code, 16% in compiled Lua and 3% in interpreted Lua, so ui's closures no longer cost what shows. Open: whether ui's C builds on Clay, which the core uses for its own interface but hides from plugins, so std would carry its own copy; and whether another plugin is hot enough to follow.

The owner's ideas of 2026-12-01, not chosen or planned yet:

- **launcher: clearing the folders that OpenECS keeps.** Opening them is done on 2026-12-05: the launcher's Folders section opens OpenECS's folder, the tool's, the user's presets and plugins, the log and the program's folder (std DESIGN 13). Left: a button that clears one, such as the tools' sessions, settings and data, after asking; with the item above on removing everything OpenECS stores.
- **ui: a row's overflow in a popup.** A row with `wrap` could put what does not fit its height into a » button at its end, which opens the hidden controls in a popup, for any tool's bar. For now, a bar's row wraps onto more lines.

## Examples

The examples of [OpenECS-examples](https://github.com/omerfuyar/OpenECS-examples); DESIGN 17.6 says what an example is. What they do not show yet is in Review.

## Template

[OpenECS-template](https://github.com/omerfuyar/OpenECS-template) follows OpenECS's `dev`. From the audit, at `dfb368b`. Its README.md and GUIDE.md change only after the owner reviews the change.

- **P1 · The template starts with no release.** `README.md:5` and `GUIDE.md:7` say to unpack a release, but "Use this template" copies the default branch, `dev`, whose plugins are written for API 10; OpenECS 0.9.0, the latest release, has API 9, and refuses plugins of another version (`src/runtime/Plugins.c:688`). So the first start of a new tool fails. `main` is no help: it is at API 2, of 2026-11-10. Make `main` the default branch, as `AGENTS.md:32` already says that it is what gets copied; a release of OpenECS moves it with the release's API, as a step of the release skill; and README names the release that it needs. Until then, say to build OpenECS's `dev`.
- **GUIDE teaches what 0.9.0 took away.** `GUIDE.md:114` "Alt+W, then S saves the session" and the folder `sessions/`, which are gone; `:146` puts the preset in `~/.config/OpenECS/presets/`, where OpenECS looks no more, so `OpenECS --preset mytool` does not find it; and `:45` and `:97` name a tool's part of the user's settings file. A tool has a folder of its own now, `~/.local/share/OpenECS/tools/<app id>/`, with its `settings.lua` and its one `session.lua`, and presets go in `~/.local/share/OpenECS/presets/` (DESIGN 13.4, 16).
- **GUIDE's links to the design are dead.** `GUIDE.md:92`, `:119`, `:140` and `:152` name `DESIGN.md` at the top of OpenECS and OpenECS-std; both are in `docs/` now.
- **GUIDE says only Debug builds run tests.** `GUIDE.md:139`; every build runs them, and Debug adds the sanitizers (DESIGN 17.5).
- **GUIDE names the wrong colour for a panel.** `GUIDE.md:87` names `background`; a panel's view is drawn on `panel` (DESIGN 12.4), as pulse_c fills.
- **GUIDE tells no misuse from a failure.** notes.add shows both, `ecs.check` and `ecs.fail` (DESIGN 1.4, 10.8); add a paragraph on them.
- **GUIDE names no `hint`, `menus` or `category`,** which the preset and the panel types have (DESIGN 4.1, 13.2). Add them.
- **Reloading plugins is not taught.** Nothing in the template names `ecs.reloadPlugins` or the prefix, then Ctrl+R (DESIGN 9.11), the loop of a plugin's author. Add a paragraph to GUIDE.
- **GUIDE's settings are behind.** `GUIDE.md:96` leaves out the types `path` and `folder`, and `:97` the layer of this tool's own values, `ecs.setting.setForTool`, and the run layer, `ecs.setting.setForRun` (DESIGN 12.1, 12.2). Add them, and after the types: "An `integer` or a `number` takes `min`, `max` and `step`: the setting takes no value outside the limits, and the settings window stops at them."
- **GUIDE's panel events are behind.** `GUIDE.md:73` lists pointer, key, text, focus and drop events, without the wheel, `Shown`, `Hidden` and `Resized` (DESIGN 8.1), and `:80` says `panel.unsaved` asks before closing, without the type's `save` that the answer calls (DESIGN 4.5). Add them.

## Shuild

[Shuild](https://github.com/omerfuyar/shuild) is the owner's; changes go to it as AGENTS.md says.

## Reaching users

What helps people find OpenECS and stay. Before announcing a release widely:

- **GIFs of what OpenECS can do** in README.md, which the owner records.
- **GitHub settings**, which the owner sets for each of OpenECS, OpenECS-std, OpenECS-examples and OpenECS-template:
  - a description, one line on what the repository holds;
  - topics, such as `sdl3`, `lua`, `editor`, `plugin-system`, `c23` and `tooling`;
  - a social preview image, such as a screenshot of a tool with its panels;
  - issues labelled "good first issue".

Then announce in this order, each post written for its community: SDL's forum and the Handmade Network; r/C_Programming, r/lua, r/gamedev, r/linux and r/opensource; Show HN and Lobsters; the Lua mailing list. After a release, a short devlog, and a monthly "how I built X with OpenECS" post.

What would grow it most:

- **Releases for macOS**, since most tool builders are not on Linux. Windows has one since 0.4.0 (see Tasks).
- **A flagship tool** that is useful without writing code, such as a log viewer, a glTF viewer or a terminal, built from the standard plugins.
  - **An editor for LÖVE games**, the owner's flagship: [ONLR](https://github.com/omerfuyar/ONLR), in its own repository, whose TODO.md holds its open questions. Its files panel, viewer, console and version control panel are standard plugins now.
- **A showcase** in README.md of plugins and tools others build.

## Review

Recommendations from reviews of the code (updated 2026-12-23 at `d72765c` / `std` `5a435d2` / `examples` `6e27515`), by area, the most important first. P1 is a bug, or a design flaw that gets harder to fix with each plugin; P2 is worth doing in its batch under [Next](#next); P3 when the code is touched. Each was checked at the lines it names. An item marked Design is a choice for the owner, who makes it when the item is built: it names the ways to settle it, so ask then, before writing code. An item says when a run proved it or measured it: times are of a Release build, run offscreen, unless they say Debug, whose sanitizers slow C and allocations. Paths under `std/` are OpenECS-std's. Items already under [Tasks](#tasks) for the 2026-12-14 feedback are not repeated here.

### Core: interface

- **P3 · Design · A tab row shows no sign of the tabs that do not fit.** With eight tabs in a panel of 500 units, one is cut and two are out of sight; the wheel and the menu's Tabs reach them, which nothing says. ui's tabs are cut the same way: a Git panel 280 units wide shows an H for History, and no Branches (seen). Either the row fades at the edge that hides tabs (recommended), or a button there lists them. Size: S.
- **P3 · Design · The title bar's hint is hard to read in the light themes.** The hint and a disabled entry are `textDim` on `background`, where it has a contrast of 3.2 in `light`, 3.5 in `paper` and 4.4 in `peony`; 4.5 is the least for small text. Either `background` is lighter in those themes, still below `tabRow` (recommended), or the hint is drawn as `text`. Size: S.

### Core: runtime

- **P3 · `Services.c` holds five parts in 6,300 lines.** `src/runtime/Services.c` has the signatures with the struct types, the calls between C and Lua, the wrappers over LuaJIT's FFI (from line 2762), the definition files (3749) and the functions offered outside the tool (4387), which share one file's state. The last two only read what the others keep, so each can be a module of its own after Services, as the interface's drawing is of several (DESIGN 2.1). Size: M.

### std: ui, with draw

- **P2 · Design · Folding a section starts its components again, in Lua alone.** `context.sweep` (`std/plugins/ui/parts/context.lua:117`) drops each `ui.state` that a show did not ask for. So a counter in a section whose body is a function goes back to its first value when the section is folded and opened, with `persist` too (tried), while one in a section with a list of children, or in C, whose macros describe a closed section's children, keeps it (std DESIGN 5). Either the states of a section's body stay while it is closed (recommended), or std DESIGN 5 says that folding ends its components, and C's end too. Size: S.
- **P2 · Design · Tooltips and search fields name keys by hand.** An element's `keys` is a fixed text. `std/plugins/ui/parts/elements.lua:1036` and `:1047` write "Ctrl+F" in every search field, and `std/plugins/files/init.lua:1123` and `:1126` "Alt+Left / MouseBack", though the preset or the user may move each key (`std/plugins/ui/init.lua:664`). A preset's `hint` in the title bar names keys by hand too, also as a US keyboard labels them (DESIGN 7.3). Either an element names the function it runs, and ui shows the key in effect as the core's menus do, from C and from Lua (recommended), or `keys` may be a function. Size: M.
- **P2 · Design · Notes and titles keep their size when `ecs.fontSize` changes.** `std/plugins/ui/parts/base.lua:96-98` gives a title 18 and a note 12, and the files panel's names 12 (`std/plugins/files/init.lua:1061`), whatever the font size: at 20, a title is smaller than the text under it, and a user who raises the size to read the small text gains nothing there; at 6, a note is twice as large as its setting's name (seen). Either a look says how large its text is beside the tool's, such as `textScale = 0.9`, which notes, titles, the files' names and the console's counts take, in C and in Lua, and `size` stays in layout units (recommended); or every `size` is meant for the default font size, 13, and grows with the setting. Size: S.
- **P2 · Design · `ui.scroll` ignores horizontal wheel (`scrollX`).** `std/plugins/ui/parts/show.lua:76-94` (while core `src/interface/Input.c:137-141` turns `Shift+wheel` into `scrollX` and `ui.board` pans sideways): `ui.scroll` stays vertical-only, so wide tables, lists or narrow panels cannot scroll horizontally without a custom canvas. Add opt-in `horizontal = true` with clamped `scrollX` and a bottom scrollbar (recommended), or keep `ui.scroll` vertical-only and state that explicitly in `std DESIGN 5`. Size: M.
- **P3 · A C panel's elements are copied three or four times on each draw.** `std/plugins/ui/header.h:397` The value tree is made and freed each draw, converted to Lua tables, copied again by `build` (`init.lua`), and once more by `element`. Measured with c3_ui's panels, a hover each draw: the C panel's draw takes 493.4 µs and the Lua twin's 400.8 µs, and `build` 77 µs of the difference, or 28 µs when it runs in a loop. Keeping the callbacks by panel and id, and giving `element` the description's props as they are where nothing changes them, took it to 493.6 µs: no gain, within the runs' spread of 43 µs, so it was not done. A Lua panel may keep its description and show it again, as s19_markdown does, so `build` cannot change the given props in place. Size: M.
- **P3 · Italic text is spaced unevenly on the GPU.** SDL3_ttf's text engines place a slanted glyph by the ink of the upright one (`dependencies/SDL_ttf/src/SDL_ttf.c:1462`, the same in its newest source), so a gap opens in "Af fine" and "quot ed" in `gpu.text`, which ui's panels use there. draw's texts, which have no engine, are even (seen side by side). Report it to SDL_ttf, or place the glyphs of an italic text by the upright text's. Size: S.
- **P3 · A long table is built whole on each show.** `std/plugins/ui/parts/elements.lua` `elements.table`: a list and a tree build only the items in view (std DESIGN 5), but a table builds every row: it is a list inside, so it could take `count` and `first` the same way, with `ui.range`. Profiler's table is short; do it when a tool shows a long one. Size: S.

### std: other plugins

- **P2 · Design · Nothing is undone in a tool that names no default history.** With files and history in a preset and no tool plugin that calls `history.useDefault`, Ctrl+Z after a rename or a delete does nothing, and the History panel stays empty (tried; std DESIGN 29, 34). Either history opens a default history itself, which `useDefault` replaces (recommended), or files opens one of its own. Size: S.
- **P2 · Design · A tool opened by its preset's path is not in the launcher.** The launcher lists the presets of the user's folder and the first-party ones (`src/app/Session.c`, `ECSSession_ListPresets`), so a tool started with `--preset FILE`, or with Open a preset… in the launcher, is not there at the next start, though it has a last session in its folder. Either the launcher lists every tool that has a session, whose file names its preset, with the preset's folder as its note (recommended), or the launcher offers to copy the preset into the user's folder, or it stays as it is, and GUIDE 2 says where a preset goes. Size: S.
- **P2 · `keys` still diverges from "Panels alike".** The rest was done on 2026-12-16 (`refactor/ui-consistency`): `git` passes `--` before a branch and a URL, a notice hides a URL's `user:pass@`, and a conflict's buttons wrap; `files` shows `resizeX` over its divider and starts a tile's drag at `ecs.dragThreshold`; `viewer` measures its header; `profiler`'s bar wraps; `keys`' reset is ui's icon; and `settings` uses `ui.number` for integer and number settings. Left: `keys`' rows are a column and a row of their own rather than `ui.property`, a change of their look to ask the owner about. Size: S.
- **P2 · Design · Windows `PATHEXT` resolution lives in `console` instead of `process`, and `console` drops `process.launch`'s error.** `std/plugins/console/init.lua:86-126`, `:164-173`: `console` keeps its own 40-line `PATH`/`PATHEXT` resolver so `code` finds `code.cmd` on Windows, leaving other callers of `process.launch`/`start`/`run` (`std/plugins/process/Process.c:350-378`) to fail on `.cmd`/`.bat` shims; line 164 also discards `process.launch`'s error string. Move Windows `PATHEXT` resolution into `process` and log the error in `console` (recommended), or keep `process` a thin SDL wrapper, document the caveat in `std DESIGN 20`, and log the error in `console`. Size: S.
- **P3 · Design · Words and places in the Git panel.** Push is under the tab Incoming; the same act is ticked and checked; and Remove in All settings asks nothing, and an emptied field removes its key, while removing a remote or a submodule asks. Either Fetch, Pull and Push stand by the branch above every tab, and Incoming keeps the list alone (recommended), or the tab is called Sync; one word for each act; and one rule for what asks. Size: S.
- **P3 · Design · The files panel's names.** Rename and New open a field at the panel's top, which moves the tiles down and chooses nothing in the name; a long name breaks inside a word, "manifest.l" and "ua"; and Back and Forward stand after the search. Either the field is in the tile's place with the name chosen up to its ending (recommended), or it stays at the top and chooses the name; names break at a dot, a dash or an underscore first; and the arrows come first, as in a file manager (std DESIGN 29). Size: M.
- **P3 · Design · A grid of tiles is the files panel's own work.** ui's lists put each item below the last, so `std/plugins/files/init.lua` handles the presses, the chosen tiles, the arrows and the drags of its grid itself, in about 150 lines; Tab stops at each of its tiles, and the arrows work only after a press. Either a list takes `columns`, for items beside each other with a list's presses and keys, from C and from Lua, so any tool can show such a grid (recommended), or the grid stays the panel's own. Size: L.
- **P3 · Design · Clear in History asks nothing.** `std/plugins/history/init.lua:400` forgets every change of a document at one click, beside the console's Clear, which only empties a list. Either it asks (recommended), or it can itself be undone until the next change. Size: S.
- **P3 · Design · Settings names a setting by its full name.** `ecs.gripZone` and `ecs.windowWidth` are names for a file, and what one does is in the dim line below. Either a setting's declaration may give a title, which the window shows with the name in the tooltip (recommended), or the window writes the name in words, "Grip zone". Size: M.
- **P3 · Design · A path that is no font is told only in the log.** `ecs.font` and `draw.monoFont` take any path; when it is no font, the default takes its place with a warning, and the Settings window shows the path as if it were used. Either a setting's declaration may give a check, `check` in Lua and `Check` in C, that says why it refuses a value, so the field says why and the setting stays as it was, as with a number outside its limits (recommended), or it stays as it is. Size: S.
- **P3 · `process` has no parent-death cleanup for child processes.** `std/plugins/process/Process.c:131-162` Support optional parent-death cleanup (`PR_SET_PDEATHSIG` / Windows Job Objects) so tool runners do not orphan on crash. Size: M.

### Tools and CI

- **P2 · Duplicate `stb` submodule and undocumented vendored config headers in `dependencies/other/`.** Reuse core's `stb`/`stbSDL3.h` in `std/`, add upgrade READMEs to `dependencies/other/` and `std/dependencies/other/`, and check submodule hygiene in CI. Size: M.
