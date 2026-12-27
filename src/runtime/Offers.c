#include "runtime/Offers.h"

#include "base/Log.h"
#include "base/Lua.h"
#include "base/Paths.h"
#include "base/Text.h"
#include "base/Values.h"
#include "runtime/Plugins.h"
#include "runtime/Services.h"

#include "lua/compat-5.3.h"

#include "SDL3/SDL.h"
#include "stb/stbSDL3.h"

#pragma region Source Only

/// @brief A function that is offered outside the tool, and how a call from there uses it (DESIGN 10.12). It points into the function's signature.
typedef struct ECSIOffer
{
    const ECSIFunction *function;
    const ECSIParameter **arguments; // stb_ds array of what the call gives it
    const ECSIParameter **results;   // stb_ds array of what the call gets, in the order in which Lua gets it
    bool fails;                      // after the results comes why it failed, or nil
    bool later;                      // it takes a done, which gives them once its work ends
} ECSIOffer;

/// @brief A call of a function that is offered outside the tool, until it ends (DESIGN 10.12).
typedef struct ECSIOfferedCall
{
    u32 id;                 // which the function's done holds
    const ECSIOffer *offer; // nullptr when no function of the name is offered
    ECSPlugin plugin;       // the plugin that called, or nullptr for the core
    ECSServiceDoneFunction Done;
    void *data;
} ECSIOfferedCall;

static struct
{
    struct
    {
        const char *key; // the function's name
        ECSIOffer *value;
    } *offers;              // stb_ds hash map of the functions that plugins offer
    ECSIOfferedCall *calls; // stb_ds array of the calls that have not ended
    u32 lastCall;           // the id of the last call
    bool ended;             // the program exits, so no more calls start
} OFFERS = {0};

/// @brief Why some functions cannot be offered, for a message.
#define OPENECS_OFFER_FUNCTIONS "the only function that it may take is a last keep fn<void(...)> done"
#define OPENECS_OFFER_HANDLES "what is outside has no handles"

/// @brief Gives the callback that a function calls once, when its work ends after it returned: its last parameter, before out string error if it has one.
/// nullptr for a function whose work ends as it returns.
static const ECSIParameter *ECSIOffers_GetDone(const ECSISignature *signature)
{
    usz count = arrlenu(signature->parameters) - (signature->fails ? 1 : 0);
    const ECSIParameter *last = count > 0 ? &signature->parameters[count - 1] : nullptr;
    return last != nullptr && last->type == ECSIParameterType_Callback ? last : nullptr;
}

/// @brief Finds why what a signature takes and gives cannot come from outside the tool, or go there (DESIGN 10.12).
/// @param done The parameter that tells the end of the function's work, which is looked at apart, or nullptr.
/// @return What is wrong, for a message, or nullptr.
static const char *ECSIOffers_FindUnfitData(const ECSISignature *signature, const ECSIParameter *done)
{
    for (usz i = 0; i < arrlenu(signature->parameters); i++)
    {
        const ECSIParameter *parameter = &signature->parameters[i];

        if (parameter == done)
        {
            continue;
        }

        if (parameter->type == ECSIParameterType_Callback)
        {
            return OPENECS_OFFER_FUNCTIONS;
        }

        if (parameter->type == ECSIParameterType_Handle)
        {
            return OPENECS_OFFER_HANDLES;
        }

        if (parameter->name == nullptr)
        {
            return "each of its parameters and outputs needs a name";
        }

        // a table holds the arguments by their names, and another what the function gives
        for (usz j = 0; j < i; j++)
        {
            const ECSIParameter *other = &signature->parameters[j];

            if (other != done && other->out == parameter->out && SDL_strcmp(other->name, parameter->name) == 0)
            {
                return "two of its parameters, or two of its outputs, have the same name";
            }
        }

        // the function's own result, which has no name, is called so
        if (parameter->out && signature->result.type != ECSIParameterType_Void && SDL_strcmp(parameter->name, "result") == 0)
        {
            return "an output cannot be called result, as its own result is";
        }
    }

    return signature->result.type == ECSIParameterType_Handle ? OPENECS_OFFER_HANDLES : nullptr;
}

