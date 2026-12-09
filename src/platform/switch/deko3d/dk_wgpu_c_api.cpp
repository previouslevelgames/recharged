// SPDX-License-Identifier: CC0-1.0
// Native Nintendo Switch Deko3D WebGPU backend written for recharged_nx
// (informed by open-source Switch homebrew Deko3D guides: sa2-nx, nfsmw-nx, mkdd-nx).

#include "dk_wgpu_objects.hpp"

#include <dawn/native/DawnNative.h>
#include <dawn/platform/DawnPlatform.h>
#include <webgpu/webgpu.h>
#include <webgpu/webgpu_cpp.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <vector>

namespace mscharged {
extern std::atomic<bool> g_switchFrameLogging;
}

namespace mscharged::dk {
void SubmitCommandBuffers(DkWgpuDevice* dev, size_t count, WGPUCommandBuffer const* buffers);
void QueueWriteBuffer(DkWgpuDevice* dev, DkBuffer* buf, uint64_t offset, const void* data, size_t size);
void QueueWriteTexture(DkWgpuDevice* dev, const WGPUTexelCopyTextureInfo* dst, const void* data, size_t dataSize,
                       const WGPUTexelCopyBufferLayout* layout, const WGPUExtent3D* writeSize);
}  // namespace mscharged::dk

using namespace mscharged::dk;

