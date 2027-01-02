# OpenECS Design: Panels, surfaces, layout, and input

Part of [OpenECS Design](../DESIGN.md). Principles and section map are in [DESIGN.md](../DESIGN.md); user guide is in [GUIDE.md](../GUIDE.md).

## 4. Panel types and panels

A panel is a box in the layout. The core decides where the box is, how big it is, and whether it is visible or focused. The panel's type decides everything inside the box.

- **When panels run.** OpenECS does nothing unless something happens. Code runs because of input, timers that a plugin asks for, continuous drawing that a panel type asks for while it is visible, and background work that finished on another thread. Any other panel is drawn only when its content or its size changed. Panels in hidden workspaces are not drawn, but their timers keep running. An idle OpenECS uses no processor time.
- **State.** Each panel has its own state. A panel type can save it into the session and load it back, with a version number, so it can read older saves.
- **Unsaved work.** A panel can mark itself as having unsaved work and offer a save function. Plugins never block closing: before a panel with unsaved work closes, the core asks the user to Save, Discard or Cancel, whether the panel closes by itself, because the user quits, or because another session is being loaded.
- **Beyond the panel's box.** Only the core can do what crosses panel borders or belongs to the OS window: popups, such as menus, suggestions or tooltips, which may extend past the panel and the OS window; the pointer's shape and lock, which ends when the panel loses focus; and drag and drop of data between panels (7.9).

### 4.1 Panel type descriptor

```c
/// @brief Describes a panel type. Passed to ECSPanelType_Register.
typedef struct ECSPanelTypeDesc
{
    const char *name;        // the local name, such as "view"; the type is "canvas.view" (9.9)
    const char *title;       // default title for tabs and menus
    const char *category;    // the menu Panel's submenu of the type, such as "Tiles" (6.8), or nullptr for Other
    const char *open;        // a function that shows a panel of the type, which the menu Panel runs (6.8), or nullptr
    u32 stateVersion;        // version of the saved state
    ECSSurfaceType surface;  // ECSSurfaceType_Pixels or ECSSurfaceType_Gpu
    bool continuous;         // draw every frame while visible
    const char *const *redrawOn; // names of events that draw every panel of the type again (4.3)
    usz redrawOnCount;

    // required
    ECSPanelCreateFunction Create;       // SHUResult (ECSPanel panel, const ECSValue *savedState, u32 version, void **retState)
    ECSPanelDestroyFunction Destroy;     // void (void *state)

    // optional, NULL if unused
    ECSPanelDrawFunction Draw;           // void (void *state, ECSSurface *surface, f64 seconds)
    ECSPanelEventFunction Event;         // void (void *state, const ECSPanelEvent *event)
    ECSPanelSaveStateFunction SaveState; // SHUResult (void *state, ECSValue *retSavedState)
    ECSPanelSaveFunction Save;           // SHUResult (void *state): saves unsaved work
    ECSPanelTestStateFunction TestState; // SHUResult (void *state, ECSValue *retTestState): what a test reads (17.5)
} ECSPanelTypeDesc;
```

- A Lua panel type is a table with the same fields, in Lua's naming: `create`, `draw`, `saveState` and so on. Its functions are the methods of the plugin's class, and its state an object of it (1.1).
- `Draw` receives the time in seconds since the panel was last drawn, for animation.
- `Event` returns nothing, because events never ask for permission (8.1).
- `SaveState` gives only what the panel reads back when it opens again, such as its tab, folder or folds, so a session holds no more. `TestState` gives what a test reads of the panel, such as its elements' rectangles or the list it shows, as `test.panel(id).test` (17.5); only a test asks for it, and no session keeps it.
- Registration: `ECSPanelType_Register(plugin, &desc)`, and in Lua `ecs.panel.registerType(desc)`.
- `title` is the type's one name, which its tabs, the menu Panel (6.8) and a plugin's list of types show alike.
- `category` names what the type is for among its folder's plugins, such as `Tiles` or `Debug`: the menu Panel lists the type in that submenu (6.8), and `ECSPanelType_List` gives it. Without one, the type is under Other. A category groups the types of every plugin of one folder, so a tool of several plugins puts each panel by what it is for, not by the plugin that registers it.
- `open` names a service function, `void()` or `void(handle<ecs.panel>)`, which the menu Panel runs to show a panel of the type, such as one that opens it beside another panel or in a workspace of its own. Without it, or while no plugin registers it, the menu focuses an open panel of the type in the current workspace, or opens one there where `ECSLayout_Open` puts it without a target.
- `ECSPanelType_List`, and in Lua `ecs.panel.listTypes()`, list the registered panel types, by plugin and then by title, with the plugin's description, so a plugin can offer to open them (12.6).

### 4.2 Panels

- A panel has a stable id, its type, the state its type created, a title, a badge, a size, a scale, a visibility and an unsaved-work flag.
- A **badge** is a short text after the title, in the panel's tab and grip, framed in its colour, such as how many messages came while the panel was not shown: `ECSPanel_SetBadge(panel, text, color)`, in Lua `panel:setBadge(text, color)`, where a colour of 0, or nil, is the theme's `text` colour, and an empty text or nil takes it away. `ECSPanel_GetBadge` reads it, and Lua's `panel.badge` and `panel.badgeColor`. The core keeps the colour, not the name of a colour of the theme, so a plugin whose badge has a colour of the theme sets it again on `ecs.settingChanged`. A lone panel's grip shows all the time while the panel has a badge (6.4).
- Lifecycle: `Create` (with saved state when restoring), then `Draw` and `Event` calls, then `Destroy`.
- Functions a panel calls about itself (illustrative): `ECSPanel_Redraw`, `ECSPanel_SetTitle`, `ECSPanel_SetUnsaved`, `ECSPanel_SetCursor`, `ECSPanel_LockPointer`, `ECSPanel_SetTextInput`, `ECSPanel_TakeNextKey`, `ECSPanel_SetControls`, `ECSPanel_AcceptDrops`, `ECSPopup_Open`.

### 4.3 When a panel is drawn

- A panel that is not continuous asks to be drawn with `ECSPanel_Redraw`. The core also draws it when its size or scale changes, and draws every panel and popup again, whole, when a setting changes, as any setting may change how they look, such as a colour of the theme.
- A panel type names events in `redrawOn`, such as `{ "files.changed" }`: each time one of them is delivered, after its subscribers, the core draws every panel of the type again, as `ECSPanel_Redraw` asks, and a hidden one when it is next shown. In Lua it is a list: `redrawOn = { "files.changed" }`. So a plugin whose panels show data that an event says changed keeps no list of its panels.
  - The name is matched when the event is delivered, so the event may be declared after the type; a name that nothing declares draws nothing and is no error.
  - The type's plugin hears only what a subscription hears (8.3): the core's events, its own, and those of the plugins its manifest depends on. A name that is declared when the type is registered, by a plugin it does not depend on, is a misuse; one declared later by such a plugin draws nothing.
  - A reloaded plugin (9.11) registers its types again, with the names that its new code gives. A reloaded dependency declares its events again, and the names match them as before.
  - A hidden panel, such as one in a tab behind another, is drawn only when it is shown. What it sets as it draws, such as its title, stays as it was until then.
- A panel in a hidden workspace runs only when its timers or events call it.

### 4.4 Placeholders

- A panel whose type is missing is a placeholder that keeps its saved state (13.3).
- A panel whose callback raised an error becomes a faulted placeholder (14.2).

### 4.5 Unsaved work

- A panel sets its flag with `ECSPanel_SetUnsaved`, and a Lua panel with `panel.unsaved = true`. Its tab shows a mark. Save calls the type's `Save`; if that fails, the close is cancelled.
- The question is a message dialog (7.7) with Save, Discard and Cancel. When several panels have unsaved work, one dialog lists them all.
- When the dialog cannot be shown, quitting discards the work, so quitting always finishes. Closing panels is cancelled and keeps the work.

### 4.6 Popups, pointer and text input

- **Popups.** A panel opens a popup anchored to a rectangle given from its own corner: `ECSPopup_Open(panel, &popup, &desc)`, and in Lua `panel:openPopup(desc)`, which gives the popup. A plugin may open one from any shown panel, and the anchor may lie anywhere in the panel's OS window: `ECSPanel_GetPlace(panel)`, in Lua `panel.place`, gives the panel's place in its OS window and the window's size, in the panel's surface pixels. So the standard plugin keys shows the keys after the prefix at the bottom right of the focused panel's OS window (7.5). The description holds:
  - `type`: a menu, which takes the keys, or a tooltip, which takes no keys and no pointer events: they go to what is under it, as SDL's tooltip windows let them through (`ECSPopupType_Menu`, `ECSPopupType_Tooltip`; in Lua `"menu"` and `"tooltip"`). The tool's tooltip is one, which the core shows for the plugins (4.7).
  - The anchor, in the panel's surface pixels: the left edge, the top and the height of what the popup opens next to, `anchorX`, `anchorY` and `anchorHeight`; in Lua `anchor = { x = 0, y = 0, height = 0 }`.
  - The popup's `width` and `height`, in layout units.
  - Its functions, which get the description's `data`: `Draw` draws its pixels surface, as a panel's `Draw` does; `Event` gets its pointer, wheel and key events, with positions in its surface pixels; `Closed` says it has closed. Only `Draw` is required. In Lua: `draw(surface)`, `event(event)` and `closed()`.
  - The popup opens below the anchor, with its left edge at the anchor's, or above the anchor if there is no room below.
  - A popup opens from another popup, such as a submenu from its menu, with `ECSPopup_OpenFrom(parent, &popup, &desc)`, in Lua `parent:openPopup(desc)`. It belongs to the other popup's panel and shows beside the other popup, to its right, or to its left if there is no room on the right, with its top at the anchor's, given in the other popup's surface pixels; the anchor's left edge and height are not used. It closes with the other popup, before it, so both stay open while it is.
  - `ECSPopup_Redraw(popup)` asks for it to be drawn again, and `ECSPopup_SetSize(popup, width, height)` resizes it. In Lua: `popup:redraw()` and `popup:setSize(width, height)`.
  - A menu says which entries it shows, in order, with `ECSPopup_SetItems(popup, items, count)`, in Lua `popup:setItems(items)`: each entry's `label`, its `keys` or none, whether it is `enabled`, and whether it is `chosen`, the one that Return runs. The core copies them, and a test reads them with `test.menu` and runs one with `test.choose` (17.5). A menu calls it again when they change, such as in its `Draw`.
  - A popup closes when code closes it (`ECSPopup_Close(&popup)`, `popup:close()`); on a press outside every popup while a menu is open, which does nothing else; on Escape, if it is the newest menu, so Escape closes a submenu and leaves its menu open; with the popup it opened from; when its panel closes, fails or is hidden; and when the system takes its window away, as some Wayland compositors do when another window gets the focus; data dragged from it is dropped nowhere then (7.9). Its `Closed` function runs then, and the popup is invalid afterwards. A message dialog (7.7) only hides it until the answer.
  - The core's own menus take the text typed while they are open, for their search (6.8), before any popup or panel.
  - A menu takes typed text as a panel does, while it says so with `ECSPopup_SetTextInput(popup, accept, x, y, width, height)`, in Lua `popup:setTextInput(...)`, with its text cursor in its surface pixels: the newest menu that accepts text gets the `Text` events in place of the focused panel, and the input method shows its window at the menu's cursor. So a menu with a field, such as a search palette, takes typing while the panel keeps the focus. SDL sends text only to the OS window that has the keyboard, and a menu in a window of its own may take the keyboard as it shows, as on Wayland: the core turns text input on in the OS window that has the keyboard, the menu's own or its panel's. A tooltip never takes text.
  - While a menu is open, key presses go to the newest menu after the core prefix, which comes first (7.4) and closes the menus. A popup's events wait, like a panel's, until the current callback returns (8.2).
  - Popups are SDL popup windows (`SDL_CreatePopupWindow`), each with its own renderer. SDL keeps them inside the display and hides them with their parent. A video driver without popup windows, such as the offscreen driver of the tests, gets them drawn inside the panel's OS window instead, above everything else. Either way a popup is kept inside its OS window, so a compositor never has to move or shrink one that sticks out, and a popup window shows its pixels at their own size, never stretched: a plugin that has more to show than the window holds scrolls it, as std's dropdown does.
