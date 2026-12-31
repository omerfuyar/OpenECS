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

### Core: interface

- **P1 · Open popups stay visible during Windows display capture and in-window colour picking.** `src/interface/ColorPick.c:295-299, 392-397, 466-473`, `src/interface/PopupViews.c:26-54` On Windows (`covers == true`), `ECSIColorPick_Start` renders before `ECSIDialogViews_SetPicking(true)` and `ECSIColorPick_Draw` returns early on `picking->covers`, so `ECSIPopups_HideAll()` never runs and open popups/tooltips are baked into the captured desktop screenshot (DESIGN 7.7). On the in-window path, `ECSIPopupViews_Release` destroys the popup texture without marking its OS window `changed = true`, leaving stale in-window popups on screen until the pointer moves. Mark the OS window `changed = true` in `ECSIPopupViews_Release` when `view->window == nullptr`, and set picking + hide popups + render before `ECSIColorPick_CoverDisplays`. Size: S.
- **P1 · `ECSIWindow_FindByID` returns the main window on miss, letting Wayland popup closes quit the tool.** `src/interface/Window.c:257-268`, `src/interface/Input.c:474-503, 889-928, 1453-1459`, `src/interface/ColorPick.c:141-145` When a closed popup (such as a submenu dismissed in a batch, or a popup closed mid-drag) delivers `WINDOW_CLOSE_REQUESTED` or `WINDOW_FOCUS_LOST`, `FindByID` falls back to `ECSIWindow_GetMain()`, quitting the tool or unlocking `INPUT.lockPanel`. Return `nullptr` on miss (keeping the main-window fallback only at `PopupViews.c:312`), ignore `nullptr` in `Input.c`, cancel drags on popup close, and remove `ECSIColorPick_FindOSWindow`. Size: S.
- **P1 · Re-entrant `ECSIDialogs_Ask` during colour picking corrupts `DIALOGVIEWS`, and stopping the asking plugin hangs the modal pick.** `src/interface/Dialogs.c:515-543`, `src/interface/DialogViews.c:76-80`, `src/interface/ColorPick.c:417-421, 507-511` `Ask` only checks `DIALOGS.dialog != nullptr` rather than `ECSIDialogViews_IsWaiting()`, so a nested dialog drains `DIALOGS.kept` and `SDL_zero`s `DIALOGVIEWS` while picking; and `ECSIColorPick_StopPlugin` clears `waiting` without waking `WaitForUser`. Guard `Ask` with `ECSIDialogViews_IsWaiting()`, clear only `dialog`/`window` in `Hide`, and let `StopPlugin` cancel and wake `WaitForUser`. Size: S.
- **P1 · Linux D-Bus portal immediate-cancel fallback fails when `Request::Response` arrives before `METHOD_RETURN`.** `src/interface/Screen.c:265, 283-303, 373-383` `call->started` stays `0` until `METHOD_RETURN`, so an early rejection signal computes `SDL_GetTicks() - 0` (far above `OPENECS_PORTAL_SOONEST`) and skips the in-window fallback. Initialize `call->started = SDL_GetTicks()` right before `DBUS.ConnectionSend`. Size: S.
- **P2 · Async Linux portal fallback enters modal `PickInWindows` directly inside `ECSITasks_RunMain` without rendering pending frames.** `src/interface/ColorPick.c:427-444, 454-474`, `src/app/App.c:1495, 1808` Running `PickInWindows` inside `RunMain` captures unrendered frames and can run mid-reload during `ECSIApp_EnablePlugin`. Defer fallback to `ECSIColorPick_Start()` at the end of the pass. Size: S.
- **P2 · Eyedropper cover/lens edge cases.** `src/interface/ColorPick.c:222-287, 319-383`, `src/interface/DialogViews.c:39-42` `SDL_GetDisplayBounds` return is unchecked; covers show before first draw (blank flash) and trap Windows screens if focus leaves all covers (Alt+Tab/Win); `ColorPick.c:282` reads `event->window.windowID` on non-window events; `ECSIDialogViews_LensPixel` divides by `lens->width`/`height` without guarding `<= 0`. Check bounds, create at display position, render before showing, cancel covered pick on focus loss, guard window event range, and reject non-positive sizes. Size: S.
- **P2 · Linux D-Bus message building/parsing omits type and OOM checks that can abort libdbus.** `src/interface/Screen.c:153-257, 339-348` `ReadAnswer` and `ReadColor` call `GetBasic`/`Recurse` without checking `GetArgType` (aborting under default `DBUS_FATAL_WARNINGS`), `MakeCall` ignores `AppendBasic`/`OpenContainer` OOM returns, and `GetRequestPath` reads `unique + 1` without checking `unique[0] == ':'`. Add type, return, and prefix checks. Size: S.

### Core: communication and plugins

