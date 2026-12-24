#include "interface/Panels.h"

#include "base/Log.h"
#include "base/Profile.h"
#include "base/Values.h"
#include "runtime/Events.h"
#include "runtime/Plugins.h"
#include "runtime/Services.h"
#include "runtime/Settings.h"

#include "SDL3/SDL.h"
#include "stb/stbSDL3.h"

#pragma region Source Only

/// @brief The rectangle around what a panel's Draw said it changed (5.1).
typedef struct ECSIDrawing
{
    const ECSSurface *surface;
    SDL_Rect area;
    bool changed;
} ECSIDrawing;

static struct
{
    struct
    {
        char *key; // the type's own copy of its name
        ECSIPanelType *value;
    } *types;         // stb_ds hash map; panels point to the types, so each type is allocated on its own
    ECSPanel *closed; // stb_ds array
    u32 nextPanelID;
    ECSIAskFunction Ask; // asks about unsaved work; Input gives it
    ECSIDrawing drawing; // the pixels surface that a panel draws into now
    f32 scale;           // ecs.scale: the pixels of a layout unit of panels and popups
    u32 look;            // grows each time the settings change, so every panel draws again whole
    bool tabsChanged;    // a tab's title or unsaved mark changed, which a frame of the interface shows
    ECSPanel pointer;    // the panel the pointer is over, which gets PointerLeave when it leaves, or nullptr

    SDL_Cursor *cursors[ECSCursor_Count]; // the system's pointer shapes, made when first used
    ECSCursor cursor;                     // the pointer's shape now
} PANELS = {.scale = 1.0f};

/// @brief Gives the system's shape of the pointer for a panel's.
static SDL_SystemCursor ECSIPanels_SystemCursorOf(ECSCursor cursor)
{
    static const SDL_SystemCursor SHAPES[ECSCursor_Count] = {
        SDL_SYSTEM_CURSOR_DEFAULT,
        SDL_SYSTEM_CURSOR_TEXT,
        SDL_SYSTEM_CURSOR_POINTER,
        SDL_SYSTEM_CURSOR_MOVE,
        SDL_SYSTEM_CURSOR_EW_RESIZE,
        SDL_SYSTEM_CURSOR_NS_RESIZE,
        SDL_SYSTEM_CURSOR_CROSSHAIR,
        SDL_SYSTEM_CURSOR_NOT_ALLOWED,
    };

    return SHAPES[cursor];
}

static void ECSIPanelType_Free(ECSIPanelType *type)
{
    for (usz i = 0; i < arrlenu(type->redrawOn); i++)
    {
        SDL_free(type->redrawOn[i]);
    }

    arrfree(type->redrawOn);
    SDL_free((char *)type->desc.name);
    SDL_free((char *)type->desc.title);
    SDL_free((char *)type->desc.open);
    SDL_free((char *)type->desc.category);
    SDL_free(type);
}

static ECSIPanelType *ECSIPanelType_Find(const char *name)
{
    return shget(PANELS.types, name);
}

/// @brief Gives a panel pixels of the size of its rectangle, reusing them when the size did not change.
/// @return false if the pixels cannot be allocated.
static bool ECSIPanel_ResizePixels(ECSPanel panel)
{
    int width = ECSIPanel_ToPixels(panel->width);
    int height = ECSIPanel_ToPixels(panel->height);

    if (panel->pixels != nullptr && panel->pixels->w == width && panel->pixels->h == height)
    {
        return true;
    }

    SDL_DestroySurface(panel->pixels);
    panel->pixels = SDL_CreateSurface(width, height, SDL_PIXELFORMAT_ARGB8888);
    panel->drawn = false;

    if (panel->texture != nullptr)
    {
        SDL_DestroyTexture(panel->texture);
        panel->texture = nullptr;
    }

    if (panel->pixels == nullptr)
    {
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "Cannot create %dx%d pixels: %s", width, height, SDL_GetError());
        return false;
    }

    return true;
}

/// @brief Copies a GPU panel's texture into the texture of a renderer without the device, once the panel's draw is sent: the GPU downloads it, and the renderer uploads it.
static void ECSIPanel_CopyGpuTexture(ECSPanel panel)
{
    SDL_GPUCommandBuffer *commands = SDL_AcquireGPUCommandBuffer(panel->gpuDevice);
    SDL_GPUCopyPass *pass = commands == nullptr ? nullptr : SDL_BeginGPUCopyPass(commands);

    if (pass == nullptr)
    {
        if (commands != nullptr)
        {
            SDL_CancelGPUCommandBuffer(commands);
        }

        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "Cannot copy a GPU panel: %s", SDL_GetError());
        return;
    }

    const SDL_GPUTextureRegion region = {.texture = panel->gpuTexture, .w = (Uint32)panel->gpuWidth, .h = (Uint32)panel->gpuHeight, .d = 1};
    const SDL_GPUTextureTransferInfo destination = {.transfer_buffer = panel->gpuCopy};
    SDL_DownloadFromGPUTexture(pass, &region, &destination);
    SDL_EndGPUCopyPass(pass);

    // the copy waits for the panel's commands, which were sent first, and the pixels are read once it is done
    SDL_GPUFence *fence = SDL_SubmitGPUCommandBufferAndAcquireFence(commands);

    if (fence == nullptr || !SDL_WaitForGPUFences(panel->gpuDevice, true, &fence, 1))
    {
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "Cannot copy a GPU panel: %s", SDL_GetError());
    }
    else
    {
        void *pixels = SDL_MapGPUTransferBuffer(panel->gpuDevice, panel->gpuCopy, false);

        if (pixels != nullptr)
        {
            SDL_UpdateTexture(panel->texture, nullptr, pixels, panel->gpuWidth * 4);
            SDL_UnmapGPUTransferBuffer(panel->gpuDevice, panel->gpuCopy);
        }
    }

    if (fence != nullptr)
    {
        SDL_ReleaseGPUFence(panel->gpuDevice, fence);
    }
}

/// @brief Releases a GPU panel's texture on the device, and the view of it that a renderer made.
static void ECSIPanel_ReleaseGpuTexture(ECSPanel panel)
{
    if (panel->texture != nullptr)
    {
        SDL_DestroyTexture(panel->texture);
        panel->texture = nullptr;
    }

    if (panel->gpuCopy != nullptr)
    {
        SDL_ReleaseGPUTransferBuffer(panel->gpuDevice, panel->gpuCopy);
        panel->gpuCopy = nullptr;
    }

    if (panel->gpuTexture != nullptr)
    {
        SDL_ReleaseGPUTexture(panel->gpuDevice, panel->gpuTexture);
        panel->gpuTexture = nullptr;
        panel->gpuDevice = nullptr;
    }
}

