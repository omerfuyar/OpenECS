#include "interface/Gpu.h"

#include "base/Log.h"

#include "SDL3/SDL.h"
#include "stb/stbSDL3.h"

#pragma region Source Only

/// @brief The most attributes that a vertex has, which every GPU takes.
#define OPENECS_GPU_MAX_ATTRIBUTES 16

/// @brief How many bytes of uploads may wait for the GPU before the core waits for it, so that a plugin which uploads faster than the GPU takes it does not fill the memory.
#define OPENECS_GPU_MAX_WAITING ((usz)64 * 1024 * 1024)

/// @brief The kinds of things that plugins make on the GPU.
typedef enum ECSIGpuKind
{
    ECSIGpuKind_Buffer = 0,
    ECSIGpuKind_Texture,
    ECSIGpuKind_Shader,
    ECSIGpuKind_Pipeline,
} ECSIGpuKind;

/// @brief What each thing that a plugin makes on the GPU starts with.
typedef struct ECSIGpuObject
{
    ECSPlugin plugin;
    ECSIGpuKind kind;
    usz index; // its place in the list of objects
    u64 batch; // the batch of draws that used it last
} ECSIGpuObject;

struct ECSIGpuBuffer
{
    ECSIGpuObject object;
    SDL_GPUBuffer *buffer;
    ECSGpuBufferUsage usage;
    usz size; // in bytes
};

struct ECSIGpuTexture
{
    ECSIGpuObject object;
    SDL_GPUTexture *texture;
    i32 width;
    i32 height;
};

struct ECSIGpuShader
{
    ECSIGpuObject object;
    SDL_GPUShader *shader;
    ECSGpuStage stage;
    bool samples; // it reads a texture
};

struct ECSIGpuPipeline
{
    ECSIGpuObject object;
    SDL_GPUGraphicsPipeline *pipeline;
    u32 pitch; // bytes from one vertex to the next
    bool depth;
    bool samples; // its fragment shader reads a texture
};

/// @brief A part of the bytes that a batch of draws keeps.
typedef struct ECSIGpuPart
{
    usz start;
    usz size;
} ECSIGpuPart;

/// @brief A draw that is not sent yet. What it uses is alive until then, as freeing or changing such a thing sends the batch first.
typedef struct ECSIGpuCommand
{
    SDL_GPUGraphicsPipeline *pipeline;
    SDL_GPUBuffer *vertices; // or nullptr for the batch's own
    SDL_GPUBuffer *indices;  // or nullptr for the batch's own
    SDL_GPUTexture *texture; // or nullptr
    u32 vertexStart;         // of its vertices in the batch's own, in bytes
    u32 indexStart;          // of its indices in the batch's own, in bytes
    u32 count;
    ECSIGpuPart vertexUniforms;
    ECSIGpuPart fragmentUniforms;
    SDL_Rect clip;
    bool indexed;
    bool nearest;
    bool depth;
} ECSIGpuCommand;

static struct
{
    bool asked;                      // the device was asked for, so it is there, or cannot be made
    SDL_Renderer *owner;             // the offscreen GPU renderer that made the device
    SDL_GPUDevice *device;           // nullptr without a GPU renderer
    ECSIGpuObject **objects;         // stb_ds array of what plugins made, each at its index
    SDL_GPUSampler *linear;          // blends a texture's nearest pixels
    SDL_GPUSampler *nearest;         // takes a texture's nearest pixel
    SDL_GPUTransferBuffer *transfer; // what every upload goes through; it cycles, so SDL gives it other memory while the GPU reads what it held
    usz transferSize;                // in bytes
    SDL_GPUFence *mark;              // a command buffer that was sent, whose end is looked for, or nullptr
    usz waiting;                     // bytes that were uploaded since the mark

    // the surface that a Draw draws into now, and its batch: the draws that are not sent yet
    ECSSurface *surface;
    ECSIGpuTarget *target;
    bool clears; // the batch starts with a clear
    ECSColor clearColor;
    bool clearsDepth;        // the depth texture holds nothing of this Draw yet
    u64 batch;               // counts the batches, from 1, so an object tells whether this one uses it
    ECSIGpuCommand *draws;   // stb_ds array
    u8 *vertexBytes;         // stb_ds array: the vertices that its draws brought
    u8 *indexBytes;          // stb_ds array: the indices that they brought
    u8 *uniformBytes;        // stb_ds array: their uniform blocks
    SDL_GPUBuffer *vertices; // where vertexBytes go, or nullptr before the first
    usz verticesSize;
    SDL_GPUBuffer *indices; // where indexBytes go
    usz indicesSize;
} GPU = {.batch = 1};

/// @brief A colour as SDL's float colour, not premultiplied.
static SDL_FColor ECSIGpu_ToFColor(ECSColor color)
{
    return (SDL_FColor){(f32)((color >> 16U) & 0xFFU) / 255.0f, (f32)((color >> 8U) & 0xFFU) / 255.0f, (f32)(color & 0xFFU) / 255.0f, (f32)((color >> 24U) & 0xFFU) / 255.0f};
}

/// @brief Sends a command buffer to the GPU, after those sent before. SDL's Vulkan device frees what finished work used, such as the memory of an upload, only when a window presents
/// or a fence is waited for, so one command buffer at a time is marked with a fence, which is waited for once it is done.
static void ECSIGpu_Submit(SDL_GPUCommandBuffer *commands)
{
    if (GPU.mark == nullptr)
    {
        GPU.mark = SDL_SubmitGPUCommandBufferAndAcquireFence(commands);
        GPU.waiting = 0;
    }
    else
    {
        (void)SDL_SubmitGPUCommandBuffer(commands);
    }

    if (GPU.mark != nullptr && (GPU.waiting > OPENECS_GPU_MAX_WAITING || SDL_QueryGPUFence(GPU.device, GPU.mark)))
    {
        (void)SDL_WaitForGPUFences(GPU.device, true, &GPU.mark, 1);
        SDL_ReleaseGPUFence(GPU.device, GPU.mark);
        GPU.mark = nullptr;
    }
}