namespace {

struct DkPerfAccum {
    std::chrono::steady_clock::time_point winStart = std::chrono::steady_clock::now();
    uint64_t acqUs = 0;
    uint64_t subUs = 0;
    uint64_t wbufUs = 0;
    uint64_t wtexUs = 0;
    uint64_t presUs = 0;
    uint64_t waitUs = 0;
    uint32_t frames = 0;
};
DkPerfAccum g_dkPerf;

const WGPUChainedStruct* FindChain(const WGPUChainedStruct* chain, WGPUSType sType) noexcept {
    while (chain) {
        if (chain->sType == sType) return chain;
        chain = chain->next;
    }
    return nullptr;
}

DkFilter ToDkFilter(WGPUFilterMode f) noexcept {
    return (f == WGPUFilterMode_Linear) ? DkFilter_Linear : DkFilter_Nearest;
}

DkMipFilter ToDkMipFilter(WGPUMipmapFilterMode f) noexcept {
    return (f == WGPUMipmapFilterMode_Linear) ? DkMipFilter_Linear : DkMipFilter_Nearest;
}

DkWrapMode ToDkWrapMode(WGPUAddressMode m) noexcept {
    switch (m) {
    case WGPUAddressMode_Repeat: return DkWrapMode_Repeat;
    case WGPUAddressMode_MirrorRepeat: return DkWrapMode_MirroredRepeat;
    case WGPUAddressMode_ClampToEdge:
    default: return DkWrapMode_ClampToEdge;
    }
}

DkCompareOp ToDkSamplerCompare(WGPUCompareFunction fn) noexcept {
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

DkImageSwizzle ToDkSwizzle(WGPUComponentSwizzle sw, DkImageSwizzle def) noexcept {
    switch (sw) {
    case WGPUComponentSwizzle_Zero: return DkImageSwizzle_Zero;
    case WGPUComponentSwizzle_One: return DkImageSwizzle_One;
    case WGPUComponentSwizzle_R: return DkImageSwizzle_Red;
    case WGPUComponentSwizzle_G: return DkImageSwizzle_Green;
    case WGPUComponentSwizzle_B: return DkImageSwizzle_Blue;
    case WGPUComponentSwizzle_A: return DkImageSwizzle_Alpha;
    case WGPUComponentSwizzle_Undefined:
    default: return def;
    }
}

DkImageType ToDkImageViewType(WGPUTextureViewDimension dim, uint32_t sampleCount) noexcept {
    switch (dim) {
    case WGPUTextureViewDimension_1D: return DkImageType_1D;
    case WGPUTextureViewDimension_2D: return (sampleCount > 1) ? DkImageType_2DMS : DkImageType_2D;
    case WGPUTextureViewDimension_2DArray: return (sampleCount > 1) ? DkImageType_2DMSArray : DkImageType_2DArray;
    case WGPUTextureViewDimension_Cube: return DkImageType_Cubemap;
    case WGPUTextureViewDimension_CubeArray: return DkImageType_CubemapArray;
    case WGPUTextureViewDimension_3D: return DkImageType_3D;
    default: return (sampleCount > 1) ? DkImageType_2DMS : DkImageType_2D;
    }
}

const WGPUFeatureName kSupportedFeatures[] = {
    WGPUFeatureName_CoreFeaturesAndLimits,
    WGPUFeatureName_DepthClipControl,
    WGPUFeatureName_Depth32FloatStencil8,
    WGPUFeatureName_TextureCompressionBC,
    WGPUFeatureName_TimestampQuery,
    WGPUFeatureName_IndirectFirstInstance,
    WGPUFeatureName_DualSourceBlending,
    WGPUFeatureName_TextureComponentSwizzle,
    WGPUFeatureName_Float32Filterable,
    WGPUFeatureName_Float32Blendable,
};

const WGPUTextureFormat kSurfaceFormats[] = {
    WGPUTextureFormat_RGBA8Unorm,
    WGPUTextureFormat_BGRA8Unorm,
};

const WGPUPresentMode kPresentModes[] = {
    WGPUPresentMode_Fifo,
    WGPUPresentMode_Immediate,
};

const WGPUCompositeAlphaMode kAlphaModes[] = {
    WGPUCompositeAlphaMode_Opaque,
};

void FillLimits(WGPULimits* limits) noexcept {
    if (!limits) return;
    std::memset(limits, 0, sizeof(*limits));
    limits->maxTextureDimension1D = 8192;
    limits->maxTextureDimension2D = 8192;
    limits->maxTextureDimension3D = 2048;
    limits->maxTextureArrayLayers = 256;
    limits->maxBindGroups = 4;
    limits->maxBindGroupsPlusVertexBuffers = 24;
    limits->maxBindingsPerBindGroup = 64;
    limits->maxDynamicUniformBuffersPerPipelineLayout = 8;
    limits->maxDynamicStorageBuffersPerPipelineLayout = 4;
    limits->maxSampledTexturesPerShaderStage = 32;
    limits->maxSamplersPerShaderStage = 16;
    limits->maxStorageBuffersPerShaderStage = 16;
    limits->maxStorageTexturesPerShaderStage = 8;
    limits->maxUniformBuffersPerShaderStage = 15;
    limits->maxUniformBufferBindingSize = 65536;
    limits->maxStorageBufferBindingSize = 128u * 1024u * 1024u;
    limits->minUniformBufferOffsetAlignment = 256;
    limits->minStorageBufferOffsetAlignment = 256;
    limits->maxVertexBuffers = 16;
    limits->maxBufferSize = 256u * 1024u * 1024u;
    limits->maxVertexAttributes = 16;
    limits->maxVertexBufferArrayStride = 2048;
    limits->maxInterStageShaderVariables = 16;
    limits->maxColorAttachments = 8;
    limits->maxColorAttachmentBytesPerSample = 64;
    limits->maxComputeWorkgroupStorageSize = 16384;
    limits->maxComputeInvocationsPerWorkgroup = 1024;
    limits->maxComputeWorkgroupSizeX = 1024;
    limits->maxComputeWorkgroupSizeY = 1024;
    limits->maxComputeWorkgroupSizeZ = 64;
    limits->maxComputeWorkgroupsPerDimension = 65535;
    limits->maxImmediateSize = 256;
}

void FillAdapterInfo(WGPUAdapterInfo* info) noexcept {
    if (!info) return;
    std::memset(info, 0, sizeof(*info));
    info->vendor = ToStringView("NVIDIA");
    info->architecture = ToStringView("Maxwell GM20B");
    info->device = ToStringView("NVIDIA Tegra X1 (Deko3D)");
    info->description = ToStringView("Nintendo Switch Deko3D");
    info->backendType = WGPUBackendType_Vulkan;
    info->adapterType = WGPUAdapterType_IntegratedGPU;
    info->vendorID = 0x10DE;
    info->deviceID = 0x0FA0;
    info->subgroupMinSize = 32;
    info->subgroupMaxSize = 32;
}

// Adapter/Device cache forwarding for WGPUDawnCacheDeviceDescriptor
struct CacheBridge {
    WGPUDawnLoadCacheDataCallback loadCb = nullptr;
    void* loadUserdata1 = nullptr;
    void* loadUserdata2 = nullptr;
    WGPUDawnStoreCacheDataCallback storeCb = nullptr;
    void* storeUserdata1 = nullptr;
    void* storeUserdata2 = nullptr;
};
CacheBridge g_cacheBridge;

size_t BridgeLoadCache(const void* key, size_t keySize, void* value, size_t valueSize, void*) {
    if (!g_cacheBridge.loadCb) return 0;
    return g_cacheBridge.loadCb(keySize, static_cast<const uint8_t*>(key), valueSize, static_cast<uint8_t*>(value),
                                g_cacheBridge.loadUserdata1, g_cacheBridge.loadUserdata2);
}

void BridgeStoreCache(const void* key, size_t keySize, const void* value, size_t valueSize, void*) {
    if (!g_cacheBridge.storeCb) return;
    g_cacheBridge.storeCb(keySize, static_cast<const uint8_t*>(key), valueSize, static_cast<const uint8_t*>(value),
                          g_cacheBridge.storeUserdata1, g_cacheBridge.storeUserdata2);
}

}  // namespace

// ---- dawn::native & dawn::platform bindings ----
namespace dawn::native {

DawnInstanceDescriptor::DawnInstanceDescriptor() {
    sType = wgpu::SType::DawnInstanceDescriptor;
}

bool DawnInstanceDescriptor::operator==(const DawnInstanceDescriptor& rhs) const {
    return sType == rhs.sType && nextInChain == rhs.nextInChain &&
           additionalRuntimeSearchPathsCount == rhs.additionalRuntimeSearchPathsCount &&
           additionalRuntimeSearchPaths == rhs.additionalRuntimeSearchPaths &&
           platform == rhs.platform &&
           backendValidationLevel == rhs.backendValidationLevel &&
           beginCaptureOnStartup == rhs.beginCaptureOnStartup &&
           loggingCallbackInfo.nextInChain == rhs.loggingCallbackInfo.nextInChain &&
           loggingCallbackInfo.callback == rhs.loggingCallbackInfo.callback &&
           loggingCallbackInfo.userdata1 == rhs.loggingCallbackInfo.userdata1 &&
           loggingCallbackInfo.userdata2 == rhs.loggingCallbackInfo.userdata2;
}

Adapter::Adapter() = default;
Adapter::Adapter(AdapterBase* impl) : mImpl(impl) {
    if (mImpl) wgpuAdapterAddRef(reinterpret_cast<WGPUAdapter>(mImpl));
}
Adapter::~Adapter() {
    if (mImpl) wgpuAdapterRelease(reinterpret_cast<WGPUAdapter>(mImpl));
}
Adapter::Adapter(const Adapter& other) : mImpl(other.mImpl) {
    if (mImpl) wgpuAdapterAddRef(reinterpret_cast<WGPUAdapter>(mImpl));
}
Adapter& Adapter::operator=(const Adapter& other) {
    if (this != &other) {
        if (mImpl) wgpuAdapterRelease(reinterpret_cast<WGPUAdapter>(mImpl));
        mImpl = other.mImpl;
        if (mImpl) wgpuAdapterAddRef(reinterpret_cast<WGPUAdapter>(mImpl));
    }
    return *this;
}
void Adapter::SetUseTieredLimits(bool) {}
bool Adapter::SupportsExternalImages() const {
    return false;
}
Adapter::operator bool() const {
    return mImpl != nullptr;
}
WGPUDevice Adapter::CreateDevice(const WGPUDeviceDescriptor* desc) {
    return mImpl ? wgpuAdapterCreateDevice(reinterpret_cast<WGPUAdapter>(mImpl), desc) : nullptr;
}
WGPUDevice Adapter::CreateDevice(const wgpu::DeviceDescriptor* desc) {
    return CreateDevice(reinterpret_cast<const WGPUDeviceDescriptor*>(desc));
}
WGPUAdapter Adapter::Get() const {
    return reinterpret_cast<WGPUAdapter>(mImpl);
}
void Adapter::ResetInternalDeviceForTesting() {}

Instance::Instance(const WGPUInstanceDescriptor* desc)
    : mImpl(reinterpret_cast<InstanceBase*>(wgpuCreateInstance(desc))) {}
Instance::Instance(const wgpu::InstanceDescriptor* desc)
    : mImpl(reinterpret_cast<InstanceBase*>(
          wgpuCreateInstance(reinterpret_cast<const WGPUInstanceDescriptor*>(desc)))) {}
Instance::Instance(InstanceBase* impl) : mImpl(impl) {
    if (mImpl) wgpuInstanceAddRef(reinterpret_cast<WGPUInstance>(mImpl));
}
Instance::~Instance() {
    if (mImpl) wgpuInstanceRelease(reinterpret_cast<WGPUInstance>(mImpl));
}
WGPUInstance Instance::Get() const {
    return reinterpret_cast<WGPUInstance>(mImpl);
}

std::vector<Adapter> Instance::EnumerateAdapters(const WGPURequestAdapterOptions*) const {
    if (!mImpl) return {};
    auto* ad = new DkAdapter();
    ad->instance = reinterpret_cast<DkInstance*>(mImpl);
    ad->instance->AddRef();
    std::vector<Adapter> out;
    out.emplace_back(reinterpret_cast<AdapterBase*>(ad));
    ad->Release();
    return out;
}

std::vector<Adapter> Instance::EnumerateAdapters(const wgpu::RequestAdapterOptions* options) const {
    return EnumerateAdapters(reinterpret_cast<const WGPURequestAdapterOptions*>(options));
}

void Instance::SetBackendValidationLevel(BackendValidationLevel) {}
void Instance::DisconnectDawnPlatform() {}

std::vector<const char*> GetTogglesUsed(const wgpu::Adapter&) {
    return {};
}
std::vector<const char*> GetTogglesUsed(WGPUDevice) {
    return {};
}
bool DeviceTick(WGPUDevice device) {
    wgpuDeviceTick(device);
    return false;
}
bool InstanceProcessEvents(WGPUInstance instance) {
    wgpuInstanceProcessEvents(instance);
    return false;
}
void PerformIdleTasks(const wgpu::Device&) {}
bool ReduceMemoryUsage(WGPUDevice) {
    return false;
}
bool IsDeviceLost(WGPUDevice) {
    return false;
}

}  // namespace dawn::native

namespace dawn::platform {

CachingInterface::CachingInterface() = default;
CachingInterface::~CachingInterface() = default;
Platform::Platform() = default;
Platform::~Platform() = default;

const unsigned char* Platform::GetTraceCategoryEnabledFlag(TraceCategory) {
    static const unsigned char disabled = 0;
    return &disabled;
}
double Platform::MonotonicallyIncreasingTime() {
    return 0.0;
}
uint64_t Platform::AddTraceEvent(char, const unsigned char*, const char*, uint64_t, double, int,
                                 const char**, const unsigned char*, const uint64_t*, unsigned char) {
    return 0;
}
void Platform::HistogramCustomCounts(const char*, int, int, int, int) {}
void Platform::HistogramCustomCountsHPC(const char*, int, int, int, int) {}
void Platform::HistogramEnumeration(const char*, int, int) {}
void Platform::HistogramSparse(const char*, int) {}
void Platform::HistogramBoolean(const char*, bool) {}
CachingInterface* Platform::GetCachingInterface() {
    return nullptr;
}
std::unique_ptr<WorkerTaskPool> Platform::CreateWorkerTaskPool() {
    return nullptr;
}
std::unique_ptr<JobHandle> WorkerTaskPool::PostWorkerJob(PostWorkerJobCallback, void*) {
    return nullptr;
}
bool Platform::IsFeatureEnabled(Features) {
    return false;
}
void Platform::ReportProgress() {}

}  // namespace dawn::platform

extern "C" {

// ---- Instance ----
WGPUInstance wgpuCreateInstance(WGPUInstanceDescriptor const* descriptor) {
    auto* inst = new DkInstance();
    if (descriptor) {
        if (const auto* dawnDesc = reinterpret_cast<const dawn::native::DawnInstanceDescriptor*>(
                FindChain(descriptor->nextInChain, WGPUSType_DawnInstanceDescriptor))) {
            inst->loggingCallback = dawnDesc->loggingCallbackInfo.callback;
            inst->loggingUserdata1 = dawnDesc->loggingCallbackInfo.userdata1;
            inst->loggingUserdata2 = dawnDesc->loggingCallbackInfo.userdata2;
        }
    }
    return reinterpret_cast<WGPUInstance>(inst);
}

void wgpuInstanceAddRef(WGPUInstance instance) {
    if (instance) reinterpret_cast<DkInstance*>(instance)->AddRef();
}
void wgpuInstanceRelease(WGPUInstance instance) {
    if (instance) reinterpret_cast<DkInstance*>(instance)->Release();
}

void wgpuInstanceProcessEvents(WGPUInstance instance) {
    if (instance) reinterpret_cast<DkInstance*>(instance)->ProcessEvents();
}

WGPUWaitStatus wgpuInstanceWaitAny(WGPUInstance instance, size_t futureCount, WGPUFutureWaitInfo* futures,
                                   uint64_t timeoutNS) {
    if (!instance) return WGPUWaitStatus_Error;
    const bool frameLogging = mscharged::g_switchFrameLogging.load(std::memory_order_relaxed);
    const auto t0 = frameLogging ? std::chrono::steady_clock::now() : std::chrono::steady_clock::time_point{};
    const WGPUWaitStatus st = reinterpret_cast<DkInstance*>(instance)->WaitAny(futureCount, futures, timeoutNS);
    if (frameLogging) {
        g_dkPerf.waitUs += static_cast<uint64_t>(
            std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - t0).count());
    }
    return st;
}

WGPUFuture wgpuInstanceRequestAdapter(WGPUInstance instance, WGPURequestAdapterOptions const*,
                                      WGPURequestAdapterCallbackInfo callbackInfo) {
    auto* inst = reinterpret_cast<DkInstance*>(instance);
    if (!inst) return {0};
    auto* ad = new DkAdapter();
    ad->instance = inst;
    inst->AddRef();

    auto invoke = [callbackInfo, ad]() mutable {
        if (callbackInfo.callback) {
            callbackInfo.callback(WGPURequestAdapterStatus_Success, reinterpret_cast<WGPUAdapter>(ad),
                                  ToStringView(nullptr), callbackInfo.userdata1, callbackInfo.userdata2);
        } else {
            ad->Release();
        }
    };
    if (callbackInfo.mode == WGPUCallbackMode_AllowSpontaneous) {
        invoke();
        return {inst->RegisterImmediateFuture(nullptr)};
    }
    return {inst->RegisterImmediateFuture(std::move(invoke))};
}

WGPUSurface wgpuInstanceCreateSurface(WGPUInstance instance, WGPUSurfaceDescriptor const* descriptor) {
    auto* inst = reinterpret_cast<DkInstance*>(instance);
    if (!inst) return nullptr;
    auto* surf = new DkSurface();
    surf->instance = inst;
    inst->AddRef();
    if (descriptor) {
        if (const auto* sw = reinterpret_cast<const WGPUSurfaceSourceSwitchNWindow*>(
                FindChain(descriptor->nextInChain, WGPUSType_SurfaceSourceSwitchNWindow))) {
            surf->nwindow = sw->window;
        }
    }
    if (!surf->nwindow) surf->nwindow = nwindowGetDefault();
    return reinterpret_cast<WGPUSurface>(surf);
}

WGPUBool wgpuInstanceHasWGSLLanguageFeature(WGPUInstance, WGPUWGSLLanguageFeatureName) {
    return 1;
}
void wgpuInstanceGetWGSLLanguageFeatures(WGPUInstance, WGPUSupportedWGSLLanguageFeatures* features) {
    if (features) {
        features->featureCount = 0;
        features->features = nullptr;
    }
}

// ---- Adapter ----
void wgpuAdapterAddRef(WGPUAdapter adapter) {
    if (adapter) reinterpret_cast<DkAdapter*>(adapter)->AddRef();
}
void wgpuAdapterRelease(WGPUAdapter adapter) {
    if (adapter) reinterpret_cast<DkAdapter*>(adapter)->Release();
}
WGPUInstance wgpuAdapterGetInstance(WGPUAdapter adapter) {
    if (!adapter) return nullptr;
    auto* ad = reinterpret_cast<DkAdapter*>(adapter);
    ad->instance->AddRef();
    return reinterpret_cast<WGPUInstance>(ad->instance);
}
WGPUStatus wgpuAdapterGetLimits(WGPUAdapter, WGPULimits* limits) {
    FillLimits(limits);
    return WGPUStatus_Success;
}
WGPUStatus wgpuAdapterGetInfo(WGPUAdapter, WGPUAdapterInfo* info) {
    FillAdapterInfo(info);
    return WGPUStatus_Success;
}
void wgpuAdapterInfoFreeMembers(WGPUAdapterInfo) {}

WGPUBool wgpuAdapterHasFeature(WGPUAdapter, WGPUFeatureName feature) {
    for (auto f : kSupportedFeatures) {
        if (f == feature) return 1;
    }
    return 0;
}
void wgpuAdapterGetFeatures(WGPUAdapter, WGPUSupportedFeatures* features) {
    if (!features) return;
    features->featureCount = sizeof(kSupportedFeatures) / sizeof(kSupportedFeatures[0]);
    features->features = kSupportedFeatures;
}
void wgpuSupportedFeaturesFreeMembers(WGPUSupportedFeatures) {}

WGPUDevice wgpuAdapterCreateDevice(WGPUAdapter adapter, WGPUDeviceDescriptor const* descriptor) {
    auto* ad = reinterpret_cast<DkAdapter*>(adapter);
    if (!ad) return nullptr;

    auto* dev = new DkWgpuDevice();
    dev->instance = ad->instance;
    dev->instance->AddRef();
    dev->adapter = ad;
    ad->AddRef();

    if (!dev->core.Initialize()) {
        dev->Release();
        return nullptr;
    }

    ShaderCacheHooks cacheHooks{};
    if (descriptor) {
        dev->errorCallbackInfo = descriptor->uncapturedErrorCallbackInfo;
        dev->lostCallbackInfo = descriptor->deviceLostCallbackInfo;
        if (const auto* cacheDesc = reinterpret_cast<const WGPUDawnCacheDeviceDescriptor*>(
                FindChain(descriptor->nextInChain, WGPUSType_DawnCacheDeviceDescriptor))) {
            g_cacheBridge.loadCb = cacheDesc->dawnLoadCacheDataCallbackInfo.callback;
            g_cacheBridge.loadUserdata1 = cacheDesc->dawnLoadCacheDataCallbackInfo.userdata1;
            g_cacheBridge.loadUserdata2 = cacheDesc->dawnLoadCacheDataCallbackInfo.userdata2;
            g_cacheBridge.storeCb = cacheDesc->dawnStoreCacheDataCallbackInfo.callback;
            g_cacheBridge.storeUserdata1 = cacheDesc->dawnStoreCacheDataCallbackInfo.userdata1;
            g_cacheBridge.storeUserdata2 = cacheDesc->dawnStoreCacheDataCallbackInfo.userdata2;
            cacheHooks.load = g_cacheBridge.loadCb ? BridgeLoadCache : nullptr;
            cacheHooks.store = g_cacheBridge.storeCb ? BridgeStoreCache : nullptr;
        }
    }

    if (!dev->compiler.Initialize(&dev->core, cacheHooks)) {
        dev->Release();
        return nullptr;
    }

    dev->queue = new DkWgpuQueue();
    dev->queue->device = dev;
    dev->lostFutureId = dev->instance->RegisterNeverFuture();
    return reinterpret_cast<WGPUDevice>(dev);
}

WGPUFuture wgpuAdapterRequestDevice(WGPUAdapter adapter, WGPUDeviceDescriptor const* descriptor,
                                    WGPURequestDeviceCallbackInfo callbackInfo) {
    auto* ad = reinterpret_cast<DkAdapter*>(adapter);
    if (!ad) return {0};
    WGPUDevice dev = wgpuAdapterCreateDevice(adapter, descriptor);
    const WGPURequestDeviceStatus st = dev ? WGPURequestDeviceStatus_Success : WGPURequestDeviceStatus_Error;
    const char* err = dev ? nullptr : "Failed to initialize Deko3D device";
    auto invoke = [callbackInfo, st, dev, err]() mutable {
        if (callbackInfo.callback) {
            callbackInfo.callback(st, dev, ToStringView(err), callbackInfo.userdata1, callbackInfo.userdata2);
        } else if (dev) {
            wgpuDeviceRelease(dev);
        }
    };
    if (callbackInfo.mode == WGPUCallbackMode_AllowSpontaneous) {
        invoke();
        return {ad->instance->RegisterImmediateFuture(nullptr)};
    }
    return {ad->instance->RegisterImmediateFuture(std::move(invoke))};
}

// ---- Device ----
void wgpuDeviceAddRef(WGPUDevice device) {
    if (device) reinterpret_cast<DkWgpuDevice*>(device)->AddRef();
}
void wgpuDeviceRelease(WGPUDevice device) {
    if (device) reinterpret_cast<DkWgpuDevice*>(device)->Release();
}
void wgpuDeviceDestroy(WGPUDevice device) {
    if (device) reinterpret_cast<DkWgpuDevice*>(device)->WaitIdle();
}
void wgpuDeviceSetLabel(WGPUDevice, WGPUStringView) {}
void wgpuDeviceTick(WGPUDevice device) {
    if (device) reinterpret_cast<DkWgpuDevice*>(device)->instance->ProcessEvents();
}
WGPUQueue wgpuDeviceGetQueue(WGPUDevice device) {
    if (!device) return nullptr;
    auto* dev = reinterpret_cast<DkWgpuDevice*>(device);
    dev->queue->AddRef();
    return reinterpret_cast<WGPUQueue>(dev->queue);
}
WGPUAdapter wgpuDeviceGetAdapter(WGPUDevice device) {
    if (!device) return nullptr;
    auto* dev = reinterpret_cast<DkWgpuDevice*>(device);
    dev->adapter->AddRef();
    return reinterpret_cast<WGPUAdapter>(dev->adapter);
}
WGPUStatus wgpuDeviceGetAdapterInfo(WGPUDevice, WGPUAdapterInfo* info) {
    FillAdapterInfo(info);
    return WGPUStatus_Success;
}
WGPUStatus wgpuDeviceGetLimits(WGPUDevice, WGPULimits* limits) {
    FillLimits(limits);
    return WGPUStatus_Success;
}
WGPUBool wgpuDeviceHasFeature(WGPUDevice, WGPUFeatureName feature) {
    return wgpuAdapterHasFeature(nullptr, feature);
}
void wgpuDeviceGetFeatures(WGPUDevice, WGPUSupportedFeatures* features) {
    wgpuAdapterGetFeatures(nullptr, features);
}
WGPUFuture wgpuDeviceGetLostFuture(WGPUDevice device) {
    if (!device) return {0};
    return {reinterpret_cast<DkWgpuDevice*>(device)->lostFutureId};
}
void wgpuDeviceSetLoggingCallback(WGPUDevice device, WGPULoggingCallbackInfo callbackInfo) {
    if (!device) return;
    auto* dev = reinterpret_cast<DkWgpuDevice*>(device);
    dev->loggingCallback = callbackInfo.callback;
    dev->loggingUserdata1 = callbackInfo.userdata1;
    dev->loggingUserdata2 = callbackInfo.userdata2;
}
void wgpuDevicePushErrorScope(WGPUDevice, WGPUErrorFilter) {}
WGPUFuture wgpuDevicePopErrorScope(WGPUDevice device, WGPUPopErrorScopeCallbackInfo callbackInfo) {
    if (!device) return {0};
    auto* dev = reinterpret_cast<DkWgpuDevice*>(device);
    auto invoke = [callbackInfo]() {
        if (callbackInfo.callback) {
            callbackInfo.callback(WGPUPopErrorScopeStatus_Success, WGPUErrorType_NoError, ToStringView(nullptr),
                                  callbackInfo.userdata1, callbackInfo.userdata2);
        }
    };
    if (callbackInfo.mode == WGPUCallbackMode_AllowSpontaneous) {
        invoke();
        return {dev->instance->RegisterImmediateFuture(nullptr)};
    }
    return {dev->instance->RegisterImmediateFuture(std::move(invoke))};
}
void wgpuDeviceInjectError(WGPUDevice device, WGPUErrorType type, WGPUStringView message) {
    if (device) {
        const std::string s = FromStringView(message);
        reinterpret_cast<DkWgpuDevice*>(device)->ReportError(type, s.c_str());
    }
}

// ---- Queue ----
void wgpuQueueAddRef(WGPUQueue queue) {
    if (queue) reinterpret_cast<DkWgpuQueue*>(queue)->AddRef();
}
void wgpuQueueRelease(WGPUQueue queue) {
    if (queue) reinterpret_cast<DkWgpuQueue*>(queue)->Release();
}
void wgpuQueueSetLabel(WGPUQueue, WGPUStringView) {}

void wgpuQueueSubmit(WGPUQueue queue, size_t commandCount, WGPUCommandBuffer const* commands) {
    if (!queue) return;
    const bool frameLogging = mscharged::g_switchFrameLogging.load(std::memory_order_relaxed);
    const auto t0 = frameLogging ? std::chrono::steady_clock::now() : std::chrono::steady_clock::time_point{};
    auto* q = reinterpret_cast<DkWgpuQueue*>(queue);
    SubmitCommandBuffers(q->device, commandCount, commands);
    if (frameLogging) {
        g_dkPerf.subUs += static_cast<uint64_t>(
            std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - t0).count());
    }
}
WGPUFuture wgpuQueueOnSubmittedWorkDone(WGPUQueue queue, WGPUQueueWorkDoneCallbackInfo callbackInfo) {
    if (!queue) return {0};
    auto* q = reinterpret_cast<DkWgpuQueue*>(queue);
    auto* dev = q->device;
    if (dev->activeFrameOpen) {
        SubmitCommandBuffers(dev, 0, nullptr);
    }
    DkFence fence{};
    bool hasFence = false;
    {
        std::lock_guard<std::mutex> lock(dev->submitMutex);
        fence = dev->lastFence;
        hasFence = dev->hasLastFence;
    }
    auto invoke = [callbackInfo]() {
        if (callbackInfo.callback) {
            callbackInfo.callback(WGPUQueueWorkDoneStatus_Success, ToStringView(nullptr), callbackInfo.userdata1,
                                  callbackInfo.userdata2);
        }
    };
    if (callbackInfo.mode == WGPUCallbackMode_AllowSpontaneous && (!hasFence || dkFenceWait(&fence, 0) == DkResult_Success)) {
        invoke();
        return {dev->instance->RegisterImmediateFuture(nullptr)};
    }
    return {dev->instance->RegisterFenceFuture(&fence, hasFence, std::move(invoke))};
}
void wgpuQueueWriteBuffer(WGPUQueue queue, WGPUBuffer buffer, uint64_t bufferOffset, void const* data, size_t size) {
    if (!queue || !buffer) return;
    const bool frameLogging = mscharged::g_switchFrameLogging.load(std::memory_order_relaxed);
    const auto t0 = frameLogging ? std::chrono::steady_clock::now() : std::chrono::steady_clock::time_point{};
    QueueWriteBuffer(reinterpret_cast<DkWgpuQueue*>(queue)->device, reinterpret_cast<DkBuffer*>(buffer), bufferOffset,
                     data, size);
    if (frameLogging) {
        g_dkPerf.wbufUs += static_cast<uint64_t>(
            std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - t0).count());
    }
}
void wgpuQueueWriteTexture(WGPUQueue queue, WGPUTexelCopyTextureInfo const* destination, void const* data,
                           size_t dataSize, WGPUTexelCopyBufferLayout const* dataLayout,
                           WGPUExtent3D const* writeSize) {
    if (!queue) return;
    const bool frameLogging = mscharged::g_switchFrameLogging.load(std::memory_order_relaxed);
    const auto t0 = frameLogging ? std::chrono::steady_clock::now() : std::chrono::steady_clock::time_point{};
    QueueWriteTexture(reinterpret_cast<DkWgpuQueue*>(queue)->device, destination, data, dataSize, dataLayout, writeSize);
    if (frameLogging) {
        g_dkPerf.wtexUs += static_cast<uint64_t>(
            std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - t0).count());
    }
}

