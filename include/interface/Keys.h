#pragma once

// Keys: the core prefix and the keys after it, every key binding, the user's, the preset's and the plugins', and the keys in the texts that a tool shows.

#include "base/Values.h"

#pragma region Declarations

/// @brief A key after the prefix and the function it runs.
typedef struct ECSIKeyBinding
{
    u32 key;        // the code of the key's events
    u32 modifiers;  // ECSModifier bits
    char *text;     // the key as the user's keyboard labels it
    char *function; // name of the function
} ECSIKeyBinding;

/// @brief Declares the setting ecs.prefix, and reports what the keys tables of the core's and the user's settings files hold that never works.
/// @return SHUResult_Ok, SHUResult_ErrAllocation, or SHUResult_ErrBadData if a name of the core is taken.
SHUWUR SHUResult ECSIKeys_Initialize(void);

/// @brief Frees every binding.
void ECSIKeys_Terminate(void);

/// @brief Sets the preset's keys table (DESIGN 7.8). What it holds that never works is reported.
/// @param keys The keys table, or nullptr. The core copies it.
/// @return SHUResult_Ok, or SHUResult_ErrAllocation.
SHUWUR SHUResult ECSIKeys_SetPreset(const ECSValue *keys);

/// @brief Gives a workspace its keys table (7.8), as ECSILayout_SetWorkspaceKeys does, after checking its keys, so the bindings are read again.
/// @param index The workspace's position, starting at 0, as ECSILayout_WorkspaceAdd gives it.
/// @param keys The keys table, or nullptr for none. The workspace keeps a copy.
/// @return SHUResult_Ok, or SHUResult_ErrAllocation.
SHUWUR SHUResult ECSIKeys_SetWorkspace(usz index, const ECSValue *keys);

/// @brief Reports the keys of every keys table that run a function its owner does not have, though the owner runs (ECSIPlugins_OwnerRuns), so a misspelt name is noticed; and such names in the
/// preset's hint. Call it once the session is built.
/// @param hint The preset's hint, or nullptr.
void ECSIKeys_ReportUnknownFunctions(const char *hint);

/// @brief Removes the bindings a failed plugin made.
/// @param plugin The plugin.
void ECSIKeys_RemovePlugin(ECSPlugin plugin);

/// @brief Reads every key again, as the keys that the bindings name moved, and draws every place that shows a key again. Call it when ECSIKeyboard_ReadLayout says that the user's keyboard
/// layout changed.
void ECSIKeys_LayoutChanged(void);

/// @brief Finds the function that a key press runs: the binding of the highest layer, and within it the most specific one (DESIGN 7.8).
/// @param key The SDL key code.
/// @param modifiers The ECSModifier bits.
/// @param focus The focused panel, or nullptr.
/// @return The function's name, or nullptr if no binding matches or the winning binding removes the key.
const char *ECSIKeys_Find(u32 key, u32 modifiers, ECSPanel focus);

/// @brief Checks whether a key press is the core prefix. The prefix is read when it is checked, so a changed prefix always wins. AltGr is never part of it.
/// @param key The SDL key code.
/// @param modifiers The ECSModifier bits.
/// @return true if it is the prefix.
bool ECSIKeys_IsPrefix(u32 key, u32 modifiers);

/// @brief Gets the keys after the prefix: the prefix tables of every layer, merged, with the current workspace's.
/// @return stb_ds array of the bindings, valid until a binding, the current workspace or the keyboard layout changes.
const ECSIKeyBinding *ECSIKeys_GetPrefixKeys(void);

/// @brief Makes the text of the keys that run a function after the prefix, such as "Alt+W, X", as the user's keyboard labels them. Of several, the highest layer's first one.
/// @param function Name of the function.
/// @return The text, or nullptr if no key after the prefix runs the function. Free it with SDL_free.
char *ECSIKeys_PrefixTextOf(const char *function);

/// @brief Makes the text of a key that runs a function while a panel of a type has focus, such as "Ctrl+E", or while none has, as the user's keyboard labels it. Of
/// several, the one of the highest layer, and within it the most specific one.
/// @param panelType Name of the panel type, or nullptr for the keys of the whole tool alone.
/// @param function Name of the function.
/// @return The text, or nullptr if no binding runs the function for the type. Free it with SDL_free.
char *ECSIKeys_BoundTextOf(const char *panelType, const char *function);

/// @brief Puts the keys into a text that names functions in braces, as ECSKey_GetText does.
/// @param text The text.
/// @param panel The panel that shows it, whose own keys come before those of other panel types, or nullptr.
/// @return The text, or nullptr without memory for it. Free it with SDL_free.
char *ECSIKeys_FillText(const char *text, ECSPanel panel);

/// @brief Makes the label of keys that a plugin gives, as ECSKey_GetLabel does.
/// @param keys The keys.
/// @param panel The panel that shows them, whose own keys come before those of other panel types, or nullptr.
/// @return The label, or nullptr if no key is left to show, or without memory for it. Free it with SDL_free.
char *ECSIKeys_LabelOf(const char *keys, ECSPanel panel);

#pragma endregion Declarations
