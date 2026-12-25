#include "runtime/Definitions.h"

#include "base/Text.h"
#include "runtime/Plugins.h"
#include "runtime/Services.h"

#include "lua/compat-5.3.h"

#include "SDL3/SDL.h"
#include "stb/stbSDL3.h"

#pragma region Source Only

/// @brief The methods whose names make them Lua's operators too: a struct type's add is also its +. The Services module, which makes the operators, names them as well.
static const char *const OPENECS_STRUCT_OPERATORS[] = {"add", "sub", "mul", "div", "mod", "pow", "unm", "concat", "eq", "lt", "le", "len", "tostring"};

/// @brief The core's handle types, with their names in Lua's definitions and in C.
static const struct
{
    const char *name;
    const char *luaClass;
    const char *cType; // ends with a space or a '*', so the name follows it
} OPENECS_CORE_HANDLES[] = {
    {"ecs.panel", "ecs.Panel", "ECSPanel "},
    {"ecs.popup", "ecs.Popup", "ECSPopup "},
    {"ecs.surface", "ecs.Surface", "ECSSurface *"},
};

/// @brief Finds one of the core's handle types.
/// @return Its position in OPENECS_CORE_HANDLES, or -1 for another type.
static i32 ECSIDefinition_FindCoreHandle(const ECSIHandleType *type)
{
    for (usz i = 0; i < SDL_arraysize(OPENECS_CORE_HANDLES); i++)
    {
        if (SDL_strcmp(type->name, OPENECS_CORE_HANDLES[i].name) == 0)
        {
            return (i32)i;
        }
    }

    return -1;
}

/// @brief Names a parameter in Lua: the name its signature gives it, or arg1, arg2 and so on.
/// @param retName Room for a name that the signature does not give.
static const char *ECSIDefinition_GetLuaName(ECSIParameter parameter, usz index, SHUSlice retName)
{
    if (parameter.name != nullptr)
    {
        return parameter.name;
    }

    SDL_snprintf(retName.data, retName.size, "arg%zu", index + 1);
    return retName.data;
}

/// @brief Names a parameter in C: as in Lua, but an output is "ret" and its name with a capital first letter, such as retWidth.
/// @param retName Room for the name.
static const char *ECSIDefinition_GetCName(ECSIParameter parameter, usz index, SHUSlice retName)
{
    char luaName[64];
    const char *name = ECSIDefinition_GetLuaName(parameter, index, cs(luaName, sizeof(luaName)));

    if (!parameter.out)
    {
        return name;
    }

    SDL_snprintf(retName.data, retName.size, "ret%c%s", SDL_toupper((unsigned char)name[0]), name + 1);
    return retName.data;
}

static void ECSIDefinition_AddLuaType(ECSIText *text, ECSIParameter parameter);

/// @brief Writes a name in PascalCase, such as CglmVec3 for cglm.vec3, for C's names of plugins and types.
static void ECSIDefinition_ToPascalCase(const char *name, SHUSlice retName);

/// @brief Adds the result and the outputs of a Lua function: the result first, then each output.
/// @param separator What comes before the first of them.
static void ECSIDefinition_AddLuaResults(ECSIText *text, const ECSISignature *signature, const char *separator)
{
    if (signature->result.type != ECSIParameterType_Void)
    {
        ECSIText_Add(text, "%s", separator);
        ECSIDefinition_AddLuaType(text, signature->result);
        separator = ", ";
    }

    for (usz i = 0; i < arrlenu(signature->parameters); i++)
    {
        if (signature->parameters[i].out)
        {
            ECSIText_Add(text, "%s", separator);
            ECSIDefinition_AddLuaType(text, signature->parameters[i]);
            separator = ", ";
        }
    }
}

