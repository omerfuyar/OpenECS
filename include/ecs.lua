---@meta ecs

-- The ecs module of OpenECS for Lua plugins: local ecs = require("ecs").
-- This file only describes the module for editors; OpenECS gives each plugin its own ecs table.

-- A function that keys can run says so. Keys call it with no arguments, which acts on the focused panel as the user does: locks stop it.
-- A function that creates a name, such as ecs.panel.registerType, takes the local name: the core adds the plugin's name and a dot, so "view" of the plugin canvas is "canvas.view".
-- Every other function takes full names.

---A colour: "#RRGGBB", "#RRGGBBAA" with opacity, or the name of a colour of the theme, such as "text" for the setting ecs.colorText.
---The names are the core's colour settings, ecs.color and the name with a capital first letter.
---@alias ecs.Color
---| "background" # ecs.colorBackground: the title bar, and between panels
---| "tabRow" # ecs.colorTabRow: tab rows, and headers inside panels
---| "tab" # ecs.colorTab: tabs
---| "tabShown" # ecs.colorTabShown: the shown tab
---| "text" # ecs.colorText: text
---| "textDim" # ecs.colorTextDim: dim text
---| "accent" # ecs.colorAccent: the focus, links, keys, headings and what is on
---| "placeholder" # ecs.colorPlaceholder: a placeholder panel
---| "overlay" # ecs.colorOverlay: menus, grips, tooltips and the list of prefix keys
---| "drop" # ecs.colorDrop: the place where a dragged panel lands
---| "selected" # ecs.colorSelected: the chosen item, menu entry or text
---| "frame" # ecs.colorFrame: the line around each group, menu and field
---| "panel" # ecs.colorPanel: what a panel's view is drawn on
---| "card" # ecs.colorCard: raised cards and sections, such as a folding group of settings
---| "field" # ecs.colorField: fields, check boxes, and the tracks of sliders and scroll bars
---| "button" # ecs.colorButton: buttons and the other controls that are clicked
---| "buttonHover" # ecs.colorButtonHover: a button under the pointer
---| "hover" # ecs.colorHover: a row, item or menu entry under the pointer
---| "error" # ecs.colorError: errors, such as a line of the log or a value that is not valid
---| "warning" # ecs.colorWarning: warnings
---| "info" # ecs.colorInfo: information, such as a line of the log that tells what happened
---| string

---@class ecs
local ecs = {}

-- Log

---@class ecs.log
ecs.log = {}

---Writes a debug message in the plugin's name.
---@param text string The message, one line or more.
function ecs.log.debug(text) end

---Writes an information message in the plugin's name.
---@param text string The message, one line or more.
function ecs.log.info(text) end

---Writes a warning in the plugin's name.
---@param text string The message, one line or more.
function ecs.log.warn(text) end

---Writes an error in the plugin's name.
---@param text string The message, one line or more.
function ecs.log.error(text) end

-- Errors

---Reports a failure that the plugin's function returns: logs it as a warning while ecs.logServiceErrors is on, and gives the message.
---A function fails this way when something outside its caller goes wrong, such as a missing file: return nil, ecs.fail("no file " .. path).
---@param message string What failed.
---@return string message The message.
function ecs.fail(message) end

---Checks that the plugin's function is used by its rules. When the condition is false or nil, the call is a misuse:
---the core logs it in the name of the plugin whose callback made it and stops the Lua code. A misuse in a panel's callback faults the panel; in any other, the plugin is disabled.
---@param condition any The rule, such as type(path) == "string".
---@param message string What the caller broke.
function ecs.check(condition, message) end

-- Settings

---@alias ecs.SettingType "bool"|"integer"|"number"|"string"|"choice"|"key"|"list"|"table"|"color"|"path"|"folder"

---@class ecs.SettingDesc
---@field name string The local name, such as "grid"; the setting is "canvas.grid".
---@field type ecs.SettingType
---@field hidden? boolean Hidden from the settings window, such as internal run-only state.
---@field description? string
---@field choices? string[] The texts a "choice" setting can have.
---@field min? number The least value of an "integer" or "number" setting, which takes no value below it.
---@field max? number The greatest value of such a setting, which takes no value above it.
---@field step? number What the settings window changes such a setting by and rounds it to; if missing, it changes it by 1.
---@field default? any
---@field check? fun(value: any): boolean|string Whether the setting takes a value, such as whether a path names a font: true, or false or a text that says why not, which the settings window and the log show. The value has the setting's type, and is within its limits and one of its choices. It runs for each value that a settings file or a plugin gives, maybe while the setting is declared, but not for the default. It declares and sets no setting.
---@field changed? fun(value: any) Called with the new value when the setting changes.

---@class ecs.setting
ecs.setting = {}

---Declares a setting of the plugin.
---@param desc ecs.SettingDesc The setting's local name, type, default and description.
---A declaration that is not valid, such as a second one of a name, is a misuse (ecs.check).
function ecs.setting.declare(desc) end

---Gets a setting's value from the highest layer that sets it.
---@param name string The setting's full name, such as "canvas.grid".
---@return any value Its value in effect, or nil if no setting has the name.
function ecs.setting.get(name) end

---Sets a setting for every tool, in the user's settings file, and writes the file. A setting that the user's file for this tool has is set there, as that
---file wins, so the new value is always in effect. A file that could not be read is not written: the change lasts until the program exits.
---@param name string The setting's full name, such as "canvas.grid".
---@param value any The new value, of the setting's type; nil takes the user's value out of both files, so the value of the layers below applies.
---@return true|nil ok true if the value is set and written.
---@return string? message Why the setting is not set, such as "it must be a number from 0.5 to 4", or the text that its check gave.
function ecs.setting.set(name, value) end

---Sets a setting for this tool alone, in the user's settings file for the tool, which wins over the one for every tool, and writes the file.
---A file that could not be read is not written: the change lasts until the program exits.
---@param name string The setting's full name, such as "canvas.grid".
---@param value any The new value, of the setting's type; nil takes the setting out of the tool's file, so the user's value for every tool applies, or that of the layers below.
---@return true|nil ok true if the value is set and written.
---@return string? message Why the setting is not set, such as "it must be a number from 0.5 to 4", or the text that its check gave.
function ecs.setting.setForTool(name, value) end

---Sets a setting for this run only, in a layer above the user's settings files that no file keeps, such as a colour while a tool is busy.
---@param name string The setting's full name, such as "ecs.colorFrame".
---@param value any The new value, of the setting's type; nil takes the run's value away, so the value of the layers below applies.
---@return true|nil ok true if the value is set.
---@return string? message Why the setting is not set, such as "it must be a number from 0.5 to 4", or the text that its check gave.
function ecs.setting.setForRun(name, value) end

---Lists the names of every declared setting, in the order they were declared.
---@return string[]? names The full names, such as "canvas.grid".
---@return string? message Why the names cannot be listed.
function ecs.setting.list() end

---A declared setting, as ecs.setting.explain gives it: its description, with its full name, and where its value comes from.
---@class ecs.SettingExplanation: ecs.SettingDesc
---@field name string The full name, such as "canvas.grid".
---@field owner string The plugin that declared the setting.
---@field hidden boolean
---@field value any The value in effect.
---@field layer "default"|"theme"|"preset"|"user"|"tool"|"run" The layer the value comes from: user is the user's settings file for every tool, and tool the one for this tool.
---@field file? string The file of that layer; missing for a plugin's default and for run.
---@field layers { default: any, theme: any, preset: any, user: any, tool: any, run: any } The value of each layer that sets it.
---@field refused? string Why the value of a layer above it is not in effect, such as "'gone.ttf' is not there"; missing when the setting takes every layer's value.

---Explains a setting: its value in effect, the layer it comes from, and what each layer says.
---@param name string The setting's full name, such as "canvas.grid".
---@return ecs.SettingExplanation? explanation The setting, its value and its layers; nil if it is not declared.
---@return string? message Why it cannot be explained.
function ecs.setting.explain(name) end

-- Timers

---@class ecs.Timer
local Timer = {}

---Stops the timer. A timer that already ended does nothing.
function Timer:stop() end

---@class ecs.timer
ecs.timer = {}

---Starts a timer of the plugin. A panel's timer is stopped in its type's destroy, as its subscriptions end there.
---@param seconds number More than 0, or 0 for a one-shot timer.
---@param repeats boolean true: it runs every seconds until stopped; false: it runs once.
---@param callback fun() Runs on the main thread when the time comes.
---@return ecs.Timer timer The timer, which stops it.
function ecs.timer.start(seconds, repeats, callback) end

-- Workers: Lua scripts on threads of their own (DESIGN 3.4)

---A worker that ecs.worker.start started.
---@class ecs.Worker
---@field running boolean Whether its script still runs: it has not ended, and was not stopped.
local Worker = {}

---Sends a copy of a value to the worker, which its ecs.worker.receive gives. A worker that ended or was stopped gets nothing.
---@param value any Nil, a boolean, a number, a text, or a table of them, which string.buffer encodes; a function, a handle or a struct is an error.
function Worker:send(value) end

---Stops the worker: its script ends at its next receive, or within a few thousand instructions. Its message and done functions are not called again.
function Worker:stop() end

---@class ecs.WorkerDesc
---@field file string The script, a path in the plugin's folder.
---@field input? any A value that the script gets as its `...`, copied as messages are.
---@field message? fun(value: any) Gets each value that the script sends, on the main thread.
---@field done? fun(ok: boolean, result: any) Gets the end of the script: true and what it returned, or false and its error.