/// @brief Gives a GPU panel a texture of the size of its rectangle on OpenECS's GPU device, and a renderer's view of it.
/// A renderer without a GPU device, as when the GPU cannot present to its window, gets a texture of its own instead, which a copy of the panel's fills after each draw.
/// The texture is kept while its size and device stay, so it moves between OS windows; a new one is drawn before it shows.
/// @return false if there is no GPU device, or the texture cannot be made.
static bool ECSIPanel_ResizeGpuTexture(ECSPanel panel, SDL_Renderer *renderer)
{
    int width = ECSIPanel_ToPixels(panel->width);
    int height = ECSIPanel_ToPixels(panel->height);
    SDL_GPUDevice *shown = SDL_GetGPURendererDevice(renderer);
    SDL_GPUDevice *device = shown != nullptr ? shown : ECSGpu_GetDevice();
    bool copied = shown == nullptr;

    if (device == nullptr)
    {
        ECSIPanel_Fault(panel, "The panel draws with the GPU, but OpenECS has no GPU device here.");
        return false;
    }

    bool kept = panel->gpuTexture != nullptr && panel->gpuDevice == device && panel->gpuWidth == width && panel->gpuHeight == height && (panel->gpuCopy != nullptr) == copied;

    if (kept && panel->texture != nullptr && SDL_GetRendererFromTexture(panel->texture) == renderer)
    {
        return true;
    }

    if (!kept)
    {
        ECSIPanel_ReleaseGpuTexture(panel);

        // ARGB8888 is B8G8R8A8_UNORM on the GPU; the panel draws into it, and the renderers sample it
        const SDL_GPUTextureCreateInfo info = {
            .type = SDL_GPU_TEXTURETYPE_2D,
            .format = SDL_GPU_TEXTUREFORMAT_B8G8R8A8_UNORM,
            .usage = SDL_GPU_TEXTUREUSAGE_COLOR_TARGET | SDL_GPU_TEXTUREUSAGE_SAMPLER,
            .width = (Uint32)width,
            .height = (Uint32)height,
            .layer_count_or_depth = 1,
            .num_levels = 1,
        };

        panel->gpuTexture = SDL_CreateGPUTexture(device, &info);

        if (panel->gpuTexture == nullptr)
        {
            SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "Cannot create a %dx%d GPU texture: %s", width, height, SDL_GetError());
            return false;
        }

        panel->gpuDevice = device;
        panel->gpuWidth = width;
        panel->gpuHeight = height;
        panel->needsDraw = true;

        if (copied)
        {
            const SDL_GPUTransferBufferCreateInfo copyInfo = {.usage = SDL_GPU_TRANSFERBUFFERUSAGE_DOWNLOAD, .size = (Uint32)width * (Uint32)height * 4};
            panel->gpuCopy = SDL_CreateGPUTransferBuffer(device, &copyInfo);

            if (panel->gpuCopy == nullptr)
            {
                SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "Cannot copy a %dx%d GPU texture: %s", width, height, SDL_GetError());
                return false;
            }
        }
    }
    else if (panel->texture != nullptr)
    {
        SDL_DestroyTexture(panel->texture);
        panel->texture = nullptr;
    }

    // a renderer without the device shows a texture of its own, which the next draw fills
    if (copied)
    {
        panel->texture = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING, width, height);

        if (panel->texture == nullptr)
        {
            SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "Cannot create a %dx%d texture: %s", width, height, SDL_GetError());
            return false;
        }

        SDL_SetTextureBlendMode(panel->texture, SDL_BLENDMODE_NONE);
        panel->needsDraw = true;
        return true;
    }

    // the renderer shows the texture without owning it
    SDL_PropertiesID properties = SDL_CreateProperties();
    SDL_SetNumberProperty(properties, SDL_PROP_TEXTURE_CREATE_FORMAT_NUMBER, SDL_PIXELFORMAT_ARGB8888);
    SDL_SetNumberProperty(properties, SDL_PROP_TEXTURE_CREATE_ACCESS_NUMBER, SDL_TEXTUREACCESS_TARGET);
    SDL_SetNumberProperty(properties, SDL_PROP_TEXTURE_CREATE_WIDTH_NUMBER, width);
    SDL_SetNumberProperty(properties, SDL_PROP_TEXTURE_CREATE_HEIGHT_NUMBER, height);
    SDL_SetPointerProperty(properties, SDL_PROP_TEXTURE_CREATE_GPU_TEXTURE_POINTER, panel->gpuTexture);
    panel->texture = properties == 0 ? nullptr : SDL_CreateTextureWithProperties(renderer, properties);
    SDL_DestroyProperties(properties);

    if (panel->texture == nullptr)
    {
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "Cannot show a %dx%d GPU texture: %s", width, height, SDL_GetError());
        return false;
    }

    // panels are opaque
    SDL_SetTextureBlendMode(panel->texture, SDL_BLENDMODE_NONE);
    return true;
}

static void ECSIPanel_DeliverEvent(void *target, const ECSPanelEvent *event)
{
    ECSPanel panel = target;

    if (!panel->closed && panel->fault == nullptr && panel->type != nullptr && panel->type->desc.Event != nullptr)
    {
        ECSICallback callback;
        ECSIPlugin_Enter(&callback, panel->type->plugin, panel, ECSICallbackType_Panel);
        panel->type->desc.Event(panel->state, event);
        (void)ECSIPlugin_Leave(&callback);
    }
}

/// @brief Dragged or dropped data on its way to a panel; a DragOver or Drop event's data points to it.
struct ECSIDropData
{
    ECSPanel panel;
    char *type;
    ECSValue *value; // a nil value if the drag gave none
};

/// @brief Typed text on its way to a panel; a Text event's text points to it.
typedef struct ECSITypedText
{
    ECSPanel panel;
    char text[]; // the text, UTF-8
} ECSITypedText;

/// @brief Delivers a Text event, then frees its copy of the text.
/// @brief Frees typed text that is never delivered.
static void ECSIPanel_FreeText(void *target)
{
    SDL_free(target);
}

static void ECSIPanel_DeliverText(void *target, const ECSPanelEvent *event)
{
    ECSITypedText *typed = target;
    ECSIPanel_DeliverEvent(typed->panel, event);
    SDL_free(typed);
}

/// @brief Frees a panel's list of accepted types.
static void ECSIPanel_ClearAccepts(ECSPanel panel)
{
    for (usz i = 0; i < arrlenu(panel->accepts); i++)
    {
        SDL_free(panel->accepts[i]);
    }

    arrfree(panel->accepts);
}

/// @brief Forgets what a panel's code asked for, as its code failed or goes, and new code asks again: the types of data that it accepts, its controls, typed text, the pointer's lock and
/// its shape.
static void ECSIPanel_ForgetRequests(ECSPanel panel)
{
    ECSIPanel_ClearAccepts(panel);
    arrfree(panel->controls);
    panel->textInput = false;
    panel->pointerLock = false;
    panel->cursor = ECSCursor_Default;

    if (PANELS.pointer == panel)
    {
        ECSIPanels_ShowCursor(panel->cursor);
    }
}

/// @brief Frees a drop's data.
static void ECSIPanel_FreeDrop(void *target)
{
    ECSDropData data = target;
    SDL_free(data->type);
    ECSValue_Destroy(&data->value);
    SDL_free(data);
}

/// @brief Delivers a DragOver or Drop event, then frees its data.
static void ECSIPanel_DeliverDrop(void *target, const ECSPanelEvent *event)
{
    ECSDropData data = target;
    ECSIPanel_DeliverEvent(data->panel, event);
    ECSIPanel_FreeDrop(data);
}

/// @brief Calls a panel's Save as its callback (DESIGN 14.2).
/// @return The result of Save.
static SHUResult ECSIPanel_CallSave(ECSPanel panel)
{
    ECSICallback callback;
    ECSIPlugin_Enter(&callback, panel->type->plugin, panel, ECSICallbackType_Panel);
    SHUResult result = panel->type->desc.Save(panel->state);
    (void)ECSIPlugin_Leave(&callback);
    return result;
}

#pragma endregion Source Only

