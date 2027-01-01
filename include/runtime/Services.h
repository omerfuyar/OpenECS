#pragma once

// Services: the function registry, signatures, and calls between C and Lua. The only module that calls libffi.

#include "base/Lua.h"
#include "runtime/Events.h"

#include "libffi/ffi.h"

#pragma region Declarations

/// @brief Type of a parameter or result in a signature.
typedef enum ECSIParameterType
{
    ECSIParameterType_Void = 0,
    ECSIParameterType_Bool,
    ECSIParameterType_Int,
    ECSIParameterType_Int64,
    ECSIParameterType_Float,
    ECSIParameterType_Double,
    ECSIParameterType_Color,
    ECSIParameterType_String,
    ECSIParameterType_Buffer,
    ECSIParameterType_Value,
    ECSIParameterType_Handle,
    ECSIParameterType_Callback,
    ECSIParameterType_Struct,
    ECSIParameterType_Count,
} ECSIParameterType;

/// @brief A registered type of handles.
typedef struct ECSIHandleType
{
    char *name;
    char *metatable;  // name of its metatable in the registry
    ECSPlugin plugin; // nullptr for the core
    ECSHandleDestroyFunction Destroy;
    char **methods;                      // stb_ds array: the names of its methods in Lua
    const struct ECSIFunction **targets; // stb_ds array: the function each method calls, in the same order
    bool kept;                           // its plugin went; it takes the type back when it registers it again
    int ctype;                           // registry reference of its FFI type, made when the first handle or wrapper needs it, or LUA_NOREF
    usz lent;                            // how many objects that Lua has handles of are only lent
} ECSIHandleType;

/// @brief A field of a struct type: one value, or a list of a fixed length.
typedef struct ECSIStructField
{
    char *name;                              // nullptr for the list that a list struct is
    ECSIParameterType type;                  // bool, int, int64, float, double, color or struct
    const struct ECSIStructType *structType; // structs: the field's type
    usz count;                               // 0 for one value; the length of a list
    usz offset;                              // in the C struct
} ECSIStructField;

/// @brief A registered struct type: plain data that crosses between C and Lua by value, a C struct in C and cdata of its own FFI type in Lua (10.11).
typedef struct ECSIStructType
{
    char *name;
    char *metatable;         // name of its table of methods in the registry, which its FFI type's metatable reads
    int ctype;               // registry reference of its FFI type, made when Lua first needs it; LUA_NOREF before
    ECSPlugin plugin;        // nullptr for the core
    ECSIStructField *fields; // stb_ds array, in the order of the C struct
    usz size;
    usz alignment;
    char **methods;                      // stb_ds array: the names of its methods in Lua
    const struct ECSIFunction **targets; // stb_ds array: the function each method calls, in the same order
    bool kept;                           // its plugin went; it takes the type back when it registers it again
} ECSIStructType;

/// @brief A parameter or result of a signature.
typedef struct ECSIParameter
{
    ECSIParameterType type;
    char *name;                     // the name the signature gives it, or nullptr; only for documentation
    bool out;                       // an output parameter: a pointer in C, an extra result in Lua
    bool keep;                      // a callback that stays valid after the call, until the function that took it releases it
    bool nullable;                  // a handle parameter that may be nil, nullptr in C: "handle<name>?"
    bool path;                      // a text that is a path, "string<path>"; only for what is outside the tool (DESIGN 10.12)
    ECSIHandleType *handle;         // handles: their type, which stays while the core runs, as handle types are never freed
    ECSIStructType *structType;     // structs: their type
    struct ECSISignature *callback; // callbacks: their signature, owned by the parameter
    struct ECSIFunction *spare;     // a callback that is not kept: the closure a finished call left, which the next call takes, so a call makes none
    char *luaType;                  // values: the Lua type that value<...> names for editors, or nullptr; only for documentation, as names are
    char *documentation;            // what the parameter or result is, from the function's description, or nullptr; only for documentation
} ECSIParameter;

/// @brief A parsed signature with its libffi call description.
typedef struct ECSISignature
{
    ECSIParameter result;
    ECSIParameter *parameters; // stb_ds array
    ffi_type **types;          // stb_ds array of the parameters' libffi types
    usz outCount;
    bool fails;     // its last parameter is "out string error": the function can fail, and gives nothing else then (DESIGN 10.8)
    bool tells;     // a callback's, whose last parameter is "string error": it tells that work ended, or why it failed (DESIGN 10.8)
    bool callbacks; // it takes a callback
    bool anchors;   // it gives C a handle, a string or a buffer, which Lua keeps alive until the function runs again
    ffi_cif cif;
    char *text; // the signature written the same way every time, such as "int(string, out float)"
} ECSISignature;

