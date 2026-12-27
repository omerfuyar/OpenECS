#include "runtime/Tasks.h"

#include "base/Log.h"
#include "runtime/Events.h"

#include "SDL3/SDL.h"
#include "stb/stbSDL3.h"

#pragma region Source Only

/// @brief Work for a worker thread.
typedef struct ECSIWork
{
    ECSPlugin plugin;
    u32 generation; // the plugin's load whose code the functions are
    ECSTaskFunction Work;
    ECSTaskDoneFunction Done;
    void *data;
} ECSIWork;

/// @brief A function that runs on the main thread.
typedef struct ECSIMainTask
{
    ECSPlugin plugin;         // the plugin whose background work ends with it, or nullptr
    u32 generation;           // the plugin's load whose code the function is; a task of an earlier load is dropped
    ECSTaskFunction Function; // what ECS_RunOnMainThread sent, or nullptr
    ECSTaskDoneFunction Done; // the done function of background work that ran, or nullptr
    void *data;
} ECSIMainTask;

/// @brief Most worker threads.
#define OPENECS_MAX_WORKER_THREADS 4

/// @brief The worker threads and their queue, which other threads use.
static struct
{
    ECSITasksEndThreadFunction EndThread;
    SDL_Mutex *lock;
    SDL_Condition *ready;
    ECSIWork *queue;       // stb_ds array, guarded by lock
    ECSPlugin *busy;       // stb_ds array of the plugins whose work runs now, one item for each, guarded by lock
    SDL_Condition *idle;   // work finished
    SDL_Thread **workers;  // stb_ds array
    bool stopping;         // guarded by lock
    SDL_AtomicInt stopped; // tasks that reach the main thread after this are dropped, because plugins may be gone
    SDL_AtomicU32 wakeEvent;

    // functions that other threads send to the main thread wait here until the loop runs them, at one step (DESIGN 3.3)
    SDL_Mutex *mainLock;
    SDL_Condition *mainReady;  // a task came to an empty mainQueue
    ECSIMainTask *mainQueue;   // stb_ds array, guarded by mainLock
    ECSIMainTask *mainRunning; // stb_ds array of the tasks that run now, swapped with mainQueue so both keep their room; main thread only
    SDL_AtomicInt mainCount;   // the tasks in mainQueue, read without the lock
} TASKS = {0};

/// @brief Wakes the main loop with an event that does nothing, so it makes a pass that runs the tasks.
static void ECSITasks_Wake(void)
{
    u32 type = SDL_GetAtomicU32(&TASKS.wakeEvent);

    if (type == 0)
    {
        u32 registered = SDL_RegisterEvents(1);
        type = SDL_CompareAndSwapAtomicU32(&TASKS.wakeEvent, 0, registered) ? registered : SDL_GetAtomicU32(&TASKS.wakeEvent);
    }

    SDL_Event event = {.type = type};
    SDL_PushEvent(&event);
}

/// @brief Runs a task on the main thread. A done function of a plugin disabled since then runs with dropped, so it frees its data while the
/// plugin's code is still loaded (ECSIPlugins_UnloadDisabled); another function of such a plugin is dropped.
static void ECSITasks_RunMainTask(const ECSIMainTask *task)
{
    if (SDL_GetAtomicInt(&TASKS.stopped))
    {
        return;
    }

    bool current = task->plugin == nullptr || ECSIPlugin_GetGeneration(task->plugin) == task->generation;

    if (!current && task->Done == nullptr)
    {
        return;
    }

    ECSICallback callback;
    ECSIPlugin_Enter(&callback, task->plugin, nullptr, current ? ECSICallbackType_Plugin : ECSICallbackType_Quiet);

    if (task->Done != nullptr)
    {
        task->Done(task->data, !current);
    }
    else
    {
        task->Function(task->data);
    }

    (void)ECSIPlugin_Leave(&callback);
}

/// @brief Frees a task that the main thread queued for itself and that never ran.
static void ECSITasks_FreeMainTask(void *data)
{
    SDL_free(data);
}

/// @brief Runs a task that the main thread queued for itself, after the current callback.
static void ECSITasks_DeliverMainTask(void *target, const ECSPanelEvent *event)
{
    (void)event;
    ECSITasks_RunMainTask(target);
    SDL_free(target);
}