/// @brief Gives the transfer buffer's memory for an upload, of at least a size; ECSIGpu_Unmap ends writing to it.
/// @return The memory, or nullptr if there is none; SDL's error says why.
static u8 *ECSIGpu_Map(usz size)
{
    if (GPU.transferSize < size)
    {
        // it grows by twice, so a tool's largest upload settles its size
        usz grown = SDL_max(size, SDL_min(2 * GPU.transferSize, SDL_MAX_UINT32));
        const SDL_GPUTransferBufferCreateInfo info = {.usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD, .size = (Uint32)grown};
        SDL_GPUTransferBuffer *made = grown > SDL_MAX_UINT32 ? nullptr : SDL_CreateGPUTransferBuffer(GPU.device, &info);

        if (made == nullptr)
        {
            return nullptr;
        }

        if (GPU.transfer != nullptr)
        {
            SDL_ReleaseGPUTransferBuffer(GPU.device, GPU.transfer);
        }

        GPU.transfer = made;
        GPU.transferSize = grown;
    }

    GPU.waiting += size;
    return SDL_MapGPUTransferBuffer(GPU.device, GPU.transfer, true);
}

/// @brief Makes one of the batches' own buffers large enough, if it is not.
static bool ECSIGpu_GrowBuffer(SDL_GPUBuffer **buffer, usz *size, SDL_GPUBufferUsageFlags usage, usz needed)
{
    if (*size >= needed)
    {
        return true;
    }

    usz grown = SDL_max(needed, SDL_min(2 * *size, SDL_MAX_UINT32));
    const SDL_GPUBufferCreateInfo info = {.usage = usage, .size = (Uint32)grown};
    SDL_GPUBuffer *made = grown > SDL_MAX_UINT32 ? nullptr : SDL_CreateGPUBuffer(GPU.device, &info);

    if (made == nullptr)
    {
        return false;
    }

    if (*buffer != nullptr)
    {
        SDL_ReleaseGPUBuffer(GPU.device, *buffer);
    }

    *buffer = made;
    *size = grown;
    return true;
}

/// @brief Uploads the vertices and the indices that a batch's draws brought, in a copy pass of its command buffer.
static bool ECSIGpu_UploadBatch(SDL_GPUCommandBuffer *commands)
{
    usz vertexSize = arrlenu(GPU.vertexBytes);
    usz indexSize = arrlenu(GPU.indexBytes);

    if (vertexSize + indexSize == 0)
    {
        return true;
    }

    if (!ECSIGpu_GrowBuffer(&GPU.vertices, &GPU.verticesSize, SDL_GPU_BUFFERUSAGE_VERTEX, vertexSize) ||
        !ECSIGpu_GrowBuffer(&GPU.indices, &GPU.indicesSize, SDL_GPU_BUFFERUSAGE_INDEX, indexSize))
    {
        return false;
    }

    u8 *mapped = ECSIGpu_Map(vertexSize + indexSize);

    if (mapped == nullptr)
    {
        return false;
    }

    if (vertexSize > 0)
    {
        SDL_memcpy(mapped, GPU.vertexBytes, vertexSize);
    }

    if (indexSize > 0)
    {
        SDL_memcpy(mapped + vertexSize, GPU.indexBytes, indexSize);
    }

    SDL_UnmapGPUTransferBuffer(GPU.device, GPU.transfer);

    // the buffers cycle, as the GPU may still draw the batch before from them
    SDL_GPUCopyPass *copy = SDL_BeginGPUCopyPass(commands);

    if (vertexSize > 0)
    {
        const SDL_GPUTransferBufferLocation source = {.transfer_buffer = GPU.transfer};
        const SDL_GPUBufferRegion destination = {.buffer = GPU.vertices, .size = (Uint32)vertexSize};
        SDL_UploadToGPUBuffer(copy, &source, &destination, true);
    }

    if (indexSize > 0)
    {
        const SDL_GPUTransferBufferLocation source = {.transfer_buffer = GPU.transfer, .offset = (Uint32)vertexSize};
        const SDL_GPUBufferRegion destination = {.buffer = GPU.indices, .size = (Uint32)indexSize};
        SDL_UploadToGPUBuffer(copy, &source, &destination, true);
    }

    SDL_EndGPUCopyPass(copy);
    return true;
}

/// @brief Gives the depth texture of the surface that is drawn into, which it makes the first time.
static SDL_GPUTexture *ECSIGpu_GetDepth(void)
{
    if (GPU.target->depth == nullptr)
    {
        const SDL_GPUTextureCreateInfo info = {
            .type = SDL_GPU_TEXTURETYPE_2D,
            .format = SDL_GPU_TEXTUREFORMAT_D16_UNORM,
            .usage = SDL_GPU_TEXTUREUSAGE_DEPTH_STENCIL_TARGET,
            .width = (Uint32)GPU.target->width,
            .height = (Uint32)GPU.target->height,
            .layer_count_or_depth = 1,
            .num_levels = 1,
        };
        GPU.target->depth = SDL_CreateGPUTexture(GPU.device, &info);
    }

    return GPU.target->depth;
}

/// @brief Begins a render pass into the surface, with its depth texture or without. The first one of a cleared batch clears it.
static SDL_GPURenderPass *ECSIGpu_BeginPass(SDL_GPUCommandBuffer *commands, bool depth)
{
    const SDL_GPUColorTargetInfo color = {
        .texture = GPU.target->color,
        .clear_color = ECSIGpu_ToFColor(GPU.clearColor),
        .load_op = GPU.clears ? SDL_GPU_LOADOP_CLEAR : SDL_GPU_LOADOP_LOAD,
        .store_op = SDL_GPU_STOREOP_STORE,
    };
    const SDL_GPUDepthStencilTargetInfo depthTarget = {
        .texture = depth ? ECSIGpu_GetDepth() : nullptr,
        .clear_depth = 1.0f,
        .load_op = GPU.clearsDepth ? SDL_GPU_LOADOP_CLEAR : SDL_GPU_LOADOP_LOAD,
        .store_op = SDL_GPU_STOREOP_STORE,
        .stencil_load_op = SDL_GPU_LOADOP_DONT_CARE,
        .stencil_store_op = SDL_GPU_STOREOP_DONT_CARE,
    };

    if (depth && depthTarget.texture == nullptr)
    {
        return nullptr;
    }

    GPU.clears = false;
    GPU.clearsDepth = GPU.clearsDepth && !depth;
    return SDL_BeginGPURenderPass(commands, &color, 1, depth ? &depthTarget : nullptr);
}

