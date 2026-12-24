#include "interface/Window.h"

#include "base/Log.h"
#include "base/Profile.h"
#include "runtime/Settings.h"

#include "SDL3/SDL.h"
#include "SDL3_ttf/SDL_ttf.h"
#include "clay/clay.h"
#include "clay/claySDL3.h"
#include "stb/stbSDL3.h"

#pragma region Source Only

/// @brief Refresh rate assumed when the display's is unknown.
#define OPENECS_FALLBACK_FRAME_RATE 60.0f
/// @brief How far the frame limit is above the refresh rate.
#define OPENECS_FRAME_RATE_MARGIN 1.1f
/// @brief Width of the mark between tabs where a dragged panel is inserted.
#define OPENECS_TAB_GAP_WIDTH 3.0f
/// @brief Padding around a panel menu and inside its entries.
#define OPENECS_MENU_PADDING 6.0f
#define OPENECS_MENU_ITEM_PADDING 10.0f
/// @brief Size of the marks of a locked and a maximized group, and of the title bar's icons, relative to the font size.
#define OPENECS_ICON_SCALE 0.9f
/// @brief Width of a title bar button, relative to the title bar's height.
#define OPENECS_TITLE_BUTTON_WIDTH 1.5f

/// @brief Room on each side of a title bar part's label, and between the bar's edge or kinds of parts, in layout units.
#define OPENECS_TITLE_ITEM_PADDING 8.0f

/// @brief How far a title bar part's highlight is from the bar's top and bottom, in layout units.
#define OPENECS_TITLE_ITEM_INSET 3.0f

/// @brief Room left before the window buttons, so a window with many title bar parts can still be dragged, in layout units.
#define OPENECS_TITLE_DRAG_ROOM 48.0f

/// @brief How long the pointer stays on a part of the title bar before its tooltip shows.
#define OPENECS_TOOLTIP_DELAY SDL_MS_TO_NS(500)

/// @brief How wide a tooltip's text is at most before it wraps, in layout units.
#define OPENECS_TOOLTIP_WIDTH 320.0f

/// @brief How fast a hint that does not fit slides, in layout units a second.
#define OPENECS_HINT_SPEED 30.0f

/// @brief How long a sliding hint rests at each end.
#define OPENECS_HINT_REST SDL_MS_TO_NS(1500)

/// @brief Radius of the corners of each group, in layout units.
#define OPENECS_GROUP_RADIUS 6.0f

/// @brief Thickness of the line that highlights a divider under the pointer, in layout units.
#define OPENECS_DIVIDER_LINE 2.0f

/// @brief Thickness of the line that marks a dragged divider lined up with a place, and the divider it lines up with, in layout units (6.3).
#define OPENECS_DIVIDER_SNAP_LINE 4.0f

/// @brief How many straight steps draw the arc of a group's rounded corner.
#define OPENECS_CORNER_STEPS 8

/// @brief How many texts an OS window keeps before it destroys those its last frame did not draw.
#define OPENECS_KEPT_TEXTS 256

/// @brief How far from an OS window's edge the pointer resizes it, when OpenECS draws the title bar, in layout units.
#define OPENECS_RESIZE_EDGE 6.0f
/// @brief How long a panel dropped outside its OS window waits for the pointer to enter another one, where the system does not tell where windows are, in nanoseconds.
#define OPENECS_PENDING_DROP_NANOSECONDS SDL_MS_TO_NS(400)

/// @brief Room at a button's left and right end and between its label and its keys, and between two buttons, in layout units.
#define OPENECS_BUTTON_PADDING 12.0f
#define OPENECS_BUTTON_GAP 8.0f

/// @brief Widest a message dialog is, and the room it keeps from the OS window's edges, in layout units.
#define OPENECS_DIALOG_WIDTH 440.0f
#define OPENECS_DIALOG_MARGIN 24.0f

/// @brief A colour of the core's interface. Each is a setting, in OPENECS_WINDOW_SETTINGS.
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

/// @brief The window's core settings; their values are in the core's settings file. The colours come first, in the order of ECSIColor.
static const ECSSettingDesc OPENECS_WINDOW_SETTINGS[] = {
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
    {.name = "ecs.windowWidth", .type = ECSSettingType_Integer, .description = "Initial window width (in layout units)", .min = 100.0, .max = 16384.0},
    {.name = "ecs.windowHeight", .type = ECSSettingType_Integer, .description = "Initial window height (in layout units)", .min = 100.0, .max = 16384.0},
    {.name = "ecs.font", .type = ECSSettingType_Path, .description = "TrueType font for the UI; relative paths start at the executable's folder"},
    {.name = "ecs.fontSize", .type = ECSSettingType_Number, .description = "Base UI font size (in layout units)", .min = 6.0, .max = 40.0},
    {.name = "ecs.scale", .type = ECSSettingType_Number, .description = "UI scale factor (e.g. 1.25)", .min = 0.5, .max = 4.0, .step = 0.05},
    {.name = "ecs.gripHeight", .type = ECSSettingType_Number, .description = "Height of panel drag grips (in layout units)", .min = 8.0, .max = 100.0},
    {.name = "ecs.gripZone", .type = ECSSettingType_Number, .description = "Top-edge hover distance that reveals a panel grip (in layout units)", .min = 0.0, .max = 200.0},
    {.name = "ecs.dragThreshold", .type = ECSSettingType_Number, .description = "Drag threshold in layout units before detaching a tab or panel", .min = 0.0, .max = 100.0},
    {.name = "ecs.dockEdge", .type = ECSSettingType_Number, .description = "Window-edge snap distance when docking panels (in layout units)", .min = 0.0, .max = 200.0},
    {.name = "ecs.splitDepth", .type = ECSSettingType_Number, .description = "Panel-edge band width for splitting when docking (in layout units)", .min = 0.0, .max = 1000.0},
    {.name = "ecs.titleBar", .type = ECSSettingType_Bool, .description = "Draw a custom OpenECS title bar and window frame (disable to use the OS frame)"},
    {.name = "ecs.titleBarHeight", .type = ECSSettingType_Number, .description = "Height of the custom title bar (in layout units)", .min = 16.0, .max = 100.0},
};

/// @brief A small picture of the core's interface, drawn with rectangles, so the font needs no symbols.
typedef enum ECSIIcon
{
    ECSIIcon_Locked = 0,
    ECSIIcon_Maximized,
    ECSIIcon_Minimize,
    ECSIIcon_Restore,
} ECSIIcon;

/// @brief A tab drawn in the last frame, so a click can find it.
typedef struct ECSIDrawnTab
{
    ECSINode *group;
    usz index;
} ECSIDrawnTab;

/// @brief A button of the card in a panel's place, drawn in the last frame, so a click can find it.
typedef struct ECSIDrawnCardButton
{
    u32 panelID;
    usz index;             // among the card's buttons
    ECSICardButton button; // its keys are one of the window's frameTexts
} ECSIDrawnCardButton;

/// @brief A shown menu. Each line pair is an entry's key text and its label.
typedef struct ECSIMenuView
{
    const ECSIMenuRow *rows; // nullptr when this menu is closed
    usz count;
    usz selected;
    SDL_FRect rect;    // the menu's rectangle, kept inside its OS window
    f32 itemHeight;    // an entry's and a heading's height; a line's is less
    f32 *tops;         // stb_ds array of each row's top, from the top of the first
    f32 contentHeight; // all rows' height, which may be more than the menu shows
    f32 scroll;        // how far the rows are scrolled up, when they do not fit
} ECSIMenuView;

/// @brief An OS window: the main window, or a pop-out window, with what the core draws in it.
/// @brief A text that an OS window drew, kept for the next frames, as making one takes long.
/// @brief The corners of a group, which the core's renderer rounds: Clay gives each one's place in a custom element whose data points to one of these.
static const u8 OPENECS_CORNERS[4] = {0, 1, 2, 3}; // top left, top right, bottom right, bottom left

typedef struct ECSIKeptText
{
    TTF_Text *text;
    u64 frame; // the last frame that drew it
} ECSIKeptText;

typedef struct ECSIOSWindow
{
    u32 rootID; // the pop-out root it shows; 0 for the main window, which shows the current workspace's main root
    SDL_Window *window;
    bool iconGiven; // the core gave it WINDOW.icon; else it has the system's default
    SDL_Renderer *renderer;
    Clay_SDL3RendererData clayRenderer;
    Clay_Context *clay;
    void *clayMemory;
    f32 width; // in layout units
    f32 height;
    ECSIDrawnTab *tabs;             // stb_ds array of the tabs drawn in its last frame
    ECSIDrawnCardButton *cards;     // stb_ds array of the buttons of the cards drawn in its last frame
    char **frameTexts;              // stb_ds array of texts made for its last frame, such as a fault broken to its panel's width, which Clay reads until the frame is drawn
    ECSIDrawnTitleItem *titleItems; // stb_ds array of the parts of the title bar drawn in its last frame
    f32 titleRight;                 // where the parts at the right start: the workspaces' menu, or the window buttons
    bool hintSlides;                // its hint slid in its last frame, so frames follow

    // stb_ds string map of the texts drawn, by size and content, made with its renderer's text engine
    struct
    {
        char *key;
        ECSIKeptText value;
    } *texts;
    u64 frame;    // the frames drawn, counted
    u64 raised;   // when it last opened or got the focus, counted across the OS windows; the highest is in front
    bool changed; // what it shows changed, so it is drawn and presented in the next frame
} ECSIOSWindow;

/// @brief How a popup is shown: in an SDL popup window, or inside its panel's OS window when the video driver has no popup windows.
typedef struct ECSIPopupView
{
    u32 rootID;             // the root of the OS window it belongs to; it is made again if its panel moves to another one
    SDL_Window *window;     // SDL's popup window, or nullptr when it is drawn inside the OS window
    SDL_Renderer *renderer; // the popup window's
    SDL_Texture *texture;   // its pixels, made by the renderer that shows them
    SDL_FRect rect;         // where it shows, in the layout units of its panel's OS window
    bool changed;           // its pixels or its place changed, so its popup window is presented again
} ECSIPopupView;

/// @brief The GPU device that every OS window's renderer and every GPU panel shares. An offscreen renderer owns it, so it outlives the OS windows and the plugins, which release their GPU objects first.
typedef struct ECSIGpu
{
    SDL_Renderer *owner;    // the offscreen GPU renderer that made the device
    SDL_GPUDevice *device;  // nullptr without a GPU renderer
    bool cannotPresentSaid; // the warning that an OS window cannot present on the GPU was logged
} ECSIGpu;

static struct
{
    ECSIOSWindow **windows;    // stb_ds array: the main window, then the pop-out windows
    ECSIGpu gpu;               // kept from ECSIWindow_Terminate to ECSIWindow_DestroyDevice
    ECSIOSWindow *eventWindow; // the OS window of the pointer event being handled; positions are in its layout units
    f32 pointerX;              // the pointer's last position in pointerWindow, in layout units; while it is locked, where it stays
    f32 pointerY;
    ECSIOSWindow *pointerWindow; // the OS window of the pointer's last move or press, or nullptr before the first
    ECSIOSWindow *lockWindow;    // the OS window that the pointer is locked to, or nullptr
    ECSPopup eventPopup;         // the popup whose SDL popup window has the pointer event being handled, or nullptr
    bool noPopupWindows;         // the video driver has no popup windows, so popups are drawn inside the OS windows
    ECSIOSWindow *gripWindow;
    ECSIOSWindow *dropWindow; // the OS window where the dragged panel lands, or nullptr for a pop-out
    ECSIOSWindow *menuWindow; // the OS window that shows the menus
    u32 focusRoot;            // the root of the focused panel in the last frame, so its OS window comes forward when the focus moves to it
    char *title;              // of every OS window
    char *hint;               // what the preset tells a new user, shown after the title in the title bar OpenECS draws, or nullptr
    SDL_Surface *icon;        // of every OS window, from the preset's app.icon, or nullptr for the system's default
    bool iconRefusedSaid;     // the system took no window's icon, which is said once
    TTF_Font *font;           // the core's font; Clay's renderer takes it as a list of one

    i64 framePercent;     // frame rate as a percentage of the refresh rate, from ecs.vsync; 0 for no vsync and no limit
    u64 frameNanoseconds; // shortest time between frames, from the display's refresh rate; 0 for no limit
    u64 lastFrameTicks;
    u64 hintSince; // when the hint of the focused OS window began to slide, or 0 while no hint slides
    bool hintHeld; // the hint never slides, as in a test

    ECSINode *gripGroup;          // lone group whose grip is shown, or nullptr
    f32 gripX;                    // the pointer's x when the grip was last placed: a panel with controls shows its grip under it
    ECSIDivider dragDividers[2];  // the dragged dividers: two where splits meet
    usz dragDividerCount;         // 0 while no divider is dragged
    ECSIDividerSnap dragSnaps[2]; // what each dragged divider lines up with, which is marked
    char dragShares[2][24];       // the text of each dragged divider's share, such as "1/2", which its mark shows
    f32 dragDividerX;             // how far right of the middle of the dragged divider across a horizontal split the press was, so it does not jump
    f32 dragDividerY;             // how far below the middle of the dragged divider across a vertical split the press was
    ECSIDivider hoverDividers[2]; // the dividers under the pointer, which are highlighted: two where splits meet
    usz hoverDividerCount;        // 0 while the pointer is over no divider
    ECSIOSWindow *hoverWindow;    // the OS window of hoverDividers

    u64 raises; // counts the OS windows' openings and focus changes, so the one in front is known (ECSIOSWindow.raised)

    ECSPanel dragPanel; // panel pressed on its tab or grip, or nullptr; it is dragged once the pointer moves far enough
    bool dragGroup;     // the whole group of dragPanel is dragged, pressed on its tab row
    bool dragging;
    f32 dragStartX;
    f32 dragStartY;
    f32 tabWheel;       // the wheel's turn over a tab row that has not shown another tab yet, in steps
    ECSIDrop drop;      // where the dragged panel lands now
    bool dropOutside;   // the pointer is outside every OS window whose place is known, as on Wayland outside the window it was dragged from
    SDL_FRect dropRect; // the highlight of the drop place

    // on Wayland, which does not tell where windows are, a panel released outside its OS window lands where the pointer enters next
    struct
    {
        ECSPanel panel;     // the released panel, or nullptr
        bool group;         // its whole group was dragged
        ECSIOSWindow *from; // the OS window it was dragged from
        ECSIDrop drop;      // where it lands if no other OS window takes it: a pop-out, or nowhere when it is alone in its OS window already
        u64 until;          // when it lands there
    } pending;

    ECSIMenuView *menus; // stb_ds array of the open menus: the first menu, then its submenus, as deep as they go

    const ECSIDialogView *dialog; // the message dialog that Input waits on, or nullptr
    ECSIOSWindow *dialogWindow;   // the OS window that shows it
    const char *dialogMessage;    // its message as the last frame showed it, a long word broken to the box's width, which that OS window keeps

    // from the settings; the sizes are in pixels: the setting times ecs.scale
    Clay_Color colors[ECSIColor_Count];
    f32 fontSize;
    f32 gripHeight;
    f32 gripZone;
    f32 dragThreshold;
    f32 dockEdge;
    f32 splitDepth;
    bool titleBar;
    f32 titleBarHeight;

    ECSITitleItem *titleItems; // stb_ds array of the title bar's menus and buttons, with labels it owns
    ECSICardFunction ListCard; // gives the buttons of the card in a panel's place, or nullptr; Menus gives it

    // copies of the font, one for each size the interface draws texts in, as a kept text is laid out again when its font's size changes
    struct
    {
        u16 size;
        TTF_Font *font;
    } *sizedFonts;

    // stb_ds string map of the widths of the title bar's texts, as measuring a text takes long; emptied when the settings change
    struct
    {
        char *key;
        f32 value;
    } *textWidths;

    // the part of the title bar, with its tooltip, or the button of a card under the pointer
    struct
    {
        ECSIOSWindow *window; // the OS window, or nullptr when the pointer is on none of them
        i64 item;             // the part, in the window's titleItems, or -1
        i32 button;           // the window button: 1 minimize, 2 maximize or restore, 3 close; 0 for none
        u32 cardPanel;        // the id of the panel in whose place the button's card is, or 0
        usz cardButton;       // the button, among the card's
        u64 since;            // when the pointer came to it
        bool due;             // the pointer stayed long enough for its tooltip
        bool hidden;          // a press hides the tooltip until the pointer goes to another part
    } hover;
} WINDOW = {0};

/// @brief Gives a size of the core's interface in pixels: the size in layout units times ecs.scale, rounded.
static f32 ECSIWindow_Px(f32 units)
{
    return SDL_roundf(units * ECSIPanels_GetScale());
}

/// @brief Gives a padding, gap or corner radius of the core's interface for Clay, in pixels.
static u16 ECSIWindow_Spacing(f32 units)
{
    return (u16)ECSIWindow_Px(units);
}

static Clay_String ECSIWindow_ClayText(const char *text)
{
    return (Clay_String){.isStaticallyAllocated = false, .length = (int32_t)SDL_strlen(text), .chars = text};
}

static void ECSIWindow_ClayError(Clay_ErrorData error)
{
    SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "Clay: %.*s", (int)error.errorText.length, error.errorText.chars);
}

/// @brief Destroys the texts that an OS window keeps between frames, which its renderer's text engine laid out with the core's font.
static void ECSIWindow_DestroyKeptTexts(ECSIOSWindow *osWindow)
{
    for (usz i = 0; i < shlenu(osWindow->texts); i++)
    {
        TTF_DestroyText(osWindow->texts[i].value.text);
    }

    shfree(osWindow->texts);
}

/// @brief Closes the core's font and its copies, and forgets the texts that the OS windows laid out and measured with them.
static void ECSIWindow_CloseFont(void)
{
    for (usz i = 0; i < arrlenu(WINDOW.windows); i++)
    {
        ECSIWindow_DestroyKeptTexts(WINDOW.windows[i]);
        Clay_SetCurrentContext(WINDOW.windows[i]->clay);
        Clay_ResetMeasureTextCache();
    }

    for (usz i = 0; i < arrlenu(WINDOW.sizedFonts); i++)
    {
        TTF_CloseFont(WINDOW.sizedFonts[i].font);
    }

    arrfree(WINDOW.sizedFonts);
    TTF_CloseFont(WINDOW.font);
    WINDOW.font = nullptr;
}

/// @brief Frees the texts an OS window made for its last frame.
static void ECSIWindow_FreeTexts(ECSIOSWindow *osWindow)
{
    for (usz i = 0; i < arrlenu(osWindow->frameTexts); i++)
    {
        SDL_free(osWindow->frameTexts[i]);
    }

    arrfree(osWindow->frameTexts);
}

/// @brief Gives a text with a line break inside each word wider than a width, as Clay breaks lines only between words, so a long path wraps
/// too, and two spaces for each tab; the OS window keeps it until its next frame. Gives the text itself when it cannot be copied.
static const char *ECSIWindow_BreakWords(ECSIOSWindow *osWindow, const char *text, f32 width)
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
            TTF_MeasureString(WINDOW.font, text + i, end - i, (int)SDL_max(width, 1.0f), &measured, &fits);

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

    arrput(osWindow->frameTexts, copy);
    return copy;
}

/// @brief Gets the copy of the core's font at a size, made when first asked for.
/// @return The font, or nullptr if it cannot be made.
static TTF_Font *ECSIWindow_FontOfSize(u16 size)
{
    for (usz i = 0; i < arrlenu(WINDOW.sizedFonts); i++)
    {
        if (WINDOW.sizedFonts[i].size == size)
        {
            return WINDOW.sizedFonts[i].font;
        }
    }

    TTF_Font *font = TTF_CopyFont(WINDOW.font);

    if (font == nullptr || !TTF_SetFontSize(font, (f32)size))
    {
        TTF_CloseFont(font);
        return nullptr;
    }

    arrput(WINDOW.sizedFonts, ((typeof(*WINDOW.sizedFonts)){size, font}));
    return font;
}

/// @brief Measures text for Clay, with the copy of the core's font that draws it.
static Clay_Dimensions ECSIWindow_MeasureText(Clay_StringSlice text, Clay_TextElementConfig *config, void *userData)
{
    (void)userData;

    int width = 0;
    int height = 0;
    TTF_Font *font = ECSIWindow_FontOfSize(config->fontSize);

    if (font != nullptr)
    {
        TTF_GetStringSize(font, text.chars, (size_t)text.length, &width, &height);
    }

    return (Clay_Dimensions){(f32)width, (f32)height};
}

/// @brief Reads the size of an OS window.
static void ECSIWindow_ReadSize(ECSIOSWindow *osWindow)
{
    int width = 0;
    int height = 0;
    SDL_GetWindowSize(osWindow->window, &width, &height);

    osWindow->width = (f32)width;
    osWindow->height = (f32)height;
}

/// @brief Gets the root an OS window shows, or nullptr if it shows none now: the main window shows the current workspace's main root, and a pop-out window its own root while its workspace is current.
static ECSIRoot *ECSIWindow_RootOf(const ECSIOSWindow *osWindow)
{
    if (osWindow == nullptr)
    {
        return nullptr;
    }

    if (osWindow->rootID == 0)
    {
        usz count = 0;
        ECSIRoot *const *roots = ECSILayout_GetRoots(&count);
        return count > 0 ? roots[0] : nullptr;
    }

    bool shown = false;
    ECSIRoot *root = ECSILayout_FindRoot(osWindow->rootID, &shown);
    return shown ? root : nullptr;
}

/// @brief Finds the OS window that shows a root of the current workspace.
static ECSIOSWindow *ECSIWindow_FindByRoot(const ECSIRoot *root)
{
    for (usz i = 0; root != nullptr && i < arrlenu(WINDOW.windows); i++)
    {
        if (ECSIWindow_RootOf(WINDOW.windows[i]) == root)
        {
            return WINDOW.windows[i];
        }
    }

    return nullptr;
}

/// @brief Finds an OS window by SDL's id; the main window if it is none of them.
static ECSIOSWindow *ECSIWindow_FindByID(SDL_WindowID id)
{
    for (usz i = 0; i < arrlenu(WINDOW.windows); i++)
    {
        if (SDL_GetWindowID(WINDOW.windows[i]->window) == id)
        {
            return WINDOW.windows[i];
        }
    }

    return arrlenu(WINDOW.windows) > 0 ? WINDOW.windows[0] : nullptr;
}

/// @brief Checks whether an OS window is shown.
static bool ECSIWindow_IsShown(const ECSIOSWindow *osWindow)
{
    return (SDL_GetWindowFlags(osWindow->window) & SDL_WINDOW_HIDDEN) == 0 && ECSIWindow_RootOf(osWindow) != nullptr;
}

/// @brief Checks whether the windows are on Wayland, which never tells where a window is on the screen, and gives a hidden window no refreshes.
static bool ECSIWindow_OnWayland(void)
{
    const char *driver = SDL_GetCurrentVideoDriver();
    return driver != nullptr && SDL_strcmp(driver, "wayland") == 0;
}

/// @brief Gets the height of the title bar that OpenECS draws in its OS windows; 0 when the system draws them.
static f32 ECSIWindow_GetTitleHeight(void)
{
    return WINDOW.titleBar ? WINDOW.titleBarHeight : 0.0f;
}

/// @brief Gets the width of a title bar button.
static f32 ECSIWindow_GetTitleButtonWidth(void)
{
    return WINDOW.titleBarHeight * OPENECS_TITLE_BUTTON_WIDTH;
}

/// @brief Gives the edge or corner of an OS window that a point resizes the window by, or SDL_HITTEST_NORMAL away from the edges.
static SDL_HitTestResult ECSIWindow_HitEdge(f32 x, f32 y, f32 width, f32 height)
{
    bool left = x < ECSIWindow_Px(OPENECS_RESIZE_EDGE);
    bool right = x >= width - ECSIWindow_Px(OPENECS_RESIZE_EDGE);
    bool top = y < ECSIWindow_Px(OPENECS_RESIZE_EDGE);
    bool bottom = y >= height - ECSIWindow_Px(OPENECS_RESIZE_EDGE);

    if (top && left)
    {
        return SDL_HITTEST_RESIZE_TOPLEFT;
    }

    if (top && right)
    {
        return SDL_HITTEST_RESIZE_TOPRIGHT;
    }

    if (bottom && left)
    {
        return SDL_HITTEST_RESIZE_BOTTOMLEFT;
    }

    if (bottom && right)
    {
        return SDL_HITTEST_RESIZE_BOTTOMRIGHT;
    }

    if (top)
    {
        return SDL_HITTEST_RESIZE_TOP;
    }

    if (bottom)
    {
        return SDL_HITTEST_RESIZE_BOTTOM;
    }

    if (left)
    {
        return SDL_HITTEST_RESIZE_LEFT;
    }

    return right ? SDL_HITTEST_RESIZE_RIGHT : SDL_HITTEST_NORMAL;
}

/// @brief Tells SDL which part of an OS window moves or resizes it, when OpenECS draws its title bar: the edges resize it, and the title bar moves it, apart from its buttons.
static SDL_HitTestResult SDLCALL ECSIWindow_HitTest(SDL_Window *window, const SDL_Point *point, void *data)
{
    const ECSIOSWindow *osWindow = data;
    int width = 0;
    int height = 0;
    SDL_GetWindowSize(window, &width, &height);
    f32 x = (f32)point->x;
    f32 y = (f32)point->y;

    // a maximized or fullscreen window has no edges to resize it by
    SDL_HitTestResult edge = SDL_HITTEST_NORMAL;

    if ((SDL_GetWindowFlags(window) & (SDL_WINDOW_MAXIMIZED | SDL_WINDOW_FULLSCREEN)) == 0)
    {
        edge = ECSIWindow_HitEdge(x, y, (f32)width, (f32)height);
    }

    if (edge != SDL_HITTEST_NORMAL)
    {
        return edge;
    }

    // the title bar's own parts and buttons are clicked, and the rest of it moves the window, the tool's name too
    if (y >= WINDOW.titleBarHeight)
    {
        return SDL_HITTEST_NORMAL;
    }

    for (usz i = 0; i < arrlenu(osWindow->titleItems); i++)
    {
        const ECSIDrawnTitleItem *item = &osWindow->titleItems[i];

        if (item->kind != ECSITitleKind_Name && x >= item->rect.x && x < item->rect.x + item->rect.w)
        {
            return SDL_HITTEST_NORMAL;
        }
    }

    return SDL_HITTEST_DRAGGABLE;
}

