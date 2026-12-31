#include "interface/Dialogs.h"

#include "base/Log.h"
#include "interface/Frames.h"
#include "interface/Panels.h"
#include "runtime/Plugins.h"
#include "runtime/Tasks.h"

#include "SDL3/SDL.h"
#include "stb/stbSDL3.h"

#pragma region Source Only

/// @brief A file dialog until the system answers it, with copies of everything SDL reads until then.
typedef struct ECSIDialog
{
    ECSIFileDialogView view;    // what it shows, which a test reads
    ECSPlugin plugin;           // nullptr for the core
    ECSDialogDoneFunction Done; // nullptr once it was told
    void *data;
    SDL_DialogFileFilter *filters; // stb_ds array
    char **texts;                  // stb_ds array of the copied texts: filter names and patterns, and the location
    char **files;                  // stb_ds array of the answer
    char *problem;                 // why the system could not show it, or nullptr
    bool failed;                   // a text could not be copied
} ECSIDialog;

static struct
{
    const ECSIDialogView *dialog;    // the message dialog that waits for an answer, or nullptr
    SDL_Event *kept;                 // stb_ds array of the events that the main loop gets after the user's answer
    ECSIDialogStepFunction TestStep; // a running test's step while a dialog waits, or nullptr
    ECSIDialogWaitFunction TestWait;
    ECSIDialog **open;    // stb_ds array of the file dialogs without an answer, the oldest first
    ECSIDialog **waiting; // stb_ds array of those that wait for a running test's answer
    bool stopped;         // the program exits, so no dialog shows any more
} DIALOGS = {0};

static void ECSIDialogs_Free(ECSIDialog *dialog)
{
    for (usz i = 0; i < arrlenu(dialog->texts); i++)
    {
        SDL_free(dialog->texts[i]);
    }

    for (usz i = 0; i < arrlenu(dialog->files); i++)
    {
        SDL_free(dialog->files[i]);
    }

    arrfree(dialog->filters);
    arrfree(dialog->texts);
    arrfree(dialog->files);
    SDL_free(dialog->problem);
    SDL_free(dialog);
}

/// @brief Copies a text that a dialog keeps until it answers.
static const char *ECSIDialogs_KeepText(ECSIDialog *dialog, const char *text)
{
    char *copy = text == nullptr ? nullptr : SDL_strdup(text);

    if (copy != nullptr)
    {
        arrput(dialog->texts, copy);
    }

    dialog->failed = dialog->failed || (text != nullptr && copy == nullptr);
    return copy;
}

/// @brief Tells who asked for a dialog what the user chose, once.
/// @param files The chosen paths, or nullptr for nothing.
/// @param type ECSICallbackType_Quiet for a plugin whose code stops.
static void ECSIDialogs_Tell(ECSIDialog *dialog, const char *const *files, usz count, ECSICallbackType type)
{
    ECSDialogDoneFunction Done = dialog->Done;
    dialog->Done = nullptr;

    if (Done != nullptr)
    {
        ECSICallback callback;
        ECSIPlugin_Enter(&callback, dialog->plugin, nullptr, type);
        Done(dialog->data, files, count);
        (void)ECSIPlugin_Leave(&callback);
    }
}

/// @brief Gives a dialog's answer to who asked, on the main thread. Nobody gets it when the plugin's code stopped since.
static void ECSIDialogs_Finish(void *data)
{
    ECSIDialog *dialog = data;

    for (usz i = 0; i < arrlenu(DIALOGS.open); i++)
    {
        if (DIALOGS.open[i] == dialog)
        {
            arrdel(DIALOGS.open, i);
            break;
        }
    }

    if (dialog->problem != nullptr && dialog->Done != nullptr)
    {
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "A file dialog of %s%s failed: %s", dialog->plugin == nullptr ? "the core" : "plugin ", dialog->plugin == nullptr ? "" : ECSIPlugin_GetName(dialog->plugin), dialog->problem);
    }

    usz count = arrlenu(dialog->files);
    ECSIDialogs_Tell(dialog, count == 0 ? nullptr : (const char *const *)dialog->files, count, ECSICallbackType_Plugin);
    ECSIDialogs_Free(dialog);
}