void ECSIPanels_Terminate(void)
{
    ECSIPanels_DestroyClosed();

    for (usz i = 0; i < shlenu(PANELS.types); i++)
    {
        ECSIPanelType_Free(PANELS.types[i].value);
    }

    shfree(PANELS.types);

    for (usz i = 0; i < SDL_arraysize(PANELS.cursors); i++)
    {
        SDL_DestroyCursor(PANELS.cursors[i]);
    }

    SDL_zero(PANELS);
}

void ECSIPanels_ShowCursor(ECSCursor cursor)
{
    SDL_assert(cursor >= ECSCursor_Default && cursor < ECSCursor_Count);

    if (cursor == PANELS.cursor)
    {
        return;
    }

    if (PANELS.cursors[cursor] == nullptr)
    {
        PANELS.cursors[cursor] = SDL_CreateSystemCursor(ECSIPanels_SystemCursorOf(cursor));
    }

    if (PANELS.cursors[cursor] != nullptr && SDL_SetCursor(PANELS.cursors[cursor]))
    {
        PANELS.cursor = cursor;
    }
}

SHUResult ECSIPanel_Create(ECSPanel *retPanel, const char *typeName, const ECSValue *savedState, u32 stateVersion)
{
    SDL_assert(retPanel != nullptr);
    SDL_assert(typeName != nullptr);

    ECSIPanelType *type = ECSIPanelType_Find(typeName);
    ECSPanel panel = SDL_calloc(1, sizeof(struct ECSIPanel));

    if (panel == nullptr)
    {
        return SHUResult_ErrAllocation;
    }

    panel->typeName = SDL_strdup(typeName);
    panel->title = SDL_strdup(type == nullptr ? typeName : type->desc.title);

    if (panel->typeName == nullptr || panel->title == nullptr || (savedState != nullptr && ECSValue_Create(&panel->savedState)))
    {
        ECSIPanel_Destroy(&panel);
        return SHUResult_ErrAllocation;
    }

    if (savedState != nullptr)
    {
        SHU_ReturnResult(ECSValue_Copy(panel->savedState, savedState), ECSIPanel_Destroy(&panel););
    }

    panel->id = ++PANELS.nextPanelID;
    panel->stateVersion = stateVersion;
    panel->needsDraw = true;

    if (type == nullptr)
    {
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "Panel type '%s' is missing; showing a placeholder.", typeName);
    }
    else
    {
        // the type may set the title while it creates the panel, so the type is set first
        panel->type = type;
        ECSICallback callback;
        ECSIPlugin_Enter(&callback, type->plugin, panel, ECSICallbackType_Panel);
        SHUResult created = type->desc.Create(panel, panel->savedState, stateVersion, &panel->state);
        (void)ECSIPlugin_Leave(&callback);

        if (created)
        {
            // the panel has no state to destroy, so it becomes a placeholder that keeps its saved state
            SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "Panel type '%s' failed to create a panel; showing a placeholder.", typeName);
            ECSIPanel_Fault(panel, "The panel type failed to create the panel.");
            panel->type = nullptr;
            panel->state = nullptr;
        }
    }

    *retPanel = panel;
    return SHUResult_Ok;
}

void ECSIPanel_Destroy(ECSPanel *panel)
{
    SDL_assert(panel != nullptr && *panel != nullptr);

    ECSPanel target = *panel;

    if (target->type != nullptr)
    {
        ECSICallback callback;
        ECSIPlugin_Enter(&callback, target->type->plugin, target, ECSICallbackType_Quiet);
        target->type->desc.Destroy(target->state);
        (void)ECSIPlugin_Leave(&callback);
    }

    ECSIPanel_ReleaseGpuTexture(target);
    SDL_DestroySurface(target->pixels);
    ECSIPanel_ClearAccepts(target);
    arrfree(target->controls);
    ECSValue_Destroy(&target->savedState);
    SDL_free(target->fault);
    SDL_free(target->typeName);
    SDL_free(target->title);
    SDL_free(target->badge);
    SDL_free(target);

    *panel = nullptr;
}

void ECSIPanel_ReleaseTexture(ECSPanel panel)
{
    SDL_assert(panel != nullptr);

    if (panel->texture != nullptr)
    {
        SDL_DestroyTexture(panel->texture);
        panel->texture = nullptr;
    }
}

void ECSIPanel_Close(ECSPanel *panel)
{
    SDL_assert(panel != nullptr && *panel != nullptr);
    SDL_assert(!(*panel)->closed);

    ECSIPanel_Emit("ecs.panelClosed", *panel);

    // a closed panel is never shown again, and its OS window may close before it is destroyed, with the renderer its texture belongs to
    ECSIPanel_ReleaseGpuTexture(*panel);
    PANELS.pointer = PANELS.pointer == *panel ? nullptr : PANELS.pointer;
    (*panel)->closed = true;
    arrput(PANELS.closed, *panel);
    *panel = nullptr;
}

void ECSIPanels_DestroyClosed(void)
{
    for (usz i = 0; i < arrlenu(PANELS.closed); i++)
    {
        ECSIPanel_Destroy(&PANELS.closed[i]);
    }

    arrfree(PANELS.closed);
}

void ECSIPanel_SetID(ECSPanel panel, u32 id)
{
    SDL_assert(panel != nullptr);

    if (id != 0)
    {
        panel->id = id;
        PANELS.nextPanelID = SDL_max(PANELS.nextPanelID, id);
    }
}

SHUResult ECSIPanel_Save(ECSPanel panel, ECSValue *retSaved)
{
    SDL_assert(panel != nullptr);
    SDL_assert(retSaved != nullptr);

    ECSValue *field = nullptr;
    ECSValue_SetTable(retSaved);
    SHU_ReturnResult(ECSValue_SetTableField(retSaved, "id", &field));
    ECSValue_SetInteger(field, panel->id);
    SHU_ReturnResult(ECSValue_SetTableField(retSaved, "type", &field));
    SHU_ReturnResult(ECSValue_SetString(field, panel->typeName));

    const ECSValue *state = panel->savedState;
    u32 version = panel->stateVersion;
    ECSValue *saved = nullptr;

    if (panel->fault == nullptr && panel->type != nullptr && panel->type->desc.SaveState != nullptr)
    {
        SHU_ReturnResult(ECSValue_Create(&saved));

        ECSICallback callback;
        ECSIPlugin_Enter(&callback, panel->type->plugin, panel, ECSICallbackType_Panel);
        SHUResult savedState = panel->type->desc.SaveState(panel->state, saved);
        (void)ECSIPlugin_Leave(&callback);

        if (savedState)
        {
            SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "Panel type '%s' failed to save a panel's state; its last saved state is kept.", panel->typeName);
        }
        else
        {
            // the panel keeps it as its last saved state, which a restart after a fault uses
            ECSValue_Destroy(&panel->savedState);
            panel->savedState = saved;
            panel->stateVersion = panel->type->desc.stateVersion;
            saved = nullptr;
            state = panel->savedState;
            version = panel->stateVersion;
        }
    }

    SHUResult result = SHUResult_Ok;

    if (state != nullptr)
    {
        result = ECSValue_SetTableField(retSaved, "stateVersion", &field);

        if (!result)
        {
            ECSValue_SetInteger(field, version);
            result = ECSValue_SetTableField(retSaved, "state", &field);
        }

        result = result ? result : ECSValue_Copy(field, state);
    }

    ECSValue_Destroy(&saved);
    return result;
}