/// @brief Lets OpenECS draw an OS window's title bar, or leaves it to the system.
static void ECSIWindow_ApplyTitleBar(ECSIOSWindow *osWindow)
{
    SDL_SetWindowBordered(osWindow->window, !WINDOW.titleBar);
    SDL_SetWindowHitTest(osWindow->window, WINDOW.titleBar ? ECSIWindow_HitTest : nullptr, osWindow);
}

/// @brief Finds the shown OS window under a point given in the event window's layout units: the event window itself, or another one that the point falls in on the screen.
/// @param retX Gets the point's position in the found window.
/// @param retY Gets the point's position in the found window.
/// @return The OS window, or nullptr if the point is outside every one.
static ECSIOSWindow *ECSIWindow_FindAt(f32 x, f32 y, f32 *retX, f32 *retY)
{
    ECSIOSWindow *eventWindow = WINDOW.eventWindow;
    *retX = x;
    *retY = y;

    // windows know their places on the screen, except on Wayland, where a point outside the event window falls in none
    if (eventWindow == nullptr || ECSIWindow_OnWayland())
    {
        return eventWindow == nullptr || ECSILayout_Contains((SDL_FRect){0.0f, 0.0f, eventWindow->width, eventWindow->height}, x, y) ? eventWindow : nullptr;
    }

    int eventX = 0;
    int eventY = 0;
    SDL_GetWindowPosition(eventWindow->window, &eventX, &eventY);
    ECSIOSWindow *front = nullptr;

    // where windows overlap, the one in front takes the point; SDL does not tell the windows' order, so the one that last opened or got the focus counts as in front
    for (usz i = 0; i < arrlenu(WINDOW.windows); i++)
    {
        ECSIOSWindow *osWindow = WINDOW.windows[i];
        int left = eventX;
        int top = eventY;

        if (!ECSIWindow_IsShown(osWindow) || (osWindow != eventWindow && !SDL_GetWindowPosition(osWindow->window, &left, &top)))
        {
            continue;
        }

        f32 localX = x + (f32)(eventX - left);
        f32 localY = y + (f32)(eventY - top);

        if (ECSILayout_Contains((SDL_FRect){0.0f, 0.0f, osWindow->width, osWindow->height}, localX, localY) && (front == nullptr || osWindow->raised > front->raised))
        {
            front = osWindow;
            *retX = localX;
            *retY = localY;
        }
    }

    return front;
}

/// @brief Forgets the nodes the window points to; the layout calls it after the trees change.
static void ECSIWindow_Forget(void)
{
    ECSIWindow_CancelDrag();
    WINDOW.gripGroup = nullptr;
    WINDOW.dragDividerCount = 0;
    WINDOW.hoverDividerCount = 0;

    // a drop that waits on Wayland names a panel and nodes that may be gone, so it is dropped too, and the panel stays where it was
    WINDOW.pending.panel = nullptr;

    // the tabs drawn in the last frame name groups and places in them, so a press finds no tab until the next frame draws them again
    for (usz i = 0; i < arrlenu(WINDOW.windows); i++)
    {
        arrsetlen(WINDOW.windows[i]->tabs, 0);
    }
}

#pragma region Dragging

/// @brief Checks whether a point of a group is on its tab row; a group with one panel has none.
static bool ECSIWindow_IsOnTabRow(const ECSINode *group, f32 y)
{
    return arrlenu(group->panels) >= 2 && y < group->y + ECSILayout_GetTabRowHeight();
}

/// @brief Finds the group whose tab row is at a point of an OS window.
static ECSINode *ECSIWindow_TabRowGroupAt(const ECSIOSWindow *osWindow, f32 x, f32 y)
{
    ECSINode *group = ECSILayout_GroupAt(ECSIWindow_RootOf(osWindow), x, y);
    return group != nullptr && ECSIWindow_IsOnTabRow(group, y) ? group : nullptr;
}

/// @brief Finds the gap between a group's tabs nearest to a point, from the tabs drawn in the OS window's last frame.
static ECSIDrop ECSIWindow_FindTabGap(ECSIOSWindow *osWindow, ECSINode *group, f32 x, SDL_FRect *retRect)
{
    ECSIDrop drop = {.zone = ECSIZone_Tabs, .root = ECSIWindow_RootOf(osWindow), .group = group, .index = 0};
    f32 gapX = group->x;
    Clay_SetCurrentContext(osWindow->clay);

    for (usz i = 0; i < arrlenu(osWindow->tabs); i++)
    {
        Clay_ElementData tab = Clay_GetElementData(CLAY_IDI("Tab", (u32)i));

        if (osWindow->tabs[i].group != group || !tab.found)
        {
            continue;
        }

        if (x > tab.boundingBox.x + tab.boundingBox.width / 2.0f)
        {
            drop.index = osWindow->tabs[i].index + 1;
            gapX = tab.boundingBox.x + tab.boundingBox.width;
        }
        else if (osWindow->tabs[i].index == drop.index)
        {
            gapX = tab.boundingBox.x;
        }
    }

    *retRect = (SDL_FRect){gapX - ECSIWindow_Px(OPENECS_TAB_GAP_WIDTH) / 2.0f, group->y, ECSIWindow_Px(OPENECS_TAB_GAP_WIDTH), ECSILayout_GetTabRowHeight()};
    return drop;
}

/// @brief Gives the edge of the layout that a point is near enough to dock a panel along, or ECSIZone_None away from the edges.
static ECSIZone ECSIWindow_WindowEdgeAt(const ECSIRoot *root, f32 x, f32 y)
{
    if (x < WINDOW.dockEdge)
    {
        return ECSIZone_WindowLeft;
    }

    if (x >= root->width - WINDOW.dockEdge)
    {
        return ECSIZone_WindowRight;
    }

    if (y < root->top + WINDOW.dockEdge)
    {
        return ECSIZone_WindowTop;
    }

    if (y >= root->top + root->height - WINDOW.dockEdge)
    {
        return ECSIZone_WindowBottom;
    }

    return ECSIZone_None;
}

/// @brief Gives the quarter of the layout that a panel docked along an edge of it takes.
static SDL_FRect ECSIWindow_GetWindowEdgeRect(const ECSIRoot *root, ECSIZone edge)
{
    f32 top = root->top;
    f32 width = root->width;
    f32 height = root->height;

    switch (edge)
    {
    case ECSIZone_WindowLeft:
        return (SDL_FRect){0.0f, top, width / 4.0f, height};
    case ECSIZone_WindowRight:
        return (SDL_FRect){width * 0.75f, top, width / 4.0f, height};
    case ECSIZone_WindowTop:
        return (SDL_FRect){0.0f, top, width, height / 4.0f};
    default:
        return (SDL_FRect){0.0f, top + height * 0.75f, width, height / 4.0f};
    }
}

/// @brief Gives the edge band of a panel that a point is in: the nearest band wins, and ECSIZone_Center is outside every band.
/// Edge bands are a quarter of the panel deep at most, so the centre keeps at least half of it.
static ECSIZone ECSIWindow_PanelBandAt(ECSPanel panel, f32 x, f32 y)
{
    f32 bandX = SDL_min(panel->width / 4.0f, WINDOW.splitDepth);
    f32 bandY = SDL_min(panel->height / 4.0f, WINDOW.splitDepth);
    const f32 distances[] = {
        (x - panel->x) / bandX,
        (panel->x + panel->width - x) / bandX,
        (y - panel->y) / bandY,
        (panel->y + panel->height - y) / bandY,
    };

    // distances are relative to the band, so 1 is its inner edge
    ECSIZone zone = ECSIZone_Center;
    f32 nearest = 1.0f;

    for (usz i = 0; i < SDL_arraysize(distances); i++)
    {
        if (distances[i] < nearest)
        {
            nearest = distances[i];
            zone = (ECSIZone)(ECSIZone_Left + (i32)i);
        }
    }

    return zone;
}

/// @brief Gives the half of a panel that a panel dropped on its side takes, or the whole panel for its centre.
static SDL_FRect ECSIWindow_GetPanelZoneRect(ECSPanel panel, ECSIZone zone)
{
    f32 halfWidth = panel->width / 2.0f;
    f32 halfHeight = panel->height / 2.0f;

    switch (zone)
    {
    case ECSIZone_Left:
        return (SDL_FRect){panel->x, panel->y, halfWidth, panel->height};
    case ECSIZone_Right:
        return (SDL_FRect){panel->x + halfWidth, panel->y, halfWidth, panel->height};
    case ECSIZone_Top:
        return (SDL_FRect){panel->x, panel->y, panel->width, halfHeight};
    case ECSIZone_Bottom:
        return (SDL_FRect){panel->x, panel->y + halfHeight, panel->width, halfHeight};
    default:
        return (SDL_FRect){panel->x, panel->y, panel->width, panel->height};
    }
}

/// @brief Finds where a panel dragged to a point lands, the OS window it lands in, and the rectangle to highlight there. The checks follow DESIGN 6.7.
/// @param x Horizontal position in the event window, in layout units.
/// @param y Vertical position in the event window, in layout units.
static ECSIDrop ECSIWindow_FindDrop(f32 x, f32 y, ECSIOSWindow **retWindow, SDL_FRect *retRect)
{
    *retRect = (SDL_FRect){0};
    ECSIOSWindow *osWindow = ECSIWindow_FindAt(x, y, &x, &y);
    ECSIRoot *root = ECSIWindow_RootOf(osWindow);
    *retWindow = osWindow;

    // outside every OS window, the panel pops out into a new one
    if (osWindow == nullptr || root == nullptr)
    {
        *retWindow = nullptr;
        return (ECSIDrop){.zone = ECSIZone_PopOut};
    }

    // an empty window takes the panel whole; the layout fills the OS window below the title bar
    if (root->tree == nullptr)
    {
        *retRect = (SDL_FRect){0.0f, root->top, root->width, root->height};
        return (ECSIDrop){.zone = ECSIZone_Center, .root = root};
    }

    ECSIZone edge = ECSIWindow_WindowEdgeAt(root, x, y);

    if (edge != ECSIZone_None)
    {
        *retRect = ECSIWindow_GetWindowEdgeRect(root, edge);
        return (ECSIDrop){.zone = edge, .root = root};
    }

    ECSINode *group = ECSILayout_GroupAt(root, x, y);

    if (group == nullptr || arrlenu(group->panels) == 0)
    {
        return (ECSIDrop){0};
    }

    // a locked group accepts no dropped panels
    if (ECSIWindow_IsOnTabRow(group, y))
    {
        return group->locked ? (ECSIDrop){0} : ECSIWindow_FindTabGap(osWindow, group, x, retRect);
    }

    ECSPanel panel = group->panels[group->shown];
    ECSIZone zone = ECSIWindow_PanelBandAt(panel, x, y);

    // a locked group takes no panel into its tabs
    if (zone == ECSIZone_Center && group->locked)
    {
        return (ECSIDrop){0};
    }

    *retRect = ECSIWindow_GetPanelZoneRect(panel, zone);
    return (ECSIDrop){.zone = zone, .root = root, .group = group};
}

/// @brief Checks whether dropping the dragged panel, or its group, at a place would change the layout.
static bool ECSIWindow_DropChanges(const ECSIDrop *drop)
{
    ECSINode *source = ECSILayout_GroupOf(WINDOW.dragPanel);
    ECSIRoot *sourceRoot = ECSILayout_RootOf(WINDOW.dragPanel);

    if (source == nullptr || drop->zone == ECSIZone_None)
    {
        return false;
    }

    // a whole group moves when the group is dragged or holds only the dragged panel; a group that fills its window stays in it
    bool whole = WINDOW.dragGroup || arrlenu(source->panels) == 1;

    if (drop->zone == ECSIZone_PopOut)
    {
        return !whole || sourceRoot->tree != source;
    }

    if (drop->group == nullptr)
    {
        return !whole || drop->root->tree != source;
    }

    if (drop->group != source)
    {
        return true;
    }

    if (whole || drop->zone == ECSIZone_Center)
    {
        return false;
    }

    // a gap next to the panel's own tab leaves it where it is
    if (drop->zone == ECSIZone_Tabs)
    {
        usz index = ECSILayout_IndexOf(source, WINDOW.dragPanel);
        return drop->index != index && drop->index != index + 1;
    }

    return true;
}

/// @brief Remembers a press on a panel's tab or grip, or on its group's tab row; the panel is dragged once the pointer moves far enough. The caller sets what else the press was.
static void ECSIWindow_ArmDrag(ECSPanel panel, f32 x, f32 y)
{
    ECSIWindow_CancelDrag();
    WINDOW.dragPanel = panel;
    WINDOW.dragStartX = x;
    WINDOW.dragStartY = y;
}

#pragma endregion Dragging

#pragma region Interface

typedef struct ECSIGripHit
{
    f32 x;
    f32 y;
    ECSINode *group;
} ECSIGripHit;

static void ECSIWindow_HitGrip(ECSINode *group, void *userData)
{
    ECSIGripHit *hit = userData;

    if (arrlenu(group->panels) != 1 || !ECSILayout_Contains((SDL_FRect){group->x, group->y, group->width, WINDOW.gripZone}, hit->x, hit->y))
    {
        return;
    }

    // no grip over the panel's own controls, so a press there works the control (ECSPanel_SetControls)
    ECSPanel panel = group->panels[0];

    for (usz i = 0; i < arrlenu(panel->controls); i++)
    {
        ECSRect control = panel->controls[i];

        if (ECSILayout_Contains((SDL_FRect){panel->x + control.x, panel->y + control.y, control.width, control.height}, hit->x, hit->y))
        {
            return;
        }
    }

    hit->group = group;
}

/// @brief Checks whether a point is on an element that Clay laid out in an OS window's last frame.
static bool ECSIWindow_OnElement(const ECSIOSWindow *osWindow, Clay_ElementId id, f32 x, f32 y)
{
    Clay_SetCurrentContext(osWindow->clay);
    Clay_ElementData element = Clay_GetElementData(id);
    return element.found && ECSILayout_Contains((SDL_FRect){element.boundingBox.x, element.boundingBox.y, element.boundingBox.width, element.boundingBox.height}, x, y);
}

/// @brief Declares an icon for Clay, the size of the core's font, inside the open element.
/// @param behind The colour the icon is drawn on, which hides the parts of it that are behind others.
static void ECSIWindow_DeclareIcon(ECSIIcon icon, Clay_Color color, Clay_Color behind)
{
    f32 size = SDL_roundf(WINDOW.fontSize * OPENECS_ICON_SCALE);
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

/// @brief Gets the width of the marks that show a group is locked or maximized, with the gap before each.
static f32 ECSIWindow_GetMarksWidth(const ECSINode *group, const ECSIRoot *root)
{
    usz marks = (group->locked ? 1u : 0u) + (root != nullptr && root->maximized == group ? 1u : 0u);
    return (f32)marks * (SDL_roundf(WINDOW.fontSize * OPENECS_ICON_SCALE) + ECSIWindow_Px(OPENECS_MENU_ITEM_PADDING));
}

/// @brief The padding of a badge at each side, and the gap between it and the title, in layout units.
#define OPENECS_BADGE_PADDING 5.0f
#define OPENECS_BADGE_GAP 6.0f

/// @brief Gets the width that a panel's badge takes after its title, with the gap before it; 0 without a badge.
static f32 ECSIWindow_GetBadgeWidth(ECSPanel panel)
{
    if (panel->badge == nullptr)
    {
        return 0.0f;
    }

    int textWidth = 0;
    TTF_GetStringSize(WINDOW.font, panel->badge, 0, &textWidth, nullptr);
    return (f32)textWidth + 2.0f * ECSIWindow_Px(OPENECS_BADGE_PADDING) + ECSIWindow_Px(OPENECS_BADGE_GAP) + 2.0f;
}

/// @brief Declares a panel's badge after its title, inside the open element: its text in its colour, framed in it, with rounded corners.
static void ECSIWindow_DeclareBadge(ECSPanel panel)
{
    if (panel->badge == nullptr)
    {
        return;
    }

    ECSColor argb = panel->badgeColor;
    Clay_Color color = argb == 0 ? WINDOW.colors[ECSIColor_Text] : (Clay_Color){(f32)((argb >> 16) & 0xFF), (f32)((argb >> 8) & 0xFF), (f32)(argb & 0xFF), (f32)(argb >> 24)};

    CLAY_AUTO_ID({.layout = {.padding = {ECSIWindow_Spacing(OPENECS_BADGE_GAP), 0, 0, 0}}})
    {
        CLAY_AUTO_ID({
            .layout = {.padding = {ECSIWindow_Spacing(OPENECS_BADGE_PADDING), ECSIWindow_Spacing(OPENECS_BADGE_PADDING), 0, 0}},
            .cornerRadius = CLAY_CORNER_RADIUS(ECSIWindow_Spacing(3)),
            .border = {.color = color, .width = {1, 1, 1, 1, 0}},
        })
        {
            CLAY_TEXT(ECSIWindow_ClayText(panel->badge), CLAY_TEXT_CONFIG({.textColor = color, .fontSize = (u16)WINDOW.fontSize, .wrapMode = CLAY_TEXT_WRAP_NONE}));
        }
    }
}

/// @brief Gets the width of the end of a group's tab row: its marks, then the button that opens the shown panel's menu.
static f32 ECSIWindow_GetTabEndWidth(const ECSINode *group, const ECSIRoot *root)
{
    f32 marks = ECSIWindow_GetMarksWidth(group, root);
    return marks > 0.0f ? ECSIWindow_Px(OPENECS_MENU_ITEM_PADDING) * 2.0f + marks : 0.0f;
}

/// @brief Declares the marks that show a group is locked or maximized, inside the open element.
static void ECSIWindow_DeclareMarks(const ECSINode *group, const ECSIRoot *root)
{
    if (group->locked)
    {
        ECSIWindow_DeclareIcon(ECSIIcon_Locked, WINDOW.colors[ECSIColor_TextDim], WINDOW.colors[ECSIColor_TabRow]);
    }

    if (root != nullptr && root->maximized == group)
    {
        ECSIWindow_DeclareIcon(ECSIIcon_Maximized, WINDOW.colors[ECSIColor_TextDim], WINDOW.colors[ECSIColor_TabRow]);
    }
}

/// @brief Frees the labels of the title bar's menus and buttons, and empties their list.
static void ECSIWindow_FreeTitleItems(void)
{
    for (usz i = 0; i < arrlenu(WINDOW.titleItems); i++)
    {
        SDL_free((char *)WINDOW.titleItems[i].label);
        SDL_free((char *)WINDOW.titleItems[i].keys);
    }

    arrsetlen(WINDOW.titleItems, 0);
}

/// @brief Gets the width of a text in the core's font, in layout units. Measuring takes long, so each text's width is kept.
static f32 ECSIWindow_TextWidth(const char *text)
{
    if (WINDOW.textWidths == nullptr)
    {
        sh_new_strdup(WINDOW.textWidths);
    }

    ptrdiff_t kept = shgeti(WINDOW.textWidths, text);

    if (kept >= 0)
    {
        return WINDOW.textWidths[kept].value;
    }

    int width = 0;
    int height = 0;
    TTF_GetStringSize(WINDOW.font, text, 0, &width, &height);
    shput(WINDOW.textWidths, text, (f32)width);
    return (f32)width;
}

/// @brief Places a part of the title bar after the parts placed before it, if it ends before a limit; the tool's name is always placed.
/// @param x The end of the parts placed before it; moves to its end.
/// @return true if it was placed.
/// @brief The width of a part of the title bar, in pixels: its label with padding on both sides, and a field's keys after a gap, or the width
/// that its entry gives in layout units, when that is wider.
static f32 ECSIWindow_TitleItemWidth(const char *label, const char *keys, f32 width)
{
    f32 padding = ECSIWindow_Px(OPENECS_TITLE_ITEM_PADDING);
    f32 natural = ECSIWindow_TextWidth(label) + 2.0f * padding + (keys != nullptr ? 2.0f * padding + ECSIWindow_TextWidth(keys) : 0.0f);
    return SDL_max(natural, ECSIWindow_Px(width));
}

static bool ECSIWindow_PlaceTitleItem(ECSIOSWindow *osWindow, ECSIDrawnTitleItem item, f32 *x, f32 limit)
{
    // parts of another kind stand apart
    f32 padding = ECSIWindow_Px(OPENECS_TITLE_ITEM_PADDING);
    f32 gap = arrlenu(osWindow->titleItems) > 0 && arrlast(osWindow->titleItems).kind != item.kind ? padding : 0.0f;
    f32 width = ECSIWindow_TitleItemWidth(item.label, item.keys, item.width);

    if (item.kind != ECSITitleKind_Name && *x + gap + width > limit)
    {
        return false;
    }

    f32 inset = ECSIWindow_Px(OPENECS_TITLE_ITEM_INSET);
    item.rect = (SDL_FRect){*x + gap, inset, width, WINDOW.titleBarHeight - 2.0f * inset};
    arrput(osWindow->titleItems, item);
    *x += gap + width;
    return true;
}

/// @brief Places the parts of an OS window's title bar: the tool's name, the menus and the buttons from the left, the buttons with side = "right"
/// at the right, then the workspaces' menu, before the window buttons. Those at the left that do not fit are left out, from the last; those at
/// the right go when the parts at the left leave them no room, from the first; the workspaces' menu goes when the name leaves it no room.
static void ECSIWindow_PlaceTitleItems(ECSIOSWindow *osWindow)
{
    arrsetlen(osWindow->titleItems, 0);
    f32 inset = ECSIWindow_Px(OPENECS_TITLE_ITEM_INSET);
    f32 x = inset;
    f32 room = ECSIWindow_Px(OPENECS_TITLE_DRAG_ROOM);
    osWindow->titleRight = osWindow->width - 3.0f * ECSIWindow_GetTitleButtonWidth();
    ECSIWindow_PlaceTitleItem(osWindow, (ECSIDrawnTitleItem){.kind = ECSITitleKind_Name, .label = WINDOW.title, .enabled = true}, &x, osWindow->titleRight);
    i64 workspace = -1;

    for (usz i = 0; i < arrlenu(WINDOW.titleItems); i++)
    {
        f32 width = ECSIWindow_TextWidth(WINDOW.titleItems[i].label) + 2.0f * ECSIWindow_Px(OPENECS_TITLE_ITEM_PADDING);

        if (WINDOW.titleItems[i].kind == ECSITitleKind_Workspace && osWindow->titleRight - width - inset >= x + room)
        {
            workspace = (i64)i;
            osWindow->titleRight -= width + inset;
        }
    }

    bool fits = true;

    for (usz i = 0; fits && i < arrlenu(WINDOW.titleItems); i++)
    {
        const ECSITitleItem *item = &WINDOW.titleItems[i];

        if (item->kind != ECSITitleKind_Workspace && !item->right)
        {
            fits = ECSIWindow_PlaceTitleItem(osWindow, (ECSIDrawnTitleItem){.kind = item->kind, .index = i, .label = item->label, .on = item->on, .enabled = item->enabled, .field = item->field, .keys = item->keys, .width = item->width}, &x,
                                             osWindow->titleRight - room);
        }
    }

    // the buttons at the right, from the last leftwards, while the parts at the left keep the room to drag the window; they are put in that
    // order, then turned round, so they are drawn from the left
    f32 right = osWindow->titleRight;
    usz first = arrlenu(osWindow->titleItems);

    for (usz i = arrlenu(WINDOW.titleItems); i > 0; i--)
    {
        const ECSITitleItem *item = &WINDOW.titleItems[i - 1];

        if (item->kind != ECSITitleKind_Button || !item->right)
        {
            continue;
        }

        f32 width = ECSIWindow_TitleItemWidth(item->label, item->keys, item->width);

        if (right - width - inset < x + room)
        {
            break;
        }

        right -= width + inset;
        SDL_FRect rect = {right, inset, width, WINDOW.titleBarHeight - 2.0f * inset};
        arrput(osWindow->titleItems, ((ECSIDrawnTitleItem){.kind = item->kind, .index = i - 1, .label = item->label, .on = item->on, .enabled = item->enabled, .rect = rect, .right = true, .field = item->field, .keys = item->keys, .width = item->width}));
    }

    for (usz i = first, j = arrlenu(osWindow->titleItems); i + 1 < j; i++, j--)
    {
        ECSIDrawnTitleItem swapped = osWindow->titleItems[i];
        osWindow->titleItems[i] = osWindow->titleItems[j - 1];
        osWindow->titleItems[j - 1] = swapped;
    }

    if (workspace >= 0)
    {
        const ECSITitleItem *item = &WINDOW.titleItems[workspace];
        f32 width = ECSIWindow_TextWidth(item->label) + 2.0f * ECSIWindow_Px(OPENECS_TITLE_ITEM_PADDING);
        SDL_FRect rect = {osWindow->titleRight, inset, width, WINDOW.titleBarHeight - 2.0f * inset};
        arrput(osWindow->titleItems, ((ECSIDrawnTitleItem){.kind = item->kind, .index = (usz)workspace, .label = item->label, .on = item->on, .enabled = item->enabled, .rect = rect}));
    }

    // the window buttons take the bar's right end, where a press finds them; from the left: minimize, maximize or restore, and close
    bool maximized = (SDL_GetWindowFlags(osWindow->window) & SDL_WINDOW_MAXIMIZED) != 0;
    const char *const labels[] = {"minimize", maximized ? "restore" : "maximize", "close"};
    f32 buttonWidth = ECSIWindow_GetTitleButtonWidth();

    for (usz i = 0; i < SDL_arraysize(labels); i++)
    {
        SDL_FRect rect = {osWindow->width - (f32)(SDL_arraysize(labels) - i) * buttonWidth, 0.0f, buttonWidth, WINDOW.titleBarHeight};
        arrput(osWindow->titleItems, ((ECSIDrawnTitleItem){.kind = ECSITitleKind_Window, .index = i + 1, .label = labels[i], .enabled = true, .rect = rect}));
    }
}

/// @brief Finds how far the hint slides now: a hint that does not fit in its room rests, slides to its end, rests and slides back, while its OS
/// window has the system's focus; otherwise it shows its start.
/// @param overflow How much longer than its room the hint is.
static f32 ECSIWindow_HintOffset(ECSIOSWindow *osWindow, f32 overflow)
{
    if (overflow <= 0.0f || WINDOW.hintHeld || (SDL_GetWindowFlags(osWindow->window) & SDL_WINDOW_INPUT_FOCUS) == 0)
    {
        return 0.0f;
    }

    osWindow->hintSlides = true;

    u64 now = SDL_GetTicksNS();
    WINDOW.hintSince = WINDOW.hintSince == 0 ? now : WINDOW.hintSince;
    f64 slide = (f64)overflow / (f64)ECSIWindow_Px(OPENECS_HINT_SPEED) * 1e9;
    f64 rest = (f64)OPENECS_HINT_REST;
    f64 time = SDL_fmod((f64)(now - WINDOW.hintSince), 2.0 * (rest + slide));
    f64 part = time < rest ? 0.0 : time < rest + slide     ? (time - rest) / slide
                               : time < 2.0 * rest + slide ? 1.0
                                                           : 1.0 - (time - 2.0 * rest - slide) / slide;
    return (f32)part * overflow;
}

/// @brief Declares the preset's hint between two places of the title bar; one that does not fit slides (ECSIWindow_HintOffset).
static void ECSIWindow_DeclareHint(ECSIOSWindow *osWindow, f32 start, f32 end)
{
    f32 before = ECSIWindow_Px(16.0f);
    f32 after = ECSIWindow_Px(8.0f);
    f32 overflow = WINDOW.hint != nullptr ? ECSIWindow_TextWidth(WINDOW.hint) - (end - start - before - after) : 0.0f;
    f32 offset = ECSIWindow_HintOffset(osWindow, overflow);

    CLAY_AUTO_ID({
        .layout = {.sizing = {CLAY_SIZING_FIXED(end - start), CLAY_SIZING_FIT(0)}, .padding = {(u16)before, (u16)after, 0, 0}},
        .clip = {.horizontal = true, .childOffset = {-offset, 0.0f}},
    })
    {
        if (WINDOW.hint != nullptr)
        {
            CLAY_TEXT(ECSIWindow_ClayText(WINDOW.hint), CLAY_TEXT_CONFIG({.textColor = WINDOW.colors[ECSIColor_TextDim], .fontSize = (u16)WINDOW.fontSize, .wrapMode = CLAY_TEXT_WRAP_NONE}));
        }
    }
}

/// @brief Declares a button of the title bar drawn as a field: a field's colour and frame, its label dimmed at its start, as a field's
/// placeholder is, and its keys at its end; the frame has the accent under the pointer.
static void ECSIWindow_DeclareTitleField(const ECSIDrawnTitleItem *item, bool under)
{
    u16 padding = (u16)ECSIWindow_Px(OPENECS_TITLE_ITEM_PADDING);
    Clay_Color dim = item->enabled ? WINDOW.colors[ECSIColor_TextDim] : WINDOW.colors[ECSIColor_Placeholder];

    CLAY_AUTO_ID({
        .layout = {.sizing = {CLAY_SIZING_FIXED(item->rect.w), CLAY_SIZING_FIXED(item->rect.h)}, .padding = {padding, padding, 0, 0}, .childAlignment = {.y = CLAY_ALIGN_Y_CENTER}},
        .backgroundColor = item->on ? WINDOW.colors[ECSIColor_Selected] : WINDOW.colors[ECSIColor_Field],
        .border = {.color = under ? WINDOW.colors[ECSIColor_Accent] : WINDOW.colors[ECSIColor_Frame], .width = {1, 1, 1, 1, 0}},
        .cornerRadius = CLAY_CORNER_RADIUS(ECSIWindow_Px(3.0f)),
        .clip = {.horizontal = true},
    })
    {
        CLAY_TEXT(ECSIWindow_ClayText(item->label), CLAY_TEXT_CONFIG({.textColor = dim, .fontSize = (u16)WINDOW.fontSize, .wrapMode = CLAY_TEXT_WRAP_NONE}));

        CLAY_AUTO_ID({.layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(0)}}})
        {
        }

        if (item->keys != nullptr)
        {
            CLAY_TEXT(ECSIWindow_ClayText(item->keys), CLAY_TEXT_CONFIG({.textColor = dim, .fontSize = (u16)WINDOW.fontSize, .wrapMode = CLAY_TEXT_WRAP_NONE}));
        }
    }
}

