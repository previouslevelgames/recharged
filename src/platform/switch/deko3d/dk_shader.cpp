// SPDX-License-Identifier: CC0-1.0
// Native Nintendo Switch Deko3D WebGPU backend written for recharged_nx
// (informed by open-source Switch homebrew Deko3D guides: sa2-nx, nfsmw-nx, mkdd-nx).

#include "dk_shader.hpp"

#include "src/tint/api/helpers/generate_bindings.h"
#include "src/tint/api/tint.h"
#include "src/tint/lang/spirv/writer/writer.h"
#include "src/tint/lang/wgsl/reader/reader.h"
#include "spirv_glsl.hpp"
#include "uam_api.h"

#include <pthread.h>
#include <switch.h>

#include <cstdio>
#include <cstring>
#include <exception>
#include <unordered_map>
#include <unordered_set>

namespace mscharged::dk {

namespace {

constexpr uint32_t kBlobMagic = 0x43534B44u; // 'DKSC'
constexpr uint32_t kBlobVersion = 1u;

uint64_t Fnv1a64(const void* data, size_t len, uint64_t seed = 14695981039346656037ull) noexcept {
    const auto* bytes = static_cast<const uint8_t*>(data);
    uint64_t h = seed;
    for (size_t i = 0; i < len; ++i) {
        h ^= bytes[i];
        h *= 1099511628211ull;
    }
    return h;
}

template <typename T>
void AppendPod(std::vector<uint8_t>& buf, const T& val) {
    const size_t off = buf.size();
    buf.resize(off + sizeof(T));
    std::memcpy(buf.data() + off, &val, sizeof(T));
}

template <typename T>
bool ReadPod(const uint8_t* data, size_t total, size_t& off, T& out) {
    if (off + sizeof(T) > total) return false;
    std::memcpy(&out, data + off, sizeof(T));
    off += sizeof(T);
    return true;
}

std::string MakeCacheKey(uint64_t wgslHash, const std::string& entryPoint, DkStage stage) {
    char buf[96];
    std::snprintf(buf, sizeof(buf), "dksh_v%u:%016llx:%d:", ShaderCompiler::kCacheRevision,
                  static_cast<unsigned long long>(wgslHash), int(stage));
    return std::string(buf) + entryPoint;
}

uam::Stage ToUamStage(DkStage stage) {
    switch (stage) {
    case DkStage_Vertex: return uam::Stage::Vertex;
    case DkStage_Fragment: return uam::Stage::Fragment;
    case DkStage_Compute: return uam::Stage::Compute;
    default: return uam::Stage::Fragment;
    }
}

bool SerializeBlob(const StageReflection& refl, const std::vector<uint8_t>& dksh, std::vector<uint8_t>& out) {
    out.clear();
    AppendPod(out, kBlobMagic);
    AppendPod(out, kBlobVersion);
    const uint32_t numUbos = static_cast<uint32_t>(refl.ubos.size());
    const uint32_t numSsbos = static_cast<uint32_t>(refl.ssbos.size());
    const uint32_t numSamplers = static_cast<uint32_t>(refl.samplers.size());
    const uint8_t hasImm = refl.hasImmediates ? 1 : 0;
    const uint32_t dkshSz = static_cast<uint32_t>(dksh.size());
    AppendPod(out, numUbos);
    AppendPod(out, numSsbos);
    AppendPod(out, numSamplers);
    AppendPod(out, hasImm);
    AppendPod(out, dkshSz);
    for (const auto& u : refl.ubos) AppendPod(out, u);
    for (const auto& s : refl.ssbos) AppendPod(out, s);
    for (const auto& t : refl.samplers) AppendPod(out, t);
    const size_t off = out.size();
    out.resize(off + dksh.size());
    std::memcpy(out.data() + off, dksh.data(), dksh.size());
    return true;
}

bool DeserializeBlob(const uint8_t* data, size_t size, StageReflection& refl, std::vector<uint8_t>& dksh) {
    size_t off = 0;
    uint32_t magic = 0, ver = 0, numUbos = 0, numSsbos = 0, numSamplers = 0, dkshSz = 0;
    uint8_t hasImm = 0;
    if (!ReadPod(data, size, off, magic) || magic != kBlobMagic) return false;
    if (!ReadPod(data, size, off, ver) || ver != kBlobVersion) return false;
    if (!ReadPod(data, size, off, numUbos) || !ReadPod(data, size, off, numSsbos) ||
        !ReadPod(data, size, off, numSamplers) || !ReadPod(data, size, off, hasImm) ||
        !ReadPod(data, size, off, dkshSz)) {
        return false;
    }
    if (numUbos > 64 || numSsbos > 64 || numSamplers > 64 || dkshSz == 0 || off + dkshSz > size) return false;
    refl.ubos.resize(numUbos);
    refl.ssbos.resize(numSsbos);
    refl.samplers.resize(numSamplers);
    refl.hasImmediates = (hasImm != 0);
    for (uint32_t i = 0; i < numUbos; ++i) {
        if (!ReadPod(data, size, off, refl.ubos[i])) return false;
    }
    for (uint32_t i = 0; i < numSsbos; ++i) {
        if (!ReadPod(data, size, off, refl.ssbos[i])) return false;
    }
    for (uint32_t i = 0; i < numSamplers; ++i) {
        if (!ReadPod(data, size, off, refl.samplers[i])) return false;
    }
    if (off + dkshSz != size) return false;
    dksh.assign(data + off, data + off + dkshSz);
    return true;
}

}  // namespace

ShaderCompiler::~ShaderCompiler() {
    Shutdown();
}

uint64_t ShaderCompiler::HashWgsl(const std::string& wgsl) noexcept {
    return Fnv1a64(wgsl.data(), wgsl.size());
}

bool ShaderCompiler::Initialize(Core* core, const ShaderCacheHooks& cacheHooks) {
    m_core = core;
    m_cacheHooks = cacheHooks;

    {
        std::lock_guard<std::mutex> lock(m_compileMutex);
        tint::Initialize();
        uam::init(true);
        // Quick self-test compile
        static constexpr const char* kSelfTestVs =
            "#version 460\n"
            "layout(location=0) in vec3 p;\n"
            "out gl_PerVertex { vec4 gl_Position; };\n"
            "void main() { gl_Position = vec4(p, 1.0); }\n";
        const auto res = uam::compile(uam::Stage::Vertex, kSelfTestVs);
        if (!res.ok || res.dksh.empty()) {
            std::fprintf(stderr, "[deko3d] uam SELF-TEST FAILED: %s\n", res.log.c_str());
            return false;
        }
    }
    std::fprintf(stderr, "[deko3d] Tint + SPIRV-Cross + uam ready\n");

    m_stopWorker = false;
    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setstacksize(&attr, 8u << 20);
    if (pthread_create(&m_workerThread, &attr, &ShaderCompiler::WorkerEntry, this) == 0) {
        m_workerStarted = true;
    }
    pthread_attr_destroy(&attr);
    return true;
}

void ShaderCompiler::Shutdown() {
    if (m_workerStarted) {
        {
            std::lock_guard<std::mutex> lock(m_workerMutex);
            m_stopWorker = true;
        }
        m_workerCv.notify_all();
        pthread_join(m_workerThread, nullptr);
        m_workerStarted = false;
    }
    {
        std::lock_guard<std::mutex> lock(m_stageMapMutex);
        m_stageCache.clear();
    }
    if (m_core) {
        std::lock_guard<std::mutex> lock(m_compileMutex);
        uam::shutdown();
        tint::Shutdown();
        m_core = nullptr;
    }
}

void* ShaderCompiler::WorkerEntry(void* arg) {
    // Priority 0x3B is the only time-sliced priority on Horizon so background
    // compiles never starve rendering/audio threads.
    svcSetThreadPriority(CUR_THREAD_HANDLE, 0x3B);
    static_cast<ShaderCompiler*>(arg)->WorkerLoop();
    return nullptr;
}

void ShaderCompiler::WorkerLoop() {
    for (;;) {
        std::function<void()> task;
        {
            std::unique_lock<std::mutex> lock(m_workerMutex);
            m_workerCv.wait(lock, [this] { return m_stopWorker || !m_tasks.empty(); });
            if (m_stopWorker && m_tasks.empty()) return;
            task = std::move(m_tasks.front());
            m_tasks.pop_front();
            ++m_activeTasks;
        }
        if (task) task();
        {
            std::lock_guard<std::mutex> lock(m_workerMutex);
            --m_activeTasks;
            if (m_tasks.empty() && m_activeTasks == 0) m_workerIdleCv.notify_all();
        }
    }
}

void ShaderCompiler::PostAsyncTask(std::function<void()> task) {
    if (!m_workerStarted) {
        if (task) task();
        return;
    }
    {
        std::lock_guard<std::mutex> lock(m_workerMutex);
        m_tasks.push_back(std::move(task));
    }
    m_workerCv.notify_one();
}

void ShaderCompiler::FlushAsyncTasks() {
    std::unique_lock<std::mutex> lock(m_workerMutex);
    m_workerIdleCv.wait(lock, [this] { return m_tasks.empty() && m_activeTasks == 0; });
}

bool ShaderCompiler::TryLoadFromDiskCache(const std::string& key, std::vector<uint8_t>& outDksh,
                                          StageReflection& outRefl) {
    if (!m_cacheHooks.load) return false;
    std::lock_guard<std::mutex> lock(m_cacheIoMutex);
    const size_t sz = m_cacheHooks.load(key.data(), key.size(), nullptr, 0, m_cacheHooks.userdata);
    if (sz == 0) return false;
    std::vector<uint8_t> blob(sz);
    const size_t got = m_cacheHooks.load(key.data(), key.size(), blob.data(), blob.size(), m_cacheHooks.userdata);
    if (got != sz) return false;
    return DeserializeBlob(blob.data(), blob.size(), outRefl, outDksh);
}

void ShaderCompiler::SaveToDiskCache(const std::string& key, const std::vector<uint8_t>& dksh,
                                     const StageReflection& refl) {
    if (!m_cacheHooks.store) return;
    std::vector<uint8_t> blob;
    if (!SerializeBlob(refl, dksh, blob)) return;
    std::lock_guard<std::mutex> lock(m_cacheIoMutex);
    m_cacheHooks.store(key.data(), key.size(), blob.data(), blob.size(), m_cacheHooks.userdata);
}

bool ShaderCompiler::CompileUncached(const std::string& wgsl, const std::string& entryPoint, DkStage stage,
                                     std::vector<uint8_t>& outDksh, StageReflection& outRefl, std::string& outError) {
    // 1. WGSL -> Tint IR -> SPIR-V 1.3
    tint::wgsl::reader::Options wgslOpts;
    wgslOpts.allowed_features = tint::wgsl::AllowedFeatures::Everything();
    tint::Source::File srcFile("aurora_shader.wgsl", wgsl);
    auto irRes = tint::wgsl::reader::WgslToIR(&srcFile, wgslOpts);
    if (irRes != tint::Success) {
        outError = std::string("Tint WgslToIR failed: ") + irRes.Failure().reason;
        return false;
    }

    tint::spirv::writer::Options spvOpts;
    spvOpts.entry_point_name = entryPoint;
    spvOpts.spirv_version = tint::spirv::writer::SpvVersion::kSpv13;
    // Decompose uniform buffers into vec4<u32> arrays so every WGSL struct
    // satisfies GLSL std140 packing rules without enhanced layouts.
    spvOpts.extensions.use_uniform_buffers = false;
    spvOpts.disable_robustness = true;
    spvOpts.bindings = tint::GenerateBindings(irRes.Get(), entryPoint, false, false, {});
    auto spvRes = tint::spirv::writer::Generate(irRes.Get(), spvOpts);
    if (spvRes != tint::Success) {
        outError = std::string("Tint SPIR-V Generate failed: ") + spvRes.Failure().reason;
        return false;
    }

    // 2. SPIR-V -> Desktop GLSL 460 + reflection
    struct DkCompilerGLSL final : public spirv_cross::CompilerGLSL {
        using spirv_cross::CompilerGLSL::CompilerGLSL;
        // Tint decomposes var<immediate> into array<u32, N> (std430 stride 4).
        // uam rejects std430 on uniform blocks, so promote push constants to
        // readonly SSBOs (std430) at binding kImmediateSsboSlot.
        std::unordered_set<uint32_t> PromotePushConstantsToReadonlySSBO() {
            std::unordered_set<uint32_t> pcVars;
            ir.for_each_typed_id<spirv_cross::SPIRType>([&](uint32_t, spirv_cross::SPIRType& type) {
                if (type.storage == spv::StorageClassPushConstant) {
                    type.storage = spv::StorageClassStorageBuffer;
                }
            });
            ir.for_each_typed_id<spirv_cross::SPIRVariable>([&](uint32_t, spirv_cross::SPIRVariable& var) {
                if (var.storage == spv::StorageClassPushConstant) {
                    var.storage = spv::StorageClassStorageBuffer;
                    set_decoration(var.self, spv::DecorationNonWritable);
                    pcVars.insert(var.self);
                }
            });
            return pcVars;
        }
    };

    std::string glsl;
    try {
        DkCompilerGLSL compiler(spvRes.Get().spirv);
        spirv_cross::CompilerGLSL::Options glslOpts;
        glslOpts.version = 460;
        glslOpts.es = false;
        glslOpts.vulkan_semantics = false;
        glslOpts.separate_shader_objects = true;
        glslOpts.emit_push_constant_as_uniform_buffer = false;
        glslOpts.enable_420pack_extension = true;
        glslOpts.vertex.flip_vert_y = false;
        compiler.set_common_options(glslOpts);

        const auto pcVars = compiler.PromotePushConstantsToReadonlySSBO();
        const uint32_t dummySampId = compiler.build_dummy_sampler_for_combined_images();
        compiler.build_combined_image_samplers();

        const auto resources = compiler.get_shader_resources();

        outRefl = {};
        uint32_t nextUboSlot = 0;
        for (const auto& ubo : resources.uniform_buffers) {
            const uint32_t group = compiler.get_decoration(ubo.id, spv::DecorationDescriptorSet);
            const uint32_t binding = compiler.get_decoration(ubo.id, spv::DecorationBinding);
            if (nextUboSlot >= DK_NUM_UNIFORM_BUFS) {
                outError = "Exceeded max UBO bindings (16)";
                return false;
            }
            const uint32_t dkSlot = nextUboSlot++;
            compiler.unset_decoration(ubo.id, spv::DecorationDescriptorSet);
            compiler.set_decoration(ubo.id, spv::DecorationBinding, dkSlot);
            outRefl.ubos.push_back({dkSlot, group, binding});
        }

        uint32_t nextSsboSlot = 0;
        for (const auto& ssbo : resources.storage_buffers) {
            if (pcVars.count(ssbo.id)) {
                compiler.unset_decoration(ssbo.id, spv::DecorationDescriptorSet);
                compiler.set_decoration(ssbo.id, spv::DecorationBinding, kImmediateSsboSlot);
                outRefl.hasImmediates = true;
                continue;
            }
            const uint32_t group = compiler.get_decoration(ssbo.id, spv::DecorationDescriptorSet);
            const uint32_t binding = compiler.get_decoration(ssbo.id, spv::DecorationBinding);
            if (nextSsboSlot >= kImmediateSsboSlot) {
                outError = "Exceeded max user SSBO bindings (15)";
                return false;
            }
            const uint32_t dkSlot = nextSsboSlot++;
            compiler.unset_decoration(ssbo.id, spv::DecorationDescriptorSet);
            compiler.set_decoration(ssbo.id, spv::DecorationBinding, dkSlot);
            outRefl.ssbos.push_back({dkSlot, group, binding});
        }

        uint32_t nextTexSlot = 0;
        for (const auto& cis : compiler.get_combined_image_samplers()) {
            if (nextTexSlot >= DK_NUM_TEXTURE_BINDINGS) {
                outError = "Exceeded max combined texture bindings (32)";
                return false;
            }
            const uint32_t dkSlot = nextTexSlot++;
            const uint32_t texGroup = compiler.get_decoration(cis.image_id, spv::DecorationDescriptorSet);
            const uint32_t texBinding = compiler.get_decoration(cis.image_id, spv::DecorationBinding);
            const bool isDummy = (dummySampId != 0 && cis.sampler_id == dummySampId);
            const uint32_t sampGroup =
                isDummy ? 0 : compiler.get_decoration(cis.sampler_id, spv::DecorationDescriptorSet);
            const uint32_t sampBinding =
                isDummy ? 0 : compiler.get_decoration(cis.sampler_id, spv::DecorationBinding);

            compiler.unset_decoration(cis.combined_id, spv::DecorationDescriptorSet);
            compiler.set_decoration(cis.combined_id, spv::DecorationBinding, dkSlot);
            outRefl.samplers.push_back({dkSlot, texGroup, texBinding, sampGroup, sampBinding, isDummy});
        }

        glsl = compiler.compile();
    } catch (const std::exception& e) {
        outError = std::string("SPIRV-Cross error: ") + e.what();
        return false;
    }

    // 3. GLSL 460 -> uam DKSH
    const uam::Result uamRes = uam::compile(ToUamStage(stage), glsl.c_str());
    if (!uamRes.ok || uamRes.dksh.empty()) {
        outError = std::string("uam compile failed for ") + entryPoint + ": " + uamRes.log + "\n--- GLSL ---\n" + glsl;
        return false;
    }
    outDksh = uamRes.dksh;
    return true;
}

bool ShaderCompiler::CompileOrGet(const std::string& wgsl, uint64_t wgslHash, const std::string& entryPoint,
                                  DkStage stage, CompiledStage& outStage) {
    const std::string key = MakeCacheKey(wgslHash, entryPoint, stage);

    {
        std::lock_guard<std::mutex> lock(m_stageMapMutex);
        auto it = m_stageCache.find(key);
        if (it != m_stageCache.end()) {
            outStage = it->second;
            return outStage.valid;
        }
    }

    std::vector<uint8_t> dksh;
    StageReflection refl;
    bool loadedFromCache = TryLoadFromDiskCache(key, dksh, refl);

    if (!loadedFromCache) {
        std::string err;
        {
            std::lock_guard<std::mutex> lock(m_compileMutex);
            // Re-check in-memory map in case another thread finished while waiting.
            {
                std::lock_guard<std::mutex> mlock(m_stageMapMutex);
                auto it = m_stageCache.find(key);
                if (it != m_stageCache.end()) {
                    outStage = it->second;
                    return outStage.valid;
                }
            }
            if (!CompileUncached(wgsl, entryPoint, stage, dksh, refl, err)) {
                std::fprintf(stderr, "[deko3d] Shader compile failure (%s): %s\n", key.c_str(), err.c_str());
                return false;
            }
        }
        SaveToDiskCache(key, dksh, refl);
    }

    CompiledStage compiled;
    compiled.reflection = std::move(refl);
    compiled.wgslHash = wgslHash;
    compiled.valid = m_core->UploadShader(dksh, compiled.shader, key.c_str());
    if (!compiled.valid) return false;

    {
        std::lock_guard<std::mutex> lock(m_stageMapMutex);
        auto [it, inserted] = m_stageCache.emplace(key, std::move(compiled));
        outStage = it->second;
    }
    return true;
}

}  // namespace mscharged::dk
