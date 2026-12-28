# OpenECS Design: Settings, presets, sessions, errors, memory, and files

Part of [OpenECS Design](../DESIGN.md). Principles and section map are in [DESIGN.md](../DESIGN.md); user guide is in [GUIDE.md](../GUIDE.md).

## 12. Settings

Settings come in five layers, each above the ones before it: the defaults of the core's settings file and of the plugins, the preset, the user's settings file for every tool, the user's settings file for this tool, and what a plugin sets for the run only, which no file keeps. Settings have types, and numbers have limits, so a wrong value in a file is reported and the default used. Settings of plugins that are not loaded are kept. The user's files can also name extra plugins to load, such as the user's own Lua scripts. The settings window changes the user's files, which the user can also edit by hand; the window rewrites them, so comments are not kept.

### 12.1 Declaring

- Plugins declare settings with a name, a type, a default and a description (and optionally `hidden = true` for internal run-only settings kept out of the settings window): `ECSSetting_Declare(plugin, &desc)`. In C the description has a field for the default of each plain type, and `defaultValue`, a value (10.3), for any type, also a list or a table, which starts empty without one. The core declares its own with a name, a type and a description; their defaults are in the core's settings file. Owners are told when their settings change: the description's `Changed` function runs after the queued events (3.1, step 4), and only when the value in effect really changed. Then the core emits `ecs.settingChanged` with the setting's full name, so any plugin can follow a setting it does not own, such as `ecs.font`.
- Types: `bool`, `integer`, `number`, `string`, `choice` (one of a list), `key` (a key combination, 7.3), `color` (`"#RRGGBB"` or `"#RRGGBBAA"`, 5.2), `list`, `table`, `path` (a text that names a file, which the settings window lets the user choose with a file dialog) and `folder` (a text that names a folder, which the settings window lets the user choose with a folder dialog). A value must have its setting's type: a `key` must read as a key combination, and a `color` as a colour.
- An `integer` or a `number` may have limits, `min` and `max`, of which either may be left open, and a `step`. A value outside the limits is not one that the setting takes, as one of another type is not: a file's is reported and skipped, `set` refuses it, and so is the declaration whose default is outside, also a default that is not given, which is 0. So nothing that a user types, drags or writes into a file leaves a tool unusable, such as a scale of 7, at which no panel has room for a control that takes it back. The core's numbers all have limits, at which a tool can still be used, and the plugins of OpenECS-std's too. So does the check of a setting (below). The `step` is what the settings window (12.5) changes the value by, and rounds to what the user gives there; a file may hold a value between two steps. In C, both limits are 0 for none, and `INFINITY` leaves a side open.
- A setting may have a check of its owner's, for what a type cannot say, such as whether a path names a font: `Check` in C, which gives whether the setting takes a value and why not, and `check` in Lua, which gives true, or false or a text that says why not. It runs after the core's own rules, for each value that a file or `set` gives, but not for the default, which is the owner's word. A value that it refuses is treated as one outside the limits: a file's is reported and skipped, so the value of a layer below applies, and `set` leaves the setting as it was and gives why. `ecs.font` and `draw.monoFont` have one, so a tool whose font is gone starts, in the default font. A check says what is true when it runs: a file that goes away later changes nothing until the setting is read again. A session keeps a value that only a check refuses, as its cause may be gone at the next start. A check that sets or declares a setting is a misuse.
- The core's settings hold the core's choices of look and behaviour: the prefix (7.5), focus and vsync, whether services' failures are logged, whether the session is kept (13.4), whether plugins reload and how often (9.11), whether the time is measured (3.5), the window's starting size (`ecs.windowWidth`, 1280, and `ecs.windowHeight`, 800, in layout units), font and scale (5.1), the theme and colours (12.4), the title bar, its height, menus and buttons (6.11), the sizes of tab rows, dividers and grips, the distances that start drags and drops, and the reopen limit. The core's settings file names each, with what it does. The core declares them in the order that the settings window lists them: what most users look for first, the theme, the font and the scale, and the colours, which are many, last.
- The main window opens at `ecs.windowWidth` by `ecs.windowHeight` layout units, so at `ecs.scale` times as many pixels, and shows as much at each scale. It is no larger than the part of the first display that the system's bars leave free, when SDL knows it (`SDL_GetDisplayUsableBounds`); a frame that the system draws, without `ecs.titleBar`, comes on top of it. Pop-out windows open the same way (6.10). A change of the scale while the tool runs leaves the windows as large as they are.
- The core's settings file is `resources/settings.lua` next to the executable, in the format of the user's file (12.3). It is part of the defaults layer (12), the only place that gives the core's settings their defaults, and holds the core's default keys (7.8). OpenECS does not start if the file cannot be read, or if it gives a core setting no value of its type. Its `ecs.prefix` must be a key combination, because a prefix that cannot be read falls back to it.
- `ECSSetting_Get(name)` returns the value in effect as a value (10.3). It comes from the highest layer that sets the setting with a value of its type; otherwise it is the default. A value that the setting does not take, of another type, outside its limits or not among its choices, is reported with its file and skipped. It is reported once for each layer, though a change of the setting, or of the theme, finds its value again. A session that is saved leaves such values out of its settings (13.2); a settings file keeps them until the user changes it, as the core writes the user's file only when a setting is set and keeps its other fields.
- A name's owner is the text before its first dot: `ecs` for the core, or a plugin. Once the plugins are loaded, a setting in a file that is not declared is reported with its file if its owner runs: the core, or a plugin that loaded and did not fail. So a misspelt name is noticed. The setting is kept (0.6).

### 12.2 Interface

