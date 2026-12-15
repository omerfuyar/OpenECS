# Using OpenECS

This guide is for people who use a preset made with OpenECS: how to start it, where its files are, and the first keys to learn. How OpenECS works, and every detail this guide leaves out, is in [DESIGN.md](https://github.com/omerfuyar/OpenECS/blob/dev/docs/DESIGN.md).

## Contents

1. A tool
2. Starting a tool
3. Panels and workspaces
4. The first keys
5. Settings
6. Where the files are
7. Adding plugins

## 1. A tool

A tool made with OpenECS, such as a paint program or a log viewer, is OpenECS with a **preset**: a file that names the tool's plugins and how its panels are arranged. The same program runs every tool, so what you learn here works in all of them.

## 2. Starting a tool

- From the desktop's application menu, if the tool was added there (`OpenECS --preset PRESET --install`).
- From a terminal: `OpenECS --preset PRESET`, with the name of a preset or the path of a preset file.
- Started without a preset, OpenECS shows the **launcher**, which lists the tools, the ones you used last first, and opens the one you choose.

A tool starts as its preset arranges it. With the setting `ecs.keepSession` on, it saves its arrangement, its **session**, when you quit and comes back to it next time; `OpenECS --fresh` runs as on a new computer instead: it starts from the preset, with none of your settings, and keeps nothing when it quits. Your arrangement keeps your workspaces, panels and what they hold; the menus, keys and settings come from the preset, so a new version of the tool shows its changes. A tool keeps one session; a tool that keeps one for each of its documents, such as a project, opens it with the document. See `OpenECS --help`.

When a new version of a tool starts for the first time, it starts with its preset's arrangement, and asks once whether to keep your settings of the tool. Set aside, they stay in the tool's folder as `settings-<old version>.lua`, and your settings for every tool are kept either way.

To add a tool to your system's application menu, or to take it out, choose **Add to launcher** in the title bar's menu Window; once the tool is there, the same entry says **Remove from launcher**. A tool in the menu writes its entry again each time it starts, so a tool you moved or unpacked anew fixes its entry by starting once.

## 3. Panels and workspaces

- The window is divided into **panels**, such as a canvas, a palette or a list. Panels in the same place share a **tab row**; a panel alone shows none, and a small **grip** appears when the pointer comes near its top edge. A panel may show a **badge** after its title, such as how many messages came while it was hidden; a panel alone with a badge shows its grip all the time.
- Drag a tab or a grip to move a panel: onto the centre of another panel to share its place, near an edge to split it, or out of the window into a window of its own. The place where it will land is highlighted.
- Drag the gap between panels to change their sizes; the gap under the pointer shows a line in the accent colour. Where gaps meet, the pointer shows four ways, a square marks the crossing, and a drag changes the sizes both ways at once. A gap dragged near another gap of the same direction lines up with it, and so does a gap dragged near where the panels of its row or column would all be the same size, or the two panels beside it would. While it is lined up, its line grows thicker, and so does the line of the gap it lines up with; at equal sizes, a label on it names the share, such as 1/2 or 2/3.
- To fill a place in the layout, such as a split's other side, open a **Spacer** from the list of panels (the prefix, then .) and drag it there. A panel that you open from the list while the spacer has the focus opens beside it, in its group.
- Scroll the wheel over a tab row to show the next or the previous tab.
- Right-click a tab, a grip or the rest of a tab row for the panel's menu. It is the same menu from each: close the panel or all the panels of its place, maximize, pop out, lock, show another tab, move to another workspace or a new one, and what the panel adds. An entry that cannot be used now is dimmed; rest the pointer on it to see why. A long menu scrolls with the wheel. A panel may open a menu of its own the same way, such as a list's menu on a right click on a row.
- In any menu, type to search it: the menu shows what you type at its top, and below it every entry whose name holds it, from its submenus too, with the submenus each one is in, dimmed, after its name. Up, Down and Return, or a click, choose and run one. Backspace takes a letter off, Ctrl+Backspace a word, and Escape clears the search; the next Escape closes the menu. Space runs the chosen entry until you type something, then it types a space.
- Middle-click a tab, or click its close button, to close its panel.
- **Lock** a place (the prefix, then L, or Lock in the panel's menu) to keep its panels where they are: you cannot drag, move, pop out or close them, and no panel dropped on it joins it. A lock mark shows at the end of its tab row and in its grip; the same key, or Unlock in the menu, unlocks it.
- The window's title bar holds the tool's menus, such as File, Edit, where Undo and Redo are, Panel, where every panel of the tool is, by the plugin that gives it, and Window, and the tool's own buttons; at its right, when the tool has two workspaces or more, the current workspace's name opens a list of the workspaces. In a narrow window some of them are left out, and with the setting `ecs.titleBar` off the title bar is the system's, which shows none of them; the prefix, then A, opens the menus, and the prefix, then W, the list of workspaces. Rest the pointer on a button to see the keys that do the same. A tool may put a box that looks like a search field at the right, with its keys inside: a click on it opens its search below it, where you type.
- A **workspace** is an arrangement of panels for one job, such as drawing or organizing. Switching between them is instant. Each keeps its number, and the numbers may have gaps: switching to a number that has no workspace makes an empty one, and moving a panel to it makes one with the panel. A workspace that has no panels left goes once you leave it, and the others keep their numbers.
- Before a panel with unsaved work closes, OpenECS asks whether to save it, discard it or cancel.

## 4. The first keys

OpenECS's own keys come after one key combination, the **prefix**: Alt+W unless the tool or you change it. Press the prefix, then one more key. While OpenECS waits for that key, it shows the keys you can press now; Escape cancels. A key that does nothing after the prefix says so there for a moment, such as "Alt+W, J: no function".

| After the prefix | Does                                          |
| ---------------- | --------------------------------------------- |
| Arrows           | Move the focus to a neighbouring panel        |
| Shift+Arrows     | Move the focused panel                        |
| Tab              | Show the next tab                             |
| M                | Maximize the panel, or restore it             |
| P                | Pop the panel out into its own window         |
| X                | Close the panel                               |
| Shift+X          | Close every panel in its place                |
| L                | Lock its place, or unlock it                  |
| T                | Reopen the last closed panel                  |
| R                | Restart a panel that failed                   |
| Ctrl+R           | Reload the panel's plugin                     |
| Shift+R          | Reset the layout to the tool's preset         |
| 1 to 0           | Switch to workspace 1 to 10                   |
| Shift+1 to 0     | Move the panel to workspace 1 to 10           |
| Shift+N          | Move the panel to a new workspace             |
| W                | The menu of workspaces                        |
| A                | The title bar's menus                         |
| ,                | The settings                                  |
| K                | The list of every key, to change them         |
| .                | The list of panels, to open one               |
| ;                | The list of plugins                           |
| /                | The launcher                                  |
| F                | The profiler                                  |
| H                | The history of changes, to undo and redo them |
| Q                | Quit                                          |

Ctrl+Z undoes and Ctrl+Y or Ctrl+Shift+Z redoes the last change of the focused panel, in every tool. Other keys belong to the panels: each panel's keys work while it has the focus. Click a panel to focus it, or set `ecs.focus` to `"hover"` so the panel under the pointer has it. The key list (the prefix, then K) shows every key by the plugin it belongs to, with where it works, and changes, removes or adds one. When two plugins give the same key, neither runs, and the list shows both in red: **Use this one** on either makes that one yours.

## 5. Settings

The settings window (the prefix, then ,) shows every setting with its value and what it does, and changes it. Its changes go to your settings files, which you can also edit by hand. They are Lua files: `settings.lua` in OpenECS's folder for every tool, and `settings.lua` in a tool's folder for that tool alone (6).

```lua
-- settings.lua in OpenECS's folder: for every tool
return {
  ["ecs.focus"] = "hover",        -- the panel under the pointer has the focus
  keys = { prefix = { Q = false } }, -- no quit key after the prefix
}

-- tools/org.example.Paint/settings.lua in OpenECS's folder: for Paint alone
return {
  ["ecs.keepSession"] = true,
}
```

What you set wins over the tool's preset and over the defaults, and a tool's file wins over the file for every tool. The settings window changes a setting in the tool's file if it is there, else in the file for every tool. DESIGN.md, section 12, explains the files.

## 6. Where the files are

Everything of yours is in one folder, **OpenECS's folder**: `~/.local/share/OpenECS/` on Linux, which `XDG_DATA_HOME` moves as for other Linux programs, and `%APPDATA%\OpenECS\` on Windows. In it:

| What                         | Where                            |
| ---------------------------- | -------------------------------- |
| Your settings for every tool | `settings.lua`                   |
| Your presets                 | `presets/`                       |
| Your plugins                 | `plugins/`                       |
| The log                      | `OpenECS.log`                    |
| A tool's folder              | `tools/<tool id>/`               |
| Your settings for the tool   | `tools/<tool id>/settings.lua`   |
| The tool's last session      | `tools/<tool id>/session.lua`    |
| What the tool keeps          | `tools/<tool id>/data/`          |

A tool's entry in the system's application menu is outside it, where the system looks:

| System  | A tool's entry                                                                                     |
| ------- | -------------------------------------------------------------------------------------------------- |
| Linux   | `~/.local/share/applications/<tool id>.desktop`                                                    |
| Windows | the Start menu's programs, `<tool name>.lnk`, and its icon `%LOCALAPPDATA%\OpenECS\icons\<tool id>.ico` |

Next to the program, on every system:

| What                               | Where                    |
| ---------------------------------- | ------------------------ |
| The plugins that come with OpenECS | `plugins/`               |
| The presets that come with OpenECS | `presets/`               |
| The examples                       | `examples/`              |
| OpenECS's own settings and keys    | `resources/settings.lua` |

A tool looks for a plugin in its preset's plugin folder first, if the preset names one, then in your plugins folder, then in `plugins/` next to the program. A plugin is a folder of the plugin's name, with its `manifest.lua` in it, so `my-scripts/manifest.lua` in your plugins folder is the plugin `my-scripts`. A preset in your presets folder is a tool that the launcher lists and `--preset` finds by name. The application entries are written by `--install` or Add to launcher, and removed by `--uninstall` or Remove from launcher, the same entry of the menu Window. `OpenECS --clean` removes all of it, after asking: OpenECS's folder, with every tool's sessions, settings and data, your presets and plugins and the log, and the tools' entries in the launcher. Your own files elsewhere stay.

## 7. Adding plugins

A plugin is a folder. Put it in your plugins folder, and name it in your settings' `plugins` to load it in every tool:

```lua
return {
  plugins = { "my-scripts" },
}
```

The list of plugins (the prefix, then ;) turns plugins on and off while the tool runs. A plugin in your folder with the name of one that came with OpenECS replaces it. To write plugins, start from [OpenECS-template](https://github.com/omerfuyar/OpenECS-template) and the [examples](https://github.com/omerfuyar/OpenECS-examples).