/// @brief Draws one of the batch's draws in a render pass.
/// @param before The draw before it in the pass, whose pipeline, texture and clip stay when they are the same, or nullptr.
static void ECSIGpu_Execute(SDL_GPUCommandBuffer *commands, SDL_GPURenderPass *pass, const ECSIGpuCommand *draw, const ECSIGpuCommand *before)
{
    bool other = before == nullptr || before->pipeline != draw->pipeline;

    if (other)
    {
        SDL_BindGPUGraphicsPipeline(pass, draw->pipeline);
    }

    if (before == nullptr || SDL_memcmp(&before->clip, &draw->clip, sizeof(SDL_Rect)) != 0)
    {
        SDL_SetGPUScissor(pass, &draw->clip);
    }

    if (draw->texture != nullptr && (other || before->texture != draw->texture || before->nearest != draw->nearest))
    {
        const SDL_GPUTextureSamplerBinding binding = {.texture = draw->texture, .sampler = draw->nearest ? GPU.nearest : GPU.linear};
        SDL_BindGPUFragmentSamplers(pass, 0, &binding, 1);
    }

    if (draw->vertexUniforms.size > 0)
    {
        SDL_PushGPUVertexUniformData(commands, 0, GPU.uniformBytes + draw->vertexUniforms.start, (Uint32)draw->vertexUniforms.size);
    }

    if (draw->fragmentUniforms.size > 0)
    {
        SDL_PushGPUFragmentUniformData(commands, 0, GPU.uniformBytes + draw->fragmentUniforms.start, (Uint32)draw->fragmentUniforms.size);
    }

    const SDL_GPUBufferBinding vertices = {.buffer = draw->vertices != nullptr ? draw->vertices : GPU.vertices, .offset = draw->vertexStart};
    SDL_BindGPUVertexBuffers(pass, 0, &vertices, 1);

    if (draw->indexed)
    {
        const SDL_GPUBufferBinding indices = {.buffer = draw->indices != nullptr ? draw->indices : GPU.indices, .offset = draw->indexStart};
        SDL_BindGPUIndexBuffer(pass, &indices, SDL_GPU_INDEXELEMENTSIZE_32BIT);
        SDL_DrawGPUIndexedPrimitives(pass, draw->count, 1, 0, 0, 0);
    }
    else
    {
        SDL_DrawGPUPrimitives(pass, draw->count, 1, 0, 0);
    }
}

/// @brief Forgets the batch's draws and starts another batch.
static void ECSIGpu_StartBatch(void)
{
    arrsetlen(GPU.draws, 0);
    arrsetlen(GPU.vertexBytes, 0);
    arrsetlen(GPU.indexBytes, 0);
    arrsetlen(GPU.uniformBytes, 0);
    GPU.batch++;
}

/// @brief Sends the batch's draws to the GPU, in their order, in one command buffer: one render pass for each run of draws that need the depth texture or do not.
static void ECSIGpu_SendBatch(void)
{
    if (!GPU.clears && arrlenu(GPU.draws) == 0)
    {
        return;
    }

    SDL_GPUCommandBuffer *commands = SDL_AcquireGPUCommandBuffer(GPU.device);
    bool sent = commands != nullptr && ECSIGpu_UploadBatch(commands);
    SDL_GPURenderPass *pass = sent && arrlenu(GPU.draws) == 0 ? ECSIGpu_BeginPass(commands, false) : nullptr;

    for (usz i = 0; sent && i < arrlenu(GPU.draws); i++)
    {
        const ECSIGpuCommand *before = i == 0 ? nullptr : &GPU.draws[i - 1];

        if (before == nullptr || before->depth != GPU.draws[i].depth)
        {
            if (pass != nullptr)
            {
                SDL_EndGPURenderPass(pass);
            }

            before = nullptr;
            pass = ECSIGpu_BeginPass(commands, GPU.draws[i].depth);
            sent = pass != nullptr;
        }

        if (sent)
        {
            ECSIGpu_Execute(commands, pass, &GPU.draws[i], before);
        }
    }

    // a surface that is only cleared has a pass and no draws
    if (!sent || pass == nullptr)
    {
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "Cannot draw into a GPU surface: %s", SDL_GetError());
    }

    if (pass != nullptr)
    {
        SDL_EndGPURenderPass(pass);
    }

    if (commands != nullptr)
    {
        ECSIGpu_Submit(commands);
    }

    GPU.clears = false;
    ECSIGpu_StartBatch();
}

/// @brief Sends the batch when one of its draws uses an object that is about to change or go, so those draws get what it holds now.
static void ECSIGpu_Release(const ECSIGpuObject *object)
{
    if (object->batch == GPU.batch)
    {
        ECSIGpu_SendBatch();
    }
}

/// @brief Tells a plugin why something cannot be made or changed on the GPU.
/// @param retError The plugin's out string error, or nullptr for the log.
/// @param what What cannot be done, such as "make a texture".
/// @param why Why not.
static void ECSIGpu_Fail(ECSPlugin plugin, const char **retError, const char *what, const char *why)
{
    if (retError != nullptr)
    {
        ECS_Fail(plugin, retError, "Cannot %s: %s", what, why);
    }
    else
    {
        ECS_LogWarn(plugin, "Cannot %s: %s", what, why);
    }
}

/// @brief Makes the memory of something on the GPU for a plugin, and adds it to the objects.
/// @param retObject What was made, or nullptr.
/// @param retError The plugin's out string error, or nullptr.
/// @param what What cannot be done when it fails, such as "make a texture".
/// @return SHUResult_Ok, SHUResult_ErrNotFound without a GPU device, or SHUResult_ErrAllocation.
static SHUResult ECSIGpu_AddObject(ECSPlugin plugin, ECSIGpuKind kind, usz size, void *retObject, const char **retError, const char *what)
{
    ECSIGpuObject *object = ECSIGpu_GetDevice() == nullptr ? nullptr : SDL_calloc(1, size);
    SDL_memcpy(retObject, &object, sizeof(void *));

    if (object == nullptr)
    {
        ECSIGpu_Fail(plugin, retError, what, GPU.device == nullptr ? "OpenECS has no GPU device" : "out of memory");
        return GPU.device == nullptr ? SHUResult_ErrNotFound : SHUResult_ErrAllocation;
    }

    *object = (ECSIGpuObject){.plugin = plugin, .kind = kind, .index = arrlenu(GPU.objects)};
    arrput(GPU.objects, object);
    return SHUResult_Ok;
}

/// @brief Frees something that a plugin made on the GPU, and what it holds there.
static void ECSIGpu_DestroyObject(ECSIGpuObject *object)
{
    ECSIGpu_Release(object);

    switch (object->kind)
    {
    case ECSIGpuKind_Buffer:
        SDL_ReleaseGPUBuffer(GPU.device, ((ECSGpuBuffer)object)->buffer);
        break;
    case ECSIGpuKind_Texture:
        SDL_ReleaseGPUTexture(GPU.device, ((ECSGpuTexture)object)->texture);
        break;
    case ECSIGpuKind_Shader:
        SDL_ReleaseGPUShader(GPU.device, ((ECSGpuShader)object)->shader);
        break;
    case ECSIGpuKind_Pipeline:
        SDL_ReleaseGPUGraphicsPipeline(GPU.device, ((ECSGpuPipeline)object)->pipeline);
        break;
    }

    // the last object takes its place
    ECSIGpuObject *last = arrlast(GPU.objects);
    last->index = object->index;
    GPU.objects[object->index] = last;
    (void)arrpop(GPU.objects);
    SDL_free(object);
}