/// @brief Adds a callback's type for LuaLS, such as "fun(path: string): integer".
static void ECSIDefinition_AddLuaFunction(ECSIText *text, const ECSISignature *signature)
{
    char name[32];
    const char *separator = "";
    ECSIText_Add(text, "fun(");

    for (usz i = 0; i < arrlenu(signature->parameters); i++)
    {
        if (!signature->parameters[i].out)
        {
            ECSIText_Add(text, "%s%s: ", separator, ECSIDefinition_GetLuaName(signature->parameters[i], i, cs(name, sizeof(name))));
            ECSIDefinition_AddLuaType(text, signature->parameters[i]);
            separator = ", ";

            // a callback that tells the end of work gets either what the work gave or why it failed (DESIGN 10.8)
            if (signature->tells && text->length > 0 && text->data[text->length - 1] != '?')
            {
                ECSIText_Add(text, "?");
            }
        }
    }

    ECSIText_Add(text, ")");
    ECSIDefinition_AddLuaResults(text, signature, ": ");
}

/// @brief Adds a parameter's type for LuaLS.
static void ECSIDefinition_AddLuaType(ECSIText *text, ECSIParameter parameter)
{
    static const char *const types[ECSIParameterType_Count] = {"nil", "boolean", "integer", "integer", "number", "number", "ecs.Color", "string", "string", "any", "userdata", "function", "table"};

    if (parameter.type == ECSIParameterType_Callback)
    {
        ECSIText_Add(text, "(");
        ECSIDefinition_AddLuaFunction(text, parameter.callback);
        ECSIText_Add(text, ")?");
    }
    else if (parameter.type == ECSIParameterType_Handle)
    {
        // a plugin's handle type is a class of its definitions, with its methods
        i32 core = ECSIDefinition_FindCoreHandle(parameter.handle);
        ECSIText_Add(text, "%s%s", core >= 0 ? OPENECS_CORE_HANDLES[core].luaClass : parameter.handle->name, parameter.nullable ? "?" : "");
    }
    else if (parameter.type == ECSIParameterType_Value && parameter.luaType != nullptr)
    {
        ECSIText_Add(text, "%s", parameter.luaType);
    }
    else if (parameter.type == ECSIParameterType_Struct)
    {
        // a struct type is a class of its plugin's definitions, with its fields and methods
        ECSIText_Add(text, "%s", parameter.structType->name);
    }
    else
    {
        ECSIText_Add(text, "%s", types[parameter.type]);
    }
}

/// @brief Adds a parameter's C declaration, such as "f32 x", "const char **retName" or "void (*callback)(i32 arg1)".
static void ECSIDefinition_AddCDeclaration(ECSIText *text, ECSIParameter parameter, const char *name);

/// @brief Adds a callback's parameter list in C, such as "(i32 arg1, f32 *retWidth)".
static void ECSIDefinition_AddCParameters(ECSIText *text, const ECSISignature *signature)
{
    char name[64];
    ECSIText_Add(text, "(");

    for (usz i = 0; i < arrlenu(signature->parameters); i++)
    {
        ECSIText_Add(text, "%s", i == 0 ? "" : ", ");
        ECSIDefinition_AddCDeclaration(text, signature->parameters[i], ECSIDefinition_GetCName(signature->parameters[i], i, cs(name, sizeof(name))));
    }

    ECSIText_Add(text, "%s)", arrlenu(signature->parameters) == 0 ? "void" : "");
}