/// @brief Finds why a function cannot be offered outside the tool (DESIGN 10.12).
/// @return What is wrong, for a message, or nullptr when it can be offered.
static const char *ECSIOffers_FindUnfit(const ECSISignature *signature)
{
    const ECSIParameter *done = ECSIOffers_GetDone(signature);
    const char *unfit = ECSIOffers_FindUnfitData(signature, done);

    if (unfit != nullptr || done == nullptr)
    {
        return unfit;
    }

    if (!done->keep || done->name == nullptr || SDL_strcmp(done->name, "done") != 0 || done->callback->result.type != ECSIParameterType_Void || done->callback->outCount > 0)
    {
        return OPENECS_OFFER_FUNCTIONS;
    }

    // done gives everything; only why the work did not start comes as the function returns
    if (signature->result.type != ECSIParameterType_Void || signature->outCount > (signature->fails ? 1u : 0u))
    {
        return "its done gives what it gives, so it has no result or output of its own but out string error";
    }

    return ECSIOffers_FindUnfitData(done->callback, nullptr);
}

/// @brief Makes the offer of a function that can be offered.
/// @return The offer, or nullptr without memory.
static ECSIOffer *ECSIOffers_Create(const ECSIFunction *function)
{
    const ECSISignature *signature = &function->signature;
    ECSIOffer *offer = SDL_calloc(1, sizeof(ECSIOffer));

    if (offer == nullptr)
    {
        return nullptr;
    }

    const ECSIParameter *done = ECSIOffers_GetDone(signature);
    const ECSISignature *given = done != nullptr ? done->callback : signature;
    offer->function = function;
    offer->later = done != nullptr;

    for (usz i = 0; i < arrlenu(signature->parameters); i++)
    {
        if (!signature->parameters[i].out && &signature->parameters[i] != done)
        {
            arrput(offer->arguments, &signature->parameters[i]);
        }
    }

    if (given->result.type != ECSIParameterType_Void)
    {
        arrput(offer->results, &given->result);
    }

    for (usz i = 0; i < arrlenu(given->parameters); i++)
    {
        if (offer->later || given->parameters[i].out)
        {
            arrput(offer->results, &given->parameters[i]);
        }
    }

    offer->fails = offer->later ? given->tells : given->fails;

    if (offer->fails)
    {
        (void)arrpop(offer->results);
    }

    return offer;
}

static void ECSIOffers_Free(ECSIOffer *offer)
{
    arrfree(offer->arguments);
    arrfree(offer->results);
    SDL_free(offer);
}

static int ECSIOffers_Compare(const void *first, const void *second)
{
    return SDL_strcmp((*(const ECSIOffer *const *)first)->function->name, (*(const ECSIOffer *const *)second)->function->name);
}

/// @brief Gives the name of a result: a function's own, which its signature does not name, is "result".
static const char *ECSIOffers_GetName(const ECSIParameter *result)
{
    return result->name != nullptr ? result->name : "result";
}

/// @brief Tells whether a call may leave an argument out, as a call from Lua may: a bool is false then, and a value nil, unless it names a Lua type without "?".
static bool ECSIOffers_IsOptional(const ECSIParameter *parameter)
{
    usz length = parameter->luaType == nullptr ? 0 : SDL_strlen(parameter->luaType);
    return parameter->type == ECSIParameterType_Bool || (parameter->type == ECSIParameterType_Value && (length == 0 || parameter->luaType[length - 1] == '?'));
}

/// @brief Sets a named field of a table to true.
static SHUResult ECSIOffers_SetTrue(ECSValue *table, const char *name)
{
    ECSValue *field = nullptr;
    SHU_ReturnResult(ECSValue_SetTableField(table, name, &field));
    ECSValue_SetBool(field, true);
    return SHUResult_Ok;
}

/// @brief Sets a named text of a table; there is no field for a text that is missing or empty.
static SHUResult ECSIOffers_SetText(ECSValue *table, const char *name, const char *text)
{
    ECSValue *field = nullptr;

    if (text == nullptr || text[0] == '\0')
    {
        return SHUResult_Ok;
    }

    SHU_ReturnResult(ECSValue_SetTableField(table, name, &field));
    return ECSValue_SetString(field, text);
}