/// @brief Appends bytes to a stb_ds array of bytes, from a multiple of 16 on, which every vertex and uniform block may start at.
static ECSIGpuPart ECSIGpu_Keep(u8 **bytes, SHUSliceView added)
{
    if (added.size == 0)
    {
        return (ECSIGpuPart){0};
    }

    usz start = (arrlenu(*bytes) + 15U) & ~(usz)15U;
    arrsetlen(*bytes, start + added.size);
    SDL_memcpy(*bytes + start, added.data, added.size);
    return (ECSIGpuPart){.start = start, .size = added.size};
}

/// @brief Uploads bytes through the transfer buffer into a buffer, or into a rectangle of a texture, in a command buffer of their own.
static bool ECSIGpu_Upload(SHUSliceView bytes, const SDL_GPUBufferRegion *buffer, const SDL_GPUTextureRegion *texture)
{
    u8 *mapped = ECSIGpu_Map(bytes.size);

    if (mapped == nullptr)
    {
        return false;
    }

    SDL_memcpy(mapped, bytes.data, bytes.size);
    SDL_UnmapGPUTransferBuffer(GPU.device, GPU.transfer);
    SDL_GPUCommandBuffer *commands = SDL_AcquireGPUCommandBuffer(GPU.device);

    if (commands == nullptr)
    {
        return false;
    }

    SDL_GPUCopyPass *copy = SDL_BeginGPUCopyPass(commands);

    if (buffer != nullptr)
    {
        const SDL_GPUTransferBufferLocation source = {.transfer_buffer = GPU.transfer};
        SDL_UploadToGPUBuffer(copy, &source, buffer, false);
    }

    if (texture != nullptr)
    {
        const SDL_GPUTextureTransferInfo source = {.transfer_buffer = GPU.transfer, .pixels_per_row = texture->w, .rows_per_layer = texture->h};
        SDL_UploadToGPUTexture(copy, &source, texture, false);
    }

    SDL_EndGPUCopyPass(copy);
    ECSIGpu_Submit(commands);
    return true;
}

#pragma endregion Source Only

#pragma region Device

SDL_GPUDevice *ECSIGpu_GetDevice(void)
{
    if (GPU.asked)
    {
        return GPU.device;
    }

    GPU.asked = true;
    GPU.owner = SDL_CreateGPURenderer(nullptr, nullptr);
    GPU.device = GPU.owner == nullptr ? nullptr : SDL_GetGPURendererDevice(GPU.owner);

    if (GPU.device == nullptr)
    {
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "No GPU device (%s); GPU panels show placeholders.", SDL_GetError());
        return nullptr;
    }

    // a texture's edges are clamped
    SDL_GPUSamplerCreateInfo sampler = {
        .min_filter = SDL_GPU_FILTER_LINEAR,
        .mag_filter = SDL_GPU_FILTER_LINEAR,
        .mipmap_mode = SDL_GPU_SAMPLERMIPMAPMODE_LINEAR,
        .address_mode_u = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE,
        .address_mode_v = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE,
        .address_mode_w = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE,
    };
    GPU.linear = SDL_CreateGPUSampler(GPU.device, &sampler);
    sampler.min_filter = SDL_GPU_FILTER_NEAREST;
    sampler.mag_filter = SDL_GPU_FILTER_NEAREST;
    sampler.mipmap_mode = SDL_GPU_SAMPLERMIPMAPMODE_NEAREST;
    GPU.nearest = SDL_CreateGPUSampler(GPU.device, &sampler);
    return GPU.device;
}

void ECSIGpu_ForgetPlugin(ECSPlugin plugin)
{
    SDL_assert(plugin != nullptr);

    // from the last, as the last object takes the place of one that goes
    for (usz i = arrlenu(GPU.objects); i > 0; i--)
    {
        if (GPU.objects[i - 1]->plugin == plugin)
        {
            ECSIGpu_DestroyObject(GPU.objects[i - 1]);
        }
    }
}

void ECSIGpu_Terminate(void)
{
    SDL_assert(GPU.surface == nullptr);

    while (arrlenu(GPU.objects) > 0)
    {
        ECSIGpu_DestroyObject(arrlast(GPU.objects));
    }

    if (GPU.device != nullptr)
    {
        if (GPU.mark != nullptr)
        {
            SDL_ReleaseGPUFence(GPU.device, GPU.mark);
        }

        SDL_ReleaseGPUBuffer(GPU.device, GPU.vertices);
        SDL_ReleaseGPUBuffer(GPU.device, GPU.indices);
        SDL_ReleaseGPUTransferBuffer(GPU.device, GPU.transfer);
        SDL_ReleaseGPUSampler(GPU.device, GPU.linear);
        SDL_ReleaseGPUSampler(GPU.device, GPU.nearest);
    }

    if (GPU.owner != nullptr)
    {
        SDL_DestroyRenderer(GPU.owner);
    }

    arrfree(GPU.objects);
    arrfree(GPU.draws);
    arrfree(GPU.vertexBytes);
    arrfree(GPU.indexBytes);
    arrfree(GPU.uniformBytes);
    SDL_zero(GPU);
    GPU.batch = 1;
}

bool ECSGpu_IsAvailable(void)
{
    ECSILog_CheckMainThread(false);

    return ECSIGpu_GetDevice() != nullptr;
}

u32 ECSGpu_GetShaderCodes(void)
{
    ECSILog_CheckMainThread(0);

    SDL_GPUShaderFormat formats = ECSIGpu_GetDevice() == nullptr ? 0 : SDL_GetGPUShaderFormats(GPU.device);
    u32 codes = 0;
    codes |= (formats & SDL_GPU_SHADERFORMAT_SPIRV) != 0 ? ECSGpuShaderCode_Spirv : 0;
    codes |= (formats & SDL_GPU_SHADERFORMAT_DXBC) != 0 ? ECSGpuShaderCode_Dxbc : 0;
    codes |= (formats & SDL_GPU_SHADERFORMAT_DXIL) != 0 ? ECSGpuShaderCode_Dxil : 0;
    codes |= (formats & SDL_GPU_SHADERFORMAT_MSL) != 0 ? ECSGpuShaderCode_Msl : 0;
    return codes;
}

