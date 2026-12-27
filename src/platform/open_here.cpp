#include "platform/open_here.h"

#include "platform/path.h"

#include <chrono>
#include <fstream>
#include <iterator>
#include <string>
#include <system_error>
#include <thread>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#else
#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>
#endif

namespace fs = std::filesystem;

namespace mscharged::platform
{
namespace
{
constexpr const char* kFolder = "open";   // in the data folder
constexpr const char* kLock = "lock";     // held (shared) by those who would take one
constexpr const char* kRequest = "next";  // the file to open: its path, UTF-8
constexpr int kLookEvery = 100;           // milliseconds
constexpr int kPatience[] = {0, 300, 600}; // OpenHere::Order: how long one waits for a better taker

std::int64_t Milliseconds()
{
    return std::chrono::duration_cast<std::chrono::milliseconds>(
               std::chrono::steady_clock::now().time_since_epoch())
        .count();
}
} // namespace

// The lock file, held shared (a taker) or exclusively (is there a taker?).
struct OpenHere::Lock
{
#ifdef _WIN32
    HANDLE file = INVALID_HANDLE_VALUE;
    ~Lock()
    {
        if (file != INVALID_HANDLE_VALUE) CloseHandle(file);
    }
    bool Take(const fs::path& path, bool exclusive)
    {
        file = CreateFileW(path.c_str(), GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                           OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        OVERLAPPED region{};
        return file != INVALID_HANDLE_VALUE
            && LockFileEx(file, LOCKFILE_FAIL_IMMEDIATELY | (exclusive ? LOCKFILE_EXCLUSIVE_LOCK : 0), 0, 1, 0,
                          &region);
    }
#elif defined(__SWITCH__)
    bool Take(const fs::path&, bool) { return false; } // one program at a time
#else
    int file = -1;
    ~Lock()
    {
        if (file >= 0) close(file);
    }
    bool Take(const fs::path& path, bool exclusive)
    {
        file = open(path.c_str(), O_RDWR | O_CREAT | O_CLOEXEC | O_NOFOLLOW, 0600);
        return file >= 0 && flock(file, (exclusive ? LOCK_EX : LOCK_SH) | LOCK_NB) == 0;
    }
#endif
};

OpenHere::OpenHere(const fs::path& data_folder, Order order) : folder_(data_folder / kFolder), order_(order) {}
OpenHere::~OpenHere() = default;

void OpenHere::Accept(bool on)
{
    if (on == bool(lock_)) return;
    lock_.reset();
    seen_ = 0;
    if (!on) return;
    std::error_code error;
    fs::create_directories(folder_, error);
    auto lock = std::make_unique<Lock>();
    // (Someone looks whether a taker is there: the next call has it.)
    if (lock->Take(folder_ / kLock, false)) lock_ = std::move(lock);
}

std::optional<fs::path> OpenHere::Take()
{
    const auto now = Milliseconds();
    if (!lock_ || now - looked_ < kLookEvery) return std::nullopt;
    looked_ = now;
    const fs::path request = folder_ / kRequest;
    std::error_code error;
    if (!fs::exists(request, error))
    {
        seen_ = 0;
        return std::nullopt;
    }
    if (!seen_) seen_ = now;
    if (now - seen_ < kPatience[int(order_)]) return std::nullopt;
    seen_ = 0;
    // Renamed first: of several takers only one gets it.
    const fs::path mine = folder_ / ("taken-" + std::to_string(int(order_)));
    fs::rename(request, mine, error);
    if (error) return std::nullopt;
    std::string path;
    {
        std::ifstream in(mine, std::ios::binary);
        path.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    }
    fs::remove(mine, error);
    if (path.empty() || path.size() > 32768) return std::nullopt;
    return PathFromUtf8(path);
}

bool HandOver(const fs::path& data_folder, const fs::path& file, int wait_ms)
{
    const fs::path folder = data_folder / kFolder;
    std::error_code error;
    if (!fs::exists(folder / kLock, error)) return false;
    {
        OpenHere::Lock lock;
        if (lock.Take(folder / kLock, true)) return false; // nobody would take it
    }
    const fs::path request = folder / kRequest;
    const fs::path fresh = folder / "next.new";
    {
        std::ofstream out(fresh, std::ios::binary | std::ios::trunc);
        out << PathUtf8(fs::absolute(file, error));
        out.close();
        if (!out) return false;
    }
#ifdef _WIN32
    // Its window may come to the front: this program has the player's click.
    AllowSetForegroundWindow(ASFW_ANY);
#endif
    fs::rename(fresh, request, error);
    if (error) return false;
    for (const auto until = Milliseconds() + wait_ms; Milliseconds() < until;)
    {
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
        if (!fs::exists(request, error)) return true;
    }
    // Not taken after all: gone, unless it is being taken right now.
    return !fs::remove(request, error);
}
} // namespace mscharged::platform
