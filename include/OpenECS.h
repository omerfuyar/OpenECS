#pragma once

// The plugin interface of OpenECS. This is the only header a plugin includes.

#include "shu.h"

#pragma region Macros

/// @brief Version of OpenECS (DESIGN 19.1). Between releases it is the next release with "-dev".
#define OPENECS_VERSION "0.10.0-dev"

/// @brief Version of this plugin interface. The core refuses a plugin whose manifest names another version.
#define OPENECS_API_VERSION 10

#if defined(_WIN32)
#ifdef OPENECS_CORE
/// @brief Marks a core function that plugins call. The core exports it; on Windows, a plugin imports it through the executable's import library, libOpenECS.a.
#define OPENECS_EXPORT __declspec(dllexport)
#else
/// @brief Marks a core function that plugins call. The core exports it; on Windows, a plugin imports it through the executable's import library, libOpenECS.a.
#define OPENECS_EXPORT __declspec(dllimport)
#endif
/// @brief Marks a plugin function that the core calls, such as ECSPlugin_Init. The plugin exports it.
#define OPENECS_PLUGIN __declspec(dllexport)
#else
/// @brief Marks a core function that plugins call. The core exports it; on Windows, a plugin imports it through the executable's import library, libOpenECS.a.
#define OPENECS_EXPORT __attribute__((visibility("default")))
/// @brief Marks a plugin function that the core calls, such as ECSPlugin_Init. The plugin exports it.
#define OPENECS_PLUGIN __attribute__((visibility("default")))
#endif

/// @brief Lets the compiler check the arguments of a printf-style function.
/// @param formatIndex Position of the format parameter, counting from 1.
/// @param argumentsIndex Position of the first argument that the format uses.
#define OPENECS_PRINTF(formatIndex, argumentsIndex) __attribute__((format(printf, formatIndex, argumentsIndex)))

#pragma endregion Macros

#pragma region Types

/// @brief A colour: alpha, red, green and blue, one byte each, so 0xFF4C8BF5 is an opaque blue. Lua and settings write colours as texts, which ECSColor_Parse reads.
typedef u32 ECSColor;

/// @brief Handle of a loaded plugin. Functions that act for a plugin take it first.
typedef struct ECSIPlugin *ECSPlugin;

/// @brief Handle of a panel.
typedef struct ECSIPanel *ECSPanel;

/// @brief Handle of a timer.
typedef struct ECSITimer *ECSTimer;

/// @brief A plugin's subscription to a named event.
typedef struct ECSISubscription *ECSSubscription;

/// @brief Handle of a popup. Services take it as handle<ecs.popup>.
typedef struct ECSIPopup *ECSPopup;

/// @brief A function of a service, of any signature. Cast it to its real type before calling it.
typedef void (*ECSFunction)(void);

/// @brief A function that runs later, on the main thread or on a worker thread.
/// @param data The data given with the function.
typedef void (*ECSTaskFunction)(void *data);

/// @brief What runs on the main thread when background work ends (ECS_RunInBackground).
/// @param data What the work got.
/// @param dropped Whether the work never ran, because its plugin is being disabled or the program exits. The function frees what data holds either way.
typedef void (*ECSTaskDoneFunction)(void *data, bool dropped);

/// @brief Function that a timer calls.
/// @param data The data given when the timer started.
typedef void (*ECSTimerFunction)(void *data);

/// @brief A generic value: nil, a boolean, an integer, a number, a string, or a table that holds a list and named fields. Saved state, settings and services use values.
typedef struct ECSIValue ECSValue;

/// @brief Function called with a named event that a plugin subscribed to.
/// @param data The data given to ECSEvent_Subscribe.
/// @param name Name of the event.
/// @param value What the event carries; nil if it carries nothing. Valid only during the call.
typedef void (*ECSEventFunction)(void *data, const char *name, const ECSValue *value);

/// @brief What a call of an offered function ends with (ECSService_CallOffered). It runs once for each call, so it frees what data holds.
/// @param data The data given with the call.
/// @param result What the function gave: nil for nothing, the value itself for one, and a table by their names for more, where the function's own result is named result. nullptr when the call failed. Valid only during the call.
/// @param error Why the call failed, or nullptr. Valid only during the call.
typedef void (*ECSServiceDoneFunction)(void *data, const ECSValue *result, const char *error);

/// @brief Destroys the object of a handle when Lua no longer uses the handle.
/// @param object The object.
typedef void (*ECSHandleDestroyFunction)(void *object);

/// @brief Type of a value.
typedef enum ECSValueType
{
    ECSValueType_Nil = 0,
    ECSValueType_Bool,
    ECSValueType_Integer,
    ECSValueType_Number,
    ECSValueType_String,
    ECSValueType_Table,
    ECSValueType_Buffer, // bytes that may hold zeros; Lua gives a string with a zero byte as a buffer
    ECSValueType_Handle, // an object of a handle type, which the value does not own
} ECSValueType;

/// @brief Type of picture a panel draws into.
typedef enum ECSSurfaceType
{
    ECSSurfaceType_Pixels = 0,
    ECSSurfaceType_Gpu, // drawn with ECSGpu_Clear and ECSGpu_Draw, and empty when each Draw starts
} ECSSurfaceType;

/// @brief The picture a panel draws into. Valid only during the Draw call. Services take it as handle<ecs.surface>, so a panel can pass it to a service that draws.
typedef struct ECSSurface
{
    ECSSurfaceType type;
    i32 width;       // physical pixels
    i32 height;      // physical pixels
    f32 scale;       // physical pixels per layout unit
    SHUSlice pixels; // pixels type: ARGB8888 in native byte order, premultiplied alpha
    i32 pitch;       // pixels type: bytes per row
    bool kept;       // pixels type: the pixels still hold the picture of the last Draw, so Draw may change only what changed
} ECSSurface;

/// @brief Vertices, or indices of vertices, on the GPU.
typedef struct ECSIGpuBuffer *ECSGpuBuffer;

/// @brief A picture on the GPU, which a fragment shader samples.
typedef struct ECSIGpuTexture *ECSGpuTexture;

/// @brief A compiled shader of one stage.
typedef struct ECSIGpuShader *ECSGpuShader;

/// @brief Two shaders, and how vertices are laid out and drawn with them.
typedef struct ECSIGpuPipeline *ECSGpuPipeline;

/// @brief What a buffer on the GPU holds.
typedef enum ECSGpuBufferUsage
{
    ECSGpuBufferUsage_Vertices = 0, // one after another, each as a pipeline's attributes lay it out
    ECSGpuBufferUsage_Indices,      // 32-bit numbers of vertices, from 0
} ECSGpuBufferUsage;

/// @brief The kinds of compiled shader code, each a bit, so ECSGpu_GetShaderCodes gives several in one number.
typedef enum ECSGpuShaderCode
{
    ECSGpuShaderCode_Spirv = 1U << 0U, // Vulkan's
    ECSGpuShaderCode_Dxbc = 1U << 1U,  // Direct3D 12's, of shader model 5.1
    ECSGpuShaderCode_Dxil = 1U << 2U,  // Direct3D 12's, of shader model 6
    ECSGpuShaderCode_Msl = 1U << 3U,   // Metal's, as source text
} ECSGpuShaderCode;

/// @brief The stage that a shader is for.
typedef enum ECSGpuStage
{
    ECSGpuStage_Vertex = 0,
    ECSGpuStage_Fragment,
} ECSGpuStage;

/// @brief Describes a shader. Passed to ECSGpu_CreateShader.
/// In SPIR-V, a vertex shader's uniform blocks are in set 1, and a fragment shader's samplers in set 2 and its uniform blocks in set 3, each with bindings from 0. In Direct3D 12's code, these sets are register spaces.
typedef struct ECSGpuShaderDesc
{
    ECSGpuStage stage;
    ECSGpuShaderCode code; // the kind of the bytes, one that ECSGpu_GetShaderCodes gives
    SHUSliceView bytes;    // the code
    const char *entry;     // the function that the stage starts in, or nullptr for "main"
    u32 uniformCount;      // how many uniform blocks it reads, one at most
    u32 samplerCount;      // how many textures it samples, one at most, and none in a vertex shader
} ECSGpuShaderDesc;

/// @brief A value of each vertex, which the vertex shader reads.
typedef enum ECSGpuAttribute
{
    ECSGpuAttribute_Float = 0, // one f32
    ECSGpuAttribute_Float2,
    ECSGpuAttribute_Float3,
    ECSGpuAttribute_Float4,
    ECSGpuAttribute_Color, // red, green, blue and alpha, a byte each, which the shader reads as four floats from 0 to 1
} ECSGpuAttribute;

/// @brief What the vertices of a draw make.
typedef enum ECSGpuPrimitive
{
    ECSGpuPrimitive_Triangles = 0,
    ECSGpuPrimitive_TriangleStrip,
    ECSGpuPrimitive_Lines,
    ECSGpuPrimitive_LineStrip,
    ECSGpuPrimitive_Points,
} ECSGpuPrimitive;

/// @brief Which triangles are left out. A front face's vertices go counter-clockwise.
typedef enum ECSGpuCull
{
    ECSGpuCull_None = 0,
    ECSGpuCull_Front,
    ECSGpuCull_Back,
} ECSGpuCull;

/// @brief How the colour that a fragment shader gives mixes with the one under it.
typedef enum ECSGpuBlend
{
    ECSGpuBlend_None = 0,      // it replaces it
    ECSGpuBlend_Alpha,         // it covers it by its alpha
    ECSGpuBlend_Premultiplied, // as Alpha, of a colour that is multiplied by its alpha already
    ECSGpuBlend_Add,           // it is added to it
} ECSGpuBlend;

/// @brief Describes a pipeline. Passed to ECSGpu_CreatePipeline.
typedef struct ECSGpuPipelineDesc
{
    ECSGpuShader vertex; // the pipeline keeps nothing of its shaders, so they can go after it is made
    ECSGpuShader fragment;
    const ECSGpuAttribute *attributes; // of each vertex, in order, one after another without gaps, at the shader's locations from 0
    usz attributeCount;                // from 1 to 16
    ECSGpuPrimitive primitive;
    ECSGpuCull cull;
    ECSGpuBlend blend;
    bool depth; // what it draws covers what is farther, and is covered by what is nearer, among all that a Draw draws with such pipelines; else it covers whatever is there
} ECSGpuPipelineDesc;

/// @brief Describes a draw. Passed to ECSGpu_Draw. What is left out is zero.
typedef struct ECSGpuDraw
{
    ECSGpuPipeline pipeline;
    ECSGpuBuffer vertices;         // the vertices, or nullptr to take vertexBytes
    SHUSliceView vertexBytes;      // vertices for this draw alone, which are copied
    ECSGpuBuffer indices;          // the indices of the vertices, three for each triangle, or nullptr to take indexBytes
    SHUSliceView indexBytes;       // indices for this draw alone, 32-bit numbers, which are copied; with no indices at all, the vertices are drawn in order
    usz count;                     // how many indices are drawn, or vertices without indices; 0 draws all
    SHUSliceView vertexUniforms;   // the vertex shader's first uniform block, laid out as std140 lays it out, which is copied
    SHUSliceView fragmentUniforms; // the fragment shader's
    ECSGpuTexture texture;         // the fragment shader's first texture, or nullptr
    bool nearest;                  // the texture's nearest pixel is taken, sharp, as pixel art wants; else the nearest ones are blended
    bool clipped;                  // only what is inside clip is drawn
    struct
    {
        i32 x; // in the surface's pixels
        i32 y;
        i32 width;
        i32 height;
    } clip;
} ECSGpuDraw;

/// @brief Where a panel goes, next to a target panel.
typedef enum ECSZone
{
    ECSZone_Default = 0, // where new panels go by default; for a move, the same as ECSZone_Center
    ECSZone_Center,      // the target's group
    ECSZone_Left,        // a split beside the target's group
    ECSZone_Right,
    ECSZone_Top,
    ECSZone_Bottom,
    ECSZone_Window, // a new pop-out window, which needs no target
} ECSZone;

/// @brief Modifier keys held during an event, as bits.
typedef enum ECSModifier
{
    ECSModifier_None = 0,
    ECSModifier_Shift = 1U << 0U,
    ECSModifier_Ctrl = 1U << 1U,
    ECSModifier_Alt = 1U << 2U,
    ECSModifier_Super = 1U << 3U,
    ECSModifier_AltGr = 1U << 4U,
} ECSModifier;

/// @brief A shape of the pointer, which a panel shows while the pointer is over it or while it holds a press (ECSPanel_SetCursor).
typedef enum ECSCursor
{
    ECSCursor_Default = 0, // the system's arrow
    ECSCursor_Text,        // the I-beam, over text that is typed in
    ECSCursor_Pointer,     // the hand, over a link
    ECSCursor_Move,        // four arrows, while something moves anywhere
    ECSCursor_ResizeX,     // two arrows across, as over a divider between side-by-side panels, and over a number that a drag changes
    ECSCursor_ResizeY,     // two arrows up and down, as over a divider between stacked panels
    ECSCursor_Crosshair,   // a cross, to point at a place exactly
    ECSCursor_NotAllowed,  // a circle with a stroke, where what is dragged cannot go
    ECSCursor_None,        // no pointer, over a panel that draws its own
    ECSCursor_Count,
} ECSCursor;

/// @brief Type of an event.
typedef enum ECSPanelEventType
{
    ECSPanelEventType_PointerDown = 0,
    ECSPanelEventType_PointerUp,
    ECSPanelEventType_PointerMove,
    ECSPanelEventType_Wheel,
    ECSPanelEventType_KeyDown,
    ECSPanelEventType_KeyUp,
    ECSPanelEventType_Focused,
    ECSPanelEventType_Unfocused,
    ECSPanelEventType_Shown,           // the panel became visible
    ECSPanelEventType_Hidden,          // the panel is no longer visible: another tab, workspace or maximized group is shown
    ECSPanelEventType_Resized,         // the panel's size changed while it is visible
    ECSPanelEventType_Drop,            // data of a type the panel accepts was dropped on it
    ECSPanelEventType_Text,            // text typed while the panel has focus and accepts text
    ECSPanelEventType_DragOver,        // data of a type the panel accepts is dragged over it, also by the panel itself; sent at each move
    ECSPanelEventType_DragLeave,       // the data that DragOver told of left the panel, or its drag was dropped or cancelled
    ECSPanelEventType_PointerLeave,    // the pointer left the panel: to another panel, the core's interface, a popup or out of the OS window, or a menu opened
    ECSPanelEventType_PointerUnlocked, // the pointer is no longer locked to the panel (ECSPanel_LockPointer), whatever ended the lock
} ECSPanelEventType;

/// @brief Handle of dragged or dropped data, valid only during the DragOver or Drop event that carries it. ECSDropData_GetType and ECSDropData_GetValue read it.
typedef struct ECSIDropData *ECSDropData;

/// @brief An event sent to a panel. Its type chooses the member of the union that is set.
typedef struct ECSPanelEvent
{
    ECSPanelEventType type;
    u32 modifiers; // ECSModifier bits held when the event happened

    union
    {
        // PointerDown, PointerUp and PointerMove
        struct
        {
            f32 x;      // position in surface pixels
            f32 y;      // position in surface pixels
            i32 button; // PointerDown and PointerUp: 1 left, 2 middle, 3 right
            i32 clicks; // PointerDown and PointerUp: the press's place in a row of quick presses there, as the system counts them; 2 for a double click
            f32 moveX;  // PointerMove: how far it moved to the right since its last move, in surface pixels; while it is locked (ECSPanel_LockPointer), x and y stay and this goes on
            f32 moveY;  // PointerMove: how far it moved down
        } pointer;

        // Wheel
        struct
        {
            f32 x;       // pointer position in surface pixels
            f32 y;       // pointer position in surface pixels
            f32 scrollX; // scrolled amount; positive is to the right, which Shift with a wheel that turns up and down gives too (7.2)
            f32 scrollY; // scrolled amount; positive is away from the user
        } wheel;

        // KeyDown and KeyUp
        struct
        {
            const char *name;  // the key's name, as Lua's events give it, such as "Return" or "A", or a button of the mouse that ECSPanel_TakeNextKey gives; valid until the program exits
            const char *place; // the key at its place on a US keyboard, such as "W" for the key that types Z on a French one, or "" when the system does not say; valid until the program exits
        } key;

        // Shown and Resized
        struct
        {
            f32 width;  // in layout units
            f32 height; // in layout units
        } size;

        // DragOver and Drop
        struct
        {
            f32 x;            // position in surface pixels
            f32 y;            // position in surface pixels
            ECSDropData data; // the dragged or dropped data
        } drop;

        // Text
        struct
        {
            const char *text; // UTF-8, valid during the event
        } text;
    };
} ECSPanelEvent;

