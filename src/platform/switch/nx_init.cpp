// Process setup and teardown on Horizon, in libnx's hooks around main(),
// adapted from new-coke's Strikers port (CC0).
#include "platform/switch/nx_init.h"
#include "Game/Task/GameTaskState.h"
#include "platform/switch/sqlite_vfs.h"

#include <atomic>
#include <cerrno>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <malloc.h>
#include <mutex>
#include <new>
#include <pthread.h>
#include <string>
#include <sys/iosupport.h>
#include <sys/stat.h>
#include <thread>
#include <unistd.h>
#include <vector>

#include <switch.h>

// Raise libnx's nvservices transfer memory (weak default 8 MiB, ~4000 NvMap handles)
// so large texture/shader pools never hit 0x235C (LibnxNvidiaError_SharedMemoryTooSmall).
extern "C" u32 __nx_nv_transfermem_size = 16u * 1024u * 1024u;
extern "C" void charged_switch_init_fast_alloc(void);

namespace mscharged
{
std::atomic<bool> g_switchFrameLogging{false};
}

namespace
{
int g_nxlink = -1;
bool g_boosted = false;

// Boost mode runs the CPU at 1785 MHz instead of 1020 and slows the GPU.
void SetCpuBoost(bool on)
{
    if (on == g_boosted) return;
    if (R_FAILED(appletSetCpuBoostMode(on ? ApmCpuBoostMode_FastLoad : ApmCpuBoostMode_Normal))) return;
    g_boosted = on;
    std::fprintf(stderr, "CPU boost: %s\n", on ? "on" : "off");
}

// Official Nintendo Switch handheld performance profile: CPU 1020 MHz, GPU 384 MHz, EMC 1331 MHz.
constexpr u32 kHandheldGpu384Config = 0x00020004u;

void ConfigureHandheldGpu384()
{
    if (R_FAILED(apmInitialize()))
    {
        std::fprintf(stderr, "[switch-clock] apmInitialize failed\n");
        return;
    }
    const Result setRc = apmSetPerformanceConfiguration(ApmPerformanceMode_Normal, kHandheldGpu384Config);
    apmExit();
    u32 curCfg = 0;
    const Result getRc = appletGetCurrentPerformanceConfiguration(&curCfg);
    std::fprintf(stderr, "[switch-clock] set 0x%08X rc=0x%X, current=0x%08X rc=0x%X\n",
                 kHandheldGpu384Config, setRc, curCfg, getRc);
}

#include "platform/switch/forwarder_npdm.inc"

std::atomic<int> g_sys_state{0};
std::atomic<unsigned> g_process_mask{0x7};
std::atomic<int> g_system_core{-1};
std::atomic<unsigned> g_strip_mask{0};
std::mutex g_sys_mutex;
std::string g_npdm_status = "not checked";

void ReadSystemCore()
{
    u64 mask = 0;
    if (R_FAILED(svcGetInfo(&mask, InfoType_CoreMask, CUR_PROCESS_HANDLE, 0)) || mask == 0)
        mask = 0x7;
    mask &= 0xFu;
    const int top = (__builtin_popcountll(mask) >= 4) ? (63 - __builtin_clzll(mask)) : -1;
    g_process_mask.store(static_cast<unsigned>(mask), std::memory_order_relaxed);
    g_system_core.store(top, std::memory_order_relaxed);
    g_strip_mask.store(top >= 0 ? (1u << top) : 0u, std::memory_order_relaxed);
    g_sys_state.store(1, std::memory_order_release);
}

void EnsureSystemCore()
{
    if (g_sys_state.load(std::memory_order_acquire) == 0)
    {
        std::lock_guard<std::mutex> lock(g_sys_mutex);
        if (g_sys_state.load(std::memory_order_relaxed) == 0) ReadSystemCore();
    }
}
}

extern "C" int __system_argc;
extern "C" char** __system_argv;
extern "C" void userAppInit(void);