- **Pointer lock.** A view that turns with the mouse, such as a 3D view, needs its moves past the screen's edges. `ECSPanel_LockPointer(panel)`, in Lua `panel:lockPointer()`, locks the pointer to a panel that has the focus: the pointer hides and stays where it is, and the panel alone gets its events. `moveX` and `moveY` of a `PointerMove` say how far the mouse moved (7.2), and `x` and `y` stay. Presses, releases and the wheel go to the panel too, and keys work as before, with the mouse's back and forward buttons.
  - The lock ends with `ECSPanel_UnlockPointer(panel)`, in Lua `panel:unlockPointer()`, and by itself once the pointer or the keys are needed elsewhere: when the user presses the core prefix (7.5), so no panel keeps the pointer from them; when the panel loses the focus, fails or its plugin is reloaded; when its OS window loses the keyboard; when a menu or a message dialog opens; and when a drag of data starts (7.9). The pointer shows where it was, and the panel gets `PointerUnlocked`, in Lua `pointerUnlocked`, whatever ended the lock, so a view that turns while a button is held stops turning.
  - It fails, and says why, for a panel without the focus, while the pointer is outside the panel's OS window, and while a menu, a drag, another panel's press or the core prefix has it. A panel that got a press has the focus, so a view that locks the pointer from its `PointerDown` can. A view that cannot lock it still turns by `moveX` and `moveY`, up to the screen's edges.
  - It is SDL's relative mode of the OS window, `SDL_SetWindowRelativeMouseMode`. Without a mouse, as in a test (17.5), only the events are locked.
- **Text input.** A panel says whether it accepts text and where its text cursor is, in its surface pixels: `ECSPanel_SetTextInput(panel, accept, x, y, width, height)`, and in Lua `panel:setTextInput(accept, x, y, width, height)`. The core turns text input on while the focused panel accepts text, and tells the input method where to show its window (`SDL_StartTextInput`, `SDL_SetTextInputArea`).
  - The focused panel gets the typed text as `Text` events, in UTF-8; the text is valid during the event.
  - A key press that runs the core's keys or a binding types no text (7), nor does one that a panel asked for (7.4): the core drops the text that follows it, until the key's release. A key's text comes between its press and its release, so text typed after a key that types none, such as Return in a menu, and text without a key press, such as an input method's, still arrive.
  - An input method, such as fcitx5 on Wayland, may repeat a held key itself: it sends a release and a press with the first press's own time. SDL's Wayland backend keeps that stale time, and when the key is released it sends at once every repeat it thinks it missed, so the key would be typed twice. A press with the same key and time as the release before it marks the key as repeated by the input method, and the core drops SDL's repeats of it, with their text, until the next release.

### 4.7 Menus and the tooltip

The core draws the tool's menus and its tooltip, for its own parts and for the plugins, so every menu and every tooltip of the tool looks and works the same. What a panel shows inside itself, such as a dropdown's choices or a search palette, is the panel's, in a popup (4.6).

- **A panel's menu.** `ECSPanel_OpenMenu(panel, entries, count)`, in Lua `panel:openMenu(entries)`, opens a menu of entries at the pointer, over a shown panel, as its right click would, or near the panel's top left corner when the pointer is not over it, such as when a key opened it. `ECSPanel_OpenMenuAt(panel, entries, count, x, y)`, in Lua `panel:openMenuAt(entries, x, y)`, opens it with its top left corner at a place of the panel, in its surface pixels, such as below a dropdown that opened it. It is one of the core's menus (6.8): it closes any other, it is drawn, chosen and scrolled as they are, and it closes when its panel closes, fails or is hidden. Choosing an entry closes the menu, then runs it. An entry (`ECSMenuEntry`, in Lua `ecs.MenuEntry`) has:
  - `label`, what it says, and `keys`, the keys shown at its end, such as `"Ctrl+D"` or `"{canvas.copy}"` (7.3).
  - What it runs: `function`, in Lua `run`, the name of a service function, `void(handle<ecs.panel>)` or `void()`, which runs on the menu's panel; or `Click` with `data`, in Lua `onClick`, which runs as the panel's plugin. An entry that runs a function needs no label or keys: the function's description and the keys bound to it show, as for the core's own entries (7.8). When the function cannot run now, such as a panel's function while no panel has the focus, the entry is dimmed, and its tooltip says why.
  - `tooltip`, shown when the pointer rests on the entry, such as why it cannot be used now.
  - `disabled`, in Lua `enabled = false`: the entry is dimmed, and runs nothing.
  - `checked`: the entry is on, and shows `•` in place of its keys.
  - `entries`, a submenu's entries, which open beside it.
  - `line`, a line between entries; or `heading`, a label over the entries below it, which cannot be chosen.
  - `named`: the entry makes something that the search names, such as a new file. A search's list shows it after what the search found, with the search after its label, and `ECSMenu_GetSearch()`, in Lua `ecs.menu.search()`, gives the search while the entry runs, an empty text when nothing was typed (6.8).

  An entry without a label and without a function is a misuse (1.4). The core copies the entries, apart from `data`, and keeps a Lua menu's `onClick` functions until the next Lua menu opens. Typing searches the menu and its submenus, as every core menu (6.8).
- **The tool's menus.** The title bar's menus (6.11), the panel's menu (6.8) and the title bar's buttons are made of items that plugins register, and the core registers its own the same way, so the core names no plugin's function and no menu of its own is special. `ECSMenu_Add(plugin, desc)`, in Lua `ecs.menu.add(menu, item)`, adds an item (`ECSMenuItemDesc`, in Lua `ecs.MenuItem`) to a menu by name, for as long as the plugin runs:
  - `menu`: a title bar menu by its label, such as `"File"`, `"Edit"` or `"Game"`; `"ecs.panel"`, the menu of every panel; one of the plugin's own panel types, such as `"picker.panel"`, whose items follow the others in that type's panel menu, under a heading with the plugin's name; or `"ecs.titleBar"`, the title bar's buttons. Any other dotted name is a misuse (1.4).
  - What it runs: `function`, in Lua the item's first value, the name of a service function, `void(handle<ecs.panel>)` or `void()`, which runs on the focused panel, or on the menu's panel in a panel's menu; or `Entries`, in Lua `entries`, a function that gives the item's entries each time the menu opens, as `ECSMenuEntry`s (4.7), so a submenu shows what is there now, such as a list of recent files. An item has one of the two. Entries without a label go into the menu at the item's place; with a label they form a submenu.
  - `label`: what it says; without it, the function's description. `Label`, in Lua `label` as a function, gives it each time the menu opens, such as "Undo: Paint".
  - `group` and `order`: items of one group stay together, in their order, and lines set groups apart; groups go by the lowest order in each, and the core's items use orders that leave room between them, so a plugin's item goes where it fits. Items without a group form one group.
  - `Enabled`, in Lua `enabled`: whether the item can be used now, and if not, why, which its tooltip shows; `Checked`, in Lua `checked`: whether it is on, as a play button is while a game plays. Both are asked each time the menu opens, or each frame for a title bar button.
  - For a title bar button only: `right`, in Lua `side = "right"`; `field`, in Lua `look = "field"`; and `width` (6.11).

  The item shows the keys that run its function (7.8). A plugin's items go when it stops, and come back when it is loaded again. The core's items are the panel's menu (6.8), File's Quit, the menu Panel, and Window's entries; a plugin adds to their menus as to any other. The preset names which title bar menus show, and in what order, in its `menus` (13.2).
- **The tooltip.** The tool shows one tooltip at a time. `ECSPanel_ShowTooltip(panel, x, y, height, text, keys)`, in Lua `panel:showTooltip(x, y, height, text, keys)`, shows it below an anchor of a shown panel, given as a popup's is (4.6), or above it when there is no room below, in place of the one that shows: the text, wrapped at 320 layout units, and the keys that do the same, dimmed below it, either of which may be missing but not both. Both may name functions in braces, for the keys that run them now (7.3); keys whose functions no key runs show nothing. `ECSPopup_ShowTooltip(popup, ...)`, in Lua `popup:showTooltip(...)`, shows it below an anchor of a popup, in the popup's surface pixels, so an element in a popup has a tooltip as a panel's does. It is a popup of type tooltip, which takes no pointer events, and the core draws it with the colours `overlay`, `frame`, `text` and `textDim`. It stays until it is hidden, another shows, a menu opens, or its panel closes, fails or is hidden, or its popup closes; `ECSPanel_HideTooltip(panel)` and `ECSPopup_HideTooltip(popup)`, in Lua `panel:hideTooltip()` and `popup:hideTooltip()`, hide it when the panel, or the popup, showed it. The plugin decides when its tooltip is due and when it goes, as std's ui does after the pointer rests on an element; the core's own parts show theirs after half a second: the title bar's buttons (6.11), and the entries of menus that have a tooltip. A test reads it with `test.tooltip` (17.5).
- **Limits.** The core's menus are drawn inside the OS window, with Clay (6.9), so a popup that is a window of its own (4.6) shows above them. Data dragged from a popup is dropped only on panels, not on popups (7.9).

