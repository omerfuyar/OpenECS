# OpenECS TODO

What is not decided yet, and work that is waiting, for OpenECS and the repositories it ships: OpenECS-std, OpenECS-examples and OpenECS-template. When an item is settled, write the decision into the design of the repository it belongs to, and remove it from here.

## Next

What the owner wants worked on, in no fixed order. Each one is described further below.

- **Linux first.** Linux is the priority. Windows is supported; other platforms are not worked on for now, as each one needs upkeep (DESIGN 19.4).
- **Bugs** that the owner reports from testing.
- **Registration over hardcoded lists**, which the owner asked for on 2026-12-05: the core gives the systems, without bloat, and plugins give the contents. A review of the core and the standard plugins for lists that one plugin keeps and others cannot add to; each change is planned with the owner. Done on 2026-12-05: ui's icons, grids of characters that any plugin registers with `ui.registerIcon` (std DESIGN 5).

## Tasks

- **Package managers, after the 1.0.0 releases of OpenECS and of ONLR,** as the owner asked on 2026-12-17; ONLR's TODO.md, Tasks, holds the plan. For distributions' own repositories, which build from source, OpenECS needs:
  - shuild's choice to build with the system's libraries, such as SDL3, LuaJIT and libffi, in place of the submodules of `dependencies/`;
  - an install in the system's standard places, the program in `/usr/bin`, its plugins and presets in `/usr/lib` or `/usr/share`, found there and not only next to the executable (DESIGN 16);
  - a package of its own, `openecs`, which its tools, such as ONLR, depend on.

- **The owner's feedback of 2026-12-14**: what is left of it is in ONLR's TODO.md. For each, find the cause and every place that shares it, and fix them all, so every panel looks and acts alike. Layouts wrap, as a row of tools does, down to one column, with no fixed number of columns.
- **SDL's tray closes the D-Bus connection of notifications.** On Linux, SDL's D-Bus tray calls `SDL_DBus_Quit` when its last tray goes, which closes the connection that SDL's notifications share: their clicks stop coming after notify's last tray goes. At exit, `SDL_CleanupNotifications` then removes a filter from a new connection, which libdbus aborts on; the core makes that a warning for its quit (`ECSIApp_QuitSDL`), so the workaround can go once SDL is fixed. It is SDL's bug, still in its `main`, for the owner to report: SDL takes no contributions written by AI.
- **The Wayland tests one at a time.** The checks run the tests on Wayland one at a time (DESIGN 19.3): run at once in one headless sway, about a third of them fail, as their windows share its screen and its focus and sway tiles them to other sizes. That run takes about 3.5 minutes here, and 5 in the checks. A sway for each test that runs at once would let them run together, but each test then needs its own `WAYLAND_DISPLAY`, which shuild's `--test` does not give.
- **Releases for other platforms.** The release workflow has entries for Linux on aarch64 and macOS, commented out; they are not worked on for now, and aarch64 waits for 1.0.0 (DESIGN 19.4). macOS would need libffi's configuration for it, and its own linker flags.

The owner's ideas of 2026-12-01, not chosen or planned yet:

- **The pointer's shape across the tool.** The panel's shape is built on 2026-12-05 (DESIGN 4, `ECSPanel_SetCursor`, `panel.cursor`), and ui shows `resizeX` over a number and a slider. Left: a grab shape while data drags, in the core's own drags too.
- **Reaching another plugin's functions without a signature in C.** A C plugin calls another's functions through `ECSService_GetFunction` with a signature, as std's `Audio.c` does with "The functions of mixer that audio uses"; a header that the build generates for each plugin, as ui's `header.h` is by hand, could hide the lookup behind plain C functions.
- **Where plugins are looked for.** A way to name more plugin folders, such as a setting or a command-line option, besides the preset's `pluginsDir`, the user's folder and the tool's own (DESIGN 16); and a helper that builds a C plugin outside std's build, for a plugin of one's own.

What follows comes from an audit of the documents against what the code does, each checked at the lines it names. "Doc" is the side the item recommends changing when it says so.