/// @brief Writes a type into a table: its name, and for a struct its struct type and fields, each with its own type.
static SHUResult ECSIOffers_DescribeType(ECSValue *table, ECSIParameterType type, const ECSIStructType *structType)
{
    SHU_ReturnResult(ECSIOffers_SetText(table, "type", ECSIServices_GetTypeName(type)));

    if (structType == nullptr)
    {
        return SHUResult_Ok;
    }

    ECSValue *fields = nullptr;
    SHU_ReturnResult(ECSIOffers_SetText(table, "struct", structType->name));
    SHU_ReturnResult(ECSValue_SetTableField(table, "fields", &fields));

    for (usz i = 0; i < arrlenu(structType->fields); i++)
    {
        const ECSIStructField *field = &structType->fields[i];
        ECSValue *entry = nullptr;
        SHU_ReturnResult(ECSValue_AddListItem(fields, &entry));
        SHU_ReturnResult(ECSIOffers_SetText(entry, "name", field->name));
        SHU_ReturnResult(ECSIOffers_DescribeType(entry, field->type, field->structType));

        if (field->count > 0)
        {
            ECSValue *count = nullptr;
            SHU_ReturnResult(ECSValue_SetTableField(entry, "count", &count));
            ECSValue_SetInteger(count, (i64)field->count);
        }
    }

    return SHUResult_Ok;
}

/// @brief Sets a named list of a table, which describes arguments or results.
static SHUResult ECSIOffers_Describe(ECSValue *table, const char *name, const ECSIParameter **parameters, bool arguments)
{
    ECSValue *list = nullptr;
    SHU_ReturnResult(ECSValue_SetTableField(table, name, &list));
    ECSValue_SetTable(list);

    for (usz i = 0; i < arrlenu(parameters); i++)
    {
        const ECSIParameter *parameter = parameters[i];
        ECSValue *entry = nullptr;
        SHU_ReturnResult(ECSValue_AddListItem(list, &entry));
        SHU_ReturnResult(ECSIOffers_SetText(entry, "name", ECSIOffers_GetName(parameter)));
        SHU_ReturnResult(ECSIOffers_DescribeType(entry, parameter->type, parameter->structType));
        SHU_ReturnResult(ECSIOffers_SetText(entry, "luaType", parameter->luaType));
        SHU_ReturnResult(ECSIOffers_SetText(entry, "description", parameter->documentation));

        if (parameter->path)
        {
            SHU_ReturnResult(ECSIOffers_SetTrue(entry, "path"));
        }

        if (arguments && ECSIOffers_IsOptional(parameter))
        {
            SHU_ReturnResult(ECSIOffers_SetTrue(entry, "optional"));
        }
    }

    return SHUResult_Ok;
}

/// @brief Writes a type as errors name it: a struct by its own name.
static const char *ECSIOffers_GetTypeName(const ECSIParameter *parameter)
{
    return parameter->structType != nullptr ? parameter->structType->name : ECSIServices_GetTypeName(parameter->type);
}

/// @brief Tells whether a value has a parameter's type; a struct's fields are checked as the struct is read.
static bool ECSIOffers_Fits(const ECSIParameter *parameter, const ECSValue *value)
{
    ECSValueType type = ECSValue_GetType(value);
    i64 integer = ECSValue_GetInteger(value, 0);
    ECSColor color = 0;

    switch (parameter->type)
    {
    case ECSIParameterType_Bool:
        return type == ECSValueType_Bool;
    case ECSIParameterType_Int:
        return ECSIValue_IsInteger(value) && integer >= SDL_MIN_SINT32 && integer <= SDL_MAX_SINT32;
    case ECSIParameterType_Int64:
        return ECSIValue_IsInteger(value);
    case ECSIParameterType_Float:
    case ECSIParameterType_Double:
        return type == ECSValueType_Integer || type == ECSValueType_Number;
    case ECSIParameterType_Color:
        return ECSColor_Parse(ECSValue_GetString(value, ""), &color);
    case ECSIParameterType_String:
        return type == ECSValueType_String;
    case ECSIParameterType_Buffer:
        return type == ECSValueType_String || type == ECSValueType_Buffer;
    case ECSIParameterType_Struct:
        return type == ECSValueType_Table;
    default:
        return true;
    }
}

/// @brief Reads a struct at an index of the Lua stack into memory of its own.
/// @param retField Gets the field that is missing or of another type; nullptr without memory.
/// @return The memory, to free with SDL_free, or nullptr.
static void *ECSIOffers_ReadStruct(lua_State *state, int index, const ECSIStructType *type, const char **retField)
{
    *retField = nullptr;
    void *memory = SDL_calloc(1, type->size);

    if (memory != nullptr && !ECSIStructs_Read(state, index, type, memory, retField))
    {
        SDL_free(memory);
        return nullptr;
    }

    return memory;
}

