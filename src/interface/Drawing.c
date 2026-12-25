#include "interface/Drawing.h"

#include "interface/Cards.h"
#include "interface/DialogViews.h"
#include "interface/Look.h"
#include "interface/MenuViews.h"
#include "interface/Pointer.h"
#include "interface/TitleBar.h"
#include "runtime/Plugins.h"

#include "SDL3/SDL.h"
#include "clay/clay.h"
#include "clay/claySDL3.h"
#include "stb/stbSDL3.h"

#pragma region Source Only

/// @brief Size of the marks of a locked and a maximized group, and of the title bar's icons, relative to the font size.
#define OPENECS_ICON_SCALE 0.9f

/// @brief The padding of a badge at each side, and the gap between it and the title, in layout units.
#define OPENECS_BADGE_PADDING 5.0f
#define OPENECS_BADGE_GAP 6.0f

/// @brief Room at a button's left and right end and between its label and its keys, and between two buttons, in layout units.
#define OPENECS_BUTTON_PADDING 12.0f
#define OPENECS_BUTTON_GAP 8.0f

/// @brief The padding inside a card and inside a message dialog's box, in layout units.
#define OPENECS_CARD_PADDING 16.0f

/// @brief Widest a message dialog is, and the room it keeps from the OS window's edges, in layout units.
#define OPENECS_DIALOG_WIDTH 440.0f
#define OPENECS_DIALOG_MARGIN 24.0f

/// @brief Radius of the corners of each group, in layout units.
#define OPENECS_GROUP_RADIUS 6.0f

/// @brief How many straight steps draw the arc of a group's rounded corner.
#define OPENECS_CORNER_STEPS 8

/// @brief Thickness of the line that highlights a divider under the pointer, in layout units.
#define OPENECS_DIVIDER_LINE 2.0f

/// @brief Thickness of the line that marks a dragged divider lined up with a place, and the divider it lines up with, in layout units (6.3).
#define OPENECS_DIVIDER_SNAP_LINE 4.0f

/// @brief How many texts an OS window keeps before it destroys those its last frame did not draw.
#define OPENECS_KEPT_TEXTS 256

/// @brief How wide a tab row fades at an edge that hides tabs, in layout units; a row narrower than four of them fades over a quarter of its width.
#define OPENECS_TAB_FADE 24.0f

/// @brief A shape that the core draws itself: Clay gives its place in a custom element, whose data points to one of OPENECS_SHAPES.
typedef enum ECSIShapeType
{
    ECSIShapeType_TopLeft = 0, // the room outside the arc of a group's rounded corner
    ECSIShapeType_TopRight,
    ECSIShapeType_BottomRight,
    ECSIShapeType_BottomLeft,
    ECSIShapeType_FadeLeft, // a tab row's edge where tabs are hidden
    ECSIShapeType_FadeRight,
} ECSIShapeType;

/// @brief A group's corners, and then the two fades of its tab row.
static const ECSIShapeType OPENECS_SHAPES[] = {ECSIShapeType_TopLeft, ECSIShapeType_TopRight, ECSIShapeType_BottomRight, ECSIShapeType_BottomLeft, ECSIShapeType_FadeLeft, ECSIShapeType_FadeRight};

/// @brief A small picture of the core's interface, drawn with rectangles, so the font needs no symbols.
typedef enum ECSIIcon
{
    ECSIIcon_Locked = 0,
    ECSIIcon_Maximized,
    ECSIIcon_Minimize,
    ECSIIcon_Restore,
} ECSIIcon;

/// @brief A text that an OS window drew, kept for the next frames, as making one takes long.
typedef struct ECSIKeptText
{
    TTF_Text *text;
    u64 frame; // the last frame that drew it
} ECSIKeptText;

/// @brief What an OS window's interface is laid out and drawn with.
struct ECSIDrawing
{
    Clay_SDL3RendererData renderer; // the window's renderer and its text engine; it gets no fonts, as the core draws the texts
    Clay_Context *clay;
    void *clayMemory;
    char **frameTexts; // stb_ds array of texts made for its last frame, such as a fault broken to its panel's width, which Clay reads until the frame is drawn

    // stb_ds string map of the texts drawn, by size and content, made with the text engine
    struct
    {
        char *key;
        ECSIKeptText value;
    } *texts;
    u64 frame;      // the frames drawn, counted
    u32 fontNumber; // the core's font that texts and Clay's measured widths were made with (ECSILook)
};

#pragma region Texts

/// @brief Gives a colour of the core's interface, as Clay takes it.
static Clay_Color ECSIDrawing_Color(ECSIColor color)
{
    SDL_Color value = ECSILook_Get()->colors[color];
    return (Clay_Color){(f32)value.r, (f32)value.g, (f32)value.b, (f32)value.a};
}

/// @brief Gives a padding, gap or corner radius of the core's interface for Clay, in pixels.
static u16 ECSIDrawing_Spacing(f32 units)
{
    return (u16)ECSILook_Px(units);
}

static Clay_String ECSIDrawing_String(const char *text)
{
    return (Clay_String){.isStaticallyAllocated = false, .length = (int32_t)SDL_strlen(text), .chars = text};
}

/// @brief Declares a text of one line inside the open element, in the core's font.
static void ECSIDrawing_DeclareLine(const char *text, Clay_Color color)
{
    CLAY_TEXT(ECSIDrawing_String(text), CLAY_TEXT_CONFIG({.textColor = color, .fontSize = (u16)ECSILook_Get()->fontSize, .wrapMode = CLAY_TEXT_WRAP_NONE}));
}

/// @brief Declares a text inside the open element, in the core's font, which wraps between its words.
static void ECSIDrawing_DeclareText(const char *text, Clay_Color color)
{
    CLAY_TEXT(ECSIDrawing_String(text), CLAY_TEXT_CONFIG({.textColor = color, .fontSize = (u16)ECSILook_Get()->fontSize, .wrapMode = CLAY_TEXT_WRAP_WORDS}));
}

static void ECSIDrawing_LogError(Clay_ErrorData error)
{
    SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "Clay: %.*s", (int)error.errorText.length, error.errorText.chars);
}

/// @brief Measures text for Clay, with the copy of the core's font that draws it.
static Clay_Dimensions ECSIDrawing_Measure(Clay_StringSlice text, Clay_TextElementConfig *config, void *userData)
{
    (void)userData;

    int width = 0;
    int height = 0;
    TTF_Font *font = ECSILook_FontOfSize(config->fontSize);

    if (font != nullptr)
    {
        TTF_GetStringSize(font, text.chars, (size_t)text.length, &width, &height);
    }

    return (Clay_Dimensions){(f32)width, (f32)height};
}

/// @brief Keeps a text made for an OS window's frame until its next one, which frees it.
static void ECSIDrawing_KeepText(ECSIOSWindow *osWindow, char *text)
{
    arrput(osWindow->drawing->frameTexts, text);
}

/// @brief Frees the texts an OS window made for its last frame.
static void ECSIDrawing_FreeFrameTexts(ECSIDrawing *drawing)
{
    for (usz i = 0; i < arrlenu(drawing->frameTexts); i++)
    {
        SDL_free(drawing->frameTexts[i]);
    }

    arrfree(drawing->frameTexts);
}

/// @brief Destroys the texts that an OS window keeps between frames.
static void ECSIDrawing_DestroyTexts(ECSIDrawing *drawing)
{
    for (usz i = 0; i < shlenu(drawing->texts); i++)
    {
        TTF_DestroyText(drawing->texts[i].value.text);
    }

    shfree(drawing->texts);
}

/// @brief Gives a text with a line break inside each word wider than a width, as Clay breaks lines only between words, so a long path wraps
/// too, and two spaces for each tab; the OS window keeps it until its next frame. Gives the text itself when it cannot be copied.
static const char *ECSIDrawing_BreakWords(ECSIOSWindow *osWindow, const char *text, f32 width)
{
    usz length = SDL_strlen(text);
    char *broken = nullptr;

    for (usz i = 0; i < length;)
    {
        // a word runs to a space or a line break, which Clay breaks at itself
        usz end = i;

        while (end < length && text[end] != ' ' && text[end] != '\n' && text[end] != '\t')
        {
            end++;
        }

        while (i < end)
        {
            int measured = 0;
            size_t fits = 0;
            TTF_MeasureString(ECSILook_Get()->font, text + i, end - i, (int)SDL_max(width, 1.0f), &measured, &fits);

            if (fits >= end - i)
            {
                break;
            }

            // at least one character goes on each line, whole: a UTF-8 character's following bytes are 10xxxxxx
            fits = fits > 0 ? fits : 1;

            while (i + fits < end && ((u8)text[i + fits] & 0xC0) == 0x80)
            {
                fits++;
            }

            SDL_memcpy(arraddnptr(broken, fits), text + i, fits);
            arrput(broken, '\n');
            i += fits;
        }

        SDL_memcpy(arraddnptr(broken, end - i), text + i, end - i);

        // the font has no tab, which a traceback indents its lines with: two spaces stand for it
        if (end < length && text[end] == '\t')
        {
            arrput(broken, ' ');
            arrput(broken, ' ');
        }
        else if (end < length)
        {
            arrput(broken, text[end]);
        }

        i = end + (end < length ? 1 : 0);
    }

    arrput(broken, '\0');
    char *copy = SDL_strdup(broken);
    arrfree(broken);

    if (copy == nullptr)
    {
        return text;
    }

    ECSIDrawing_KeepText(osWindow, copy);
    return copy;
}

#pragma endregion Texts

#pragma region Icons and Badges

/// @brief Gives the size of an icon, which follows the core's font.
static f32 ECSIDrawing_GetIconSize(void)
{
    return SDL_roundf(ECSILook_Get()->fontSize * OPENECS_ICON_SCALE);
}

