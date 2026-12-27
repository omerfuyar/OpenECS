#include "interface/Look.h"

#include "base/Log.h"
#include "interface/Layout.h"
#include "interface/Panels.h"
#include "runtime/Settings.h"

#include "SDL3/SDL.h"
#include "stb/stbSDL3.h"

#pragma region Source Only

/// @brief The settings of the core's interface but its colours and its theme, in the order that the settings window lists them; their values are in the core's settings file.
static const ECSSettingDesc OPENECS_LOOK_SETTINGS[] = {
    {.name = "ecs.font", .type = ECSSettingType_Path, .description = "TrueType font for the UI; relative paths start at the executable's folder"},
    {.name = "ecs.fontSize", .type = ECSSettingType_Number, .description = "Base UI font size (in layout units)", .min = 6.0, .max = 40.0},
    {.name = "ecs.scale", .type = ECSSettingType_Number, .description = "UI scale factor (e.g. 1.25)", .min = 0.5, .max = 4.0, .step = 0.05},
    {.name = "ecs.windowWidth", .type = ECSSettingType_Integer, .description = "Initial window width (in layout units), no wider than the screen", .min = 100.0, .max = 16384.0},
    {.name = "ecs.windowHeight", .type = ECSSettingType_Integer, .description = "Initial window height (in layout units), no taller than the screen", .min = 100.0, .max = 16384.0},
    {.name = "ecs.titleBar", .type = ECSSettingType_Bool, .description = "Draw a custom OpenECS title bar and window frame (disable to use the OS frame)"},
    {.name = "ecs.titleBarHeight", .type = ECSSettingType_Number, .description = "Height of the custom title bar (in layout units)", .min = 16.0, .max = 100.0},
    {.name = "ecs.gripHeight", .type = ECSSettingType_Number, .description = "Height of panel drag grips (in layout units)", .min = 8.0, .max = 100.0},
    {.name = "ecs.gripZone", .type = ECSSettingType_Number, .description = "Top-edge hover distance that reveals a panel grip (in layout units)", .min = 0.0, .max = 200.0},
    {.name = "ecs.dragThreshold", .type = ECSSettingType_Number, .description = "Drag threshold in layout units before detaching a tab or panel", .min = 0.0, .max = 100.0},
    {.name = "ecs.dockEdge", .type = ECSSettingType_Number, .description = "Window-edge snap distance when docking panels (in layout units)", .min = 0.0, .max = 200.0},
    {.name = "ecs.splitDepth", .type = ECSSettingType_Number, .description = "Panel-edge band width for splitting when docking (in layout units)", .min = 0.0, .max = 1000.0},
};

/// @brief The core's colours, in the order of ECSIColor; their values are in the themes of the core's settings file.
static const ECSSettingDesc OPENECS_COLOR_SETTINGS[] = {
    {.name = "ecs.colorBackground", .type = ECSSettingType_Color, .description = "Background colour of the title bar and gaps between panels (e.g. \"#1B1B1B\")"},
    {.name = "ecs.colorTabRow", .type = ECSSettingType_Color, .description = "Background colour of tab rows and panel headers"},
    {.name = "ecs.colorTab", .type = ECSSettingType_Color, .description = "Background colour of inactive tabs"},
    {.name = "ecs.colorTabShown", .type = ECSSettingType_Color, .description = "Background colour of the active tab"},
    {.name = "ecs.colorText", .type = ECSSettingType_Color, .description = "Primary text colour"},
    {.name = "ecs.colorTextDim", .type = ECSSettingType_Color, .description = "Muted secondary text colour"},
    {.name = "ecs.colorAccent", .type = ECSSettingType_Color, .description = "Accent colour for focus rings, links, shortcuts, and active controls"},
    {.name = "ecs.colorPlaceholder", .type = ECSSettingType_Color, .description = "Background colour of placeholder panels"},
    {.name = "ecs.colorOverlay", .type = ECSSettingType_Color, .description = "Background colour of menus, grips, tooltips, and popups"},
    {.name = "ecs.colorDrop", .type = ECSSettingType_Color, .description = "Highlight colour for panel drop targets"},
    {.name = "ecs.colorSelected", .type = ECSSettingType_Color, .description = "Selection colour for active items, menu entries, and text"},
    {.name = "ecs.colorFrame", .type = ECSSettingType_Color, .description = "Border colour for groups, menus, and input fields"},
    {.name = "ecs.colorPanel", .type = ECSSettingType_Color, .description = "Background colour of panel contents"},
    {.name = "ecs.colorCard", .type = ECSSettingType_Color, .description = "Background colour of cards and sections"},
    {.name = "ecs.colorField", .type = ECSSettingType_Color, .description = "Background colour of input fields, checkboxes, and slider/scrollbar tracks"},
    {.name = "ecs.colorButton", .type = ECSSettingType_Color, .description = "Background colour of buttons and clickable controls"},
    {.name = "ecs.colorButtonHover", .type = ECSSettingType_Color, .description = "Background colour of a hovered button"},
    {.name = "ecs.colorHover", .type = ECSSettingType_Color, .description = "Background colour of a hovered row, list item, or menu entry"},
    {.name = "ecs.colorError", .type = ECSSettingType_Color, .description = "Highlight colour for errors and invalid values"},
    {.name = "ecs.colorWarning", .type = ECSSettingType_Color, .description = "Highlight colour for warnings"},
    {.name = "ecs.colorInfo", .type = ECSSettingType_Color, .description = "Highlight colour for info notices and log entries"},
};