/// @brief Sends a function to the main thread, for a plugin's background work or for anyone.
/// @param plugin The plugin whose work ends with the function, or nullptr; the function is dropped if that plugin is disabled first.
/// @param generation The plugin's load whose code the function is.
/// @param function What ECS_RunOnMainThread sent, or nullptr when done is given.
/// @param done The done function of background work that ran, or nullptr.
static SHUResult ECSITasks_Post(ECSPlugin plugin, u32 generation, ECSTaskFunction function, ECSTaskDoneFunction done, void *data)
{
    SDL_assert((function != nullptr) != (done != nullptr));

    ECSIMainTask task = {.plugin = plugin, .generation = generation, .Function = function, .Done = done, .data = data};

    // the main thread's own function runs after the caller's callback, with the queued events
    if (SDL_IsMainThread())
    {
        ECSIMainTask *copy = SDL_malloc(sizeof(ECSIMainTask));

        if (copy == nullptr)
        {
            return SHUResult_ErrAllocation;
        }

        *copy = task;
        ECSPanelEvent event = {0};
        ECSIEvents_Post(ECSITasks_DeliverMainTask, ECSITasks_FreeMainTask, copy, nullptr, &event);
        return SHUResult_Ok;
    }

    SDL_LockMutex(TASKS.mainLock);
    arrput(TASKS.mainQueue, task);
    bool first = SDL_AddAtomicInt(&TASKS.mainCount, 1) == 0;
    SDL_SignalCondition(TASKS.mainReady);
    SDL_UnlockMutex(TASKS.mainLock);

    // one wake is enough until the loop runs the queue
    if (first)
    {
        ECSITasks_Wake();
    }

    return SHUResult_Ok;
}

static int SDLCALL ECSITasks_Worker(void *unused)
{
    (void)unused;

    while (true)
    {
        SDL_LockMutex(TASKS.lock);

        while (!TASKS.stopping && arrlenu(TASKS.queue) == 0)
        {
            SDL_WaitCondition(TASKS.ready, TASKS.lock);
        }

        if (TASKS.stopping)
        {
            SDL_UnlockMutex(TASKS.lock);
            TASKS.EndThread();
            return 0;
        }

        ECSIWork work = TASKS.queue[0];
        arrdel(TASKS.queue, 0);
        arrput(TASKS.busy, work.plugin);
        SDL_UnlockMutex(TASKS.lock);

        ECSICallback callback;
        ECSIPlugin_Enter(&callback, work.plugin, nullptr, ECSICallbackType_Plugin);
        work.Work(work.data);
        (void)ECSIPlugin_Leave(&callback);

        if (work.Done != nullptr && ECSITasks_Post(work.plugin, work.generation, nullptr, work.Done, work.data))
        {
            SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "Background work of plugin '%s' finished, but its done function cannot be queued.", ECSIPlugin_GetName(work.plugin));
        }

        SDL_LockMutex(TASKS.lock);

        for (usz i = 0; i < arrlenu(TASKS.busy); i++)
        {
            if (TASKS.busy[i] == work.plugin)
            {
                arrdelswap(TASKS.busy, i);
                break;
            }
        }

        SDL_BroadcastCondition(TASKS.idle);
        SDL_UnlockMutex(TASKS.lock);
    }
}

/// @brief Starts the worker threads the first time background work comes. The caller holds the lock.
static SHUResult ECSITasks_StartWorkers(void)
{
    if (arrlenu(TASKS.workers) > 0)
    {
        return SHUResult_Ok;
    }

    int count = SDL_clamp(SDL_GetNumLogicalCPUCores() - 1, 1, OPENECS_MAX_WORKER_THREADS);

    for (int i = 0; i < count; i++)
    {
        SDL_Thread *worker = SDL_CreateThread(ECSITasks_Worker, "OpenECS worker", nullptr);

        if (worker != nullptr)
        {
            arrput(TASKS.workers, worker);
        }
    }

    return arrlenu(TASKS.workers) > 0 ? SHUResult_Ok : SHUResult_ErrInternal;
}

#pragma endregion Source Only