---@class ecs.worker
ecs.worker = {}

---Starts a worker: a Lua script that runs on a thread of its own, in a Lua state of its own. Lua only: a native plugin runs work with ECS_RunInBackground, or on threads of its own.
---@param desc ecs.WorkerDesc The script, its input, and the functions that get its messages and its end.
---@return ecs.Worker? worker The worker, which sends to it and stops it; nil if it did not start.
---@return string? message Why it did not start.
function ecs.worker.start(desc) end

---In a worker's script only: gives the oldest value that the plugin sent, waiting for one at most seconds, or without end. Gives nil when the time runs out.
---@param seconds? number How long to wait at most; without end if missing.
---@return any value The value, or nil if the time ran out.
function ecs.worker.receive(seconds) end

---In a worker's script only: sends a copy of a value to the plugin, whose message function gets it.
---@param value any Nil, a boolean, a number, a text, or a table of them, which string.buffer encodes; a function, a handle or a struct is an error.
function ecs.worker.send(value) end

-- Panels

---Where a panel is in its OS window, in its surface pixels: panel.place.
---@class ecs.PanelPlace
---@field x number The panel's left edge, from the window's.
---@field y number The panel's top edge, from the window's.
---@field windowWidth number The window's width.
---@field windowHeight number The window's height.

---A shape of the pointer, as ECSCursor names it in C: the arrow, the I-beam over typed text, the hand over a link, four arrows while something moves,
---two arrows across or up and down, a cross, a stroked circle where a drop cannot go, and no pointer, over a panel that draws its own.
---@alias ecs.Cursor "default"|"text"|"pointer"|"move"|"resizeX"|"resizeY"|"crosshair"|"notAllowed"|"none"

---A panel: a handle of type ecs.panel. Its data are fields, and what it does are methods.
---@class ecs.Panel
---@field title string The title its tab shows; setting it changes the tab.
---@field id integer Read only: the panel's id, which stays the same across sessions, and which events and ecs.layout.findPanel use.
---@field type string Read only: the name of the panel's type, such as "canvas.view".
---@field workspace integer Read only: the number of the workspace that the panel is in, from 1, as ecs.workspace.getCurrent gives it.
---@field unsaved boolean Whether the panel has unsaved work, which shows a mark on its tab; before it closes, the user is asked to save it.
---@field cursor ecs.Cursor The shape of the pointer while it is over the panel, or while the panel holds a press, such as "resizeX" over a number that a drag changes; elsewhere the core chooses. It stays until it is set again.
---@field place ecs.PanelPlace Read only: where the panel is in its OS window, and the window's size, in its surface pixels, so a popup's anchor can be anywhere in the window; zeros while it is not shown.
---@field badge string? Read only: the badge after the title, which setBadge sets, or nil.
---@field badgeColor string? Read only: the badge's colour, "#RRGGBBAA", or nil for the theme's text colour or no badge.
local Panel = {}

---Sets a badge after the panel's title, in its tab and its grip, such as how many messages came while the panel was not shown: a short text,
---framed in its colour. A lone panel's grip shows all the time while the panel has a badge, so the badge is seen.
---@param text? string The badge, such as "3"; nil or "" takes it away.
---@param color? ecs.Color Its colour, such as "error"; the theme's text colour if nil. The core keeps the colour, so a badge in a colour of the theme is set again when the theme changes.
function Panel:setBadge(text, color) end

---Asks for the panel to be drawn again.
function Panel:redraw() end

---Says whether the panel accepts typed text, and where its text cursor is. While the panel has focus and accepts text, it gets text events,
---and the system's input method shows its window beside the cursor. A key that runs a binding types no text.
---@param accept boolean true: the panel accepts typed text while it has focus; false: it does not.
---@param x? number The text cursor's rectangle, in surface pixels; 0 if missing.
---@param y? number The text cursor's top, in surface pixels; 0 if missing.
---@param width? number The text cursor's width, in surface pixels; 0 if missing.
---@param height? number The text cursor's height, in surface pixels; 0 if missing.
function Panel:setTextInput(accept, x, y, width, height) end

---Asks for the next key press, so a control that waits for a key, such as a row of a list of keys, gets one that runs something too (DESIGN 7.4): while
---the panel has the focus, the press goes to it alone, as a keyDown event, before the core prefix and the bindings, and types no text. It is the panel's
---next keyDown, as a modifier alone, a key that is held since before and one with AltGr, which no key combination has, go nowhere meanwhile. The mouse's back
---and forward buttons count too: the event names them "MouseBack" and "MouseForward", as keys tables do. A menu that is open keeps the keys. The panel waits
---no more once it got the press or lost the focus.
---@param take boolean true to ask for the next key press, or false to wait for it no more.
function Panel:takeNextKey(take) end

---Locks the pointer to the panel, which has the focus, such as a 3D view that turns while a button is held: the pointer hides and stays where it is, and the panel alone gets its
---events, whose moveX and moveY give how far the mouse moved, past the screen's edges too. The lock ends with unlockPointer, and when the user presses the core prefix, the panel loses
---the focus or fails, its OS window loses the keyboard, a menu or a message dialog opens, or a drag starts. The pointer then shows where it was, and the panel gets pointerUnlocked,
---whatever ended the lock. Nothing happens if the pointer is locked to the panel already.
---@return true|nil ok true if the pointer is locked.
---@return string? message Why it is not: the panel does not have the focus, the pointer is outside its OS window or in use, or the system cannot lock it.
function Panel:lockPointer() end

---Ends the pointer's lock to the panel (Panel:lockPointer). Nothing happens if the pointer is not locked to it.
function Panel:unlockPointer() end

---Says where the panel's controls are, such as its buttons and fields, so the core's grip does not cover them: near the panel's top edge, the
---grip shows only while the pointer is over none of them, and under the pointer, so a press on a control works the control, and a press beside
---them drags the panel. A panel that sets none shows its grip centred on its top edge. A new call replaces the list.
---@param rects? { x: number, y: number, width: number, height: number }[] The controls' rectangles, from the panel's corner, in its surface pixels; nil or an empty list sets none.
function Panel:setControls(rects) end

---Finds where the title bar of the panel's OS window shows the button that runs a function, an item of ecs.menu.add("ecs.titleBar", ...), as its last frame drew it,
---from the panel's corner, in its surface pixels, so a popup can open below the button.
---@param functionName string The function, such as "paint.palette".
---@return { x: number, y: number, width: number, height: number }? rect The button's rectangle, negative when it is above or to the left of the panel; nil while the panel is not shown, or the title bar does not show the button: it has no title bar, is too narrow, or has no such button.
function Panel:findTitleButton(functionName) end

---Sets the types of data that the panel accepts when data is dropped on it, such as "color" or "file-list".
---Data from other applications is "file-list", a list of paths, or "text". A new call replaces the list.
---@param types string[] The data types the panel accepts; an empty list accepts none.
function Panel:acceptDrops(types) end

---Starts dragging data from the panel, while a pointer button that was pressed on it is held, usually from its pointerDown or pointerMove event.
---The panel then gets no pointer moves until the release, and still gets its pointerUp; another panel under the pointer gets them. The panel under the pointer that accepts the type gets dragOver at each move, this panel too, and dragLeave when the data leaves it. On release of the button that was held as the drag started, it gets dragLeave, then a drop event. Another button does nothing meanwhile. Escape cancels, and sends dragLeave.
---@param type string The type of the data, such as "color".
---@param value? any The data: a value as in saved state.
---@return true|nil ok true if the drag started.
---@return string? message Why no drag starts: no pointer button that was pressed on the panel is held.
function Panel:startDrag(type, value) end

---Opens a popup next to a rectangle of the shown panel: below it, or above it if there is no room below.
---It closes when code closes it, on a press outside every popup while a menu is open, on Escape if it is a menu, and when the panel closes, fails or is hidden.
---@param desc ecs.PopupDesc The popup's type, place, size and functions.
---A desc without draw or a size above 0 is a misuse (ecs.check).
---@return ecs.Popup? popup The popup, which closes, draws again and resizes it; nil if the panel is not shown.
---@return string? message Why the popup is not opened.
function Panel:openPopup(desc) end

---An entry of a menu that the core shows (Panel:openMenu): it runs a function by its name, or its onClick; one with entries opens a submenu;
---a line and a heading only set entries apart.
---@class ecs.MenuEntry
---@field label? string What it says; the description of the function it runs if missing.
---@field run? string The name of a service function it runs on the menu's panel, void(handle<ecs.panel>) or void(). It shows the keys bound to it, and is dimmed, with why in its tooltip, when it cannot run now.
---@field onClick? fun() What it runs instead, after the menu closes.
---@field keys? string Keys shown at its end, as ecs.key.label takes them, such as "Ctrl+D" or "{canvas.copy}"; the keys bound to its function if missing.
---@field tooltip? string Shown when the pointer rests on it, such as why it cannot be used now.
---@field enabled? boolean false shows it dimmed, and it runs nothing; true if missing.
---@field checked? boolean true: it is on, and shows a mark in place of its keys.
---@field entries? ecs.MenuEntry[] A submenu's entries, which open beside it.
---@field line? boolean true: a line between entries, which has nothing else.
---@field heading? boolean true: its label names the entries below it, which a line sets apart; it cannot be chosen.
---@field named? boolean true: it makes something named by the search, such as a new file. A search's list shows it after what the search found, with the search after its label, and ecs.menu.search gives the search while it runs.

