// The game's own message says what went wrong, not where, and Horizon leaves no
// core dump. The program's calls to __cxa_throw and DVDConvertPathToEntrynum
// come here (cmake/SwitchProgram.cmake); an error that ends the game logs what
// was kept. tools/symbolize_offsets.py names the offsets from recharged.elf.
#include "platform/switch/fatal_report.h"

#include "platform/wii_disc/disc.h"

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <exception>
#include <iterator>
#include <mutex>
#include <typeinfo>

#include <unwind.h>

// The program's bounds: its first code (libnx's switch_crt0.s) and the end its
// linker script sets. The script's __start__ is an absolute 0, not an address.
extern "C" char _start[], __end__[];

extern "C" [[noreturn]] void __real___cxa_throw(void* thrown, void* type, void (*destroy)(void*));
extern "C" std::int32_t __real_DVDConvertPathToEntrynum(const char* path);

namespace
{
constexpr int kFrames = 32;

struct Throw
{
    const std::type_info* type;
    std::uintptr_t frames[kFrames];
    int count;
};

struct Kept
{
    std::mutex mutex;
    Throw throws[4];   // the newest at (thrown - 1) % 4
    unsigned thrown;
    char files[6][96]; // the newest at (opened - 1) % 6
    unsigned opened;
};
Kept g_kept;

_Unwind_Reason_Code AddFrame(_Unwind_Context* context, void* data)
{
    auto& at = *static_cast<Throw*>(data);
    if (at.count >= kFrames) return _URC_END_OF_STACK;
    at.frames[at.count++] = _Unwind_GetIP(context);
    return _URC_NO_REASON;
}
} // namespace

extern "C" [[noreturn]] void __wrap___cxa_throw(void* thrown, void* type, void (*destroy)(void*))
{
    Throw at{static_cast<const std::type_info*>(type), {}, 0};
    _Unwind_Backtrace(AddFrame, &at);
    {
        const std::lock_guard lock(g_kept.mutex);
        g_kept.throws[g_kept.thrown++ % std::size(g_kept.throws)] = at;
    }
    __real___cxa_throw(thrown, type, destroy);
}

extern "C" std::int32_t __wrap_DVDConvertPathToEntrynum(const char* path)
{
    if (path)
    {
        const std::lock_guard lock(g_kept.mutex);
        auto& file = g_kept.files[g_kept.opened++ % std::size(g_kept.files)];
        std::snprintf(file, sizeof file, "%s", path);
    }
    return __real_DVDConvertPathToEntrynum(path);
}

namespace mscharged::platform
{
namespace
{
std::string KeptText()
{
    const std::lock_guard lock(g_kept.mutex);
    const auto base = reinterpret_cast<std::uintptr_t>(_start), end = reinterpret_cast<std::uintptr_t>(__end__);
    std::string text = "Last disc files:";
    for (unsigned n = 1; n <= std::size(g_kept.files) && n <= g_kept.opened; ++n)
        text += std::string(" ") + g_kept.files[(g_kept.opened - n) % std::size(g_kept.files)];
    for (unsigned n = 1; n <= std::size(g_kept.throws) && n <= g_kept.thrown; ++n)
    {
        const auto& at = g_kept.throws[(g_kept.thrown - n) % std::size(g_kept.throws)];
        text += "\nException " + std::to_string(g_kept.thrown - n + 1) + " (" + (at.type ? at.type->name() : "?") + ") thrown by";
        for (int i = 1; i < at.count; ++i) // the first is this file's own
        {
            if (at.frames[i] < base || at.frames[i] >= end) continue;
            char where[40];
            std::snprintf(where, sizeof where, " recharged.elf+0x%lx",
                          static_cast<unsigned long>(at.frames[i] - base - 1));
            text += where;
        }
    }
    return text;
}
} // namespace

std::string SwitchFatalReport(std::string* damaged)
{
    std::string text = KeptText();
    // After the above: an error in here is not one of the game's.
    try
    {
        const auto check = wii_disc::CheckLastReads();
        if (!check.text.empty()) text += "\n" + check.text;
        if (damaged) *damaged = check.damaged;
    }
    catch (const std::exception& error)
    {
        text += std::string("\nDisc image: not checked (") + error.what() + ")";
    }
    return text;
}
} // namespace mscharged::platform
