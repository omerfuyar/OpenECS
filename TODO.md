# OpenECS TODO

What is not decided yet, and work that is waiting, for OpenECS and the repositories it ships: OpenECS-std, OpenECS-examples and OpenECS-template. When an item is settled, write the decision into the design of the repository it belongs to, and remove it from here.

## Next

What the owner wants worked on, in no fixed order. Each one is described further below.

- **Linux first.** Linux is the priority. Windows is supported; other platforms are not worked on for now, as each one needs upkeep (DESIGN 19.4).
- **Bugs** that the owner reports from testing.

## Tasks

- **SDL's tray closes the D-Bus connection of notifications.** On Linux, SDL's D-Bus tray calls `SDL_DBus_Quit` when its last tray goes, which closes the connection that SDL's notifications share: their clicks stop coming after notify's last tray goes. At exit, `SDL_CleanupNotifications` then removes a filter from a new connection, which libdbus aborts on; the core makes that a warning for its quit (`ECSIApp_QuitSDL`), so the workaround can go once SDL is fixed. It is SDL's bug, still in its `main`, for the owner to report: SDL takes no contributions written by AI.
- **The Wayland tests one at a time.** The checks run the tests on Wayland one at a time (DESIGN 19.3): run at once in one headless sway, about a third of them fail, as their windows share its screen and its focus and sway tiles them to other sizes. That run takes about 3.5 minutes here, and 5 in the checks. A sway for each test that runs at once would let them run together, but each test then needs its own `WAYLAND_DISPLAY`, which shuild's `--test` does not give.
- **A session that the launcher opened names its preset by its path.** A session names its preset by the name or the path it was started with (DESIGN 13.4). The launcher opens a preset by its path (`std/plugins/launcher/init.lua:89`), and `ECSSession_OpenPreset` restarts with the found path even for a name, so such a session names the first-party preset by an absolute path, which is lost when OpenECS moves; the session then opens as it was saved. Open: the launcher passes the entry's name, and `ECSSession_OpenPreset` restarts with `--preset NAME` for a name.
- **Releases for other platforms.** The release workflow has entries for Linux on aarch64 and macOS, commented out; they are not worked on for now, and aarch64 waits for 1.0.0 (DESIGN 19.4). macOS would need libffi's configuration for it, and its own linker flags.
- **draw's images and gpu's textures differ in alpha.** draw's images are ARGB without premultiplied alpha (std DESIGN 2), and gpu's `texture` takes premultiplied pixels "as draw's images have" (std DESIGN 15); ui uploads an image's pixels as they are (`std/plugins/ui/init.lua`, `onGpu.image`), so a half-transparent pixel of an image is brighter on the GPU than on pixels. Opaque images look the same. Open: whether draw's images become premultiplied, or gpu takes either.
- **A C plugin's image that Lua holds.** `UI_PICTURE` gives ui an image of draw that the C plugin made, and ui holds its Lua handle until the next show; Lua's collector then frees the image, while the plugin may still hold its pointer (std DESIGN 5, OpenECS DESIGN 10.6). So the plugin describes it at each draw and frees it when it stops, and ui's `forget` runs before the type's `Destroy`, where a collection between the two could free the image first. Open: a way for C to keep an object it shares with Lua, such as the provider counting a C plugin's references.
- **Images of draw in labels.** A label's span takes an image's path, `image` in Lua and `UiSpan.image` in C (std DESIGN 5, Labels), not an image of draw, as `ui.image` and `UI_PICTURE` take.

The owner's ideas of 2026-12-01, not chosen or planned yet:

- **Closing a panel by dragging it to a window's edge.** A panel dragged to an edge of its OS window and dropped there would close, as a quick way out; today that drop docks it along the edge (6.7). Open: where the closing zone is, and how it differs from docking.
- **The pointer's shape across the tool.** A cursor API in the core, from C and Lua, so a plugin shows a two-sided horizontal arrow over a number field or slider that drags, as Unity's do, and a grab shape while anything drags, in every panel and in the core's own drags. DESIGN 4.6 already names a pointer shape that is not built (see the audit below).
- **Turning off the core's highlight of a drop target.** A panel that accepts dropped data is highlighted while data is dragged onto it (7.9); a tool that draws its own marks, such as ONLR's node view and node hierarchy, would turn the core's off, for a panel type or a drag.
- **A starting folder for the file dialog.** The core's dialogs already start in `ECSDialogDesc.location`, `location` in Lua (7.7); the owner asked for a starting folder, so find the dialogs of std and the tools that open without one, and give each the folder of what it works on.
- **Removing everything OpenECS stores on a computer.** One way, such as a command-line option, that removes the sessions, the settings, the state folder, the log and any cache, and the desktop entries, so OpenECS leaves nothing behind (DESIGN 16).
- **Reaching another plugin's functions without a signature in C.** A C plugin calls another's functions through `ECSService_GetFunction` with a signature, as std's `Audio.c` does with "The functions of mixer that audio uses"; a header that the build generates for each plugin, as ui's `header.h` is by hand, could hide the lookup behind plain C functions.
- **Where plugins are looked for.** A way to name more plugin folders, such as a setting or a command-line option, besides the preset's `pluginsDir`, the user's folder and the tool's own (DESIGN 16); and a helper that builds a C plugin outside std's build, for a plugin of one's own.
- **Shuild links again when an object is newer.** A module links only when a file of it compiled in this run, or its linked libraries are newer than it (`dependencies/shuild/shuild.h`, `needsLink`); so after a build into another folder with `-o`, the folder built before keeps an old program and old plugins until a file changes (DESIGN 17.2). Shuild would link when one of the module's objects is newer than its output.
- **The console's test fails with a long build folder.** `examples/s23_console/test.lua:143`, "the long console follows its last entry", gets the first entries when the build is in a folder with a long path, such as one in `/tmp/` named with `-o`, whose log lines wrap; with `build/` it passes. Find whether the console stops following its last entry when entries wrap, or the test depends on the lines' length.
- **Tabs a shade apart from the background.** A tab row's tabs, which are not shown, would be a little lighter or darker than the room between panels, so they read as tabs (12.4's `tab` and `background`).

The owner's ideas of 2026-12-03, from ONLR, not chosen or planned yet:

- **The core's own log lines at Debug.** Lines that the core writes as it works, such as the plugins it enabled, are at Info, among what a tool tells its user; at Debug, the Info level would hold what tools say.
- **The pointer's shape on a number's drag,** asked again: the item above, for a number field that drags, in ui.

What follows comes from an audit of the documents against what the code does, each checked at the lines it names. "Doc" is the side the item recommends changing when it says so.

