// SPDX-License-Identifier: CC0-1.0
// Native Nintendo Switch Deko3D WebGPU backend written for recharged_nx
// (informed by open-source Switch homebrew Deko3D guides: sa2-nx, nfsmw-nx, mkdd-nx).

#pragma once

#include "dk_core.hpp"

#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

namespace mscharged::dk {

struct UboBinding {
    uint32_t dkSlot = 0;
    uint32_t group = 0;
    uint32_t binding = 0;
};

struct SsboBinding {
    uint32_t dkSlot = 0;
    uint32_t group = 0;
    uint32_t binding = 0;
};

struct CombinedSamplerBinding {
    uint32_t dkSlot = 0;
    uint32_t texGroup = 0;
    uint32_t texBinding = 0;
    uint32_t sampGroup = 0;
    uint32_t sampBinding = 0;
    bool isDummySampler = false;
};

struct StageReflection {
    std::vector<UboBinding> ubos;
    std::vector<SsboBinding> ssbos;
    std::vector<CombinedSamplerBinding> samplers;
    bool hasImmediates = false;
};

struct CompiledStage {
    DkShader shader{};
    StageReflection reflection{};
    uint64_t wgslHash = 0;
    bool valid = false;
};

using CacheLoadFn = size_t (*)(const void* key, size_t keySize, void* value, size_t valueSize, void* userdata);
using CacheStoreFn = void (*)(const void* key, size_t keySize, const void* value, size_t valueSize, void* userdata);

struct ShaderCacheHooks {
    CacheLoadFn load = nullptr;
    CacheStoreFn store = nullptr;
    void* userdata = nullptr;
};

class ShaderCompiler {
  public:
    static constexpr uint32_t kCacheRevision = 2;
    static constexpr uint32_t kImmediateSsboSlot = 15;

    ShaderCompiler() = default;
    ~ShaderCompiler();

    ShaderCompiler(const ShaderCompiler&) = delete;
    ShaderCompiler& operator=(const ShaderCompiler&) = delete;

    bool Initialize(Core* core, const ShaderCacheHooks& cacheHooks);
    void Shutdown();

    bool CompileOrGet(const std::string& wgsl, uint64_t wgslHash, const std::string& entryPoint, DkStage stage,
                      CompiledStage& outStage);

    void PostAsyncTask(std::function<void()> task);
    void FlushAsyncTasks();

    static uint64_t HashWgsl(const std::string& wgsl) noexcept;

  private:
    static void* WorkerEntry(void* arg);
    void WorkerLoop();

    bool TryLoadFromDiskCache(const std::string& key, std::vector<uint8_t>& outDksh, StageReflection& outRefl);
    void SaveToDiskCache(const std::string& key, const std::vector<uint8_t>& dksh, const StageReflection& refl);

    bool CompileUncached(const std::string& wgsl, const std::string& entryPoint, DkStage stage,
                         std::vector<uint8_t>& outDksh, StageReflection& outRefl, std::string& outError);

    Core* m_core = nullptr;
    ShaderCacheHooks m_cacheHooks{};
    std::mutex m_cacheIoMutex;
    std::mutex m_compileMutex;

    std::mutex m_stageMapMutex;
    std::unordered_map<std::string, CompiledStage> m_stageCache;

    // Async pipeline worker thread (8 MiB stack, priority 0x3B)
    pthread_t m_workerThread{};
    bool m_workerStarted = false;
    std::mutex m_workerMutex;
    std::condition_variable m_workerCv;
    std::condition_variable m_workerIdleCv;
    std::deque<std::function<void()>> m_tasks;
    uint32_t m_activeTasks = 0;
    bool m_stopWorker = false;
};

}  // namespace mscharged::dk