/// @brief Checks that a call gives its arguments one way, and none that its function does not take.
/// @param retWhy Why it does not, to free with SDL_free; nullptr without memory.
static bool ECSIOffers_CheckNames(const ECSIOffer *offer, const ECSValue *arguments, char **retWhy)
{
    const char *function = offer->function->name;
    ECSValueType type = ECSValue_GetType(arguments);
    usz listed = ECSValue_GetListCount(arguments);
    usz named = ECSValue_GetTableFieldCount(arguments);
    usz count = arrlenu(offer->arguments);

    if ((type != ECSValueType_Nil && type != ECSValueType_Table) || (listed > 0 && named > 0))
    {
        (void)SDL_asprintf(retWhy, "the arguments of '%s' are a list in their order, or a table by their names", function);
        return false;
    }

    // what it takes, such as "string path, int count"
    ECSIText takes = {0};
    ECSIText_Add(&takes, "%s", count == 0 ? "nothing" : "");

    for (usz i = 0; i < count; i++)
    {
        ECSIText_Add(&takes, "%s%s %s", i == 0 ? "" : ", ", ECSIOffers_GetTypeName(offer->arguments[i]), offer->arguments[i]->name);
    }

    bool valid = listed <= count;

    if (!valid)
    {
        (void)SDL_asprintf(retWhy, "'%s' takes %s, not %zu arguments", function, takes.failed ? "" : takes.data, (size_t)listed);
    }

    for (usz i = 0; valid && i < named; i++)
    {
        const char *name = nullptr;
        (void)ECSValue_GetTableFieldAt(arguments, i, &name);
        valid = false;

        for (usz j = 0; j < count && !valid; j++)
        {
            valid = SDL_strcmp(offer->arguments[j]->name, name) == 0;
        }

        if (!valid)
        {
            (void)SDL_asprintf(retWhy, "'%s' takes %s, not '%s'", function, takes.failed ? "" : takes.data, name);
        }
    }

    SDL_free(takes.data);
    return valid;
}

/// @brief Pushes a path from outside the tool as a full one, as a relative one starts at the folder where OpenECS was started. An empty text stays empty.
/// @return false without memory; nothing is pushed then.
static bool ECSIOffers_PushPath(lua_State *state, const char *path)
{
    char *full = path[0] == '\0' ? SDL_strdup("") : ECSIPath_GetFromOutside(path);

    if (full == nullptr)
    {
        return false;
    }

    lua_pushstring(state, full);
    SDL_free(full);
    return true;
}

/// @brief Pushes an argument as its function takes it: one that is left out is false for a bool and nil for a value, a table becomes a struct, and a path a full one.
/// @param retWhy Why it cannot be passed, to free with SDL_free; nullptr without memory. Nothing is pushed then.
static bool ECSIOffers_PushArgument(lua_State *state, const ECSIFunction *function, const ECSIParameter *parameter, const ECSValue *argument, char **retWhy)
{
    const char *type = ECSIOffers_GetTypeName(parameter);

    if (ECSValue_GetType(argument) == ECSValueType_Nil && !ECSIOffers_IsOptional(parameter))
    {
        (void)SDL_asprintf(retWhy, "'%s' needs the argument '%s', of the type %s", function->name, parameter->name, type);
        return false;
    }

    if (ECSValue_GetType(argument) == ECSValueType_Nil && parameter->type == ECSIParameterType_Bool)
    {
        lua_pushboolean(state, false);
        return true;
    }

    if (ECSValue_GetType(argument) != ECSValueType_Nil && !ECSIOffers_Fits(parameter, argument))
    {
        (void)SDL_asprintf(retWhy, "the argument '%s' of '%s' is not of the type %s", parameter->name, function->name, type);
        return false;
    }

    if (parameter->path)
    {
        return ECSIOffers_PushPath(state, ECSValue_GetString(argument, ""));
    }

    ECSILua_PushValue(state, argument);

    if (parameter->type != ECSIParameterType_Struct)
    {
        return true;
    }

    const char *field = nullptr;
    void *memory = ECSIOffers_ReadStruct(state, -1, parameter->structType, &field);
    lua_pop(state, 1);

    if (memory != nullptr)
    {
        ECSIStructs_Push(state, parameter->structType, memory);
        SDL_free(memory);
        return true;
    }

    if (field != nullptr)
    {
        (void)SDL_asprintf(retWhy, "the argument '%s' of '%s' is not of the type %s: its field '%s' is missing or of another type", parameter->name, function->name, type, field);
    }

    return false;
}