## 5. Surfaces and rendering

Every panel gets its own **surface**, which the core owns and puts on screen. The panel draws into its surface, and the core assembles all surfaces into what the user sees. So one panel cannot paint over another, and the core can move a panel to another OS window without its help. A panel type chooses pixels, memory that it fills with the processor, for image viewers, emulators or anything that computes its own pixels; or a GPU surface, an image on the graphics card, for 3D views and fast interfaces.

### 5.1 Surfaces

- A panel's corner, and a popup's, is on a whole pixel, and its pixels show one to one, so what it draws stays sharp at any place and size.
- Pointer positions given to a panel are in its surface's pixels, so they match what it draws.
- A panel chooses the shape of the pointer over it, `ECSPanel_SetCursor(panel, cursor)`, in Lua `panel.cursor = "resizeX"`: one of the system's shapes, `ECSCursor` in C, `default`, `text`, `pointer`, `move`, `resizeX`, `resizeY`, `crosshair` and `notAllowed`, or `none`, which hides the pointer over a panel that draws its own, such as a game's view. It shows while the pointer is over the panel, and while the panel holds a press anywhere, and stays until the panel sets another, so a plugin sets it as the pointer comes over a part of its own and back as it leaves, such as OpenECS-std's ui over a number that a drag changes. Over the core's own parts, a divider, a tab, a grip or a drag of a panel, the core chooses.
- A surface's `scale` is the setting `ecs.scale`, 1 by default, for every panel and popup. `Shown` and `Resized` give a panel's size in its pixels divided by the scale, and a popup's `width` and `height` are multiplied by it. When it changes, every panel draws again, with `kept` false, and hears its new size. The core's own interface grows with it too: the sizes its settings give, such as `ecs.fontSize` and `ecs.tabRowHeight`, and its paddings and gaps are multiplied by it, and its lines stay as thin.
- A panel must not keep its surface after `Draw` returns; every call receives the current one. So the core can recreate surfaces, for example on resize, without telling the panel.
- A pixels surface keeps its pixels between draws while its size stays the same. `kept` tells `Draw` that they still hold the picture of the last `Draw`, so it may change only what changed, such as the new part of a stroke. It is false for a new surface, after a resize or a change of scale, and always for a GPU surface.
- `ECSSurface_Changed(surface, x, y, width, height)`, `surface:changed` in Lua, tells the core which rectangle `Draw` changed. The core uploads only the rectangle around every one given; a `Draw` that tells none changed the whole surface. A popup's surface is always uploaded whole.

```c
/// @brief The picture a panel draws into. Valid only during the Draw call.
typedef struct ECSSurface
{
    ECSSurfaceType type;
    i32 width;               // physical pixels
    i32 height;
    f32 scale;               // physical pixels per layout unit

    SHUSlice pixels;         // pixels type: the whole picture
    i32 pitch;               // pixels type: bytes per row

    bool kept;               // pixels type: the pixels still hold the picture of the last Draw
} ECSSurface;
```

### 5.2 Pixel format

- 32 bits per pixel, `ARGB8888` in native byte order, with premultiplied alpha.
- Panels are opaque, so alpha is ignored for panels. It matters only for popups.
- A colour that a plugin gives is an `ECSColor`, `0xAARRGGBB`, not premultiplied; the core premultiplies it where it writes pixels. Lua, settings and presets write colours as texts: `"#RRGGBB"`, `"#RRGGBBAA"`, or the name of a colour of the theme, such as `"text"` for `ecs.colorText` (12.4). `ECSColor_Parse` reads such a text, and the signature type `color` (10.2) turns texts into `ECSColor` between Lua and C.
- The names of the theme's colours are the core's colour settings, `ecs.colorBackground` to `ecs.colorHover` (12.4), each without `ecs.color` and with a small first letter, such as `"tabRow"` or `"button"`. The type `ecs.Color` in `ecs.lua` lists them, so editors complete them wherever a colour goes, and it changes with the core's colour settings.

### 5.3 The renderer

- One SDL GPU device serves every OS window. It is made with the first of them, or when a plugin first draws with the GPU or makes something on it (5.5), as it takes about 0.15 s; so a headless run (13.6) has it only for a plugin that needs it. An offscreen GPU renderer, `SDL_CreateGPURenderer(nullptr, nullptr)`, makes it as SDL's renderer needs it, and owns it. Each OS window has a 2D renderer on that device, made with `SDL_CreateGPURenderer(device, window)`.
- The device outlives the OS windows and the plugins: it is destroyed after every plugin's `Destroy`, and what a plugin made on it (5.5) is freed before.
- An OS window whose GPU renderer cannot be made, as when the GPU cannot present to it, uses SDL's default renderer. The device stays, and GPU panels still draw on it: that window shows a copy of each GPU panel's texture, which the GPU downloads after each draw into a texture of the window's renderer. It is slower, but GPU panels work where the GPU draws and something else presents, such as a laptop whose integrated GPU drives the screen, the offscreen windows of the tests, or Windows' software adapter. Popups are transparent windows, which SDL's GPU API cannot present to, so they always use SDL's default renderer, and nothing is logged of it; that another window cannot present on the GPU is logged once. Without a GPU device, GPU panels show placeholders.
- The core draws its own interface with that 2D renderer: Clay for layout, SDL3_ttf for text.
- A GPU surface is a texture on the shared device, `B8G8R8A8_UNORM`, which is `ARGB8888` on the GPU, of the panel's size in pixels. Any OS window's renderer shows it by wrapping it (`SDL_PROP_TEXTURE_CREATE_GPU_TEXTURE_POINTER`), so a GPU panel moves between OS windows without recreating its texture. The texture is made again only when the panel's size changes, and then the panel draws before it shows.
- A pixels surface is uploaded to a texture when it changed. Plugins with pixels surfaces never notice how the core shows them; GPU panels draw into the texture (5.5).

### 5.4 How plugins draw

- A GPU panel type sets `surface` to `ECSSurfaceType_Gpu`, and in Lua `surface = "gpu"`. Its `Draw` gets a surface that a plugin draws into with the GPU's functions (5.5), or with the gpu plugin. The core sends what was drawn to the GPU once `Draw` returns, and its renderer shows it after, in the same frame.
- `ECSSurface_OnDrawn(surface, Drawn, data)` runs a function once the Draw that gave a surface returns, before the core shows what was drawn, for pixels and GPU surfaces and popups alike. It runs as part of that Draw, so a misuse in it costs what one in the Draw does (14.2). A service that draws into surfaces finishes its work with it so, such as gpu drawing the last of the shapes it gathered, and the plugin that called it makes no call of its own. Functions given for one surface run in order. It is C only; Lua's draw finishes its own work before it returns.
- The standard plugin **gpu** draws into a GPU surface from Lua or C: shapes, lines, textures and text, and vertex buffers with a plugin's own shaders in GLSL (20). It draws with the functions of 5.5, as any native plugin may.
- A GPU surface has no pixels. `ECSSurface_Fill` does nothing on it, the Lua surface's pixel methods raise an error, and draw refuses it. A Lua panel type draws into its GPU surface with the gpu plugin.
- Plugins that compute their own pixels use pixels surfaces. C writes the pixels directly; Lua uses the surface's methods (11.4).
- `ECSSurface_Fill(surface, x, y, width, height, color)` fills a rectangle of a pixels surface with one colour, in pixels and clipped, such as to clear it. Lua: `surface:fill(x, y, width, height, color)`.
- The **draw** plugin draws shapes, images and text into pixels surfaces on the CPU, and the **ui** plugin builds user interfaces on it (20).

### 5.5 The GPU's functions

A native plugin draws with the GPU through functions of the core's own, whose names start with `ECSGpu_`. They name no library, so what they stand on, SDL's GPU API today, can change without a plugin that notices. They are few and low, what a plugin such as gpu needs to build on, so they are C's alone (11.5); Lua, and a C plugin that wants shapes, text or shaders in GLSL, use the gpu plugin.

- **What there is.** `ECSGpu_IsAvailable()` tells whether there is a GPU device, and makes it the first time (5.3), so a plugin asks when it first draws, not in its `Init`. Without one, the functions that make things fail, and nothing is drawn.
- **What a plugin makes:** buffers of vertices or of 32-bit indices, `ECSGpuBuffer`; textures, `ECSGpuTexture`, whose pixels are ARGB as a surface's are (5.2); shaders, `ECSGpuShader`; and pipelines, `ECSGpuPipeline`. Each has a function that makes it and one that frees it, and buffers and textures one that gives them new bytes, a texture also in a rectangle of it alone. They belong to the plugin that made them, and the core frees those that are left after its `Destroy`, so a disabled plugin (9.10) leaves nothing on the GPU.
  - They fail as services do (1.4): `retError` gets the reason, as `ECS_Fail` writes it, so a service returns it as it is; with nullptr there, the log has it.
- **Shaders** are compiled code: SPIR-V for Vulkan, DXBC or DXIL for Direct3D 12, MSL for Metal. `ECSGpu_GetShaderCodes()` tells which kinds the driver takes. A shader's description says how many uniform blocks and textures it reads, as the core does not read the code; more than a draw gives (Limits) is a misuse. In SPIR-V, a vertex shader's uniform blocks are in set 1, a fragment shader's samplers in set 2 and its uniform blocks in set 3, as SDL wants them. The core compiles no source: the gpu plugin compiles GLSL, with compilers that are larger than the core.
- **Pipelines** are a vertex and a fragment shader with what the GPU fixes for a draw: a vertex's attributes, one after another without gaps, each one to four floats or a colour in four bytes; what the vertices make, triangles, lines or points; which faces are left out; how colours mix with those under them, `None`, `Alpha`, `Premultiplied` or `Add`; and whether the draws hide each other by depth.
- **Drawing.** `ECSGpu_Clear(surface, color)` fills a surface, and `ECSGpu_Draw(surface, &(ECSGpuDraw){...})` draws with a pipeline: the vertices and the indices, from buffers or as bytes for this draw alone; the first uniform block of each shader; one texture, whose pixels are blended or taken sharp when it is drawn larger or smaller; and a clip rectangle. Draws keep their order. A GPU surface keeps nothing between draws: each `Draw` starts with an empty one, whose pixels are 0, and draws all of its picture.
- **Depth.** The first draw with depth in a `Draw` starts with nothing near, and those after it test against the ones before; `ECSGpu_Clear` starts again. Draws without depth cover whatever is there. So a 3D scene, a 2D overlay and a second scene over a clear go into one surface. A surface has a depth texture, `D16_UNORM`, once something draws with depth.
- **Batches.** The core gathers a surface's draws, and sends them together when its `Draw` and the functions given to `ECSSurface_OnDrawn` are done: one upload of the bytes that the draws brought, then one render pass for each run of draws with or without depth. Changing or freeing something that a waiting draw uses sends those draws first, so each draw sees what was there when it was made. So a plugin that draws many small things gives their vertices as bytes and gets one upload for all of them, and one that draws the same things at each frame keeps them in buffers.
- **Memory.** SDL's Vulkan device gives back the memory of finished uploads only when a window presents, or when a fence is waited for. A texture may change while no window presents, as a video's does in a window that is not shown, so the core marks one upload at a time with a fence, and waits for it when it is done, or when 64 MB of uploads wait. So memory stays bounded however long the windows draw nothing.
- **Limits.** One uniform block for each stage of a draw, and one texture, for the fragment shader, at most 16 attributes, no instances, no compute shaders, and no drawing into a texture of the plugin's own. Each is added when a plugin needs it.