/// @brief Declares an icon for Clay, the size of the core's font, inside the open element.
/// @param behind The colour the icon is drawn on, which hides the parts of it that are behind others.
static void ECSIDrawing_DeclareIcon(ECSIIcon icon, Clay_Color color, Clay_Color behind)
{
    f32 size = ECSIDrawing_GetIconSize();
    u16 line = (u16)SDL_max(1.0f, SDL_roundf(size / 8.0f));

    CLAY_AUTO_ID({.layout = {.sizing = {CLAY_SIZING_FIXED(size), CLAY_SIZING_FIXED(size)}, .layoutDirection = CLAY_TOP_TO_BOTTOM, .childAlignment = {.x = CLAY_ALIGN_X_CENTER, .y = CLAY_ALIGN_Y_BOTTOM}}})
    {
        switch (icon)
        {
        case ECSIIcon_Locked:
            // a padlock: the shackle's arch, then the body
            CLAY_AUTO_ID({.layout = {.sizing = {CLAY_SIZING_FIXED(size * 0.56f), CLAY_SIZING_FIXED(size * 0.45f)}}, .border = {.color = color, .width = {line, line, line, 0, 0}}, .cornerRadius = {size * 0.28f, size * 0.28f, 0, 0}})
            {
            }
            CLAY_AUTO_ID({.layout = {.sizing = {CLAY_SIZING_FIXED(size * 0.84f), CLAY_SIZING_FIXED(size * 0.55f)}}, .backgroundColor = color, .cornerRadius = CLAY_CORNER_RADIUS(size * 0.1f)})
            {
            }
            break;
        case ECSIIcon_Maximized:
            // a window that fills the screen: a frame with a thick top
            CLAY_AUTO_ID({.layout = {.sizing = {CLAY_SIZING_FIXED(size * 0.9f), CLAY_SIZING_FIXED(size * 0.8f)}}, .border = {.color = color, .width = {line, line, (u16)(line * 2), line, 0}}})
            {
            }
            break;
        case ECSIIcon_Minimize:
            CLAY_AUTO_ID({.layout = {.sizing = {CLAY_SIZING_FIXED(size * 0.8f), CLAY_SIZING_FIXED(line)}}, .backgroundColor = color})
            {
            }
            break;
        case ECSIIcon_Restore:
            // two windows, one behind the other
            CLAY_AUTO_ID({.layout = {.sizing = {CLAY_SIZING_FIXED(size), CLAY_SIZING_FIXED(size)}}})
            {
                CLAY_AUTO_ID({.layout = {.sizing = {CLAY_SIZING_FIXED(size * 0.7f), CLAY_SIZING_FIXED(size * 0.6f)}}, .border = {.color = color, .width = {line, line, line, line, 0}}, .floating = {.attachTo = CLAY_ATTACH_TO_PARENT, .offset = {size * 0.3f, size * 0.1f}}})
                {
                }
                CLAY_AUTO_ID({.layout = {.sizing = {CLAY_SIZING_FIXED(size * 0.7f), CLAY_SIZING_FIXED(size * 0.6f)}}, .backgroundColor = behind, .border = {.color = color, .width = {line, line, line, line, 0}}, .floating = {.attachTo = CLAY_ATTACH_TO_PARENT, .offset = {0.0f, size * 0.35f}}})
                {
                }
            }
            break;
        }
    }
}

/// @brief Checks whether a group is maximized in its root.
static bool ECSIDrawing_IsMaximized(const ECSINode *group, const ECSIRoot *root)
{
    return root != nullptr && root->maximized == group;
}

/// @brief Gets the width of the marks that show a group is locked or maximized, with the gap before each.
static f32 ECSIDrawing_GetMarksWidth(const ECSINode *group, const ECSIRoot *root)
{
    usz marks = (group->locked ? 1u : 0u) + (ECSIDrawing_IsMaximized(group, root) ? 1u : 0u);
    return (f32)marks * (ECSIDrawing_GetIconSize() + ECSILook_Px(OPENECS_MENU_ITEM_PADDING));
}

/// @brief Declares the marks that show a group is locked or maximized, inside the open element.
static void ECSIDrawing_DeclareMarks(const ECSINode *group, const ECSIRoot *root)
{
    if (group->locked)
    {
        ECSIDrawing_DeclareIcon(ECSIIcon_Locked, ECSIDrawing_Color(ECSIColor_TextDim), ECSIDrawing_Color(ECSIColor_TabRow));
    }

    if (ECSIDrawing_IsMaximized(group, root))
    {
        ECSIDrawing_DeclareIcon(ECSIIcon_Maximized, ECSIDrawing_Color(ECSIColor_TextDim), ECSIDrawing_Color(ECSIColor_TabRow));
    }
}

/// @brief Measures a text that changes often, so its width is not kept, in the core's font.
static f32 ECSIDrawing_WidthOf(const char *text)
{
    int width = 0;
    TTF_GetStringSize(ECSILook_Get()->font, text, 0, &width, nullptr);
    return (f32)width;
}

/// @brief Gets the width that a panel's badge takes after its title, with the gap before it; 0 without a badge.
static f32 ECSIDrawing_GetBadgeWidth(ECSPanel panel)
{
    return panel->badge == nullptr ? 0.0f : ECSIDrawing_WidthOf(panel->badge) + 2.0f * ECSILook_Px(OPENECS_BADGE_PADDING) + ECSILook_Px(OPENECS_BADGE_GAP) + 2.0f;
}

/// @brief Declares a panel's badge after its title, inside the open element: its text in its colour, framed in it, with rounded corners.
static void ECSIDrawing_DeclareBadge(ECSPanel panel)
{
    if (panel->badge == nullptr)
    {
        return;
    }

    ECSColor argb = panel->badgeColor;
    Clay_Color color = argb == 0 ? ECSIDrawing_Color(ECSIColor_Text) : (Clay_Color){(f32)((argb >> 16) & 0xFF), (f32)((argb >> 8) & 0xFF), (f32)(argb & 0xFF), (f32)(argb >> 24)};
    u16 padding = ECSIDrawing_Spacing(OPENECS_BADGE_PADDING);

    CLAY_AUTO_ID({.layout = {.padding = {ECSIDrawing_Spacing(OPENECS_BADGE_GAP), 0, 0, 0}}})
    {
        CLAY_AUTO_ID({.layout = {.padding = {padding, padding, 0, 0}}, .cornerRadius = CLAY_CORNER_RADIUS(ECSIDrawing_Spacing(3)), .border = {.color = color, .width = {1, 1, 1, 1, 0}}})
        {
            ECSIDrawing_DeclareLine(panel->badge, color);
        }
    }
}

#pragma endregion Icons and Badges

#pragma region Title Bar

/// @brief Declares the preset's hint between two places of the title bar; one that does not fit slides (ECSITitleBar_SlideHint).
static void ECSIDrawing_DeclareHint(ECSIOSWindow *osWindow, f32 start, f32 end)
{
    const char *hint = ECSITitleBar_GetHint();
    f32 before = ECSILook_Px(16.0f);
    f32 after = ECSILook_Px(8.0f);
    f32 offset = hint != nullptr ? ECSITitleBar_SlideHint(osWindow, ECSILook_TextWidth(hint) - (end - start - before - after)) : 0.0f;

    CLAY_AUTO_ID({
        .layout = {.sizing = {CLAY_SIZING_FIXED(end - start), CLAY_SIZING_FIT(0)}, .padding = {(u16)before, (u16)after, 0, 0}},
        .clip = {.horizontal = true, .childOffset = {-offset, 0.0f}},
    })
    {
        if (hint != nullptr)
        {
            ECSIDrawing_DeclareLine(hint, ECSIDrawing_Color(ECSIColor_TextDim));
        }
    }
}

/// @brief Declares a button of the title bar drawn as a field: a field's colour and frame, its label dimmed at its start, as a field's
/// placeholder is, and its keys at its end; the frame has the accent under the pointer.
static void ECSIDrawing_DeclareTitleField(const ECSIDrawnTitleItem *item, bool under)
{
    u16 padding = ECSIDrawing_Spacing(OPENECS_TITLE_ITEM_PADDING);
    Clay_Color dim = ECSIDrawing_Color(item->enabled ? ECSIColor_TextDim : ECSIColor_Placeholder);

    CLAY_AUTO_ID({
        .layout = {.sizing = {CLAY_SIZING_FIXED(item->rect.w), CLAY_SIZING_FIXED(item->rect.h)}, .padding = {padding, padding, 0, 0}, .childAlignment = {.y = CLAY_ALIGN_Y_CENTER}},
        .backgroundColor = ECSIDrawing_Color(item->on ? ECSIColor_Selected : ECSIColor_Field),
        .border = {.color = ECSIDrawing_Color(under ? ECSIColor_Accent : ECSIColor_Frame), .width = {1, 1, 1, 1, 0}},
        .cornerRadius = CLAY_CORNER_RADIUS(ECSILook_Px(3.0f)),
        .clip = {.horizontal = true},
    })
    {
        ECSIDrawing_DeclareLine(item->label, dim);

        CLAY_AUTO_ID({.layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(0)}}})
        {
        }

        if (item->keys != nullptr)
        {
            ECSIDrawing_DeclareLine(item->keys, dim);
        }
    }
}

