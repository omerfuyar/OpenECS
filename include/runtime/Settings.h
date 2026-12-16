#pragma once

// Settings: declarations, layers, and the value in effect of each setting.

#include "base/Values.h"
#include "runtime/Plugins.h"

#pragma region Declarations

/// @brief A settings layer. A higher layer overrides the lower ones.
typedef enum ECSISettingsLayer
{
    ECSISettingsLayer_Core = 0, // defaults of the core's settings
    ECSISettingsLayer_Plugin,   // defaults of plugins' settings
    ECSISettingsLayer_Theme,    // the values of the theme that ecs.theme chooses
    ECSISettingsLayer_Preset,
    ECSISettingsLayer_User, // the user's settings file, which ECSSetting_Set writes
    ECSISettingsLayer_Run,  // values for this run only, which ECSSetting_SetForRun sets and no file keeps
    ECSISettingsLayer_Count,
} ECSISettingsLayer;

/// @brief Reads the settings layers: the core's settings file, the preset, and the user's files. Missing user files are fine.
/// @param corePath Path of the core's settings file, which holds the value of every core setting.
/// @param presetSettings The preset's settings table, or nullptr.
/// @param presetThemes The preset's themes table, or nullptr.
/// @param presetPath Path of the preset, named where its settings are explained.
/// @param userFolder OpenECS's folder, which holds the user's settings for every tool, ending with a separator, or nullptr if there is none (DESIGN 16).
/// @param toolFolder The tool's folder, which holds the user's settings for the tool, ending with a separator, or nullptr.
/// @return SHUResult_Ok, SHUResult_ErrFile or SHUResult_ErrBadData if the core's settings file cannot be read, or SHUResult_ErrAllocation. A user file that cannot be read is reported and skipped.
SHUWUR SHUResult ECSISettings_Initialize(const char *corePath, const ECSValue *presetSettings, const ECSValue *presetThemes, const char *presetPath, const char *userFolder, const char *toolFolder);

/// @brief Replaces the preset layer, such as with the settings of the session that replaces the preset. Call it before settings are declared.
/// @param presetSettings The new layer's settings table, or nullptr for none.
/// @param presetThemes The new layer's themes table, or nullptr for none.
/// @param presetPath The file they come from.
/// @return SHUResult_Ok or SHUResult_ErrAllocation.
SHUWUR SHUResult ECSISettings_SetPreset(const ECSValue *presetSettings, const ECSValue *presetThemes, const char *presetPath);

/// @brief Adds the names of the themes that the settings files hold to an array, in the order of their names.
/// @param names An stb_ds array of names, owned by the settings.
void ECSISettings_ThemeNames(const char ***names);

/// @brief Builds the theme layer from the theme that ecs.theme chooses: a theme's name, or with "system" "dark" or "light", as the system prefers. Settings whose value in effect may have changed are told. Call it after SDL starts, when ecs.theme changes and when the system's theme changes.
void ECSISettings_ApplyTheme(void);

/// @brief Reads a bool setting from the highest layer that sets it with a bool, before it is declared.
/// @return The value, or fallback if no layer sets it.
bool ECSISettings_PeekBool(const char *name, bool fallback);

/// @brief Synthetic key code for the mouse back button (SDL_BUTTON_X1), matched by ECSISettings_ParseKey as "MouseBack".
#define OPENECS_KEY_MOUSE_BACK 0x7F000001u
/// @brief Synthetic key code for the mouse forward button (SDL_BUTTON_X2), matched by ECSISettings_ParseKey as "MouseForward".
#define OPENECS_KEY_MOUSE_FORWARD 0x7F000002u

/// @brief Reads a key combination written as text, such as "Ctrl+Shift+P". Key names are SDL's or "MouseBack" / "MouseForward".
/// @param text The text.
/// @param retKey The SDL key code.
/// @param retModifiers The ECSModifier bits.
/// @return SHUResult_Ok, SHUResult_ErrBadData if the text is not a key combination, or SHUResult_ErrAllocation.
SHUResult ECSISettings_ParseKey(const char *text, u32 *retKey, u32 *retModifiers);

/// @brief Writes a key combination as text, as ECSISettings_ParseKey reads it, such as "Ctrl+Shift+P".
/// @param key The SDL key code.
/// @param modifiers The ECSModifier bits.
/// @param retText The text, cut to its size.
void ECSISettings_FormatKey(u32 key, u32 modifiers, SHUSlice retText);