- **A second setting of a name is not a misuse in C.** `include/OpenECS.h:736` and `DESIGN.md:200` make an invalid description or a taken name a misuse, but `ECSISettings_Declare` (`src/runtime/Settings.c:262-272`) only warns and returns `SHUResult_ErrBadData`, so a C callback runs on. Use `ECS_Check`, as `ECSIEvents_Declare` does.
- **Public functions check plugins' arguments with `SDL_assert`.** `DESIGN.md:200-203` checks a misuse in every build and keeps `SDL_assert` for the core's invariants, but a null function or retTimer of `ECSTimer_Start` (`src/runtime/Events.c:546-548`), a null description of `ECSPlugin_Register` (`src/runtime/Plugins.c:989-990`), and a null name of `ECSPlugins_Enable` and `ECSPlugins_Disable` (`src/app/App.c:1033`) are only asserted, so a Release build crashes on them. `ECSPlugins_Reload` already checks. Use `ECSILog_Check`.
- **No function checks the main thread in the interface's modules.** `DESIGN.md:200` makes "a call from the wrong thread" a misuse, and OpenECS.h marks these functions "Main thread only", but `SDL_IsMainThread` appears in no file of `src/interface/` but Keys.c, nor in `src/app/Session.c` or `src/runtime/Settings.c`; `ECSLayout_Open` checks only its arguments. Check it in each public function there, as Events.c does (`src/runtime/Events.c:360`).
- **`ecs.panel.addMenuEntry` names a misuse that nothing checks.** `include/ecs.lua:351` "a function that cannot be an entry, is a misuse", but `ECSPanelType_AddMenuEntry` (`src/interface/Panels.c:1190-1211`) checks only the panel type, and stores any name. Check the function's signature when the menu is built, or drop the claim; `include/OpenECS.h:588` names only the type.
- **Some Lua functions fail without `nil, message`.** `DESIGN.md:198` "A core function in Lua gives `nil, message`", but `ecs.clipboard.setText` and `setData` give false (`src/app/Bindings.c:1061`), `ecs.clipboard.getData` a bare nil (`:1082`), and `ecs.dialog.showMessage` a bare nil (`:1218`); `include/ecs.lua:810`, `:825` and `:855` say what the code does. Make them follow 1.4, with ecs.lua.
- **A C plugin cannot give a list or table setting a default.** `DESIGN.md:1164` "Plugins declare settings with a name, a type, a default", but `ECSSettingDesc` has no field for one, and `src/runtime/Settings.c:248-251` gives them an empty table; Lua passes any default. Add a value field, so C declares any default as Lua does.
- **DESIGN 4 promises a pointer shape and a pointer lock that do not exist.** `DESIGN.md:453` "The pointer lock uses `SDL_SetWindowRelativeMouseMode`", and `:423` lists `ECSPanel_SetCursor` and `ECSPanel_LockPointer`; neither is in OpenECS.h or ecs.lua, nothing in `src/` calls `SDL_SetWindowRelativeMouseMode`, and the prefix ends no lock (`src/interface/Input.c:507`). Implement them, as 0.2 counts the pointer as the core's: a 3D view needs the lock.
- **Restart is offered to a placeholder whose type is missing.** `DESIGN.md:607` leaves restart out "for a panel that has not failed", but `ECSIPanel_CanRestart` (`src/interface/Panels.c:1070-1075`) is true for any panel without a type, so the menu and the prefix list offer it, and it only logs that the type is still missing. Offer it only for a faulted panel.
- **The prefix list offers workspaces that do not exist, and a key runs what the list does not offer.** `DESIGN.md:699` leaves out "what cannot be done now", but `ECSIMenus_Offers` (`src/interface/Menus.c:937-974`) does not check the number of `ecs.workspace.switchN` and `ecs.layout.moveToWorkspaceN`, so a tool with one workspace lists ten of each. And a key after the prefix runs its function even when the list leaves it out (`src/interface/Input.c:514-527`), such as `ecs.panel.reloadPlugin` while `ecs.reloadPlugins` is off. One rule: the list offers only the other workspaces that exist, and a key after the prefix runs only what the list offers.
- **A workspace number out of range is a misuse.** DESIGN 1.4 makes an index out of range a misuse (`DESIGN.md:200`), but `ECSWorkspace_Switch` and `ECSWorkspace_GetName` ignore it (`src/interface/Layout.c:2346-2357`), as `include/OpenECS.h:939` says. Check it with `ECS_Check`, and change OpenECS.h and ecs.lua with the interface-change skill. Keys never misuse it once they run only what the prefix list offers (above).
- **The layout's snaps are easy to miss.** ONLR's owner, on 2026-12-02: a divider dragged near a place it snaps to (DESIGN 6.3) lines up without enough sign, so the user passes it by. Make the snap noticeable, such as a stronger pull or a mark at the place; a matter of taste for other tools, so the owner chooses.
- **files: the app for each kind of file.** ONLR's owner, on 2026-12-02: the user chooses which app opens each kind of file, in place of the system's default (OpenECS-std DESIGN 29).
- **The core's menus show below popup windows.** They are drawn inside the OS window with Clay (DESIGN 4.7), so a plugin's popup that is a window of its own covers a menu opened over it, such as a panel's menu opened while its palette is open. Draw the menus in popup windows of their own, as the tooltip is, when a tool needs a menu over a popup.
- **Data cannot be dropped on a popup.** A drag starts from a popup (DESIGN 7.9), but only panels accept drops, so a palette cannot take a file dragged onto it. Let a popup accept types, as a panel does, when a tool needs it.
- **The prefix comes before an open menu.** DESIGN 7.4 sends a key press to the prefix first, and the prefix closes the menus (6.8); `ECSIMenus_Handle` and `ECSIInput_HandlePopups` run before `ECSIInput_PressKey` (`src/interface/Input.c:929`, `:978`), so the prefix does nothing while a menu or a plugin's menu popup is open. Handle the prefix first.
- **A pop-out window with a locked group does not close.** DESIGN 6.10 keeps the window and tells the user to unlock the group first; `ECSIInput_CloseWindow` (`src/interface/Input.c:542-549`) closes every panel of the window. Open: how the core tells it, with a message dialog (7.7) or a notification.
- **Keys are physical keys.** DESIGN 7.3 binds and names physical keys (SDL's scancodes) and shows each by what it types on the user's layout. The code matches SDL key codes, which follow the layout: `src/runtime/Settings.c:609` reads names with `SDL_GetKeyFromName`, `src/interface/Input.c:519-523` compares codes, and `:61` and `src/app/Bindings.c:1520` name a key with `SDL_GetKeyName`. So on a German layout the prefix, then "/" is Shift+7 and moves the panel to workspace 7. Read names with `SDL_GetScancodeFromName`, match `event->key.scancode`, show labels with `SDL_GetKeyFromScancode` and `SDL_GetKeyName`, and give panels' key events the physical key, with the interface-change skill; std's keys plugin and ui's `keys` prop show the labels.
- **DESIGN's own exceptions.** A few rules still name one: plugins stand alone, but for SDL (`DESIGN.md:122`); Lua gives `nil, message`, but raises when memory runs out (`:199`); one allocator, but Lua's (`:235`); no library in the interface, but `shu.h` (`:276`); and typing skips the bindings, but with Ctrl, Alt or Super (7.4). For each, widen the rule so it holds the case, or change the case (0.6, "No exceptions").
- **The first focused panel is not told at start.** `DESIGN.md:577` "Every change of focus tells the panel that loses it and the panel that gets it", but `ECSILayout_WorkspaceAdd` sets the focus directly (`src/interface/Layout.c:1448`), and `ECSISession_Apply` (`src/app/Session.c:977`) then calls `ECSILayout_WorkspaceSwitch`, which returns at once for the current workspace (`src/interface/Layout.c:1456`); for another it tells workspace 1's focus that it lost a focus it never had. `ecs.layout.reset` uses `ECSILayout_ShowFirst` (`:1488`), which tells it; use that at start too.
- **The edge bands keep half the panel, not a third.** `DESIGN.md:594` keeps "the centre at least a third of the panel"; `ECSIWindow_PanelBandAt` (`src/interface/Window.c:680-683`) keeps half, as `:591` already says with "the outer quarter". Drop the sentence.
- **The main window is never empty, yet 6.11 describes it empty.** `DESIGN.md:637` "the main window is never empty", while `:659` describes its tree as "an empty table" with pop-out windows; `ECSILayout_RemoveEmptyRoots` (`src/interface/Layout.c:563-590`) always moves the first pop-out tree in, so the save branch for it (`:2155-2163`) cannot run. Change 6.11 to say such a file is read with its first pop-out in the main window, and drop the branch.
- **Menus close when their window loses the focus or changes size, and Space runs an entry.** `DESIGN.md:615` closes them only on Escape or a press outside, and runs an entry on Enter; `src/interface/Menus.c:1143-1146` also closes them on focus lost and resize, and `:1107-1110` runs on Space and the keypad's Enter. Add both to 6.8.

- **The owner's reports of 2026-12-03, after 0.8.0.** Each is planned with the owner before it is built.
  - **A release ships the repository's documents.** The archive holds README.md and LICENSE.md (`package.sh`, DESIGN 17); the owner's wish is that it also ships the guide, GUIDE.md, as the repository holds it at the release. Open: GUIDE.md's links to DESIGN.md and other files that the archive lacks, which go to the repository on GitHub, or ship too.
  - **Presets, sessions and folders, revised.** The owner finds them confusing: a tool's sessions in `sessions/` and its `<tool>/session.lua` look like two sources of truth for one thing, and the desktop entry is a third place. Linux keeps settings, state and caches apart (XDG's config, state and cache folders), while Windows keeps all in `%APPDATA%`. Moving to a newer version still keeps problems of the last session. To study what the core keeps where, how other editors do it, and propose one place for each kind of thing, with the owner.
  - **The Panel menu opens a panel in this workspace.** Panel › a type that is open only in another workspace goes to that workspace's panel, with no way to open one here. It should open one in the shown workspace, or offer both; this is `ecs.layout.openOrFocus` (Standard plugins, the audit).
  - **files: a drop on the path above.** Without the tree of folders, a file moves only into a folder in the grid. A drop on a folder of the path at the top moves it there.