/// @brief Declares a window button of the title bar: minimize, maximize or restore, and close.
static void ECSIDrawing_DeclareWindowButton(const ECSIDrawnTitleItem *item, bool under)
{
    Clay_Color dim = ECSIDrawing_Color(ECSIColor_TextDim);
    Clay_Color back = under ? ECSIDrawing_Color(ECSIColor_Hover) : (Clay_Color){0};

    CLAY_AUTO_ID({.layout = {.sizing = {CLAY_SIZING_FIXED(item->rect.w), CLAY_SIZING_FIXED(item->rect.h)}, .childAlignment = {.x = CLAY_ALIGN_X_CENTER, .y = CLAY_ALIGN_Y_CENTER}}, .backgroundColor = back})
    {
        if (item->index == ECSIWindowButton_Close)
        {
            CLAY_TEXT(CLAY_STRING("\u00D7"), CLAY_TEXT_CONFIG({.textColor = dim, .fontSize = (u16)(ECSILook_Get()->fontSize * 1.4f), .wrapMode = CLAY_TEXT_WRAP_NONE}));
        }
        else
        {
            ECSIIcon icon = item->index == ECSIWindowButton_Minimize ? ECSIIcon_Minimize : SDL_strcmp(item->label, "restore") == 0 ? ECSIIcon_Restore
                                                                                                                                   : ECSIIcon_Maximized;
            ECSIDrawing_DeclareIcon(icon, dim, under ? back : ECSIDrawing_Color(ECSIColor_Background));
        }
    }
}

/// @brief Declares a part of the title bar other than a window button: the tool's name, a menu or a button.
static void ECSIDrawing_DeclareTitleItem(const ECSIDrawnTitleItem *item, bool under)
{
    if (item->field)
    {
        ECSIDrawing_DeclareTitleField(item, under);
        return;
    }

    Clay_Color back = item->on ? ECSIDrawing_Color(ECSIColor_Selected) : under ? ECSIDrawing_Color(ECSIColor_Hover)
                                                                               : (Clay_Color){0};

    CLAY_AUTO_ID({
        .layout = {.sizing = {CLAY_SIZING_FIXED(item->rect.w), CLAY_SIZING_FIXED(item->rect.h)}, .childAlignment = {.x = CLAY_ALIGN_X_CENTER, .y = CLAY_ALIGN_Y_CENTER}},
        .backgroundColor = back,
        .cornerRadius = CLAY_CORNER_RADIUS(ECSILook_Px(3.0f)),
    })
    {
        ECSIDrawing_DeclareLine(item->label, ECSIDrawing_Color(item->enabled ? ECSIColor_Text : ECSIColor_TextDim));
    }
}

/// @brief Declares the title bar of an OS window for Clay: the tool's name, the menus and the buttons, the preset's hint, the workspaces' menu,
/// and buttons that minimize, maximize or restore, and close the window (DESIGN 6.11). Each part is drawn where ECSITitleBar_Place put it.
static void ECSIDrawing_DeclareTitleBar(ECSIOSWindow *osWindow)
{
    ECSITitleBar_Place(osWindow);

    CLAY(CLAY_ID("TitleBar"), {
                                  .layout = {
                                      .sizing = {CLAY_SIZING_FIXED(osWindow->width), CLAY_SIZING_FIXED(ECSILook_Get()->titleBarHeight)},
                                      .childAlignment = {.y = CLAY_ALIGN_Y_CENTER},
                                  },
                                  .backgroundColor = ECSIDrawing_Color(ECSIColor_Background),
                                  .floating = {.attachTo = CLAY_ATTACH_TO_ROOT, .offset = {0.0f, 0.0f}},
                              })
    {
        f32 x = 0.0f;
        bool hinted = false;

        for (usz i = 0; i < arrlenu(osWindow->titleItems); i++)
        {
            const ECSIDrawnTitleItem *item = &osWindow->titleItems[i];
            bool under = ECSITitleBar_IsUnder(osWindow, i) && item->enabled;

            // the preset's hint fills the room between the parts at the left and those at the right
            if (!hinted && (item->right || item->type == ECSITitleItemType_Workspace || item->type == ECSITitleItemType_Window))
            {
                ECSIDrawing_DeclareHint(osWindow, x, item->rect.x);
                x = item->rect.x;
                hinted = true;
            }

            // the room before a part
            CLAY_AUTO_ID({.layout = {.sizing = {CLAY_SIZING_FIXED(SDL_max(0.0f, item->rect.x - x)), CLAY_SIZING_FIXED(0)}}})
            {
            }

            x = item->rect.x + item->rect.w;

            if (item->type == ECSITitleItemType_Window)
            {
                ECSIDrawing_DeclareWindowButton(item, under);
            }
            else
            {
                ECSIDrawing_DeclareTitleItem(item, under);
            }
        }
    }
}

#pragma endregion Title Bar

#pragma region Cards

/// @brief Declares a button of a card or of a message dialog: its label, and the keys that do the same, dimmed.
/// @param keys The keys, or nullptr.
/// @param enabled false for a button that cannot be used now, whose label is dimmed too.
static void ECSIDrawing_DeclareButton(Clay_ElementId id, const char *label, const char *keys, bool enabled, bool hovered, ECSIColor border)
{
    u16 padding = ECSIDrawing_Spacing(OPENECS_BUTTON_PADDING);

    CLAY(id, {
                 .layout = {.padding = {padding, padding, ECSIDrawing_Spacing(6), ECSIDrawing_Spacing(6)}, .childGap = padding},
                 .backgroundColor = ECSIDrawing_Color(enabled && hovered ? ECSIColor_ButtonHover : ECSIColor_Button),
                 .cornerRadius = CLAY_CORNER_RADIUS(ECSIDrawing_Spacing(2)),
                 .border = {.color = ECSIDrawing_Color(border), .width = {1, 1, 1, 1, 0}},
             })
    {
        ECSIDrawing_DeclareLine(label, ECSIDrawing_Color(enabled ? ECSIColor_Text : ECSIColor_TextDim));

        if (keys != nullptr)
        {
            ECSIDrawing_DeclareLine(keys, ECSIDrawing_Color(ECSIColor_TextDim));
        }
    }
}

/// @brief Declares the buttons of the card in a panel's place, beside each other, or below each other when they do not fit.
/// @param room The card's width inside its padding.
static void ECSIDrawing_DeclareCardButtons(ECSIOSWindow *osWindow, ECSPanel panel, f32 room)
{
    ECSICardButton buttons[OPENECS_CARD_BUTTONS] = {0};
    usz count = ECSICards_List(panel, buttons);
    f32 width = 0.0f;

    for (usz i = 0; i < count; i++)
    {
        width += (i > 0 ? ECSILook_Px(OPENECS_BUTTON_GAP) : 0.0f) + 2.0f * ECSILook_Px(OPENECS_BUTTON_PADDING) + ECSILook_TextWidth(buttons[i].label);
        width += buttons[i].keys != nullptr ? ECSILook_Px(OPENECS_BUTTON_PADDING) + ECSILook_TextWidth(buttons[i].keys) : 0.0f;
    }

    CLAY_AUTO_ID({
        .layout = {
            .sizing = {CLAY_SIZING_FIXED(room), CLAY_SIZING_FIT(0)},
            // Clay's SDL renderer draws a border a pixel outside its rectangle, which the clip would cut off
            .padding = CLAY_PADDING_ALL(1),
            .childGap = ECSIDrawing_Spacing(OPENECS_BUTTON_GAP),
            .layoutDirection = width + 2.0f <= room ? CLAY_LEFT_TO_RIGHT : CLAY_TOP_TO_BOTTOM,
        },
        .clip = {.horizontal = true},
    })
    {
        for (usz i = 0; i < count; i++)
        {
            Clay_ElementId id = CLAY_IDI("CardButton", (u32)arrlenu(osWindow->cards));
            arrput(osWindow->cards, ((ECSIDrawnCardButton){.panelID = panel->id, .index = i, .button = buttons[i]}));
            ECSIDrawing_KeepText(osWindow, buttons[i].keys);
            ECSIDrawing_DeclareButton(id, buttons[i].label, buttons[i].keys, buttons[i].enabled, ECSICards_IsUnder(panel, i), ECSIColor_Frame);
        }
    }
}

/// @brief Declares the card in the place of a panel that failed, whose plugin is disabled or whose type is missing (DESIGN 14.2): what happened, the panel's type,
/// why, and buttons for what can be done. A long error is cut off above the buttons.
static void ECSIDrawing_DeclareCard(ECSIOSWindow *osWindow, ECSPanel panel)
{
    f32 room = SDL_max(panel->width - 2.0f * ECSILook_Px(OPENECS_CARD_PADDING), 0.0f);
    bool disabled = panel->fault == nullptr && ECSIPlugins_IsDisabled(panel->typeName);
    // a fault, or the misuse that disabled the plugin; a plugin that the user disabled has neither, so its card looks like a panel, not like a failure
    const char *why = panel->fault != nullptr ? panel->fault : ECSIPlugins_GetMisuse(panel->typeName);
    const char *heading = panel->fault != nullptr ? "Panel failed" : disabled ? "Plugin disabled"
                                                                              : "Missing panel type";

    CLAY_AUTO_ID({
        .layout = {
            .sizing = {CLAY_SIZING_FIXED(panel->width), CLAY_SIZING_FIXED(panel->height)},
            .padding = CLAY_PADDING_ALL(ECSIDrawing_Spacing(OPENECS_CARD_PADDING)),
            .childGap = ECSIDrawing_Spacing(12),
            .layoutDirection = CLAY_TOP_TO_BOTTOM,
        },
        .backgroundColor = ECSIDrawing_Color(disabled && why == nullptr ? ECSIColor_Panel : ECSIColor_Placeholder),
        .floating = {.attachTo = CLAY_ATTACH_TO_ROOT, .offset = {panel->x, panel->y}},
    })
    {
        CLAY_AUTO_ID({
            .layout = {.sizing = {CLAY_SIZING_FIXED(room), CLAY_SIZING_FIT(0)}, .childGap = ECSIDrawing_Spacing(6), .layoutDirection = CLAY_TOP_TO_BOTTOM},
            // only down: Clay scrolls a clipped axis and so never narrows a text along it, which then would not wrap
            .clip = {.vertical = true},
        })
        {
            ECSIDrawing_DeclareText(heading, ECSIDrawing_Color(ECSIColor_TextDim));
            ECSIDrawing_DeclareText(panel->typeName, ECSIDrawing_Color(ECSIColor_Text));

            // a traceback's paths are words wider than the panel, which Clay alone would not break
            if (why != nullptr)
            {
                ECSIDrawing_DeclareText(ECSIDrawing_BreakWords(osWindow, why, room), ECSIDrawing_Color(ECSIColor_TextDim));
            }
        }

        ECSIDrawing_DeclareCardButtons(osWindow, panel, room);
    }
}