/// @brief Creates a panel's state. Required.
/// @param panel The new panel.
/// @param savedState The state the session saved, or nullptr for a new panel.
/// @param version The version the state was saved with.
/// @param retState The panel's state, which the other functions of the type get.
/// @return SHUResult_Ok, or an error; the panel then shows the error.
typedef SHUResult (*ECSPanelCreateFunction)(ECSPanel panel, const ECSValue *savedState, u32 version, void **retState);

/// @brief Destroys a panel's state. Required.
/// @param state The panel's state.
typedef void (*ECSPanelDestroyFunction)(void *state);

/// @brief Draws a panel into its surface.
/// @param state The panel's state.
/// @param surface The surface, valid only during the call.
/// @param seconds Time since the panel was last drawn.
typedef void (*ECSPanelDrawFunction)(void *state, ECSSurface *surface, f64 seconds);

/// @brief Tells a panel about an event.
/// @param state The panel's state.
/// @param event The event, valid only during the call.
typedef void (*ECSPanelEventFunction)(void *state, const ECSPanelEvent *event);

/// @brief Saves a panel's state into the session.
/// @param state The panel's state.
/// @param retSavedState The value to fill; it starts as nil.
/// @return SHUResult_Ok, or an error.
typedef SHUResult (*ECSPanelSaveStateFunction)(void *state, ECSValue *retSavedState);

/// @brief Gives what a test reads of a panel, test.panel(id).test, such as its elements' rectangles, apart from what the session keeps. Only a test asks for it.
/// @param state The panel's state.
/// @param retTestState The value to fill; it starts as nil.
/// @return SHUResult_Ok, or an error.
typedef SHUResult (*ECSPanelTestStateFunction)(void *state, ECSValue *retTestState);

/// @brief Saves a panel's unsaved work.
/// @param state The panel's state.
/// @return SHUResult_Ok, or an error, which cancels closing the panel.
typedef SHUResult (*ECSPanelSaveFunction)(void *state);

/// @brief Type of a popup.
typedef enum ECSPopupType
{
    ECSPopupType_Menu = 0, // takes the key presses while it is open; Escape closes it
    ECSPopupType_Tooltip,  // takes no key presses and no pointer events: they go to what is under it
} ECSPopupType;

/// @brief Draws a popup into its surface.
/// @param data The data of the popup's description.
/// @param surface The surface, valid only during the call.
typedef void (*ECSPopupDrawFunction)(void *data, ECSSurface *surface);

/// @brief Tells a popup about a pointer, wheel or key event. Positions are in the popup's surface pixels. A tooltip gets none.
/// @param data The data of the popup's description.
/// @param event The event, valid only during the call.
typedef void (*ECSPopupEventFunction)(void *data, const ECSPanelEvent *event);

/// @brief Tells a popup's owner that it has closed. The popup is invalid afterwards.
/// @param data The data of the popup's description.
typedef void (*ECSPopupClosedFunction)(void *data);

/// @brief Where a panel is in its OS window, in the panel's surface pixels, which a popup's anchor uses. Given by ECSPanel_GetPlace.
typedef struct ECSPanelPlace
{
    f32 x; // the panel's top left corner, from the OS window's
    f32 y;
    f32 windowWidth; // the OS window's size
    f32 windowHeight;
} ECSPanelPlace;

/// @brief Describes a popup. Passed to ECSPopup_Open.
typedef struct ECSPopupDesc
{
    ECSPopupType type;
    f32 anchorX; // the left edge, the top and the height of what the popup opens next to, in the panel's surface pixels
    f32 anchorY;
    f32 anchorHeight;
    f32 width; // the popup's size, in layout units
    f32 height;

    // required
    ECSPopupDrawFunction Draw;

    // optional, nullptr if unused
    ECSPopupEventFunction Event;
    ECSPopupClosedFunction Closed;

    void *data; // passed to the functions
} ECSPopupDesc;

/// @brief An entry that a menu popup shows. Passed to ECSPopup_SetItems.
typedef struct ECSPopupItem
{
    const char *label;
    const char *keys; // text of the keys that run it, or nullptr
    bool enabled;     // the user can choose it
    bool chosen;      // it is the entry that Return runs
} ECSPopupItem;

/// @brief Runs a menu entry that a plugin made, as ECSMenuEntry's Click.
/// @param data The entry's data.
typedef void (*ECSMenuClickFunction)(void *data);

/// @brief An entry of a menu that the core shows. Passed to ECSPanel_OpenMenu. An entry runs a function by its name, or its own Click; one with
/// entries opens a submenu; a line and a heading only set entries apart.
typedef struct ECSMenuEntry
{
    const char *label;                  // what it says; nullptr for the description of its function
    const char *keys;                   // keys shown at its end, as ECSKey_GetLabel takes them, such as "Ctrl+D" or "{canvas.copy}"; nullptr for the keys bound to its function
    const char *function;               // name of a service function it runs on the menu's panel, void(handle<ecs.panel>) or void(), or nullptr
    ECSMenuClickFunction Click;         // what it runs instead, as the panel's plugin, or nullptr
    void *data;                         // passed to Click
    const char *tooltip;                // shown when the pointer rests on it, such as why it cannot be used now, or nullptr
    bool disabled;                      // shown dimmed, and it runs nothing
    bool checked;                       // it is on: it shows a mark in place of its keys
    bool line;                          // a line between entries, which has nothing else
    bool heading;                       // its label names the entries below it, which a line sets apart; it cannot be chosen
    bool named;                         // it makes something named by the search: a search's list shows it after what the search found, with the search after its label, and ECSMenu_GetSearch gives the search while it runs
    const struct ECSMenuEntry *entries; // a submenu's entries, which open beside it, or nullptr
    usz count;                          // number of the submenu's entries
} ECSMenuEntry;

/// @brief Says whether a registered menu item can be used now, for the panel its menu is for: the focused panel for the title bar's menus and buttons.
/// @param panel The panel, or nullptr when none has the focus.
/// @param data The item's data.
/// @param retWhy Gets why it cannot be used, which its dimmed entry's tooltip shows; a text that stays valid until the next call, or nullptr.
/// @return true if it can be used.
typedef bool (*ECSMenuItemEnabledFunction)(ECSPanel panel, void *data, const char **retWhy);

/// @brief Gives a registered menu item's label now, such as "Restore" in place of "Maximize".
/// @return The label, valid until the next call, or nullptr for the item's own.
typedef const char *(*ECSMenuItemLabelFunction)(ECSPanel panel, void *data);

/// @brief Says whether a registered menu item is on now, so its entry shows a mark, as Play while the game plays.
typedef bool (*ECSMenuItemCheckedFunction)(ECSPanel panel, void *data);

/// @brief Gives the entries of a registered item's submenu, built each time its menu opens, such as a list of recent projects.
/// @param retEntries Gets the entries, which stay valid until the next call; the core copies them. Their Click runs as the item's plugin.
/// @return Number of entries.
typedef usz (*ECSMenuItemEntriesFunction)(ECSPanel panel, void *data, const ECSMenuEntry **retEntries);

/// @brief A menu item that a plugin registers (DESIGN 6.11): an entry of a menu of the title bar, of a panel's menu, or a button of the title bar.
/// Passed to ECSMenu_Add. Its items stand in groups, which lines set apart; the groups follow the lowest order in each, and the items in a group
/// their order. Items of one order keep the order in which they were added.
typedef struct ECSMenuItemDesc
{
    const char *menu;     // the menu: one that the preset names, such as "File"; "ecs.panel" for every panel's menu; a panel type, such as "canvas.view", for its panels' menu after the core's entries; or "ecs.titleBar" for a button of the title bar
    const char *function; // name of a service function it runs, void(handle<ecs.panel>) or void(); nullptr for an item that opens the submenu of Entries
    const char *label;    // what it says; nullptr for the description of its function. An item of Entries without a label puts the entries in its place
    const char *group;    // the group it stands in, such as "clipboard"; nullptr for the menu's group without a name
    i32 order;            // its place in its group, smaller first

    // optional, nullptr if unused; each runs as the plugin, with the panel the menu is for
    ECSMenuItemEnabledFunction Enabled;
    ECSMenuItemLabelFunction Label;
    ECSMenuItemCheckedFunction Checked;
    ECSMenuItemEntriesFunction Entries;
    void *data; // passed to the functions

    // a button of the title bar's own
    bool right; // it stands at the title bar's right end
    bool field; // it looks like a text field, with the keys that run its function
    f32 width;  // its width in layout units, or 0 for as wide as its label and keys
} ECSMenuItemDesc;

/// @brief Describes a panel type. Passed to ECSPanelType_Register.
typedef struct ECSPanelTypeDesc
{
    const char *name;            // the local name, such as "view"; the core names the type with the plugin's name, "canvas.view"
    const char *title;           // default title for tabs and menus
    const char *category;        // the submenu of the menu Panel that lists the type within its plugins' folder, such as "Tiles"; nullptr: Other
    const char *open;            // a function that shows a panel of the type, which the menu Panel runs, such as one that opens it beside another; nullptr: the menu focuses one in the current workspace, or opens one
    u32 stateVersion;            // version of the saved state
    ECSSurfaceType surface;      // ECSSurfaceType_Pixels, or ECSSurfaceType_Gpu to draw with ECSGpu_Draw or the gpu plugin
    bool continuous;             // true: Draw runs every frame while the panel is shown, for animation; false: only when it is shown, resized or asks with ECSPanel_Redraw
    const char *const *redrawOn; // names of events, such as "files.changed": each one emitted draws every panel of the type again; nullptr for none
    usz redrawOnCount;           // number of names in redrawOn

    // required
    ECSPanelCreateFunction Create;
    ECSPanelDestroyFunction Destroy;

    // optional, nullptr if unused
    ECSPanelDrawFunction Draw;
    ECSPanelEventFunction Event;
    ECSPanelSaveStateFunction SaveState;
    ECSPanelSaveFunction Save;
    ECSPanelTestStateFunction TestState;
} ECSPanelTypeDesc;

/// @brief Type of a setting's value.
typedef enum ECSSettingType
{
    ECSSettingType_Bool = 0,
    ECSSettingType_Integer,
    ECSSettingType_Number,
    ECSSettingType_String,
    ECSSettingType_Choice, // one string of a list
    ECSSettingType_Key,    // a key combination, such as "Ctrl+Shift+P"
    ECSSettingType_List,   // a table with list items only
    ECSSettingType_Table,
    ECSSettingType_Color,  // "#RRGGBB" or "#RRGGBBAA"
    ECSSettingType_Path,   // a text that names a file, which the settings window lets the user choose with a file dialog
    ECSSettingType_Folder, // a text that names a folder, which the settings window lets the user choose with a folder dialog
} ECSSettingType;

/// @brief Tells a setting's owner that the value in effect changed. It runs after the queued events, outside other callbacks.
/// @param data The data given with the setting.
typedef void (*ECSSettingChangedFunction)(void *data);

/// @brief Tells whether a setting takes a value, such as whether a path names a font. The value has the setting's type, and is within its limits and one of its choices.
/// It runs for each value that a settings file or a plugin gives the setting, maybe while the setting is declared, but not for the default. It declares and sets no setting.
/// @param value The value. Valid only during the call.
/// @param data The data given with the setting.
/// @param retWhy Gets why the setting does not take it, such as "'notes.txt' is no font", which the settings window and the log show; a text that stays valid until the next call, or nullptr.
/// @return true if the setting takes it.
typedef bool (*ECSSettingCheckFunction)(const ECSValue *value, void *data, const char **retWhy);

/// @brief Describes a setting. Passed to ECSSetting_Declare.
typedef struct ECSSettingDesc
{
    const char *name; // the local name, such as "grid"; the core names the setting with the plugin's name, "canvas.grid"
    ECSSettingType type;
    const char *description; // one line, for the settings window
    bool hidden;             // hidden from the settings window, such as internal run-only state
    // the default, in the field of the setting's type
    bool defaultBool;
    i64 defaultInteger;
    f64 defaultNumber;
    const char *defaultString;    // string, path, folder, choice, key and color settings
    const ECSValue *defaultValue; // any setting: the default as a value, in place of the fields above; without one, a list or table setting starts empty
    const char *const *choices;   // choice settings: the allowed strings, ending with nullptr
    // integer and number settings: the least and the greatest value that the setting takes, both 0 for no limits; INFINITY leaves a side open
    f64 min;
    f64 max;
    f64 step; // integer and number settings: what the settings window changes the value by and rounds it to; 0 to change it by 1

    // optional, nullptr if unused
    ECSSettingCheckFunction Check;
    ECSSettingChangedFunction Changed;
    void *data; // passed to the functions
} ECSSettingDesc;

/// @brief Saves a plugin's own state when the session is saved.
/// @param data The data of the plugin's description.
/// @param retSavedState The value to fill; it starts as nil.
/// @return SHUResult_Ok, or an error.
typedef SHUResult (*ECSPluginSaveStateFunction)(void *data, ECSValue *retSavedState);

/// @brief Restores a plugin's own state when a session that holds it is applied, before panels are created.
/// @param data The data of the plugin's description.
/// @param state The saved state.
/// @param version The version the state was saved with.
/// @return SHUResult_Ok, or an error.
typedef SHUResult (*ECSPluginRestoreStateFunction)(void *data, const ECSValue *state, u32 version);

/// @brief Destroys what a plugin holds, before the program exits or when the plugin is disabled, while timers and events still work. The plugin may start again in the
/// same run, so it also empties the variables that its ECSPlugin_Init does not set (DESIGN 9.7).
/// @param data The data of the plugin's description.
typedef void (*ECSPluginDestroyFunction)(void *data);

/// @brief Describes a plugin's own life, apart from its panels: the state it saves in sessions, and what it does before the program exits. Passed to ECSPlugin_Register.
/// A plugin is created when it loads, by ECSPlugin_Init or its Lua code, and destroyed before the program exits or when it is disabled, as a panel is created when it opens and
/// destroyed when it closes.
typedef struct ECSPluginDesc
{
    u32 stateVersion; // version of the state the plugin saves now; RestoreState gets the version the state was saved with

    // optional, nullptr if unused; SaveState and RestoreState go together
    ECSPluginSaveStateFunction SaveState;
    ECSPluginRestoreStateFunction RestoreState;
    ECSPluginDestroyFunction Destroy;

    void *data; // passed to the functions
} ECSPluginDesc;

/// @brief Type of a file dialog.
typedef enum ECSDialogType
{
    ECSDialogType_OpenFile = 0,
    ECSDialogType_SaveFile,
    ECSDialogType_OpenFolder,
} ECSDialogType;

/// @brief A filter of a file dialog.
typedef struct ECSDialogFilter
{
    const char *name;    // shown to the user, such as "Images"
    const char *pattern; // extensions without dots, separated by semicolons, such as "png;jpg"; "*" for every file
} ECSDialogFilter;

/// @brief Gets the user's choice in a file dialog, on the main thread.
/// @param data The data given with the dialog.
/// @param files The chosen paths, valid during the call, or nullptr if the user cancelled, the dialog failed, or the plugin's code stops while the dialog is open.
/// @param count Number of paths.
typedef void (*ECSDialogDoneFunction)(void *data, const char *const *files, usz count);

/// @brief Gets the colour that the user picked, on the main thread.
/// @param data The data given with the pick.
/// @param color The colour, opaque, valid during the call, or nullptr if the user cancelled, another pick began, or the plugin's code stops meanwhile.
typedef void (*ECSDialogColorFunction)(void *data, const ECSColor *color);

