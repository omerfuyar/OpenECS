#include "base/Lua.h"

#include "base/Paths.h"

#include "lua/compat-5.3.h"
#include "lua/luajit.h"

#include "SDL3/SDL.h"
#include "stb/stbSDL3.h"

#if !defined(SDL_PLATFORM_WINDOWS)
#include <signal.h>
#include <sys/time.h>
#endif

#pragma region Source Only

static struct
{
    lua_State *state;
    int fileWriter;                       // registry reference of the function that writes a data file
    int lineWriter;                       // and of the one that writes a value on one line
    int isInt64;                          // registry reference of the function that tells LuaJIT's 64-bit integer cdata
    ECSILuaReadHandleFunction ReadHandle; // set by the Services module
    ECSILuaPushHandleFunction PushHandle;
    ECSILuaPushStructFieldsFunction PushStructFields;
    ECSILuaSampleFunction Sample; // while LuaJIT's profiler samples the core's state
    ECSILuaMisuseFunction Misuse;
    void *ffiCall; // the function that a Lua wrapper calls through the FFI, or nullptr
} LUA = {0};

/// @brief File-level state of each thread.
static thread_local struct
{
    lua_State *caller; // the Lua state whose code calls C on this thread, or nullptr
} LUA_THREAD = {0};

/// @brief The writers of data. Each takes a value as ECSILua_PushOrderedValue pushes it: the first returns the Lua source of a file that returns the value,
/// and the second the value alone, on one line. Without an indent, write keeps to its line.
static const char OPENECS_LUA_WRITERS[] =
    "local format, concat = string.format, table.concat\n"
    "local keywords = {}\n"
    "for word in ('and break const continue do else elseif end false for function global goto if in local nil not or repeat return then true until while'):gmatch('%a+') do keywords[word] = true end\n"
    "local function number(n)\n"
    "  if n % 1 == 0 and n > -2^63 and n < 2^63 then return format('%d', n) end\n"
    "  if n ~= n or n == math.huge or n == -math.huge then return format('%q', n) end\n"
    "  local text = format('%.15g', n)\n"
    "  if tonumber(text) ~= n then text = format('%.17g', n) end\n"
    "  if not text:find('[%.eEn]') then text = text .. '.0' end\n"
    "  return text\n"
    "end\n"
    "local function quote(text, indent)\n"
    "  local quoted = format('%q', text)\n"
    "  return indent and quoted or (quoted:gsub('\\\\\\n', '\\\\n'))\n"
    "end\n"
    "local function key(name, indent)\n"
    "  if name:match('^[%a_][%w_]*$') and not keywords[name] then return name end\n"
    "  return '[' .. quote(name, indent) .. ']'\n"
    "end\n"
    "local function write(value, indent, out)\n"
    "  local kind = type(value)\n"
    "  if kind == 'table' then\n"
    "    if value.items.n == 0 and #value.fields == 0 then out[#out + 1] = '{}' return end\n"
    "    local inner = indent and indent .. '  '\n"
    "    local first, next = indent and '{\\n' .. inner or '{ ', indent and ',\\n' .. inner or ', '\n"
    "    for i = 1, #value.fields, 2 do\n"
    "      out[#out + 1] = (i == 1 and first or next) .. key(value.fields[i], indent) .. ' = '\n"
    "      write(value.fields[i + 1], inner, out)\n"
    "    end\n"
    "    for i = 1, value.items.n do\n"
    "      out[#out + 1] = i == 1 and #value.fields == 0 and first or next\n"
    "      write(value.items[i], inner, out)\n"
    "    end\n"
    "    out[#out + 1] = indent and ',\\n' .. indent .. '}' or ' }'\n"
    "  elseif kind == 'string' then out[#out + 1] = quote(value, indent)\n"
    "  elseif kind == 'number' then out[#out + 1] = number(value)\n"
    "  else out[#out + 1] = tostring(value) end\n"
    "end\n"
    "return function(value)\n"
    "  local out = { '-- written by OpenECS\\nreturn ' }\n"
    "  write(value, '', out)\n"
    "  out[#out + 1] = '\\n'\n"
    "  return concat(out)\n"
    "end, function(value)\n"
    "  local out = {}\n"
    "  write(value, nil, out)\n"
    "  return concat(out)\n"
    "end\n";

/// @brief A function that tells whether a value is a 64-bit integer cdata of LuaJIT's FFI, which only the FFI tells apart from other cdata.
static const char OPENECS_LUA_IS_INT64[] =
    "local ffi = require('ffi')\n"
    "local signed, unsigned = ffi.typeof('int64_t'), ffi.typeof('uint64_t')\n"
    "return function(value) return ffi.istype(signed, value) or ffi.istype(unsigned, value) end\n";

/// @brief Deepest nesting of tables that converts to a value; deeper tables are most likely cycles.
#define OPENECS_MAX_VALUE_DEPTH 64

/// @brief The traces that LuaJIT's compiler keeps, and the kilobytes of machine code that they may take, for every plugin of a tool (DESIGN 9.6).
#define OPENECS_LUA_MAX_TRACES "20000"
#define OPENECS_LUA_MAX_MACHINE_CODE "32768"

/// @brief Names of the globals that data files may use: Lua's basic functions, and a few of its libraries.
static const char *const OPENECS_LUA_DATA_GLOBALS[] = {
    "assert", "error", "ipairs", "next", "pairs", "pcall", "rawequal", "rawget", "rawlen", "rawset", "select", "tonumber",
    "tostring", "type", "xpcall", "getmetatable", "setmetatable", "string", "table", "math", "utf8"};

/// @brief Pushes the environment in which data files run: basic functions and a few libraries, without access to the core.
static void ECSILua_PushDataEnvironment(void)
{
    lua_State *state = LUA.state;
    lua_newtable(state);

    for (usz i = 0; i < SDL_arraysize(OPENECS_LUA_DATA_GLOBALS); i++)
    {
        lua_getglobal(state, OPENECS_LUA_DATA_GLOBALS[i]);
        lua_setfield(state, -2, OPENECS_LUA_DATA_GLOBALS[i]);
    }
}

/// @brief Loads a Lua file as a function under a name as Lua takes it: "@canvas/init.lua", or "=" for none.
/// @return Whether it is loaded; if not, the stack gets why instead.
static bool ECSILua_LoadNamed(lua_State *state, const char *path, const char *name)
{
    usz size = 0;
    char *code = SDL_LoadFile(path, &size);

    if (code == nullptr)
    {
        lua_pushstring(state, SDL_GetError());
        return false;
    }

    int status = luaL_loadbufferx(state, code, size, name, "t");
    SDL_free(code);
    return status == LUA_OK;
}