---Opens a menu of entries at the pointer, over the shown panel, as its right click would, or near the panel's top left corner when the pointer is
---not over it. The core draws it as it draws its own menus, and closes any other menu of the core. Long menus scroll, and typing searches the menu
---and its submenus (DESIGN 6.8). Choosing an entry closes the menu, then runs its function on the panel, or its onClick. The menu closes when the
---panel closes, fails or is hidden.
---An entry with no label and no run is a misuse (ecs.check).
---@param entries ecs.MenuEntry[] The entries, in order.
---@return true|nil ok true if the menu opened.
---@return string? message Why not: the panel is not shown.
function Panel:openMenu(entries) end

---Opens a menu of entries as openMenu does, with its top left corner at a place of the panel, such as below a control that opened it.
---@param entries ecs.MenuEntry[] The entries, in order.
---@param x number The place's left, in the panel's surface pixels; it may lie anywhere in the panel's OS window.
---@param y number The place's top.
---@return true|nil ok true if the menu opened.
---@return string? message Why not: the panel is not shown.
function Panel:openMenuAt(entries, x, y) end

---Shows the tool's tooltip below an anchor of the shown panel, as a popup's, or above it if there is no room below, in place of any other tooltip. The core
---draws it, as it draws its own: the text, wrapped, and the keys that do the same, dimmed below it. It takes no pointer events. It stays until it
---is hidden, another shows, or the panel closes, fails or is hidden; the plugin decides when it is due and when it goes. Both may name functions in
---braces, such as "{canvas.clear}", for the keys that run them now, as in ecs.key.text.
---@param x number The anchor's left edge, in the panel's surface pixels; it may lie anywhere in the panel's OS window.
---@param y number Its top.
---@param height number Its height.
---@param text? string The text.
---@param keys? string The keys that do the same, such as "Ctrl+S". A tooltip without text and keys is a misuse (ecs.check).
---@return boolean shown false if the panel is not shown, or no key runs what the keys name and there is no text.
function Panel:showTooltip(x, y, height, text, keys) end

---Hides the tool's tooltip, if the panel or one of its popups showed it.
function Panel:hideTooltip() end

---The picture a panel draws into: a handle of type ecs.surface, which a panel can pass to a service that draws. It is valid only while draw runs.
---A GPU surface is a texture that the gpu standard plugin draws into; it has no pixels, so its methods raise an error.
---@class ecs.Surface
---@field width integer
---@field height integer
---@field scale number Pixels per layout unit.
---@field type "pixels"|"gpu" The panel type's surface.
---@field kept boolean The pixels still hold the picture of the last draw, so draw may change only what changed. False for a new surface, such as after a resize, and for a GPU surface.
local Surface = {}

---Tells the core which rectangle the draw changed, so it shows only that; the core takes the rectangle around every one given.
---A draw that tells none changed the whole surface; one that tells an empty rectangle changed nothing.
---@param x integer The rectangle's left, in pixels.
---@param y integer The rectangle's top, in pixels.
---@param width integer The rectangle's width, in pixels.
---@param height integer The rectangle's height, in pixels.
function Surface:changed(x, y, width, height) end

---Fills a rectangle with one colour, such as to clear the surface. The rectangle is in pixels, and clipped to the surface.
---@param x integer The rectangle's left, in pixels.
---@param y integer The rectangle's top, in pixels.
---@param width integer The rectangle's width, in pixels.
---@param height integer The rectangle's height, in pixels.
---@param color ecs.Color It replaces the pixels.
function Surface:fill(x, y, width, height, color) end

---Sets a pixel. Pixels outside the surface are clipped. Lua only: C writes the surface's pixels directly.
---@param x integer The pixel's column.
---@param y integer The pixel's row.
---@param color ecs.Color The colour it takes, alpha and all.
function Surface:setPixel(x, y, color) end

---Lua only: C reads the surface's pixels directly.
---@param x integer The pixel's column.
---@param y integer The pixel's row.
---@return string color "#RRGGBBAA".
function Surface:getPixel(x, y) end

---Copies a row of pixels, clipped to the surface. Lua only: C writes the surface's pixels directly.
---@param y integer The row.
---@param bytes string|string.buffer|ffi.cdata* ARGB pixels, 4 bytes each in native byte order.
---@param x? integer The first pixel's column; 0 if missing.
function Surface:setRow(y, bytes, x) end

---@alias ecs.PanelEventType "pointerDown"|"pointerUp"|"pointerMove"|"wheel"|"keyDown"|"keyUp"|"focused"|"unfocused"|"shown"|"hidden"|"resized"|"drop"|"text"|"dragOver"|"dragLeave"|"pointerLeave"|"pointerUnlocked"

---@class ecs.PopupDesc
---@field type? "menu"|"tooltip" A menu takes the key presses while it is open, and Escape closes it; a tooltip takes no key presses and no pointer events, which go to what is under it. "menu" if missing.
---@field anchor? { x: number, y: number, height: number } The left edge, the top and the height of what it opens next to, in the panel's surface pixels.
---@field width number In layout units.
---@field height number In layout units.
---@field draw fun(surface: ecs.Surface) Draws the popup; what it leaves out is transparent.
---@field event? fun(event: ecs.PanelEvent) Gets pointer, wheel and key events, with positions in the popup's surface pixels, and text events while it accepts text (Popup:setTextInput); a tooltip gets none.
---@field closed? fun() Says the popup has closed; it is invalid afterwards.

---A popup of a panel: a handle of type ecs.popup.
---@class ecs.Popup
local Popup = {}

---Closes the popup, and the popups opened from it before it. Its closed function runs after the current callback returns.
function Popup:close() end

---Opens a popup from this one, such as a submenu from its menu: beside this popup, to its right, or to its left if there is no room on the right,
---with its top at the anchor's. It belongs to this popup's panel, and closes with this popup, before it.
---@param desc ecs.PopupDesc The popup's type, size and functions; its anchor's y is in this popup's surface pixels, and its x and height are not used.
---A desc without draw or a size above 0 is a misuse (ecs.check).
---@return ecs.Popup? popup The popup; nil if this popup has closed or its panel is not shown.
---@return string? message Why the popup is not opened.
function Popup:openPopup(desc) end

---Shows the tool's tooltip below an anchor of the popup, as Panel:showTooltip does for a panel. A tooltip shows no tooltip.
---@param x number The anchor's left edge, in the popup's surface pixels.
---@param y number Its top.
---@param height number Its height.
---@param text? string The text.
---@param keys? string The keys that do the same.
---@return boolean shown false if the popup has closed or is not shown yet, or no key runs what the keys name and there is no text.
function Popup:showTooltip(x, y, height, text, keys) end

---Hides the tool's tooltip, if this popup showed it. It also goes when the popup closes.
function Popup:hideTooltip() end

---Starts dragging data from the popup, as Panel:startDrag does from a panel, while a pointer button that was pressed on the popup is held.
---The popup gets no pointer moves until the release, and still gets its pointerUp; the data lands on a panel, not on a popup. Escape cancels the
---drag, and leaves the popup open.
---@param type string The type of the data, such as "color".
---@param value? any The data: a value as in saved state.
---@return true|nil ok true if the drag started.
---@return string? message Why no drag starts: no pointer button that was pressed on the popup is held.
function Popup:startDrag(type, value) end

---Asks for the popup to be drawn again.
function Popup:redraw() end

---Changes the popup's size, in layout units, and draws it again.
---@param width number The new width, in layout units.
---@param height number The new height, in layout units.
function Popup:setSize(width, height) end

---Says whether a menu popup accepts typed text, and where its text cursor is, as Panel:setTextInput does for a panel. While it is the newest
---menu and accepts text, it gets text events, the keys that type text type it, and the system's input method shows its window beside the
---cursor. A tooltip accepts none.
---@param accept boolean true: it accepts typed text; false: it does not.
---@param x? number The text cursor's rectangle, in the popup's surface pixels; 0 if missing.
---@param y? number The rectangle's top; 0 if missing.
---@param width? number The rectangle's width; 0 if missing.
---@param height? number The rectangle's height; 0 if missing.
function Popup:setTextInput(accept, x, y, width, height) end

---@class ecs.PopupItem
---@field label string
---@field keys? string Text of the keys that run it.
---@field enabled? boolean The user can choose it; true if missing.
---@field chosen? boolean It is the entry that Return runs.

---Says which entries a menu popup shows, in order, and which is chosen, so a test can read them. Call it again when they change.
---@param items ecs.PopupItem[] The entries.
function Popup:setItems(items) end

