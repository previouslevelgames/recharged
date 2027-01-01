// The host's menus show the images of texture packs (aurora_imgui_texture_replacement). They look them up on the main
// thread, with or without a frame being recorded, and the first lookup may upload the image itself (issue #248). An image
// prefetched in several parts is unpacked with the idle texture workers' help (issue #252). Images share a limited
// memory without dropping one that is drawn, and are compressed as they load.
#include "gfx/dds_io.hpp"
#include "gfx/texture_replacement.hpp"
#include "gx/texture.hpp"
#include "platform/bc7_encoder.h"
#include "webgpu/gpu.hpp"
#include <aurora/aurora.h>
#include <aurora/gfx.hpp>
#include <aurora/imgui.h>
#include <aurora/texture.hpp>
#include <dolphin/gx.h>
#include <dolphin/os.h>
#include <dolphin/vi.h>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

namespace {
unsigned checks = 0;
std::atomic_uint logErrors{};
std::atomic_uint prefetches{}; // finished ones
void Require(bool yes, const char* message) {
  ++checks;
  if (!yes) throw std::runtime_error(message);
}
void Log(AuroraLogLevel level, const char* module, const char* text, unsigned size) {
  if (level >= LOG_ERROR) ++logErrors;
  if (std::string_view(text, size).find("prefetched ") != std::string_view::npos) ++prefetches;
  if (level < LOG_WARNING) return;
  std::cerr << '[' << module << "] " << std::string_view(text, size) << '\n';
}
std::string Utf8(const std::filesystem::path& path) {
  const auto text = path.u8string();
  return {reinterpret_cast<const char*>(text.data()), text.size()};
}

// A 16x16 PNG of one colour: 32, 200, 96.
constexpr std::array<uint8_t, 82> kPng{
    0x89, 0x50, 0x4e, 0x47, 0x0d, 0x0a, 0x1a, 0x0a, 0x00, 0x00, 0x00, 0x0d, 0x49, 0x48, 0x44, 0x52, 0x00,
    0x00, 0x00, 0x10, 0x00, 0x00, 0x00, 0x10, 0x08, 0x06, 0x00, 0x00, 0x00, 0x1f, 0xf3, 0xff, 0x61, 0x00,
    0x00, 0x00, 0x19, 0x49, 0x44, 0x41, 0x54, 0x78, 0xda, 0x63, 0x50, 0x38, 0x91, 0xf0, 0x9f, 0x12, 0xcc,
    0x30, 0x6a, 0xc0, 0xa8, 0x01, 0xa3, 0x06, 0x0c, 0x17, 0x03, 0x00, 0x66, 0xe1, 0x47, 0x1f, 0x42, 0x6f,
    0x34, 0xb7, 0x00, 0x00, 0x00, 0x00, 0x49, 0x45, 0x4e, 0x44, 0xae, 0x42, 0x60, 0x82};
constexpr uint32_t kTexel = 32u | 200u << 8 | 96u << 16 | 255u << 24;
bool ReadPng(void*, const char* path, std::vector<uint8_t>& bytes) {
  if (std::string_view(path).find("_mip") != std::string_view::npos) return false;
  bytes.assign(kPng.begin(), kPng.end());
  return true;
}

// 512x512, decoded 1 MiB, which prefetching keeps in two parts: the same colour in the corners and noise between, which
// takes long enough to unpack for the workers to join in.
bool ReadLargeDds(void*, const char* path, std::vector<uint8_t>& bytes) {
  if (std::string_view(path).find("_mip") != std::string_view::npos) return false;
  static const auto file = [] {
    std::vector<uint32_t> pixels(512 * 512, kTexel);
    for (uint32_t i = 1; i + 1 < pixels.size(); ++i) pixels[i] = i * 2654435761u >> 20;
    return aurora::gfx::dds::encode_rgba8_dds(
        512, 512, {reinterpret_cast<const uint8_t*>(pixels.data()), pixels.size() * sizeof(uint32_t)});
  }();
  bytes.assign(file.data(), file.data() + file.size());
  return true;
}

// A square image with its mip levels as files of their own, each level a gradient about a colour of its own.
uint32_t LevelTexel(uint32_t level, uint32_t x, uint32_t y) {
  return (20 + level * 24 + x / 8) | (230 - level * 24 - y / 8) << 8 | (level * 16) << 16 | 255u << 24;
}
bool ReadLevels(void* user, const char* path, std::vector<uint8_t>& bytes) {
  const std::string_view name(path);
  const auto mip = name.find("_mip");
  const uint32_t level = mip == std::string_view::npos ? 0 : std::atoi(path + mip + 4);
  const uint32_t size = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(user)) >> level;
  if (size == 0) return false;
  std::vector<uint32_t> pixels(size * size);
  for (uint32_t i = 0; i != pixels.size(); ++i) pixels[i] = LevelTexel(level, i % size, i / size);
  const auto file =
      aurora::gfx::dds::encode_rgba8_dds(size, size, {reinterpret_cast<const uint8_t*>(pixels.data()), pixels.size() * 4});
  bytes.assign(file.data(), file.data() + file.size());
  return true;
}