/// @brief Logs the error on top of the stack, of a data file: the file's path, then the line that an error in its code starts with.
static void ECSILua_LogDataError(lua_State *state, const char *path)
{
    const char *message = lua_tostring(state, -1);
    message = message == nullptr ? "it raised an error that is no text" : message;
    SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "Cannot read %s%s%s", path, message[0] == ':' ? "" : ": ", message);
}

static int ECSILua_CompareTexts(const void *first, const void *second)
{
    return SDL_strcmp(*(const char *const *)first, *(const char *const *)second);
}

/// @brief Copies the Lua value at an index of the stack into a value. Named fields are added in the order of their names, so the same table always gives the same value.
/// @param handles Whether handles stay handles: in the core's state only, and not in a data file, where a handle is skipped.
static SHUResult ECSILua_ToValue(lua_State *state, int index, ECSValue *retValue, bool handles, u32 depth)
{
    index = lua_absindex(state, index);

    switch (lua_type(state, index))
    {
    // a missing argument is nil, so optional values may be left out
    case LUA_TNONE:
    case LUA_TNIL:
        ECSValue_SetNil(retValue);
        return SHUResult_Ok;
    case LUA_TBOOLEAN:
        ECSValue_SetBool(retValue, lua_toboolean(state, index));
        return SHUResult_Ok;
    case LUA_TNUMBER:
        if (lua_isinteger(state, index))
        {
            ECSValue_SetInteger(retValue, (i64)lua_tointeger(state, index));
        }
        else
        {
            ECSValue_SetNumber(retValue, (f64)lua_tonumber(state, index));
        }

        return SHUResult_Ok;
    case LUA_TSTRING:
    {
        // a string with a zero byte is bytes, which a C string cannot hold
        usz length = 0;
        const char *text = lua_tolstring(state, index, &length);
        return SDL_strlen(text) == length ? ECSValue_SetString(retValue, text) : ECSValue_SetBuffer(retValue, (SHUSliceView){.data = text, .size = length});
    }
    case LUA_TUSERDATA:
    case OPENECS_LUA_TCDATA:
    {
        const char *type = nullptr;
        void *object = nullptr;

        // the value keeps the handle itself, so the handle it gives back is gone once its object is, and the object lives while the value does
        if (handles && LUA.ReadHandle != nullptr && LUA.ReadHandle(index, &type, &object))
        {
            void *const *handle = lua_topointer(state, index);
            lua_pushvalue(state, index);
            return ECSIValue_SetLuaHandle(retValue, type, object, luaL_ref(state, LUA_REGISTRYINDEX), handle);
        }

        // a struct is the table of its fields (DESIGN 10.11); struct types are the core's state's
        if (state == LUA.state && LUA.PushStructFields != nullptr && LUA.PushStructFields(index))
        {
            SHUResult result = ECSILua_ToValue(state, -1, retValue, handles, depth);
            lua_pop(state, 1);
            return result;
        }

        // a string.buffer's or an FFI array's bytes are a buffer, as an argument's are (DESIGN 10.7)
        usz length = 0;
        const char *bytes = ECSILua_ToBytes(state, index, &length, nullptr);

        if (bytes != nullptr)
        {
            return ECSValue_SetBuffer(retValue, (SHUSliceView){.data = bytes, .size = length});
        }

        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, handles ? "A userdata or cdata that is not a handle, or whose object is gone, is not data; it is skipped." : "A handle, userdata or cdata is not data that a file holds; it is skipped.");
        ECSValue_SetNil(retValue);
        return SHUResult_Ok;
    }
    case LUA_TTABLE:
        break;
    default:
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "A %s is not data; it is skipped.", luaL_typename(state, index));
        ECSValue_SetNil(retValue);
        return SHUResult_Ok;
    }

    if (depth == OPENECS_MAX_VALUE_DEPTH)
    {
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "Tables are nested more than %d deep, or hold themselves.", OPENECS_MAX_VALUE_DEPTH);
        return SHUResult_ErrBadData;
    }

    ECSValue_SetTable(retValue);
    usz count = (usz)lua_rawlen(state, index);

    for (usz i = 1; i <= count; i++)
    {
        ECSValue *item = nullptr;
        SHU_ReturnResult(ECSValue_AddListItem(retValue, &item));

        lua_rawgeti(state, index, (int)i);
        SHUResult result = ECSILua_ToValue(state, -1, item, handles, depth + 1);
        lua_pop(state, 1);
        SHU_ReturnResult(result);
    }

    // the names stay alive in the table while it is on the stack
    const char **names = nullptr;
    lua_pushnil(state);

    while (lua_next(state, index) != 0)
    {
        // lua_tostring would change a number key in place and break lua_next, so check the types first
        if (lua_type(state, -2) == LUA_TSTRING)
        {
            arrput(names, lua_tostring(state, -2));
        }
        else if (!lua_isinteger(state, -2) || lua_tointeger(state, -2) < 1 || (usz)lua_tointeger(state, -2) > count)
        {
            SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "A table key that is not a text or a list position is skipped.");
        }

        lua_pop(state, 1);
    }

    SDL_qsort(names, arrlenu(names), sizeof(*names), ECSILua_CompareTexts);
    SHUResult result = SHUResult_Ok;

    for (usz i = 0; i < arrlenu(names) && !result; i++)
    {
        ECSValue *field = nullptr;
        result = ECSValue_SetTableField(retValue, names[i], &field);

        if (!result)
        {
            lua_pushstring(state, names[i]);
            lua_rawget(state, index);
            result = ECSILua_ToValue(state, -1, field, handles, depth + 1);
            lua_pop(state, 1);
        }
    }

    arrfree(names);
    return result;
}

/// @brief Pushes a value that is neither a table nor a handle.
/// @return false for a table or a handle, which the caller pushes; nothing is pushed then.
static bool ECSILua_PushScalar(lua_State *state, const ECSValue *value)
{
    switch (ECSValue_GetType(value))
    {
    case ECSValueType_Nil:
        lua_pushnil(state);
        return true;
    case ECSValueType_Bool:
        lua_pushboolean(state, ECSValue_GetBool(value, false));
        return true;
    case ECSValueType_Integer:
        lua_pushinteger(state, (lua_Integer)ECSValue_GetInteger(value, 0));
        return true;
    case ECSValueType_Number:
        lua_pushnumber(state, (lua_Number)ECSValue_GetNumber(value, 0.0));
        return true;
    case ECSValueType_String:
        lua_pushstring(state, ECSValue_GetString(value, ""));
        return true;
    case ECSValueType_Buffer:
    {
        SHUSlice bytes = ECSValue_GetBuffer(value, (SHUSlice){0});
        lua_pushlstring(state, bytes.data, bytes.size);
        return true;
    }
    case ECSValueType_Handle:
    case ECSValueType_Table:
        return false;
    }

    return false;
}