- **P1 · Use-after-free and misattribution when kept C-to-Lua callbacks, C service closures, or guarded Lua wrappers cross plugins.** `src/runtime/Services.c:679, 1339-1347, 1485-1546, 2144-2148, 2420-2442, 4602` `ECSIServices_CallC` reads `function->signature->parameters` before checking callback generation at line 1533; passing a C-to-Lua callback or C service closure to a third plugin's `keep fn` and reloading its owner causes a heap-use-after-free. Also `guard()`/`ECSIServices_FindGiver` sees `_G` env on C closures and guarded wrappers and falls back to the handle type's `caller` instead of the real owner, leaking stale pointers and blaming errors on the wrong plugin. Check generation at the top of `ECSIServices_CallC`, copy/invalidate kept callback signatures, and track true ownership for non-Lua-env wrappers instead of falling back to handle `caller`. Size: M.
- **P2 · `ECSIBindings_RemovePlugin` only inspects `OPENECS_LUA_MENU_CLICKS[0]`.** `src/app/Bindings.c:3705-3709` Leaks other plugins' menu `onClick` registry refs across reloads when multiple plugins contribute menu entries. Iterate backwards and unref/remove every entry whose plugin matches. Size: S.
- **P3 · Duplicate `ECSIPlugin_GetRunning` identical to `ECSIPlugin_GetCalling`.** `src/runtime/Plugins.c:1697-1700, 1753-1756`, `src/runtime/Services.c:679` Delete `ECSIPlugin_GetRunning` and call `ECSIPlugin_GetCalling()` directly. Size: S.

### std: ui, with draw

- **P1 · Color picker eyedropper crashes inside `ui.popup` and runs `onChange` outside host context.** `std/plugins/ui/parts/popups.lua:591-616` `panel.id` is `nil` on an `ecs.Popup`, so `ecs.layout.findPanel(id)` raises a type error on pick; and `take(r, g, b)` runs `node.onChange` without `context.within(panel, ...)`, causing callbacks calling `ui.redraw()`/`ui.panel()`/`ui.state()` to fail with a misuse. Check `isOpen(panel, state)` and wrap `take` in `context.within(panel, ...)`, and cover popup + `alpha = true` + component context in `examples/c3_ui`. Size: S.
- **P1 · `UI_NUMBER` with `.valid = UI_FALSE` in C does not refuse submit.** `std/plugins/ui/parts/describe.lua:158-167`, `std/plugins/ui/header.h:182` `refuses` checks only `"field"` and `"path"`, omitting `"number"` (C/Lua parity, DESIGN 11.5). Add `or elementType == "number"`, update `header.h` and std DESIGN, and test in `examples/c3_ui`. Size: S.
- **P1 · Value drags (`number`, `slider`, `curve`, `gradient`) leak `takeNextKey(true)` and drag state on `unfocused`/`hidden` or when non-number elements vanish mid-drag.** `std/plugins/ui/parts/show.lua:166-170`, `std/plugins/ui/parts/pointer.lua:29-86, 456-516` Focus loss leaves `dragsValue(state)` and `panel->nextKey` stuck true (swallowing non-Escape keys on return), and vanishing `slider`/`curve`/`gradient` elements leave drag state uncleaned. Cancel value drags and disarm `waitForKey(false)` on `unfocused`/`hidden` and when a dragged element disappears from `state.root`. Size: S.
- **P1 · `followEdge` drag-scroll timer invokes `handleDrop`/`onDragOver` outside `context.within(panel, ...)` and with stale `vars.surfaceScale`.** `std/plugins/ui/parts/pointer.lua:951-969`, `std/plugins/ui/parts/show.lua:166` Component `onDragOver` callbacks calling `ui.panel()`/`ui.redraw()`/`ui.state()` fail with a misuse on the first auto-scroll tick; `hidden` also leaves `edgeTimer` running. Guard with `isOpen`, set `vars.surfaceScale = state.scale`, wrap in `context.within`, and stop on `hidden`. Size: S.
- **P2 · `asks.lua:placeQuestion` corrupts `ui.list` layouts when `ui.key` has no wrapping column, and leaves stale `state.asked`/`takeNextKey` if the element disappears.** `std/plugins/ui/parts/asks.lua:79-114`, `std/plugins/ui/parts/show.lua:279-295, 491-493` When `ui.key` sits inside a `ui.property` without `note` directly inside a `ui.list`, inserting `question` into `around.children` adds an unindexed sibling to the list; and disappearing key elements skip `stopEditing`. Clear editing when `state.editing` leaves `state.ids`, and wrap list items in an in-place column preserving item metadata. Size: M.
- **P2 · Graph hover state (`state.graphBar`) goes stale on hide, shrink, disable, or wheel scroll; `paintGraph` allocates per-bar tables and overflows edge line/label.** `std/plugins/ui/parts/pointer.lua:353-372`, `std/plugins/ui/parts/show.lua:103-145, 549-553`, `std/plugins/ui/parts/paint.lua:445, 458, 464` Re-check hover after wheel scroll, validate/clear `graphBar` on `hidden` and in `services.show`, avoid `{ value }` allocation per bar, clamp `line.value == 0` inside `[box.y, box.y + box.height - pixel]`, and clip `line.label` to `box.width`. Size: S.
- **P2 · Empty `nil`/`NAN` `ui.number` emits neither `onSubmit` nor `onCancel` on Return.** `std/plugins/ui/parts/elements.lua:1127-1138`, `std/plugins/ui/parts/keys.lua:201-207` Breaks the documented rule that every edit ends in `onSubmit` or `onCancel`. Call `node.onCancel` when Return ends an empty `value == nil` number without submitting. Size: S.
- **P2 · `Ui__TakeChosenNodes` and `Ui__TakeChosen` leave `*selected` unset or stale on Shift-range when `between[0]` is unselectable or out of range.** `std/plugins/ui/header.h:1656-1667, 2087-2098` Pick the first valid selectable item in `between`, falling back to `pressed->id` / `item`. Size: S.
- **P3 · A C panel's elements are copied three or four times on each draw.** `std/plugins/ui/header.h:482` The value tree is made and freed each draw, converted to Lua tables, copied again by `build` (`parts/describe.lua`), and once more by `element`. Measured with c3_ui's panels, a hover each draw: the C panel's draw takes 493.4 µs and the Lua twin's 400.8 µs, and `build` 77 µs of the difference, or 28 µs when it runs in a loop. Keeping the callbacks by panel and id, and giving `element` the description's props as they are where nothing changes them, took it to 493.6 µs: no gain, within the runs' spread of 43 µs, so it was not done. A Lua panel may keep its description and show it again, as s19_markdown does, so `build` cannot change the given props in place. Size: M.
- **P3 · A long table is built whole on each show.** `std/plugins/ui/parts/elements.lua` `elements.table`: a list and a tree build only the items in view (std DESIGN 5), but a table builds every row: it is a list inside, so it could take `count` and `first` the same way, with `ui.range`. Profiler's table is short; do it when a tool shows a long one. Size: S.