/// @brief Declares a window button of the title bar: minimize, maximize or restore, and close.
static void ECSIWindow_DeclareWindowButton(const ECSIDrawnTitleItem *item, bool under)
{
    Clay_Color dim = WINDOW.colors[ECSIColor_TextDim];
    Clay_Color back = under ? WINDOW.colors[ECSIColor_Hover] : (Clay_Color){0};

    CLAY_AUTO_ID({.layout = {.sizing = {CLAY_SIZING_FIXED(item->rect.w), CLAY_SIZING_FIXED(item->rect.h)}, .childAlignment = {.x = CLAY_ALIGN_X_CENTER, .y = CLAY_ALIGN_Y_CENTER}}, .backgroundColor = back})
    {
        if (item->index == 3)
        {
            CLAY_TEXT(CLAY_STRING("\u00D7"), CLAY_TEXT_CONFIG({.textColor = dim, .fontSize = (u16)(WINDOW.fontSize * 1.4f), .wrapMode = CLAY_TEXT_WRAP_NONE}));
        }
        else
        {
            ECSIIcon icon = item->index == 1 ? ECSIIcon_Minimize : SDL_strcmp(item->label, "restore") == 0 ? ECSIIcon_Restore
                                                                                                           : ECSIIcon_Maximized;
            ECSIWindow_DeclareIcon(icon, dim, under ? back : WINDOW.colors[ECSIColor_Background]);
        }
    }
}

/// @brief Declares the title bar of an OS window for Clay: the tool's name, the menus and the buttons, the preset's hint, the workspaces' menu,
/// and buttons that minimize, maximize or restore, and close the window (DESIGN 6.11). Each part is drawn where ECSIWindow_PlaceTitleItems put it.
static void ECSIWindow_DeclareTitleBar(ECSIOSWindow *osWindow)
{
    bool hovered = WINDOW.hover.window == osWindow;
    ECSIWindow_PlaceTitleItems(osWindow);
    osWindow->hintSlides = false;

    CLAY(CLAY_ID("TitleBar"), {
                                  .layout = {
                                      .sizing = {CLAY_SIZING_FIXED(osWindow->width), CLAY_SIZING_FIXED(WINDOW.titleBarHeight)},
                                      .childAlignment = {.y = CLAY_ALIGN_Y_CENTER},
                                  },
                                  .backgroundColor = WINDOW.colors[ECSIColor_Background],
                                  .floating = {.attachTo = CLAY_ATTACH_TO_ROOT, .offset = {0.0f, 0.0f}},
                              })
    {
        f32 x = 0.0f;
        bool hinted = false;

        for (usz i = 0; i < arrlenu(osWindow->titleItems); i++)
        {
            const ECSIDrawnTitleItem *item = &osWindow->titleItems[i];

            // the preset's hint fills the room between the parts at the left and those at the right
            if (!hinted && (item->right || item->kind == ECSITitleKind_Workspace || item->kind == ECSITitleKind_Window))
            {
                ECSIWindow_DeclareHint(osWindow, x, item->rect.x);
                x = item->rect.x;
                hinted = true;
            }

            // the room before a part
            CLAY_AUTO_ID({.layout = {.sizing = {CLAY_SIZING_FIXED(SDL_max(0.0f, item->rect.x - x)), CLAY_SIZING_FIXED(0)}}})
            {
            }

            x = item->rect.x + item->rect.w;

            if (item->kind == ECSITitleKind_Window)
            {
                ECSIWindow_DeclareWindowButton(item, hovered && WINDOW.hover.button == (i32)item->index);
                continue;
            }

            bool under = hovered && WINDOW.hover.item == (i64)i && item->enabled && item->kind != ECSITitleKind_Name;

            if (item->field)
            {
                ECSIWindow_DeclareTitleField(item, under);
                continue;
            }

            Clay_Color back = item->on ? WINDOW.colors[ECSIColor_Selected] : under ? WINDOW.colors[ECSIColor_Hover]
                                                                                   : (Clay_Color){0};
            Clay_Color text = item->enabled ? WINDOW.colors[ECSIColor_Text] : WINDOW.colors[ECSIColor_TextDim];

            CLAY_AUTO_ID({
                .layout = {.sizing = {CLAY_SIZING_FIXED(item->rect.w), CLAY_SIZING_FIXED(item->rect.h)}, .childAlignment = {.x = CLAY_ALIGN_X_CENTER, .y = CLAY_ALIGN_Y_CENTER}},
                .backgroundColor = back,
                .cornerRadius = CLAY_CORNER_RADIUS(ECSIWindow_Px(3.0f)),
            })
            {
                CLAY_TEXT(ECSIWindow_ClayText(item->label), CLAY_TEXT_CONFIG({.textColor = text, .fontSize = (u16)WINDOW.fontSize, .wrapMode = CLAY_TEXT_WRAP_NONE}));
            }
        }
    }
}

/// @brief Declares a button of the core's interface, for a message dialog and for the card in a panel's place: its label, and the keys that do the same, dimmed.
/// @param keys The keys, or nullptr.
/// @param enabled false for a button that cannot be used now, whose label is dimmed too.
static void ECSIWindow_DeclareButton(Clay_ElementId id, const char *label, const char *keys, bool enabled, bool hovered, ECSIColor border)
{
    u16 padding = ECSIWindow_Spacing(OPENECS_BUTTON_PADDING);

    CLAY(id, {
                 .layout = {.padding = {padding, padding, ECSIWindow_Spacing(6), ECSIWindow_Spacing(6)}, .childGap = padding},
                 .backgroundColor = WINDOW.colors[enabled && hovered ? ECSIColor_ButtonHover : ECSIColor_Button],
                 .cornerRadius = CLAY_CORNER_RADIUS(ECSIWindow_Spacing(2)),
                 .border = {.color = WINDOW.colors[border], .width = {1, 1, 1, 1, 0}},
             })
    {
        CLAY_TEXT(ECSIWindow_ClayText(label), CLAY_TEXT_CONFIG({.textColor = WINDOW.colors[enabled ? ECSIColor_Text : ECSIColor_TextDim], .fontSize = (u16)WINDOW.fontSize, .wrapMode = CLAY_TEXT_WRAP_NONE}));

        if (keys != nullptr)
        {
            CLAY_TEXT(ECSIWindow_ClayText(keys), CLAY_TEXT_CONFIG({.textColor = WINDOW.colors[ECSIColor_TextDim], .fontSize = (u16)WINDOW.fontSize, .wrapMode = CLAY_TEXT_WRAP_NONE}));
        }
    }
}

/// @brief Gives the element of a card's button, the same one in each frame, whatever other cards show.
static Clay_ElementId ECSIWindow_CardButtonID(u32 panelID, usz index)
{
    return CLAY_IDI("CardButton", panelID * OPENECS_CARD_BUTTONS + (u32)index);
}

/// @brief Declares the buttons of the card in a panel's place, beside each other, or below each other when they do not fit.
/// @param room The card's width inside its padding.
static void ECSIWindow_DeclareCardButtons(ECSIOSWindow *osWindow, ECSPanel panel, f32 room)
{
    ECSICardButton buttons[OPENECS_CARD_BUTTONS] = {0};
    usz count = WINDOW.ListCard != nullptr ? WINDOW.ListCard(panel, buttons) : 0;
    f32 width = 0.0f;

    for (usz i = 0; i < count; i++)
    {
        width += (i > 0 ? ECSIWindow_Px(OPENECS_BUTTON_GAP) : 0.0f) + 2.0f * ECSIWindow_Px(OPENECS_BUTTON_PADDING) + ECSIWindow_TextWidth(buttons[i].label);
        width += buttons[i].keys != nullptr ? ECSIWindow_Px(OPENECS_BUTTON_PADDING) + ECSIWindow_TextWidth(buttons[i].keys) : 0.0f;
    }

    CLAY_AUTO_ID({
        .layout = {
            .sizing = {CLAY_SIZING_FIXED(room), CLAY_SIZING_FIT(0)},
            // Clay's SDL renderer draws a border a pixel outside its rectangle, which the clip would cut off
            .padding = CLAY_PADDING_ALL(1),
            .childGap = ECSIWindow_Spacing(OPENECS_BUTTON_GAP),
            .layoutDirection = width + 2.0f <= room ? CLAY_LEFT_TO_RIGHT : CLAY_TOP_TO_BOTTOM,
        },
        .clip = {.horizontal = true},
    })
    {
        for (usz i = 0; i < count; i++)
        {
            ECSIDrawnCardButton drawn = {.panelID = panel->id, .index = i, .button = buttons[i]};
            arrput(osWindow->cards, drawn);

            if (buttons[i].keys != nullptr)
            {
                arrput(osWindow->frameTexts, buttons[i].keys);
            }

            bool hovered = WINDOW.hover.window == osWindow && WINDOW.hover.cardPanel == panel->id && WINDOW.hover.cardButton == i;
            ECSIWindow_DeclareButton(ECSIWindow_CardButtonID(panel->id, i), buttons[i].label, buttons[i].keys, buttons[i].enabled, hovered, ECSIColor_Frame);
        }
    }
}

/// @brief Declares the card in the place of a panel that failed, whose plugin is disabled or whose type is missing (DESIGN 14.2): what happened, the panel's type,
/// why, and buttons for what can be done. A long error is cut off above the buttons.
static void ECSIWindow_DeclareCard(ECSIOSWindow *osWindow, ECSPanel panel)
{
    f32 room = SDL_max(panel->width - 2.0f * (f32)ECSIWindow_Spacing(16), 0.0f);
    bool disabled = panel->fault == nullptr && ECSIPlugins_IsDisabled(panel->typeName);
    // a fault, or the misuse that disabled the plugin; a plugin that the user disabled has neither, so its card looks like a panel, not like a failure
    const char *why = panel->fault != nullptr ? panel->fault : ECSIPlugins_GetMisuse(panel->typeName);

    CLAY_AUTO_ID({
        .layout = {
            .sizing = {CLAY_SIZING_FIXED(panel->width), CLAY_SIZING_FIXED(panel->height)},
            .padding = CLAY_PADDING_ALL(ECSIWindow_Spacing(16)),
            .childGap = ECSIWindow_Spacing(12),
            .layoutDirection = CLAY_TOP_TO_BOTTOM,
        },
        .backgroundColor = WINDOW.colors[disabled && why == nullptr ? ECSIColor_Panel : ECSIColor_Placeholder],
        .floating = {.attachTo = CLAY_ATTACH_TO_ROOT, .offset = {panel->x, panel->y}},
    })
    {
        CLAY_AUTO_ID({
            .layout = {
                .sizing = {CLAY_SIZING_FIXED(room), CLAY_SIZING_FIT(0)},
                .childGap = ECSIWindow_Spacing(6),
                .layoutDirection = CLAY_TOP_TO_BOTTOM,
            },
            // only down: Clay scrolls a clipped axis and so never narrows a text along it, which then would not wrap
            .clip = {.vertical = true},
        })
        {
            Clay_String heading = panel->fault != nullptr ? CLAY_STRING("Panel failed") : disabled ? CLAY_STRING("Plugin disabled")
                                                                                                   : CLAY_STRING("Missing panel type");
            CLAY_TEXT(heading, CLAY_TEXT_CONFIG({.textColor = WINDOW.colors[ECSIColor_TextDim], .fontSize = (u16)WINDOW.fontSize}));
            CLAY_TEXT(ECSIWindow_ClayText(panel->typeName), CLAY_TEXT_CONFIG({.textColor = WINDOW.colors[ECSIColor_Text], .fontSize = (u16)WINDOW.fontSize}));

            // a traceback's paths are words wider than the panel, which Clay alone would not break
            if (why != nullptr)
            {
                CLAY_TEXT(ECSIWindow_ClayText(ECSIWindow_BreakWords(osWindow, why, room)), CLAY_TEXT_CONFIG({.textColor = WINDOW.colors[ECSIColor_TextDim], .fontSize = (u16)WINDOW.fontSize}));
            }
        }

        ECSIWindow_DeclareCardButtons(osWindow, panel, room);
    }
}

/// @brief Declares a group's tab row, or its card when the shown panel is a placeholder, for Clay. userData is the OS window.
static void ECSIWindow_DeclareGroup(ECSINode *group, void *userData)
{
    ECSIOSWindow *osWindow = userData;

    if (arrlenu(group->panels) == 0)
    {
        return;
    }

    if (arrlenu(group->panels) >= 2)
    {

        // the focused panel's tab has a line of the accent along its top
        bool focused = group->panels[group->shown] == ECSILayout_GetFocus();
        u16 focusLine = (u16)SDL_max(1.0f, ECSIWindow_Px(2.0f));

        CLAY_AUTO_ID({
            .layout = {
                .sizing = {CLAY_SIZING_FIXED(group->width), CLAY_SIZING_FIXED(ECSILayout_GetTabRowHeight())},
                .childGap = 1,
                .layoutDirection = CLAY_LEFT_TO_RIGHT,
            },
            .backgroundColor = WINDOW.colors[ECSIColor_TabRow],
            .clip = {.horizontal = true, .childOffset = {-group->tabScroll, 0.0f}},
            .floating = {.attachTo = CLAY_ATTACH_TO_ROOT, .offset = {group->x, group->y}},
        })
        {
            for (usz i = 0; i < arrlenu(group->panels); i++)
            {
                CLAY(CLAY_IDI("Tab", (u32)arrlenu(osWindow->tabs)), {
                                                                        .layout = {
                                                                            .sizing = {CLAY_SIZING_FIT(0), CLAY_SIZING_GROW(0)},
                                                                            .padding = {ECSIWindow_Spacing(12), ECSIWindow_Spacing(12), 0, 0},
                                                                            .childAlignment = {.y = CLAY_ALIGN_Y_CENTER},
                                                                        },
                                                                        .backgroundColor = i == group->shown ? WINDOW.colors[ECSIColor_TabShown] : WINDOW.colors[ECSIColor_Tab],
                                                                        .border = {.color = WINDOW.colors[ECSIColor_Accent], .width = {0, 0, focused && i == group->shown ? focusLine : 0, 0, 0}},
                                                                    })
                {
                    CLAY_TEXT(ECSIWindow_ClayText(group->panels[i]->title),
                              CLAY_TEXT_CONFIG({
                                  .textColor = i == group->shown ? WINDOW.colors[ECSIColor_Text] : WINDOW.colors[ECSIColor_TextDim],
                                  .fontSize = (u16)WINDOW.fontSize,
                                  .wrapMode = CLAY_TEXT_WRAP_NONE,
                              }));

                    ECSIWindow_DeclareBadge(group->panels[i]);

                    // the mark of unsaved work; on the shown tab, whose fill is selected, the marks are text, which keeps its contrast there (DESIGN 12.4)
                    if (group->panels[i]->unsaved)
                    {
                        CLAY_TEXT(CLAY_STRING(" *"), CLAY_TEXT_CONFIG({.textColor = i == group->shown ? WINDOW.colors[ECSIColor_Text] : WINDOW.colors[ECSIColor_Accent], .fontSize = (u16)WINDOW.fontSize, .wrapMode = CLAY_TEXT_WRAP_NONE}));
                    }

                    // panels of a locked group cannot be closed by the user
                    if (!group->locked)
                    {
                        CLAY(CLAY_IDI("TabClose", (u32)arrlenu(osWindow->tabs)), {.layout = {.padding = {ECSIWindow_Spacing(8), 0, 0, 0}}})
                        {
                            CLAY_TEXT(CLAY_STRING("\u00D7"), CLAY_TEXT_CONFIG({.textColor = i == group->shown ? WINDOW.colors[ECSIColor_Text] : WINDOW.colors[ECSIColor_TextDim], .fontSize = (u16)WINDOW.fontSize, .wrapMode = CLAY_TEXT_WRAP_NONE}));
                        }
                    }
                }

                arrput(osWindow->tabs, ((ECSIDrawnTab){group, i}));
            }
        }

        // the end of the tab row: the marks of a locked or maximized group; a right click on the row opens the shown panel's menu
        ECSIRoot *root = ECSIWindow_RootOf(osWindow);
        f32 endWidth = ECSIWindow_GetTabEndWidth(group, root);

        if (endWidth > 0.0f)
        {
            CLAY_AUTO_ID({
                .layout = {
                    .sizing = {CLAY_SIZING_FIXED(endWidth), CLAY_SIZING_FIXED(ECSILayout_GetTabRowHeight())},
                    .padding = {ECSIWindow_Spacing(OPENECS_MENU_ITEM_PADDING), 0, 0, 0},
                    .childGap = ECSIWindow_Spacing(OPENECS_MENU_ITEM_PADDING),
                    .childAlignment = {.y = CLAY_ALIGN_Y_CENTER},
                },
                .backgroundColor = WINDOW.colors[ECSIColor_TabRow],
                .floating = {.attachTo = CLAY_ATTACH_TO_ROOT, .offset = {group->x + group->width - endWidth, group->y}, .zIndex = 1},
            })
            {
                ECSIWindow_DeclareMarks(group, root);
            }
        }
    }

    // a frame around the group, its tab row too, so groups stand apart from each other and from the colour between them;
    // Clay's SDL renderer draws a border a pixel outside its rectangle, so the rectangle is a pixel inside the group
    // the group's corners are rounded: the core's renderer fills the room outside each arc in the colour between the groups
    f32 radius = ECSIWindow_Px(OPENECS_GROUP_RADIUS);

    for (usz i = 0; i < SDL_arraysize(OPENECS_CORNERS); i++)
    {
        f32 x = group->x + (i == 1 || i == 2 ? group->width - radius : 0.0f);
        f32 y = group->y + (i >= 2 ? group->height - radius : 0.0f);

        CLAY_AUTO_ID({
            .layout = {.sizing = {CLAY_SIZING_FIXED(radius), CLAY_SIZING_FIXED(radius)}},
            .custom = {.customData = (void *)&OPENECS_CORNERS[i]},
            .floating = {.attachTo = CLAY_ATTACH_TO_ROOT, .offset = {x, y}, .zIndex = 1, .pointerCaptureMode = CLAY_POINTER_CAPTURE_MODE_PASSTHROUGH},
        })
        {
        }
    }

    CLAY_AUTO_ID({
        .layout = {.sizing = {CLAY_SIZING_FIXED(SDL_max(group->width - 2.0f, 0.0f)), CLAY_SIZING_FIXED(SDL_max(group->height - 2.0f, 0.0f))}},
        .border = {.color = WINDOW.colors[ECSIColor_Frame], .width = {1, 1, 1, 1, 0}},
        .cornerRadius = CLAY_CORNER_RADIUS(radius - 1.0f),
        .floating = {.attachTo = CLAY_ATTACH_TO_ROOT, .offset = {group->x + 1.0f, group->y + 1.0f}, .zIndex = 1, .pointerCaptureMode = CLAY_POINTER_CAPTURE_MODE_PASSTHROUGH},
    })
    {
    }

    ECSPanel panel = group->panels[group->shown];

    if (ECSIPanel_IsPlaceholder(panel))
    {
        ECSIWindow_DeclareCard(osWindow, panel);
    }
}

/// @brief Measures each tab row of an OS window from the tabs Clay just laid out, keeps its scroll inside it, and scrolls a newly shown tab into view.
static void ECSIWindow_FitTabs(ECSIOSWindow *osWindow)
{
    Clay_SetCurrentContext(osWindow->clay);

    for (usz i = 0; i < arrlenu(osWindow->tabs);)
    {
        // the tabs of one group are next to each other in the list
        ECSINode *group = osWindow->tabs[i].group;
        f32 left = 0.0f;
        f32 right = 0.0f;
        Clay_BoundingBox shown = {0};

        for (; i < arrlenu(osWindow->tabs) && osWindow->tabs[i].group == group; i++)
        {
            Clay_ElementData tab = Clay_GetElementData(CLAY_IDI("Tab", (u32)i));
            left = osWindow->tabs[i].index == 0 ? tab.boundingBox.x : left;
            right = tab.boundingBox.x + tab.boundingBox.width;
            shown = osWindow->tabs[i].index == group->shown ? tab.boundingBox : shown;
        }

        // the end of the row covers the tabs, so they scroll within the rest of it
        group->tabsWidth = right - left;
        f32 room = group->width - ECSIWindow_GetTabEndWidth(group, ECSIWindow_RootOf(osWindow));
        f32 scroll = group->tabScroll;

        if (group->scrolledTo != group->panels[group->shown])
        {
            group->scrolledTo = group->panels[group->shown];
            scroll += shown.x < group->x ? shown.x - group->x : 0.0f;
            scroll += shown.x + shown.width > group->x + room ? shown.x + shown.width - group->x - room : 0.0f;
        }

        scroll = SDL_clamp(scroll, 0.0f, SDL_max(0.0f, group->tabsWidth - room));

        if (scroll != group->tabScroll)
        {
            group->tabScroll = scroll;
            ECSILayout_RequestFrame();
        }
    }
}