static struct
{
    ECSILook look;

    // copies of the font, one for each size the interface draws texts in, as a kept text is laid out again when its font's size changes
    struct
    {
        u16 size;
        TTF_Font *font;
    } *sizedFonts;

    // stb_ds string map of the widths of the texts measured; emptied when the settings change
    struct
    {
        char *key;
        f32 value;
    } *textWidths;

    char *fontProblem; // why ecs.font last did not take a file, or nullptr
} LOOK = {0};

/// @brief Closes the core's font and its copies.
static void ECSILook_CloseFont(void)
{
    for (usz i = 0; i < arrlenu(LOOK.sizedFonts); i++)
    {
        TTF_CloseFont(LOOK.sizedFonts[i].font);
    }

    arrfree(LOOK.sizedFonts);
    TTF_CloseFont(LOOK.look.font);
    LOOK.look.font = nullptr;
}

/// @brief The Check function of ecs.font: a file that is gone or is no font leaves the setting as it was, so a tool whose font is gone starts, and can be used (DESIGN 12.1).
static bool ECSILook_CheckFont(const ECSValue *value, void *data, const char **retWhy)
{
    (void)data;
    const char *file = ECSValue_GetString(value, "");
    char *path = nullptr;
    TTF_Font *font = ECSPath_GetFull(&path, file) ? nullptr : TTF_OpenFont(path, 1.0f);
    bool taken = font != nullptr;

    if (taken)
    {
        TTF_CloseFont(font);
    }
    else
    {
        SDL_free(LOOK.fontProblem);
        LOOK.fontProblem = nullptr;
        (void)SDL_asprintf(&LOOK.fontProblem, SDL_GetPathInfo(path, nullptr) ? "'%s' is no font" : "'%s' is not there", file);
        *retWhy = LOOK.fontProblem;
    }

    SDL_free(path);
    return taken;
}

/// @brief Opens the file that ecs.font names as the core's font, in place of the one before.
/// @return Whether the core has a font; the reason is logged.
static bool ECSILook_OpenFont(void)
{
    const char *file = ECSValue_GetString(ECSSetting_Get("ecs.font"), "");
    char *path = nullptr;
    TTF_Font *font = ECSPath_GetFull(&path, file) ? nullptr : TTF_OpenFont(path, LOOK.look.fontSize);
    SDL_free(path);

    if (font == nullptr)
    {
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "Cannot open the font '%s': %s", file, SDL_GetError());
        return LOOK.look.font != nullptr;
    }

    ECSILook_CloseFont();
    LOOK.look.font = font;
    LOOK.look.fontNumber++;
    return true;
}

/// @brief Reads a colour setting. Its value in effect is always a colour, because colour settings take nothing else.
static SDL_Color ECSILook_ReadColor(const char *name)
{
    u32 argb = 0;
    bool parsed = ECSIColor_ParseHex(ECSValue_GetString(ECSSetting_Get(name), ""), &argb);
    SDL_assert(parsed);
    (void)parsed;

    return (SDL_Color){(Uint8)((argb >> 16) & 0xFF), (Uint8)((argb >> 8) & 0xFF), (Uint8)(argb & 0xFF), (Uint8)(argb >> 24)};
}

/// @brief Reads a number setting, in layout units; the setting's limits hold.
static f32 ECSILook_ReadNumber(const char *name)
{
    return (f32)ECSValue_GetNumber(ECSSetting_Get(name), 0.0);
}

/// @brief Reads the settings of the core's interface, except the ones read when the main window opens.
static void ECSILook_Read(void)
{
    ECSILook *look = &LOOK.look;

    // the font or its size may change
    shfree(LOOK.textWidths);

    for (usz i = 0; i < ECSIColor_Count; i++)
    {
        look->colors[i] = ECSILook_ReadColor(OPENECS_COLOR_SETTINGS[i].name);
    }

    // the sizes are kept in pixels, so ecs.scale is read first
    ECSIPanels_SetScale(ECSILook_ReadNumber("ecs.scale"));
    look->fontSize = ECSILook_Px(ECSILook_ReadNumber("ecs.fontSize"));

    // the core's font keeps this size, as a change of size empties its glyphs; a larger text has a copy of the font (ECSILook_FontOfSize)
    if (look->font != nullptr)
    {
        TTF_SetFontSize(look->font, look->fontSize);
    }

    look->gripHeight = ECSILook_Px(ECSILook_ReadNumber("ecs.gripHeight"));
    look->gripZone = ECSILook_Px(ECSILook_ReadNumber("ecs.gripZone"));
    look->dragThreshold = ECSILook_Px(ECSILook_ReadNumber("ecs.dragThreshold"));
    look->dockEdge = ECSILook_Px(ECSILook_ReadNumber("ecs.dockEdge"));
    look->splitDepth = ECSILook_Px(ECSILook_ReadNumber("ecs.splitDepth"));
    look->titleBar = ECSValue_GetBool(ECSSetting_Get("ecs.titleBar"), true);
    look->titleBarHeight = ECSILook_Px(ECSILook_ReadNumber("ecs.titleBarHeight"));
}