/// @brief Takes SDL's answer, maybe on another thread, and sends it to the main thread.
static void SDLCALL ECSIDialogs_Answer(void *userData, const char *const *files, int filter)
{
    (void)filter;
    ECSIDialog *dialog = userData;

    // the error is this thread's
    if (files == nullptr)
    {
        dialog->problem = SDL_strdup(SDL_GetError());
    }

    // a cancelled dialog gives an empty list, which reaches the plugin as nullptr, like a failed one
    for (usz i = 0; files != nullptr && files[i] != nullptr; i++)
    {
        char *copy = SDL_strdup(files[i]);

        if (copy != nullptr)
        {
            arrput(dialog->files, copy);
        }
    }

    // as the core's, since a plugin's callback may run meanwhile, whose message dialog waits, and what a plugin sends goes with it
    ECSITasks_RunOnMainThread(ECSIDialogs_Finish, dialog);
}

/// @brief Asks the user with a message dialog that the core draws over an OS window, and waits for a button (DESIGN 7.7). No plugin code runs while it waits, as with a system dialog.
/// @param buttons Texts of the buttons, from left to right; Return presses the chosen one, at first the first, and Escape the last.
/// @param count Number of buttons, at least 1.
/// @return The index of the pressed button, or -1 if no dialog can be shown, such as when one is shown already.
static i32 ECSIDialogs_Ask(const char *title, const char *message, const char *const *buttons, usz count);

#pragma endregion Source Only

void ECSIDialogs_Initialize(void)
{
    DIALOGS.stopped = false;

    // the questions about unsaved work are dialogs, which Panels cannot call itself
    ECSIPanels_SetAsk(ECSIDialogs_Ask);
}

void ECSIDialogs_Terminate(void)
{
    ECSIPanels_SetAsk(nullptr);
    DIALOGS.stopped = true;
    ECSIDialogs_StopPlugin(nullptr);

    // the system may still answer its own dialogs, which are freed then; a test's get no answer
    for (usz i = 0; i < arrlenu(DIALOGS.waiting); i++)
    {
        ECSIDialogs_Free(DIALOGS.waiting[i]);
    }

    arrfree(DIALOGS.waiting);
    arrfree(DIALOGS.open);
}

void ECSIDialogs_StopPlugin(ECSPlugin plugin)
{
    // what is told shows no other dialog, as the plugin's code stops, so the array stays as it is
    for (usz i = 0; i < arrlenu(DIALOGS.open); i++)
    {
        if (plugin == nullptr || DIALOGS.open[i]->plugin == plugin)
        {
            ECSIDialogs_Tell(DIALOGS.open[i], nullptr, 0, ECSICallbackType_Quiet);
        }
    }
}

SHUResult ECSDialog_Show(ECSPlugin plugin, const ECSDialogDesc *desc)
{
    ECSILog_CheckMainThread(SHUResult_ErrAssertion);
    ECSILog_Check(plugin != nullptr, SHUResult_ErrAssertion);
    ECSILog_Check(desc != nullptr && desc->Done != nullptr, SHUResult_ErrAssertion);
    ECSILog_Check(desc->type <= ECSDialogType_OpenFolder, SHUResult_ErrAssertion);
    ECSILog_Check(desc->filters != nullptr || desc->filterCount == 0, SHUResult_ErrAssertion);

    for (usz i = 0; i < desc->filterCount; i++)
    {
        ECSILog_Check(desc->filters[i].name != nullptr && desc->filters[i].pattern != nullptr, SHUResult_ErrAssertion);
    }

    // the system would show its dialog without a window of the tool too
    if (ECSILayout_IsHeadless())
    {
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "Plugin '%s' shows a file dialog, but a headless run shows none.", ECSIPlugin_GetName(plugin));
        return SHUResult_ErrPrivileges;
    }

    return ECSIDialogs_Show(plugin, desc);
}

/// @brief Where an open dialog starts. The systems' open dialogs start in a folder, and Linux's portal takes a file's path for none,
/// so it starts at the root: a location that names a file gives its folder instead, "./" for a file named alone (7.7). A save dialog
/// keeps the file, whose name it suggests.
static const char *ECSIDialogs_OpenLocation(ECSIDialog *dialog, const char *location)
{
    SDL_PathInfo info;

    if (location == nullptr || !SDL_GetPathInfo(location, &info) || info.type != SDL_PATHTYPE_FILE)
    {
        return ECSIDialogs_KeepText(dialog, location);
    }

    const char *slash = SDL_strrchr(location, '/');
    const char *back = SDL_strrchr(location, '\\');

    if (back != nullptr && (slash == nullptr || back > slash))
    {
        slash = back;
    }

    if (slash == nullptr)
    {
        return ECSIDialogs_KeepText(dialog, "./");
    }

    char *folder = SDL_strndup(location, (size_t)(slash - location) + 1);
    const char *kept = ECSIDialogs_KeepText(dialog, folder);
    dialog->failed = dialog->failed || folder == nullptr;
    SDL_free(folder);
    return kept;
}

