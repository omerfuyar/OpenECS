#include "app/App.h"
#include "base/Log.h"

#include "SDL3/SDL.h"

// starts main on Windows with the arguments in UTF-8, where the system gives them in its code page, which lacks most letters
#include "SDL3/SDL_main.h"

#include <stdio.h>

#if defined(SDL_PLATFORM_WINDOWS)
#include <stdlib.h>
#include <windows.h>
#else
#include <unistd.h>
#endif

#pragma region Source Only

/// @brief Preset used when the command line names none.
#define OPENECS_DEFAULT_PRESET "launcher"

/// @brief What --help prints, with the colours of its headings (H), options (O) and values (V), and the code that ends a colour (R).
#define OPENECS_USAGE(H, O, V, R)                                                                                                          \
    "Starts OpenECS with a preset or session, or the launcher if none is given.\n"                                                         \
    "Each " V "FILE" R " is passed to the preset's open function.\n"                                                                       \
    "\n" H "Usage:" R " OpenECS [" O "OPTION" R "...] [" V "FILE" R "...] [" O "--call" R " " V "FUNCTION" R " [" V "ARGUMENT" R "...]]\n" \
    "\n" H "Options:\n" R                                                                                                                  \
    "  " O "-p" R ", " O "--preset" R " " V "NAME" R "|" V "FILE" R "  Start from a preset name or file path. (default 'launcher')\n"      \
    "  " O "-s" R ", " O "--session" R " " V "FILE" R "      Open a saved tool session.\n"                                                 \
    "  " O "-f" R ", " O "--fresh" R "             Start fresh with an empty temporary data folder, deleted on exit.\n"                    \
    "  " O "-n" R ", " O "--headless" R "          Run without windows: the tool's services work, its panels are not made.\n"              \
    "  " O "-x" R ", " O "--call" R " " V "FUNCTION" R "     Call a function of the tool with the ARGUMENTs, print its result and exit.\n" \
    "  " O "-l" R ", " O "--services" R "          List the functions that --call can call, and exit.\n"                                   \
    "  " O "-t" R ", " O "--test" R " " V "FILE" R "         Run a test script and exit.\n"                                                \
    "  " O "-d" R ", " O "--definitions" R " " V "DIR" R "   Write plugin interface and definition files into " V "DIR" R " and exit.\n"   \
    "  " O "-i" R ", " O "--install" R "           Add the preset's tool to the system's launcher and exit.\n"                             \
    "  " O "-u" R ", " O "--uninstall" R "         Remove the preset's tool from the system's launcher and exit.\n"                        \
    "  " O "-c" R ", " O "--clean" R "             Remove all OpenECS user data on this computer (after confirming) and exit.\n"           \
    "  " O "-y" R ", " O "--yes" R "               Skip confirmation prompt for --clean.\n"                                                \
    "  " O "-v" R ", " O "--version" R "           Show version and exit.\n"                                                               \
    "  " O "-h" R ", " O "--help" R "              Show this help message and exit.\n"

/// @brief One option of the command line.
typedef struct ECSIOption
{
    const char *shortName;
    const char *longName;
    bool takesValue;
} ECSIOption;

/// @brief The options, in the order of ECSIOptionIndex.
static const ECSIOption OPENECS_OPTIONS[] = {
    {"-p", "--preset", true},
    {"-s", "--session", true},
    {"-f", "--fresh", false},
    {"-n", "--headless", false},
    {"-x", "--call", true},
    {"-l", "--services", false},
    {"-t", "--test", true},
    {"-d", "--definitions", true},
    {"-i", "--install", false},
    {"-u", "--uninstall", false},
    {"-c", "--clean", false},
    {"-y", "--yes", false},
    {"-v", "--version", false},
    {"-h", "--help", false},
};

typedef enum ECSIOptionIndex
{
    ECSIOptionIndex_Preset,
    ECSIOptionIndex_Session,
    ECSIOptionIndex_Fresh,
    ECSIOptionIndex_Headless,
    ECSIOptionIndex_Call,
    ECSIOptionIndex_Services,
    ECSIOptionIndex_Test,
    ECSIOptionIndex_Definitions,
    ECSIOptionIndex_Install,
    ECSIOptionIndex_Uninstall,
    ECSIOptionIndex_Clean,
    ECSIOptionIndex_Yes,
    ECSIOptionIndex_Version,
    ECSIOptionIndex_Help,
} ECSIOptionIndex;

/// @brief Prints the help to a stream, in colour when the stream shows colours.
static void ECSIMain_PrintUsage(FILE *stream)
{
    if (ECSILog_HasColors(stream))
    {
        fputs(OPENECS_USAGE("\x1b[1m", "\x1b[32m", "\x1b[36m", "\x1b[0m"), stream);
    }
    else
    {
        fputs(OPENECS_USAGE("", "", "", ""), stream);
    }
}