/// @brief Pushes a value for the writer, keeping the order of named fields: a table becomes { items = { n = count, ... }, fields = { name, value, ... } }.
static void ECSILua_PushOrderedField(const char *name, const ECSValue *field, void *userData);

static void ECSILua_PushOrderedValue(const ECSValue *value)
{
    lua_State *state = LUA.state;
    luaL_checkstack(state, 4, "a value is nested too deeply");

    if (ECSILua_PushScalar(state, value))
    {
        return;
    }

    // a file holds only data, so a handle is left out
    if (ECSValue_GetType(value) == ECSValueType_Handle)
    {
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "A handle is not data that a file can hold; it is left out.");
        lua_pushnil(state);
        return;
    }

    usz count = ECSValue_GetListCount(value);
    lua_createtable(state, 0, 2);
    lua_createtable(state, (int)SDL_min(count, (usz)SDL_MAX_SINT32), 1);

    for (usz i = 0; i < count; i++)
    {
        ECSILua_PushOrderedValue(ECSValue_GetListItem(value, i));
        lua_rawseti(state, -2, (int)i + 1);
    }

    lua_pushinteger(state, (lua_Integer)count);
    lua_setfield(state, -2, "n");
    lua_setfield(state, -2, "items");

    lua_newtable(state);
    ECSIValue_TableForEachField(value, ECSILua_PushOrderedField, nullptr);
    lua_setfield(state, -2, "fields");
}

static void ECSILua_PushOrderedField(const char *name, const ECSValue *field, void *userData)
{
    (void)userData;
    lua_State *state = LUA.state;
    int length = (int)lua_rawlen(state, -1);

    // a field that is a handle is left out with its name, so the names and values after it keep their places
    if (ECSValue_GetType(field) == ECSValueType_Handle)
    {
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "A handle is not data that a file can hold; the field '%s' is left out.", name);
        return;
    }

    lua_pushstring(state, name);
    lua_rawseti(state, -2, length + 1);
    ECSILua_PushOrderedValue(field);
    lua_rawseti(state, -2, length + 2);
}

/// @brief Adds a stack trace to the message of an error raised in a protected call.
static int ECSILua_Traceback(lua_State *state)
{
    luaL_traceback(state, state, luaL_tolstring(state, 1, nullptr), 1);
    return 1;
}

/// @brief Runs a writer, whose registry reference comes second, on the value given as a light userdata, inside a protected call, so pushing the value cannot fail outside one.
static int ECSILua_WriteProtected(lua_State *state)
{
    const ECSValue *value = lua_touserdata(state, 1);

    lua_rawgeti(state, LUA_REGISTRYINDEX, (int)lua_tointeger(state, 2));
    ECSILua_PushOrderedValue(value);
    lua_call(state, 1, 1);
    return 1;
}

/// @brief Pushes a value's Lua source, or the message of the error that a writer raised.
/// @param writer Registry reference of the writer.
static bool ECSILua_PushWritten(const ECSValue *value, int writer)
{
    lua_State *state = LUA.state;
    lua_pushcfunction(state, ECSILua_WriteProtected);
    lua_pushlightuserdata(state, (void *)value);
    lua_pushinteger(state, writer);
    return lua_pcall(state, 2, 1, 0) == LUA_OK;
}

/// @brief Logs an error raised outside a protected call. Lua aborts the program after it.
static int ECSILua_Panic(lua_State *state)
{
    const char *message = lua_tostring(state, -1);
    SDL_LogCritical(SDL_LOG_CATEGORY_APPLICATION, "Lua error outside a protected call: %s", message == nullptr ? "?" : message);
    return 0;
}

// lua-compat-5.3's utf8 library, which lutf8lib.c names so beside LuaJIT's own libraries
int luaopen_compat53_utf8(lua_State *state);

/// @brief Opens every library for a state: LuaJIT's, with bit, ffi and jit, and utf8 from lua-compat-5.3. require finds LuaJIT's jit modules, such as jit.p,
/// in the program's folder, where the build puts them. The compiler keeps the traces of every plugin of a tool (DESIGN 9.6).
static void ECSILua_OpenLibraries(lua_State *state)
{
    luaL_openlibs(state);
    luaL_requiref(state, "utf8", luaopen_compat53_utf8, 1);
    lua_pop(state, 1);

    // LuaJIT's 1000 traces and 2 MB of machine code hold one program's hot code, not a tool's many plugins: when they fill, LuaJIT throws
    // away every trace and compiles them all again, over and over. Its machine code takes memory as it grows, 64 KB at a time
    lua_getglobal(state, "jit");
    lua_getfield(state, -1, "opt");
    lua_getfield(state, -1, "start");
    lua_pushstring(state, "maxtrace=" OPENECS_LUA_MAX_TRACES);
    lua_pushstring(state, "maxmcode=" OPENECS_LUA_MAX_MACHINE_CODE);

    if (lua_pcall(state, 2, 0, 0) != LUA_OK)
    {
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "LuaJIT's compiler keeps its own limits: %s", lua_tostring(state, -1));
        lua_pop(state, 1);
    }

    lua_pop(state, 2);

    lua_getglobal(state, "package");
    lua_pushfstring(state, "%s?.lua;", SDL_GetBasePath());
    lua_getfield(state, -2, "path");
    lua_concat(state, 2);
    lua_setfield(state, -2, "path");
    lua_pop(state, 1);
}

/// @brief Takes another reference to a Lua handle that a value keeps.
static int ECSILua_KeepHandle(int reference)
{
    lua_rawgeti(LUA.state, LUA_REGISTRYINDEX, reference);
    return luaL_ref(LUA.state, LUA_REGISTRYINDEX);
}

static void ECSILua_DropHandle(int reference)
{
    luaL_unref(LUA.state, LUA_REGISTRYINDEX, reference);
}

static void ECSILua_Push(lua_State *state, const ECSValue *value);

static void ECSILua_PushField(const char *name, const ECSValue *field, void *userData)
{
    lua_State *state = userData;
    ECSILua_Push(state, field);
    lua_setfield(state, -2, name);
}