/// @brief Declares the message dialog: a shade over the whole OS window, and in its middle a box with the title, the message and a row of buttons.
static void ECSIWindow_DeclareDialog(ECSIOSWindow *osWindow)
{
    const ECSIDialogView *dialog = WINDOW.dialog;
    f32 width = SDL_max(1.0f, SDL_min(ECSIWindow_Px(OPENECS_DIALOG_WIDTH), osWindow->width - 2.0f * ECSIWindow_Px(OPENECS_DIALOG_MARGIN)));
    // a path is a word wider than the box, which Clay alone would not break
    f32 room = width - 2.0f * (f32)ECSIWindow_Spacing(16);
    const char *title = ECSIWindow_BreakWords(osWindow, dialog->title, room);
    const char *message = ECSIWindow_BreakWords(osWindow, dialog->message, room);
    WINDOW.dialogMessage = message;
    Clay_Color shade = WINDOW.colors[ECSIColor_Background];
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
                                        .padding = CLAY_PADDING_ALL(ECSIWindow_Spacing(16)),
                                        .childGap = ECSIWindow_Spacing(12),
                                        .layoutDirection = CLAY_TOP_TO_BOTTOM,
                                    },
                                    .backgroundColor = WINDOW.colors[ECSIColor_Overlay],
                                    .cornerRadius = CLAY_CORNER_RADIUS(ECSIWindow_Spacing(4)),
                                    .border = {.color = WINDOW.colors[ECSIColor_Frame], .width = {1, 1, 1, 1, 0}},
                                })
        {
            CLAY_TEXT(ECSIWindow_ClayText(title), CLAY_TEXT_CONFIG({.textColor = WINDOW.colors[ECSIColor_Accent], .fontSize = (u16)WINDOW.fontSize}));
            CLAY_TEXT(ECSIWindow_ClayText(message), CLAY_TEXT_CONFIG({.textColor = WINDOW.colors[ECSIColor_Text], .fontSize = (u16)WINDOW.fontSize, .wrapMode = CLAY_TEXT_WRAP_WORDS}));

            // the buttons line up at the right; the one that Return presses has the accent's border, and the one under the pointer is lighter
            CLAY_AUTO_ID({.layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(0)}, .childGap = ECSIWindow_Spacing(OPENECS_BUTTON_GAP), .childAlignment = {.x = CLAY_ALIGN_X_RIGHT}}})
            {
                for (usz i = 0; i < dialog->count; i++)
                {
                    ECSIWindow_DeclareButton(CLAY_IDI("DialogButton", (u32)i), dialog->buttons[i], nullptr, true, (i32)i == dialog->hover, i == dialog->selected ? ECSIColor_Accent : ECSIColor_Frame);
                }
            }
        }
    }
}

/// @brief Declares the focus border around the focused panel.
static void ECSIWindow_DeclareFocusBorder(ECSPanel focus)
{
    CLAY_AUTO_ID({
        .layout = {.sizing = {CLAY_SIZING_FIXED(focus->width), CLAY_SIZING_FIXED(focus->height)}},
        .border = {.color = WINDOW.colors[ECSIColor_Accent], .width = {1, 1, 1, 1, 0}},
        .cornerRadius = CLAY_CORNER_RADIUS(ECSIWindow_Px(OPENECS_GROUP_RADIUS) - 1.0f),
        .floating = {.attachTo = CLAY_ATTACH_TO_ROOT, .offset = {focus->x, focus->y}, .zIndex = 1, .pointerCaptureMode = CLAY_POINTER_CAPTURE_MODE_PASSTHROUGH},
    })
    {
    }
}

/// @brief Gets the left of a lone group's grip of a width: centred on its top edge, or, for the grip under the pointer of a panel with controls, centred
/// on the pointer and kept inside the group.
static f32 ECSIWindow_GripLeft(const ECSINode *group, f32 width, bool takesPointer)
{
    if (!takesPointer || arrlenu(group->panels[0]->controls) == 0)
    {
        return group->x + (group->width - width) / 2.0f;
    }

    return SDL_clamp(WINDOW.gripX - width / 2.0f, group->x, group->x + group->width - width);
}

/// @brief Declares the grip of a lone group: the panel's title and badge, centred on its top edge, and whether its group is locked or maximized. The grip
/// under the pointer takes its events; another, which shows a panel's badge all the time, lets them through to the panel.
static void ECSIWindow_DeclareGrip(ECSINode *group, const ECSIRoot *root, bool takesPointer)
{
    const char *title = group->panels[0]->title;
    int titleWidth = 0;
    TTF_GetStringSize(WINDOW.font, title, 0, &titleWidth, nullptr);
    f32 width = SDL_min((f32)titleWidth + ECSIWindow_GetBadgeWidth(group->panels[0]) + ECSIWindow_GetMarksWidth(group, root) + 2.0f * ECSIWindow_Px(OPENECS_MENU_ITEM_PADDING),
                        group->width);

    CLAY(takesPointer ? CLAY_ID("Grip") : CLAY_IDI("BadgeGrip", group->panels[0]->id), {
                                                                                           .layout = {
                                                                                               .sizing = {CLAY_SIZING_FIXED(width), CLAY_SIZING_FIXED(WINDOW.gripHeight)},
                                                                                               .padding = {ECSIWindow_Spacing(OPENECS_MENU_ITEM_PADDING), ECSIWindow_Spacing(OPENECS_MENU_ITEM_PADDING), 0, 0},
                                                                                               .childGap = ECSIWindow_Spacing(OPENECS_MENU_ITEM_PADDING),
                                                                                               .childAlignment = {.x = CLAY_ALIGN_X_CENTER, .y = CLAY_ALIGN_Y_CENTER},
                                                                                           },
                                                                                           .backgroundColor = WINDOW.colors[ECSIColor_Overlay],
                                                                                           .cornerRadius = {0, 0, ECSIWindow_Spacing(4), ECSIWindow_Spacing(4)},
                                                                                           .border = {.color = WINDOW.colors[ECSIColor_Frame], .width = {1, 1, 0, 1, 0}},
                                                                                           .clip = {.horizontal = true},
                                                                                           .floating = {.attachTo = CLAY_ATTACH_TO_ROOT, .offset = {ECSIWindow_GripLeft(group, width, takesPointer), group->y}, .zIndex = 2, .pointerCaptureMode = takesPointer ? CLAY_POINTER_CAPTURE_MODE_CAPTURE : CLAY_POINTER_CAPTURE_MODE_PASSTHROUGH},
                                                                                       })
    {
        CLAY_TEXT(ECSIWindow_ClayText(title), CLAY_TEXT_CONFIG({.textColor = WINDOW.colors[ECSIColor_Text], .fontSize = (u16)WINDOW.fontSize, .wrapMode = CLAY_TEXT_WRAP_NONE}));
        ECSIWindow_DeclareBadge(group->panels[0]);
        ECSIWindow_DeclareMarks(group, root);
    }
}

/// @brief Declares the grip of a lone group whose panel has a badge, so the badge shows, unless the grip under the pointer shows there. userData is the OS window.
static void ECSIWindow_DeclareBadgeGrip(ECSINode *group, void *userData)
{
    ECSIOSWindow *osWindow = userData;

    if (arrlenu(group->panels) == 1 && group->panels[0]->badge != nullptr && !(WINDOW.gripGroup == group && WINDOW.gripWindow == osWindow))
    {
        ECSIWindow_DeclareGrip(group, ECSIWindow_RootOf(osWindow), false);
    }
}

/// @brief Declares a thick line along the middle of a divider's gap, which marks a dragged divider that lines up, and what it lines up with.
static void ECSIWindow_DeclareSnapLine(ECSIDivider divider)
{
    f32 line = SDL_max(1.0f, ECSIWindow_Px(OPENECS_DIVIDER_SNAP_LINE));
    SDL_FRect gap = ECSILayout_DividerRect(divider);
    SDL_FRect mark = divider.split->vertical ? (SDL_FRect){gap.x, SDL_roundf(gap.y + (gap.h - line) / 2.0f), gap.w, line}
                                             : (SDL_FRect){SDL_roundf(gap.x + (gap.w - line) / 2.0f), gap.y, line, gap.h};

    CLAY_AUTO_ID({
        .layout = {.sizing = {CLAY_SIZING_FIXED(mark.w), CLAY_SIZING_FIXED(mark.h)}},
        .backgroundColor = WINDOW.colors[ECSIColor_Accent],
        .cornerRadius = CLAY_CORNER_RADIUS(line / 2.0f),
        .floating = {.attachTo = CLAY_ATTACH_TO_ROOT, .offset = {mark.x, mark.y}, .zIndex = 2, .pointerCaptureMode = CLAY_POINTER_CAPTURE_MODE_PASSTHROUGH},
    })
    {
    }
}

/// @brief Declares the marks of the dragged dividers that line up (6.3): a thick line along each, and along the divider it lines up with, and at
/// its middle a label with the share it lines up with, such as 1/2.
static void ECSIWindow_DeclareSnapMarks(void)
{
    for (usz i = 0; i < WINDOW.dragDividerCount; i++)
    {
        const ECSIDividerSnap *snap = &WINDOW.dragSnaps[i];

        if (!snap->snapped)
        {
            continue;
        }

        ECSIWindow_DeclareSnapLine(WINDOW.dragDividers[i]);

        if (snap->divider.split != nullptr)
        {
            ECSIWindow_DeclareSnapLine(snap->divider);
        }

        if (snap->numerator == 0)
        {
            continue;
        }

        SDL_FRect gap = ECSILayout_DividerRect(WINDOW.dragDividers[i]);
        (void)SDL_snprintf(WINDOW.dragShares[i], sizeof(WINDOW.dragShares[i]), "%u/%u", snap->numerator, snap->denominator);

        CLAY_AUTO_ID({
            .layout = {.padding = {ECSIWindow_Spacing(4), ECSIWindow_Spacing(4), ECSIWindow_Spacing(1), ECSIWindow_Spacing(1)}},
            .backgroundColor = WINDOW.colors[ECSIColor_Overlay],
            .cornerRadius = CLAY_CORNER_RADIUS(ECSIWindow_Spacing(4)),
            .border = {.color = WINDOW.colors[ECSIColor_Accent], .width = {1, 1, 1, 1, 0}},
            .floating = {.attachTo = CLAY_ATTACH_TO_ROOT, .attachPoints = {.element = CLAY_ATTACH_POINT_CENTER_CENTER}, .offset = {gap.x + gap.w / 2.0f, gap.y + gap.h / 2.0f}, .zIndex = 2, .pointerCaptureMode = CLAY_POINTER_CAPTURE_MODE_PASSTHROUGH},
        })
        {
            CLAY_TEXT(ECSIWindow_ClayText(WINDOW.dragShares[i]), CLAY_TEXT_CONFIG({.textColor = WINDOW.colors[ECSIColor_Text], .fontSize = (u16)WINDOW.fontSize, .wrapMode = CLAY_TEXT_WRAP_NONE}));
        }
    }
}

/// @brief Declares the highlight of the dividers under the pointer, or dragged: a thin line along each one, and where splits meet, a square where
/// they cross.
static void ECSIWindow_DeclareDividerMarks(void)
{
    f32 line = SDL_max(1.0f, ECSIWindow_Px(OPENECS_DIVIDER_LINE));
    SDL_FRect gaps[2] = {0};

    for (usz i = 0; i < WINDOW.hoverDividerCount; i++)
    {
        gaps[i] = ECSILayout_DividerRect(WINDOW.hoverDividers[i]);
        bool across = WINDOW.hoverDividers[i].split->vertical;
        SDL_FRect mark = across ? (SDL_FRect){gaps[i].x, SDL_roundf(gaps[i].y + (gaps[i].h - line) / 2.0f), gaps[i].w, line}
                                : (SDL_FRect){SDL_roundf(gaps[i].x + (gaps[i].w - line) / 2.0f), gaps[i].y, line, gaps[i].h};

        CLAY_AUTO_ID({
            .layout = {.sizing = {CLAY_SIZING_FIXED(mark.w), CLAY_SIZING_FIXED(mark.h)}},
            .backgroundColor = WINDOW.colors[ECSIColor_Accent],
            .cornerRadius = CLAY_CORNER_RADIUS(line / 2.0f),
            .floating = {.attachTo = CLAY_ATTACH_TO_ROOT, .offset = {mark.x, mark.y}, .zIndex = 2, .pointerCaptureMode = CLAY_POINTER_CAPTURE_MODE_PASSTHROUGH},
        })
        {
        }
    }

    ECSIWindow_DeclareSnapMarks();

    if (WINDOW.hoverDividerCount < 2)
    {
        return;
    }

    // the crossing: the width of the divider across a horizontal split, and the height of the one across a vertical split, a line wider each way
    const SDL_FRect *standing = WINDOW.hoverDividers[0].split->vertical ? &gaps[1] : &gaps[0];
    const SDL_FRect *lying = WINDOW.hoverDividers[0].split->vertical ? &gaps[0] : &gaps[1];
    SDL_FRect cross = {standing->x - line, lying->y - line, standing->w + 2.0f * line, lying->h + 2.0f * line};

    CLAY_AUTO_ID({
        .layout = {.sizing = {CLAY_SIZING_FIXED(cross.w), CLAY_SIZING_FIXED(cross.h)}},
        .backgroundColor = WINDOW.colors[ECSIColor_Accent],
        .cornerRadius = CLAY_CORNER_RADIUS(line),
        .floating = {.attachTo = CLAY_ATTACH_TO_ROOT, .offset = {cross.x, cross.y}, .zIndex = 2, .pointerCaptureMode = CLAY_POINTER_CAPTURE_MODE_PASSTHROUGH},
    })
    {
    }
}

/// @brief Declares the highlight of the place where the dragged panel lands.
static void ECSIWindow_DeclareDropMark(void)
{
    SDL_FRect rect = WINDOW.dropRect;

    CLAY_AUTO_ID({
        .layout = {.sizing = {CLAY_SIZING_FIXED(rect.w), CLAY_SIZING_FIXED(rect.h)}},
        .backgroundColor = WINDOW.colors[ECSIColor_Drop],
        .border = {.color = WINDOW.colors[ECSIColor_Accent], .width = {2, 2, 2, 2, 0}},
        .floating = {.attachTo = CLAY_ATTACH_TO_ROOT, .offset = {rect.x, rect.y}, .zIndex = 4, .pointerCaptureMode = CLAY_POINTER_CAPTURE_MODE_PASSTHROUGH},
    })
    {
    }
}

/// @brief Gives the height of a menu's row: a line's is less than an entry's.
static f32 ECSIWindow_RowHeight(const ECSIMenuView *menu, usz index)
{
    return menu->rows[index].kind == ECSIMenuRowKind_Line ? ECSIWindow_Px(OPENECS_MENU_PADDING) * 2.0f + 1.0f : menu->itemHeight;
}

/// @brief Declares a menu's row: an entry, dimmed or not, with its label, its place and its keys; a heading with a line above it and dim text; a
/// line; or the search.
static void ECSIWindow_DeclareMenuRow(const ECSIMenuView *menu, usz i)
{
    const ECSIMenuRow *row = &menu->rows[i];
    f32 height = ECSIWindow_RowHeight(menu, i);
    u16 itemPadding = ECSIWindow_Spacing(OPENECS_MENU_ITEM_PADDING);

    if (row->kind == ECSIMenuRowKind_Line)
    {
        CLAY_AUTO_ID({.layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(height)}, .padding = {itemPadding, itemPadding, 0, 0}, .childAlignment = {.y = CLAY_ALIGN_Y_CENTER}}})
        {
            CLAY_AUTO_ID({.layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(1)}}, .backgroundColor = WINDOW.colors[ECSIColor_Frame]})
            {
            }
        }

        return;
    }

    if (row->kind == ECSIMenuRowKind_Heading)
    {
        CLAY_AUTO_ID({
            .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(height)}, .padding = {itemPadding, itemPadding, 0, 0}, .childAlignment = {.y = CLAY_ALIGN_Y_CENTER}},
            .border = {.color = WINDOW.colors[ECSIColor_Frame], .width = {.top = i > 0 && menu->rows[i - 1].kind != ECSIMenuRowKind_Search ? 1 : 0}},
        })
        {
            CLAY_TEXT(ECSIWindow_ClayText(row->label), CLAY_TEXT_CONFIG({.textColor = WINDOW.colors[ECSIColor_TextDim], .fontSize = (u16)WINDOW.fontSize, .wrapMode = CLAY_TEXT_WRAP_NONE}));
        }

        return;
    }

    // the search typed into the menu, with a text cursor in the accent after it, over a line
    if (row->kind == ECSIMenuRowKind_Search)
    {
        CLAY_AUTO_ID({
            .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(height)}, .padding = {itemPadding, itemPadding, 0, 0}, .childGap = 1, .childAlignment = {.y = CLAY_ALIGN_Y_CENTER}},
            .border = {.color = WINDOW.colors[ECSIColor_Frame], .width = {.bottom = 1}},
        })
        {
            CLAY_TEXT(ECSIWindow_ClayText(row->label), CLAY_TEXT_CONFIG({.textColor = WINDOW.colors[ECSIColor_Text], .fontSize = (u16)WINDOW.fontSize, .wrapMode = CLAY_TEXT_WRAP_NONE}));
            CLAY_AUTO_ID({.layout = {.sizing = {CLAY_SIZING_FIXED(SDL_max(1.0f, ECSIWindow_Px(1.5f))), CLAY_SIZING_FIXED(height - ECSIWindow_Px(8.0f))}}, .backgroundColor = WINDOW.colors[ECSIColor_Accent]})
            {
            }
        }

        return;
    }

    CLAY_AUTO_ID({
        .layout = {
            .sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(height)},
            .padding = {itemPadding, itemPadding, 0, 0},
            .childGap = itemPadding,
            .childAlignment = {.y = CLAY_ALIGN_Y_CENTER},
        },
        .backgroundColor = i == menu->selected && !row->disabled ? WINDOW.colors[ECSIColor_Selected] : (Clay_Color){0},
        .cornerRadius = CLAY_CORNER_RADIUS(ECSIWindow_Spacing(2)),
    })
    {
        CLAY_TEXT(ECSIWindow_ClayText(row->label), CLAY_TEXT_CONFIG({.textColor = WINDOW.colors[row->disabled ? ECSIColor_TextDim : ECSIColor_Text], .fontSize = (u16)WINDOW.fontSize, .wrapMode = CLAY_TEXT_WRAP_NONE}));

        // an entry that a search found names the submenus it is in, dimmed
        if (row->place != nullptr)
        {
            CLAY_TEXT(ECSIWindow_ClayText(row->place), CLAY_TEXT_CONFIG({.textColor = WINDOW.colors[ECSIColor_TextDim], .fontSize = (u16)WINDOW.fontSize, .wrapMode = CLAY_TEXT_WRAP_NONE}));
        }

        CLAY_AUTO_ID({.layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(0)}}})
        {
        }
        CLAY_TEXT(ECSIWindow_ClayText(row->keys != nullptr ? row->keys : ""), CLAY_TEXT_CONFIG({.textColor = WINDOW.colors[ECSIColor_TextDim], .fontSize = (u16)WINDOW.fontSize, .wrapMode = CLAY_TEXT_WRAP_NONE}));
    }
}

/// @brief Declares the open menus: the first menu, then its submenus over it. A menu longer than its OS window shows its rows scrolled.
static void ECSIWindow_DeclareMenus(void)
{
    for (usz level = 0; level < arrlenu(WINDOW.menus) && WINDOW.menus[level].rows != nullptr; level++)
    {
        const ECSIMenuView *menu = &WINDOW.menus[level];
        SDL_FRect rect = menu->rect;

        CLAY(CLAY_IDI("Menu", (u32)level), {
                                               .layout = {
                                                   .sizing = {CLAY_SIZING_FIXED(rect.w), CLAY_SIZING_FIXED(rect.h)},
                                                   .padding = CLAY_PADDING_ALL(ECSIWindow_Spacing(OPENECS_MENU_PADDING)),
                                                   .layoutDirection = CLAY_TOP_TO_BOTTOM,
                                               },
                                               .backgroundColor = WINDOW.colors[ECSIColor_Overlay],
                                               .cornerRadius = CLAY_CORNER_RADIUS(ECSIWindow_Spacing(4)),
                                               .border = {.color = WINDOW.colors[ECSIColor_Frame], .width = {1, 1, 1, 1, 0}},
                                               .floating = {.attachTo = CLAY_ATTACH_TO_ROOT, .offset = {rect.x, rect.y}, .zIndex = (i16)(5 + level)},
                                           })
        {
            // the rows scroll inside the menu's padding, each with the height that ECSIWindow_MenuItemAt counts with
            CLAY_AUTO_ID({
                .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)}, .layoutDirection = CLAY_TOP_TO_BOTTOM},
                .clip = {.vertical = true, .childOffset = {0.0f, -menu->scroll}},
            })
            {
                for (usz i = 0; i < menu->count; i++)
                {
                    ECSIWindow_DeclareMenuRow(menu, i);
                }
            }
        }
    }
}

/// @brief Declares the core's own interface in an OS window for Clay and returns what to draw. The focus border, the list of prefix keys and the menus show in one OS window each.
static Clay_RenderCommandArray ECSIWindow_DeclareInterface(ECSIOSWindow *osWindow, const ECSIRoot *root)
{
    Clay_SetCurrentContext(osWindow->clay);
    Clay_SetLayoutDimensions((Clay_Dimensions){osWindow->width, osWindow->height});
    Clay_BeginLayout();

    ECSPanel focus = ECSILayout_GetFocus();
    ECSIRoot *focusRoot = ECSILayout_RootOf(focus);
    bool focusWindow = focusRoot == root || (focusRoot == nullptr && osWindow->rootID == 0);

    arrsetlen(osWindow->tabs, 0);
    arrsetlen(osWindow->cards, 0);
    ECSIWindow_FreeTexts(osWindow);
    CLAY(CLAY_ID("Root"), {.layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)}}})
    {
        if (WINDOW.titleBar)
        {
            ECSIWindow_DeclareTitleBar(osWindow);
        }

        ECSILayout_ForEachGroup(root, ECSIWindow_DeclareGroup, osWindow);

        if (focus != nullptr && focusWindow)
        {
            ECSIWindow_DeclareFocusBorder(focus);
        }

        ECSILayout_ForEachGroup(root, ECSIWindow_DeclareBadgeGrip, osWindow);

        if (WINDOW.hoverDividerCount > 0 && WINDOW.hoverWindow == osWindow)
        {
            ECSIWindow_DeclareDividerMarks();
        }

        if (WINDOW.gripGroup != nullptr && WINDOW.gripWindow == osWindow)
        {
            ECSIWindow_DeclareGrip(WINDOW.gripGroup, root, true);
        }

        if (WINDOW.dragging && WINDOW.drop.zone != ECSIZone_None && WINDOW.dropWindow == osWindow)
        {
            ECSIWindow_DeclareDropMark();
        }

        if (WINDOW.menuWindow == osWindow)
        {
            ECSIWindow_DeclareMenus();
        }

        if (WINDOW.dialog != nullptr && WINDOW.dialogWindow == osWindow)
        {
            ECSIWindow_DeclareDialog(osWindow);
        }
    }

    return Clay_EndLayout(0.0f);
}

#pragma endregion Interface

#pragma region Drawing

/// @brief What drawing a group needs: the OS window's renderer and the time.
typedef struct ECSIDrawContext
{
    SDL_Renderer *renderer;
    u64 nowTicks;
} ECSIDrawContext;

static void ECSIWindow_DrawGroup(ECSINode *group, void *userData)
{
    ECSIDrawContext *context = userData;

    if (arrlenu(group->panels) > 0)
    {
        ECSIPanel_Draw(group->panels[group->shown], context->renderer, context->nowTicks);
    }
}

/// @brief Puts a group's shown panel on screen. userData is the OS window's renderer.
static void ECSIWindow_ShowGroup(ECSINode *group, void *userData)
{
    if (arrlenu(group->panels) > 0)
    {
        ECSIPanel_Show(group->panels[group->shown], userData);
    }
}

#pragma endregion Drawing

#pragma region OS Windows

static void ECSIWindow_ReleasePopup(ECSPopup popup);

/// @brief Forgets the pointer in an OS window that closes: its lock, its place, and the grip and the dividers under it.
static void ECSIWindow_ForgetPointer(const ECSIOSWindow *osWindow)
{
    if (WINDOW.lockWindow == osWindow)
    {
        ECSIWindow_UnlockPointer();
    }

    WINDOW.pointerWindow = WINDOW.pointerWindow == osWindow ? nullptr : WINDOW.pointerWindow;
    WINDOW.gripGroup = WINDOW.gripWindow == osWindow ? nullptr : WINDOW.gripGroup;
    WINDOW.hoverDividerCount = WINDOW.hoverWindow == osWindow ? 0 : WINDOW.hoverDividerCount;
}