#pragma endregion Cards

#pragma region Groups

/// @brief Gets the width of the end of a group's tab row, which shows that the group is locked or maximized; 0 when it is neither.
static f32 ECSIDrawing_GetTabEndWidth(const ECSINode *group, const ECSIRoot *root)
{
    f32 marks = ECSIDrawing_GetMarksWidth(group, root);
    return marks > 0.0f ? ECSILook_Px(OPENECS_MENU_ITEM_PADDING) * 2.0f + marks : 0.0f;
}

/// @brief Gets the width in which a group's tabs show: its tab row's, less the row's end.
static f32 ECSIDrawing_GetTabRoom(const ECSINode *group, const ECSIRoot *root)
{
    return group->width - ECSIDrawing_GetTabEndWidth(group, root);
}

/// @brief Gets how wide a tab row fades at an edge that hides tabs, in a room for its tabs.
static f32 ECSIDrawing_GetFadeWidth(f32 room)
{
    f32 width = ECSILook_Px(OPENECS_TAB_FADE);
    return SDL_max(SDL_min(width, room / 4.0f), 0.0f);
}

/// @brief Whether tabs are hidden past the left or the right edge of the room that a group's tabs show in, as the last frame laid them out.
static bool ECSIDrawing_HidesTabs(const ECSINode *group, f32 room, bool right)
{
    // less than a pixel past an edge is not a hidden tab
    return right ? group->tabsWidth - group->tabScroll - room >= 1.0f : group->tabScroll >= 1.0f;
}

/// @brief Declares a tab inside its row: its panel's title and badge, the mark of unsaved work, and its close button.
/// @param place The tab's place in its OS window's tabs, which names its elements.
/// @param focused The shown tab has a line of the accent along its top.
static void ECSIDrawing_DeclareTab(const ECSINode *group, usz index, usz place, bool focused)
{
    // on the shown tab, whose fill is selected, the marks are text, which keeps its contrast there (DESIGN 12.4)
    ECSPanel panel = group->panels[index];
    bool shown = index == group->shown;
    u16 padding = ECSIDrawing_Spacing(12);

    CLAY(CLAY_IDI("Tab", (u32)place), {
                                          .layout = {
                                              .sizing = {CLAY_SIZING_FIT(0), CLAY_SIZING_GROW(0)},
                                              .padding = {padding, padding, 0, 0},
                                              .childAlignment = {.y = CLAY_ALIGN_Y_CENTER},
                                          },
                                          .backgroundColor = ECSIDrawing_Color(shown ? ECSIColor_TabShown : ECSIColor_Tab),
                                          .border = {.color = ECSIDrawing_Color(ECSIColor_Accent), .width = {0, 0, focused && shown ? (u16)SDL_max(1.0f, ECSILook_Px(2.0f)) : 0, 0, 0}},
                                      })
    {
        ECSIDrawing_DeclareLine(panel->title, ECSIDrawing_Color(shown ? ECSIColor_Text : ECSIColor_TextDim));
        ECSIDrawing_DeclareBadge(panel);

        if (panel->unsaved)
        {
            ECSIDrawing_DeclareLine(" *", ECSIDrawing_Color(shown ? ECSIColor_Text : ECSIColor_Accent));
        }

        // panels of a locked group cannot be closed by the user
        if (!group->locked)
        {
            CLAY(CLAY_IDI("TabClose", (u32)place), {.layout = {.padding = {ECSIDrawing_Spacing(8), 0, 0, 0}}})
            {
                ECSIDrawing_DeclareLine("\u00D7", ECSIDrawing_Color(shown ? ECSIColor_Text : ECSIColor_TextDim));
            }
        }
    }
}

/// @brief Declares a shape of the core's own, over the elements at its place.
static void ECSIDrawing_DeclareShape(ECSIShapeType type, SDL_FRect rect)
{
    CLAY_AUTO_ID({
        .layout = {.sizing = {CLAY_SIZING_FIXED(rect.w), CLAY_SIZING_FIXED(rect.h)}},
        .custom = {.customData = (void *)&OPENECS_SHAPES[type]},
        .floating = {.attachTo = CLAY_ATTACH_TO_ROOT, .offset = {rect.x, rect.y}, .zIndex = 1, .pointerCaptureMode = CLAY_POINTER_CAPTURE_MODE_PASSTHROUGH},
    })
    {
    }
}

/// @brief Declares the fades of a group's tab row, at each edge that hides tabs, so the row shows that it goes on there.
static void ECSIDrawing_DeclareFades(const ECSINode *group, f32 room)
{
    f32 width = ECSIDrawing_GetFadeWidth(room);

    if (ECSIDrawing_HidesTabs(group, room, false))
    {
        ECSIDrawing_DeclareShape(ECSIShapeType_FadeLeft, (SDL_FRect){group->x, group->y, width, ECSILayout_GetTabRowHeight()});
    }

    if (ECSIDrawing_HidesTabs(group, room, true))
    {
        ECSIDrawing_DeclareShape(ECSIShapeType_FadeRight, (SDL_FRect){group->x + room - width, group->y, width, ECSILayout_GetTabRowHeight()});
    }
}

/// @brief Declares a group's tab row, with the marks of a locked or maximized group at its end, over the tabs.
static void ECSIDrawing_DeclareTabRow(ECSIOSWindow *osWindow, ECSINode *group)
{
    const ECSIRoot *root = ECSIWindow_RootOf(osWindow);
    bool focused = group->panels[group->shown] == ECSILayout_GetFocus();
    f32 height = ECSILayout_GetTabRowHeight();

    CLAY_AUTO_ID({
        .layout = {.sizing = {CLAY_SIZING_FIXED(group->width), CLAY_SIZING_FIXED(height)}, .childGap = 1, .layoutDirection = CLAY_LEFT_TO_RIGHT},
        .backgroundColor = ECSIDrawing_Color(ECSIColor_TabRow),
        .clip = {.horizontal = true, .childOffset = {-group->tabScroll, 0.0f}},
        .floating = {.attachTo = CLAY_ATTACH_TO_ROOT, .offset = {group->x, group->y}},
    })
    {
        for (usz i = 0; i < arrlenu(group->panels); i++)
        {
            ECSIDrawing_DeclareTab(group, i, arrlenu(osWindow->tabs), focused);
            arrput(osWindow->tabs, ((ECSIDrawnTab){.group = group, .index = i}));
        }
    }

    ECSIDrawing_DeclareFades(group, ECSIDrawing_GetTabRoom(group, root));
    f32 endWidth = ECSIDrawing_GetTabEndWidth(group, root);

    if (endWidth <= 0.0f)
    {
        return;
    }

    CLAY_AUTO_ID({
        .layout = {
            .sizing = {CLAY_SIZING_FIXED(endWidth), CLAY_SIZING_FIXED(height)},
            .padding = {ECSIDrawing_Spacing(OPENECS_MENU_ITEM_PADDING), 0, 0, 0},
            .childGap = ECSIDrawing_Spacing(OPENECS_MENU_ITEM_PADDING),
            .childAlignment = {.y = CLAY_ALIGN_Y_CENTER},
        },
        .backgroundColor = ECSIDrawing_Color(ECSIColor_TabRow),
        .floating = {.attachTo = CLAY_ATTACH_TO_ROOT, .offset = {group->x + group->width - endWidth, group->y}, .zIndex = 1},
    })
    {
        ECSIDrawing_DeclareMarks(group, root);
    }
}

/// @brief Declares the frame around a group, its tab row too, so groups stand apart from each other and from the colour between them, with rounded corners.
static void ECSIDrawing_DeclareFrame(const ECSINode *group)
{
    f32 radius = ECSILook_Px(OPENECS_GROUP_RADIUS);

    f32 right = group->x + group->width - radius;
    f32 bottom = group->y + group->height - radius;

    // ECSIDrawing_DrawCorner fills the room outside each corner's arc in the colour between the groups
    ECSIDrawing_DeclareShape(ECSIShapeType_TopLeft, (SDL_FRect){group->x, group->y, radius, radius});
    ECSIDrawing_DeclareShape(ECSIShapeType_TopRight, (SDL_FRect){right, group->y, radius, radius});
    ECSIDrawing_DeclareShape(ECSIShapeType_BottomRight, (SDL_FRect){right, bottom, radius, radius});
    ECSIDrawing_DeclareShape(ECSIShapeType_BottomLeft, (SDL_FRect){group->x, bottom, radius, radius});

    // Clay's SDL renderer draws a border a pixel outside its rectangle, so the rectangle is a pixel inside the group
    CLAY_AUTO_ID({
        .layout = {.sizing = {CLAY_SIZING_FIXED(SDL_max(group->width - 2.0f, 0.0f)), CLAY_SIZING_FIXED(SDL_max(group->height - 2.0f, 0.0f))}},
        .border = {.color = ECSIDrawing_Color(ECSIColor_Frame), .width = {1, 1, 1, 1, 0}},
        .cornerRadius = CLAY_CORNER_RADIUS(radius - 1.0f),
        .floating = {.attachTo = CLAY_ATTACH_TO_ROOT, .offset = {group->x + 1.0f, group->y + 1.0f}, .zIndex = 1, .pointerCaptureMode = CLAY_POINTER_CAPTURE_MODE_PASSTHROUGH},
    })
    {
    }
}

