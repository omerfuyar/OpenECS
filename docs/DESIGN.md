# OpenECS Design

This document explains what OpenECS is and how it is built: its scope, its principles, how it behaves to the user, and its modules, interfaces, data, rules and dependencies.

**How to read it:**

- Everything here is decided. Open questions and pending work are in [TODO.md](TODO.md).
- How to use a tool made with OpenECS is in [GUIDE.md](GUIDE.md).
- Each section starts with what it means for the user and for plugins, then how it is built.
- Code samples follow the conventions in section 1, but are only illustrations of an interface.
- Terms are explained in the glossary at the end.

---


## Contents

| Section                          | Document                                                                                                        | Code area                                           |
| -------------------------------- | --------------------------------------------------------------------------------------------------------------- | --------------------------------------------------- |
| 0. What OpenECS is               | [0. What OpenECS is](#0-what-openecs-is)                                                                        | Core and plugin architecture                        |
| 1. Conventions                   | [design/01-conventions-and-structure.md](design/01-conventions-and-structure.md#1-conventions)                  | `include/`, `src/`                                  |
| 2. Program structure             | [design/01-conventions-and-structure.md](design/01-conventions-and-structure.md#2-program-structure)            | `src/app/`, `src/base/`                             |
| 3. Main loop, timers and threads | [design/01-conventions-and-structure.md](design/01-conventions-and-structure.md#3-main-loop-timers-and-threads) | `src/app/`, `src/runtime/`                          |
| 4. Panel types and panels        | [design/02-interface.md](design/02-interface.md#4-panel-types-and-panels)                                       | `src/interface/Panels.c`, `Menus.c`                 |
| 5. Surfaces and rendering        | [design/02-interface.md](design/02-interface.md#5-surfaces-and-rendering)                                       | `src/interface/Window.c`, `Drawing.c`, `Frames.c`   |
| 6. Layout                        | [design/02-interface.md](design/02-interface.md#6-layout)                                                       | `src/interface/Layout.c`, `Pointer.c`, `TitleBar.c` |
| 7. Input, focus and keys         | [design/02-interface.md](design/02-interface.md#7-input-focus-and-keys)                                         | `src/interface/Input.c`, `Keys.c`                   |
| 8. Events                        | [design/03-runtime.md](design/03-runtime.md#8-events)                                                           | `src/runtime/Events.c`                              |
| 9. Plugins                       | [design/03-runtime.md](design/03-runtime.md#9-plugins)                                                          | `src/runtime/Plugins.c`, `include/OpenECS.h`        |
| 10. Services                     | [design/03-runtime.md](design/03-runtime.md#10-services)                                                        | `src/runtime/Services.c`, `Definitions.c`, `Offers.c` |
| 11. Lua                          | [design/03-runtime.md](design/03-runtime.md#11-lua)                                                             | `src/base/Lua.c`, `include/ecs.lua`                 |
| 12. Settings                     | [design/04-app-and-config.md](design/04-app-and-config.md#12-settings)                                          | `src/runtime/Settings.c`, `resources/settings.lua`  |
| 13. Presets and sessions         | [design/04-app-and-config.md](design/04-app-and-config.md#13-presets-and-sessions)                              | `src/app/Session.c`, `Desktop.c`                    |
| 14. Errors and logging           | [design/04-app-and-config.md](design/04-app-and-config.md#14-errors-and-logging)                                | `src/base/Log.c`                                    |
| 15. Memory and ownership         | [design/04-app-and-config.md](design/04-app-and-config.md#15-memory-and-ownership)                              | `src/base/`, `src/runtime/`                         |
| 16. Files and directories        | [design/04-app-and-config.md](design/04-app-and-config.md#16-files-and-directories)                             | `src/base/Paths.c`, `src/app/`                      |
| 17. Build and dependencies       | [design/05-build-and-releases.md](design/05-build-and-releases.md#17-build-and-dependencies)                    | `shuild.c`, `dependencies/`, `std/`, `examples/`    |
| 18. Platform notes               | [design/05-build-and-releases.md](design/05-build-and-releases.md#18-platform-notes)                            | `src/app/`, `src/interface/`                        |
| 19. Versions and releases        | [design/05-build-and-releases.md](design/05-build-and-releases.md#19-versions-and-releases)                     | `.github/`, `include/OpenECS.h`                     |
| 20. Standard plugins             | [design/05-build-and-releases.md](design/05-build-and-releases.md#20-standard-plugins)                          | `std/`                                              |
| Glossary                         | [design/05-build-and-releases.md](design/05-build-and-releases.md#glossary)                                     | —                                                   |

---

## 0. What OpenECS is

### 0.1 Summary

OpenECS is a program, written in C, that provides the domain agnostic features of an editor style application: its front end. Blender, Unity, DaVinci Resolve and VS Code each have one, with tabs, panels, pop-out windows and workspaces. OpenECS provides all of these.

What each area shows and does comes from **plugins**: add-on modules written in C or in Lua. So the same program becomes a text editor, a paint program, the front end of a game engine, or a game, depending on which plugins and **preset** it loads. Used that way, OpenECS is a cross-platform application platform.

### 0.2 Core and plugins

The most important rule of OpenECS is the line between the **core** (OpenECS itself) and **plugins** (everything else). The core is small and domain agnostic: it provides the machinery of applications. If the core's own machinery needs something, it is core; if only some panels need it, it is a plugin.

The core provides:

- Layout: panels, splits, groups, maximizing, pop-out windows and workspaces.
- A drawing surface for every panel, and putting it on screen. The core offers **no drawing commands**: nothing like "draw a rectangle" or "draw text".
- Its own small interface: the windows' title bars, tab rows, dividers, drag highlights and menus.
- Input: focus, keybindings, the mouse pointer and text input.
- Events and actions for everything about panels and layout.
- Plugin loading, and the services and events through which plugins work together.
- Presets, sessions and settings.
- Operating-system features, such as popups, the clipboard, drag and drop, and dialogs (4.6, 18).
- All of the above from Lua too.

Plugins provide everything else, for example:

- Drawing shapes, text and images, and user-interface elements such as buttons and lists.
- Loading images, 3D models, audio and other media.
- Text editing, painting and all other tool logic.
- Audio, networking and 3D rendering.
- Even the core's own windows, such as the settings window (20).

### 0.3 Platform

OpenECS runs on Linux, its priority, and on Windows. Other platforms are not worked on for now (19.4).

What depends on the platform stays behind an interface, so porting changes as little as it can: the core reaches the system through SDL, and a plugin that uses the system gives other plugins functions that do not, such as fs for folders and net for sockets. Plugins and tools built on those interfaces keep working when OpenECS or a plugin is ported.

### 0.4 Not priorities, and not in the design

- **Security.** There is no permission system and no protection against malicious plugins or files.
- **Accessibility.** The application is not designed with accessibility in mind.
- **Look and feel.** A theme is a set of core settings (colours, font, sizes) that the core's interface uses and plugins can read (12.4). OpenECS ships a dark and a light theme, and follows the system's choice by default.
- **Undo and redo.** The core keeps no history. The standard plugin history keeps them for any tool: a plugin pushes its changes into a history it names, and Ctrl+Z and Ctrl+Y act on the focused panel's ([OpenECS-std DESIGN.md](https://github.com/omerfuyar/OpenECS-std/blob/dev/docs/DESIGN.md), history).
- **Not in the design:** automatic saving while OpenECS runs, core crash recovery (tools may keep their own recovery beside their files), and a library version of OpenECS.

### 0.5 Architecture

``` text
+--------------------------------------------------------------+
|  Plugins: native (C) and Lua                                 |
+--------------------------------------------------------------+
|  Plugin API: the only way plugins talk to the core           |
+--------------------------------------------------------------+
|  Core logic: layout, workspaces, input, events, services,    |
|  settings, presets and sessions, plugin loading              |
+--------------------------------------------------------------+
|  Libraries: SDL3, SDL3_ttf, Clay, LuaJIT, libffi             |
+--------------------------------------------------------------+
```

Plugins talk only to the plugin API (2.2). They never receive an SDL, Lua, Clay or libffi object from it; a native plugin draws with the GPU through functions of OpenECS's own (5.5).

### 0.6 Principles

1. **Shallow core.** The core provides mechanisms. Plugins and settings decide what is shown and what keys do. Nothing domain-specific goes into the core.
2. **Everything is available from Lua.** What a plugin in C can do, one in Lua can do too, with the same function or with what stands on it. The functions that work on raw memory, on another thread or on the GPU itself are C's alone, and Lua does their work with a surface's functions and draw, with workers, and with gpu (11.5).
3. **Plain functions.** Actions are plain functions that code calls directly. Settings and presets refer to them by their service name. There is no separate command system.
4. **Calls are written out.** Code says what it calls and when. No function registers or calls other functions unseen: a panel's code calls what draws it, hands its events on and frees its state, each in its own line.
5. **One front door.** Plugins reach the core only through the plugin API. The core checks its rules when something is used, not only when it is registered.
6. **Small, uniform API.** Few concepts, used the same way everywhere.
7. **Hide dependencies.** Plugins never get SDL, Lua, Clay or libffi from the API, nor from the program that loads them, so these can change without breaking plugins.
8. **Least authority.** A plugin can do only what its job needs (9). Presets and the user can do more, because they assemble the tool.
9. **The user decides.** The user's settings and keybindings win, the core's keys are always reachable, and no plugin can block closing.
10. **Panels are views.** Shared data lives in services, not inside panels.
11. **Nothing runs without a reason.** Code runs because of input, timers, visible animation or finished background work, never by polling.
12. **Do not lose what is not understood.** Unknown settings, missing panel types and unreadable state are kept.
13. **Errors stay local.** A broken script or panel affects only itself.
14. **The core's own tools are plugins.** Rich windows, such as the settings window, are built on the plugin API, which proves that the API is complete.
15. **Plugins stand alone.** A plugin brings each library it uses, compiled into itself, and never uses another plugin's. Plugins depend on each other only through the services their manifests name in `depends`, so any plugin that no other one names can be left out of a tool on its own (20.1).
16. **Written for Lua.** Lua is where tools are read and written most, so plugins' functions read well there: functions of one kind share a namespace, such as `parse.json.read`, and a handle's or a struct's functions are its methods, so `a + b` and `connection:send(data)` read as Lua does. An object with a lifetime is a handle, and plain data, such as a vector, is a struct: a table of its fields. C calls the same functions by their full names.
17. **No exceptions.** A rule holds everywhere it applies. When a case does not fit a rule, the rule or the case changes, so that it fits; the design does not keep an exception for it.
18. **Generic.** The core and the standard plugins serve every tool alike. A size or a count that could differ is a property or a setting with a default, never a fixed limit; a list grows as it needs. A feature is named by what it does, not by the use that asked for it, and an existing mechanism is used before a second one, so no two features do almost the same thing.