SHUResult ECSIPanel_TestState(ECSPanel panel, ECSValue *retTestState)
{
    SDL_assert(panel != nullptr && retTestState != nullptr);

    if (ECSIPanel_IsPlaceholder(panel) || panel->type->desc.TestState == nullptr)
    {
        return SHUResult_Ok;
    }

    ECSICallback callback;
    ECSIPlugin_Enter(&callback, panel->type->plugin, panel, ECSICallbackType_Panel);
    SHUResult result = panel->type->desc.TestState(panel->state, retTestState);
    (void)ECSIPlugin_Leave(&callback);

    if (result)
    {
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "Panel type '%s' failed to give a panel's state for the test.", panel->typeName);
    }

    return result;
}

void ECSIPanel_SetRect(ECSPanel panel, f32 x, f32 y, f32 width, f32 height)
{
    SDL_assert(panel != nullptr);

    if (SDL_roundf(panel->width) != SDL_roundf(width) || SDL_roundf(panel->height) != SDL_roundf(height))
    {
        panel->needsDraw = true;
    }

    // a panel's corner is on a whole pixel, so its pixels show one to one and pointer positions match them
    panel->x = SDL_roundf(x);
    panel->y = SDL_roundf(y);
    panel->width = width;
    panel->height = height;
}

i32 ECSIPanel_ToPixels(f32 size)
{
    return (i32)SDL_max(1.0f, SDL_roundf(size));
}

f32 ECSIPanels_GetScale(void)
{
    return PANELS.scale;
}

void ECSIPanels_SetScale(f32 scale)
{
    // each panel draws again at the new scale when it is next shown, and hears its new size then
    PANELS.scale = scale > 0.0f ? scale : 1.0f;
}

void ECSIPanels_RedrawAll(void)
{
    PANELS.look++;
}

/// @brief Gets whether a plugin hears an event of another: the core's, its own, or of a plugin it depends on, as a subscription does.
static bool ECSIPanels_CanHear(ECSPlugin plugin, ECSPlugin owner)
{
    return owner == nullptr || owner == plugin || ECSIPlugin_DependsOn(plugin, owner);
}

void ECSIPanels_Hear(const char *name, ECSPlugin owner)
{
    SDL_assert(name != nullptr);

    for (usz i = 0; i < shlenu(PANELS.types); i++)
    {
        ECSIPanelType *type = PANELS.types[i].value;

        for (usz j = 0; j < arrlenu(type->redrawOn); j++)
        {
            if (SDL_strcmp(type->redrawOn[j], name) == 0 && ECSIPanels_CanHear(type->plugin, owner))
            {
                type->heard++;
                break;
            }
        }
    }
}

/// @brief Gets its type's heard, which a panel draws again when it changes; 0 for a placeholder.
static u32 ECSIPanel_TypeHeard(ECSPanel panel)
{
    return panel->type == nullptr ? 0 : panel->type->heard;
}

bool ECSIPanel_WantsFrame(ECSPanel panel)
{
    SDL_assert(panel != nullptr);

    return panel->needsDraw || panel->drawnScale != PANELS.scale || panel->drawnLook != PANELS.look || panel->drawnHeard != ECSIPanel_TypeHeard(panel) || (panel->fault == nullptr && panel->type != nullptr && panel->type->desc.continuous);
}

/// @brief Calls a pixels panel's Draw, and sends to its texture what it changed.
/// @param upload The texture is new, so it takes the whole picture.
static void ECSIPanel_DrawPixels(ECSPanel panel, bool upload, u64 nowTicks, f64 seconds)
{
    SDL_Surface *pixels = panel->pixels;

    ECSSurface surface = {
        .type = ECSSurfaceType_Pixels,
        .width = pixels->w,
        .height = pixels->h,
        .scale = PANELS.scale,
        .pixels = cs(pixels->pixels, (usz)pixels->pitch * (usz)pixels->h),
        .pitch = pixels->pitch,
        .kept = panel->drawn && panel->drawnScale == PANELS.scale && panel->drawnLook == PANELS.look, // the pixels hold the last picture while they, the scale and the settings stay the same
    };

    panel->lastDrawTicks = nowTicks;
    panel->needsDraw = false;
    PANELS.drawing = (ECSIDrawing){.surface = &surface};

    ECSICallback callback;
    u64 drawStart = ECSIProfile_BeginDraw();
    ECSIPlugin_Enter(&callback, panel->type->plugin, panel, ECSICallbackType_Panel);
    panel->type->desc.Draw(panel->state, &surface, seconds);
    (void)ECSIPlugin_Leave(&callback);
    panel->drawn = true;
    panel->drawnScale = PANELS.scale;
    panel->drawnLook = PANELS.look;
    panel->drawnHeard = ECSIPanel_TypeHeard(panel);

    // the services that drew into the surface finish, and its Lua handle goes
    ECSIServices_EndSurface(&surface);
    ECSIProfile_EndDraw(drawStart, panel->id, panel->typeName);

    // only the rectangle around what changed goes to the texture, if the panel told it and the texture has the rest
    SDL_Rect area = PANELS.drawing.area;
    SDL_Rect *changed = !upload && PANELS.drawing.changed ? &area : nullptr;
    u8 *start = changed == nullptr ? pixels->pixels : (u8 *)pixels->pixels + (usz)changed->y * (usz)pixels->pitch + (usz)changed->x * 4U;
    PANELS.drawing = (ECSIDrawing){0};

    if (changed == nullptr || (changed->w > 0 && changed->h > 0))
    {
        ECSIProfileStep step = ECSIProfile_SetStep(ECSIProfileStep_Upload);
        SDL_UpdateTexture(panel->texture, changed, start, pixels->pitch);
        (void)ECSIProfile_SetStep(step);
    }
}