/// @brief Reads the options, and moves the files to the start of argv, over options already read.
/// @return false if an option is unknown or lacks its value; the reason and the help are printed.
static bool ECSIMain_ReadArguments(int argc, char **argv, ECSIArguments *retArguments)
{
    *retArguments = (ECSIArguments){.preset = OPENECS_DEFAULT_PRESET, .files = argv + 1};

    for (int i = 1; i < argc; i++)
    {
        // anything that does not start with a dash is a file
        if (argv[i][0] != '-')
        {
            retArguments->files[retArguments->fileCount++] = argv[i];
            continue;
        }

        usz option = SDL_arraysize(OPENECS_OPTIONS);

        for (usz j = 0; j < SDL_arraysize(OPENECS_OPTIONS); j++)
        {
            if (SDL_strcmp(argv[i], OPENECS_OPTIONS[j].shortName) == 0 || SDL_strcmp(argv[i], OPENECS_OPTIONS[j].longName) == 0)
            {
                option = j;
            }
        }

        if (option == SDL_arraysize(OPENECS_OPTIONS))
        {
            fprintf(stderr, "OpenECS: unknown option '%s'.\n\n", argv[i]);
            ECSIMain_PrintUsage(stderr);
            return false;
        }

        const char *value = nullptr;

        if (OPENECS_OPTIONS[option].takesValue)
        {
            if (i + 1 >= argc)
            {
                fprintf(stderr, "OpenECS: the option '%s' needs a value.\n\n", argv[i]);
                ECSIMain_PrintUsage(stderr);
                return false;
            }

            value = argv[++i];
        }

        switch ((ECSIOptionIndex)option)
        {
        case ECSIOptionIndex_Preset:
            retArguments->preset = value;
            break;
        case ECSIOptionIndex_Session:
            retArguments->session = value;
            break;
        case ECSIOptionIndex_Fresh:
            retArguments->fresh = true;
            break;
        case ECSIOptionIndex_Headless:
            retArguments->headless = true;
            break;
        case ECSIOptionIndex_Call:
            // all that follows is the function's, also what starts with a dash
            retArguments->call = value;
            retArguments->callArguments = argv + i + 1;
            retArguments->callArgumentCount = (usz)(argc - i - 1);
            return true;
        case ECSIOptionIndex_Services:
            retArguments->services = true;
            break;
        case ECSIOptionIndex_Test:
            retArguments->test = value;
            break;
        case ECSIOptionIndex_Definitions:
            retArguments->definitions = value;
            break;
        case ECSIOptionIndex_Install:
            retArguments->install = true;
            break;
        case ECSIOptionIndex_Uninstall:
            retArguments->uninstall = true;
            break;
        case ECSIOptionIndex_Clean:
            retArguments->clean = true;
            break;
        case ECSIOptionIndex_Yes:
            retArguments->yes = true;
            break;
        case ECSIOptionIndex_Version:
            retArguments->version = true;
            break;
        case ECSIOptionIndex_Help:
            retArguments->help = true;
            break;
        }
    }

    return true;
}

#if defined(SDL_PLATFORM_WINDOWS)
/// @brief A Windows build other than Debug has no console of its own (DESIGN 14.4). Started from a console, its output and its errors go to that console, each unless it goes somewhere already, such as a file or a pipe.
static void ECSIMain_AttachConsole(void)
{
    // asked before the console is there, which may give the handles that are missing
    bool output = GetStdHandle(STD_OUTPUT_HANDLE) == nullptr;
    bool errors = GetStdHandle(STD_ERROR_HANDLE) == nullptr;

    if ((!output && !errors) || !AttachConsole(ATTACH_PARENT_PROCESS))
    {
        return;
    }

    if (output)
    {
        (void)freopen("CONOUT$", "w", stdout);
    }

    if (errors)
    {
        (void)freopen("CONOUT$", "w", stderr);
    }
}

/// @brief Gives the path of this program in UTF-8, as SDL takes it, or nullptr. Free it with SDL_free.
static char *ECSIMain_GetProgramPath(void)
{
    // Windows cuts a path that does not fit, and gives the buffer's size then
    WCHAR path[32768];
    DWORD length = GetModuleFileNameW(nullptr, path, SDL_arraysize(path));
    return length == 0 || length == SDL_arraysize(path) ? nullptr : SDL_iconv_string("UTF-8", "UTF-16LE", (const char *)path, ((size_t)length + 1) * sizeof(WCHAR));
}
#endif

#pragma endregion Source Only

int main(int argc, char **argv)
{
#if defined(SDL_PLATFORM_WINDOWS)
    ECSIMain_AttachConsole();
#endif
    ECSILog_Initialize();
    ECSIArguments arguments;

    if (!ECSIMain_ReadArguments(argc, argv, &arguments))
    {
        return 2;
    }

    if (arguments.version)
    {
        printf("OpenECS %s, plugin API %d\n", OPENECS_VERSION, OPENECS_API_VERSION);
        return 0;
    }

    if (arguments.help)
    {
        ECSIMain_PrintUsage(stdout);
        return 0;
    }

    if (arguments.clean)
    {
        return ECSIApp_Clean(&arguments);
    }

    if (arguments.install || arguments.uninstall)
    {
        return ECSIApp_Install(&arguments);
    }

    ECSIApp_Start(&arguments);
    int status = arguments.definitions != nullptr ? (ECSIApp_WriteDefinitions(arguments.definitions) ? 1 : 0) : ECSIApp_Run();
    ECSIRestart restart = ECSIApp_Stop();

    // a session or preset opened while OpenECS ran starts a new OpenECS in place of this one; SDL can start a process but not replace one
    if (restart.path != nullptr)
    {
#if defined(SDL_PLATFORM_WINDOWS)
        // Windows cannot replace a process either, so the new one starts and this one ends; SDL quotes its arguments for the command line
        char *program = ECSIMain_GetProgramPath();
        SDL_Process *process = program == nullptr ? nullptr : SDL_CreateProcess((const char *[]){program, restart.option, restart.path, restart.fresh ? "--fresh" : nullptr, nullptr}, false);
        SDL_free(program);

        if (process != nullptr)
        {
            SDL_DestroyProcess(process);
            SDL_free(restart.path);
            return status;
        }
#else
        execv("/proc/self/exe", (char *[]){argv[0], (char *)restart.option, restart.path, restart.fresh ? "--fresh" : nullptr, nullptr});
#endif
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "Cannot start again from '%s'.", restart.path);
        SDL_free(restart.path);
        return 1;
    }

    return status;
}