#pragma endregion Device

#pragma region Targets

bool ECSIGpu_MakeTarget(ECSIGpuTarget *target, i32 width, i32 height, bool copied)
{
    SDL_assert(target != nullptr);
    SDL_assert(GPU.device != nullptr);

    ECSIGpu_ReleaseTarget(target);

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
    const SDL_GPUTransferBufferCreateInfo copyInfo = {.usage = SDL_GPU_TRANSFERBUFFERUSAGE_DOWNLOAD, .size = (Uint32)width * (Uint32)height * 4};
    target->color = SDL_CreateGPUTexture(GPU.device, &info);
    target->copy = copied && target->color != nullptr ? SDL_CreateGPUTransferBuffer(GPU.device, &copyInfo) : nullptr;

    if (target->color == nullptr || (copied && target->copy == nullptr))
    {
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "Cannot create a %dx%d GPU texture: %s", width, height, SDL_GetError());
        ECSIGpu_ReleaseTarget(target);
        return false;
    }

    target->width = width;
    target->height = height;
    return true;
}

void ECSIGpu_ReleaseTarget(ECSIGpuTarget *target)
{
    SDL_assert(target != nullptr);

    if (target->copy != nullptr)
    {
        SDL_ReleaseGPUTransferBuffer(GPU.device, target->copy);
    }

    if (target->depth != nullptr)
    {
        SDL_ReleaseGPUTexture(GPU.device, target->depth);
    }

    if (target->color != nullptr)
    {
        SDL_ReleaseGPUTexture(GPU.device, target->color);
    }

    *target = (ECSIGpuTarget){0};
}

void ECSIGpu_CopyTarget(const ECSIGpuTarget *target, SDL_Texture *texture)
{
    SDL_assert(target != nullptr && target->copy != nullptr);
    SDL_assert(texture != nullptr);

    SDL_GPUCommandBuffer *commands = SDL_AcquireGPUCommandBuffer(GPU.device);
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

    const SDL_GPUTextureRegion region = {.texture = target->color, .w = (Uint32)target->width, .h = (Uint32)target->height, .d = 1};
    const SDL_GPUTextureTransferInfo destination = {.transfer_buffer = target->copy};
    SDL_DownloadFromGPUTexture(pass, &region, &destination);
    SDL_EndGPUCopyPass(pass);

    // the copy waits for the panel's commands, which were sent first, and the pixels are read once it is done
    SDL_GPUFence *fence = SDL_SubmitGPUCommandBufferAndAcquireFence(commands);

    if (fence == nullptr || !SDL_WaitForGPUFences(GPU.device, true, &fence, 1))
    {
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "Cannot copy a GPU panel: %s", SDL_GetError());
    }
    else
    {
        void *pixels = SDL_MapGPUTransferBuffer(GPU.device, target->copy, false);

        if (pixels != nullptr)
        {
            SDL_UpdateTexture(texture, nullptr, pixels, target->width * 4);
            SDL_UnmapGPUTransferBuffer(GPU.device, target->copy);
        }
    }

    if (fence != nullptr)
    {
        SDL_ReleaseGPUFence(GPU.device, fence);
    }
}

#pragma endregion Targets

#pragma region Objects

SHUResult ECSGpu_CreateBuffer(ECSPlugin plugin, ECSGpuBuffer *retBuffer, ECSGpuBufferUsage usage, SHUSliceView bytes, const char **retError)
{
    ECSILog_CheckMainThread(SHUResult_ErrAssertion);
    ECSILog_Check(plugin != nullptr, SHUResult_ErrAssertion);
    ECSILog_Check(retBuffer != nullptr, SHUResult_ErrAssertion);
    ECSILog_Check(usage == ECSGpuBufferUsage_Vertices || usage == ECSGpuBufferUsage_Indices, SHUResult_ErrAssertion);
    ECSILog_Check(bytes.data != nullptr && bytes.size > 0 && bytes.size <= SDL_MAX_UINT32, SHUResult_ErrAssertion);
    ECSILog_Check(usage != ECSGpuBufferUsage_Indices || bytes.size % sizeof(u32) == 0, SHUResult_ErrAssertion);

    *retBuffer = nullptr;
    ECSGpuBuffer buffer = nullptr;
    SHU_ReturnResult(ECSIGpu_AddObject(plugin, ECSIGpuKind_Buffer, sizeof(*buffer), &buffer, retError, "make a buffer"));
    buffer->usage = usage;
    SHU_ReturnResult(ECSGpu_UpdateBuffer(buffer, bytes, retError), ECSIGpu_DestroyObject(&buffer->object););
    *retBuffer = buffer;
    return SHUResult_Ok;
}

SHUResult ECSGpu_UpdateBuffer(ECSGpuBuffer buffer, SHUSliceView bytes, const char **retError)
{
    ECSILog_CheckMainThread(SHUResult_ErrAssertion);
    ECSILog_Check(buffer != nullptr, SHUResult_ErrAssertion);
    ECSILog_Check(bytes.data != nullptr && bytes.size > 0 && bytes.size <= SDL_MAX_UINT32, SHUResult_ErrAssertion);
    ECSILog_Check(buffer->usage != ECSGpuBufferUsage_Indices || bytes.size % sizeof(u32) == 0, SHUResult_ErrAssertion);

    ECSIGpu_Release(&buffer->object);

    // a buffer of another size is made again
    SDL_GPUBuffer *made = nullptr;

    if (buffer->size != bytes.size)
    {
        const SDL_GPUBufferCreateInfo info = {.usage = buffer->usage == ECSGpuBufferUsage_Indices ? SDL_GPU_BUFFERUSAGE_INDEX : SDL_GPU_BUFFERUSAGE_VERTEX, .size = (Uint32)bytes.size};
        made = SDL_CreateGPUBuffer(GPU.device, &info);

        if (made == nullptr)
        {
            ECSIGpu_Fail(buffer->object.plugin, retError, "make a buffer", SDL_GetError());
            return SHUResult_Err;
        }
    }

    const SDL_GPUBufferRegion region = {.buffer = made != nullptr ? made : buffer->buffer, .size = (Uint32)bytes.size};

    if (!ECSIGpu_Upload(bytes, &region, nullptr))
    {
        ECSIGpu_Fail(buffer->object.plugin, retError, "copy a buffer's bytes to the GPU", SDL_GetError());
        SDL_ReleaseGPUBuffer(GPU.device, made);
        return SHUResult_Err;
    }

    if (made != nullptr)
    {
        SDL_ReleaseGPUBuffer(GPU.device, buffer->buffer);
        buffer->buffer = made;
        buffer->size = bytes.size;
    }

    return SHUResult_Ok;
}

