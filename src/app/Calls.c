#include "app/Calls.h"

#include "base/Log.h"
#include "base/Lua.h"
#include "runtime/Services.h"

#include "SDL3/SDL.h"
#include "stb/stbSDL3.h"

#include <errno.h>
#include <stdio.h>
#include <string.h>

#if defined(SDL_PLATFORM_WINDOWS)
#include <fcntl.h>
#include <io.h>
#endif

#pragma region Source Only

/// @brief How much of standard input is read at a time, in bytes.
#define OPENECS_CALLS_READ_SIZE 65536

static struct
{
    const char *name; // the function, or nullptr when no call was asked for
    char **arguments;
    usz count;
    bool made;
    bool ended;
    bool bytes; // the function gives a buffer, which is printed as it is
    int status;
} CALLS = {0};

/// @brief Whether two texts are the same.
static bool ECSICalls_Is(const char *text, const char *other)
{
    return SDL_strcmp(text, other) == 0;
}

/// @brief Gets a named text of a table, or an empty one.
static const char *ECSICalls_GetText(const ECSValue *table, const char *name)
{
    return ECSValue_GetString(ECSValue_GetTableField(table, name), "");
}

/// @brief Lets a stream carry bytes: Windows changes the ends of lines in a stream of text.
static void ECSICalls_SetBinary(FILE *stream)
{
#if defined(SDL_PLATFORM_WINDOWS)
    (void)_setmode(_fileno(stream), _O_BINARY);
#else
    (void)stream;
#endif
}

#pragma region Arguments

/// @brief Reads a number as data writes it, such as 12, -0.5, 0x10 or 1e3. A date, such as 2026-12-25, is none.
static bool ECSICalls_ReadNumber(const char *text, ECSValue *retValue)
{
    const char *digits = text[0] == '-' ? text + 1 : text;

    if (!SDL_isdigit(digits[0]) && !(digits[0] == '.' && SDL_isdigit(digits[1])))
    {
        return false;
    }

    char *end = nullptr;
    bool hexadecimal = digits[0] == '0' && (digits[1] == 'x' || digits[1] == 'X');
    i64 integer = SDL_strtoll(text, &end, hexadecimal ? 16 : 10);

    if (*end == '\0' && integer != SDL_MIN_SINT64 && integer != SDL_MAX_SINT64)
    {
        ECSValue_SetInteger(retValue, integer);
        return true;
    }

    f64 number = SDL_strtod(text, &end);
    ECSValue_SetNumber(retValue, number);
    return *end == '\0';
}

/// @brief Reads an argument that may be any data, as a preset writes it: a table, a text in quotes, a number, true, false or nil. Other text is itself.
/// @param retWhy Why it is no table, to free with SDL_free; nullptr without memory.
static bool ECSICalls_ReadData(const char *text, ECSValue *retValue, char **retWhy)
{
    const char *first = text;

    while (SDL_isspace(*first))
    {
        first++;
    }

    if (*first == '{')
    {
        return ECSILua_ReadText(text, retValue, retWhy);
    }

    // a text that only starts with a quote, such as 'tis, is itself
    if (*first == '"' || *first == '\'')
    {
        char *why = nullptr;
        bool quoted = ECSILua_ReadText(text, retValue, &why);
        SDL_free(why);
        return quoted || ECSValue_SetString(retValue, text) == SHUResult_Ok;
    }

    if (ECSICalls_Is(text, "true") || ECSICalls_Is(text, "false"))
    {
        ECSValue_SetBool(retValue, text[0] == 't');
        return true;
    }

    if (ECSICalls_Is(text, "nil"))
    {
        ECSValue_SetNil(retValue);
        return true;
    }

    return ECSICalls_ReadNumber(text, retValue) || ECSValue_SetString(retValue, text) == SHUResult_Ok;
}