namespace
{


bool SphairaForwarderOfThisNro(u64 program)
{
    if (__system_argc <= 0 || !__system_argv || !__system_argv[0] || !__system_argv[0][0]) return false;
    const std::string path = __system_argv[0];
    const std::string rooted = path.rfind("sdmc:", 0) == 0 ? path.substr(5) : path;
    for (const std::string& p : {std::string("sdmc:") + rooted, rooted})
    {
        const std::string hashed = p + p;
        u64 digest[4] = {};
        sha256CalculateHash(digest, hashed.data(), hashed.size());
        const u64 h = digest[0];
        if (program == (0x0500000000000000ull | (h & 0x00FFFFFFFFFFF000ull)) ||
            program == (0x0100000000000000ull | (h & 0x00FFFFFFFFFFE000ull)))
            return true;
    }
    return false;
}

void EnsureForwarderNpdm()
{
    u64 program = 0;
    if (R_FAILED(svcGetInfo(&program, InfoType_ProgramId, CUR_PROCESS_HANDLE, 0)) ||
        !SphairaForwarderOfThisNro(program))
    {
        char text[128];
        std::snprintf(text, sizeof(text), "not written (running as %016llX)",
                      static_cast<unsigned long long>(program));
        g_npdm_status = text;
        return;
    }
    unsigned char npdm[sizeof(kForwarderNpdm)];
    std::memcpy(npdm, kForwarderNpdm, sizeof(npdm));
    std::memcpy(npdm + kForwarderNpdmAci0 + 0x10, &program, 8);
    std::memcpy(npdm + kForwarderNpdmAcid + 0x210, &program, 8);
    std::memcpy(npdm + kForwarderNpdmAcid + 0x218, &program, 8);
    char dir[96], path[128];
    std::snprintf(dir, sizeof(dir), "sdmc:/atmosphere/contents/%016llX/exefs",
                  static_cast<unsigned long long>(program));
    std::snprintf(path, sizeof(path), "%s/main.npdm", dir);
    if (FILE* f = std::fopen(path, "rb"))
    {
        unsigned char have[sizeof(npdm) + 1];
        const std::size_t n = std::fread(have, 1, sizeof(have), f);
        std::fclose(f);
        if (n == sizeof(npdm) && std::memcmp(have, npdm, sizeof(npdm)) == 0)
        {
            g_npdm_status = std::string("in place: ") + path;
            return;
        }
    }
    char part[96];
    for (const char* sub : {"sdmc:/atmosphere", "sdmc:/atmosphere/contents"}) mkdir(sub, 0777);
    std::snprintf(part, sizeof(part), "sdmc:/atmosphere/contents/%016llX",
                  static_cast<unsigned long long>(program));
    mkdir(part, 0777);
    mkdir(dir, 0777);
    FILE* f = std::fopen(path, "wb");
    const bool ok = f && std::fwrite(npdm, 1, sizeof(npdm), f) == sizeof(npdm);
    if (f) std::fclose(f);
    g_npdm_status = std::string(ok ? "written (relaunch forwarder for 4 cores): " : "write failed: ") + path;
}
}

extern "C" Result __real_svcSetThreadCoreMask(Handle handle, s32 preferred_core, u32 affinity_mask);

extern "C" Result __wrap_svcSetThreadCoreMask(Handle handle, s32 preferred_core, u32 affinity_mask)
{
    EnsureSystemCore();
    const u32 strip = g_strip_mask.load(std::memory_order_relaxed);
    if (strip != 0 && (affinity_mask & strip) != 0 && (affinity_mask & ~strip) != 0)
    {
        affinity_mask &= ~strip;
        if (preferred_core >= 0 && ((strip >> preferred_core) & 1u) != 0) preferred_core = -1;
    }
    return __real_svcSetThreadCoreMask(handle, preferred_core, affinity_mask);
}

namespace
{
// Every socket call that waits holds one of the service's sessions until it is
// done. With libnx's three, a few web requests waiting for their servers would
// hold up the game's own packets.
bool InitializeSockets()
{
    SocketInitConfig config = *socketGetDefaultInitConfig();
    config.num_bsd_sessions = 8;
    return R_SUCCEEDED(socketInitialize(&config)) || R_SUCCEEDED(socketInitializeDefault());
}
}