// Pack textures can only be sampled, so a shader reads the texel back.
uint32_t ReadTexel(const wgpu::TextureView& view, uint32_t x, uint32_t y, uint32_t level = 0) {
  using namespace aurora::webgpu;
  const std::string code = "@group(0) @binding(0) var image: texture_2d<f32>;\n"
                           "@group(0) @binding(1) var<storage, read_write> texel: u32;\n"
                           "@compute @workgroup_size(1) fn main() { texel = pack4x8unorm(textureLoad(image, vec2u(" +
                           std::to_string(x) + ", " + std::to_string(y) + "), " + std::to_string(level) +
                           ")); }\n";
  const wgpu::ShaderSourceWGSL source{wgpu::ShaderSourceWGSL::Init{.code = code.c_str()}};
  const wgpu::ShaderModuleDescriptor moduleDescriptor{.nextInChain = &source};
  const wgpu::ComputePipelineDescriptor pipelineDescriptor{
      .compute = {.module = g_device.CreateShaderModule(&moduleDescriptor), .entryPoint = "main"}};
  const auto pipeline = g_device.CreateComputePipeline(&pipelineDescriptor);
  const wgpu::BufferDescriptor storageDescriptor{
      .usage = wgpu::BufferUsage::Storage | wgpu::BufferUsage::CopySrc, .size = 4};
  const wgpu::BufferDescriptor readDescriptor{.usage = wgpu::BufferUsage::MapRead | wgpu::BufferUsage::CopyDst,
                                              .size = 4};
  const auto storage = g_device.CreateBuffer(&storageDescriptor);
  const auto read = g_device.CreateBuffer(&readDescriptor);
  const std::array entries{wgpu::BindGroupEntry{.binding = 0, .textureView = view},
                           wgpu::BindGroupEntry{.binding = 1, .buffer = storage, .size = 4}};
  const wgpu::BindGroupDescriptor groupDescriptor{
      .layout = pipeline.GetBindGroupLayout(0), .entryCount = entries.size(), .entries = entries.data()};
  const auto encoder = g_device.CreateCommandEncoder();
  const auto pass = encoder.BeginComputePass();
  pass.SetPipeline(pipeline);
  pass.SetBindGroup(0, g_device.CreateBindGroup(&groupDescriptor));
  pass.DispatchWorkgroups(1);
  pass.End();
  encoder.CopyBufferToBuffer(storage, 0, read, 0, 4);
  const auto commands = encoder.Finish();
  g_queue.Submit(1, &commands);
  auto status = wgpu::MapAsyncStatus::Error;
  const auto future = read.MapAsync(wgpu::MapMode::Read, 0, 4, wgpu::CallbackMode::WaitAnyOnly,
                                    [&](wgpu::MapAsyncStatus value, wgpu::StringView) { status = value; });
  Require(g_instance.WaitAny(future, 5'000'000'000) == wgpu::WaitStatus::Success &&
              status == wgpu::MapAsyncStatus::Success,
          "Texel readback failed");
  return *static_cast<const uint32_t*>(read.GetConstMappedRange());
}

struct Picture {
  alignas(32) std::array<u8, 256> data{};
  GXTexObj object{};
  aurora::texture::ReplacementRegistration registration;

  // Its image: 16x16, `large` (512x512), or with mip levels from `levels` down.
  explicit Picture(u8 seed, bool synchronous = false, bool large = false, uint32_t levels = 0) {
    data.fill(seed);
    GXInitTexObj(&object, data.data(), 8, 8, GX_TF_RGBA8, GX_CLAMP, GX_CLAMP, GX_FALSE);
    // The name a pack's file for this texture has (as a DDS file).
    const std::filesystem::path name =
        aurora::gfx::texture_replacement::build_texture_replacement_name(reinterpret_cast<const GXTexObj_&>(object));
    registration = aurora::texture::register_virtual_replacement(
        name.stem().string() + (large || levels != 0 ? ".dds" : ".png"),
        {.read = levels != 0 ? ReadLevels : large ? ReadLargeDds : ReadPng,
         .userData = reinterpret_cast<void*>(static_cast<uintptr_t>(levels))},
        {.synchronous = synchronous});
    Require(registration.id != 0, "The fixture's image was not registered");
  }
};

wgpu::TextureView Lookup(const Picture& picture, uint32_t size = 16) {
  uint32_t width = 0, height = 0;
  const auto texture = aurora_imgui_texture_replacement(&picture.object, nullptr, &width, &height);
  Require(texture != 0 && width == size && height == size, "The menu got no image of the pack");
  return reinterpret_cast<WGPUTextureView>(texture);
}

void Checks() {
  Picture loadedBetweenFrames{1, true}, loadedInFrame{2, true}, aheadBetweenFrames{3}, aheadInFrame{4};
  const std::array ahead{aheadBetweenFrames.registration, aheadInFrame.registration};
  aurora::texture::prefetch_replacements(ahead, {}, 1 << 20);

  // No frame is being recorded here: this is where opening the menu crashed.
  std::vector<wgpu::TextureView> textures{Lookup(loadedBetweenFrames), Lookup(aheadBetweenFrames)};

  aurora_update();
  Require(aurora_begin_frame(), "Fixture frame unavailable");
  textures.push_back(Lookup(loadedInFrame));
  textures.push_back(Lookup(aheadInFrame));
  aurora_end_frame_no_present();
  aurora::gfx::synchronize();

  for (const auto& texture : textures) {
    Require(ReadTexel(texture, 0, 0) == kTexel &&
                ReadTexel(texture, 15, 15) == kTexel,
            "The image of the pack did not reach the GPU");
  }
}

// A lookup has the idle workers unpack parts of the image too. One that wakes as the last part is taken finds nothing
// to do: it took a job from its empty queue and crashed (#252). Rarely, so many lookups in a row, with many workers; a
// busy machine can still miss it.
void WorkersHelp() {
  constexpr unsigned kRounds = 40;
  for (unsigned round = 0; round != kRounds; ++round) {
    std::vector<std::unique_ptr<Picture>> pictures;
    std::vector<aurora::texture::ReplacementRegistration> ahead;
    for (u8 seed = 0; seed != 16; ++seed) {
      pictures.push_back(std::make_unique<Picture>(static_cast<u8>(16 + seed), false, true));
      ahead.push_back(pictures.back()->registration);
    }
    const unsigned before = prefetches;
    aurora::texture::prefetch_replacements(ahead, {}, 64 << 20);
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(20);
    while (prefetches == before && std::chrono::steady_clock::now() < deadline) {
      std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    Require(prefetches != before, "The images were not prefetched");
    wgpu::TextureView last;
    for (const auto& picture : pictures) last = Lookup(*picture, 512);
    aurora::gfx::synchronize();
    if (round + 1 == kRounds) {
      Require(ReadTexel(last, 0, 0) == kTexel && ReadTexel(last, 511, 511) == kTexel,
              "The image unpacked with the workers is wrong");
    }
    for (const auto& picture : pictures) aurora::texture::unregister_replacement(picture->registration);
  }
}

// Draws the pictures for some frames and returns the width of what each showed in the last one: its image of the pack
// (512), that one's thumbnail (64) or the original (8). `changes` counts the pictures whose width changed on the way.
using Widths = std::vector<uint32_t>;
Widths Draw(const std::vector<Picture*>& pictures, unsigned frames, unsigned* changes = nullptr) {
  Widths shown;
  for (unsigned frame = 0; frame != frames; ++frame) {
    aurora_update();
    Require(aurora_begin_frame(), "Fixture frame unavailable");
    Widths now;
    for (auto* picture : pictures) {
      const auto texture =
          aurora::gx::texture::resolve_static_texture(reinterpret_cast<const GXTexObj_&>(picture->object));
      now.push_back(texture ? texture->size.width : 0);
    }
    aurora_end_frame_no_present();
    for (size_t i = 0; changes != nullptr && i != shown.size(); ++i) *changes += shown[i] != now[i];
    shown = std::move(now);
  }
  aurora::gfx::synchronize();
  return shown;
}

// Images of 1 MiB with room for three: those drawn keep it however many others are, and one that is no longer drawn
// gives it to the next.
void LimitedMemory() {
  aurora::texture::clear_replacements();
  aurora::texture::set_replacement_memory_limit((3 << 20) + (1 << 19));
  std::vector<std::unique_ptr<Picture>> pictures;
  for (u8 seed = 0; seed != 5; ++seed) {
    pictures.push_back(std::make_unique<Picture>(static_cast<u8>(64 + seed), true, true));
  }
  const auto pick = [&](std::initializer_list<int> indices) {
    std::vector<Picture*> picked;
    for (const int i : indices) picked.push_back(pictures[i].get());
    return picked;
  };
  unsigned changes = 0;
  Require(Draw(pick({0, 1, 2, 3, 4}), 700, &changes) == Widths{512, 512, 512, 8, 8} && changes == 0,
          "Images that are drawn were dropped for others");
  Require(Draw(pick({1, 2, 3, 4}), 100, &changes) == Widths{512, 512, 8, 8} && changes == 0,
          "An image was dropped as soon as it was not drawn");
  Require(Draw(pick({1, 2, 3, 4}), 300, &changes) == Widths{512, 512, 512, 8} && changes == 1,
          "An image that is no longer drawn did not make room for one that waits");
  Require(Draw(pick({0, 1, 2, 3, 4}), 100) == Widths{8, 512, 512, 512, 8}, "A dropped image came back without room");

  // One that streams in: without room the original stays, not the thumbnail shown while it loads.
  Picture streamed{80, false, true};
  Draw({&streamed}, 1);
  Require(aurora::gfx::texture_replacement::testing::wait_for_completions(streamed.registration.id, 1, 10'000),
          "The streamed image was not loaded");
  Require(Draw(pick({1, 2, 3}), 31) == Widths{512, 512, 512} && Draw({&streamed}, 60) == Widths{8},
          "An image that streamed in without room is shown");

  aurora::texture::set_replacement_memory_limit(64 << 20);
  auto all = pick({0, 1, 2, 3, 4});
  all.push_back(&streamed);
  const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(20);
  const Widths whole(all.size(), 512);
  Widths shown;
  while ((shown = Draw(all, 31)) != whole && std::chrono::steady_clock::now() < deadline) {
  }
  Require(shown == whole, "Images that waited did not load once there was room");
}

// Images that are not compressed in their file are compressed as they load, and so more of them fit.
void Compressed() {
  aurora::texture::clear_replacements();
  aurora::texture::set_replacement_compressor(
      [](const uint8_t* rgba, uint32_t width, uint32_t height, uint8_t* blocks, bool waiting) {
        mscharged::platform::CompressBc7(rgba, width, height, blocks, waiting ? 4 : 1);
      });
  const auto show = [](const Picture& picture) {
    aurora_update();
    Require(aurora_begin_frame(), "Fixture frame unavailable");
    auto texture = aurora::gx::texture::resolve_static_texture(reinterpret_cast<const GXTexObj_&>(picture.object));
    aurora_end_frame_no_present();
    aurora::gfx::synchronize();
    Require(texture != nullptr, "The draw has no texture");
    return texture;
  };
  const auto near = [](uint32_t a, uint32_t b) {
    for (int shift = 0; shift != 32; shift += 8) {
      if (std::abs(static_cast<int>(a >> shift & 255) - static_cast<int>(b >> shift & 255)) > 2) return false;
    }
    return true;
  };
  // Of 256, compressed with its 9 levels; of 250, no whole blocks; of 64, small.
  struct Case {
    uint32_t size;
    bool compressed;
  };
  u8 seed = 96;
  for (const bool ahead : {false, true}) {
    for (const auto& [size, compressed] : {Case{256, true}, Case{250, false}, Case{64, false}}) {
      Picture picture{seed++, !ahead, false, size};
      if (ahead) {
        const unsigned before = prefetches;
        aurora::texture::prefetch_replacements({&picture.registration, 1}, {}, 64 << 20);
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(20);
        while (prefetches == before && std::chrono::steady_clock::now() < deadline) {
          std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        Require(prefetches != before, "The image was not prefetched");
      }
      const auto texture = show(picture);
      const uint32_t levels = size == 64 ? 7 : size == 256 ? 9 : 8;
      Require(texture->size.width == size && texture->mipCount == levels, "The image or its levels are missing");
      Require(texture->format ==
                  (compressed ? wgpu::TextureFormat::BC7RGBAUnorm : wgpu::TextureFormat::RGBA8Unorm),
              compressed ? "A large image was not compressed" : "An image that should stay as it is was compressed");
      for (uint32_t level = 0; level != levels; ++level) {
        const uint32_t last = (size >> level) - 1;
        Require(near(ReadTexel(texture->sampleTextureView, 0, 0, level), LevelTexel(level, 0, 0)) &&
                    near(ReadTexel(texture->sampleTextureView, last, last / 2, level), LevelTexel(level, last, last / 2)),
                "A level of the image has the wrong colours");
      }
      aurora::texture::unregister_replacement(picture.registration);
    }
  }

  // Five images of 1 MiB where three fit uncompressed.
  aurora::texture::set_replacement_memory_limit((3 << 20) + (1 << 19));
  std::vector<std::unique_ptr<Picture>> pictures;
  std::vector<Picture*> all;
  for (u8 i = 0; i != 5; ++i) {
    pictures.push_back(std::make_unique<Picture>(static_cast<u8>(112 + i), true, true));
    all.push_back(pictures.back().get());
  }
  Require(Draw(all, 31) == Widths(5, 512), "Compressed images do not fit where uncompressed ones would not");
  aurora::texture::set_replacement_compressor(nullptr);
}
} // namespace

int main(int argc, char** argv) {
  bool live = false;
  try {
#if defined(_WIN32)
    AuroraBackend backend = BACKEND_D3D12;
#elif defined(__APPLE__)
    AuroraBackend backend = BACKEND_METAL;
#else
    AuroraBackend backend = BACKEND_VULKAN;
#endif
    for (int i = 1; i < argc; ++i) {
      const std::string_view arg = argv[i], name = i + 1 < argc ? argv[i + 1] : "";
      if (arg != "--backend") throw std::runtime_error("Usage: host_texture_replacement_gpu_tests [--backend NAME]");
      if (name == "vulkan") backend = BACKEND_VULKAN;
      else if (name == "dx12") backend = BACKEND_D3D12;
      else if (name == "metal") backend = BACKEND_METAL;
      else throw std::runtime_error("Unknown backend");
      ++i;
    }
    const auto directory =
        std::filesystem::temp_directory_path() /
        ("charged-host-texture-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    std::filesystem::create_directories(directory);
    const auto path = Utf8(directory);
    AuroraConfig config{};
    config.appName = "Charged host texture replacement test";
    config.userPath = config.cachePath = config.resourcesPath = path.c_str();
    config.desiredBackend = backend;
    config.msaa = 1;
    config.windowWidth = 320;
    config.windowHeight = 240;
    config.windowPosX = config.windowPosY = -1;
    config.enableBackendValidation = true;
    config.mem1Size = MEM1_DEFAULT_SIZE;
    config.logCallback = Log;
    config.logLevel = LOG_INFO;
    const auto host = aurora_initialize(argc, argv, &config);
    live = true;
    Require(host.window && host.backend == backend, "Requested GPU backend unavailable");
    OSInit();
    VIInit();
    VIConfigure(&GXNtsc480IntDf);
    alignas(32) static std::array<u8, 65536> fifo{};
    GXInit(fifo.data(), fifo.size());
    aurora::gfx::texture_replacement::testing::set_worker_count(16);
    Checks();
    WorkersHelp();
    LimitedMemory();
    Compressed();
    aurora::texture::clear_replacements();
    aurora_shutdown();
    live = false;
    std::filesystem::remove_all(directory);
    Require(logErrors == 0, "The GPU reported an error");
    std::cout << "Host texture replacement GPU passed: " << checks << " checks\n";
    return 0;
  } catch (const std::exception& error) {
    std::cerr << "Host texture replacement GPU failure: " << error.what() << '\n';
    if (live) aurora_shutdown();
    return 1;
  }
}
