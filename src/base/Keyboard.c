#include "base/Keyboard.h"

#include "SDL3/SDL.h"
#include "stb/stbSDL3.h"

#pragma region Source Only

/// @brief The characters that a US keyboard types with Shift, each before the one that its key types by itself.
static const char OPENECS_KEYBOARD_SHIFTED[] = "~`!1@2#3$4%5^6&7*8(9)0_-+={[}]|\\:;\"'<,>.?/";

/// @brief A key of the user's layout that types a character by itself.
typedef struct ECSIKeyboardKey
{
    char *label; // the character, a letter in upper case, as the key has it on it
    u32 code;
} ECSIKeyboardKey;

static struct
{
    bool read;                     // the layout was read
    u32 codes[SDL_SCANCODE_COUNT]; // the code that the events of the key at each place have, by its scancode
    ECSIKeyboardKey *keys;         // stb_ds array of the keys that type a character
    char *label;                   // the last text that ECSIKeyboard_GetLabel gave

    // stb_ds hash map: what keys type in a test, in place of the layout's characters
    struct
    {
        i32 key; // the scancode
        u32 value;
    } *replaced;
} KEYBOARD = {0};

/// @brief Checks whether a code is a character's; the others are those of keys with names of their own, such as Return or F1, which are the same on every layout.
static bool ECSIKeyboard_IsCharacter(u32 code)
{
    return code > SDLK_SPACE && code != SDLK_DELETE && (code & (SDLK_SCANCODE_MASK | SDLK_EXTENDED_MASK)) == 0;
}

static void ECSIKeyboard_FreeKeys(void)
{
    for (usz i = 0; i < arrlenu(KEYBOARD.keys); i++)
    {
        SDL_free(KEYBOARD.keys[i].label);
    }

    arrfree(KEYBOARD.keys);
}

/// @brief Gives the key at the place of a character on a US keyboard, which types it by itself or with Shift.
/// @return Its scancode, or SDL_SCANCODE_UNKNOWN if a US keyboard does not type the character.
static SDL_Scancode ECSIKeyboard_PlaceOf(const char *character)
{
    for (const char *pair = OPENECS_KEYBOARD_SHIFTED; *pair != '\0'; pair += 2)
    {
        if (character[0] == pair[0] && character[1] == '\0')
        {
            char alone[2] = {pair[1], '\0'};
            return SDL_GetScancodeFromName(alone);
        }
    }

    return SDL_GetScancodeFromName(character);
}

/// @brief Finds the key that a character names: the one that types it by itself on the user's layout, else the one at its place on a US keyboard. A character that neither
/// types keeps the code that SDL gave it, which no key press has.
static void ECSIKeyboard_FindKey(const char *character, ECSIKey *key)
{
    if (!KEYBOARD.read)
    {
        (void)ECSIKeyboard_ReadLayout();
    }

    for (usz i = 0; i < arrlenu(KEYBOARD.keys); i++)
    {
        if (KEYBOARD.keys[i].label != nullptr && SDL_strcasecmp(KEYBOARD.keys[i].label, character) == 0)
        {
            key->code = KEYBOARD.keys[i].code;
            return;
        }
    }

    u32 code = KEYBOARD.codes[ECSIKeyboard_PlaceOf(character)];

    if (code != SDLK_UNKNOWN)
    {
        key->code = code;
        key->placed = true;
    }
}

/// @brief Reads the modifiers that a key combination starts with, each followed by +. The rest is the key's name, which may hold a + itself, as "Ctrl++" and "Ctrl+Keypad +" do.
/// @return The key's name.
static const char *ECSIKeyboard_ReadModifiers(const char *text, u32 *retModifiers)
{
    const struct
    {
        const char *name;
        u32 modifier;
    } modifiers[] = {{"Ctrl", ECSModifier_Ctrl}, {"Shift", ECSModifier_Shift}, {"Alt", ECSModifier_Alt}, {"Super", ECSModifier_Super}};
    const char *key = text;

    for (bool found = true; found;)
    {
        found = false;

        for (usz i = 0; i < SDL_arraysize(modifiers); i++)
        {
            usz length = SDL_strlen(modifiers[i].name);

            if (SDL_strncasecmp(key, modifiers[i].name, length) == 0 && key[length] == '+' && key[length + 1] != '\0')
            {
                *retModifiers |= modifiers[i].modifier;
                key += length + 1;
                found = true;
            }
        }
    }

    return key;
}

#pragma endregion Source Only

SHUResult ECSIKeyboard_Read(const char *text, ECSIKey *retKey)
{
    SDL_assert(text != nullptr);
    SDL_assert(retKey != nullptr);

    *retKey = (ECSIKey){.code = SDLK_UNKNOWN};
    const char *name = ECSIKeyboard_ReadModifiers(text, &retKey->modifiers);

    if (SDL_strcasecmp(name, "MouseBack") == 0 || SDL_strcasecmp(name, "MouseForward") == 0)
    {
        retKey->code = SDL_strcasecmp(name, "MouseBack") == 0 ? OPENECS_KEY_MOUSE_BACK : OPENECS_KEY_MOUSE_FORWARD;
        return SHUResult_Ok;
    }

    // a word before a + that is not a modifier, as in "Ctlr+A", names no key, so the text is not valid
    retKey->code = SDL_GetKeyFromName(name);

    if (retKey->code == SDLK_UNKNOWN)
    {
        return SHUResult_ErrBadData;
    }

    if (SDL_utf8strlen(name) == 1)
    {
        ECSIKeyboard_FindKey(name, retKey);
    }

    return SHUResult_Ok;
}