SHUResult ECSITasks_Initialize(ECSITasksEndThreadFunction EndThread)
{
    SDL_assert(EndThread != nullptr);

    TASKS.EndThread = EndThread;
    TASKS.lock = SDL_CreateMutex();
    TASKS.ready = SDL_CreateCondition();
    TASKS.idle = SDL_CreateCondition();
    TASKS.mainLock = SDL_CreateMutex();
    TASKS.mainReady = SDL_CreateCondition();
    bool made = TASKS.lock != nullptr && TASKS.ready != nullptr && TASKS.idle != nullptr && TASKS.mainLock != nullptr && TASKS.mainReady != nullptr;
    return made ? SHUResult_Ok : SHUResult_ErrAllocation;
}

void ECSITasks_RunMain(void)
{
    SDL_assert(SDL_IsMainThread());

    if (SDL_GetAtomicInt(&TASKS.mainCount) == 0)
    {
        return;
    }

    // the tasks that come while these run wait for the next pass
    SDL_LockMutex(TASKS.mainLock);
    ECSIMainTask *running = TASKS.mainQueue;
    TASKS.mainQueue = TASKS.mainRunning;
    SDL_SetAtomicInt(&TASKS.mainCount, 0);
    SDL_UnlockMutex(TASKS.mainLock);

    for (usz i = 0; i < arrlenu(running); i++)
    {
        ECSITasks_RunMainTask(&running[i]);
    }

    arrsetlen(running, 0);
    TASKS.mainRunning = running;
}

i32 ECSITasks_GetWait(void)
{
    return SDL_GetAtomicInt(&TASKS.mainCount) != 0 ? 0 : -1;
}

void ECSITasks_Wait(i32 milliseconds)
{
    SDL_assert(SDL_IsMainThread());

    SDL_LockMutex(TASKS.mainLock);

    if (arrlenu(TASKS.mainQueue) == 0)
    {
        (void)SDL_WaitConditionTimeout(TASKS.mainReady, TASKS.mainLock, milliseconds);
    }

    SDL_UnlockMutex(TASKS.mainLock);
}

/// @brief Takes the waiting work of a plugin, or of every plugin for nullptr, out of the queue; the caller holds the lock.
/// @return The work, an stb_ds array that the caller frees.
static ECSIWork *ECSITasks_TakeWaiting(ECSPlugin plugin)
{
    ECSIWork *taken = nullptr;

    for (usz i = 0; i < arrlenu(TASKS.queue);)
    {
        if (plugin == nullptr || TASKS.queue[i].plugin == plugin)
        {
            arrput(taken, TASKS.queue[i]);
            arrdel(TASKS.queue, i);
        }
        else
        {
            i++;
        }
    }

    return taken;
}

/// @brief Tells the done functions of work that never ran that it was dropped, so they free its data. Main thread only, while the plugins' code is loaded.
static void ECSITasks_FinishDropped(ECSIWork *dropped)
{
    for (usz i = 0; i < arrlenu(dropped); i++)
    {
        if (dropped[i].Done != nullptr)
        {
            // the plugin is being disabled already
            ECSICallback callback;
            ECSIPlugin_Enter(&callback, dropped[i].plugin, nullptr, ECSICallbackType_Quiet);
            dropped[i].Done(dropped[i].data, true);
            (void)ECSIPlugin_Leave(&callback);
        }
    }

    arrfree(dropped);
}

void ECSITasks_ForgetPlugin(ECSPlugin plugin)
{
    SDL_assert(plugin != nullptr);

    SDL_LockMutex(TASKS.lock);
    ECSIWork *dropped = ECSITasks_TakeWaiting(plugin);

    for (bool running = true; running;)
    {
        running = false;

        for (usz i = 0; i < arrlenu(TASKS.busy) && !running; i++)
        {
            running = TASKS.busy[i] == plugin;
        }

        if (running)
        {
            SDL_WaitCondition(TASKS.idle, TASKS.lock);
        }
    }

    SDL_UnlockMutex(TASKS.lock);
    ECSITasks_FinishDropped(dropped);

    // the done functions of its work that finished run now, before its Destroy; the queue keeps every other function
    SDL_LockMutex(TASKS.mainLock);
    ECSIMainTask *finished = nullptr;

    for (usz i = 0; i < arrlenu(TASKS.mainQueue);)
    {
        if (TASKS.mainQueue[i].plugin == plugin)
        {
            arrput(finished, TASKS.mainQueue[i]);
            arrdel(TASKS.mainQueue, i);
            (void)SDL_AddAtomicInt(&TASKS.mainCount, -1);
        }
        else
        {
            i++;
        }
    }

    SDL_UnlockMutex(TASKS.mainLock);

    for (usz i = 0; i < arrlenu(finished); i++)
    {
        ECSITasks_RunMainTask(&finished[i]);
    }

    arrfree(finished);
}