// ---- Surface ----
void wgpuSurfaceAddRef(WGPUSurface surface) {
    if (surface) reinterpret_cast<DkSurface*>(surface)->AddRef();
}
void wgpuSurfaceRelease(WGPUSurface surface) {
    if (surface) reinterpret_cast<DkSurface*>(surface)->Release();
}
void wgpuSurfaceSetLabel(WGPUSurface, WGPUStringView) {}

WGPUStatus wgpuSurfaceGetCapabilities(WGPUSurface, WGPUAdapter, WGPUSurfaceCapabilities* capabilities) {
    if (!capabilities) return WGPUStatus_Error;
    capabilities->usages = WGPUTextureUsage_RenderAttachment | WGPUTextureUsage_CopySrc | WGPUTextureUsage_CopyDst |
                           WGPUTextureUsage_TextureBinding;
    capabilities->formatCount = sizeof(kSurfaceFormats) / sizeof(kSurfaceFormats[0]);
    capabilities->formats = kSurfaceFormats;
    capabilities->presentModeCount = sizeof(kPresentModes) / sizeof(kPresentModes[0]);
    capabilities->presentModes = kPresentModes;
    capabilities->alphaModeCount = sizeof(kAlphaModes) / sizeof(kAlphaModes[0]);
    capabilities->alphaModes = kAlphaModes;
    return WGPUStatus_Success;
}
void wgpuSurfaceCapabilitiesFreeMembers(WGPUSurfaceCapabilities) {}

void wgpuSurfaceConfigure(WGPUSurface surface, WGPUSurfaceConfiguration const* config) {
    if (!surface || !config || !config->device) return;
    auto* surf = reinterpret_cast<DkSurface*>(surface);
    auto* dev = reinterpret_cast<DkWgpuDevice*>(config->device);
    if (surf->device != dev) {
        if (surf->device) surf->device->Release();
        surf->device = dev;
        dev->AddRef();
    }
    surf->ReleaseSwapchainWrappers();
    surf->width = config->width;
    surf->height = config->height;
    surf->format = (config->format == WGPUTextureFormat_Undefined) ? WGPUTextureFormat_RGBA8Unorm : config->format;
    surf->presentMode = config->presentMode;

    const DkImageFormat dkFmt = TranslateTextureFormat(surf->format).dkFormat;
    const uint32_t interval = (surf->presentMode == WGPUPresentMode_Immediate || surf->presentMode == WGPUPresentMode_Mailbox) ? 0u : 1u;
    if (!dev->core.ConfigureSwapchain(surf->width, surf->height, dkFmt, interval)) return;

    for (uint32_t i = 0; i < Core::kSwapchainImages; ++i) {
        auto* tex = new DkTexture();
        tex->device = dev;
        dev->AddRef();
        tex->width = surf->width;
        tex->height = surf->height;
        tex->depthOrLayers = 1;
        tex->mipLevelCount = 1;
        tex->sampleCount = 1;
        tex->dimension = WGPUTextureDimension_2D;
        tex->format = surf->format;
        tex->usage = config->usage;
        tex->formatInfo = TranslateTextureFormat(surf->format);
        tex->image = *dev->core.SwapchainImage(int(i));
        tex->ownsAlloc = false;
        surf->swapchainTextures[i] = tex;
    }
}

void wgpuSurfaceUnconfigure(WGPUSurface surface) {
    if (surface) reinterpret_cast<DkSurface*>(surface)->ReleaseSwapchainWrappers();
}

void wgpuSurfaceGetCurrentTexture(WGPUSurface surface, WGPUSurfaceTexture* surfaceTexture) {
    if (!surfaceTexture) return;
    surfaceTexture->texture = nullptr;
    surfaceTexture->status = WGPUSurfaceGetCurrentTextureStatus_Error;
    if (!surface) return;
    auto* surf = reinterpret_cast<DkSurface*>(surface);
    if (!surf->device) return;

    const bool frameLogging = mscharged::g_switchFrameLogging.load(std::memory_order_relaxed);
    const auto t0 = frameLogging ? std::chrono::steady_clock::now() : std::chrono::steady_clock::time_point{};
    const int slot = surf->device->core.AcquireSwapchainImage();
    if (frameLogging) {
        g_dkPerf.acqUs += static_cast<uint64_t>(
            std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - t0).count());
    }
    if (slot < 0 || slot >= int(Core::kSwapchainImages) || !surf->swapchainTextures[slot]) return;
    surf->acquiredSlot = slot;
    surf->swapchainTextures[slot]->AddRef();
    surfaceTexture->texture = reinterpret_cast<WGPUTexture>(surf->swapchainTextures[slot]);
    surfaceTexture->status = WGPUSurfaceGetCurrentTextureStatus_SuccessOptimal;
}

WGPUStatus wgpuSurfacePresent(WGPUSurface surface) {
    if (!surface) return WGPUStatus_Error;
    auto* surf = reinterpret_cast<DkSurface*>(surface);
    if (!surf->device || surf->acquiredSlot < 0) return WGPUStatus_Error;
    const bool frameLogging = mscharged::g_switchFrameLogging.load(std::memory_order_relaxed);
    if (surf->device->activeFrameOpen) {
        const auto t0s = frameLogging ? std::chrono::steady_clock::now() : std::chrono::steady_clock::time_point{};
        SubmitCommandBuffers(surf->device, 0, nullptr);
        if (frameLogging) {
            g_dkPerf.subUs += static_cast<uint64_t>(
                std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - t0s).count());
        }
    }
    const auto t0 = frameLogging ? std::chrono::steady_clock::now() : std::chrono::steady_clock::time_point{};
    surf->device->core.PresentSwapchainImage(surf->acquiredSlot);
    surf->acquiredSlot = -1;
    if (frameLogging) {
        const auto t1 = std::chrono::steady_clock::now();
        g_dkPerf.presUs += static_cast<uint64_t>(
            std::chrono::duration_cast<std::chrono::microseconds>(t1 - t0).count());
        if (++g_dkPerf.frames >= 120) {
            const double totalMs = std::chrono::duration<double, std::milli>(t1 - g_dkPerf.winStart).count();
            const double fps = totalMs > 0.0 ? (double(g_dkPerf.frames) * 1000.0) / totalMs : 0.0;
            const double f = double(g_dkPerf.frames);
            const double acq = double(g_dkPerf.acqUs) / 1000.0 / f;
            const double sub = double(g_dkPerf.subUs) / 1000.0 / f;
            const double wbuf = double(g_dkPerf.wbufUs) / 1000.0 / f;
            const double wtex = double(g_dkPerf.wtexUs) / 1000.0 / f;
            const double pres = double(g_dkPerf.presUs) / 1000.0 / f;
            const double wait = double(g_dkPerf.waitUs) / 1000.0 / f;
            const double frameAvg = totalMs / f;
            const double other = frameAvg - (acq + sub + wbuf + wtex + pres + wait);
            std::fprintf(stderr,
                         "[deko3d-perf] fps=%.2f frame=%.2fms acq=%.2f sub=%.2f wbuf=%.2f wtex=%.2f pres=%.2f wait=%.2f cpu_other=%.2f\n",
                         fps, frameAvg, acq, sub, wbuf, wtex, pres, wait, other);
            g_dkPerf = DkPerfAccum{};
            g_dkPerf.winStart = t1;
        }
    }
    return WGPUStatus_Success;
}

