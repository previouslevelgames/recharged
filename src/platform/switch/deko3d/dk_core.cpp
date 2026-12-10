// SPDX-License-Identifier: CC0-1.0
// Native Nintendo Switch Deko3D WebGPU backend written for recharged_nx
// (informed by open-source Switch homebrew Deko3D guides: sa2-nx, nfsmw-nx, mkdd-nx).

#include "dk_core.hpp"

#include <algorithm>
#include <cstdio>
#include <cstring>

namespace mscharged::dk {

namespace {
struct CmdBufCallbackData {
    Core* core;
    uint32_t slotIndex;
};
CmdBufCallbackData g_cmdCallbacks[Core::kFrameSlots];
}  // namespace

Core::~Core() {
    Shutdown();
}

void Core::DebugCallback(void*, const char* context, DkResult result, const char* message) {
    std::fprintf(stderr, "[deko3d] %s (result=%d): %s\n", context ? context : "?", int(result),
                 message ? message : "");
}

void Core::AddCmdMemCallback(void* userData, DkCmdBuf cmdbuf, size_t minReqSize) {
    auto* info = static_cast<CmdBufCallbackData*>(userData);
    Core* core = info->core;
    FrameSlot& slot = core->m_slots[info->slotIndex];
    const uint32_t req = static_cast<uint32_t>(minReqSize) + FrameSlot::kCmdMemSlack;
    const uint32_t blockSize = AlignUp(std::max(req, 1024u * 1024u), DK_MEMBLOCK_ALIGNMENT);
    DkMemBlock block = core->CreateMemBlock(blockSize, DkMemBlockFlags_CpuUncached | DkMemBlockFlags_GpuCached,
                                            "cmd_overflow");
    if (!block) {
        std::fprintf(stderr, "[deko3d] fatal: failed to grow command memory (%u bytes)\n", blockSize);
        return;
    }
    slot.overflowCmdBlocks.push_back(block);
    dkCmdBufAddMemory(cmdbuf, block, 0, blockSize - FrameSlot::kCmdMemSlack);
}

bool Core::Initialize() {
    if (m_initialized) return true;

    DkDeviceMaker devMaker;
    dkDeviceMakerDefaults(&devMaker);
    devMaker.cbDebug = DebugCallback;
    devMaker.flags = DkDeviceFlags_DepthZeroToOne | DkDeviceFlags_OriginUpperLeft;
    m_device = dkDeviceCreate(&devMaker);
    if (!m_device) {
        std::fprintf(stderr, "[deko3d] dkDeviceCreate failed\n");
        return false;
    }

    DkQueueMaker queueMaker;
    dkQueueMakerDefaults(&queueMaker, m_device);
    queueMaker.flags = DkQueueFlags_Graphics | DkQueueFlags_Compute | DkQueueFlags_MediumPrio | DkQueueFlags_EnableZcull;
    queueMaker.commandMemorySize = 256u * 1024u;
    queueMaker.flushThreshold = 32u * 1024u;
    queueMaker.perWarpScratchMemorySize = kPerWarpScratchSize;
    m_queue = dkQueueCreate(&queueMaker);
    if (!m_queue) {
        std::fprintf(stderr, "[deko3d] dkQueueCreate failed\n");
        Shutdown();
        return false;
    }

    // Descriptor tables
    const uint32_t imageTableBytes = AlignUp(kMaxImageDescriptors * sizeof(DkImageDescriptor), DK_MEMBLOCK_ALIGNMENT);
    m_imageDescBlock =
        CreateMemBlock(imageTableBytes, DkMemBlockFlags_CpuUncached | DkMemBlockFlags_GpuCached, "img_descs");
    const uint32_t samplerTableBytes =
        AlignUp(kMaxSamplerDescriptors * sizeof(DkSamplerDescriptor), DK_MEMBLOCK_ALIGNMENT);
    m_samplerDescBlock =
        CreateMemBlock(samplerTableBytes, DkMemBlockFlags_CpuUncached | DkMemBlockFlags_GpuCached, "samp_descs");
    if (!m_imageDescBlock || !m_samplerDescBlock) {
        Shutdown();
        return false;
    }
    m_imageDescCpu = static_cast<DkImageDescriptor*>(dkMemBlockGetCpuAddr(m_imageDescBlock));
    m_imageDescGpu = dkMemBlockGetGpuAddr(m_imageDescBlock);
    std::memset(m_imageDescCpu, 0, imageTableBytes);

    m_samplerDescCpu = static_cast<DkSamplerDescriptor*>(dkMemBlockGetCpuAddr(m_samplerDescBlock));
    m_samplerDescGpu = dkMemBlockGetGpuAddr(m_samplerDescBlock);
    std::memset(m_samplerDescCpu, 0, samplerTableBytes);

    m_freeImageDescs.reserve(kMaxImageDescriptors);
    for (uint32_t i = kMaxImageDescriptors; i > 0; --i) {
        m_freeImageDescs.push_back(i - 1);
    }
    m_freeSamplerDescs.reserve(kMaxSamplerDescriptors);
    for (uint32_t i = kMaxSamplerDescriptors; i > 0; --i) {
        m_freeSamplerDescs.push_back(i - 1);
    }

    // Reserve sampler slot 0 as dummy nearest/clamp sampler
    DkSampler dummySampler;
    dkSamplerDefaults(&dummySampler);
    dummySampler.wrapMode[0] = DkWrapMode_ClampToEdge;
    dummySampler.wrapMode[1] = DkWrapMode_ClampToEdge;
    dummySampler.wrapMode[2] = DkWrapMode_ClampToEdge;
    m_dummySamplerId = AllocSamplerDescriptor(dummySampler);

    // Frame slots
    for (uint32_t i = 0; i < kFrameSlots; ++i) {
        FrameSlot& slot = m_slots[i];
        slot.cmdMem =
            CreateMemBlock(FrameSlot::kCmdMemSize, DkMemBlockFlags_CpuUncached | DkMemBlockFlags_GpuCached, "cmd");
        slot.uploadMem =
            CreateMemBlock(FrameSlot::kUploadSize, DkMemBlockFlags_CpuUncached | DkMemBlockFlags_GpuCached, "upload");
        if (!slot.cmdMem || !slot.uploadMem) {
            Shutdown();
            return false;
        }
        slot.uploadCpu = static_cast<uint8_t*>(dkMemBlockGetCpuAddr(slot.uploadMem));
        slot.uploadGpu = dkMemBlockGetGpuAddr(slot.uploadMem);
        slot.profMem =
            CreateMemBlock(8192u, DkMemBlockFlags_CpuUncached | DkMemBlockFlags_GpuCached, "prof");
        if (slot.profMem) {
            slot.profCpu = static_cast<uint64_t*>(dkMemBlockGetCpuAddr(slot.profMem));
            slot.profGpu = dkMemBlockGetGpuAddr(slot.profMem);
        }

        g_cmdCallbacks[i] = {this, i};
        DkCmdBufMaker cmdMaker;
        dkCmdBufMakerDefaults(&cmdMaker, m_device);
        cmdMaker.userData = &g_cmdCallbacks[i];
        cmdMaker.cbAddMem = AddCmdMemCallback;
        slot.cmdBuf = dkCmdBufCreate(&cmdMaker);
        if (!slot.cmdBuf) {
            Shutdown();
            return false;
        }
        dkCmdBufAddMemory(slot.cmdBuf, slot.cmdMem, 0, FrameSlot::kCmdMemSize - FrameSlot::kCmdMemSlack);
    }

    m_initialized = true;
    std::fprintf(stderr, "[deko3d] Core initialized (3 frame slots, ZCULL enabled)\n");
    return true;
}

void Core::Shutdown() {
    if (m_queue) {
        std::lock_guard<std::mutex> qlock(m_queueMutex);
        dkQueueWaitIdle(m_queue);
    }

    DestroySwapchain();

    for (uint32_t i = 0; i < kFrameSlots; ++i) {
        FrameSlot& slot = m_slots[i];
        FlushDeferredSlot(slot);
        if (slot.cmdBuf) {
            dkCmdBufDestroy(slot.cmdBuf);
            slot.cmdBuf = nullptr;
        }
        if (slot.cmdMem) {
            dkMemBlockDestroy(slot.cmdMem);
            slot.cmdMem = nullptr;
        }
        if (slot.uploadMem) {
            dkMemBlockDestroy(slot.uploadMem);
            slot.uploadMem = nullptr;
        }
        if (slot.profMem) {
            dkMemBlockDestroy(slot.profMem);
            slot.profMem = nullptr;
        }
        slot.profCpu = nullptr;
        slot.profGpu = 0;
        slot.profSpanCount = 0;
        slot.uploadCpu = nullptr;
        slot.uploadGpu = 0;
        slot.uploadOffset = 0;
        slot.fencePending = false;
    }

    {
        std::lock_guard<std::mutex> lock(m_codeMutex);
        for (auto& chunk : m_codePools) {
            if (chunk.block) dkMemBlockDestroy(chunk.block);
        }
        m_codePools.clear();
    }

    {
        std::lock_guard<std::mutex> lock(m_imageHeapMutex);
        for (auto& heap : m_imageHeaps) {
            if (heap.block) dkMemBlockDestroy(heap.block);
        }
        m_imageHeaps.clear();
    }

    if (m_imageDescBlock) {
        dkMemBlockDestroy(m_imageDescBlock);
        m_imageDescBlock = nullptr;
    }
    if (m_samplerDescBlock) {
        dkMemBlockDestroy(m_samplerDescBlock);
        m_samplerDescBlock = nullptr;
    }

    if (m_queue) {
        dkQueueDestroy(m_queue);
        m_queue = nullptr;
    }
    if (m_device) {
        dkDeviceDestroy(m_device);
        m_device = nullptr;
    }
    m_initialized = false;
}

DkMemBlock Core::CreateMemBlock(uint32_t size, uint32_t flags, const char* tag) {
    if (!m_device || size == 0) return nullptr;
    DkMemBlockMaker maker;
    dkMemBlockMakerDefaults(&maker, m_device, AlignUp(size, DK_MEMBLOCK_ALIGNMENT));
    maker.flags = flags;
    DkMemBlock block = dkMemBlockCreate(&maker);
    if (!block) {
        std::fprintf(stderr, "[deko3d] dkMemBlockCreate failed for %s (%u bytes, flags=0x%x)\n", tag ? tag : "?",
                     maker.size, flags);
    }
    return block;
}

void Core::FlushDeferredSlot(FrameSlot& slot) {
    std::lock_guard<std::mutex> lock(m_deferMutex);
    for (DkMemBlock b : slot.overflowCmdBlocks) {
        if (b) dkMemBlockDestroy(b);
    }
    slot.overflowCmdBlocks.clear();

    for (DkMemBlock b : slot.overflowUploadBlocks) {
        if (b) dkMemBlockDestroy(b);
    }
    slot.overflowUploadBlocks.clear();

    for (DkMemBlock b : slot.deferredBlocks) {
        if (b) dkMemBlockDestroy(b);
    }
    slot.deferredBlocks.clear();

    for (const ImageAlloc& img : slot.deferredImages) {
        FreeImageImmediate(img);
    }
    slot.deferredImages.clear();

    if (!slot.deferredImageDescs.empty()) {
        std::lock_guard<std::mutex> dlock(m_descMutex);
        for (uint32_t id : slot.deferredImageDescs) {
            m_freeImageDescs.push_back(id);
        }
        slot.deferredImageDescs.clear();
    }
    if (!slot.deferredSamplerDescs.empty()) {
        std::lock_guard<std::mutex> dlock(m_descMutex);
        for (uint32_t id : slot.deferredSamplerDescs) {
            if (id != m_dummySamplerId) m_freeSamplerDescs.push_back(id);
        }
        slot.deferredSamplerDescs.clear();
    }
}

void Core::BeginFrameSlot() {
    FrameSlot& slot = m_slots[m_activeSlot];
    if (slot.fencePending) {
        dkFenceWait(&slot.fence, -1);
        slot.fencePending = false;
        if (slot.profCpu && slot.profSpanCount > 0) {
            static struct {
                uint64_t ns[8]{};
                uint64_t passes = 0;
                uint64_t draws = 0;
                uint32_t frames = 0;
                uint32_t msaaMax = 1;
                uint32_t maxW = 0;
                uint32_t maxH = 0;
                struct Bucket {
                    uint16_t w = 0;
                    uint16_t h = 0;
                    uint8_t samples = 1;
                    uint8_t isMain = 0;
                    uint32_t count = 0;
                    uint64_t draws = 0;
                    uint64_t ns = 0;
                } buckets[8]{};
                uint32_t bucketCount = 0;
            } s_gpuProf;
            static uint32_t s_slowCooldown = 0;
            if (s_slowCooldown > 0) --s_slowCooldown;
            bool printedSlow = false;
            for (uint32_t i = 0; i < slot.profSpanCount; ++i) {
                const uint64_t t0 = slot.profCpu[i * 4u + 1u];
                const uint64_t t1 = slot.profCpu[i * 4u + 3u];
                const uint64_t dt = (t1 >= t0) ? dkTimestampToNs(t1 - t0) : 0;
                const ProfSpan& sp = slot.profSpans[i];
                if (sp.kind == ProfKind::SlowDraw) {
                    if (dt > 5'000'000ull && s_slowCooldown == 0) {
                        std::fprintf(stderr, "[dk-slow-draw] #%u(%ux%u) count=%u tex=%ux%u(f=%u,m=%u) pf=%08x fs=%016llx gpu=%.2fms\n",
                                     sp.h, sp.w, sp.samples, sp.draws,
                                     sp.texW, sp.texH, sp.texFmt, sp.texMips, sp.pipeFlags,
                                     static_cast<unsigned long long>(sp.fsHash), dt / 1e6);
                        printedSlow = true;
                    }
                    continue;
                }
                s_gpuProf.ns[static_cast<size_t>(sp.kind)] += dt;
                if (sp.kind == ProfKind::PassMain || sp.kind == ProfKind::PassOff) {
                    ++s_gpuProf.passes;
                    s_gpuProf.draws += sp.draws;
                    if (sp.samples > s_gpuProf.msaaMax) s_gpuProf.msaaMax = sp.samples;
                    if (sp.w > s_gpuProf.maxW) s_gpuProf.maxW = sp.w;
                    if (sp.h > s_gpuProf.maxH) s_gpuProf.maxH = sp.h;
                    const uint8_t isMain = (sp.kind == ProfKind::PassMain) ? 1u : 0u;
                    uint32_t bi = 0;
                    for (; bi < s_gpuProf.bucketCount; ++bi) {
                        const auto& b = s_gpuProf.buckets[bi];
                        if (b.w == sp.w && b.h == sp.h && b.samples == sp.samples && b.isMain == isMain) break;
                    }
                    if (bi == s_gpuProf.bucketCount && s_gpuProf.bucketCount < 8u) {
                        auto& nb = s_gpuProf.buckets[s_gpuProf.bucketCount++];
                        nb.w = sp.w;
                        nb.h = sp.h;
                        nb.samples = sp.samples;
                        nb.isMain = isMain;
                    }
                    if (bi < s_gpuProf.bucketCount) {
                        s_gpuProf.buckets[bi].count++;
                        s_gpuProf.buckets[bi].draws += sp.draws;
                        s_gpuProf.buckets[bi].ns += dt;
                    }
                }
            }
            if (printedSlow) s_slowCooldown = 60;
            if (++s_gpuProf.frames >= 120) {
                const double inv = 1.0 / (static_cast<double>(s_gpuProf.frames) * 1e6);
                const double invF = 1.0 / static_cast<double>(s_gpuProf.frames);
                uint64_t totalNs = 0;
                for (uint64_t v : s_gpuProf.ns) totalNs += v;
                std::fprintf(
                    stderr,
                    "[dk-gpu] total=%.2fms main=%.2f off=%.2f b2b=%.2f b2t=%.2f t2t=%.2f comp=%.2f passes=%.1f draws=%.0f msaa=%u max=%ux%u\n",
                    totalNs * inv,
                    s_gpuProf.ns[static_cast<size_t>(ProfKind::PassMain)] * inv,
                    s_gpuProf.ns[static_cast<size_t>(ProfKind::PassOff)] * inv,
                    s_gpuProf.ns[static_cast<size_t>(ProfKind::CopyB2B)] * inv,
                    s_gpuProf.ns[static_cast<size_t>(ProfKind::CopyB2T)] * inv,
                    s_gpuProf.ns[static_cast<size_t>(ProfKind::CopyT2T)] * inv,
                    s_gpuProf.ns[static_cast<size_t>(ProfKind::Compute)] * inv,
                    static_cast<double>(s_gpuProf.passes) / s_gpuProf.frames,
                    static_cast<double>(s_gpuProf.draws) / s_gpuProf.frames,
                    s_gpuProf.msaaMax, s_gpuProf.maxW, s_gpuProf.maxH);
                char passBuf[512];
                int pos = std::snprintf(passBuf, sizeof(passBuf), "[dk-passes]");
                for (uint32_t bi = 0; bi < s_gpuProf.bucketCount && pos > 0 && pos < static_cast<int>(sizeof(passBuf)) - 64; ++bi) {
                    const auto& b = s_gpuProf.buckets[bi];
                    pos += std::snprintf(passBuf + pos, sizeof(passBuf) - static_cast<size_t>(pos),
                                         " %s(%ux%ux%u)=%.2fms/%.1fx/%.0fd",
                                         b.isMain ? "M" : "O", b.w, b.h, b.samples,
                                         b.ns * inv, b.count * invF, b.draws * invF);
                }
                std::fprintf(stderr, "%s\n", passBuf);
                // Print top 4 slowest individual spans from the current slot
                struct TopSpan {
                    uint32_t idx = 0;
                    uint16_t w = 0;
                    uint16_t h = 0;
                    uint32_t draws = 0;
                    uint64_t ns = 0;
                    uint8_t kind = 0;
                } top[4]{};
                for (uint32_t i = 0; i < slot.profSpanCount; ++i) {
                    const uint64_t t0 = slot.profCpu[i * 4u + 1u];
                    const uint64_t t1 = slot.profCpu[i * 4u + 3u];
                    const uint64_t dt = (t1 >= t0) ? dkTimestampToNs(t1 - t0) : 0;
                    const ProfSpan& sp = slot.profSpans[i];
                    if (dt > top[3].ns) {
                        top[3] = {i, sp.w, sp.h, sp.draws, dt, static_cast<uint8_t>(sp.kind)};
                        for (int j = 2; j >= 0; --j) {
                            if (top[j + 1].ns > top[j].ns) std::swap(top[j + 1], top[j]);
                        }
                    }
                }
                std::fprintf(
                    stderr,
                    "[dk-top] #%u(%ux%u,%ud,k%u)=%.2fms #%u(%ux%u,%ud,k%u)=%.2fms #%u(%ux%u,%ud,k%u)=%.2fms #%u(%ux%u,%ud,k%u)=%.2fms\n",
                    top[0].idx, top[0].w, top[0].h, top[0].draws, top[0].kind, top[0].ns / 1e6,
                    top[1].idx, top[1].w, top[1].h, top[1].draws, top[1].kind, top[1].ns / 1e6,
                    top[2].idx, top[2].w, top[2].h, top[2].draws, top[2].kind, top[2].ns / 1e6,
                    top[3].idx, top[3].w, top[3].h, top[3].draws, top[3].kind, top[3].ns / 1e6);
                s_gpuProf = {};
            }
        }
    }
    slot.profSpanCount = 0;
    FlushDeferredSlot(slot);
    dkCmdBufClear(slot.cmdBuf);
    dkCmdBufAddMemory(slot.cmdBuf, slot.cmdMem, 0, FrameSlot::kCmdMemSize - FrameSlot::kCmdMemSlack);
    slot.uploadOffset = 0;
}

void Core::AdvanceFrameSlot(uint64_t submitSerial) {
    FrameSlot& slot = m_slots[m_activeSlot];
    slot.submitSerial = submitSerial;
    slot.fencePending = true;
    m_activeSlot = (m_activeSlot + 1) % kFrameSlots;
}

UploadSlice Core::AllocUpload(uint32_t size, uint32_t alignment) {
    FrameSlot& slot = m_slots[m_activeSlot];
    const uint32_t align = std::max(alignment, 16u);
    const uint32_t alignedOff = AlignUp(slot.uploadOffset, align);
    if (alignedOff + size <= FrameSlot::kUploadSize) {
        slot.uploadOffset = alignedOff + size;
        return {slot.uploadGpu + alignedOff, slot.uploadCpu + alignedOff, size};
    }

    const uint32_t blockSize = AlignUp(std::max(size, 4u * 1024u * 1024u), DK_MEMBLOCK_ALIGNMENT);
    DkMemBlock extra =
        CreateMemBlock(blockSize, DkMemBlockFlags_CpuUncached | DkMemBlockFlags_GpuCached, "upload_overflow");
    if (!extra) return {};
    slot.overflowUploadBlocks.push_back(extra);
    return {dkMemBlockGetGpuAddr(extra), dkMemBlockGetCpuAddr(extra), size};
}

void Core::DeferFreeMemBlock(DkMemBlock block) {
    if (!block) return;
    std::lock_guard<std::mutex> lock(m_deferMutex);
    // Queue onto the slot that will retire last (prev slot in circular order).
    const uint32_t slotIdx = (m_activeSlot + kFrameSlots - 1) % kFrameSlots;
    m_slots[slotIdx].deferredBlocks.push_back(block);
}

ImageAlloc Core::AllocImage(uint32_t size, uint32_t alignment) {
    std::lock_guard<std::mutex> lock(m_imageHeapMutex);
    const uint32_t align = std::max(alignment, 4096u);
    for (uint32_t hi = 0; hi < m_imageHeaps.size(); ++hi) {
        auto& heap = m_imageHeaps[hi];
        for (size_t i = 0; i < heap.freeSpans.size(); ++i) {
            const auto span = heap.freeSpans[i];
            const uint32_t aligned = AlignUp(span.offset, align);
            const uint32_t pad = aligned - span.offset;
            if (pad + size <= span.size) {
                const uint32_t end = aligned + size;
                const uint32_t rem = span.offset + span.size - end;
                heap.freeSpans.erase(heap.freeSpans.begin() + ptrdiff_t(i));
                if (pad > 0) heap.freeSpans.push_back({span.offset, pad});
                if (rem > 0) heap.freeSpans.push_back({end, rem});
                return {hi, aligned, size, heap.block};
            }
        }
    }

    const uint32_t chunkSize = AlignUp(std::max(kImageHeapChunkSize, size), DK_MEMBLOCK_ALIGNMENT);
    DkMemBlock block = CreateMemBlock(chunkSize, DkMemBlockFlags_GpuCached | DkMemBlockFlags_Image, "image_heap");
    if (!block) return {};
    const uint32_t hi = static_cast<uint32_t>(m_imageHeaps.size());
    ImageHeapChunk chunk;
    chunk.block = block;
    chunk.totalSize = chunkSize;
    if (chunkSize > size) chunk.freeSpans.push_back({size, chunkSize - size});
    m_imageHeaps.push_back(std::move(chunk));
    return {hi, 0, size, block};
}

void Core::FreeImageImmediate(const ImageAlloc& alloc) {
    if (alloc.heapIndex == UINT32_MAX || alloc.size == 0) return;
    std::lock_guard<std::mutex> lock(m_imageHeapMutex);
    if (alloc.heapIndex >= m_imageHeaps.size()) return;
    auto& spans = m_imageHeaps[alloc.heapIndex].freeSpans;
    spans.push_back({alloc.offset, alloc.size});
    std::sort(spans.begin(), spans.end(),
              [](const ImageHeapChunk::FreeSpan& a, const ImageHeapChunk::FreeSpan& b) { return a.offset < b.offset; });
    size_t writeIdx = 0;
    for (size_t i = 0; i < spans.size(); ++i) {
        if (writeIdx > 0 && spans[writeIdx - 1].offset + spans[writeIdx - 1].size == spans[i].offset) {
            spans[writeIdx - 1].size += spans[i].size;
        } else {
            spans[writeIdx++] = spans[i];
        }
    }
    spans.resize(writeIdx);
}

void Core::DeferFreeImage(ImageAlloc alloc) {
    if (alloc.heapIndex == UINT32_MAX || alloc.size == 0) return;
    std::lock_guard<std::mutex> lock(m_deferMutex);
    const uint32_t slotIdx = (m_activeSlot + kFrameSlots - 1) % kFrameSlots;
    m_slots[slotIdx].deferredImages.push_back(alloc);
}

uint32_t Core::AllocImageDescriptor(const DkImageView& view, bool usesLoadOrStore) {
    std::lock_guard<std::mutex> lock(m_descMutex);
    if (m_freeImageDescs.empty()) {
        std::fprintf(stderr, "[deko3d] out of image descriptors\n");
        return UINT32_MAX;
    }
    const uint32_t id = m_freeImageDescs.back();
    m_freeImageDescs.pop_back();
    dkImageDescriptorInitialize(&m_imageDescCpu[id], &view, usesLoadOrStore, false);
    m_descriptorEpoch.fetch_add(1, std::memory_order_release);
    return id;
}

void Core::DeferFreeImageDescriptor(uint32_t id) {
    if (id == UINT32_MAX) return;
    std::lock_guard<std::mutex> lock(m_deferMutex);
    const uint32_t slotIdx = (m_activeSlot + kFrameSlots - 1) % kFrameSlots;
    m_slots[slotIdx].deferredImageDescs.push_back(id);
}

uint32_t Core::AllocSamplerDescriptor(const DkSampler& sampler) {
    std::lock_guard<std::mutex> lock(m_descMutex);
    if (m_freeSamplerDescs.empty()) {
        std::fprintf(stderr, "[deko3d] out of sampler descriptors\n");
        return m_dummySamplerId;
    }
    const uint32_t id = m_freeSamplerDescs.back();
    m_freeSamplerDescs.pop_back();
    dkSamplerDescriptorInitialize(&m_samplerDescCpu[id], &sampler);
    m_descriptorEpoch.fetch_add(1, std::memory_order_release);
    return id;
}

void Core::DeferFreeSamplerDescriptor(uint32_t id) {
    if (id == UINT32_MAX || id == m_dummySamplerId) return;
    std::lock_guard<std::mutex> lock(m_deferMutex);
    const uint32_t slotIdx = (m_activeSlot + kFrameSlots - 1) % kFrameSlots;
    m_slots[slotIdx].deferredSamplerDescs.push_back(id);
}

bool Core::UploadShader(const std::vector<uint8_t>& dksh, DkShader& outShader, const char* label) {
    if (dksh.size() < 24) return false;
    uint32_t programsOff = 0;
    uint32_t scratch = 0;
    std::memcpy(&programsOff, dksh.data() + 16, 4);
    if (uint64_t(programsOff) + 24 <= dksh.size()) {
        std::memcpy(&scratch, dksh.data() + programsOff + 20, 4);
    }
    if (scratch > kPerWarpScratchSize) {
        std::fprintf(stderr, "[deko3d] shader %s needs %u B scratch > %u B\n", label ? label : "?", scratch,
                     kPerWarpScratchSize);
        return false;
    }

    std::lock_guard<std::mutex> lock(m_codeMutex);
    const uint32_t size = static_cast<uint32_t>(dksh.size());
    if (m_codePools.empty() ||
        AlignUp(m_codePools.back().used, DK_SHADER_CODE_ALIGNMENT) + size >
            m_codePools.back().total - DK_SHADER_CODE_UNUSABLE_SIZE) {
        const uint32_t chunkSize =
            AlignUp(std::max(kCodePoolChunkSize, size + DK_SHADER_CODE_UNUSABLE_SIZE), DK_MEMBLOCK_ALIGNMENT);
        DkMemBlock block =
            CreateMemBlock(chunkSize, DkMemBlockFlags_CpuUncached | DkMemBlockFlags_GpuCached | DkMemBlockFlags_Code,
                           "shader_code");
        if (!block) return false;
        m_codePools.push_back({block, static_cast<uint8_t*>(dkMemBlockGetCpuAddr(block)), 0, chunkSize});
    }

    auto& chunk = m_codePools.back();
    const uint32_t offset = AlignUp(chunk.used, DK_SHADER_CODE_ALIGNMENT);
    std::memcpy(chunk.cpuBase + offset, dksh.data(), size);

    DkShaderMaker maker;
    dkShaderMakerDefaults(&maker, chunk.block, offset);
    dkShaderInitialize(&outShader, &maker);
    if (!dkShaderIsValid(&outShader)) {
        std::fprintf(stderr, "[deko3d] dkShaderInitialize invalid for %s (%u bytes)\n", label ? label : "?", size);
        return false;
    }
    chunk.used = offset + size;
    m_codeEpoch.fetch_add(1, std::memory_order_release);
    return true;
}

void Core::DestroySwapchain() {
    if (m_swapchain) {
        dkSwapchainDestroy(m_swapchain);
        m_swapchain = nullptr;
    }
    if (m_swapchainBlock) {
        dkMemBlockDestroy(m_swapchainBlock);
        m_swapchainBlock = nullptr;
    }
    std::memset(m_swapchainImages, 0, sizeof(m_swapchainImages));
}

bool Core::ConfigureSwapchain(uint32_t width, uint32_t height, DkImageFormat format, uint32_t swapInterval) {
    if (width == 0 || height == 0) return false;

    if (m_swapchain && m_swapchainWidth == width && m_swapchainHeight == height && m_swapchainFormat == format) {
        if (m_swapInterval != swapInterval) {
            m_swapInterval = swapInterval;
            dkSwapchainSetSwapInterval(m_swapchain, swapInterval);
        }
        return true;
    }

    {
        std::lock_guard<std::mutex> qlock(m_queueMutex);
        dkQueueWaitIdle(m_queue);
    }
    DestroySwapchain();

    DkImageLayoutMaker layoutMaker;
    dkImageLayoutMakerDefaults(&layoutMaker, m_device);
    layoutMaker.flags = DkImageFlags_UsageRender | DkImageFlags_UsagePresent | DkImageFlags_Usage2DEngine;
    layoutMaker.format = format;
    layoutMaker.dimensions[0] = width;
    layoutMaker.dimensions[1] = height;
    DkImageLayout layout;
    dkImageLayoutInitialize(&layout, &layoutMaker);

    const uint32_t imgSize = static_cast<uint32_t>(dkImageLayoutGetSize(&layout));
    const uint32_t imgAlign = std::max(dkImageLayoutGetAlignment(&layout), uint32_t(DK_MEMBLOCK_ALIGNMENT));
    const uint32_t stride = AlignUp(imgSize, imgAlign);
    const uint32_t totalBytes = AlignUp(stride * kSwapchainImages, DK_MEMBLOCK_ALIGNMENT);

    m_swapchainBlock = CreateMemBlock(totalBytes, DkMemBlockFlags_GpuCached | DkMemBlockFlags_Image, "swapchain");
    if (!m_swapchainBlock) return false;

    const DkImage* imagePtrs[kSwapchainImages];
    for (uint32_t i = 0; i < kSwapchainImages; ++i) {
        dkImageInitialize(&m_swapchainImages[i], &layout, m_swapchainBlock, i * stride);
        imagePtrs[i] = &m_swapchainImages[i];
    }

    DkSwapchainMaker swMaker;
    dkSwapchainMakerDefaults(&swMaker, m_device, nwindowGetDefault(), imagePtrs, kSwapchainImages);
    m_swapchain = dkSwapchainCreate(&swMaker);
    if (!m_swapchain) {
        DestroySwapchain();
        return false;
    }

    m_swapchainWidth = width;
    m_swapchainHeight = height;
    m_swapchainFormat = format;
    m_swapInterval = swapInterval;
    dkSwapchainSetSwapInterval(m_swapchain, swapInterval);
    std::fprintf(stderr, "[deko3d] Swapchain configured %ux%u fmt=%d interval=%u\n", width, height, int(format),
                 swapInterval);
    return true;
}

int Core::AcquireSwapchainImage() {
    if (!m_swapchain) return -1;
    std::lock_guard<std::mutex> qlock(m_queueMutex);
    return dkQueueAcquireImage(m_queue, m_swapchain);
}

void Core::PresentSwapchainImage(int slot) {
    if (!m_swapchain || slot < 0 || slot >= int(kSwapchainImages)) return;
    std::lock_guard<std::mutex> qlock(m_queueMutex);
    dkQueuePresentImage(m_queue, m_swapchain, slot);
}

}  // namespace mscharged::dk