## 6. Layout

- Every OS window holds one **layout tree** of splits, groups and panels. A split divides an area horizontally or vertically, each part with a fixed size, such as a toolbar, or a share of the rest, so resizing keeps proportions. A group holds one or more panels in one place, one shown at a time.
- A group with two or more panels shows a **tab row**. The user drags a tab to move its panel, right-clicks it for the panel's menu, and middle-clicks it to close the panel; a right click on the rest of the row opens the shown panel's menu, and dragging the rest of the row moves the whole group. Tabs reorder by dragging, and the mouse wheel over the row shows the next or the previous tab. A tab shows the panel's title, its badge (4.2), a mark for unsaved work and a close button.
- A group with one panel shows no tab row. Near the panel's top edge, the core shows a small **grip** with its title, which drags the panel, and a right click on it opens its menu (6.4).
- Every layout change is a plain function: open, split, move, group, close, pop out, swap, resize a divider, move focus, maximize, switch workspace. The mouse only works out the arguments and calls the same function that a script would call, so a menu entry or a key can always do what dragging does (6.5).
- While a panel or a group is dragged, the core highlights where it will land: the centre of a panel groups with it, near an edge splits, over a tab row inserts between tabs, near an edge of the OS window docks along that edge, and outside every OS window moves into a new one (6.7). On Wayland, the display system decides where a new OS window appears.
- A panel that a plugin opens goes to a predictable place, unless the caller names another: the group of the most recently focused panel of its type, or the focused group (6.6).
- **Maximize** makes one group fill its OS window, and **pop out** moves a panel into a new OS window with a layout of its own. Floating panels inside one OS window are not part of the design. Switching **workspaces** is instant, as nothing is rebuilt; pop-out windows belong to their workspace (6.10).
- A preset or the user can lock parts of the layout, such as a toolbar, which the user cannot move or close until they unlock it.
- A panel's menu has the core's entries, which act on the panel and its group, and those its type adds; the title bar's menus act on the whole tool. Menus offer only what can be done now (6.8).

### 6.1 Data

- Each OS window is a **root**: the OS window, its layout tree, its maximized group, if any, and its size. A workspace's first root is the main window's; it is empty when the workspace has no panels there.
- Node types:

| Type  | Holds                                                                                                         |
| ----- | ------------------------------------------------------------------------------------------------------------- |
| Split | a direction; ordered children; for each child, a fixed size in layout units or a share of the remaining space |
| Group | ordered panels; the panel shown; whether it is locked                                                         |
| Panel | a panel                                                                                                       |

- Every panel is in a group, even when it is alone.
- A **workspace** is a name and a list of roots. A pop-out root belongs to the workspace in which it was created.

### 6.2 Tidying

After every operation:

- A split with one child is replaced by that child.
- A split inside a split of the same direction is merged into it. Its children share its place in proportion to their shares. A fixed-size split is not merged, so its children's shares keep their meaning.
- An empty group is removed.
- Node and panel ids stay stable and unique within a session. A panel has its id before its type creates it, the one that the session names (13.2) or a new one, and keeps it, so a plugin may keep what belongs to a panel by its id, also from `Create` on. No id is given again while the program runs.

### 6.3 Sizes

- The layout tree fills its OS window below the title bar, less a margin of `ecs.dividerSize` layout units at each edge, as wide as the gap between groups, so no group meets the window's edge.
- A fixed size is in layout units, so a fixed-size child grows and shrinks with `ecs.scale`, as what it shows does (5.1): a bar of 40 layout units is 60 pixels tall at a scale of 1.5. Shares divide what the fixed sizes leave.
- If an OS window is too small for the fixed sizes of its children, the last children are clipped.
- Dragging a divider next to a fixed-size child changes that child's fixed size. A drag leaves each child beside the divider at least 32 layout units.
- A press on a divider's gap, or within 2 layout units beside it, over the edge of a group, drags it; the divider moves with the pointer from where it was pressed, so it does not jump. Moves over a divider go to no panel, except to the panel that holds the pointer while a button pressed on it is held, such as while a slider is dragged: the dividers it passes then neither take the moves nor show their pointer's shape, nor are they highlighted.
- Where splits meet, as a divider ends on a divider of the other direction, a press within `ecs.dividerSize` layout units of that end, and the 2 beside it, drags both dividers at once.
- The dividers under the pointer, and those dragged, show a line of the accent colour, 2 layout units thick, along their middle. Where splits meet, a square of the accent colour marks where they cross.
- A dragged divider lines up with the nearest of these places within 12 layout units of where the pointer would put it:
  - the middle of a divider of the same direction anywhere in its OS window, so the edges of groups in different splits meet;
  - where its split's children would all be equal: with n children, the k-th divider of n equal sizes, such as a half with two children, or a third and two thirds with three;
  - the middle of the two children beside it, where they are equal.
- Lining up moves only the dragged divider, so the other children of its split keep their sizes. Nothing turns it off: a divider that should stay a few units away from such a place is dragged further first.
- While a dragged divider is lined up, the core marks it: its line is 4 layout units thick, and so is the line of the divider it lines up with. At an equal share, a label at the middle of its line names the share in lowest terms, `1/2` for a half, `1/3` and `2/3` for thirds, and `1/2` for the middle of the two children beside it. Where a divider and a share meet, both are marked. A label is written with digits, as the core's font may have no glyph for a fraction, such as JetBrains Mono for a third.

### 6.4 Grips and locked groups

- A grip appears when the pointer is within `ecs.gripZone` layout units of a panel's top edge, `ecs.gripHeight` layout units tall and centred on that edge. It shows the panel's title and badge (4.2). While it is shown, pointer events over it go to the core. It goes when the pointer leaves the zone or the OS window, or is locked (4.6).
- A panel says where its controls are, such as its buttons and fields, as rectangles in its surface pixels: `ECSPanel_SetControls(panel, rects, count)`, in Lua `panel:setControls(rects)`, each `{ x, y, width, height }`; a new call replaces them. Its grip does not cover them: within the grip's zone, it shows only while the pointer is over none of them, and centred under the pointer, kept inside the panel, so a press on a control works the control and a press beside them drags the panel. A bar of controls as tall as the zone keeps its buttons and still moves by its empty part. A panel that sets none shows its grip centred on its top edge. OpenECS-std's ui sets them for its panels.
- A lone panel with a badge shows its grip all the time, so the badge is seen. Until the pointer comes near, that grip lets the pointer's events through to the panel.
- A press on a grip focuses its panel and starts dragging it (6.7); a right click opens the panel's menu (6.8), and a left click opens nothing.
- A locked group shows a lock mark at the end of its tab row and in its grip. Its grip still opens the panel's menu, but it cannot be dragged.
- A maximized group shows a maximize mark the same way.
- No dropped panel joins a locked group; a panel can split beside it, which changes nothing inside it. Its panels cannot be dragged, moved with keys or closed by the user, but for a pop-out window that is closed whole, after a question (6.10).
- `ecs.layout.lock` locks or unlocks the focused group.

### 6.5 Operations

- Besides dragging panels (6.7), maximizing and popping out (6.10), there are cycling tabs, reopening the last closed panel, and moving a panel to another workspace or to a new one.
- `ecs.layout.reset` builds the layout again from the preset or session the tool started from, which is read again, a session with the keys of its preset's workspaces (13.5): it asks about unsaved work, closes every panel and opens the file's panels in every workspace, with new ids, as the news of the closed ones names them by theirs (8.4).
- The core remembers the last `ecs.reopenLimit` closed panels with their type and saved state. `ecs.layout.reopen` opens the last one again next to a panel that stayed in its group, wherever that panel is now, or else in the focused group, and shows its workspace.
- A workspace keeps its number, from 1 to 10, as i3's and Hyprland's do, and the numbers may have gaps: workspace 5 is there while 4 is not. `ecs.workspace.switch5` switches to workspace 5, and makes it, empty and named "Workspace 5", when no workspace has the number. A workspace left without panels goes once another is shown, so it is never out of reach: an empty one made by a switch goes again when the user switches away without putting a panel in it, and one whose last panel moved or closed goes as soon as it is not shown. The others keep their numbers, and their keys (7.8) stay with them.
- `ecs.layout.moveToWorkspace1` to `ecs.layout.moveToWorkspace10` move the focused panel into that workspace's focused group, making the workspace, named after the panel's title, when no workspace has the number; the current workspace stays shown.
- `ecs.layout.moveToNewWorkspace` moves the focused panel into a new workspace, of the lowest free number and named after the panel's title; the current workspace stays shown. A tool has at most 10 workspaces, as their functions are numbered 1 to 10, so with all ten numbers taken there is no room for a new one.
- The core never makes a panel of a type on its own initiative, other than to restore a session or reopen a closed panel: a panel's contents belong to its plugin, so a plugin that wants several panels of its type opens them itself (6.6), from its own functions, keys or menu entries.
- Plugins: `ECSLayout_Open`, `ECSLayout_Move(panel, target, ECSZone_Left)` (also from another workspace), `ECSLayout_Close`, `ECSLayout_Focus` and `ECSLayout_GetFocus`; `ECSWorkspace_Switch` and functions that count and name workspaces. Lua: `ecs.layout.move(panel, target, "left")` and so on, with panel handles.
- Workspaces are numbered from 1, in C and in Lua: `ECSWorkspace_Switch(10)` switches to workspace 10, made if missing. `ECSWorkspace_List`, in Lua `ecs.workspace.list()`, gives each workspace's `number` and `name`, in the order of their numbers; `ECSWorkspace_GetName(number)` gives one workspace's name, nullptr for a number that no workspace has, and `ECSWorkspace_GetCount` counts them. A number that is not from 1 to 10 is a misuse (1.4). A session saves each workspace's `number`; a preset's workspaces, which have none, take 1, 2, 3 in order, and a session's `currentWorkspace` is the shown one's place in the list.
- Closing a panel from code still asks about unsaved work. Focusing a panel shows its workspace and its tab.
- A panel's or popup's draw that opens, moves or closes a panel misuses the function (1.4): the frame walks the layout while panels draw. It does so in an event, a timer or a function instead.
- Locks (6.4) stop the user, not code. A core function called without arguments is the user's action (7.8).
- Every change of focus tells the panel that loses it and the panel that gets it (`ECSPanelEventType_Unfocused`, `ECSPanelEventType_Focused`).