extern "C" void userAppInit(void)
{
    // Sockets for online and LAN play, and the console output under `nxlink -s`.
    if (InitializeSockets()) g_nxlink = nxlinkStdio();

    // Started from the Album, homebrew gets a few hundred MiB: less than the
    // game and its graphics need.
    const AppletType type = appletGetAppletType();
    if (type != AppletType_Application && type != AppletType_SystemApplication)
    {
        ErrorApplicationConfig error;
        if (R_SUCCEEDED(errorApplicationCreate(&error, "Recharged needs the full memory of title mode.",
                "Recharged cannot run from the Album, which limits homebrew to a few hundred MiB.\n\n"
                "Start it from the HOME Menu instead: hold R while starting any game, then pick "
                "Recharged in the Homebrew Menu.")))
            errorApplicationShow(&error);
        std::exit(1);
    }

    // HOME > Close asks the game to close, as closing its window does on PC.
    appletLockExit();
    charged_switch_init_fast_alloc();
    EnsureSystemCore();
    if (const u32 strip = g_strip_mask.load(std::memory_order_relaxed))
    {
        s32 pref = 0;
        u64 curMask = 0;
        if (R_SUCCEEDED(svcGetThreadCoreMask(&pref, &curMask, CUR_THREAD_HANDLE)) &&
            (curMask & strip) != 0 && (curMask & ~u64(strip)) != 0)
            svcSetThreadCoreMask(CUR_THREAD_HANDLE, -1, static_cast<u32>(curMask));
    }
    EnsureForwarderNpdm();
    std::fprintf(stderr, "[switch-cores] process cores 0x%X, system core %d; forwarder NPDM %s\n",
                 g_process_mask.load(std::memory_order_relaxed),
                 g_system_core.load(std::memory_order_relaxed), g_npdm_status.c_str());
    ConfigureHandheldGpu384();
    if (charged_switch_sqlite_vfs_register() != 0)
        std::fprintf(stderr, "SQLite file layer: registration failed; the shader cache will not be kept\n");
}

extern "C" void charged_switch_end_startup_boost(void)
{
    SetCpuBoost(false);
    u32 curCfg = 0;
    const Result getRc = appletGetCurrentPerformanceConfiguration(&curCfg);
    std::fprintf(stderr, "[switch-clock] post-boost current=0x%08X rc=0x%X\n", curCfg, getRc);
}

extern "C" void charged_switch_follow_loading(unsigned task_state)
{
    (void)task_state;
}

extern "C" void charged_switch_stay_awake(bool on)
{
    appletSetMediaPlaybackState(on);
}

extern "C" char* fake_heap_start; // libnx's heap, all the memory the console gives the program
extern "C" char* fake_heap_end;

extern "C" std::uint64_t charged_switch_free_memory(void)
{
    const auto heap = static_cast<std::uint64_t>(fake_heap_end - fake_heap_start);
    const std::uint64_t used = mallinfo().uordblks;
    return heap > used ? heap - used : 0;
}

extern "C" void userAppExit(void)
{
    SetCpuBoost(false);
    appletUnlockExit();
    if (g_nxlink >= 0) close(g_nxlink);
    socketExit();
}

// Threads that ask for no stack size get 8 MiB: Tint's resolver recurses
// deeply, and libnx's default is far smaller (linked with --wrap=pthread_create).
// Ignore attached handheld Joy-Cons while at least one external controller
// (No1..No8) is connected, matching standard Nintendo Switch behavior.
extern "C" std::size_t __real_hidGetNpadStatesHandheld(HidNpadIdType id, HidNpadHandheldState* states,
    std::size_t count);
extern "C" std::size_t __wrap_hidGetNpadStatesHandheld(HidNpadIdType id, HidNpadHandheldState* states,
    std::size_t count)
{
    for (int i = 0; i < 8; ++i)
    {
        if (hidGetNpadStyleSet(static_cast<HidNpadIdType>(HidNpadIdType_No1 + i)) != 0)
        {
            if (states != nullptr && count > 0) states[0] = {};
            return 0;
        }
    }
    return __real_hidGetNpadStatesHandheld(id, states, count);
}

extern "C" int __real_pthread_create(pthread_t* thread, const pthread_attr_t* attr, void* (*start)(void*),
    void* arg);

extern "C" int __wrap_pthread_create(pthread_t* thread, const pthread_attr_t* attr, void* (*start)(void*),
    void* arg)
{
    pthread_attr_t sized;
    std::size_t size = 0;
    if (attr != nullptr)
    {
        sized = *attr;
        pthread_attr_getstacksize(&sized, &size);
    }
    else
        pthread_attr_init(&sized);
    if (size == 0) pthread_attr_setstacksize(&sized, 8u << 20);
    return __real_pthread_create(thread, &sized, start, arg);
}