/// @brief Describes a file dialog. Passed to ECSDialog_Show.
typedef struct ECSDialogDesc
{
    ECSDialogType type;
    const ECSDialogFilter *filters; // file dialogs: the filters to choose from, or nullptr
    usz filterCount;
    const char *location; // the folder or file to start in, or nullptr
    bool many;            // open dialogs: the user may choose more than one

    ECSDialogDoneFunction Done;
    void *data; // passed to Done
} ECSDialogDesc;

/// @brief Level of a log message.
typedef enum ECSLogLevel
{
    ECSLogLevel_Debug = 0,
    ECSLogLevel_Info,
    ECSLogLevel_Warning,
    ECSLogLevel_Error,
} ECSLogLevel;

#pragma endregion Types

#pragma region Plugin Functions

/// @brief Every native plugin defines this function. The core calls it once, after it loads the plugin's library. The plugin registers everything it provides here.
/// @param plugin The plugin itself. Keep it for the functions that act for the plugin.
/// @return SHUResult_Ok, or an error to mark the plugin failed.
/// @lua none: a Lua plugin's code runs when it is loaded
OPENECS_PLUGIN SHUResult ECSPlugin_Init(ECSPlugin plugin);

#pragma endregion Plugin Functions

#pragma region Core Functions

/// @brief Gives the folder a plugin was loaded from, such as for its images. Main thread only.
/// @param plugin The plugin.
/// @return The folder, ending with a separator. The core owns it while the plugin is loaded.
/// @lua none: the field ecs.plugin.folder
OPENECS_EXPORT const char *ECSPlugin_GetFolder(ECSPlugin plugin);

/// @brief Tells whether a character separates the folders of a path: '/', or on Windows '\' too. Thread-safe.
/// @param character The character.
/// @return true if it is a separator.
/// @lua none: Lua code gives paths to the functions that take them
OPENECS_EXPORT bool ECSPath_IsSeparator(char character);

/// @brief Tells whether a path is absolute: it starts with a separator, or on Windows with a drive, such as C:\ or C:/. Thread-safe.
/// @param path The path.
/// @return true if it is absolute.
/// @lua none: Lua code gives paths to the functions that take them
OPENECS_EXPORT bool ECSPath_IsAbsolute(const char *path);

/// @brief Finds the last separator of a path. Thread-safe.
/// @param path The path.
/// @return The separator in the path, or nullptr if it has none.
/// @lua none: Lua code gives paths to the functions that take them
OPENECS_EXPORT const char *ECSPath_FindLastSeparator(const char *path);

/// @brief Makes a path absolute and plain: a relative path starts at the program's folder; / separates its folders, the . and .. it
/// passes through are left out, and it ends with / only when it ended with a separator, so two paths of one file compare equal. Thread-safe.
/// @param retFullPath The absolute path. Free it with ECSPath_Free.
/// @param path The path.
/// @return SHUResult_Ok, or SHUResult_ErrAllocation.
/// @lua ecs.path.full
OPENECS_EXPORT SHUWUR SHUResult ECSPath_GetFull(char **retFullPath, const char *path);

/// @brief Frees a path that ECSPath_GetFull gave. Thread-safe.
/// @param path The path, or nullptr.
/// @lua none: Lua code gives paths to the functions that take them
OPENECS_EXPORT void ECSPath_Free(char *path);

/// @brief Gets the tool's data folder, where its plugins keep what they make or download for the tool, such as runtimes: data/ in the tool's
/// folder of OpenECS's folder (DESIGN 16). Every plugin of the tool shares it; it is made when this is first called. Main thread only.
/// @return The folder, full as ECSPath_GetFull makes it and ending with /, valid until the program exits; or nullptr if there is no folder for OpenECS,
/// as when neither XDG_DATA_HOME nor HOME is set, or it cannot be made.
/// @lua ecs.path.data
OPENECS_EXPORT const char *ECSPath_GetData(void);

/// @brief The folders and files of OpenECS that ECSPath_GetKnown gives (DESIGN 16).
typedef enum ECSKnownPath
{
    ECSKnownPath_OpenECS = 0, // OpenECS's folder, which holds everything of the user's: settings, presets, plugins, the log and the tools' folders
    ECSKnownPath_Presets,     // the user's presets
    ECSKnownPath_Plugins,     // the user's plugins
    ECSKnownPath_Tool,        // the tool's folder: its settings, its last session and its data
    ECSKnownPath_Install,     // the folder of OpenECS's program, with the plugins that it ships
    ECSKnownPath_Log,         // the log file, which each start writes anew
    ECSKnownPath_Examples,    // the folder of the examples beside the program, whose presets show what a tool can do
    ECSKnownPath_Count,
} ECSKnownPath;

/// @brief Gives a folder or a file of OpenECS (DESIGN 16), such as for a launcher that opens it in the system's file manager. Main thread only.
/// @param path Which one.
/// @return Its path, a folder's ending with a separator, valid while OpenECS runs; nullptr if there is none, as OpenECS's own folders in a test, or the
/// examples where OpenECS came without them.
/// @lua ecs.path.known, which names it "openecs", "presets", "plugins", "tool", "install", "log" or "examples"
OPENECS_EXPORT const char *ECSPath_GetKnown(ECSKnownPath path);

/// @brief Registers a plugin's description: how it saves and restores its own state in sessions, and what it does before the program exits. Call it once, from ECSPlugin_Init. Main thread only.
/// @param plugin The plugin.
/// @param desc Description of the plugin. The core copies it.
/// @return SHUResult_Ok, or SHUResult_ErrAssertion, a misuse, if the description has only one of SaveState and RestoreState, or the plugin registered already.
/// @lua ecs.plugin.register
OPENECS_EXPORT SHUWUR SHUResult ECSPlugin_Register(ECSPlugin plugin, const ECSPluginDesc *desc);

/// @brief Lists every plugin in the plugin folders (DESIGN 9.3), loaded or not; a plugin whose manifest is not valid is reported in the log and left out. For each, a table of its name, version, description, enabled, failed, depends, a list of the names it depends on, origin, the folder it comes from: "tool", the preset's own plugins, "user", the user's plugin folder, or "openecs", the plugins that OpenECS ships, and folder, its own folder's path, ending with a separator. Main thread only.
/// @param retList The value to fill with the list.
/// @return SHUResult_Ok, or SHUResult_ErrAllocation.
/// @lua ecs.plugins.list
OPENECS_EXPORT SHUWUR SHUResult ECSPlugins_List(ECSValue *retList);

/// @brief Enables a plugin, and the plugins it depends on, when the current pass of the main loop ends, so no plugin code runs then (DESIGN 9.10). The core emits ecs.pluginsChanged after it. Main thread only.
/// @param name The plugin's name.
/// @return SHUResult_Ok, or SHUResult_ErrAllocation. A plugin that cannot be enabled is reported then.
/// @lua ecs.plugins.enable
OPENECS_EXPORT SHUWUR SHUResult ECSPlugins_Enable(const char *name);

/// @brief Disables a plugin when the current pass of the main loop ends, after asking about the unsaved work of its panels, which become placeholders (DESIGN 9.10). A plugin that an enabled plugin depends on is not disabled, which is reported. The core emits ecs.pluginsChanged after it. Main thread only.
/// @param name The plugin's name.
/// @return SHUResult_Ok, or SHUResult_ErrAllocation. Cancel keeps the plugin enabled.
/// @lua ecs.plugins.disable
OPENECS_EXPORT SHUWUR SHUResult ECSPlugins_Disable(const char *name);

/// @brief Reloads a plugin, and the plugins that depend on it, when the current pass of the main loop ends: disables them without asking, as their panels keep their state in placeholders, and enables them again from their files (DESIGN 9.11). Main thread only.
/// @param name The plugin's name: an enabled plugin, or one that a reload failed to start.
/// @return SHUResult_Ok, or SHUResult_ErrAllocation. A plugin that cannot be started again is reported, and starts when its files change while ecs.reloadPlugins is on.
/// @lua ecs.plugins.reload
OPENECS_EXPORT SHUWUR SHUResult ECSPlugins_Reload(const char *name);

/// @brief Gives where the main thread's time went while the setting ecs.profile is on (DESIGN 3.5), as a table, or nil while it is off. Main thread only.
/// The table holds passes, a list of the last passes of the main loop, the oldest first, each a table of the seconds of its steps: wait, input, timers,
/// events, layout, panels, upload, interface and present. It holds plugins, a list of the plugins whose code ran in the last whole second, the most time
/// first, each a table of its name, seconds (its own time in that second, without the plugins it called), longest (its longest call, in seconds) and
/// calls. And it holds panels, a list of the panels that drew in that second, the same way, each with its id and type in place of a name, and the time
/// of the plugins that its Draw called. It holds functions, a list of the 50 Lua functions that took the most of that second, the most first, each a
/// table of its name, plugin, samples and seconds.
/// @param retProfile The value to fill.
/// @return SHUResult_Ok, or SHUResult_ErrAllocation.
/// @lua ecs.profile.get
OPENECS_EXPORT SHUWUR SHUResult ECSProfile_Get(ECSValue *retProfile);

/// @brief Writes a message to the log, with the plugin's name. Thread-safe.
/// @param plugin The plugin that writes the message.
/// @param level Level of the message.
/// @param format printf-style format.
/// @param ... Format arguments.
/// @lua ecs.log.debug, ecs.log.info, ecs.log.warn, ecs.log.error
OPENECS_EXPORT OPENECS_PRINTF(3, 4) void ECS_Log(ECSPlugin plugin, ECSLogLevel level, const char *format, ...);

/// @brief Write a message to the log in a plugin's name at one level, as ECS_Log does: ECS_LogInfo(plugin, "Loaded %d files.", count).
#define ECS_LogDebug(plugin, ...) ECS_Log((plugin), ECSLogLevel_Debug, __VA_ARGS__)
#define ECS_LogInfo(plugin, ...) ECS_Log((plugin), ECSLogLevel_Info, __VA_ARGS__)
#define ECS_LogWarn(plugin, ...) ECS_Log((plugin), ECSLogLevel_Warning, __VA_ARGS__)
#define ECS_LogError(plugin, ...) ECS_Log((plugin), ECSLogLevel_Error, __VA_ARGS__)

/// @brief Fails a service's call for a cause outside its caller, such as a missing file (DESIGN 10.8): writes why into the call's out string error, and logs it as a warning in the plugin's name while the setting ecs.logServiceErrors is on. The function then returns, giving nothing. Thread-safe.
/// @param plugin The plugin whose function fails.
/// @param retError The function's out string error. The message stays valid until the next ECS_Fail on the same thread.
/// @param format printf-style format of why.
/// @param ... Format arguments.
/// @lua ecs.fail
OPENECS_EXPORT OPENECS_PRINTF(3, 4) void ECS_Fail(ECSPlugin plugin, const char **retError, const char *format, ...);

/// @brief Checks that a function is used as it must be, such as an image's bytes against its size (DESIGN 1.4). When the condition does not hold, it reports the misuse and makes the callback that runs fail: its panel faults, or its plugin is disabled (DESIGN 14.2). The function then returns at once, giving nothing; when Lua made the call, the Lua code stops at it. Thread-safe.
/// @param plugin The plugin whose function checks.
/// @param condition What must hold.
/// @param format printf-style format of what is wrong, formatted only when the condition does not hold.
/// @param ... Format arguments.
/// @return The condition.
/// @lua ecs.check
OPENECS_EXPORT OPENECS_PRINTF(3, 4) bool ECS_Check(ECSPlugin plugin, bool condition, const char *format, ...);

/// @brief Runs a function on a worker thread, then another function on the main thread. Thread-safe.
/// @param plugin The plugin that asks.
/// @param work Runs on a worker thread from a small pool. It must not call core functions that are for the main thread only.
/// @param done Runs on the main thread, once: after work returns, or with dropped set when the work never ran, because its plugin is being disabled or the program exits. It runs before the plugin's Destroy then. It may be nullptr.
/// @param data Passed to both functions.
/// @return SHUResult_Ok, SHUResult_ErrAllocation, or SHUResult_ErrInternal if no worker thread can start, the plugin is being disabled, or the program exits.
/// @lua none: Lua code never runs on worker threads; Lua plugins use services that work in the background
OPENECS_EXPORT SHUWUR SHUResult ECS_RunInBackground(ECSPlugin plugin, ECSTaskFunction work, ECSTaskDoneFunction done, void *data);

/// @brief Runs a function on the main thread, at a step of the main loop; never while a message dialog waits. Thread-safe. A function that a plugin's thread sent runs before the plugin's library is unloaded, after its Destroy.
/// @param function The function.
/// @param data Passed to the function.
/// @return SHUResult_Ok, or SHUResult_ErrAllocation.
/// @lua none: Lua code runs only on the main thread
OPENECS_EXPORT SHUWUR SHUResult ECS_RunOnMainThread(ECSTaskFunction function, void *data);

/// @brief Registers a panel type. The core copies the description and its texts. Each name in redrawOn is matched when an event is emitted, so the event
/// may be declared later or never; an event declared now by a plugin that the type's plugin does not depend on is a misuse, as ECSEvent_Subscribe's is.
/// Main thread only.
/// @param plugin The plugin that provides the panel type.
/// @param desc Description of the panel type, with its local name; the core adds the plugin's name and a dot.
/// @return SHUResult_Ok, SHUResult_ErrAssertion, a misuse, if the description is invalid, or SHUResult_ErrAllocation.
/// @lua ecs.panel.registerType
OPENECS_EXPORT SHUWUR SHUResult ECSPanelType_Register(ECSPlugin plugin, const ECSPanelTypeDesc *desc);

/// @brief Adds an item to a menu (DESIGN 6.11): a menu of the title bar that the preset names, every panel's menu, a panel type's menu, or the
/// title bar's buttons. The core copies the description and its texts. The item goes when its plugin stops. Main thread only.
/// @param plugin The plugin that adds it.
/// @param desc The item.
/// @return SHUResult_Ok, SHUResult_ErrAssertion, a misuse, if the item has neither a function nor Entries, or a panel type's menu is not one of the
/// plugin's types, or SHUResult_ErrAllocation.
/// @lua ecs.menu.add
OPENECS_EXPORT SHUWUR SHUResult ECSMenu_Add(ECSPlugin plugin, const ECSMenuItemDesc *desc);

/// @brief Gives what was typed into the menus' search while the chosen entry runs, such as the name of what an entry with named makes (DESIGN 6.8).
/// Main thread only.
/// @return The search, valid while the entry runs and empty when nothing was typed; nullptr when no entry runs.
/// @lua ecs.menu.search
OPENECS_EXPORT const char *ECSMenu_GetSearch(void);

/// @brief Lists the registered panel types, so a plugin can offer to open them. Main thread only.
/// @param retList The value to set to a list sorted by plugin, then by title. Each entry is a table: name, title, plugin (the name of the plugin that registered it), category (missing for a type without one), and description (that plugin's description, from its manifest).
/// @return SHUResult_Ok, or SHUResult_ErrAllocation.
/// @lua ecs.panel.listTypes
OPENECS_EXPORT SHUWUR SHUResult ECSPanelType_List(ECSValue *retList);

/// @brief Creates a nil value, for a plugin that passes a value to the core or to a service. Main thread only, as every function that reads or changes
/// a value is.
/// @param retValue The new value. Destroy it with ECSValue_Destroy.
/// @return SHUResult_Ok, or SHUResult_ErrAllocation.
OPENECS_EXPORT SHUWUR SHUResult ECSValue_Create(ECSValue **retValue);

/// @brief Destroys a value that ECSValue_Create made, with everything it holds, and sets the handle to nullptr. Main thread only.
/// @param value Value to destroy, or a handle to nullptr.
OPENECS_EXPORT void ECSValue_Destroy(ECSValue **value);

/// @brief Gets the type of a value.
/// @param value The value, or nullptr.
/// @return Its type; ECSValueType_Nil for nullptr.
OPENECS_EXPORT ECSValueType ECSValue_GetType(const ECSValue *value);