### 6.6 Placement of new panels

- The caller can name a group, a side of a panel (split), or a new OS window: `ECSLayout_Open(plugin, &panel, "text.editor", state, target, ECSZone_Right)`.
- Without a target, a new panel joins the group of the most recently focused panel of its type, or else the focused group. It opens in the current workspace and gets the focus.

### 6.7 Drop zones

While a panel is dragged, the zones are checked in this order:

1. Outside every OS window: pop out.
2. Within `ecs.dockEdge` layout units of an OS window's edge: dock along that whole edge.
3. Over a tab row: insert between tabs, at the nearest gap between tab midpoints.
4. In the outer quarter of a panel, at most `ecs.splitDepth` layout units deep: split toward that side.
5. Anywhere else over a panel: group with it.

On release, the matching operation is called.

- A press on a tab or a grip starts a drag once the pointer moves `ecs.dragThreshold` layout units. A press on the empty part of a tab row drags the whole group the same way. Escape cancels the drag.
- A drop that would change nothing is not highlighted and does nothing: a panel on its own group or next to its own tab, a whole group on itself, or a group that fills the OS window on an edge of it.
- The pointer shows a resize arrow over a divider and while it is dragged, a four-way arrow where splits meet (6.3), and a move arrow while a panel or group is dragged. It keeps its shape while a panel holds it, as while a button pressed on a panel is held.
- The drop place is highlighted while the panel is dragged.
- A panel that splits another takes half of the other's place. A panel docked along an edge of the OS window takes a quarter of it.

### 6.8 Menus

- The core draws its menus itself, inside the OS window, with Clay. They are kept inside the OS window.
- A menu is as wide as its widest entry: its label and keys, with an entry's padding at each end and between them, inside the menu's padding.
- A right click on a tab or grip opens the panel's menu; a left click on a grip does not, so a press that is meant to drag never opens a menu. A right click on the rest of a tab row opens the shown panel's menu. Each way opens the same menu. The panel gets the focus.
- The menus' entries are the items that the core and the plugins register (4.7); those of a function act on the focused panel, and each shows the keys that run its function, after the prefix (7.5) or bound for the panel's type or the whole tool (7.8). A plugin's menu (4.7) has its own entries, drawn and chosen as these are.
- Entries are short, so menus stay narrow, and say what they do now: "Lock" or "Unlock", "Maximize" or "Restore". An entry that cannot be used now is shown dimmed, never left out, so the entries do not move, and pointing at it for half a second shows why in a tooltip (4.7): close and move for a locked group, pop out for a locked group and for a panel alone in its OS window, restart for a panel that has not failed (14.2), reload while the setting `ecs.reloadPlugins` is off (9.11), reopen when nothing was closed, a new workspace when the tool has 10, and a plugin's entry when its plugin is not running. A dimmed entry cannot be chosen: Up, Down and the pointer pass over it.
- Entries of one kind go into a submenu. An entry with a submenu shows `›`, and pointing at it opens the submenu beside it. Submenus nest as deep as a plugin gives them.
- The panel's menu is the items of `ecs.panel`: the core's close, close the group's panels, restart, reload its plugin, maximize, pop out, lock, reopen the last closed panel, and the submenus Tabs (each panel of the group, the shown one marked with `•`; choosing one shows it), Move (left, right, up, down) and To workspace (each other workspace, by number and name, then a new workspace), with orders 10 to 110, then any a plugin adds there; then the items of the panel's type, under a heading with its plugin's name, which a line sets apart. Tabs, Move, To workspace and close the group are the core's live items (4.7). A group of one panel has no Tabs and no entry that closes the group, which close does.
- The title bar's menus (6.11) are the tool's menu: what acts on the whole tool is in them, and in no other menu. `ecs.app.menu` opens the first of them below it; with `ecs.titleBar` off, or when the window is too narrow to show them all, it shows one menu near the focused panel's top left corner, whose submenus are the title bar's menus.
- **The menu Panel.** The core's item in the menu Panel lists every registered panel type in a submenu for each folder of plugins (9.3), in this order: the tool's own, from the preset's `pluginsDir`, by the preset's name, such as `paint`; OpenECS's own, `std`; and the user's, `user`; a plugin of none of them is under `other`. In each, a submenu for each category that its types name (4.1), by name, then Other, of the types without one, and in each the types by title. So the console is Panel › std › Debug › Console, and a folder's panels are where they belong, whichever of its plugins registers them. A submenu holds at least one entry, so a folder or category with no type is not shown. Entries whose type is open in the current workspace are marked with `•`. Every panel of the tool is in one place, and a plugin adds nothing for it: choosing a type runs its `open` function, or focuses its open panel in the current workspace, or opens one there (4.1), as `ECSLayout_OpenOrFocus` does (8.4). A plugin's other functions for the whole tool go into the title bar's menus as its own items (4.7). Decided with the owner on 2026-12-16, in place of the tool's types at the menu's level and a submenu for each other plugin.
- The menu of workspaces lists each workspace by number and name, marks the current one with `•`, and switches to the one chosen. The title bar's workspaces' menu opens it (6.11), and `ecs.workspace.menu` shows it near the focused panel's top left corner.
- A menu no taller than its OS window shows every entry; a longer one is as tall as the window, and scrolls: the wheel moves it three entries, and choosing an entry with the keys brings it into view. Lines and headings set entries apart; a heading is dimmed, and cannot be chosen.
- A menu opens with its first entry that can be chosen chosen, and the menu of workspaces with the current workspace, so Down chooses the next one. Up and Down choose an entry. Right, Enter or Space opens a submenu; Left or Escape closes it. Enter, the keypad's Enter or Space runs an entry. In the title bar's menus, Left and Right go to the menu beside, when they open or close no submenu. Escape in the first menu, a press outside the menus, the core prefix (7.4), or their OS window losing the focus or changing size closes them. While a menu is open, pointer events go to the menus only, and so do key presses after the prefix.
- **Search.** Typing while a menu is open searches it, and its submenus with it, in every menu the core draws: the panel's menu, the title bar's menus, the menu of workspaces and a plugin's menu (4.7), from C and from Lua alike, with nothing for a plugin to do.
  - The first menu shows the search at its top, with a text cursor, and below it one list of the entries of the menu and its submenus that match it, case-insensitive, the closest first, each group in the menus' order: those whose labels start with the search; those whose labels hold it elsewhere; those whose labels hold each of its words, the parts between its spaces, in any order, as `clicks hundred` finds `Add a hundred clicks`; those that hold each word in the label or in the labels of the submenus it is in, such as every type of a package's submenu when the search is the package's name; those that hold each word in those or in the entry's tooltip, which says what it does; and, for a search of three letters or more, those whose labels hold its letters in their order with others between them, as `tws` finds `tweens`. An entry with `named` (4.7) comes after them all, with the search, quoted, after its label, as it makes something of that name; so Return takes what the search found, and the entry when it found nothing. The open submenus close. An entry from a submenu shows its place after its label, dimmed: the labels of the submenus it is in, joined with `›`, such as `Play   LÖVE › audio › Source`. Headings, lines and the entries that open submenus are not in the list; a dimmed entry stays dimmed. When nothing matches, the list says so, dimmed.
  - The list is a menu as the others are: it opens with its first entry that can be chosen chosen, Up, Down, Enter and the pointer work on it, and choosing an entry closes the menus and runs it. Left and Right open no submenu in it; in the title bar's menus they go to the menu beside, whose search starts empty.
  - Backspace takes the last character off the search, and Ctrl+Backspace its last word, as a text field does. Escape clears the search, and the menu shows its own entries again, as it does when Backspace takes the last character; with no search, Escape closes the menu as before.
  - A menu's entries have no keys of their own while it is open: an entry's `keys` only show the keys that run its function elsewhere, and key presses go to the menus (7.4), so typed letters never run an entry. Only Space both types and runs: it runs the chosen entry while nothing is typed, and a search never starts with a space, so the menus stay as they were; once something is typed, Space types a space into the search.
  - The text comes as a panel's does (4.6): the core turns text input on in the menus' OS window while a menu is open, with the input method's window at the search, so an input method types into it on every platform. A key that the core or a binding used types no text, so the key after the prefix that opens a menu, such as the prefix, then A, does not start a search.
- A tab's close button and a middle click on a tab close its panel; panels of a locked group have no close button.
- The wheel over a tab row shows the next tab, a step down or right, or the one before, a step up or left; it stops at the first and the last tab. When the group has the focus, the shown panel gets it. When a group shows another panel, its tab scrolls into view, whole beside the start of the hidden ones around it, and it stays in view when the row gets narrower. The row fades into its own colour, over 24 units, at an edge past which tabs are hidden, so it shows that it goes on there; the fade takes no room, and no press. The pointer finds only the tabs that their row shows: one scrolled out of its row takes no press, though its place is then over the group beside.

### 6.9 Clay

- The core computes the rectangles of the layout tree itself.
- Clay lays out the core's own interface on top of them: the title bar, tab rows, grips and menus. There is one Clay context per OS window (`Clay_SetCurrentContext`).
- Clay's SDL renderer draws what Clay lays out, apart from texts: it would make and lay out each text again every frame. The core keeps each OS window's texts between frames, by size and content, and destroys those that are no longer drawn once there are many; the font has one copy for each size, as a text is laid out again when its font's size changes. The width of each title bar text is kept too, until the settings change. A change of `ecs.font` opens the font at once, in place of the one before, and forgets what that one laid out and measured.
- The interface is laid out again in each frame of its OS window, also when only a panel changed. That takes about 22 µs of a frame (Release, offscreen), so what Clay laid out is not kept.
- Groups, and the focused panel's border, have rounded corners of 6 layout units; menus, tooltips and the dialog have 4, and the title bar's parts 3. Clay's renderer rounds borders and backgrounds, but not the panels' pictures below them, so the core places a custom element of Clay at each corner of a group and fills the room outside the corner's arc in the colour `background` itself, and one at each edge of a tab row that hides tabs, which it fills with the fade (6.8).

### 6.10 Maximize, pop-out and workspaces

