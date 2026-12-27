#pragma once

// Bindings: the ecs table, the plugin interface for Lua plugins.

#include "app/Session.h"

#pragma region Declarations

/// @brief Prepares the types of values that the ecs table gives to Lua, such as timers.
void ECSIBindings_Initialize(void);

/// @brief Frees what the bindings keep of a plugin's Lua code, whose panel types and settings are removed already: their functions, and those of its last menu.
/// @param plugin The plugin, or nullptr for every plugin.
void ECSIBindings_RemovePlugin(ECSPlugin plugin);

/// @brief Frees what the bindings keep. Call it while Lua still runs.
void ECSIBindings_Terminate(void);

/// @brief Runs a plugin's Lua code in its own environment, which holds the plugin's ecs table and a require that finds the plugin's modules. Given to ECSIPlugins_SetHooks.
/// @param plugin The plugin.
/// @param folder The plugin's folder, ending with a separator, where its require finds its modules.
/// @param file The file in the folder that the plugin's code starts in.
/// @return SHUResult_Ok, SHUResult_ErrFile if the file cannot be loaded, or SHUResult_ErrBadData if it raises an error. Errors are reported.
SHUWUR SHUResult ECSIBindings_StartPlugin(ECSPlugin plugin, const char *folder, const char *file);

#pragma endregion Declarations