/// @brief A registered function.
typedef struct ECSIFunction
{
    char *name;
    char *description;
    ECSPlugin plugin;
    ECSISignature signature;
    ECSFunction pointer;
    struct
    {
        ECSPlugin key;
        int value;
    } *callers; // stb_ds hash map: for each plugin, the registry reference of the Lua function that calls it for that plugin, made when the plugin first asks for it
    struct
    {
        ECSPlugin key;
        struct ECSICaller *value;
    } *stubs;             // stb_ds hash map, for a Lua function that keeps callbacks: for each plugin whose C code asked for it, the code that calls it for that plugin
    ECSPlugin giver;      // a callback: the plugin that gave it, or nullptr if it is not known
    u32 generation;       // a callback that C gave to Lua: its giver's generation then; once the giver's differs, its code is gone and nothing runs
    u32 lender;           // a callback that C gave to Lua: the generation then of plugin, whose function lends it its name and its signature, which go with it
    bool borrows;         // it is such a callback
    bool inert;           // a callback whose giver was removed: C may still call it, and nothing runs
    bool kept;            // a callback that its function keeps, so it is called later, from any plugin's code
    int lua;              // registry reference of the Lua function, or LUA_NOREF for a C function
    int guarding;         // registry reference of what Lua code calls for a Lua function that keeps callbacks, which guards them (DESIGN 10.4), or LUA_NOREF until it is asked for
    bool direct;          // a core function that runs no Lua, which Lua calls through the FFI, as a handle's method
    int anchors;          // registry reference of a table that keeps the strings and buffers a Lua function last gave C
    ECSValue *result;     // the value a Lua function last returned to C, or nullptr
    ffi_closure *closure; // the code that C calls for a Lua function, or nullptr
} ECSIFunction;

/// @brief The setting that logs services' failures (DESIGN 10.8).
#define OPENECS_LOG_SERVICE_ERRORS "ecs.logServiceErrors"

/// @brief Prepares the table that gives each object one Lua handle, and registers the core's handle types ecs.panel and ecs.surface.
/// @return SHUResult_Ok, or SHUResult_ErrAllocation.
SHUWUR SHUResult ECSIServices_Initialize(void);

/// @brief Tells whether a function that Lua code keeps for another plugin runs nothing any more, as that plugin was disabled or reloaded, or failed.
/// @param state The Lua state.
/// @param index Where on the stack the function is.
bool ECSIServices_IsGone(lua_State *state, int index);

/// @brief Raises the Lua error of a core function that Lua called and that failed (DESIGN 1.4): out of memory raises as Lua's own allocations do; a misuse that the function noted stops the Lua code with its message; any other result is a misuse of the call, noted now.
/// @param state The state whose code called.
/// @param result The function's result, not SHUResult_Ok.
/// @param format printf-style format of the misuse, as lua_pushfstring takes it, for a result that the function did not note.
[[noreturn]] void ECSIServices_Raise(lua_State *state, SHUResult result, const char *format, ...);

/// @brief Notes the environment of a plugin's Lua code, the table on the top of the stack, which stays there: it tells whose code a callback is (DESIGN 9.6).
/// What the core makes for a plugin, such as the Lua function that calls another plugin's C function, has no such environment, so the core notes each.
void ECSIServices_NoteEnvironment(lua_State *state, ECSPlugin plugin);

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
/// It is called before ECSIPlugin_Leave, so a misuse in those functions costs what one in the Draw does.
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

/// @brief Removes every function a plugin registered.
/// @param plugin The plugin.
void ECSIServices_RemovePlugin(ECSPlugin plugin);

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

/// @brief Finds a registered function.
/// @param name Full name of the function.
/// @return The function, which lives until its plugin goes, or nullptr if none has the name.
ECSIFunction *ECSIServices_FindFunction(const char *name);

/// @brief Lists the functions that a plugin registered, sorted by their names.
/// @return A stb_ds array; free it with arrfree.
const ECSIFunction **ECSIServices_ListFunctions(ECSPlugin plugin);

/// @brief Lists the handle types that a plugin registered, in that order.
/// @return A stb_ds array; free it with arrfree.
const ECSIHandleType **ECSIServices_ListHandleTypes(ECSPlugin plugin);

/// @brief Lists the struct types that a plugin registered, in that order.
/// @return A stb_ds array; free it with arrfree.
const ECSIStructType **ECSIServices_ListStructTypes(ECSPlugin plugin);

/// @brief Gives a type's name in signatures, such as "int".
const char *ECSIServices_GetTypeName(ECSIParameterType type);

/// @brief Pushes a function as Lua calls it: a Lua function as it is, and a C function through libffi, which checks what it gets.
/// @param plugin The plugin that calls, to which the callbacks among the arguments belong, or nullptr.
void ECSIServices_PushCall(lua_State *state, const ECSIFunction *function, ECSPlugin plugin);

/// @brief Reads a struct of the type, or a table, at an index of the stack, into a struct's memory: a table's fields by their names, and a list's values
/// by their positions. Any table with the fields will do.
/// @param retField The name of the first field that is missing or of another type, or nullptr if the value is not a table.
/// @return false if the value is neither, or a field is missing or of another type.
bool ECSIStructs_Read(lua_State *state, int index, const ECSIStructType *type, void *retMemory, const char **retField);

/// @brief Pushes a struct's memory as a new table of its fields, which values and saved state hold (DESIGN 10.11).
void ECSIStructs_PushFields(lua_State *state, const ECSIStructType *type, const void *memory);

/// @brief Pushes a struct's memory as a new struct for Lua: cdata of its type's FFI type, with its methods and operators.
void ECSIStructs_Push(lua_State *state, ECSIStructType *type, const void *memory);

#pragma endregion Declarations
