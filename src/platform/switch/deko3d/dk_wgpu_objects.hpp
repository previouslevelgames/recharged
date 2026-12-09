// SPDX-License-Identifier: CC0-1.0
// Native Nintendo Switch Deko3D WebGPU backend written for recharged_nx
// (informed by open-source Switch homebrew Deko3D guides: sa2-nx, nfsmw-nx, mkdd-nx).

#pragma once

#include "dk_core.hpp"
#include "dk_shader.hpp"

#include <webgpu/webgpu.h>
#include <webgpu/webgpu_cpp.h>

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

namespace mscharged::dk {

struct DkInstance;
struct DkAdapter;
struct DkWgpuDevice;
struct DkWgpuQueue;
struct DkSurface;
struct DkBuffer;
struct DkTexture;
struct DkTextureView;
struct DkWgpuSampler;
struct DkShaderModule;
struct DkBindGroupLayout;
struct DkBindGroup;
struct DkPipelineLayout;
struct DkRenderPipeline;
struct DkComputePipeline;
struct DkCommandBuffer;
struct DkCommandEncoder;
struct DkRenderPassEncoder;
struct DkComputePassEncoder;
struct DkQuerySet;

template <typename Derived>
struct RefCounted {
    std::atomic<uint32_t> refCount{1};
    void AddRef() noexcept { refCount.fetch_add(1, std::memory_order_relaxed); }
    void Release() noexcept {
        if (refCount.fetch_sub(1, std::memory_order_acq_rel) == 1) {
            delete static_cast<Derived*>(this);
        }
    }
};

inline std::string FromStringView(WGPUStringView sv) {
    if (!sv.data || sv.length == 0) return {};
    if (sv.length == WGPU_STRLEN) return std::string(sv.data);
    return std::string(sv.data, sv.length);
}

inline WGPUStringView ToStringView(const char* s) noexcept {
    if (!s) return {nullptr, 0};
    return {s, WGPU_STRLEN};
}

struct FutureRecord {
    enum class Kind { Immediate, Fence, AsyncPipeline, Never };
    Kind kind = Kind::Immediate;
    bool completed = false;
    DkFence fence{};
    bool hasFence = false;
    std::shared_ptr<std::mutex> asyncMutex;
    std::shared_ptr<std::condition_variable> asyncCv;
    bool* asyncDoneFlag = nullptr;
    std::function<void()> invokeCallback;
};

struct DkInstance : RefCounted<DkInstance> {
    WGPULoggingCallback loggingCallback = nullptr;
    void* loggingUserdata1 = nullptr;
    void* loggingUserdata2 = nullptr;

    std::mutex futuresMutex;
    uint64_t nextFutureId = 1;
    std::unordered_map<uint64_t, FutureRecord> futures;

    uint64_t RegisterImmediateFuture(std::function<void()> cb);
    uint64_t RegisterFenceFuture(const DkFence* fence, bool hasFence, std::function<void()> cb);
    uint64_t RegisterNeverFuture();
    uint64_t ReserveFuture();
    void CompleteReservedFuture(uint64_t id, std::function<void()> cb);
    WGPUWaitStatus WaitAny(size_t count, WGPUFutureWaitInfo* infos, uint64_t timeoutNs);
    void ProcessEvents();
};

struct DkAdapter : RefCounted<DkAdapter> {
    DkInstance* instance = nullptr;
    ~DkAdapter();
};

struct DkSurface : RefCounted<DkSurface> {
    DkInstance* instance = nullptr;
    DkWgpuDevice* device = nullptr;
    void* nwindow = nullptr;
    uint32_t width = 1280;
    uint32_t height = 720;
    WGPUTextureFormat format = WGPUTextureFormat_RGBA8Unorm;
    WGPUPresentMode presentMode = WGPUPresentMode_Fifo;
    int acquiredSlot = -1;
    DkTexture* swapchainTextures[Core::kSwapchainImages]{};
    ~DkSurface();
    void ReleaseSwapchainWrappers();
};

struct DkWgpuQueue : RefCounted<DkWgpuQueue> {
    DkWgpuDevice* device = nullptr;
    ~DkWgpuQueue();
};

struct DkWgpuDevice : RefCounted<DkWgpuDevice> {
    DkInstance* instance = nullptr;
    DkAdapter* adapter = nullptr;
    Core core;
    ShaderCompiler compiler;
    DkWgpuQueue* queue = nullptr;
    uint64_t lostFutureId = 0;