/// @brief Pushes a value onto a Lua stack. A handle becomes nil on a state other than the core's, which owns handles.
static void ECSILua_Push(lua_State *state, const ECSValue *value)
{
    luaL_checkstack(state, 3, "a value is nested too deeply");

    if (ECSILua_PushScalar(state, value))
    {
        return;
    }

    if (ECSValue_GetType(value) == ECSValueType_Handle)
    {
        const char *type = ECSIValue_GetHandleType(value);

        if (state != LUA.state)
        {
            lua_pushnil(state);
        }
        else if (ECSIValue_GetLuaHandle(value) != 0)
        {
            lua_rawgeti(state, LUA_REGISTRYINDEX, ECSIValue_GetLuaHandle(value));
        }
        else if (LUA.PushHandle != nullptr)
        {
            LUA.PushHandle(type, ECSValue_GetHandle(value, type), ECSIValue_IsLent(value));
        }
        else
        {
            lua_pushnil(state);
        }

        return;
    }

    usz count = ECSValue_GetListCount(value);
    lua_createtable(state, (int)SDL_min(count, (usz)SDL_MAX_SINT32), 0);

    for (usz i = 0; i < count; i++)
    {
        ECSILua_Push(state, ECSValue_GetListItem(value, i));
        lua_rawseti(state, -2, (int)i + 1);
    }

    ECSIValue_TableForEachField(value, ECSILua_PushField, state);
}

#pragma endregion Source Only

SHUResult ECSILua_Initialize(void)
{
    LUA.state = luaL_newstate();

    if (LUA.state == nullptr)
    {
        return SHUResult_ErrAllocation;
    }

    lua_atpanic(LUA.state, ECSILua_Panic);

    // every library is open for plugins; data files see only a few, through their own environment
    ECSILua_OpenLibraries(LUA.state);

    if (luaL_loadbufferx(LUA.state, OPENECS_LUA_WRITERS, sizeof(OPENECS_LUA_WRITERS) - 1, "=writer", "t") != LUA_OK || lua_pcall(LUA.state, 0, 2, 0) != LUA_OK)
    {
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "The writers of data do not load: %s", lua_tostring(LUA.state, -1));
        return SHUResult_ErrInternal;
    }

    LUA.lineWriter = luaL_ref(LUA.state, LUA_REGISTRYINDEX);
    LUA.fileWriter = luaL_ref(LUA.state, LUA_REGISTRYINDEX);

    if (luaL_loadbufferx(LUA.state, OPENECS_LUA_IS_INT64, sizeof(OPENECS_LUA_IS_INT64) - 1, "=int64", "t") != LUA_OK || lua_pcall(LUA.state, 0, 1, 0) != LUA_OK)
    {
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "The test of 64-bit integers does not load: %s", lua_tostring(LUA.state, -1));
        return SHUResult_ErrInternal;
    }

    LUA.isInt64 = luaL_ref(LUA.state, LUA_REGISTRYINDEX);
    ECSIValue_SetLuaFunctions(ECSILua_KeepHandle, ECSILua_DropHandle);
    return SHUResult_Ok;
}

/// @brief LuaJIT's profiler's callback, which runs on the main thread when the VM can stop: it names the Lua function that ran.
static void ECSILua_Sample(void *data, lua_State *state, int samples, int vmstate)
{
    (void)data;

    // a sample in C code is that C's plugin's time
    if (vmstate == 'C' || LUA.Sample == nullptr)
    {
        return;
    }

    size_t length = 0;
    const char *function = luaJIT_profile_dumpstack(state, "pF", 1, &length);
    LUA.Sample(function, length, samples);
}

/// @brief Stops LuaJIT's profiler. On POSIX its timer is SIGPROF, and luaJIT_profile_stop forgets its state before it stops the timer, so
/// a signal that comes between them reads that state through NULL. So the timer is stopped first, and a signal still pending is
/// discarded by ignoring SIGPROF, before LuaJIT stops; LuaJIT then puts back the handler that was there before it started.
static void ECSILua_StopProfile(void)
{
#if !defined(SDL_PLATFORM_WINDOWS)
    struct itimerval stopped = {0};
    setitimer(ITIMER_PROF, &stopped, nullptr);
    signal(SIGPROF, SIG_IGN);
#endif

    luaJIT_profile_stop(LUA.state);
}

void ECSILua_SetSampling(ECSILuaSampleFunction Sample)
{
    SDL_assert(LUA.state != nullptr);

    if (LUA.Sample != nullptr)
    {
        ECSILua_StopProfile();
    }

    LUA.Sample = Sample;

    if (Sample != nullptr)
    {
        luaJIT_profile_start(LUA.state, "fi1", ECSILua_Sample, nullptr);
    }
}

void ECSILua_Terminate(void)
{
    // a value that outlives the state lets go of no handle
    ECSIValue_SetLuaFunctions(nullptr, nullptr);

    if (LUA.Sample != nullptr)
    {
        ECSILua_StopProfile();
    }

    if (LUA.state != nullptr)
    {
        lua_close(LUA.state);
    }

    SDL_zero(LUA);
}

lua_State *ECSILua_GetState(void)
{
    SDL_assert(LUA.state != nullptr);
    SDL_assert(LUA.ffiCall == nullptr || !SDL_IsMainThread());

    return LUA.state;
}

void ECSILua_Collect(void)
{
    // compiled code keeps the functions that it calls, with what they hold, as long as the code that it was made for lives
    (void)luaJIT_setmode(LUA.state, 0, LUAJIT_MODE_ENGINE | LUAJIT_MODE_FLUSH);

    // the second collection frees what only the objects of the first held
    lua_gc(LUA.state, LUA_GCCOLLECT, 0);
    lua_gc(LUA.state, LUA_GCCOLLECT, 0);
}

void ECSILua_SetValueFunctions(ECSILuaReadHandleFunction Read, ECSILuaPushHandleFunction Push, ECSILuaPushStructFieldsFunction PushStructFields)
{
    LUA.ReadHandle = Read;
    LUA.PushHandle = Push;
    LUA.PushStructFields = PushStructFields;
}

SHUResult ECSILua_GetValue(lua_State *state, int index, ECSValue *retValue)
{
    SDL_assert(state != nullptr);
    SDL_assert(retValue != nullptr);

    return ECSILua_ToValue(state, index, retValue, state == LUA.state, 0);
}

void ECSILua_PushValue(lua_State *state, const ECSValue *value)
{
    SDL_assert(state != nullptr);

    ECSILua_Push(state, value);
}

int ECSILua_ReferenceFunctionField(lua_State *state, int index, const char *name)
{
    SDL_assert(state != nullptr);
    SDL_assert(name != nullptr);

    if (lua_getfield(state, index, name) == LUA_TFUNCTION)
    {
        return luaL_ref(state, LUA_REGISTRYINDEX);
    }

    lua_pop(state, 1);
    return LUA_NOREF;
}

