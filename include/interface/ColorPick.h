#pragma once

// ColorPick: the user picks a colour of the screen for a plugin (DESIGN 7.7): with the system's own picker, over pictures of the displays, or in the tool's own windows.

#include "OpenECS.h"

#pragma region Declarations

/// @brief Starts the pick that a callback of this pass of the main loop asked for, once the frame shows what the callback left. Where the user picks in windows of the program, it returns
/// after the pick.
void ECSIColorPick_Start(void);

/// @brief Ends the pick that waits, and tells its plugin that nothing was picked. No pick starts any more.
void ECSIColorPick_Terminate(void);

/// @brief Tells a plugin whose code stops that nothing was picked, if it waits for a colour, and ends its pick.
void ECSIColorPick_StopPlugin(ECSPlugin plugin);

#pragma endregion Declarations