- Maximize is a mark on one group of a root. The mark is saved in the session.
- Pop-out creates an OS window with a new root that holds one group with the panel. The window has the panel's size, at least 200 layout units each way, but is no larger than its display's free area, as the main window (12), and opens at the pointer; on Wayland, the compositor places it (6.7).
- `ecs.layout.popOut` pops out the focused panel. A panel alone in its OS window, and a panel of a locked group, stay. Code pops a panel out with the zone `ECSZone_Window`, in Lua `"window"`: `ECSLayout_Open(plugin, &panel, "text.editor", NULL, NULL, ECSZone_Window)` or `ECSLayout_Move(panel, NULL, ECSZone_Window)`.
- Inside a pop-out window, every layout operation works as in the main window: splits, tabs, maximize, dragging and docking along its edges. Panels move between OS windows by dragging or by code.
- A dragged panel lands in the OS window under the pointer. The core finds it from the windows' places on the screen. Where windows overlap, the one that last opened or got the focus counts as in front, as SDL does not tell the windows' order.
- On Wayland, an application cannot know where its windows are, and while the button is held only the window that got the press sees the pointer. So a panel dropped outside the window it was dragged from lands where the pointer enters one of the program's windows within 400 ms, and pops out otherwise; a panel alone in its OS window stays in it. The drop place is not marked in the other windows.
- Each OS window has its own renderer and Clay context. Only the main window's renderer waits for vsync (3.1), so presenting several OS windows does not wait once for each.
- A pop-out window closes when its last panel leaves it. Its close button closes its panels, after asking about unsaved work (4.5); Cancel keeps the window. When the window holds a locked group (6.4), a message dialog asks first, `Close this window?`, with the titles of the group's panels, and the buttons Unlock and close, and Cancel. Closing the main window quits, after asking about unsaved work; SDL's own quit when the last window closes is off (`SDL_HINT_QUIT_ON_LAST_WINDOW_CLOSE`), as it would answer that question.
- When the main window's last panel leaves it while pop-out windows have panels, the first pop-out window's tree moves into the main window, so the main window is never empty. When the user closes the last panel of the tool, the program quits, and the tool's last session is removed, so the next start opens the preset.

### 6.11 Window frame

- OpenECS draws the OS windows' frames itself, so they look and work the same on every system and desktop: the setting `ecs.titleBar`, on by default, makes each OS window borderless, with a title bar `ecs.titleBarHeight` layout units tall above the layout.
- The title bar shows, from the left: the tool's name; the title bar's menus; the tool's buttons; the preset's hint; and at the right, the workspaces' menu, when the tool has two or more workspaces, then the buttons minimize, maximize or restore, and close. Dragging the rest of it moves the window; the tool's name is a label, and drags it too.
- The title bar's menus are the preset's `menus` (13.2), in its order, such as `{ "File", "Edit", "Panel", "Window" }`; a preset without them has File, Panel and Window. Each holds the items that the core and the plugins registered for it (4.7), and a menu with no items is left out. A click on one opens its menu below it, and while it is open, pointing at another of them opens that one instead. The core's items are File's Quit, Panel's panel types (6.8) and Window's reopen, maximize, pop out, lock, move to a new workspace, reset the layout, and add the tool to the system's launcher or remove it (13.9).
- The tool's buttons are the items of `ecs.titleBar` (4.7), by group and order, as a menu's are; each runs a function, as a menu entry does.
- A button with `side = "right"` shows at the right, before the workspaces' menu; the others follow the menus. A button with `look = "field"` looks like a text field: a box with the button's label dimmed at its start and the keys that run its function at its end, after the prefix or bound for the focused panel's type, as a search box shows them. A button is as wide as its label, and a field's keys, with padding; `width`, in layout units, makes it wider, as a search box is. Any number of buttons go at the right, as many as fit. It is still a button: a click runs its function, which opens what it needs, such as a popup with a real field below it (4.6). `ecs.menu.add("ecs.titleBar", { "picker.find", label = "Find a colour", side = "right", look = "field", width = 200 })` adds one.
- `ECSPanel_FindTitleButton(panel, function, &x, &y, &width, &height)`, in Lua `panel:findTitleButton(function)`, gives the rectangle of the button that runs a function in the title bar of the panel's OS window, in the panel's surface pixels, as a popup's anchor takes it; false, or nil in Lua, when the title bar does not show the button, so the function opens its popup somewhere else, such as at the panel's top.
- An item's label may be a symbol such as `"▶"`; its `checked` function shows it on, as a play button is while a game plays.
- A menu that holds no items is left out. What cannot be done now is dimmed, as in other menus, with why in its tooltip (6.8); a button stays, dimmed, and does nothing, so the buttons do not move.
- A button that is on, and the menu that is open, have the colour `selected`; a menu, a button, the workspaces' menu or a window button under the pointer has the colour `hover`. An entry that is on shows `•` in a menu.
- Pointing at a button or the workspaces' menu for half a second shows the tool's tooltip below it (4.7): what it does, and the keys that run it, after the prefix or bound for the focused panel's type (7.8). A press on the title bar hides it.
- The workspaces' menu shows the current workspace's name and `▾`; a click opens the menu of workspaces below it (6.8).
- The hint shows the keys that run the functions it names now (13.2, 7.3), the focused panel's own first. One that does not fit in its room slides while its OS window has the system's focus: it rests at its start, slides to its end, rests, and slides back. The core draws frames only while it slides.
- When the window is narrow, the hint's room shrinks first, then the buttons at the right are left out, from the leftmost, then the tool's other buttons and the menus, from the last; the workspaces' menu goes when the tool's name leaves it no room. `ecs.app.menu` then shows the menus near the focused panel (6.8), and the keys still reach every function.
- The window's edges and corners resize it. The core tells SDL which part of the window is under the pointer (`SDL_SetWindowHitTest`), so the system moves and resizes the window, also on Wayland.
- While the system moves or resizes a window, it may run its own loop until the user lets go, as Windows does, and the main loop waits. The core draws a frame each time SDL asks for one from that loop, so the window's content follows its size.
- With `ecs.titleBar` off, the system draws the frame, and the title bar's menus and buttons do not show: the tool's menu (`ecs.app.menu`) and the keys reach their functions.
- `ecs.app.quit` quits as the main window's close button does, asking about unsaved work (4.5). In C: `ECSApp_Quit()`.
- The keys that move focus or panels (7.5) act within the focused panel's OS window. Focusing a panel in another OS window raises that window (7.1). When an OS window gets the system's focus, the panel that had the focus last in it gets it.
- The core's menus show in the OS window of the focused panel.
- Switching workspaces hides the pop-out windows of the old workspace and shows those of the new one.
- A session's `windows` list holds the main window's tree first, then one tree for each pop-out window (13.2). A pop-out window's tree also has `width` and `height`, its size without its title bar, in layout units: the window opens at that size times `ecs.scale` (5.1), so it shows as much at each scale. A file whose main window is an empty table with pop-out windows is read with the first pop-out window moved into the main window (6.10). Positions are not saved, because Wayland does not let them be chosen.

## 7. Input, focus and keys

- Exactly one panel has keyboard focus. The setting `ecs.focus` chooses whether a click or the pointer's hover gives it; click is the default, and in hover mode only real pointer movement moves focus. Keys move focus to a neighbouring panel too. Pointer events go to the panel under the pointer, or during a drag to the panel where it started.
- Keys are bound in **keys tables**, which map key combinations to service functions and have one shape wherever they are written: the core's settings file, a preset and the user's settings files. They follow the layers of settings (12), so the user can change any key, and `false` removes a key that a lower layer binds.
- Plugins bind keys only for their own panel types, which work while such a panel has focus, one type or all of them. Presets and the user's settings can also bind keys for a workspace or the whole tool, to any service function: a paint preset binds Ctrl+N to `canvas.new`, so it works even while the palette has focus. The highest layer wins, then the most specific binding: a panel type, a plugin, a workspace, the whole tool. A key that no binding takes goes to the focused panel, so a panel can run its own key logic, such as modal editing, and its own sequences of keys.
- A key press that runs a binding types no text, and while the focused panel takes text, keys without Ctrl, Alt or Super go to it.
- The core takes one combination for itself, the **core prefix**, Alt+W by default: one more key after it chooses a core action, as tmux's prefix and Vim's Ctrl+W do (7.5). It always wins, but for a key press that a panel asked for (7.4), and the user can also bind core actions to keys of their own.
- Bindings follow what a key types on the user's keyboard layout, not where it sits: Ctrl+Z is the key labelled Z, as in other programs. A character that the layout types only with Shift, or not at all, is the key where a US keyboard has it, and every key shows as the user's keyboard labels it (7.3).

### 7.1 Focus

- The focus mode is the setting `ecs.focus`.
- The focused panel has a thin border in the accent, and, when its group has a tab row, its tab a line in the accent along its top.
- Keys move focus to the nearest panel in that direction that overlaps on the other axis. This does not need the tree.
- In hover mode, the pointer over a divider or a tab row does not change focus.
- On Wayland, the compositor decides whether an application may raise one of its own windows (SDL uses the xdg-activation protocol). Moving focus to another OS window is best effort there.

### 7.2 Pointer routing

- While a button is held, pointer events keep going to the panel where the press started, even outside its OS window (`SDL_HINT_MOUSE_AUTO_CAPTURE`). The press and the release of another button go to that panel too, and it keeps the pointer until the last of them is released. A popup keeps it the same way.
- While data (7.9), a panel (6.7) or a divider (6.3) is dragged, the press of another button does nothing: no menu opens, and the drag goes on until the button that started it is released.
- A press's release ends it even when the core's menus take the release, such as a menu that the press opened with `ECSPanel_OpenMenu`: the panel, or the popup, still gets its `PointerUp`, so the next press goes to the panel under the pointer.
- A panel that got pointer events gets `PointerLeave`, in Lua `pointerLeave`, when the pointer leaves it: for another panel, for the core's interface, such as a divider, a tab row, a grip or the title bar, for a popup, or out of its OS window, and when the core's menus open, which take the pointer. So a panel forgets what was under the pointer, such as the element it highlights or the tooltip it waits to show. The event holds nothing. A panel that holds the pointer while a button is held gets it after the release, at the next move outside it. A hidden panel gets none.
- A `PointerMove` gives how far the pointer moved since its last move, `moveX`, positive to the right, and `moveY`, positive down. While the pointer is locked to a panel (4.6), that panel alone gets the pointer's events, and only these say where the mouse goes, as far as the free pointer would have moved, at the speed that the user set in their system.
- A wheel event, `Wheel`, gives how far the wheel scrolled across, `scrollX`, positive to the right, and up and down, `scrollY`, positive away from the user. A wheel that turns only up and down scrolls across while Shift is held: a turn towards the user goes right. So every panel that scrolls sideways takes Shift and the wheel alike, and a panel that scrolls only up and down does nothing with them.