    std::mutex submitMutex;
    uint64_t submitSerial = 0;
    uint64_t completedSerial = 0;
    DkFence lastFence{};
    bool hasLastFence = false;
    bool activeFrameOpen = false;
    uint32_t pendingQueueBarrierType = 0;
    uint32_t pendingQueueInvFlags = 0;
    DkBuffer* lastQueueBuf = nullptr;

    WGPULoggingCallback loggingCallback = nullptr;
    void* loggingUserdata1 = nullptr;
    void* loggingUserdata2 = nullptr;
    WGPUUncapturedErrorCallbackInfo errorCallbackInfo{};
    WGPUDeviceLostCallbackInfo lostCallbackInfo{};

    ~DkWgpuDevice();
    void EnsureFrameOpen();
    void WaitIdle();
    void ReportError(WGPUErrorType type, const char* msg);
};

struct DkBuffer : RefCounted<DkBuffer> {
    DkWgpuDevice* device = nullptr;
    uint64_t size = 0;
    WGPUBufferUsage usage = WGPUBufferUsage_None;
    DkMemBlock memBlock = nullptr;
    uint8_t* cpuAddr = nullptr;
    DkGpuAddr gpuAddr = 0;
    WGPUBufferMapState mapState = WGPUBufferMapState_Unmapped;
    size_t mappedOffset = 0;
    size_t mappedSize = 0;
    bool isCpuCached = false;
    bool destroyed = false;

    ~DkBuffer();
    void Destroy();
};

struct FormatInfo {
    DkImageFormat dkFormat = DkImageFormat_None;
    uint32_t bytesPerBlock = 4;
    uint32_t blockWidth = 1;
    uint32_t blockHeight = 1;
    bool isDepth = false;
    bool isStencil = false;
    bool isCompressed = false;
    bool isBgra = false;
};

FormatInfo TranslateTextureFormat(WGPUTextureFormat fmt) noexcept;

struct DkTexture : RefCounted<DkTexture> {
    DkWgpuDevice* device = nullptr;
    uint32_t width = 1;
    uint32_t height = 1;
    uint32_t depthOrLayers = 1;
    uint32_t mipLevelCount = 1;
    uint32_t sampleCount = 1;
    WGPUTextureDimension dimension = WGPUTextureDimension_2D;
    WGPUTextureFormat format = WGPUTextureFormat_RGBA8Unorm;
    WGPUTextureUsage usage = WGPUTextureUsage_None;
    FormatInfo formatInfo{};

    DkImage image{};
    ImageAlloc alloc{};
    bool ownsAlloc = true;
    bool destroyed = false;
    DkTextureView* defaultView = nullptr;

    ~DkTexture();
    void Destroy();
};

struct DkTextureView : RefCounted<DkTextureView> {
    DkTexture* texture = nullptr;
    WGPUTextureFormat format = WGPUTextureFormat_RGBA8Unorm;
    WGPUTextureViewDimension dimension = WGPUTextureViewDimension_2D;
    uint32_t baseMipLevel = 0;
    uint32_t mipLevelCount = 1;
    uint32_t baseArrayLayer = 0;
    uint32_t arrayLayerCount = 1;
    WGPUTextureAspect aspect = WGPUTextureAspect_All;

    DkImageView dkView{};
    uint32_t imageDescId = UINT32_MAX;

    ~DkTextureView();
};

struct DkWgpuSampler : RefCounted<DkWgpuSampler> {
    DkWgpuDevice* device = nullptr;
    DkSampler dkSampler{};
    uint32_t samplerDescId = UINT32_MAX;

    ~DkWgpuSampler();
};

struct DkShaderModule : RefCounted<DkShaderModule> {
    DkWgpuDevice* device = nullptr;
    std::string wgsl;
    uint64_t wgslHash = 0;