/// @brief Reads a result from the Lua stack. As in a call from C, any Lua value is a bool; a text may be missing, which is nil.
/// @return false if it is not of its type.
static bool ECSIOffers_ReadResult(lua_State *state, int index, const ECSIParameter *parameter, ECSValue *retValue)
{
    i64 integer = 0;
    const char *field = nullptr;

    switch (parameter->type)
    {
    case ECSIParameterType_Bool:
        ECSValue_SetBool(retValue, lua_toboolean(state, index) != 0);
        return true;
    case ECSIParameterType_Int64:
        if (!ECSILua_ToInt64(state, index, &integer))
        {
            return false;
        }

        ECSValue_SetInteger(retValue, integer);
        return true;
    case ECSIParameterType_Struct:
    {
        void *memory = ECSIOffers_ReadStruct(state, index, parameter->structType, &field);

        if (memory == nullptr)
        {
            return false;
        }

        ECSIStructs_PushFields(state, parameter->structType, memory);
        SDL_free(memory);
        SHUResult result = ECSILua_GetValue(state, -1, retValue);
        lua_pop(state, 1);
        return result == SHUResult_Ok;
    }
    default:
        return ECSILua_GetValue(state, index, retValue) == SHUResult_Ok &&
               (ECSIOffers_Fits(parameter, retValue) || (parameter->type == ECSIParameterType_String && ECSValue_GetType(retValue) == ECSValueType_Nil));
    }
}

/// @brief Reads what a function gave from the Lua stack: nil for nothing, the value itself for one, and a table by their names for more.
/// @param first Index of the first result on the stack.
/// @param retWhy Why it cannot be read, to free with SDL_free; nullptr without memory.
static bool ECSIOffers_ReadResults(lua_State *state, int first, const ECSIOffer *offer, ECSValue *retResult, char **retWhy)
{
    const ECSIParameter **results = offer->results;

    for (usz i = 0; i < arrlenu(results); i++)
    {
        ECSValue *value = retResult;

        if (arrlenu(results) > 1 && ECSValue_SetTableField(retResult, ECSIOffers_GetName(results[i]), &value))
        {
            return false;
        }

        if (!ECSIOffers_ReadResult(state, first + (int)i, results[i], value))
        {
            (void)SDL_asprintf(retWhy, "what '%s' gave as '%s' is not of the type %s", offer->function->name, ECSIOffers_GetName(results[i]), ECSIOffers_GetTypeName(results[i]));
            return false;
        }
    }

    return true;
}

/// @brief Finds a call that has not ended.
/// @param retCall The call.
/// @return Its position in the array of calls, or the array's length once it has ended.
static usz ECSIOffers_Find(u32 id, ECSIOfferedCall *retCall)
{
    usz index = 0;

    while (index < arrlenu(OFFERS.calls) && OFFERS.calls[index].id != id)
    {
        index++;
    }

    *retCall = index < arrlenu(OFFERS.calls) ? OFFERS.calls[index] : (ECSIOfferedCall){0};
    return index;
}

/// @brief Ends a call: gives what its function gave, or why it gave nothing, to who called. It does nothing once the call has ended.
/// @param result What the function gave, or nullptr when the call failed.
/// @param why Why it failed, which is freed; nullptr when there was no memory for it.
static void ECSIOffers_End(u32 id, const ECSValue *result, char *why)
{
    ECSIOfferedCall call;
    usz index = ECSIOffers_Find(id, &call);

    if (index < arrlenu(OFFERS.calls))
    {
        arrdel(OFFERS.calls, index);

        const char *error = why != nullptr ? why : "out of memory";
        bool stays = call.plugin == nullptr || ECSIPlugin_TakesWork(call.plugin);
        ECSICallback callback;
        ECSIPlugin_Enter(&callback, call.plugin, nullptr, stays ? ECSICallbackType_Plugin : ECSICallbackType_Quiet);
        call.Done(call.data, result, result != nullptr ? nullptr : error);
        (void)ECSIPlugin_Leave(&callback);
    }

    SDL_free(why);
}