/// @brief Closes an OS window and frees what it holds. The window pointers that named it name the main window instead.
static void ECSIWindow_CloseOS(ECSIOSWindow *osWindow)
{
    ECSIOSWindow *main = arrlenu(WINDOW.windows) > 0 && WINDOW.windows[0] != osWindow ? WINDOW.windows[0] : nullptr;
    ECSIOSWindow **pointers[] = {&WINDOW.eventWindow, &WINDOW.gripWindow, &WINDOW.dropWindow, &WINDOW.menuWindow, &WINDOW.pending.from, &WINDOW.dialogWindow};
    ECSIWindow_ForgetPointer(osWindow);

    for (usz i = 0; i < SDL_arraysize(pointers); i++)
    {
        *pointers[i] = *pointers[i] == osWindow ? main : *pointers[i];
    }

    if (WINDOW.hover.window == osWindow)
    {
        WINDOW.hover.window = nullptr;
        WINDOW.hover.item = -1;
        WINDOW.hover.button = 0;
        WINDOW.hover.cardPanel = 0;
    }

    arrfree(osWindow->tabs);
    arrfree(osWindow->cards);
    ECSIWindow_FreeTexts(osWindow);
    arrfree(osWindow->titleItems);

    // Clay keeps the context it used last; one in freed memory must never be current
    if (Clay_GetCurrentContext() == osWindow->clay)
    {
        Clay_SetCurrentContext(main != nullptr ? main->clay : nullptr);
    }

    SDL_free(osWindow->clayMemory);

    // the renderer frees the textures made with it, so the panels and popups shown in this window must not keep them
    if (osWindow->renderer != nullptr)
    {
        ECSPanel *panels = ECSILayout_GetPanels();

        for (usz i = 0; i < arrlenu(panels); i++)
        {
            if (panels[i]->texture != nullptr && SDL_GetRendererFromTexture(panels[i]->texture) == osWindow->renderer)
            {
                ECSIPanel_ReleaseTexture(panels[i]);
            }
        }

        arrfree(panels);
    }

    // SDL destroys a window's popup windows with it, so the popups shown in or over this window let go of their windows, renderers and textures first; a popup that stays open is shown again where its panel is
    usz count = 0;
    ECSPopup *popups = ECSIPopups_GetOpen(&count);

    for (usz i = 0; i < count; i++)
    {
        ECSIPopupView *view = popups[i]->view;

        if (view != nullptr && (view->rootID == osWindow->rootID || (view->texture != nullptr && SDL_GetRendererFromTexture(view->texture) == osWindow->renderer)))
        {
            ECSIWindow_ReleasePopup(popups[i]);
        }
    }

    // the kept texts belong to the text engine
    ECSIWindow_DestroyKeptTexts(osWindow);

    if (osWindow->clayRenderer.textEngine != nullptr)
    {
        TTF_DestroyRendererTextEngine(osWindow->clayRenderer.textEngine);
    }

    if (osWindow->renderer != nullptr)
    {
        SDL_DestroyRenderer(osWindow->renderer);
    }

    if (osWindow->window != nullptr)
    {
        SDL_DestroyWindow(osWindow->window);
    }

    SDL_free(osWindow);
}

/// @brief Creates the GPU device that every renderer and GPU panel shares, once. It comes from an offscreen renderer, which sets it up as SDL's GPU renderer needs it.
static void ECSIWindow_CreateDevice(void)
{
    if (WINDOW.gpu.owner != nullptr)
    {
        return;
    }

    WINDOW.gpu.owner = SDL_CreateGPURenderer(nullptr, nullptr);
    WINDOW.gpu.device = WINDOW.gpu.owner == nullptr ? nullptr : SDL_GetGPURendererDevice(WINDOW.gpu.owner);

    if (WINDOW.gpu.device == nullptr)
    {
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "No GPU device (%s); GPU panels show placeholders.", SDL_GetError());
    }
}

/// @brief Creates a window's renderer: a GPU renderer on the shared GPU device, so all windows share one device; else SDL's default renderer.
/// The device stays without a window's GPU renderer, as when the GPU cannot present to the window: GPU panels draw on it, and that window shows copies (DESIGN 5.3).
static SDL_Renderer *ECSIWindow_CreateRenderer(SDL_Window *window)
{
    SDL_Renderer *renderer = WINDOW.gpu.device != nullptr ? SDL_CreateGPURenderer(WINDOW.gpu.device, window) : nullptr;

    // said once: each popup is a transparent window, which SDL's GPU API cannot present to, so a tool would say it at every tooltip
    if (renderer == nullptr && WINDOW.gpu.device != nullptr && !WINDOW.gpu.cannotPresentSaid)
    {
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "The GPU cannot present to a window (%s); it uses SDL's default renderer, and shows copies of GPU panels.", SDL_GetError());
        WINDOW.gpu.cannotPresentSaid = true;
    }

    return renderer != nullptr ? renderer : SDL_CreateRenderer(window, nullptr);
}

/// @brief Gives an OS window the tool's icon, if it has one (DESIGN 13.2).
static void ECSIWindow_ApplyIcon(ECSIOSWindow *osWindow)
{
    if (WINDOW.icon == nullptr || osWindow->iconGiven)
    {
        return;
    }

    osWindow->iconGiven = true;

    // said once and only for debugging: many Wayland compositors take no window's icon, and show the desktop entry's
    if (!SDL_SetWindowIcon(osWindow->window, WINDOW.icon) && !WINDOW.iconRefusedSaid)
    {
        SDL_LogDebug(SDL_LOG_CATEGORY_APPLICATION, "The system takes no window's icon (%s); it shows its own.", SDL_GetError());
        WINDOW.iconRefusedSaid = true;
    }
}

/// @brief Opens an OS window with its renderer and Clay context, and adds it to the list.
/// @param rootID The pop-out root it shows, or 0 for the main window.
/// @param flags SDL's window flags; a pop-out window opens hidden, so it can be placed first.
/// @return The window, or nullptr if it cannot be opened.
static ECSIOSWindow *ECSIWindow_OpenOS(u32 rootID, i32 width, i32 height, SDL_WindowFlags flags)
{
    ECSIOSWindow *osWindow = SDL_calloc(1, sizeof(ECSIOSWindow));

    if (osWindow == nullptr)
    {
        return nullptr;
    }

    osWindow->rootID = rootID;
    osWindow->raised = ++WINDOW.raises;
    osWindow->window = SDL_CreateWindow(WINDOW.title, width, height, SDL_WINDOW_RESIZABLE | (WINDOW.titleBar ? SDL_WINDOW_BORDERLESS : 0) | flags);

    if (osWindow->window == nullptr)
    {
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "Cannot open a window: %s", SDL_GetError());
        ECSIWindow_CloseOS(osWindow);
        return nullptr;
    }

    ECSIWindow_ApplyTitleBar(osWindow);

    ECSIWindow_ApplyIcon(osWindow);

    osWindow->renderer = ECSIWindow_CreateRenderer(osWindow->window);

    if (osWindow->renderer == nullptr)
    {
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "Cannot create a renderer: %s", SDL_GetError());
        ECSIWindow_CloseOS(osWindow);
        return nullptr;
    }

    osWindow->clayRenderer = (Clay_SDL3RendererData){
        .renderer = osWindow->renderer,
        .textEngine = TTF_CreateRendererTextEngine(osWindow->renderer),
        .fonts = &WINDOW.font,
    };

    u32 claySize = Clay_MinMemorySize();
    osWindow->clayMemory = osWindow->clayRenderer.textEngine == nullptr ? nullptr : SDL_malloc(claySize);

    if (osWindow->clayMemory == nullptr)
    {
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "Cannot create a text engine: %s", SDL_GetError());
        ECSIWindow_CloseOS(osWindow);
        return nullptr;
    }

    ECSIWindow_ReadSize(osWindow);
    Clay_Arena arena = Clay_CreateArenaWithCapacityAndMemory(claySize, osWindow->clayMemory);
    osWindow->clay = Clay_Initialize(arena, (Clay_Dimensions){osWindow->width, osWindow->height}, (Clay_ErrorHandler){ECSIWindow_ClayError, nullptr});
    Clay_SetMeasureTextFunction(ECSIWindow_MeasureText, nullptr);

    // only the main window waits for the display, so presenting several windows does not wait once for each
    if (rootID != 0)
    {
        SDL_SetRenderVSync(osWindow->renderer, SDL_RENDERER_VSYNC_DISABLED);
    }

    arrput(WINDOW.windows, osWindow);
    return osWindow;
}

/// @brief Opens the file that ecs.font names as the core's font, in place of the one before. When it is no font, the setting's default takes its place, with a warning, so a tool whose font is
/// gone starts, and can be used (DESIGN 12.1).
/// @return Whether the core has a font; the reason is logged.
static bool ECSIWindow_OpenFont(void)
{
    const ECSValue *files[] = {ECSSetting_Get("ecs.font"), ECSISettings_GetDefault("ecs.font")};
    TTF_Font *font = nullptr;

    for (usz i = 0; font == nullptr && i < SDL_arraysize(files); i++)
    {
        // a relative path starts at the executable's folder
        const char *file = ECSValue_GetString(files[i], "");
        char *path = nullptr;
        font = ECSPath_GetFull(&path, file) ? nullptr : TTF_OpenFont(path, WINDOW.fontSize);
        SDL_free(path);

        if (font == nullptr)
        {
            SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "Cannot open the font '%s' of the setting 'ecs.font': %s%s", file, SDL_GetError(), i == 0 ? "; the default font is used." : ".");
        }
    }

    if (font != nullptr)
    {
        ECSIWindow_CloseFont();
        WINDOW.font = font;
    }

    return WINDOW.font != nullptr;
}

/// @brief Loads the core's font and opens the main OS window.
static SHUResult ECSIWindow_Open(const char *title)
{
    if (!TTF_Init())
    {
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "SDL_ttf failed to start: %s", SDL_GetError());
        return SHUResult_ErrInternal;
    }

    if (!ECSIWindow_OpenFont())
    {
        return SHUResult_ErrFile;
    }

    WINDOW.title = SDL_strdup(title);

    if (WINDOW.title == nullptr)
    {
        return SHUResult_ErrAllocation;
    }

    ECSIWindow_CreateDevice();
    i32 width = (i32)ECSValue_GetInteger(ECSSetting_Get("ecs.windowWidth"), 0);
    i32 height = (i32)ECSValue_GetInteger(ECSSetting_Get("ecs.windowHeight"), 0);
    WINDOW.eventWindow = ECSIWindow_OpenOS(0, width, height, 0);
    WINDOW.menuWindow = WINDOW.eventWindow;
    return WINDOW.eventWindow == nullptr ? SHUResult_ErrInternal : SHUResult_Ok;
}

/// @brief Matches the OS windows to the current workspace's roots: a new pop-out root gets its OS window at the pointer, a gone one's window closes, and the windows of other workspaces hide. Each shown root gets its window's size.
static void ECSIWindow_Sync(void)
{
    for (usz i = 1; i < arrlenu(WINDOW.windows);)
    {
        ECSIOSWindow *osWindow = WINDOW.windows[i];
        bool shown = false;

        if (ECSILayout_FindRoot(osWindow->rootID, &shown) == nullptr)
        {
            arrdel(WINDOW.windows, i);
            ECSIWindow_CloseOS(osWindow);
            continue;
        }

        bool hidden = (SDL_GetWindowFlags(osWindow->window) & SDL_WINDOW_HIDDEN) != 0;

        if (shown && hidden)
        {
            SDL_ShowWindow(osWindow->window);
        }
        else if (!shown && !hidden)
        {
            SDL_HideWindow(osWindow->window);
        }

        i++;
    }

    usz count = 0;
    ECSIRoot *const *roots = ECSILayout_GetRoots(&count);

    for (usz i = 1; i < count; i++)
    {
        if (ECSIWindow_FindByRoot(roots[i]) != nullptr)
        {
            continue;
        }

        ECSIOSWindow *osWindow = ECSIWindow_OpenOS(roots[i]->id, (i32)SDL_max(1.0f, roots[i]->width), (i32)SDL_max(1.0f, roots[i]->height + ECSIWindow_GetTitleHeight()), SDL_WINDOW_HIDDEN);

        if (osWindow != nullptr)
        {
            // it opens at the pointer; on Wayland, the compositor places it
            f32 x = 0.0f;
            f32 y = 0.0f;
            SDL_GetGlobalMouseState(&x, &y);
            SDL_SetWindowPosition(osWindow->window, (int)x, (int)y);
            SDL_ShowWindow(osWindow->window);
        }
    }

    for (usz i = 0; i < arrlenu(WINDOW.windows); i++)
    {
        ECSIOSWindow *osWindow = WINDOW.windows[i];
        ECSIRoot *root = ECSIWindow_RootOf(osWindow);
        ECSIWindow_ReadSize(osWindow);

        if (root != nullptr)
        {
            f32 title = SDL_min(ECSIWindow_GetTitleHeight(), osWindow->height);
            ECSILayout_SetRootArea(root, title, osWindow->width, osWindow->height - title);
        }
    }

    // the OS window of the focused panel comes forward when the focus moves into it
    ECSIRoot *focusRoot = ECSILayout_RootOf(ECSILayout_GetFocus());
    u32 focusID = focusRoot == nullptr ? 0 : focusRoot->id;
    ECSIOSWindow *focusWindow = ECSIWindow_FindByRoot(focusRoot);

    if (focusID != WINDOW.focusRoot && focusWindow != nullptr && (SDL_GetWindowFlags(focusWindow->window) & SDL_WINDOW_INPUT_FOCUS) == 0)
    {
        SDL_RaiseWindow(focusWindow->window);
    }

    WINDOW.focusRoot = focusID;
}

#pragma region Popups

/// @brief Frees what a popup is shown with; the Popups module calls it before it frees the popup.
static void ECSIWindow_ReleasePopup(ECSPopup popup)
{
    ECSIPopupView *view = popup->view;

    if (view == nullptr)
    {
        return;
    }

    WINDOW.eventPopup = WINDOW.eventPopup == popup ? nullptr : WINDOW.eventPopup;

    if (view->texture != nullptr)
    {
        SDL_DestroyTexture(view->texture);
    }

    if (view->renderer != nullptr)
    {
        SDL_DestroyRenderer(view->renderer);
    }

    if (view->window != nullptr)
    {
        SDL_DestroyWindow(view->window);
    }

    SDL_free(view);
    popup->view = nullptr;
}

/// @brief Finds where a popup shows in its panel's OS window: below its anchor, or above it if there is no room below. One opened from another popup
/// shows beside that popup, with its top at the anchor's: right of it, or left of it if there is no room on the right.
static SDL_FRect ECSIWindow_PlacePopup(ECSPopup popup, const ECSIOSWindow *osWindow)
{
    ECSPanel panel = popup->panel;
    const ECSPopupDesc *desc = &popup->desc;
    f32 scale = ECSIPanels_GetScale();
    const ECSIPopupView *parent = popup->parent != nullptr ? popup->parent->view : nullptr;

    if (parent != nullptr)
    {
        SDL_FRect beside = {parent->rect.x + parent->rect.w, parent->rect.y + desc->anchorY, desc->width * scale, desc->height * scale};
        f32 left = parent->rect.x - beside.w;
        beside.x = beside.x + beside.w > osWindow->width && left >= 0.0f ? left : beside.x;
        return beside;
    }

    SDL_FRect rect = {panel->x + desc->anchorX, panel->y + desc->anchorY + desc->anchorHeight, desc->width * scale, desc->height * scale};
    f32 above = panel->y + desc->anchorY - rect.h;

    if (rect.y + rect.h > osWindow->height && above >= 0.0f)
    {
        rect.y = above;
    }

    return rect;
}

/// @brief Makes how a popup is shown: an SDL popup window with its renderer, or nothing more when the video driver has none.
static ECSIPopupView *ECSIWindow_MakePopupView(ECSPopup popup, const ECSIOSWindow *osWindow, SDL_FRect rect)
{
    ECSIPopupView *view = SDL_calloc(1, sizeof(ECSIPopupView));

    if (view == nullptr)
    {
        return nullptr;
    }

    view->rootID = osWindow->rootID;
    popup->view = view;

    if (WINDOW.noPopupWindows)
    {
        return view;
    }

    SDL_WindowFlags flags = popup->desc.type == ECSPopupType_Menu ? SDL_WINDOW_POPUP_MENU : SDL_WINDOW_TOOLTIP;
    view->window = SDL_CreatePopupWindow(osWindow->window, (int)rect.x, (int)rect.y, (int)rect.w, (int)rect.h, flags | SDL_WINDOW_TRANSPARENT);
    view->renderer = view->window == nullptr ? nullptr : ECSIWindow_CreateRenderer(view->window);

    // a driver without popup windows, such as the offscreen driver, gets them drawn inside the OS windows from now on
    if (view->renderer == nullptr)
    {
        SDL_LogDebug(SDL_LOG_CATEGORY_APPLICATION, "Popups are drawn inside the OS windows: %s", SDL_GetError());
        WINDOW.noPopupWindows = view->window == nullptr;

        if (view->window != nullptr)
        {
            SDL_DestroyWindow(view->window);
            view->window = nullptr;
        }
    }
    else
    {
        SDL_SetRenderVSync(view->renderer, SDL_RENDERER_VSYNC_DISABLED);
    }

    return view;
}

/// @brief Puts a popup's pixels in its view's texture when they were drawn, or when the texture is new: one of the pixels' size, for the renderer that shows it.
static void ECSIWindow_UploadPopup(ECSIPopupView *view, SDL_Renderer *renderer, const SDL_Surface *pixels, bool drawn)
{
    if (view->texture != nullptr && (view->texture->w != pixels->w || view->texture->h != pixels->h || SDL_GetRendererFromTexture(view->texture) != renderer))
    {
        SDL_DestroyTexture(view->texture);
        view->texture = nullptr;
    }

    if (view->texture == nullptr)
    {
        // a popup's pixels have premultiplied alpha, so what it leaves out shows what is below
        view->texture = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING, pixels->w, pixels->h);
        SDL_SetTextureBlendMode(view->texture, SDL_BLENDMODE_BLEND_PREMULTIPLIED);
        drawn = true;
    }

    if (drawn && view->texture != nullptr)
    {
        SDL_UpdateTexture(view->texture, nullptr, pixels->pixels, pixels->pitch);
    }
}

/// @brief Places an open popup, draws its pixels if it needs it, and puts them in its texture.
static void ECSIWindow_UpdatePopup(ECSPopup popup)
{
    ECSIOSWindow *osWindow = ECSIWindow_FindByRoot(ECSILayout_RootOf(popup->panel));
    ECSIPopupView *view = popup->view;

    if (osWindow == nullptr)
    {
        return;
    }

    // a popup whose panel moved to another OS window is shown there anew
    if (view != nullptr && view->rootID != osWindow->rootID)
    {
        ECSIWindow_ReleasePopup(popup);
        view = nullptr;
    }

    SDL_FRect rect = ECSIWindow_PlacePopup(popup, osWindow);
    bool made = view == nullptr;
    view = view != nullptr ? view : ECSIWindow_MakePopupView(popup, osWindow, rect);

    if (view == nullptr)
    {
        return;
    }

    // it is kept inside the OS window, drawn there or as a popup window alike: a compositor that has to fit a popup window
    // that sticks out may move it, or shrink it so its pixels are squeezed
    rect.x = SDL_max(0.0f, SDL_min(rect.x, osWindow->width - rect.w));
    rect.y = SDL_max(0.0f, SDL_min(rect.y, osWindow->height - rect.h));

    // its corner is on a whole pixel, so its pixels show one to one, as a panel's do
    rect.x = SDL_roundf(rect.x);
    rect.y = SDL_roundf(rect.y);

    if (view->window != nullptr && (rect.x != view->rect.x || rect.y != view->rect.y || rect.w != view->rect.w || rect.h != view->rect.h))
    {
        SDL_SetWindowPosition(view->window, (int)rect.x, (int)rect.y);
        SDL_SetWindowSize(view->window, (int)rect.w, (int)rect.h);
    }

    bool moved = made || rect.x != view->rect.x || rect.y != view->rect.y || rect.w != view->rect.w || rect.h != view->rect.h;
    view->rect = rect;
    SDL_Renderer *renderer = view->renderer != nullptr ? view->renderer : osWindow->renderer;
    ECSILayout_SetFrozen(true);
    bool drawn = ECSIPopup_Draw(popup);
    ECSILayout_SetFrozen(false);

    if (popup->pixels != nullptr)
    {
        ECSIWindow_UploadPopup(view, renderer, popup->pixels, drawn);
    }

    // a popup window is presented again only when it changed; one drawn inside the OS window changes that window
    view->changed = view->changed || drawn || moved;

    if (view->window == nullptr && view->changed)
    {
        osWindow->changed = true;
        view->changed = false;
    }
}

/// @brief Places each open popup, draws its pixels if it needs it, and puts them in its texture. A popup window is drawn and presented with ECSIWindow_PresentPopups.
static void ECSIWindow_UpdatePopups(void)
{
    // a popup's Draw may open or close popups, so the list is read again for each one
    for (usz i = 0;; i++)
    {
        usz count = 0;
        ECSPopup *popups = ECSIPopups_GetOpen(&count);

        if (i >= count)
        {
            break;
        }

        ECSIWindow_UpdatePopup(popups[i]);
    }
}

/// @brief Draws the popups that are drawn inside an OS window, over everything else, the oldest first.
static void ECSIWindow_ShowPopupsIn(const ECSIOSWindow *osWindow)
{
    usz count = 0;
    ECSPopup *popups = ECSIPopups_GetOpen(&count);

    for (usz i = 0; i < count; i++)
    {
        ECSIPopupView *view = popups[i]->view;

        if (view != nullptr && view->window == nullptr && view->texture != nullptr && view->rootID == osWindow->rootID && ECSIWindow_FindByRoot(ECSILayout_RootOf(popups[i]->panel)) == osWindow)
        {
            // one to one, as panels show
            SDL_FRect rect = {view->rect.x, view->rect.y, 0.0f, 0.0f};
            SDL_GetTextureSize(view->texture, &rect.w, &rect.h);
            SDL_RenderTexture(osWindow->renderer, view->texture, nullptr, &rect);
        }
    }
}

/// @brief Draws and presents the SDL popup windows that changed.
static void ECSIWindow_PresentPopups(void)
{
    usz count = 0;
    ECSPopup *popups = ECSIPopups_GetOpen(&count);

    for (usz i = 0; i < count; i++)
    {
        ECSIPopupView *view = popups[i]->view;

        if (view != nullptr && view->renderer != nullptr && view->changed)
        {
            view->changed = false;
            SDL_SetRenderDrawColor(view->renderer, 0, 0, 0, 0);
            SDL_RenderClear(view->renderer);
            // at its own size, so a window that the system sized otherwise cuts it rather than stretching it
            SDL_FRect whole = {0.0f, 0.0f, (f32)view->texture->w, (f32)view->texture->h};
            SDL_RenderTexture(view->renderer, view->texture, nullptr, &whole);
            SDL_RenderPresent(view->renderer);
        }
    }
}

#pragma endregion Popups

#pragma endregion OS Windows

/// @brief Reads a colour setting. Its value in effect is always a colour, because colour settings take nothing else.
static void ECSIWindow_ReadColor(const char *name, Clay_Color *retColor)
{
    u32 argb = 0;
    bool parsed = ECSIColor_ParseHex(ECSValue_GetString(ECSSetting_Get(name), ""), &argb);
    SDL_assert(parsed);
    (void)parsed;

    *retColor = (Clay_Color){(f32)((argb >> 16) & 0xFF), (f32)((argb >> 8) & 0xFF), (f32)(argb & 0xFF), (f32)(argb >> 24)};
}

/// @brief Reads a number setting of the window, in layout units; the setting's limits hold.
static f32 ECSIWindow_ReadNumber(const char *name)
{
    return (f32)ECSValue_GetNumber(ECSSetting_Get(name), 0.0);
}

/// @brief Reads the window's settings, except ecs.vsync and the ones read when the window opens.
static void ECSIWindow_ReadSettings(void)
{
    // the font or its size may change
    shfree(WINDOW.textWidths);

    for (usz i = 0; i < ECSIColor_Count; i++)
    {
        ECSIWindow_ReadColor(OPENECS_WINDOW_SETTINGS[i].name, &WINDOW.colors[i]);
    }

    // the sizes are kept in pixels, so ecs.scale is read first
    ECSIPanels_SetScale(ECSIWindow_ReadNumber("ecs.scale"));
    WINDOW.fontSize = ECSIWindow_Px(ECSIWindow_ReadNumber("ecs.fontSize"));

    // the core's font keeps this size, as a change of size empties its glyphs; a larger text has a copy of the font (ECSIWindow_FontOfSize)
    if (WINDOW.font != nullptr)
    {
        TTF_SetFontSize(WINDOW.font, WINDOW.fontSize);
    }

    WINDOW.gripHeight = ECSIWindow_Px(ECSIWindow_ReadNumber("ecs.gripHeight"));
    WINDOW.gripZone = ECSIWindow_Px(ECSIWindow_ReadNumber("ecs.gripZone"));
    WINDOW.dragThreshold = ECSIWindow_Px(ECSIWindow_ReadNumber("ecs.dragThreshold"));
    WINDOW.dockEdge = ECSIWindow_Px(ECSIWindow_ReadNumber("ecs.dockEdge"));
    WINDOW.splitDepth = ECSIWindow_Px(ECSIWindow_ReadNumber("ecs.splitDepth"));
    WINDOW.titleBarHeight = ECSIWindow_Px(ECSIWindow_ReadNumber("ecs.titleBarHeight"));
    bool titleBar = ECSValue_GetBool(ECSSetting_Get("ecs.titleBar"), true);

    if (titleBar != WINDOW.titleBar)
    {
        WINDOW.titleBar = titleBar;

        for (usz i = 0; i < arrlenu(WINDOW.windows); i++)
        {
            ECSIWindow_ApplyTitleBar(WINDOW.windows[i]);
        }
    }
}

/// @brief The Changed function of the window's settings.
static void ECSIWindow_SettingsChanged(void *data)
{
    (void)data;
    ECSIWindow_ReadSettings();
    ECSILayout_RequestFrame();
}

/// @brief The Changed function of ecs.font.
static void ECSIWindow_FontChanged(void *data)
{
    (void)ECSIWindow_OpenFont();
    ECSIWindow_SettingsChanged(data);
}