SHUResult ECSIDialogs_Show(ECSPlugin plugin, const ECSDialogDesc *desc)
{
    SDL_assert(desc != nullptr && desc->Done != nullptr);
    SDL_assert(desc->filters != nullptr || desc->filterCount == 0);

    // nobody would get the answer
    if (DIALOGS.stopped || (plugin != nullptr && !ECSIPlugin_TakesWork(plugin)))
    {
        return SHUResult_ErrInternal;
    }

    ECSIDialog *dialog = SDL_calloc(1, sizeof(ECSIDialog));

    if (dialog == nullptr)
    {
        return SHUResult_ErrAllocation;
    }

    dialog->plugin = plugin;
    dialog->Done = desc->Done;
    dialog->data = desc->data;

    for (usz i = 0; i < desc->filterCount; i++)
    {
        SDL_DialogFileFilter filter = {ECSIDialogs_KeepText(dialog, desc->filters[i].name), ECSIDialogs_KeepText(dialog, desc->filters[i].pattern)};
        arrput(dialog->filters, filter);
    }

    const char *location = desc->type == ECSDialogType_SaveFile ? ECSIDialogs_KeepText(dialog, desc->location)
                                                                : ECSIDialogs_OpenLocation(dialog, desc->location);

    if (dialog->failed)
    {
        ECSIDialogs_Free(dialog);
        return SHUResult_ErrAllocation;
    }

    dialog->view = (ECSIFileDialogView){desc->type, dialog->filters, arrlenu(dialog->filters), location, desc->many};
    arrput(DIALOGS.open, dialog);

    // a running test answers the dialog itself, with test.fileDialog
    if (DIALOGS.TestStep != nullptr)
    {
        arrput(DIALOGS.waiting, dialog);
        return SHUResult_Ok;
    }

    const ECSIOSWindow *osWindow = ECSIWindow_GetMain();
    SDL_Window *window = osWindow != nullptr ? osWindow->window : nullptr;
    int filterCount = (int)arrlenu(dialog->filters);

    switch (desc->type)
    {
    case ECSDialogType_OpenFile:
        SDL_ShowOpenFileDialog(ECSIDialogs_Answer, dialog, window, dialog->filters, filterCount, location, desc->many);
        break;
    case ECSDialogType_SaveFile:
        SDL_ShowSaveFileDialog(ECSIDialogs_Answer, dialog, window, dialog->filters, filterCount, location);
        break;
    case ECSDialogType_OpenFolder:
        SDL_ShowOpenFolderDialog(ECSIDialogs_Answer, dialog, window, location, desc->many);
        break;
    }

    return SHUResult_Ok;
}

/// @brief Handles a key press in a message dialog: Left, Right and Tab choose a button, Return and Space press the chosen one, and Escape presses the last.
/// @return The pressed button, or -1 while the dialog waits.
static i32 ECSIDialogs_Key(ECSIDialogView *dialog, const SDL_KeyboardEvent *key)
{
    bool back = key->key == SDLK_LEFT || (key->key == SDLK_TAB && (key->mod & SDL_KMOD_SHIFT) != 0);
    bool forward = key->key == SDLK_RIGHT || (key->key == SDLK_TAB && !back);

    if (key->key == SDLK_RETURN || key->key == SDLK_KP_ENTER || key->key == SDLK_SPACE)
    {
        return (i32)dialog->selected;
    }

    if (key->key == SDLK_ESCAPE)
    {
        return (i32)dialog->count - 1;
    }

    if (back || forward)
    {
        dialog->selected = (dialog->selected + (back ? dialog->count - 1 : 1)) % dialog->count;
    }

    return -1;
}