/// @brief Declares a group: its tab row when it has more than one panel, its frame, and the card in the place of its shown panel when that cannot be shown. userData is the OS window.
static void ECSIDrawing_DeclareGroup(ECSINode *group, void *userData)
{
    if (arrlenu(group->panels) == 0)
    {
        return;
    }

    if (arrlenu(group->panels) >= 2)
    {
        ECSIDrawing_DeclareTabRow(userData, group);
    }

    ECSIDrawing_DeclareFrame(group);
    ECSPanel panel = group->panels[group->shown];

    if (ECSIPanel_IsPlaceholder(panel))
    {
        ECSIDrawing_DeclareCard(userData, panel);
    }
}

/// @brief Declares the focus border around the focused panel.
static void ECSIDrawing_DeclareFocusBorder(ECSPanel focus)
{
    CLAY_AUTO_ID({
        .layout = {.sizing = {CLAY_SIZING_FIXED(focus->width), CLAY_SIZING_FIXED(focus->height)}},
        .border = {.color = ECSIDrawing_Color(ECSIColor_Accent), .width = {1, 1, 1, 1, 0}},
        .cornerRadius = CLAY_CORNER_RADIUS(ECSILook_Px(OPENECS_GROUP_RADIUS) - 1.0f),
        .floating = {.attachTo = CLAY_ATTACH_TO_ROOT, .offset = {focus->x, focus->y}, .zIndex = 1, .pointerCaptureMode = CLAY_POINTER_CAPTURE_MODE_PASSTHROUGH},
    })
    {
    }
}

#pragma endregion Groups

#pragma region Marks of the Pointer

/// @brief Declares a mark over the panels: a rectangle of the accent with rounded corners, which lets the pointer's events through.
static void ECSIDrawing_DeclareMark(SDL_FRect mark, f32 radius)
{
    CLAY_AUTO_ID({
        .layout = {.sizing = {CLAY_SIZING_FIXED(mark.w), CLAY_SIZING_FIXED(mark.h)}},
        .backgroundColor = ECSIDrawing_Color(ECSIColor_Accent),
        .cornerRadius = CLAY_CORNER_RADIUS(radius),
        .floating = {.attachTo = CLAY_ATTACH_TO_ROOT, .offset = {mark.x, mark.y}, .zIndex = 2, .pointerCaptureMode = CLAY_POINTER_CAPTURE_MODE_PASSTHROUGH},
    })
    {
    }
}

/// @brief Declares the grip of a lone group: the panel's title and badge, on its top edge, and whether its group is locked or maximized.
/// @param marks What the pointer marks when the grip is the one under it, which takes its events; nullptr for one that shows a panel's badge all the time and lets them through to the panel.
static void ECSIDrawing_DeclareGrip(const ECSINode *group, const ECSIRoot *root, const ECSIPointerMarks *marks)
{
    ECSPanel panel = group->panels[0];
    u16 padding = ECSIDrawing_Spacing(OPENECS_MENU_ITEM_PADDING);
    u16 radius = ECSIDrawing_Spacing(4);
    f32 width = ECSIDrawing_WidthOf(panel->title) + ECSIDrawing_GetBadgeWidth(panel) + ECSIDrawing_GetMarksWidth(group, root) + 2.0f * (f32)padding;
    width = SDL_min(width, group->width);

    // it is centred on the edge, or, for a panel with controls, on the pointer, and kept inside the group
    bool follows = marks != nullptr && arrlenu(panel->controls) > 0;
    f32 left = follows ? SDL_clamp(marks->gripX - width / 2.0f, group->x, group->x + group->width - width) : group->x + (group->width - width) / 2.0f;

    CLAY(marks != nullptr ? CLAY_ID("Grip") : CLAY_IDI("BadgeGrip", panel->id), {
                                                                                    .layout = {
                                                                                        .sizing = {CLAY_SIZING_FIXED(width), CLAY_SIZING_FIXED(ECSILook_Get()->gripHeight)},
                                                                                        .padding = {padding, padding, 0, 0},
                                                                                        .childGap = padding,
                                                                                        .childAlignment = {.x = CLAY_ALIGN_X_CENTER, .y = CLAY_ALIGN_Y_CENTER},
                                                                                    },
                                                                                    .backgroundColor = ECSIDrawing_Color(ECSIColor_Overlay),
                                                                                    .cornerRadius = {0, 0, radius, radius},
                                                                                    .border = {.color = ECSIDrawing_Color(ECSIColor_Frame), .width = {1, 1, 0, 1, 0}},
                                                                                    .clip = {.horizontal = true},
                                                                                    .floating = {.attachTo = CLAY_ATTACH_TO_ROOT, .offset = {left, group->y}, .zIndex = 2, .pointerCaptureMode = marks != nullptr ? CLAY_POINTER_CAPTURE_MODE_CAPTURE : CLAY_POINTER_CAPTURE_MODE_PASSTHROUGH},
                                                                                })
    {
        ECSIDrawing_DeclareLine(panel->title, ECSIDrawing_Color(ECSIColor_Text));
        ECSIDrawing_DeclareBadge(panel);
        ECSIDrawing_DeclareMarks(group, root);
    }
}

/// @brief What ECSIDrawing_DeclareBadgeGrip needs: the root of the groups, and the group whose grip is under the pointer.
typedef struct ECSIBadgeGrips
{
    const ECSIRoot *root;
    const ECSINode *under;
} ECSIBadgeGrips;

/// @brief Declares the grip of a lone group whose panel has a badge, so the badge shows, unless the grip under the pointer shows there. userData is the ECSIBadgeGrips.
static void ECSIDrawing_DeclareBadgeGrip(ECSINode *group, void *userData)
{
    const ECSIBadgeGrips *grips = userData;

    if (arrlenu(group->panels) == 1 && group->panels[0]->badge != nullptr && group != grips->under)
    {
        ECSIDrawing_DeclareGrip(group, grips->root, nullptr);
    }
}

/// @brief Declares a line along the middle of a divider's gap.
/// @param units The line's thickness, in layout units.
static void ECSIDrawing_DeclareDividerLine(ECSIDivider divider, f32 units)
{
    f32 line = SDL_max(1.0f, ECSILook_Px(units));
    SDL_FRect gap = ECSILayout_DividerRect(divider);
    SDL_FRect mark = divider.split->vertical ? (SDL_FRect){gap.x, SDL_roundf(gap.y + (gap.h - line) / 2.0f), gap.w, line}
                                             : (SDL_FRect){SDL_roundf(gap.x + (gap.w - line) / 2.0f), gap.y, line, gap.h};
    ECSIDrawing_DeclareMark(mark, line / 2.0f);
}

/// @brief Declares the marks of a dragged divider that lines up (6.3): a thick line along it, and along the divider it lines up with, and at
/// its middle a label with the share it lines up with, such as 1/2.
static void ECSIDrawing_DeclareSnap(ECSIOSWindow *osWindow, ECSIDivider divider, const ECSIDividerSnap *snap)
{
    ECSIDrawing_DeclareDividerLine(divider, OPENECS_DIVIDER_SNAP_LINE);

    if (snap->divider.split != nullptr)
    {
        ECSIDrawing_DeclareDividerLine(snap->divider, OPENECS_DIVIDER_SNAP_LINE);
    }

    char *share = nullptr;

    if (snap->numerator == 0 || SDL_asprintf(&share, "%u/%u", snap->numerator, snap->denominator) < 0)
    {
        return;
    }

    ECSIDrawing_KeepText(osWindow, share);
    SDL_FRect gap = ECSILayout_DividerRect(divider);

    CLAY_AUTO_ID({
        .layout = {.padding = {ECSIDrawing_Spacing(4), ECSIDrawing_Spacing(4), ECSIDrawing_Spacing(1), ECSIDrawing_Spacing(1)}},
        .backgroundColor = ECSIDrawing_Color(ECSIColor_Overlay),
        .cornerRadius = CLAY_CORNER_RADIUS(ECSIDrawing_Spacing(4)),
        .border = {.color = ECSIDrawing_Color(ECSIColor_Accent), .width = {1, 1, 1, 1, 0}},
        .floating = {.attachTo = CLAY_ATTACH_TO_ROOT, .attachPoints = {.element = CLAY_ATTACH_POINT_CENTER_CENTER}, .offset = {gap.x + gap.w / 2.0f, gap.y + gap.h / 2.0f}, .zIndex = 2, .pointerCaptureMode = CLAY_POINTER_CAPTURE_MODE_PASSTHROUGH},
    })
    {
        ECSIDrawing_DeclareLine(share, ECSIDrawing_Color(ECSIColor_Text));
    }
}

