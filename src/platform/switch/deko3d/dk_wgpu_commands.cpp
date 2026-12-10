// SPDX-License-Identifier: CC0-1.0
// Native Nintendo Switch Deko3D WebGPU backend written for recharged_nx
// (informed by open-source Switch homebrew Deko3D guides: sa2-nx, nfsmw-nx, mkdd-nx).

#include "dk_wgpu_objects.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstring>

namespace mscharged {
std::atomic<bool> g_dkPerfMode{false};
extern std::atomic<bool> g_switchFrameLogging;
}  // namespace mscharged

namespace mscharged::dk {

namespace {

struct DkCpuProf {
    uint64_t execPassNs = 0;
    uint64_t execCopyNs = 0;
    uint64_t finishNs = 0;
    uint64_t submitNs = 0;
    uint32_t qWriteBufs = 0;
    uint32_t qWriteTexs = 0;
    uint32_t setPipe = 0;
    uint32_t setBg = 0;
    uint32_t bindRes = 0;
    uint32_t draws = 0;
    uint32_t submits = 0;
};
DkCpuProf g_dkCpuProf{};

inline uint64_t DkNowNs() noexcept {
    return static_cast<uint64_t>(
        std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch())
            .count());
}

uint32_t PackClearColorUint(const WGPUColor& c) noexcept {
    const auto cl = [](double v) -> uint32_t {
        if (v <= 0.0) return 0u;
        if (v >= 1.0) return 255u;
        return static_cast<uint32_t>(v * 255.0 + 0.5);
    };
    return cl(c.r) | (cl(c.g) << 8) | (cl(c.b) << 16) | (cl(c.a) << 24);
}

DkImageView MakeLayerMipView(DkTexture* tex, uint32_t mip, uint32_t baseLayer) noexcept {
    DkImageView v;
    dkImageViewDefaults(&v, &tex->image);
    v.mipLevelOffset = static_cast<uint8_t>(mip);
    v.mipLevelCount = 1;
    if (tex->dimension == WGPUTextureDimension_2D && tex->depthOrLayers > 1) {
        v.type = DkImageType_2D;
        v.layerOffset = static_cast<uint16_t>(baseLayer);
        v.layerCount = 1;
    } else if (tex->dimension == WGPUTextureDimension_3D) {
        v.type = DkImageType_3D;
    }
    return v;
}

void BindStageResources(DkCmdBuf cmdBuf, Core& core, DkStage stage, const StageReflection& refl,
                        DkBindGroup* const* groups, const std::vector<uint32_t>* const* dynOffsets,
                        const uint8_t* immData, uint32_t immSize) {
    if (refl.hasImmediates) {
        const uint32_t uploadSz = std::max<uint32_t>(256u, AlignUp(immSize, DK_UNIFORM_BUF_ALIGNMENT));
        const UploadSlice slice = core.AllocUpload(uploadSz, DK_UNIFORM_BUF_ALIGNMENT);
        if (slice.cpuAddr) {
            std::memset(slice.cpuAddr, 0, uploadSz);
            if (immSize > 0 && immData) {
                std::memcpy(slice.cpuAddr, immData, std::min<uint32_t>(immSize, 256u));
            }
            dkCmdBufBindStorageBuffer(cmdBuf, stage, ShaderCompiler::kImmediateSsboSlot, slice.gpuAddr, uploadSz);
        }
    }

    auto resolveDynamicOffset = [&](uint32_t groupIdx, uint32_t binding) -> uint32_t {
        if (!groups[groupIdx] || !dynOffsets || !dynOffsets[groupIdx] || dynOffsets[groupIdx]->empty()) return 0;
        const auto& db = groups[groupIdx]->dynamicBindings;
        const size_t n = std::min(db.size(), dynOffsets[groupIdx]->size());
        for (size_t i = 0; i < n; ++i) {
            if (db[i] == binding) return (*dynOffsets[groupIdx])[i];
        }
        return 0;
    };

    for (const auto& u : refl.ubos) {
        if (u.group >= 4 || !groups[u.group]) continue;
        const auto* res = groups[u.group]->Find(u.binding);
        if (!res || !res->buffer || res->buffer->destroyed) continue;
        const uint32_t dynOff = resolveDynamicOffset(u.group, u.binding);
        const uint64_t off = res->offset + dynOff;
        const uint64_t sz = (res->size == WGPU_WHOLE_SIZE || res->size == 0)
                                ? (res->buffer->size > off ? res->buffer->size - off : 0)
                                : res->size;
        if (sz > 0) {
            dkCmdBufBindUniformBuffer(cmdBuf, stage, u.dkSlot, res->buffer->gpuAddr + off,
                                      static_cast<uint32_t>(AlignUp64(sz, DK_UNIFORM_BUF_ALIGNMENT)));
        }
    }

    for (const auto& s : refl.ssbos) {
        if (s.group >= 4 || !groups[s.group]) continue;
        const auto* res = groups[s.group]->Find(s.binding);
        if (!res || !res->buffer || res->buffer->destroyed) continue;
        const uint32_t dynOff = resolveDynamicOffset(s.group, s.binding);
        const uint64_t off = res->offset + dynOff;
        const uint64_t sz = (res->size == WGPU_WHOLE_SIZE || res->size == 0)
                                ? (res->buffer->size > off ? res->buffer->size - off : 0)
                                : res->size;
        if (sz > 0) {
            dkCmdBufBindStorageBuffer(cmdBuf, stage, s.dkSlot, res->buffer->gpuAddr + off, static_cast<uint32_t>(sz));
        }
    }

    for (const auto& t : refl.samplers) {
        if (t.texGroup >= 4 || !groups[t.texGroup]) continue;
        const auto* texRes = groups[t.texGroup]->Find(t.texBinding);
        if (!texRes || !texRes->textureView || texRes->textureView->imageDescId == UINT32_MAX) continue;
        uint32_t sampId = core.DummySamplerId();
        if (!t.isDummySampler && t.sampGroup < 4 && groups[t.sampGroup]) {
            const auto* sampRes = groups[t.sampGroup]->Find(t.sampBinding);
            if (sampRes && sampRes->sampler && sampRes->sampler->samplerDescId != UINT32_MAX) {
                sampId = sampRes->sampler->samplerDescId;
            }
        }
        dkCmdBufBindTexture(cmdBuf, stage, t.dkSlot, dkMakeTextureHandle(texRes->textureView->imageDescId, sampId));
    }
}

void ExecuteRenderPass(DkWgpuDevice* dev, DkCmdBuf cmdBuf, const RecordedRenderPass& pass, uint64_t& lastDescEpoch,
                       uint64_t& lastCodeEpoch) {
    Core& core = dev->core;

    if (pass.colors.empty() && !pass.hasDepth) return;

    // 1. Bind render targets
    std::array<const DkImageView*, DK_MAX_RENDER_TARGETS> colorViews{};
    uint32_t numColors = std::min<uint32_t>(static_cast<uint32_t>(pass.colors.size()), DK_MAX_RENDER_TARGETS);
    uint32_t targetW = 1;
    uint32_t targetH = 1;
    for (uint32_t i = 0; i < numColors; ++i) {
        if (pass.colors[i].view) {
            colorViews[i] = &pass.colors[i].view->dkView;
            targetW = std::max(1u, pass.colors[i].view->texture->width >> pass.colors[i].view->baseMipLevel);
            targetH = std::max(1u, pass.colors[i].view->texture->height >> pass.colors[i].view->baseMipLevel);
        }
    }
    const DkImageView* depthViewPtr = (pass.hasDepth && pass.depthView) ? &pass.depthView->dkView : nullptr;
    if (depthViewPtr && numColors == 0) {
        targetW = std::max(1u, pass.depthView->texture->width >> pass.depthView->baseMipLevel);
        targetH = std::max(1u, pass.depthView->texture->height >> pass.depthView->baseMipLevel);
    }

    dkCmdBufBindRenderTargets(cmdBuf, colorViews.data(), numColors, depthViewPtr);

    // 2. Clears (must set scissor to clear area first because deko3d clears respect scissor!)
    const DkScissor clearScissor =
        pass.hasRenderArea
            ? DkScissor{pass.renderArea[0], pass.renderArea[1], pass.renderArea[2], pass.renderArea[3]}
            : DkScissor{0, 0, targetW, targetH};
    bool needScissorReset = false;

    for (uint32_t i = 0; i < numColors; ++i) {
        if (pass.colors[i].loadOp == WGPULoadOp_Clear && pass.colors[i].view) {
            if (!needScissorReset) {
                dkCmdBufSetScissors(cmdBuf, 0, &clearScissor, 1);
                needScissorReset = true;
            }
            const auto fmt = pass.colors[i].view->format;
            if (fmt == WGPUTextureFormat_RGBA8Uint || fmt == WGPUTextureFormat_R8Uint || fmt == WGPUTextureFormat_R32Uint) {
                const uint32_t c[4] = {
                    static_cast<uint32_t>(pass.colors[i].clearValue.r),
                    static_cast<uint32_t>(pass.colors[i].clearValue.g),
                    static_cast<uint32_t>(pass.colors[i].clearValue.b),
                    static_cast<uint32_t>(pass.colors[i].clearValue.a),
                };
                dkCmdBufClearColor(cmdBuf, i, DkColorMask_RGBA, c);
            } else if (fmt == WGPUTextureFormat_RGBA8Sint || fmt == WGPUTextureFormat_R8Sint) {
                const int32_t c[4] = {
                    static_cast<int32_t>(pass.colors[i].clearValue.r),
                    static_cast<int32_t>(pass.colors[i].clearValue.g),
                    static_cast<int32_t>(pass.colors[i].clearValue.b),
                    static_cast<int32_t>(pass.colors[i].clearValue.a),
                };
                dkCmdBufClearColor(cmdBuf, i, DkColorMask_RGBA, c);
            } else {
                dkCmdBufClearColorFloat(cmdBuf, i, DkColorMask_RGBA, float(pass.colors[i].clearValue.r),
                                        float(pass.colors[i].clearValue.g), float(pass.colors[i].clearValue.b),
                                        float(pass.colors[i].clearValue.a));
            }
        }
    }

    if (depthViewPtr) {
        const bool clearDepth = (pass.depthLoadOp == WGPULoadOp_Clear);
        const bool clearStencil =
            pass.depthView->texture->formatInfo.isStencil && (pass.stencilLoadOp == WGPULoadOp_Clear);
        if (clearDepth || clearStencil) {
            if (!needScissorReset) {
                dkCmdBufSetScissors(cmdBuf, 0, &clearScissor, 1);
                needScissorReset = true;
            }
            dkCmdBufClearDepthStencil(cmdBuf, clearDepth, pass.depthClear, clearStencil ? 0xFFu : 0u,
                                      static_cast<uint8_t>(pass.stencilClear));
        }
    }

    // Default viewport & scissor
    DkViewport curVp{0.0f, 0.0f, float(targetW), float(targetH), 0.0f, 1.0f};
    DkScissor curSc = clearScissor;
    dkCmdBufSetViewports(cmdBuf, 0, &curVp, 1);
    dkCmdBufSetScissors(cmdBuf, 0, &curSc, 1);

    // Ensure descriptor sets & caches are bound
    const uint64_t descEpoch = core.DescriptorEpoch();
    const uint64_t codeEpoch = core.CodeEpoch();
    uint32_t invFlags = 0;
    if (descEpoch != lastDescEpoch) {
        invFlags |= DkInvalidateFlags_Descriptors;
        lastDescEpoch = descEpoch;
    }
    if (codeEpoch != lastCodeEpoch) {
        invFlags |= DkInvalidateFlags_Shader;
        lastCodeEpoch = codeEpoch;
    }
    if (invFlags != 0) {
        dkCmdBufBarrier(cmdBuf, DkBarrier_None, invFlags);
    }
    dkCmdBufBindImageDescriptorSet(cmdBuf, core.ImageDescriptorTableGpu(), Core::kMaxImageDescriptors);
    dkCmdBufBindSamplerDescriptorSet(cmdBuf, core.SamplerDescriptorTableGpu(), Core::kMaxSamplerDescriptors);

    // State tracking
    DkRenderPipeline* curPipe = nullptr;
    DkBindGroup* bindGroups[4]{};
    const std::vector<uint32_t>* dynOffsets[4]{};
    DkBuffer* vtxBufs[DK_MAX_VERTEX_BUFFERS]{};
    uint64_t vtxOffs[DK_MAX_VERTEX_BUFFERS]{};
    uint64_t vtxSizes[DK_MAX_VERTEX_BUFFERS]{};
    bool vtxDirty = false;
    DkBuffer* idxBuf = nullptr;
    DkIdxFormat idxFmt = DkIdxFormat_Uint16;
    uint64_t idxOff = 0;
    bool idxDirty = false;
    uint8_t immData[256]{};
    uint32_t immSize = 0;
    uint32_t stencilRef = 0;
    bool pipelineDirty = false;
    bool bindingsDirty = false;

    const bool frameLogging = ::mscharged::g_switchFrameLogging.load(std::memory_order_relaxed);
    auto flushDrawState = [&]() -> bool {
        if (!curPipe || !curPipe->valid) return false;
        if (pipelineDirty) {
            const DkShader* shaders[2] = {&curPipe->vs.shader, curPipe->hasFragment ? &curPipe->fs.shader : nullptr};
            const uint32_t mask = curPipe->hasFragment ? (DkStageFlag_Vertex | DkStageFlag_Fragment) : DkStageFlag_Vertex;
            dkCmdBufBindShaders(cmdBuf, mask, shaders, curPipe->hasFragment ? 2u : 1u);
            dkCmdBufBindRasterizerState(cmdBuf, &curPipe->rasterizer);
            dkCmdBufBindMultisampleState(cmdBuf, &curPipe->multisample);
            dkCmdBufBindDepthStencilState(cmdBuf, &curPipe->depthStencil);
            dkCmdBufSetDepthBias(cmdBuf, curPipe->depthBias, curPipe->depthBiasClamp, curPipe->depthBiasSlopeScale);
            dkCmdBufSetStencil(cmdBuf, DkFace_FrontAndBack, static_cast<uint8_t>(curPipe->stencilWriteMask),
                               static_cast<uint8_t>(stencilRef), static_cast<uint8_t>(curPipe->stencilReadMask));
            dkCmdBufBindColorState(cmdBuf, &curPipe->colorState);
            dkCmdBufBindColorWriteState(cmdBuf, &curPipe->colorWriteState);
            if (curPipe->colorTargetCount > 0) {
                dkCmdBufBindBlendStates(cmdBuf, 0, curPipe->blendStates, curPipe->colorTargetCount);
            }
            if (!curPipe->vtxAttribs.empty()) {
                dkCmdBufBindVtxAttribState(cmdBuf, curPipe->vtxAttribs.data(),
                                           static_cast<uint32_t>(curPipe->vtxAttribs.size()));
            }
            if (!curPipe->vtxBuffers.empty()) {
                dkCmdBufBindVtxBufferState(cmdBuf, curPipe->vtxBuffers.data(),
                                           static_cast<uint32_t>(curPipe->vtxBuffers.size()));
            }
            pipelineDirty = false;
            bindingsDirty = true;
        }
        if (vtxDirty && curPipe) {
            for (uint32_t s = 0; s < curPipe->vtxBuffers.size() && s < DK_MAX_VERTEX_BUFFERS; ++s) {
                if (vtxBufs[s] && !vtxBufs[s]->destroyed) {
                    const uint32_t sz = static_cast<uint32_t>(
                        (vtxSizes[s] == WGPU_WHOLE_SIZE || vtxSizes[s] == 0)
                            ? (vtxBufs[s]->size > vtxOffs[s] ? vtxBufs[s]->size - vtxOffs[s] : 0)
                            : vtxSizes[s]);
                    // deko3d 0.5.0 overrun bug workaround: bind ONE vertex buffer per call
                    dkCmdBufBindVtxBuffer(cmdBuf, s, vtxBufs[s]->gpuAddr + vtxOffs[s], sz);
                }
            }
            vtxDirty = false;
        }
        if (idxDirty && idxBuf && !idxBuf->destroyed) {
            dkCmdBufBindIdxBuffer(cmdBuf, idxFmt, idxBuf->gpuAddr + idxOff);
            idxDirty = false;
        }
        if (bindingsDirty) {
            if (frameLogging) ++g_dkCpuProf.bindRes;
            BindStageResources(cmdBuf, core, DkStage_Vertex, curPipe->vs.reflection, bindGroups, dynOffsets, immData,
                               immSize);
            if (curPipe->hasFragment) {
                BindStageResources(cmdBuf, core, DkStage_Fragment, curPipe->fs.reflection, bindGroups, dynOffsets,
                                   immData, immSize);
            }
            bindingsDirty = false;
        }
        return true;
    };

    uint32_t passDraws = 0;
    for (const auto& cmd : pass.cmds) {
        if (cmd.kind == RecordedPassCmd::Kind::Draw || cmd.kind == RecordedPassCmd::Kind::DrawIndexed ||
            cmd.kind == RecordedPassCmd::Kind::DrawIndirect || cmd.kind == RecordedPassCmd::Kind::DrawIndexedIndirect) {
            ++passDraws;
        }
    }
    FrameSlot& slot = core.ActiveSlot();
    const bool profileSlowDraws =
        frameLogging && (targetW >= 1280 && passDraws >= 2 && passDraws <= 32 && slot.profCpu != nullptr);
    uint32_t drawSeq = 0;

    const bool perfMode = ::mscharged::g_dkPerfMode.load(std::memory_order_relaxed);

    auto clampParticleOverdraw = [&](uint32_t count) -> uint32_t {
        if (!perfMode || targetW < 1280 || !curPipe || !curPipe->hasFragment) return count;
        const bool isBlendedParticle =
            (curPipe->colorState.blendEnableMask & 1u) != 0u &&
            curPipe->depthStencil.depthWriteEnable == 0u &&
            curPipe->rasterizer.cullMode != 0u;
        if (!isBlendedParticle || curPipe->fs.wgslHash != 0xd7a811a544b5d7a7ull || count < 24u)
            return count;
        uint16_t texW = 0, texH = 0;
        uint8_t texMips = 0;
        for (const auto& t : curPipe->fs.reflection.samplers) {
            if (t.texGroup < 4 && bindGroups[t.texGroup]) {
                const auto* tr = bindGroups[t.texGroup]->Find(t.texBinding);
                if (tr && tr->textureView && tr->textureView->texture) {
                    const auto* tx = tr->textureView->texture;
                    texW = static_cast<uint16_t>(tx->width);
                    texH = static_cast<uint16_t>(tx->height);
                    texMips = static_cast<uint8_t>(tx->mipLevelCount);
                    break;
                }
            }
        }
        if (texW == 0 || texW > 256u || texH > 256u || texMips < 4u)
            return count;
        if (curPipe->primitive == DkPrimitive_Triangles) {
            if ((count % 6u) == 0u) {
                const uint32_t quads = count / 6u;
                const uint32_t targetQuads = std::min<uint32_t>(3u, std::max<uint32_t>(2u, (quads + 5u) / 6u));
                return targetQuads * 6u;
            }
            return 18u;
        }
        if (curPipe->primitive == DkPrimitive_TriangleStrip)
            return 12u;
        return count;
    };

    auto beginSlowDraw = [&](uint32_t count) -> int32_t {
        if (!profileSlowDraws || slot.profSpanCount >= FrameSlot::kMaxProfSpans) return -1;
        const int32_t sdIdx = static_cast<int32_t>(slot.profSpanCount++);
        ProfSpan& sd = slot.profSpans[sdIdx];
        sd.kind = ProfKind::SlowDraw;
        sd.w = static_cast<uint16_t>(targetW);
        sd.h = static_cast<uint16_t>(drawSeq);
        uint16_t maxAniso = 1;
        uint16_t texW = 0, texH = 0;
        uint8_t texFmt = 0, texMips = 0;
        if (curPipe->hasFragment) {
            for (const auto& t : curPipe->fs.reflection.samplers) {
                if (texW == 0 && t.texGroup < 4 && bindGroups[t.texGroup]) {
                    const auto* tr = bindGroups[t.texGroup]->Find(t.texBinding);
                    if (tr && tr->textureView && tr->textureView->texture) {
                        const auto* tx = tr->textureView->texture;
                        texW = static_cast<uint16_t>(tx->width);
                        texH = static_cast<uint16_t>(tx->height);
                        texFmt = static_cast<uint8_t>(tx->format);
                        texMips = static_cast<uint8_t>(tx->mipLevelCount);
                    }
                }
                if (!t.isDummySampler && t.sampGroup < 4 && bindGroups[t.sampGroup]) {
                    const auto* sr = bindGroups[t.sampGroup]->Find(t.sampBinding);
                    if (sr && sr->sampler) {
                        maxAniso = std::max<uint16_t>(maxAniso, static_cast<uint16_t>(sr->sampler->dkSampler.maxAnisotropy));
                    }
                }
            }
        }
        sd.samples = static_cast<uint8_t>(maxAniso);
        sd.texW = texW;
        sd.texH = texH;
        sd.texFmt = texFmt;
        sd.texMips = texMips;
        sd.draws = count;
        sd.pipeFlags = (curPipe->colorState.blendEnableMask & 1u) |
                       ((curPipe->depthStencil.depthTestEnable & 1u) << 1) |
                       ((curPipe->depthStencil.depthWriteEnable & 1u) << 2) |
                       ((curPipe->rasterizer.cullMode & 3u) << 3);
        sd.fsHash = curPipe->hasFragment ? curPipe->fs.wgslHash : curPipe->vs.wgslHash;
        dkCmdBufReportCounter(cmdBuf, DkCounter_Timestamp,
                              slot.profGpu + static_cast<uint64_t>(sdIdx) * 32u);
        return sdIdx;
    };
    auto endSlowDraw = [&](int32_t sdIdx) {
        if (sdIdx >= 0) {
            dkCmdBufReportCounter(cmdBuf, DkCounter_Timestamp,
                                  slot.profGpu + static_cast<uint64_t>(sdIdx) * 32u + 16u);
        }
    };

    for (const auto& cmd : pass.cmds) {
        switch (cmd.kind) {
        case RecordedPassCmd::Kind::SetPipeline:
            if (frameLogging) ++g_dkCpuProf.setPipe;
            if (curPipe != cmd.renderPipeline) {
                curPipe = cmd.renderPipeline;
                pipelineDirty = true;
                vtxDirty = true;
            }
            break;
        case RecordedPassCmd::Kind::SetBindGroup:
            if (frameLogging) ++g_dkCpuProf.setBg;
            if (cmd.groupIndex < 4) {
                bindGroups[cmd.groupIndex] = cmd.bindGroup;
                dynOffsets[cmd.groupIndex] = &cmd.dynamicOffsets;
                bindingsDirty = true;
            }
            break;
        case RecordedPassCmd::Kind::SetVertexBuffer:
            if (cmd.slot < DK_MAX_VERTEX_BUFFERS) {
                vtxBufs[cmd.slot] = cmd.buffer;
                vtxOffs[cmd.slot] = cmd.offset;
                vtxSizes[cmd.slot] = cmd.size;
                vtxDirty = true;
            }
            break;
        case RecordedPassCmd::Kind::SetIndexBuffer:
            idxBuf = cmd.buffer;
            idxFmt = (cmd.indexFormat == WGPUIndexFormat_Uint32) ? DkIdxFormat_Uint32 : DkIdxFormat_Uint16;
            idxOff = cmd.offset;
            idxDirty = true;
            break;
        case RecordedPassCmd::Kind::SetViewport: {
            curVp = {cmd.f[0], cmd.f[1], cmd.f[2], cmd.f[3], cmd.f[4], cmd.f[5]};
            dkCmdBufSetViewports(cmdBuf, 0, &curVp, 1);
            break;
        }
        case RecordedPassCmd::Kind::SetScissor: {
            curSc = {cmd.u[0], cmd.u[1], cmd.u[2], cmd.u[3]};
            dkCmdBufSetScissors(cmdBuf, 0, &curSc, 1);
            break;
        }
        case RecordedPassCmd::Kind::SetBlendConstant:
            dkCmdBufSetBlendConst(cmdBuf, cmd.f[0], cmd.f[1], cmd.f[2], cmd.f[3]);
            break;
        case RecordedPassCmd::Kind::SetStencilReference:
            stencilRef = cmd.u[0];
            if (curPipe) {
                dkCmdBufSetStencil(cmdBuf, DkFace_FrontAndBack, static_cast<uint8_t>(curPipe->stencilWriteMask),
                                   static_cast<uint8_t>(stencilRef), static_cast<uint8_t>(curPipe->stencilReadMask));
            }
            break;
        case RecordedPassCmd::Kind::SetImmediates: {
            const uint32_t end = std::min<uint32_t>(256u, cmd.u[0] + cmd.immSize);
            if (cmd.u[0] < 256u) {
                std::memcpy(immData + cmd.u[0], cmd.immData, end - cmd.u[0]);
                immSize = std::max(immSize, end);
                bindingsDirty = true;
            }
            break;
        }
        case RecordedPassCmd::Kind::Draw:
            if (frameLogging) ++g_dkCpuProf.draws;
            if (flushDrawState()) {
                const uint32_t drawCount = clampParticleOverdraw(cmd.u[0]);
                const int32_t sdIdx = beginSlowDraw(drawCount);
                dkCmdBufDraw(cmdBuf, curPipe->primitive, drawCount, cmd.u[1], cmd.u[2], cmd.u[3]);
                endSlowDraw(sdIdx);
            }
            ++drawSeq;
            break;
        case RecordedPassCmd::Kind::DrawIndexed:
            if (frameLogging) ++g_dkCpuProf.draws;
            if (flushDrawState() && idxBuf && !idxBuf->destroyed) {
                const uint32_t drawCount = clampParticleOverdraw(cmd.u[0]);
                const int32_t sdIdx = beginSlowDraw(drawCount);
                dkCmdBufDrawIndexed(cmdBuf, curPipe->primitive, drawCount, cmd.u[1], cmd.u[2], cmd.i0, cmd.u[3]);
                endSlowDraw(sdIdx);
            }
            ++drawSeq;
            break;
        case RecordedPassCmd::Kind::DrawIndirect:
            if (flushDrawState() && cmd.buffer && !cmd.buffer->destroyed) {
                dkCmdBufDrawIndirect(cmdBuf, curPipe->primitive, cmd.buffer->gpuAddr + cmd.offset);
            }
            break;
        case RecordedPassCmd::Kind::DrawIndexedIndirect:
            if (flushDrawState() && idxBuf && !idxBuf->destroyed && cmd.buffer && !cmd.buffer->destroyed) {
                dkCmdBufDrawIndexedIndirect(cmdBuf, curPipe->primitive, cmd.buffer->gpuAddr + cmd.offset);
            }
            break;
        }
    }

    // 3. MSAA resolves
    bool didResolve = false;
    for (uint32_t i = 0; i < numColors; ++i) {
        if (pass.colors[i].view && pass.colors[i].resolveTarget) {
            if (!didResolve) {
                dkCmdBufBarrier(cmdBuf, DkBarrier_Fragments, DkInvalidateFlags_Image);
                didResolve = true;
            }
            const DkImageView& srcV = pass.colors[i].view->dkView;
            const DkImageView& dstV = pass.colors[i].resolveTarget->dkView;
            if (pass.hasResolveRect) {
                const DkImageRect srcR = {pass.resolveRect[0], pass.resolveRect[1], 0, pass.resolveRect[4],
                                          pass.resolveRect[5], 1};
                const DkImageRect dstR = {pass.resolveRect[2], pass.resolveRect[3], 0, pass.resolveRect[4],
                                          pass.resolveRect[5], 1};
                dkCmdBufBlitImage(cmdBuf, &srcV, &srcR, &dstV, &dstR, DkBlitFlag_FilterNearest, 0);
            } else {
                const DkImageRect r = {0, 0, 0, targetW, targetH, 1};
                dkCmdBufBlitImage(cmdBuf, &srcV, &r, &dstV, &r, DkBlitFlag_FilterNearest, 0);
            }
        }
    }
}

void ExecuteComputePass(DkWgpuDevice* dev, DkCmdBuf cmdBuf, const std::vector<RecordedComputeCmd>& cmds,
                        uint64_t& lastDescEpoch, uint64_t& lastCodeEpoch) {
    Core& core = dev->core;
    const uint64_t descEpoch = core.DescriptorEpoch();
    const uint64_t codeEpoch = core.CodeEpoch();
    uint32_t invFlags = 0;
    if (descEpoch != lastDescEpoch) {
        invFlags |= DkInvalidateFlags_Descriptors;
        lastDescEpoch = descEpoch;
    }
    if (codeEpoch != lastCodeEpoch) {
        invFlags |= DkInvalidateFlags_Shader;
        lastCodeEpoch = codeEpoch;
    }
    if (invFlags != 0) dkCmdBufBarrier(cmdBuf, DkBarrier_None, invFlags);

    dkCmdBufBindImageDescriptorSet(cmdBuf, core.ImageDescriptorTableGpu(), Core::kMaxImageDescriptors);
    dkCmdBufBindSamplerDescriptorSet(cmdBuf, core.SamplerDescriptorTableGpu(), Core::kMaxSamplerDescriptors);

    DkComputePipeline* curPipe = nullptr;
    DkBindGroup* bindGroups[4]{};
    const std::vector<uint32_t>* dynOffsets[4]{};
    uint8_t immData[256]{};
    uint32_t immSize = 0;
    bool pipeDirty = false;
    bool bindDirty = false;

    for (const auto& cmd : cmds) {
        switch (cmd.kind) {
        case RecordedComputeCmd::Kind::SetPipeline:
            if (curPipe != cmd.pipeline) {
                curPipe = cmd.pipeline;
                pipeDirty = true;
            }
            break;
        case RecordedComputeCmd::Kind::SetBindGroup:
            if (cmd.groupIndex < 4) {
                bindGroups[cmd.groupIndex] = cmd.bindGroup;
                dynOffsets[cmd.groupIndex] = &cmd.dynamicOffsets;
                bindDirty = true;
            }
            break;
        case RecordedComputeCmd::Kind::SetImmediates: {
            const uint32_t end = std::min<uint32_t>(256u, cmd.groupIndex + cmd.immSize);
            if (cmd.groupIndex < 256u) {
                std::memcpy(immData + cmd.groupIndex, cmd.immData, end - cmd.groupIndex);
                immSize = std::max(immSize, end);
                bindDirty = true;
            }
            break;
        }
        case RecordedComputeCmd::Kind::Dispatch:
        case RecordedComputeCmd::Kind::DispatchIndirect:
            if (!curPipe || !curPipe->valid) break;
            if (pipeDirty) {
                const DkShader* cs = &curPipe->cs.shader;
                dkCmdBufBindShaders(cmdBuf, DkStageFlag_Compute, &cs, 1);
                pipeDirty = false;
                bindDirty = true;
            }
            if (bindDirty) {
                BindStageResources(cmdBuf, core, DkStage_Compute, curPipe->cs.reflection, bindGroups, dynOffsets,
                                   immData, immSize);
                bindDirty = false;
            }
            if (cmd.kind == RecordedComputeCmd::Kind::Dispatch) {
                dkCmdBufDispatchCompute(cmdBuf, cmd.x, cmd.y, cmd.z);
            } else if (cmd.buffer && !cmd.buffer->destroyed) {
                dkCmdBufDispatchComputeIndirect(cmdBuf, cmd.buffer->gpuAddr + cmd.offset);
            }
            break;
        }
    }
}

struct BarrierState {
    DkBarrier barrier = DkBarrier_None;
    uint32_t inv = 0;
    void Require(DkBarrier b, uint32_t flags) noexcept {
        if (static_cast<uint32_t>(b) > static_cast<uint32_t>(barrier)) barrier = b;
        inv |= flags;
    }
    void Flush(DkCmdBuf cmdBuf) noexcept {
        if (barrier != DkBarrier_None || inv != 0) {
            dkCmdBufBarrier(cmdBuf, barrier, inv);
            barrier = DkBarrier_None;
            inv = 0;
        }
    }
};

void ExecuteOp(DkWgpuDevice* dev, DkCmdBuf cmdBuf, const RecordedOp& op, uint64_t& lastDescEpoch,
               uint64_t& lastCodeEpoch, BarrierState& bs) {
    const bool frameLogging = ::mscharged::g_switchFrameLogging.load(std::memory_order_relaxed);
    FrameSlot& slot = dev->core.ActiveSlot();
    int32_t profIdx = -1;
    if (frameLogging && slot.profGpu && slot.profSpanCount < FrameSlot::kMaxProfSpans) {
        ProfSpan sp{};
        bool track = true;
        switch (op.kind) {
        case RecordedCmdKind::RenderPass: {
            uint16_t w = 0, h = 0;
            uint8_t samples = 1;
            for (const auto& c : op.renderPass.colors) {
                if (c.view && c.view->texture) {
                    w = static_cast<uint16_t>(c.view->texture->width);
                    h = static_cast<uint16_t>(c.view->texture->height);
                    samples = static_cast<uint8_t>(c.view->texture->sampleCount);
                    break;
                }
            }
            if (w == 0 && op.renderPass.depthView && op.renderPass.depthView->texture) {
                w = static_cast<uint16_t>(op.renderPass.depthView->texture->width);
                h = static_cast<uint16_t>(op.renderPass.depthView->texture->height);
                samples = static_cast<uint8_t>(op.renderPass.depthView->texture->sampleCount);
            }
            uint32_t draws = 0;
            for (const auto& cmd : op.renderPass.cmds) {
                if (cmd.kind == RecordedPassCmd::Kind::Draw || cmd.kind == RecordedPassCmd::Kind::DrawIndexed ||
                    cmd.kind == RecordedPassCmd::Kind::DrawIndirect ||
                    cmd.kind == RecordedPassCmd::Kind::DrawIndexedIndirect) {
                    ++draws;
                }
            }
            sp.kind = (w >= 640 && h >= 480) ? ProfKind::PassMain : ProfKind::PassOff;
            sp.w = w;
            sp.h = h;
            sp.samples = samples;
            sp.draws = draws;
            break;
        }
        case RecordedCmdKind::ComputePass: sp.kind = ProfKind::Compute; break;
        case RecordedCmdKind::CopyBufToBuf: sp.kind = ProfKind::CopyB2B; break;
        case RecordedCmdKind::CopyBufToTex: sp.kind = ProfKind::CopyB2T; break;
        case RecordedCmdKind::CopyTexToBuf: sp.kind = ProfKind::CopyT2B; break;
        case RecordedCmdKind::CopyTexToTex: sp.kind = ProfKind::CopyT2T; break;
        case RecordedCmdKind::ClearBuf: sp.kind = ProfKind::ClearBuf; break;
        default: track = false; break;
        }
        if (track) {
            if (op.kind == RecordedCmdKind::RenderPass || op.kind == RecordedCmdKind::ComputePass) {
                bs.Flush(cmdBuf);
            } else if (op.kind == RecordedCmdKind::CopyTexToBuf) {
                bs.Require(DkBarrier_Full, DkInvalidateFlags_Image);
                bs.Flush(cmdBuf);
            } else if (op.kind == RecordedCmdKind::CopyTexToTex) {
                bs.Require(DkBarrier_Fragments, DkInvalidateFlags_Image);
                bs.Flush(cmdBuf);
            }
            profIdx = static_cast<int32_t>(slot.profSpanCount++);
            slot.profSpans[profIdx] = sp;
            dkCmdBufReportCounter(cmdBuf, DkCounter_Timestamp,
                                  slot.profGpu + static_cast<uint64_t>(profIdx) * 32u);
        } else {
            if (op.kind == RecordedCmdKind::RenderPass || op.kind == RecordedCmdKind::ComputePass) {
                bs.Flush(cmdBuf);
            }
        }
    } else {
        if (op.kind == RecordedCmdKind::RenderPass || op.kind == RecordedCmdKind::ComputePass) {
            bs.Flush(cmdBuf);
        }
    }
    const uint64_t opT0 = frameLogging ? DkNowNs() : 0;
    switch (op.kind) {
    case RecordedCmdKind::RenderPass:
        ExecuteRenderPass(dev, cmdBuf, op.renderPass, lastDescEpoch, lastCodeEpoch);
        bs.Require(DkBarrier_Fragments, DkInvalidateFlags_Image | DkInvalidateFlags_L2Cache);
        if (frameLogging) g_dkCpuProf.execPassNs += (DkNowNs() - opT0);
        break;
    case RecordedCmdKind::ComputePass:
        ExecuteComputePass(dev, cmdBuf, op.computeCmds, lastDescEpoch, lastCodeEpoch);
        bs.Require(DkBarrier_Full, DkInvalidateFlags_L2Cache | DkInvalidateFlags_Image);
        if (frameLogging) g_dkCpuProf.execPassNs += (DkNowNs() - opT0);
        break;
    case RecordedCmdKind::CopyBufToBuf:
        if (op.srcBuf && op.dstBuf && !op.srcBuf->destroyed && !op.dstBuf->destroyed && op.byteSize > 0) {
            dkCmdBufCopyBuffer(cmdBuf, op.srcBuf->gpuAddr + op.srcOff, op.dstBuf->gpuAddr + op.dstOff,
                               static_cast<uint32_t>(op.byteSize));
            bs.Require(DkBarrier_Full, DkInvalidateFlags_L2Cache);
        }
        break;
    case RecordedCmdKind::CopyBufToTex:
        if (op.srcBuf && op.dstTex && !op.srcBuf->destroyed && !op.dstTex->destroyed) {
            const auto& fi = op.dstTex->formatInfo;
            const uint32_t blocksX = std::max(1u, (op.extent.width + fi.blockWidth - 1u) / fi.blockWidth);
            const uint32_t blocksY = std::max(1u, (op.extent.height + fi.blockHeight - 1u) / fi.blockHeight);
            const uint32_t rowBytes = (op.bytesPerRow != 0) ? op.bytesPerRow : (blocksX * fi.bytesPerBlock);
            const uint32_t rows = (op.rowsPerImage != 0) ? op.rowsPerImage : blocksY;
            const DkCopyBuf src{op.srcBuf->gpuAddr + op.srcOff, rowBytes, rowBytes * rows};
            const DkImageView dstView = MakeLayerMipView(op.dstTex, op.dstMip, op.dstOrigin.z);
            const uint32_t z = (op.dstTex->dimension == WGPUTextureDimension_3D) ? op.dstOrigin.z : 0u;
            const DkImageRect dstRect{op.dstOrigin.x, op.dstOrigin.y, z, op.extent.width, op.extent.height,
                                      std::max(1u, op.extent.depthOrArrayLayers)};
            dkCmdBufCopyBufferToImage(cmdBuf, &src, &dstView, &dstRect, 0);
            uint32_t inv = DkInvalidateFlags_Image | DkInvalidateFlags_L2Cache;
            if (fi.isDepth) inv |= DkInvalidateFlags_Zcull;
            bs.Require(DkBarrier_Full, inv);
        }
        break;
    case RecordedCmdKind::CopyTexToBuf:
        if (op.srcTex && op.dstBuf && !op.srcTex->destroyed && !op.dstBuf->destroyed) {
            const auto& fi = op.srcTex->formatInfo;
            const uint32_t blocksX = std::max(1u, (op.extent.width + fi.blockWidth - 1u) / fi.blockWidth);
            const uint32_t blocksY = std::max(1u, (op.extent.height + fi.blockHeight - 1u) / fi.blockHeight);
            const uint32_t rowBytes = (op.bytesPerRow != 0) ? op.bytesPerRow : (blocksX * fi.bytesPerBlock);
            const uint32_t rows = (op.rowsPerImage != 0) ? op.rowsPerImage : blocksY;
            const DkCopyBuf dst{op.dstBuf->gpuAddr + op.dstOff, rowBytes, rowBytes * rows};
            const DkImageView srcView = MakeLayerMipView(op.srcTex, op.srcMip, op.srcOrigin.z);
            const uint32_t z = (op.srcTex->dimension == WGPUTextureDimension_3D) ? op.srcOrigin.z : 0u;
            const DkImageRect srcRect{op.srcOrigin.x, op.srcOrigin.y, z, op.extent.width, op.extent.height,
                                      std::max(1u, op.extent.depthOrArrayLayers)};
            bs.Require(DkBarrier_Full, DkInvalidateFlags_Image);
            bs.Flush(cmdBuf);
            dkCmdBufCopyImageToBuffer(cmdBuf, &srcView, &srcRect, &dst, 0);
            bs.Require(DkBarrier_Full, DkInvalidateFlags_L2Cache);
        }
        break;
    case RecordedCmdKind::CopyTexToTex:
        if (op.srcTex && op.dstTex && !op.srcTex->destroyed && !op.dstTex->destroyed) {
            const uint32_t layers =
                (op.dstTex->dimension == WGPUTextureDimension_3D) ? std::max(1u, op.extent.depthOrArrayLayers) : 1u;
            const uint32_t numSlices =
                (op.dstTex->dimension == WGPUTextureDimension_2D) ? std::max(1u, op.extent.depthOrArrayLayers) : 1u;
            bs.Require(DkBarrier_Fragments, DkInvalidateFlags_Image);
            bs.Flush(cmdBuf);
            for (uint32_t l = 0; l < numSlices; ++l) {
                const DkImageView srcV = MakeLayerMipView(op.srcTex, op.srcMip, op.srcOrigin.z + l);
                const DkImageView dstV = MakeLayerMipView(op.dstTex, op.dstMip, op.dstOrigin.z + l);
                const uint32_t sz = (op.srcTex->dimension == WGPUTextureDimension_3D) ? op.srcOrigin.z : 0u;
                const uint32_t dz = (op.dstTex->dimension == WGPUTextureDimension_3D) ? op.dstOrigin.z : 0u;
                const DkImageRect srcR{op.srcOrigin.x, op.srcOrigin.y, sz, op.extent.width, op.extent.height, layers};
                const DkImageRect dstR{op.dstOrigin.x, op.dstOrigin.y, dz, op.extent.width, op.extent.height, layers};
                dkCmdBufCopyImage(cmdBuf, &srcV, &srcR, &dstV, &dstR, 0);
            }
            uint32_t inv = DkInvalidateFlags_Image | DkInvalidateFlags_L2Cache;
            if (op.dstTex->formatInfo.isDepth) inv |= DkInvalidateFlags_Zcull;
            bs.Require(DkBarrier_Fragments, inv);
        }
        break;
    case RecordedCmdKind::ClearBuf:
        if (op.dstBuf && !op.dstBuf->destroyed && op.byteSize > 0) {
            const uint32_t sz = static_cast<uint32_t>(op.byteSize);
            const UploadSlice zeros = dev->core.AllocUpload(sz, 16u);
            if (zeros.cpuAddr) {
                std::memset(zeros.cpuAddr, 0, sz);
                dkCmdBufCopyBuffer(cmdBuf, zeros.gpuAddr, op.dstBuf->gpuAddr + op.dstOff, sz);
                bs.Require(DkBarrier_Full, DkInvalidateFlags_L2Cache);
            }
        }
        break;
    case RecordedCmdKind::WriteTimestamp:
        if (op.querySet && op.queryIndex < op.querySet->count) {
            dkCmdBufReportCounter(cmdBuf, DkCounter_Timestamp,
                                  op.querySet->gpuAddr + static_cast<uint64_t>(op.queryIndex) * 16u);
        }
        break;
    case RecordedCmdKind::ResolveQuerySet:
        if (op.querySet && op.dstBuf && !op.dstBuf->destroyed && op.querySet->cpuAddr) {
            bs.Require(DkBarrier_Full, DkInvalidateFlags_L2Cache);
            bs.Flush(cmdBuf);
            // Wait for timestamp reports to land if needed, convert raw ticks to ns (1.6276x)
            std::vector<uint64_t> ns(op.queryCount);
            for (uint32_t i = 0; i < op.queryCount && (op.queryIndex + i) < op.querySet->count; ++i) {
                const uint64_t raw = op.querySet->cpuAddr[(op.queryIndex + i) * 2u];
                ns[i] = dkTimestampToNs(raw);
            }
            const uint32_t bytes = static_cast<uint32_t>(ns.size() * sizeof(uint64_t));
            if (bytes > 0) {
                const UploadSlice slice = dev->core.AllocUpload(bytes, 16u);
                if (slice.cpuAddr) {
                    std::memcpy(slice.cpuAddr, ns.data(), bytes);
                    dkCmdBufCopyBuffer(cmdBuf, slice.gpuAddr, op.dstBuf->gpuAddr + op.dstOff, bytes);
                }
            }
        }
        break;
    }
    if (frameLogging && op.kind != RecordedCmdKind::RenderPass && op.kind != RecordedCmdKind::ComputePass) {
        g_dkCpuProf.execCopyNs += (DkNowNs() - opT0);
    }
    if (profIdx >= 0) {
        dkCmdBufReportCounter(cmdBuf, DkCounter_Timestamp,
                              slot.profGpu + static_cast<uint64_t>(profIdx) * 32u + 16u);
    }
}

void ReleaseRecordedOp(RecordedOp& op) {
    if (op.kind == RecordedCmdKind::RenderPass) {
        for (auto& c : op.renderPass.colors) {
            if (c.view) c.view->Release();
            if (c.resolveTarget) c.resolveTarget->Release();
        }
        if (op.renderPass.depthView) op.renderPass.depthView->Release();
        for (auto& cmd : op.renderPass.cmds) {
            if (cmd.renderPipeline) cmd.renderPipeline->Release();
            if (cmd.bindGroup) cmd.bindGroup->Release();
            if (cmd.buffer) cmd.buffer->Release();
        }
    } else if (op.kind == RecordedCmdKind::ComputePass) {
        for (auto& cmd : op.computeCmds) {
            if (cmd.pipeline) cmd.pipeline->Release();
            if (cmd.bindGroup) cmd.bindGroup->Release();
            if (cmd.buffer) cmd.buffer->Release();
        }
    }
    if (op.srcBuf) op.srcBuf->Release();
    if (op.dstBuf) op.dstBuf->Release();
    if (op.srcTex) op.srcTex->Release();
    if (op.dstTex) op.dstTex->Release();
    if (op.querySet) op.querySet->Release();
}

}  // namespace