void ECSIPanel_Draw(ECSPanel panel, SDL_Renderer *renderer, u64 nowTicks)
{
    SDL_assert(panel != nullptr);
    SDL_assert(renderer != nullptr);

    // placeholders and faulted panels have no pixels; the layout draws their text. They want no more frames, or the loop would draw without rest
    if (ECSIPanel_IsPlaceholder(panel) || panel->type->desc.Draw == nullptr || panel->width < 1.0f || panel->height < 1.0f)
    {
        panel->needsDraw = false;
        panel->drawnScale = PANELS.scale;
        panel->drawnLook = PANELS.look;
        panel->drawnHeard = ECSIPanel_TypeHeard(panel);
        return;
    }

    f64 seconds = panel->lastDrawTicks == 0 ? 0.0 : (f64)(nowTicks - panel->lastDrawTicks) / 1e9;

    // a GPU panel draws into its texture on the device itself, with its own command buffer, which runs before the renderer's
    if (panel->type->desc.surface == ECSSurfaceType_Gpu)
    {
        // a texture that cannot be made would be tried again in every frame, so the panel shows the fault instead
        if (!ECSIPanel_ResizeGpuTexture(panel, renderer))
        {
            ECSIPanel_Fault(panel, "The panel's GPU texture cannot be made; the log has the reason.");
            return;
        }

        if (!ECSIPanel_WantsFrame(panel))
        {
            return;
        }

        ECSSurface surface = {
            .type = ECSSurfaceType_Gpu,
            .width = panel->gpuWidth,
            .height = panel->gpuHeight,
            .scale = PANELS.scale,
            .texture = panel->gpuTexture,
        };

        panel->lastDrawTicks = nowTicks;
        panel->needsDraw = false;
        panel->drawnScale = PANELS.scale;
        panel->drawnLook = PANELS.look;
        panel->drawnHeard = ECSIPanel_TypeHeard(panel);
        ECSICallback callback;
        u64 drawStart = ECSIProfile_BeginDraw();
        ECSIPlugin_Enter(&callback, panel->type->plugin, panel, ECSICallbackType_Panel);
        panel->type->desc.Draw(panel->state, &surface, seconds);
        (void)ECSIPlugin_Leave(&callback);
        ECSIServices_EndSurface(&surface);
        ECSIProfile_EndDraw(drawStart, panel->id, panel->typeName);

        // a window that cannot show the GPU's texture gets a copy of it, which waits for the GPU
        if (panel->gpuCopy != nullptr)
        {
            ECSIProfileStep step = ECSIProfile_SetStep(ECSIProfileStep_Upload);
            ECSIPanel_CopyGpuTexture(panel);
            (void)ECSIProfile_SetStep(step);
        }

        return;
    }

    // a texture belongs to one renderer, and the panel may have moved to another OS window
    if (panel->texture != nullptr && SDL_GetRendererFromTexture(panel->texture) != renderer)
    {
        SDL_DestroyTexture(panel->texture);
        panel->texture = nullptr;
    }

    if (ECSIPanel_WantsFrame(panel) || panel->texture == nullptr)
    {
        if (!ECSIPanel_ResizePixels(panel))
        {
            ECSIPanel_Fault(panel, "The panel's pixels cannot be made; the log has the reason.");
            return;
        }

        SDL_Surface *pixels = panel->pixels;
        bool upload = panel->texture == nullptr;

        if (panel->texture == nullptr)
        {
            panel->texture = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING, pixels->w, pixels->h);

            if (panel->texture == nullptr)
            {
                SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "Cannot create a %dx%d texture: %s", pixels->w, pixels->h, SDL_GetError());
                ECSIPanel_Fault(panel, "The panel's texture cannot be made; the log has the reason.");
                return;
            }

            // panels are opaque
            SDL_SetTextureBlendMode(panel->texture, SDL_BLENDMODE_NONE);
        }

        ECSIPanel_DrawPixels(panel, upload, nowTicks, seconds);
    }
}

void ECSIPanel_Show(ECSPanel panel, SDL_Renderer *renderer)
{
    SDL_assert(panel != nullptr);
    SDL_assert(renderer != nullptr);

    if (panel->texture != nullptr && panel->fault == nullptr)
    {
        // the pixels show one to one, so text and lines stay sharp at any place and size
        SDL_FRect rect = {panel->x, panel->y, 0.0f, 0.0f};
        SDL_GetTextureSize(panel->texture, &rect.w, &rect.h);
        SDL_RenderTexture(renderer, panel->texture, nullptr, &rect);
    }
}

void ECSIPanel_SetVisible(ECSPanel panel, bool visible)
{
    SDL_assert(panel != nullptr);

    // the panel's size in its layout units, which ecs.scale makes larger or smaller than the window's
    f32 width = panel->width / PANELS.scale;
    f32 height = panel->height / PANELS.scale;

    if (visible != panel->visible)
    {
        panel->visible = visible;
        ECSPanelEvent event = {.type = visible ? ECSPanelEventType_Shown : ECSPanelEventType_Hidden, .size = {width, height}};
        ECSIPanel_PostEvent(panel, &event);
    }
    else if (visible && (width != panel->toldWidth || height != panel->toldHeight))
    {
        ECSPanelEvent event = {.type = ECSPanelEventType_Resized, .size = {width, height}};
        ECSIPanel_PostEvent(panel, &event);
    }

    if (visible)
    {
        panel->toldWidth = width;
        panel->toldHeight = height;
    }
}

void ECSIPanel_Emit(const char *name, ECSPanel panel)
{
    SDL_assert(name != nullptr);
    SDL_assert(panel != nullptr);

    ECSValue *value = nullptr;
    ECSValue *field = nullptr;

    if (ECSValue_Create(&value) || ECSValue_SetTableField(value, "panel", &field))
    {
        ECSValue_Destroy(&value);
        return;
    }

    ECSValue_SetInteger(field, panel->id);

    if (ECSValue_SetTableField(value, "type", &field) == SHUResult_Ok && ECSValue_SetString(field, panel->typeName) == SHUResult_Ok)
    {
        ECSIEvents_EmitCore(name, value);
    }

    ECSValue_Destroy(&value);
}

void ECSIPanel_PostEvent(ECSPanel panel, const ECSPanelEvent *event)
{
    SDL_assert(panel != nullptr);
    SDL_assert(event != nullptr);

    ECSIEvents_Post(ECSIPanel_DeliverEvent, nullptr, panel, nullptr, event);
}

void ECSIPanels_SetPointer(ECSPanel panel)
{
    if (PANELS.pointer == panel)
    {
        return;
    }

    // a hidden panel hears no more pointer events, so it is not told that the pointer left
    if (PANELS.pointer != nullptr && PANELS.pointer->visible)
    {
        ECSPanelEvent event = {.type = ECSPanelEventType_PointerLeave};
        ECSIPanel_PostEvent(PANELS.pointer, &event);
    }

    PANELS.pointer = panel;

    // the pointer takes the shape of the panel that has it now; with none, as over a divider or a tab, the core has chosen it
    if (panel != nullptr)
    {
        ECSIPanels_ShowCursor(panel->cursor);
    }
}

bool ECSIPanel_Accepts(ECSPanel panel, const char *type)
{
    SDL_assert(panel != nullptr);
    SDL_assert(type != nullptr);

    for (usz i = 0; !panel->closed && panel->fault == nullptr && i < arrlenu(panel->accepts); i++)
    {
        if (SDL_strcmp(panel->accepts[i], type) == 0)
        {
            return true;
        }
    }

    return false;
}

void ECSIPanel_PostDrop(ECSPanel panel, ECSPanelEventType eventType, f32 x, f32 y, const char *type, const ECSValue *value, u32 modifiers)
{
    SDL_assert(panel != nullptr);
    SDL_assert(type != nullptr);

    ECSDropData data = SDL_calloc(1, sizeof(*data));
    SHUResult result = data == nullptr ? SHUResult_ErrAllocation : SHUResult_Ok;
    result = result ? result : ECSValue_Create(&data->value);
    result = result || value == nullptr ? result : ECSValue_Copy(data->value, value);

    if (!result)
    {
        data->panel = panel;
        data->type = SDL_strdup(type);
        result = data->type == nullptr ? SHUResult_ErrAllocation : SHUResult_Ok;
    }

    if (result)
    {
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "Data of type '%s' does not reach '%s': out of memory.", type, panel->title);

        if (data != nullptr)
        {
            SDL_free(data->type);
            ECSValue_Destroy(&data->value);
            SDL_free(data);
        }

        return;
    }

    ECSPanelEvent event = {.type = eventType, .modifiers = modifiers, .drop = {.x = x, .y = y, .data = data}};
    ECSIEvents_Post(ECSIPanel_DeliverDrop, ECSIPanel_FreeDrop, data, data->value, &event);
}

void ECSIPanel_PostText(ECSPanel panel, const char *text, u32 modifiers)
{
    SDL_assert(panel != nullptr);
    SDL_assert(text != nullptr);

    usz size = SDL_strlen(text) + 1;
    ECSITypedText *typed = SDL_malloc(sizeof(ECSITypedText) + size);

    if (typed == nullptr)
    {
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "Typed text is lost: out of memory.");
        return;
    }

    typed->panel = panel;
    SDL_memcpy(typed->text, text, size);

    ECSPanelEvent event = {.type = ECSPanelEventType_Text, .modifiers = modifiers, .text = {.text = typed->text}};
    ECSIEvents_Post(ECSIPanel_DeliverText, ECSIPanel_FreeText, typed, nullptr, &event);
}