void ECSGpu_DestroyBuffer(ECSGpuBuffer *buffer)
{
    ECSILog_CheckMainThread();
    ECSILog_Check(buffer != nullptr);

    if (*buffer != nullptr)
    {
        ECSIGpu_DestroyObject(&(*buffer)->object);
        *buffer = nullptr;
    }
}

SHUResult ECSGpu_CreateTexture(ECSPlugin plugin, ECSGpuTexture *retTexture, i32 width, i32 height, SHUSliceView pixels, const char **retError)
{
    ECSILog_CheckMainThread(SHUResult_ErrAssertion);
    ECSILog_Check(plugin != nullptr, SHUResult_ErrAssertion);
    ECSILog_Check(retTexture != nullptr, SHUResult_ErrAssertion);
    ECSILog_Check(width > 0 && height > 0, SHUResult_ErrAssertion);
    ECSILog_Check(pixels.data != nullptr && pixels.size == (usz)width * (usz)height * 4, SHUResult_ErrAssertion);

    *retTexture = nullptr;
    ECSGpuTexture texture = nullptr;
    SHU_ReturnResult(ECSIGpu_AddObject(plugin, ECSIGpuKind_Texture, sizeof(*texture), &texture, retError, "make a texture"));
    const SDL_GPUTextureCreateInfo info = {
        .type = SDL_GPU_TEXTURETYPE_2D,
        .format = SDL_GPU_TEXTUREFORMAT_B8G8R8A8_UNORM,
        .usage = SDL_GPU_TEXTUREUSAGE_SAMPLER,
        .width = (Uint32)width,
        .height = (Uint32)height,
        .layer_count_or_depth = 1,
        .num_levels = 1,
    };
    texture->width = width;
    texture->height = height;
    texture->texture = SDL_CreateGPUTexture(GPU.device, &info);

    if (texture->texture == nullptr)
    {
        ECSIGpu_Fail(plugin, retError, "make a texture", SDL_GetError());
        ECSIGpu_DestroyObject(&texture->object);
        return SHUResult_Err;
    }

    SHU_ReturnResult(ECSGpu_UpdateTexture(texture, 0, 0, width, height, pixels, retError), ECSIGpu_DestroyObject(&texture->object););
    *retTexture = texture;
    return SHUResult_Ok;
}

SHUResult ECSGpu_UpdateTexture(ECSGpuTexture texture, i32 x, i32 y, i32 width, i32 height, SHUSliceView pixels, const char **retError)
{
    ECSILog_CheckMainThread(SHUResult_ErrAssertion);
    ECSILog_Check(texture != nullptr, SHUResult_ErrAssertion);
    ECSILog_Check(x >= 0 && y >= 0 && width > 0 && height > 0 && width <= texture->width - x && height <= texture->height - y, SHUResult_ErrAssertion);
    ECSILog_Check(pixels.data != nullptr && pixels.size == (usz)width * (usz)height * 4, SHUResult_ErrAssertion);

    ECSIGpu_Release(&texture->object);
    const SDL_GPUTextureRegion region = {.texture = texture->texture, .x = (Uint32)x, .y = (Uint32)y, .w = (Uint32)width, .h = (Uint32)height, .d = 1};

    if (!ECSIGpu_Upload(pixels, nullptr, &region))
    {
        ECSIGpu_Fail(texture->object.plugin, retError, "copy a texture's pixels to the GPU", SDL_GetError());
        return SHUResult_Err;
    }

    return SHUResult_Ok;
}

void ECSGpu_DestroyTexture(ECSGpuTexture *texture)
{
    ECSILog_CheckMainThread();
    ECSILog_Check(texture != nullptr);

    if (*texture != nullptr)
    {
        ECSIGpu_DestroyObject(&(*texture)->object);
        *texture = nullptr;
    }
}

SHUResult ECSGpu_CreateShader(ECSPlugin plugin, ECSGpuShader *retShader, const ECSGpuShaderDesc *desc, const char **retError)
{
    ECSILog_CheckMainThread(SHUResult_ErrAssertion);
    ECSILog_Check(plugin != nullptr, SHUResult_ErrAssertion);
    ECSILog_Check(retShader != nullptr, SHUResult_ErrAssertion);
    ECSILog_Check(desc != nullptr, SHUResult_ErrAssertion);
    ECSILog_Check(desc->stage == ECSGpuStage_Vertex || desc->stage == ECSGpuStage_Fragment, SHUResult_ErrAssertion);
    ECSILog_Check(desc->bytes.data != nullptr && desc->bytes.size > 0, SHUResult_ErrAssertion);
    // what a draw gives (DESIGN 5.5)
    ECSILog_Check(desc->uniformCount <= 1, SHUResult_ErrAssertion);
    ECSILog_Check(desc->samplerCount <= (desc->stage == ECSGpuStage_Fragment ? 1 : 0), SHUResult_ErrAssertion);

    *retShader = nullptr;
    SDL_GPUShaderFormat format = SDL_GPU_SHADERFORMAT_INVALID;

    switch (desc->code)
    {
    case ECSGpuShaderCode_Spirv:
        format = SDL_GPU_SHADERFORMAT_SPIRV;
        break;
    case ECSGpuShaderCode_Dxbc:
        format = SDL_GPU_SHADERFORMAT_DXBC;
        break;
    case ECSGpuShaderCode_Dxil:
        format = SDL_GPU_SHADERFORMAT_DXIL;
        break;
    case ECSGpuShaderCode_Msl:
        format = SDL_GPU_SHADERFORMAT_MSL;
        break;
    }

    ECSGpuShader shader = nullptr;
    SHU_ReturnResult(ECSIGpu_AddObject(plugin, ECSIGpuKind_Shader, sizeof(*shader), &shader, retError, "make a shader"));

    if (!ECS_Check(nullptr, (SDL_GetGPUShaderFormats(GPU.device) & format) != 0, "the GPU's driver does not take this kind of shader code; ECSGpu_GetShaderCodes gives those it takes"))
    {
        ECSIGpu_DestroyObject(&shader->object);
        return SHUResult_ErrAssertion;
    }

    const SDL_GPUShaderCreateInfo info = {
        .code_size = desc->bytes.size,
        .code = desc->bytes.data,
        .entrypoint = desc->entry != nullptr ? desc->entry : "main",
        .format = format,
        .stage = desc->stage == ECSGpuStage_Vertex ? SDL_GPU_SHADERSTAGE_VERTEX : SDL_GPU_SHADERSTAGE_FRAGMENT,
        .num_samplers = desc->samplerCount,
        .num_uniform_buffers = desc->uniformCount,
    };
    shader->stage = desc->stage;
    shader->samples = desc->samplerCount > 0;
    shader->shader = SDL_CreateGPUShader(GPU.device, &info);

    if (shader->shader == nullptr)
    {
        ECSIGpu_Fail(plugin, retError, "make a shader", SDL_GetError());
        ECSIGpu_DestroyObject(&shader->object);
        return SHUResult_Err;
    }

    *retShader = shader;
    return SHUResult_Ok;
}

