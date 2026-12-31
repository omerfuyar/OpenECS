# Using OpenECS

This guide explains how to use a tool made with OpenECS: starting it, using panels and workspaces, keybindings, settings, and where files are stored. For internals and architecture, see [DESIGN.md](DESIGN.md).

## Contents

1. Tools and presets
2. Starting a tool
3. Panels and workspaces
4. Keys
5. Settings
6. File locations
7. Adding plugins

## 1. Tools and presets

A tool built with OpenECS (such as ONLR, a paint program, or a log viewer) is OpenECS running a **preset**: a Lua file listing the tool's plugins and initial panel layout. Since the same OpenECS executable runs every tool, panels, keys, and settings work the same way across all of them.

## 2. Starting a tool

- From your OS application menu if installed (`OpenECS --preset PRESET --install`).
- From a terminal: `OpenECS --preset PRESET`, using a preset name or a path to a preset file.
- Without a preset, OpenECS opens the **launcher**, which lists the tools of your presets, the ones used last first. While you have none, it says how to get one: from the template, or by opening the `preset.lua` of an example. **Open a preset…** opens a tool whose preset is in another folder. Such a tool stays in the list, under **Opened before**; right-click it to remove it from there.

With `ecs.keepSession` enabled, a tool saves its panel arrangement (**session**) on quit and restores it next time. Run `OpenECS --fresh` to start with a clean temporary session and default settings, discarding everything on exit. Sessions preserve workspace and panel layout; menus, keys, and setting declarations still come from the preset so updates appear automatically. Document-based tools may also keep a separate session per open document. Run `OpenECS --help` for all options.

A script can use a tool without its windows:

- `OpenECS --preset PRESET --services` lists the functions that the tool offers to scripts, and what each takes.
- `OpenECS --preset PRESET --call FUNCTION ARGUMENT...` runs one and prints its result, such as `--call todo.add "Buy milk"`. Write a table as in a preset, `'{ done = true }'`, and a path from the folder that you are in. The exit status is 0 if it worked, 1 if it failed, and 2 if the command itself is wrong; the terminal says why.
- `OpenECS --preset PRESET --headless` runs the tool's plugins without panels, until the tool quits by itself or you press **Ctrl+C** in the terminal. What it does then is the tool's own, such as writing to the terminal what it found in the files that the command names.

An AI agent, such as Claude Code, can use a tool whose preset names the `mcp` plugin: it calls the functions that `--services` lists. Give the agent's program the command `OpenECS --preset PRESET --call mcp.serve`, which it starts by itself; for Claude Code, that is `claude mcp add NAME -- OpenECS --preset PRESET --call mcp.serve`.

After a version upgrade, a tool resets to its preset's default layout on first launch and asks whether to keep your previous tool settings (declined settings are archived as `settings-<version>.lua`). Global user settings are always kept.

Use **Window > Add to launcher** (or **Remove from launcher**) in the title bar to manage the OS application menu entry. Moving or unpacking OpenECS in a new folder updates that entry automatically the next time the tool starts.

## 3. Panels and workspaces