/// @brief Reads a boolean.
/// @param value The value, or nullptr.
/// @param fallback Returned if the value is not a boolean.
/// @return The boolean.
OPENECS_EXPORT bool ECSValue_GetBool(const ECSValue *value, bool fallback);

/// @brief Reads an integer. A number with no fraction counts as an integer.
/// @param value The value, or nullptr.
/// @param fallback Returned if the value is not an integer.
/// @return The integer.
OPENECS_EXPORT i64 ECSValue_GetInteger(const ECSValue *value, i64 fallback);

/// @brief Reads a number. An integer counts as a number.
/// @param value The value, or nullptr.
/// @param fallback Returned if the value is not a number.
/// @return The number.
OPENECS_EXPORT f64 ECSValue_GetNumber(const ECSValue *value, f64 fallback);

/// @brief Reads a string.
/// @param value The value, or nullptr.
/// @param fallback Returned if the value is not a string.
/// @return The string. Valid as long as the value does not change.
OPENECS_EXPORT const char *ECSValue_GetString(const ECSValue *value, const char *fallback);

/// @brief Reads a buffer. A string counts as a buffer of its bytes, without the zero at its end.
/// @param value The value, or nullptr.
/// @param fallback Returned if the value is neither a buffer nor a string.
/// @return The bytes, which the caller must not change. Valid as long as the value does not change.
OPENECS_EXPORT SHUSlice ECSValue_GetBuffer(const ECSValue *value, SHUSlice fallback);

/// @brief Reads a handle of a type.
/// @param value The value, or nullptr.
/// @param type Full name of the handle type, such as "web.request".
/// @return The object, or nullptr if the value is not a handle of that type.
OPENECS_EXPORT void *ECSValue_GetHandle(const ECSValue *value, const char *type);

/// @brief Counts the list items of a table.
/// @param table The table, or nullptr.
/// @return Number of items; 0 if the value is not a table.
OPENECS_EXPORT usz ECSValue_GetListCount(const ECSValue *table);

/// @brief Gets a list item of a table.
/// @param table The table, or nullptr.
/// @param index Position of the item, starting at 0.
/// @return The item, or nullptr if the value is not a table or has no such item.
OPENECS_EXPORT const ECSValue *ECSValue_GetListItem(const ECSValue *table, usz index);

/// @brief Gets a named field of a table.
/// @param table The table, or nullptr.
/// @param name Name of the field.
/// @return The field, or nullptr if the value is not a table or has no such field.
OPENECS_EXPORT const ECSValue *ECSValue_GetTableField(const ECSValue *table, const char *name);

/// @brief Counts the named fields of a table.
/// @param table The table, or nullptr.
/// @return Number of named fields; 0 if the value is not a table.
OPENECS_EXPORT usz ECSValue_GetTableFieldCount(const ECSValue *table);

/// @brief Gets a named field of a table by its position, to go through every field.
/// @param table The table, or nullptr.
/// @param index Position of the field, starting at 0, below ECSValue_GetTableFieldCount. Fields keep the order they were set in, as long as none is removed.
/// @param retName The field's name, valid while the table does not change; nullptr if there is no such field.
/// @return The field, or nullptr if the value is not a table or has no such field.
OPENECS_EXPORT const ECSValue *ECSValue_GetTableFieldAt(const ECSValue *table, usz index, const char **retName);

/// @brief Makes a value nil.
/// @param value The value.
OPENECS_EXPORT void ECSValue_SetNil(ECSValue *value);

/// @brief Makes a value a boolean.
/// @param value The value.
/// @param boolean The boolean.
OPENECS_EXPORT void ECSValue_SetBool(ECSValue *value, bool boolean);

/// @brief Makes a value an integer.
/// @param value The value.
/// @param integer The integer.
OPENECS_EXPORT void ECSValue_SetInteger(ECSValue *value, i64 integer);

/// @brief Makes a value a number.
/// @param value The value.
/// @param number The number.
OPENECS_EXPORT void ECSValue_SetNumber(ECSValue *value, f64 number);

/// @brief Makes a value a string. The core copies the text.
/// @param value The value.
/// @param string The string.
/// @return SHUResult_Ok, or SHUResult_ErrAllocation; the value is unchanged then.
OPENECS_EXPORT SHUWUR SHUResult ECSValue_SetString(ECSValue *value, const char *string);

/// @brief Makes a value a buffer. The core copies the bytes.
/// @param value The value.
/// @param buffer The bytes.
/// @return SHUResult_Ok, or SHUResult_ErrAllocation; the value is unchanged then.
OPENECS_EXPORT SHUWUR SHUResult ECSValue_SetBuffer(ECSValue *value, SHUSliceView buffer);

/// @brief Makes a value a handle: an object of a registered handle type, such as a panel. In Lua it is the object's handle, which owns the object: the type's Destroy is called once Lua no longer uses it. The value does not own the object, which must live as long as the value is used.
/// An emitted event's value is used later, when it is delivered: it gives no object once ECSHandle_Free or ECSHandle_Forget is called for the object.
/// @param value The value.
/// @param type Full name of the handle type, such as "ecs.panel". The core copies it.
/// @param object The object.
/// @return SHUResult_Ok, or SHUResult_ErrAllocation; the value is unchanged then.
OPENECS_EXPORT SHUWUR SHUResult ECSValue_SetHandle(ECSValue *value, const char *type, void *object);

/// @brief Makes a value a handle, as ECSValue_SetHandle does, of an object that the plugin keeps, such as an image that it shows again at each draw. Lua's handle does not own the object, which stays when Lua no longer uses the handle: the plugin frees it, as with draw.freeImage, and Lua's handle is invalid from then on.
/// @param value The value.
/// @param type Full name of the handle type, such as "draw.image". The core copies it.
/// @param object The object. One that Lua owns already stays Lua's.
/// @return SHUResult_Ok, or SHUResult_ErrAllocation; the value is unchanged then.
OPENECS_EXPORT SHUWUR SHUResult ECSValue_LendHandle(ECSValue *value, const char *type, void *object);

/// @brief Makes a value an empty table.
/// @param value The value.
OPENECS_EXPORT void ECSValue_SetTable(ECSValue *value);

/// @brief Adds a nil item to the end of a table's list. A value that is not a table becomes an empty table first.
/// @param table The table.
/// @param retItem The new item, to be set. Valid as long as the table is not set to something else.
/// @return SHUResult_Ok, or SHUResult_ErrAllocation.
OPENECS_EXPORT SHUWUR SHUResult ECSValue_AddListItem(ECSValue *table, ECSValue **retItem);

/// @brief Gets a named field of a table to set it, and adds it as nil if it is missing. A value that is not a table becomes an empty table first.
/// @param table The table.
/// @param name Name of the field. The core copies it.
/// @param retField The field, to be set. Valid as long as the table is not set to something else.
/// @return SHUResult_Ok, or SHUResult_ErrAllocation.
OPENECS_EXPORT SHUWUR SHUResult ECSValue_SetTableField(ECSValue *table, const char *name, ECSValue **retField);

/// @brief Makes a value a deep copy of another, such as a dropped value that a plugin passes on.
/// @param retCopy The value to set to the copy.
/// @param source The value to copy, or nullptr for nil. Must not be retCopy, or inside it.
/// @return SHUResult_Ok, SHUResult_ErrAssertion, a misuse, or SHUResult_ErrAllocation; retCopy holds a partial copy then.
OPENECS_EXPORT SHUWUR SHUResult ECSValue_Copy(ECSValue *retCopy, const ECSValue *source);

/// @brief Declares a setting. Its value in effect comes from the highest settings layer that sets it with the right type; otherwise it is the default. Main thread only.
/// @param plugin The plugin that owns the setting.
/// @param desc Description of the setting, with its local name; the core adds the plugin's name and a dot. The core copies it.
/// @return SHUResult_Ok, SHUResult_ErrAssertion, a misuse, if the description is invalid or the name is taken, or SHUResult_ErrAllocation.
/// @lua ecs.setting.declare
OPENECS_EXPORT SHUWUR SHUResult ECSSetting_Declare(ECSPlugin plugin, const ECSSettingDesc *desc);

/// @brief Gets the value in effect of a declared setting. Main thread only.
/// @param name Name of the setting, such as "canvas.grid" or "ecs.focus".
/// @return The value, or nullptr if no setting has the name. Valid until the setting changes.
/// @lua ecs.setting.get
OPENECS_EXPORT const ECSValue *ECSSetting_Get(const char *name);

/// @brief Registers a function of a plugin's service, so other plugins and Lua can call it. Main thread only.
/// @param plugin The plugin that provides the function.
/// @param name The function's local name, such as "play"; the core adds the plugin's name and a dot, so others call it "mixer.play".
/// @param function The function, cast to ECSFunction. Its real type must match the signature; the core cannot check that.
/// @param signature The function's signature, such as "int(string, out float)". Types: void (result only), bool, int, int64, float, double, color (ECSColor in C, a colour text in Lua), string (string<path> when it is a path, which comes full from outside the tool), buffer, value (value<Type> names its Lua type, for definition files), handle<name> (handle<name>? when it may be nil, which is nullptr in C), struct<name> (a pointer to the struct; never the result), fn<signature>, out before a type, and keep before a callback that the function keeps after it returns.
/// @param description One line that says what the function does, which menus show. Lines after it say what its parameters and result are, for the definition files:
///                    "@param name text" for a parameter the signature names, and "@return text" for the result. A line that names no such parameter is reported.
/// @return SHUResult_Ok, SHUResult_ErrAssertion, a misuse, if the name or signature is invalid or the name is taken, or SHUResult_ErrAllocation.
/// @lua ecs.service.register
OPENECS_EXPORT SHUWUR SHUResult ECSService_RegisterFunction(ECSPlugin plugin, const char *name, ECSFunction function, const char *signature, const char *description);

/// @brief Looks up a function of a service. Lua functions come as C function pointers too. Main thread only.
/// @param plugin The plugin that asks. It may look up its own functions and those of the plugins its manifest depends on.
/// @param retFunction The function, to be cast to its real type. Valid until the plugin or the function's provider is disabled, or the program exits.
/// @param name Name of the function, such as "audio.play".
/// @param signature The signature the caller expects. It must match the registered one.
/// @return SHUResult_Ok, SHUResult_ErrNotFound if no function has the name, SHUResult_ErrPrivileges if the plugin does not depend on the provider, SHUResult_ErrAssertion, a misuse, if the signature is invalid, SHUResult_ErrBadData if it does not match, or SHUResult_ErrAllocation.
/// @lua ecs.service.get
OPENECS_EXPORT SHUWUR SHUResult ECSService_GetFunction(ECSPlugin plugin, ECSFunction *retFunction, const char *name, const char *signature);

/// @brief Releases a callback that a function kept: a parameter of type keep fn<signature>. A callback given by Lua is freed, and its Lua function may be collected; a callback given by C needs no release, and nothing happens. Main thread only.
/// @param callback The callback, or nullptr. It is invalid afterwards. Callbacks that are not released are freed when the program exits.
/// @lua none: Lua's garbage collector frees the callbacks that Lua keeps
OPENECS_EXPORT void ECSService_ReleaseCallback(ECSFunction callback);

/// @brief Tells whether a callback that a function kept runs nothing any more, as the plugin whose Lua code gave it was disabled or reloaded, or failed. What kept it then takes away what it was for, such as a menu's entry, and releases it. The event "ecs.pluginsChanged" tells when to ask. Main thread only.
/// @param callback The callback, or nullptr.
/// @return true if it is gone. false for one that still runs, for nullptr, and for a C function, whose pointer the core cannot guard: the plugin that gave it takes it back in its Destroy.
/// @lua ecs.service.isGone
OPENECS_EXPORT bool ECSService_IsGone(ECSFunction callback);

/// @brief Offers a registered function of the plugin outside the tool, such as to a script, whose arguments the plugin does not choose: the function checks what they mean, and says why it fails. OpenECS --call calls it from the command line, ECSService_ListOffered lists it, and ECSService_CallOffered calls it. Main thread only.
/// What it takes and gives is data with names: no parameter or output is a handle or a function, but for one. A function whose work ends after it returns takes a last parameter keep fn<void(...)> done, before out string error if it has one, and calls it once with all that it gives: the parameters of done are data with names, and a last string error says why it failed.
/// A parameter that is a path is a string<path>: a relative path from outside starts at the folder where OpenECS was started, and the function gets the full one.
/// @param plugin The plugin that registered the function.
/// @param name The function's local name, such as "addTask".
/// @return SHUResult_Ok, SHUResult_ErrAssertion, a misuse, if the plugin has no such function or its signature takes or gives something else, or SHUResult_ErrAllocation.
/// @lua ecs.service.register, with the field outside
OPENECS_EXPORT SHUWUR SHUResult ECSService_OfferOutside(ECSPlugin plugin, const char *name);

/// @brief Lists the functions that are offered outside the tool, sorted by name. Main thread only.
/// @param retList The value to set to a list of tables: name, description, and parameters and results, each a list of tables: name, type, as a signature writes it, description, luaType (of a value), path (true for a string<path>), optional (true for an argument that may be left out), and for a struct its struct type, struct, and its fields, listed as parameters are, with count for a list of a fixed length. A field that says nothing is missing.
/// @return SHUResult_Ok, or SHUResult_ErrAllocation.
/// @lua ecs.service.listOffered
OPENECS_EXPORT SHUWUR SHUResult ECSService_ListOffered(ECSValue *retList);

/// @brief Calls a function that is offered outside the tool, for a plugin that lets something outside use them, such as a server. The plugin needs no dependency on the function's plugin. The arguments are checked first, and a call that misuses the function fails, while its plugin goes on. Main thread only.
/// @param plugin The plugin that calls.
/// @param name Name of the function, such as "todo.addTask".
/// @param arguments A list of the arguments in their order, or a table by their names; nullptr for none. A missing bool is false, and a missing value nil; a relative path for a string<path> starts at the folder where OpenECS was started.
/// @param Done Called once with what the function gives, or why the call failed; maybe before this function returns. It is called too when the plugin is disabled or the program exits first.
/// @param data Passed to Done.
/// @lua ecs.service.callOffered
OPENECS_EXPORT void ECSService_CallOffered(ECSPlugin plugin, const char *name, const ECSValue *arguments, ECSServiceDoneFunction Done, void *data);

/// @brief Sets a setting for every tool, in the user's settings file, and writes the file. A setting that the user's file for this tool has is set there, as that file wins, so the new value is always in effect. A file that could not be read is not written: the change lasts until the program exits. Main thread only.
/// @param name Name of the setting.
/// @param value The new value. It must have the setting's type. The core copies it. nil, or nullptr, takes the user's value out of both files, so the value of the layers below applies.
/// @return SHUResult_Ok, SHUResult_ErrNotFound if no setting has the name, SHUResult_ErrBadData if the value has the wrong type, SHUResult_ErrFile if the file cannot be written, or SHUResult_ErrAllocation.
/// @lua ecs.setting.set
OPENECS_EXPORT SHUWUR SHUResult ECSSetting_Set(const char *name, const ECSValue *value);

/// @brief Sets a setting for this tool alone, in the user's settings file for the tool, which wins over the one for every tool, and writes the file. A file that could not be read is not written: the change lasts until the program exits. Main thread only.
/// @param name Name of the setting.
/// @param value The new value. It must have the setting's type. The core copies it. nil, or nullptr, takes the setting out of the tool's file, so the user's value for every tool applies, or that of the layers below.
/// @return SHUResult_Ok, SHUResult_ErrNotFound if no setting has the name, SHUResult_ErrBadData if the value has the wrong type, SHUResult_ErrFile if the file cannot be written, or SHUResult_ErrAllocation.
/// @lua ecs.setting.setForTool
OPENECS_EXPORT SHUWUR SHUResult ECSSetting_SetForTool(const char *name, const ECSValue *value);