/// @brief Reads the bytes of standard input for a buffer, to its end.
/// @param retWhy Why they cannot be read, to free with SDL_free; nullptr without memory.
static bool ECSICalls_ReadInput(ECSValue *retValue, char **retWhy)
{
    u8 *bytes = nullptr;
    usz size = 0;
    ECSICalls_SetBinary(stdin);

    do
    {
        u8 *part = arraddnptr(bytes, OPENECS_CALLS_READ_SIZE);
        size = fread(part, 1, OPENECS_CALLS_READ_SIZE, stdin);
        arrsetlen(bytes, arrlenu(bytes) - OPENECS_CALLS_READ_SIZE + size);
    } while (size > 0);

    // no function gets a part of what was written, such as when Ctrl+C ends the reading
    bool read = ferror(stdin) == 0;
    *retWhy = read ? nullptr : SDL_strdup(strerror(errno));
    read = read && ECSValue_SetBuffer(retValue, (SHUSliceView){.data = bytes, .size = arrlenu(bytes)}) == SHUResult_Ok;
    arrfree(bytes);
    return read;
}

/// @brief Reads the bytes for a buffer: a file's, or those of standard input for "-", as a command line cannot hold them.
/// @param retWhy Why they cannot be read, to free with SDL_free; nullptr without memory.
static bool ECSICalls_ReadBytes(const char *path, ECSValue *retValue, char **retWhy)
{
    if (ECSICalls_Is(path, "-"))
    {
        return ECSICalls_ReadInput(retValue, retWhy);
    }

    usz size = 0;
    void *bytes = SDL_LoadFile(path, &size);

    if (bytes == nullptr)
    {
        *retWhy = SDL_strdup(SDL_GetError());
        return false;
    }

    SHUResult result = ECSValue_SetBuffer(retValue, (SHUSliceView){.data = bytes, .size = size});
    SDL_free(bytes);
    return result == SHUResult_Ok;
}

/// @brief Reads an argument by its type. What is not of its type stays a text, which the call refuses.
/// @param parameter What ECSService_ListOffered says of it, or nullptr when the function takes no more arguments.
/// @param retWhy Why it cannot be read, to free with SDL_free; nullptr without memory.
static bool ECSICalls_ReadArgument(const char *text, const ECSValue *parameter, ECSValue *retValue, char **retWhy)
{
    const char *type = ECSICalls_GetText(parameter, "type");

    if (ECSICalls_Is(type, "value") || ECSICalls_Is(type, "struct"))
    {
        return ECSICalls_ReadData(text, retValue, retWhy);
    }

    if (ECSICalls_Is(type, "buffer"))
    {
        return ECSICalls_ReadBytes(text, retValue, retWhy);
    }

    if (ECSICalls_Is(type, "bool") && (ECSICalls_Is(text, "true") || ECSICalls_Is(text, "false")))
    {
        ECSValue_SetBool(retValue, text[0] == 't');
        return true;
    }

    bool number = ECSICalls_Is(type, "int") || ECSICalls_Is(type, "int64") || ECSICalls_Is(type, "float") || ECSICalls_Is(type, "double");
    return (number && ECSICalls_ReadNumber(text, retValue)) || ECSValue_SetString(retValue, text) == SHUResult_Ok;
}

/// @brief Finds a function among those that are offered.
/// @return What ECSService_ListOffered says of it, or nullptr.
static const ECSValue *ECSICalls_Find(const ECSValue *offered, const char *name)
{
    for (usz i = 0; i < ECSValue_GetListCount(offered); i++)
    {
        const ECSValue *function = ECSValue_GetListItem(offered, i);

        if (ECSICalls_Is(ECSICalls_GetText(function, "name"), name))
        {
            return function;
        }
    }

    return nullptr;
}

/// @brief Reads the arguments of the call into a list, by the types of the function's parameters.
/// @param retWhy Why one cannot be read, to free with SDL_free; nullptr without memory.
static bool ECSICalls_ReadArguments(const ECSValue *function, ECSValue *retList, char **retWhy)
{
    const ECSValue *parameters = ECSValue_GetTableField(function, "parameters");
    ECSValue_SetTable(retList);

    for (usz i = 0; i < CALLS.count; i++)
    {
        const ECSValue *parameter = ECSValue_GetListItem(parameters, i);
        ECSValue *argument = nullptr;
        char *why = nullptr;

        if (ECSValue_AddListItem(retList, &argument) == SHUResult_Ok && ECSICalls_ReadArgument(CALLS.arguments[i], parameter, argument, &why))
        {
            continue;
        }

        if (why != nullptr)
        {
            bool bytes = ECSICalls_Is(ECSICalls_GetText(parameter, "type"), "buffer");
            const char *kind = bytes ? "is the path of a file, or - for the standard input" : "is not a table as Lua writes it, such as { done = true }";
            (void)SDL_asprintf(retWhy, "the argument '%s' of '%s' %s: %s", ECSICalls_GetText(parameter, "name"), CALLS.name, kind, why);
        }

        SDL_free(why);
        return false;
    }

    return true;
}

