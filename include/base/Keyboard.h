#pragma once

// Keyboard: key combinations as text, and the keys that they name on the user's keyboard layout.

#include "OpenECS.h"

#pragma region Declarations

/// @brief Code of the mouse's back button, SDL_BUTTON_X1, which a key combination names as "MouseBack".
#define OPENECS_KEY_MOUSE_BACK 0x7F000001u
/// @brief Code of the mouse's forward button, SDL_BUTTON_X2, which a key combination names as "MouseForward".
#define OPENECS_KEY_MOUSE_FORWARD 0x7F000002u

/// @brief A key combination, as the user's keyboard has it (DESIGN 7.3).
typedef struct ECSIKey
{
    u32 code;      // the code that the key's events have: SDL's, or one of the mouse's buttons
    u32 modifiers; // ECSModifier bits
    bool placed;   // no key of the layout types the character by itself, so this is the key at its place on a US keyboard
} ECSIKey;

/// @brief Reads a key combination written as text, such as "Ctrl+Shift+P". Its key is named by SDL's name, such as "Return" or "F5", "MouseBack", "MouseForward", or a
/// character: the key that types it by itself on the user's layout, else the key at its place on a US keyboard.
/// @param text The text.
/// @param retKey Gets the key combination.
/// @return SHUResult_Ok, or SHUResult_ErrBadData if the text is not a key combination, whatever the layout.
SHUResult ECSIKeyboard_Read(const char *text, ECSIKey *retKey);

/// @brief Checks whether two key combinations are the same key press, whatever each was named by.
bool ECSIKeyboard_IsSame(const ECSIKey *first, const ECSIKey *second);

/// @brief Writes a key combination as the user's keyboard labels it, such as "Ctrl+Shift+P", which ECSIKeyboard_Read reads.
/// @param key The key combination.
/// @param retText The text, cut to its size.
void ECSIKeyboard_Write(const ECSIKey *key, SHUSlice retText);

/// @brief Gives keys as the user's keyboard labels them, for showing them: a key combination, or several with ", " between them, such as "Alt+W, X".
/// @param keys The keys as text. A part that is not a key combination, such as "Click", stays as it is.
/// @return The text, valid until the next call.
const char *ECSIKeyboard_GetLabel(const char *keys);

/// @brief Reads what each key of the user's layout types. The first key read does it too; call it once SDL's video starts, and when the system says that the layout changed.
/// @return true if a key types another character than before.
bool ECSIKeyboard_ReadLayout(void);

/// @brief Makes a key type a character in place of the layout's, for a test, from the next ECSIKeyboard_ReadLayout on.
/// @param name The key, as a US keyboard labels it, such as "/", or nullptr to give every key back what the layout types.
/// @param character The character that it types by itself, in UTF-8, such as "ö".
/// @return true, or false if there is no such key or the text is not one character.
bool ECSIKeyboard_ReplaceKey(const char *name, const char *character);

/// @brief Frees what was read.
void ECSIKeyboard_Terminate(void);

#pragma endregion Declarations
