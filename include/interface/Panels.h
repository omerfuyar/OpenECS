#pragma once

// Panels: panel types, panels, and the pixels each panel draws.

#include "OpenECS.h"

#include "SDL3/SDL_gpu.h"
#include "SDL3/SDL_render.h"

#pragma region Declarations

/// @brief A registered panel type.
typedef struct ECSIPanelType
{
    ECSPanelTypeDesc desc; // its name, the full name, and its title are the type's own copies
    ECSPlugin plugin;
    void *typeData;  // what the Bindings module keeps for a Lua panel type, or nullptr
    char **redrawOn; // stb_ds array of the type's own copies of desc.redrawOn, which desc no longer points to
    u32 heard;       // grows with each emission of an event of redrawOn, so every panel of the type draws again
} ECSIPanelType;

/// @brief A panel: one instance of a panel type, placed in the layout.
struct ECSIPanel
{
    u32 id;
    ECSIPanelType *type; // nullptr for a placeholder whose type is missing
    char *typeName;
    char *title;
    char *badge;         // a short mark after the title, such as a count, or nullptr
    ECSColor badgeColor; // its colour; 0 for the theme's text colour
    void *state;
    ECSValue *savedState; // the saved state the panel was created with; a placeholder keeps it to save it again
    u32 stateVersion;     // version of savedState
    bool needsDraw;
    bool drawn;       // pixels type: its pixels hold the picture of its last Draw
    f32 drawnScale;   // the scale of its last Draw; 0 before the first
    u32 drawnLook;    // the look of its last Draw, which changes with the settings
    u32 drawnHeard;   // its type's heard at its last Draw
    bool unsaved;     // the panel has unsaved work
    ECSCursor cursor; // the pointer's shape while the pointer is over it or it holds a press
    f32 x;            // rectangle in layout units, set by the layout
    f32 y;
    f32 width;
    f32 height;
    SDL_Surface *pixels;            // what the panel drew, kept between draws
    SDL_Texture *texture;           // the pixels on the GPU, made by the renderer of the OS window that shows the panel; for a GPU panel, that renderer's view of gpuTexture
    SDL_GPUTexture *gpuTexture;     // a GPU panel's texture on the shared device, kept when the panel moves to another OS window; nullptr for a pixels panel
    SDL_GPUDevice *gpuDevice;       // the device of gpuTexture
    SDL_GPUTransferBuffer *gpuCopy; // where gpuTexture is downloaded to after each draw, for an OS window whose renderer has no GPU device and shows a copy; else nullptr
    i32 gpuWidth;                   // the size of gpuTexture
    i32 gpuHeight;
    u64 lastDrawTicks;
    u64 focusTicks; // when the panel last got focus, for placing new panels of its type; 0 if never
    bool closed;    // out of the layout, waiting for ECSIPanels_DestroyClosed; it gets no more events
    bool visible;   // what the panel was last told: shown or hidden
    f32 toldWidth;  // the size the panel was last told
    f32 toldHeight;
    char *fault;        // the error of a callback, or nullptr; a faulted panel shows it and its type is not called again, except Destroy
    char **accepts;     // stb_ds array of the types of data the panel accepts when data is dropped on it
    bool textInput;     // the panel accepts typed text
    bool pointerLock;   // the panel locked the pointer (ECSPanel_LockPointer), and Input has not ended the lock
    SDL_FRect textArea; // its text cursor, in surface pixels
    ECSRect *controls;  // stb_ds array of its controls' rectangles, in surface pixels, where the grip does not show (ECSPanel_SetControls)
};

/// @brief Gets the number of pixels that a size in layout units takes: rounded, and at least 1.
i32 ECSIPanel_ToPixels(f32 size);

/// @brief Gets ecs.scale: how many of the window's pixels a layout unit of a panel or popup takes.
f32 ECSIPanels_GetScale(void);

/// @brief Sets ecs.scale; each panel draws again at it and hears its new size when it is next shown.
/// @param scale More than 0; other values count as 1.
void ECSIPanels_SetScale(f32 scale);

/// @brief Draws every panel again, whole, when it is next shown, as a setting that changed may change how it looks.
void ECSIPanels_RedrawAll(void);

/// @brief Draws every panel again, when it is next shown, whose type names the event in its redrawOn and may hear it: the event is the core's, its
/// own plugin's, or of a plugin its own depends on. Events calls it after the event's subscribers.
/// @param name Name of the event.
/// @param owner The plugin that declared it, or nullptr for the core's.
void ECSIPanels_Hear(const char *name, ECSPlugin owner);

/// @brief Whether a tab's title or unsaved mark changed since ECSIPanels_ClearTabsChanged, so the interface needs a frame.
bool ECSIPanels_TabsChanged(void);

/// @brief Notes that a frame shows the tabs as they are.
void ECSIPanels_ClearTabsChanged(void);