/// @brief Sets a setting for this run only, in a layer above the user's settings files that no file keeps, such as a colour while a tool is busy. The settings window shows the value, and the user's own value comes back when it is taken away or the program exits. Main thread only.
/// @param name Name of the setting.
/// @param value The new value. It must have the setting's type. The core copies it. nil, or nullptr, takes the run's value away, so the value of the layers below applies.
/// @return SHUResult_Ok, SHUResult_ErrNotFound if no setting has the name, SHUResult_ErrBadData if the value has the wrong type, or SHUResult_ErrAllocation.
/// @lua ecs.setting.setForRun
OPENECS_EXPORT SHUWUR SHUResult ECSSetting_SetForRun(const char *name, const ECSValue *value);

/// @brief Lists every declared setting. Main thread only.
/// @param retList The value to set to a list of setting names, in the order they were declared.
/// @return SHUResult_Ok, or SHUResult_ErrAllocation.
/// @lua ecs.setting.list
OPENECS_EXPORT SHUWUR SHUResult ECSSetting_List(ECSValue *retList);

/// @brief Explains a setting: its value in effect, the layer it comes from, and what each layer says. Main thread only.
/// @param name Name of the setting.
/// @param retExplanation The value to set to a table: the setting's description as ECSSetting_Declare took it, with its full name (name, type, description, default, and choices for a choice setting), and where its value comes from: owner, value, layer, file (of that layer; missing for a plugin's default and for run), layers, which holds the value of each layer that sets it: default, theme, preset, user, tool and run, and refused, why the value of a layer above it is not in effect; missing when none is refused.
/// @return SHUResult_Ok, SHUResult_ErrNotFound if no setting has the name, or SHUResult_ErrAllocation.
/// @lua ecs.setting.explain
OPENECS_EXPORT SHUWUR SHUResult ECSSetting_Explain(const char *name, ECSValue *retExplanation);

/// @brief Registers a type of handles, for services that pass objects as handle<name>. In Lua, a handle is a cdata that names its type; the same object always gets the same Lua handle. Main thread only.
/// @param plugin The plugin that provides the objects.
/// @param name The type's local name, such as "sound"; the core adds the plugin's name and a dot, so signatures name it "handle<mixer.sound>".
/// @param Destroy Called with the object when Lua no longer uses its handle, or nullptr. A provider that keeps using the object counts references.
/// @return SHUResult_Ok, SHUResult_ErrAssertion, a misuse, if the name is invalid or taken, or SHUResult_ErrAllocation.
/// @lua ecs.handle.registerType
OPENECS_EXPORT SHUWUR SHUResult ECSHandle_RegisterType(ECSPlugin plugin, const char *name, ECSHandleDestroyFunction Destroy);

/// @brief Makes a function of the plugin a method of one of its handle types, so Lua calls it on a handle: socket:send(data, true) calls the function with the handle first. C calls the function itself. Main thread only.
/// @param plugin The plugin that provides the handle type and the function.
/// @param type The handle type's local name, such as "socket".
/// @param method The method's name in Lua, such as "send".
/// @param function The local name of a function of the plugin whose first parameter is a handle of the type, such as "socketSend".
/// @return SHUResult_Ok, SHUResult_ErrAssertion, a misuse, if the type or the function is not the plugin's, the function's first parameter is not such a handle, or the method exists, or SHUResult_ErrAllocation.
/// @lua ecs.handle.addMethod
OPENECS_EXPORT SHUWUR SHUResult ECSHandle_AddMethod(ECSPlugin plugin, const char *type, const char *method, const char *function);

/// @brief Registers a struct type: plain data with fixed fields, which functions take and give by value. C passes it by pointer, as a struct that the plugin's definition header declares; Lua gets a table of its fields, with the type's methods and operators. Main thread only.
/// @param plugin The plugin that provides the type.
/// @param name The type's local name, such as "vec3"; the core adds the plugin's name and a dot, so signatures name it "struct<cglm.vec3>".
/// @param fields Its fields in order, as a signature writes parameters: "float x, float y, float z". A field may be a list of a fixed length, "float m[16]", or another struct, "struct<cglm.vec3> position"; a struct of one list without a name, "float[16]", is that list in Lua. Fields are bool, int, int64, float, double, color or struct.
/// @return SHUResult_Ok, SHUResult_ErrAssertion, a misuse, if the name is invalid or taken, or the fields cannot be read, or SHUResult_ErrAllocation.
/// @lua ecs.struct.register
OPENECS_EXPORT SHUWUR SHUResult ECSStruct_Register(ECSPlugin plugin, const char *name, const char *fields);

/// @brief Makes a function of the plugin a method of one of its struct types, so Lua calls it on a struct: a:dot(b) calls the function with the struct first. A method named add, sub, mul, div, mod, pow, unm, concat, eq, lt, le, len or tostring is also Lua's operator: a + b calls add. C calls the function itself. Main thread only.
/// @param plugin The plugin that provides the struct type and the function.
/// @param type The struct type's local name, such as "vec3".
/// @param method The method's name in Lua, such as "dot".
/// @param function The local name of a function of the plugin whose first parameter is a struct of the type, such as "vec3Dot".
/// @return SHUResult_Ok, SHUResult_ErrAssertion, a misuse, if the type or the function is not the plugin's, the function's first parameter is not such a struct, or the method exists, or SHUResult_ErrAllocation.
/// @lua ecs.struct.addMethod
OPENECS_EXPORT SHUWUR SHUResult ECSStruct_AddMethod(ECSPlugin plugin, const char *type, const char *method, const char *function);

/// @brief Tells the core that a plugin frees an object of one of its handle types now, such as from a free function of its service, so Lua's handle of it is invalid from now on and its Destroy is not called for it. Main thread only.
/// @param object The object.
/// @lua none: Lua frees an object with its provider's free function, or lets go of its handle
OPENECS_EXPORT void ECSHandle_Forget(void *object);

/// @brief Frees an object of one of the plugin's handle types: Lua's handles of it are invalid from now on, and the type's Destroy is called with it, such as from a free function of the plugin's service. Main thread only.
/// @param plugin The plugin that registered the handle type.
/// @param type The handle type's local name, such as "sound".
/// @param object The object.
/// @lua none: Lua frees an object with its provider's free function, or lets go of its handle
OPENECS_EXPORT void ECSHandle_Free(ECSPlugin plugin, const char *type, void *object);

/// @brief Gives one of the plugin's functions a default key: for the whole tool; for one of the plugin's panel types, which works while a panel of
/// that type has focus; with the plugin's own name, for all of its panel types; or, with the scope "prefix", after the core prefix. A key for a
/// panel type wins over the same key for the plugin, and that over the whole tool's. The core's keys win over a plugin's. Two plugins that bind one
/// key for the whole tool or after the prefix are an error: neither runs until the preset or the user's settings bind it. Presets and the user's
/// settings can change any of them. Main thread only.
/// @param plugin The plugin. It owns the panel type, and the function for the whole tool and for "prefix".
/// @param scope nullptr for the whole tool, the name of the panel type, such as "canvas.view", the plugin's name, such as "canvas", or "prefix".
/// @param key The key combination, such as "Ctrl+E". A character is the key that types it by itself on the user's keyboard, else the key at its place on a US keyboard (DESIGN 7.3).
/// @param function Name of the function the key runs. It takes no arguments, or the focused panel: void() or void(handle<ecs.panel>).
/// @return SHUResult_Ok, SHUResult_ErrAssertion, a misuse, if the scope is neither the plugin's name nor one of its panel types, the function for the
/// whole tool or after the prefix is not the plugin's, or the key is not a key combination, or SHUResult_ErrAllocation.
/// @lua ecs.key.bind
OPENECS_EXPORT SHUWUR SHUResult ECSKey_Bind(ECSPlugin plugin, const char *scope, const char *key, const char *function);

/// @brief Lists every key binding of the keys tables in effect (DESIGN 7.8): the core's settings file, the plugins' keys for their panel types, the
/// preset, the current workspace and the user's settings. Each is a table of its key, as written; its function, or false for a key that the binding
/// removes; its scope, missing for the whole tool, "prefix" for the keys after the core prefix, a plugin's name for all of its panel types, or a panel type; its layer, "default", "preset",
/// "user" or "tool", the user's file for this tool; workspace, whether it comes from the current workspace; active, whether it is the binding of its key that runs in its scope; and clash, true for a
/// plugin's key for the whole tool or after the prefix that another plugin binds too, so neither runs. Main thread only.
/// @param retList The value to fill with the list.
/// @return SHUResult_Ok, or SHUResult_ErrAllocation.
/// @lua ecs.key.list
OPENECS_EXPORT SHUWUR SHUResult ECSKey_List(ECSValue *retList);

/// @brief Lists what a press of a key runs now where a key of a scope works (DESIGN 7.8), so a control that binds a key can say what the key does already: the bindings that run, each as in
/// ECSKey_List. The whole tool's scope is every panel, so a key may run several functions there, such as one of a panel type and one everywhere else. The list is empty for a key that runs nothing
/// there, also when it is removed or clashes. Main thread only.
/// @param scope The scope, as ECSKey_Set takes it: nullptr for the whole tool, "prefix", a plugin's name or a panel type.
/// @param key A key combination, such as "Ctrl+E".
/// @param retList The value to fill with the list.
/// @return SHUResult_Ok, SHUResult_ErrAssertion, a misuse, if the key is not a key combination or the scope is none of those, or SHUResult_ErrAllocation.
/// @lua ecs.key.uses
OPENECS_EXPORT SHUWUR SHUResult ECSKey_ListUses(const char *scope, const char *key, ECSValue *retList);

/// @brief Changes a key for every tool, in the user's settings file, and writes the file (DESIGN 7.8). A key that the user's file for this tool has in the
/// scope is changed there, as that file wins. Main thread only.
/// @param scope nullptr for the whole tool, "prefix" for the keys after the core prefix, a plugin's name for all of its panel types, such as "canvas",
/// or a panel type, such as "canvas.view".
/// @param key A key combination, such as "Ctrl+E".
/// @param function A function's name binds the key; false removes the key from the layers below; nil takes the user's binding out of both files, so the layers below apply.
/// @return SHUResult_Ok, SHUResult_ErrAssertion, a misuse, if the key is not a key combination, the scope is none of those, or the function none of
/// those values, or an error from writing the file.
/// @lua ecs.key.set
OPENECS_EXPORT SHUWUR SHUResult ECSKey_Set(const char *scope, const char *key, const ECSValue *function);

/// @brief Changes a key for this tool alone, in the user's settings file for the tool, which wins over the one for every tool, and writes the file (DESIGN 7.8).
/// Main thread only.
/// @param scope nullptr for the whole tool, "prefix" for the keys after the core prefix, a plugin's name for all of its panel types, or a panel type.
/// @param key A key combination, such as "Ctrl+E".
/// @param function A function's name binds the key; false removes the key from the layers below; nil takes the key out of the tool's file, so the user's binding for every tool
/// applies, or those of the layers below.
/// @return As ECSKey_Set.
/// @lua ecs.key.setForTool
OPENECS_EXPORT SHUWUR SHUResult ECSKey_SetForTool(const char *scope, const char *key, const ECSValue *function);

/// @brief Lists the functions that a key can run: those that take no arguments, or the focused panel. Each is a table of its name, description,
/// owner, the name of its plugin or "ecs", and panel, whether it takes the focused panel. Main thread only.
/// @param retList The value to fill with the list.
/// @return SHUResult_Ok, or SHUResult_ErrAllocation.
/// @lua ecs.key.functions
OPENECS_EXPORT SHUWUR SHUResult ECSKey_ListFunctions(ECSValue *retList);

/// @brief Gives keys as the user's keyboard labels them, to show them (DESIGN 7.3): on a German keyboard, "Alt+W, /" is "Alt+W, -", the key at the place of a US keyboard's /.
/// The comma's key is a word, as in "Alt+W, Comma".
/// The core shows the keys of its menus, of a plugin's menu entries and of tooltips so itself. A panel that shows keys draws again when a key or the keyboard layout changes.
/// Main thread only.
/// @param keys A key combination as its binding has it, such as "Ctrl+E"; a function in braces, such as "{canvas.clear}", for the key that runs it now, as in ECSKey_GetText; or several with ", "
/// between them. A function that no key runs is left out, and a part that is neither, such as "Click", stays as it is.
/// @return The text, valid until the next call; "" after a misuse.
/// @lua ecs.key.label
OPENECS_EXPORT const char *ECSKey_GetLabel(const char *keys);

/// @brief Puts the keys into a text that names functions in braces, to show it (DESIGN 7.3): "Press {canvas.clear} to empty it" is "Press Delete to empty it", with the key that runs the function
/// now, wherever the preset or the user moved it, as the user's keyboard labels it. Of several keys, it is the one that the menus show for the panel whose callback runs, else one of another panel
/// type's. {ecs.prefix} is the core prefix. A function that no key runs shows its description, in quotes; in round brackets of its own, as in "Search ({ui.find})", it goes with them. Braces around
/// anything else stay. The core does so itself for tooltips and a preset's hint. A panel that shows keys draws again when a key or the keyboard layout changes. Main thread only.
/// @param text The text.
/// @return The text with the keys, valid until the next call; "" after a misuse.
/// @lua ecs.key.text
OPENECS_EXPORT const char *ECSKey_GetText(const char *text);

/// @brief Opens a panel in the current workspace and focuses it. Any plugin may open any panel type. Main thread only. Not in a panel's or popup's Draw.
/// @param plugin The plugin that opens the panel.
/// @param retPanel The new panel. A missing type gives a placeholder.
/// @param type Name of the panel type.
/// @param state Saved state to create the panel from, in the type's current version, or nullptr for a new panel. The core copies it.
/// @param target A panel of the current workspace to open next to, or nullptr. With nullptr, the panel joins the group of the most recently focused panel of its type, or else the focused group.
/// @param zone Where next to the target: its group or a side of it; or ECSZone_Window for a new pop-out window.
/// @return SHUResult_Ok, SHUResult_ErrNotFound if the target is not in the current workspace, SHUResult_ErrPrivileges in a headless run, which has no panels, or SHUResult_ErrAllocation.
/// @lua ecs.layout.open
OPENECS_EXPORT SHUWUR SHUResult ECSLayout_Open(ECSPlugin plugin, ECSPanel *retPanel, const char *type, const ECSValue *state, ECSPanel target, ECSZone zone);

/// @brief Shows a panel of a type, as an entry of the menu Panel does without the type's own open function: focuses an open panel of the type in
/// the current workspace, or else opens one there where ECSLayout_Open puts it. Main thread only. Not in a panel's or popup's Draw.
/// @param plugin The plugin that shows the panel.
/// @param retPanel The panel, or nullptr.
/// @param type Name of the panel type.
/// @return SHUResult_Ok, or an error of ECSLayout_Open.
/// @lua ecs.layout.openOrFocus
OPENECS_EXPORT SHUWUR SHUResult ECSLayout_OpenOrFocus(ECSPlugin plugin, ECSPanel *retPanel, const char *type);

/// @brief Moves a panel into a target's group, or beside it, also from another workspace or OS window; or out into a new pop-out window. Main thread only. Not in a panel's or popup's Draw.
/// @param panel Panel to move.
/// @param target The target panel, or nullptr with ECSZone_Window.
/// @param zone Where next to the target, or ECSZone_Window for a new pop-out window in the panel's workspace. A panel alone in its OS window stays.
/// @return SHUResult_Ok, or SHUResult_ErrNotFound if a panel is not in the layout.
/// @lua ecs.layout.move
OPENECS_EXPORT SHUWUR SHUResult ECSLayout_Move(ECSPanel panel, ECSPanel target, ECSZone zone);

/// @brief Closes a panel. If it has unsaved work, the user is asked first and may cancel. Main thread only. Not in a panel's or popup's Draw.
/// @param panel Panel to close. Its handle is invalid after the panel closes.
/// @return true if the panel closed; false if the user kept its unsaved work.
/// @note Keys run ecs.layout.close, the user's close: it closes the focused panel, unless its group is locked.
/// @lua ecs.layout.close
OPENECS_EXPORT bool ECSLayout_Close(ECSPanel panel);