    ~DkShaderModule();
};

struct DkBindGroupLayout : RefCounted<DkBindGroupLayout> {
    DkWgpuDevice* device = nullptr;
    struct Entry {
        uint32_t binding = 0;
        bool isBuffer = false;
        bool hasDynamicOffset = false;
        bool isSampler = false;
        bool isTexture = false;
    };
    std::vector<Entry> entries;
    ~DkBindGroupLayout();
};

struct DkBindGroup : RefCounted<DkBindGroup> {
    DkWgpuDevice* device = nullptr;
    DkBindGroupLayout* layout = nullptr;
    struct BoundResource {
        uint32_t binding = 0;
        DkBuffer* buffer = nullptr;
        uint64_t offset = 0;
        uint64_t size = 0;
        DkWgpuSampler* sampler = nullptr;
        DkTextureView* textureView = nullptr;
    };
    std::vector<BoundResource> resources;
    std::vector<uint32_t> dynamicBindings;

    const BoundResource* Find(uint32_t binding) const noexcept;
    ~DkBindGroup();
};

struct DkPipelineLayout : RefCounted<DkPipelineLayout> {
    DkWgpuDevice* device = nullptr;
    std::vector<DkBindGroupLayout*> layouts;
    uint32_t immediateSize = 0;
    ~DkPipelineLayout();
};

struct DkRenderPipeline : RefCounted<DkRenderPipeline> {
    DkWgpuDevice* device = nullptr;
    DkPipelineLayout* layout = nullptr;

    CompiledStage vs{};
    CompiledStage fs{};
    bool hasFragment = false;
    bool valid = false;

    DkPrimitive primitive = DkPrimitive_Triangles;
    DkRasterizerState rasterizer{};
    DkMultisampleState multisample{};
    DkDepthStencilState depthStencil{};
    uint32_t stencilReadMask = 0xFF;
    uint32_t stencilWriteMask = 0xFF;
    float depthBias = 0.0f;
    float depthBiasSlopeScale = 0.0f;
    float depthBiasClamp = 0.0f;

    DkColorState colorState{};
    DkColorWriteState colorWriteState{};
    DkBlendState blendStates[DK_MAX_RENDER_TARGETS]{};
    uint32_t colorTargetCount = 0;

    std::vector<DkVtxAttribState> vtxAttribs;
    std::vector<DkVtxBufferState> vtxBuffers;

    ~DkRenderPipeline();
};

struct DkComputePipeline : RefCounted<DkComputePipeline> {
    DkWgpuDevice* device = nullptr;
    DkPipelineLayout* layout = nullptr;
    CompiledStage cs{};
    bool valid = false;
    ~DkComputePipeline();
};

struct DkQuerySet : RefCounted<DkQuerySet> {
    DkWgpuDevice* device = nullptr;
    WGPUQueryType type = WGPUQueryType_Timestamp;
    uint32_t count = 0;
    DkMemBlock memBlock = nullptr;
    uint64_t* cpuAddr = nullptr;
    DkGpuAddr gpuAddr = 0;