/// @brief The Changed function of ecs.theme.
static void ECSIWindow_ApplyTheme(void *data)
{
    (void)data;
    ECSISettings_ApplyTheme();
}

/// @brief Reads ecs.vsync and sets the main renderer's vsync. Also the Changed function of ecs.vsync.
static void ECSIWindow_ReadVsync(void *data)
{
    (void)data;

    SDL_Renderer *renderer = WINDOW.windows[0]->renderer;
    i64 percent = ECSValue_GetInteger(ECSSetting_Get("ecs.vsync"), 0);
    WINDOW.framePercent = percent;
    ECSILayout_RequestFrame();

    // on Wayland, the compositor shows whole frames already, and a window it hides gets no refreshes, so waiting for one would stop the program; the core limits the frame rate
    // elsewhere, a whole fraction of the refresh rate, such as 50%, lets the display wait for every second refresh; other rates wait for every refresh and are limited by the core
    if (percent == 0 || ECSIWindow_OnWayland())
    {
        SDL_SetRenderVSync(renderer, SDL_RENDERER_VSYNC_DISABLED);
    }
    else if (100 % percent != 0 || !SDL_SetRenderVSync(renderer, (int)(100 / percent)))
    {
        SDL_SetRenderVSync(renderer, 1);
    }
}

/// @brief Draws a text command of Clay with the text an earlier frame made for the same size and content, or makes one.
/// A text too long for the key is made and destroyed each time.
static void ECSIWindow_DrawText(ECSIOSWindow *osWindow, const Clay_RenderCommand *command)
{
    const Clay_TextRenderData *data = &command->renderData.text;
    TTF_Font *font = ECSIWindow_FontOfSize(data->fontSize);

    if (font == nullptr)
    {
        return;
    }

    // the map keeps copies of its keys
    if (osWindow->texts == nullptr)
    {
        sh_new_strdup(osWindow->texts);
    }

    char key[256];
    int keyLength = SDL_snprintf(key, sizeof(key), "%u|%.*s", (unsigned)data->fontSize, (int)data->stringContents.length, data->stringContents.chars);
    bool keep = keyLength > 0 && (usz)keyLength < sizeof(key);
    ptrdiff_t place = keep ? shgeti(osWindow->texts, key) : -1;
    TTF_Text *text = place >= 0 ? osWindow->texts[place].value.text : nullptr;

    if (place >= 0)
    {
        osWindow->texts[place].value.frame = osWindow->frame;
    }
    else
    {
        text = TTF_CreateText(osWindow->clayRenderer.textEngine, font, data->stringContents.chars, (size_t)data->stringContents.length);

        if (text == nullptr)
        {
            return;
        }

        if (keep)
        {
            shput(osWindow->texts, key, ((ECSIKeptText){text, osWindow->frame}));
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
static void ECSIWindow_ForgetOldTexts(ECSIOSWindow *osWindow)
{
    if (shlenu(osWindow->texts) < OPENECS_KEPT_TEXTS)
    {
        return;
    }

    // removing an entry moves the last one into its place, which this walk saw already
    for (ptrdiff_t i = shlen(osWindow->texts) - 1; i >= 0; i--)
    {
        if (osWindow->texts[i].value.frame != osWindow->frame)
        {
            TTF_DestroyText(osWindow->texts[i].value.text);
            char key[256];
            SDL_strlcpy(key, osWindow->texts[i].key, sizeof(key));
            (void)shdel(osWindow->texts, key);
        }
    }
}

/// @brief Fills the room outside the arc of a group's rounded corner, which a custom command of Clay places, in the colour between the groups:
/// a fan of triangles from the corner's point to the arc.
static void ECSIWindow_DrawCorner(SDL_Renderer *renderer, const Clay_RenderCommand *command)
{
    u8 corner = *(const u8 *)command->renderData.custom.customData;
    Clay_BoundingBox box = command->boundingBox;
    f32 radius = box.width;
    bool right = corner == 1 || corner == 2;
    bool bottom = corner >= 2;
    f32 centerX = right ? box.x : box.x + radius;
    f32 centerY = bottom ? box.y : box.y + radius;
    f32 start = (f32)(corner + 2) * SDL_PI_F / 2.0f;
    Clay_Color color = WINDOW.colors[ECSIColor_Background];
    SDL_FColor fill = {color.r / 255.0f, color.g / 255.0f, color.b / 255.0f, 1.0f};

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

/// @brief Draws Clay's commands: texts with the texts kept from earlier frames, and the rest with Clay's SDL renderer, which makes each text again every frame.
static void ECSIWindow_RenderCommands(ECSIOSWindow *osWindow, Clay_RenderCommandArray commands)
{
    osWindow->frame++;
    i32 start = 0;

    for (i32 i = 0; i <= commands.length; i++)
    {
        Clay_RenderCommand *command = i < commands.length ? Clay_RenderCommandArray_Get(&commands, i) : nullptr;

        if (command != nullptr && command->commandType != CLAY_RENDER_COMMAND_TYPE_TEXT && command->commandType != CLAY_RENDER_COMMAND_TYPE_CUSTOM)
        {
            continue;
        }

        // the commands before the text, in one call
        if (i > start)
        {
            Clay_RenderCommandArray part = {.capacity = i - start, .length = i - start, .internalArray = commands.internalArray + start};
            SDL_Clay_RenderClayCommands(&osWindow->clayRenderer, &part);
        }

        if (command != nullptr && command->commandType == CLAY_RENDER_COMMAND_TYPE_CUSTOM)
        {
            ECSIWindow_DrawCorner(osWindow->renderer, command);
        }
        else if (command != nullptr)
        {
            ECSIWindow_DrawText(osWindow, command);
        }

        start = i + 1;
    }

    ECSIWindow_ForgetOldTexts(osWindow);
}

/// @brief Puts an OS window's picture together from what is drawn already, without presenting it: the background, the panels' pixels, the core's interface, then the popups drawn inside the window.
static void ECSIWindow_Compose(ECSIOSWindow *osWindow, const ECSIRoot *root, Clay_RenderCommandArray commands)
{
    Clay_Color background = WINDOW.colors[ECSIColor_Background];
    SDL_SetRenderDrawColor(osWindow->renderer, (u8)background.r, (u8)background.g, (u8)background.b, (u8)background.a);
    SDL_RenderClear(osWindow->renderer);
    ECSILayout_ForEachGroup(root, ECSIWindow_ShowGroup, osWindow->renderer);
    ECSIWindow_RenderCommands(osWindow, commands);
    ECSIWindow_ShowPopupsIn(osWindow);
}

/// @brief Draws a frame of an OS window without presenting it. The layout is updated before.
static void ECSIWindow_DrawFrame(ECSIOSWindow *osWindow, u64 nowTicks)
{
    ECSIRoot *root = ECSIWindow_RootOf(osWindow);
    ECSIDrawContext context = {osWindow->renderer, nowTicks};

    // the interface's commands point to the panels' titles, so panels draw first; their Draw may change a title
    ECSIProfileStep step = ECSIProfile_SetStep(ECSIProfileStep_Panels);
    ECSILayout_SetFrozen(true);
    ECSILayout_ForEachGroup(root, ECSIWindow_DrawGroup, &context);
    ECSILayout_SetFrozen(false);
    (void)ECSIProfile_SetStep(ECSIProfileStep_Interface);
    Clay_RenderCommandArray commands = ECSIWindow_DeclareInterface(osWindow, root);
    ECSIWindow_FitTabs(osWindow);
    ECSIWindow_Compose(osWindow, root, commands);
    (void)ECSIProfile_SetStep(step);
}

/// @brief Checks whether an OS window can be seen: it is shown, and neither minimized nor covered by other windows.
static bool ECSIWindow_IsVisible(const ECSIOSWindow *osWindow)
{
    return ECSIWindow_IsShown(osWindow) && (SDL_GetWindowFlags(osWindow->window) & (SDL_WINDOW_MINIMIZED | SDL_WINDOW_OCCLUDED)) == 0;
}

/// @brief Updates the layout and draws a frame of the OS windows that need one, without presenting them: every visible one after a request for a frame,
/// which may come from a change anywhere, and otherwise those whose panels or popups changed. With all, every shown one draws, so its picture can be read.
static void ECSIWindow_DrawFrames(u64 nowTicks, bool all)
{
    // some drivers accept vsync but do not wait for it, so frames are limited a little above the rate ecs.vsync asks for; a working vsync still sets the pace
    const SDL_DisplayMode *mode = SDL_GetCurrentDisplayMode(SDL_GetDisplayForWindow(WINDOW.windows[0]->window));
    f32 rate = mode != nullptr && mode->refresh_rate > 0.0f ? mode->refresh_rate : OPENECS_FALLBACK_FRAME_RATE;
    f64 limit = (f64)rate * (f64)WINDOW.framePercent / 100.0 * (f64)OPENECS_FRAME_RATE_MARGIN;
    WINDOW.frameNanoseconds = WINDOW.framePercent == 0 ? 0 : (u64)((f64)SDL_NS_PER_SECOND / limit);
    WINDOW.lastFrameTicks = nowTicks;
    (void)ECSIProfile_SetStep(ECSIProfileStep_Layout);
    ECSIWindow_Sync();
    bool requested = ECSILayout_IsFrameRequested();
    ECSILayout_Update();
    ECSIWindow_UpdatePopups();

    for (usz i = 0; i < arrlenu(WINDOW.windows); i++)
    {
        ECSIOSWindow *osWindow = WINDOW.windows[i];
        bool needed = requested || osWindow->changed || ECSILayout_RootWantsFrame(ECSIWindow_RootOf(osWindow));

        if (all ? ECSIWindow_IsShown(osWindow) : needed && ECSIWindow_IsVisible(osWindow))
        {
            ECSIWindow_DrawFrame(osWindow, nowTicks);
            osWindow->changed = true;
        }
    }
}

/// @brief Presents the frame of each OS window and popup window that drew one.
/// @brief Draws a frame while the user moves or resizes an OS window. On Windows, the system runs its own loop then, so the main loop waits until
/// the user lets go; SDL sends an expose event with data1 1 from that loop, which an event watch sees at once.
static bool ECSIWindow_WatchLiveResize(void *data, SDL_Event *event)
{
    (void)data;

    if (event->type == SDL_EVENT_WINDOW_EXPOSED && event->window.data1 == 1 && arrlenu(WINDOW.windows) > 0)
    {
        // a message dialog waits in its own loop, and draws only itself over the last frame
        if (WINDOW.dialog != nullptr)
        {
            ECSIWindow_RenderDialog();
        }
        else
        {
            ECSILayout_RequestFrame();
            ECSIWindow_Render(SDL_GetTicksNS());
        }
    }

    return true;
}

static void ECSIWindow_Present(void)
{
    (void)ECSIProfile_SetStep(ECSIProfileStep_Present);
    ECSIWindow_PresentPopups();

    for (usz i = 0; i < arrlenu(WINDOW.windows); i++)
    {
        if (WINDOW.windows[i]->changed && ECSIWindow_IsShown(WINDOW.windows[i]))
        {
            SDL_RenderPresent(WINDOW.windows[i]->renderer);
        }

        WINDOW.windows[i]->changed = false;
    }
}

#pragma endregion Source Only

void ECSIWindow_HoldHint(void)
{
    WINDOW.hintHeld = true;
}

void ECSIWindow_SetHint(const char *hint)
{
    SDL_free(WINDOW.hint);
    WINDOW.hint = hint == nullptr || hint[0] == '\0' ? nullptr : SDL_strdup(hint);
}

void ECSIWindow_SetIcon(const char *path)
{
    SDL_assert(WINDOW.icon == nullptr);
    WINDOW.icon = path == nullptr ? nullptr : SDL_LoadPNG(path);

    if (path != nullptr && WINDOW.icon == nullptr)
    {
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "Cannot read the icon '%s' as a PNG; the windows show the system's default: %s", path, SDL_GetError());
    }

    for (usz i = 0; i < arrlenu(WINDOW.windows); i++)
    {
        ECSIWindow_ApplyIcon(WINDOW.windows[i]);
    }
}

SHUResult ECSIWindow_Initialize(const char *title)
{
    SDL_assert(title != nullptr);

    for (usz i = 0; i < SDL_arraysize(OPENECS_WINDOW_SETTINGS); i++)
    {
        ECSSettingDesc desc = OPENECS_WINDOW_SETTINGS[i];
        desc.Changed = SDL_strcmp(desc.name, "ecs.font") == 0 ? ECSIWindow_FontChanged : ECSIWindow_SettingsChanged;
        SHU_ReturnResult(ECSISettings_DeclareCore(&desc));
    }

    ECSIWindow_ReadSettings();

    SHU_ReturnResult(ECSIWindow_Open(title), ECSIWindow_Terminate(););

    // the theme gives the colours their values; it is applied once SDL has started, which tells the system's theme.
    // Its choices are "system" and every theme of the settings files, so a theme that the user's file adds is chosen as the core's are
    const char **themes = nullptr;
    arrput(themes, "system");
    ECSISettings_ThemeNames(&themes);
    arrput(themes, nullptr);
    const ECSSettingDesc theme = {
        .name = "ecs.theme",
        .type = ECSSettingType_Choice,
        .description = "UI colour theme, or follow OS dark/light preference",
        .choices = themes,
        .Changed = ECSIWindow_ApplyTheme,
    };
    SHUResult declared = ECSISettings_DeclareCore(&theme);
    arrfree(themes);

    SHU_ReturnResult(declared, ECSIWindow_Terminate(););

    const ECSSettingDesc vsync = {
        .name = "ecs.vsync",
        .type = ECSSettingType_Integer,
        .description = "VSync rate as a percentage of display refresh (100 = full, 50 = half, 0 = off)",
        .min = 0.0,
        .max = 100.0,
        .Changed = ECSIWindow_ReadVsync,
    };

    SHU_ReturnResult(ECSISettings_DeclareCore(&vsync), ECSIWindow_Terminate(););
    ECSIWindow_ReadVsync(nullptr);
    ECSILayout_SetForget(ECSIWindow_Forget);
    ECSIPopups_SetRelease(ECSIWindow_ReleasePopup);
    SDL_AddEventWatch(ECSIWindow_WatchLiveResize, nullptr);
    return SHUResult_Ok;
}

void ECSIWindow_Terminate(void)
{
    ECSIWindow_ForgetPixels();
    SDL_RemoveEventWatch(ECSIWindow_WatchLiveResize, nullptr);
    ECSILayout_SetForget(nullptr);
    ECSIPopups_SetRelease(nullptr);

    // pop-out windows close before the main window
    while (arrlenu(WINDOW.windows) > 0)
    {
        ECSIWindow_CloseOS(arrpop(WINDOW.windows));
    }

    arrfree(WINDOW.windows);

    for (usz i = 0; i < arrlenu(WINDOW.menus); i++)
    {
        arrfree(WINDOW.menus[i].tops);
    }

    arrfree(WINDOW.menus);

    ECSIWindow_CloseFont();

    if (TTF_WasInit() > 0)
    {
        TTF_Quit();
    }

    SDL_free(WINDOW.title);
    SDL_free(WINDOW.hint);
    SDL_DestroySurface(WINDOW.icon);
    ECSIWindow_FreeTitleItems();
    arrfree(WINDOW.titleItems);
    shfree(WINDOW.textWidths);

    // the GPU device outlives the OS windows, as the plugins may still hold its objects
    ECSIGpu gpu = WINDOW.gpu;
    bool hintHeld = WINDOW.hintHeld;
    SDL_zero(WINDOW);
    WINDOW.gpu = gpu;
    WINDOW.hintHeld = hintHeld;
}

void *ECSGpu_GetDevice(void)
{
    ECSILog_CheckMainThread(nullptr);

    return WINDOW.gpu.device;
}

void ECSIWindow_DestroyDevice(void)
{
    if (WINDOW.gpu.owner != nullptr)
    {
        SDL_DestroyRenderer(WINDOW.gpu.owner);
    }

    SDL_zero(WINDOW.gpu);
}

SDL_Window *ECSIWindow_GetMain(void)
{
    return arrlenu(WINDOW.windows) > 0 ? WINDOW.windows[0]->window : nullptr;
}

/// @brief Finds the OS window of the current workspace with a number: 1 for the main window, then the pop-out windows in the order of ECSILayout_GetRoots.
static ECSIOSWindow *ECSIWindow_FindByNumber(usz number)
{
    usz count = 0;
    ECSIRoot *const *roots = ECSILayout_GetRoots(&count);
    return number >= 1 && number <= count ? ECSIWindow_FindByRoot(roots[number - 1]) : nullptr;
}

bool ECSIWindow_GetIconSize(usz number, i32 *retWidth, i32 *retHeight)
{
    ECSIWindow_Sync();
    ECSIOSWindow *osWindow = ECSIWindow_FindByNumber(number);
    SDL_Surface *icon = osWindow == nullptr || !osWindow->iconGiven ? nullptr : WINDOW.icon;
    *retWidth = icon == nullptr ? 0 : icon->w;
    *retHeight = icon == nullptr ? 0 : icon->h;
    return icon != nullptr;
}

SDL_Window *ECSIWindow_Get(usz number)
{
    // the windows are synced first, so a root made since the last frame has its window
    ECSIWindow_Sync();
    ECSIOSWindow *osWindow = ECSIWindow_FindByNumber(number);
    return osWindow == nullptr ? nullptr : osWindow->window;
}

usz ECSIWindow_NumberOf(ECSPanel panel)
{
    usz count = 0;
    ECSIRoot *const *roots = ECSILayout_GetRoots(&count);
    ECSIRoot *root = ECSILayout_RootOf(panel);

    for (usz i = 0; root != nullptr && i < count; i++)
    {
        if (roots[i] == root)
        {
            return i + 1;
        }
    }

    return 0;
}

SDL_Window *ECSIWindow_GetPanelWindow(ECSPanel panel)
{
    ECSIOSWindow *osWindow = ECSIWindow_FindByRoot(ECSILayout_RootOf(panel));
    return osWindow != nullptr ? osWindow->window : ECSIWindow_GetMain();
}

ECSIRoot *ECSIWindow_GetRoot(SDL_WindowID id, bool *retMain)
{
    ECSIOSWindow *osWindow = ECSIWindow_FindByID(id);

    if (retMain != nullptr)
    {
        *retMain = osWindow == nullptr || osWindow->rootID == 0;
    }

    return ECSIWindow_RootOf(osWindow);
}

void ECSIWindow_Focused(SDL_WindowID id)
{
    ECSIOSWindow *osWindow = ECSIWindow_FindByID(id);

    if (osWindow != nullptr)
    {
        osWindow->raised = ++WINDOW.raises;
    }
}

void ECSIWindow_SetEventWindow(SDL_WindowID id)
{
    WINDOW.eventWindow = ECSIWindow_FindByID(id);
    WINDOW.eventPopup = nullptr;

    // an SDL popup window's events go to its popup, with positions in it
    usz count = 0;
    ECSPopup *popups = ECSIPopups_GetOpen(&count);

    for (usz i = 0; i < count; i++)
    {
        ECSIPopupView *view = popups[i]->view;

        if (view != nullptr && view->window != nullptr && SDL_GetWindowID(view->window) == id)
        {
            WINDOW.eventPopup = popups[i];
        }
    }
}

void ECSIWindow_EventToWindow(f32 *x, f32 *y)
{
    SDL_assert(x != nullptr);
    SDL_assert(y != nullptr);

    ECSPopup popup = WINDOW.eventPopup;

    if (popup == nullptr || popup->view == nullptr)
    {
        return;
    }

    // an SDL popup window's events are in its positions, and its place is in its OS window, which takes the point
    ECSIPopupView *view = popup->view;
    *x += view->rect.x;
    *y += view->rect.y;

    for (usz i = 0; i < arrlenu(WINDOW.windows); i++)
    {
        if (WINDOW.windows[i]->rootID == view->rootID)
        {
            WINDOW.eventWindow = WINDOW.windows[i];
        }
    }
}

void ECSIWindow_SetPointer(f32 x, f32 y)
{
    WINDOW.pointerX = x;
    WINDOW.pointerY = y;
    WINDOW.pointerWindow = WINDOW.eventWindow;
}

bool ECSIWindow_GetPointer(f32 *retX, f32 *retY)
{
    SDL_assert(retX != nullptr && retY != nullptr);

    *retX = WINDOW.pointerX;
    *retY = WINDOW.pointerY;
    return WINDOW.pointerWindow != nullptr;
}

SHUResult ECSIWindow_LockPointer(ECSPanel panel)
{
    SDL_assert(panel != nullptr);

    ECSIOSWindow *osWindow = ECSIWindow_FindByRoot(ECSILayout_RootOf(panel));

    // without a mouse, as in a test, which sends the pointer's events itself, the system may have no pointer to lock
    bool mouse = SDL_HasMouse();

    // SDL would lock it later, once the pointer comes over the window
    if (osWindow == nullptr || (mouse && (SDL_GetMouseFocus() != osWindow->window || SDL_GetKeyboardFocus() != osWindow->window)))
    {
        return SHUResult_Err;
    }

    if (!SDL_SetWindowRelativeMouseMode(osWindow->window, true) && mouse)
    {
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "The pointer cannot be locked: %s", SDL_GetError());
        return SHUResult_ErrInternal;
    }

    if (WINDOW.pointerWindow != osWindow)
    {
        WINDOW.pointerX = panel->x + panel->width / 2.0f;
        WINDOW.pointerY = panel->y + panel->height / 2.0f;
        WINDOW.pointerWindow = osWindow;
    }

    WINDOW.lockWindow = osWindow;
    ECSIWindow_PointerLeave();
    return SHUResult_Ok;
}

void ECSIWindow_UnlockPointer(void)
{
    ECSIOSWindow *osWindow = WINDOW.lockWindow;

    if (osWindow == nullptr)
    {
        return;
    }

    WINDOW.lockWindow = nullptr;

    // SDL shows the pointer where the moves would have taken it, so it is told where it stays. When the window lost the keyboard, SDL has shown it already
    if (SDL_GetWindowRelativeMouseMode(osWindow->window) && SDL_GetKeyboardFocus() == osWindow->window)
    {
        SDL_WarpMouseInWindow(osWindow->window, WINDOW.pointerX, WINDOW.pointerY);
    }

    (void)SDL_SetWindowRelativeMouseMode(osWindow->window, false);
}

bool ECSIWindow_IsPointerLocked(ECSPanel panel)
{
    SDL_assert(panel != nullptr);

    return WINDOW.lockWindow != nullptr && WINDOW.lockWindow == ECSIWindow_FindByRoot(ECSILayout_RootOf(panel));
}

ECSPopup ECSIWindow_PopupAt(f32 x, f32 y, f32 *retX, f32 *retY)
{
    SDL_assert(retX != nullptr);
    SDL_assert(retY != nullptr);

    *retX = x;
    *retY = y;

    if (WINDOW.eventPopup != nullptr)
    {
        return WINDOW.eventPopup;
    }

    // the newest popup drawn inside the event window that holds the point; a tooltip takes no events, as SDL's tooltip windows take none
    usz count = 0;
    ECSPopup *popups = ECSIPopups_GetOpen(&count);

    for (usz i = count; i > 0; i--)
    {
        ECSIPopupView *view = popups[i - 1]->view;

        if (view != nullptr && view->window == nullptr && popups[i - 1]->desc.type != ECSPopupType_Tooltip && WINDOW.eventWindow != nullptr &&
            view->rootID == WINDOW.eventWindow->rootID && ECSILayout_Contains(view->rect, x, y))
        {
            *retX = x - view->rect.x;
            *retY = y - view->rect.y;
            return popups[i - 1];
        }
    }

    return nullptr;
}

void ECSIWindow_ToPopup(ECSPopup popup, f32 x, f32 y, f32 *retX, f32 *retY)
{
    SDL_assert(popup != nullptr);
    SDL_assert(retX != nullptr);
    SDL_assert(retY != nullptr);

    // an SDL popup window's own events are in its positions already
    ECSIPopupView *view = popup->view;
    bool inside = view != nullptr && view->window == nullptr && popup != WINDOW.eventPopup;
    *retX = inside ? x - view->rect.x : x;
    *retY = inside ? y - view->rect.y : y;
}

bool ECSIWindow_PopupRect(ECSPopup popup, SDL_FRect *retRect, usz *retWindow)
{
    SDL_assert(popup != nullptr);
    SDL_assert(retRect != nullptr);
    SDL_assert(retWindow != nullptr);

    ECSIPopupView *view = popup->view;

    if (view == nullptr)
    {
        return false;
    }

    *retRect = view->rect;
    *retWindow = ECSIWindow_NumberOf(popup->panel);
    return true;
}

SDL_Window *ECSIWindow_PopupOSWindow(ECSPopup popup)
{
    SDL_assert(popup != nullptr);

    ECSIPopupView *view = popup->view;
    return view != nullptr ? view->window : nullptr;
}

SDL_Window *ECSIWindow_PopupWindowAt(SDL_Window *window, f32 x, f32 y, SDL_FRect *retRect)
{
    SDL_assert(retRect != nullptr);

    usz count = 0;
    ECSPopup *popups = ECSIPopups_GetOpen(&count);

    // the newest popup on top
    for (usz i = count; i > 0; i--)
    {
        ECSIPopupView *view = popups[i - 1]->view;

        if (view != nullptr && view->window != nullptr && SDL_GetWindowParent(view->window) == window &&
            (SDL_GetWindowFlags(view->window) & SDL_WINDOW_HIDDEN) == 0 &&
            ECSILayout_Contains(view->rect, x, y))
        {
            *retRect = view->rect;
            return view->window;
        }
    }

    return nullptr;
}

ECSPanel ECSIWindow_PanelAt(f32 x, f32 y, f32 *retX, f32 *retY)
{
    SDL_assert(retX != nullptr);
    SDL_assert(retY != nullptr);

    ECSIOSWindow *osWindow = ECSIWindow_FindAt(x, y, retX, retY);
    return ECSILayout_PanelAt(ECSIWindow_RootOf(osWindow), *retX, *retY);
}

/// @brief Gets the milliseconds until a time, rounded up; 0 once it has come.
static i32 ECSIWindow_MillisecondsUntil(u64 ticks)
{
    u64 now = SDL_GetTicksNS();
    return now >= ticks ? 0 : (i32)((ticks - now + SDL_NS_PER_MS - 1) / SDL_NS_PER_MS);
}

i32 ECSIWindow_GetFrameWait(void)
{
    // a panel waiting to land wakes the loop when its wait ends
    if (WINDOW.pending.panel != nullptr)
    {
        return ECSIWindow_MillisecondsUntil(WINDOW.pending.until);
    }

    // a tooltip shows once the pointer stayed on its part of the title bar
    if (WINDOW.hover.window != nullptr && WINDOW.hover.item >= 0 && !WINDOW.hover.due)
    {
        i32 wait = ECSIWindow_MillisecondsUntil(WINDOW.hover.since + OPENECS_TOOLTIP_DELAY);

        if (wait == 0)
        {
            WINDOW.hover.due = true;
            ECSILayout_RequestFrame();
        }
        else if (!ECSILayout_WantsFrame() && !ECSIPopups_WantsFrame())
        {
            return wait;
        }
    }

    // windows that cannot be seen are not drawn; showing one again asks for a frame. A sliding hint asks for the next frame
    bool visible = false;
    bool sliding = false;

    for (usz i = 0; i < arrlenu(WINDOW.windows); i++)
    {
        visible = visible || (SDL_GetWindowFlags(WINDOW.windows[i]->window) & (SDL_WINDOW_HIDDEN | SDL_WINDOW_MINIMIZED | SDL_WINDOW_OCCLUDED)) == 0;
        sliding = sliding || WINDOW.windows[i]->hintSlides;
    }

    WINDOW.hintSince = sliding ? WINDOW.hintSince : 0;

    if (sliding)
    {
        ECSILayout_RequestFrame();
    }

    if (!visible || (!ECSILayout_WantsFrame() && !ECSIPopups_WantsFrame()))
    {
        return -1;
    }

    return ECSIWindow_MillisecondsUntil(WINDOW.lastFrameTicks + WINDOW.frameNanoseconds);
}

void ECSIWindow_Render(u64 nowTicks)
{
    // a panel that no other OS window took pops out
    if (WINDOW.pending.panel != nullptr && nowTicks >= WINDOW.pending.until)
    {
        ECSILayout_Drop(WINDOW.pending.panel, WINDOW.pending.group, &WINDOW.pending.drop);
        WINDOW.pending.panel = nullptr;
    }

    ECSIWindow_DrawFrames(nowTicks, false);
    ECSIWindow_Present();
}

/// @brief Draws a frame and reads what an OS window shows, before it is presented, because presenting may discard it. Present it after.
/// @return The picture, to destroy with SDL_DestroySurface, or nullptr if there is no such window or it cannot be read.
static SDL_Surface *ECSIWindow_ReadFrame(usz number, f32 *retScale)
{
    ECSIWindow_DrawFrames(SDL_GetTicksNS(), true);
    ECSIOSWindow *osWindow = ECSIWindow_FindByNumber(number);

    if (retScale != nullptr)
    {
        *retScale = osWindow == nullptr ? 1.0f : SDL_GetWindowPixelDensity(osWindow->window);
    }

    return osWindow == nullptr ? nullptr : SDL_RenderReadPixels(osWindow->renderer, nullptr);
}

SHUResult ECSIWindow_Screenshot(const char *path, usz number)
{
    SDL_assert(path != nullptr);

    SDL_Surface *picture = ECSIWindow_ReadFrame(number, nullptr);
    bool saved = picture != nullptr && SDL_SavePNG(picture, path);

    if (!saved)
    {
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "Cannot save a screenshot of window %zu to '%s': %s", number, path, SDL_GetError());
    }

    SDL_DestroySurface(picture);
    ECSIWindow_Present();
    return saved ? SHUResult_Ok : SHUResult_ErrFile;
}

/// @brief Reads a pixel of the newest popup that is a window of its own, a child of an OS window, and covers a point of it, as the user sees it
/// above the OS window; a popup drawn inside the OS window is in the OS window's frame already.
/// @return false when no such popup covers the point.
static bool ECSIWindow_ReadPopupPixel(usz number, f32 x, f32 y, Uint8 *retRed, Uint8 *retGreen, Uint8 *retBlue, Uint8 *retAlpha)
{
    usz count = 0;
    ECSPopup *popups = ECSIPopups_GetOpen(&count);

    for (usz i = count; i > 0; i--)
    {
        ECSPopup popup = popups[i - 1];
        const ECSIPopupView *view = popup->view;

        if (view != nullptr && view->window != nullptr && popup->pixels != nullptr && ECSIWindow_NumberOf(popup->panel) == number && x >= view->rect.x &&
            y >= view->rect.y && x < view->rect.x + view->rect.w && y < view->rect.y + view->rect.h)
        {
            f32 scale = view->rect.w > 0.0f ? (f32)popup->pixels->w / view->rect.w : 1.0f;
            return SDL_ReadSurfacePixel(popup->pixels, (int)((x - view->rect.x) * scale), (int)((y - view->rect.y) * scale), retRed, retGreen, retBlue, retAlpha);
        }
    }

    return false;
}

// the frame that test.pixel read last, kept while the test does nothing else, since drawing and reading a whole window for each
// pixel makes a test that looks at many pixels take minutes
static struct
{
    SDL_Surface *picture;
    usz number;
    f32 scale;
} WINDOW_PIXELS;

void ECSIWindow_ForgetPixels(void)
{
    SDL_DestroySurface(WINDOW_PIXELS.picture);
    WINDOW_PIXELS.picture = nullptr;
}

SHUResult ECSIWindow_ReadPixel(usz number, f32 x, f32 y, ECSColor *retColor)
{
    SDL_assert(retColor != nullptr);

    if (WINDOW_PIXELS.picture == nullptr || WINDOW_PIXELS.number != number)
    {
        ECSIWindow_ForgetPixels();
        WINDOW_PIXELS.picture = ECSIWindow_ReadFrame(number, &WINDOW_PIXELS.scale);
        WINDOW_PIXELS.number = number;
        ECSIWindow_Present();
    }

    f32 scale = WINDOW_PIXELS.scale;
    SDL_Surface *picture = WINDOW_PIXELS.picture;
    Uint8 red = 0;
    Uint8 green = 0;
    Uint8 blue = 0;
    Uint8 alpha = 0;
    // a popup of its own covers the OS window where it shows
    bool read = picture != nullptr && (ECSIWindow_ReadPopupPixel(number, x, y, &red, &green, &blue, &alpha) ||
                                       SDL_ReadSurfacePixel(picture, (int)(x * scale), (int)(y * scale), &red, &green, &blue, &alpha));
    *retColor = ((ECSColor)alpha << 24) | ((ECSColor)red << 16) | ((ECSColor)green << 8) | blue;

    if (!read)
    {
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "Cannot read the pixel at %g, %g of window %zu: %s", (double)x, (double)y, number, SDL_GetError());
    }

    return read ? SHUResult_Ok : SHUResult_ErrBadData;
}