void ECSGpu_DestroyShader(ECSGpuShader *shader)
{
    ECSILog_CheckMainThread();
    ECSILog_Check(shader != nullptr);

    if (*shader != nullptr)
    {
        ECSIGpu_DestroyObject(&(*shader)->object);
        *shader = nullptr;
    }
}

SHUResult ECSGpu_CreatePipeline(ECSPlugin plugin, ECSGpuPipeline *retPipeline, const ECSGpuPipelineDesc *desc, const char **retError)
{
    static const SDL_GPUVertexElementFormat formats[] = {SDL_GPU_VERTEXELEMENTFORMAT_FLOAT, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT2, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT3, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT4, SDL_GPU_VERTEXELEMENTFORMAT_UBYTE4_NORM};
    static const u32 sizes[] = {4, 8, 12, 16, 4};
    static const SDL_GPUPrimitiveType primitives[] = {SDL_GPU_PRIMITIVETYPE_TRIANGLELIST, SDL_GPU_PRIMITIVETYPE_TRIANGLESTRIP, SDL_GPU_PRIMITIVETYPE_LINELIST, SDL_GPU_PRIMITIVETYPE_LINESTRIP, SDL_GPU_PRIMITIVETYPE_POINTLIST};
    static const SDL_GPUCullMode culls[] = {SDL_GPU_CULLMODE_NONE, SDL_GPU_CULLMODE_FRONT, SDL_GPU_CULLMODE_BACK};

    ECSILog_CheckMainThread(SHUResult_ErrAssertion);
    ECSILog_Check(plugin != nullptr, SHUResult_ErrAssertion);
    ECSILog_Check(retPipeline != nullptr, SHUResult_ErrAssertion);
    ECSILog_Check(desc != nullptr, SHUResult_ErrAssertion);
    ECSILog_Check(desc->vertex != nullptr && desc->vertex->stage == ECSGpuStage_Vertex, SHUResult_ErrAssertion);
    ECSILog_Check(desc->fragment != nullptr && desc->fragment->stage == ECSGpuStage_Fragment, SHUResult_ErrAssertion);
    ECSILog_Check(desc->attributes != nullptr && desc->attributeCount > 0 && desc->attributeCount <= OPENECS_GPU_MAX_ATTRIBUTES, SHUResult_ErrAssertion);
    ECSILog_Check((usz)desc->primitive < SDL_arraysize(primitives), SHUResult_ErrAssertion);
    ECSILog_Check((usz)desc->cull < SDL_arraysize(culls), SHUResult_ErrAssertion);
    ECSILog_Check((usz)desc->blend <= ECSGpuBlend_Add, SHUResult_ErrAssertion);

    *retPipeline = nullptr;
    SDL_GPUVertexAttribute attributes[OPENECS_GPU_MAX_ATTRIBUTES] = {0};
    u32 pitch = 0;

    for (usz i = 0; i < desc->attributeCount; i++)
    {
        usz type = (usz)desc->attributes[i];
        ECSILog_Check(type < SDL_arraysize(formats), SHUResult_ErrAssertion);
        attributes[i] = (SDL_GPUVertexAttribute){.location = (Uint32)i, .format = formats[type], .offset = pitch};
        pitch += sizes[type];
    }

    ECSGpuPipeline pipeline = nullptr;
    SHU_ReturnResult(ECSIGpu_AddObject(plugin, ECSIGpuKind_Pipeline, sizeof(*pipeline), &pipeline, retError, "make a pipeline"));
    SDL_GPUBlendFactor from = desc->blend == ECSGpuBlend_Alpha ? SDL_GPU_BLENDFACTOR_SRC_ALPHA : SDL_GPU_BLENDFACTOR_ONE;
    SDL_GPUBlendFactor under = desc->blend == ECSGpuBlend_Add ? SDL_GPU_BLENDFACTOR_ONE : SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_ALPHA;
    const SDL_GPUColorTargetDescription color = {
        .format = SDL_GPU_TEXTUREFORMAT_B8G8R8A8_UNORM,
        .blend_state = {
            .enable_blend = desc->blend != ECSGpuBlend_None,
            .src_color_blendfactor = from,
            .dst_color_blendfactor = under,
            .color_blend_op = SDL_GPU_BLENDOP_ADD,
            .src_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ONE,
            .dst_alpha_blendfactor = under,
            .alpha_blend_op = SDL_GPU_BLENDOP_ADD,
        },
    };
    const SDL_GPUVertexBufferDescription buffer = {.slot = 0, .pitch = pitch, .input_rate = SDL_GPU_VERTEXINPUTRATE_VERTEX};
    const SDL_GPUGraphicsPipelineCreateInfo info = {
        .vertex_shader = desc->vertex->shader,
        .fragment_shader = desc->fragment->shader,
        .vertex_input_state = {.vertex_buffer_descriptions = &buffer, .num_vertex_buffers = 1, .vertex_attributes = attributes, .num_vertex_attributes = (Uint32)desc->attributeCount},
        .primitive_type = primitives[desc->primitive],
        .rasterizer_state = {.fill_mode = SDL_GPU_FILLMODE_FILL, .cull_mode = culls[desc->cull], .front_face = SDL_GPU_FRONTFACE_COUNTER_CLOCKWISE},
        .depth_stencil_state = {.compare_op = SDL_GPU_COMPAREOP_LESS, .enable_depth_test = desc->depth, .enable_depth_write = desc->depth},
        // a render pass has the depth texture only for the pipelines that use it
        .target_info = {
            .color_target_descriptions = &color,
            .num_color_targets = 1,
            .depth_stencil_format = desc->depth ? SDL_GPU_TEXTUREFORMAT_D16_UNORM : SDL_GPU_TEXTUREFORMAT_INVALID,
            .has_depth_stencil_target = desc->depth,
        },
    };
    pipeline->pitch = pitch;
    pipeline->depth = desc->depth;
    pipeline->samples = desc->fragment->samples;
    pipeline->pipeline = SDL_CreateGPUGraphicsPipeline(GPU.device, &info);

    if (pipeline->pipeline == nullptr)
    {
        ECSIGpu_Fail(plugin, retError, "make a pipeline", SDL_GetError());
        ECSIGpu_DestroyObject(&pipeline->object);
        return SHUResult_Err;
    }

    *retPipeline = pipeline;
    return SHUResult_Ok;
}