// libnx has no thread detach: newlib's pthread_detach fails (ENOSYS), so
// std::thread::detach() throws and the thread object, still joinable, ends the
// program (the freeze watch's did at the game's first frame). A detached
// thread is closed as a join closes it, by the first detach after it ended.
namespace
{
Mutex g_detached_lock;
std::vector<__pthread_t*>* g_detached = nullptr; // never freed: threads may detach while the program exits
}

extern "C" int __syscall_thread_detach(__pthread_t* thread)
{
    // The main thread has no pthread (its pthread_self() is -1).
    if (thread == nullptr || thread == reinterpret_cast<__pthread_t*>(std::intptr_t(-1))) return EINVAL;
    mutexLock(&g_detached_lock);
    int result = 0;
    try
    {
        if (g_detached == nullptr) g_detached = new std::vector<__pthread_t*>;
        auto& threads = *g_detached;
        // libnx's pthread begins with its Thread, whose handle is signalled once it has ended.
        std::size_t kept = 0;
        for (__pthread_t* detached : threads)
        {
            if (R_SUCCEEDED(svcWaitSynchronizationSingle(reinterpret_cast<Thread*>(detached)->handle, 0)))
                __syscall_thread_join(detached);
            else
                threads[kept++] = detached;
        }
        threads.resize(kept);
        threads.push_back(thread);
    }
    catch (const std::bad_alloc&)
    {
        result = ENOMEM;
    }
    mutexUnlock(&g_detached_lock);
    return result;
}

// SDL2's Switch port gives every priority but High (0x2B) Horizon's default
// 0x3B, its audio thread's time-critical one too. That thread mixes little but
// must not wait behind the game's pipeline threads (0x2C, patches/aurora-switch),
// so time-critical becomes High (linked with --wrap=SDL_SYS_SetThreadPriority).
extern "C" int __real_SDL_SYS_SetThreadPriority(int priority);

extern "C" int __wrap_SDL_SYS_SetThreadPriority(int priority)
{
    constexpr int kHigh = 2, kTimeCritical = 3; // SDL2's SDL_ThreadPriority
    EnsureSystemCore();
    if (priority == kTimeCritical && g_system_core.load(std::memory_order_relaxed) == 3)
    {
        if (R_SUCCEEDED(__real_svcSetThreadCoreMask(CUR_THREAD_HANDLE, 3, 0x8u)))
        {
            svcSetThreadPriority(CUR_THREAD_HANDLE, 0x2A);
            return 0;
        }
    }
    return __real_SDL_SYS_SetThreadPriority(priority == kTimeCritical ? kHigh : priority);
}

// Horizon renames only onto a free name; POSIX replaces an existing file. The
// NAND backing, settings and logs write a new file and rename it over the old
// one, as the game's saves do (linked with --wrap=rename). Not atomic here: the
// old file is removed first.
extern "C" int __real_rename(const char* old_path, const char* new_path);

extern "C" int __wrap_rename(const char* old_path, const char* new_path)
{
    if (__real_rename(old_path, new_path) == 0) return 0;
    const int error = errno;
    struct stat source{}, target{};
    if (stat(old_path, &source) != 0 || !S_ISREG(source.st_mode) || stat(new_path, &target) != 0 ||
        !S_ISREG(target.st_mode))
    {
        errno = error;
        return -1;
    }
    if (unlink(new_path) != 0) return -1;
    return __real_rename(old_path, new_path);
}

// The working folder is the .nro's folder on the SD card, which libnx names
// sdmc:/switch/recharged: std::filesystem takes that for a relative path and
// absolute() puts it in front of itself. Without the device name it is the
// same folder on the card, the default device (linked with --wrap=getcwd).
extern "C" char* __real_getcwd(char* buffer, std::size_t size);

extern "C" char* __wrap_getcwd(char* buffer, std::size_t size)
{
    char* folder = __real_getcwd(buffer, size);
    if (folder != nullptr && std::strncmp(folder, "sdmc:/", 6) == 0)
        std::memmove(folder, folder + 5, std::strlen(folder + 5) + 1);
    return folder;
}

// libnx's abort exits without a report; a fault makes Atmosphère write a
// crash report with the place it happened.
extern "C" [[noreturn]] void abort(void)
{
    std::fflush(nullptr);
    *static_cast<volatile int*>(nullptr) = 0;
    for (;;) {}
}