- `get(name)`, `set(name, value)` and `setForTool(name, value)` (write the user's settings files), `list()` (every declared setting, in the order they were declared) and `explain(name)`: the setting's description with its default and its limits, the value in effect, the layer it came from (`default`, `theme`, `preset`, `user`, the user's file for every tool, `tool`, the one for this tool, or `run`), what each layer says, and `refused`, why a value of a layer above is not in effect, when the setting does not take it (12.1). `set` gives nothing and why when it refuses a value, such as "it must be a number from 0.5 to 4". An explanation is the description that declared the setting plus where its value comes from, so `ecs.SettingExplanation` extends `ecs.SettingDesc` in `ecs.lua`. In C: `ECSSetting_Get`, `ECSSetting_Set`, `ECSSetting_SetForTool`, `ECSSetting_List` and `ECSSetting_Explain`; lists and explanations are values.
- `set` is for every tool, so it changes the file for every tool; but a setting that the tool's file has is changed there, as that file wins, so the new value is always in effect. `set` with nil takes the setting out of both files, so the value of the layers below the user's applies: the preset's, the theme's or the default. `setForTool` changes the tool's file, and with nil takes the setting out of it alone. A change rewrites the whole file (13.4), so comments in it are not kept, and makes the tool's folder if it is not there. An explanation's `file` is the file that gives the value. Without a folder for OpenECS, as in a test, the change lasts until the program exits. So it does when the file is there but cannot be read: the file is reported and never written over, so the user corrects it and loses nothing.
- `setForRun(name, value)`, in C `ECSSetting_SetForRun`, sets a setting in the run's layer, above the user's files, which no file keeps: a plugin shows a state with it, such as an editor that tints `ecs.colorFrame` while a game plays, and the user's own value comes back when it sets nil, or when the program exits. An explanation names its layer `run`.
- The settings window uses `list`, `explain`, `set` and `setForTool` (12.5).

### 12.3 User files

The user's settings are in two files of the same format (16): `settings.lua` in OpenECS's folder, for every tool, and `settings.lua` in the tool's folder, for the tool, which wins over the first. Each is a layer of its own (12), so its settings, its `keys` (7.8) and its `themes` (12.4) stand above the first's. A field whose name has a dot is a setting.

```lua
-- ~/.local/share/OpenECS/settings.lua: for every tool
return {
  ["ecs.focus"] = "hover",
  keys = { ["Ctrl+Alt+T"] = "terminal.open", prefix = { Q = false } }, -- keys for every tool (7.8)
  plugins = { "my-scripts" },                                         -- extra plugins for every tool
}

-- ~/.local/share/OpenECS/tools/org.example.Paint/settings.lua: for the tool Paint
return {
  ["canvas.grid"] = false,
  keys = { ["canvas.view"] = { G = "canvas.grid" } },
}
```

- Like the user's files, the core's settings file can name `plugins` that every tool loads. The shipped file names `settings`, the settings window (12.5), `keys`, the key list, which also lists the keys after the prefix (7.5), `panels`, the list of panel types (12.6), `plugins`, the list of plugins (12.7), `launcher`, the list of presets and sessions (13.8), so every tool can go to another one, `profiler`, and `history`, which undoes and redoes the changes of the panels that keep a history. Each gives its own function a key after the prefix, and its panels are in the menu Panel (6.8, 7.8); history binds its own keys for the whole tool, and adds Undo and Redo to the menu Edit (4.7). The file names no plugin's function.

### 12.4 Themes

- A theme is a named set of settings, usually the core's colours. The core's settings file holds these, in its `themes` table; a preset and the user's settings file can add to them, or add themes:

  | Theme               | Is                                                                                  |
  | ------------------- | ----------------------------------------------------------------------------------- |
  | `dark`, `light`     | Plain greys with a blue accent: what `system` chooses from.                         |
  | `deepDark`          | Dark, with black behind the panels, for a dark room or a screen whose black is off. |
  | `highContrastDark`  | White text on black, light frames and a yellow accent, each text at least 7 to 1.   |
  | `highContrastLight` | Black text on white, dark frames and a dark blue accent, each text at least 7 to 1. |
  | `midnight`          | Dark, with navy greys and a light blue accent.                                      |
  | `ember`             | Dark, with warm brown greys and an orange accent.                                   |
  | `forest`            | Dark, with green greys and a green accent.                                          |
  | `paper`             | Light, with warm, paper-like greys and a brown accent.                              |
  | `sakura`            | Dark, with plum greys and a pink accent.                                            |
  | `peony`             | Light, with blush greys and a magenta accent.                                       |

- The setting `ecs.theme` chooses one: `system`, the default, follows the system's light or dark mode (`SDL_GetSystemTheme`) and changes with it, between `dark` and `light`; any theme's name chooses that theme. Its choices are `system`, then every theme of the settings files, by name, so a theme that the user's file adds is chosen as the core's are. A system that does not say, or a name that no theme has, gets the theme that `system` would.
- The chosen theme is a layer of its own, between the defaults and the preset: a preset or the user can still set a colour, and it wins over every theme.
- Plugins name a colour of the theme by its name, such as `"accent"` (5.2), so they follow the theme too.
- The theme's colours have these jobs, which the core and the standard plugins keep, so a tool's parts look alike:

  | Colour                           | Is                                                                                                                          |
  | -------------------------------- | --------------------------------------------------------------------------------------------------------------------------- |
  | `background`                     | The title bar, and the room between panels.                                                                                 |
  | `frame`                          | The line around each group, menu and field, and between the parts of a view.                                                |
  | `tabRow`, `tab`, `tabShown`      | Tab rows and the headers inside panels; the tabs that are not shown; the shown tab, which holds `text` alone.               |
  | `panel`                          | What a panel's view is drawn on.                                                                                            |
  | `card`                           | Raised cards and sections, such as a folding group of settings, a subtle step from `panel` in both dark and light themes.   |
  | `field`                          | What the user types into or sets: fields, check boxes, and the tracks of sliders and scroll bars.                           |
  | `button`, `buttonHover`          | Buttons and the other controls that are clicked, and one under the pointer, a shade of `accent`.                            |
  | `hover`                          | A row, item or menu entry under the pointer, halfway from `panel` to `selected`.                                            |
  | `selected`                       | The chosen item, menu entry or text, a shade of `accent` about as light as `panel`.                                         |
  | `accent`                         | The focus, links, keys, headings and what is on, such as a pressed button.                                                  |
  | `text`, `textDim`                | Text, and text of less weight, such as notes and keys.                                                                      |
  | `overlay`, `drop`, `placeholder` | Menus, grips and tooltips; the place where a dragged panel lands; a panel whose type is missing or that failed.             |
  | `error`, `warning`               | Errors, such as a line of the log or a value that is not valid, and warnings.                                               |
  | `info`                           | Information, such as a line of the log that tells what happened: a blue, apart from the accent of a theme that is not blue. |

- `dark` and `light` keep one order of greys, so areas, headers and controls stand apart without lines: `background` is the darkest, then `tabRow`, then `panel`. `field` is darker than `panel` in the dark theme and lighter in the light one, so what the user types stands out, and `button` is lighter than `panel` in both. The greys have no tint, and `accent` is a blue. `selected` is a shade of it about as light as `panel`: a chosen row stands out by its hue, so its notes, links and errors stay readable. `tabShown` is a shade further from `panel`, so the shown tab of every group stands out from the others. The other themes keep these jobs and tint their greys.
- Every text can be read on what panels and menus draw behind it, in every theme: `text`, `textDim`, `accent`, `error`, `warning` and `info` have a contrast of at least 4.5 to 1 on `panel`, `card`, `field`, `overlay`, `hover` and `selected`, and of at least 7 to 1 in the two themes of high contrast. `text` and `textDim` have as much on `background`, where the title bar shows its menus and its hint. `text` has at least 7 to 1 on `panel`, and 4.5 to 1 on `tabShown`, `button` and `buttonHover`. The examples' test of the themes checks each one.
- The interface is dense, as an editor's is: the font is 13 layout units, a tab row 24 and the title bar 28, and a control is a line of text with 3 units above and below it, so a list shows many rows.

### 12.5 The settings window

The settings window is the first-party Lua plugin `settings`, in OpenECS-std (17.7). Its design is in [OpenECS-std DESIGN.md](https://github.com/omerfuyar/OpenECS-std/blob/dev/docs/DESIGN.md), in the section The settings window.

### 12.6 The panel list

The panel list is the first-party Lua plugin `panels`, in OpenECS-std (17.7). It lists the panel types of the tool by plugin, from `ECSPanelType_List` (`ecs.panel.listTypes` in Lua), and opens the one the user chooses. It also gives the spacer, a plain panel that fills a place in the layout. Its design is in [OpenECS-std DESIGN.md](https://github.com/omerfuyar/OpenECS-std/blob/dev/docs/DESIGN.md), in the section The panel list.

### 12.7 The plugin list

The plugin list is the first-party Lua plugin `plugins`, in OpenECS-std (17.7). It lists every plugin in the plugin folders with `ECSPlugins_List` (`ecs.plugins.list` in Lua), and enables or disables the one the user chooses (9.10). Its design is in [OpenECS-std DESIGN.md](https://github.com/omerfuyar/OpenECS-std/blob/dev/docs/DESIGN.md), in the section The plugin list.

## 13. Presets and sessions

- A **preset** is a hand-written Lua file that describes a tool: its identity, a name, an icon and an application id, so each tool is its own application on the desktop; the plugins it needs; settings and keys; and its workspaces and panels. A preset assembles the tool, so it may do what plugins may not, such as binding keys for the whole tool. It may use loops and conditions, but cannot call the core or plugins while it is read (11.2).
- A **session** has the format of a preset, and OpenECS writes it. A tool starts from its preset; with the setting that keeps sessions, off by default, OpenECS saves the session when the user quits and restores it the next time. Nothing is saved while OpenECS runs. The user can save a session to a file and open it later. A session names its preset: when it opens, the preset gives the tool's settings, keys and the rest again, and the session keeps what the user made (13.5).
- Applying a session destroys nothing it cannot understand: a missing panel type gets a placeholder that keeps the panel's saved state, and one bad panel does not stop the rest. Each panel type and plugin owns its state's format, with a version, and is told which version it reads.

### 13.1 Format

Presets and sessions share one format: a Lua file that returns a table.

### 13.2 Fields

```lua
return {
  format = 5,                                -- version of this file format
  name = "paint",
  version = "1.0.0",
  app = { id = "org.example.Paint", name = "Paint", icon = "paint.png",
          categories = { "Graphics" }, mimeTypes = { "image/png" } },  -- the tool's desktop entry (13.9)
  depends = { canvas = "1.2", palette = "1.0" },
  pluginsDir = "plugins",                    -- optional extra plugin directory
  open = "canvas.open",                      -- receives files from the command line
  settings = { ["canvas.grid"] = true },
  themes = { canvas = { ["ecs.colorAccent"] = "#4C8BF5" } }, -- named themes added by the tool (12.4)
  keys = { ["Ctrl+N"] = "canvas.new" },      -- keys for the whole tool (7.8)
  menus = { "File", "Edit", "Panel", "Window" }, -- the title bar's menus, in order (6.11)
  workspaces = {
    { name = "drawing",
      windows = {                            -- one layout tree per OS window: the main window first, then pop-out windows
        { split = "horizontal",
          { size = 240, panels = { { type = "palette.view" } } },
          { share = 1,  panels = { { type = "canvas.view", state = { document = 1 } } } },
        },
        { width = 300, height = 400, panels = { { type = "layers.view" } } },
      },
    },
  },
}
```

- `format`, `name`, `version`, `app` with its `id` and `name`, `depends` and `workspaces` are required. Every field is checked when the file is read: a missing or wrong field, or one the format does not know, stops the start with an error that names its path (9.3). A preset may also declare `themes` (12.4), which merges into `ecs.theme`'s choices before user overrides.
- A layout node is a split (`split` plus its children) or a group (`panels`, and optionally `shown` and `locked`). A split's child has a fixed `size` in layout units or a `share`.
- A workspace can have its own `keys`, a keys table (7.8).
- A panel's saved state is its `state` field, and the state's version is `stateVersion`.
- A panel's `id` that an earlier panel of the file has, or that is out of range, is reported, and the panel gets a new one. A new id is higher than every one that the file names, so a panel without one, such as one that the preset added since (13.5), takes none of a later panel's.
- Sessions also store each panel's `id`, each workspace's `focus` (a panel id), each group's `shown` panel and `maximized` mark, the `currentWorkspace`, `pluginState`: for each plugin's name, its `state` and `stateVersion`, and `preset`: the preset the session came from, by its name or its path (13.4).
- `enabled` and `disabled` are lists of plugins' names, which enabling and disabling plugins write (9.10).
- A plugin saves state of its own, apart from its panels', with the `SaveState` and `RestoreState` functions of its description (9.4). The state of a plugin that is not loaded stays in the session.
- The app id matches the name of the tool's `.desktop` file (13.9).
- `app.icon` is a path relative to the preset's folder. A session keeps its preset's, still relative to the preset's folder when it names its preset, and to its own folder when the preset cannot be read. A PNG icon is the icon of every OS window of the tool, which the taskbar and the window switcher show, and of its launcher's entry (13.9). An icon that is missing or not a PNG is logged, and the windows show the system's default icon. A Wayland compositor without the protocol for windows' icons shows the icon of the tool's desktop entry, if it has one. `app.categories` and `app.mimeTypes` are lists of texts for the tool's desktop entry (13.9).
- `menus` names the title bar's menus, in their order (6.11); the plugins fill them (4.7). Without it, they are File, Panel and Window.
- OpenECS reads formats 1 to 5, and writes format 5. Format 2 adds `app.categories` and `app.mimeTypes`, format 3 adds `enabled` and `disabled`, format 4 adds `preset`, and format 5 adds `menus`. The presets of the standard plugins and the examples name the format that OpenECS writes, as people copy them.
- A preset with `listed = false` is left out of the list of presets (13.7), as the launcher's own preset is.
- A preset's `hint` tells a new user what to try first, such as the keys to press. It names a function in braces for its key, as in `"{panels.open} opens another panel"`, so it stays right when the user moves the key (7.3). The title bar that OpenECS draws (6.11) shows it after the tool's menus and buttons, in dim text; one that does not fit slides. With the system's title bar, it does not show. A session takes it from its preset, as it takes the preset's other fields (13.5).

### 13.3 Applying a session

1. Read the file as data (11.2) and check its shape. An error names the path of the problem, for example `workspaces[1].windows[2]`.
2. Make sure the plugins it needs are active.
3. Restore each plugin's state, with its version.
4. Build the layout hidden, and create each panel with its saved state.
5. Show everything at once.

The core converts only layout data.

### 13.4 Saving

- Only data is written: numbers, strings, booleans and tables. Functions and reference cycles are an error.
- The writer is a short Lua function embedded in the executable. It uses `string.format("%q", x)`, so strings read back exactly. Numbers are written in the shortest form that reads back exactly.
- Named fields are read and written in the order of their names, so the same session always writes the same file.
- A session is written from the file it came from, with the current workspaces. So fields that the core does not use are kept.
- A session names its preset in `preset`: by its name, when `--preset` finds that file by the name (13.6), so it is found again when OpenECS moves, or else by its full path. It does not matter how the preset was opened: the launcher opens one by its path. A session that does not know its preset keeps the `preset` it was read with, or has none.
- `pluginsDir` is written as an absolute path, resolved from the preset's folder and the current folder, so a session opened from another folder, such as the launcher's, finds the preset's plugins.
- A file is written to a temporary file, then renamed over the old one, so it is never left half-written. Windows refuses the renaming while a program has either file open, as a virus scanner has each new file for a moment, so there it is tried again for up to half a second.
- A tool keeps one session, its last, in its folder (16). OpenECS has no folder of saved sessions, and no keys or dialogs that save or open one: a tool that wants named layouts makes them itself, such as with an entry of its title bar's menus.
- `ECSSession_Save(path)`, and in Lua `ecs.session.save(path)`, write the session to a file at any time. A tool that keeps a session for each of its documents, such as a project, writes it there, and opens it with `ECSSession_Open`.
- The core's setting `ecs.keepSession`, off by default, keeps the tool's session between runs: quitting saves it as the tool's last session, and the next start of the same tool opens it instead of the preset, with the preset's menus, keys and settings as the preset gives them then (13.5). The core reads the setting before it chooses what to open, and again when the tool quits. A last session that cannot be read, such as one of a newer format, is reported and renamed with `.unreadable` after its name, and the tool starts from its preset.
- A session names the version of the tool that wrote it: the preset's `version`, which it keeps (13.5). When the tool's last session is of another version than its preset now, the tool asks once, with a message box before its window opens, whether to keep the user's settings of the tool, its `settings.lua` in its folder; the settings for every tool are kept either way. It starts its layout from its preset, so a new version never carries an old one's layout, or its problems, silently. The last session is set aside as `session-<version>.lua`, with the old version in its name, and the tool's settings that the user does not keep as `settings-<version>.lua`; the next quit writes a session of the new version, so the question comes once. A system that cannot show the message box keeps the settings. The mark is in the last session, so a tool without `ecs.keepSession` is not asked: it starts from its preset anyway.

### 13.5 Opening a session or a preset

- `ECSSession_Open(path)`, and in Lua `ecs.session.open(path)`, open a session in place of the current one. They refuse a preset, which `ECSSession_OpenPreset` opens.
- `ECSSession_OpenPreset(nameOrPath)`, and in Lua `ecs.session.openPreset(nameOrPath)`, open a preset's tool in place of the current one. The name is looked up as `--preset` looks it up (13.6). The tool starts as at a start from the desktop: from its last session if `ecs.keepSession` is on and it has one (13.4).
- A file without a list of workspaces is reported, and nothing changes.
- A session that names its preset takes the preset's fields from the preset again, so a tool that changes its preset, such as its menus, shows the change in a kept session too. The session keeps what the user made: `workspaces`, with their panels, places, locks and the panels' saved state, `currentWorkspace`, `pluginState`, `enabled` and `disabled` (9.10). The preset gives every other field: its identity, `depends`, `pluginsDir`, `open`, `settings`, `keys` and `hint`. A workspace takes the `keys` of the preset's workspace of the same name; one that the preset does not have keeps its own. The user's own settings and keys stay above the preset's, in the user's settings file (12.3).
- A session also takes the panels and workspaces that its preset added since it was saved, so a tool's update shows its new panels in a kept layout. A saved session holds `presetPanels`: how many panels of each type each workspace of its preset had, by the workspace's name, which the core writes and the user never does. At the next start, a panel of a type that the preset's workspace holds more of than `presetPanels` counts is new: it goes after its nearest neighbour in the preset that the session's workspace holds, first a tab of its group there, then a panel before it, then one after it, each matched by type, as the first such panel of the session's workspace: as a tab, or, when it is alone in its group in the preset, such as a bar, as that group with its size, beside the neighbour's group in a split that goes the same way as the preset's; or into the workspace's first group if it holds none. A panel that the preset had then and the user closed stays closed, and the user's places, sizes, locks and states stay. A workspace of the preset that `presetPanels` does not name, and the session does not have, comes whole after the session's. A session saved without `presetPanels` counts its own panels in their place, so only what it lacks is new. Then the session saves the preset's counts as they are now. The limit, as it is now: a lone panel whose neighbour's split goes the other way becomes a tab, and nothing makes a new split; `ecs.layout.reset` gives the preset's places.
- A `preset` that is a name is looked up as `--preset` looks it up (13.6), and a path is relative to the session's folder, unless it is absolute. A session that names no preset, or whose preset is gone or cannot be read, opens as it was saved, with the preset's fields it kept; the second is reported.
- The core asks about unsaved work (4.5). When the dialog cannot be shown, the work is kept and nothing is opened.
- When the current pass of the main loop ends, OpenECS shuts down from step 2 of 2.4, so the tool's last session is saved if `ecs.keepSession` is on. Then the program replaces itself with `OpenECS --session FILE`, or `OpenECS --preset FILE` for a preset. So the identity, plugins and settings of the new tool apply as at a start.
- A test cannot open a session or a preset (17.5).

### 13.6 Command line

```
OpenECS [-p|--preset NAME|FILE] [-s|--session FILE] [-f|--fresh] [-n|--headless] [-l|--services] [-t|--test FILE] [-d|--definitions FOLDER] [-i|--install] [-u|--uninstall] [-c|--clean] [-y|--yes] [-v|--version] [-h|--help] [FILE...] [-x|--call FUNCTION [ARGUMENT...]]
```

- `--version` prints the version of OpenECS (19.1) and of the plugin API, and exits.
- `--help` prints the options, and exits.
- Each option has a short form of one letter. An argument that starts with `-` and is not an option, or an option without its value, is reported with the help, and OpenECS exits with status 2.
- The arguments are UTF-8 on every system. Windows gives a program's `main` its arguments in a code page that lacks most letters, so there SDL reads the command line and starts `main` with them.
- `--fresh` runs as on a new computer, for trying a tool and for reports: OpenECS's folder (16) is a new empty folder among the system's temporary files, `OpenECS-fresh-<random>/` in `$TMPDIR`, `%TEMP%` or `%TMP%`, else `/tmp`, which the run removes at quit, and when it cannot start. So the tool starts from its preset, with no settings, presets, plugins or data of the user's, and nothing that it keeps lasts; the real folder is never read or written. A session or preset that the run opens starts fresh too. `ECSApp_IsFresh`, in Lua `ecs.app.isFresh`, tells a plugin, so a plugin that keeps files elsewhere, such as in a project, neither reads nor writes them. A test is never fresh, as it has its own folders (17.5). A run that crashes leaves its folder for the system to clear.
- `--headless` runs the tool without windows, such as for a script or on a computer without a display, until a plugin quits it with `ECSApp_Quit` or the system ends it, as Ctrl+C in a terminal does.
  - Its plugins load, and their functions, timers, events, workers and background work run. It has no workspaces, so no panel is made, and no window, popup or menu opens. What would open a panel, a dialog, a session or a preset, or save the layout, gives `SHUResult_ErrPrivileges`, in Lua nil and why, and a warning in the log.
  - `ECSApp_IsHeadless`, in Lua `ecs.app.isHeadless`, tells a plugin, which then does what a script needs in place of what a user needs, such as writing to standard output. Standard output is the tool's own, as the log goes to standard error (14.4).
  - It may run beside the user's tool, so it leaves the tool's files to it. It starts from its preset, or from the session that `--session` names, never from the tool's last session, and saves none (13.4). It writes no log file (14.4), sets nothing aside after an update of the tool (13.4), and does not write the tool's entry of the system's launcher again (13.9). It reads the user's settings, as every start does. What such a run needs of the user's work is in the tool's data folder (16), or in the files that the command line names, not in a session.
  - SDL's offscreen video driver runs it, so it needs no display. Sound plays, and the GPU device is there for a plugin that needs it (5.5).
  - `--call`, `--services` and `--definitions` run headless too. A test never does, as panels are what it tests (17.5).
- `--call` calls a function that a plugin offers outside the tool (10.12), prints what it gives and exits, so a script uses a tool as its user does: `OpenECS --preset todo --call todo.add "Buy milk" true`.
  - What follows the function's name is its arguments, in their order, also what starts with `-`; so the options and the files come before. Files are opened first. The function's plugin, which its name names, is loaded if the tool does not load it.
  - An argument is read by its parameter's type. A text, a number, a colour, `true` and `false` are written as they are. A table is written as in a preset, `'{ done = true }'`, and is read as data is (11.2). For a `value`, a number, `true`, `false`, `nil` and a text in quotes are read as in a preset too, and anything else is a text as it is, such as a date. A `string<path>` starts at the current folder, as an option's path does. A `buffer` is the path of a file, or `-` for the standard input, as a command line holds no bytes.
  - What the function gives goes to standard output: a text as it is, which ends its line, and anything else as a preset writes it, on one line, so `{ done = true }` for a table; several results are a table by their names; nothing is printed for nil. A function that gives only a `buffer` prints its bytes, and nothing more.
  - The exit status is 0 when the function worked, 1 when it failed, and 2 when the call itself is wrong, such as an argument that is left out, so the function did not run. Why goes to standard error, where the log of such a run holds only warnings and errors (14.4).
  - The call is made once the tool has started (2.3), and the run ends with it, also when the function's work ends later (10.12). A tool that quits first ends the call as a failure.
  - PowerShell and an interactive `cmd.exe` do not wait for a release on Windows, which is a GUI program (14.4), unless they read what it prints, as `$number = OpenECS ... --call ...` does.
- `--services` lists the functions that the tool's plugins offer, for a person who writes a call, and exits: what is written after each name, what the function does, each argument with its type and what it is, and what the call prints. An argument in brackets may be left out.
- `--test` runs a test (17.5).
- `--definitions` writes the definition files of the functions of every plugin it finds, and exits (10.10).
- `--install` adds the preset's tool to the system's application launcher, and `--uninstall` removes it; both exit without starting the tool (13.9).
- `--clean` removes everything that OpenECS keeps on the computer, and exits: its folder (16), with every tool's sessions, settings and data, the user's presets and plugins, and the log, and the entries in the system's launcher of every tool that a preset of the presets folders, or one that was opened from another folder (13.7), makes, with, on Windows, the tools' icon files in `%LOCALAPPDATA%\OpenECS\`. It asks once first, in a message box with Remove and Cancel; `--yes` answers it, as a script or a system without a display needs. A link in the folder, such as a plugin's folder linked from elsewhere, is removed, and what it points at stays. The user's projects and files elsewhere are never touched. A tool that was installed from a preset outside the presets folders and never opened keeps its entry, which its `--uninstall` removes.
- Without `--preset` and `--session`, OpenECS starts with the preset `launcher` (13.8).
- A preset's name is looked up in the user's presets, then in the first-party presets (16). A name that has a `/` or ends with `.lua` is a path.
- A session's identity, which its own preset gives (13.5), wins over the preset's, so the session is saved again as the last session of its own tool, if `ecs.keepSession` is on.
- Files are passed to the function that the preset or session names in `open`, each with its full path (16): a relative path starts at the current folder, as those of the options do. The function's signature is `void(string)`. It is called once for each file, in order, once the session is built (2.3). Without an `open` function, the files are reported and not opened.
- A tool's `.desktop` file runs, for example, `OpenECS --preset paint %F` (13.9).

### 13.7 The list of presets

- `ECSSession_ListPresets(&list)`, and in Lua `ecs.session.listPresets()`, list the presets that `--preset` finds by name (13.6). A name in both folders is listed once, from the user's presets.
- A preset in another folder is in the list too once its tool was opened, by `--preset`, a session or `openPreset`, so the launcher shows a tool wherever its preset is. Chosen by the owner on 2026-12-25, over listing only the tools that keep a last session (13.4), which few do.
- For that, a tool that starts writes when into `opened.lua` in OpenECS's folder (16): a table of a time by preset, each named as a session names it, by its name when `--preset` finds it so, and else by its full path. A preset with `listed = false`, a headless run (13.6) and a tool that does not start write nothing. The file is read again before each change, as every tool writes it; of two tools that start at the same moment, the list may miss one until its next start.
- A preset whose file is gone is left out while it is, and stays in `opened.lua`, as its drive may come back.
- `ECSSession_ForgetPreset(nameOrPath)`, and in Lua `ecs.session.forgetPreset(nameOrPath)`, take a preset out of `opened.lua`: one that no name finds leaves the list until it is opened again. Its files, and its tool's settings, session and data, stay.
- The list is sorted by name. Each entry is a table:

  | Field              | Holds                                                                                    |
  | ------------------ | ---------------------------------------------------------------------------------------- |
  | `name`             | What `--preset` takes: the file's name without `.lua`, or its path if no name finds it.   |
  | `path`             | The file's path.                                                                         |
  | `appID`, `appName` | The tool's identity (13.2).                                                              |
  | `lastUsed`         | When its tool was opened last, in seconds since 1970. Missing if it was not.             |

- A file that cannot be read is reported and left out, and so is a preset with `listed = false`.
- A test lists the first-party presets, those of the folder that its `presets` field names, and those that its `opened` field gives (17.5), which its own preset joins at its start. What it opens or forgets stays in memory. Without `opened`, no entry has `lastUsed`.

### 13.8 The launcher

When the command line names no preset and no session, OpenECS starts with the first-party preset `launcher`. Every tool loads the plugin `launcher` too (12.3), and `launcher.open`, the core prefix and `/` by default, opens its list in any tool. The preset and its plugin `launcher` are in OpenECS-std (17.7); their design is in [OpenECS-std DESIGN.md](https://github.com/omerfuyar/OpenECS-std/blob/dev/docs/DESIGN.md), in the section The launcher.

### 13.9 Desktop entries

- `OpenECS --preset paint --install` writes the tool's desktop entry, so the system's launcher lists the tool, and offers it in "Open with" for the file types its `open` function takes. Without `--preset`, it installs the launcher (13.8). `--uninstall` removes the entry.
- A running tool does the same with the core's function `ecs.app.toggleLauncher`, the last entry of the title bar's menu Window (6.11). It adds the tool when it is not in the launcher, and removes it when it is, so its label says which it would do: Add to launcher, or Remove from launcher. A core module above the menus gives such a label with `ECSIMenus_SetLabelOf`, as Maximize and Lock say Restore and Unlock. It adds the preset the tool started from, or the preset its session names; a session that names none has nothing to add. A test changes no launcher.
- An installed tool writes its entry again each time it starts, silently, with the program that runs now. So a tool whose program moved, or was unpacked anew, such as a new release, fixes its entry by starting once.
- The entry is `$XDG_DATA_HOME/applications/<app id>.desktop` (default `~/.local/share`), as the Desktop Entry specification says. It holds:

  | Key              | From the preset                                                                                                |
  | ---------------- | -------------------------------------------------------------------------------------------------------------- |
  | `Name`           | `app.name`                                                                                                     |
  | `Comment`        | `hint`, if it has one that names no function in braces: only the running tool knows their keys (7.3)           |
  | `Icon`           | the full path of `app.icon`, if it has one                                                                     |
  | `Exec`           | the full path of the program, `--preset` with the preset's name, or its full path if a path named it, and `%F` |
  | `StartupWMClass` | `app.id`, so the launcher matches the tool's windows to its entry                                              |
  | `Categories`     | `app.categories`, such as `{ "Graphics" }`                                                                     |
  | `MimeType`       | `app.mimeTypes`, such as `{ "image/png" }`                                                                     |

- A preset that its name finds is named by it, as in a session (13.4), so it stays found when the program moves; the entry names the program by its full path, which the next start writes again.
- On Windows, `--install` writes a shortcut in the Start menu's programs, `<app name>.lnk`, without the characters a file name cannot hold. It runs the program with `--preset` as `Exec` does, starts in the program's folder, and has the hint as its description, as `Comment` has it, and `app.id` as its AppUserModelID. The program gives itself the same id when it starts, so the taskbar groups the tool's windows under the shortcut, as SDL's notifications use that id too.
- A PNG `app.icon` becomes the icon file `%LOCALAPPDATA%\OpenECS\icons\<app id>.ico`, which holds the PNG as it is, as shortcuts take no PNG; another kind of image leaves the tool without an icon.
- For "Open with", it registers the class `OpenECS.<app id>` in the user's classes in the registry, whose command opens a file with the tool, and adds the class to the `OpenWithProgids` of each file extension whose content type in the registry is one of `app.mimeTypes`, such as `.jpg` and `.jpeg` for `image/jpeg`.
- `--uninstall` removes the shortcut, the class, its places in "Open with" and the icon file.

## 14. Errors and logging

### 14.1 Error reports

- A native plugin that crashes takes the program down. This cannot be prevented and is accepted.
- An error report holds the plugin, the type of error, a message and, for Lua, a stack trace. It goes to the log. The user sees it where it applies: a faulted panel shows it; a plugin that is missing or fails appears in the log as an error, the program goes on, and the panels of a plugin that did not load show placeholders (4.4). A manifest or preset whose structure is wrong stops the start instead (9.3).
- A message dialog is used only when start-up fails. It names the step, the file it read, the last error that was logged, and where the log file is. The log file opens before the preset is read, so it holds the reason.

### 14.2 Policies

| Situation                                                                                                                                                                                                                     | What happens                                                                                                                                                                                                                                                                                                      |
| ----------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------- | ----------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------- |
| Manifest unreadable or invalid                                                                                                                                                                                                | The plugin is skipped and reported, and so are its dependents.                                                                                                                                                                                                                                                    |
| Missing dependency or version mismatch                                                                                                                                                                                        | The plugin and its dependents are skipped and reported. The report names what needs the plugin (a plugin, the preset, a session or the user's settings) and, for a missing plugin, each path that was looked in.                                                                                                  |
| Dependency cycle                                                                                                                                                                                                              | The plugins in the cycle are skipped and reported.                                                                                                                                                                                                                                                                |
| Plugin API version mismatch                                                                                                                                                                                                   | The plugin is refused before any of its code runs.                                                                                                                                                                                                                                                                |
| `ECSPlugin_Init` or the plugin's Lua file fails                                                                                                                                                                               | The plugin is marked failed and its registrations are removed. Plugins that depend on it are skipped and reported.                                                                                                                                                                                                |
| A panel callback raises an error                                                                                                                                                                                              | The panel becomes a faulted placeholder, whose card shows the error. Restart (`ecs.panel.restart`), on the card and in the panel's menu, recreates the panel in place from its last saved state: the state the session last saved, or the one it was created with. What the panel's code asked for, such as its controls, the data it accepts, the pointer's shape and its lock (4.6), is forgotten, and its new code asks again. |
| A panel's texture or pixels cannot be made                                                                                                                                                                                    | The panel becomes a faulted placeholder, as above, so it is not tried again in every frame. The log has the reason.                                                                                                                                                                                               |
| The file that `ecs.font` names is gone, or is no font                                                                                                                                                                         | The setting's check refuses it: with a file's value, the default font is used, with a warning; a change leaves the font as it was, and the settings window says why (12.1).                                                                                                                                                                                                               |
| A plugin callback (timer, event handler) raises an error                                                                                                                                                                      | The error is reported. Repeats of the same error are counted, not reported again.                                                                                                                                                                                                                                 |
| A panel's callback, or a popup of the panel, misuses a function (1.4)                                                                                                                                                         | When the callback returns, the panel becomes a faulted placeholder that shows the misuse, as for a panel callback that raises an error.                                                                                                                                                                           |
| A plugin's `Init` or Lua file misuses a function                                                                                                                                                                              | The plugin fails, as when its `Init` fails.                                                                                                                                                                                                                                                                       |
| Any other callback of a plugin misuses a function: `RestoreState`, a timer, an event handler, a setting's `changed`, work in the background or its `done`, a dialog's `done`, a worker, a key's or the preset's open function, a callback that another plugin kept (10.4) | The plugin is disabled at the end of the pass, with the plugins that depend on it (9.10). Its panels become placeholders that keep their state and show the misuse.                                                                                                                                               |
| A plugin's `Destroy` or `SaveState`, a handle type's `Destroy` or a panel's `Destroy` misuses a function                                                                                                                      | The misuse is reported. The plugin or the panel is going away already.                                                                                                                                                                                                                                            |
| A call from outside the tool misuses a function (10.12)                                                                                                                                                                       | The call fails with what the check says. No plugin is disabled.                                                                                                                                                                                                                                                   |
| Problems while restoring a session                                                                                                                                                                                            | See 13.3.                                                                                                                                                                                                                                                                                                         |

- **Callbacks inside callbacks.** A misuse is the innermost callback's: when a plugin's function opens another plugin's panel, whose code misuses something, the panel becomes a placeholder, and the function goes on. So does a plugin that calls a callback which another one gave it to keep, such as one that tells that a picture is read: the misuse is the other plugin's. Where one Lua plugin calls another's callback, which is a plain Lua call (10.4), the misuse is of the callback that runs.
- **The card.** A placeholder shows a card in the panel's place: what happened (Panel failed, Plugin disabled or Missing panel type), the panel's type, and why, wrapped to the panel's width, a long word too. Below them are buttons for what can be done, each with the keys that do the same: Restart when the panel failed, and Close, dimmed in a locked group. They are one below the other in a panel too narrow for both, and a long error is cut off above them, so they always show. A button wider than the card is cut off at the card's edge, also for the pointer. A right click on the card opens the panel's menu (6.8), as on its tab. The card has the colour `ecs.colorPlaceholder`, but `ecs.colorPanel` when the user disabled the plugin, as nothing failed.

### 14.3 Error convention

- Errors follow 1.4, and services' errors 10.8.
- The core logs the details of each of its own failures, so a result code needs no message.
- A misuse is logged as an error, in the name of the plugin whose callback made it, with what the check says and, when Lua made the call, the Lua stack trace. A test fails on it (17.5).

### 14.4 Logging

- Levels: error, warning, info and debug. Debug builds show every level; other builds show info and above, and a run for `--call` or `--services` only warnings and errors, so in a terminal what it prints stands alone (13.6). A message that is not shown is not formatted. The core's own lines about its work, such as a plugin's load or reload, the theme, a layout built again and a saved session, are at debug, so info holds what a tool tells its user; the core says at info only what answers the user, such as a locked panel that does not close, and what the user needs to know, such as its version and a fresh run's folder.
- All logging goes through SDL's log, including SDL's own messages. The core calls it directly; plugins call `ECS_Log`, which adds the plugin's name.
- Each line holds the time, the level, the plugin and the message: `12:30:05.123 warning  [canvas] message`. The core's own lines name `ecs`.
- Lines go to standard error and to the log file (16). Each start writes the log file anew, but a headless run, which writes none, as it may run beside the user's tool (13.6).
- On a terminal, the level shows in a colour: the detailed levels dim, info green, warning yellow, error red and critical bold red. The log file, pipes and the setting `NO_COLOR` (no-color.org) get plain text.
- The core emits each line it writes as the event `ecs.logged` (8.4), so a plugin, such as a console, shows the log to the tool's user; C and Lua subscribe alike. The message has no time, level or plugin: those are the value's fields, and `plugin` is `ecs` for the core's and SDL's lines. Lines of other threads wait in a queue of 512 lines for the main thread, which they wake; the event brings them in the order they were logged, at the start of the next pass that delivers events. When the queue is full, the lines after it are left out of the event, not of the log, and one warning line says how many.
- A line logged while a handler of `ecs.logged` runs is written, but not emitted again, so a handler that logs, or calls what logs, cannot loop. Lines of other threads logged meanwhile are emitted.
- On Windows, only Debug builds open a console window. Other builds are Windows GUI programs, so a release opens no console beside its window. Started from a console, such as `cmd.exe`, they write to it; what is sent elsewhere, their output or their errors, such as into a file or a pipe, goes there.

## 15. Memory and ownership

- Whoever allocates memory frees it. The core never frees plugin memory, and never returns memory that a plugin must free.
- Strings passed into a function are valid during the call. Keep a copy to use them later.
- Memory returned by the core stays valid until a documented point, for example "until the next call".
- Every public function documents who owns what it takes and returns.
- No shared allocator is needed, because ownership never crosses the boundary.

## 16. Files and directories

Everything of the user's is in one folder, OpenECS's, the same tree on every system: `$XDG_DATA_HOME/OpenECS/` on Linux (default `~/.local/share/OpenECS/`), and SDL's pref path, `%APPDATA%\OpenECS\`, on Windows. So nothing of a tool is spread over the system's folders.

| What                               | Where                                            |
| ---------------------------------- | ------------------------------------------------ |
| The user's settings for every tool | `settings.lua` in OpenECS's folder (12.3)        |
| The user's presets                 | `presets/` in OpenECS's folder                   |
| The user's plugins                 | `plugins/` in OpenECS's folder                   |
| The log                            | `OpenECS.log` in OpenECS's folder                |
| The presets that were opened       | `opened.lua` in OpenECS's folder (13.7)          |
| A tool's folder                    | `tools/<app id>/` in OpenECS's folder            |
| The user's settings for the tool   | `settings.lua` in the tool's folder (12.3)       |
| The tool's last session            | `session.lua` in the tool's folder (13.4)        |
| What the tool's plugins keep       | `data/` in the tool's folder                     |
| First-party plugins and presets    | `plugins/` and `presets/` next to the executable |
| Examples                           | `examples/` next to the executable               |
| The core's settings                | `resources/settings.lua` next to the executable  |

- A tool's folder is named by its app id, which no other tool has, so two tools of the same name never share one.
- `ECSPath_GetData()`, in Lua `ecs.path.data()`, gives the tool's data folder, full and ending with `/`, which every plugin of the tool shares for what it makes or downloads, such as runtimes. It is made when it is first asked for, so a tool whose plugins keep nothing has none. Without a folder for OpenECS, as when neither `XDG_DATA_HOME` nor `HOME` is set, it gives nothing.
- `ECSPath_GetKnown`, in Lua `ecs.path.known(name)`, gives OpenECS's own folders and its log by name, so a plugin, such as the launcher, opens them for the user: `openecs`, OpenECS's folder; `presets` and `plugins`, the user's; `tool`, the tool's folder; `install`, the program's folder; `log`, the log file; and `examples`, the examples' folder beside the program. A folder ends with a separator. One that is not there gives nothing, as OpenECS's own folders in a test, or the examples where OpenECS came without them.
- `ECSApp_OpenURL`, in Lua `ecs.app.openURL(url)`, opens a URL with the system's program for it, on SDL's `SDL_OpenURL`: a web page in the browser, or a folder's `file://` URL in the file manager. A test opens nothing, and logs the URL, so no program outlives it.
- The core makes a folder when it first writes a file in it: OpenECS's folder at start, for the log; a tool's folder when its session or settings are written.
- A relative path that the core or a plugin reads starts at the program's folder. `ECSPath_GetFull`, in Lua `ecs.path.full(path)`, gives a path's full form: absolute, with `/` between its folders on every system, without the `.` and `..` it passes through, and ending with `/` only when it ended with a separator. Two paths of one file have one full form, so a plugin compares them by it. Links are not followed.