DkCommandBuffer::~DkCommandBuffer() {
    for (auto& op : ops) ReleaseRecordedOp(op);
    if (device) device->Release();
}

DkCommandEncoder::~DkCommandEncoder() {
    for (auto& op : ops) ReleaseRecordedOp(op);
    if (device) device->Release();
}

DkRenderPassEncoder::~DkRenderPassEncoder() {
    for (auto& c : pass.colors) {
        if (c.view) c.view->Release();
        if (c.resolveTarget) c.resolveTarget->Release();
    }
    if (pass.depthView) pass.depthView->Release();
    for (auto& cmd : pass.cmds) {
        if (cmd.renderPipeline) cmd.renderPipeline->Release();
        if (cmd.bindGroup) cmd.bindGroup->Release();
        if (cmd.buffer) cmd.buffer->Release();
    }
    if (encoder) encoder->Release();
}

DkComputePassEncoder::~DkComputePassEncoder() {
    for (auto& cmd : cmds) {
        if (cmd.pipeline) cmd.pipeline->Release();
        if (cmd.bindGroup) cmd.bindGroup->Release();
        if (cmd.buffer) cmd.buffer->Release();
    }
    if (encoder) encoder->Release();
}

void SubmitCommandBuffers(DkWgpuDevice* dev, size_t count, WGPUCommandBuffer const* buffers) {
    if (!dev) return;
    std::lock_guard<std::mutex> lock(dev->submitMutex);
    dev->EnsureFrameOpen();

    FrameSlot& slot = dev->core.ActiveSlot();
    uint64_t lastDescEpoch = 0;
    uint64_t lastCodeEpoch = 0;
    BarrierState bs{};
    if (dev->pendingQueueBarrierType != 0) {
        bs.Require(static_cast<DkBarrier>(dev->pendingQueueBarrierType), dev->pendingQueueInvFlags);
        dev->pendingQueueBarrierType = 0;
        dev->pendingQueueInvFlags = 0;
        dev->lastQueueBuf = nullptr;
    }

    for (size_t i = 0; i < count; ++i) {
        auto* cb = reinterpret_cast<DkCommandBuffer*>(buffers[i]);
        if (!cb) continue;
        for (const auto& op : cb->ops) {
            ExecuteOp(dev, slot.cmdBuf, op, lastDescEpoch, lastCodeEpoch, bs);
        }
    }
    bs.Flush(slot.cmdBuf);

    const bool frameLogging = ::mscharged::g_switchFrameLogging.load(std::memory_order_relaxed);
    const uint64_t finT0 = frameLogging ? DkNowNs() : 0;
    dkCmdBufSignalFence(slot.cmdBuf, &slot.fence, true);
    const DkCmdList list = dkCmdBufFinishList(slot.cmdBuf);
    const uint64_t finT1 = frameLogging ? DkNowNs() : 0;
    if (frameLogging) g_dkCpuProf.finishNs += (finT1 - finT0);
    {
        std::lock_guard<std::mutex> qlock(dev->core.QueueMutex());
        dkQueueSubmitCommands(dev->core.Queue(), list);
        dkQueueFlush(dev->core.Queue());
    }
    if (frameLogging) {
        g_dkCpuProf.submitNs += (DkNowNs() - finT1);
        if (++g_dkCpuProf.submits >= 120) {
            const double inv = 1.0 / (static_cast<double>(g_dkCpuProf.submits) * 1e6);
            const double invS = 1.0 / static_cast<double>(g_dkCpuProf.submits);
            std::fprintf(
                stderr,
                "[dk-cpu] pass=%.2fms copy=%.2f fin=%.2f sub=%.2f | qBuf=%.1f qTex=%.1f setPipe=%.0f setBg=%.0f bindRes=%.0f draws=%.0f\n",
                g_dkCpuProf.execPassNs * inv, g_dkCpuProf.execCopyNs * inv, g_dkCpuProf.finishNs * inv,
                g_dkCpuProf.submitNs * inv, g_dkCpuProf.qWriteBufs * invS, g_dkCpuProf.qWriteTexs * invS,
                g_dkCpuProf.setPipe * invS, g_dkCpuProf.setBg * invS, g_dkCpuProf.bindRes * invS,
                g_dkCpuProf.draws * invS);
            g_dkCpuProf = {};
        }
    }
    ++dev->submitSerial;
    dev->lastFence = slot.fence;
    dev->hasLastFence = true;
    dev->core.AdvanceFrameSlot(dev->submitSerial);
    dev->activeFrameOpen = false;
}