/// @brief Focuses a panel. If it is in another workspace, that workspace is shown; if it is behind another tab, its tab is shown. Main thread only.
/// @param panel Panel to focus.
/// @lua ecs.layout.focus
OPENECS_EXPORT void ECSLayout_Focus(ECSPanel panel);

/// @brief Gets the focused panel of the current workspace. Main thread only.
/// @return The panel, or nullptr if the workspace has none.
/// @lua ecs.layout.getFocus
OPENECS_EXPORT ECSPanel ECSLayout_GetFocus(void);

/// @brief Finds a panel in any workspace by its id. Main thread only.
/// @param id The panel's id, as ECSPanel_GetID gives it and the core's events carry it.
/// @return The panel, or nullptr if no open panel has the id.
/// @lua ecs.layout.findPanel
OPENECS_EXPORT ECSPanel ECSLayout_FindPanel(u32 id);

/// @brief Finds an open panel of a type: one in the current workspace first, then one in any workspace. Main thread only.
/// @param type The panel type's full name, such as "console.log".
/// @return The panel, or nullptr if no open panel has the type.
/// @lua ecs.layout.findByType
OPENECS_EXPORT ECSPanel ECSLayout_FindByType(const char *type);

/// @brief Counts the workspaces. Their numbers may have gaps, as a workspace left without panels goes: ECSWorkspace_List gives the numbers they have. Main thread only.
/// @return Number of workspaces.
/// @lua ecs.workspace.getCount
OPENECS_EXPORT usz ECSWorkspace_GetCount(void);

/// @brief Gets the current workspace. Main thread only.
/// @return Its number; workspaces are numbered from 1. 0 while the tool starts, before its workspaces are there.
/// @lua ecs.workspace.getCurrent
OPENECS_EXPORT usz ECSWorkspace_GetCurrent(void);

/// @brief Gets a workspace's name. Main thread only.
/// @param number Number of the workspace, from 1 to 10; another is a misuse.
/// @return The name, or nullptr if no workspace has the number. Valid until the workspace goes away.
/// @lua ecs.workspace.getName
OPENECS_EXPORT const char *ECSWorkspace_GetName(usz number);

/// @brief Lists the workspaces, in the order of their numbers, so a plugin finds every workspace without asking each number. Main thread only.
/// @param retList The value to set to a list. Each entry is a table: number, from 1, and name.
/// @return SHUResult_Ok, or SHUResult_ErrAllocation.
/// @lua ecs.workspace.list
OPENECS_EXPORT SHUWUR SHUResult ECSWorkspace_List(ECSValue *retList);

/// @brief Switches to a workspace. Main thread only.
/// @param number Number of the workspace, from 1 to 10: ECSWorkspace_Switch(10) switches to workspace 10. A number that no workspace has makes an empty one, which goes
/// again once another is shown, unless a panel was put in it. A number out of that range is a misuse.
/// @lua ecs.workspace.switch
OPENECS_EXPORT void ECSWorkspace_Switch(usz number);

/// @brief Writes the session to a file: the plugins' state, the workspaces and the panels with their saved state. Quitting still saves the tool's last session. Main thread only.
/// @param path Path of the file. Missing folders are created.
/// @return SHUResult_Ok, SHUResult_ErrFile if the file cannot be written, SHUResult_ErrPrivileges in a headless run, which has no layout to save, or SHUResult_ErrAllocation.
/// @note A tool that keeps a session for each of its documents, such as a project, saves it there and opens it with ECSSession_Open; the tool's
/// own last session is in its folder of OpenECS's folder (DESIGN 13.4).
/// @lua ecs.session.save
OPENECS_EXPORT SHUWUR SHUResult ECSSession_Save(const char *path);

/// @brief Opens a session in place of the current one: it asks about unsaved work, and once the current pass of the main loop ends, OpenECS saves the tool's last session, stops and starts again from the session. Main thread only.
/// @param path Path of the session file. A preset is refused; ECSSession_OpenPreset opens it.
/// @return SHUResult_Ok if OpenECS restarts into the session, SHUResult_ErrFile or SHUResult_ErrBadData if the file is not a session, SHUResult_Err if the user keeps the unsaved work, SHUResult_ErrPrivileges during a test and in a headless run, which cannot restart, or SHUResult_ErrAllocation.
/// @lua ecs.session.open
OPENECS_EXPORT SHUWUR SHUResult ECSSession_Open(const char *path);

/// @brief Opens a preset's tool in place of the current one, as ECSSession_Open opens a session. The tool starts from its last session if it has one. Main thread only.
/// @param nameOrPath A preset's name, looked up in the user's presets, then in the first-party presets; or a path, which has a '/' or ends with .lua.
/// @return SHUResult_Ok if OpenECS restarts into the tool, SHUResult_ErrFile or SHUResult_ErrBadData if the file is not a preset, SHUResult_Err if the user keeps the unsaved work, SHUResult_ErrPrivileges during a test and in a headless run, which cannot restart, or SHUResult_ErrAllocation.
/// @lua ecs.session.openPreset
OPENECS_EXPORT SHUWUR SHUResult ECSSession_OpenPreset(const char *nameOrPath);

/// @brief Lists the presets that OpenECS knows: those that a name finds, the user's presets, then the first-party presets, and those in other folders that were opened, until ECSSession_ForgetPreset. A name in both is listed once, from the user's presets. A file that cannot be read is reported and left out, and so is a preset with listed = false. Main thread only.
/// @param retList The value to set to a list sorted by name. Each entry is a table: name (the file's name without .lua, or the whole path of a preset that no name finds; ECSSession_OpenPreset takes both), path, appID, appName, and lastUsed, when its tool was opened last, in seconds since 1970, if it was.
/// @return SHUResult_Ok, or SHUResult_ErrAllocation.
/// @lua ecs.session.listPresets
OPENECS_EXPORT SHUWUR SHUResult ECSSession_ListPresets(ECSValue *retList);

/// @brief Forgets that a preset was opened: one that no name finds leaves the list of presets until it is opened again, and another loses its lastUsed. Its files, and what its tool keeps, stay. Main thread only.
/// @param nameOrPath The preset's name or path, as ECSSession_OpenPreset takes them.
/// @return SHUResult_Ok, SHUResult_ErrNotFound if it was not opened, SHUResult_ErrFile if the list of the opened ones cannot be written, or SHUResult_ErrAllocation.
/// @lua ecs.session.forgetPreset
OPENECS_EXPORT SHUWUR SHUResult ECSSession_ForgetPreset(const char *nameOrPath);

/// @brief Opens a URL with the system's program for it, such as a web page in the browser, or a folder's file:// URL in the file manager. A test opens nothing, and logs the URL. Main thread only.
/// @param url The URL.
/// @return SHUResult_Ok, or SHUResult_ErrInternal if the system cannot open it, which is logged.
/// @lua ecs.app.openURL
OPENECS_EXPORT SHUWUR SHUResult ECSApp_OpenURL(const char *url);

/// @brief Gives the tool's name, as its preset gives it to users, such as "Paint": for a plugin that serves any tool and says which it runs in. Main thread only.
/// @return The name. The core owns it until the tool ends.
/// @lua none: the field ecs.app.name
OPENECS_EXPORT const char *ECSApp_GetName(void);

/// @brief Gives the tool's id, its preset's, such as "com.example.paint": for a plugin that shows something through the system by itself, which tells the
/// tools apart by it, such as a notification. Main thread only.
/// @return The id. The core owns it until the tool ends.
/// @lua none: the field ecs.app.id
OPENECS_EXPORT const char *ECSApp_GetID(void);

/// @brief Gives the tool's version, its preset's, such as "1.2.0". Main thread only.
/// @return The version. The core owns it until the tool ends.
/// @lua none: the field ecs.app.version
OPENECS_EXPORT const char *ECSApp_GetVersion(void);

/// @brief Tells whether OpenECS runs fresh, started with --fresh (DESIGN 13.6): its folder is an empty temporary one, removed at quit, so nothing of the user's is read
/// and nothing the run keeps lasts. A plugin that keeps files of its own elsewhere, such as in a project, neither reads nor writes them in a fresh run.
/// Main thread only.
/// @return true in a fresh run.
/// @lua ecs.app.isFresh
OPENECS_EXPORT bool ECSApp_IsFresh(void);

/// @brief Tells whether OpenECS runs headless, started with --headless (DESIGN 13.6): there are no windows, panels and dialogs, while services, timers, events, workers and
/// background work run. A plugin leaves out what only a user at the tool needs. Main thread only.
/// @return true in a headless run.
/// @lua ecs.app.isHeadless
OPENECS_EXPORT bool ECSApp_IsHeadless(void);

/// @brief Tells whether a test runs the tool, with --test (DESIGN 17.5). A plugin that reaches the user's own things by itself leaves them alone then: a sound
/// plays on no real device, and a gamepad that lies on the desk presses nothing. Main thread only.
/// @return true in a test, and in a run that only writes the definitions (DESIGN 10.10), which loads every plugin.
/// @lua ecs.app.isTest
OPENECS_EXPORT bool ECSApp_IsTest(void);

/// @brief Tells whether one of the tool's windows has the keyboard's focus, so what the user does is meant for it: for a plugin that reads a device by itself,
/// such as a gamepad, which every running program hears. Main thread only.
/// @return true while a window of the tool has the focus; false in a headless run, which has none.
/// @lua ecs.app.isFocused
OPENECS_EXPORT bool ECSApp_IsFocused(void);

/// @brief Quits OpenECS, as the main window's close button does: the user is asked about unsaved work first and may cancel. It happens after the current callback returns. Main thread only.
/// @lua ecs.app.quit
OPENECS_EXPORT void ECSApp_Quit(void);

/// @brief Puts text on the clipboard. Main thread only.
/// @param text The text. The core copies it.
/// @return SHUResult_Ok, or SHUResult_ErrInternal if the system refuses it.
/// @lua ecs.clipboard.setText
OPENECS_EXPORT SHUWUR SHUResult ECSClipboard_SetText(const char *text);

/// @brief Gets the text on the clipboard. Main thread only.
/// @return The text; empty if there is none. Valid until the next call of a clipboard function.
/// @lua ecs.clipboard.getText
OPENECS_EXPORT const char *ECSClipboard_GetText(void);

/// @brief Puts typed data on the clipboard, such as an image as "image/png". Main thread only.
/// @param mimeType The data's type.
/// @param data The data. The core copies it.
/// @return SHUResult_Ok, SHUResult_ErrAllocation, or SHUResult_ErrInternal if the system refuses it.
/// @lua ecs.clipboard.setData
OPENECS_EXPORT SHUWUR SHUResult ECSClipboard_SetData(const char *mimeType, SHUSliceView data);

/// @brief Gets typed data from the clipboard. Main thread only.
/// @param mimeType The type wanted.
/// @param retData The data; empty if the clipboard has none of that type. Valid until the next call of a clipboard function.
/// @return SHUResult_Ok, or SHUResult_ErrNotFound if the clipboard has no data of that type.
/// @lua ecs.clipboard.getData
OPENECS_EXPORT SHUWUR SHUResult ECSClipboard_GetData(const char *mimeType, SHUSlice *retData);

/// @brief Shows a file dialog. It does not wait: the description's Done function gets the answer later. Main thread only.
/// @param plugin The plugin that asks.
/// @param desc Description of the dialog. The core copies it.
/// @return SHUResult_Ok, SHUResult_ErrPrivileges in a headless run, which shows no dialogs, SHUResult_ErrInternal while the plugin's code stops, or SHUResult_ErrAllocation.
/// @lua ecs.dialog.show
OPENECS_EXPORT SHUWUR SHUResult ECSDialog_Show(ECSPlugin plugin, const ECSDialogDesc *desc);

/// @brief Shows a message dialog, which the core draws over an OS window, and waits for the user to press a button. No plugin code runs while it waits. Main thread only.
/// @param title Title of the dialog.
/// @param message The message.
/// @param buttons Texts of the buttons, from left to right. Return presses the first unless the user chooses another, and Escape or closing the window presses the last.
/// @param buttonCount Number of buttons, at least 1.
/// @param retButton Position of the button the user pressed, starting at 0.
/// @return SHUResult_Ok, SHUResult_ErrPrivileges in a headless run, which shows no dialogs, or SHUResult_ErrInternal if it cannot be shown, such as while another dialog waits.
/// @lua ecs.dialog.showMessage
OPENECS_EXPORT SHUWUR SHUResult ECSDialog_ShowMessage(const char *title, const char *message, const char *const *buttons, usz buttonCount, usz *retButton);

/// @brief Lets the user pick a colour from anywhere on the screen, also from another program's window, with the next click. Where the desktop allows no program to do that, the user picks from the
/// tool's own windows. It does not wait: Done gets the answer later. Main thread only.
/// @param plugin The plugin that asks.
/// @param Done Gets the colour. It runs once for each call.
/// @param data Passed to Done.
/// @return SHUResult_Ok, SHUResult_ErrPrivileges in a headless run, which shows no windows, SHUResult_ErrInternal while the plugin's code stops, or SHUResult_ErrAllocation.
/// @lua ecs.dialog.pickColor
OPENECS_EXPORT SHUWUR SHUResult ECSDialog_PickColor(ECSPlugin plugin, ECSDialogColorFunction Done, void *data);

/// @brief Declares a named event that a plugin emits. Main thread only.
/// @param plugin The plugin that emits the event.
/// @param name The event's local name, such as "selectionChanged"; the core adds the plugin's name and a dot, so others subscribe to "canvas.selectionChanged".
/// @param description One line about the event.
/// @return SHUResult_Ok, SHUResult_ErrAssertion, a misuse, if the name is taken or starts with the plugin's name, or SHUResult_ErrAllocation.
/// @lua ecs.event.declare
OPENECS_EXPORT SHUWUR SHUResult ECSEvent_Declare(ECSPlugin plugin, const char *name, const char *description);

/// @brief Emits a named event that the plugin declared. Subscribers get it after the current callback returns. Main thread only.
/// @param plugin The plugin that declared the event.
/// @param name The event's full name, such as "canvas.selectionChanged".
/// @param value What the event carries, or nullptr. The core copies it.
/// @return SHUResult_Ok, SHUResult_ErrNotFound if the plugin declared no such event, or SHUResult_ErrAllocation.
/// @lua ecs.event.emit
OPENECS_EXPORT SHUWUR SHUResult ECSEvent_Emit(ECSPlugin plugin, const char *name, const ECSValue *value);

/// @brief Subscribes to a named event. The event must be declared by the core, by the plugin itself, or by a plugin its manifest depends on. Main thread only.
/// @param plugin The plugin that subscribes.
/// @param retSubscription The new subscription.
/// @param name Name of the event.
/// @param function Function called with each emission.
/// @param data Passed to the function.
/// @return SHUResult_Ok, SHUResult_ErrNotFound if no such event is declared, SHUResult_ErrAssertion, a misuse, if the plugin does not depend on the event's plugin, or SHUResult_ErrAllocation.
/// @lua ecs.event.subscribe
OPENECS_EXPORT SHUWUR SHUResult ECSEvent_Subscribe(ECSPlugin plugin, ECSSubscription *retSubscription, const char *name, ECSEventFunction function, void *data);

/// @brief Ends a subscription and sets the handle to nullptr. Main thread only.
/// @param subscription The subscription, or a handle to nullptr.
/// @lua subscription:unsubscribe
OPENECS_EXPORT void ECSEvent_Unsubscribe(ECSSubscription *subscription);

/// @brief Starts a timer that calls a function on the main thread, once or repeatedly. A panel's timer is stopped in the panel type's Destroy, as its subscriptions end there. Main thread only.
/// @param plugin The plugin that owns the timer.
/// @param retTimer The new timer. A one-shot timer ends when its function runs; stopping it after that does nothing.
/// @param seconds Time until the first call, and between repeated calls. Must be positive for a repeating timer; 0 for a one-shot timer means the next pass of the main loop.
/// @param repeat true to call the function until the timer is stopped.
/// @param function Function to call.
/// @param data Passed to the function.
/// @return SHUResult_Ok, or SHUResult_ErrAllocation.
/// @lua ecs.timer.start
OPENECS_EXPORT SHUWUR SHUResult ECSTimer_Start(ECSPlugin plugin, ECSTimer *retTimer, f64 seconds, bool repeat, ECSTimerFunction function, void *data);