/// @brief Ends a call whose function gave something other than a text where it says why it failed.
static void ECSIOffers_EndWithoutReason(const ECSIOfferedCall *call)
{
    char *why = nullptr;
    (void)SDL_asprintf(&why, "'%s' failed, but what it gave as the reason is not a text", call->offer->function->name);
    ECSIOffers_End(call->id, nullptr, why);
}

/// @brief Ends a call with what its function, or its done, gave on the Lua stack: the results, and after them why it failed, if it can fail.
/// @param first Index of the first result on the stack.
/// @return false if a result is not of its type; the call failed then.
static bool ECSIOffers_EndWithResults(lua_State *state, const ECSIOfferedCall *call, int first)
{
    const ECSIOffer *offer = call->offer;
    int last = first + (int)arrlenu(offer->results);

    if (offer->fails && lua_type(state, last) == LUA_TSTRING)
    {
        ECSIOffers_End(call->id, nullptr, SDL_strdup(lua_tostring(state, last)));
        return true;
    }

    if (offer->fails && !lua_isnoneornil(state, last))
    {
        ECSIOffers_EndWithoutReason(call);
        return false;
    }

    ECSValue *result = nullptr;
    char *why = nullptr;
    bool given = ECSValue_Create(&result) == SHUResult_Ok && ECSIOffers_ReadResults(state, first, offer, result, &why);

    // without memory there is no reason either, which is not the function's fault
    bool typed = given || why == nullptr;
    ECSIOffers_End(call->id, given ? result : nullptr, why);
    ECSValue_Destroy(&result);
    return typed;
}

/// @brief The done that an offered function gets, a Lua function whose upvalue is the call's id: it ends the call. Called again, it does nothing.
static int ECSIOffers_Done(lua_State *state)
{
    ECSIOfferedCall call;

    if (ECSIOffers_Find((u32)lua_tonumber(state, lua_upvalueindex(1)), &call) < arrlenu(OFFERS.calls) && !ECSIOffers_EndWithResults(state, &call, 1))
    {
        ECSILua_Misuse(state, "the done of '%s' got other values than its signature %s says", call.offer->function->name, call.offer->function->signature.text);
    }

    return 0;
}

/// @brief Pushes an offered function with the arguments of a call, and its done.
/// @param retWhy Why the arguments are wrong, to free with SDL_free; nullptr without memory.
static bool ECSIOffers_PushCall(lua_State *state, const ECSIOfferedCall *call, const ECSValue *arguments, char **retWhy)
{
    const ECSIOffer *offer = call->offer;
    bool listed = ECSValue_GetListCount(arguments) > 0;

    if (!ECSIOffers_CheckNames(offer, arguments, retWhy))
    {
        return false;
    }

    // a Lua function runs as it is, so its error ends the call; the closure that C calls would report the error and give zeros
    ECSIServices_PushCall(state, offer->function, call->plugin);

    for (usz i = 0; i < arrlenu(offer->arguments); i++)
    {
        const ECSIParameter *parameter = offer->arguments[i];
        const ECSValue *argument = listed ? ECSValue_GetListItem(arguments, i) : ECSValue_GetTableField(arguments, parameter->name);

        if (!ECSIOffers_PushArgument(state, offer->function, parameter, argument, retWhy))
        {
            return false;
        }
    }

    if (offer->later)
    {
        lua_pushnumber(state, (lua_Number)call->id);
        lua_pushcclosure(state, ECSIOffers_Done, 1);
    }

    return true;
}