void ECSPanel_SetTextInput(ECSPanel panel, bool accept, f32 x, f32 y, f32 width, f32 height)
{
    ECSILog_CheckMainThread();
    ECSILog_Check(panel != nullptr);

    panel->textInput = accept;
    panel->textArea = (SDL_FRect){x, y, width, height};
}

void ECSPanel_SetControls(ECSPanel panel, const ECSRect *rects, usz count)
{
    ECSILog_CheckMainThread();
    ECSILog_Check(panel != nullptr);
    ECSILog_Check(rects != nullptr || count == 0);

    arrsetlen(panel->controls, 0);

    for (usz i = 0; i < count; i++)
    {
        arrput(panel->controls, rects[i]);
    }
}

SHUResult ECSPanel_AcceptDrops(ECSPanel panel, const char *const *types, usz count)
{
    ECSILog_CheckMainThread(SHUResult_ErrAssertion);
    ECSILog_Check(panel != nullptr, SHUResult_ErrAssertion);
    ECSILog_Check(types != nullptr || count == 0, SHUResult_ErrAssertion);

    ECSIPanel_ClearAccepts(panel);

    for (usz i = 0; i < count; i++)
    {
        SDL_assert(types[i] != nullptr);
        char *copy = SDL_strdup(types[i]);

        if (copy == nullptr)
        {
            ECSIPanel_ClearAccepts(panel);
            return SHUResult_ErrAllocation;
        }

        arrput(panel->accepts, copy);
    }

    return SHUResult_Ok;
}

const char *ECSDropData_GetType(ECSDropData data)
{
    ECSILog_CheckMainThread(nullptr);
    ECSILog_Check(data != nullptr, nullptr);

    return data->type;
}

const ECSValue *ECSDropData_GetValue(ECSDropData data)
{
    ECSILog_CheckMainThread(nullptr);
    ECSILog_Check(data != nullptr, nullptr);

    return data->value;
}

void ECSIPanels_RemovePlugin(ECSPlugin plugin)
{
    SDL_assert(plugin != nullptr);

    // backwards, because shdel moves the last type into the hole
    for (usz i = shlenu(PANELS.types); i > 0; i--)
    {
        ECSIPanelType *type = PANELS.types[i - 1].value;

        if (type->plugin == plugin)
        {
            (void)shdel(PANELS.types, type->desc.name);
            ECSIPanelType_Free(type);
        }
    }
}

void ECSIPanels_SetAsk(ECSIAskFunction Ask)
{
    PANELS.Ask = Ask;
}

bool ECSIPanels_ConfirmClose(const ECSPanel *panels, usz count, bool quitting)
{
    SDL_assert(panels != nullptr || count == 0);

    char *list = SDL_strdup("");
    usz unsaved = 0;

    for (usz i = 0; i < count && list != nullptr; i++)
    {
        if (panels[i]->unsaved)
        {
            char *next = nullptr;
            SDL_asprintf(&next, "%s\n- %s", list, panels[i]->title);
            SDL_free(list);
            list = next;
            unsaved++;
        }
    }

    if (unsaved == 0)
    {
        SDL_free(list);
        return true;
    }

    enum
    {
        OPENECS_ANSWER_SAVE,
        OPENECS_ANSWER_DISCARD,
        OPENECS_ANSWER_CANCEL,
    };

    const char *const buttons[] = {"Save", "Discard", "Cancel"};
    char *message = nullptr;
    SDL_asprintf(&message, "%s unsaved work:%s", unsaved == 1 ? "This panel has" : "These panels have", list == nullptr ? "" : list);
    SDL_free(list);

    const char *text = message == nullptr ? "Some panels have unsaved work." : message;
    i32 answer = PANELS.Ask == nullptr ? -1 : PANELS.Ask("Unsaved work", text, buttons, SDL_arraysize(buttons));

    // without a dialog the user cannot answer; quitting discards the work so it always finishes, closing panels keeps it
    if (answer < 0)
    {
        answer = quitting ? OPENECS_ANSWER_DISCARD : OPENECS_ANSWER_CANCEL;
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "Cannot ask about unsaved work; it is %s. %s", quitting ? "discarded" : "kept", text);
    }

    SDL_free(message);

    if (answer != OPENECS_ANSWER_SAVE)
    {
        return answer == OPENECS_ANSWER_DISCARD;
    }

    // a failed save cancels the close
    for (usz i = 0; i < count; i++)
    {
        ECSPanel panel = panels[i];

        if (!panel->unsaved)
        {
            continue;
        }

        if (ECSIPanel_IsPlaceholder(panel) || panel->type->desc.Save == nullptr || ECSIPanel_CallSave(panel))
        {
            SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "Panel '%s' could not save its work; closing is cancelled.", panel->title);
            return false;
        }

        panel->unsaved = false;
    }

    return true;
}

u32 ECSIPanels_GetStateVersion(const char *typeName)
{
    SDL_assert(typeName != nullptr);

    ECSIPanelType *type = ECSIPanelType_Find(typeName);
    return type == nullptr ? 0 : type->desc.stateVersion;
}

void ECSIPanel_Unload(ECSPanel panel)
{
    SDL_assert(panel != nullptr);

    if (panel->type == nullptr)
    {
        return;
    }

    // the panel saves its state first, which it keeps as a placeholder and gets back when its plugin is enabled again
    ECSValue *saved = nullptr;

    if (ECSValue_Create(&saved) || ECSIPanel_Save(panel, saved))
    {
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "'%s' could not save its state; it keeps the state it had.", panel->title);
    }

    ECSValue_Destroy(&saved);

    ECSICallback callback;
    ECSIPlugin_Enter(&callback, panel->type->plugin, panel, ECSICallbackType_Quiet);
    panel->type->desc.Destroy(panel->state);
    (void)ECSIPlugin_Leave(&callback);
    ECSIPanel_ForgetRequests(panel);
    SDL_free(panel->fault);
    panel->fault = nullptr;
    panel->state = nullptr;
    panel->type = nullptr;
    panel->unsaved = false;
    panel->needsDraw = true;
}

bool ECSIPanel_CanRestart(ECSPanel panel)
{
    SDL_assert(panel != nullptr);

    return panel->fault != nullptr;
}

bool ECSIPanel_IsPlaceholder(ECSPanel panel)
{
    SDL_assert(panel != nullptr);

    return panel->fault != nullptr || panel->type == nullptr;
}

bool ECSIPanel_Restart(ECSPanel panel)
{
    SDL_assert(panel != nullptr);

    ECSIPanelType *type = ECSIPanelType_Find(panel->typeName);

    if ((panel->fault == nullptr && panel->type != nullptr) || type == nullptr)
    {
        SDL_Log("'%s' cannot be restarted%s.", panel->title, type == nullptr ? "; its type is still missing" : "");
        return false;
    }

    // a faulted panel's type is not called again, except Destroy, which frees the old state
    if (panel->type != nullptr && panel->state != nullptr)
    {
        ECSICallback callback;
        ECSIPlugin_Enter(&callback, panel->type->plugin, panel, ECSICallbackType_Quiet);
        panel->type->desc.Destroy(panel->state);
        (void)ECSIPlugin_Leave(&callback);
    }

    ECSIPanel_ForgetRequests(panel);
    SDL_free(panel->fault);
    panel->fault = nullptr;
    panel->state = nullptr;
    panel->type = type;
    panel->needsDraw = true;
    ECSICallback callback;
    ECSIPlugin_Enter(&callback, type->plugin, panel, ECSICallbackType_Panel);
    SHUResult created = type->desc.Create(panel, panel->savedState, panel->stateVersion, &panel->state);
    (void)ECSIPlugin_Leave(&callback);

    if (created)
    {
        ECSIPanel_Fault(panel, "The panel type failed to create the panel again.");
        panel->type = nullptr;
        panel->state = nullptr;
        return false;
    }

    SDL_Log("'%s' is restarted.", panel->title);
    return true;
}