/// @brief Stops a timer and sets the handle to nullptr. A timer may stop itself from its own function. A timer that ended or stopped already does nothing. Main thread only.
/// @param timer Timer to stop, or a handle to nullptr.
/// @lua timer:stop
OPENECS_EXPORT void ECSTimer_Stop(ECSTimer *timer);

/// @brief Marks whether a panel has unsaved work. Before such a panel closes, the core asks the user to save it, discard it or cancel. Main thread only.
/// @param panel Panel to mark.
/// @param unsaved true if the panel has unsaved work.
/// @lua panel.unsaved
OPENECS_EXPORT void ECSPanel_SetUnsaved(ECSPanel panel, bool unsaved);

/// @brief Sets the shape of the pointer that a panel shows while the pointer is over it, or while it holds a press, such as ECSCursor_ResizeX over a
/// number that a drag changes. Elsewhere, and over the core's own parts, the core chooses. It stays until the panel sets another. Main thread only.
/// @param panel The panel.
/// @param cursor The shape, from ECSCursor_Default to ECSCursor_None.
/// @lua panel.cursor
OPENECS_EXPORT void ECSPanel_SetCursor(ECSPanel panel, ECSCursor cursor);

/// @brief Gets the shape of the pointer that a panel shows (ECSPanel_SetCursor). Main thread only.
/// @param panel The panel.
/// @return The shape.
/// @lua panel.cursor
OPENECS_EXPORT ECSCursor ECSPanel_GetCursor(ECSPanel panel);

/// @brief Locks the pointer to a panel that has the focus, such as a 3D view that turns while a button is held: the pointer hides and stays where it is, and the panel alone gets its
/// events, whose moveX and moveY give how far the mouse moved, past the screen's edges too. The lock ends with ECSPanel_UnlockPointer, and when the user presses the core prefix, the panel
/// loses the focus or fails, its OS window loses the keyboard, a menu or a message dialog opens, or a drag starts. The pointer then shows where it was, and the panel gets PointerUnlocked,
/// whatever ended the lock. Nothing happens if the pointer is locked to the panel already. Main thread only.
/// @param panel The panel.
/// @return SHUResult_Ok, SHUResult_Err if the panel does not have the focus, the pointer is outside its OS window, or a menu, a drag, another panel's press or the core prefix has it, or
/// SHUResult_ErrInternal if the system cannot lock the pointer.
/// @lua panel:lockPointer
OPENECS_EXPORT SHUWUR SHUResult ECSPanel_LockPointer(ECSPanel panel);

/// @brief Ends the lock of the pointer to a panel (ECSPanel_LockPointer). Nothing happens if it is not locked to the panel. Main thread only.
/// @param panel The panel.
/// @lua panel:unlockPointer
OPENECS_EXPORT void ECSPanel_UnlockPointer(ECSPanel panel);

/// @brief Gets whether a panel is marked as having unsaved work. Main thread only.
/// @param panel The panel.
/// @return true if it has unsaved work.
/// @lua panel.unsaved
OPENECS_EXPORT bool ECSPanel_GetUnsaved(ECSPanel panel);

/// @brief Asks the core to draw the panel again. Main thread only.
/// @param panel Panel to draw.
/// @lua panel:redraw
OPENECS_EXPORT void ECSPanel_Redraw(ECSPanel panel);

/// @brief A function that runs once the Draw that gave a surface returns. Passed to ECSSurface_OnDrawn.
/// @param surface The surface, still valid during the call.
/// @param data What ECSSurface_OnDrawn was given.
typedef void (*ECSSurfaceDrawnFunction)(ECSSurface *surface, void *data);

/// @brief Runs a function once the Draw that gave a surface returns, before the core shows what was drawn. A service that draws into surfaces
/// finishes its work with it so, such as gpu sending what it drew to the GPU, and the plugin that draws needs no call of its own. Main thread only.
/// @param surface Surface from a Draw function, which is still running.
/// @param Drawn The function. Functions given for one surface run in the order they were given.
/// @param data Given to the function.
/// @return SHUResult_Ok, or SHUResult_ErrAllocation.
/// @lua none: a Lua plugin's draw finishes its own work before it returns
OPENECS_EXPORT SHUWUR SHUResult ECSSurface_OnDrawn(ECSSurface *surface, ECSSurfaceDrawnFunction Drawn, void *data);

/// @brief Tells the core which rectangle of a panel's pixels the Draw changed, so it shows only that: the core takes the rectangle around every one given.
/// A Draw that tells none changed the whole surface. A Draw that tells an empty rectangle changed nothing. Main thread only.
/// @param surface Surface from a Draw function.
/// @param x Left edge, in pixels. The rectangle is clipped to the surface.
/// @param y Top edge, in pixels.
/// @param width Width, in pixels.
/// @param height Height, in pixels.
/// @lua surface:changed
OPENECS_EXPORT void ECSSurface_Changed(ECSSurface *surface, i32 x, i32 y, i32 width, i32 height);

/// @brief Fills a rectangle of a pixels surface with one colour, such as to clear it. Main thread only.
/// @param surface Surface to fill, from a Draw function.
/// @param x Left edge, in pixels. The rectangle is clipped to the surface.
/// @param y Top edge, in pixels.
/// @param width Width, in pixels.
/// @param height Height, in pixels.
/// @param color The colour; it replaces the pixels.
/// @lua surface:fill
OPENECS_EXPORT void ECSSurface_Fill(ECSSurface *surface, i32 x, i32 y, i32 width, i32 height, ECSColor color);

/// @brief Tells whether plugins can draw with the GPU: a panel type then may have a GPU surface, and the other functions of the GPU make and draw things. Main thread only.
/// @return true if OpenECS has a GPU device. It is made when something first needs it, which takes a moment and which a headless run (DESIGN 13.6) may never do, so a plugin asks when it first draws or makes something, not in its Init.
/// @lua none: the gpu standard plugin draws with the GPU from Lua
OPENECS_EXPORT bool ECSGpu_IsAvailable(void);

/// @brief Gets the kinds of shader code that the GPU's driver takes. Main thread only.
/// @return Values of ECSGpuShaderCode, each a bit; 0 without a GPU device.
/// @lua none: the gpu standard plugin draws with the GPU from Lua
OPENECS_EXPORT u32 ECSGpu_GetShaderCodes(void);

/// @brief Makes a buffer on the GPU. What a plugin makes on the GPU is freed after its Destroy, if the plugin did not. Main thread only.
/// @param plugin The plugin that owns the buffer.
/// @param retBuffer The new buffer.
/// @param usage What the buffer holds.
/// @param bytes The vertices or the indices, at least one byte, which are copied.
/// @param retError Why it fails, for a service's out string error, as ECS_Fail writes it; or nullptr, and the log says why.
/// @return SHUResult_Ok, SHUResult_ErrAssertion, a misuse, if there are no bytes, or a part of an index, SHUResult_ErrNotFound without a GPU device, SHUResult_Err if the GPU refuses, or SHUResult_ErrAllocation.
/// @lua none: the gpu standard plugin draws with the GPU from Lua
OPENECS_EXPORT SHUWUR SHUResult ECSGpu_CreateBuffer(ECSPlugin plugin, ECSGpuBuffer *retBuffer, ECSGpuBufferUsage usage, SHUSliceView bytes, const char **retError);

/// @brief Gives a buffer new bytes, for the draws that follow; the draws before it keep the old ones. Main thread only.
/// @param buffer The buffer.
/// @param bytes The new bytes, at least one, which are copied; there may be more or fewer than before.
/// @param retError Why it fails, for a service's out string error, as ECS_Fail writes it; or nullptr, and the log says why.
/// @return As ECSGpu_CreateBuffer; the buffer keeps its bytes when it fails.
/// @lua none: the gpu standard plugin draws with the GPU from Lua
OPENECS_EXPORT SHUWUR SHUResult ECSGpu_UpdateBuffer(ECSGpuBuffer buffer, SHUSliceView bytes, const char **retError);

/// @brief Frees a buffer; what was drawn with it stays. Main thread only.
/// @param buffer The buffer, set to nullptr, which it may be already.
/// @lua none: the gpu standard plugin draws with the GPU from Lua
OPENECS_EXPORT void ECSGpu_DestroyBuffer(ECSGpuBuffer *buffer);

/// @brief Makes a texture on the GPU. Main thread only.
/// @param plugin The plugin that owns the texture.
/// @param retTexture The new texture.
/// @param width The width in pixels, at least 1.
/// @param height The height in pixels, at least 1.
/// @param pixels The pixels, row after row, ARGB in native byte order as a surface's are, 4 bytes each, which are copied. The shader gets them as they are, so they are premultiplied by their alpha or not as its pipeline's blend wants.
/// @param retError Why it fails, for a service's out string error, as ECS_Fail writes it; or nullptr, and the log says why.
/// @return SHUResult_Ok, SHUResult_ErrAssertion, a misuse, if the pixels do not fit the size, SHUResult_ErrNotFound without a GPU device, SHUResult_Err if the GPU refuses, such as a size that it does not have, or SHUResult_ErrAllocation.
/// @lua none: the gpu standard plugin draws with the GPU from Lua
OPENECS_EXPORT SHUWUR SHUResult ECSGpu_CreateTexture(ECSPlugin plugin, ECSGpuTexture *retTexture, i32 width, i32 height, SHUSliceView pixels, const char **retError);

/// @brief Gives a rectangle of a texture new pixels, for the draws that follow; the draws before it keep the old ones. Main thread only.
/// @param texture The texture.
/// @param x Left edge, in pixels. The rectangle is inside the texture.
/// @param y Top edge, in pixels.
/// @param width Width, in pixels, at least 1.
/// @param height Height, in pixels, at least 1.
/// @param pixels The rectangle's pixels, as ECSGpu_CreateTexture takes them.
/// @param retError Why it fails, for a service's out string error, as ECS_Fail writes it; or nullptr, and the log says why.
/// @return As ECSGpu_CreateTexture; the texture keeps its pixels when it fails.
/// @lua none: the gpu standard plugin draws with the GPU from Lua
OPENECS_EXPORT SHUWUR SHUResult ECSGpu_UpdateTexture(ECSGpuTexture texture, i32 x, i32 y, i32 width, i32 height, SHUSliceView pixels, const char **retError);

/// @brief Frees a texture; what was drawn with it stays. Main thread only.
/// @param texture The texture, set to nullptr, which it may be already.
/// @lua none: the gpu standard plugin draws with the GPU from Lua
OPENECS_EXPORT void ECSGpu_DestroyTexture(ECSGpuTexture *texture);

/// @brief Makes a shader from compiled code. Main thread only.
/// @param plugin The plugin that owns the shader.
/// @param retShader The new shader.
/// @param desc Description of the shader.
/// @param retError Why it fails, for a service's out string error, as ECS_Fail writes it; or nullptr, and the log says why.
/// @return SHUResult_Ok, SHUResult_ErrAssertion, a misuse, if there is no code, or of a kind that the GPU's driver does not take, or it reads more than a draw gives, SHUResult_ErrNotFound without a GPU device, SHUResult_Err if the driver refuses the code, or SHUResult_ErrAllocation.
/// @lua none: the gpu standard plugin draws with the GPU from Lua
OPENECS_EXPORT SHUWUR SHUResult ECSGpu_CreateShader(ECSPlugin plugin, ECSGpuShader *retShader, const ECSGpuShaderDesc *desc, const char **retError);

/// @brief Frees a shader; the pipelines made with it stay. Main thread only.
/// @param shader The shader, set to nullptr, which it may be already.
/// @lua none: the gpu standard plugin draws with the GPU from Lua
OPENECS_EXPORT void ECSGpu_DestroyShader(ECSGpuShader *shader);

/// @brief Makes a pipeline. Main thread only.
/// @param plugin The plugin that owns the pipeline.
/// @param retPipeline The new pipeline.
/// @param desc Description of the pipeline.
/// @param retError Why it fails, for a service's out string error, as ECS_Fail writes it; or nullptr, and the log says why.
/// @return SHUResult_Ok, SHUResult_ErrAssertion, a misuse, if a shader is missing or of the other stage, or the attributes are none or more than 16, SHUResult_ErrNotFound without a GPU device, SHUResult_Err if the GPU refuses, or SHUResult_ErrAllocation.
/// @lua none: the gpu standard plugin draws with the GPU from Lua
OPENECS_EXPORT SHUWUR SHUResult ECSGpu_CreatePipeline(ECSPlugin plugin, ECSGpuPipeline *retPipeline, const ECSGpuPipelineDesc *desc, const char **retError);

/// @brief Frees a pipeline; what was drawn with it stays. Main thread only.
/// @param pipeline The pipeline, set to nullptr, which it may be already.
/// @lua none: the gpu standard plugin draws with the GPU from Lua
OPENECS_EXPORT void ECSGpu_DestroyPipeline(ECSGpuPipeline *pipeline);

/// @brief Fills a GPU surface with one colour, over everything that this Draw drew before. Without it, the surface is empty when a Draw starts: every pixel is 0. Main thread only.
/// @param surface A GPU surface from a Draw function, which is still running.
/// @param color The colour, alpha included, that every pixel takes.
/// @lua none: the gpu standard plugin draws with the GPU from Lua
OPENECS_EXPORT void ECSGpu_Clear(ECSSurface *surface, ECSColor color);

/// @brief Draws into a GPU surface, over what was drawn before. The core sends a surface's draws to the GPU together, once its Draw returns. Main thread only.
/// @param surface A GPU surface from a Draw function, which is still running, or from a function that ECSSurface_OnDrawn was given for it.
/// @param draw What is drawn, and how. A count above what the buffers hold draws all. An index above the vertices reads whatever is there.
/// @return SHUResult_Ok, SHUResult_ErrAssertion, a misuse, if the pipeline, the vertices, or the texture that its fragment shader samples are missing, or a buffer is of the other usage, or SHUResult_ErrAllocation.
/// @lua none: the gpu standard plugin draws with the GPU from Lua
OPENECS_EXPORT SHUWUR SHUResult ECSGpu_Draw(ECSSurface *surface, const ECSGpuDraw *draw);

/// @brief Reads a colour as Lua and settings write it: "#RRGGBB", "#RRGGBBAA" with opacity, or the name of a colour of the theme, such as "text" for ecs.colorText. Main thread only.
/// @param text The text.
/// @param retColor Gets the colour.
/// @return true if the text is a colour.
/// @lua none: Lua gives colours as these texts, and services with color parameters read them
OPENECS_EXPORT bool ECSColor_Parse(const char *text, ECSColor *retColor);

/// @brief Gets the panel's title, shown in its tab. Main thread only.
/// @param panel Panel to read.
/// @return The title. Valid until the title changes.
/// @lua panel.title
OPENECS_EXPORT const char *ECSPanel_GetTitle(ECSPanel panel);

/// @brief Sets the panel's title, shown in its tab. The core copies the text. Main thread only.
/// @param panel Panel to change.
/// @param title New title.
/// @lua panel.title
OPENECS_EXPORT void ECSPanel_SetTitle(ECSPanel panel, const char *title);

/// @brief Sets a badge after the panel's title, in its tab and its grip, such as how many messages came while the panel was not shown: a short text, framed in its colour. A
/// lone panel's grip shows all the time while the panel has a badge, so the badge is seen. Main thread only.
/// @param panel Panel to change.
/// @param text The badge, such as "3", or nullptr or "" for none. The core copies it.
/// @param color Its colour, or 0 for the theme's text colour. The core keeps the colour, so a badge in a colour of the theme is set again when the theme changes.
/// @lua panel:setBadge(text, color), with a colour text such as "error", or nil for the text colour
OPENECS_EXPORT void ECSPanel_SetBadge(ECSPanel panel, const char *text, ECSColor color);