static void ECSIDefinition_AddCDeclaration(ECSIText *text, ECSIParameter parameter, const char *name)
{
    static const char *const types[ECSIParameterType_Count] = {"void", "bool", "i32", "i64", "f32", "f64", "ECSColor", "const char *", "SHUSlice ", "const ECSValue *", "void *", "", ""};
    const char *type = types[parameter.type];

    if (parameter.type == ECSIParameterType_Callback)
    {
        char declarator[80];
        SDL_snprintf(declarator, sizeof(declarator), "(*%s)", name);
        ECSIDefinition_AddCDeclaration(text, parameter.callback->result, declarator);
        ECSIDefinition_AddCParameters(text, parameter.callback);
        return;
    }

    if (parameter.type == ECSIParameterType_Handle)
    {
        i32 core = ECSIDefinition_FindCoreHandle(parameter.handle);
        type = core >= 0 ? OPENECS_CORE_HANDLES[core].cType : "void *";
    }
    else if (parameter.type == ECSIParameterType_Value && parameter.out)
    {
        // an out value is a value that the caller gives and the function fills
        ECSIText_Add(text, "ECSValue *%s", name);
        return;
    }
    else if (parameter.type == ECSIParameterType_Struct)
    {
        // a struct passes by its pointer: one the function reads, or for an output one it fills
        char structName[256];
        ECSIDefinition_ToPascalCase(parameter.structType->name, cs(structName, sizeof(structName)));
        ECSIText_Add(text, "%s%s *%s", parameter.out ? "" : "const ", structName, name);
        return;
    }

    // a type that ends with a pointer or a space needs no space before the name
    usz length = SDL_strlen(type);
    bool joined = length > 0 && (type[length - 1] == '*' || type[length - 1] == ' ');
    ECSIText_Add(text, "%s%s%s%s", type, joined ? "" : " ", parameter.out ? "*" : "", name);
}

/// @brief Adds a file of a plugin's folder to the end of a definition, if the plugin has it.
/// @param comment How a line comment starts in the definition's language.
static void ECSIDefinition_AddFile(ECSIText *text, ECSPlugin provider, const char *name, const char *comment)
{
    char *path = nullptr;
    usz size = 0;
    char *contents = SDL_asprintf(&path, "%s%s", ECSPlugin_GetFolder(provider), name) < 0 ? nullptr : SDL_LoadFile(path, &size);

    if (contents != nullptr)
    {
        ECSIText_Add(text, "\n%s the plugin's own, from its %s\n%s%s", comment, name, contents, size > 0 && contents[size - 1] == '\n' ? "" : "\n");
    }

    SDL_free(contents);
    SDL_free(path);
}

/// @brief Writes a definition file, and frees its text.
static SHUResult ECSIDefinition_Save(const char *folder, const char *name, const char *extension, ECSIText *text)
{
    char *path = nullptr;

    if (text->failed || SDL_asprintf(&path, "%s%s%s", folder, name, extension) < 0)
    {
        SDL_free(text->data);
        return SHUResult_ErrAllocation;
    }

    bool saved = SDL_SaveFile(path, text->data, SDL_strlen(text->data));

    if (!saved)
    {
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "Cannot write '%s': %s", path, SDL_GetError());
    }

    SDL_free(path);
    SDL_free(text->data);
    return saved ? SHUResult_Ok : SHUResult_ErrFile;
}

/// @brief Turns a plugin's name into the start of C names: "sketch_c" becomes "SketchC".
static void ECSIDefinition_ToPascalCase(const char *name, SHUSlice retName)
{
    char *written = retName.data;
    usz length = 0;
    bool upper = true;

    for (const char *character = name; *character != '\0' && length + 1 < retName.size; character++)
    {
        if (!SDL_isalnum((unsigned char)*character))
        {
            upper = true;
            continue;
        }

        written[length++] = upper ? (char)SDL_toupper((unsigned char)*character) : *character;
        upper = false;
    }

    written[length] = '\0';
}

/// @brief Turns a function's local name into a C member name: dots become underscores.
static void ECSIDefinition_ToMemberName(const char *local, SHUSlice retName)
{
    SDL_strlcpy(retName.data, local, retName.size);

    for (char *character = retName.data; *character != '\0'; character++)
    {
        if (*character == '.')
        {
            *character = '_';
        }
    }
}

/// @brief Adds a ---@return line for a result or an output; LuaLS reads a description after a name, or after # without one.
static void ECSIDefinition_AddLuaReturn(ECSIText *lua, ECSIParameter result)
{
    ECSIText_Add(lua, "---@return ");
    ECSIDefinition_AddLuaType(lua, result);

    if (result.name != nullptr)
    {
        ECSIText_Add(lua, " %s", result.name);
    }

    if (result.documentation != nullptr)
    {
        ECSIText_Add(lua, "%s%s", result.name == nullptr ? " # " : " ", result.documentation);
    }

    ECSIText_Add(lua, "\n");
}