lua_State *ECSILua_NewState(void)
{
    lua_State *state = luaL_newstate();

    if (state != nullptr)
    {
        lua_atpanic(state, ECSILua_Panic);
        ECSILua_OpenLibraries(state);
    }

    return state;
}

void ECSILua_SetMisuseFunction(ECSILuaMisuseFunction Misuse)
{
    LUA.Misuse = Misuse;
}

/// @brief Notes a misuse whose message is on the top of the stack, and raises it with the line at a level of the stack before it.
[[noreturn]] static void ECSILua_RaiseMisuse(lua_State *state, int level)
{
    if (LUA.Misuse != nullptr)
    {
        lua_State *outer = ECSILua_SetCaller(state);
        LUA.Misuse(lua_tostring(state, -1));
        (void)ECSILua_SetCaller(outer);
    }

    // as luaL_error, with the Lua caller's line before the message
    luaL_where(state, level);
    lua_insert(state, -2);
    lua_concat(state, 2);
    lua_error(state);
    unreachable();
}

void ECSILua_Misuse(lua_State *state, const char *format, ...)
{
    SDL_assert(state != nullptr);
    SDL_assert(format != nullptr);

    va_list arguments;
    va_start(arguments, format);
    (void)lua_pushvfstring(state, format, arguments);
    va_end(arguments);
    ECSILua_RaiseMisuse(state, 1);
}

void ECSILua_MisuseAt(lua_State *state, int level, const char *format, ...)
{
    SDL_assert(state != nullptr);
    SDL_assert(format != nullptr);

    va_list arguments;
    va_start(arguments, format);
    (void)lua_pushvfstring(state, format, arguments);
    va_end(arguments);
    ECSILua_RaiseMisuse(state, level);
}

void ECSILua_ArgError(lua_State *state, int argument, const char *message)
{
    ECSILua_ArgErrorAt(state, 0, argument, message);
}

/// @brief Names the function at a level of the stack, for a misuse of it.
/// @param retInfo What lua_getinfo's "nS" says of it; the name lives in it.
/// @return The name, or "?" when Lua knows none.
static const char *ECSILua_NameFunction(lua_State *state, int level, lua_Debug *retInfo)
{
    if (!lua_getstack(state, level, retInfo))
    {
        SDL_zerop(retInfo);
        return "?";
    }

    lua_getinfo(state, "nS", retInfo);

    // a function called without a name, such as through pcall, is named by its chunk when the core named the chunk after it, as a wrapper's is
    return retInfo->name != nullptr                                                                         ? retInfo->name
           : SDL_strcmp(retInfo->what, "C") != 0 && retInfo->source != nullptr && retInfo->source[0] == '=' ? retInfo->source + 1
                                                                                                            : "?";
}

void ECSILua_ArgErrorAt(lua_State *state, int level, int argument, const char *message)
{
    // as luaL_argerror: a method's self is not counted
    lua_Debug info;
    const char *name = ECSILua_NameFunction(state, level, &info);

    if (info.namewhat != nullptr && SDL_strcmp(info.namewhat, "method") == 0 && --argument == 0)
    {
        ECSILua_MisuseAt(state, level + 1, "calling '%s' on bad self (%s)", name, message);
    }

    ECSILua_MisuseAt(state, level + 1, "bad argument #%d to '%s' (%s)", argument, name, message);
}

void ECSILua_TypeError(lua_State *state, int argument, const char *typeName)
{
    ECSILua_TypeErrorAt(state, 0, argument, argument, typeName);
}

/// @brief Pushes what is wrong with a value of another type, as "string expected, got nil".
static const char *ECSILua_PushExpected(lua_State *state, int index, const char *typeName)
{
    const char *given = luaL_getmetafield(state, index, "__name") == LUA_TSTRING ? lua_tostring(state, -1)
                        : lua_type(state, index) == LUA_TLIGHTUSERDATA           ? "light userdata"
                                                                                 : luaL_typename(state, index);
    return lua_pushfstring(state, "%s expected, got %s", typeName, given);
}

void ECSILua_TypeErrorAt(lua_State *state, int level, int argument, int index, const char *typeName)
{
    ECSILua_ArgErrorAt(state, level, argument, ECSILua_PushExpected(state, index, typeName));
}

/// @brief The function that ECSILua_PushBytesOf pushes. A cdata gives its bytes if it is an array or a struct, which its type's name tells once for each
/// type; a pointer's or a number's bytes are not its data, and neither are a handle's, a struct whose first field is ecsObject (DESIGN 10.7).
static const char OPENECS_LUA_BYTES_OF[] =
    "local ffi, buffer = require('ffi'), require('string.buffer')\n"
    "local typeof, sizeof, cast, find, offsetof = ffi.typeof, ffi.sizeof, ffi.cast, string.find, ffi.offsetof\n"
    "local bytes, bufferMetatable, whole = ffi.typeof('uint8_t *'), getmetatable(buffer.new()), {}\n"
    "return function(value)\n"
    "  local kind = type(value)\n"
    "  if kind == 'cdata' then\n"
    "    local ctype = typeof(value)\n"
    "    local id = tonumber(ctype)\n"
    "    local isWhole = whole[id]\n"
    "    if isWhole == nil then\n"
    "      local name = tostring(ctype)\n"
    "      local struct = find(name, '^ctype<struct ') ~= nil and find(name, '[*&]>$') == nil\n"
    "      isWhole = find(name, '%]>$') ~= nil or (struct or find(name, '^ctype<union ') ~= nil and find(name, '[*&]>$') == nil)\n"
    "      if struct and offsetof(ctype, 'ecsObject') == 0 then isWhole = false end\n"
    "      whole[id] = isWhole\n"
    "    end\n"
    "    if isWhole then return cast(bytes, value), sizeof(value) end\n"
    "  elseif kind == 'userdata' and getmetatable(value) == bufferMetatable then\n"
    "    return value:ref()\n"
    "  end\n"
    "end\n";

/// @brief The registry's key of the function that ECSILua_PushBytesOf pushes, made once for each state.
static const char OPENECS_LUA_BYTES_OF_KEY = 0;

void ECSILua_PushBytesOf(lua_State *state)
{
    lua_rawgetp(state, LUA_REGISTRYINDEX, &OPENECS_LUA_BYTES_OF_KEY);

    if (lua_isnil(state, -1))
    {
        lua_pop(state, 1);
        int loaded = luaL_loadbufferx(state, OPENECS_LUA_BYTES_OF, sizeof(OPENECS_LUA_BYTES_OF) - 1, "=bytes", "t");
        SDL_assert(loaded == LUA_OK);
        lua_call(state, 0, 1);
        lua_pushvalue(state, -1);
        lua_rawsetp(state, LUA_REGISTRYINDEX, &OPENECS_LUA_BYTES_OF_KEY);
    }
}