### 7.3 Key combinations

- A key combination is modifiers plus one key, written as text: `Ctrl+Shift+P`. The modifiers are Ctrl, Shift, Alt and Super. The text is case-insensitive. The modifiers come first, each followed by `+`, and the rest is the key: a character, such as `P` or `/`, or SDL's name of a key that types none, such as `Return`, `F5` or `Keypad +`. It may hold a `+` itself: `Ctrl++` is Ctrl with the + key, and `Ctrl+Keypad +` Ctrl with the keypad's. The comma has a word too: `Ctrl+Comma` is `Ctrl+,`.
- A character is the key that types it by itself on the user's keyboard layout. So `Ctrl+Z` is the key labelled Z on a German keyboard too, which has it where a US keyboard has Y, as in every other program.
- Where no key of the layout types the character by itself, it is the key at its place on a US keyboard. A German keyboard types `/` with Shift and 7, and has `-` where a US keyboard has `/`, so `/` is the key of `-` there. So every key that a plugin or a preset binds is one key press on every keyboard, and never one that needs a Shift that its text does not name. A character that a US keyboard types with Shift, such as `?` and `+`, is the key that has it there, `/` and `=`, unless the layout types it by itself, as a German one does `+`.
- The layout may so put two keys of the bindings on one, such as `-` and `/` in the example. The binding whose character the key types wins then, whatever its layer: the key does what its label says. When that binding only removes its key, the other one runs if it is of a higher layer.
- Where the core shows a key, such as in menus, tooltips and the keys that `ecs.prefix` gives (7.5), it shows it as the user's keyboard labels it. A plugin shows a key so with `ECSKey_GetLabel(keys)`, in Lua `ecs.key.label(keys)`, which also takes several, such as `"Alt+W, /"`, on a German keyboard "Alt+W, -". The comma's key shows as Comma, as commas separate the keys, so the settings' key is "Alt+W, Comma", as the owner chose. A panel's key events name the key by its label too, but the comma as `,`; what a key types comes as text (4.6).
- A key event also has the key's `place`, the name of the key there on a US keyboard, `event->key.place` in C: `W` for the key that types Z on a French one. So keys that are chosen for where they lie, such as W, A, S and D to move in a view, lie together on every layout. Bindings have no places: they are written and shown by their labels.
- **Keys in texts.** A text that tells of a key names the function that the key runs, in braces, such as `"Press {canvas.clear} to empty it"`, and shows the key that runs it now, wherever the preset or the user moved it: "Press Delete to empty it". A plugin's code and a preset's data write it alike, and a key is written only where it is bound (7.8).
  - The core fills a tooltip's text and keys and the `keys` of a menu's entries (4.7), and a preset's `hint` (13.2). A plugin fills any other text that it shows with `ECSKey_GetText(text)`, in Lua `ecs.key.text(text)`; `ecs.key.label` takes names in braces among its keys.
  - Of several keys, a text shows the one that the menus show: after the core prefix, else bound for the panel's type or the whole tool. The panel is the one that shows the tooltip or the menu, the focused one for the hint, and the one whose callback runs for `ecs.key.text`. When only panels of another type have a key for the function, it shows theirs.
  - `{ecs.prefix}` is the core prefix.
  - A function that no key runs shows its description, in quotes, as the menus and the list of keys name it. In round brackets of its own, as in `"Search ({ui.find})"`, it goes with them and the space before them, and among keys, or alone in a text, it is left out.
  - Braces around anything but a function that a key can run stay as they are, so a text may hold any others.
  - When a binding or the keyboard layout changes, every panel and popup draws again, so a text that a panel makes while it draws shows the new key.
- When the keyboard layout changes while the tool runs, the core reads the keys of the bindings again, and every panel and popup draws again.
- SDL names keys so that every layout has the letters and digits that keys are bound to: where the letter keys type no Latin letters, they count as those of a US keyboard, and the number row of a layout that types all its digits with Shift, as the French one does, counts as its digits.
- AltGr (`SDL_KMOD_MODE`) is never part of a binding. A key pressed with AltGr held is text.

### 7.4 Dispatch

- A key press goes to the core prefix (7.5) first, then to the bindings, chosen as in 7, then to the focused panel as a raw key event.
- In a panel that takes text input (4.6), a key pressed without Ctrl, Alt or Super is typing: it goes to the panel, and runs no binding.
- **A key press that a panel asks for.** A control that waits for a key, such as a row of a list of keys, must get one that runs something too. It asks with `ECSPanel_TakeNextKey(panel, true)`, in Lua `panel:takeNextKey(true)`: while the panel has the focus, the next key press goes to it alone, as a `KeyDown`, before the prefix and the bindings, and runs nothing.
  - It is one press, so no panel keeps the keys: the panel waits no more once it got the press or lost the focus, or once it asks with `false`.
  - The press is a key combination: a modifier alone, a key that is held since before and one with AltGr go nowhere meanwhile. The mouse's back and forward buttons count as keys, as in keys tables (7.8): the event names them `MouseBack` and `MouseForward`.
  - A menu that is open keeps the keys, and so does the core while it waits for the key after the prefix.
  - `ECSKey_ListUses` (7.8) tells what the key runs, so the control can say it, and ask before it takes the key.
- A key that is held down goes on as it began. The repeats of the prefix, of the key after it and of a press that a panel asked for run and type nothing.
- A plugin binding that uses the prefix's combination is never triggered and is reported. After the prefix, the next key press goes to the core.

### 7.5 The core prefix

