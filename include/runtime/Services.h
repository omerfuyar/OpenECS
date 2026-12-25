#pragma once

// Services: the function registry, signatures, and calls between C and Lua. The only module that calls libffi.

#include "base/Lua.h"
#include "runtime/Events.h"

#pragma region Declarations

/// @brief The setting that logs services' failures (DESIGN 10.8).
#define OPENECS_LOG_SERVICE_ERRORS "ecs.logServiceErrors"

/// @brief Prepares the table that gives each object one Lua handle, and registers the core's handle types ecs.panel and ecs.surface.
/// @return SHUResult_Ok, or SHUResult_ErrAllocation.
SHUWUR SHUResult ECSIServices_Initialize(void);

/// @brief Raises the Lua error of a core function that Lua called and that failed (DESIGN 1.4): out of memory raises as Lua's own allocations do; a misuse that the function noted stops the Lua code with its message; any other result is a misuse of the call, noted now.
/// @param state The state whose code called.
/// @param result The function's result, not SHUResult_Ok.
/// @param format printf-style format of the misuse, as lua_pushfstring takes it, for a result that the function did not note.
[[noreturn]] void ECSIServices_Raise(lua_State *state, SHUResult result, const char *format, ...);

/// @brief Declares the services' setting, ecs.logServiceErrors, once settings are read.
/// @return SHUResult_Ok, or the error of the declaration.
SHUWUR SHUResult ECSIServices_DeclareSettings(void);

/// @brief Destroys the objects of every handle Lua still holds, before the plugins shut down (DESIGN 2.4).
void ECSIServices_DestroyHandles(void);

/// @brief Frees the calling thread's last failure, which ECS_Fail kept. A worker or pool thread calls it as it ends.
void ECSIServices_EndThread(void);

/// @brief Frees every registered function, handle type and kept callback, once the plugins have shut down, since their Destroy may still call functions.
void ECSIServices_Terminate(void);

/// @brief Destroys the objects of a plugin's handle types with their Destroy, as at exit, and makes their Lua handles invalid; for a plugin that is disabled.
void ECSIServices_DestroyHandlesOfPlugin(ECSPlugin plugin);

/// @brief Pushes the Lua handle of an object: the one Lua already has, or a new one.
/// @param type Name of the object's handle type.
/// @param object The object, or nullptr for nil. Nil is pushed too if the type is gone, because its plugin was removed.
void ECSIServices_PushHandle(const char *type, void *object);

/// @brief Reads a Lua handle of a type. Raises a Lua error if the value is not a handle of that type, or its object or type is gone.
/// @param index Index of the handle on the Lua stack.
/// @param type Name of the handle type. For the core's types it lives until exit, as a literal does, so its address finds the type again.
/// @return The object.
void *ECSIServices_CheckHandle(int index, const char *type);

/// @brief Ends a surface once its Draw returns: runs the functions given with ECSSurface_OnDrawn for it, then makes its Lua handle invalid.
/// @param surface The surface.
void ECSIServices_EndSurface(ECSSurface *surface);

/// @brief Pushes the metatable of a handle type, so the Bindings module can give its handles methods.
/// @param type Name of the handle type. Nil is pushed if the type is gone.
void ECSIServices_PushHandleMetatable(const char *type);

/// @brief Registers a handle type that a Lua plugin provides. Its objects are Lua values, which the core keeps until the handle is collected.
/// @param plugin The plugin.
/// @param name Name of the type; it starts with the plugin's name.
/// @return SHUResult_Ok, SHUResult_ErrBadData if the name is taken or not the plugin's, or SHUResult_ErrAllocation.
SHUWUR SHUResult ECSIServices_RegisterLuaHandleType(ECSPlugin plugin, const char *name);

/// @brief Pushes a new struct of a type made from the table at an index of the stack: its fields checked and copied, with the type's metatable. Raises a Lua error if the type is not registered, or a field is missing or of another type.
/// @param index Stack index of the table.
/// @param type Full name of the struct type.
void ECSIServices_PushStruct(int index, const char *type);

/// @brief Pushes a new handle of a type that a Lua plugin provides, standing for a Lua value. Raises a Lua error if the type is not the plugin's.
/// @param plugin The plugin that calls.
/// @param name Name of the handle type.
/// @param index Index of the Lua value on the stack.
void ECSIServices_PushLuaHandle(ECSPlugin plugin, const char *name, int index);