---@class ecs.PanelEvent
---@field type ecs.PanelEventType
---@field shift boolean
---@field ctrl boolean
---@field alt boolean
---@field super boolean
---@field altGr boolean AltGr, which is part of no key combination: a key pressed with it is text.
---@field x? number For pointer, wheel, dragOver and drop events.
---@field y? number For pointer, wheel, dragOver and drop events.
---@field button? integer For pointerDown and pointerUp.
---@field clicks? integer For pointerDown and pointerUp: the press's place in a row of quick presses there, as the system counts them; 2 for a double click.
---@field moveX? number For pointerMove: how far the pointer moved to the right since its last move. While it is locked (Panel:lockPointer), x and y stay, and this goes on.
---@field moveY? number For pointerMove: how far the pointer moved down since its last move.
---@field scrollX? number For wheel events: positive is to the right; Shift turns a wheel's up and down into it (DESIGN 7.2).
---@field scrollY? number For wheel events: positive is away from the user.
---@field key? string The key's name, such as "Return" or "A", for keyDown and keyUp, or "MouseBack" or "MouseForward", the buttons of the mouse that Panel:takeNextKey gives.
---@field place? string For keyDown and keyUp: the key at its place on a US keyboard, such as "W" for the key that types Z on a French one, so W, A, S and D lie together on every layout; "" when the system does not say, as for the buttons of the mouse.
---@field width? number For shown and resized.
---@field height? number For shown and resized.
---@field dataType? string For dragOver and drop: the type of the data, such as "color" or "file-list".
---@field value? any For dragOver and drop: the data.
---@field text? string For text: the typed text, UTF-8.

---@class ecs.PanelTypeDesc
---@field name string The local name, such as "view"; the type is "canvas.view".
---@field title? string The default title of tabs and menus.
---@field category? string The submenu of the menu Panel that lists the type within its plugins' folder, such as "Tiles". Missing: Other.
---@field open? string A function that shows a panel of the type, which the menu Panel runs, such as one that opens it beside another. Missing: the menu focuses one in the current workspace, or opens one.
---@field surface? "pixels"|"gpu" "pixels" if missing; "gpu" gives draw a GPU texture, which the gpu standard plugin draws into.
---@field stateVersion? integer The version of the saved state.
---@field continuous? boolean true: draw runs every frame while the panel is shown, for animation. false, or missing: draw runs only when the panel is shown, resized or asks with panel:redraw().
---@field redrawOn? string[] Names of events, such as "files.changed": each one emitted draws every panel of the type again. An event may be declared later or never.
---@field create? fun(panel: ecs.Panel, saved: any, version: integer): any Gives the panel's state.
---@field destroy? fun(state: any)
---@field draw? fun(state: any, surface: ecs.Surface, seconds: number) Seconds since the panel was last drawn.
---@field event? fun(state: any, event: ecs.PanelEvent)
---@field saveState? fun(state: any): any Gives the state to save in the session: only what the panel reads back when it opens again.
---@field testState? fun(state: any): any Gives what a test reads of the panel, test.panel(id).test, such as its elements' rectangles. Only a test asks for it, and the session never keeps it.
---@field save? fun(state: any): true|nil, string? Saves unsaved work: true, or nil and why not.

---@class ecs.panel
ecs.panel = {}

---Registers a panel type.
---@param desc ecs.PanelTypeDesc The type's local name, title, surface and functions.
---A registration that is not valid, such as a second one of a name, or a redrawOn event of a plugin that this one does not depend on, is a misuse (ecs.check).
function ecs.panel.registerType(desc) end

---A registered panel type in a list.
---@class ecs.PanelTypeEntry
---@field name string The panel type's name, such as "canvas.view", which ecs.layout.open takes.
---@field title string Its default title.
---@field plugin string The name of the plugin that registered it.
---@field description string That plugin's description, from its manifest.
---@field category? string The submenu of the menu Panel that it names, if any.

---Lists the registered panel types, so a plugin can offer to open them.
---@return ecs.PanelTypeEntry[] types Sorted by plugin, then by title.
function ecs.panel.listTypes() end

---Restarts the focused panel from its last saved state, if it failed. Keys can run it.
function ecs.panel.restart() end

---Reloads the plugin of the focused panel's type, as ecs.plugins.reload does. Keys can run it.
function ecs.panel.reloadPlugin() end

-- Layout and workspaces

---"window" is a new pop-out window, which needs no target.
---@alias ecs.Zone "default"|"center"|"left"|"right"|"top"|"bottom"|"window"

---@class ecs.layout
---@field moveToWorkspace1 fun() Moves the focused panel into workspace 1's focused group. Keys can run it.
---@field moveToWorkspace2 fun() Moves the focused panel into workspace 2's focused group. Keys can run it.
---@field moveToWorkspace3 fun() Moves the focused panel into workspace 3's focused group. Keys can run it.
---@field moveToWorkspace4 fun() Moves the focused panel into workspace 4's focused group. Keys can run it.
---@field moveToWorkspace5 fun() Moves the focused panel into workspace 5's focused group. Keys can run it.
---@field moveToWorkspace6 fun() Moves the focused panel into workspace 6's focused group. Keys can run it.
---@field moveToWorkspace7 fun() Moves the focused panel into workspace 7's focused group. Keys can run it.
---@field moveToWorkspace8 fun() Moves the focused panel into workspace 8's focused group. Keys can run it.
---@field moveToWorkspace9 fun() Moves the focused panel into workspace 9's focused group. Keys can run it.
---@field moveToWorkspace10 fun() Moves the focused panel into workspace 10's focused group. Keys can run it.
---@field moveToNewWorkspace fun() Moves the focused panel into a new workspace, after the last one and named after the panel's title; the current workspace stays shown. A tool has at most 10 workspaces. Keys can run it.
ecs.layout = {}

---Finds a panel by its id.
---@param id integer The panel's id, as a panel's id field gives it.
---@return ecs.Panel? panel The panel, or nil if no open panel has the id.
function ecs.layout.findPanel(id) end

---Finds an open panel of a type: one in the current workspace first, then one in any workspace.
---@param type string The panel type's full name, such as "console.log".
---@return ecs.Panel? panel The panel, or nil if no open panel has the type.
function ecs.layout.findByType(type) end

---Opens a panel. Not in a panel's or popup's draw.
---@param type string The panel type, such as "canvas.view".
---@param saved? any The saved state the panel starts from.
---@param target? ecs.Panel The panel to open it next to.
---@param zone? ecs.Zone Where, next to the target; "default" if missing.
---@return ecs.Panel? panel The new panel, or nil if it is not opened.
---@return string? message Why the panel is not opened.
function ecs.layout.open(type, saved, target, zone) end

---Shows a panel of a type, as the menu Panel does: focuses an open panel of the type in the current workspace, or else opens one there where
---ecs.layout.open puts it. Not in a panel's or popup's draw.
---@param type string The panel type, such as "keys.list".
---@return ecs.Panel? panel The panel, or nil if none is open and none opened.
---@return string? message Why no panel is shown.
function ecs.layout.openOrFocus(type) end

---Moves a panel next to another one, also from another workspace or OS window; or out into a new pop-out window with the zone "window". A panel alone in its OS window stays. Not in a panel's or popup's draw.
---@param panel ecs.Panel The panel to move.
---@param target? ecs.Panel Needed, except with the zone "window".
---@param zone? ecs.Zone "center" if missing.
---@return true|nil ok true if the panel moved.
---@return string? message Why the panel did not move.
function ecs.layout.move(panel, target, zone) end

---Closes a panel. If it has unsaved work, the user is asked first and may cancel. Not in a panel's or popup's draw.
---Keys run ecs.layout.close as the user's close: it closes the focused panel, unless its group is locked.
---@param panel ecs.Panel The panel to close.
---@return boolean closed true if the panel closed; false if the user kept its unsaved work.
function ecs.layout.close(panel) end

---Focuses a panel, and shows its workspace, group and OS window.
---@param panel ecs.Panel The panel to focus.
function ecs.layout.focus(panel) end

---Gives the focused panel.
---@return ecs.Panel? panel The focused panel of the shown workspace, or nil if it has none.
function ecs.layout.getFocus() end

---Focuses the panel on the left of the focused one. Keys can run it.
function ecs.layout.focusLeft() end

---Focuses the panel on the right of the focused one. Keys can run it.
function ecs.layout.focusRight() end

---Focuses the panel above the focused one. Keys can run it.
function ecs.layout.focusUp() end

---Focuses the panel below the focused one. Keys can run it.
function ecs.layout.focusDown() end

---Moves the focused panel into the group on its left, or along that edge of the OS window if there is none. Keys can run it.
function ecs.layout.moveLeft() end

---Moves the focused panel into the group on its right, or along that edge of the OS window if there is none. Keys can run it.
function ecs.layout.moveRight() end

---Moves the focused panel into the group above it, or along that edge of the OS window if there is none. Keys can run it.
function ecs.layout.moveUp() end

---Moves the focused panel into the group below it, or along that edge of the OS window if there is none. Keys can run it.
function ecs.layout.moveDown() end

---Shows the next tab of the focused panel's group. Keys can run it.
function ecs.layout.nextTab() end

---Maximizes the focused panel's group, or restores it. Keys can run it.
function ecs.layout.maximize() end

---Pops the focused panel out into a new OS window, unless it is locked or alone in its OS window. Keys can run it.
function ecs.layout.popOut() end

---Closes the panels of the focused panel's group, unless it is locked. Keys can run it.
function ecs.layout.closeGroup() end

---Locks the focused panel's group, or unlocks it. Keys can run it.
function ecs.layout.lock() end

---Opens the last closed panel again. Keys can run it.
function ecs.layout.reopen() end

---Builds every workspace again from the preset, or from the session the command line named, after asking about unsaved work. The plugins keep running. Keys can run it.
function ecs.layout.reset() end