/// @brief Registers a panel type like ECSPanelType_Register, with data kept in the type.
/// @param plugin The plugin that provides the panel type.
/// @param desc Description of the panel type.
/// @param typeData Kept in the type, or nullptr.
/// @return SHUResult_Ok, SHUResult_ErrBadData if the description is invalid, or SHUResult_ErrAllocation.
SHUWUR SHUResult ECSIPanelType_Register(ECSPlugin plugin, const ECSPanelTypeDesc *desc, void *typeData);

/// @brief Asks the user with a message dialog and waits for a button, as ECSIInput_Ask does.
/// @return The index of the pressed button, or -1 if no dialog can be shown.
typedef i32 (*ECSIAskFunction)(const char *title, const char *message, const char *const *buttons, usz count);

/// @brief Sets the function that asks about unsaved work. Panels is above Input, so Input gives it as it starts; until then nothing can be asked.
void ECSIPanels_SetAsk(ECSIAskFunction Ask);

/// @brief Asks the user about the unsaved work of panels that are about to close: Save, Discard or Cancel. One dialog lists them all.
/// @param panels The panels that close. Those without unsaved work are skipped.
/// @param count Number of panels.
/// @param quitting true when the program quits. If the dialog cannot be shown, quitting discards the work, so it always finishes; closing panels is cancelled.
/// @return true if the panels may close: none had unsaved work, the user discarded it, or every save worked.
bool ECSIPanels_ConfirmClose(const ECSPanel *panels, usz count, bool quitting);

/// @brief Recreates a faulted panel, or a placeholder whose type is registered now, from its last saved state. The panel keeps its place and id.
/// @param panel The panel.
/// @return true if the panel runs again; false if it was not faulted, its type is still missing, or creating it failed again.
bool ECSIPanel_Restart(ECSPanel panel);

/// @brief Checks whether a panel can be restarted: it failed.
bool ECSIPanel_CanRestart(ECSPanel panel);

/// @brief Checks whether a panel is a placeholder, whose place a card takes: it failed, its plugin is disabled or its type is missing (DESIGN 14.2).
bool ECSIPanel_IsPlaceholder(ECSPanel panel);

/// @brief Makes a panel a placeholder that keeps the state it saves now, for a plugin that is disabled: its type's Destroy runs. ECSIPanel_Restart creates it again.
void ECSIPanel_Unload(ECSPanel panel);

/// @brief Lists the registered panel types, sorted by plugin, then by title, for the menu Panel.
/// @param retCount Set to the number of types.
/// @return An array of them, which the caller frees with SDL_free, or nullptr for none or when out of memory.
ECSIPanelType **ECSIPanels_ListTypes(usz *retCount);

/// @brief Finds a registered panel type by its full name.
/// @return The type, or nullptr if none has the name.
ECSIPanelType *ECSIPanels_FindType(const char *name);

/// @brief Removes every panel type a plugin registered. Call it before panels of those types exist.
/// @param plugin The plugin.
void ECSIPanels_RemovePlugin(ECSPlugin plugin);

/// @brief Gets the state version of a panel type, for a panel that code opens with a saved state.
/// @param typeName Name of the panel type.
/// @return The version, or 0 if the type is missing.
u32 ECSIPanels_GetStateVersion(const char *typeName);

/// @brief Makes a panel faulted: it shows the error instead of its pixels, and its type is not called again, except Destroy. A panel keeps its first fault.
/// @param panel The panel.
/// @param message The error. The core copies it.
void ECSIPanel_Fault(ECSPanel panel, const char *message);

/// @brief Destroys the closed panels, then frees every registered panel type. Call it after every other panel is destroyed.
void ECSIPanels_Terminate(void);

/// @brief Creates a panel. If its type is missing or fails to create the panel, the panel becomes a placeholder.
/// @param retPanel The new panel.
/// @param typeName Name of the panel's type.
/// @param savedState Saved state to create the panel from, or nullptr for a new panel. The panel keeps a copy.
/// @param stateVersion Version of the saved state.
/// @return SHUResult_Ok, or SHUResult_ErrAllocation.
SHUWUR SHUResult ECSIPanel_Create(ECSPanel *retPanel, const char *typeName, const ECSValue *savedState, u32 stateVersion);

/// @brief Destroys a panel at once and sets the handle to nullptr. Use ECSIPanel_Close for a panel that may still have queued events.
/// @param panel Panel to destroy.
void ECSIPanel_Destroy(ECSPanel *panel);

/// @brief Frees the texture a panel is shown with; the panel makes a new one the next time it is shown. A renderer frees its textures with it, so an OS window that closes releases the textures of its panels first.
/// @param panel The panel.
void ECSIPanel_ReleaseTexture(ECSPanel panel);

/// @brief Closes a panel that left the layout, and sets the handle to nullptr. Its timers stop and it gets no more events; ECSIPanels_DestroyClosed destroys it.
/// @param panel Panel to close.
void ECSIPanel_Close(ECSPanel *panel);