/// @brief Declares the highlight of the dividers under the pointer, or dragged: a thin line along each one, and where splits meet, a square where
/// they cross; and the marks of the dragged ones that line up.
static void ECSIDrawing_DeclareDividers(ECSIOSWindow *osWindow, const ECSIPointerMarks *marks)
{
    for (usz i = 0; i < marks->dividerCount; i++)
    {
        ECSIDrawing_DeclareDividerLine(marks->dividers[i], OPENECS_DIVIDER_LINE);
    }

    for (usz i = 0; i < marks->dividerCount; i++)
    {
        if (marks->snaps[i].snapped)
        {
            ECSIDrawing_DeclareSnap(osWindow, marks->dividers[i], &marks->snaps[i]);
        }
    }

    if (marks->dividerCount < 2)
    {
        return;
    }

    // the crossing: the width of the divider across a horizontal split, and the height of the one across a vertical split, a line wider each way
    bool first = marks->dividers[0].split->vertical;
    SDL_FRect standing = ECSILayout_DividerRect(marks->dividers[first ? 1 : 0]);
    SDL_FRect lying = ECSILayout_DividerRect(marks->dividers[first ? 0 : 1]);
    f32 line = SDL_max(1.0f, ECSILook_Px(OPENECS_DIVIDER_LINE));
    ECSIDrawing_DeclareMark((SDL_FRect){standing.x - line, lying.y - line, standing.w + 2.0f * line, lying.h + 2.0f * line}, line);
}

/// @brief Declares the highlight of the place where the dragged panel lands.
static void ECSIDrawing_DeclareDrop(SDL_FRect rect)
{
    CLAY_AUTO_ID({
        .layout = {.sizing = {CLAY_SIZING_FIXED(rect.w), CLAY_SIZING_FIXED(rect.h)}},
        .backgroundColor = ECSIDrawing_Color(ECSIColor_Drop),
        .border = {.color = ECSIDrawing_Color(ECSIColor_Accent), .width = {2, 2, 2, 2, 0}},
        .floating = {.attachTo = CLAY_ATTACH_TO_ROOT, .offset = {rect.x, rect.y}, .zIndex = 4, .pointerCaptureMode = CLAY_POINTER_CAPTURE_MODE_PASSTHROUGH},
    })
    {
    }
}

#pragma endregion Marks of the Pointer

#pragma region Menus and Dialogs

/// @brief Declares a menu's entry: its label, the submenus that it is in when a search found it, and its keys at the end.
static void ECSIDrawing_DeclareMenuEntry(const ECSIMenuRow *row, f32 height, bool selected)
{
    u16 padding = ECSIDrawing_Spacing(OPENECS_MENU_ITEM_PADDING);

    CLAY_AUTO_ID({
        .layout = {
            .sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(height)},
            .padding = {padding, padding, 0, 0},
            .childGap = padding,
            .childAlignment = {.y = CLAY_ALIGN_Y_CENTER},
        },
        .backgroundColor = selected && !row->disabled ? ECSIDrawing_Color(ECSIColor_Selected) : (Clay_Color){0},
        .cornerRadius = CLAY_CORNER_RADIUS(ECSIDrawing_Spacing(2)),
    })
    {
        ECSIDrawing_DeclareLine(row->label, ECSIDrawing_Color(row->disabled ? ECSIColor_TextDim : ECSIColor_Text));

        if (row->place != nullptr)
        {
            ECSIDrawing_DeclareLine(row->place, ECSIDrawing_Color(ECSIColor_TextDim));
        }

        CLAY_AUTO_ID({.layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(0)}}})
        {
        }
        ECSIDrawing_DeclareLine(row->keys != nullptr ? row->keys : "", ECSIDrawing_Color(ECSIColor_TextDim));
    }
}

/// @brief Declares a menu's row: an entry; a line; a heading with a line above it and dim text; or the search typed into the menu, with a text cursor in the accent after it, over a line.
static void ECSIDrawing_DeclareMenuRow(const ECSIMenuView *menu, usz i)
{
    const ECSIMenuRow *row = &menu->rows[i];
    f32 height = ECSIMenuViews_GetRowHeight(menu, i);

    if (row->type == ECSIMenuRowType_Entry)
    {
        ECSIDrawing_DeclareMenuEntry(row, height, i == menu->selected);
        return;
    }

    u16 padding = ECSIDrawing_Spacing(OPENECS_MENU_ITEM_PADDING);
    bool search = row->type == ECSIMenuRowType_Search;
    bool headingLine = row->type == ECSIMenuRowType_Heading && i > 0 && menu->rows[i - 1].type != ECSIMenuRowType_Search;

    CLAY_AUTO_ID({
        .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(height)}, .padding = {padding, padding, 0, 0}, .childGap = 1, .childAlignment = {.y = CLAY_ALIGN_Y_CENTER}},
        .border = {.color = ECSIDrawing_Color(ECSIColor_Frame), .width = {.top = headingLine ? 1 : 0, .bottom = search ? 1 : 0}},
    })
    {
        if (row->type == ECSIMenuRowType_Line)
        {
            CLAY_AUTO_ID({.layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(1)}}, .backgroundColor = ECSIDrawing_Color(ECSIColor_Frame)})
            {
            }
        }
        else
        {
            ECSIDrawing_DeclareLine(row->label, ECSIDrawing_Color(search ? ECSIColor_Text : ECSIColor_TextDim));
        }

        if (search)
        {
            CLAY_AUTO_ID({.layout = {.sizing = {CLAY_SIZING_FIXED(SDL_max(1.0f, ECSILook_Px(1.5f))), CLAY_SIZING_FIXED(height - ECSILook_Px(8.0f))}}, .backgroundColor = ECSIDrawing_Color(ECSIColor_Accent)})
            {
            }
        }
    }
}

/// @brief Declares the open menus of an OS window: the first menu, then its submenus over it. A menu longer than the window shows its rows scrolled.
static void ECSIDrawing_DeclareMenus(const ECSIOSWindow *osWindow)
{
    usz count = 0;
    const ECSIMenuView *menus = ECSIMenuViews_GetIn(osWindow, &count);

    for (usz level = 0; level < count && menus[level].rows != nullptr; level++)
    {
        const ECSIMenuView *menu = &menus[level];
        SDL_FRect rect = menu->rect;

        CLAY(CLAY_IDI("Menu", (u32)level), {
                                               .layout = {
                                                   .sizing = {CLAY_SIZING_FIXED(rect.w), CLAY_SIZING_FIXED(rect.h)},
                                                   .padding = CLAY_PADDING_ALL(ECSIDrawing_Spacing(OPENECS_MENU_PADDING)),
                                                   .layoutDirection = CLAY_TOP_TO_BOTTOM,
                                               },
                                               .backgroundColor = ECSIDrawing_Color(ECSIColor_Overlay),
                                               .cornerRadius = CLAY_CORNER_RADIUS(ECSIDrawing_Spacing(4)),
                                               .border = {.color = ECSIDrawing_Color(ECSIColor_Frame), .width = {1, 1, 1, 1, 0}},
                                               .floating = {.attachTo = CLAY_ATTACH_TO_ROOT, .offset = {rect.x, rect.y}, .zIndex = (i16)(5 + level)},
                                           })
        {
            // the rows scroll inside the menu's padding, each with the height that ECSIMenuViews_ItemAt counts with
            CLAY_AUTO_ID({
                .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)}, .layoutDirection = CLAY_TOP_TO_BOTTOM},
                .clip = {.vertical = true, .childOffset = {0.0f, -menu->scroll}},
            })
            {
                for (usz i = 0; i < menu->count; i++)
                {
                    ECSIDrawing_DeclareMenuRow(menu, i);
                }
            }
        }
    }
}

/// @brief Declares the message dialog: a shade over the whole OS window, and in its middle a box with the title, the message and a row of buttons.
static void ECSIDrawing_DeclareDialog(ECSIOSWindow *osWindow, const ECSIDialogView *dialog)
{
    f32 width = SDL_max(1.0f, SDL_min(ECSILook_Px(OPENECS_DIALOG_WIDTH), osWindow->width - 2.0f * ECSILook_Px(OPENECS_DIALOG_MARGIN)));
    // a path is a word wider than the box, which Clay alone would not break
    f32 room = width - 2.0f * ECSILook_Px(OPENECS_CARD_PADDING);
    const char *title = ECSIDrawing_BreakWords(osWindow, dialog->title, room);
    osWindow->dialogMessage = ECSIDrawing_BreakWords(osWindow, dialog->message, room);
    Clay_Color shade = ECSIDrawing_Color(ECSIColor_Background);
    shade.a = 176.0f;

    CLAY(CLAY_ID("DialogShade"), {
                                     .layout = {.sizing = {CLAY_SIZING_FIXED(osWindow->width), CLAY_SIZING_FIXED(osWindow->height)}, .childAlignment = {.x = CLAY_ALIGN_X_CENTER, .y = CLAY_ALIGN_Y_CENTER}},
                                     .backgroundColor = shade,
                                     .floating = {.attachTo = CLAY_ATTACH_TO_ROOT, .zIndex = 20},
                                 })
    {
        CLAY(CLAY_ID("Dialog"), {
                                    .layout = {
                                        .sizing = {CLAY_SIZING_FIXED(width), CLAY_SIZING_FIT(0)},
                                        .padding = CLAY_PADDING_ALL(ECSIDrawing_Spacing(OPENECS_CARD_PADDING)),
                                        .childGap = ECSIDrawing_Spacing(12),
                                        .layoutDirection = CLAY_TOP_TO_BOTTOM,
                                    },
                                    .backgroundColor = ECSIDrawing_Color(ECSIColor_Overlay),
                                    .cornerRadius = CLAY_CORNER_RADIUS(ECSIDrawing_Spacing(4)),
                                    .border = {.color = ECSIDrawing_Color(ECSIColor_Frame), .width = {1, 1, 1, 1, 0}},
                                })
        {
            ECSIDrawing_DeclareText(title, ECSIDrawing_Color(ECSIColor_Accent));
            ECSIDrawing_DeclareText(osWindow->dialogMessage, ECSIDrawing_Color(ECSIColor_Text));

            // the buttons line up at the right; the one that Return presses has the accent's border, and the one under the pointer is lighter
            CLAY_AUTO_ID({.layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(0)}, .childGap = ECSIDrawing_Spacing(OPENECS_BUTTON_GAP), .childAlignment = {.x = CLAY_ALIGN_X_RIGHT}}})
            {
                for (usz i = 0; i < dialog->count; i++)
                {
                    ECSIDrawing_DeclareButton(CLAY_IDI("DialogButton", (u32)i), dialog->buttons[i], nullptr, true, (i32)i == dialog->hover, i == dialog->selected ? ECSIColor_Accent : ECSIColor_Frame);
                    arrput(osWindow->dialogButtons, (SDL_FRect){0});
                }
            }
        }
    }
}