/// @brief A message dialog that waits for its answer.
typedef struct ECSIDialogQuestion
{
    ECSIDialogView view;
    SDL_WindowID window; // the dialog's OS window
    i32 pressed;         // the button the left button was pressed on, or -1; a click is a press and a release on the same button
    i32 answer;          // the button that answered, or -1 while the dialog waits
} ECSIDialogQuestion;

/// @brief Finds the button that an event presses. The main loop gets the events of the OS windows after the answer; the rest of the input is for the dialog only, so it is dropped.
/// @return The pressed button, or -1 while the dialog waits.
static i32 ECSIDialogs_ButtonOf(ECSIDialogQuestion *question, const SDL_Event *event)
{
    ECSIDialogView *dialog = &question->view;
    SDL_WindowID window = question->window;
    i32 last = (i32)dialog->count - 1;

    switch (event->type)
    {
    case SDL_EVENT_KEY_DOWN:
        return ECSIDialogs_Key(dialog, &event->key);

    case SDL_EVENT_MOUSE_MOTION:
        dialog->hover = event->motion.windowID == window ? ECSIDialogViews_ButtonAt(event->motion.x, event->motion.y) : -1;
        return -1;

    case SDL_EVENT_MOUSE_BUTTON_DOWN:
        question->pressed = event->button.windowID == window && event->button.button == SDL_BUTTON_LEFT ? ECSIDialogViews_ButtonAt(event->button.x, event->button.y) : -1;
        return -1;

    case SDL_EVENT_MOUSE_BUTTON_UP:
    {
        bool click = event->button.windowID == window && event->button.button == SDL_BUTTON_LEFT && question->pressed >= 0 && ECSIDialogViews_ButtonAt(event->button.x, event->button.y) == question->pressed;
        i32 button = click ? question->pressed : -1;
        question->pressed = -1;
        return button;
    }

    // the system's request to quit, and closing the dialog's OS window, answer as Escape does
    case SDL_EVENT_QUIT:
        return last;

    case SDL_EVENT_WINDOW_CLOSE_REQUESTED:
        return event->window.windowID == window ? last : -1;

    default:
        ECSIDialogs_KeepWindowEvent(event);
        return -1;
    }
}

/// @brief Handles an event while a message dialog waits, for ECSIDialogs_WaitForUser.
static bool ECSIDialogs_Event(void *data, const SDL_Event *event)
{
    ECSIDialogQuestion *question = data;
    question->answer = ECSIDialogs_ButtonOf(question, event);
    return question->answer >= 0;
}

/// @brief Draws the message dialog, for ECSIDialogs_WaitForUser.
static void ECSIDialogs_Draw(void *data)
{
    (void)data;
    ECSIFrames_RenderDialog();
}

void ECSIDialogs_KeepEvent(const SDL_Event *event)
{
    SDL_assert(event != nullptr);

    arrput(DIALOGS.kept, *event);
}

void ECSIDialogs_KeepWindowEvent(const SDL_Event *event)
{
    SDL_assert(event != nullptr);

    bool ofWindow = event->type >= SDL_EVENT_WINDOW_FIRST && event->type <= SDL_EVENT_WINDOW_LAST;

    if (ofWindow || event->type == SDL_EVENT_SYSTEM_THEME_CHANGED || event->type == SDL_EVENT_KEYMAP_CHANGED)
    {
        ECSIDialogs_KeepEvent(event);
    }
}

bool ECSIDialogs_WaitForUser(const ECSIDialogWaiter *waiter)
{
    SDL_assert(waiter != nullptr && waiter->Draw != nullptr && waiter->Event != nullptr);

    bool answered = false;
    bool stepped = true;

    while (!answered && stepped)
    {
        waiter->Draw(waiter->data);

        // a running test goes on, so it can read a dialog with test.dialog and answer with keys or clicks
        stepped = DIALOGS.TestStep == nullptr || DIALOGS.TestStep();

        if (!stepped)
        {
            SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "The test cannot answer the dialog '%s', so it is cancelled.", waiter->title);
            break;
        }

        // what a step of the test ran may have ended what waits, such as a plugin that stopped
        if (waiter->IsOver != nullptr && waiter->IsOver(waiter->data))
        {
            break;
        }

        // every waiting event is handled before the next step, as in the main loop: a wait without time stops at the end of SDL's poll cycle. What comes after the answer is the main loop's
        SDL_Event event;
        bool waiting = SDL_WaitEventTimeout(&event, DIALOGS.TestWait != nullptr ? DIALOGS.TestWait() : -1);

        while (waiting)
        {
            answered = waiter->Event(waiter->data, &event);
            waiting = !answered && SDL_PollEvent(&event);
        }
    }

    for (usz i = 0; i < arrlenu(DIALOGS.kept); i++)
    {
        SDL_PushEvent(&DIALOGS.kept[i]);
    }

    arrfree(DIALOGS.kept);
    return stepped;
}

