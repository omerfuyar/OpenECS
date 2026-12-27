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

[OpenECS-template](https://github.com/omerfuyar/OpenECS-template) follows OpenECS's `dev`. From the audit, updated at `215ca17`. Its README.md and GUIDE.md change only after the owner reviews the change.

- **P1 · The template starts with no release.** `README.md:5` and `GUIDE.md:7` say to unpack a release, but "Use this template" copies the default branch, `dev`, whose plugins are written for API 10; OpenECS 0.9.0, the latest release, has API 9, and refuses plugins of another version (`src/runtime/Plugins.c:688`). So the first start of a new tool fails. `main` is no help: it is at API 2, of 2026-11-10. Make `main` the default branch, as `AGENTS.md:32` already says that it is what gets copied; a release of OpenECS moves it with the release's API, as a step of the release skill; and README names the release that it needs. Until then, say to build OpenECS's `dev`.
- **P1 · Template check script, notes panel, CI and submodules have bugs.** `.github/scripts/check.sh:64` still passes `-isystem "$include"` to `clang-tidy`, which shadows standard headers such as `<regex.h>` and `<process.h>` (fixed in OpenECS-std, not here); `plugins/notes/init.lua:63-76` leaves `self.selected = 0` after emptying the board and adding a note again; `.github/workflows/checks.yml:222` omits `--definitions` (`ui.lua`) for LuaLS and sets no `timeout-minutes`; and `dependencies/shu` and `dependencies/shuild` are behind their `main`. Fix each. Size: S.
- **GUIDE teaches what 0.9.0 took away.** `GUIDE.md:114` "Alt+W, then S saves the session" and the folder `sessions/`, which are gone; `:146` puts the preset in `~/.config/OpenECS/presets/`, where OpenECS looks no more, so `OpenECS --preset mytool` does not find it; and `:45` and `:97` name a tool's part of the user's settings file. A tool has a folder of its own now, `~/.local/share/OpenECS/tools/<app id>/`, with its `settings.lua` and its one `session.lua`, and presets go in `~/.local/share/OpenECS/presets/` (DESIGN 13.4, 16).
- **GUIDE's links to the design are dead.** `GUIDE.md:92`, `:119`, `:140` and `:152` name `DESIGN.md` at the top of OpenECS and OpenECS-std; both are in `docs/` now.
- **GUIDE says only Debug builds run tests.** `GUIDE.md:139`; every build runs them, and Debug adds the sanitizers (DESIGN 17.5).
- **GUIDE names the wrong colour for a panel.** `GUIDE.md:87` names `background`; a panel's view is drawn on `panel` (DESIGN 12.4), as pulse_c fills.
- **GUIDE tells no misuse from a failure.** notes.add shows both, `ecs.check` and `ecs.fail` (DESIGN 1.4, 10.8); add a paragraph on them.
- **GUIDE names no `hint`, `menus` or `category`,** which the preset and the panel types have (DESIGN 4.1, 13.2), nor that a hint, a tooltip and an element's `keys` name a function in braces for the key that runs it now (DESIGN 7.3). Add them.
- **Reloading plugins is not taught.** Nothing in the template names `ecs.reloadPlugins` or the prefix, then Ctrl+R (DESIGN 9.11), the loop of a plugin's author. Add a paragraph to GUIDE.
- **GUIDE's settings are behind.** `GUIDE.md:96` leaves out the types `path` and `folder`, `:97` omits the tool layer (`ecs.setting.setForTool`) and the run layer (`ecs.setting.setForRun`, DESIGN 12.1, 12.2), and nothing mentions `check` validation callbacks. Add them, and after the types: "An `integer` or a `number` takes `min`, `max` and `step`: the setting takes no value outside the limits, and the settings window stops at them."
- **GUIDE's panel events and CLI features are behind.** `GUIDE.md:73` lists pointer, key, text, focus and drop events, without the wheel, `Shown`, `Hidden`, `Resized` and pointer lock (`panel.lockPointer`, DESIGN 8.1), `:80` says `panel.unsaved` asks before closing without the type's `save` that the answer calls (DESIGN 4.5), and nothing mentions layout keys or headless/external calls (`--headless`, `--call`, `outside = true`, `mcp`). Add them.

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

Recommendations from reviews of the code (updated 2026-12-27 at `9d65e06` / `std` `83bf35e` / `examples` `a9a5139` / `template` `215ca17`), by area, the most important first. P1 is a bug, or a design flaw that gets harder to fix with each plugin; P2 is worth doing soon; P3 when the code is touched. Each was checked at the lines it names. An item marked Design is a choice for the owner, who makes it when the item is built: it names the ways to settle it, so ask then, before writing code. An item says when a run proved it or measured it: times are of a Release build, run offscreen, unless they say Debug, whose sanitizers slow C and allocations. Paths under `std/` are OpenECS-std's and under `examples/` are OpenECS-examples'.

### Core

- **P1 · Plugin disable/reload calls `Destroy` (`SDL_Quit`) before stopping workers and destroying handles.** `src/runtime/Plugins.c:1496-1501`, `src/app/App.c:1856-1866`, `src/runtime/Tasks.c:357`. System plugins now own private SDL instances and call `SDL_Quit()` in `Destroy`, so `image` workers and handle destructors (`SDL_CloseGamepad`, `SDL_DestroyTray`, `SDL_DestroySurface`) run after `SDL_Quit()`. Stop the plugin's background tasks and destroy its handles before `ECSIPlugin_CallDestroy`. Size: M.
- **P1 · Use-after-free on lent/reviving handles across GC in `ECSIServices_PushHandleOf`.** `src/runtime/Services.c:3591-3611, 1676-1726`. `ECSIServices_OwnObject` clears `record->lent` before `lua_call` allocates the new cdata handle; a GC during `lua_call` can run `HandleCollect` and destroy `object`, returning a dangling handle. Move `ECSIServices_OwnObject` after `lua_call` and pin `object` across allocation. Size: S.
- **P1 · Use-after-free on `INPUT.textWindow` when a pop-out or popup menu closes.** `src/interface/Input.c:52, 1609-1672`, `src/interface/Frames.c:89-99`, `src/interface/PopupViews.c:47-50`. `INPUT.textWindow` caches a raw `SDL_Window *` without clearing it on window close. Store `SDL_WindowID` and resolve with `SDL_GetWindowFromID`. Size: S.
- **P1 · Null pointer dereference in `ECSIPopupViews_Present`.** `src/interface/PopupViews.c:273-281`. Missing `view->texture != nullptr` guard (unlike `ShowIn` at `:254`) before reading `view->texture->w`. Add the guard. Size: S.
- **P1 · Native plugin reload does not unload the old binary when `ecs.reloadPlugins` is off.** `src/app/App.c:1531-1563`, `src/runtime/Plugins.c:1505`. `UnloadPlugins` defers `SDL_UnloadObject` to the next loop pass, then `EnablePlugin` immediately calls `SDL_LoadObject` on the same path, bumping the refcount on the stale library. Drain `ECSITasks_RunMain` and `ECSIPlugins_UnloadDisabled` before re-enabling. Size: S.
- **P1 · Shutdown drops `ECS_RunOnMainThread` callbacks from plugins' own threads.** `src/app/App.c:1859-1873`, `src/runtime/Tasks.c:407-408, 412-428`. `ECSITasks_Stop` sets `TASKS.stopped = 1` before `ECSIPlugins_Destroy()`, violating `include/OpenECS.h:845` and DESIGN 9.7. Split stopping background worker threads (before `Destroy`) from draining `mainQueue` and setting `TASKS.stopped = 1` (after `Destroy`). Size: S.
- **P1 · `ECSGpu_Draw` null-pointer UB, missing GPU misuse checks, and missing `SHUWUR`.** `src/interface/Gpu.c:506, 777-779, 848-869, 905-964, 985-1022, 1111-1176`, `include/OpenECS.h:1677-1679`. `ECSGpu_Draw` copies `.size > 0` slices without checking `data != nullptr`; `vertexSize == 0` returns `Ok` though `OpenECS.h:1677` makes it a misuse; `CreateShader` omits DESIGN 5.5 `samplerCount`/`uniformCount` limits; `CreatePipeline` omits `desc->blend` validation; `ECSGpu_Draw` omits `SHUWUR`. Validate upfront with `ECSILog_Check`, reconcile `vertexSize == 0`, and add `SHUWUR`. Size: M.
- **P1 · Windows `--call` clobbers redirected `stdout` and restarts use ANSI paths.** `src/main.c:204-208, 259`. `AttachConsole` checks only `STD_ERROR_HANDLE == nullptr` before reopening both `stdout` and `stderr` to `CONOUT$`, breaking `OpenECS --call ... > out.txt`; `_get_pgmptr` passes ANSI bytes to UTF-8 `SDL_CreateProcess`. Check `STD_OUTPUT_HANDLE` and `STD_ERROR_HANDLE` independently, and use `GetModuleFileNameW` converted to UTF-8. Size: S.
- **P1 · Design · `ECSGpu_*` C-only core API vs Principles 2, 15, and 17.** `include/OpenECS.h:1579-1680`, `docs/DESIGN.md:111, 126`, `docs/design/02-interface.md:189-203`. 14 portable GPU functions are `@lua none`, conflicting with Principle 2 ("Lua can do everything that C can") and Principle 17 ("No exceptions"). Ways: scope Principle 2 and DESIGN 5.5 so low-level binary C substrates (`ECSGpu_*`, `ECSSurface_OnDrawn`, raw pixels, `ECS_RunInBackground`) are C primitives wrapped by Lua-ergonomic services (`gpu`, `workers`) (recommended); or expose `ecs.gpu.*` in Lua too. Size: S for the doc rule, L for Lua bindings.
- **P2 · 23 `ECSValue_*` functions omit `ECSILog_CheckMainThread`.** `src/base/Values.c:390-690`, `include/OpenECS.h:882-883`. Add `ECSILog_CheckMainThread` to all public `ECSValue_*` functions to match the header contract. Size: S.
- **P2 · Remaining missing misuse checks in `Panels.c`, `Dialogs.c`, `Bindings.c`, and `Offers.c`.** `src/interface/Panels.c:962` (`ECSPanel_AcceptDrops` uses `SDL_assert` on `types[i]`); `src/interface/Dialogs.c:183-294, 486-491` (invalid `desc->type` leaks `ECSIDialog`; null `filters[i]`/`buttons[i]` crash); `src/app/Bindings.c:292-316` (`ecs.setting.set*` returns `nil, msg` instead of raising on re-entrancy misuse and can return a stale refusal message); `src/runtime/Offers.c:66-126, 580, 599-602` (duplicate param/output names allowed, OOM misclassified as misuse, non-string error slot ignored). Fix each to use `ECSILog_Check` / clean failure paths. Size: M.
- **P2 · `ECSSurface_OnDrawn` runs outside plugin callback context and after panel fault.** `src/interface/Panels.c:633-642, 706-709`, `src/runtime/Services.c:3704-3736`. Skip `OnDrawn` when `panel->fault != nullptr` and wrap it in `ECSIPlugin_Enter`/`Leave`. Size: S.
- **P2 · Plugin reload pollutes `session.enabled` and cross-plugin menus/popups blame the panel owner.** `src/app/App.c:1468, 1561` (pass `bool noted` to `ECSIApp_EnablePlugin`); `src/app/Bindings.c:2315, 2730` (attribute `openMenu`/`openPopup` callbacks to `ECSIBindings_GetPlugin(state)`). Size: S.
- **P2 · `SDL_EVENT_WINDOW_FOCUS_LOST` unlocks pointer without checking `windowID`.** `src/interface/Input.c:1350-1352`. Only unlock when `ECSIWindow_FindByID(event->window.windowID) == ECSIWindow_FindByPanel(INPUT.lockPanel)`. Size: S.
- **P2 · `ECSIGpu_SendBatch` suppresses error log on clear-only pass failure.** `src/interface/Gpu.c:378, 402`. Set `sent = pass != nullptr` when `draws == 0` and `clears` is true. Size: S.
- **P3 · Small core edge cases and Lua parity.** `Bindings.c:1840-1848` and `include/ecs.lua:460-465` omit `altGr` on `ecs.PanelEvent`; `Bindings.c:2196, 3580-3598` leaks `OPENECS_LUA_MENU_CLICKS` on exit, grows `BINDINGS.settings`/`types` across reloads, and omits `cursor` at `:2006`; `Gpu.c:157, 187` `2 * size` overflow rejects valid sizes `> UINT32_MAX / 2`; `Paths.c:252-263` Windows `ECSIPath_Rename` blames `oldPath` when `newPath` is locked and stalls 511 ms on directory ACL errors; `Calls.c:73, 171` `strtoll` lacks `errno == ERANGE`, rejecting `INT64_MIN`/`MAX`; `App.c:254` startup failure leaks `--fresh` temp folder; `Keys.c:810-882` checks arguments before main-thread check. Size: M.
- **P3 · Core doc, header, and packaging drift.** `include/ecs.lua:342` cites nonexistent `gpu.frame(surface)` and `:1263` documents removed `tools` table; `include/OpenECS.h:1190` omits `"tool"` layer, `:877` omits `category`, `:1669` omits `ECSSurface_OnDrawn`; `docs/design/05-build-and-releases.md:197` still mentions SDL DLLs beside the Windows exe; `README.md:226` says Linux Debug runs `clang-tidy` and Wayland `-j 1`; `docs/GUIDE.md:122-132` omits `opened.lua`; `.github/scripts/package.sh:55` names `stb_image`/`stb_vorbis` instead of `stb_ds`; `include/interface/Panels.h:95` cites removed `ECSIInput_Ask`. Size: S.

### std: ui, with draw

- **P1 · `gpu.glyphs` disables `draw`/`gpu`/`ui` on underlined or struck-through text.** `std/plugins/gpu/Gpu.c:1507-1510`, `std/plugins/draw/Draw.c:1478-1482, 1549`. `GpuFillGlyphs` calls `GpuFindOrPlaceGlyph(0)` on underline/strikethrough entries, tripping `ECS_Check(number > 0)`. Skip `glyph == 0` entries and guard `number <= 0`. Size: S.
- **P2 · Design · Colored glyphs (emoji) are double-premultiplied in `draw.glyph` / `gpu.text`.** `std/plugins/draw/Draw.c:1556-1566, 1870`, `std/plugins/gpu/Gpu.c:1417`, `std/plugins/gpu/ShapeShaders.h:67`. FreeType BGRA pixels are already premultiplied while `GpuText` sets `.straight = true`, darkening semi-transparent edges. Ways: unpremultiply `glyph->colored` in `DrawGlyphPicture` so straight alpha holds everywhere (recommended); or keep premultiplied and set `.straight = place->colored == 0` in `Gpu.c` (requires `gpu.glyphs` callers to know `colored`). Size: S.
- **P2 · `gpu.fill` omits whole-pixel rounding.** `std/plugins/gpu/Gpu.c:890-897` vs `Gpu.c:992-995`, `Draw.c:441, 458`, std DESIGN 15. Round `x * scale`, `y * scale`, `w * scale`, and `h * scale` with `roundf` to prevent 1 px seams at fractional scales. Size: S.
- **P2 · `ui` pointer-lock and active-drag cleanup gaps.** `std/plugins/ui/parts/pointer.lua:24-52`, `std/plugins/ui/parts/show.lua:152-156`. `cancelDrag` leaves the pointer locked if the dragged number field disappeared, and `hidden`/`unfocused` do not clear active drag state. Size: S.
- **P2 · `ui.number` drops `onSubmit`'s return value and `settings` number fields ignore refused checks.** `std/plugins/ui/parts/elements.lua:1110-1120`, `std/plugins/settings/init.lua:440-451`. Return `onSubmit(...)`'s result in `elements.number`, and pass `valid` / clearing `onChange` in `settings` matching `field` and `path`. Size: S.
- **P2 · Design · C/Lua parity on re-clicking an already-chosen list item.** `std/plugins/ui/header.h:1474, 1493, 1545, 1648, 1786`. `UI_LIST_MANY` returns `true` (`UI_CHANGED`) on re-click while `UI_LIST`, `UI_TABLE`, and `UI_TREE` return `false`. Ways: keep `UI_CHANGED` strictly "value changed" across all four and add `UI_SELECTED(id)` if C needs re-click detection (recommended); or return `true` on every press across all four. Size: S.
- **P2 · `ui` horizontal scrollbar hover highlight missing and bottom-right dead corner grabs vertical bar.** `std/plugins/ui/parts/paint.lua:257-274`, `std/plugins/ui/parts/pointer.lua:540-553`. Highlight `paintThumbAcross` on hover and exclude the bottom-right corner from vertical thumb hit-testing when both bars are visible. Size: S.
- **P3 · Minor `ui` and `draw` polish.** `paint.lua:148, 178` and `pointer.lua:139` compare raw pointer coordinates on `selector`/`tabs` inside zoomed boards; `elements.lua:578-634` (`ui.table`) omits checks on `horizontal`/`columns`/`columnWidth`; `elements.lua:1259, 1320-1324` (`ui.property`) forwards `grow` to both inner row and outer column when `note` is set; `types.lua:359` documents `note` on `NumberProps`; `header.h:34, 161` stores `i32 selectTo` where `UI_ZERO` is `-1e300`; `Draw.c:1292-1298` `DrawMakeText` `length == 0` fallback. Size: S.
- **P3 · A C panel's elements are copied three or four times on each draw.** `std/plugins/ui/header.h:482` The value tree is made and freed each draw, converted to Lua tables, copied again by `build` (`parts/describe.lua`), and once more by `element`. Measured with c3_ui's panels, a hover each draw: the C panel's draw takes 493.4 µs and the Lua twin's 400.8 µs, and `build` 77 µs of the difference, or 28 µs when it runs in a loop. Keeping the callbacks by panel and id, and giving `element` the description's props as they are where nothing changes them, took it to 493.6 µs: no gain, within the runs' spread of 43 µs, so it was not done. A Lua panel may keep its description and show it again, as s19_markdown does, so `build` cannot change the given props in place. Size: M.
- **P3 · A long table is built whole on each show.** `std/plugins/ui/parts/elements.lua` `elements.table`: a list and a tree build only the items in view (std DESIGN 5), but a table builds every row: it is a list inside, so it could take `count` and `first` the same way, with `ui.range`. Profiler's table is short; do it when a tool shows a long one. Size: S.

### std: other standard plugins

- **P1 · `ECSPath_GetFull` allocations freed with plugin `SDL_free`/`free` instead of `ECSPath_Free`.** `std/plugins/fs/Fs.c:375, 719-720, 1348, 1357`, `std/plugins/draw/Draw.c:866-1107, 1642`, `std/plugins/gltf/Gltf.c:58, 89, 97`, `std/plugins/video/Video.c:197-198`. Violates `include/OpenECS.h:724-733` and risks Windows cross-heap corruption. Replace with `ECSPath_Free` and update the comments (`Fs.c:370`, `Draw.c:862, 901`). Size: S.
- **P1 · Data race in `image` background thumbnails on `stbi__g_failure_reason`.** `std/plugins/image/Image.c:13-17, 337-364`. Define `#define STBI_THREAD_LOCAL thread_local` before `#include "stb_image.h"`. Size: S.
- **P1 · `mcp` crashes on non-table `arguments` and does not reset state across `mcp.serve` restarts.** `std/plugins/mcp/init.lua:43-45, 101-107, 121, 271-296`, `std/plugins/mcp/tools.lua:172`. Validate `arguments == nil or type(arguments) == "table"` (return `INVALID_PARAMS`), and reset `isOld`, `isEnded`, and `running` at the start of `serve()`. Size: S.
- **P1 · `files` crashes when double-clicking or pressing Return on the inline `New` tile.** `std/plugins/files/init.lua:1227-1229`. Guard `if tiles[i] then self:openEntry(tiles[i]) end`. Size: S.
- **P2 · UTF-8 file paths broken on Windows in `video`, `gltf`, and `audio`.** `std/plugins/video/Video.c:197`, `std/plugins/gltf/Gltf.c:64-71`, `std/plugins/audio/Audio.c:96-114`. Use `CommonOpenFile`/`CommonReadFile` (`std/include/Common.h`) instead of raw ANSI `fopen`. Size: M.
- **P2 · `process.openPath`, `reveal`, and `openTrash` append stale private `SDL_GetError()` on `ECSApp_OpenURL` failure.** `std/plugins/process/Process.c:1034, 1040, 1108, 1130, 1188, 1202`. Call `ECS_Fail` directly without `SDL_GetError()`. Size: S.
- **P2 · `fs` Windows `FsRename` stalls 511 ms on folder ACL denials and blames hidden temp file in `fs.write`.** `std/plugins/fs/Fs.c:323-335, 978`. Require `attributes != INVALID_FILE_ATTRIBUTES` before treating `ERROR_ACCESS_DENIED` as in-use, and report `destination` in `FsWriteFull`. Size: S.
- **P2 · `mcp` omits `"id":null` on parse/invalid-request errors and can crash via `assert` on deeply nested `protocolVersion`.** `std/plugins/mcp/init.lua:53-56, 228-231`. Emit `"id":null` when `id == nil` (JSON-RPC 2.0 §5), echo `requested` only when it is a string, and avoid `assert` on untrusted `data`. Size: S.
- **P2 · `settings` duplicate element ID crash when a text-table setting has key `"new"`.** `std/plugins/settings/init.lua:303, 381-387`. Use distinct ID prefixes (`:entry:` vs `:new`). Size: S.
- **P2 · `launcher` `openPath` omits URL percent-encoding and `Launcher:tell` crashes on nil `message`.** `std/plugins/launcher/init.lua:160-170`. Percent-encode spaces, `#`, `%`, and non-ASCII bytes in `file://` URLs, and guard `tostring(message or ...)`. Size: S.
- **P3 · Minor std panel, build, and doc hygiene.** `console/init.lua:433-436, 546-563` Clear leaves stale `chosen` and hidden `unseen` badges, and `:135` says `"either"` when `console.editor` is empty; `keys/init.lua:182-188` clears tool binding before validating `ecs.key.set` and lacks `ui.list` keyboard navigation; `files/init.lua:1421` hardcodes `12` instead of `ui.scrollbarWidth` and `:855` flushes thumbnail cache on every file open; `std/shuild.c:339-355` defines `SDL_ASSERT_LEVEL` globally; `std/docs/DESIGN.md:78` omits `shift`; `std/docs/design/05-tool-panels.md:42` says `"saved state"` instead of `"test state"`; `std/.github/workflows/checks.yml:241` keeps a stale SDL DLL comment. Size: M.

### Examples

- **P1 · Zero direct example/test coverage of the 15 `ECSGpu_*` C functions** (plus `ECSKey_GetLabel`, `ECSKey_SetForTool`, `ECSKnownPath_Examples`, `draw.glyphs`/`draw.glyph`). Add a minimal C example/test covering `ECSGpu_*`, plugin-disable GPU cleanup, and `c17_misuses`. Size: M.
- **P2 · Example test flakiness and hygiene.** `examples/s14_gamepad/test-background.lua:11-13` exits with 0 assertions on Wayland/Windows; `examples/s2_media/test-quit.lua:7, 17` leaves `media/ignore.large.png` in the tree and can pass vacuously after 0.01 s; `examples/s5_files/checks_watch.lua:59, 117` leaks two `io.open` handles; `examples/c13_workers/test-switch.lua:22` races on a fixed 0.05 s wait; `examples/c3_ui/test.lua:16` sleeps 6 s; `examples/.github/workflows/checks.yml:169` keeps a stale SDL DLL comment. Size: S.

### The core and the windows that every tool has

- **P3 · Design · The key of the settings reads as a slip.** `src/interface/Keys.c`, `ECSKey_GetLabel` A key after the prefix is written "Alt+W, /", so the comma's is "Alt+W, ,", as in the hint "Alt+W, , opens the settings". Ways: a comma is shown as "Comma" (recommended); or the prefix and its key are joined by "then", everywhere: "Alt+W then ,". Size: S.