/// @brief Runs the function of a call. The call ends with it, unless the function's done ends it later.
/// @return false if the arguments are not the function's, so it did not run.
static bool ECSIOffers_Run(const ECSIOfferedCall *call, const ECSValue *arguments)
{
    const ECSIOffer *offer = call->offer;
    const ECSIFunction *function = offer->function;
    lua_State *state = ECSILua_GetState();
    int top = lua_gettop(state);
    char *why = nullptr;

    if (!ECSIOffers_PushCall(state, call, arguments, &why))
    {
        lua_settop(state, top);
        ECSIOffers_End(call->id, nullptr, why);
        return false;
    }

    // what is wrong with the arguments is not the plugin's fault, so a misuse only ends the call (DESIGN 14.2)
    ECSICallback callback;
    ECSIPlugin_Enter(&callback, function->plugin, nullptr, ECSICallbackType_Outside);
    int count = (int)arrlenu(offer->arguments) + (offer->later ? 1 : 0);
    int results = (function->signature.result.type != ECSIParameterType_Void ? 1 : 0) + (int)function->signature.outCount;
    bool raised = ECSILua_Call(state, count, results) != SHUResult_Ok;

    if (raised)
    {
        ECSIPlugin_ReportError(function->plugin, lua_tostring(state, -1));
    }

    bool misused = ECSIPlugin_Leave(&callback);

    if (misused)
    {
        ECSIOffers_End(call->id, nullptr, SDL_strdup(ECSIPlugin_GetLastMisuse()));
    }
    else if (raised)
    {
        // the log has the stack trace, which starts at the message's second line
        const char *message = lua_tostring(state, -1);
        const char *end = SDL_strchr(message, '\n');
        ECSIOffers_End(call->id, nullptr, SDL_strndup(message, end == nullptr ? SDL_strlen(message) : (usz)(end - message)));
    }
    else if (!offer->later)
    {
        (void)ECSIOffers_EndWithResults(state, call, top + 1);
    }
    else if (function->signature.fails && lua_type(state, -1) == LUA_TSTRING)
    {
        // the work did not start, so its done never comes
        ECSIOffers_End(call->id, nullptr, SDL_strdup(lua_tostring(state, -1)));
    }
    else if (function->signature.fails && !lua_isnil(state, -1))
    {
        ECSIOffers_EndWithoutReason(call);
    }

    lua_settop(state, top);
    return true;
}

/// @brief Lists the calls that go with a plugin.
/// @param made The calls that the plugin made, or else those of its functions; nullptr for the plugin is every call.
/// @return Their ids, an stb_ds array; free it with arrfree.
static u32 *ECSIOffers_ListCalls(ECSPlugin plugin, bool made)
{
    u32 *ids = nullptr;

    for (usz i = 0; i < arrlenu(OFFERS.calls); i++)
    {
        const ECSIOfferedCall *call = &OFFERS.calls[i];

        if (plugin == nullptr || (made ? call->plugin : call->offer->function->plugin) == plugin)
        {
            arrput(ids, call->id);
        }
    }

    return ids;
}

/// @brief Ends calls that got no result. What gets an end may end others of them, or make new calls.
/// @param ids Their ids, an stb_ds array, which is freed.
static void ECSIOffers_EndCalls(u32 *ids, const char *why)
{
    for (usz i = 0; i < arrlenu(ids); i++)
    {
        ECSIOffers_End(ids[i], nullptr, SDL_strdup(why));
    }

    arrfree(ids);
}

#pragma endregion Source Only

SHUResult ECSService_OfferOutside(ECSPlugin plugin, const char *name)
{
    ECSILog_CheckMainThread(SHUResult_ErrAssertion);
    ECSILog_Check(plugin != nullptr, SHUResult_ErrAssertion);
    ECSILog_Check(name != nullptr, SHUResult_ErrAssertion);

    char *fullName = nullptr;
    SHU_ReturnResult(ECSIPlugin_MakeFullName(plugin, name, &fullName));
    const ECSIFunction *function = ECSIServices_FindFunction(fullName);
    SDL_free(fullName);

    if (function == nullptr)
    {
        (void)ECS_Check(nullptr, false, "Plugin '%s' has no function '%s' to offer; it is registered first.", ECSIPlugin_GetName(plugin), name);
        return SHUResult_ErrAssertion;
    }

    const char *unfit = ECSIOffers_FindUnfit(&function->signature);

    if (unfit != nullptr)
    {
        (void)ECS_Check(nullptr, false, "'%s' cannot be offered outside the tool with the signature %s: %s.", function->name, function->signature.text, unfit);
        return SHUResult_ErrAssertion;
    }

    if (OFFERS.offers != nullptr && shgeti(OFFERS.offers, function->name) >= 0)
    {
        return SHUResult_Ok;
    }

    ECSIOffer *offer = ECSIOffers_Create(function);

    if (offer == nullptr)
    {
        return SHUResult_ErrAllocation;
    }

    shput(OFFERS.offers, function->name, offer);
    return SHUResult_Ok;
}