/// @brief Destroys the closed panels. Call it after the queued events are delivered, so no handler meets a destroyed panel.
void ECSIPanels_DestroyClosed(void);

/// @brief Gives a panel the id it had in a saved session. Later panels get higher ids.
/// @param panel The panel.
/// @param id The saved id. 0 keeps the panel's new id.
void ECSIPanel_SetID(ECSPanel panel, u32 id);

/// @brief Describes a panel for a session: its id, type, saved state and the state's version. A working panel saves its state through its type; a placeholder writes back the state it kept.
/// @param panel The panel.
/// @param retSaved The value to set to a table.
/// @return SHUResult_Ok, or SHUResult_ErrAllocation. A type that fails to save its state is reported, and the last saved state is written.
SHUWUR SHUResult ECSIPanel_Save(ECSPanel panel, ECSValue *retSaved);

/// @brief Gives what a test reads of a working panel, through its type's TestState; nil when the type has none, or the panel stopped.
/// @param panel The panel.
/// @param retTestState The value to fill; it starts as nil.
/// @return SHUResult_Ok, or the type's error, which is reported.
SHUWUR SHUResult ECSIPanel_TestState(ECSPanel panel, ECSValue *retTestState);

/// @brief Places a panel. The panel is drawn again if its size changes.
/// @param panel Panel to place.
/// @param x Left edge in layout units.
/// @param y Top edge in layout units.
/// @param width Width in layout units.
/// @param height Height in layout units.
void ECSIPanel_SetRect(ECSPanel panel, f32 x, f32 y, f32 width, f32 height);

/// @brief Checks whether a visible panel needs a new frame.
/// @param panel Panel to check.
/// @return true if it draws continuously or asked to be drawn.
bool ECSIPanel_WantsFrame(ECSPanel panel);

/// @brief Draws a panel's pixels into its texture if needed. The panel's Draw may change its title, so this runs before the interface is declared.
/// @param panel Panel to draw.
/// @param renderer Renderer of the OS window that shows the panel.
/// @param nowTicks Current time in nanoseconds.
void ECSIPanel_Draw(ECSPanel panel, SDL_Renderer *renderer, u64 nowTicks);

/// @brief Puts a panel's texture on screen at the panel's rectangle.
/// @param panel Panel to show.
/// @param renderer Renderer of the OS window that shows the panel.
void ECSIPanel_Show(ECSPanel panel, SDL_Renderer *renderer);

/// @brief Tells a panel whether it is visible, and its size. Queues Shown, Hidden or Resized when they changed since the last call.
/// @param panel The panel.
/// @param visible true if the panel is shown in the current workspace.
void ECSIPanel_SetVisible(ECSPanel panel, bool visible);

/// @brief Emits one of the core's named events about a panel, with the value { panel = id, type = name }.
/// @param name Name of the event, such as "ecs.panelOpened".
/// @param panel The panel.
void ECSIPanel_Emit(const char *name, ECSPanel panel);

/// @brief Queues an event for a panel's type.
/// @param panel Panel that receives the event.
/// @param event The event.
void ECSIPanel_PostEvent(ECSPanel panel, const ECSPanelEvent *event);

/// @brief Says which panel the pointer is over now, as the panel gets its events, or nullptr when it is over none of them: over the core's interface,
/// a popup, another application or nothing, or while a menu takes the pointer. The panel it left, if shown, gets PointerLeave.
/// @param panel The panel, or nullptr.
void ECSIPanels_SetPointer(ECSPanel panel);

/// @brief Sets the pointer's shape, if it changed: a panel's, or the core's own, such as over a divider.
/// @param cursor The shape.
void ECSIPanels_ShowCursor(ECSCursor cursor);

/// @brief Checks whether a panel accepts dropped data of a type. A faulted or closed panel accepts nothing.
/// @param panel The panel.
/// @param type The data's type.
/// @return true if the panel accepts it.
bool ECSIPanel_Accepts(ECSPanel panel, const char *type);

/// @brief Queues a Text event for a panel's type, with a copy of the text, which stays valid until the event is delivered.
/// @param panel Panel that receives the event.
/// @param text The text, UTF-8.
/// @param modifiers ECSModifier bits held when it was typed.
void ECSIPanel_PostText(ECSPanel panel, const char *text, u32 modifiers);

/// @brief Queues a DragOver or Drop event for a panel's type, with copies of the data, which stay valid until the event is delivered.
/// @param panel Panel that receives the event.
/// @param eventType ECSPanelEventType_DragOver or ECSPanelEventType_Drop.
/// @param x Horizontal position in the panel's surface pixels.
/// @param y Vertical position in the panel's surface pixels.
/// @param type The data's type.
/// @param value The data, or nullptr.
/// @param modifiers ECSModifier bits held when the data was dragged or dropped.
void ECSIPanel_PostDrop(ECSPanel panel, ECSPanelEventType eventType, f32 x, f32 y, const char *type, const ECSValue *value, u32 modifiers);

#pragma endregion Declarations