- The window is split into **panels**. Panels sharing a slot show a **tab row**; a single panel hides the tab row and reveals a small **grip** when you hover near its top edge (or keeps it visible if the panel shows a badge count).
- Drag a tab or grip onto the center of another panel to tab them together, near an edge to split, or outside the window to pop it out into its own OS window. Drop targets highlight while dragging.
- Drag dividers between panels to resize them. Where dividers cross, you can resize both axes at once. Nearby dividers and equal-ratio splits snap into alignment and show labels such as `1/2` or `2/3`.
- Open a **Spacer** panel (`Alt+W`, then `.`) to keep an empty slot in the layout. Opening another panel while a Spacer is focused places it in that slot.
- Scroll the mouse wheel over a tab row, or over the tabs inside a panel, to cycle tabs. A row fades at an edge where it hides more tabs. Middle-click a tab or click its close icon to close a panel.
- Hold **Shift** while you turn the mouse wheel to scroll sideways, in any panel that scrolls sideways, such as a node graph.
- Right-click any tab, grip, or empty tab-row space for the panel menu: close, close group, maximize, pop out, lock, switch tabs, move to another workspace, or panel-specific actions. Disabled items explain why in their tooltip.
- Any menu can be filtered by typing: matches from submenus also appear with their parent path shown dimmed. Use **Up**/**Down** and **Enter** (or click) to run an item, **Backspace**/**Ctrl+Backspace** to delete characters or words, and **Escape** to clear the filter or close the menu.
- In a list that you work on, such as the files, a click chooses an item, and a double click or **Enter** opens it. A list that you open to pick one thing, such as the launcher or the panels list, works as a menu: one click does it.
- **Lock** a panel group (`Alt+W`, then `L`, or **Lock** in the panel menu) to prevent dragging, closing, or dropping panels into it.
- The title bar holds menus (**File**, **Edit**, **Panel**, **Window**, etc.), optional tool actions, and a workspace switcher on the right when multiple workspaces exist. Disable `ecs.titleBar` in Settings to use the native OS title bar instead (`Alt+W`, then `A` opens menus; `Alt+W`, then `W` opens workspaces).
- A **workspace** is a saved arrangement of panels for a task. Switching workspaces is instant. Switching to a number that has no workspace yet opens an empty one, and moving a panel to such a number makes a workspace for it. Empty workspaces disappear once you leave them; the others keep their numbers.
- Closing a panel with unsaved changes prompts to save, discard, or cancel.
- A panel that fails shows the error in its place, with the buttons **Restart** and **Close**; the rest of the tool goes on. Right-click it for the panel menu.

## 4. Keys

OpenECS global commands use a **prefix** key (default `Alt+W`) followed by one key. Pressing the prefix shows the follow-up keys, dimmed when they can do nothing now; pressing such a key says why. **Escape** cancels.

| After the prefix | Action                            |
| ---------------- | --------------------------------- |
| Arrows           | Focus neighbouring panel          |
| Shift+Arrows     | Move focused panel                |
| Tab              | Next tab in current group         |
| M                | Maximize or restore panel         |
| P                | Pop panel out into its own window |
| X                | Close panel                       |
| Shift+X          | Close all panels in current group |
| L                | Lock or unlock panel group        |
| T                | Reopen last closed panel          |
| R                | Restart a failed panel            |
| Ctrl+R           | Reload the panel's plugin         |
| Shift+R          | Reset layout to preset defaults   |
| 1 to 0           | Switch to workspace 1 to 10       |
| Shift+1 to 0     | Move panel to workspace 1 to 10   |
| Shift+N          | Move panel to a new workspace     |
| W                | Open workspaces menu              |
| A                | Open title bar menus              |
| Comma            | Open Settings window              |
| K                | Open the Keys panel               |
| .                | Open panels list                  |
| ;                | Open plugins list                 |
| /                | Open launcher                     |
| F                | Open profiler                     |
| H                | Open undo/redo history            |
| Q                | Quit                              |

Keys follow your keyboard's layout: `Ctrl+Z` is the key labelled Z on every keyboard. A character that yours types only with Shift, or not at all, is the key where a US keyboard has it: on a German keyboard, the launcher's `/` is the key `-`. Menus, tooltips and the Keys panel show every key as your keyboard labels it.

`Ctrl+Z` undoes and `Ctrl+Y` / `Ctrl+Shift+Z` redoes in the focused panel. Panel-specific keys work when that panel is focused (click to focus, or set `ecs.focus` to `"hover"`). Use the Keys panel (`Alt+W`, `K`) to see, add, change or remove keys. To change one, click it and press the new key. If that key does something already, the row says what, and **Use it here** gives it to the row. When two plugins want the same key, neither has it until you choose **Use this one**.

