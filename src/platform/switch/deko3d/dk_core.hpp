// SPDX-License-Identifier: CC0-1.0
// Native Nintendo Switch Deko3D WebGPU backend written for recharged_nx
// (informed by open-source Switch homebrew Deko3D guides: sa2-nx, nfsmw-nx, mkdd-nx).

#pragma once

#include <deko3d.h>
#include <switch.h>

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <vector>

namespace mscharged::dk {

inline constexpr uint32_t AlignUp(uint32_t v, uint32_t a) noexcept {
    return (v + a - 1u) & ~(a - 1u);
}

inline constexpr uint64_t AlignUp64(uint64_t v, uint64_t a) noexcept {
    return (v + a - 1ull) & ~(a - 1ull);
}

struct ImageAlloc {
    uint32_t heapIndex = UINT32_MAX;
    uint32_t offset = 0;
    uint32_t size = 0;
    DkMemBlock block = nullptr;
};

struct UploadSlice {
    DkGpuAddr gpuAddr = 0;
    void* cpuAddr = nullptr;
    uint32_t size = 0;
};

enum class ProfKind : uint8_t {
    PassMain = 0,
    PassOff = 1,
    CopyB2B = 2,
    CopyB2T = 3,
    CopyT2B = 4,
    CopyT2T = 5,
    Compute = 6,
    ClearBuf = 7,
    SlowDraw = 8,
};

struct ProfSpan {
    ProfKind kind = ProfKind::PassOff;
    uint16_t w = 0;
    uint16_t h = 0;
    uint8_t samples = 1;
    uint8_t texFmt = 0;
    uint8_t texMips = 0;
    uint16_t texW = 0;
    uint16_t texH = 0;
    uint32_t draws = 0;
    uint32_t pipeFlags = 0;
    uint64_t fsHash = 0;
};

struct FrameSlot {
    static constexpr uint32_t kCmdMemSize = 4u * 1024u * 1024u;
    static constexpr uint32_t kCmdMemSlack = 256u; // deko3d 0.5.0 overrun slack
    static constexpr uint32_t kUploadSize = 16u * 1024u * 1024u;
    static constexpr uint32_t kMaxProfSpans = 256u;

    DkCmdBuf cmdBuf = nullptr;
    DkMemBlock cmdMem = nullptr;
    std::vector<DkMemBlock> overflowCmdBlocks;

    DkMemBlock uploadMem = nullptr;
    uint8_t* uploadCpu = nullptr;
    DkGpuAddr uploadGpu = 0;
    uint32_t uploadOffset = 0;
    std::vector<DkMemBlock> overflowUploadBlocks;

    DkFence fence{};
    bool fencePending = false;
    uint64_t submitSerial = 0;

    std::vector<DkMemBlock> deferredBlocks;
    std::vector<ImageAlloc> deferredImages;
    std::vector<uint32_t> deferredImageDescs;
    std::vector<uint32_t> deferredSamplerDescs;

    DkMemBlock profMem = nullptr;
    uint64_t* profCpu = nullptr;
    DkGpuAddr profGpu = 0;
    uint32_t profSpanCount = 0;
    ProfSpan profSpans[kMaxProfSpans]{};
};

class Core {
  public:
    static constexpr uint32_t kFrameSlots = 3;
    static constexpr uint32_t kMaxImageDescriptors = 4096;
    static constexpr uint32_t kMaxSamplerDescriptors = 512;
    static constexpr uint32_t kImageHeapChunkSize = 32u * 1024u * 1024u;
    static constexpr uint32_t kCodePoolChunkSize = 16u * 1024u * 1024u;
    static constexpr uint32_t kPerWarpScratchSize = 32u * DK_PER_WARP_SCRATCH_MEM_ALIGNMENT;
    static constexpr uint32_t kSwapchainImages = 3;

    Core() = default;
    ~Core();

    Core(const Core&) = delete;
    Core& operator=(const Core&) = delete;

    bool Initialize();
    void Shutdown();

    DkDevice Device() const noexcept { return m_device; }
    DkQueue Queue() const noexcept { return m_queue; }

    // Frame slot & upload ring
    FrameSlot& ActiveSlot() noexcept { return m_slots[m_activeSlot]; }
    void BeginFrameSlot();
    void AdvanceFrameSlot(uint64_t submitSerial);
    UploadSlice AllocUpload(uint32_t size, uint32_t alignment = 256u);

    // Raw memblock helpers
    DkMemBlock CreateMemBlock(uint32_t size, uint32_t flags, const char* tag);
    void DeferFreeMemBlock(DkMemBlock block);

    // Image sub-allocator
    ImageAlloc AllocImage(uint32_t size, uint32_t alignment);
    void DeferFreeImage(ImageAlloc alloc);