void ECSIWindow_SetTitleItems(const ECSITitleItem *items, usz count)
{
    SDL_assert(items != nullptr || count == 0);

    bool same = count == arrlenu(WINDOW.titleItems);

    for (usz i = 0; same && i < count; i++)
    {
        const ECSITitleItem *old = &WINDOW.titleItems[i];
        same = old->kind == items[i].kind && old->on == items[i].on && old->enabled == items[i].enabled && SDL_strcmp(old->label, items[i].label) == 0 &&
               old->right == items[i].right && old->field == items[i].field && old->width == items[i].width && (old->keys == nullptr) == (items[i].keys == nullptr) &&
               (old->keys == nullptr || SDL_strcmp(old->keys, items[i].keys) == 0);
    }

    if (same)
    {
        return;
    }

    ECSIWindow_FreeTitleItems();

    for (usz i = 0; i < count; i++)
    {
        ECSITitleItem item = items[i];
        item.label = SDL_strdup(item.label);
        item.keys = item.keys != nullptr ? SDL_strdup(item.keys) : nullptr;

        if (item.label != nullptr)
        {
            arrput(WINDOW.titleItems, item);
        }
    }

    ECSILayout_RequestFrame();
}

bool ECSIWindow_TitleItemAt(f32 x, f32 y, ECSIDrawnTitleItem *retItem)
{
    SDL_assert(retItem != nullptr);

    const ECSIOSWindow *osWindow = WINDOW.eventWindow;

    if (!WINDOW.titleBar || osWindow == nullptr || y < 0.0f || y >= WINDOW.titleBarHeight)
    {
        return false;
    }

    // a part takes the whole height of the bar, so a click above or below its highlight still hits it; the name is a label, and the window buttons are the window's
    for (usz i = 0; i < arrlenu(osWindow->titleItems); i++)
    {
        const SDL_FRect *rect = &osWindow->titleItems[i].rect;
        ECSITitleKind kind = osWindow->titleItems[i].kind;

        if (kind != ECSITitleKind_Name && kind != ECSITitleKind_Window && x >= rect->x && x < rect->x + rect->w)
        {
            *retItem = osWindow->titleItems[i];
            return true;
        }
    }

    return false;
}

bool ECSIWindow_GetDueTooltip(ECSIDrawnTitleItem *retItem)
{
    SDL_assert(retItem != nullptr);

    const ECSIOSWindow *osWindow = WINDOW.hover.window;

    if (osWindow == nullptr || !WINDOW.hover.due || WINDOW.hover.hidden || WINDOW.hover.item < 0 || (usz)WINDOW.hover.item >= arrlenu(osWindow->titleItems))
    {
        return false;
    }

    *retItem = osWindow->titleItems[WINDOW.hover.item];
    return true;
}

/// @brief Finds the first group's shown panel, for ECSIWindow_ShownPanelOf. userData is where the panel goes.
static void ECSIWindow_FindShownPanel(ECSINode *group, void *userData)
{
    ECSPanel *found = userData;

    if (*found == nullptr && arrlenu(group->panels) > 0 && group->panels[group->shown]->visible)
    {
        *found = group->panels[group->shown];
    }
}

/// @brief Gives a shown panel of an OS window, which a tooltip of the core's in it goes with: the focused one, or the first group's.
/// @return The panel, or nullptr if the window shows none.
static ECSPanel ECSIWindow_ShownPanelOf(ECSIOSWindow *osWindow)
{
    ECSIRoot *root = osWindow != nullptr ? ECSIWindow_RootOf(osWindow) : nullptr;
    ECSPanel focus = ECSILayout_GetFocus();
    ECSPanel panel = focus != nullptr && root != nullptr && ECSILayout_RootOf(focus) == root && focus->visible ? focus : nullptr;

    if (root != nullptr && panel == nullptr)
    {
        ECSILayout_ForEachGroup(root, ECSIWindow_FindShownPanel, &panel);
    }

    return panel;
}

bool ECSIWindow_GetTooltipPlace(ECSPanel *retPanel, f32 *retX, f32 *retY, f32 *retHeight)
{
    SDL_assert(retPanel != nullptr && retX != nullptr && retY != nullptr && retHeight != nullptr);

    ECSIDrawnTitleItem item = {0};
    ECSPanel panel = ECSIWindow_GetDueTooltip(&item) ? ECSIWindow_ShownPanelOf(WINDOW.hover.window) : nullptr;

    if (panel == nullptr)
    {
        return false;
    }

    *retPanel = panel;
    *retX = item.rect.x - panel->x;
    *retY = item.rect.y - panel->y;
    *retHeight = item.rect.h + ECSIWindow_Px(2.0f);
    return true;
}

void ECSIWindow_MeasureTooltip(const char *text, const char *keys, f32 *retWidth, f32 *retHeight)
{
    SDL_assert(retWidth != nullptr && retHeight != nullptr);

    int textWidth = 0;
    int textHeight = 0;
    int keysWidth = 0;
    int keysHeight = 0;

    if (text != nullptr)
    {
        TTF_GetStringSizeWrapped(WINDOW.font, text, 0, (int)ECSIWindow_Px(OPENECS_TOOLTIP_WIDTH), &textWidth, &textHeight);
    }

    if (keys != nullptr)
    {
        TTF_GetStringSize(WINDOW.font, keys, 0, &keysWidth, &keysHeight);
    }

    f32 gap = text != nullptr && keys != nullptr ? ECSIWindow_Px(2.0f) : 0.0f;
    f32 scale = ECSIPanels_GetScale();
    *retWidth = ((f32)SDL_max(textWidth, keysWidth) + 2.0f * ECSIWindow_Px(OPENECS_MENU_PADDING)) / scale;
    *retHeight = ((f32)(textHeight + keysHeight) + gap + 2.0f * ECSIWindow_Px(4.0f)) / scale;
}

/// @brief Gives a colour of the core's interface, as a text takes it.
static SDL_Color ECSIWindow_Color(ECSIColor color)
{
    Clay_Color clay = WINDOW.colors[color];
    return (SDL_Color){(Uint8)clay.r, (Uint8)clay.g, (Uint8)clay.b, (Uint8)clay.a};
}

/// @brief Draws a text into pixels, at a place, blended over what is there.
static void ECSIWindow_DrawTextInto(SDL_Surface *pixels, const char *text, ECSIColor color, int wrap, int x, int y)
{
    SDL_Surface *drawn = TTF_RenderText_Blended_Wrapped(WINDOW.font, text, 0, ECSIWindow_Color(color), wrap);

    if (drawn != nullptr)
    {
        SDL_SetSurfaceBlendMode(drawn, SDL_BLENDMODE_BLEND);
        SDL_BlitSurface(drawn, nullptr, pixels, &(SDL_Rect){x, y, drawn->w, drawn->h});
        SDL_DestroySurface(drawn);
    }
}

/// @brief Rounds the corners of opaque pixels: what lies outside a corner's arc goes, the arc's edge is smoothed, and the frame follows the arc.
/// The pixels' alpha is premultiplied afterwards, as a popup's are.
static void ECSIWindow_RoundCorners(SDL_Surface *pixels, f32 radius, SDL_Color frame)
{
    i32 size = (i32)SDL_ceilf(radius);

    for (i32 y = 0; y < pixels->h; y++)
    {
        Uint32 *row = (Uint32 *)((Uint8 *)pixels->pixels + (usz)y * (usz)pixels->pitch);

        for (i32 x = 0; x < pixels->w; x++)
        {
            // the distance from the centre of the corner's arc, for a pixel in a corner's square
            f32 fromX = x < size ? radius - ((f32)x + 0.5f) : x >= pixels->w - size ? ((f32)x + 0.5f) - ((f32)pixels->w - radius)
                                                                                    : 0.0f;
            f32 fromY = y < size ? radius - ((f32)y + 0.5f) : y >= pixels->h - size ? ((f32)y + 0.5f) - ((f32)pixels->h - radius)
                                                                                    : 0.0f;

            if (fromX <= 0.0f || fromY <= 0.0f)
            {
                continue;
            }

            f32 distance = SDL_sqrtf(fromX * fromX + fromY * fromY);
            f32 cover = SDL_clamp(radius - distance + 0.5f, 0.0f, 1.0f);
            Uint32 pixel = distance > radius - 1.5f ? ((Uint32)frame.r << 16) | ((Uint32)frame.g << 8) | frame.b : row[x] & 0xFFFFFFu;
            Uint32 alpha = (Uint32)(cover * 255.0f + 0.5f);
            Uint32 red = ((pixel >> 16) & 0xFFu) * alpha / 255u;
            Uint32 green = ((pixel >> 8) & 0xFFu) * alpha / 255u;
            Uint32 blue = (pixel & 0xFFu) * alpha / 255u;
            row[x] = (alpha << 24) | (red << 16) | (green << 8) | blue;
        }
    }
}

void ECSIWindow_DrawTooltip(ECSSurface *surface, const char *text, const char *keys)
{
    SDL_assert(surface != nullptr && surface->type == ECSSurfaceType_Pixels);

    SDL_Surface *pixels = SDL_CreateSurfaceFrom(surface->width, surface->height, SDL_PIXELFORMAT_ARGB8888, surface->pixels.data, surface->pitch);

    if (pixels == nullptr)
    {
        return;
    }

    // a frame, a line wide, around the overlay's colour, as the core's menus have; the texts are drawn over them, so the pixels stay opaque
    SDL_Color frame = ECSIWindow_Color(ECSIColor_Frame);
    SDL_Color overlay = ECSIWindow_Color(ECSIColor_Overlay);
    SDL_FillSurfaceRect(pixels, nullptr, SDL_MapSurfaceRGB(pixels, frame.r, frame.g, frame.b));
    SDL_FillSurfaceRect(pixels, &(SDL_Rect){1, 1, pixels->w - 2, pixels->h - 2}, SDL_MapSurfaceRGB(pixels, overlay.r, overlay.g, overlay.b));

    int x = (int)ECSIWindow_Px(OPENECS_MENU_PADDING);
    int y = (int)ECSIWindow_Px(4.0f);
    int wrap = (int)ECSIWindow_Px(OPENECS_TOOLTIP_WIDTH);

    if (text != nullptr)
    {
        int width = 0;
        int height = 0;
        TTF_GetStringSizeWrapped(WINDOW.font, text, 0, wrap, &width, &height);
        ECSIWindow_DrawTextInto(pixels, text, ECSIColor_Text, wrap, x, y);
        y += height + (int)ECSIWindow_Px(2.0f);
    }

    if (keys != nullptr)
    {
        ECSIWindow_DrawTextInto(pixels, keys, ECSIColor_TextDim, 0, x, y);
    }

    ECSIWindow_RoundCorners(pixels, ECSIWindow_Px(4.0f), frame);
    SDL_DestroySurface(pixels);
}

const ECSIDrawnTitleItem *ECSIWindow_GetTitleBar(usz number, usz *retCount)
{
    SDL_assert(retCount != nullptr);

    // the parts are placed when a frame is drawn
    ECSIWindow_DrawFrames(SDL_GetTicksNS(), true);
    ECSIWindow_Present();
    ECSIOSWindow *osWindow = ECSIWindow_FindByNumber(number);
    *retCount = osWindow != nullptr && WINDOW.titleBar ? arrlenu(osWindow->titleItems) : 0;
    return *retCount > 0 ? osWindow->titleItems : nullptr;
}

void ECSPanel_GetPlace(ECSPanel panel, ECSPanelPlace *retPlace)
{
    ECSILog_CheckMainThread();
    ECSILog_Check(panel != nullptr && retPlace != nullptr);

    *retPlace = (ECSPanelPlace){0};
    ECSIOSWindow *osWindow = ECSIWindow_FindByRoot(ECSILayout_RootOf(panel));

    if (osWindow != nullptr && panel->visible)
    {
        *retPlace = (ECSPanelPlace){panel->x, panel->y, osWindow->width, osWindow->height};
    }
}

const ECSIDrawnTitleItem *ECSIWindow_GetDrawnTitle(ECSPanel panel, usz *retCount)
{
    SDL_assert(retCount != nullptr);

    ECSIOSWindow *osWindow = panel != nullptr ? ECSIWindow_FindByRoot(ECSILayout_RootOf(panel)) : nullptr;
    osWindow = osWindow != nullptr || arrlenu(WINDOW.windows) == 0 ? osWindow : WINDOW.windows[0];
    *retCount = osWindow != nullptr && WINDOW.titleBar ? arrlenu(osWindow->titleItems) : 0;
    return *retCount > 0 ? osWindow->titleItems : nullptr;
}

bool ECSIWindow_TitleBarAt(f32 x, f32 y)
{
    ECSIOSWindow *osWindow = WINDOW.eventWindow;
    return WINDOW.titleBar && osWindow != nullptr && y < WINDOW.titleBarHeight && x < osWindow->width - 3.0f * ECSIWindow_GetTitleButtonWidth();
}

/// @brief Finds the window button at a place of an OS window's title bar, where its last frame drew it.
/// @return 1 minimize, 2 maximize or restore, 3 close; 0 for none.
static i32 ECSIWindow_WindowButtonAt(const ECSIOSWindow *osWindow, f32 x)
{
    for (usz i = 0; i < arrlenu(osWindow->titleItems); i++)
    {
        const ECSIDrawnTitleItem *item = &osWindow->titleItems[i];

        if (item->kind == ECSITitleKind_Window && x >= item->rect.x && x < item->rect.x + item->rect.w)
        {
            return (i32)item->index;
        }
    }

    return 0;
}

/// @brief Finds the tab at a point of an OS window, as its last frame drew it. Only the tabs of the row at the point count, as those scrolled out of a row reach into the group
/// beside it, and none under the marks at the row's end.
/// @return The tab's place in osWindow->tabs, or -1.
static i64 ECSIWindow_FindTab(const ECSIOSWindow *osWindow, f32 x, f32 y)
{
    const ECSINode *group = ECSIWindow_TabRowGroupAt(osWindow, x, y);

    if (group == nullptr || x >= group->x + group->width - ECSIWindow_GetTabEndWidth(group, ECSIWindow_RootOf(osWindow)))
    {
        return -1;
    }

    for (usz i = 0; i < arrlenu(osWindow->tabs); i++)
    {
        if (osWindow->tabs[i].group == group && ECSIWindow_OnElement(osWindow, CLAY_IDI("Tab", (u32)i), x, y))
        {
            return (i64)i;
        }
    }

    return -1;
}

/// @brief Handles a press of the main button on the title bar: the buttons from the right close, maximize or restore, and minimize the window;
/// the rest of the bar moves the window, which the system does.
/// @return false on the tool's name, a menu, a button or the workspaces' menu, which Menus handles.
static bool ECSIWindow_PressTitle(ECSIOSWindow *osWindow, f32 x, f32 y)
{
    ECSIDrawnTitleItem item = {0};
    WINDOW.hover.hidden = true;
    ECSILayout_RequestFrame();

    // Menus handles the parts of the title bar
    if (ECSIWindow_TitleItemAt(x, y, &item))
    {
        return false;
    }

    i32 button = ECSIWindow_WindowButtonAt(osWindow, x);

    if (button == 3)
    {
        SDL_Event close = {.window = {.type = SDL_EVENT_WINDOW_CLOSE_REQUESTED, .windowID = SDL_GetWindowID(osWindow->window), .timestamp = SDL_GetTicksNS()}};
        SDL_PushEvent(&close);
    }
    else if (button == 2 && (SDL_GetWindowFlags(osWindow->window) & SDL_WINDOW_MAXIMIZED) != 0)
    {
        SDL_RestoreWindow(osWindow->window);
    }
    else if (button == 2)
    {
        SDL_MaximizeWindow(osWindow->window);
    }
    else if (button == 1)
    {
        SDL_MinimizeWindow(osWindow->window);
    }

    return true;
}

bool ECSIWindow_PointerDown(f32 x, f32 y)
{
    ECSIOSWindow *osWindow = WINDOW.eventWindow;

    if (WINDOW.titleBar && y < WINDOW.titleBarHeight)
    {
        return ECSIWindow_PressTitle(osWindow, x, y);
    }

    WINDOW.dragDividerCount = ECSILayout_DividersAt(ECSIWindow_RootOf(osWindow), x, y, WINDOW.dragDividers);
    SDL_zeroa(WINDOW.dragSnaps);
    WINDOW.dragDividerX = 0.0f;
    WINDOW.dragDividerY = 0.0f;

    for (usz i = 0; i < WINDOW.dragDividerCount; i++)
    {
        SDL_FRect gap = ECSILayout_DividerRect(WINDOW.dragDividers[i]);

        if (WINDOW.dragDividers[i].split->vertical)
        {
            WINDOW.dragDividerY = y - (gap.y + gap.h / 2.0f);
        }
        else
        {
            WINDOW.dragDividerX = x - (gap.x + gap.w / 2.0f);
        }
    }

    if (WINDOW.dragDividerCount > 0)
    {
        return true;
    }

    ECSINode *group = ECSIWindow_TabRowGroupAt(osWindow, x, y);
    i64 tab = ECSIWindow_FindTab(osWindow, x, y);

    if (tab >= 0)
    {
        ECSPanel panel = group->panels[osWindow->tabs[tab].index];

        // closing may ask about unsaved work; the tabs of the last frame are not used after it
        if (ECSIWindow_OnElement(osWindow, CLAY_IDI("TabClose", (u32)tab), x, y))
        {
            ECSLayout_Close(panel);
            return true;
        }

        ECSLayout_Focus(panel);

        // a locked panel cannot be dragged, but its tab still shows it
        if (!group->locked)
        {
            ECSIWindow_ArmDrag(panel, x, y);
        }

        return true;
    }

    // the empty part of a tab row drags the whole group
    if (group != nullptr)
    {
        ECSILayout_SetFocus(group->panels[group->shown]);

        if (!group->locked)
        {
            ECSIWindow_ArmDrag(group->panels[group->shown], x, y);
            WINDOW.dragGroup = true;
        }

        return true;
    }

    // a press on a grip focuses its panel, and drags it unless its group is locked; only a right click opens its menu
    if (WINDOW.gripGroup != nullptr && WINDOW.gripWindow == osWindow && ECSIWindow_OnElement(osWindow, CLAY_ID("Grip"), x, y))
    {
        ECSILayout_SetFocus(WINDOW.gripGroup->panels[0]);

        if (!WINDOW.gripGroup->locked)
        {
            ECSIWindow_ArmDrag(WINDOW.gripGroup->panels[0], x, y);
        }

        return true;
    }

    return false;
}