### std: other plugins

- **P1 · Design · Windows `ProcessKeepHandles` handle scan is racy, probes invalid handles, can miss handles past a gap, and still leaks redirected stdio.** `std/plugins/process/Process.c:426-457`, `std/include/Common.h:129-140` Scanning `value = 4` up to a 4096-slot gap races with background threads opening files/sockets, misses open handles above a gap, fires ≥4096 invalid-handle syscalls per spawn (trapping under strict handle checks / Application Verifier), and leaves redirected stdout/stderr inheritable on detached launches. Ways: (A, recommended) on Windows, spawn with `CreateProcessW` + `EXTENDED_STARTUPINFO_PRESENT` + `PROC_THREAD_ATTRIBUTE_HANDLE_LIST` (exact pipe handles for `ProcessCreate`, `bInheritHandles = FALSE` for `Launch`/`Explore`) plus `L'N'` (`_O_NOINHERIT`) in `CommonOpenFile`; or (B) keep SDL process creation, add `L'N'` and `WSA_FLAG_NO_HANDLE_INHERIT`, and use `bInheritHandles = FALSE` only for `Launch`/`Explore` (still leaks third-party/CRT handles from other threads during piped spawns). Size: M.
- **P2 · Design · `files.setMenuEntry` leaks dead menu entries when the registering plugin disables or faults.** `std/plugins/files/init.lua:1685-1699` Unlike `viewer.registerView(plugin, ...)` and `fs.registerKind(plugin, ...)`, `added` tracks no owning plugin and never prunes on `ecs.pluginsChanged`. Ways: (A, recommended) add `plugin` as the first argument (`files.setMenuEntry(plugin, label, tooltip, run)`) and remove its entries on `ecs.pluginsChanged` (changes plugin interface, follow interface-change skill); or (B) add a core check for dead `keep fn` callbacks so `files` filters them automatically. Size: S.
- **P2 · `viewer.reload(path)` uses raw prefix matching instead of `fs.isInside`.** `std/plugins/viewer/init.lua:357-366` Fails on Windows case/`\` differences and relative/full mismatches, and `viewer.reload("")` reloads every viewer showing an absolute path on Linux. Return early on `""` and use `fs.isInside(shown, path)`. Size: S.
- **P2 · `files` panel: `New -> Folder` silently ignores an existing folder, and partial multi-delete drops undo and leaks kept copies.** `std/plugins/files/init.lua:758-799, 823-842` Check `fs.info(folder .. path)` for `"folder"` as `"file"` does (std DESIGN 29); in `Files:delete`, record undo for trashed items or clean up leftover backup copies and warn when a delete fails or `keepPath` returns `nil`. Size: S.

### Documents

- **P3 · Design, guide, and `ecs.lua` drift.** `docs/design/02-interface.md:404` and `docs/design/03-runtime.md:402` embed decision dates (against AGENTS.md); `docs/design/03-runtime.md:164` omits stopping colour picks on plugin disable (`ECSIColorPick_StopPlugin`); `docs/GUIDE.md:79` lists `,` instead of `Comma` in the prefix table; and `include/ecs.lua:483` omits `"MouseBack"`/`"MouseForward"` documented in `include/OpenECS.h:339`. Size: S.