// ---- Buffer ----
WGPUBuffer wgpuDeviceCreateBuffer(WGPUDevice device, WGPUBufferDescriptor const* descriptor) {
    if (!device || !descriptor) return nullptr;
    auto* dev = reinterpret_cast<DkWgpuDevice*>(device);
    auto* buf = new DkBuffer();
    buf->device = dev;
    dev->AddRef();
    buf->size = descriptor->size;
    buf->usage = descriptor->usage;

    const uint32_t allocSz = AlignUp(static_cast<uint32_t>(std::max<uint64_t>(descriptor->size, 256u)),
                                     DK_MEMBLOCK_ALIGNMENT);
    const bool cpuRead = (descriptor->usage & WGPUBufferUsage_MapRead) != 0;
    const bool cpuWrite = (descriptor->usage & WGPUBufferUsage_MapWrite) != 0;
    const bool cpuCached = cpuRead || cpuWrite;
    const uint32_t flags =
        cpuCached ? (DkMemBlockFlags_CpuCached | DkMemBlockFlags_GpuCached)
                  : (DkMemBlockFlags_CpuUncached | DkMemBlockFlags_GpuCached);
    buf->isCpuCached = cpuCached;
    buf->memBlock = dev->core.CreateMemBlock(allocSz, flags, "wgpu_buf");
    if (!buf->memBlock) {
        buf->Release();
        return nullptr;
    }
    buf->cpuAddr = static_cast<uint8_t*>(dkMemBlockGetCpuAddr(buf->memBlock));
    buf->gpuAddr = dkMemBlockGetGpuAddr(buf->memBlock);
    if (descriptor->mappedAtCreation) {
        buf->mapState = WGPUBufferMapState_Mapped;
        buf->mappedOffset = 0;
        buf->mappedSize = static_cast<size_t>(buf->size);
    }
    return reinterpret_cast<WGPUBuffer>(buf);
}

void wgpuBufferAddRef(WGPUBuffer buffer) {
    if (buffer) reinterpret_cast<DkBuffer*>(buffer)->AddRef();
}
void wgpuBufferRelease(WGPUBuffer buffer) {
    if (buffer) reinterpret_cast<DkBuffer*>(buffer)->Release();
}
void wgpuBufferDestroy(WGPUBuffer buffer) {
    if (buffer) reinterpret_cast<DkBuffer*>(buffer)->Destroy();
}
void wgpuBufferSetLabel(WGPUBuffer, WGPUStringView) {}
uint64_t wgpuBufferGetSize(WGPUBuffer buffer) {
    return buffer ? reinterpret_cast<DkBuffer*>(buffer)->size : 0;
}
WGPUBufferUsage wgpuBufferGetUsage(WGPUBuffer buffer) {
    return buffer ? reinterpret_cast<DkBuffer*>(buffer)->usage : WGPUBufferUsage_None;
}
WGPUBufferMapState wgpuBufferGetMapState(WGPUBuffer buffer) {
    return buffer ? reinterpret_cast<DkBuffer*>(buffer)->mapState : WGPUBufferMapState_Unmapped;
}
void* wgpuBufferGetMappedRange(WGPUBuffer buffer, size_t offset, size_t size) {
    if (!buffer) return nullptr;
    auto* buf = reinterpret_cast<DkBuffer*>(buffer);
    if (buf->destroyed || !buf->cpuAddr || offset + size > buf->size) return nullptr;
    return buf->cpuAddr + offset;
}
void const* wgpuBufferGetConstMappedRange(WGPUBuffer buffer, size_t offset, size_t size) {
    return wgpuBufferGetMappedRange(buffer, offset, size);
}
WGPUStatus wgpuBufferWriteMappedRange(WGPUBuffer buffer, size_t offset, void const* data, size_t size) {
    void* dst = wgpuBufferGetMappedRange(buffer, offset, size);
    if (!dst || !data) return WGPUStatus_Error;
    std::memcpy(dst, data, size);
    return WGPUStatus_Success;
}
WGPUStatus wgpuBufferReadMappedRange(WGPUBuffer buffer, size_t offset, void* data, size_t size) {
    const void* src = wgpuBufferGetConstMappedRange(buffer, offset, size);
    if (!src || !data) return WGPUStatus_Error;
    std::memcpy(data, src, size);
    return WGPUStatus_Success;
}
void wgpuBufferUnmap(WGPUBuffer buffer) {
    if (!buffer) return;
    auto* buf = reinterpret_cast<DkBuffer*>(buffer);
    if (buf->isCpuCached && buf->memBlock && buf->mappedSize > 0 &&
        ((buf->usage & WGPUBufferUsage_MapWrite) == 0 || buf->mappedSize <= 2u * 1024u * 1024u)) {
        dkMemBlockFlushCpuCache(buf->memBlock, static_cast<uint32_t>(buf->mappedOffset),
                                static_cast<uint32_t>(buf->mappedSize));
    }
    buf->mapState = WGPUBufferMapState_Unmapped;
    buf->mappedOffset = 0;
    buf->mappedSize = 0;
}

WGPUFuture wgpuBufferMapAsync(WGPUBuffer buffer, WGPUMapMode mode, size_t offset, size_t size,
                              WGPUBufferMapCallbackInfo callbackInfo) {
    if (!buffer) return {0};
    const bool frameLogging = mscharged::g_switchFrameLogging.load(std::memory_order_relaxed);
    const auto t0 = frameLogging ? std::chrono::steady_clock::now() : std::chrono::steady_clock::time_point{};
    auto* buf = reinterpret_cast<DkBuffer*>(buffer);
    auto* dev = buf->device;
    if (dev->activeFrameOpen) {
        SubmitCommandBuffers(dev, 0, nullptr);
    }
    DkFence fence{};
    bool hasFence = false;
    {
        std::lock_guard<std::mutex> lock(dev->submitMutex);
        fence = dev->lastFence;
        hasFence = dev->hasLastFence;
    }

    auto completeMap = [buf, mode, offset, size, callbackInfo]() {
        if (buf->isCpuCached && buf->memBlock && (mode & WGPUMapMode_Read) != 0) {
            // Ensure CPU cache lines for mapped readback range are refreshed after GPU write
            const size_t cleanSz = (size == WGPU_WHOLE_SIZE) ? (buf->size - offset) : size;
            armDCacheFlush(buf->cpuAddr + offset, cleanSz);
        }
        buf->mapState = WGPUBufferMapState_Mapped;
        buf->mappedOffset = offset;
        buf->mappedSize = (size == WGPU_WHOLE_SIZE) ? static_cast<size_t>(buf->size - offset) : size;
        if (callbackInfo.callback) {
            callbackInfo.callback(WGPUMapAsyncStatus_Success, ToStringView(nullptr), callbackInfo.userdata1,
                                  callbackInfo.userdata2);
        }
    };
    (void)mode;

    WGPUFuture fut{};
    if (callbackInfo.mode == WGPUCallbackMode_AllowSpontaneous) {
        if (!hasFence || dkFenceWait(&fence, 0) == DkResult_Success) {
            completeMap();
            fut = {dev->instance->RegisterImmediateFuture(nullptr)};
        } else {
            fut = {dev->instance->RegisterFenceFuture(&fence, hasFence, std::move(completeMap))};
        }
    } else {
        fut = {dev->instance->RegisterFenceFuture(&fence, hasFence, std::move(completeMap))};
    }
    if (mscharged::g_switchFrameLogging.load(std::memory_order_relaxed)) {
        g_dkPerf.waitUs += static_cast<uint64_t>(
            std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - t0).count());
    }
    return fut;
}

// ---- Texture & TextureView ----
WGPUTexture wgpuDeviceCreateTexture(WGPUDevice device, WGPUTextureDescriptor const* descriptor) {
    if (!device || !descriptor) return nullptr;
    auto* dev = reinterpret_cast<DkWgpuDevice*>(device);
    auto* tex = new DkTexture();
    tex->device = dev;
    dev->AddRef();
    tex->width = std::max(1u, descriptor->size.width);
    tex->height = std::max(1u, descriptor->size.height);
    tex->depthOrLayers = std::max(1u, descriptor->size.depthOrArrayLayers);
    tex->mipLevelCount = std::max(1u, descriptor->mipLevelCount);
    tex->sampleCount = std::max(1u, descriptor->sampleCount);
    tex->dimension = descriptor->dimension;
    tex->format = descriptor->format;
    tex->usage = descriptor->usage;
    tex->formatInfo = TranslateTextureFormat(descriptor->format);

    DkImageLayoutMaker lm;
    dkImageLayoutMakerDefaults(&lm, dev->core.Device());
    if (descriptor->dimension == WGPUTextureDimension_1D) {
        lm.type = DkImageType_1D;
        lm.dimensions[0] = tex->width;
        lm.dimensions[1] = 1;
        lm.dimensions[2] = 1;
    } else if (descriptor->dimension == WGPUTextureDimension_3D) {
        lm.type = DkImageType_3D;
        lm.dimensions[0] = tex->width;
        lm.dimensions[1] = tex->height;
        lm.dimensions[2] = tex->depthOrLayers;
    } else {
        const bool isArray = tex->depthOrLayers > 1;
        if (tex->sampleCount > 1) {
            lm.type = isArray ? DkImageType_2DMSArray : DkImageType_2DMS;
        } else {
            lm.type = isArray ? DkImageType_2DArray : DkImageType_2D;
        }
        lm.dimensions[0] = tex->width;
        lm.dimensions[1] = tex->height;
        lm.dimensions[2] = isArray ? tex->depthOrLayers : 1u;
    }
    lm.format = tex->formatInfo.dkFormat;
    lm.mipLevels = tex->mipLevelCount;
    lm.msMode = (tex->sampleCount >= 8) ? DkMsMode_8x
              : (tex->sampleCount >= 4) ? DkMsMode_4x
              : (tex->sampleCount >= 2) ? DkMsMode_2x
                                        : DkMsMode_1x;

    uint32_t flags = DkImageFlags_BlockLinear | DkImageFlags_Usage2DEngine;
    if (descriptor->usage & WGPUTextureUsage_RenderAttachment) {
        flags |= DkImageFlags_UsageRender | DkImageFlags_HwCompression;
    }
    if (descriptor->usage & WGPUTextureUsage_StorageBinding) {
        flags |= DkImageFlags_UsageLoadStore;
    }
    // deko3d 0.5.0 workaround: shrink tile size when pickTileSize > calcLevelOffset (e.g. BC 24-32px tall)
    if (!(flags & (DkImageFlags_PitchLinear | DkImageFlags_CustomTileSize | DkImageFlags_UsageVideo)) &&
        lm.type != DkImageType_1D && lm.type != DkImageType_1DArray && lm.type != DkImageType_3D &&
        lm.type != DkImageType_Buffer) {
        uint32_t rows = (tex->height + tex->formatInfo.blockHeight - 1u) / tex->formatInfo.blockHeight;
        if ((lm.type == DkImageType_2DMS || lm.type == DkImageType_2DMSArray) &&
            (lm.msMode == DkMsMode_4x || lm.msMode == DkMsMode_8x)) {
            rows *= 2u;
        }
        const uint32_t gobs = (rows + rows / 2u + 7u) / 8u;
        const uint32_t tile = gobs >= 16u ? 4u : gobs >= 8u ? 3u : gobs >= 4u ? 2u : gobs >= 2u ? 1u : 0u;
        uint32_t shrunk = tile;
        while (shrunk > 0u && (8u << (shrunk - 1u)) >= rows) {
            --shrunk;
        }
        if (shrunk != tile) {
            flags |= DkImageFlags_CustomTileSize;
            lm.tileSize = static_cast<DkTileSize>(shrunk);
        }
    }
    lm.flags = flags;

    DkImageLayout layout;
    dkImageLayoutInitialize(&layout, &lm);
    const uint32_t sz = static_cast<uint32_t>(dkImageLayoutGetSize(&layout));
    const uint32_t align = dkImageLayoutGetAlignment(&layout);
    tex->alloc = dev->core.AllocImage(sz, align);
    if (!tex->alloc.block) {
        tex->Release();
        return nullptr;
    }
    dkImageInitialize(&tex->image, &layout, tex->alloc.block, tex->alloc.offset);
    return reinterpret_cast<WGPUTexture>(tex);
}