/// @brief Reads a colour written as "#RRGGBB" or "#RRGGBBAA".
/// @param text The text.
/// @param retColor The colour as ARGB.
/// @return true if the text is a colour.
bool ECSIColor_ParseHex(const char *text, u32 *retColor);

/// @brief Room for a colour written as "#RRGGBBAA", with the end of the text.
#define OPENECS_COLOR_TEXT_SIZE 10

/// @brief Writes a colour as "#RRGGBBAA".
/// @param color The colour, ARGB.
/// @param retText Gets the text.
void ECSIColor_Format(ECSColor color, char retText[OPENECS_COLOR_TEXT_SIZE]);

/// @brief Turns a colour into the premultiplied form that surfaces hold, and back.
/// @param color The colour, ARGB.
/// @return The colour with its red, green and blue multiplied by its alpha, or divided by it.
ECSColor ECSIColor_Premultiply(ECSColor color);
ECSColor ECSIColor_Unpremultiply(ECSColor color);

/// @brief Frees every declaration and layer.
void ECSISettings_Terminate(void);

/// @brief Declares a setting of the core. Its name starts with "ecs.", and its default is its value in the core's settings file, or else in the file's dark theme; the description's default fields are not used.
/// @param desc Description of the setting.
/// @return SHUResult_Ok, SHUResult_ErrBadData if the description is invalid, the name is taken, or the core's settings file gives no value of the setting's type, or SHUResult_ErrAllocation.
SHUWUR SHUResult ECSISettings_DeclareCore(const ECSSettingDesc *desc);

/// @brief Declares a plugin's setting, like ECSSetting_Declare, with its default given as a value. The Bindings module uses it for Lua.
/// @param plugin The plugin that owns the setting.
/// @param desc Description of the setting; its default fields are ignored if defaultValue is given, except the choices.
/// @param defaultValue The default, or nullptr to take it from the description.
/// @return SHUResult_Ok, SHUResult_ErrBadData if the description or the default is invalid or the name is taken, or SHUResult_ErrAllocation.
SHUWUR SHUResult ECSISettings_DeclarePlugin(ECSPlugin plugin, const ECSSettingDesc *desc, const ECSValue *defaultValue);

/// @brief Removes from a table of settings the values of the wrong type for a declared setting, which the settings ignore, so a session that keeps them
/// does not keep them: it is written without them.
/// @param settings A table of setting names and values.
/// @return SHUResult_Ok or SHUResult_ErrAllocation.
SHUWUR SHUResult ECSISettings_DropInvalid(ECSValue *settings);

/// @brief Gets the keys table of a settings file (DESIGN 7.8): the core's, or the user's for every tool with the tool's own keys merged in, which win.
/// @param layer ECSISettingsLayer_Core or ECSISettingsLayer_User.
/// @return The keys table, or nullptr. Valid until ECSISettings_Terminate.
const ECSValue *ECSISettings_GetKeys(ECSISettingsLayer layer);

/// @brief Changes a key in the user's settings file, and writes the file (DESIGN 7.8). The tool's own part is changed if it binds the key in the scope
/// already, and the part for every tool otherwise.
/// @param scope nullptr for the whole tool, "prefix" for the keys after the core prefix, or a panel type.
/// @param key The key combination's text.
/// @param value A function's name binds the key, false removes it from the layers below, and nil takes the user's binding away from both parts.
/// @return SHUResult_Ok, or an error from writing the file or SHUResult_ErrAllocation.
SHUWUR SHUResult ECSISettings_SetKey(const char *scope, const char *key, const ECSValue *value);

/// @brief Tells owners about the settings whose value in effect changed since the last call. The main loop calls it after delivering events.
/// @return Whether a setting changed.
bool ECSISettings_DeliverChanges(void);

/// @brief Removes every setting a plugin declared. The values in the layers are kept.
/// @param plugin The plugin.
void ECSISettings_RemovePlugin(ECSPlugin plugin);

/// @brief Reports the settings of the files that are not declared, though their owner runs (ECSIPlugins_OwnerRuns), so a misspelt name is noticed. They are kept. Call it once the plugins are loaded.
void ECSISettings_ReportUndeclared(void);

/// @brief Gets the plugins that the settings files name: the core's file, and the user's files for every tool and for this tool.
/// @return A list of plugin names, for ECSIPlugins_Load. Valid until ECSISettings_Terminate.
const ECSValue *ECSISettings_GetPlugins(void);

#pragma endregion Declarations