/// @brief Orders panel types by the name of their plugin, then by title.
static int SDLCALL ECSIPanel_CompareTypes(const void *firstElement, const void *secondElement)
{
    const ECSIPanelType *first = *(const ECSIPanelType *const *)firstElement;
    const ECSIPanelType *second = *(const ECSIPanelType *const *)secondElement;
    int plugins = SDL_strcmp(ECSIPlugin_GetName(first->plugin), ECSIPlugin_GetName(second->plugin));
    return plugins != 0 ? plugins : SDL_strcmp(first->desc.title, second->desc.title);
}

/// @brief Sets a field of a table to a string.
static SHUResult ECSIPanel_SetStringField(ECSValue *table, const char *name, const char *string)
{
    ECSValue *field = nullptr;
    SHU_ReturnResult(ECSValue_SetTableField(table, name, &field));
    return ECSValue_SetString(field, string);
}

ECSIPanelType *ECSIPanels_FindType(const char *name)
{
    return ECSIPanelType_Find(name);
}

ECSIPanelType **ECSIPanels_ListTypes(usz *retCount)
{
    usz count = shlenu(PANELS.types);
    ECSIPanelType **types = count == 0 ? nullptr : SDL_malloc(count * sizeof(ECSIPanelType *));
    *retCount = 0;

    if (types == nullptr)
    {
        return nullptr;
    }

    for (usz i = 0; i < count; i++)
    {
        types[i] = PANELS.types[i].value;
    }

    *retCount = count;
    SDL_qsort(types, count, sizeof(ECSIPanelType *), ECSIPanel_CompareTypes);
    return types;
}

SHUResult ECSPanelType_List(ECSValue *retList)
{
    ECSILog_CheckMainThread(SHUResult_ErrAssertion);
    ECSILog_Check(retList != nullptr, SHUResult_ErrAssertion);

    usz count = shlenu(PANELS.types);
    ECSIPanelType **types = count == 0 ? nullptr : SDL_malloc(count * sizeof(ECSIPanelType *));

    if (count > 0 && types == nullptr)
    {
        return SHUResult_ErrAllocation;
    }

    for (usz i = 0; i < count; i++)
    {
        types[i] = PANELS.types[i].value;
    }

    SDL_qsort(types, count, sizeof(ECSIPanelType *), ECSIPanel_CompareTypes);
    ECSValue_SetTable(retList);
    SHUResult result = SHUResult_Ok;

    for (usz i = 0; i < count && !result; i++)
    {
        ECSValue *entry = nullptr;
        result = ECSValue_AddListItem(retList, &entry);

        if (!result)
        {
            ECSValue_SetTable(entry);
            result = ECSIPanel_SetStringField(entry, "name", types[i]->desc.name);
        }

        result = result ? result : ECSIPanel_SetStringField(entry, "title", types[i]->desc.title);
        result = result || types[i]->desc.category == nullptr ? result : ECSIPanel_SetStringField(entry, "category", types[i]->desc.category);
        result = result ? result : ECSIPanel_SetStringField(entry, "plugin", ECSIPlugin_GetName(types[i]->plugin));
        result = result ? result : ECSIPanel_SetStringField(entry, "description", ECSIPlugin_GetDescription(types[i]->plugin));
    }

    SDL_free(types);
    return result;
}

void ECSIPanel_Fault(ECSPanel panel, const char *message)
{
    SDL_assert(panel != nullptr);
    SDL_assert(message != nullptr);

    if (panel->fault == nullptr)
    {
        panel->fault = SDL_strdup(message);
        panel->needsDraw = true;
        ECSIPanel_ForgetRequests(panel);
    }
}

SHUResult ECSPanelType_Register(ECSPlugin plugin, const ECSPanelTypeDesc *desc)
{
    ECSILog_CheckMainThread(SHUResult_ErrAssertion);
    ECSILog_Check(plugin != nullptr, SHUResult_ErrAssertion);
    ECSILog_Check(desc != nullptr, SHUResult_ErrAssertion);

    return ECSIPanelType_Register(plugin, desc, nullptr);
}

/// @brief Checks a panel type's description, with its full name: its surface type, its name, which no type has yet, and the events it redraws on.
/// @return true if it is valid; else a misuse was reported.
static bool ECSIPanelType_IsValid(ECSPlugin plugin, const ECSPanelTypeDesc *desc)
{
    if (desc->surface != ECSSurfaceType_Pixels && desc->surface != ECSSurfaceType_Gpu)
    {
        (void)ECS_Check(nullptr, false, "Panel type '%s' asks for an unknown surface type.", desc->name);
        return false;
    }

    if (ECSIPanelType_Find(desc->name) != nullptr)
    {
        (void)ECS_Check(nullptr, false, "Panel type '%s' is already registered.", desc->name);
        return false;
    }

    if (desc->redrawOnCount > 0 && desc->redrawOn == nullptr)
    {
        (void)ECS_Check(nullptr, false, "Panel type '%s' gives %zu events to redraw on, but no list of them.", desc->name, (size_t)desc->redrawOnCount);
        return false;
    }

    // an event is matched by its name when it is emitted, so it may be declared later; one declared now must be one the plugin hears
    for (usz i = 0; i < desc->redrawOnCount; i++)
    {
        ECSPlugin owner = nullptr;
        const char *event = desc->redrawOn[i];

        if (event == nullptr)
        {
            (void)ECS_Check(nullptr, false, "Panel type '%s' redraws on an event without a name.", desc->name);
            return false;
        }

        if (ECSIEvents_FindOwner(event, &owner) && !ECSIPanels_CanHear(plugin, owner))
        {
            (void)ECS_Check(nullptr, false, "Panel type '%s' redraws on '%s', but its plugin's manifest does not depend on '%s'.", desc->name, event, ECSIPlugin_GetName(owner));
            return false;
        }
    }

    return true;
}