void wgpuTextureAddRef(WGPUTexture texture) {
    if (texture) reinterpret_cast<DkTexture*>(texture)->AddRef();
}
void wgpuTextureRelease(WGPUTexture texture) {
    if (texture) reinterpret_cast<DkTexture*>(texture)->Release();
}
void wgpuTextureDestroy(WGPUTexture texture) {
    if (texture) reinterpret_cast<DkTexture*>(texture)->Destroy();
}
void wgpuTextureSetLabel(WGPUTexture, WGPUStringView) {}
uint32_t wgpuTextureGetWidth(WGPUTexture t) { return t ? reinterpret_cast<DkTexture*>(t)->width : 0; }
uint32_t wgpuTextureGetHeight(WGPUTexture t) { return t ? reinterpret_cast<DkTexture*>(t)->height : 0; }
uint32_t wgpuTextureGetDepthOrArrayLayers(WGPUTexture t) { return t ? reinterpret_cast<DkTexture*>(t)->depthOrLayers : 0; }
uint32_t wgpuTextureGetMipLevelCount(WGPUTexture t) { return t ? reinterpret_cast<DkTexture*>(t)->mipLevelCount : 0; }
uint32_t wgpuTextureGetSampleCount(WGPUTexture t) { return t ? reinterpret_cast<DkTexture*>(t)->sampleCount : 1; }
WGPUTextureDimension wgpuTextureGetDimension(WGPUTexture t) {
    return t ? reinterpret_cast<DkTexture*>(t)->dimension : WGPUTextureDimension_2D;
}
WGPUTextureFormat wgpuTextureGetFormat(WGPUTexture t) {
    return t ? reinterpret_cast<DkTexture*>(t)->format : WGPUTextureFormat_Undefined;
}
WGPUTextureUsage wgpuTextureGetUsage(WGPUTexture t) {
    return t ? reinterpret_cast<DkTexture*>(t)->usage : WGPUTextureUsage_None;
}

WGPUTextureView wgpuTextureCreateView(WGPUTexture texture, WGPUTextureViewDescriptor const* descriptor) {
    if (!texture) return nullptr;
    auto* tex = reinterpret_cast<DkTexture*>(texture);
    auto* view = new DkTextureView();
    view->texture = tex;
    tex->AddRef();

    view->format = (descriptor && descriptor->format != WGPUTextureFormat_Undefined) ? descriptor->format : tex->format;
    if (descriptor && descriptor->dimension != WGPUTextureViewDimension_Undefined) {
        view->dimension = descriptor->dimension;
    } else if (tex->dimension == WGPUTextureDimension_1D) {
        view->dimension = WGPUTextureViewDimension_1D;
    } else if (tex->dimension == WGPUTextureDimension_3D) {
        view->dimension = WGPUTextureViewDimension_3D;
    } else {
        view->dimension = (tex->depthOrLayers > 1) ? WGPUTextureViewDimension_2DArray : WGPUTextureViewDimension_2D;
    }
    view->baseMipLevel = descriptor ? descriptor->baseMipLevel : 0;
    view->mipLevelCount = (descriptor && descriptor->mipLevelCount != WGPU_MIP_LEVEL_COUNT_UNDEFINED)
                              ? descriptor->mipLevelCount
                              : (tex->mipLevelCount - view->baseMipLevel);
    view->baseArrayLayer = descriptor ? descriptor->baseArrayLayer : 0;
    view->arrayLayerCount = (descriptor && descriptor->arrayLayerCount != WGPU_ARRAY_LAYER_COUNT_UNDEFINED)
                                ? descriptor->arrayLayerCount
                                : (tex->depthOrLayers - view->baseArrayLayer);
    view->aspect = descriptor ? descriptor->aspect : WGPUTextureAspect_All;

    dkImageViewDefaults(&view->dkView, &tex->image);
    view->dkView.type = ToDkImageViewType(view->dimension, tex->sampleCount);
    view->dkView.format = TranslateTextureFormat(view->format).dkFormat;
    view->dkView.mipLevelOffset = static_cast<uint8_t>(view->baseMipLevel);
    view->dkView.mipLevelCount = static_cast<uint8_t>(view->mipLevelCount);
    view->dkView.layerOffset = static_cast<uint16_t>(view->baseArrayLayer);
    view->dkView.layerCount = static_cast<uint16_t>(view->arrayLayerCount);
    if (view->aspect == WGPUTextureAspect_StencilOnly) {
        view->dkView.dsSource = DkDsSource_Stencil;
    } else {
        view->dkView.dsSource = DkDsSource_Depth;
    }

    if (descriptor) {
        if (const auto* sw = reinterpret_cast<const WGPUTextureComponentSwizzleDescriptor*>(
                FindChain(descriptor->nextInChain, WGPUSType_TextureComponentSwizzleDescriptor))) {
            view->dkView.swizzle[0] = ToDkSwizzle(sw->swizzle.r, DkImageSwizzle_Red);
            view->dkView.swizzle[1] = ToDkSwizzle(sw->swizzle.g, DkImageSwizzle_Green);
            view->dkView.swizzle[2] = ToDkSwizzle(sw->swizzle.b, DkImageSwizzle_Blue);
            view->dkView.swizzle[3] = ToDkSwizzle(sw->swizzle.a, DkImageSwizzle_Alpha);
        }
    }

    if (tex->usage & WGPUTextureUsage_TextureBinding || tex->usage & WGPUTextureUsage_StorageBinding ||
        tex->ownsAlloc) {
        view->imageDescId = tex->device->core.AllocImageDescriptor(
            view->dkView, (tex->usage & WGPUTextureUsage_StorageBinding) != 0);
    }
    return reinterpret_cast<WGPUTextureView>(view);
}

void wgpuTextureViewAddRef(WGPUTextureView v) {
    if (v) reinterpret_cast<DkTextureView*>(v)->AddRef();
}
void wgpuTextureViewRelease(WGPUTextureView v) {
    if (v) reinterpret_cast<DkTextureView*>(v)->Release();
}
void wgpuTextureViewSetLabel(WGPUTextureView, WGPUStringView) {}

// ---- Sampler ----
WGPUSampler wgpuDeviceCreateSampler(WGPUDevice device, WGPUSamplerDescriptor const* descriptor) {
    if (!device) return nullptr;
    auto* dev = reinterpret_cast<DkWgpuDevice*>(device);
    auto* samp = new DkWgpuSampler();
    samp->device = dev;
    dev->AddRef();
    dkSamplerDefaults(&samp->dkSampler);
    if (descriptor) {
        samp->dkSampler.minFilter = ToDkFilter(descriptor->minFilter);
        samp->dkSampler.magFilter = ToDkFilter(descriptor->magFilter);
        samp->dkSampler.mipFilter = ToDkMipFilter(descriptor->mipmapFilter);
        samp->dkSampler.wrapMode[0] = ToDkWrapMode(descriptor->addressModeU);
        samp->dkSampler.wrapMode[1] = ToDkWrapMode(descriptor->addressModeV);
        samp->dkSampler.wrapMode[2] = ToDkWrapMode(descriptor->addressModeW);
        samp->dkSampler.lodClampMin = descriptor->lodMinClamp;
        samp->dkSampler.lodClampMax = descriptor->lodMaxClamp;
        if (descriptor->compare != WGPUCompareFunction_Undefined) {
            samp->dkSampler.compareEnable = true;
            samp->dkSampler.compareOp = ToDkSamplerCompare(descriptor->compare);
        }
        samp->dkSampler.maxAnisotropy = float(std::clamp<uint16_t>(descriptor->maxAnisotropy, 1, 16));
    }
    samp->samplerDescId = dev->core.AllocSamplerDescriptor(samp->dkSampler);
    return reinterpret_cast<WGPUSampler>(samp);
}
void wgpuSamplerAddRef(WGPUSampler s) {
    if (s) reinterpret_cast<DkWgpuSampler*>(s)->AddRef();
}
void wgpuSamplerRelease(WGPUSampler s) {
    if (s) reinterpret_cast<DkWgpuSampler*>(s)->Release();
}
void wgpuSamplerSetLabel(WGPUSampler, WGPUStringView) {}

// ---- ShaderModule ----
WGPUShaderModule wgpuDeviceCreateShaderModule(WGPUDevice device, WGPUShaderModuleDescriptor const* descriptor) {
    if (!device || !descriptor) return nullptr;
    auto* dev = reinterpret_cast<DkWgpuDevice*>(device);
    auto* mod = new DkShaderModule();
    mod->device = dev;
    dev->AddRef();
    if (const auto* wgsl = reinterpret_cast<const WGPUShaderSourceWGSL*>(
            FindChain(descriptor->nextInChain, WGPUSType_ShaderSourceWGSL))) {
        mod->wgsl = FromStringView(wgsl->code);
        mod->wgslHash = ShaderCompiler::HashWgsl(mod->wgsl);
    }
    return reinterpret_cast<WGPUShaderModule>(mod);
}
void wgpuShaderModuleAddRef(WGPUShaderModule m) {
    if (m) reinterpret_cast<DkShaderModule*>(m)->AddRef();
}
void wgpuShaderModuleRelease(WGPUShaderModule m) {
    if (m) reinterpret_cast<DkShaderModule*>(m)->Release();
}
void wgpuShaderModuleSetLabel(WGPUShaderModule, WGPUStringView) {}
WGPUFuture wgpuShaderModuleGetCompilationInfo(WGPUShaderModule m, WGPUCompilationInfoCallbackInfo callbackInfo) {
    if (!m) return {0};
    auto* mod = reinterpret_cast<DkShaderModule*>(m);
    auto invoke = [callbackInfo]() {
        if (callbackInfo.callback) {
            WGPUCompilationInfo info{};
            callbackInfo.callback(WGPUCompilationInfoRequestStatus_Success, &info, callbackInfo.userdata1,
                                  callbackInfo.userdata2);
        }
    };
    if (callbackInfo.mode == WGPUCallbackMode_AllowSpontaneous) {
        invoke();
        return {mod->device->instance->RegisterImmediateFuture(nullptr)};
    }
    return {mod->device->instance->RegisterImmediateFuture(std::move(invoke))};
}

// ---- BindGroupLayout / BindGroup / PipelineLayout ----
WGPUBindGroupLayout wgpuDeviceCreateBindGroupLayout(WGPUDevice device, WGPUBindGroupLayoutDescriptor const* desc) {
    if (!device || !desc) return nullptr;
    auto* dev = reinterpret_cast<DkWgpuDevice*>(device);
    auto* bgl = new DkBindGroupLayout();
    bgl->device = dev;
    dev->AddRef();
    for (size_t i = 0; i < desc->entryCount; ++i) {
        const auto& e = desc->entries[i];
        DkBindGroupLayout::Entry entry;
        entry.binding = e.binding;
        entry.isBuffer = (e.buffer.type != WGPUBufferBindingType_Undefined);
        entry.hasDynamicOffset = e.buffer.hasDynamicOffset != 0;
        entry.isSampler = (e.sampler.type != WGPUSamplerBindingType_Undefined);
        entry.isTexture = (e.texture.sampleType != WGPUTextureSampleType_Undefined) ||
                          (e.storageTexture.access != WGPUStorageTextureAccess_Undefined);
        bgl->entries.push_back(entry);
    }
    return reinterpret_cast<WGPUBindGroupLayout>(bgl);
}
void wgpuBindGroupLayoutAddRef(WGPUBindGroupLayout l) {
    if (l) reinterpret_cast<DkBindGroupLayout*>(l)->AddRef();
}
void wgpuBindGroupLayoutRelease(WGPUBindGroupLayout l) {
    if (l) reinterpret_cast<DkBindGroupLayout*>(l)->Release();
}
void wgpuBindGroupLayoutSetLabel(WGPUBindGroupLayout, WGPUStringView) {}

WGPUBindGroup wgpuDeviceCreateBindGroup(WGPUDevice device, WGPUBindGroupDescriptor const* desc) {
    if (!device || !desc) return nullptr;
    auto* dev = reinterpret_cast<DkWgpuDevice*>(device);
    auto* bg = new DkBindGroup();
    bg->device = dev;
    dev->AddRef();
    if (desc->layout) {
        bg->layout = reinterpret_cast<DkBindGroupLayout*>(desc->layout);
        bg->layout->AddRef();
        for (const auto& le : bg->layout->entries) {
            if (le.isBuffer && le.hasDynamicOffset) {
                bg->dynamicBindings.push_back(le.binding);
            }
        }
        std::sort(bg->dynamicBindings.begin(), bg->dynamicBindings.end());
    }
    for (size_t i = 0; i < desc->entryCount; ++i) {
        const auto& e = desc->entries[i];
        DkBindGroup::BoundResource res;
        res.binding = e.binding;
        if (e.buffer) {
            res.buffer = reinterpret_cast<DkBuffer*>(e.buffer);
            res.buffer->AddRef();
            res.offset = e.offset;
            res.size = e.size;
        }
        if (e.sampler) {
            res.sampler = reinterpret_cast<DkWgpuSampler*>(e.sampler);
            res.sampler->AddRef();
        }
        if (e.textureView) {
            res.textureView = reinterpret_cast<DkTextureView*>(e.textureView);
            res.textureView->AddRef();
        }
        bg->resources.push_back(res);
    }
    return reinterpret_cast<WGPUBindGroup>(bg);
}
void wgpuBindGroupAddRef(WGPUBindGroup g) {
    if (g) reinterpret_cast<DkBindGroup*>(g)->AddRef();
}
void wgpuBindGroupRelease(WGPUBindGroup g) {
    if (g) reinterpret_cast<DkBindGroup*>(g)->Release();
}
void wgpuBindGroupSetLabel(WGPUBindGroup, WGPUStringView) {}