/// @brief Pushes the Lua value that a handle of a Lua plugin's type stands for. Raises a Lua error if the handle is not of the type, its object is gone, or the type is not the plugin's.
/// @param plugin The plugin that calls.
/// @param name Name of the handle type.
/// @param index Index of the handle on the stack.
void ECSIServices_PushLuaHandleValue(ECSPlugin plugin, const char *name, int index);

/// @brief Removes every function a plugin registered. The calls of those that are offered outside the tool end with an error.
/// @param plugin The plugin.
void ECSIServices_RemovePlugin(ECSPlugin plugin);

/// @brief Calls an offered function, as ECSService_CallOffered does.
/// @param plugin The plugin that calls, or nullptr for the core.
/// @return false if the call itself is wrong, so no function ran: none has the name, or the arguments are not its own. Done has got why then.
bool ECSIServices_CallOffered(ECSPlugin plugin, const char *name, const ECSValue *arguments, ECSServiceDoneFunction Done, void *data);

/// @brief Ends the calls of offered functions that a plugin made, before its Destroy: each gets an error. The plugin takes no more work then, so none starts.
/// @param plugin The plugin, or nullptr for every call, as the program exits.
void ECSIServices_EndCalls(ECSPlugin plugin);

/// @brief Registers one of the core's own functions, such as ecs.layout.maximize, so keys and plugins can call it.
/// @param name Name of the function. It starts with "ecs.".
/// @param function The function.
/// @param signature The function's signature.
/// @param description One line that says what the function does.
/// @return SHUResult_Ok, SHUResult_ErrBadData if the name or signature is invalid or the name is taken, or SHUResult_ErrAllocation.
SHUWUR SHUResult ECSIServices_RegisterCore(const char *name, ECSFunction function, const char *signature, const char *description);

/// @brief Pushes a Lua function that calls one of the core's functions through the FFI, for the methods of the core's handles. The function must run
/// no Lua, and checks its arguments with ECS_Check. No name finds it: it is not a service, and keys do not run it.
/// @param name Full name of the function, which errors name, such as "ecs.surface.fill".
/// @param function The function.
/// @param signature The function's signature.
/// @return SHUResult_Ok, SHUResult_ErrBadData if the signature is invalid, or SHUResult_ErrAllocation; nothing is pushed when it fails.
SHUWUR SHUResult ECSIServices_PushCoreMethod(const char *name, ECSFunction function, const char *signature);

/// @brief Whether a function can be bound to keys: it is registered, and its signature is void() or void(handle<ecs.panel>).
/// @param name Name of the function.
/// @return True if a key can run it.
bool ECSIServices_IsBindable(const char *name);

/// @brief Calls a function that a key is bound to. It takes no arguments, or the focused panel.
/// @param name Name of the function.
/// @param focus The focused panel, or nullptr.
/// @return SHUResult_Ok, SHUResult_ErrNotFound if no function has the name, or SHUResult_ErrBadData if its signature is neither void() nor void(handle<ecs.panel>). Errors are reported.
SHUResult ECSIServices_CallBound(const char *name, ECSPanel focus);

/// @brief Calls a function with Lua values, for a test. They are checked and passed as a Lua plugin's call passes them, and a callback among them belongs to no plugin.
/// @param state The state whose stack holds the values on top.
/// @param name Name of the function.
/// @param count Number of values on top of the stack, which the call takes.
/// @param retResults Gets the number of the function's results, which replace the values on the stack.
/// @return SHUResult_Ok; SHUResult_ErrNotFound if no function has the name, with nothing changed on the stack; or SHUResult_ErrBadData if the call raised an error, whose message replaces the values.
SHUResult ECSIServices_CallWithValues(lua_State *state, const char *name, int count, int *retResults);

/// @brief Calls the function that a preset names in open, with the path of a file. It reports a function that is missing or has another signature.
/// @param name Name of the function. Its signature must be void(string).
/// @param path The file's path.
/// @return SHUResult_Ok, SHUResult_ErrNotFound if no function has the name, or SHUResult_ErrBadData if its signature is another.
SHUResult ECSIServices_CallOpen(const char *name, const char *path);

