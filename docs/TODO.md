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
- **SDL's tray closes the D-Bus connection of notifications.** On Linux, SDL's D-Bus tray calls `SDL_DBus_Quit` when its last tray goes, which closes the connection that SDL's notifications share: their clicks stop coming after notify's last tray goes. As notify's SDL ends, `SDL_CleanupNotifications` then removes a filter from a new connection, which libdbus aborts on; notify makes that a warning (`NotifyQuitSDL`), so the workaround can go once SDL is fixed. It is SDL's bug, still in its `main`, for the owner to report: SDL takes no contributions written by AI.
- **Releases for other platforms.** The release workflow has entries for Linux on aarch64 and macOS, commented out; they are not worked on for now, and aarch64 waits for 1.0.0 (DESIGN 19.4). macOS would need libffi's configuration for it, and its own linker flags.

The owner's ideas of 2026-12-01, not chosen or planned yet:

- **The pointer's shape across the tool.** The panel's shape is built on 2026-12-05 (DESIGN 4, `ECSPanel_SetCursor`, `panel.cursor`), and ui shows `resizeX` over a number and a slider. Left: a grab shape while data drags, in the core's own drags too.
- **Where plugins are looked for.** A way to name more plugin folders, such as a setting or a command-line option, besides the preset's `pluginsDir`, the user's folder and the tool's own (DESIGN 16); and a helper that builds a C plugin outside std's build, for a plugin of one's own.

What follows comes from an audit of the documents against what the code does, each checked at the lines it names. "Doc" is the side the item recommends changing when it says so.

- **The core's menus show below popup windows.** They are drawn inside the OS window with Clay (DESIGN 4.7), so a plugin's popup that is a window of its own covers a menu opened over it, such as a panel's menu opened while its palette is open. Draw the menus in popup windows of their own, as the tooltip is, when a tool needs a menu over a popup.
- **Data cannot be dropped on a popup.** A drag starts from a popup (DESIGN 7.9), but only panels accept drops, so a palette cannot take a file dragged onto it. Let a popup accept types, as a panel does, when a tool needs it.

## Standard plugins