/// @brief Finds where the dragged panel lands with the pointer at a point of the event window, and marks it. A drop that changes nothing is not marked.
static void ECSIWindow_FindDragDrop(f32 x, f32 y)
{
    WINDOW.drop = ECSIWindow_FindDrop(x, y, &WINDOW.dropWindow, &WINDOW.dropRect);
    WINDOW.dropOutside = WINDOW.drop.zone == ECSIZone_PopOut;
    WINDOW.drop = ECSIWindow_DropChanges(&WINDOW.drop) ? WINDOW.drop : (ECSIDrop){0};
    ECSILayout_RequestFrame();
}

/// @brief Finds the button of a card at a point of an OS window, as its last frame drew it. Only the card in the place of the panel at the point counts, as a button wider than its card
/// reaches into the panel beside it.
static const ECSIDrawnCardButton *ECSIWindow_FindCardButton(const ECSIOSWindow *osWindow, f32 x, f32 y)
{
    ECSPanel panel = ECSILayout_PanelAt(ECSIWindow_RootOf(osWindow), x, y);

    for (usz i = 0; panel != nullptr && i < arrlenu(osWindow->cards); i++)
    {
        const ECSIDrawnCardButton *drawn = &osWindow->cards[i];

        if (drawn->panelID == panel->id && ECSIWindow_OnElement(osWindow, ECSIWindow_CardButtonID(drawn->panelID, drawn->index), x, y))
        {
            return drawn;
        }
    }

    return nullptr;
}

/// @brief Notes what is under the pointer in the event window: a part of the title bar, a window button or a card's button. It draws again when that changes.
static void ECSIWindow_Hover(f32 x, f32 y)
{
    ECSIOSWindow *osWindow = WINDOW.eventWindow;
    const ECSIDrawnCardButton *card = osWindow != nullptr && WINDOW.dragPanel == nullptr ? ECSIWindow_FindCardButton(osWindow, x, y) : nullptr;
    u32 cardPanel = card != nullptr ? card->panelID : 0;
    usz cardButton = card != nullptr ? card->index : 0;
    i64 item = -1;
    i32 button = 0;

    if (WINDOW.titleBar && osWindow != nullptr && y >= 0.0f && y < WINDOW.titleBarHeight && WINDOW.dragPanel == nullptr)
    {
        // the name is a label, without a highlight or a tooltip
        for (usz i = 0; i < arrlenu(osWindow->titleItems); i++)
        {
            const ECSIDrawnTitleItem *part = &osWindow->titleItems[i];
            bool over = part->kind != ECSITitleKind_Name && part->kind != ECSITitleKind_Window && x >= part->rect.x && x < part->rect.x + part->rect.w;
            item = over ? (i64)i : item;
        }

        button = ECSIWindow_WindowButtonAt(osWindow, x);
    }

    osWindow = item >= 0 || button > 0 || cardPanel != 0 ? osWindow : nullptr;

    if (osWindow != WINDOW.hover.window || item != WINDOW.hover.item || button != WINDOW.hover.button || cardPanel != WINDOW.hover.cardPanel || cardButton != WINDOW.hover.cardButton)
    {
        ECSILayout_RequestFrame();
        WINDOW.hover.window = osWindow;
        WINDOW.hover.item = item;
        WINDOW.hover.button = button;
        WINDOW.hover.cardPanel = cardPanel;
        WINDOW.hover.cardButton = cardButton;
        WINDOW.hover.since = SDL_GetTicksNS();
        WINDOW.hover.due = false;
        WINDOW.hover.hidden = false;
    }
}

void ECSIWindow_PointerLeave(void)
{
    ECSIWindow_Hover(-1.0f, -1.0f);

    // what is dragged stays marked, also outside the window
    if (!ECSIWindow_IsDragging() && (WINDOW.gripGroup != nullptr || WINDOW.hoverDividerCount > 0))
    {
        WINDOW.gripGroup = nullptr;
        WINDOW.hoverDividerCount = 0;
        ECSILayout_RequestFrame();
    }
}

/// @brief Drags the dragged dividers to the pointer, lining each up with a divider near it, so edges meet, or with equal sizes of its split, and
/// keeps what each lines up with, which is marked.
static void ECSIWindow_DragDividers(f32 x, f32 y)
{
    const ECSIRoot *root = ECSIWindow_RootOf(WINDOW.eventWindow);

    for (usz i = 0; i < WINDOW.dragDividerCount; i++)
    {
        bool across = WINDOW.dragDividers[i].split->vertical;
        f32 middleX = x - WINDOW.dragDividerX;
        f32 middleY = y - WINDOW.dragDividerY;
        f32 snappedX = across ? middleX : ECSILayout_SnapDivider(root, WINDOW.dragDividers, WINDOW.dragDividerCount, false, middleX, &WINDOW.dragSnaps[i]);
        f32 snappedY = across ? ECSILayout_SnapDivider(root, WINDOW.dragDividers, WINDOW.dragDividerCount, true, middleY, &WINDOW.dragSnaps[i]) : middleY;
        ECSILayout_MoveDivider(WINDOW.dragDividers[i].split, WINDOW.dragDividers[i].index, snappedX, snappedY);
    }

    ECSILayout_RequestFrame();
}

/// @brief Shows the pointer's shape over the dividers and while something is dragged, highlights the dividers under the pointer, and drags the
/// dragged ones.
/// @return true if the dividers take the move, so no panel gets it.
static bool ECSIWindow_MoveOverDividers(f32 x, f32 y)
{
    // the pointer shows a divider can be dragged, four ways where splits meet, and while a panel is dragged
    ECSIDivider dividers[2] = {WINDOW.dragDividers[0], WINDOW.dragDividers[1]};
    usz count = WINDOW.dragDividerCount;

    if (count == 0 && WINDOW.dragPanel == nullptr)
    {
        count = ECSILayout_DividersAt(ECSIWindow_RootOf(WINDOW.eventWindow), x, y, dividers);
    }

    // elsewhere, the panel under the pointer chooses its shape (ECSPanel_SetCursor)
    ECSPanel under = count == 0 && !WINDOW.dragging ? ECSILayout_PanelAt(ECSIWindow_RootOf(WINDOW.eventWindow), x, y) : nullptr;
    ECSIPanels_ShowCursor(count == 2         ? ECSCursor_Move
                          : count == 1       ? (dividers[0].split->vertical ? ECSCursor_ResizeY : ECSCursor_ResizeX)
                          : WINDOW.dragging  ? ECSCursor_Move
                          : under != nullptr ? under->cursor
                                             : ECSCursor_Default);

    // the dividers under the pointer, or dragged, are highlighted
    if (count != WINDOW.hoverDividerCount || WINDOW.hoverWindow != WINDOW.eventWindow || SDL_memcmp(dividers, WINDOW.hoverDividers, count * sizeof(ECSIDivider)) != 0)
    {
        SDL_memcpy(WINDOW.hoverDividers, dividers, sizeof(dividers));
        WINDOW.hoverDividerCount = count;
        WINDOW.hoverWindow = WINDOW.eventWindow;
        ECSILayout_RequestFrame();
    }

    if (WINDOW.dragDividerCount > 0)
    {
        ECSIWindow_DragDividers(x, y);
    }

    // a divider takes the move, so the panel it reaches into does not get it
    return count > 0;
}

bool ECSIWindow_PointerMove(f32 x, f32 y)
{
    ECSIWindow_Hover(x, y);

    // a panel released outside its OS window lands where the pointer enters another one
    if (WINDOW.pending.panel != nullptr && WINDOW.eventWindow != WINDOW.pending.from)
    {
        SDL_FRect rect = {0};
        ECSIOSWindow *osWindow = nullptr;
        ECSIDrop drop = ECSIWindow_FindDrop(x, y, &osWindow, &rect);
        ECSILayout_Drop(WINDOW.pending.panel, WINDOW.pending.group, &drop);
        WINDOW.pending.panel = nullptr;
        return true;
    }

    // a press on a tab or grip becomes a drag once the pointer moves far enough
    if (WINDOW.dragPanel != nullptr && !WINDOW.dragging && SDL_fabsf(x - WINDOW.dragStartX) + SDL_fabsf(y - WINDOW.dragStartY) >= WINDOW.dragThreshold)
    {
        WINDOW.dragging = true;
    }

    if (ECSIWindow_MoveOverDividers(x, y))
    {
        return true;
    }

    if (WINDOW.dragPanel != nullptr)
    {
        if (WINDOW.dragging)
        {
            ECSIWindow_FindDragDrop(x, y);
        }

        return true;
    }

    ECSIGripHit hit = {x, y, nullptr};
    ECSILayout_ForEachGroup(ECSIWindow_RootOf(WINDOW.eventWindow), ECSIWindow_HitGrip, &hit);

    // a panel with controls shows its grip under the pointer, so it follows the pointer along the edge
    bool follows = hit.group != nullptr && arrlenu(hit.group->panels[0]->controls) > 0 && x != WINDOW.gripX;

    if (hit.group != WINDOW.gripGroup || WINDOW.gripWindow != WINDOW.eventWindow || follows)
    {
        WINDOW.gripX = x;
        WINDOW.gripGroup = hit.group;
        WINDOW.gripWindow = WINDOW.eventWindow;
        ECSILayout_RequestFrame();
    }

    // the grip is the core's, so the panel below it does not get the move
    return WINDOW.gripGroup != nullptr && ECSIWindow_OnElement(WINDOW.eventWindow, CLAY_ID("Grip"), x, y);
}

void ECSIWindow_PointerUp(void)
{
    // on Wayland, a panel released outside the OS window it was dragged from waits briefly for the pointer to enter another one
    if (WINDOW.dragging && WINDOW.dropOutside && ECSIWindow_OnWayland())
    {
        WINDOW.pending.panel = WINDOW.dragPanel;
        WINDOW.pending.group = WINDOW.dragGroup;
        WINDOW.pending.from = WINDOW.eventWindow;
        WINDOW.pending.drop = WINDOW.drop;
        WINDOW.pending.until = SDL_GetTicksNS() + OPENECS_PENDING_DROP_NANOSECONDS;
    }
    else if (WINDOW.dragging)
    {
        ECSILayout_Drop(WINDOW.dragPanel, WINDOW.dragGroup, &WINDOW.drop);
    }

    ECSIWindow_CancelDrag();
    WINDOW.dragDividerCount = 0;
    ECSIPanels_ShowCursor(ECSCursor_Default);
}

bool ECSIWindow_IsDragging(void)
{
    return WINDOW.dragPanel != nullptr || WINDOW.dragDividerCount > 0;
}

bool ECSIWindow_CancelDrag(void)
{
    bool dragging = WINDOW.dragging;
    WINDOW.dragPanel = nullptr;
    WINDOW.dragGroup = false;
    WINDOW.dragging = false;
    WINDOW.drop = (ECSIDrop){0};
    WINDOW.dropOutside = false;
    if (dragging)
    {
        ECSILayout_RequestFrame();
    }

    return dragging;
}

ECSPanel ECSIWindow_TabAt(f32 x, f32 y)
{
    ECSIOSWindow *osWindow = WINDOW.eventWindow;
    i64 tab = ECSIWindow_FindTab(osWindow, x, y);

    if (tab >= 0)
    {
        return osWindow->tabs[tab].group->panels[osWindow->tabs[tab].index];
    }

    if (WINDOW.gripGroup != nullptr && WINDOW.gripWindow == osWindow && ECSIWindow_OnElement(osWindow, CLAY_ID("Grip"), x, y))
    {
        return WINDOW.gripGroup->panels[0];
    }

    return nullptr;
}

void ECSIWindow_SetCardFunction(ECSICardFunction List)
{
    WINDOW.ListCard = List;
}

const char *ECSIWindow_CardButtonAt(ECSPanel panel, f32 x, f32 y)
{
    SDL_assert(panel != nullptr);

    const ECSIDrawnCardButton *drawn = ECSIWindow_FindCardButton(WINDOW.eventWindow, x, y);
    return drawn != nullptr && drawn->panelID == panel->id ? drawn->button.function : nullptr;
}

bool ECSIWindow_GetCardButton(ECSPanel panel, usz index, ECSICardButton *retButton, SDL_FRect *retRect)
{
    SDL_assert(panel != nullptr && retButton != nullptr && retRect != nullptr);

    ECSIOSWindow *osWindow = panel->visible ? ECSIWindow_FindByRoot(ECSILayout_RootOf(panel)) : nullptr;

    for (usz i = 0; osWindow != nullptr && i < arrlenu(osWindow->cards); i++)
    {
        if (osWindow->cards[i].panelID != panel->id || osWindow->cards[i].index != index)
        {
            continue;
        }

        Clay_SetCurrentContext(osWindow->clay);
        Clay_BoundingBox box = Clay_GetElementData(ECSIWindow_CardButtonID(panel->id, index)).boundingBox;

        // the card cuts off a button wider than its room
        f32 right = SDL_min(box.x + box.width, panel->x + panel->width - (f32)ECSIWindow_Spacing(16));
        *retRect = (SDL_FRect){box.x, box.y, SDL_max(right - box.x, 0.0f), box.height};
        *retButton = osWindow->cards[i].button;
        return true;
    }

    return false;
}

ECSPanel ECSIWindow_TabRowAt(f32 x, f32 y)
{
    ECSINode *group = ECSIWindow_TabRowGroupAt(WINDOW.eventWindow, x, y);
    return group == nullptr ? nullptr : group->panels[group->shown];
}

bool ECSIWindow_WheelTabs(f32 x, f32 y, f32 steps)
{
    ECSINode *group = ECSIWindow_TabRowGroupAt(WINDOW.eventWindow, x, y);

    if (group == nullptr)
    {
        WINDOW.tabWheel = 0.0f;
        return false;
    }

    // a touchpad turns the wheel by parts of a step, which add up to one
    WINDOW.tabWheel += steps;
    i64 step = WINDOW.tabWheel >= 1.0f ? 1 : WINDOW.tabWheel <= -1.0f ? -1
                                                                      : 0;

    if (step == 0)
    {
        return true;
    }

    WINDOW.tabWheel = 0.0f;
    i64 next = SDL_clamp((i64)group->shown + step, 0, (i64)arrlenu(group->panels) - 1);

    if ((usz)next == group->shown)
    {
        return true;
    }

    // the focus goes with the shown panel when the group has it
    if (ECSILayout_GetFocus() == group->panels[group->shown])
    {
        ECSLayout_Focus(group->panels[next]);
    }
    else
    {
        group->shown = (usz)next;
        ECSILayout_RequestFrame();
    }

    return true;
}

void ECSIWindow_ShowMenu(usz level, ECSPanel panel, SDL_FRect anchor, const ECSIMenuRow *rows, usz count)
{
    // a menu that closes or changes closes its submenus too
    for (usz i = level; i < arrlenu(WINDOW.menus); i++)
    {
        arrfree(WINDOW.menus[i].tops);
    }

    arrsetlen(WINDOW.menus, SDL_min(level, arrlenu(WINDOW.menus)));
    ECSILayout_RequestFrame();

    if (count == 0)
    {
        return;
    }

    // a level whose menu had no entries is kept empty, so the levels stay in step with the menus' own
    while (arrlenu(WINDOW.menus) <= level)
    {
        arrput(WINDOW.menus, (ECSIMenuView){0});
    }

    ECSIMenuView *menu = &WINDOW.menus[level];

    // the first menu opens in the OS window of its panel, or of the event that opens it, which a popup's window is not; its submenus open beside it
    if (level == 0)
    {
        ECSIOSWindow *shown = panel != nullptr ? ECSIWindow_FindByRoot(ECSILayout_RootOf(panel)) : WINDOW.eventWindow;
        WINDOW.menuWindow = shown != nullptr ? shown : WINDOW.windows[0];
    }

    f32 windowWidth = WINDOW.menuWindow->width;
    f32 windowHeight = WINDOW.menuWindow->height;

    menu->rows = rows;
    menu->count = count;

    // the menu's size is measured here, so it can be kept inside the OS window
    TTF_Font *font = WINDOW.font;
    f32 width = 0.0f;
    menu->itemHeight = (f32)TTF_GetFontHeight(font) + ECSIWindow_Px(6.0f);

    for (usz i = 0; i < count; i++)
    {
        int labelWidth = 0;
        int placeWidth = 0;
        int keyWidth = 0;
        TTF_GetStringSize(font, rows[i].label, 0, &labelWidth, nullptr);
        TTF_GetStringSize(font, rows[i].keys != nullptr ? rows[i].keys : "", 0, &keyWidth, nullptr);
        // an entry has the padding at both ends, and a gap on each side of the room between its label and its keys; its place has a gap before it
        f32 place = 0.0f;

        if (rows[i].place != nullptr)
        {
            TTF_GetStringSize(font, rows[i].place, 0, &placeWidth, nullptr);
            place = (f32)placeWidth + ECSIWindow_Px(OPENECS_MENU_ITEM_PADDING);
        }

        width = SDL_max(width, (f32)(labelWidth + keyWidth) + place + 4.0f * ECSIWindow_Px(OPENECS_MENU_ITEM_PADDING));
        arrput(menu->tops, menu->contentHeight);
        menu->contentHeight += ECSIWindow_RowHeight(menu, i);
    }

    // a menu longer than its OS window is as tall as the window, and scrolls
    width += 2.0f * ECSIWindow_Px(OPENECS_MENU_PADDING);
    f32 height = SDL_min(menu->contentHeight + 2.0f * ECSIWindow_Px(OPENECS_MENU_PADDING), windowHeight);

    // it opens to the right of its anchor, or to the left if there is no room
    f32 x = anchor.x + anchor.w + width <= windowWidth ? anchor.x + anchor.w : anchor.x - width;
    f32 y = anchor.y - (level == 0 ? 0.0f : ECSIWindow_Px(OPENECS_MENU_PADDING));
    menu->rect = (SDL_FRect){
        SDL_max(0.0f, SDL_min(x, windowWidth - width)),
        SDL_max(0.0f, SDL_min(y, windowHeight - height)),
        width,
        height,
    };
}

/// @brief Gives how high a menu shows its rows, inside its padding.
static f32 ECSIWindow_MenuRoom(const ECSIMenuView *menu)
{
    return menu->rect.h - 2.0f * ECSIWindow_Px(OPENECS_MENU_PADDING);
}

/// @brief Keeps a menu's scroll between its first row and its last.
static void ECSIWindow_ClampMenuScroll(ECSIMenuView *menu)
{
    menu->scroll = SDL_max(0.0f, SDL_min(menu->scroll, menu->contentHeight - ECSIWindow_MenuRoom(menu)));
}

void ECSIWindow_SelectMenuItem(usz level, usz index)
{
    SDL_assert(level < arrlenu(WINDOW.menus));

    ECSIMenuView *menu = &WINDOW.menus[level];
    menu->selected = index;

    // the chosen entry scrolls into view, as keys move it
    if (index < arrlenu(menu->tops))
    {
        f32 top = menu->tops[index];
        f32 bottom = top + ECSIWindow_RowHeight(menu, index);
        menu->scroll = top < menu->scroll ? top : bottom > menu->scroll + ECSIWindow_MenuRoom(menu) ? bottom - ECSIWindow_MenuRoom(menu)
                                                                                                    : menu->scroll;
        ECSIWindow_ClampMenuScroll(menu);
    }

    ECSILayout_RequestFrame();
}

void ECSIWindow_ScrollMenu(usz level, i32 rows)
{
    SDL_assert(level < arrlenu(WINDOW.menus));

    ECSIMenuView *menu = &WINDOW.menus[level];
    menu->scroll += (f32)rows * menu->itemHeight;
    ECSIWindow_ClampMenuScroll(menu);
    ECSILayout_RequestFrame();
}

usz ECSIWindow_GetSelectedMenuItem(usz level)
{
    SDL_assert(level < arrlenu(WINDOW.menus));

    return WINDOW.menus[level].selected;
}

SDL_FRect ECSIWindow_MenuItemRect(usz level, usz index)
{
    SDL_assert(level < arrlenu(WINDOW.menus));

    const ECSIMenuView *menu = &WINDOW.menus[level];
    f32 top = index < arrlenu(menu->tops) ? menu->tops[index] : 0.0f;
    return (SDL_FRect){
        menu->rect.x + ECSIWindow_Px(OPENECS_MENU_PADDING),
        menu->rect.y + ECSIWindow_Px(OPENECS_MENU_PADDING) + top - menu->scroll,
        menu->rect.w - 2.0f * ECSIWindow_Px(OPENECS_MENU_PADDING),
        index < menu->count ? ECSIWindow_RowHeight(menu, index) : menu->itemHeight,
    };
}

void ECSIWindow_MenuRect(usz level, SDL_FRect *retRect, usz *retWindow)
{
    SDL_assert(level < arrlenu(WINDOW.menus));
    SDL_assert(retRect != nullptr);
    SDL_assert(retWindow != nullptr);

    *retRect = WINDOW.menus[level].rect;
    *retWindow = 0;
    usz count = 0;
    ECSIRoot *const *roots = ECSILayout_GetRoots(&count);

    for (usz i = 0; i < count && *retWindow == 0; i++)
    {
        *retWindow = ECSIWindow_FindByRoot(roots[i]) == WINDOW.menuWindow ? i + 1 : 0;
    }
}

SDL_Window *ECSIWindow_GetMenuWindow(void)
{
    return arrlenu(WINDOW.menus) > 0 && WINDOW.menuWindow != nullptr ? WINDOW.menuWindow->window : nullptr;
}

ECSPanel ECSIWindow_MenuPanel(void)
{
    return ECSIWindow_ShownPanelOf(WINDOW.menuWindow);
}

bool ECSIWindow_MenuItemAt(f32 x, f32 y, usz *retLevel, usz *retIndex)
{
    SDL_assert(retLevel != nullptr);
    SDL_assert(retIndex != nullptr);

    // a point in another OS window is on no menu
    if (WINDOW.eventWindow != WINDOW.menuWindow)
    {
        return false;
    }

    // submenus are drawn over their parents, so the deepest is checked first; a row scrolled out of its menu is on none
    for (usz level = arrlenu(WINDOW.menus); level > 0; level--)
    {
        const ECSIMenuView *menu = &WINDOW.menus[level - 1];
        SDL_FRect room = {menu->rect.x, menu->rect.y + ECSIWindow_Px(OPENECS_MENU_PADDING), menu->rect.w, ECSIWindow_MenuRoom(menu)};

        for (usz i = 0; i < menu->count && ECSILayout_Contains(room, x, y); i++)
        {
            SDL_FRect item = ECSIWindow_MenuItemRect(level - 1, i);

            if (ECSILayout_Contains(item, x, y))
            {
                *retLevel = level - 1;
                *retIndex = i;
                return true;
            }
        }
    }

    return false;
}

bool ECSIWindow_MenuContains(f32 x, f32 y)
{
    if (WINDOW.eventWindow != WINDOW.menuWindow)
    {
        return false;
    }

    for (usz level = 0; level < arrlenu(WINDOW.menus); level++)
    {
        if (ECSILayout_Contains(WINDOW.menus[level].rect, x, y))
        {
            return true;
        }
    }

    return false;
}

SDL_WindowID ECSIWindow_ShowDialog(const ECSIDialogView *dialog)
{
    ECSILayout_RequestFrame();
    WINDOW.dialog = dialog;
    WINDOW.dialogWindow = nullptr;

    if (dialog == nullptr)
    {
        return 0;
    }

    // the dialog shows over the OS window of the event that asks, such as a pop-out window's close button, and comes forward
    ECSIOSWindow *osWindow = WINDOW.eventWindow != nullptr && ECSIWindow_IsShown(WINDOW.eventWindow) ? WINDOW.eventWindow : arrlenu(WINDOW.windows) > 0 ? WINDOW.windows[0]
                                                                                                                                                        : nullptr;

    if (osWindow == nullptr)
    {
        WINDOW.dialog = nullptr;
        return 0;
    }

    // the dialog's buttons need the pointer; Input tells the panel that it was locked to once the dialog is answered
    ECSIWindow_UnlockPointer();
    WINDOW.dialogWindow = osWindow;
    SDL_RaiseWindow(osWindow->window);
    return SDL_GetWindowID(osWindow->window);
}

void ECSIWindow_RenderDialog(void)
{
    ECSIOSWindow *osWindow = WINDOW.dialogWindow;

    if (WINDOW.dialog == nullptr || osWindow == nullptr)
    {
        return;
    }

    // the panels show the pixels of their last frame, and the core's interface is laid out again with the dialog over it
    ECSIWindow_ReadSize(osWindow);
    ECSIRoot *root = ECSIWindow_RootOf(osWindow);
    ECSIWindow_Compose(osWindow, root, ECSIWindow_DeclareInterface(osWindow, root));
    SDL_RenderPresent(osWindow->renderer);
}

i32 ECSIWindow_DialogButtonAt(f32 x, f32 y)
{
    for (usz i = 0; WINDOW.dialog != nullptr && WINDOW.dialogWindow != nullptr && i < WINDOW.dialog->count; i++)
    {
        if (ECSIWindow_OnElement(WINDOW.dialogWindow, CLAY_IDI("DialogButton", (u32)i), x, y))
        {
            return (i32)i;
        }
    }

    return -1;
}

const char *ECSIWindow_DialogMessage(void)
{
    return WINDOW.dialog != nullptr && WINDOW.dialogWindow != nullptr ? WINDOW.dialogMessage : nullptr;
}

bool ECSIWindow_DialogButtonRect(usz index, SDL_FRect *retRect)
{
    SDL_assert(retRect != nullptr);

    if (WINDOW.dialog == nullptr || WINDOW.dialogWindow == nullptr || index >= WINDOW.dialog->count)
    {
        return false;
    }

    Clay_SetCurrentContext(WINDOW.dialogWindow->clay);
    Clay_ElementData element = Clay_GetElementData(CLAY_IDI("DialogButton", (u32)index));
    *retRect = (SDL_FRect){element.boundingBox.x, element.boundingBox.y, element.boundingBox.width, element.boundingBox.height};
    return element.found;
}