## Standard plugins

The plugins of [OpenECS-std](https://github.com/omerfuyar/OpenECS-std); [its DESIGN.md](https://github.com/omerfuyar/OpenECS-std/blob/dev/DESIGN.md) describes them.

- **ui: a level wire shows a gap.** A board's wire between two pins at the same height, such as a flow wire from Every to Set in ONLR's graph panel, shows a gap of about 30 pixels near its start, at any zoom; curved wires are whole. Seen offscreen on 2026-12-03; `board.paintWire` gives its strip of triangles a normal of (0, 1) along it, so look at how draw's triangles fill or clip a strip of no height change.
- **fs.** Watching folders on macOS reads each folder again every half second. FSEvents would tell changes as they happen.
- **fs: a file's permissions,** such as whether it runs as a program, for a files panel.
- **fs: the macOS trash has not been run.** `fs.trash` reaches `NSFileManager` through the Objective-C runtime (std DESIGN 10); run it on a Mac, and add macOS to the checks.
- **The hot standard plugins in C.** Std's plugins should be as fast as they can be, so the ones that run in every frame of every tool are written in C, and the high-level panels that a user opens now and then stay in Lua: files, console, settings, keys, profiler, launcher, plugins, panels and viewer. ui comes first: every panel built with it lays out, measures text and paints through it on each frame it draws, and its `init.lua`, about 5,800 lines, is at Lua's limit of 200 local variables in its main chunk, so a change that adds a top-level local does not load. Its Lua functions stay as they are for Lua plugins, called through the plugin interface as C plugins' are, so a feature still works from C and from Lua alike. Decide the elements' model first, such as what a label may hold, so the rewrite is done once. Measure a tool's frame with the profiler before and after. Open: whether ui's C builds on Clay, which the core uses for its own interface but hides from plugins, so std would carry its own copy; and whether another plugin is hot enough to follow.

The owner's ideas of 2026-12-01, not chosen or planned yet:

- **ui: hex in the colour picker.** A field in the picker where a colour is typed as `#RRGGBB` or `#RRGGBBAA`.
- **ui: a curve editor.** An element that edits a curve by its points and their handles, such as an easing or a gradient over time.
- **settings: a path setting's button.** A setting of the type `path` shows a button beside its field that opens the system's file dialog, as ONLR's `onlr.love` wants.
- **launcher: the folders that OpenECS keeps.** Buttons that open each folder, its sessions, settings, state and logs, in the system's file manager, and that clear one, after asking; with the item above on removing everything OpenECS stores.
- **history: the newest change first.** The History panel lists the oldest change at the top; the owner wants the newest there, where the eye starts.
- **ui: a row's overflow in a popup.** A row with `wrap` could put what does not fit its height into a » button at its end, which opens the hidden controls in a popup, for any tool's bar. For now, a bar's row wraps onto more lines.

From the audit of the documents against the code; paths are OpenECS-std's.


## Examples

The examples of [OpenECS-examples](https://github.com/omerfuyar/OpenECS-examples); DESIGN 17.6 says what an example is. From the audit; every test passes, and no preset names an undeclared setting.

- **s6_web serves on a fixed port, 47210,** which another program of the checks' machine held once, on 2026-12-03, so its test failed with "Cannot serve on port 47210". It should serve on a free port, as `s3_network` listens with port 0 and reads `net.port`, which needs web's server to take port 0 and tell the port it got, from C and from Lua.

## Template

[OpenECS-template](https://github.com/omerfuyar/OpenECS-template) follows OpenECS's `dev`. From the audit: its manifests name API 4, as `include/OpenECS.h:13` does, and its test passes with a Debug build of OpenECS `b6ddeb9`, but it shows none of the core's last week of features. Its README.md and GUIDE.md change only after the owner reviews the change.

- **README and GUIDE send people to a release, which cannot run the template.** `README.md:5` "Unpack an OpenECS release" and `GUIDE.md:7` "Download the archive from OpenECS's releases"; the template follows `dev` (`CLAUDE.md:30`) and uses what 0.7.0 lacks, such as LuaJIT, whose syntax its `.luarc.json` names. Until 0.8.0, say to build OpenECS's `dev` (OpenECS's README, "Building").
- **Its text says only Debug builds run tests.** `GUIDE.md:137`, `test.lua:1` and `.github/workflows/checks.yml:43`; every build runs them, and Debug adds the sanitizers (`DESIGN.md:1496`). Fix the three.
- **Its CI's cache key changes with std and examples.** `.github/workflows/checks.yml:57` and `:126` hash `git submodule status --recursive`; OpenECS's hashes `dependencies` only (its `.github/workflows/checks.yml:53`), so a move of std/ does not drop the built dependencies. Do the same.
- **pulse_c fills with `background`, not `panel`.** `plugins/pulse_c/Pulse.c:69` and `:79`; a panel's view is drawn on `panel` (`DESIGN.md:1209`), as std's ui and the examples fill. Use `panel`, and name it in `GUIDE.md:86`.
- **pulse_c names its callbacks' parameter `state`.** `plugins/pulse_c/Pulse.c:53` and `:61` take `void *state`; std's rule takes `void *data`, and names the typed pointer `state` (std `DESIGN.md:82`), as c3_ui's `Button.c` does. Follow it.
- **notes does not use ui's current idioms.** `plugins/notes/init.lua:94` lays out with `padding` and `gap`, and rows with `padding = 4` (`:87`), where std's panels use `STYLES.view` and `STYLES.item` (`std/plugins/panels/init.lua`); the field has no `placeholder` (`:96`), and Remove no `tooltip` or `keys` (`:103`, std DESIGN 5). Use them.
- **No misuse check.** `notes.remove` (`plugins/notes/init.lua:145-149`) ignores a panel that is not a board, and GUIDE never names `ecs.check` or `ecs.fail`; DESIGN 1.4 and 10.8 tell a misuse from a failure, as c5_services shows. Check it with `ecs.check`, and add a paragraph to GUIDE.
- **No key after the prefix and no Tools entry.** `GUIDE.md:102` binds keys to a panel type only, and nothing calls `ecs.app.addMenuEntry`; `ecs.key.bind` takes the scope `"prefix"` (`DESIGN.md:760`), and every std window adds itself to Tools (`DESIGN.md:613`), as s25_keys does. Give notes' open function both, and say so in GUIDE.
- **No title bar and no hint.** `preset.lua` has no `hint`, and GUIDE never names the menus File, Window and Tools or `ecs.titleButtons`; every example's preset has a hint (DESIGN 13.2), and OpenECS's `GUIDE.md:33` describes the title bar. Add them.
- **Reloading plugins is not taught.** Nothing in the template names `ecs.reloadPlugins` or the prefix, then Ctrl+R (DESIGN 9.11), the loop of a plugin's author. Add a paragraph to GUIDE.
- **GUIDE's settings are behind.** `GUIDE.md:95` leaves out the type `path`, and `:96` the run layer and `ecs.setting.setForRun` (`DESIGN.md:1164`, 12.2). Add them.
- **GUIDE's panel events are behind.** `GUIDE.md:73` lists pointer, key, text, focus and drop events, without the wheel, `Shown`, `Hidden` and `Resized` (DESIGN 8.1), and `:79` says `panel.unsaved` asks before closing, without the type's `save` that the answer calls (DESIGN 4.5). Add them.
- **Its `.clang-tidy` lacks two checks.** OpenECS's, std's and the examples' have `readability-function-cognitive-complexity` and `readability-identifier-length` with their options (`examples/.clang-tidy:18-34`); the template's has neither. Copy them, and the row of `CLAUDE.md:22`.
- **CLAUDE.md says the checks need a release.** `CLAUDE.md:33` "Both need OpenECS's release", and `.claude/notes.md` the same; they need a build of `dev`, whose `build/Debug/` has `include/`. Say so, with `./shuild -o` naming it.
- **CLAUDE.md does not run the test before a push.** `CLAUDE.md:28-34` names only check.sh; OpenECS's runs the tests before pushing (its `CLAUDE.md:78`), and the template's CI runs `test.lua`. Add it.
- **CLAUDE.md's reading list is thin.** `CLAUDE.md:26` reads DESIGN's Contents and the sections a task touches; OpenECS's adds section 0, and section 1 before code, and notes is built on ui (std DESIGN 1 and 5). Add them.
- **CLAUDE.md does not say where open work goes.** It has no line on TODO.md; std's names OpenECS's TODO.md. Add it.

## Shuild

[Shuild](https://github.com/omerfuyar/shuild) is the owner's; changes go to it as CLAUDE.md says.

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
  - **An editor for LÖVE games**, the owner's flagship: [ONLR](https://github.com/omerfuyar/ONLR), in its own repository, whose TODO.md holds its open questions. Its files panel, viewer and console are standard plugins now.
- **A showcase** in README.md of plugins and tools others build.

## Review

Recommendations from a review of the code, by area, the most important first. P1 is a bug, or a design flaw that gets harder to fix with each plugin; P2 is worth doing before 1.0.0; P3 when the code is touched. Each was checked at the lines it names. An item says when a run proved it or measured it: times are of a Release build, run offscreen, unless they say Debug, whose sanitizers slow C and allocations. Paths under `std/` are OpenECS-std's.

**Core: communication**

- **P3 · The FFI wrapper calls the core three times around each call.** `src/runtime/Services.c:3103` It calls `misuses()` twice and `profiling()` once through the FFI. Reading the misuse counter and the profile flag through pointers would cost less. Not measured apart. Size: S.
- **P3 · Event delivery frees its queue on each pass, and its order differs by kind.** `src/runtime/Events.c:415-419` The queue is freed and grown again each pass that had events; keep two arrays and swap them. A panel event posted during delivery joins the pass (`:401`), while a named event waits for the next (`:221-228`), so their order is not defined. Size: S.
- **P3 · Values allocate more than they need.** `src/base/Values.c:595` Each handle value copies its type's name, though handle types live until exit. Each table gets a string map with copied keys, even for one field (`:644-658`). `ECSILua_ToValue` (`src/base/Lua.c:197-229`) allocates a list of names for each nested table, then reads each field again. Size: M.
- **P3 · Lookups cost more as plugins grow.** `src/runtime/Services.c:2843-2864` `ECSIFfi_CallsLua` reads every function of every plugin for each wrapper, and `ECSIText_Add` (`:274-288`) copies the whole text on each add, which is quadratic for ui's definitions. Keep a flag per plugin, and grow the text with a capacity. Size: S.
- **P3 · No example forgets a handle, or disables a plugin while another keeps its callback.** c12_sketch frees a handle while Lua holds it, with `ECSHandle_Free`, but nothing in OpenECS-examples calls `ECSHandle_Forget` or `ECSValue_SetHandle`, or disables a plugin while another keeps its callback. Add cases when those paths change. Size: M.

**Core: plugins and threads**

- **P3 · A worker's message is copied twice.** `src/app/Workers.c:103-127` Encoding makes a Lua string that is copied into the message, and receiving copies it into another string before decoding (`:154-156`). One reused `string.buffer` per state copies once and decodes in place. The inbox also shifts with `arrdel(inbox, 0)` (`:326`). Size: S.
- **P3 · Each plugin's start walks its whole folder, even with reloading off.** `src/runtime/Plugins.c:704` `ECSIPlugin_NewestChange` reads every file's time (`:389-420`). Take it only when `ecs.reloadPlugins` is on. Size: S.
- **P3 · The profile makes its maps again each second.** `src/base/Profile.c:469` With the profile on, the plugins', panels' and functions' maps and their copied names are freed each second. Keep them and zero their counts. Size: S.
- **P3 · No example disables a plugin during its background work.** c13_workers disables its plugin while its workers count, but c12_sketch's export, which runs with `ECS_RunInBackground`, starts from a file dialog that a test cannot answer, so no test disables sketch_c during one. A worker's script that fails, a dialog from a worker's `message`, and a plugin whose start fails after it started work are untested too. Size: M.

**Core: interface**

- **P3 · Each frame of an OS window declares its whole interface again.** `src/interface/Window.c:2042-2046` A panel that animates makes the title bar, tabs and hint again on each frame. Measured, with a panel that draws on each frame beside seven still ones: declaring the interface takes 21.8 µs of a frame of 2662 µs, and composing the frame in the software renderer 1434 µs; the frames of three runs spread over 25 µs. Keeping Clay's commands would gain at most the 21.8 µs, within that spread, so it was not done. Size: M.
- **P3 · The title bar's close mark changes the shared font's size each frame.** `src/interface/Window.c:894` It draws at 1.4 times the font size, and `TTF_SetFontSize` is called on the one `WINDOW.font` (`:251`, `:1163`, `:2763`). Give the large size its own copy of the font. Not measured. Size: S.
- **P3 · The list of drawn tabs is freed each frame.** `src/interface/Window.c:1295` `arrfree` then `arrput` (`:956`); `arrsetlen(tabs, 0)` keeps its room, as `ECSIWindow_Forget` does (`:481`). Size: S.
- **P3 · Hover focus reads its setting by name on each pointer move.** `src/interface/Input.c:847` Keep it in a flag that the setting's change updates, as Keys does for `ecs.prefix`. Size: S.
- **P3 · Finding a panel's root walks every tree, several times a frame.** `src/interface/Layout.c:1640` `ECSILayout_RootOf` goes through `ECSILayout_Locate` (`:226-249`) for the interface, each popup, and each pointer move while a button is held. Keep a group pointer on each panel. Size: M.
- **P3 · Window.c holds five modules.** `src/interface/Window.c:139-211` Its 2948 lines, against 2303 for the next largest module, hold the OS windows, and also the drag of panels and drop zones (`:458-730`, `:2384-2590`), the Clay declarations (`:732-1304`), the popups' views (`:1623-1848`), the title bar and hit tests, and the menus' geometry (`:2631-2765`). Move each to its own file with its part of the `WINDOW` struct; Window.c keeps the OS windows, renderers and frame pacing. The parts call each other, so three modules in an order avoid a cycle (DESIGN 1.5): Drag, then View with every Clay declaration, then Window. The owner leaves it until a change needs it: it causes no bug, and splitting it risks the drag and the menus. Size: L.

**std: ui, with draw**

- **P3 · A C panel's elements are copied three or four times on each draw.** `std/plugins/ui/header.h:397` The value tree is made and freed each draw, converted to Lua tables, copied again by `build` (`init.lua`), and once more by `element`. Measured with c3_ui's panels, a hover each draw: the C panel's draw takes 493.4 µs and the Lua twin's 400.8 µs, and `build` 77 µs of the difference, or 28 µs when it runs in a loop. Keeping the callbacks by panel and id, and giving `element` the description's props as they are where nothing changes them, took it to 493.6 µs: no gain, within the runs' spread of 43 µs, so it was not done. A Lua panel may keep its description and show it again, as s19_markdown does, so `build` cannot change the given props in place. Size: M.
- **P3 · draw wraps the surface in an SDL surface and lays out the text again for each text.** `std/plugins/draw/Draw.c:898-917` Measured: `draw.text` takes 1.7 µs for "Remove" and 13.3 µs for 62 characters, while measuring those 62 takes 0.11 µs, so the glyphs' blending takes the time and a cache of `TTF_Text` would gain little. Keep one wrapped SDL surface per pixels surface, for text and images (`:660-686`). Size: S.
- **P3 · A long table is built whole on each show.** `std/plugins/ui/init.lua` `elements.table` A list and a tree build only the items in view (std DESIGN 5), but a table builds every row: it is a list inside, so it could take `count` and `first` the same way, with `ui.range`. Profiler's table is short; do it when a tool shows a long one. Size: S.
- **P3 · init.lua is one file of 5263 lines.** `std/plugins/ui/init.lua` Three parts stand alone: the recording, comparing and replaying of draw calls (`:180-750`), the popups of dropdowns and the colour picker (`:2843-3468`), and descriptions from C (`:4773-4923`). A plugin may `require` its own modules (DESIGN 9.6); keep layout, paint and events together, as they share state. Size: M.

**std: other plugins**

- **P3 · textgrid moves the whole grid for each line it scrolls.** `std/plugins/textgrid/TextGrid.c:166` Each line past the bottom moves every other row: 190 KB on a grid of 200 by 60. Keep the rows in a ring with a first row. Not measured. Size: M.
- **P3 · parse and net copy and allocate on each call.** `std/plugins/parse/Text.c:683` CSV builds each field a byte at a time, then copies it twice (`Parse.c:163`); each JSON string is copied (`Json.c:53`) and writes copy their output twice (`Json.c:225-227`, `Parse.c:55`); net allocates its most on each `receive` (`std/plugins/net/Net.c:592`) and copies each datagram (`:924`). Keep one scratch array per plugin and a receive buffer per connection. Size: S.
- **P3 · console shifts all its entries on each add past the limit.** `std/plugins/console/init.lua` `add` runs `table.remove(entries, 1)` once the limit is reached. Keep the entries in a ring. Size: S.
- **P3 · profiler formats its table again on each draw.** `std/plugins/profiler/init.lua:351` Its rows and graph change every half second, in `read()`, but each draw makes them again (`:93-115`, `:139-158`). Make them in `read()`. Size: S.
- **P3 · web's queues shift on each message.** `std/plugins/web/Web.c:799` `arrdel(inbox, 0)` and `arrdel(outbox, 0)` (`:187`) move the whole queue; read from a head. Size: S.
- **P3 · Their examples miss failure paths.** s3_network has no peer that closes or untrusted certificate; s1_terminal no scrolling past the last row or `put`; and fs's `overflow` event is untested. Size: M.
