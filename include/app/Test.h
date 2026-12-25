#pragma once

// Test: runs a test (DESIGN 17.5).

#include "app/Session.h"

#pragma region Declarations

/// @brief Reads a test file and prepares its run function.
/// @param path Path of the test file.
/// @param retPreset The preset the test starts from: a name, or a path. Free it with SDL_free.
/// @return SHUResult_Ok, SHUResult_ErrFile if the file cannot be read, SHUResult_ErrBadData if it fails or returns no test, or SHUResult_ErrAllocation.
SHUWUR SHUResult ECSITest_Load(const char *path, char **retPreset);

/// @brief Gets the files that the test's files field names, which the program opens as if the command line named them.
/// @param retCount The number of files.
/// @return The paths. Valid until ECSITest_Terminate.
char **ECSITest_GetFiles(usz *retCount);

/// @brief Gets the folder that the test's presets field names, which stands for the folder of the user's presets.
/// @return The folder, ending with a separator, or nullptr if the test names none. Valid until ECSITest_Terminate.
const char *ECSITest_GetPresetsFolder(void);

/// @brief Gets the folder that the test's tools field names, which stands for the folder of the tools' folders, whose last sessions the list of presets reads.
/// @return The folder, ending with a separator, or nullptr if the test names none. Valid until ECSITest_Terminate.
const char *ECSITest_GetToolsFolder(void);

/// @brief Gets the session that the test's session field names, which the test starts from in place of its preset, as --session does.
/// @return The path, or nullptr if the test names none. Valid until ECSITest_Terminate.
const char *ECSITest_GetSession(void);

/// @brief Frees the test.
void ECSITest_Terminate(void);

/// @brief Tells whether a test runs.
/// @return true while a test runs.
bool ECSITest_IsRunning(void);

/// @brief Gets the time until the test's next step.
/// @return -1 if no test runs, 0 if the next step is due, or the milliseconds until it is due.
i32 ECSITest_GetWait(void);

/// @brief Runs the test's next step: sends its next input event, or lets its run function go on. Call it at the end of each pass of the loop, once the window is drawn.
/// @return false when the test has finished, so the program quits; true otherwise.
bool ECSITest_Step(void);

/// @brief Notes a misuse (DESIGN 1.4), which fails the test that runs unless test.misuses takes it. Any thread.
/// @param message What the check says; it is copied.
void ECSITest_NoteMisuse(const char *message);

/// @brief Gets the program's exit status.
/// @return 1 if a test failed or did not finish, 0 otherwise.
int ECSITest_GetStatus(void);

#pragma endregion Declarations