---@class ecs.workspace
---@field switch1 fun() Switches to workspace 1. Keys can run it.
---@field switch2 fun() Switches to workspace 2. Keys can run it.
---@field switch3 fun() Switches to workspace 3. Keys can run it.
---@field switch4 fun() Switches to workspace 4. Keys can run it.
---@field switch5 fun() Switches to workspace 5. Keys can run it.
---@field switch6 fun() Switches to workspace 6. Keys can run it.
---@field switch7 fun() Switches to workspace 7. Keys can run it.
---@field switch8 fun() Switches to workspace 8. Keys can run it.
---@field switch9 fun() Switches to workspace 9. Keys can run it.
---@field switch10 fun() Switches to workspace 10. Keys can run it.
---@field menu fun() Shows the menu of workspaces, by number and name; an entry switches to its workspace. Keys can run it.
ecs.workspace = {}

---Counts the workspaces. Their numbers may have gaps, as a workspace left without panels goes: ecs.workspace.list gives the numbers they have.
---@return integer count How many workspaces there are.
function ecs.workspace.getCount() end

---Gives the workspace that shows.
---@return integer number The shown workspace, from 1; 0 while the tool starts, before its workspaces are there.
function ecs.workspace.getCurrent() end

---Gives a workspace's name.
---@param number integer From 1 to 10; another is a misuse (ecs.check).
---@return string? name The workspace's name, or nil if no workspace has the number.
function ecs.workspace.getName(number) end

---A workspace, as ecs.workspace.list gives it.
---@class ecs.WorkspaceEntry
---@field number integer From 1.
---@field name string

---Lists the workspaces, so a plugin finds every workspace without asking each number.
---@return ecs.WorkspaceEntry[] workspaces In the order of their numbers.
function ecs.workspace.list() end

---Shows a workspace. Keys run it as ecs.workspace.switch1 to switch10. A number that no workspace has makes an empty one, which goes again once
---another is shown, unless a panel was put in it.
---@param number integer From 1 to 10; another is a misuse (ecs.check).
function ecs.workspace.switch(number) end

-- App

---@class ecs.app
---@field name string The tool's name, as its preset gives it to users, such as "Paint": for a plugin that serves any tool and says which it runs in.
---@field id string The tool's id, its preset's, such as "com.example.paint", by which the system tells the tools apart.
---@field version string The tool's version, its preset's, such as "1.2.0".
---@field menu fun() Opens the title bar's menus, the tool's menu: their first one, where Left and Right go to the others; or, when the title bar does not show them all, one menu with them as submenus near the focused panel. Keys can run it.
ecs.app = {}

---Opens a URL with the system's program for it, such as a web page in the browser, or a folder's file:// URL in the file manager. A test opens nothing, and logs the URL.
---@param url string The URL.
---@return boolean opened false if the system cannot open it, which is logged.
function ecs.app.openURL(url) end

---Tells whether OpenECS runs fresh, started with --fresh: its folder is an empty temporary one, removed at quit, so nothing of the user's is read
---and nothing the run keeps lasts. A plugin that keeps files of its own elsewhere, such as in a project, neither reads nor writes them in a fresh run.
---@return boolean fresh
function ecs.app.isFresh() end

---Tells whether OpenECS runs headless, started with --headless: there are no windows, panels and dialogs, while services, timers, events, workers and
---background work run. A plugin leaves out what only a user at the tool needs.
---@return boolean headless
function ecs.app.isHeadless() end

---Tells whether a test runs the tool, with --test. A plugin that reaches the user's own things by itself leaves them alone then: a sound plays on no
---real device, and a gamepad that lies on the desk presses nothing.
---@return boolean test true too in a run that only writes the definitions, which loads every plugin.
function ecs.app.isTest() end

---Tells whether one of the tool's windows has the keyboard's focus, so what the user does is meant for it: for a plugin that reads a device by itself,
---such as a gamepad, which every running program hears.
---@return boolean focused false in a headless run, which has no windows.
function ecs.app.isFocused() end

---Quits, as the main window's close button does: the user is asked about unsaved work first and may cancel. Keys can run it.
function ecs.app.quit() end

-- Plugins

---A plugin in the plugin folders, as ecs.plugins.list gives it.
---@class ecs.PluginInfo
---@field name string
---@field version string
---@field description string
---@field enabled boolean Its code runs.
---@field failed boolean Its code failed to start.
---@field depends string[] The names of the plugins it depends on.
---@field origin "tool"|"user"|"openecs" The folder it comes from: the preset's own plugins, the user's plugin folder, or the plugins that OpenECS ships.
---@field folder string Its own folder's path, ending with a separator.

---@class ecs.plugins
ecs.plugins = {}

---Lists every plugin in the plugin folders, loaded or not; a plugin whose manifest is not valid is reported in the log and left out.
---@return ecs.PluginInfo[] plugins
function ecs.plugins.list() end

---Enables a plugin, and the plugins it depends on, when the current pass of the main loop ends. The core emits ecs.pluginsChanged after it.
---@param name string The plugin's name.
function ecs.plugins.enable(name) end

---Disables a plugin when the current pass of the main loop ends, after asking about the unsaved work of its panels, which become placeholders. A plugin that an enabled plugin depends on is not disabled, which is reported. The core emits ecs.pluginsChanged after it.
---@param name string The plugin's name.
function ecs.plugins.disable(name) end

---Reloads a plugin, and the plugins that depend on it, when the current pass of the main loop ends: disables them without asking, as their panels keep their state in placeholders, and enables them again from their files. A plugin that cannot be started again is reported, and starts when its files change while ecs.reloadPlugins is on.
---@param name string The plugin's name: an enabled plugin, or one that a reload failed to start.
function ecs.plugins.reload(name) end

-- Profile

---A pass of the main loop, as ecs.profile.get gives it: the seconds of each of its steps (DESIGN 3.1).
---@class ecs.ProfilePass
---@field wait number Waiting for input, a timer or a frame.
---@field input number Handling input.
---@field timers number Running timers.
---@field events number Delivering events, and the rest of the pass before the frame.
---@field layout number Updating the layout and the popups.
---@field panels number Panels drawing.
---@field upload number Copying the panels' pixels to their textures.
---@field interface number The core's own interface.
---@field present number Presenting the OS windows.

---A plugin's or a panel's time in the last whole second, as ecs.profile.get gives it.
---@class ecs.ProfileTime
---@field name string? A plugin's name; "ecs" is the core's own callbacks and services.
---@field id integer? A panel's id.
---@field type string? A panel's type.
---@field seconds number Its time in that second: a plugin's own, without the plugins it called; a panel's Draw with the plugins it called.
---@field longest number Its longest call, in seconds.
---@field calls integer

---A Lua function's time in the last whole second, as LuaJIT's sampling profiler counted it, as ecs.profile.get gives it.
---@class ecs.ProfileFunction
---@field name string Its file, from its plugin's folder, and its name or the line where it starts, such as "init.lua:element".
---@field plugin string The plugin whose folder holds the file; "ecs" for the core's own Lua code.
---@field samples integer The samples that found it running, one each millisecond.
---@field seconds number Its time in that second, from its samples.

---Where the main thread's time went, as ecs.profile.get gives it.
---@class ecs.Profile
---@field passes ecs.ProfilePass[] The last passes of the main loop, the oldest first.
---@field plugins ecs.ProfileTime[] The plugins whose code ran in the last whole second, the most time first.
---@field panels ecs.ProfileTime[] The panels that drew in the last whole second, the most time first.
---@field functions ecs.ProfileFunction[] The 50 Lua functions that took the most of the last whole second, the most first.

---@class ecs.profile
ecs.profile = {}

---Gives where the main thread's time went while the setting ecs.profile is on (DESIGN 3.5).
---@return ecs.Profile? profile nil while ecs.profile is off.
function ecs.profile.get() end

-- Session

---@class ecs.session
ecs.session = {}

---Writes the session to a file: the plugins' state, the workspaces and the panels with their saved state. Quitting still saves the tool's last session.
---A tool that keeps a session for each of its documents, such as a project, saves it there and opens it with ecs.session.open.
---@param path string The file. Missing folders are created.
---@return true|nil ok true if the session is written.
---@return string? message Why the session is not saved.
function ecs.session.save(path) end

---Opens a session in place of the current one: it asks about unsaved work, and once the current pass of the main loop ends, OpenECS saves the tool's last session, stops and starts again from the session.
---@param path string A session file. A preset is refused; ecs.session.openPreset opens it.
---@return true|nil ok true if the session will open once the current pass of the main loop ends.
---@return string? message Why the session is not opened: the file is not a session, the user keeps the unsaved work, or a test runs.
function ecs.session.open(path) end

---Opens a preset's tool in place of the current one, as ecs.session.open opens a session. The tool starts from its last session if it has one.
---@param nameOrPath string A preset's name, looked up in the user's presets, then in the first-party presets; or a path, which has a '/' or ends with .lua.
---@return true|nil ok true if the tool will open once the current pass of the main loop ends.
---@return string? message Why the preset is not opened: the file is not a preset, the user keeps the unsaved work, or a test runs.
function ecs.session.openPreset(nameOrPath) end

---A preset in the list of presets.
---@class ecs.PresetEntry
---@field name string The file's name without .lua, or the whole path of a preset that no name finds, as it is in another folder. ecs.session.openPreset takes both.
---@field path string The file's path.
---@field appID string The tool's app id.
---@field appName string The tool's name.
---@field lastUsed? integer When its tool was opened last, in seconds since 1970. Missing if it was not.

