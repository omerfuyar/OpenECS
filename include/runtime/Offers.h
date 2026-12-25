#pragma once

// Offers: the functions that plugins offer outside the tool, and the calls of them (DESIGN 10.12).

#include "OpenECS.h"

#pragma region Declarations

/// @brief Calls an offered function, as ECSService_CallOffered does.
/// @param plugin The plugin that calls, or nullptr for the core.
/// @return false if the call itself is wrong, so no function ran: none has the name, or the arguments are not its own. Done has got why then.
bool ECSIOffers_Call(ECSPlugin plugin, const char *name, const ECSValue *arguments, ECSServiceDoneFunction Done, void *data);

/// @brief Ends the calls that a plugin made, before its Destroy: each gets an error. The plugin takes no more work then, so none starts.
/// @param plugin The plugin, or nullptr for every call, as the program exits.
void ECSIOffers_EndCallsOf(ECSPlugin plugin);

/// @brief Removes the offers of a plugin, before its functions go. The calls of them end with an error.
/// @param plugin The plugin.
void ECSIOffers_RemovePlugin(ECSPlugin plugin);

/// @brief Frees every offer, once the plugins have shut down, before their functions are freed.
void ECSIOffers_Terminate(void);

#pragma endregion Declarations