/// @brief Adds a function to a Lua definition: its description, parameters, result and outputs, then the function, as a field of a table or a method.
/// @param owner The table, such as "Web" or "WebSocket".
/// @param name The function's name in the table.
/// @param method Whether it is a method, whose first parameter is the handle it is called on.
static void ECSIDefinition_AddLuaFunctionOf(ECSIText *lua, const ECSIFunction *function, const char *owner, const char *name, bool method)
{
    const ECSISignature *signature = &function->signature;
    usz first = method ? 1 : 0;
    char parameterName[32];
    ECSIText_Add(lua, "\n---%s\n", function->description);

    for (usz i = first; i < arrlenu(signature->parameters); i++)
    {
        ECSIParameter parameter = signature->parameters[i];

        if (!parameter.out)
        {
            ECSIText_Add(lua, "---@param %s ", ECSIDefinition_GetLuaName(parameter, i, cs(parameterName, sizeof(parameterName))));

            // a C function takes its buffers' bytes from more than strings (DESIGN 10.7)
            if (parameter.type == ECSIParameterType_Buffer && function->lua == LUA_NOREF)
            {
                ECSIText_Add(lua, "string|string.buffer|ffi.cdata*");
            }
            else
            {
                ECSIDefinition_AddLuaType(lua, parameter);
            }

            ECSIText_Add(lua, "%s%s\n", parameter.documentation == nullptr ? "" : " ", parameter.documentation == nullptr ? "" : parameter.documentation);
        }
    }

    // the result first, then the outputs
    if (signature->result.type != ECSIParameterType_Void)
    {
        ECSIDefinition_AddLuaReturn(lua, signature->result);
    }

    for (usz i = 0; i < arrlenu(signature->parameters); i++)
    {
        if (signature->parameters[i].out)
        {
            ECSIDefinition_AddLuaReturn(lua, signature->parameters[i]);
        }
    }

    // a local name with dots is in the namespaces that its parts name, such as json.read
    ECSIText_Add(lua, method ? "function %s:%s(" : "function %s.%s(", owner, name);

    const char *separator = "";

    for (usz i = first; i < arrlenu(signature->parameters); i++)
    {
        if (!signature->parameters[i].out)
        {
            ECSIText_Add(lua, "%s%s", separator, ECSIDefinition_GetLuaName(signature->parameters[i], i, cs(parameterName, sizeof(parameterName))));
            separator = ", ";
        }
    }

    ECSIText_Add(lua, ") end\n");
}

/// @brief Declares the namespaces of a function's name that the function before it, in sorted order, did not declare: each a class, such as parse.json, and a table of the plugin's table.
static void ECSIDefinition_AddLuaNamespaces(ECSIText *lua, const char *owner, const char *name, const char *previous)
{
    const char *local = SDL_strchr(name, '.') + 1;

    for (const char *dot = SDL_strchr(local, '.'); dot != nullptr; dot = SDL_strchr(dot + 1, '.'))
    {
        usz length = (usz)(dot - name);

        // the previous function has this namespace too, so it is declared already
        if (SDL_strncmp(name, previous, length) == 0 && previous[length] == '.')
        {
            continue;
        }

        const char *plugin = SDL_strchr(name, '.');
        ECSIText_Add(lua, "\n---The functions of %.*s.\n---@class %.*s\n%s%.*s = {}\n", (int)length, name, (int)length, name, owner, (int)(dot - plugin), plugin);
    }
}

/// @brief Adds the Lua type of a struct field's one value.
static void ECSIDefinition_AddLuaFieldType(ECSIText *lua, const ECSIStructField *field)
{
    ECSIParameter parameter = {.type = field->type, .structType = (ECSIStructType *)field->structType};
    ECSIDefinition_AddLuaType(lua, parameter);
}