WGPUPipelineLayout wgpuDeviceCreatePipelineLayout(WGPUDevice device, WGPUPipelineLayoutDescriptor const* desc) {
    if (!device || !desc) return nullptr;
    auto* dev = reinterpret_cast<DkWgpuDevice*>(device);
    auto* pl = new DkPipelineLayout();
    pl->device = dev;
    dev->AddRef();
    pl->immediateSize = desc->immediateSize;
    for (size_t i = 0; i < desc->bindGroupLayoutCount; ++i) {
        auto* bgl = reinterpret_cast<DkBindGroupLayout*>(desc->bindGroupLayouts[i]);
        if (bgl) bgl->AddRef();
        pl->layouts.push_back(bgl);
    }
    return reinterpret_cast<WGPUPipelineLayout>(pl);
}
void wgpuPipelineLayoutAddRef(WGPUPipelineLayout l) {
    if (l) reinterpret_cast<DkPipelineLayout*>(l)->AddRef();
}
void wgpuPipelineLayoutRelease(WGPUPipelineLayout l) {
    if (l) reinterpret_cast<DkPipelineLayout*>(l)->Release();
}
void wgpuPipelineLayoutSetLabel(WGPUPipelineLayout, WGPUStringView) {}

// ---- Pipelines ----
WGPURenderPipeline wgpuDeviceCreateRenderPipeline(WGPUDevice device, WGPURenderPipelineDescriptor const* desc) {
    if (!device || !desc) return nullptr;
    auto* dev = reinterpret_cast<DkWgpuDevice*>(device);
    auto* pipe = new DkRenderPipeline();
    pipe->device = dev;
    dev->AddRef();
    if (desc->layout) {
        pipe->layout = reinterpret_cast<DkPipelineLayout*>(desc->layout);
        pipe->layout->AddRef();
    }
    if (!BuildRenderPipeline(pipe, desc)) {
        pipe->Release();
        return nullptr;
    }
    return reinterpret_cast<WGPURenderPipeline>(pipe);
}

WGPUFuture wgpuDeviceCreateRenderPipelineAsync(WGPUDevice device, WGPURenderPipelineDescriptor const* desc,
                                               WGPUCreateRenderPipelineAsyncCallbackInfo callbackInfo) {
    if (!device || !desc) return {0};
    auto* dev = reinterpret_cast<DkWgpuDevice*>(device);

    // Snapshot minimal descriptor state needed on the worker thread
    struct AsyncSnapshot {
        DkWgpuDevice* dev = nullptr;
        DkPipelineLayout* layout = nullptr;
        DkShaderModule* vsMod = nullptr;
        std::string vsEntry;
        DkShaderModule* fsMod = nullptr;
        std::string fsEntry;
        WGPUPrimitiveState primitive{};
        WGPUMultisampleState multisample{};
        bool hasDepth = false;
        WGPUDepthStencilState depthStencil{};
        bool hasFragment = false;
        std::vector<WGPUColorTargetState> colorTargets;
        std::vector<WGPUBlendState> blendStates;
        std::vector<bool> hasBlend;
        std::vector<WGPUVertexBufferLayout> vtxBuffers;
        std::vector<std::vector<WGPUVertexAttribute>> vtxAttribs;
    };
    auto snap = std::make_shared<AsyncSnapshot>();
    snap->dev = dev;
    dev->AddRef();
    if (desc->layout) {
        snap->layout = reinterpret_cast<DkPipelineLayout*>(desc->layout);
        snap->layout->AddRef();
    }
    if (desc->vertex.module) {
        snap->vsMod = reinterpret_cast<DkShaderModule*>(desc->vertex.module);
        snap->vsMod->AddRef();
    }
    snap->vsEntry = desc->vertex.entryPoint.data ? FromStringView(desc->vertex.entryPoint) : "vs_main";
    snap->primitive = desc->primitive;
    snap->multisample = desc->multisample;
    if (desc->depthStencil) {
        snap->hasDepth = true;
        snap->depthStencil = *desc->depthStencil;
    }
    snap->vtxBuffers.assign(desc->vertex.buffers, desc->vertex.buffers + desc->vertex.bufferCount);
    snap->vtxAttribs.resize(desc->vertex.bufferCount);
    for (size_t i = 0; i < desc->vertex.bufferCount; ++i) {
        const auto& b = desc->vertex.buffers[i];
        snap->vtxAttribs[i].assign(b.attributes, b.attributes + b.attributeCount);
        snap->vtxBuffers[i].attributes = snap->vtxAttribs[i].data();
    }
    if (desc->fragment) {
        snap->hasFragment = true;
        if (desc->fragment->module) {
            snap->fsMod = reinterpret_cast<DkShaderModule*>(desc->fragment->module);
            snap->fsMod->AddRef();
        }
        snap->fsEntry = desc->fragment->entryPoint.data ? FromStringView(desc->fragment->entryPoint) : "fs_main";
        snap->colorTargets.assign(desc->fragment->targets, desc->fragment->targets + desc->fragment->targetCount);
        snap->blendStates.resize(desc->fragment->targetCount);
        snap->hasBlend.resize(desc->fragment->targetCount);
        for (size_t i = 0; i < desc->fragment->targetCount; ++i) {
            if (desc->fragment->targets[i].blend) {
                snap->hasBlend[i] = true;
                snap->blendStates[i] = *desc->fragment->targets[i].blend;
                snap->colorTargets[i].blend = &snap->blendStates[i];
            } else {
                snap->hasBlend[i] = false;
                snap->colorTargets[i].blend = nullptr;
            }
        }
    }

    const uint64_t fid = dev->instance->ReserveFuture();
    dev->compiler.PostAsyncTask([snap, fid, callbackInfo]() {
        WGPURenderPipelineDescriptor d{};
        d.layout = reinterpret_cast<WGPUPipelineLayout>(snap->layout);
        d.vertex.module = reinterpret_cast<WGPUShaderModule>(snap->vsMod);
        d.vertex.entryPoint = ToStringView(snap->vsEntry.c_str());
        d.vertex.bufferCount = snap->vtxBuffers.size();
        d.vertex.buffers = snap->vtxBuffers.data();
        d.primitive = snap->primitive;
        d.multisample = snap->multisample;
        d.depthStencil = snap->hasDepth ? &snap->depthStencil : nullptr;

        WGPUFragmentState frag{};
        if (snap->hasFragment) {
            frag.module = reinterpret_cast<WGPUShaderModule>(snap->fsMod);
            frag.entryPoint = ToStringView(snap->fsEntry.c_str());
            frag.targetCount = snap->colorTargets.size();
            frag.targets = snap->colorTargets.data();
            d.fragment = &frag;
        }

        auto* pipe = new DkRenderPipeline();
        pipe->device = snap->dev;
        snap->dev->AddRef();
        if (snap->layout) {
            pipe->layout = snap->layout;
            snap->layout->AddRef();
        }
        const bool ok = BuildRenderPipeline(pipe, &d);

        if (snap->vsMod) snap->vsMod->Release();
        if (snap->fsMod) snap->fsMod->Release();
        if (snap->layout) snap->layout->Release();

        if (!ok) {
            pipe->Release();
            pipe = nullptr;
        }
        const WGPUCreatePipelineAsyncStatus st =
            ok ? WGPUCreatePipelineAsyncStatus_Success : WGPUCreatePipelineAsyncStatus_InternalError;
        const char* msg = ok ? nullptr : "Failed to build Deko3D render pipeline";
        auto cb = [callbackInfo, st, pipe, msg]() {
            if (callbackInfo.callback) {
                callbackInfo.callback(st, reinterpret_cast<WGPURenderPipeline>(pipe), ToStringView(msg),
                                      callbackInfo.userdata1, callbackInfo.userdata2);
            } else if (pipe) {
                pipe->Release();
            }
        };
        if (callbackInfo.mode == WGPUCallbackMode_AllowSpontaneous) {
            cb();
            snap->dev->instance->CompleteReservedFuture(fid, nullptr);
        } else {
            snap->dev->instance->CompleteReservedFuture(fid, std::move(cb));
        }
        snap->dev->Release();
    });
    return {fid};
}

void wgpuRenderPipelineAddRef(WGPURenderPipeline p) {
    if (p) reinterpret_cast<DkRenderPipeline*>(p)->AddRef();
}
void wgpuRenderPipelineRelease(WGPURenderPipeline p) {
    if (p) reinterpret_cast<DkRenderPipeline*>(p)->Release();
}
void wgpuRenderPipelineSetLabel(WGPURenderPipeline, WGPUStringView) {}
WGPUBindGroupLayout wgpuRenderPipelineGetBindGroupLayout(WGPURenderPipeline p, uint32_t groupIndex) {
    if (!p) return nullptr;
    auto* pipe = reinterpret_cast<DkRenderPipeline*>(p);
    if (pipe->layout && groupIndex < pipe->layout->layouts.size() && pipe->layout->layouts[groupIndex]) {
        pipe->layout->layouts[groupIndex]->AddRef();
        return reinterpret_cast<WGPUBindGroupLayout>(pipe->layout->layouts[groupIndex]);
    }
    return nullptr;
}

WGPUComputePipeline wgpuDeviceCreateComputePipeline(WGPUDevice device, WGPUComputePipelineDescriptor const* desc) {
    if (!device || !desc) return nullptr;
    auto* dev = reinterpret_cast<DkWgpuDevice*>(device);
    auto* pipe = new DkComputePipeline();
    pipe->device = dev;
    dev->AddRef();
    if (desc->layout) {
        pipe->layout = reinterpret_cast<DkPipelineLayout*>(desc->layout);
        pipe->layout->AddRef();
    }
    if (!BuildComputePipeline(pipe, desc)) {
        pipe->Release();
        return nullptr;
    }
    return reinterpret_cast<WGPUComputePipeline>(pipe);
}
void wgpuComputePipelineAddRef(WGPUComputePipeline p) {
    if (p) reinterpret_cast<DkComputePipeline*>(p)->AddRef();
}
void wgpuComputePipelineRelease(WGPUComputePipeline p) {
    if (p) reinterpret_cast<DkComputePipeline*>(p)->Release();
}
void wgpuComputePipelineSetLabel(WGPUComputePipeline, WGPUStringView) {}

// ---- QuerySet ----
WGPUQuerySet wgpuDeviceCreateQuerySet(WGPUDevice device, WGPUQuerySetDescriptor const* desc) {
    if (!device || !desc) return nullptr;
    auto* dev = reinterpret_cast<DkWgpuDevice*>(device);
    auto* qs = new DkQuerySet();
    qs->device = dev;
    dev->AddRef();
    qs->type = desc->type;
    qs->count = std::max(1u, desc->count);
    const uint32_t sz = AlignUp(qs->count * 16u, DK_MEMBLOCK_ALIGNMENT);
    qs->memBlock = dev->core.CreateMemBlock(sz, DkMemBlockFlags_CpuUncached | DkMemBlockFlags_GpuCached, "queryset");
    if (!qs->memBlock) {
        qs->Release();
        return nullptr;
    }
    qs->cpuAddr = static_cast<uint64_t*>(dkMemBlockGetCpuAddr(qs->memBlock));
    qs->gpuAddr = dkMemBlockGetGpuAddr(qs->memBlock);
    std::memset(qs->cpuAddr, 0, sz);
    return reinterpret_cast<WGPUQuerySet>(qs);
}
void wgpuQuerySetAddRef(WGPUQuerySet q) {
    if (q) reinterpret_cast<DkQuerySet*>(q)->AddRef();
}
void wgpuQuerySetRelease(WGPUQuerySet q) {
    if (q) reinterpret_cast<DkQuerySet*>(q)->Release();
}
void wgpuQuerySetDestroy(WGPUQuerySet q) {
    if (q) reinterpret_cast<DkQuerySet*>(q)->Destroy();
}
void wgpuQuerySetSetLabel(WGPUQuerySet, WGPUStringView) {}
WGPUQueryType wgpuQuerySetGetType(WGPUQuerySet q) {
    return q ? reinterpret_cast<DkQuerySet*>(q)->type : WGPUQueryType_Timestamp;
}
uint32_t wgpuQuerySetGetCount(WGPUQuerySet q) {
    return q ? reinterpret_cast<DkQuerySet*>(q)->count : 0;
}

// ---- CommandEncoder & CommandBuffer ----
WGPUCommandEncoder wgpuDeviceCreateCommandEncoder(WGPUDevice device, WGPUCommandEncoderDescriptor const*) {
    if (!device) return nullptr;
    auto* dev = reinterpret_cast<DkWgpuDevice*>(device);
    auto* enc = new DkCommandEncoder();
    enc->device = dev;
    dev->AddRef();
    return reinterpret_cast<WGPUCommandEncoder>(enc);
}
void wgpuCommandEncoderAddRef(WGPUCommandEncoder e) {
    if (e) reinterpret_cast<DkCommandEncoder*>(e)->AddRef();
}
void wgpuCommandEncoderRelease(WGPUCommandEncoder e) {
    if (e) reinterpret_cast<DkCommandEncoder*>(e)->Release();
}
void wgpuCommandEncoderSetLabel(WGPUCommandEncoder, WGPUStringView) {}
void wgpuCommandEncoderPushDebugGroup(WGPUCommandEncoder, WGPUStringView) {}
void wgpuCommandEncoderPopDebugGroup(WGPUCommandEncoder) {}
void wgpuCommandEncoderInsertDebugMarker(WGPUCommandEncoder, WGPUStringView) {}