/// @brief The Changed function of the settings of the core's interface.
static void ECSILook_Changed(void *data)
{
    (void)data;
    ECSILook_Read();
    ECSILayout_RequestFrame();
}

/// @brief The Changed function of ecs.font.
static void ECSILook_FontChanged(void *data)
{
    (void)ECSILook_OpenFont();
    ECSILook_Changed(data);
}

/// @brief The Changed function of ecs.theme.
static void ECSILook_ApplyTheme(void *data)
{
    (void)data;
    ECSISettings_ApplyTheme();
}

/// @brief Declares ecs.theme, whose choices are "system" and every theme of the settings files, so a theme that the user's file adds is chosen as the core's are.
static SHUResult ECSILook_DeclareTheme(void)
{
    const char **themes = nullptr;
    arrput(themes, "system");
    ECSISettings_ThemeNames(&themes);
    arrput(themes, nullptr);
    const ECSSettingDesc theme = {
        .name = "ecs.theme",
        .type = ECSSettingType_Choice,
        .description = "UI colour theme, or follow OS dark/light preference",
        .choices = themes,
        .Changed = ECSILook_ApplyTheme,
    };
    SHUResult declared = ECSISettings_DeclareCore(&theme);
    arrfree(themes);
    return declared;
}

#pragma endregion Source Only

SHUResult ECSILook_DeclareSettings(void)
{
    // ecs.font is checked when it is declared
    if (!TTF_Init())
    {
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "SDL_ttf failed to start: %s", SDL_GetError());
        return SHUResult_ErrInternal;
    }

    SHU_ReturnResult(ECSILook_DeclareTheme(), ECSILook_Terminate(););

    for (usz i = 0; i < SDL_arraysize(OPENECS_LOOK_SETTINGS); i++)
    {
        ECSSettingDesc desc = OPENECS_LOOK_SETTINGS[i];
        bool isFont = SDL_strcmp(desc.name, "ecs.font") == 0;
        desc.Check = isFont ? ECSILook_CheckFont : nullptr;
        desc.Changed = isFont ? ECSILook_FontChanged : ECSILook_Changed;
        SHU_ReturnResult(ECSISettings_DeclareCore(&desc), ECSILook_Terminate(););
    }

    return SHUResult_Ok;
}

SHUResult ECSILook_Initialize(void)
{
    SDL_assert(TTF_WasInit() > 0);

    for (usz i = 0; i < SDL_arraysize(OPENECS_COLOR_SETTINGS); i++)
    {
        ECSSettingDesc desc = OPENECS_COLOR_SETTINGS[i];
        desc.Changed = ECSILook_Changed;
        SHU_ReturnResult(ECSISettings_DeclareCore(&desc), ECSILook_Terminate(););
    }

    ECSILook_Read();
    SHU_ReturnResult(ECSILook_OpenFont() ? SHUResult_Ok : SHUResult_ErrFile, ECSILook_Terminate(););
    return SHUResult_Ok;
}

void ECSILook_Terminate(void)
{
    ECSILook_CloseFont();

    if (TTF_WasInit() > 0)
    {
        TTF_Quit();
    }

    shfree(LOOK.textWidths);
    SDL_free(LOOK.fontProblem);
    SDL_zero(LOOK);
}

const ECSILook *ECSILook_Get(void)
{
    return &LOOK.look;
}

f32 ECSILook_Px(f32 units)
{
    return SDL_roundf(units * ECSIPanels_GetScale());
}

f32 ECSILook_TextWidth(const char *text)
{
    SDL_assert(text != nullptr);

    if (LOOK.textWidths == nullptr)
    {
        sh_new_strdup(LOOK.textWidths);
    }

    ptrdiff_t kept = shgeti(LOOK.textWidths, text);

    if (kept >= 0)
    {
        return LOOK.textWidths[kept].value;
    }

    int width = 0;
    int height = 0;
    TTF_GetStringSize(LOOK.look.font, text, 0, &width, &height);
    shput(LOOK.textWidths, text, (f32)width);
    return (f32)width;
}

TTF_Font *ECSILook_FontOfSize(u16 size)
{
    for (usz i = 0; i < arrlenu(LOOK.sizedFonts); i++)
    {
        if (LOOK.sizedFonts[i].size == size)
        {
            return LOOK.sizedFonts[i].font;
        }
    }

    TTF_Font *font = TTF_CopyFont(LOOK.look.font);

    if (font == nullptr || !TTF_SetFontSize(font, (f32)size))
    {
        TTF_CloseFont(font);
        return nullptr;
    }

    arrput(LOOK.sizedFonts, ((typeof(*LOOK.sizedFonts)){size, font}));
    return font;
}