const char *ECSILua_ToBytes(lua_State *state, int index, usz *retLength, bool *retText)
{
    size_t length = 0;
    bool text = lua_type(state, index) == LUA_TSTRING;

    if (retText != nullptr)
    {
        *retText = text;
    }

    if (text)
    {
        const char *string = lua_tolstring(state, index, &length);
        *retLength = length;
        return string;
    }

    index = lua_absindex(state, index);
    ECSILua_PushBytesOf(state);
    lua_pushvalue(state, index);
    lua_call(state, 1, 2);

    // the pointer's cdata holds the pointer; the bytes are the value's, which stays on the stack
    const char *bytes = lua_isnil(state, -2) ? nullptr : *(const char *const *)lua_topointer(state, -2);
    *retLength = bytes == nullptr ? 0 : (usz)lua_tointeger(state, -1);
    lua_pop(state, 2);
    return bytes;
}

const char *ECSILua_CheckBytes(lua_State *state, int argument, usz *retLength, bool *retText)
{
    const char *bytes = ECSILua_ToBytes(state, argument, retLength, retText);

    if (bytes == nullptr)
    {
        ECSILua_TypeError(state, argument, "string, string.buffer or cdata");
    }

    return bytes;
}

static const char *ECSILua_CheckLString(lua_State *state, int argument, usz *retLength)
{
    size_t length = 0;
    const char *text = lua_tolstring(state, argument, &length);

    if (text == nullptr)
    {
        ECSILua_TypeError(state, argument, lua_typename(state, LUA_TSTRING));
    }

    if (retLength != nullptr)
    {
        *retLength = length;
    }

    return text;
}

const char *ECSILua_CheckString(lua_State *state, int argument)
{
    return ECSILua_CheckLString(state, argument, nullptr);
}

const char *ECSILua_OptString(lua_State *state, int argument, const char *fallback)
{
    return lua_isnoneornil(state, argument) ? fallback : ECSILua_CheckString(state, argument);
}

i64 ECSILua_CheckInteger(lua_State *state, int argument)
{
    int isInteger = 0;
    lua_Integer integer = lua_tointegerx(state, argument, &isInteger);

    if (!isInteger)
    {
        if (lua_isnumber(state, argument))
        {
            ECSILua_ArgError(state, argument, "number has no integer representation");
        }

        ECSILua_TypeError(state, argument, lua_typename(state, LUA_TNUMBER));
    }

    return (i64)integer;
}

bool ECSILua_ToInt64(lua_State *state, int index, i64 *retValue)
{
    SDL_assert(state != nullptr);
    SDL_assert(retValue != nullptr);

    if (lua_type(state, index) != OPENECS_LUA_TCDATA || state != LUA.state)
    {
        int isInteger = 0;
        *retValue = (i64)lua_tointegerx(state, index, &isInteger);
        return isInteger;
    }

    // a cdata's bytes are where lua_topointer points
    index = lua_absindex(state, index);
    lua_rawgeti(state, LUA_REGISTRYINDEX, LUA.isInt64);
    lua_pushvalue(state, index);
    lua_call(state, 1, 1);
    bool isInteger = lua_toboolean(state, -1);
    lua_pop(state, 1);
    *retValue = isInteger ? *(const i64 *)lua_topointer(state, index) : 0;
    return isInteger;
}

i64 ECSILua_OptInteger(lua_State *state, int argument, i64 fallback)
{
    return lua_isnoneornil(state, argument) ? fallback : ECSILua_CheckInteger(state, argument);
}

f64 ECSILua_CheckNumber(lua_State *state, int argument)
{
    int isNumber = 0;
    lua_Number number = lua_tonumberx(state, argument, &isNumber);

    if (!isNumber)
    {
        ECSILua_TypeError(state, argument, lua_typename(state, LUA_TNUMBER));
    }

    return (f64)number;
}

f64 ECSILua_OptNumber(lua_State *state, int argument, f64 fallback)
{
    return lua_isnoneornil(state, argument) ? fallback : ECSILua_CheckNumber(state, argument);
}

void ECSILua_CheckType(lua_State *state, int argument, int type)
{
    if (lua_type(state, argument) != type)
    {
        ECSILua_TypeError(state, argument, lua_typename(state, type));
    }
}

void ECSILua_CheckAny(lua_State *state, int argument)
{
    if (lua_type(state, argument) == LUA_TNONE)
    {
        ECSILua_ArgError(state, argument, "value expected");
    }
}

void *ECSILua_CheckUdata(lua_State *state, int argument, const char *typeName)
{
    void *data = luaL_testudata(state, argument, typeName);

    if (data == nullptr)
    {
        ECSILua_TypeError(state, argument, typeName);
    }

    return data;
}

/// @brief Finds a text among some options.
/// @return Its position, or -1 if it is none of them; what is wrong is on the stack then, such as "\"menu\" or \"tooltip\" expected, got \"window\"".
static int ECSILua_FindOption(lua_State *state, const char *text, const char *const options[])
{
    for (int i = 0; options[i] != nullptr; i++)
    {
        if (SDL_strcmp(options[i], text) == 0)
        {
            return i;
        }
    }

    const char *expected = "";

    for (int i = 0; options[i] != nullptr; i++)
    {
        const char *between = options[i + 1] == nullptr ? " or " : ", ";
        const char *before = i == 0 ? "" : between;
        expected = lua_pushfstring(state, "%s%s\"%s\"", expected, before, options[i]);
    }

    lua_pushfstring(state, "%s expected, got \"%s\"", expected, text);
    return -1;
}

int ECSILua_CheckOption(lua_State *state, int argument, const char *fallback, const char *const options[])
{
    int option = ECSILua_FindOption(state, fallback != nullptr ? ECSILua_OptString(state, argument, fallback) : ECSILua_CheckString(state, argument), options);

    if (option < 0)
    {
        ECSILua_ArgError(state, argument, lua_tostring(state, -1));
    }

    return option;
}

void ECSILua_FieldError(lua_State *state, const char *name, const char *message)
{
    lua_Debug info;
    const char *function = ECSILua_NameFunction(state, 0, &info);

    // the core calls some functions of its own, without a name, to read what a plugin's function gave
    if (SDL_strcmp(function, "?") == 0)
    {
        ECSILua_MisuseAt(state, 1, "bad field '%s' in a table (%s)", name, message);
    }

    ECSILua_MisuseAt(state, 1, "bad field '%s' in a table given to '%s' (%s)", name, function, message);
}