---Lists the presets that OpenECS knows: those that a name finds, the user's presets, then the first-party presets, and those in other folders that
---were opened, until ecs.session.forgetPreset. A name in both is listed once, from the user's presets.
---A file that cannot be read is reported and left out, and so is a preset with listed = false.
---@return ecs.PresetEntry[] presets Sorted by name.
function ecs.session.listPresets() end

---Forgets that a preset was opened: one that no name finds leaves the list of presets until it is opened again, and another loses its lastUsed. Its
---files, and what its tool keeps, stay.
---@param nameOrPath string The preset's name or path, as ecs.session.openPreset takes them.
---@return true|nil ok true if it is forgotten.
---@return string? message Why it is not: it was not opened, or the list of the opened ones cannot be written.
function ecs.session.forgetPreset(nameOrPath) end

-- Menus

---An item of a menu, which ecs.menu.add adds (DESIGN 6.11). The first item of the table is the function it runs.
---@class ecs.MenuItem
---@field [1]? string The service function it runs, void(handle<ecs.panel>) or void(); nil for an item that opens the submenu of entries.
---@field label? string|fun(panel: ecs.Panel?): string? What it says, or a function that gives it now, such as "Restore" in place of "Maximize"; the function's description if missing. An item of entries without a label puts the entries in its place.
---@field group? string The group it stands in, such as "clipboard"; lines set the groups apart, and they follow the lowest order in each. The menu's group without a name if missing.
---@field order? number Its place in its group, smaller first; 0 if missing. Items of one order keep the order in which they were added.
---@field enabled? fun(panel: ecs.Panel?): boolean|string Whether it can be used now: true, or false or a text that says why not, which its dimmed entry's tooltip shows.
---@field checked? fun(panel: ecs.Panel?): boolean Whether it is on now, so its entry shows a mark.
---@field entries? fun(panel: ecs.Panel?): ecs.MenuEntry[] The entries of its submenu, made each time its menu opens, as Panel:openMenu takes them.
---@field side? "right" A button of the title bar at its right end.
---@field look? "field" A button of the title bar that looks like a text field, with the keys that run its function.
---@field width? number A button's width in layout units; as wide as its label and keys if missing.

---@class ecs.menu
ecs.menu = {}

---Adds an item to a menu: a menu of the title bar that the preset names, such as "File"; "ecs.panel", every panel's menu; a panel type of the
---plugin, such as "canvas.view", whose panels' menu shows it after the core's entries; or "ecs.titleBar", the title bar's buttons. Each function
---of the item runs with the panel the menu is for, the focused one for the title bar. The item goes when the plugin stops.
---@param menu string The menu.
---@param item ecs.MenuItem The item.
---An item with neither a function nor entries, or a panel type that is not the plugin's, is a misuse (ecs.check).
function ecs.menu.add(menu, item) end

---Gives what was typed into the menus' search while the chosen entry runs, such as the name of what an entry with named makes (DESIGN 6.8).
---@return string? search The search, empty when nothing was typed; nil when no entry runs.
function ecs.menu.search() end

-- Keys

---@class ecs.key
ecs.key = {}

---Gives one of the plugin's functions a default key: for the whole tool, with nil; for one of the plugin's panel types; with the plugin's own name,
---for all of its panel types; or, with the scope "prefix", after the core prefix. A key for a panel type wins over the same key for the plugin, and
---that over the whole tool's. The core's keys win over a plugin's. Two plugins that bind one key for the whole tool or after the prefix are an error:
---neither runs until the preset or the user's settings bind it. Presets and the user's settings can change any of them.
---@param scope string? nil for the whole tool, one of the plugin's panel types, by its full name, such as "canvas.view", the plugin's name, such as "canvas", or "prefix".
---@param key string A key combination, such as "Ctrl+E". A character is the key that types it by itself on the user's keyboard, else the key at its place on a US keyboard (DESIGN 7.3).
---@param functionName string A service function, such as "canvas.clear".
---A scope that is neither the plugin's name nor one of its panel types, a function for the whole tool or after the prefix that is not the
---plugin's, or a text that is not a key combination, is a misuse (ecs.check).
function ecs.key.bind(scope, key, functionName) end

---A key binding of the keys tables in effect, as ecs.key.list gives it.
---@class ecs.KeyBinding
---@field key string The key combination, as written.
---@field function string|false The function it runs, or false for a key that it removes from the layers below.
---@field scope string? nil for the whole tool, "prefix" for the keys after the core prefix, a plugin's name for all of its panel types, or a panel type.
---@field layer "default"|"preset"|"user"|"tool" user is the user's settings file for every tool, and tool the one for this tool.
---@field workspace boolean It comes from the current workspace's keys.
---@field active boolean It is the binding of its key that runs in its scope.
---@field clash? true A plugin's key for the whole tool or after the prefix that another plugin binds too, so neither runs until the preset or the user's settings bind it.

---A function that a key can run, as ecs.key.functions gives it.
---@class ecs.KeyFunction
---@field name string
---@field description string
---@field owner string Its plugin's name, or "ecs" for the core's.
---@field panel boolean It takes the focused panel.

---Lists every key binding of the keys tables in effect: the core's settings file, the plugins' keys for their panel types, the preset, the current
---workspace and the user's settings (DESIGN 7.8).
---@return ecs.KeyBinding[] bindings
function ecs.key.list() end

---Lists what a press of a key runs now where a key of a scope works, so a control that binds a key can say what the key does already: the bindings that run.
---The whole tool's scope is every panel, so a key may run several functions there, such as one of a panel type and one everywhere else. The list is empty for a
---key that runs nothing there, also when it is removed or clashes (DESIGN 7.8).
---@param scope string? As ecs.key.set takes it: nil for the whole tool.
---@param key string A key combination, such as "Ctrl+E".
---@return ecs.KeyBinding[] bindings
---A text that is not a key combination, or a scope of another kind, is a misuse (ecs.check).
function ecs.key.uses(scope, key) end

---Changes a key for every tool, in the user's settings file, and writes the file. A key that the user's file for this tool has in the scope is changed there,
---as that file wins.
---@param scope string? nil for the whole tool, "prefix" for the keys after the core prefix, a plugin's name for all of its panel types, such as
---"canvas", or a panel type, such as "canvas.view".
---@param key string A key combination, such as "Ctrl+E".
---@param functionName string|false|nil A function's name binds the key; false removes it from the layers below; nil takes the user's binding out of both files.
---@return true|nil ok true if the key is set and written.
---@return string? message Why the key is not set.
---A text that is not a key combination, or a scope or function of another kind, is a misuse (ecs.check).
function ecs.key.set(scope, key, functionName) end

---Changes a key for this tool alone, in the user's settings file for the tool, which wins over the one for every tool, and writes the file.
---@param scope string? As ecs.key.set takes it.
---@param key string A key combination, such as "Ctrl+E".
---@param functionName string|false|nil A function's name binds the key; false removes it from the layers below; nil takes the key out of the tool's file, so the user's binding for every tool applies, or those of the layers below.
---@return true|nil ok true if the key is set and written.
---@return string? message Why the key is not set.
---A text that is not a key combination, or a scope or function of another kind, is a misuse (ecs.check).
function ecs.key.setForTool(scope, key, functionName) end

---Lists the functions that a key can run: those that take no arguments, or the focused panel.
---@return ecs.KeyFunction[] functions
function ecs.key.functions() end

---Gives keys as the user's keyboard labels them, to show them (DESIGN 7.3): on a German keyboard, "Alt+W, /" is "Alt+W, -", the key at the place of a US
---keyboard's /. The core shows the keys of its menus, of a plugin's menu entries and of tooltips so itself. A panel that shows keys draws again when a key
---or the keyboard layout changes.
---@param keys string A key combination as its binding has it, such as "Ctrl+E"; a function in braces, such as "{canvas.clear}", for the key that runs it now, as in ecs.key.text; or several with ", " between them. A function that no key runs is left out, and a part that is neither, such as "Click", stays as it is.
---@return string label
function ecs.key.label(keys) end

---Puts the keys into a text that names functions in braces, to show it (DESIGN 7.3): "Press {canvas.clear} to empty it" is "Press Delete to empty it", with
---the key that runs the function now, wherever the preset or the user moved it, as the user's keyboard labels it. Of several keys, it is the one that the
---menus show for the panel whose callback runs, else one of another panel type's. {ecs.prefix} is the core prefix. A function that no key runs shows its
---description, in quotes; in round brackets of its own, as in "Search ({ui.find})", it goes with them. Braces around anything else stay. The core does so
---itself for tooltips and a preset's hint. A panel that shows keys draws again when a key or the keyboard layout changes.
---@param text string
---@return string filled The text with the keys.
function ecs.key.text(text) end

-- Events

---@class ecs.Subscription
local Subscription = {}

---Ends the subscription. One that already ended does nothing.
function Subscription:unsubscribe() end

---@class ecs.event
ecs.event = {}

---Declares an event that the plugin emits.
---@param name string The local name, such as "changed"; the event is "canvas.changed".
---@param description string What the event says, for the user and for other plugins.
function ecs.event.declare(name, description) end

---Emits a declared event of the plugin.
---@param name string The full name, such as "canvas.changed".
---@param value? any The event's value, which each subscriber gets.
function ecs.event.emit(name, value) end