    // Descriptor tables
    uint32_t AllocImageDescriptor(const DkImageView& view, bool usesLoadOrStore = false);
    void DeferFreeImageDescriptor(uint32_t id);
    uint32_t AllocSamplerDescriptor(const DkSampler& sampler);
    void DeferFreeSamplerDescriptor(uint32_t id);
    uint32_t DummySamplerId() const noexcept { return m_dummySamplerId; }

    DkGpuAddr ImageDescriptorTableGpu() const noexcept { return m_imageDescGpu; }
    DkGpuAddr SamplerDescriptorTableGpu() const noexcept { return m_samplerDescGpu; }
    uint64_t DescriptorEpoch() const noexcept { return m_descriptorEpoch.load(std::memory_order_acquire); }

    // Shader code pool
    bool UploadShader(const std::vector<uint8_t>& dksh, DkShader& outShader, const char* label);
    uint64_t CodeEpoch() const noexcept { return m_codeEpoch.load(std::memory_order_acquire); }

    // Swapchain
    bool ConfigureSwapchain(uint32_t width, uint32_t height, DkImageFormat format, uint32_t swapInterval);
    int AcquireSwapchainImage();
    void PresentSwapchainImage(int slot);
    DkImage* SwapchainImage(int slot) noexcept {
        return (slot >= 0 && slot < int(kSwapchainImages)) ? &m_swapchainImages[slot] : nullptr;
    }
    DkImageFormat SwapchainFormat() const noexcept { return m_swapchainFormat; }
    uint32_t SwapchainWidth() const noexcept { return m_swapchainWidth; }
    uint32_t SwapchainHeight() const noexcept { return m_swapchainHeight; }

    std::mutex& QueueMutex() noexcept { return m_queueMutex; }

  private:
    struct ImageHeapChunk {
        struct FreeSpan {
            uint32_t offset;
            uint32_t size;
        };
        DkMemBlock block = nullptr;
        uint32_t totalSize = 0;
        std::vector<FreeSpan> freeSpans;
    };

    struct CodePoolChunk {
        DkMemBlock block = nullptr;
        uint8_t* cpuBase = nullptr;
        uint32_t used = 0;
        uint32_t total = 0;
    };

    static void DebugCallback(void* userData, const char* context, DkResult result, const char* message);
    static void AddCmdMemCallback(void* userData, DkCmdBuf cmdbuf, size_t minReqSize);

    // The frame being recorded may use what is released now; between frames the
    // last submitted one does. Needs m_deferMutex.
    FrameSlot& LastUseSlot() noexcept {
        return m_slots[m_frameOpen ? m_activeSlot : (m_activeSlot + kFrameSlots - 1) % kFrameSlots];
    }
    void FlushDeferredSlot(FrameSlot& slot);
    void FreeImageImmediate(const ImageAlloc& alloc);
    void DestroySwapchain();

    DkDevice m_device = nullptr;
    DkQueue m_queue = nullptr;
    bool m_initialized = false;

    FrameSlot m_slots[kFrameSlots]{};
    uint32_t m_activeSlot = 0;
    bool m_frameOpen = false;
    std::mutex m_deferMutex;
    std::mutex m_queueMutex;

    // Image sub-allocator
    std::mutex m_imageHeapMutex;
    std::vector<ImageHeapChunk> m_imageHeaps;

    // Descriptor tables
    std::mutex m_descMutex;
    DkMemBlock m_imageDescBlock = nullptr;
    DkImageDescriptor* m_imageDescCpu = nullptr;
    DkGpuAddr m_imageDescGpu = 0;
    std::vector<uint32_t> m_freeImageDescs;

    DkMemBlock m_samplerDescBlock = nullptr;
    DkSamplerDescriptor* m_samplerDescCpu = nullptr;
    DkGpuAddr m_samplerDescGpu = 0;
    std::vector<uint32_t> m_freeSamplerDescs;
    uint32_t m_dummySamplerId = 0;
    std::atomic<uint64_t> m_descriptorEpoch{1};

    // Code pool
    std::mutex m_codeMutex;
    std::vector<CodePoolChunk> m_codePools;
    std::atomic<uint64_t> m_codeEpoch{1};

    // Swapchain
    DkSwapchain m_swapchain = nullptr;
    DkMemBlock m_swapchainBlock = nullptr;
    DkImage m_swapchainImages[kSwapchainImages]{};
    uint32_t m_swapchainWidth = 0;
    uint32_t m_swapchainHeight = 0;
    DkImageFormat m_swapchainFormat = DkImageFormat_RGBA8_Unorm;
    uint32_t m_swapInterval = 1;
};

}  // namespace mscharged::dk