    ~DkQuerySet();
    void Destroy();
};

// Command recording structures (implemented in dk_wgpu_commands.cpp)
enum class RecordedCmdKind {
    RenderPass,
    ComputePass,
    CopyBufToBuf,
    CopyBufToTex,
    CopyTexToBuf,
    CopyTexToTex,
    ClearBuf,
    WriteTimestamp,
    ResolveQuerySet,
};

struct RecordedPassCmd {
    enum class Kind {
        SetPipeline,
        SetBindGroup,
        SetVertexBuffer,
        SetIndexBuffer,
        SetViewport,
        SetScissor,
        SetBlendConstant,
        SetStencilReference,
        SetImmediates,
        Draw,
        DrawIndexed,
        DrawIndirect,
        DrawIndexedIndirect,
    };
    Kind kind = Kind::Draw;
    DkRenderPipeline* renderPipeline = nullptr;
    uint32_t groupIndex = 0;
    DkBindGroup* bindGroup = nullptr;
    std::vector<uint32_t> dynamicOffsets;
    uint32_t slot = 0;
    DkBuffer* buffer = nullptr;
    uint64_t offset = 0;
    uint64_t size = 0;
    WGPUIndexFormat indexFormat = WGPUIndexFormat_Uint16;
    float f[6]{};
    uint32_t u[4]{};
    int32_t i0 = 0;
    uint8_t immData[256]{};
    uint32_t immSize = 0;
};

struct RecordedRenderPass {
    struct ColorAtt {
        DkTextureView* view = nullptr;
        DkTextureView* resolveTarget = nullptr;
        WGPULoadOp loadOp = WGPULoadOp_Clear;
        WGPUStoreOp storeOp = WGPUStoreOp_Store;
        WGPUColor clearValue{};
    };
    std::vector<ColorAtt> colors;
    bool hasDepth = false;
    DkTextureView* depthView = nullptr;
    WGPULoadOp depthLoadOp = WGPULoadOp_Clear;
    WGPUStoreOp depthStoreOp = WGPUStoreOp_Store;
    float depthClear = 1.0f;
    bool depthReadOnly = false;
    WGPULoadOp stencilLoadOp = WGPULoadOp_Clear;
    WGPUStoreOp stencilStoreOp = WGPUStoreOp_Store;
    uint32_t stencilClear = 0;
    bool stencilReadOnly = false;
    bool hasRenderArea = false;
    uint32_t renderArea[4]{};
    bool hasResolveRect = false;
    uint32_t resolveRect[6]{};
    std::vector<RecordedPassCmd> cmds;
};

struct RecordedComputeCmd {
    enum class Kind { SetPipeline, SetBindGroup, SetImmediates, Dispatch, DispatchIndirect };
    Kind kind = Kind::Dispatch;
    DkComputePipeline* pipeline = nullptr;
    uint32_t groupIndex = 0;
    DkBindGroup* bindGroup = nullptr;
    std::vector<uint32_t> dynamicOffsets;
    uint32_t x = 1, y = 1, z = 1;
    DkBuffer* buffer = nullptr;
    uint64_t offset = 0;
    uint8_t immData[256]{};
    uint32_t immSize = 0;
};

struct RecordedOp {
    RecordedCmdKind kind = RecordedCmdKind::RenderPass;
    RecordedRenderPass renderPass;
    std::vector<RecordedComputeCmd> computeCmds;
    DkBuffer* srcBuf = nullptr;
    DkBuffer* dstBuf = nullptr;
    DkTexture* srcTex = nullptr;
    DkTexture* dstTex = nullptr;
    uint64_t srcOff = 0;
    uint64_t dstOff = 0;
    uint64_t byteSize = 0;
    uint32_t srcMip = 0, dstMip = 0;
    WGPUOrigin3D srcOrigin{};
    WGPUOrigin3D dstOrigin{};
    WGPUExtent3D extent{};
    uint32_t bytesPerRow = 0;
    uint32_t rowsPerImage = 0;
    WGPUTextureAspect srcAspect = WGPUTextureAspect_All;
    WGPUTextureAspect dstAspect = WGPUTextureAspect_All;
    DkQuerySet* querySet = nullptr;
    uint32_t queryIndex = 0;
    uint32_t queryCount = 0;
};

struct DkCommandBuffer : RefCounted<DkCommandBuffer> {
    DkWgpuDevice* device = nullptr;
    std::vector<RecordedOp> ops;
    ~DkCommandBuffer();
};

struct DkCommandEncoder : RefCounted<DkCommandEncoder> {
    DkWgpuDevice* device = nullptr;
    std::vector<RecordedOp> ops;
    ~DkCommandEncoder();
};

struct DkRenderPassEncoder : RefCounted<DkRenderPassEncoder> {
    DkCommandEncoder* encoder = nullptr;
    RecordedRenderPass pass;
    bool ended = false;
    ~DkRenderPassEncoder();
};

struct DkComputePassEncoder : RefCounted<DkComputePassEncoder> {
    DkCommandEncoder* encoder = nullptr;
    std::vector<RecordedComputeCmd> cmds;
    bool ended = false;
    ~DkComputePassEncoder();
};

// Pipeline builders
bool BuildRenderPipeline(DkRenderPipeline* out, const WGPURenderPipelineDescriptor* desc);
bool BuildComputePipeline(DkComputePipeline* out, const WGPUComputePipelineDescriptor* desc);

}  // namespace mscharged::dk