---Subscribes to an event, such as "ecs.panelOpened".
---@param name string The event's full name, such as "canvas.changed".
---@param callback fun(name: string, value: any) Gets the event's name and value, each time it is emitted.
---@return ecs.Subscription subscription The subscription, which ends it.
function ecs.event.subscribe(name, callback) end

-- Handles

---A value that stands for an object of a plugin, typed by name, such as "canvas.brush".
---@class ecs.Handle

---@class ecs.handle
ecs.handle = {}

---Registers a handle type of the plugin.
---@param name string The local name, such as "brush"; signatures name it "handle<canvas.brush>".
function ecs.handle.registerType(name) end

---Makes a function of the plugin a method of one of its handle types, so a handle's user calls it on the handle: `socket:send(data, true)`.
---@param type string The handle type's local name, such as "brush".
---@param method string The method's name, such as "paint".
---@param functionName string The local name of one of the plugin's functions, registered with ecs.service.register, whose first parameter is a handle of the type.
function ecs.handle.addMethod(type, method, functionName) end

---Makes a handle that stands for a Lua value. Lua only: in C, a handle is the object's pointer.
---@param name string A handle type of the plugin, by its local name, such as "brush".
---@param value any The Lua value that the handle stands for.
---@return ecs.Handle handle The new handle.
function ecs.handle.new(name, value) end

---Gives back the value of a handle of the plugin's type. Lua only: in C, a handle is the object's pointer.
---@param handle ecs.Handle A handle that ecs.handle.new made.
---@param name string The handle's type, by its local name.
---@return any value The Lua value the handle stands for.
function ecs.handle.value(handle, name) end

-- Structs

---Plain data with fixed fields, typed by name, such as "geometry.vec2": cdata of its type's own FFI type, laid out as C, with its type's methods and operators. A function also takes a table of its fields.
---@class ecs.Struct: { [string]: any }

---@class ecs.struct
ecs.struct = {}

---Registers a struct type of the plugin, before the functions whose signatures name it.
---@param name string The local name, such as "vec2"; signatures name it "struct<geometry.vec2>".
---@param fields string Its fields in order, as a signature writes parameters: "float x, float y". A field may be a list of a fixed length, "float m[16]", or another struct, "struct<geometry.vec2> position"; a struct of one list without a name, "float[16]", is that list. Fields are bool, int, int64, float, double, color or struct.
function ecs.struct.register(name, fields) end

---Makes a function of the plugin a method of one of its struct types, so Lua calls it on a struct: `a:length()`. A method named add, sub, mul, div, mod, pow, unm, concat, eq, lt, le, len or tostring is also Lua's operator: `a + b` calls add.
---@param type string The struct type's local name, such as "vec2".
---@param method string The method's name, such as "length".
---@param functionName string The local name of one of the plugin's functions, registered with ecs.service.register, whose first parameter is a struct of the type.
function ecs.struct.addMethod(type, method, functionName) end

---Makes a struct from a table of its fields, or a copy of a struct of its type. Other fields of the table are left out. Lua only: in C, a struct is a
---C structure with the fields in their order, which C declares and copies as any other.
---@param name string The struct type, by its full name, such as "geometry.vec2".
---@param fields table|ecs.Struct A table with every field of the type, or a struct of the type.
---@return ecs.Struct struct The new struct.
function ecs.struct.new(name, fields) end

-- Services

---@class ecs.ServiceFunction
---@field sig string The signature, such as "int(string count, float scale)". Types: void, bool, int, int64, float, double, color, string (string<path> when it is a path, which comes full from outside the tool), buffer, value, value<Type> (a value whose Lua type is Type), handle<name> (handle<name>? when it may be nil), struct<name>, fn<signature>, out before a type, and keep before a callback that the function keeps after it returns.
---@field doc? string One line that says what the function does, which menus show. Lines after it say what its parameters and result are: "@param name text" for a parameter the signature names, and "@return text".
---@field fn function
---@field outside? boolean Offers the function outside the tool, such as to a script, which calls it with OpenECS --call, and whose arguments the plugin does not choose: the function checks what they mean, and says why it fails. What it takes and gives is data with names, so no parameter or output is a handle or a function, but for one: a function whose work ends after it returns takes a last "keep fn<void(...)> done", before "out string error" if it has one, and calls it once with all that it gives, a last "string error" saying why it failed. A parameter that is a path is a "string<path>": a relative path from outside starts at the folder where OpenECS was started, and the function gets the full one.

---@class ecs.service
ecs.service = {}

---Registers functions of the plugin, by their local names: { clear = {...} } of the plugin canvas registers "canvas.clear".
---@param functions table<string, ecs.ServiceFunction> The functions, by their local names, each with its signature, description and Lua function.
---A registration that is not valid, such as a bad signature or a second one of a name, is a misuse (ecs.check).
function ecs.service.register(functions) end

---Gets a registered function.
---@param name string Such as "canvas.clear".
---@param signature? string The signature the caller expects.
---@return function? callback The function, to call as any Lua function.
---@return string? message Why the function is not available.
function ecs.service.get(name, signature) end

---Tells whether a function that another plugin gave to keep, for a parameter "keep fn<...>", runs nothing any more, as that plugin was disabled or
---reloaded, or failed. What kept it then takes away what it was for, such as a menu's entry, and drops it. The event "ecs.pluginsChanged" tells when to
---ask. The function may be one of Lua's or of C's.
---@param callback function The function, as the parameter gave it.
---@return boolean isGone false for one that still runs, and for a function that came another way, such as in a table.
function ecs.service.isGone(callback) end

---A parameter or a result of an offered function, or a field of its struct. A field that says nothing is missing.
---@class ecs.OfferedParameter
---@field name string The name in the signature; "result" for the function's own result.
---@field type "bool"|"int"|"int64"|"float"|"double"|"color"|"string"|"buffer"|"value"|"struct"
---@field description? string
---@field optional? true An argument that may be left out: a missing bool is false, and a missing value nil.
---@field path? true A text that is a path, "string<path>" in the signature.
---@field luaType? string The Lua type that the signature names for a value.
---@field struct? string The struct type, such as "geometry.vec2".
---@field fields? ecs.OfferedParameter[] The struct's fields in order; a struct that is a list has one, without a name.
---@field count? integer The length of a struct's field that is a list.

---A function that is offered outside the tool.
---@class ecs.OfferedFunction
---@field name string Such as "todo.addTask".
---@field description? string
---@field parameters ecs.OfferedParameter[] What it takes.
---@field results ecs.OfferedParameter[] What it gives.

---Lists the functions that are offered outside the tool, sorted by name.
---@return ecs.OfferedFunction[] functions
function ecs.service.listOffered() end

---Calls a function that is offered outside the tool, for a plugin that lets something outside use them, such as a server. The plugin needs no
---dependency on the function's plugin. The arguments are checked first, and a call that misuses the function fails, while its plugin goes on.
---@param name string Such as "todo.addTask".
---@param arguments any[]|table<string, any>|nil A list of the arguments in their order, or a table by their names; nil for none. A relative path for a "string<path>" starts at the folder where OpenECS was started.
---@param done fun(result: any, error: string?) Called once, maybe before this returns, with what the function gave: nil for nothing, the value itself for one, and a table by their names for more, where the function's own result is named result. error says why the call failed, and is nil when it worked. It is called too when the plugin is disabled first.
function ecs.service.callOffered(name, arguments, done) end

-- Plugin

---A plugin's own life, apart from its panels: the state it saves in sessions, and what it does before the program exits.
---A plugin is created when its code runs at load, and destroyed before the program exits or when it is disabled, as a panel is created when it opens and destroyed when it closes.
---@class ecs.PluginDesc
---@field stateVersion? integer The version of the state it saves now; restoreState gets the version the state was saved with.
---@field saveState? fun(): any Gives the state to save in the session.
---@field restoreState? fun(saved: any, version: integer) Restores the state of a session, before its panels are created.
---@field destroy? fun() Runs before the program exits, or when the plugin is disabled, while timers and events still work.

---@class ecs.plugin
---@field name string
---@field version string
---@field folder string The folder the plugin was loaded from, ending with a separator, such as for its images.
ecs.plugin = {}

---Registers the plugin's description, once. saveState and restoreState go together.
---@param desc ecs.PluginDesc The plugin's state version and functions.
function ecs.plugin.register(desc) end

-- Clipboard

---@class ecs.clipboard
ecs.clipboard = {}

---Puts text on the system's clipboard.
---@param text string The text, UTF-8.
---@return true|nil ok true if the clipboard took the text.
---@return string? message Why it did not.
function ecs.clipboard.setText(text) end

---Gives the text on the system's clipboard.
---@return string text The clipboard's text, or an empty text if it holds none.
function ecs.clipboard.getText() end

---Puts data of a type on the system's clipboard, such as a PNG image.
---@param mimeType string Such as "image/png".
---@param bytes string|string.buffer|ffi.cdata* The data.
---@return true|nil ok true if the clipboard took the data.
---@return string? message Why it did not.
function ecs.clipboard.setData(mimeType, bytes) end

---Gives the clipboard's data of a type.
---@param mimeType string Such as "image/png".
---@return string? bytes The data, or nil if the clipboard holds none of that type.
---@return string? message Why there is none.
function ecs.clipboard.getData(mimeType) end

-- Paths

---@class ecs.path
ecs.path = {}

