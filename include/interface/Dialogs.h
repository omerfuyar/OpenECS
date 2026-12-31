#pragma once

// Dialogs: the system's file dialogs, and the message dialogs that the core draws (DESIGN 7.7).

#include "interface/DialogViews.h"

#include "SDL3/SDL_dialog.h"

#pragma region Declarations

/// @brief A file dialog that waits for a running test's answer, as its description gave it.
typedef struct ECSIFileDialogView
{
    ECSDialogType type;
    const SDL_DialogFileFilter *filters;
    usz filterCount;
    const char *location; // or nullptr
    bool many;
} ECSIFileDialogView;

/// @brief Something of the core's that waits for the user in place of the main loop, such as a message dialog (DESIGN 7.7).
typedef struct ECSIDialogWaiter
{
    const char *title;                                 // names it in the log
    void (*Draw)(void *data);                          // draws and presents what shows, before each wait for events
    bool (*Event)(void *data, const SDL_Event *event); // handles an event; true once the user has answered
    bool (*IsOver)(void *data);                        // whether the wait ends without the user, or nullptr when only the user ends it
    void *data;                                        // passed to the functions
} ECSIDialogWaiter;

/// @brief Lets Panels ask about unsaved work with a message dialog.
void ECSIDialogs_Initialize(void);

/// @brief Stops Panels asking, and tells who asked for file dialogs that have no answer yet that nothing was chosen. No dialog shows any more.
void ECSIDialogs_Terminate(void);

/// @brief Tells a plugin whose code stops that nothing was chosen in its file dialogs that have no answer yet. What the user chooses there later reaches
/// nobody, as the system's dialogs cannot be closed.
/// @param plugin The plugin, or nullptr for every plugin and the core.
void ECSIDialogs_StopPlugin(ECSPlugin plugin);

/// @brief Shows a file dialog for a plugin or for the core, as ECSDialog_Show does.
/// @param plugin The plugin that asks, or nullptr for the core.
/// @param desc Description of the dialog.
/// @return SHUResult_Ok, or SHUResult_ErrAllocation.
SHUWUR SHUResult ECSIDialogs_Show(ECSPlugin plugin, const ECSDialogDesc *desc);

/// @brief Waits until the user answers. No plugin code runs meanwhile, but a running test goes on, so it can answer.
/// @return false when a running test cannot answer.
SHUWUR bool ECSIDialogs_WaitForUser(const ECSIDialogWaiter *waiter);

/// @brief Keeps an event that came while the core waits for the user: the main loop gets it after the answer.
void ECSIDialogs_KeepEvent(const SDL_Event *event);

/// @brief Keeps an event as ECSIDialogs_KeepEvent does if the main loop needs it whatever the user answers: one of the OS windows, such as a resize, and of the system's theme and keyboard layout.
void ECSIDialogs_KeepWindowEvent(const SDL_Event *event);

/// @brief Tells whether a running test answers the dialogs, so none reaches the system.
bool ECSIDialogs_HasTest(void);

/// @brief Moves a running test on while a message dialog waits, so the test can read and answer it.
/// @return false when the test cannot answer: it has ended, or the dialog opened while the test's own code runs.
typedef bool (*ECSIDialogStepFunction)(void);

/// @brief Gives how long a waiting message dialog may wait for input before the test's next step, in milliseconds; -1 for no limit.
typedef i32 (*ECSIDialogWaitFunction)(void);

/// @brief Lets a running test go on while a message dialog waits. A test calls it as it starts.
void ECSIDialogs_SetTest(ECSIDialogStepFunction Step, ECSIDialogWaitFunction Wait);

/// @brief Gives the message dialog that waits for an answer, or nullptr; for tests.
const ECSIDialogView *ECSIDialogs_Get(void);

/// @brief Gives the oldest file dialog that waits for a running test's answer, or nullptr. While a test runs, a file dialog waits for the test instead of showing.
const ECSIFileDialogView *ECSIDialogs_GetFile(void);

/// @brief Answers the oldest file dialog that waits for a test, as the user does. Its Done function gets the paths on the main thread, as from the system's dialog.
/// @param paths The chosen paths; none cancels the dialog.
/// @param count Number of paths.
/// @return SHUResult_Ok, SHUResult_ErrNotFound if no dialog waits, or SHUResult_ErrAllocation.
SHUWUR SHUResult ECSIDialogs_AnswerFile(const char *const *paths, usz count);

#pragma endregion Declarations