bool ECSIDialogs_HasTest(void)
{
    return DIALOGS.TestStep != nullptr;
}

void ECSIDialogs_SetTest(ECSIDialogStepFunction Step, ECSIDialogWaitFunction Wait)
{
    DIALOGS.TestStep = Step;
    DIALOGS.TestWait = Wait;
}

const ECSIDialogView *ECSIDialogs_Get(void)
{
    return DIALOGS.dialog;
}

const ECSIFileDialogView *ECSIDialogs_GetFile(void)
{
    return arrlenu(DIALOGS.waiting) > 0 ? &DIALOGS.waiting[0]->view : nullptr;
}

SHUResult ECSIDialogs_AnswerFile(const char *const *paths, usz count)
{
    SDL_assert(paths != nullptr || count == 0);

    if (arrlenu(DIALOGS.waiting) == 0)
    {
        return SHUResult_ErrNotFound;
    }

    ECSIDialog *dialog = DIALOGS.waiting[0];

    for (usz i = 0; i < count; i++)
    {
        char *copy = SDL_strdup(paths[i]);

        if (copy == nullptr)
        {
            for (usz j = 0; j < arrlenu(dialog->files); j++)
            {
                SDL_free(dialog->files[j]);
            }

            arrsetlen(dialog->files, 0);
            return SHUResult_ErrAllocation;
        }

        arrput(dialog->files, copy);
    }

    arrdel(DIALOGS.waiting, 0);
    ECSITasks_RunOnMainThread(ECSIDialogs_Finish, dialog);
    return SHUResult_Ok;
}

static i32 ECSIDialogs_Ask(const char *title, const char *message, const char *const *buttons, usz count)
{
    SDL_assert(title != nullptr && message != nullptr && buttons != nullptr);

    // one dialog shows at a time, and none while the user picks a colour
    if (count == 0 || ECSIDialogViews_IsWaiting())
    {
        return -1;
    }

    ECSIDialogQuestion question = {.view = {.title = title, .message = message, .buttons = buttons, .count = count, .hover = -1}, .pressed = -1, .answer = -1};
    const ECSIOSWindow *osWindow = ECSIDialogViews_Show(&question.view);

    if (osWindow == nullptr)
    {
        return -1;
    }

    question.window = SDL_GetWindowID(osWindow->window);

    // the core draws the dialog and waits here, as a system dialog would, but needs no other program: on Wayland, SDL's system dialogs need zenity, whose window a compositor may never show
    DIALOGS.dialog = &question.view;
    ECSIDialogWaiter waiter = {.title = title, .Draw = ECSIDialogs_Draw, .Event = ECSIDialogs_Event, .data = &question};

    if (!ECSIDialogs_WaitForUser(&waiter))
    {
        question.answer = (i32)count - 1;
    }

    ECSIDialogViews_Hide();
    DIALOGS.dialog = nullptr;
    return question.answer;
}

SHUResult ECSDialog_ShowMessage(const char *title, const char *message, const char *const *buttons, usz buttonCount, usz *retButton)
{
    ECSILog_CheckMainThread(SHUResult_ErrAssertion);
    ECSILog_Check(title != nullptr && message != nullptr && retButton != nullptr, SHUResult_ErrAssertion);
    ECSILog_Check(buttons != nullptr && buttonCount > 0, SHUResult_ErrAssertion);

    for (usz i = 0; i < buttonCount; i++)
    {
        ECSILog_Check(buttons[i] != nullptr, SHUResult_ErrAssertion);
    }

    if (ECSILayout_IsHeadless())
    {
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "A headless run shows no message dialog, such as '%s': %s", title, message);
        return SHUResult_ErrPrivileges;
    }

    i32 button = ECSIDialogs_Ask(title, message, buttons, buttonCount);

    if (button < 0)
    {
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "Cannot show the message dialog '%s'.", title);
        return SHUResult_ErrInternal;
    }

    *retButton = (usz)button;
    return SHUResult_Ok;
}