- **OpenECS exposes none of its dependencies.** The owner, on 2026-12-25: plugins are clearly encapsulated and bring their own dependencies, and OpenECS never exposes its own; SDL is the exception, and is to go too. Decided with the owner on 2026-12-26, in four steps, each of which leaves `dev` working:
  1. **Done: the plugins that used SDL only for memory, texts and maths** use C's library: audio, cglm, gltf, hash, markdown, parse, regex, sqlite, syntax, textgrid and video (std DESIGN 1.3). A key event no longer holds SDL's key code, which no plugin read, but the key's name alone.
  2. **A plugin that reaches the system has an SDL of its own,** compiled into it and hidden there, with only the parts it uses: fs, process, compress, net, web, image, mixer, gamepad and notify. std gets SDL as a submodule of its own, so neither repository's update of SDL touches the other. Tried on 2026-12-26 with fs, process, image, mixer, gamepad, notify, and draw with an SDL_ttf of its own: every test of the examples gave what it gives with the shared SDL. Such an SDL compiles in 2 seconds, and in Release fs grows from 92 to 136 KB, process from 57 to 103, mixer from 56 to 350, gamepad from 31 to 870, and image and notify, which use SDL's pictures, to about 1.5 MB. What to mind:
     - Two things keep all of SDL in a plugin: its table of functions for replacing it, `dynapi`, which `-DSDL_dynapi_h_ -DSDL_DYNAMIC_API=0` leaves out, and its assertions, which can open a message box and so need its windows and pictures: `SDL_ASSERTIONS=disabled` and `SDL_DUMMYVIDEO=OFF`.
     - SDL reads gamepads, trays and D-Bus only while it waits for events, which the core's SDL does for all now. The plugin does it for its own with a timer, as often as SDL does: gamepads each millisecond while one is open and each 3 seconds otherwise, trays each 50 ms.
     - An SDL without windows does not know whether the tool has the keyboard's focus, which `gamepad.background` asks about, so the core tells it.
  3. **The GPU: OpenECS gets functions of its own,** about 14, in place of `ECSGpu_GetDevice` and a GPU surface's `SDL_GPUTexture`: they make, change and free buffers, textures, shaders and pipelines, draw with them into a surface, and tell which shader code the device takes. gpu draws on them, with a pipeline of its own in place of SDL's renderer, and any C plugin may. Then SDL can be replaced in the core without a plugin that notices. draw keeps the one font library, an SDL_ttf of its own, and gives gpu its glyphs by a function, so both draw the same text; that also settles the uneven italics below.
  4. **The door closes:** std's build no longer gets OpenECS's built dependencies, a check finds any plugin's library that asks for a symbol of SDL's, and the documents say the rule without its exception (DESIGN 0.6, principles 7 and 15, 2.2, 9.8 and 17.2).
- **The core's menus show below popup windows.** They are drawn inside the OS window with Clay (DESIGN 4.7), so a plugin's popup that is a window of its own covers a menu opened over it, such as a panel's menu opened while its palette is open. Draw the menus in popup windows of their own, as the tooltip is, when a tool needs a menu over a popup.
- **Data cannot be dropped on a popup.** A drag starts from a popup (DESIGN 7.9), but only panels accept drops, so a palette cannot take a file dragged onto it. Let a popup accept types, as a panel does, when a tool needs it.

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
- **GUIDE names no `hint`, `menus` or `category`,** which the preset and the panel types have (DESIGN 4.1, 13.2), nor that a hint, a tooltip and an element's `keys` name a function in braces for the key that runs it now (DESIGN 7.3). Add them.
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

Recommendations from reviews of the code (updated 2026-12-23 at `d72765c` / `std` `5a435d2` / `examples` `6e27515`), by area, the most important first. P1 is a bug, or a design flaw that gets harder to fix with each plugin; P2 is worth doing soon; P3 when the code is touched. Each was checked at the lines it names. An item marked Design is a choice for the owner, who makes it when the item is built: it names the ways to settle it, so ask then, before writing code. An item says when a run proved it or measured it: times are of a Release build, run offscreen, unless they say Debug, whose sanitizers slow C and allocations. Paths under `std/` are OpenECS-std's.

### std: ui, with draw

- **P3 · A C panel's elements are copied three or four times on each draw.** `std/plugins/ui/header.h:397` The value tree is made and freed each draw, converted to Lua tables, copied again by `build` (`init.lua`), and once more by `element`. Measured with c3_ui's panels, a hover each draw: the C panel's draw takes 493.4 µs and the Lua twin's 400.8 µs, and `build` 77 µs of the difference, or 28 µs when it runs in a loop. Keeping the callbacks by panel and id, and giving `element` the description's props as they are where nothing changes them, took it to 493.6 µs: no gain, within the runs' spread of 43 µs, so it was not done. A Lua panel may keep its description and show it again, as s19_markdown does, so `build` cannot change the given props in place. Size: M.
- **P3 · Italic text is spaced unevenly on the GPU.** SDL3_ttf's text engines place a slanted glyph by the ink of the upright one (`dependencies/SDL_ttf/src/SDL_ttf.c:1462`, the same in its newest source), so a gap opens in "Af fine" and "quot ed" in `gpu.text`, which ui's panels use there. draw's texts, which have no engine, are even (seen side by side). Report it to SDL_ttf, or place the glyphs of an italic text by the upright text's. Size: S.
- **P3 · A long table is built whole on each show.** `std/plugins/ui/parts/elements.lua` `elements.table`: a list and a tree build only the items in view (std DESIGN 5), but a table builds every row: it is a list inside, so it could take `count` and `first` the same way, with `ui.range`. Profiler's table is short; do it when a tool shows a long one. Size: S.