#pragma endregion Arguments

/// @brief Prints what a function gave: a text and a buffer as they are, and anything else as data on one line; nothing for nil.
/// @return false if it is not written, such as to a full disk.
static bool ECSICalls_PrintResult(const ECSValue *result)
{
    ECSValueType type = ECSValue_GetType(result);

    if (type == ECSValueType_String || type == ECSValueType_Buffer)
    {
        SHUSlice text = ECSValue_GetBuffer(result, (SHUSlice){0});

        if (CALLS.bytes)
        {
            ECSICalls_SetBinary(stdout);
        }

        (void)fwrite(text.data, 1, text.size, stdout);

        // a text ends its line, once
        if (!CALLS.bytes && (text.size == 0 || ((const char *)text.data)[text.size - 1] != '\n'))
        {
            (void)fputc('\n', stdout);
        }
    }
    else if (type != ECSValueType_Nil)
    {
        char *data = ECSILua_WriteText(result);

        if (data == nullptr)
        {
            return false;
        }

        (void)puts(data);
        SDL_free(data);
    }

    return fflush(stdout) == 0 && ferror(stdout) == 0;
}

/// @brief Ends the program's one call: its result goes to standard output, and why it failed to standard error.
static void ECSICalls_Done(void *data, const ECSValue *result, const char *error)
{
    (void)data;
    CALLS.ended = true;
    error = error == nullptr && !ECSICalls_PrintResult(result) ? "the result cannot be written" : error;
    CALLS.status = error == nullptr ? 0 : 1;

    if (error != nullptr)
    {
        fprintf(stderr, "OpenECS: %s\n", error);
    }
}

/// @brief Makes the call.
/// @return false if the call itself is wrong, so its function did not run.
static bool ECSICalls_Make(void)
{
    ECSValue *offered = nullptr;
    ECSValue *arguments = nullptr;
    char *why = nullptr;
    bool ran = false;

    if (ECSValue_Create(&offered) == SHUResult_Ok && ECSValue_Create(&arguments) == SHUResult_Ok && ECSService_ListOffered(offered) == SHUResult_Ok)
    {
        const ECSValue *function = ECSICalls_Find(offered, CALLS.name);
        const ECSValue *results = ECSValue_GetTableField(function, "results");
        CALLS.bytes = ECSValue_GetListCount(results) == 1 && ECSICalls_Is(ECSICalls_GetText(ECSValue_GetListItem(results, 0), "type"), "buffer");

        // a function that is not offered takes nothing, and its call says so
        if (ECSICalls_ReadArguments(function, arguments, &why))
        {
            ran = ECSIServices_CallOffered(nullptr, CALLS.name, arguments, ECSICalls_Done, nullptr);
        }
    }

    if (!ran && !CALLS.ended)
    {
        ECSICalls_Done(nullptr, nullptr, why != nullptr ? why : "out of memory");
    }

    SDL_free(why);
    ECSValue_Destroy(&arguments);
    ECSValue_Destroy(&offered);
    return ran;
}

#pragma region List

/// @brief The widest type that the list of functions makes room for beside its description, in characters.
#define OPENECS_CALLS_TYPE_WIDTH 24

/// @brief The colours of the list on a terminal, as those of the help, or empty texts.
typedef struct ECSICallsColors
{
    const char *function;
    const char *parameter;
    const char *end; // the code that ends a colour
} ECSICallsColors;

/// @brief Adds a part to a text, an stb_ds array.
static void ECSICalls_Add(char **text, const char *part)
{
    usz length = SDL_strlen(part);
    char *place = arraddnptr(*text, length);
    SDL_memcpy(place, part, length);
}