/// @brief Pushes a field of a table, which must be of a type, or nil when it may be missing.
/// @return Whether the field is there.
static bool ECSILua_PushTypedField(lua_State *state, int index, const char *name, int type, bool optional)
{
    SDL_assert(state != nullptr);
    SDL_assert(name != nullptr);

    int given = lua_getfield(state, index, name);

    if (given != type && !(optional && given == LUA_TNIL))
    {
        ECSILua_FieldError(state, name, ECSILua_PushExpected(state, -1, lua_typename(state, type)));
    }

    return given == type;
}

const char *ECSILua_CheckStringField(lua_State *state, int index, const char *name)
{
    (void)ECSILua_PushTypedField(state, index, name, LUA_TSTRING, false);
    const char *text = lua_tostring(state, -1);
    lua_pop(state, 1);
    return text;
}

const char *ECSILua_OptStringField(lua_State *state, int index, const char *name, const char *fallback)
{
    const char *text = ECSILua_PushTypedField(state, index, name, LUA_TSTRING, true) ? lua_tostring(state, -1) : fallback;
    lua_pop(state, 1);
    return text;
}

f64 ECSILua_OptNumberField(lua_State *state, int index, const char *name, f64 fallback)
{
    f64 number = ECSILua_PushTypedField(state, index, name, LUA_TNUMBER, true) ? (f64)lua_tonumber(state, -1) : fallback;
    lua_pop(state, 1);
    return number;
}

i64 ECSILua_OptIntegerField(lua_State *state, int index, const char *name, i64 fallback)
{
    int isInteger = 1;
    i64 integer = ECSILua_PushTypedField(state, index, name, LUA_TNUMBER, true) ? (i64)lua_tointegerx(state, -1, &isInteger) : fallback;

    if (!isInteger)
    {
        ECSILua_FieldError(state, name, "number has no integer representation");
    }

    lua_pop(state, 1);
    return integer;
}

bool ECSILua_OptBoolField(lua_State *state, int index, const char *name, bool fallback)
{
    // any value is true or false, as in Lua's own conditions
    bool value = lua_getfield(state, index, name) == LUA_TNIL ? fallback : lua_toboolean(state, -1);
    lua_pop(state, 1);
    return value;
}

int ECSILua_CheckOptionField(lua_State *state, int index, const char *name, const char *fallback, const char *const options[])
{
    int option = ECSILua_FindOption(state, fallback != nullptr ? ECSILua_OptStringField(state, index, name, fallback) : ECSILua_CheckStringField(state, index, name), options);

    if (option < 0)
    {
        ECSILua_FieldError(state, name, lua_tostring(state, -1));
    }

    return option;
}

bool ECSILua_OptFunctionField(lua_State *state, int index, const char *name)
{
    bool found = ECSILua_PushTypedField(state, index, name, LUA_TFUNCTION, true);
    lua_pop(state, 1);
    return found;
}

bool ECSILua_PushTableField(lua_State *state, int index, const char *name)
{
    return ECSILua_PushTypedField(state, index, name, LUA_TTABLE, true);
}

/// @brief Reads the list of texts at an index into an array that a nullptr ends.
/// @param retTexts The array, or nullptr for an empty list and for one that holds something else.
/// @param retCount How many texts there are.
/// @return false if the list holds something else than texts.
static bool ECSILua_ReadStrings(lua_State *state, int index, const char ***retTexts, usz *retCount)
{
    SDL_assert(retTexts != nullptr);

    *retTexts = nullptr;
    *retCount = 0;
    index = lua_absindex(state, index);
    usz count = 0;
    int type = LUA_TNIL;

    for (; (type = lua_rawgeti(state, index, (int)count + 1)) == LUA_TSTRING; count++)
    {
        lua_pop(state, 1);
    }

    lua_pop(state, 1);

    if (type != LUA_TNIL || count == 0)
    {
        return type == LUA_TNIL;
    }

    *retTexts = SDL_calloc(count + 1, sizeof(const char *));

    if (*retTexts == nullptr)
    {
        luaL_error(state, "out of memory");
    }

    for (usz i = 0; i < count; i++)
    {
        lua_rawgeti(state, index, (int)i + 1);
        (*retTexts)[i] = lua_tostring(state, -1);
        lua_pop(state, 1);
    }

    *retCount = count;
    return true;
}

usz ECSILua_CheckStrings(lua_State *state, int argument, const char ***retTexts)
{
    ECSILua_CheckType(state, argument, LUA_TTABLE);
    usz count = 0;

    if (!ECSILua_ReadStrings(state, argument, retTexts, &count))
    {
        ECSILua_ArgError(state, argument, "a list of strings expected");
    }

    return count;
}

usz ECSILua_OptStringsField(lua_State *state, int index, const char *name, const char ***retTexts)
{
    *retTexts = nullptr;
    usz count = 0;

    if (ECSILua_PushTableField(state, index, name) && !ECSILua_ReadStrings(state, -1, retTexts, &count))
    {
        ECSILua_FieldError(state, name, "a list of strings expected");
    }

    lua_pop(state, 1);
    return count;
}

void **ECSILua_GetFfiCall(void)
{
    return &LUA.ffiCall;
}

bool ECSILua_InFfiCall(void)
{
    return LUA.ffiCall != nullptr && SDL_IsMainThread();
}

lua_State *ECSILua_SetCaller(lua_State *state)
{
    lua_State *previous = LUA_THREAD.caller;
    LUA_THREAD.caller = state;
    return previous;
}

lua_State *ECSILua_GetCaller(void)
{
    return LUA_THREAD.caller;
}

/// @brief The key of each state's message handler in its registry.
static const char OPENECS_LUA_TRACEBACK_KEY = 0;

SHUResult ECSILua_Call(lua_State *state, int argumentCount, int resultCount)
{
    SDL_assert(state != nullptr);

    int base = lua_gettop(state) - argumentCount;

    // a C function that Lua called through the FFI may be compiled code, which Lua cannot run inside, even when the core runs it (DESIGN 10.4)
    if (ECSILua_InFfiCall())
    {
        static const char message[] = "A C function that Lua calls ran Lua through the core, such as a Lua panel's create; a C function that Lua calls calls Lua only through its callbacks";
        lua_settop(state, base - 1);
        lua_pushstring(state, message);

        if (LUA.Misuse != nullptr)
        {
            LUA.Misuse(message);
        }

        return SHUResult_Err;
    }

    // LuaJIT has no light C functions, so the handler is made once for each state and kept in its registry
    lua_rawgetp(state, LUA_REGISTRYINDEX, &OPENECS_LUA_TRACEBACK_KEY);

    if (lua_isnil(state, -1))
    {
        lua_pop(state, 1);
        lua_pushcfunction(state, ECSILua_Traceback);
        lua_pushvalue(state, -1);
        lua_rawsetp(state, LUA_REGISTRYINDEX, &OPENECS_LUA_TRACEBACK_KEY);
    }

    lua_insert(state, base);
    int status = lua_pcall(state, argumentCount, resultCount, base);
    lua_remove(state, base);
    return status == LUA_OK ? SHUResult_Ok : SHUResult_Err;
}