/// @brief Gets the badge after the panel's title. Main thread only.
/// @param panel Panel to read.
/// @param retColor Gets its colour, 0 for the theme's text colour, or nullptr.
/// @return The badge, or nullptr for none. Valid until the badge changes.
/// @lua panel.badge, and panel.badgeColor, "#RRGGBBAA" or nil for the text colour
OPENECS_EXPORT const char *ECSPanel_GetBadge(ECSPanel panel, ECSColor *retColor);

/// @brief Gets a panel's id, which is unique and stable within a session. Main thread only.
/// @param panel The panel.
/// @return The id.
/// @lua panel.id
OPENECS_EXPORT u32 ECSPanel_GetID(ECSPanel panel);

/// @brief Gets the name of a panel's type, such as "canvas.view". Main thread only.
/// @param panel The panel.
/// @return The name. Valid while the panel exists.
/// @lua panel.type
OPENECS_EXPORT const char *ECSPanel_GetType(ECSPanel panel);

/// @brief Gets the workspace that a panel is in, so a menu entry that shows a panel can tell one in the current workspace from one in another. Main thread only.
/// @param panel The panel.
/// @return The workspace's number, starting at 1, as ECSWorkspace_GetCurrent gives it.
/// @lua panel.workspace
OPENECS_EXPORT usz ECSPanel_GetWorkspace(ECSPanel panel);

/// @brief Gets where a panel is in its OS window, and the window's size, in the panel's surface pixels, so a popup can be anchored anywhere in the window. Main thread only.
/// @param panel The panel.
/// @param retPlace Gets the place; zeros while the panel is not shown.
/// @lua panel.place
OPENECS_EXPORT void ECSPanel_GetPlace(ECSPanel panel, ECSPanelPlace *retPlace);

/// @brief Finds where the title bar of a panel's OS window shows the button that runs a function, a registered item of "ecs.titleBar", as its last frame drew it,
/// from the panel's corner, in its surface pixels, so a popup can open below the button (DESIGN 6.11). Main thread only.
/// @param panel The panel.
/// @param function Name of the function, such as "paint.palette".
/// @param retX Gets the button's left edge, from the panel's; negative when the button is to the panel's left.
/// @param retY Gets the button's top, from the panel's; negative above the panel.
/// @param retWidth Gets the button's width.
/// @param retHeight Gets the button's height.
/// @return false while the panel is not shown, or its title bar does not show the button: it has no title bar, is too narrow, or has no such button.
/// @lua panel:findTitleButton
OPENECS_EXPORT bool ECSPanel_FindTitleButton(ECSPanel panel, const char *function, f32 *retX, f32 *retY, f32 *retWidth, f32 *retHeight);

/// @brief Says whether a panel accepts typed text, and where its text cursor is. While the panel has focus and accepts text, it gets Text events, and the system's input method shows its window beside the cursor. A key that runs a binding types no text. Main thread only.
/// @param panel The panel.
/// @param accept true to accept text.
/// @param x Horizontal position of the text cursor's rectangle, in surface pixels.
/// @param y Vertical position of the rectangle, in surface pixels.
/// @param width Width of the rectangle, in surface pixels.
/// @param height Height of the rectangle, in surface pixels.
/// @lua panel:setTextInput
OPENECS_EXPORT void ECSPanel_SetTextInput(ECSPanel panel, bool accept, f32 x, f32 y, f32 width, f32 height);

/// @brief Asks for the next key press, so a control that waits for a key, such as a row of a list of keys, gets one that runs something too (DESIGN 7.4): while the panel has the focus, the press goes
/// to it alone, as a KeyDown event, before the core prefix and the bindings, and types no text. It is the panel's next KeyDown, as a modifier alone, a key that is held since before and one with AltGr,
/// which no key combination has, go nowhere meanwhile. The mouse's back and forward buttons count too: the event names them "MouseBack" and "MouseForward", as keys tables do. A menu that is open keeps
/// the keys. The panel waits no more once it got the press or lost the focus. Main thread only.
/// @param panel The panel.
/// @param take true to ask for the next key press, or false to wait for it no more.
/// @lua panel:takeNextKey
OPENECS_EXPORT void ECSPanel_TakeNextKey(ECSPanel panel, bool take);

/// @brief A rectangle of a panel, from its corner, in its surface pixels, such as one of its controls (ECSPanel_SetControls).
typedef struct ECSRect
{
    f32 x;
    f32 y;
    f32 width;
    f32 height;
} ECSRect;

/// @brief Says where a panel's controls are, such as its buttons and fields, so the core's grip does not cover them: near the panel's top edge, the
/// grip shows only while the pointer is over none of them, and under the pointer, so a press on a control works the control, and a press beside
/// them drags the panel. A panel that sets none shows its grip centred on its top edge, as before. Main thread only.
/// @param panel The panel.
/// @param rects The controls' rectangles, from the panel's corner, in its surface pixels. The core copies them. A new call replaces the list;
/// nullptr with a count of 0 sets none.
/// @param count Number of rectangles.
/// @lua panel:setControls
OPENECS_EXPORT void ECSPanel_SetControls(ECSPanel panel, const ECSRect *rects, usz count);

/// @brief Sets the types of data that a panel accepts when data is dropped on it, such as "color" or "file-list". Data from other applications is "file-list", a list of paths, or "text". Main thread only.
/// @param panel The panel.
/// @param types The types. The core copies them. A new call replaces the list; nullptr with a count of 0 accepts nothing.
/// @param count Number of types.
/// @return SHUResult_Ok, or SHUResult_ErrAllocation.
/// @lua panel:acceptDrops
OPENECS_EXPORT SHUWUR SHUResult ECSPanel_AcceptDrops(ECSPanel panel, const char *const *types, usz count);

/// @brief Starts dragging data from a panel, while a pointer button that was pressed on the panel is held, usually from its PointerDown or PointerMove event. The panel then gets no pointer moves until the release, and still gets its PointerUp; another panel under the pointer gets them. A locked pointer is unlocked first (ECSPanel_LockPointer). The core marks the panels that accept the type, and the one under the pointer gets DragOver at each move, the panel itself too, and DragLeave when the data leaves it; on release of the button that was held as the drag started, it gets DragLeave, then a Drop event. Another button does nothing meanwhile. Escape cancels, and sends DragLeave. Main thread only.
/// @param panel The panel the drag starts from.
/// @param type The type of the data, such as "color".
/// @param value The data, or nullptr. The core copies it.
/// @return SHUResult_Ok, SHUResult_Err if no pointer button that was pressed on the panel is held, or SHUResult_ErrAllocation.
/// @lua panel:startDrag
OPENECS_EXPORT SHUWUR SHUResult ECSPanel_StartDrag(ECSPanel panel, const char *type, const ECSValue *value);

/// @brief Starts dragging data from a popup, as ECSPanel_StartDrag does from a panel, while a pointer button that was pressed on the popup is held,
/// usually from its PointerDown or PointerMove event. The popup gets no pointer moves until the release, and still gets its PointerUp; the data lands
/// on a panel, not on a popup. Escape cancels the drag, and leaves the popup open. Main thread only.
/// @param popup The popup the drag starts from.
/// @param type The type of the data, such as "color".
/// @param value The data, or nullptr. The core copies it.
/// @return SHUResult_Ok, SHUResult_Err if no pointer button that was pressed on the popup is held, or SHUResult_ErrAllocation.
/// @lua popup:startDrag
OPENECS_EXPORT SHUWUR SHUResult ECSPopup_StartDrag(ECSPopup popup, const char *type, const ECSValue *value);

/// @brief Opens a popup next to a rectangle of a shown panel: below it, or above it if there is no room below. It closes when code closes it, on a press outside every popup while a menu is open, on Escape if it is a menu, and when its panel closes, fails or is hidden. Main thread only.
/// @param panel The panel the popup belongs to.
/// @param retPopup The new popup.
/// @param desc Description of the popup. The core copies it.
/// @return SHUResult_Ok, SHUResult_ErrAssertion, a misuse, if the description has no Draw function or no size, SHUResult_ErrNotFound if the panel is not shown, or SHUResult_ErrAllocation.
/// @lua panel:openPopup
OPENECS_EXPORT SHUWUR SHUResult ECSPopup_Open(ECSPanel panel, ECSPopup *retPopup, const ECSPopupDesc *desc);

/// @brief Opens a popup from another popup, such as a submenu from its menu: beside the other popup, to its right, or to its left if there is no
/// room on the right, with its top at the anchor's. It belongs to the other popup's panel, and closes with the other popup, before it. Main thread only.
/// @param parent The popup it opens from.
/// @param retPopup The new popup.
/// @param desc Description of the popup; its anchor's top is in the parent's surface pixels, and its left edge and height are not used. The core copies it.
/// @return SHUResult_Ok, SHUResult_ErrAssertion, a misuse, if the description has no Draw function or no size, SHUResult_ErrNotFound if the parent has closed or its panel is not shown, or SHUResult_ErrAllocation.
/// @lua popup:openPopup
OPENECS_EXPORT SHUWUR SHUResult ECSPopup_OpenFrom(ECSPopup parent, ECSPopup *retPopup, const ECSPopupDesc *desc);

/// @brief Closes a popup and sets the handle to nullptr, and the popups opened from it before it. Its Closed function runs after the current callback returns. Main thread only.
/// @param popup The popup, or a handle to nullptr. A popup that has already closed is ignored.
/// @lua popup:close
OPENECS_EXPORT void ECSPopup_Close(ECSPopup *popup);

/// @brief Asks for a popup to be drawn again. Main thread only.
/// @param popup The popup.
/// @lua popup:redraw
OPENECS_EXPORT void ECSPopup_Redraw(ECSPopup popup);

/// @brief Changes a popup's size. It is drawn again. Main thread only.
/// @param popup The popup.
/// @param width Width in layout units, more than 0.
/// @param height Height in layout units, more than 0.
/// @lua popup:setSize
OPENECS_EXPORT void ECSPopup_SetSize(ECSPopup popup, f32 width, f32 height);

/// @brief Says whether a menu popup accepts typed text, and where its text cursor is, as ECSPanel_SetTextInput does for a panel. While it is the
/// newest menu and accepts text, it gets Text events, the keys that type text type it, and the system's input method shows its window beside
/// the cursor. A tooltip accepts none. Main thread only.
/// @param popup The popup.
/// @param accept true to accept text.
/// @param x Horizontal position of the text cursor's rectangle, in the popup's surface pixels.
/// @param y Vertical position of the rectangle, in the popup's surface pixels.
/// @param width Width of the rectangle, in surface pixels.
/// @param height Height of the rectangle, in surface pixels.
/// @lua popup:setTextInput
OPENECS_EXPORT void ECSPopup_SetTextInput(ECSPopup popup, bool accept, f32 x, f32 y, f32 width, f32 height);

/// @brief Says which entries a menu popup shows, in order, and which is chosen, so a test can read them. Call it again when they change. Main thread only.
/// @param popup The popup.
/// @param items The entries, or nullptr if count is 0. The core copies them.
/// @param count Number of entries.
/// @return SHUResult_Ok, or SHUResult_ErrAllocation.
/// @lua popup:setItems
OPENECS_EXPORT SHUWUR SHUResult ECSPopup_SetItems(ECSPopup popup, const ECSPopupItem *items, usz count);

/// @brief Opens a menu of entries at the pointer, over a shown panel, as its right click would, or near the panel's top left corner when the pointer
/// is not over it. The core draws it as it draws its own menus, and closes any other menu of the core. Long menus scroll, and typing searches the
/// menu and its submenus (DESIGN 6.8). Choosing an entry closes the menu, then runs its function on the panel, or its Click as the panel's plugin.
/// The menu closes when its panel closes, fails or is hidden. Main thread only.
/// @param panel The panel the menu is for.
/// @param entries The entries, in order. The core copies them, apart from each one's data.
/// @param count Number of entries.
/// @return SHUResult_Ok, SHUResult_ErrAssertion, a misuse, if an entry has no label and no function, SHUResult_ErrNotFound if the panel is not shown,
/// or SHUResult_ErrAllocation.
/// @lua panel:openMenu
OPENECS_EXPORT SHUWUR SHUResult ECSPanel_OpenMenu(ECSPanel panel, const ECSMenuEntry *entries, usz count);

/// @brief Opens a menu of entries as ECSPanel_OpenMenu does, with its top left corner at a place of the panel, such as below a control that
/// opened it. Main thread only.
/// @param panel The panel the menu is for.
/// @param entries The entries, in order. The core copies them, apart from each one's data.
/// @param count Number of entries.
/// @param x The place's left, in the panel's surface pixels; it may lie anywhere in the panel's OS window.
/// @param y The place's top.
/// @return As ECSPanel_OpenMenu.
/// @lua panel:openMenuAt
OPENECS_EXPORT SHUWUR SHUResult ECSPanel_OpenMenuAt(ECSPanel panel, const ECSMenuEntry *entries, usz count, f32 x, f32 y);

/// @brief Shows the tool's tooltip below an anchor of a shown panel, as a popup's (4.6), or above it if there is no room below, in place of any other tooltip. The
/// core draws it, as it draws its own: a text, wrapped, and the keys that do the same, dimmed below it. It takes no pointer events. It stays until
/// it is hidden, another shows, or its panel closes, fails or is hidden; the plugin decides when it is due and when it goes. Both may name functions
/// in braces, such as "{canvas.clear}", for the keys that run them now, as in ECSKey_GetText. Main thread only.
/// @param panel The panel.
/// @param x The anchor's left edge, in the panel's surface pixels; it may lie anywhere in the panel's OS window.
/// @param y Its top.
/// @param height Its height.
/// @param text The text, or nullptr. The core copies it.
/// @param keys The keys that do the same, such as "Ctrl+S", or nullptr. The core copies it.
/// @return SHUResult_Ok, SHUResult_ErrAssertion, a misuse, if both texts are nullptr, SHUResult_ErrNotFound if the panel is not shown, or no key runs what the keys name and there is no text, or
/// SHUResult_ErrAllocation.
/// @lua panel:showTooltip
OPENECS_EXPORT SHUWUR SHUResult ECSPanel_ShowTooltip(ECSPanel panel, f32 x, f32 y, f32 height, const char *text, const char *keys);

/// @brief Shows the tool's tooltip below an anchor of a popup, as ECSPanel_ShowTooltip does for a panel. Main thread only.
/// @param popup The popup.
/// @param x The anchor's left edge, in the popup's surface pixels.
/// @param y Its top.
/// @param height Its height.
/// @param text The text, or nullptr. The core copies it.
/// @param keys The keys that do the same, or nullptr. The core copies it.
/// @return SHUResult_Ok, SHUResult_ErrAssertion, a misuse, if both texts are nullptr or the popup is a tooltip, SHUResult_ErrNotFound if the popup has
/// closed or is not shown yet, or no key runs what the keys name and there is no text, or SHUResult_ErrAllocation.
/// @lua popup:showTooltip
OPENECS_EXPORT SHUWUR SHUResult ECSPopup_ShowTooltip(ECSPopup popup, f32 x, f32 y, f32 height, const char *text, const char *keys);

/// @brief Hides the tool's tooltip, if a panel or one of its popups showed it. Main thread only.
/// @param panel The panel.
/// @lua panel:hideTooltip
OPENECS_EXPORT void ECSPanel_HideTooltip(ECSPanel panel);

/// @brief Hides the tool's tooltip, if a popup showed it. It also goes when the popup closes. Main thread only.
/// @param popup The popup.
/// @lua popup:hideTooltip
OPENECS_EXPORT void ECSPopup_HideTooltip(ECSPopup popup);

/// @brief Gets the type of dragged or dropped data. Main thread only.
/// @param data The data of a DragOver or Drop event.
/// @return The type, such as "color". Valid during the event.
/// @lua none: a Lua panel's dragOver and drop events have the field dataType.
OPENECS_EXPORT const char *ECSDropData_GetType(ECSDropData data);

/// @brief Gets dragged or dropped data. Main thread only.
/// @param data The data of a DragOver or Drop event.
/// @return The value; a nil value if the drag gave none. Valid during the event.
/// @lua none: a Lua panel's dragOver and drop events have the field value.
OPENECS_EXPORT const ECSValue *ECSDropData_GetValue(ECSDropData data);

#pragma endregion Core Functions