#pragma endregion Menus and Dialogs

/// @brief Declares the core's own interface in an OS window. The focus border, the menus and the message dialog show in one OS window each.
static void ECSIDrawing_DeclareInterface(ECSIOSWindow *osWindow)
{
    const ECSIRoot *root = ECSIWindow_RootOf(osWindow);
    ECSPanel focus = ECSILayout_GetFocus();
    ECSIPointerMarks marks = {0};
    ECSIPointer_GetMarks(osWindow, &marks);
    ECSIBadgeGrips grips = {root, marks.grip};
    ECSIOSWindow *dialogWindow = nullptr;
    const ECSIDialogView *dialog = ECSIDialogViews_Get(&dialogWindow);

    CLAY(CLAY_ID("Root"), {.layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)}}})
    {
        if (osWindow->framed)
        {
            ECSIDrawing_DeclareTitleBar(osWindow);
        }

        ECSILayout_ForEachGroup(root, ECSIDrawing_DeclareGroup, osWindow);

        if (focus != nullptr && ECSILayout_RootOf(focus) == root)
        {
            ECSIDrawing_DeclareFocusBorder(focus);
        }

        ECSILayout_ForEachGroup(root, ECSIDrawing_DeclareBadgeGrip, &grips);
        ECSIDrawing_DeclareDividers(osWindow, &marks);

        if (marks.grip != nullptr)
        {
            ECSIDrawing_DeclareGrip(marks.grip, root, &marks);
        }

        if (marks.drops)
        {
            ECSIDrawing_DeclareDrop(marks.drop);
        }

        ECSIDrawing_DeclareMenus(osWindow);

        if (dialog != nullptr && dialogWindow == osWindow)
        {
            ECSIDrawing_DeclareDialog(osWindow, dialog);
        }
    }
}

#pragma region Places

/// @brief Gives where Clay just laid out an element of this frame. It keeps those of older frames too, so an element that the frame does not have must not be asked for.
static SDL_FRect ECSIDrawing_RectOf(Clay_ElementId id)
{
    Clay_BoundingBox box = Clay_GetElementData(id).boundingBox;
    return (SDL_FRect){box.x, box.y, box.width, box.height};
}

/// @brief Cuts a rectangle off at the sides of a room, such as the row that shows a tab.
static SDL_FRect ECSIDrawing_CutTo(SDL_FRect rect, f32 left, f32 right)
{
    f32 start = SDL_max(rect.x, left);
    f32 end = SDL_min(rect.x + rect.w, right);
    return (SDL_FRect){start, rect.y, SDL_max(end - start, 0.0f), rect.h};
}

/// @brief Gives how far a tab row scrolls so that its shown tab is whole in a room, beside the fades of the tabs that are hidden around it, from how far it is scrolled.
/// @param shown Where the shown tab is in the OS window; one wider than the room shows its start.
static f32 ECSIDrawing_ScrollToTab(const ECSINode *group, SDL_FRect shown, f32 room)
{
    f32 fade = ECSIDrawing_GetFadeWidth(room);
    f32 start = shown.x - group->x + group->tabScroll;
    f32 end = start + shown.w + (group->shown + 1 < arrlenu(group->panels) ? fade : 0.0f);
    start -= group->shown > 0 ? fade : 0.0f;
    f32 scroll = SDL_max(group->tabScroll, end - room);
    return SDL_min(scroll, start);
}

/// @brief Keeps where the tabs of an OS window are, keeps each row's scroll inside it, and scrolls a newly shown tab into view.
static void ECSIDrawing_FitTabs(ECSIOSWindow *osWindow)
{
    ECSIDrawnTab *tabs = osWindow->tabs;

    for (usz first = 0, next = 0; first < arrlenu(tabs); first = next)
    {
        // the tabs of one group are next to each other in the list. The end of the row covers the tabs, so they show and scroll within the rest of it
        ECSINode *group = tabs[first].group;
        f32 room = ECSIDrawing_GetTabRoom(group, ECSIWindow_RootOf(osWindow));

        for (; next < arrlenu(tabs) && tabs[next].group == group; next++)
        {
            tabs[next].rect = ECSIDrawing_RectOf(CLAY_IDI("Tab", (u32)next));
            tabs[next].shown = ECSIDrawing_CutTo(tabs[next].rect, group->x, group->x + room);
            tabs[next].close = group->locked ? (SDL_FRect){0} : ECSIDrawing_RectOf(CLAY_IDI("TabClose", (u32)next));
        }

        bool faded = ECSIDrawing_HidesTabs(group, room, true);
        group->tabsWidth = tabs[next - 1].rect.x + tabs[next - 1].rect.w - tabs[first].rect.x;
        f32 scroll = group->tabScroll;

        if (group->scrolledTo != group->panels[group->shown])
        {
            group->scrolledTo = group->panels[group->shown];
            scroll = ECSIDrawing_ScrollToTab(group, tabs[first + group->shown].rect, room);
        }

        scroll = SDL_clamp(scroll, 0.0f, SDL_max(0.0f, group->tabsWidth - room));

        // the row was drawn by the tabs' widths in the frame before
        if (scroll != group->tabScroll || faded != ECSIDrawing_HidesTabs(group, room, true))
        {
            group->tabScroll = scroll;
            ECSILayout_RequestFrame();
        }
    }
}

/// @brief Forgets what an OS window keeps of its last frame.
static void ECSIDrawing_ForgetPlaces(ECSIOSWindow *osWindow)
{
    arrsetlen(osWindow->titleItems, 0);
    arrsetlen(osWindow->tabs, 0);
    arrsetlen(osWindow->cards, 0);
    arrsetlen(osWindow->dialogButtons, 0);
    osWindow->grip = (SDL_FRect){0};
    osWindow->dialogMessage = nullptr;
    osWindow->hintSlides = false;
}

/// @brief Keeps where the parts of the interface that Clay just laid out are, which the pointer and the tests find.
static void ECSIDrawing_KeepPlaces(ECSIOSWindow *osWindow)
{
    ECSIPointerMarks marks = {0};
    ECSIPointer_GetMarks(osWindow, &marks);
    ECSIDrawing_FitTabs(osWindow);
    osWindow->grip = marks.grip != nullptr ? ECSIDrawing_RectOf(CLAY_ID("Grip")) : (SDL_FRect){0};

    // a card cuts off a button wider than its room
    for (usz i = 0; i < arrlenu(osWindow->cards); i++)
    {
        ECSPanel panel = ECSLayout_FindPanel(osWindow->cards[i].panelID);
        SDL_FRect rect = ECSIDrawing_RectOf(CLAY_IDI("CardButton", (u32)i));
        osWindow->cards[i].rect = ECSIDrawing_CutTo(rect, panel->x, panel->x + panel->width - ECSILook_Px(OPENECS_CARD_PADDING));
    }

    for (usz i = 0; i < arrlenu(osWindow->dialogButtons); i++)
    {
        osWindow->dialogButtons[i] = ECSIDrawing_RectOf(CLAY_IDI("DialogButton", (u32)i));
    }
}

#pragma endregion Places

#pragma region Rendering

/// @brief Draws a text command of Clay with the text an earlier frame made for the same size and content, or makes one.
/// A text too long for the key is made and destroyed each time.
static void ECSIDrawing_DrawText(ECSIDrawing *drawing, const Clay_RenderCommand *command)
{
    const Clay_TextRenderData *data = &command->renderData.text;
    TTF_Font *font = ECSILook_FontOfSize(data->fontSize);

    if (font == nullptr)
    {
        return;
    }

    // the map keeps copies of its keys
    if (drawing->texts == nullptr)
    {
        sh_new_strdup(drawing->texts);
    }

    char key[256];
    int keyLength = SDL_snprintf(key, sizeof(key), "%u|%.*s", (unsigned)data->fontSize, (int)data->stringContents.length, data->stringContents.chars);
    bool keep = keyLength > 0 && (usz)keyLength < sizeof(key);
    ptrdiff_t place = keep ? shgeti(drawing->texts, key) : -1;
    TTF_Text *text = place >= 0 ? drawing->texts[place].value.text : nullptr;

    if (place >= 0)
    {
        drawing->texts[place].value.frame = drawing->frame;
    }
    else
    {
        text = TTF_CreateText(drawing->renderer.textEngine, font, data->stringContents.chars, (size_t)data->stringContents.length);

        if (text == nullptr)
        {
            return;
        }

        if (keep)
        {
            shput(drawing->texts, key, ((ECSIKeptText){text, drawing->frame}));
        }
    }

    // Clay's renderer draws at whole pixels
    Clay_Color color = data->textColor;
    TTF_SetTextColor(text, (u8)color.r, (u8)color.g, (u8)color.b, (u8)color.a);
    TTF_DrawRendererText(text, (f32)(int)command->boundingBox.x, (f32)(int)command->boundingBox.y);

    if (!keep)
    {
        TTF_DestroyText(text);
    }
}