bool ECSILua_LoadFile(lua_State *state, const char *owner, const char *folder, const char *file)
{
    SDL_assert(state != nullptr);
    SDL_assert(owner != nullptr);
    SDL_assert(folder != nullptr);
    SDL_assert(file != nullptr);

    // the texts are made before the file is read, since running out of memory for one raises an error, which would not free what was read
    const char *path = lua_pushfstring(state, "%s%s", folder, file);
    const char *name = lua_pushfstring(state, "@%s/%s", owner, file);
    bool loaded = ECSILua_LoadNamed(state, path, name);
    lua_replace(state, -3);
    lua_pop(state, 1);
    return loaded;
}

bool ECSILua_LoadModule(lua_State *state, const char *owner, const char *folder, const char *module)
{
    SDL_assert(state != nullptr);
    SDL_assert(owner != nullptr);
    SDL_assert(folder != nullptr);
    SDL_assert(module != nullptr);

    static const char *const ENDINGS[] = {".lua", "/init.lua"};
    int top = lua_gettop(state);
    const char *base = luaL_gsub(state, module, ".", "/");

    for (usz i = 0; i < SDL_arraysize(ENDINGS); i++)
    {
        const char *file = lua_pushfstring(state, "%s%s", base, ENDINGS[i]);
        const char *path = lua_pushfstring(state, "%s%s", folder, file);

        if (SDL_GetPathInfo(path, nullptr))
        {
            if (!ECSILua_LoadFile(state, owner, folder, file))
            {
                lua_error(state);
            }

            // the function goes below the path, in place of the texts
            lua_replace(state, top + 1);
            lua_replace(state, top + 2);
            lua_settop(state, top + 2);
            return true;
        }
    }

    lua_settop(state, top);
    return false;
}

SHUResult ECSILua_ReadData(const char *path, ECSValue *retValue)
{
    SDL_assert(LUA.state != nullptr);
    SDL_assert(path != nullptr);
    SDL_assert(retValue != nullptr);

    lua_State *state = LUA.state;
    int top = lua_gettop(state);

    // with no name of its own, an error starts with its line, such as ":3: ", and the log puts the whole path before it, which a link opens
    if (!ECSILua_LoadNamed(state, path, "="))
    {
        ECSILua_LogDataError(state, path);
        lua_settop(state, top);
        return SHUResult_ErrFile;
    }

    ECSILua_PushDataEnvironment();
    lua_setfenv(state, -2);

    if (lua_pcall(state, 0, 1, 0) != LUA_OK)
    {
        ECSILua_LogDataError(state, path);
        lua_settop(state, top);
        return SHUResult_ErrBadData;
    }

    if (!lua_istable(state, -1))
    {
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "'%s' does not return a table.", path);
        lua_settop(state, top);
        return SHUResult_ErrBadData;
    }

    SHUResult result = ECSILua_ToValue(state, -1, retValue, false, 0);
    lua_settop(state, top);
    return result;
}

bool ECSILua_ReadText(const char *text, ECSValue *retValue, char **retWhy)
{
    SDL_assert(LUA.state != nullptr);
    SDL_assert(text != nullptr);
    SDL_assert(retValue != nullptr);
    SDL_assert(retWhy != nullptr);

    lua_State *state = LUA.state;
    int top = lua_gettop(state);
    *retWhy = nullptr;

    // the text ends its line, so a comment in it does not take what follows
    lua_pushfstring(state, "return %s\n", text);
    usz length = 0;
    const char *code = lua_tolstring(state, -1, &length);
    int status = luaL_loadbufferx(state, code, length, "=", "t");

    if (status == LUA_OK)
    {
        ECSILua_PushDataEnvironment();
        lua_setfenv(state, -2);
        status = lua_pcall(state, 0, 1, 0);
    }

    bool read = status == LUA_OK && ECSILua_ToValue(state, -1, retValue, false, 0) == SHUResult_Ok;

    if (status != LUA_OK)
    {
        // an error in code starts with its line, such as ":1: ", which says nothing of a text on one line
        const char *message = lua_tostring(state, -1);
        message = message == nullptr ? "it raised an error that is no text" : message;
        const char *end = message[0] == ':' ? SDL_strstr(message, ": ") : nullptr;
        *retWhy = SDL_strdup(end == nullptr ? message : end + 2);
    }

    lua_settop(state, top);
    return read;
}

char *ECSILua_WriteText(const ECSValue *value)
{
    SDL_assert(LUA.state != nullptr);

    lua_State *state = LUA.state;
    int top = lua_gettop(state);
    char *text = ECSILua_PushWritten(value, LUA.lineWriter) ? SDL_strdup(lua_tostring(state, -1)) : nullptr;
    lua_settop(state, top);
    return text;
}

SHUResult ECSILua_WriteData(const char *path, const ECSValue *value)
{
    SDL_assert(LUA.state != nullptr);
    SDL_assert(path != nullptr);

    lua_State *state = LUA.state;
    int top = lua_gettop(state);

    if (!ECSILua_PushWritten(value, LUA.fileWriter))
    {
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "Cannot write '%s': %s", path, lua_tostring(state, -1));
        lua_settop(state, top);
        return SHUResult_ErrAllocation;
    }

    usz length = 0;
    const char *text = lua_tolstring(state, -1, &length);

    // the folder of the file
    char *folder = SDL_strdup(path);
    char *temporary = nullptr;

    if (folder == nullptr || SDL_asprintf(&temporary, "%s.tmp", path) < 0)
    {
        SDL_free(folder);
        lua_settop(state, top);
        return SHUResult_ErrAllocation;
    }

    const char *slash = ECSPath_FindLastSeparator(path);

    if (slash != nullptr)
    {
        folder[slash - path + 1] = '\0';
    }

    bool written = (slash == nullptr || SDL_CreateDirectory(folder)) && SDL_SaveFile(temporary, text, length) && ECSIPath_Rename(temporary, path);

    if (!written)
    {
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "Cannot write '%s': %s", path, SDL_GetError());
        SDL_RemovePath(temporary);
    }

    SDL_free(folder);
    SDL_free(temporary);
    lua_settop(state, top);
    return written ? SHUResult_Ok : SHUResult_ErrFile;
}
