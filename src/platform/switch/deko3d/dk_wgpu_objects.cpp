// SPDX-License-Identifier: CC0-1.0
// Native Nintendo Switch Deko3D WebGPU backend written for recharged_nx
// (informed by open-source Switch homebrew Deko3D guides: sa2-nx, nfsmw-nx, mkdd-nx).

#include "dk_wgpu_objects.hpp"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>

namespace mscharged::dk {

namespace {

DkBlendFactor ToDkBlendFactor(WGPUBlendFactor f, bool isAlpha) noexcept {
    switch (f) {
    case WGPUBlendFactor_Zero: return DkBlendFactor_Zero;
    case WGPUBlendFactor_One: return DkBlendFactor_One;
    case WGPUBlendFactor_Src: return isAlpha ? DkBlendFactor_SrcAlpha : DkBlendFactor_SrcColor;
    case WGPUBlendFactor_OneMinusSrc: return isAlpha ? DkBlendFactor_InvSrcAlpha : DkBlendFactor_InvSrcColor;
    case WGPUBlendFactor_SrcAlpha: return DkBlendFactor_SrcAlpha;
    case WGPUBlendFactor_OneMinusSrcAlpha: return DkBlendFactor_InvSrcAlpha;
    case WGPUBlendFactor_Dst: return isAlpha ? DkBlendFactor_DstAlpha : DkBlendFactor_DstColor;
    case WGPUBlendFactor_OneMinusDst: return isAlpha ? DkBlendFactor_InvDstAlpha : DkBlendFactor_InvDstColor;
    case WGPUBlendFactor_DstAlpha: return DkBlendFactor_DstAlpha;
    case WGPUBlendFactor_OneMinusDstAlpha: return DkBlendFactor_InvDstAlpha;
    case WGPUBlendFactor_SrcAlphaSaturated: return DkBlendFactor_SrcAlphaSaturate;
    case WGPUBlendFactor_Constant: return isAlpha ? DkBlendFactor_ConstAlpha : DkBlendFactor_ConstColor;
    case WGPUBlendFactor_OneMinusConstant: return isAlpha ? DkBlendFactor_InvConstAlpha : DkBlendFactor_InvConstColor;
    case WGPUBlendFactor_Src1: return isAlpha ? DkBlendFactor_Src1Alpha : DkBlendFactor_Src1Color;
    case WGPUBlendFactor_OneMinusSrc1: return isAlpha ? DkBlendFactor_InvSrc1Alpha : DkBlendFactor_InvSrc1Color;
    case WGPUBlendFactor_Src1Alpha: return DkBlendFactor_Src1Alpha;
    case WGPUBlendFactor_OneMinusSrc1Alpha: return DkBlendFactor_InvSrc1Alpha;
    default: return DkBlendFactor_One;
    }
}

DkBlendOp ToDkBlendOp(WGPUBlendOperation op) noexcept {
    switch (op) {
    case WGPUBlendOperation_Add: return DkBlendOp_Add;
    case WGPUBlendOperation_Subtract: return DkBlendOp_Sub;
    case WGPUBlendOperation_ReverseSubtract: return DkBlendOp_RevSub;
    case WGPUBlendOperation_Min: return DkBlendOp_Min;
    case WGPUBlendOperation_Max: return DkBlendOp_Max;
    default: return DkBlendOp_Add;
    }
}

DkCompareOp ToDkCompareOp(WGPUCompareFunction fn) noexcept {
    switch (fn) {
    case WGPUCompareFunction_Never: return DkCompareOp_Never;
    case WGPUCompareFunction_Less: return DkCompareOp_Less;
    case WGPUCompareFunction_Equal: return DkCompareOp_Equal;
    case WGPUCompareFunction_LessEqual: return DkCompareOp_Lequal;
    case WGPUCompareFunction_Greater: return DkCompareOp_Greater;
    case WGPUCompareFunction_NotEqual: return DkCompareOp_NotEqual;
    case WGPUCompareFunction_GreaterEqual: return DkCompareOp_Gequal;
    case WGPUCompareFunction_Always:
    default: return DkCompareOp_Always;
    }
}

DkStencilOp ToDkStencilOp(WGPUStencilOperation op) noexcept {
    switch (op) {
    case WGPUStencilOperation_Keep: return DkStencilOp_Keep;
    case WGPUStencilOperation_Zero: return DkStencilOp_Zero;
    case WGPUStencilOperation_Replace: return DkStencilOp_Replace;
    case WGPUStencilOperation_Invert: return DkStencilOp_Invert;
    case WGPUStencilOperation_IncrementClamp: return DkStencilOp_Incr;
    case WGPUStencilOperation_DecrementClamp: return DkStencilOp_Decr;
    case WGPUStencilOperation_IncrementWrap: return DkStencilOp_IncrWrap;
    case WGPUStencilOperation_DecrementWrap: return DkStencilOp_DecrWrap;
    default: return DkStencilOp_Keep;
    }
}

void TranslateVertexFormat(WGPUVertexFormat fmt, DkVtxAttribSize& outSize, DkVtxAttribType& outType,
                           bool& outBgra) noexcept {
    outBgra = false;
    switch (fmt) {
    case WGPUVertexFormat_Uint8: outSize = DkVtxAttribSize_1x8; outType = DkVtxAttribType_Uint; break;
    case WGPUVertexFormat_Uint8x2: outSize = DkVtxAttribSize_2x8; outType = DkVtxAttribType_Uint; break;
    case WGPUVertexFormat_Uint8x4: outSize = DkVtxAttribSize_4x8; outType = DkVtxAttribType_Uint; break;
    case WGPUVertexFormat_Sint8: outSize = DkVtxAttribSize_1x8; outType = DkVtxAttribType_Sint; break;
    case WGPUVertexFormat_Sint8x2: outSize = DkVtxAttribSize_2x8; outType = DkVtxAttribType_Sint; break;
    case WGPUVertexFormat_Sint8x4: outSize = DkVtxAttribSize_4x8; outType = DkVtxAttribType_Sint; break;
    case WGPUVertexFormat_Unorm8: outSize = DkVtxAttribSize_1x8; outType = DkVtxAttribType_Unorm; break;
    case WGPUVertexFormat_Unorm8x2: outSize = DkVtxAttribSize_2x8; outType = DkVtxAttribType_Unorm; break;
    case WGPUVertexFormat_Unorm8x4: outSize = DkVtxAttribSize_4x8; outType = DkVtxAttribType_Unorm; break;
    case WGPUVertexFormat_Unorm8x4BGRA: outSize = DkVtxAttribSize_4x8; outType = DkVtxAttribType_Unorm; outBgra = true; break;
    case WGPUVertexFormat_Snorm8: outSize = DkVtxAttribSize_1x8; outType = DkVtxAttribType_Snorm; break;
    case WGPUVertexFormat_Snorm8x2: outSize = DkVtxAttribSize_2x8; outType = DkVtxAttribType_Snorm; break;
    case WGPUVertexFormat_Snorm8x4: outSize = DkVtxAttribSize_4x8; outType = DkVtxAttribType_Snorm; break;
    case WGPUVertexFormat_Uint16: outSize = DkVtxAttribSize_1x16; outType = DkVtxAttribType_Uint; break;
    case WGPUVertexFormat_Uint16x2: outSize = DkVtxAttribSize_2x16; outType = DkVtxAttribType_Uint; break;
    case WGPUVertexFormat_Uint16x4: outSize = DkVtxAttribSize_4x16; outType = DkVtxAttribType_Uint; break;
    case WGPUVertexFormat_Sint16: outSize = DkVtxAttribSize_1x16; outType = DkVtxAttribType_Sint; break;
    case WGPUVertexFormat_Sint16x2: outSize = DkVtxAttribSize_2x16; outType = DkVtxAttribType_Sint; break;
    case WGPUVertexFormat_Sint16x4: outSize = DkVtxAttribSize_4x16; outType = DkVtxAttribType_Sint; break;
    case WGPUVertexFormat_Unorm16: outSize = DkVtxAttribSize_1x16; outType = DkVtxAttribType_Unorm; break;
    case WGPUVertexFormat_Unorm16x2: outSize = DkVtxAttribSize_2x16; outType = DkVtxAttribType_Unorm; break;
    case WGPUVertexFormat_Unorm16x4: outSize = DkVtxAttribSize_4x16; outType = DkVtxAttribType_Unorm; break;
    case WGPUVertexFormat_Snorm16: outSize = DkVtxAttribSize_1x16; outType = DkVtxAttribType_Snorm; break;
    case WGPUVertexFormat_Snorm16x2: outSize = DkVtxAttribSize_2x16; outType = DkVtxAttribType_Snorm; break;
    case WGPUVertexFormat_Snorm16x4: outSize = DkVtxAttribSize_4x16; outType = DkVtxAttribType_Snorm; break;
    case WGPUVertexFormat_Float16: outSize = DkVtxAttribSize_1x16; outType = DkVtxAttribType_Float; break;
    case WGPUVertexFormat_Float16x2: outSize = DkVtxAttribSize_2x16; outType = DkVtxAttribType_Float; break;
    case WGPUVertexFormat_Float16x4: outSize = DkVtxAttribSize_4x16; outType = DkVtxAttribType_Float; break;
    case WGPUVertexFormat_Float32: outSize = DkVtxAttribSize_1x32; outType = DkVtxAttribType_Float; break;
    case WGPUVertexFormat_Float32x2: outSize = DkVtxAttribSize_2x32; outType = DkVtxAttribType_Float; break;
    case WGPUVertexFormat_Float32x3: outSize = DkVtxAttribSize_3x32; outType = DkVtxAttribType_Float; break;
    case WGPUVertexFormat_Float32x4: outSize = DkVtxAttribSize_4x32; outType = DkVtxAttribType_Float; break;
    case WGPUVertexFormat_Uint32: outSize = DkVtxAttribSize_1x32; outType = DkVtxAttribType_Uint; break;
    case WGPUVertexFormat_Uint32x2: outSize = DkVtxAttribSize_2x32; outType = DkVtxAttribType_Uint; break;
    case WGPUVertexFormat_Uint32x3: outSize = DkVtxAttribSize_3x32; outType = DkVtxAttribType_Uint; break;
    case WGPUVertexFormat_Uint32x4: outSize = DkVtxAttribSize_4x32; outType = DkVtxAttribType_Uint; break;
    case WGPUVertexFormat_Sint32: outSize = DkVtxAttribSize_1x32; outType = DkVtxAttribType_Sint; break;
    case WGPUVertexFormat_Sint32x2: outSize = DkVtxAttribSize_2x32; outType = DkVtxAttribType_Sint; break;
    case WGPUVertexFormat_Sint32x3: outSize = DkVtxAttribSize_3x32; outType = DkVtxAttribType_Sint; break;
    case WGPUVertexFormat_Sint32x4: outSize = DkVtxAttribSize_4x32; outType = DkVtxAttribType_Sint; break;
    case WGPUVertexFormat_Unorm10_10_10_2: outSize = DkVtxAttribSize_10_10_10_2; outType = DkVtxAttribType_Unorm; break;
    case WGPUVertexFormat_Snorm10_10_10_2: outSize = DkVtxAttribSize_10_10_10_2; outType = DkVtxAttribType_Snorm; break;
    default: outSize = DkVtxAttribSize_4x32; outType = DkVtxAttribType_Float; break;
    }
}

DkPrimitive ToDkPrimitive(WGPUPrimitiveTopology topo) noexcept {
    switch (topo) {
    case WGPUPrimitiveTopology_PointList: return DkPrimitive_Points;
    case WGPUPrimitiveTopology_LineList: return DkPrimitive_Lines;
    case WGPUPrimitiveTopology_LineStrip: return DkPrimitive_LineStrip;
    case WGPUPrimitiveTopology_TriangleStrip: return DkPrimitive_TriangleStrip;
    case WGPUPrimitiveTopology_TriangleList:
    default: return DkPrimitive_Triangles;
    }
}

}  // namespace

FormatInfo TranslateTextureFormat(WGPUTextureFormat fmt) noexcept {
    switch (fmt) {
    case WGPUTextureFormat_R8Unorm: return {DkImageFormat_R8_Unorm, 1, 1, 1, false, false, false, false};
    case WGPUTextureFormat_R8Snorm: return {DkImageFormat_R8_Snorm, 1, 1, 1, false, false, false, false};
    case WGPUTextureFormat_R8Uint: return {DkImageFormat_R8_Uint, 1, 1, 1, false, false, false, false};
    case WGPUTextureFormat_R8Sint: return {DkImageFormat_R8_Sint, 1, 1, 1, false, false, false, false};
    case WGPUTextureFormat_R16Unorm: return {DkImageFormat_R16_Unorm, 2, 1, 1, false, false, false, false};
    case WGPUTextureFormat_R16Float: return {DkImageFormat_R16_Float, 2, 1, 1, false, false, false, false};
    case WGPUTextureFormat_RG8Unorm: return {DkImageFormat_RG8_Unorm, 2, 1, 1, false, false, false, false};
    case WGPUTextureFormat_R32Float: return {DkImageFormat_R32_Float, 4, 1, 1, false, false, false, false};
    case WGPUTextureFormat_R32Uint: return {DkImageFormat_R32_Uint, 4, 1, 1, false, false, false, false};
    case WGPUTextureFormat_RG16Float: return {DkImageFormat_RG16_Float, 4, 1, 1, false, false, false, false};
    case WGPUTextureFormat_RGBA8Unorm: return {DkImageFormat_RGBA8_Unorm, 4, 1, 1, false, false, false, false};
    case WGPUTextureFormat_RGBA8UnormSrgb: return {DkImageFormat_RGBA8_Unorm_sRGB, 4, 1, 1, false, false, false, false};
    case WGPUTextureFormat_RGBA8Snorm: return {DkImageFormat_RGBA8_Snorm, 4, 1, 1, false, false, false, false};
    case WGPUTextureFormat_RGBA8Uint: return {DkImageFormat_RGBA8_Uint, 4, 1, 1, false, false, false, false};
    case WGPUTextureFormat_RGBA8Sint: return {DkImageFormat_RGBA8_Sint, 4, 1, 1, false, false, false, false};
    case WGPUTextureFormat_BGRA8Unorm: return {DkImageFormat_BGRA8_Unorm, 4, 1, 1, false, false, false, true};
    case WGPUTextureFormat_BGRA8UnormSrgb: return {DkImageFormat_BGRA8_Unorm_sRGB, 4, 1, 1, false, false, false, true};
    case WGPUTextureFormat_RGB10A2Unorm: return {DkImageFormat_RGB10A2_Unorm, 4, 1, 1, false, false, false, false};
    case WGPUTextureFormat_RG32Float: return {DkImageFormat_RG32_Float, 8, 1, 1, false, false, false, false};
    case WGPUTextureFormat_RGBA16Float: return {DkImageFormat_RGBA16_Float, 8, 1, 1, false, false, false, false};
    case WGPUTextureFormat_RGBA32Float: return {DkImageFormat_RGBA32_Float, 16, 1, 1, false, false, false, false};
    case WGPUTextureFormat_Depth16Unorm: return {DkImageFormat_Z16, 2, 1, 1, true, false, false, false};
    case WGPUTextureFormat_Depth24Plus: return {DkImageFormat_Z24S8, 4, 1, 1, true, false, false, false};
    case WGPUTextureFormat_Depth24PlusStencil8: return {DkImageFormat_Z24S8, 4, 1, 1, true, true, false, false};
    case WGPUTextureFormat_Depth32Float: return {DkImageFormat_ZF32, 4, 1, 1, true, false, false, false};
    case WGPUTextureFormat_Depth32FloatStencil8: return {DkImageFormat_ZF32_X24S8, 8, 1, 1, true, true, false, false};
    case WGPUTextureFormat_BC1RGBAUnorm: return {DkImageFormat_RGBA_BC1, 8, 4, 4, false, false, true, false};
    case WGPUTextureFormat_BC1RGBAUnormSrgb: return {DkImageFormat_RGBA_BC1_sRGB, 8, 4, 4, false, false, true, false};
    case WGPUTextureFormat_BC2RGBAUnorm: return {DkImageFormat_RGBA_BC2, 16, 4, 4, false, false, true, false};
    case WGPUTextureFormat_BC2RGBAUnormSrgb: return {DkImageFormat_RGBA_BC2_sRGB, 16, 4, 4, false, false, true, false};
    case WGPUTextureFormat_BC3RGBAUnorm: return {DkImageFormat_RGBA_BC3, 16, 4, 4, false, false, true, false};
    case WGPUTextureFormat_BC3RGBAUnormSrgb: return {DkImageFormat_RGBA_BC3_sRGB, 16, 4, 4, false, false, true, false};
    case WGPUTextureFormat_BC4RUnorm: return {DkImageFormat_R_BC4_Unorm, 8, 4, 4, false, false, true, false};
    case WGPUTextureFormat_BC4RSnorm: return {DkImageFormat_R_BC4_Snorm, 8, 4, 4, false, false, true, false};
    case WGPUTextureFormat_BC5RGUnorm: return {DkImageFormat_RG_BC5_Unorm, 16, 4, 4, false, false, true, false};
    case WGPUTextureFormat_BC5RGSnorm: return {DkImageFormat_RG_BC5_Snorm, 16, 4, 4, false, false, true, false};
    case WGPUTextureFormat_BC7RGBAUnorm: return {DkImageFormat_RGBA_BC7_Unorm, 16, 4, 4, false, false, true, false};
    case WGPUTextureFormat_BC7RGBAUnormSrgb: return {DkImageFormat_RGBA_BC7_Unorm_sRGB, 16, 4, 4, false, false, true, false};
    default: return {DkImageFormat_RGBA8_Unorm, 4, 1, 1, false, false, false, false};
    }
}

uint64_t DkInstance::RegisterImmediateFuture(std::function<void()> cb) {
    std::lock_guard<std::mutex> lock(futuresMutex);
    const uint64_t id = nextFutureId++;
    FutureRecord rec;
    rec.kind = FutureRecord::Kind::Immediate;
    rec.completed = true;
    rec.invokeCallback = std::move(cb);
    futures.emplace(id, std::move(rec));
    return id;
}

uint64_t DkInstance::RegisterFenceFuture(const DkFence* fence, bool hasFence, std::function<void()> cb) {
    std::lock_guard<std::mutex> lock(futuresMutex);
    const uint64_t id = nextFutureId++;
    FutureRecord rec;
    rec.kind = hasFence ? FutureRecord::Kind::Fence : FutureRecord::Kind::Immediate;
    rec.completed = !hasFence;
    if (hasFence && fence) rec.fence = *fence;
    rec.hasFence = hasFence;
    rec.invokeCallback = std::move(cb);
    futures.emplace(id, std::move(rec));
    return id;
}

uint64_t DkInstance::RegisterNeverFuture() {
    std::lock_guard<std::mutex> lock(futuresMutex);
    const uint64_t id = nextFutureId++;
    FutureRecord rec;
    rec.kind = FutureRecord::Kind::Never;
    rec.completed = false;
    futures.emplace(id, std::move(rec));
    return id;
}

uint64_t DkInstance::ReserveFuture() {
    std::lock_guard<std::mutex> lock(futuresMutex);
    const uint64_t id = nextFutureId++;
    FutureRecord rec;
    rec.kind = FutureRecord::Kind::AsyncPipeline;
    rec.completed = false;
    rec.asyncMutex = std::make_shared<std::mutex>();
    rec.asyncCv = std::make_shared<std::condition_variable>();
    futures.emplace(id, std::move(rec));
    return id;
}

void DkInstance::CompleteReservedFuture(uint64_t id, std::function<void()> cb) {
    std::shared_ptr<std::mutex> m;
    std::shared_ptr<std::condition_variable> cv;
    {
        std::lock_guard<std::mutex> lock(futuresMutex);
        auto it = futures.find(id);
        if (it == futures.end()) return;
        m = it->second.asyncMutex;
        cv = it->second.asyncCv;
        it->second.invokeCallback = std::move(cb);
        if (m) {
            std::lock_guard<std::mutex> al(*m);
            it->second.completed = true;
        } else {
            it->second.completed = true;
        }
    }
    if (cv) cv->notify_all();
}

WGPUWaitStatus DkInstance::WaitAny(size_t count, WGPUFutureWaitInfo* infos, uint64_t timeoutNs) {
    if (count == 0 || !infos) return WGPUWaitStatus_Success;

    bool anyCompleted = false;
    for (size_t i = 0; i < count; ++i) {
        infos[i].completed = false;
        FutureRecord::Kind kind = FutureRecord::Kind::Never;
        bool alreadyDone = false;
        DkFence fence{};
        bool hasFence = false;
        std::shared_ptr<std::mutex> asyncMutex;
        std::shared_ptr<std::condition_variable> asyncCv;
        std::function<void()> cb;

        {
            std::lock_guard<std::mutex> lock(futuresMutex);
            auto it = futures.find(infos[i].future.id);
            if (it == futures.end()) {
                infos[i].completed = true;
                anyCompleted = true;
                continue;
            }
            kind = it->second.kind;
            alreadyDone = it->second.completed;
            fence = it->second.fence;
            hasFence = it->second.hasFence;
            asyncMutex = it->second.asyncMutex;
            asyncCv = it->second.asyncCv;
            if (alreadyDone) {
                cb = std::move(it->second.invokeCallback);
                futures.erase(it);
            }
        }

        if (kind == FutureRecord::Kind::Never) {
            continue;
        }
        if (alreadyDone) {
            if (cb) cb();
            infos[i].completed = true;
            anyCompleted = true;
            continue;
        }
        if (kind == FutureRecord::Kind::Fence && hasFence) {
            const int64_t dkTimeout = (timeoutNs >= uint64_t(INT64_MAX)) ? -1 : static_cast<int64_t>(timeoutNs);
            const DkResult r = dkFenceWait(&fence, dkTimeout);
            if (r == DkResult_Success) {
                std::function<void()> fcb;
                {
                    std::lock_guard<std::mutex> lock(futuresMutex);
                    auto it = futures.find(infos[i].future.id);
                    if (it != futures.end()) {
                        fcb = std::move(it->second.invokeCallback);
                        futures.erase(it);
                    }
                }
                if (fcb) fcb();
                infos[i].completed = true;
                anyCompleted = true;
            }
        } else if (kind == FutureRecord::Kind::AsyncPipeline && asyncMutex && asyncCv) {
            bool done = false;
            {
                std::unique_lock<std::mutex> al(*asyncMutex);
                auto isDone = [&] {
                    std::lock_guard<std::mutex> lock(futuresMutex);
                    auto it = futures.find(infos[i].future.id);
                    return it == futures.end() || it->second.completed;
                };
                if (timeoutNs == 0) {
                    done = isDone();
                } else if (timeoutNs >= uint64_t(INT64_MAX)) {
                    asyncCv->wait(al, isDone);
                    done = true;
                } else {
                    done = asyncCv->wait_for(al, std::chrono::nanoseconds(timeoutNs), isDone);
                }
            }
            if (done) {
                std::function<void()> fcb;
                {
                    std::lock_guard<std::mutex> lock(futuresMutex);
                    auto it = futures.find(infos[i].future.id);
                    if (it != futures.end()) {
                        fcb = std::move(it->second.invokeCallback);
                        futures.erase(it);
                    }
                }
                if (fcb) fcb();
                infos[i].completed = true;
                anyCompleted = true;
            }
        }
    }

    return anyCompleted ? WGPUWaitStatus_Success : WGPUWaitStatus_TimedOut;
}

void DkInstance::ProcessEvents() {
    std::vector<std::function<void()>> toInvoke;
    {
        std::lock_guard<std::mutex> lock(futuresMutex);
        for (auto it = futures.begin(); it != futures.end();) {
            bool ready = false;
            if (it->second.kind == FutureRecord::Kind::Immediate && it->second.completed) {
                ready = true;
            } else if (it->second.kind == FutureRecord::Kind::AsyncPipeline && it->second.completed) {
                ready = true;
            } else if (it->second.kind == FutureRecord::Kind::Fence && it->second.hasFence) {
                if (dkFenceWait(&it->second.fence, 0) == DkResult_Success) {
                    ready = true;
                }
            }
            if (ready) {
                if (it->second.invokeCallback) toInvoke.push_back(std::move(it->second.invokeCallback));
                it = futures.erase(it);
            } else {
                ++it;
            }
        }
    }
    for (auto& cb : toInvoke) {
        if (cb) cb();
    }
}

DkAdapter::~DkAdapter() {
    if (instance) instance->Release();
}

DkSurface::~DkSurface() {
    ReleaseSwapchainWrappers();
    if (device) device->Release();
    if (instance) instance->Release();
}

void DkSurface::ReleaseSwapchainWrappers() {
    for (auto*& tex : swapchainTextures) {
        if (tex) {
            tex->Release();
            tex = nullptr;
        }
    }
    acquiredSlot = -1;
}

DkWgpuQueue::~DkWgpuQueue() = default;

DkWgpuDevice::~DkWgpuDevice() {
    WaitIdle();
    compiler.Shutdown();
    core.Shutdown();
    if (queue) {
        queue->device = nullptr;
        queue->Release();
        queue = nullptr;
    }
    if (adapter) adapter->Release();
    if (instance) instance->Release();
}

void DkWgpuDevice::EnsureFrameOpen() {
    if (!activeFrameOpen) {
        core.BeginFrameSlot();
        activeFrameOpen = true;
    }
}

void DkWgpuDevice::WaitIdle() {
    std::lock_guard<std::mutex> lock(submitMutex);
    compiler.FlushAsyncTasks();
    if (core.Queue()) {
        std::lock_guard<std::mutex> qlock(core.QueueMutex());
        dkQueueWaitIdle(core.Queue());
    }
}

void DkWgpuDevice::ReportError(WGPUErrorType type, const char* msg) {
    std::fprintf(stderr, "[deko3d/wgpu] error(%d): %s\n", int(type), msg ? msg : "");
    if (errorCallbackInfo.callback) {
        WGPUDevice dev = reinterpret_cast<WGPUDevice>(this);
        errorCallbackInfo.callback(&dev, type, ToStringView(msg), errorCallbackInfo.userdata1,
                                   errorCallbackInfo.userdata2);
    }
}

DkBuffer::~DkBuffer() {
    Destroy();
    if (device) device->Release();
}

void DkBuffer::Destroy() {
    if (destroyed) return;
    destroyed = true;
    if (memBlock) {
        if (device && device->core.Device()) {
            device->core.DeferFreeMemBlock(memBlock);
        } else {
            dkMemBlockDestroy(memBlock);
        }
        memBlock = nullptr;
    }
    cpuAddr = nullptr;
    gpuAddr = 0;
}

DkTexture::~DkTexture() {
    Destroy();
    if (defaultView) defaultView->Release();
    if (device) device->Release();
}

void DkTexture::Destroy() {
    if (destroyed) return;
    destroyed = true;
    if (ownsAlloc && alloc.heapIndex != UINT32_MAX) {
        if (device && device->core.Device()) {
            device->core.DeferFreeImage(alloc);
        }
        alloc = {};
    }
}

DkTextureView::~DkTextureView() {
    if (imageDescId != UINT32_MAX && texture && texture->device && texture->device->core.Device()) {
        texture->device->core.DeferFreeImageDescriptor(imageDescId);
        imageDescId = UINT32_MAX;
    }
    if (texture) texture->Release();
}

DkWgpuSampler::~DkWgpuSampler() {
    if (samplerDescId != UINT32_MAX && device && device->core.Device()) {
        device->core.DeferFreeSamplerDescriptor(samplerDescId);
        samplerDescId = UINT32_MAX;
    }
    if (device) device->Release();
}

DkShaderModule::~DkShaderModule() {
    if (device) device->Release();
}

DkBindGroupLayout::~DkBindGroupLayout() {
    if (device) device->Release();
}

const DkBindGroup::BoundResource* DkBindGroup::Find(uint32_t binding) const noexcept {
    for (const auto& r : resources) {
        if (r.binding == binding) return &r;
    }
    return nullptr;
}

DkBindGroup::~DkBindGroup() {
    for (auto& r : resources) {
        if (r.buffer) r.buffer->Release();
        if (r.sampler) r.sampler->Release();
        if (r.textureView) r.textureView->Release();
    }
    if (layout) layout->Release();
    if (device) device->Release();
}

DkPipelineLayout::~DkPipelineLayout() {
    for (auto* l : layouts) {
        if (l) l->Release();
    }
    if (device) device->Release();
}

DkRenderPipeline::~DkRenderPipeline() {
    if (layout) layout->Release();
    if (device) device->Release();
}

DkComputePipeline::~DkComputePipeline() {
    if (layout) layout->Release();
    if (device) device->Release();
}

DkQuerySet::~DkQuerySet() {
    Destroy();
    if (device) device->Release();
}

void DkQuerySet::Destroy() {
    if (memBlock) {
        if (device && device->core.Device()) {
            device->core.DeferFreeMemBlock(memBlock);
        } else {
            dkMemBlockDestroy(memBlock);
        }
        memBlock = nullptr;
    }
    cpuAddr = nullptr;
    gpuAddr = 0;
}

bool BuildRenderPipeline(DkRenderPipeline* out, const WGPURenderPipelineDescriptor* desc) {
    if (!out || !out->device || !desc) return false;
    DkWgpuDevice* dev = out->device;

    // 1. Shaders
    if (!desc->vertex.module) return false;
    auto* vsMod = reinterpret_cast<DkShaderModule*>(desc->vertex.module);
    const std::string vsEntry =
        desc->vertex.entryPoint.data ? FromStringView(desc->vertex.entryPoint) : std::string("vs_main");
    if (!dev->compiler.CompileOrGet(vsMod->wgsl, vsMod->wgslHash, vsEntry, DkStage_Vertex, out->vs)) {
        return false;
    }

    if (desc->fragment && desc->fragment->module) {
        auto* fsMod = reinterpret_cast<DkShaderModule*>(desc->fragment->module);
        const std::string fsEntry =
            desc->fragment->entryPoint.data ? FromStringView(desc->fragment->entryPoint) : std::string("fs_main");
        if (!dev->compiler.CompileOrGet(fsMod->wgsl, fsMod->wgslHash, fsEntry, DkStage_Fragment, out->fs)) {
            return false;
        }
        out->hasFragment = true;
    }

    // 2. Vertex layout
    out->vtxBuffers.clear();
    out->vtxAttribs.clear();
    for (size_t bi = 0; bi < desc->vertex.bufferCount; ++bi) {
        const auto& vb = desc->vertex.buffers[bi];
        DkVtxBufferState bState{};
        bState.stride = static_cast<uint32_t>(vb.arrayStride);
        bState.divisor = (vb.stepMode == WGPUVertexStepMode_Instance) ? 1u : 0u;
        out->vtxBuffers.push_back(bState);

        for (size_t ai = 0; ai < vb.attributeCount; ++ai) {
            const auto& attr = vb.attributes[ai];
            DkVtxAttribState aState{};
            aState.bufferId = static_cast<uint32_t>(bi);
            aState.isFixed = 0;
            aState.offset = static_cast<uint32_t>(attr.offset);
            DkVtxAttribSize sz{};
            DkVtxAttribType ty{};
            bool bgra = false;
            TranslateVertexFormat(attr.format, sz, ty, bgra);
            aState.size = sz;
            aState.type = ty;
            aState.isBgra = bgra ? 1u : 0u;
            if (out->vtxAttribs.size() <= attr.shaderLocation) {
                out->vtxAttribs.resize(attr.shaderLocation + 1);
            }
            out->vtxAttribs[attr.shaderLocation] = aState;
        }
    }

    // 3. Primitive & Rasterizer
    out->primitive = ToDkPrimitive(desc->primitive.topology);
    dkRasterizerStateDefaults(&out->rasterizer);
    out->rasterizer.depthClampEnable = desc->primitive.unclippedDepth ? 1u : 0u;
    switch (desc->primitive.cullMode) {
    case WGPUCullMode_None: out->rasterizer.cullMode = DkFace_None; break;
    case WGPUCullMode_Front: out->rasterizer.cullMode = DkFace_Front; break;
    case WGPUCullMode_Back:
    default: out->rasterizer.cullMode = DkFace_Back; break;
    }
    out->rasterizer.frontFace =
        (desc->primitive.frontFace == WGPUFrontFace_CW) ? DkFrontFace_CW : DkFrontFace_CCW;

    // 4. Multisample
    dkMultisampleStateDefaults(&out->multisample);
    const uint32_t ms = std::max(1u, desc->multisample.count);
    const DkMsMode msMode = (ms >= 8) ? DkMsMode_8x : (ms >= 4) ? DkMsMode_4x : (ms >= 2) ? DkMsMode_2x : DkMsMode_1x;
    out->multisample.mode = msMode;
    out->multisample.rasterizerMode = msMode;
    out->multisample.alphaToCoverageEnable = desc->multisample.alphaToCoverageEnabled ? 1u : 0u;

    // 5. Depth / Stencil
    dkDepthStencilStateDefaults(&out->depthStencil);
    if (desc->depthStencil) {
        const auto& ds = *desc->depthStencil;
        const bool depthWrite = (ds.depthWriteEnabled == WGPUOptionalBool_True);
        const DkCompareOp cmp = ToDkCompareOp(ds.depthCompare);
        out->depthStencil.depthTestEnable = (cmp != DkCompareOp_Always || depthWrite) ? 1u : 0u;
        out->depthStencil.depthWriteEnable = depthWrite ? 1u : 0u;
        out->depthStencil.depthCompareOp = cmp;

        const bool hasStencil =
            (ds.stencilFront.compare != WGPUCompareFunction_Always &&
             ds.stencilFront.compare != WGPUCompareFunction_Undefined) ||
            ds.stencilFront.failOp != WGPUStencilOperation_Keep ||
            ds.stencilFront.depthFailOp != WGPUStencilOperation_Keep ||
            ds.stencilFront.passOp != WGPUStencilOperation_Keep ||
            (ds.stencilBack.compare != WGPUCompareFunction_Always &&
             ds.stencilBack.compare != WGPUCompareFunction_Undefined) ||
            ds.stencilBack.failOp != WGPUStencilOperation_Keep ||
            ds.stencilBack.depthFailOp != WGPUStencilOperation_Keep ||
            ds.stencilBack.passOp != WGPUStencilOperation_Keep;
        out->depthStencil.stencilTestEnable = hasStencil ? 1u : 0u;
        out->depthStencil.stencilFrontCompareOp = ToDkCompareOp(ds.stencilFront.compare);
        out->depthStencil.stencilFrontFailOp = ToDkStencilOp(ds.stencilFront.failOp);
        out->depthStencil.stencilFrontDepthFailOp = ToDkStencilOp(ds.stencilFront.depthFailOp);
        out->depthStencil.stencilFrontPassOp = ToDkStencilOp(ds.stencilFront.passOp);
        out->depthStencil.stencilBackCompareOp = ToDkCompareOp(ds.stencilBack.compare);
        out->depthStencil.stencilBackFailOp = ToDkStencilOp(ds.stencilBack.failOp);
        out->depthStencil.stencilBackDepthFailOp = ToDkStencilOp(ds.stencilBack.depthFailOp);
        out->depthStencil.stencilBackPassOp = ToDkStencilOp(ds.stencilBack.passOp);
        out->stencilReadMask = ds.stencilReadMask;
        out->stencilWriteMask = ds.stencilWriteMask;
        out->depthBias = float(ds.depthBias);
        out->depthBiasSlopeScale = ds.depthBiasSlopeScale;
        out->depthBiasClamp = ds.depthBiasClamp;
        if (ds.depthBias != 0 || ds.depthBiasSlopeScale != 0.0f) {
            out->rasterizer.depthBiasEnableMask = DkPolygonFlag_All;
        }
    } else {
        out->depthStencil.depthTestEnable = 0u;
        out->depthStencil.depthWriteEnable = 0u;
        out->depthStencil.depthCompareOp = DkCompareOp_Always;
    }

    // 6. Color & Blend
    dkColorStateDefaults(&out->colorState);
    dkColorWriteStateDefaults(&out->colorWriteState);
    out->colorTargetCount = 0;
    if (desc->fragment) {
        out->colorTargetCount = std::min<uint32_t>(uint32_t(desc->fragment->targetCount), DK_MAX_RENDER_TARGETS);
        for (uint32_t i = 0; i < out->colorTargetCount; ++i) {
            const auto& tgt = desc->fragment->targets[i];
            dkBlendStateDefaults(&out->blendStates[i]);
            if (tgt.format == WGPUTextureFormat_Undefined) {
                dkColorWriteStateSetMask(&out->colorWriteState, i, 0);
                continue;
            }
            uint32_t mask = 0;
            if (tgt.writeMask & WGPUColorWriteMask_Red) mask |= DkColorMask_R;
            if (tgt.writeMask & WGPUColorWriteMask_Green) mask |= DkColorMask_G;
            if (tgt.writeMask & WGPUColorWriteMask_Blue) mask |= DkColorMask_B;
            if (tgt.writeMask & WGPUColorWriteMask_Alpha) mask |= DkColorMask_A;
            dkColorWriteStateSetMask(&out->colorWriteState, i, mask);

            if (tgt.blend) {
                dkColorStateSetBlendEnable(&out->colorState, i, true);
                dkBlendStateSetOps(&out->blendStates[i], ToDkBlendOp(tgt.blend->color.operation),
                                   ToDkBlendOp(tgt.blend->alpha.operation));
                dkBlendStateSetFactors(&out->blendStates[i],
                                       ToDkBlendFactor(tgt.blend->color.srcFactor, false),
                                       ToDkBlendFactor(tgt.blend->color.dstFactor, false),
                                       ToDkBlendFactor(tgt.blend->alpha.srcFactor, true),
                                       ToDkBlendFactor(tgt.blend->alpha.dstFactor, true));
            } else {
                dkColorStateSetBlendEnable(&out->colorState, i, false);
            }
        }
    }

    out->valid = true;
    return true;
}

bool BuildComputePipeline(DkComputePipeline* out, const WGPUComputePipelineDescriptor* desc) {
    if (!out || !out->device || !desc || !desc->compute.module) return false;
    auto* csMod = reinterpret_cast<DkShaderModule*>(desc->compute.module);
    const std::string entry =
        desc->compute.entryPoint.data ? FromStringView(desc->compute.entryPoint) : std::string("main");
    out->valid = out->device->compiler.CompileOrGet(csMod->wgsl, csMod->wgslHash, entry, DkStage_Compute, out->cs);
    return out->valid;
}

}  // namespace mscharged::dk