SHUResult ECSService_ListOffered(ECSValue *retList)
{
    ECSILog_CheckMainThread(SHUResult_ErrAssertion);
    ECSILog_Check(retList != nullptr, SHUResult_ErrAssertion);

    const ECSIOffer **offers = nullptr;
    SHUResult result = SHUResult_Ok;
    ECSValue_SetTable(retList);

    for (usz i = 0; i < shlenu(OFFERS.offers); i++)
    {
        arrput(offers, OFFERS.offers[i].value);
    }

    SDL_qsort(offers, arrlenu(offers), sizeof(const ECSIOffer *), ECSIOffers_Compare);

    for (usz i = 0; !result && i < arrlenu(offers); i++)
    {
        const ECSIFunction *function = offers[i]->function;
        ECSValue *entry = nullptr;
        result = ECSValue_AddListItem(retList, &entry);
        result = result ? result : ECSIOffers_SetText(entry, "name", function->name);
        result = result ? result : ECSIOffers_SetText(entry, "description", function->description);
        result = result ? result : ECSIOffers_Describe(entry, "parameters", offers[i]->arguments, true);
        result = result ? result : ECSIOffers_Describe(entry, "results", offers[i]->results, false);
    }

    arrfree(offers);
    return result;
}

bool ECSIOffers_Call(ECSPlugin plugin, const char *name, const ECSValue *arguments, ECSServiceDoneFunction Done, void *data)
{
    SDL_assert(name != nullptr);
    SDL_assert(Done != nullptr);

    // shget would allocate a map that is missing
    const ECSIOffer *offer = OFFERS.offers == nullptr ? nullptr : shget(OFFERS.offers, name);
    const ECSIOfferedCall call = {.id = ++OFFERS.lastCall, .offer = offer, .plugin = plugin, .Done = Done, .data = data};
    arrput(OFFERS.calls, call);
    char *why = nullptr;

    // the calls of a plugin that is being disabled have ended before its Destroy, so no more of them wait
    if (OFFERS.ended || (plugin != nullptr && !ECSIPlugin_TakesWork(plugin)))
    {
        (void)SDL_asprintf(&why, "'%s' is not called any more: %s", name, OFFERS.ended ? "the program exits" : "the plugin that calls is disabled");
        ECSIOffers_End(call.id, nullptr, why);
        return false;
    }

    if (offer == nullptr)
    {
        (void)SDL_asprintf(&why, "no function '%s' is offered outside the tool", name);
        ECSIOffers_End(call.id, nullptr, why);
        return false;
    }

    return ECSIOffers_Run(&call, arguments);
}

void ECSService_CallOffered(ECSPlugin plugin, const char *name, const ECSValue *arguments, ECSServiceDoneFunction Done, void *data)
{
    ECSILog_CheckMainThread();
    ECSILog_Check(plugin != nullptr);
    ECSILog_Check(name != nullptr);
    ECSILog_Check(Done != nullptr);

    (void)ECSIOffers_Call(plugin, name, arguments, Done, data);
}

void ECSIOffers_EndCallsOf(ECSPlugin plugin)
{
    OFFERS.ended = OFFERS.ended || plugin == nullptr;
    ECSIOffers_EndCalls(ECSIOffers_ListCalls(plugin, true), plugin == nullptr ? "the program exits before the call ends" : "the plugin that called is disabled");
}

void ECSIOffers_RemovePlugin(ECSPlugin plugin)
{
    SDL_assert(plugin != nullptr);

    u32 *calls = ECSIOffers_ListCalls(plugin, false);

    // backwards, because shdel moves the last offer into the hole
    for (usz i = shlenu(OFFERS.offers); i > 0; i--)
    {
        ECSIOffer *offer = OFFERS.offers[i - 1].value;

        if (offer->function->plugin == plugin)
        {
            (void)shdel(OFFERS.offers, offer->function->name);
            ECSIOffers_Free(offer);
        }
    }

    // who waits for its functions gets an end; they are not offered any more, so none can be called again
    ECSIOffers_EndCalls(calls, "the plugin of the function was disabled");
}

void ECSIOffers_Terminate(void)
{
    for (usz i = 0; i < shlenu(OFFERS.offers); i++)
    {
        ECSIOffers_Free(OFFERS.offers[i].value);
    }

    shfree(OFFERS.offers);
    arrfree(OFFERS.calls);
    SDL_zero(OFFERS);
}