/// @brief Destroys the kept texts that the last frame did not draw, once there are many, so a window keeps about as many as it shows.
static void ECSIDrawing_ForgetOldTexts(ECSIDrawing *drawing)
{
    if (shlenu(drawing->texts) < OPENECS_KEPT_TEXTS)
    {
        return;
    }

    // removing an entry moves the last one into its place, which this walk saw already
    for (ptrdiff_t i = shlen(drawing->texts) - 1; i >= 0; i--)
    {
        if (drawing->texts[i].value.frame != drawing->frame)
        {
            TTF_DestroyText(drawing->texts[i].value.text);
            char key[256];
            SDL_strlcpy(key, drawing->texts[i].key, sizeof(key));
            (void)shdel(drawing->texts, key);
        }
    }
}

/// @brief Gets a colour of the interface for a corner of a triangle.
static SDL_FColor ECSIDrawing_GetVertexColor(ECSIColor color, f32 alpha)
{
    SDL_Color shown = ECSILook_Get()->colors[color];
    return (SDL_FColor){(f32)shown.r / 255.0f, (f32)shown.g / 255.0f, (f32)shown.b / 255.0f, alpha};
}

/// @brief Fades the tabs at an edge of their row into the row's colour.
static void ECSIDrawing_DrawFade(SDL_Renderer *renderer, bool right, Clay_BoundingBox box)
{
    SDL_FColor left = ECSIDrawing_GetVertexColor(ECSIColor_TabRow, right ? 0.0f : 1.0f);
    SDL_FColor end = ECSIDrawing_GetVertexColor(ECSIColor_TabRow, right ? 1.0f : 0.0f);
    const SDL_Vertex vertices[] = {
        {{box.x, box.y}, left, {0.0f, 0.0f}},
        {{box.x, box.y + box.height}, left, {0.0f, 0.0f}},
        {{box.x + box.width, box.y}, end, {0.0f, 0.0f}},
        {{box.x + box.width, box.y + box.height}, end, {0.0f, 0.0f}},
    };
    const int indices[] = {0, 1, 2, 2, 1, 3};
    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
    SDL_RenderGeometry(renderer, nullptr, vertices, SDL_arraysize(vertices), indices, SDL_arraysize(indices));
}

/// @brief Fills the room outside the arc of a group's rounded corner in the colour between the groups:
/// a fan of triangles from the corner's point to the arc.
static void ECSIDrawing_DrawCorner(SDL_Renderer *renderer, ECSIShapeType corner, Clay_BoundingBox box)
{
    f32 radius = box.width;
    bool right = corner == ECSIShapeType_TopRight || corner == ECSIShapeType_BottomRight;
    bool bottom = corner == ECSIShapeType_BottomRight || corner == ECSIShapeType_BottomLeft;
    f32 centerX = right ? box.x : box.x + radius;
    f32 centerY = bottom ? box.y : box.y + radius;
    f32 start = (f32)(corner + 2) * SDL_PI_F / 2.0f;
    SDL_FColor fill = ECSIDrawing_GetVertexColor(ECSIColor_Background, 1.0f);

    SDL_Vertex vertices[OPENECS_CORNER_STEPS + 2];
    int indices[OPENECS_CORNER_STEPS * 3];
    vertices[0] = (SDL_Vertex){{right ? box.x + radius : box.x, bottom ? box.y + radius : box.y}, fill, {0.0f, 0.0f}};

    for (int i = 0; i <= OPENECS_CORNER_STEPS; i++)
    {
        f32 angle = start + (f32)i * SDL_PI_F / 2.0f / (f32)OPENECS_CORNER_STEPS;
        vertices[i + 1] = (SDL_Vertex){{centerX + SDL_cosf(angle) * radius, centerY + SDL_sinf(angle) * radius}, fill, {0.0f, 0.0f}};
    }

    for (usz i = 0; i < OPENECS_CORNER_STEPS; i++)
    {
        indices[i * 3] = 0;
        indices[i * 3 + 1] = (int)i + 1;
        indices[i * 3 + 2] = (int)i + 2;
    }

    SDL_RenderGeometry(renderer, nullptr, vertices, OPENECS_CORNER_STEPS + 2, indices, OPENECS_CORNER_STEPS * 3);
}

/// @brief Draws a shape of the core's own, which a custom command of Clay places.
static void ECSIDrawing_DrawShape(SDL_Renderer *renderer, const Clay_RenderCommand *command)
{
    ECSIShapeType type = *(const ECSIShapeType *)command->renderData.custom.customData;

    if (type == ECSIShapeType_FadeLeft || type == ECSIShapeType_FadeRight)
    {
        ECSIDrawing_DrawFade(renderer, type == ECSIShapeType_FadeRight, command->boundingBox);
        return;
    }

    ECSIDrawing_DrawCorner(renderer, type, command->boundingBox);
}

/// @brief Draws Clay's commands: texts with the texts kept from earlier frames, and the rest with Clay's SDL renderer, which makes each text again every frame.
static void ECSIDrawing_Render(ECSIDrawing *drawing, Clay_RenderCommandArray commands)
{
    drawing->frame++;
    i32 start = 0;

    for (i32 i = 0; i <= commands.length; i++)
    {
        const Clay_RenderCommand *command = i < commands.length ? Clay_RenderCommandArray_Get(&commands, i) : nullptr;

        if (command != nullptr && command->commandType != CLAY_RENDER_COMMAND_TYPE_TEXT && command->commandType != CLAY_RENDER_COMMAND_TYPE_CUSTOM)
        {
            continue;
        }

        // the commands before the text, in one call
        if (i > start)
        {
            Clay_RenderCommandArray part = {.capacity = i - start, .length = i - start, .internalArray = commands.internalArray + start};
            SDL_Clay_RenderClayCommands(&drawing->renderer, &part);
        }

        if (command != nullptr && command->commandType == CLAY_RENDER_COMMAND_TYPE_CUSTOM)
        {
            ECSIDrawing_DrawShape(drawing->renderer.renderer, command);
        }
        else if (command != nullptr)
        {
            ECSIDrawing_DrawText(drawing, command);
        }

        start = i + 1;
    }

    ECSIDrawing_ForgetOldTexts(drawing);
}

#pragma endregion Rendering

#pragma endregion Source Only

SHUResult ECSIDrawing_Open(ECSIOSWindow *osWindow)
{
    SDL_assert(osWindow != nullptr && osWindow->drawing == nullptr);

    ECSIDrawing *drawing = SDL_calloc(1, sizeof(ECSIDrawing));

    if (drawing == nullptr)
    {
        return SHUResult_ErrAllocation;
    }

    u32 size = Clay_MinMemorySize();
    osWindow->drawing = drawing;
    drawing->renderer = (Clay_SDL3RendererData){.renderer = osWindow->renderer, .textEngine = TTF_CreateRendererTextEngine(osWindow->renderer)};
    drawing->clayMemory = SDL_malloc(size);

    if (drawing->renderer.textEngine == nullptr || drawing->clayMemory == nullptr)
    {
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "Cannot create a text engine: %s", SDL_GetError());
        ECSIDrawing_Close(osWindow);
        return SHUResult_ErrInternal;
    }

    Clay_Arena arena = Clay_CreateArenaWithCapacityAndMemory(size, drawing->clayMemory);
    drawing->clay = Clay_Initialize(arena, (Clay_Dimensions){osWindow->width, osWindow->height}, (Clay_ErrorHandler){ECSIDrawing_LogError, nullptr});
    Clay_SetMeasureTextFunction(ECSIDrawing_Measure, nullptr);
    return SHUResult_Ok;
}

void ECSIDrawing_Close(ECSIOSWindow *osWindow)
{
    SDL_assert(osWindow != nullptr);

    ECSIDrawing *drawing = osWindow->drawing;

    if (drawing == nullptr)
    {
        return;
    }

    arrfree(osWindow->titleItems);
    arrfree(osWindow->tabs);
    arrfree(osWindow->cards);
    arrfree(osWindow->dialogButtons);
    ECSIDrawing_FreeFrameTexts(drawing);
    ECSIDrawing_DestroyTexts(drawing);

    // the kept texts belong to the text engine
    if (drawing->renderer.textEngine != nullptr)
    {
        TTF_DestroyRendererTextEngine(drawing->renderer.textEngine);
    }

    // Clay keeps the context it used last; one in freed memory must never be current
    if (Clay_GetCurrentContext() == drawing->clay)
    {
        Clay_SetCurrentContext(nullptr);
    }

    SDL_free(drawing->clayMemory);
    SDL_free(drawing);
    osWindow->drawing = nullptr;
    osWindow->dialogMessage = nullptr;
}

void ECSIDrawing_Draw(ECSIOSWindow *osWindow)
{
    SDL_assert(osWindow != nullptr && osWindow->drawing != nullptr);

    ECSIDrawing *drawing = osWindow->drawing;
    Clay_SetCurrentContext(drawing->clay);

    // the texts and widths of a font that the core closed are made again with the new one
    if (drawing->fontNumber != ECSILook_Get()->fontNumber)
    {
        drawing->fontNumber = ECSILook_Get()->fontNumber;
        ECSIDrawing_DestroyTexts(drawing);
        Clay_ResetMeasureTextCache();
    }

    ECSIDrawing_ForgetPlaces(osWindow);
    ECSIDrawing_FreeFrameTexts(drawing);
    Clay_SetLayoutDimensions((Clay_Dimensions){osWindow->width, osWindow->height});
    Clay_BeginLayout();
    ECSIDrawing_DeclareInterface(osWindow);
    Clay_RenderCommandArray commands = Clay_EndLayout(0.0f);
    ECSIDrawing_KeepPlaces(osWindow);
    ECSIDrawing_Render(drawing, commands);
}