/// @brief Adds a struct type's class: its fields, a list's values, the operators its methods make, and its methods.
static void ECSIDefinition_AddLuaStruct(ECSIText *lua, const ECSIStructType *type)
{
    char className[256];
    ECSIDefinition_ToPascalCase(type->name, cs(className, sizeof(className)));
    bool list = type->fields[0].name == nullptr;
    ECSIText_Add(lua, "\n---A struct of the type %s: plain data, cdata of its own FFI type; a function also takes a table of its fields.\n---@class %s", type->name, type->name);

    if (list)
    {
        ECSIText_Add(lua, ": { [integer]: ");
        ECSIDefinition_AddLuaFieldType(lua, &type->fields[0]);
        ECSIText_Add(lua, " }");
    }

    ECSIText_Add(lua, "\n");

    for (usz i = 0; !list && i < arrlenu(type->fields); i++)
    {
        ECSIText_Add(lua, "---@field %s ", type->fields[i].name);
        ECSIDefinition_AddLuaFieldType(lua, &type->fields[i]);
        ECSIText_Add(lua, "%s\n", type->fields[i].count > 0 ? "[]" : "");
    }

    // an operator's result is its function's first output, or its result, as Lua gets it
    for (usz i = 0; i < arrlenu(type->methods); i++)
    {
        for (usz j = 0; j < SDL_arraysize(OPENECS_STRUCT_OPERATORS); j++)
        {
            const ECSISignature *signature = &type->targets[i]->signature;

            if (SDL_strcmp(type->methods[i], OPENECS_STRUCT_OPERATORS[j]) != 0 || SDL_strcmp(type->methods[i], "tostring") == 0 || SDL_strcmp(type->methods[i], "eq") == 0)
            {
                continue;
            }

            ECSIText_Add(lua, "---@operator %s", type->methods[i]);

            if (arrlenu(signature->parameters) > 1 && !signature->parameters[1].out)
            {
                ECSIText_Add(lua, "(");
                ECSIDefinition_AddLuaType(lua, signature->parameters[1]);
                ECSIText_Add(lua, ")");
            }

            ECSIText_Add(lua, ": ");
            ECSIDefinition_AddLuaResults(lua, signature, "");
            ECSIText_Add(lua, "\n");
        }
    }

    ECSIText_Add(lua, "local %s = {}\n", className);

    for (usz i = 0; i < arrlenu(type->methods); i++)
    {
        ECSIDefinition_AddLuaFunctionOf(lua, type->targets[i], className, type->methods[i], true);
    }
}

/// @brief Writes the Lua definitions of a plugin's functions and handle types, for editors.
static SHUResult ECSIDefinition_WriteLua(ECSPlugin provider, const char *folder)
{
    const char *plugin = ECSIPlugin_GetName(provider);
    char pascal[128];
    ECSIDefinition_ToPascalCase(plugin, cs(pascal, sizeof(pascal)));

    ECSIText lua = {0};
    ECSIText_Add(&lua, "---@meta %s\n-- The functions of the plugin %s, for editors. OpenECS --definitions wrote this file.\n-- A Lua plugin whose manifest depends on %s gets them with require(\"%s\").\n\n---@class %s\nlocal %s = {}\n", plugin, plugin, plugin, plugin, plugin, pascal);

    const ECSIFunction **functions = ECSIServices_ListFunctions(provider);

    for (usz i = 0; i < arrlenu(functions); i++)
    {
        const char *local = SDL_strchr(functions[i]->name, '.') + 1;
        ECSIDefinition_AddLuaNamespaces(&lua, pascal, functions[i]->name, i > 0 ? functions[i - 1]->name : "");
        ECSIDefinition_AddLuaFunctionOf(&lua, functions[i], pascal, local, false);
    }

    arrfree(functions);

    // each of the plugin's struct types is a class of its fields, with its operators and methods
    const ECSIStructType **structTypes = ECSIServices_ListStructTypes(provider);

    for (usz i = 0; i < arrlenu(structTypes); i++)
    {
        ECSIDefinition_AddLuaStruct(&lua, structTypes[i]);
    }

    arrfree(structTypes);

    // each of the plugin's handle types is a class, with its methods
    const ECSIHandleType **handleTypes = ECSIServices_ListHandleTypes(provider);

    for (usz i = 0; i < arrlenu(handleTypes); i++)
    {
        const ECSIHandleType *type = handleTypes[i];
        char className[256];
        ECSIDefinition_ToPascalCase(type->name, cs(className, sizeof(className)));
        ECSIText_Add(&lua, "\n---A handle of the type %s.\n---@class %s : ecs.Handle\nlocal %s = {}\n", type->name, type->name, className);

        for (usz j = 0; j < arrlenu(type->methods); j++)
        {
            ECSIDefinition_AddLuaFunctionOf(&lua, type->targets[j], className, type->methods[j], true);
        }
    }

    arrfree(handleTypes);

    // the classes that the plugin's value<...> types name, from its types.lua, which holds only annotations
    ECSIDefinition_AddFile(&lua, provider, "types.lua", "--");
    ECSIText_Add(&lua, "\nreturn %s\n", pascal);
    return ECSIDefinition_Save(folder, plugin, ".lua", &lua);
}