- The prefix is the setting `ecs.prefix`. It is one key combination, never a whole modifier.
- Pressing it closes open menus and gives a locked pointer back (4.6), so the core's keys always work.
- The keys after the prefix are the `prefix` tables of the keys tables (7.8). Each layer adds to the keys of the layers below, and `false` removes a key. So presets and the user can add keys that run service functions.
- Plugins give their own functions keys after the prefix (7.8), below the core's settings file, so the core's keys win.
- While the core waits for the key after the prefix, it emits `ecs.prefix` (8.4) with the focused panel and the keys with what they do now, in the order of the core's functions below, then the others by key. Like the menus (6.8), it leaves out no key: one whose function cannot run now, such as closing a panel in a locked group, has why, a sentence, as the tooltip of its dimmed entry in a menu says it. A number that no workspace has is among the keys that can, as it makes the workspace (6.5). A plugin lists them: the standard plugin keys shows them in a popup at the bottom right of the focused panel's OS window, in sections, and dims those that cannot run ([OpenECS-std DESIGN.md](https://github.com/omerfuyar/OpenECS-std/blob/dev/docs/DESIGN.md), the key list). When the key comes, or the prefix is cancelled, the core emits `ecs.prefix` again, that it waits no more. A key without a function after the prefix, or whose function cannot run now, does nothing: that event then names it, as `key`, with `why` and the focused panel, and the standard plugin keys says so in its popup for a moment. A key that is only a modifier is not the key after the prefix, and Escape cancels.
- The prefix and the key after it are the only key sequence the core handles.
- The core's functions after the prefix, in the order the list shows them. Their keys are in the `prefix` table of the core's settings file (12.1).

  | Function                                                        | Action                                                                                                   |
  | --------------------------------------------------------------- | -------------------------------------------------------------------------------------------------------- |
  | `ecs.layout.focusLeft` and so on                                | Move focus                                                                                               |
  | `ecs.layout.moveLeft` and so on                                 | Move the focused panel into the neighbouring group, or along that edge of the OS window if there is none |
  | `ecs.layout.nextTab`                                            | Show the next tab                                                                                        |
  | `ecs.layout.maximize`                                           | Maximize or restore                                                                                      |
  | `ecs.layout.popOut`                                             | Pop out                                                                                                  |
  | `ecs.layout.close`                                              | Close the panel                                                                                          |
  | `ecs.layout.closeGroup`                                         | Close the group's panels                                                                                 |
  | `ecs.layout.lock`                                               | Lock or unlock the group                                                                                 |
  | `ecs.layout.reopen`                                             | Reopen the last closed panel                                                                             |
  | `ecs.panel.restart`                                             | Restart the failed panel                                                                                 |
  | `ecs.panel.reloadPlugin`                                        | Reload the plugin of the focused panel's type (9.11)                                                     |
  | `ecs.layout.reset`                                              | Build every workspace again from the preset or the session (6.5)                                         |
  | `ecs.app.quit`                                                  | Quit, after asking about unsaved work (6.11)                                                             |
  | `ecs.app.toggleLauncher`                                        | Add the tool to the system's launcher, as `--install` does, or remove it, as `--uninstall` does (13.9)   |
  | `ecs.workspace.switch1` to `ecs.workspace.switch10`             | Switch to workspace 1 to 10                                                                              |
  | `ecs.layout.moveToWorkspace1` to `ecs.layout.moveToWorkspace10` | Move the focused panel to workspace 1 to 10                                                              |
  | `ecs.layout.moveToNewWorkspace`                                 | Move the focused panel to a new workspace (6.5)                                                          |
  | `ecs.workspace.menu`                                            | Show the menu of workspaces (6.8)                                                                        |
  | `ecs.app.menu`                                                  | Open the title bar's menus (6.8)                                                                         |

- Escape after the prefix cancels. It is not a function, so it always works.

### 7.6 Clipboard

- `ECSClipboard_SetText` and `ECSClipboard_GetText` move text; `ECSClipboard_SetData` and `ECSClipboard_GetData` move data of a MIME type, such as `image/png`. Lua: `ecs.clipboard.setText`, `getText`, `setData` and `getData`.
- The core copies what it puts on the clipboard. What a getter returns stays valid until the next clipboard call.

### 7.7 Dialogs

- `ECSDialog_Show(plugin, &desc)` shows an open file, save file or open folder dialog, with filters such as `{ "Images", "png;jpg" }`. It does not wait: the description's `Done` function gets the paths on the main thread, or `NULL` when the user cancels or the dialog fails. Lua: `ecs.dialog.show(desc, function(files) end)`.
- The description's `location` is where the dialog starts: a folder, or a file. A save dialog starts at the file, and suggests its name. The systems' open dialogs start only in a folder, and Linux's portal, given a file, starts at the root, so an open file or open folder dialog given a file that exists starts in its folder, `./` for a file named without one; a test's `fileDialog` (17.5) shows that folder.
- No code can close the system's dialogs. When the plugin that asked is disabled, reloads (9.10) or the program exits, its `Done` runs with `NULL` before the plugin's `Destroy`, and what the user chooses later reaches nobody. A plugin whose code stops cannot show another.
- While a test runs, a file dialog does not show: it waits until the test answers it with `test.fileDialog` (17.5).
- `ECSDialog_ShowMessage(title, message, buttons, count, &button)` waits for the user. Lua: `ecs.dialog.showMessage(title, text, buttons)`.
- The core draws a message dialog itself, over the OS window of the event that asks, or over the main window: a shade over the window, and a box in its middle with the title, the message and the buttons. The title and the message wrap to the box's width, between words, and a word wider than the box, such as a long path, breaks between its characters, so no text leaves the box. A popup, such as one whose button asks, is above its OS window, so popups are off the screen while the dialog waits; the open ones show again after the answer. It needs no other program. SDL's system message boxes need zenity on Wayland, and a compositor may never show its window, so OpenECS would wait for an answer that cannot come.
- Return and Space press the chosen button, at first the first; Left, Right and Tab choose another, and Escape presses the last. A click is a press and a release of the left button on the same button. Closing the window, or the system's request to quit, presses the last button too.
- While a dialog waits, no plugin code runs, as with a system dialog: no timers, no events, no functions that other threads sent to the main thread (3.3), no workers' messages (3.4) and no drawing of panels. The panels show the pixels of their last frame. The events of the OS windows, such as resizes, and of the system's theme and keyboard layout reach the main loop after the answer, and other input is the dialog's. One dialog shows at a time; a second one cannot be shown, nor can one while the user picks a colour in the tool's windows or on Windows (below).
- `ECSDialog_PickColor(plugin, Done, data)` lets the user take a colour from the screen with the next click, also of another program's window. It does not wait: `Done` gets the colour on the main thread, or `NULL` when the user cancels. Lua: `ecs.dialog.pickColor(function(color) end)`, with the colour as `"#RRGGBB"`, or nil. The left button picks; another button or Escape cancels. The pick starts once the frame shows what the callback that asked left, so a menu that it was chosen in is not in the way.
- How the user picks is the system's matter:
  - On Linux, the desktop's own picker shows, which the desktop portal starts (`org.freedesktop.portal.Screenshot`, `PickColor`). It waits on a thread of its own, so the tool goes on meanwhile. No program reads the screen itself on Wayland.
  - On Windows, a window over each display shows the display's picture from before, and the core waits as for a message dialog. Going to another program, as with Alt+Tab, cancels the pick, and that program keeps the keyboard. A lens beside the pointer shows the pixels around it, larger, with the one that a click takes in the middle.
  - Where the desktop has no picker, as without a portal, the user picks in the tool's own windows, with the same lens. While a test runs, the user always picks so (17.5).
  - Popups are off the screen while the user picks on Windows or in the tool's windows, so what they cover can be picked.
- One colour is picked at a time: a new pick ends the one that waits, whose `Done` gets `NULL`. When the plugin that asked is disabled or reloads, or the program exits, its `Done` runs with `NULL` before the plugin's `Destroy`.

### 7.8 Binding keys

- Keys are bound in keys tables (including `"MouseBack"` and `"MouseForward"` for mouse buttons 4 and 5, which focus the panel under the pointer if any and run their binding when pressed). A field whose value is the name of a function binds a key or button combination to it, and `false` removes the key from the layers below. A field named `prefix` holds the keys after the core prefix (7.5). A field named after a panel type holds the keys that work while a panel of that type has focus, and a field named after a plugin the keys that work while a panel of any of the plugin's types has focus. A plugin's name has no dot and is never `prefix` (9.2), and a panel type's has one (9.9), so the field's name tells them apart.

  ```lua
  keys = {
    ["Ctrl+N"] = "canvas.new",                     -- for the whole tool
    prefix = { G = "canvas.grid" },                -- after the core prefix
    canvas = { ["Ctrl+Z"] = "canvas.undo" },       -- while any of the canvas plugin's panels has focus
    ["canvas.view"] = { Delete = "canvas.clear" }, -- while a canvas has focus
  }
  ```

- The keys tables, from the lowest layer to the highest:

  | Layer    | Keys tables                                                                                                                |
  | -------- | -------------------------------------------------------------------------------------------------------------------------- |
  | Defaults | The core's settings file (12.1), and the keys that plugins bind for their panel types, for themselves and after the prefix |
  | Preset   | The preset's `keys`, and each workspace's `keys` (13.2)                                                                    |
  | User     | The `keys` of the user's settings file for every tool (12.3)                                                               |
  | Tool     | The `keys` of the user's settings file for this tool (12.3)                                                                |

- A key press runs the binding of the highest layer that binds it. Within a layer, a panel type's keys win over its plugin's, and a plugin's over the whole tool's; of the same scope, the current workspace's keys win over the preset's own. A key that the winning binding removes goes to the focused panel.
- `ECSKey_Bind(plugin, scope, key, function)`, and in Lua `ecs.key.bind(scope, key, function)`, give a default key to a function for one of the plugin's own panel types; with the plugin's own name as the scope, for all of its panel types, so a tool whose undo works in each of its panels binds it once; with the scope `prefix`, a key after the prefix to one of the plugin's own functions, such as the settings window's `,`. A plugin's key for one of its panel types wins over its key for all of them. With no scope (`nullptr`, nil in Lua), a key for one of the plugin's own functions in the whole tool, such as history's `Ctrl+Z`, below the preset and the user's keys. The core's keys after the prefix win over a plugin's. When two plugins give the same key in the same scope, for the whole tool or after the prefix, neither runs: the clash is reported, `ECSKey_List` marks both bindings `clash`, and the key does nothing until the preset or the user binds it, so which plugin wins never depends on the order they load in.
- `ECSKey_List(list)`, in Lua `ecs.key.list()`, lists every binding of the keys tables in effect, the plugins' keys for their panel types among the defaults: its key as it is written, its function or false, its scope (the whole tool, `prefix`, a plugin or a panel type), its layer, whether it comes from the current workspace, whether it is the binding of its key that runs in its scope, and whether it clashes with another plugin's (`clash`). A plugin's binding that runs in its scope may still lose to one for a panel type, while a panel of that type has focus.
- `ECSKey_ListUses(scope, key, list)`, in Lua `ecs.key.uses(scope, key)`, lists what a press of a key runs now where a key of a scope works, so a control that binds a key can say what the key does already (7.4). Each is a binding, as `ECSKey_List` gives it. For the whole tool, whose keys work in every panel, that may be several, such as one of a panel type and one everywhere else; for a panel type or a plugin, what runs in its panels, also a key of the whole tool; and for `prefix`, what runs after the prefix. A key that is removed or clashes runs nothing, and the prefix is no binding.
- `ECSKey_Set(scope, key, function)`, in Lua `ecs.key.set(scope, key, function)`, changes a key in the user's settings file, as `ECSSetting_Set` changes a setting (12.2): a function's name binds it, false removes it from the layers below, and nil takes the user's binding away. A key that the user's file for this tool has in the scope is changed there, and any other in the file for every tool. `ECSKey_SetForTool`, in Lua `ecs.key.setForTool`, changes the file for this tool, as `ECSSetting_SetForTool` does; with nil, the user's binding for every tool applies again. A key is found in a file however it is written there, such as `Shift+Ctrl+S`, and keeps that text.
- `ECSKey_ListFunctions(list)`, in Lua `ecs.key.functions()`, lists the functions a key can run, with their descriptions and owners. So a plugin, such as the standard plugin keys, shows and changes every binding.
- A key text that is not a key combination is reported. Once the session is built, a key that runs a function its owner does not have is reported, if the owner runs (12.1), and so is a name in the preset's hint that no key can run (7.3).
- A function bound by name takes no arguments, or one argument: the focused panel. Its signature is `void()` or `void(handle<ecs.panel>)`.
- The core registers its own bindable actions as functions under `ecs`, for example `ecs.layout.focusLeft` and `ecs.layout.maximize`. So keys tables name them like any plugin function.
- Each of them is also a function of the `ecs` module with the same name, such as `ecs.layout.maximize()`. A key calls it with no arguments, which is the user's action: it acts on the focused panel, and locks stop it (6.4).
- One name is a function of the `ecs` module that takes an argument: `ecs.layout.close(panel)`. A key runs the user's action of the same name: it closes the focused panel, unless it is locked.
- C runs them by name with `ECSService_GetFunction`.

### 7.9 Drag and drop of data

- `ECSPanel_AcceptDrops(panel, types, count)`, and in Lua `panel:acceptDrops(types)`, set the types of data a panel accepts, such as `color`. A new call replaces the list. A faulted panel accepts nothing, and a restarted panel sets its list again.
- `ECSPanel_StartDrag(panel, type, value)`, and in Lua `panel:startDrag(type, value)`, start dragging data while a pointer button that was pressed on the panel is held, usually from its `PointerDown` or `PointerMove` event. The core copies the value. `ECSPopup_StartDrag(popup, type, value)`, in Lua `popup:startDrag(type, value)`, starts one from a popup (4.6) while a button pressed on it is held, so a row of a palette is dragged onto a panel: the popup gets no pointer moves while it drags, gets its release after the drop, and stays open. Data is dropped only on panels, not on popups.
- While data is dragged, the panel that started the drag gets no pointer moves, as its press is still held. Another panel under the pointer gets them, as when no button is held, so it can show what the pointer is over; the focus does not move to it. Escape cancels the drag.
- The core draws nothing over the panels while data is dragged: each panel that accepts the type shows where the data lands itself, from `DragOver` until `DragLeave`, as OpenECS-std's ui does. A plugin that draws without ui draws its own mark from those events.
- The panel under the pointer that accepts the type gets a `DragOver` event when the drag starts over it and at each move, even the panel that started the drag, so a list can show where its own row will land. The event holds the position and the data, as `Drop` does. When the data leaves the panel, or the drag is cancelled or dropped, the panel gets `DragLeave`, which holds nothing. So a panel shows where the data will land from `DragOver` until `DragLeave`.
- On release of the button that was held as the drag started, the panel under the pointer gets `DragLeave`, then a `Drop` event if it accepts the type, even the panel that started the drag. Another button does nothing meanwhile (7.2). The event holds the position and the data, which `ECSDropData_GetType` and `ECSDropData_GetValue` read during the event. A Lua panel's `dragOver` and `drop` events have the fields `dataType` and `value`. The panel that started the drag still gets its `PointerUp`.
- Files and text dropped from other applications arrive the same way: files as `file-list`, a list of paths, and text as `text`, a string. While dragged over a window before release (`SDL_EVENT_DROP_POSITION`), panels that accept `file-list` (or `text`) receive `DragOver` with an empty placeholder value (`{}` or `""`) so they can mark where external files or text would land, and `DragLeave` when the pointer leaves or the drop completes.
- Data dropped on a panel that does not accept its type is dropped nowhere.