/// @brief Lists the functions that a key can run (DESIGN 7.8): those whose signature is void() or void(handle<ecs.panel>), each a table of its name,
/// description, owner (its plugin's name, or "ecs") and panel, whether it takes the focused panel.
/// @param retList The value to fill with the list.
/// @return SHUResult_Ok, or SHUResult_ErrAllocation.
SHUWUR SHUResult ECSIServices_ListBindable(ECSValue *retList);

/// @brief A function that ECSIServices_ForEachCore calls with the name of one of the core's functions.
typedef void (*ECSIServicesCoreFunction)(const char *name, void *data);

/// @brief Calls a function with the name of each function the core registered, in the order they were registered.
/// @param function The function to call.
/// @param data Passed to it.
void ECSIServices_ForEachCore(ECSIServicesCoreFunction function, void *data);

/// @brief Gets a function's one-line description.
/// @param name Name of the function.
/// @return The description, or nullptr if no function has the name. Valid while the function is registered.
const char *ECSIServices_GetDescription(const char *name);

/// @brief Registers a Lua function of a plugin's service. C gets it as a function pointer: a libffi closure that converts the arguments, calls the Lua function in a protected call, and converts the result.
/// @param plugin The plugin that provides the function.
/// @param name Name of the function.
/// @param signature The function's signature.
/// @param description One line that says what the function does.
/// @return SHUResult_Ok with the Lua function on top of the stack popped, or an error of ECSService_RegisterFunction with the stack unchanged.
SHUWUR SHUResult ECSIServices_RegisterLua(ECSPlugin plugin, const char *name, const char *signature, const char *description);

/// @brief Pushes a Lua function that calls a registered function. A C function is called through libffi; a Lua function is pushed as it is.
/// @param plugin The plugin that asks. It may look up its own functions and those of the plugins its manifest depends on.
/// @param name Name of the function.
/// @param signature The signature the caller expects, or nullptr to take any.
/// @return SHUResult_Ok with the function pushed, or the error of ECSService_GetFunction with nothing pushed.
SHUWUR SHUResult ECSIServices_PushFunction(ECSPlugin plugin, const char *name, const char *signature);

/// @brief Pushes a table of every function a plugin registered, by local name, as require gives it.
/// @param plugin The plugin that asks. It may ask for itself and for the plugins its manifest depends on.
/// @param provider The plugin whose functions are pushed.
/// @return SHUResult_Ok with the table pushed, or SHUResult_ErrPrivileges or SHUResult_ErrAllocation with nothing pushed.
SHUWUR SHUResult ECSIServices_PushPlugin(ECSPlugin plugin, ECSPlugin provider);

/// @brief A file of the plugin interface: OpenECS.h, shu.h or ecs.lua. The build writes their bytes into the executable, so --definitions writes them
/// beside the definition files, and they always match the program (DESIGN 10.10).
typedef struct ECSIInterfaceFile
{
    const char *name; // the file's name, such as "OpenECS.h"
    const u8 *data;
    usz size;
} ECSIInterfaceFile;

/// @brief The files of the plugin interface, in the source file that the build writes.
extern const ECSIInterfaceFile ECSI_INTERFACE_FILES[];
extern const usz ECSI_INTERFACE_FILE_COUNT;

/// @brief Writes the files of the plugin interface: OpenECS.h, shu.h and ecs.lua (DESIGN 10.10).
/// @param folder The folder to write into, ending with a separator.
/// @return SHUResult_Ok, SHUResult_ErrFile if a file cannot be written, or SHUResult_ErrAllocation.
SHUWUR SHUResult ECSIServices_WriteInterface(const char *folder);

/// @brief Writes the definition files of a plugin's functions (DESIGN 10.10): NAME.lua for editors of Lua plugins, and NAME.h for plugins in C.
/// @param provider The plugin.
/// @param folder The folder to write into, ending with a separator.
/// @return SHUResult_Ok, SHUResult_ErrFile if a file cannot be written, or SHUResult_ErrAllocation.
SHUWUR SHUResult ECSIServices_WriteDefinitions(ECSPlugin provider, const char *folder);

#pragma endregion Declarations