/// @brief Adds a struct type's C declaration, such as "typedef struct CglmVec3 { f32 x; f32 y; f32 z; } CglmVec3;", with a list's length after its field.
static void ECSIDefinition_AddCStruct(ECSIText *header, const ECSIStructType *type)
{
    char className[256];
    ECSIDefinition_ToPascalCase(type->name, cs(className, sizeof(className)));
    ECSIText_Add(header, "\n/// @brief A struct of the type %s: plain data, which the plugin's functions take and give by pointer.\ntypedef struct %s\n{\n", type->name, className);

    for (usz i = 0; i < arrlenu(type->fields); i++)
    {
        const ECSIStructField *field = &type->fields[i];
        char fieldName[80];
        SDL_snprintf(fieldName, sizeof(fieldName), "%s", field->name != nullptr ? field->name : "values");

        if (field->count > 0)
        {
            SDL_snprintf(fieldName + SDL_strlen(fieldName), sizeof(fieldName) - SDL_strlen(fieldName), "[%zu]", field->count);
        }

        if (field->type == ECSIParameterType_Struct)
        {
            char nestedName[256];
            ECSIDefinition_ToPascalCase(field->structType->name, cs(nestedName, sizeof(nestedName)));
            ECSIText_Add(header, "    %s %s;\n", nestedName, fieldName);
        }
        else
        {
            ECSIText_Add(header, "    ");
            ECSIDefinition_AddCDeclaration(header, (ECSIParameter){.type = field->type}, fieldName);
            ECSIText_Add(header, ";\n");
        }
    }

    ECSIText_Add(header, "} %s;\n", className);
}

