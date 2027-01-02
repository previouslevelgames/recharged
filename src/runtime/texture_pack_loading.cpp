#include "runtime/texture_pack_loading.h"

#include "platform/bc7_encoder.h"
#include "platform/hd_recolour.h"
#include "platform/path.h"
#include "platform/presence_snapshot.h"
#include "platform/session_log.h"
#include "platform/texture_packs.h"
#if defined(__SWITCH__)
#include "platform/switch/nx_init.h"
#endif

#include <SDL3/SDL_cpuinfo.h>
#include <dolphin/gx.h>
#include <aurora/texture.hpp>
#include "gfx/dds_io.hpp"
#include "gfx/png_io.hpp"
#include <xxhash.h>

#include <algorithm>
#include <chrono>
#include <cinttypes>
#include <condition_variable>
#include <deque>
#include <climits>
#include <cstdio>
#include <list>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <thread>
#include <tuple>
#include <vector>

namespace mscharged
{
namespace
{
bool ReadPackFile(void* pack, const char* path, std::vector<std::uint8_t>& out)
{
    return static_cast<const platform::TexturePackFiles*>(pack)->Read(path, out);
}

// Aurora has the packs' uncompressed images (PNG) compressed as they load. One that a draw waits for takes more of the
// processor.
void CompressImage(const std::uint8_t* rgba, std::uint32_t width, std::uint32_t height, std::uint8_t* blocks, bool waiting)
{
    platform::CompressBc7(rgba, width, height, blocks, waiting ? 4 : 1);
}

using KeyFields = std::tuple<std::uint64_t, std::uint64_t, std::uint32_t, std::uint32_t, std::uint32_t, bool>;
KeyFields Fields(const aurora::texture::TextureSourceKey& key)
{
    return {key.textureHash, key.tlutHash, key.width, key.height, key.format, key.hasTlut};
}

// The image that replaces each texture (the first pack's), for the HD
// recolour of Mirror match's away kits.
struct PackImage
{
    const platform::TexturePackFiles* files;
    std::string path;
};

// A texture the game recoloured whose original a pack replaces: Aurora asks
// for its HD image, made from the pack's (ReadRecoloured).
struct RecolourJob
{
    std::string name; // the replacement's file name (the recoloured texture's key)
    PackImage source;
    platform::KitRecolour kit;
    bool mips = false;
    bool synchronous = false; // its first draw waits for it (else Aurora's workers stream it in)
    std::mutex mutex;
    std::condition_variable done;
    std::shared_ptr<const std::vector<std::uint8_t>> made; // kept while within kMadeBudget
    int makers = 0;          // threads making it now
    bool drawMaking = false; // one of them for a draw
    bool failed = false;
};

std::mutex gMutex;
ChargedPresenceSnapshotFunction gPresence = nullptr;             // what the game is doing
std::map<KeyFields, PackImage>* gImages = nullptr;               // the packs' images, never freed
std::map<KeyFields, std::unique_ptr<RecolourJob>>* gJobs = nullptr; // never freed: Aurora's workers read them
// Made images kept for Aurora's next read (again after Aurora evicted it),
// oldest first.
constexpr std::size_t kMadeBudget = 256u << 20;
std::list<RecolourJob*> gMadeOrder;
std::size_t gMadeBytes = 0;

// With gMutex and the job's mutex held.
void KeepMade(RecolourJob* job, std::shared_ptr<const std::vector<std::uint8_t>> made)
{
    gMadeOrder.remove(job);
    gMadeOrder.push_back(job);
    gMadeBytes += made->size();
    if (job->made) gMadeBytes -= job->made->size();
    job->made = std::move(made);
    while (gMadeBytes > kMadeBudget && gMadeOrder.size() > 1)
    {
        RecolourJob* oldest = gMadeOrder.front(); // not `job`, the newest
        gMadeOrder.pop_front();
        std::lock_guard jobLock(oldest->mutex);
        if (oldest->made) gMadeBytes -= oldest->made->size();
        oldest->made.reset();
    }
}

// The pack's image decoded to 8-bit RGBA (its largest level), or false.
bool DecodePackImage(const PackImage& source, platform::RgbaImage& image, std::string& why)
{
    std::vector<std::uint8_t> bytes;
    if (!source.files->Read(source.path, bytes))
    {
        why = "it cannot be read";
        return false;
    }
    const bool png = source.path.size() >= 4
        && (source.path.compare(source.path.size() - 4, 4, ".png") == 0
            || source.path.compare(source.path.size() - 4, 4, ".PNG") == 0);
    const aurora::ArrayRef<std::uint8_t> view(bytes.data(), bytes.size());
    auto texture = png ? aurora::gfx::png::parse_png_bytes(view) : aurora::gfx::dds::parse_dds_bytes(view);
    if (!texture)
    {
        why = "it cannot be decoded";
        return false;
    }
    const bool bgra = texture->format == wgpu::TextureFormat::BGRA8Unorm;
    if (texture->format != wgpu::TextureFormat::RGBA8Unorm && !bgra)
    {
        why = "it is compressed (only uncompressed images are recoloured)";
        return false;
    }
    const std::size_t size = std::size_t(texture->width) * texture->height * 4;
    if (texture->data.size() < size)
    {
        why = "it is incomplete";
        return false;
    }
    image.width = texture->width;
    image.height = texture->height;
    image.rgba.assign(texture->data.data(), texture->data.data() + size);
    if (bgra)
        for (std::size_t i = 0; i < size; i += 4) std::swap(image.rgba[i], image.rgba[i + 2]);
    return true;
}

// The HD image of a recoloured texture, made once (again after it left the
// kept images), or null when it cannot be made. For a draw, which waits for
// it, it is made on every core, even while the background thread is at it on
// one: the first to finish gives the image (both make the same).
std::shared_ptr<const std::vector<std::uint8_t>> Make(RecolourJob* job, bool draw)
{
    {
        std::unique_lock lock(job->mutex);
        // A draw makes its own unless another draw is at it; others wait for whoever is.
        job->done.wait(lock, [&] { return draw ? !job->drawMaking : !job->makers; });
        if (job->failed) return nullptr;
        if (job->made) return job->made;
        ++job->makers;
        if (draw) job->drawMaking = true;
    }
    platform::RgbaImage image;
    std::string why;
    std::shared_ptr<const std::vector<std::uint8_t>> made;
    if (DecodePackImage(job->source, image, why) && platform::RecolourHdImage(job->kit, image, &why, draw ? 0 : 1))
        made = std::make_shared<const std::vector<std::uint8_t>>(platform::EncodeDds(image, job->mips));
    bool first;
    {
        std::lock_guard lock(gMutex);
        std::lock_guard jobLock(job->mutex);
        --job->makers;
        if (draw) job->drawMaking = false;
        first = !job->made && !job->failed;
        if (first)
        {
            job->failed = !made;
            if (made) KeepMade(job, made);
        }
        made = job->made;
    }
    job->done.notify_all();
    if (first && made && !why.empty())
        platform::SessionLogLine("Texture packs: " + job->source.path + " recoloured in HD " + why);
    else if (first && !made)
        platform::SessionLogLine("Texture packs: " + job->source.path + " is not recoloured in HD (" + why
            + "); the game's own recolour is shown");
    return made;
}

// Aurora asks for the HD image: when the texture is first drawn, which waits
// for it (the game's low-resolution recolour is never shown), or on its
// workers while a match is played.
bool ReadRecoloured(void* user, const char* path, std::vector<std::uint8_t>& out)
{
    auto* job = static_cast<RecolourJob*>(user);
    if (job->name != path) return false; // the mip levels are inside the image
    const auto made = Make(job, job->synchronous);
    if (!made) return false;
    out = *made;
    return true;
}

// Images are made soon after the game recolours, on a thread of their own and
// one core (beside the game), so a later first draw finds them made. A draw
// that follows at once (the picture of a menu or loading screen) comes before
// kMakeDelay and makes its image alone, on every core (one streamed in starts
// at once). The thread and its queue live until the process ends.
constexpr auto kMakeDelay = std::chrono::milliseconds(100);
struct MakeQueue
{
    std::mutex mutex;
    std::condition_variable ready;
    std::deque<std::pair<RecolourJob*, std::chrono::steady_clock::time_point>> jobs;
    bool started = false;
};

void MakeSoon(RecolourJob* job)
{
    static auto* queue = new MakeQueue;
    std::lock_guard lock(queue->mutex);
    auto start = std::chrono::steady_clock::now();
    if (job->synchronous) start += kMakeDelay;
    queue->jobs.emplace_back(job, start);
    queue->ready.notify_one();
    if (queue->started) return;
    queue->started = true;
    std::thread([] {
        for (;;)
        {
            std::pair<RecolourJob*, std::chrono::steady_clock::time_point> next;
            {
                std::unique_lock lock(queue->mutex);
                queue->ready.wait(lock, [] { return !queue->jobs.empty(); });
                next = queue->jobs.front();
                queue->jobs.pop_front();
            }
            std::this_thread::sleep_until(next.second);
            Make(next.first, false);
        }
    }).detach();
}

// Whether a match is being played (from its kickoff to its end): textures it
// recolours then (a goal banner, a super ability picture) stream in, as the
// packs' images do, rather than stopping play while they are made.
bool MatchPlayed()
{
    ChargedPresenceSnapshot snapshot{};
    if (!gPresence || !gPresence(&snapshot, sizeof snapshot)) return false;
    // cGame eGameState: kickoff, after a goal, play, overtime.
    return snapshot.game_state == 1 || snapshot.game_state == 2 || snapshot.game_state == 5
        || snapshot.game_state == 6;
}

// The game module recoloured a texture (Mirror match): where a pack replaces
// its original, the pack's image is recoloured alike for the recoloured one.
// Called on the game's thread.
void OnRecoloured(const ChargedRecolouredTexture* texture)
{
    if (!texture || !texture->original || !texture->recoloured || !texture->mask || !texture->original_rgba
        || !texture->width || !texture->height || !texture->bytes)
        return;
    const std::uint64_t before = XXH64(texture->original, texture->bytes, 0);
    const std::uint64_t after = XXH64(texture->recoloured, texture->bytes, 0);
    if (before == after) return;
    const KeyFields original{before, 0, texture->width, texture->height, texture->gx_format, false};
    const KeyFields recoloured{after, 0, texture->width, texture->height, texture->gx_format, false};
    RecolourJob* job = nullptr;
    {
        std::lock_guard lock(gMutex);
        if (!gImages || !gJobs || gJobs->count(recoloured)) return;
        const auto image = gImages->find(original);
        if (image == gImages->end()) return;
        auto made = std::make_unique<RecolourJob>();
        char name[96];
        std::snprintf(name, sizeof name, "tex1_%ux%u_%016" PRIx64 "_%u.dds", texture->width, texture->height, after,
                      texture->gx_format);
        made->name = name;
        made->source = image->second;
        const std::size_t texels = std::size_t(texture->width) * texture->height;
        made->kit.picture = texture->kind == 2;
        made->kit.width = texture->width;
        made->kit.height = texture->height;
        made->kit.mask.assign(texture->mask, texture->mask + texels);
        made->kit.rgba.assign(texture->original_rgba, texture->original_rgba + texels * 4);
        std::copy(texture->to, texture->to + 3, made->kit.to);
        made->mips = texture->levels > 1;
        made->synchronous = !MatchPlayed();
        job = made.get();
        gJobs->emplace(recoloured, std::move(made));
    }
    // Above every pack: no pack has an image of a texture the port makes.
    const auto registration = aurora::texture::register_virtual_replacement(
        job->name, {.read = ReadRecoloured, .userData = job}, {.priority = INT32_MAX, .synchronous = job->synchronous});
    if (!registration.id) return;
    platform::SessionLogLine("Texture packs: " + job->source.path + " recoloured for Mirror match");
    MakeSoon(job);
}

void LoadPacks(const Settings& settings, const std::filesystem::path& config_path, std::string_view game_id)
{
    if (settings.dump_textures)
        platform::SessionLogLine("Texture dumps: on (the game's textures are saved to data/texture_dumps)");
    if (!settings.texture_packs)
    {
        platform::SessionLogLine("Texture packs: off");
        return;
    }
    const auto folder = ResolveTextureFolder(settings, config_path);
    const auto off = platform::SplitPackNames(settings.texture_packs_off);
    auto packs = platform::OrderTexturePacks(platform::FindTexturePacks(folder),
                                             platform::SplitPackNames(settings.texture_pack_order));
    packs.erase(std::remove_if(packs.begin(), packs.end(),
                               [&](const platform::TexturePack& pack) {
                                   return std::find(off.begin(), off.end(), pack.name) != off.end();
                               }),
                packs.end());
    if (packs.empty())
    {
        platform::SessionLogLine("Texture packs: none in " + PathUtf8(folder));
        return;
    }
    // Aurora's texture workers read the packs until the process ends, so
    // they are never freed.
    static auto* loaded = new std::vector<std::unique_ptr<platform::TexturePackFiles>>;
    auto images = std::make_unique<std::map<KeyFields, PackImage>>();
    // For the preload: the menus' and the HUD's images first, which are drawn
    // flat and stand out when they appear late, then the 3D models'.
    std::vector<aurora::texture::ReplacementRegistration> menus, models;
    aurora::texture::set_replacement_compressor(CompressImage);
    std::string summary;
    std::size_t total = 0;
    // The first pack gets the highest priority.
    auto priority = std::int32_t(packs.size());
    for (const auto& pack : packs)
    {
        const auto current = priority--;
        if (!pack.error.empty())
        {
            platform::SessionLogLine("Texture packs: " + pack.name + " skipped: " + pack.error);
            continue;
        }
        std::unique_ptr<platform::TexturePackFiles> files;
        try
        {
            files = std::make_unique<platform::TexturePackFiles>(pack, game_id);
        }
        catch (const std::exception& failure)
        {
            platform::SessionLogLine("Texture packs: " + pack.name + " skipped: " + failure.what());
            continue;
        }
        // Within a pack the first image of a name wins (as in Dolphin).
        std::set<KeyFields> seen;
        std::size_t count = 0;
        std::vector<aurora::texture::ReplacementRegistration> flat, mipmapped;
        for (const auto& image : files->Images())
        {
            const auto slash = image.rfind('/');
            const auto key =
                aurora::texture::parse_replacement_filename(slash == std::string::npos ? image : image.substr(slash + 1));
            if (!key || !seen.insert(Fields(*key)).second) continue;
            const auto registration = aurora::texture::register_virtual_replacement(
                image, {.read = ReadPackFile, .userData = files.get()}, {.priority = current});
            if (!registration.id) continue;
            ++count;
            (platform::IsMipmappedTexture(image) ? mipmapped : flat).push_back(registration);
            // An earlier pack's image of the same texture wins.
            images->emplace(Fields(*key), PackImage{files.get(), image});
        }
        if (!count) continue;
        menus.insert(menus.end(), flat.begin(), flat.end());
        models.insert(models.end(), mipmapped.begin(), mipmapped.end());
        total += count;
        summary += (summary.empty() ? "" : ", ") + pack.name + " (" + std::to_string(count) + ")";
        loaded->push_back(std::move(files));
    }
    platform::SessionLogLine(total ? "Texture packs: " + summary : "Texture packs: no usable images in " + PathUtf8(folder));
    if (!total) return;
    // In the background from the start, so each image shows from its first draw on.
#if defined(__SWITCH__)
    // There it takes minutes rather than seconds: no menu waits for its images meanwhile, they stream in.
    models.insert(models.begin(), menus.begin(), menus.end());
    menus.clear();
    const auto free = charged_switch_free_memory();
    const auto memory = platform::TextureMemoryOnConsole(free);
    const auto budget = memory.preloaded;
    aurora::texture::set_replacement_memory_limit(memory.shown);
    platform::SessionLogLine("Texture packs: showing up to " + std::to_string(memory.shown >> 20) + " MB of images, of "
        + std::to_string(free >> 20) + " MB of free memory");
#else
    const auto budget = platform::TexturePreloadBudget(SDL_GetSystemRAM());
#endif
    platform::SessionLogLine("Texture packs: preloading, with up to " + std::to_string(budget >> 20) + " MB of memory");
    aurora::texture::prefetch_replacements(menus, models, budget);
    std::lock_guard lock(gMutex);
    gImages = images.release();
    gJobs = new std::map<KeyFields, std::unique_ptr<RecolourJob>>;
}
}

void LoadTexturePacks(const Settings& settings, const std::filesystem::path& config_path, std::string_view game_id)
{
    // A pack never stops the game from starting: it plays with its own textures.
    try
    {
        LoadPacks(settings, config_path, game_id);
    }
    catch (const std::exception& failure)
    {
        platform::SessionLogLine(std::string("Texture packs: not loaded: ") + failure.what());
    }
}

ChargedRecolouredTextureHook TexturePackRecolourHook(ChargedPresenceSnapshotFunction presence)
{
    std::lock_guard lock(gMutex);
    gPresence = presence;
    return gImages ? OnRecoloured : nullptr;
}
}