bool ECSIKeyboard_IsSame(const ECSIKey *first, const ECSIKey *second)
{
    SDL_assert(first != nullptr && second != nullptr);

    return first->code == second->code && first->modifiers == second->modifiers;
}

void ECSIKeyboard_Write(const ECSIKey *key, SHUSlice retText)
{
    SDL_assert(key != nullptr);
    SDL_assert(retText.data != nullptr);

    const char *name = key->code == OPENECS_KEY_MOUSE_BACK      ? "MouseBack"
                       : key->code == OPENECS_KEY_MOUSE_FORWARD ? "MouseForward"
                                                                : SDL_GetKeyName(key->code);

    // the modifiers in the order that the keys' texts use, as in "Ctrl+Shift+P"
    SDL_snprintf(retText.data, retText.size, "%s%s%s%s%s", (key->modifiers & ECSModifier_Ctrl) != 0 ? "Ctrl+" : "", (key->modifiers & ECSModifier_Shift) != 0 ? "Shift+" : "",
                 (key->modifiers & ECSModifier_Alt) != 0 ? "Alt+" : "", (key->modifiers & ECSModifier_Super) != 0 ? "Super+" : "", name);
}

const char *ECSIKeyboard_GetLabel(const char *keys)
{
    SDL_assert(keys != nullptr);

    char *label = SDL_strdup("");

    for (const char *part = keys; part != nullptr && label != nullptr;)
    {
        const char *comma = SDL_strstr(part, ", ");
        char *text = SDL_strndup(part, comma != nullptr ? (usz)(comma - part) : SDL_strlen(part));
        char combination[128] = "";
        ECSIKey key = {0};

        if (text != nullptr && !ECSIKeyboard_Read(text, &key))
        {
            ECSIKeyboard_Write(&key, cs(combination, sizeof(combination)));
        }

        char *longer = nullptr;

        if (text == nullptr || SDL_asprintf(&longer, "%s%s%s", label, combination[0] != '\0' ? combination : text, comma != nullptr ? ", " : "") < 0)
        {
            longer = nullptr;
        }

        SDL_free(text);
        SDL_free(label);
        label = longer;
        part = comma != nullptr ? comma + 2 : nullptr;
    }

    SDL_free(KEYBOARD.label);
    KEYBOARD.label = label;

    // without memory for it, the keys as they were written still say which they are
    return label != nullptr ? label : keys;
}

bool ECSIKeyboard_ReadLayout(void)
{
    u32 codes[SDL_SCANCODE_COUNT] = {0};

    // SDL gives no key the scancode NONUSHASH, but a character on every layout; its key is the one of a backslash on a US keyboard
    for (i32 i = 1; i < SDL_SCANCODE_COUNT; i++)
    {
        ptrdiff_t replaced = hmgeti(KEYBOARD.replaced, i);
        codes[i] = replaced >= 0 ? KEYBOARD.replaced[replaced].value : SDL_GetKeyFromScancode((SDL_Scancode)i, SDL_KMOD_NONE, true);
        codes[i] = i == SDL_SCANCODE_NONUSHASH ? SDLK_UNKNOWN : codes[i];
    }

    if (KEYBOARD.read && SDL_memcmp(codes, KEYBOARD.codes, sizeof(codes)) == 0)
    {
        return false;
    }

    KEYBOARD.read = true;
    SDL_memcpy(KEYBOARD.codes, codes, sizeof(codes));
    ECSIKeyboard_FreeKeys();

    for (usz i = 0; i < SDL_arraysize(codes); i++)
    {
        if (ECSIKeyboard_IsCharacter(codes[i]))
        {
            arrput(KEYBOARD.keys, ((ECSIKeyboardKey){.label = SDL_strdup(SDL_GetKeyName(codes[i])), .code = codes[i]}));
        }
    }

    return true;
}

bool ECSIKeyboard_ReplaceKey(const char *name, const char *character)
{
    if (name == nullptr)
    {
        hmfree(KEYBOARD.replaced);
        return true;
    }

    SDL_assert(character != nullptr);
    i32 place = (i32)SDL_GetScancodeFromName(name);

    if (place == SDL_SCANCODE_UNKNOWN || SDL_utf8strlen(character) != 1)
    {
        return false;
    }

    hmput(KEYBOARD.replaced, place, SDL_GetKeyFromName(character));
    return true;
}

void ECSIKeyboard_Terminate(void)
{
    ECSIKeyboard_FreeKeys();
    hmfree(KEYBOARD.replaced);
    SDL_free(KEYBOARD.label);
    SDL_zero(KEYBOARD);
}