/// @brief Writes the C header of a plugin's functions: a struct of function pointers, and the function that fills it.
static SHUResult ECSIDefinition_WriteC(ECSPlugin provider, const char *folder)
{
    const char *plugin = ECSIPlugin_GetName(provider);
    char pascal[128];
    char member[256];
    ECSIDefinition_ToPascalCase(plugin, cs(pascal, sizeof(pascal)));

    ECSIText header = {0};
    ECSIText_Add(&header, "// The functions of the plugin %s, for plugins in C. OpenECS --definitions wrote this file.\n#pragma once\n\n#include \"OpenECS.h\"\n", plugin);

    // each of the plugin's struct types, laid out as the core lays it out
    const ECSIStructType **structTypes = ECSIServices_ListStructTypes(provider);

    for (usz i = 0; i < arrlenu(structTypes); i++)
    {
        ECSIDefinition_AddCStruct(&header, structTypes[i]);
    }

    arrfree(structTypes);

    ECSIText_Add(&header, "\n/// @brief The functions of the plugin %s. %sFunctions_Get fills them.\ntypedef struct %sFunctions\n{\n", plugin, pascal, pascal);

    const ECSIFunction **functions = ECSIServices_ListFunctions(provider);

    for (usz i = 0; i < arrlenu(functions); i++)
    {
        const ECSIFunction *function = functions[i];
        const ECSISignature *signature = &function->signature;

        // a member that points to the function
        ECSIText_Add(&header, "    /// @brief %s\n", function->description);

        for (usz j = 0; j < arrlenu(signature->parameters); j++)
        {
            char name[64];

            if (signature->parameters[j].documentation != nullptr)
            {
                ECSIText_Add(&header, "    /// @param %s %s\n", ECSIDefinition_GetCName(signature->parameters[j], j, cs(name, sizeof(name))), signature->parameters[j].documentation);
            }
        }

        if (signature->result.documentation != nullptr)
        {
            ECSIText_Add(&header, "    /// @return %s\n", signature->result.documentation);
        }

        char declarator[300];
        ECSIDefinition_ToMemberName(SDL_strchr(function->name, '.') + 1, cs(member, sizeof(member)));
        SDL_snprintf(declarator, sizeof(declarator), "(*%s)", member);
        ECSIText_Add(&header, "    ");
        ECSIDefinition_AddCDeclaration(&header, signature->result, declarator);
        ECSIDefinition_AddCParameters(&header, signature);
        ECSIText_Add(&header, ";\n");
    }

    ECSIText_Add(&header, "} %sFunctions;\n\n/// @brief Looks up every function of the plugin %s. Call it from ECSPlugin_Init; the plugin's manifest must depend on %s.\n/// @return SHUResult_Ok, or the error of the first function that cannot be looked up.\nstatic inline SHUResult %sFunctions_Get(ECSPlugin plugin, %sFunctions *retFunctions)\n{\n    ECSFunction function = nullptr;\n", pascal, plugin, plugin, pascal, pascal);

    for (usz i = 0; i < arrlenu(functions); i++)
    {
        ECSIDefinition_ToMemberName(SDL_strchr(functions[i]->name, '.') + 1, cs(member, sizeof(member)));
        ECSIText_Add(&header, "\n    SHU_ReturnResult(ECSService_GetFunction(plugin, &function, \"%s\", \"%s\"));\n    retFunctions->%s = (typeof(retFunctions->%s))function;\n", functions[i]->name, functions[i]->signature.text, member, member);
    }

    arrfree(functions);

    ECSIText_Add(&header, "\n    return SHUResult_Ok;\n}\n");

    // what the plugin gives C plugins beside its functions, such as macros, from its header.h
    ECSIDefinition_AddFile(&header, provider, "header.h", "//");
    return ECSIDefinition_Save(folder, plugin, ".h", &header);
}

#pragma endregion Source Only

SHUResult ECSIDefinitions_WriteInterface(const char *folder)
{
    SDL_assert(folder != nullptr);

    for (usz i = 0; i < ECSI_INTERFACE_FILE_COUNT; i++)
    {
        const ECSIInterfaceFile *file = &ECSI_INTERFACE_FILES[i];
        char *path = nullptr;

        if (SDL_asprintf(&path, "%s%s", folder, file->name) < 0)
        {
            return SHUResult_ErrAllocation;
        }

        bool saved = SDL_SaveFile(path, file->data, file->size);

        if (!saved)
        {
            SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "Cannot write '%s': %s", path, SDL_GetError());
        }

        SDL_free(path);
        SHU_ReturnResult(saved ? SHUResult_Ok : SHUResult_ErrFile);
    }

    return SHUResult_Ok;
}

SHUResult ECSIDefinitions_WritePlugin(ECSPlugin provider, const char *folder)
{
    SDL_assert(provider != nullptr);
    SDL_assert(folder != nullptr);

    SHUResult result = ECSIDefinition_WriteLua(provider, folder);
    SHUResult written = ECSIDefinition_WriteC(provider, folder);
    return result ? result : written;
}
