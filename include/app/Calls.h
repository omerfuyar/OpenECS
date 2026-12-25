#pragma once

// Calls: the call of an offered function that the command line asks for (DESIGN 13.6): its arguments as text, and its result on standard output.

#include "OpenECS.h"

#pragma region Declarations

/// @brief Asks for a call, which the first pass of the loop makes. Nothing is copied.
/// @param name Name of the function.
/// @param arguments The function's arguments in their order, as the command line writes them.
/// @param count The number of arguments.
void ECSICalls_Ask(const char *name, char **arguments, usz count);

/// @brief Makes the call that waits. Call it at the end of each pass of the loop, once the events of the program's start are delivered.
/// @return false once the call has ended, so the program quits; true otherwise, and when no call was asked for.
bool ECSICalls_Step(void);

/// @brief Gets the time until the call is made.
/// @return 0 until it is, -1 after it or when no call was asked for.
i32 ECSICalls_GetWait(void);

/// @brief Gets the program's exit status.
/// @return 0 if the call worked or none was asked for, 1 if it failed or has not ended, or 2 if the call itself is wrong, so its function did not run.
int ECSICalls_GetStatus(void);

/// @brief Prints the functions that are offered, each with what a call writes and what it prints.
void ECSICalls_PrintOffered(void);

#pragma endregion Declarations