---Makes a path absolute and plain, so two paths of one file compare equal: a relative path starts at the program's folder,
---/ separates its folders, the . and .. it passes through are left out, and it ends with / only when it ended with a separator.
---@param path string Such as "art/../levels/one" or "C:\\Game\\art".
---@return string full Such as "/home/me/tool/levels/one" or "C:/Game/art".
function ecs.path.full(path) end

---Gets the tool's data folder, where its plugins keep what they make or download for the tool, such as runtimes: data/ in the tool's
---folder of OpenECS's folder. Every plugin of the tool shares it; it is made when this is first called.
---@return string? folder Such as "/home/me/.local/share/OpenECS/tools/org.example.Paint/data/", or nil if there is none.
function ecs.path.data() end

---Gives a folder or a file of OpenECS, such as for a launcher that opens it in the system's file manager. Another name is a misuse.
---@param name "openecs"|"presets"|"plugins"|"tool"|"install"|"log"|"examples" OpenECS's folder, which holds everything of the user's; the user's presets; the user's plugins; the tool's folder, with its settings, its last session and its data; the folder of OpenECS's program, with the plugins it ships; the log file; or the folder of the examples beside the program, whose presets show what a tool can do.
---@return string? path Its path, a folder's ending with a separator; nil if there is none, as OpenECS's own folders in a test, or the examples where OpenECS came without them.
function ecs.path.known(name) end

-- Dialogs

---@class ecs.DialogFilter
---@field name string Such as "Images".
---@field pattern string Such as "png;jpg".

---@class ecs.DialogDesc
---@field type? "openFile"|"saveFile"|"openFolder" "openFile" if missing.
---@field filters? ecs.DialogFilter[]
---@field location? string The folder or file the dialog starts at.
---@field many? boolean Lets the user choose more than one.

---@class ecs.dialog
ecs.dialog = {}

---Shows a file dialog. done gets the chosen paths, or nil if the user cancelled.
---@param desc ecs.DialogDesc The dialog's type, filters, start location and whether it takes many.
---@param done fun(files: string[]?) Gets the chosen paths on the main thread, or nil if the user cancelled, the dialog failed, or the plugin's code stops while the dialog is open.
---@return true|nil ok true if the dialog is shown.
---@return string? message Why the dialog is not shown.
function ecs.dialog.show(desc, done) end

---Shows a message in a dialog that the core draws, and waits for a button; no plugin code runs while it waits.
---Return presses the first button unless the user chooses another, and Escape or closing the window presses the last.
---@param title string The dialog's title.
---@param message string The message.
---@param buttons? string[] { "OK" } if missing.
---@return integer? button The pressed button's position, from 1; nil if the dialog cannot be shown.
---@return string? message Why it cannot be shown.
function ecs.dialog.showMessage(title, message, buttons) end

---Lets the user pick a colour from anywhere on the screen with the next click, also from another program's window. Where the desktop allows no program to do that, the user picks from the tool's own windows.
---It does not wait: done gets the answer later.
---@param done fun(color: string?) Gets the colour on the main thread, as "#RRGGBB", or nil if the user cancelled, another pick began, or the plugin's code stops meanwhile.
---@return true|nil ok true if the user can pick.
---@return string? message Why not.
function ecs.dialog.pickColor(done) end

-- Files: the shapes of manifests, presets, sessions and settings files, for editors. Write ---@type ecs.Manifest, for example, above the file's return.

---A plugin's manifest.lua.
---@class ecs.Manifest
---@field name string The plugin's name, which everything it registers starts with.
---@field version string Its version, such as "1.2.0".
---@field api integer The plugin API version it was written for.
---@field description? string
---@field depends? table<string, string> The plugins it needs, each with the lowest version it accepts, such as { ui = "0.1" }.
---@field type "native"|"lua" Where its code is: "native" is its library in its folder, named as the platform names libraries, such as libcanvas.so; "lua" is init.lua in its folder.

---What a tool is called and how the desktop knows it.
---@class ecs.AppDesc
---@field id string Names the tool's last session and its .desktop file, such as "org.example.Paint".
---@field name string
---@field icon? string The icon's path, relative to the preset's folder.
---@field categories? string[] The categories of the tool's desktop entry, such as { "Graphics" }; OpenECS --install writes them.
---@field mimeTypes? string[] The file types that the preset's open function takes, such as { "image/png" }, for the desktop's "Open with".

---A panel in a preset or session.
---@class ecs.PanelDesc
---@field type string The panel type, such as "canvas.view".
---@field state? any The saved state it starts from.
---@field stateVersion? integer The version of the state.
---@field id? integer The panel's id, which sessions keep.

---A node of a layout tree: a split, with its children as list items, or a group, with its panels.
---@class ecs.LayoutNode
---@field [integer] ecs.LayoutNode A split's children, in order.
---@field split? "horizontal"|"vertical" Makes the node a split.
---@field size? number A fixed size in layout units, along the parent split.
---@field share? number A share of the parent split's remaining space.
---@field panels? ecs.PanelDesc[] Makes the node a group.
---@field shown? integer The group's shown panel, from 1.
---@field locked? boolean The user cannot move or close the group's panels.
---@field maximized? boolean The group fills its OS window.
---@field width? number A pop-out window's width, in layout units.
---@field height? number A pop-out window's height, in layout units.

---A keys table: a key combination runs the function it names, and false removes a key that a lower layer binds.
---prefix holds the keys after the core prefix, a field named after a panel type the keys that work while such a panel has focus, and a field named
---after a plugin the keys that work while a panel of any of its types has focus.
---@class ecs.Keys
---@field prefix? table<string, string|false>
---@field [string] string|false|table<string, string|false>

---A workspace of a preset or session.
---@class ecs.WorkspaceDesc
---@field name string
---@field windows ecs.LayoutNode[] One layout tree for each OS window: the main window first, then the pop-out windows.
---@field keys? ecs.Keys Keys for this workspace.
---@field focus? integer The id of the focused panel.

---A preset, which describes a tool.
---@class ecs.Preset
---@field format integer The version of the file format.
---@field name string
---@field version string
---@field app ecs.AppDesc
---@field depends table<string, string> The plugins the tool needs, each with the lowest version it accepts.
---@field pluginsDir? string A folder looked in for plugins first, relative to the preset.
---@field open? string The function that files from the command line go to; its signature is void(string).
---@field settings? table<string, any> Values of settings, over the plugins' defaults.
---@field themes? table<string, table<string, any>> Named themes of the tool, which add to the core's.
---@field keys? ecs.Keys Keys for the whole tool.
---@field menus? string[] The menus of the title bar, in order, such as { "File", "Edit", "Panel", "Window" }: the plugins add their items to them with ecs.menu.add, and a menu without items is left out. { "File", "Panel", "Window" } if missing.
---@field listed? boolean false leaves the preset out of the list of presets.
---@field hint? string What to try first; the title bar that OpenECS draws shows it after the tool's name. It names a function in braces for the key that runs it now, as in "{panels.open} opens another panel", and {ecs.prefix} for the core prefix.
---@field workspaces ecs.WorkspaceDesc[]

---A session, which OpenECS writes: a preset with the state it was saved in.
---@class ecs.Session: ecs.Preset
---@field currentWorkspace? integer
---@field pluginState? table<string, { state: any, stateVersion: integer }> Each plugin's own state.
---@field enabled? string[] Plugins the user enabled that the preset does not depend on.
---@field disabled? string[] Plugins the user disabled, with the plugins that depend on them.
---@field preset? string The preset the session came from, by its name or its path, which gives its fields again when the session opens; the session keeps workspaces, currentWorkspace, pluginState, enabled and disabled.
---@field presetPanels? table<string, table<string, integer>> How many panels of each type each workspace of the preset had when the session was saved, by the workspace's name, which the core writes: the next start adds the panels and workspaces that the preset added since.

---The user's settings file, or the core's settings file. A field whose name has a dot is a setting.
---@class ecs.SettingsFile
---@field [string] any
---@field keys? ecs.Keys Keys for every tool.
---@field plugins? string[] Plugins that every tool loads.
---@field themes? table<string, table<string, any>> Values of settings for each theme, by its name, "dark" or "light", which add to the core's.

-- utf8, which plugins have from lua-compat-5.3 as Lua 5.3 has it, and LuaJIT lacks (DESIGN 9.6)

---@class utf8lib
---@field charpattern string The pattern of one UTF-8 character.
utf8 = {}

---Gives the UTF-8 text of code points.
---@param ... integer
---@return string
function utf8.char(...) end

---Gives an iterator over a text's characters: their positions and code points.
---@param text string
---@return fun(text: string, position: integer): integer, integer
---@return string
---@return integer
function utf8.codes(text) end

---Gives the code points of the characters that start between two positions.
---@param text string
---@param i? integer 1 if missing.
---@param j? integer i if missing.
---@return integer ...
function utf8.codepoint(text, i, j) end

---Gives the number of characters that start between two positions, or nil and the position of the first invalid byte.
---@param text string
---@param i? integer 1 if missing.
---@param j? integer -1 if missing.
---@return integer?
---@return integer? invalid
function utf8.len(text, i, j) end

---Gives the position where the n-th character, counted from i, starts.
---@param text string
---@param n integer
---@param i? integer 1 if n is 0 or more, #text + 1 otherwise.
---@return integer?
function utf8.offset(text, n, i) end

return ecs