WGPUCommandBuffer wgpuCommandEncoderFinish(WGPUCommandEncoder encoder, WGPUCommandBufferDescriptor const*) {
    if (!encoder) return nullptr;
    auto* enc = reinterpret_cast<DkCommandEncoder*>(encoder);
    auto* cb = new DkCommandBuffer();
    cb->device = enc->device;
    cb->device->AddRef();
    cb->ops = std::move(enc->ops);
    enc->ops.clear();
    return reinterpret_cast<WGPUCommandBuffer>(cb);
}
void wgpuCommandBufferAddRef(WGPUCommandBuffer b) {
    if (b) reinterpret_cast<DkCommandBuffer*>(b)->AddRef();
}
void wgpuCommandBufferRelease(WGPUCommandBuffer b) {
    if (b) reinterpret_cast<DkCommandBuffer*>(b)->Release();
}
void wgpuCommandBufferSetLabel(WGPUCommandBuffer, WGPUStringView) {}

void wgpuCommandEncoderCopyBufferToBuffer(WGPUCommandEncoder encoder, WGPUBuffer source, uint64_t sourceOffset,
                                          WGPUBuffer destination, uint64_t destinationOffset, uint64_t size) {
    if (!encoder || !source || !destination) return;
    RecordedOp op;
    op.kind = RecordedCmdKind::CopyBufToBuf;
    op.srcBuf = reinterpret_cast<DkBuffer*>(source);
    op.srcBuf->AddRef();
    if (op.srcBuf->isCpuCached && op.srcBuf->memBlock && size > 0 &&
        (op.srcBuf->mapState == WGPUBufferMapState_Mapped ||
         ((op.srcBuf->usage & WGPUBufferUsage_MapWrite) != 0 && op.srcBuf->size > 2u * 1024u * 1024u))) {
        dkMemBlockFlushCpuCache(op.srcBuf->memBlock, static_cast<uint32_t>(sourceOffset),
                                static_cast<uint32_t>(size));
    }
    op.dstBuf = reinterpret_cast<DkBuffer*>(destination);
    op.dstBuf->AddRef();
    op.srcOff = sourceOffset;
    op.dstOff = destinationOffset;
    op.byteSize = size;
    reinterpret_cast<DkCommandEncoder*>(encoder)->ops.push_back(std::move(op));
}

void wgpuCommandEncoderCopyBufferToTexture(WGPUCommandEncoder encoder, WGPUTexelCopyBufferInfo const* source,
                                           WGPUTexelCopyTextureInfo const* destination,
                                           WGPUExtent3D const* copySize) {
    if (!encoder || !source || !destination || !copySize || !source->buffer || !destination->texture) return;
    RecordedOp op;
    op.kind = RecordedCmdKind::CopyBufToTex;
    op.srcBuf = reinterpret_cast<DkBuffer*>(source->buffer);
    op.srcBuf->AddRef();
    op.dstTex = reinterpret_cast<DkTexture*>(destination->texture);
    op.dstTex->AddRef();
    op.srcOff = source->layout.offset;
    op.bytesPerRow = (source->layout.bytesPerRow == WGPU_COPY_STRIDE_UNDEFINED) ? 0 : source->layout.bytesPerRow;
    op.rowsPerImage = (source->layout.rowsPerImage == WGPU_COPY_STRIDE_UNDEFINED) ? 0 : source->layout.rowsPerImage;
    op.dstMip = destination->mipLevel;
    op.dstOrigin = destination->origin;
    op.dstAspect = destination->aspect;
    op.extent = *copySize;
    if (op.srcBuf->isCpuCached && op.srcBuf->memBlock && op.srcOff < op.srcBuf->size &&
        (op.srcBuf->mapState == WGPUBufferMapState_Mapped ||
         ((op.srcBuf->usage & WGPUBufferUsage_MapWrite) != 0 && op.srcBuf->size > 2u * 1024u * 1024u))) {
        const auto& fi = op.dstTex->formatInfo;
        const uint32_t blocksX = std::max(1u, (op.extent.width + fi.blockWidth - 1u) / fi.blockWidth);
        const uint32_t blocksY = std::max(1u, (op.extent.height + fi.blockHeight - 1u) / fi.blockHeight);
        const uint32_t rowBytes = (op.bytesPerRow != 0) ? op.bytesPerRow : (blocksX * fi.bytesPerBlock);
        const uint32_t rows = (op.rowsPerImage != 0) ? op.rowsPerImage : blocksY;
        const uint64_t depth = std::max(1u, op.extent.depthOrArrayLayers);
        const uint64_t avail = op.srcBuf->size - op.srcOff;
        const uint64_t bytes = std::min<uint64_t>(avail, static_cast<uint64_t>(rowBytes) * rows * depth);
        if (bytes > 0) {
            dkMemBlockFlushCpuCache(op.srcBuf->memBlock, static_cast<uint32_t>(op.srcOff),
                                    static_cast<uint32_t>(bytes));
        }
    }
    reinterpret_cast<DkCommandEncoder*>(encoder)->ops.push_back(std::move(op));
}

void wgpuCommandEncoderCopyTextureToBuffer(WGPUCommandEncoder encoder, WGPUTexelCopyTextureInfo const* source,
                                           WGPUTexelCopyBufferInfo const* destination,
                                           WGPUExtent3D const* copySize) {
    if (!encoder || !source || !destination || !copySize || !source->texture || !destination->buffer) return;
    RecordedOp op;
    op.kind = RecordedCmdKind::CopyTexToBuf;
    op.srcTex = reinterpret_cast<DkTexture*>(source->texture);
    op.srcTex->AddRef();
    op.dstBuf = reinterpret_cast<DkBuffer*>(destination->buffer);
    op.dstBuf->AddRef();
    op.dstOff = destination->layout.offset;
    op.bytesPerRow = (destination->layout.bytesPerRow == WGPU_COPY_STRIDE_UNDEFINED) ? 0 : destination->layout.bytesPerRow;
    op.rowsPerImage =
        (destination->layout.rowsPerImage == WGPU_COPY_STRIDE_UNDEFINED) ? 0 : destination->layout.rowsPerImage;
    op.srcMip = source->mipLevel;
    op.srcOrigin = source->origin;
    op.srcAspect = source->aspect;
    op.extent = *copySize;
    reinterpret_cast<DkCommandEncoder*>(encoder)->ops.push_back(std::move(op));
}

void wgpuCommandEncoderCopyTextureToTexture(WGPUCommandEncoder encoder, WGPUTexelCopyTextureInfo const* source,
                                            WGPUTexelCopyTextureInfo const* destination,
                                            WGPUExtent3D const* copySize) {
    if (!encoder || !source || !destination || !copySize || !source->texture || !destination->texture) return;
    RecordedOp op;
    op.kind = RecordedCmdKind::CopyTexToTex;
    op.srcTex = reinterpret_cast<DkTexture*>(source->texture);
    op.srcTex->AddRef();
    op.dstTex = reinterpret_cast<DkTexture*>(destination->texture);
    op.dstTex->AddRef();
    op.srcMip = source->mipLevel;
    op.dstMip = destination->mipLevel;
    op.srcOrigin = source->origin;
    op.dstOrigin = destination->origin;
    op.extent = *copySize;
    reinterpret_cast<DkCommandEncoder*>(encoder)->ops.push_back(std::move(op));
}

void wgpuCommandEncoderClearBuffer(WGPUCommandEncoder encoder, WGPUBuffer buffer, uint64_t offset, uint64_t size) {
    if (!encoder || !buffer) return;
    auto* buf = reinterpret_cast<DkBuffer*>(buffer);
    RecordedOp op;
    op.kind = RecordedCmdKind::ClearBuf;
    op.dstBuf = buf;
    buf->AddRef();
    op.dstOff = offset;
    op.byteSize = (size == WGPU_WHOLE_SIZE) ? (buf->size - offset) : size;
    reinterpret_cast<DkCommandEncoder*>(encoder)->ops.push_back(std::move(op));
}

void wgpuCommandEncoderWriteTimestamp(WGPUCommandEncoder encoder, WGPUQuerySet querySet, uint32_t queryIndex) {
    if (!encoder || !querySet) return;
    RecordedOp op;
    op.kind = RecordedCmdKind::WriteTimestamp;
    op.querySet = reinterpret_cast<DkQuerySet*>(querySet);
    op.querySet->AddRef();
    op.queryIndex = queryIndex;
    reinterpret_cast<DkCommandEncoder*>(encoder)->ops.push_back(std::move(op));
}

void wgpuCommandEncoderResolveQuerySet(WGPUCommandEncoder encoder, WGPUQuerySet querySet, uint32_t firstQuery,
                                        uint32_t queryCount, WGPUBuffer destination, uint64_t destinationOffset) {
    if (!encoder || !querySet || !destination) return;
    RecordedOp op;
    op.kind = RecordedCmdKind::ResolveQuerySet;
    op.querySet = reinterpret_cast<DkQuerySet*>(querySet);
    op.querySet->AddRef();
    op.queryIndex = firstQuery;
    op.queryCount = queryCount;
    op.dstBuf = reinterpret_cast<DkBuffer*>(destination);
    op.dstBuf->AddRef();
    op.dstOff = destinationOffset;
    reinterpret_cast<DkCommandEncoder*>(encoder)->ops.push_back(std::move(op));
}

// ---- RenderPassEncoder ----
WGPURenderPassEncoder wgpuCommandEncoderBeginRenderPass(WGPUCommandEncoder encoder,
                                                        WGPURenderPassDescriptor const* descriptor) {
    if (!encoder || !descriptor) return nullptr;
    auto* enc = reinterpret_cast<DkCommandEncoder*>(encoder);
    auto* rpe = new DkRenderPassEncoder();
    rpe->encoder = enc;
    enc->AddRef();

    for (size_t i = 0; i < descriptor->colorAttachmentCount; ++i) {
        const auto& ca = descriptor->colorAttachments[i];
        RecordedRenderPass::ColorAtt out;
        if (ca.view) {
            out.view = reinterpret_cast<DkTextureView*>(ca.view);
            out.view->AddRef();
        }
        if (ca.resolveTarget) {
            out.resolveTarget = reinterpret_cast<DkTextureView*>(ca.resolveTarget);
            out.resolveTarget->AddRef();
        }
        out.loadOp = ca.loadOp;
        out.storeOp = ca.storeOp;
        out.clearValue = ca.clearValue;
        rpe->pass.colors.push_back(out);
    }

    if (descriptor->depthStencilAttachment) {
        const auto& da = *descriptor->depthStencilAttachment;
        rpe->pass.hasDepth = true;
        if (da.view) {
            rpe->pass.depthView = reinterpret_cast<DkTextureView*>(da.view);
            rpe->pass.depthView->AddRef();
        }
        rpe->pass.depthLoadOp = da.depthLoadOp;
        rpe->pass.depthStoreOp = da.depthStoreOp;
        rpe->pass.depthClear = da.depthClearValue;
        rpe->pass.depthReadOnly = da.depthReadOnly != 0;
        rpe->pass.stencilLoadOp = da.stencilLoadOp;
        rpe->pass.stencilStoreOp = da.stencilStoreOp;
        rpe->pass.stencilClear = da.stencilClearValue;
        rpe->pass.stencilReadOnly = da.stencilReadOnly != 0;
    }

    if (const auto* area = reinterpret_cast<const WGPURenderPassRenderAreaRect*>(
            FindChain(descriptor->nextInChain, WGPUSType_RenderPassRenderAreaRect))) {
        rpe->pass.hasRenderArea = true;
        rpe->pass.renderArea[0] = area->origin.x;
        rpe->pass.renderArea[1] = area->origin.y;
        rpe->pass.renderArea[2] = area->size.width;
        rpe->pass.renderArea[3] = area->size.height;
    }
    if (const auto* res = reinterpret_cast<const WGPURenderPassDescriptorResolveRect*>(
            FindChain(descriptor->nextInChain, WGPUSType_RenderPassDescriptorResolveRect))) {
        rpe->pass.hasResolveRect = true;
        rpe->pass.resolveRect[0] = res->colorOffsetX;
        rpe->pass.resolveRect[1] = res->colorOffsetY;
        rpe->pass.resolveRect[2] = res->resolveOffsetX;
        rpe->pass.resolveRect[3] = res->resolveOffsetY;
        rpe->pass.resolveRect[4] = res->width;
        rpe->pass.resolveRect[5] = res->height;
    }

    return reinterpret_cast<WGPURenderPassEncoder>(rpe);
}

void wgpuRenderPassEncoderAddRef(WGPURenderPassEncoder p) {
    if (p) reinterpret_cast<DkRenderPassEncoder*>(p)->AddRef();
}
void wgpuRenderPassEncoderRelease(WGPURenderPassEncoder p) {
    if (p) reinterpret_cast<DkRenderPassEncoder*>(p)->Release();
}
void wgpuRenderPassEncoderSetLabel(WGPURenderPassEncoder, WGPUStringView) {}
void wgpuRenderPassEncoderPushDebugGroup(WGPURenderPassEncoder, WGPUStringView) {}
void wgpuRenderPassEncoderPopDebugGroup(WGPURenderPassEncoder) {}
void wgpuRenderPassEncoderInsertDebugMarker(WGPURenderPassEncoder, WGPUStringView) {}

void wgpuRenderPassEncoderEnd(WGPURenderPassEncoder pass) {
    if (!pass) return;
    auto* rpe = reinterpret_cast<DkRenderPassEncoder*>(pass);
    if (rpe->ended) return;
    rpe->ended = true;
    RecordedOp op;
    op.kind = RecordedCmdKind::RenderPass;
    op.renderPass = std::move(rpe->pass);
    rpe->pass = {};
    rpe->encoder->ops.push_back(std::move(op));
}