A panel may hide the pointer while it turns a view with the mouse. The prefix gives the pointer back.

## 5. Settings

Open Settings (`Alt+W`, `Comma`) to view or edit settings. It shows a setting's name in words: **Font size**, under **Core**, is `ecs.fontSize`, which its tooltip says. At its top, choose what your changes are for: **Every tool** on your computer, or **This tool** alone. A setting with a value of this tool's own says **this tool** beside its name; its reset button takes that value away. The Keys panel (`Alt+W`, `K`) has the same choice.

You can also edit the Lua files directly under your OpenECS folder (section 6): `settings.lua` applies to all tools, and `tools/<tool id>/settings.lua` overrides settings for that tool alone.

```lua
-- settings.lua (global for all tools)
return {
  ["ecs.focus"] = "hover",
  keys = { prefix = { Q = false } },
}

-- tools/org.example.Paint/settings.lua (tool-specific)
return {
  ["ecs.keepSession"] = true,
}
```

Precedence from highest to lowest: tool `settings.lua` > global `settings.lua` > preset defaults > core/plugin defaults. See [DESIGN.md](DESIGN.md) section 12 for details.

Numbers have limits, such as `ecs.scale` from 0.5 to 4: the Settings window stops at them, and a number's tooltip names them. A value that a setting cannot take, such as a font file that is gone, is not used: the setting stays as it was, and the Settings window says why under it. One in a file is reported in the log too.

A tool that opens files, such as with the files panel, opens each with the system's program for it. To choose another one, open Settings and find **Programs**: **Add** a file's ending, such as `png`, and its program, such as `gimp`. Files that a panel of the tool edits still open there.

## 6. File locations

User data lives under a single **OpenECS folder**: `~/.local/share/OpenECS/` on Linux (respecting `XDG_DATA_HOME`), or `%APPDATA%\OpenECS\` on Windows.

| Purpose               | Path                           |
| --------------------- | ------------------------------ |
| Global settings       | `settings.lua`                 |
| User presets          | `presets/`                     |
| User plugins          | `plugins/`                     |
| Log file              | `OpenECS.log`                  |
| When tools were used  | `opened.lua`                   |
| Per-tool folder       | `tools/<tool id>/`             |
| Per-tool settings     | `tools/<tool id>/settings.lua` |
| Per-tool last session | `tools/<tool id>/session.lua`  |
| Per-tool data         | `tools/<tool id>/data/`        |

OS launcher entries live outside that folder:

| OS      | Launcher location                                                             |
| ------- | ----------------------------------------------------------------------------- |
| Linux   | `~/.local/share/applications/<tool id>.desktop`                               |
| Windows | Start menu `<tool name>.lnk` and `%LOCALAPPDATA%\OpenECS\icons\<tool id>.ico` |

Shipped files alongside the executable:

| Contents                  | Path                     |
| ------------------------- | ------------------------ |
| Standard plugins          | `plugins/`               |
| Built-in presets          | `presets/`               |
| Examples                  | `examples/`              |
| Core settings & keys defs | `resources/settings.lua` |

Plugin search order: preset `pluginsDir` (if set) -> user `plugins/` -> shipped `plugins/`. Each plugin is a folder containing `manifest.lua`. `OpenECS --clean` deletes all user data and launcher entries in the OpenECS folder after confirmation (leaving your own files elsewhere untouched).

## 7. Adding plugins

Place a plugin folder inside your user `plugins/` directory and enable it in `settings.lua` (or via the plugins panel `Alt+W`, `;`):

```lua
return {
  plugins = { "my-scripts" },
}
```

A user plugin with the same name overrides a shipped one. To write your own plugins in C or Lua, start from [OpenECS-template](https://github.com/omerfuyar/OpenECS-template) and [OpenECS-examples](https://github.com/omerfuyar/OpenECS-examples).