void QueueWriteBuffer(DkWgpuDevice* dev, DkBuffer* buf, uint64_t offset, const void* data, size_t size) {
    if (!dev || !buf || buf->destroyed || !data || size == 0) return;
    std::lock_guard<std::mutex> lock(dev->submitMutex);
    if (::mscharged::g_switchFrameLogging.load(std::memory_order_relaxed)) ++g_dkCpuProf.qWriteBufs;
    dev->EnsureFrameOpen();

    const uint32_t sz = static_cast<uint32_t>(size);
    const UploadSlice slice = dev->core.AllocUpload(sz, 16u);
    if (!slice.cpuAddr) return;
    std::memcpy(slice.cpuAddr, data, size);

    FrameSlot& slot = dev->core.ActiveSlot();
    if (dev->lastQueueBuf == buf && dev->pendingQueueBarrierType != 0) {
        dkCmdBufBarrier(slot.cmdBuf, static_cast<DkBarrier>(dev->pendingQueueBarrierType),
                        dev->pendingQueueInvFlags);
        dev->pendingQueueBarrierType = 0;
        dev->pendingQueueInvFlags = 0;
    }
    dkCmdBufCopyBuffer(slot.cmdBuf, slice.gpuAddr, buf->gpuAddr + offset, sz);
    dev->pendingQueueBarrierType = static_cast<uint32_t>(DkBarrier_Full);
    dev->pendingQueueInvFlags |= DkInvalidateFlags_L2Cache;
    dev->lastQueueBuf = buf;
}