void wgpuRenderPassEncoderSetPipeline(WGPURenderPassEncoder pass, WGPURenderPipeline pipeline) {
    if (!pass) return;
    RecordedPassCmd cmd;
    cmd.kind = RecordedPassCmd::Kind::SetPipeline;
    cmd.renderPipeline = reinterpret_cast<DkRenderPipeline*>(pipeline);
    if (cmd.renderPipeline) cmd.renderPipeline->AddRef();
    reinterpret_cast<DkRenderPassEncoder*>(pass)->pass.cmds.push_back(std::move(cmd));
}

void wgpuRenderPassEncoderSetBindGroup(WGPURenderPassEncoder pass, uint32_t groupIndex, WGPUBindGroup group,
                                       size_t dynamicOffsetCount, uint32_t const* dynamicOffsets) {
    if (!pass) return;
    RecordedPassCmd cmd;
    cmd.kind = RecordedPassCmd::Kind::SetBindGroup;
    cmd.groupIndex = groupIndex;
    cmd.bindGroup = reinterpret_cast<DkBindGroup*>(group);
    if (cmd.bindGroup) cmd.bindGroup->AddRef();
    if (dynamicOffsetCount > 0 && dynamicOffsets) {
        cmd.dynamicOffsets.assign(dynamicOffsets, dynamicOffsets + dynamicOffsetCount);
    }
    reinterpret_cast<DkRenderPassEncoder*>(pass)->pass.cmds.push_back(std::move(cmd));
}

void wgpuRenderPassEncoderSetVertexBuffer(WGPURenderPassEncoder pass, uint32_t slot, WGPUBuffer buffer,
                                          uint64_t offset, uint64_t size) {
    if (!pass) return;
    RecordedPassCmd cmd;
    cmd.kind = RecordedPassCmd::Kind::SetVertexBuffer;
    cmd.slot = slot;
    cmd.buffer = reinterpret_cast<DkBuffer*>(buffer);
    if (cmd.buffer) cmd.buffer->AddRef();
    cmd.offset = offset;
    cmd.size = size;
    reinterpret_cast<DkRenderPassEncoder*>(pass)->pass.cmds.push_back(std::move(cmd));
}

void wgpuRenderPassEncoderSetIndexBuffer(WGPURenderPassEncoder pass, WGPUBuffer buffer, WGPUIndexFormat format,
                                         uint64_t offset, uint64_t size) {
    if (!pass) return;
    RecordedPassCmd cmd;
    cmd.kind = RecordedPassCmd::Kind::SetIndexBuffer;
    cmd.buffer = reinterpret_cast<DkBuffer*>(buffer);
    if (cmd.buffer) cmd.buffer->AddRef();
    cmd.indexFormat = format;
    cmd.offset = offset;
    cmd.size = size;
    reinterpret_cast<DkRenderPassEncoder*>(pass)->pass.cmds.push_back(std::move(cmd));
}

void wgpuRenderPassEncoderSetViewport(WGPURenderPassEncoder pass, float x, float y, float width, float height,
                                      float minDepth, float maxDepth) {
    if (!pass) return;
    RecordedPassCmd cmd;
    cmd.kind = RecordedPassCmd::Kind::SetViewport;
    cmd.f[0] = x; cmd.f[1] = y; cmd.f[2] = width; cmd.f[3] = height; cmd.f[4] = minDepth; cmd.f[5] = maxDepth;
    reinterpret_cast<DkRenderPassEncoder*>(pass)->pass.cmds.push_back(std::move(cmd));
}

void wgpuRenderPassEncoderSetScissorRect(WGPURenderPassEncoder pass, uint32_t x, uint32_t y, uint32_t width,
                                         uint32_t height) {
    if (!pass) return;
    RecordedPassCmd cmd;
    cmd.kind = RecordedPassCmd::Kind::SetScissor;
    cmd.u[0] = x; cmd.u[1] = y; cmd.u[2] = width; cmd.u[3] = height;
    reinterpret_cast<DkRenderPassEncoder*>(pass)->pass.cmds.push_back(std::move(cmd));
}

void wgpuRenderPassEncoderSetBlendConstant(WGPURenderPassEncoder pass, WGPUColor const* color) {
    if (!pass || !color) return;
    RecordedPassCmd cmd;
    cmd.kind = RecordedPassCmd::Kind::SetBlendConstant;
    cmd.f[0] = float(color->r); cmd.f[1] = float(color->g); cmd.f[2] = float(color->b); cmd.f[3] = float(color->a);
    reinterpret_cast<DkRenderPassEncoder*>(pass)->pass.cmds.push_back(std::move(cmd));
}

void wgpuRenderPassEncoderSetStencilReference(WGPURenderPassEncoder pass, uint32_t reference) {
    if (!pass) return;
    RecordedPassCmd cmd;
    cmd.kind = RecordedPassCmd::Kind::SetStencilReference;
    cmd.u[0] = reference;
    reinterpret_cast<DkRenderPassEncoder*>(pass)->pass.cmds.push_back(std::move(cmd));
}

void wgpuRenderPassEncoderSetImmediates(WGPURenderPassEncoder pass, uint32_t offset, void const* data, size_t size) {
    if (!pass || !data || size == 0 || offset >= 256u) return;
    RecordedPassCmd cmd;
    cmd.kind = RecordedPassCmd::Kind::SetImmediates;
    cmd.u[0] = offset;
    cmd.immSize = static_cast<uint32_t>(std::min<size_t>(size, 256u - offset));
    std::memcpy(cmd.immData, data, cmd.immSize);
    reinterpret_cast<DkRenderPassEncoder*>(pass)->pass.cmds.push_back(std::move(cmd));
}

void wgpuRenderPassEncoderDraw(WGPURenderPassEncoder pass, uint32_t vertexCount, uint32_t instanceCount,
                               uint32_t firstVertex, uint32_t firstInstance) {
    if (!pass) return;
    RecordedPassCmd cmd;
    cmd.kind = RecordedPassCmd::Kind::Draw;
    cmd.u[0] = vertexCount; cmd.u[1] = instanceCount; cmd.u[2] = firstVertex; cmd.u[3] = firstInstance;
    reinterpret_cast<DkRenderPassEncoder*>(pass)->pass.cmds.push_back(std::move(cmd));
}

void wgpuRenderPassEncoderDrawIndexed(WGPURenderPassEncoder pass, uint32_t indexCount, uint32_t instanceCount,
                                      uint32_t firstIndex, int32_t baseVertex, uint32_t firstInstance) {
    if (!pass) return;
    RecordedPassCmd cmd;
    cmd.kind = RecordedPassCmd::Kind::DrawIndexed;
    cmd.u[0] = indexCount; cmd.u[1] = instanceCount; cmd.u[2] = firstIndex; cmd.i0 = baseVertex; cmd.u[3] = firstInstance;
    reinterpret_cast<DkRenderPassEncoder*>(pass)->pass.cmds.push_back(std::move(cmd));
}

void wgpuRenderPassEncoderDrawIndirect(WGPURenderPassEncoder pass, WGPUBuffer indirectBuffer, uint64_t indirectOffset) {
    if (!pass || !indirectBuffer) return;
    RecordedPassCmd cmd;
    cmd.kind = RecordedPassCmd::Kind::DrawIndirect;
    cmd.buffer = reinterpret_cast<DkBuffer*>(indirectBuffer);
    cmd.buffer->AddRef();
    cmd.offset = indirectOffset;
    reinterpret_cast<DkRenderPassEncoder*>(pass)->pass.cmds.push_back(std::move(cmd));
}

void wgpuRenderPassEncoderDrawIndexedIndirect(WGPURenderPassEncoder pass, WGPUBuffer indirectBuffer,
                                              uint64_t indirectOffset) {
    if (!pass || !indirectBuffer) return;
    RecordedPassCmd cmd;
    cmd.kind = RecordedPassCmd::Kind::DrawIndexedIndirect;
    cmd.buffer = reinterpret_cast<DkBuffer*>(indirectBuffer);
    cmd.buffer->AddRef();
    cmd.offset = indirectOffset;
    reinterpret_cast<DkRenderPassEncoder*>(pass)->pass.cmds.push_back(std::move(cmd));
}

// ---- ComputePassEncoder ----
WGPUComputePassEncoder wgpuCommandEncoderBeginComputePass(WGPUCommandEncoder encoder,
                                                          WGPUComputePassDescriptor const*) {
    if (!encoder) return nullptr;
    auto* enc = reinterpret_cast<DkCommandEncoder*>(encoder);
    auto* cpe = new DkComputePassEncoder();
    cpe->encoder = enc;
    enc->AddRef();
    return reinterpret_cast<WGPUComputePassEncoder>(cpe);
}
void wgpuComputePassEncoderAddRef(WGPUComputePassEncoder p) {
    if (p) reinterpret_cast<DkComputePassEncoder*>(p)->AddRef();
}
void wgpuComputePassEncoderRelease(WGPUComputePassEncoder p) {
    if (p) reinterpret_cast<DkComputePassEncoder*>(p)->Release();
}
void wgpuComputePassEncoderSetLabel(WGPUComputePassEncoder, WGPUStringView) {}
void wgpuComputePassEncoderPushDebugGroup(WGPUComputePassEncoder, WGPUStringView) {}
void wgpuComputePassEncoderPopDebugGroup(WGPUComputePassEncoder) {}
void wgpuComputePassEncoderInsertDebugMarker(WGPUComputePassEncoder, WGPUStringView) {}

void wgpuComputePassEncoderEnd(WGPUComputePassEncoder pass) {
    if (!pass) return;
    auto* cpe = reinterpret_cast<DkComputePassEncoder*>(pass);
    if (cpe->ended) return;
    cpe->ended = true;
    RecordedOp op;
    op.kind = RecordedCmdKind::ComputePass;
    op.computeCmds = std::move(cpe->cmds);
    cpe->cmds.clear();
    cpe->encoder->ops.push_back(std::move(op));
}

void wgpuComputePassEncoderSetPipeline(WGPUComputePassEncoder pass, WGPUComputePipeline pipeline) {
    if (!pass) return;
    RecordedComputeCmd cmd;
    cmd.kind = RecordedComputeCmd::Kind::SetPipeline;
    cmd.pipeline = reinterpret_cast<DkComputePipeline*>(pipeline);
    if (cmd.pipeline) cmd.pipeline->AddRef();
    reinterpret_cast<DkComputePassEncoder*>(pass)->cmds.push_back(std::move(cmd));
}

void wgpuComputePassEncoderSetBindGroup(WGPUComputePassEncoder pass, uint32_t groupIndex, WGPUBindGroup group,
                                        size_t dynamicOffsetCount, uint32_t const* dynamicOffsets) {
    if (!pass) return;
    RecordedComputeCmd cmd;
    cmd.kind = RecordedComputeCmd::Kind::SetBindGroup;
    cmd.groupIndex = groupIndex;
    cmd.bindGroup = reinterpret_cast<DkBindGroup*>(group);
    if (cmd.bindGroup) cmd.bindGroup->AddRef();
    if (dynamicOffsetCount > 0 && dynamicOffsets) {
        cmd.dynamicOffsets.assign(dynamicOffsets, dynamicOffsets + dynamicOffsetCount);
    }
    reinterpret_cast<DkComputePassEncoder*>(pass)->cmds.push_back(std::move(cmd));
}

void wgpuComputePassEncoderSetImmediates(WGPUComputePassEncoder pass, uint32_t offset, void const* data, size_t size) {
    if (!pass || !data || size == 0 || offset >= 256u) return;
    RecordedComputeCmd cmd;
    cmd.kind = RecordedComputeCmd::Kind::SetImmediates;
    cmd.groupIndex = offset;
    cmd.immSize = static_cast<uint32_t>(std::min<size_t>(size, 256u - offset));
    std::memcpy(cmd.immData, data, cmd.immSize);
    reinterpret_cast<DkComputePassEncoder*>(pass)->cmds.push_back(std::move(cmd));
}

void wgpuComputePassEncoderDispatchWorkgroups(WGPUComputePassEncoder pass, uint32_t x, uint32_t y, uint32_t z) {
    if (!pass) return;
    RecordedComputeCmd cmd;
    cmd.kind = RecordedComputeCmd::Kind::Dispatch;
    cmd.x = x; cmd.y = y; cmd.z = z;
    reinterpret_cast<DkComputePassEncoder*>(pass)->cmds.push_back(std::move(cmd));
}

void wgpuComputePassEncoderDispatchWorkgroupsIndirect(WGPUComputePassEncoder pass, WGPUBuffer indirectBuffer,
                                                     uint64_t indirectOffset) {
    if (!pass || !indirectBuffer) return;
    RecordedComputeCmd cmd;
    cmd.kind = RecordedComputeCmd::Kind::DispatchIndirect;
    cmd.buffer = reinterpret_cast<DkBuffer*>(indirectBuffer);
    cmd.buffer->AddRef();
    cmd.offset = indirectOffset;
    reinterpret_cast<DkComputePassEncoder*>(pass)->cmds.push_back(std::move(cmd));
}

}  // extern "C"