static void ECSICalls_AddType(char **text, const ECSValue *entry);

/// @brief Adds a table of named types, as a call writes a struct and prints several results, such as { x = float, y = float }.
static void ECSICalls_AddTable(char **text, const ECSValue *entries)
{
    ECSICalls_Add(text, "{ ");

    for (usz i = 0; i < ECSValue_GetListCount(entries); i++)
    {
        const ECSValue *entry = ECSValue_GetListItem(entries, i);
        const char *name = ECSICalls_GetText(entry, "name");
        ECSICalls_Add(text, i == 0 ? "" : ", ");
        ECSICalls_Add(text, name);

        // the one list that a list struct is has no name
        ECSICalls_Add(text, name[0] == '\0' ? "" : " = ");
        ECSICalls_AddType(text, entry);
    }

    ECSICalls_Add(text, " }");
}

/// @brief Adds a type: a struct's fields, the Lua type that a value names, or the name of the type, which for a list of a fixed length is as int[2].
static void ECSICalls_AddType(char **text, const ECSValue *entry)
{
    const ECSValue *fields = ECSValue_GetTableField(entry, "fields");
    const char *luaType = ECSICalls_GetText(entry, "luaType");
    i64 count = ECSValue_GetInteger(ECSValue_GetTableField(entry, "count"), 0);

    if (fields != nullptr)
    {
        ECSICalls_AddTable(text, fields);
    }
    else if (ECSValue_GetBool(ECSValue_GetTableField(entry, "path"), false))
    {
        ECSICalls_Add(text, "path");
    }
    else
    {
        ECSICalls_Add(text, luaType[0] != '\0' ? luaType : ECSICalls_GetText(entry, "type"));
    }

    if (count > 0)
    {
        char length[32];
        SDL_snprintf(length, sizeof(length), "[%" SDL_PRIs64 "]", count);
        ECSICalls_Add(text, length);
    }
}

/// @brief Gives the text of a parameter's type, as a call writes it: the bytes of a buffer come from a file or the standard input.
/// @return The text, an stb_ds array; free it with arrfree.
static char *ECSICalls_DescribeArgument(const ECSValue *parameter)
{
    char *text = nullptr;

    if (ECSICalls_Is(ECSICalls_GetText(parameter, "type"), "buffer"))
    {
        ECSICalls_Add(&text, "file or -");
    }
    else
    {
        ECSICalls_AddType(&text, parameter);
    }

    arrput(text, '\0');
    return text;
}

/// @brief Prints a text of any number of lines, each after two spaces.
static void ECSICalls_PrintLines(const char *text)
{
    while (*text != '\0')
    {
        const char *end = SDL_strchr(text, '\n');
        usz length = end == nullptr ? SDL_strlen(text) : (usz)(end - text);
        printf("  %.*s\n", (int)length, text);
        text += text[length] == '\0' ? length : length + 1;
    }
}

/// @brief Prints what a call writes for a function: a line for each parameter, with its type and what it is, in columns.
static void ECSICalls_PrintParameters(const ECSValue *parameters, const ECSICallsColors *colors)
{
    usz count = ECSValue_GetListCount(parameters);
    usz nameWidth = 0;
    usz typeWidth = 0;
    char **types = nullptr;

    for (usz i = 0; i < count; i++)
    {
        const ECSValue *parameter = ECSValue_GetListItem(parameters, i);
        usz nameLength = SDL_strlen(ECSICalls_GetText(parameter, "name"));
        char *type = ECSICalls_DescribeArgument(parameter);
        usz typeLength = SDL_strlen(type);
        nameWidth = SDL_max(nameWidth, nameLength);
        typeWidth = typeLength <= OPENECS_CALLS_TYPE_WIDTH ? SDL_max(typeWidth, typeLength) : typeWidth;
        arrput(types, type);
    }

    for (usz i = 0; i < count; i++)
    {
        const ECSValue *parameter = ECSValue_GetListItem(parameters, i);
        const char *description = ECSICalls_GetText(parameter, "description");
        printf("  %s%-*s%s  ", colors->parameter, (int)nameWidth, ECSICalls_GetText(parameter, "name"), colors->end);
        printf("%-*s", description[0] == '\0' ? 0 : (int)typeWidth, types[i]);
        printf("%s%s\n", description[0] == '\0' ? "" : "  ", description);
        arrfree(types[i]);
    }

    arrfree(types);
}

