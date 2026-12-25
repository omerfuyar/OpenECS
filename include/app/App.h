#pragma once

// App: start-up, the main loop and shutdown.

#include "OpenECS.h"

#pragma region Declarations

/// @brief What the command line asks for.
typedef struct ECSIArguments
{
    const char *preset;   // name or path of the preset
    const char *session;  // path of a session, or nullptr if the command line names none
    bool fresh;           // true to run with an empty temporary folder for OpenECS, removed at quit (DESIGN 13.6)
    bool headless;        // true to run without windows and panels (DESIGN 13.6)
    const char *call;     // an offered function to call in a headless run, or nullptr
    char **callArguments; // what the command line writes after its name
    usz callArgumentCount;
    bool services;           // print the functions that the tool offers in a headless run, and exit
    const char *test;        // path of a test to run, or nullptr
    const char *definitions; // folder to write the definition files of the plugins' functions into, or nullptr
    bool install;            // add the preset's tool to the system's launcher, and exit
    bool uninstall;          // remove the preset's tool from the system's launcher, and exit
    bool clean;              // remove everything OpenECS keeps on the computer, and exit
    bool yes;                // with clean, do not ask first
    bool version;            // print the version and exit
    bool help;               // print the options and exit
    char **files;            // the files to open, as the command line names them
    usz fileCount;
} ECSIArguments;

/// @brief Writes the plugin interface, and the definition files of every loaded plugin's functions (DESIGN 10.10). Call it after ECSIApp_Start, in place of ECSIApp_Run.
/// @param folder The folder to write into; it is made if it is missing.
/// @return SHUResult_Ok, or the first error; each is reported.
SHUWUR SHUResult ECSIApp_WriteDefinitions(const char *folder);

/// @brief Adds the preset's tool to the system's launcher, or removes it (DESIGN 13.9), without starting the tool. Call it in place of ECSIApp_Start.
/// @param arguments What the command line asks for: the preset, and install or uninstall.
/// @return The program's exit status: 0 if it worked, 1 otherwise; the reason is logged.
int ECSIApp_Install(const ECSIArguments *arguments);

/// @brief Removes everything that OpenECS keeps on the computer (DESIGN 13.6): its folder, with every tool's sessions, settings and data, the user's presets
/// and plugins and the log, and the tools' entries in the system's launcher. It asks first in a message box, unless arguments->yes. Call it in place of ECSIApp_Start.
/// @param arguments What the command line asks for.
/// @return The program's exit status: 0 if it worked or the user cancelled, 1 otherwise; the reason is logged.
int ECSIApp_Clean(const ECSIArguments *arguments);

/// @brief Starts every module, loads the plugins and builds the layout from the session or the preset. If a step fails, it tells the user and exits the program.
/// @param arguments What the command line asks for.
void ECSIApp_Start(const ECSIArguments *arguments);

/// @brief Runs the main loop until the user quits, the test finishes or the call that the command line asks for ends. With arguments->services, it only prints
/// the functions that the tool offers.
/// @return The program's exit status: 1 if a test or a call failed or did not finish, 2 if the call itself is wrong, 0 otherwise.
int ECSIApp_Run(void);

/// @brief What the program starts again from once it stops: the session or preset that ECSSession_Open or ECSSession_OpenPreset chose.
typedef struct ECSIRestart
{
    char *path;         // the file, or nullptr to exit; free it with SDL_free
    const char *option; // the command-line option that names it, "--session" or "--preset"
    bool fresh;         // true if the new one runs fresh too, as this one did
} ECSIRestart;

/// @brief Saves the session for the next start, then stops every module.
/// @return What the program starts again from.
ECSIRestart ECSIApp_Stop(void);

#pragma endregion Declarations
