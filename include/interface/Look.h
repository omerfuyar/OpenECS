#pragma once

// Look: what the core's own interface looks like, from the settings: its colours, its sizes and its font (DESIGN 12.4).

#include "OpenECS.h"

#include "SDL3/SDL_pixels.h"
#include "SDL3_ttf/SDL_ttf.h"

#pragma region Declarations

/// @brief Padding around a menu and the tooltip, and inside a menu's entries, a grip and the end of a tab row, in layout units.
#define OPENECS_MENU_PADDING 6.0f
#define OPENECS_MENU_ITEM_PADDING 10.0f

/// @brief A colour of the core's interface. Each is a setting, in OPENECS_LOOK_SETTINGS.
typedef enum ECSIColor
{
    ECSIColor_Background = 0,
    ECSIColor_TabRow,
    ECSIColor_Tab,
    ECSIColor_TabShown,
    ECSIColor_Text,
    ECSIColor_TextDim,
    ECSIColor_Accent,
    ECSIColor_Placeholder,
    ECSIColor_Overlay,
    ECSIColor_Drop,
    ECSIColor_Selected,
    ECSIColor_Frame,
    ECSIColor_Panel,
    ECSIColor_Card,
    ECSIColor_Field,
    ECSIColor_Button,
    ECSIColor_ButtonHover,
    ECSIColor_Hover,
    ECSIColor_Error,
    ECSIColor_Warning,
    ECSIColor_Info,
    ECSIColor_Count,
} ECSIColor;

/// @brief What the settings give the core's interface. The sizes are in pixels: the setting times ecs.scale, rounded.
typedef struct ECSILook
{
    SDL_Color colors[ECSIColor_Count];
    TTF_Font *font; // the core's font, at fontSize
    u32 fontNumber; // counts the fonts opened, so what was laid out with the one before is made again
    f32 fontSize;
    f32 gripHeight;
    f32 gripZone;      // how far below a lone group's top edge the pointer shows its grip
    f32 dragThreshold; // how far the pointer moves before a press drags
    f32 dockEdge;      // how near the layout's edge a dragged panel docks along it
    f32 splitDepth;    // how deep the bands at a panel's edges are at most, where a dropped panel splits it
    bool titleBar;     // OpenECS draws the OS windows' title bars and frames
    f32 titleBarHeight;
} ECSILook;

/// @brief Starts SDL_ttf, which checks ecs.font, and declares the settings of the core's interface but its colours, which ECSILook_Initialize declares. Once ECSILook_Terminate releases it.
/// @return SHUResult_Ok, SHUResult_ErrBadData if the core's settings file gives a setting no valid value, SHUResult_ErrInternal if SDL_ttf fails, or SHUResult_ErrAllocation.
SHUWUR SHUResult ECSILook_DeclareSettings(void);

/// @brief Declares the core's colours, reads the settings of its interface, and opens its font. ECSILook_DeclareSettings comes before it.
/// @return SHUResult_Ok, SHUResult_ErrBadData if the core's settings file gives a setting no valid value, SHUResult_ErrFile if the font cannot be loaded, or SHUResult_ErrAllocation.
SHUWUR SHUResult ECSILook_Initialize(void);

/// @brief Closes the font, after everything that was laid out with it is freed. Also releases what a failed ECSILook_Initialize made.
void ECSILook_Terminate(void);

/// @brief Gets what the settings give the core's interface now.
/// @return The look, which changes in place with the settings.
const ECSILook *ECSILook_Get(void);

/// @brief Gives a size of the core's interface in pixels: the size in layout units times ecs.scale, rounded.
f32 ECSILook_Px(f32 units);

/// @brief Gets the width of a text in the core's font, in pixels. Measuring takes long, so each text's width is kept.
f32 ECSILook_TextWidth(const char *text);

/// @brief Gets the copy of the core's font at a size, made when first asked for: a text that is kept is laid out again when its font's size changes, so each size has a font of its own.
/// @return The font, valid until the core's font changes, or nullptr if it cannot be made.
TTF_Font *ECSILook_FontOfSize(u16 size);

#pragma endregion Declarations