void ECSGpu_DestroyPipeline(ECSGpuPipeline *pipeline)
{
    ECSILog_CheckMainThread();
    ECSILog_Check(pipeline != nullptr);

    if (*pipeline != nullptr)
    {
        ECSIGpu_DestroyObject(&(*pipeline)->object);
        *pipeline = nullptr;
    }
}

#pragma endregion Objects

#pragma region Drawing

void ECSIGpu_BeginSurface(ECSSurface *surface, ECSIGpuTarget *target)
{
    SDL_assert(GPU.surface == nullptr);
    SDL_assert(surface != nullptr);
    SDL_assert(target != nullptr && target->color != nullptr);

    GPU.surface = surface;
    GPU.target = target;
    // a panel cannot tell when its texture is new, so each Draw starts with an empty one
    GPU.clears = true;
    GPU.clearColor = 0;
    GPU.clearsDepth = true;
}

void ECSIGpu_EndSurface(void)
{
    SDL_assert(GPU.surface != nullptr);

    ECSIGpu_SendBatch();
    GPU.surface = nullptr;
    GPU.target = nullptr;
}

void ECSGpu_Clear(ECSSurface *surface, ECSColor color)
{
    ECSILog_CheckMainThread();
    ECSILog_Check(surface != nullptr);

    if (!ECS_Check(nullptr, surface == GPU.surface, "the GPU draws only into the GPU surface of the Draw that runs"))
    {
        return;
    }

    // it covers the draws before it, so those not sent yet never are
    ECSIGpu_StartBatch();
    GPU.clears = true;
    GPU.clearColor = color;
    GPU.clearsDepth = true;
}

SHUResult ECSGpu_Draw(ECSSurface *surface, const ECSGpuDraw *draw)
{
    ECSILog_CheckMainThread(SHUResult_ErrAssertion);
    ECSILog_Check(surface != nullptr, SHUResult_ErrAssertion);
    ECSILog_Check(draw != nullptr, SHUResult_ErrAssertion);

    ECSGpuPipeline pipeline = draw->pipeline;
    ECSILog_Check(pipeline != nullptr, SHUResult_ErrAssertion);
    ECSILog_Check(draw->vertices == nullptr || draw->vertices->usage == ECSGpuBufferUsage_Vertices, SHUResult_ErrAssertion);
    ECSILog_Check(draw->indices == nullptr || draw->indices->usage == ECSGpuBufferUsage_Indices, SHUResult_ErrAssertion);
    ECSILog_Check(draw->vertices != nullptr || (draw->vertexBytes.data != nullptr && draw->vertexBytes.size > 0), SHUResult_ErrAssertion);
    ECSILog_Check(draw->indexBytes.data != nullptr || draw->indexBytes.size == 0, SHUResult_ErrAssertion);
    ECSILog_Check(draw->indexBytes.size % sizeof(u32) == 0, SHUResult_ErrAssertion);
    ECSILog_Check(draw->vertexUniforms.data != nullptr || draw->vertexUniforms.size == 0, SHUResult_ErrAssertion);
    ECSILog_Check(draw->fragmentUniforms.data != nullptr || draw->fragmentUniforms.size == 0, SHUResult_ErrAssertion);

    if (!ECS_Check(nullptr, surface == GPU.surface, "the GPU draws only into the GPU surface of the Draw that runs") ||
        !ECS_Check(nullptr, draw->texture != nullptr || !pipeline->samples, "a draw needs a texture, as its pipeline's fragment shader samples one"))
    {
        return SHUResult_ErrAssertion;
    }

    // without a count, a draw takes every index, or every vertex
    bool indexed = draw->indices != nullptr || draw->indexBytes.size > 0;
    usz vertexSize = draw->vertices != nullptr ? draw->vertices->size : draw->vertexBytes.size;
    usz indexSize = draw->indices != nullptr ? draw->indices->size : draw->indexBytes.size;
    usz all = indexed ? indexSize / sizeof(u32) : vertexSize / pipeline->pitch;
    usz count = draw->count == 0 ? all : SDL_min(draw->count, all);

    // nothing shows outside the surface, or outside the clip
    const SDL_Rect whole = {0, 0, surface->width, surface->height};
    const SDL_Rect given = {draw->clip.x, draw->clip.y, draw->clip.width, draw->clip.height};
    SDL_Rect clip = whole;

    if (count == 0 || (draw->clipped && !SDL_GetRectIntersection(&given, &whole, &clip)))
    {
        return SHUResult_Ok;
    }

    ECSIGpuPart vertices = draw->vertices != nullptr ? (ECSIGpuPart){0} : ECSIGpu_Keep(&GPU.vertexBytes, draw->vertexBytes);
    ECSIGpuPart indices = draw->indices != nullptr ? (ECSIGpuPart){0} : ECSIGpu_Keep(&GPU.indexBytes, draw->indexBytes);
    const ECSIGpuCommand command = {
        .pipeline = pipeline->pipeline,
        .vertices = draw->vertices != nullptr ? draw->vertices->buffer : nullptr,
        .indices = draw->indices != nullptr ? draw->indices->buffer : nullptr,
        .texture = draw->texture != nullptr ? draw->texture->texture : nullptr,
        .vertexStart = (u32)vertices.start,
        .indexStart = (u32)indices.start,
        .count = (u32)count,
        .vertexUniforms = ECSIGpu_Keep(&GPU.uniformBytes, draw->vertexUniforms),
        .fragmentUniforms = ECSIGpu_Keep(&GPU.uniformBytes, draw->fragmentUniforms),
        .clip = clip,
        .indexed = indexed,
        .nearest = draw->nearest,
        .depth = pipeline->depth,
    };
    ECSIGpuObject *used[] = {&pipeline->object, draw->vertices != nullptr ? &draw->vertices->object : nullptr, draw->indices != nullptr ? &draw->indices->object : nullptr,
                             draw->texture != nullptr ? &draw->texture->object : nullptr};

    for (usz i = 0; i < SDL_arraysize(used); i++)
    {
        if (used[i] != nullptr)
        {
            used[i]->batch = GPU.batch;
        }
    }

    usz before = arrlenu(GPU.draws);
    arrput(GPU.draws, command);
    return arrlenu(GPU.draws) > before ? SHUResult_Ok : SHUResult_ErrAllocation;
}

#pragma endregion Drawing