void QueueWriteTexture(DkWgpuDevice* dev, const WGPUTexelCopyTextureInfo* dst, const void* data, size_t dataSize,
                       const WGPUTexelCopyBufferLayout* layout, const WGPUExtent3D* writeSize) {
    if (!dev || !dst || !dst->texture || !data || dataSize == 0 || !layout || !writeSize) return;
    auto* tex = reinterpret_cast<DkTexture*>(dst->texture);
    if (tex->destroyed) return;

    std::lock_guard<std::mutex> lock(dev->submitMutex);
    if (::mscharged::g_switchFrameLogging.load(std::memory_order_relaxed)) ++g_dkCpuProf.qWriteTexs;
    dev->EnsureFrameOpen();

    const auto& fi = tex->formatInfo;
    const uint32_t blocksX = std::max(1u, (writeSize->width + fi.blockWidth - 1u) / fi.blockWidth);
    const uint32_t blocksY = std::max(1u, (writeSize->height + fi.blockHeight - 1u) / fi.blockHeight);
    const uint32_t rowBytes = (layout->bytesPerRow != WGPU_COPY_STRIDE_UNDEFINED && layout->bytesPerRow != 0)
                                  ? layout->bytesPerRow
                                  : (blocksX * fi.bytesPerBlock);
    const uint32_t rows = (layout->rowsPerImage != WGPU_COPY_STRIDE_UNDEFINED && layout->rowsPerImage != 0)
                              ? layout->rowsPerImage
                              : blocksY;
    const uint32_t uploadBytes = static_cast<uint32_t>(std::min<uint64_t>(dataSize - layout->offset, UINT32_MAX));
    const UploadSlice slice = dev->core.AllocUpload(uploadBytes, 64u);
    if (!slice.cpuAddr) return;
    std::memcpy(slice.cpuAddr, static_cast<const uint8_t*>(data) + layout->offset, uploadBytes);

    FrameSlot& slot = dev->core.ActiveSlot();
    const DkCopyBuf src{slice.gpuAddr, rowBytes, rowBytes * rows};
    const DkImageView dstView = MakeLayerMipView(tex, dst->mipLevel, dst->origin.z);
    const uint32_t z = (tex->dimension == WGPUTextureDimension_3D) ? dst->origin.z : 0u;
    const DkImageRect dstRect{dst->origin.x, dst->origin.y, z, writeSize->width, writeSize->height,
                              std::max(1u, writeSize->depthOrArrayLayers)};
    dkCmdBufCopyBufferToImage(slot.cmdBuf, &src, &dstView, &dstRect, 0);
    uint32_t inv = DkInvalidateFlags_Image | DkInvalidateFlags_L2Cache;
    if (fi.isDepth) inv |= DkInvalidateFlags_Zcull;
    dev->pendingQueueBarrierType = static_cast<uint32_t>(DkBarrier_Full);
    dev->pendingQueueInvFlags |= inv;
}

}  // namespace mscharged::dk