/// @brief Prints what a call of a function prints: the type of its result, with what it is, or the table of its results by their names.
static void ECSICalls_PrintResults(const ECSValue *results)
{
    usz count = ECSValue_GetListCount(results);
    const ECSValue *first = ECSValue_GetListItem(results, 0);
    const char *description = count == 1 ? ECSICalls_GetText(first, "description") : "";
    const char *name = count == 1 ? ECSICalls_GetText(first, "name") : "result";

    if (count == 0)
    {
        return;
    }

    char *text = nullptr;

    if (count == 1)
    {
        ECSICalls_AddType(&text, first);
    }
    else
    {
        ECSICalls_AddTable(&text, results);
    }

    // an output that nothing describes is described by its name; a function's own result has none
    description = description[0] == '\0' && !ECSICalls_Is(name, "result") ? name : description;
    ECSICalls_Add(&text, description[0] == '\0' ? "" : "  ");
    ECSICalls_Add(&text, description);
    printf("  -> %.*s\n", (int)arrlenu(text), text);
    arrfree(text);
}

/// @brief Prints a function: what a call writes, what the function does, its parameters, and what the call prints.
static void ECSICalls_PrintFunction(const ECSValue *function, const ECSICallsColors *colors)
{
    const ECSValue *parameters = ECSValue_GetTableField(function, "parameters");
    printf("%s%s%s", colors->function, ECSICalls_GetText(function, "name"), colors->end);

    for (usz i = 0; i < ECSValue_GetListCount(parameters); i++)
    {
        const ECSValue *parameter = ECSValue_GetListItem(parameters, i);
        bool optional = ECSValue_GetBool(ECSValue_GetTableField(parameter, "optional"), false);
        printf(" %s%s%s%s%s", optional ? "[" : "", colors->parameter, ECSICalls_GetText(parameter, "name"), colors->end, optional ? "]" : "");
    }

    printf("\n");
    ECSICalls_PrintLines(ECSICalls_GetText(function, "description"));
    ECSICalls_PrintParameters(parameters, colors);
    ECSICalls_PrintResults(ECSValue_GetTableField(function, "results"));
}

#pragma endregion List

#pragma endregion Source Only

void ECSICalls_Ask(const char *name, char **arguments, usz count)
{
    SDL_assert(name != nullptr);

    CALLS.name = name;
    CALLS.arguments = arguments;
    CALLS.count = count;

    // until the call ends
    CALLS.status = 1;
}

bool ECSICalls_Step(void)
{
    if (CALLS.name != nullptr && !CALLS.made)
    {
        CALLS.made = true;

        if (!ECSICalls_Make())
        {
            CALLS.status = 2;
            fprintf(stderr, "--services lists the functions that the tool offers, and what each takes.\n");
        }
    }

    return !CALLS.ended;
}

i32 ECSICalls_GetWait(void)
{
    return CALLS.name != nullptr && !CALLS.made ? 0 : -1;
}

int ECSICalls_GetStatus(void)
{
    return CALLS.status;
}

void ECSICalls_PrintOffered(void)
{
    ECSValue *offered = nullptr;
    bool colored = ECSILog_HasColors(stdout);
    const ECSICallsColors colors = {.function = colored ? "\x1b[32m" : "", .parameter = colored ? "\x1b[36m" : "", .end = colored ? "\x1b[0m" : ""};

    if (ECSValue_Create(&offered) != SHUResult_Ok || ECSService_ListOffered(offered) != SHUResult_Ok)
    {
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "The functions are not listed: out of memory.");
    }
    else if (ECSValue_GetListCount(offered) == 0)
    {
        fprintf(stderr, "The tool offers no functions.\n");
    }

    for (usz i = 0; i < ECSValue_GetListCount(offered); i++)
    {
        printf("%s", i == 0 ? "" : "\n");
        ECSICalls_PrintFunction(ECSValue_GetListItem(offered, i), &colors);
    }

    ECSValue_Destroy(&offered);
}