SHUResult ECSIPanelType_Register(ECSPlugin plugin, const ECSPanelTypeDesc *desc, void *typeData)
{
    SDL_assert(plugin != nullptr);
    SDL_assert(desc != nullptr);

    const char *pluginName = ECSIPlugin_GetName(plugin);

    if (desc->name == nullptr || desc->Create == nullptr || desc->Destroy == nullptr)
    {
        (void)ECS_Check(nullptr, false, "Plugin '%s' registered an incomplete panel type.", pluginName);
        return SHUResult_ErrAssertion;
    }

    // the description gives the local name, and the type is known by its full name
    char *fullName = nullptr;
    SHU_ReturnResult(ECSIPlugin_MakeFullName(plugin, desc->name, &fullName));

    ECSPanelTypeDesc named = *desc;
    named.name = fullName;
    desc = &named;

    if (!ECSIPanelType_IsValid(plugin, desc))
    {
        SDL_free(fullName);
        return SHUResult_ErrAssertion;
    }

    ECSIPanelType *type = SDL_calloc(1, sizeof(ECSIPanelType));
    char *title = SDL_strdup(desc->title == nullptr ? fullName : desc->title);
    char *open = desc->open == nullptr ? nullptr : SDL_strdup(desc->open);
    char *category = desc->category == nullptr || desc->category[0] == '\0' ? nullptr : SDL_strdup(desc->category);

    for (usz i = 0; type != nullptr && i < desc->redrawOnCount; i++)
    {
        char *copy = SDL_strdup(desc->redrawOn[i]);

        if (copy != nullptr)
        {
            arrput(type->redrawOn, copy);
        }
    }

    if (type == nullptr || title == nullptr || (desc->open != nullptr && open == nullptr) || (desc->category != nullptr && desc->category[0] != '\0' && category == nullptr) ||
        arrlenu(type->redrawOn) != desc->redrawOnCount)
    {
        if (type != nullptr)
        {
            type->desc.name = fullName;
            type->desc.title = title;
            type->desc.open = open;
            type->desc.category = category;
            ECSIPanelType_Free(type);
        }
        else
        {
            SDL_free(fullName);
            SDL_free(title);
            SDL_free(open);
            SDL_free(category);
        }

        return SHUResult_ErrAllocation;
    }

    char **redrawOn = type->redrawOn;
    *type = (ECSIPanelType){.desc = *desc, .plugin = plugin, .typeData = typeData, .redrawOn = redrawOn};
    type->desc.name = fullName;
    type->desc.title = title;
    type->desc.open = open;
    type->desc.category = category;
    type->desc.redrawOn = (const char *const *)redrawOn;
    shput(PANELS.types, fullName, type);

    return SHUResult_Ok;
}

void ECSPanel_SetCursor(ECSPanel panel, ECSCursor cursor)
{
    ECSILog_CheckMainThread();
    ECSILog_Check(panel != nullptr);
    ECSILog_Check(cursor >= ECSCursor_Default && cursor < ECSCursor_Count);

    panel->cursor = cursor;

    // the panel that has the pointer shows it at once, such as when a drag starts on a press
    if (PANELS.pointer == panel)
    {
        ECSIPanels_ShowCursor(cursor);
    }
}

ECSCursor ECSPanel_GetCursor(ECSPanel panel)
{
    ECSILog_CheckMainThread(ECSCursor_Default);
    ECSILog_Check(panel != nullptr, ECSCursor_Default);

    return panel->cursor;
}

bool ECSPanel_GetUnsaved(ECSPanel panel)
{
    ECSILog_CheckMainThread(false);
    ECSILog_Check(panel != nullptr, false);

    return panel->unsaved;
}

void ECSPanel_SetUnsaved(ECSPanel panel, bool unsaved)
{
    ECSILog_CheckMainThread();
    ECSILog_Check(panel != nullptr);

    // the tab shows the mark, which a frame of the interface draws without the panel's own draw
    PANELS.tabsChanged = PANELS.tabsChanged || panel->unsaved != unsaved;
    panel->unsaved = unsaved;
}

void ECSPanel_Redraw(ECSPanel panel)
{
    ECSILog_CheckMainThread();
    ECSILog_Check(panel != nullptr);

    panel->needsDraw = true;
}

void ECSSurface_Changed(ECSSurface *surface, i32 x, i32 y, i32 width, i32 height)
{
    ECSILog_CheckMainThread();
    ECSILog_Check(surface != nullptr);

    // a surface that is not a panel's pixels, such as a popup's, is uploaded whole
    if (PANELS.drawing.surface != surface)
    {
        return;
    }

    SDL_Rect bounds = {0, 0, surface->width, surface->height};
    SDL_Rect given = {x, y, width, height};
    SDL_Rect area = {0};

    if (!SDL_GetRectIntersection(&given, &bounds, &area))
    {
        area = (SDL_Rect){0};
    }

    if (!PANELS.drawing.changed)
    {
        PANELS.drawing.area = area;
        PANELS.drawing.changed = true;
    }
    else if (area.w > 0 && area.h > 0)
    {
        if (PANELS.drawing.area.w > 0 && PANELS.drawing.area.h > 0)
        {
            SDL_Rect around = {0};
            SDL_GetRectUnion(&PANELS.drawing.area, &area, &around);
            PANELS.drawing.area = around;
        }
        else
        {
            PANELS.drawing.area = area;
        }
    }
}

void ECSSurface_Fill(ECSSurface *surface, i32 x, i32 y, i32 width, i32 height, ECSColor color)
{
    ECSILog_CheckMainThread();
    ECSILog_Check(surface != nullptr);

    // surfaces hold premultiplied colours
    color = ECSIColor_Premultiply(color);

    if (surface->type != ECSSurfaceType_Pixels)
    {
        return;
    }

    i32 left = SDL_max(x, 0);
    i32 top = SDL_max(y, 0);
    i32 right = (i32)SDL_min((i64)x + width, (i64)surface->width);
    i32 bottom = (i32)SDL_min((i64)y + height, (i64)surface->height);

    for (i32 row = top; row < bottom; row++)
    {
        u32 *pixel = (u32 *)((u8 *)surface->pixels.data + (usz)row * (usz)surface->pitch);

        for (i32 column = left; column < right; column++)
        {
            pixel[column] = color;
        }
    }
}

const char *ECSPanel_GetTitle(ECSPanel panel)
{
    ECSILog_CheckMainThread(nullptr);
    ECSILog_Check(panel != nullptr, nullptr);

    return panel->title;
}

u32 ECSPanel_GetID(ECSPanel panel)
{
    ECSILog_CheckMainThread(0);
    ECSILog_Check(panel != nullptr, 0);

    return panel->id;
}

const char *ECSPanel_GetType(ECSPanel panel)
{
    ECSILog_CheckMainThread(nullptr);
    ECSILog_Check(panel != nullptr, nullptr);

    return panel->typeName;
}

void ECSPanel_SetTitle(ECSPanel panel, const char *title)
{
    ECSILog_CheckMainThread();
    ECSILog_Check(panel != nullptr);
    ECSILog_Check(title != nullptr);

    char *copy = SDL_strdup(title);

    if (copy != nullptr)
    {
        SDL_free(panel->title);
        panel->title = copy;
        PANELS.tabsChanged = true;
    }
}

void ECSPanel_SetBadge(ECSPanel panel, const char *text, ECSColor color)
{
    ECSILog_CheckMainThread();
    ECSILog_Check(panel != nullptr);

    char *copy = text == nullptr || text[0] == '\0' ? nullptr : SDL_strdup(text);

    if (copy == nullptr && text != nullptr && text[0] != '\0')
    {
        return;
    }

    SDL_free(panel->badge);
    panel->badge = copy;
    panel->badgeColor = color;
    PANELS.tabsChanged = true;
}

const char *ECSPanel_GetBadge(ECSPanel panel, ECSColor *retColor)
{
    ECSILog_CheckMainThread(nullptr);
    ECSILog_Check(panel != nullptr, nullptr);

    if (retColor != nullptr)
    {
        *retColor = panel->badgeColor;
    }

    return panel->badge;
}

bool ECSIPanels_TabsChanged(void)
{
    return PANELS.tabsChanged;
}

void ECSIPanels_ClearTabsChanged(void)
{
    PANELS.tabsChanged = false;
}