The plugins of [OpenECS-std](https://github.com/omerfuyar/OpenECS-std); [its DESIGN.md](https://github.com/omerfuyar/OpenECS-std/blob/dev/docs/DESIGN.md) describes them.

- **fs.** Watching folders on macOS reads each folder again every half second. FSEvents would tell changes as they happen.
- **fs: a file's permissions,** such as whether it runs as a program, for a files panel.
- **fs: the macOS trash has not been run.** `fs.trash` reaches `NSFileManager` through the Objective-C runtime (std DESIGN 10); run it on a Mac, and add macOS to the checks.
- **The hot standard plugins in C.** Std's plugins should be as fast as they can be, so the ones that run in every frame of every tool are written in C, and the high-level panels that a user opens now and then stay in Lua: files, console, settings, keys, profiler, launcher, plugins, panels and viewer. ui comes first: every panel built with it lays out, measures text and paints through it on each frame it draws. Its Lua functions stay as they are for Lua plugins, called through the plugin interface as C plugins' are, so a feature still works from C and from Lua alike. Decide the elements' model first, such as what a label may hold, so the rewrite is done once. Measure a tool's frame with the profiler before and after. Measured on 2026-12-06, offscreen in Release, in a tool of about a dozen Lua plugins: a panel of a tree of eight rows shows in 0.5 to 1 ms in a frame, but in 0.18 ms when shown many times in a row, and the same with LuaJIT's compiler on or off, as ui's closures, made in each show, stop its traces (`NYI: bytecode FNEW` and `UCLO`, in `element`, `elements.tree` and `elements.section`); ui's Lua is about a quarter of such a tool's frame. The rest is the core's present and its copies of GPU panels, offscreen. Measured again on 2026-12-24, in the same way: a tree of 60 rows draws in 0.5 to 0.6 ms of a frame of 2.2 ms, and LuaJIT's profiler counts 75% of it in C code, 16% in compiled Lua and 3% in interpreted Lua, so ui's closures no longer cost what shows. Open: whether ui's C builds on Clay, which the core uses for its own interface but hides from plugins, so std would carry its own copy; and whether another plugin is hot enough to follow.

The owner's ideas of 2026-12-01, not chosen or planned yet:

- **launcher: clearing the folders that OpenECS keeps.** Opening them is done on 2026-12-05: the launcher's Folders section opens OpenECS's folder, the tool's, the user's presets and plugins, the log and the program's folder (std DESIGN 13). Left: a button that clears one, such as the tools' sessions, settings and data, after asking.
- **ui: a row's overflow in a popup.** A row with `wrap` could put what does not fit its height into a » button at its end, which opens the hidden controls in a popup, for any tool's bar. For now, a bar's row wraps onto more lines.

## Examples

The examples of [OpenECS-examples](https://github.com/omerfuyar/OpenECS-examples); DESIGN 17.6 says what an example is. What they do not show yet is in Review.

## Template

[OpenECS-template](https://github.com/omerfuyar/OpenECS-template) follows OpenECS's `dev` (the default branch, kept in step with `dev`; `main` is for releases). Its README.md and GUIDE.md change only after the owner reviews the change.

- **Sync `main` on OpenECS releases:** `main` is still at API 2 (2026-11-10); when OpenECS makes a release matching `dev`'s plugin API, merge `dev` into `main` (owner review) and name that release in `README.md`.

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

Recommendations from reviews of the code (updated 2026-12-31 at `e47b47b` / `std` `856f641` / `examples` `f29b8d1` / `template` `6fa56af`), by area, the most important first. P1 is a bug, or a design flaw that gets harder to fix with each plugin; P2 is worth doing soon; P3 when the code is touched. Each was checked at the lines it names. An item marked Design is a choice for the owner, who makes it when the item is built: it names the ways to settle it, so ask then, before writing code. An item says when a run proved it or measured it: times are of a Release build, run offscreen, unless they say Debug, whose sanitizers slow C and allocations. Paths under `std/` are OpenECS-std's and under `examples/` are OpenECS-examples'.

### std: ui, with draw

- **P3 · A C panel's elements are copied three or four times on each draw.** `std/plugins/ui/header.h:482` The value tree is made and freed each draw, converted to Lua tables, copied again by `build` (`parts/describe.lua`), and once more by `element`. Measured with c3_ui's panels, a hover each draw: the C panel's draw takes 493.4 µs and the Lua twin's 400.8 µs, and `build` 77 µs of the difference, or 28 µs when it runs in a loop. Keeping the callbacks by panel and id, and giving `element` the description's props as they are where nothing changes them, took it to 493.6 µs: no gain, within the runs' spread of 43 µs, so it was not done. A Lua panel may keep its description and show it again, as s19_markdown does, so `build` cannot change the given props in place. Size: M.
- **P3 · A long table is built whole on each show.** `std/plugins/ui/parts/elements.lua` `elements.table`: a list and a tree build only the items in view (std DESIGN 5), but a table builds every row: it is a list inside, so it could take `count` and `first` the same way, with `ui.range`. Profiler's table is short; do it when a tool shows a long one. Size: S.

### std: other plugins

- **P1 · Design · Windows `ProcessKeepHandles` handle scan is racy, probes invalid handles, can miss handles past a gap, and still leaks redirected stdio.** `std/plugins/process/Process.c:426-457`, `std/include/Common.h:129-140` Scanning `value = 4` up to a 4096-slot gap races with background threads opening files/sockets, misses open handles above a gap, fires ≥4096 invalid-handle syscalls per spawn (trapping under strict handle checks / Application Verifier), and leaves redirected stdout/stderr inheritable on detached launches. Ways: (A, recommended) on Windows, spawn with `CreateProcessW` + `EXTENDED_STARTUPINFO_PRESENT` + `PROC_THREAD_ATTRIBUTE_HANDLE_LIST` (exact pipe handles for `ProcessCreate`, `bInheritHandles = FALSE` for `Launch`/`Explore`) plus `L'N'` (`_O_NOINHERIT`) in `CommonOpenFile`; or (B) keep SDL process creation, add `L'N'` and `WSA_FLAG_NO_HANDLE_INHERIT`, and use `bInheritHandles = FALSE` only for `Launch`/`Explore` (still leaks third-party/CRT handles from other threads during piped spawns). Size: M.
- **P3 · Without git on the computer, each reading of a folder's repository logs a warning for each of its commands.** `std/plugins/git/init.lua:585` The panel says that git is not found, but `read` starts its commands each time, and process warns of each that no program 'git' is on the PATH. Ask `git --version` alone while the last reading found no git. Size: S.

### Examples and the build

- **P3 · The examples' plugins in C do not build for Windows from Linux.** `examples/shuild.c:206` The headers that they include, such as `ui.h`, are written by the OpenECS that was built, which Linux does not run, so the build stops at `board_c`; OpenECS and std build. Write the headers for such a build with an OpenECS of this system's, or leave the examples' plugins in C out of it. Size: S.