void ECSITasks_Stop(void)
{
    if (TASKS.lock == nullptr || TASKS.stopping)
    {
        return;
    }

    // running work finishes, waiting work is dropped, and each done function runs once
    SDL_LockMutex(TASKS.lock);
    TASKS.stopping = true;
    ECSIWork *dropped = ECSITasks_TakeWaiting(nullptr);
    SDL_BroadcastCondition(TASKS.ready);
    SDL_UnlockMutex(TASKS.lock);

    for (usz i = 0; i < arrlenu(TASKS.workers); i++)
    {
        SDL_WaitThread(TASKS.workers[i], nullptr);
    }

    ECSITasks_FinishDropped(dropped);

    // the done functions of the work that finished meanwhile run while the plugins' code is loaded
    ECSITasks_RunMain();
    arrfree(TASKS.workers);
}

void ECSITasks_End(void)
{
    if (TASKS.mainLock == nullptr || SDL_GetAtomicInt(&TASKS.stopped))
    {
        return;
    }

    ECSITasks_RunMain();
    SDL_SetAtomicInt(&TASKS.stopped, 1);
}

void ECSITasks_Terminate(void)
{
    ECSITasks_Stop();
    ECSITasks_End();
    arrfree(TASKS.queue);
    arrfree(TASKS.busy);
    arrfree(TASKS.mainQueue);
    arrfree(TASKS.mainRunning);
    SDL_DestroyCondition(TASKS.mainReady);
    SDL_DestroyMutex(TASKS.mainLock);
    TASKS.mainReady = nullptr;
    TASKS.mainLock = nullptr;
    SDL_DestroyCondition(TASKS.idle);
    SDL_DestroyCondition(TASKS.ready);
    SDL_DestroyMutex(TASKS.lock);
    TASKS.lock = nullptr;
    TASKS.ready = nullptr;
}

SHUResult ECS_RunInBackground(ECSPlugin plugin, ECSTaskFunction work, ECSTaskDoneFunction done, void *data)
{
    ECSILog_Check(plugin != nullptr, SHUResult_ErrAssertion);
    ECSILog_Check(work != nullptr, SHUResult_ErrAssertion);
    ECSILog_Check(TASKS.lock != nullptr, SHUResult_ErrAssertion);

    SDL_LockMutex(TASKS.lock);
    // work of a plugin that is being disabled would run after its code is unloaded
    SHUResult result = TASKS.stopping || !ECSIPlugin_TakesWork(plugin) ? SHUResult_ErrInternal : ECSITasks_StartWorkers();

    if (!result)
    {
        ECSIWork queued = {.plugin = plugin, .generation = ECSIPlugin_GetGeneration(plugin), .Work = work, .Done = done, .data = data};
        arrput(TASKS.queue, queued);
        SDL_SignalCondition(TASKS.ready);
    }

    SDL_UnlockMutex(TASKS.lock);
    return result;
}

SHUResult ECS_RunOnMainThread(ECSTaskFunction function, void *data)
{
    ECSILog_Check(function != nullptr, SHUResult_ErrAssertion);

    // on the main thread, the function is a plugin's whose callback sends it, such as its Destroy, so it is dropped once that plugin is disabled;
    // another thread's function waits in the core's queue, and a disabled plugin's code stays loaded until the queue ran (ECSIPlugins_UnloadDisabled)
    ECSPlugin plugin = SDL_IsMainThread() ? ECSIPlugin_GetCalling() : nullptr;
    return ECSITasks_Post(plugin, plugin != nullptr ? ECSIPlugin_GetGeneration(plugin) : 0, function, nullptr, data);
}

void ECSITasks_RunOnMainThread(ECSTaskFunction function, void *data)
{
    SDL_assert(function != nullptr);
    (void)ECSITasks_Post(nullptr, 0, function, nullptr, data);
}
