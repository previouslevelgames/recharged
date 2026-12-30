// GetCurrentThreadStackLimits (the freeze watch) needs Windows 8's API level,
// chosen before any header lets the MinGW CRT pick a lower one.
#if defined(_WIN32) && !defined(_WIN32_WINNT)
#define _WIN32_WINNT 0x0602
#endif
#include "platform/session_log.h"
#include "platform/path.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <csignal>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <exception>
#include <fstream>
#include <mutex>
#include <system_error>
#include <thread>
#include <vector>

#ifdef _WIN32
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <dbghelp.h>
#include <fcntl.h>
#include <io.h>
#else
#include <dlfcn.h>
#include <fcntl.h>
#if defined(__SWITCH__)
#include <switch.h>
#include <sys/iosupport.h>
#include "platform/switch/fatal_report.h"
#else
#include <sys/file.h>
#include <sys/ioctl.h>
#include <sys/utsname.h>
#endif
#include <unistd.h>
#if defined(__APPLE__)
#include <sys/sysctl.h>
#endif
#if __has_include(<execinfo.h>)
#include <execinfo.h>
#define MSCHARGED_HAS_BACKTRACE 1
#endif
#endif

namespace mscharged::platform
{
namespace
{
namespace fs = std::filesystem;

#ifdef _WIN32
int Write(int fd, const void* data, std::size_t size) { return _write(fd, data, unsigned(size)); }
#else
int Write(int fd, const void* data, std::size_t size) { return int(::write(fd, data, size)); }
#endif

// One copied stream: the pipe that replaced stdout or stderr and the console
// it came from.
struct Stream
{
    int pipe_read = -1;
    int console = -1;
    bool line_start = true; // the log's next byte from it begins a line
#ifdef _WIN32
    HANDLE wake = nullptr;                             // set by a Drain
    std::atomic<std::uint64_t> asked{0}, answered{0}; // Drain tickets
#else
    std::atomic<bool> busy{false}; // the reader is copying a chunk right now
#endif
};

struct Log
{
    fs::path path, dump;
    int file = -1;
    std::mutex mutex; // whole chunks, so stdout and stderr lines do not mix
    Stream out, err;
#ifdef _WIN32
    HANDLE answered = nullptr; // set by a reader that answered a ticket
    HANDLE lock = INVALID_HANDLE_VALUE;
#else
    int lock = -1;
#endif
    bool locked = false; // this process writes the log its lock file names
    bool started = false;
} g_log;

// SetSessionLogTimes: every line of the log begins with its local time.
std::atomic<bool> g_times{false};

// "09:12:03.412 ", the local time to the millisecond.
std::string TimeStamp()
{
    const auto now = std::chrono::system_clock::now();
    const std::time_t seconds = std::chrono::system_clock::to_time_t(now);
    const int millis = int(std::chrono::duration_cast<std::chrono::milliseconds>(now.time_since_epoch()).count() % 1000);
    char stamp[32] = "";
    std::tm local{};
#ifdef _WIN32
    if (localtime_s(&local, &seconds) == 0)
#else
    if (localtime_r(&seconds, &local))
#endif
    {
        const std::size_t length = std::strftime(stamp, sizeof stamp, "%H:%M:%S", &local);
        std::snprintf(stamp + length, sizeof stamp - length, ".%03d ", millis);
    }
    return stamp;
}

void WriteLog(const char* data, std::size_t size)
{
    if (g_log.file < 0 || !size) return;
    std::lock_guard lock(g_log.mutex);
    (void)Write(g_log.file, data, size);
}

// Crash handlers cannot take the mutex (the crashing thread may hold it).
void WriteLogUnlocked(const char* data, std::size_t size)
{
    if (g_log.file >= 0) (void)Write(g_log.file, data, size);
}

void Copy(Stream& stream, const char* data, std::size_t size)
{
    if (stream.console >= 0) (void)Write(stream.console, data, size);
    if (!g_times)
    {
        WriteLog(data, size);
        return;
    }
    // Each line the stream begins gets the time.
    std::string text;
    text.reserve(size + 64);
    const std::string stamp = TimeStamp();
    for (std::size_t n = 0; n < size; ++n)
    {
        if (stream.line_start) text += stamp;
        text += data[n];
        stream.line_start = data[n] == '\n';
    }
    WriteLog(text.data(), text.size());
}

#ifdef _WIN32
// Windows serialises the I/O of a synchronous pipe handle: while the reader
// waits in ReadFile, a PeekNamedPipe from another thread waits as well, until
// something is printed again. A Drain that peeked hung the game at its first
// log-only line (1.0.4). So only the reader touches the pipe: it reads what
// is there, otherwise sleeps until a Drain wakes it or the next poll, and
// answers a Drain's ticket once it has found the pipe empty after the ticket
// was drawn.
void Reader(Stream* stream)
{
    const HANDLE pipe = HANDLE(_get_osfhandle(stream->pipe_read));
    char buffer[4096];
    for (;;)
    {
        const std::uint64_t asked = stream->asked;
        DWORD available = 0, got = 0;
        if (!PeekNamedPipe(pipe, nullptr, 0, nullptr, &available, nullptr)) break; // no writers left
        if (!available)
        {
            if (stream->answered.exchange(asked) != asked) SetEvent(g_log.answered);
            WaitForSingleObject(stream->wake, 20);
        }
        else if (ReadFile(pipe, buffer, std::min<DWORD>(available, sizeof buffer), &got, nullptr) && got)
            Copy(*stream, buffer, got);
        else
            break;
    }
    stream->answered = UINT64_MAX; // nothing left for a Drain to wait for
    SetEvent(g_log.answered);
}

// A ticket the reader answers once it has copied everything written so far.
std::uint64_t Ask(Stream& stream)
{
    if (!stream.wake) return 0;
    const std::uint64_t ticket = ++stream.asked;
    SetEvent(stream.wake);
    return ticket;
}

// Waits (up to a second) until the readers have copied what was written.
void Drain()
{
    using Clock = std::chrono::steady_clock;
    const auto deadline = Clock::now() + std::chrono::seconds(1);
    const std::uint64_t out = Ask(g_log.out), err = Ask(g_log.err);
    while (g_log.out.answered < out || g_log.err.answered < err)
    {
        const auto left = std::chrono::duration_cast<std::chrono::milliseconds>(deadline - Clock::now()).count();
        if (left <= 0) return;
        WaitForSingleObject(g_log.answered, DWORD(std::min<long long>(left, 10)));
    }
}
#else
void Reader(Stream* stream)
{
    char buffer[4096];
    for (;;)
    {
        const auto got = ::read(stream->pipe_read, buffer, sizeof buffer);
        if (got <= 0) return;
        stream->busy = true;
        Copy(*stream, buffer, std::size_t(got));
        stream->busy = false;
    }
}

std::size_t Pending(const Stream& stream)
{
    if (stream.pipe_read < 0) return 0;
#if defined(__SWITCH__)
    return 0;
#else
    int available = 0;
    if (ioctl(stream.pipe_read, FIONREAD, &available) != 0) return 0;
    return std::size_t(available);
#endif
}

#if defined(__SWITCH__)
struct SwitchAsyncLog
{
    static constexpr std::size_t kRingSize = 512 * 1024;
    std::mutex mutex;
    std::condition_variable cv;
    char ring[kRingSize]{};
    std::size_t head = 0;
    std::size_t tail = 0;
    std::size_t used = 0;
    bool started = false;
    bool stop = false;
    int fd = -1;
    std::thread writer;
};
SwitchAsyncLog g_async_log;

void AsyncLogEnqueue(const char* ptr, std::size_t len) noexcept
{
    if (!ptr || len == 0) return;
    std::lock_guard<std::mutex> lock(g_async_log.mutex);
    if (len >= SwitchAsyncLog::kRingSize)
    {
        const std::size_t keep = SwitchAsyncLog::kRingSize - 1;
        ptr += len - keep;
        len = keep;
    }
    if (g_async_log.used + len > SwitchAsyncLog::kRingSize)
    {
        const std::size_t drop = (g_async_log.used + len) - SwitchAsyncLog::kRingSize;
        g_async_log.tail = (g_async_log.tail + drop) % SwitchAsyncLog::kRingSize;
        g_async_log.used -= drop;
    }
    const std::size_t first = std::min(len, SwitchAsyncLog::kRingSize - g_async_log.head);
    std::memcpy(g_async_log.ring + g_async_log.head, ptr, first);
    if (len > first)
        std::memcpy(g_async_log.ring, ptr + first, len - first);
    g_async_log.head = (g_async_log.head + len) % SwitchAsyncLog::kRingSize;
    g_async_log.used += len;
    if (g_async_log.used >= 16384)
        g_async_log.cv.notify_one();
}

void FlushSwitchAsyncLog() noexcept
{
    char tmp[16384];
    for (;;)
    {
        std::size_t chunk = 0;
        {
            std::lock_guard<std::mutex> lock(g_async_log.mutex);
            if (g_async_log.used == 0) break;
            chunk = std::min({g_async_log.used, sizeof(tmp), SwitchAsyncLog::kRingSize - g_async_log.tail});
            std::memcpy(tmp, g_async_log.ring + g_async_log.tail, chunk);
            g_async_log.tail = (g_async_log.tail + chunk) % SwitchAsyncLog::kRingSize;
            g_async_log.used -= chunk;
        }
        WriteLog(tmp, chunk);
    }
}

void SwitchAsyncWriterLoop() noexcept
{
    svcSetThreadCoreMask(CUR_THREAD_HANDLE, 2, 0x4u);
    svcSetThreadPriority(CUR_THREAD_HANDLE, 0x3Bu);
    for (;;)
    {
        {
            std::unique_lock<std::mutex> lock(g_async_log.mutex);
            g_async_log.cv.wait_for(lock, std::chrono::milliseconds(250), [] {
                return g_async_log.stop || g_async_log.used >= 16384;
            });
            if (g_async_log.stop && g_async_log.used == 0) break;
        }
        FlushSwitchAsyncLog();
    }
}

int SwitchAsyncOpen(struct _reent*, void*, const char*, int, int) { return 0; }
int SwitchAsyncClose(struct _reent*, void*) { return 0; }
ssize_t SwitchAsyncWrite(struct _reent*, void*, const char* ptr, size_t len)
{
    AsyncLogEnqueue(ptr, len);
    return static_cast<ssize_t>(len);
}

int EnsureSwitchAsyncFd() noexcept
{
    if (g_async_log.started) return g_async_log.fd;
    g_async_log.started = true;
    static devoptab_t dotab = {};
    dotab.name = "asynclog";
    dotab.open_r = SwitchAsyncOpen;
    dotab.close_r = SwitchAsyncClose;
    dotab.write_r = SwitchAsyncWrite;
    if (AddDevice(&dotab) < 0) return -1;
    g_async_log.fd = ::open("asynclog:/log", O_WRONLY);
    if (g_async_log.fd < 0) return -1;
    g_async_log.writer = std::thread(SwitchAsyncWriterLoop);
    g_async_log.writer.detach();
    return g_async_log.fd;
}
#endif

// Waits (up to a second) until the readers have copied what was written.
void Drain()
{
#if defined(__SWITCH__)
    FlushSwitchAsyncLog();
#else
    for (int n = 0; n < 1000; ++n)
    {
        if (!Pending(g_log.out) && !Pending(g_log.err) && !g_log.out.busy && !g_log.err.busy) return;
        usleep(1000);
    }
#endif
}
#endif

// Replaces file descriptor `fd` (1 or 2) by a pipe whose reader copies to
// the original console and the log.
bool Redirect(int fd, Stream& stream)
{
    int ends[2];
#ifdef _WIN32
    if (!g_log.answered) g_log.answered = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    const HANDLE wake = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    if (!g_log.answered || !wake || _pipe(ends, 65536, _O_BINARY) != 0)
    {
        if (wake) CloseHandle(wake);
        return false;
    }
    stream.console = _dup(fd); // -1 without a console
    if (_dup2(ends[1], fd) != 0) { _close(ends[0]); _close(ends[1]); CloseHandle(wake); return false; }
    _close(ends[1]);
    SetStdHandle(fd == 1 ? STD_OUTPUT_HANDLE : STD_ERROR_HANDLE, HANDLE(_get_osfhandle(fd)));
    stream.wake = wake; // a Drain now waits for this stream's reader
#elif defined(__SWITCH__)
    // Horizon has no pipes: route stdout/stderr through an in-RAM ring buffer
    // flushed asynchronously by a low-priority background thread on Core 2.
    (void)ends;
    (void)stream;
    if (g_log.file < 0) return false;
    const int asyncFd = EnsureSwitchAsyncFd();
    return asyncFd >= 0 ? dup2(asyncFd, fd) >= 0 : dup2(g_log.file, fd) >= 0;
#else
    if (pipe(ends) != 0) return false;
    stream.console = dup(fd);
    if (dup2(ends[1], fd) < 0) { close(ends[0]); close(ends[1]); return false; }
    close(ends[1]);
    fcntl(ends[0], F_SETFD, FD_CLOEXEC);
#endif
    stream.pipe_read = ends[0];
    std::thread(Reader, &stream).detach();
    return true;
}

std::string Utf8(const fs::path& path) { return PathUtf8(path); }

std::string Line(const char* format, ...)
{
    char buffer[1024];
    va_list arguments;
    va_start(arguments, format);
    std::vsnprintf(buffer, sizeof buffer, format, arguments);
    va_end(arguments);
    return buffer;
}

void Header(const char* version, int argc, char** argv)
{
    std::string text = Line("=== Recharged %s ===\n", version);
    const std::time_t now = std::time(nullptr);
    char stamp[64] = "";
    if (const std::tm* local = std::localtime(&now)) std::strftime(stamp, sizeof stamp, "%Y-%m-%d %H:%M:%S %z", local);
    text += Line("Started: %s\n", stamp);
    text += "Command line:";
    for (int n = 0; n < argc; ++n) text += std::string(" ") + argv[n];
    text += "\n";
#ifdef _WIN32
    using RtlGetVersionFn = LONG(WINAPI*)(OSVERSIONINFOW*);
    OSVERSIONINFOW os{};
    os.dwOSVersionInfoSize = sizeof os;
    if (const auto get = reinterpret_cast<RtlGetVersionFn>(
            reinterpret_cast<void*>(GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "RtlGetVersion"))))
        get(&os);
    text += Line("OS: Windows %lu.%lu build %lu\n", os.dwMajorVersion, os.dwMinorVersion, os.dwBuildNumber);
    char cpu[256] = "";
    DWORD size = sizeof cpu;
    if (RegGetValueA(HKEY_LOCAL_MACHINE, "HARDWARE\\DESCRIPTION\\System\\CentralProcessor\\0", "ProcessorNameString",
                     RRF_RT_REG_SZ, nullptr, cpu, &size) == ERROR_SUCCESS)
        text += Line("CPU: %s\n", cpu);
#elif defined(__SWITCH__)
    const u32 horizon = hosversionGet();
    text += Line("OS: Horizon %u.%u.%u%s\n", HOSVER_MAJOR(horizon), HOSVER_MINOR(horizon), HOSVER_MICRO(horizon),
                 hosversionIsAtmosphere() ? " (Atmosph\xc3\xa8re)" : "");
#else
    utsname name{};
    if (uname(&name) == 0) text += Line("OS: %s %s %s\n", name.sysname, name.release, name.machine);
#if defined(__APPLE__)
    char product[64] = "", cpu[256] = "";
    std::size_t size = sizeof product;
    if (sysctlbyname("kern.osproductversion", product, &size, nullptr, 0) == 0) text += Line("macOS: %s\n", product);
    size = sizeof cpu;
    if (sysctlbyname("machdep.cpu.brand_string", cpu, &size, nullptr, 0) == 0) text += Line("CPU: %s\n", cpu);
#else
    std::ifstream release("/etc/os-release");
    for (std::string line; std::getline(release, line);)
        if (line.rfind("PRETTY_NAME=", 0) == 0) text += "Distribution: " + line.substr(12) + "\n";
    std::ifstream cpuinfo("/proc/cpuinfo");
    for (std::string line; std::getline(cpuinfo, line);)
        if (line.rfind("model name", 0) == 0)
        {
            text += "CPU:" + line.substr(line.find(':') + 1) + "\n";
            break;
        }
#endif
#endif
    text += Line("Logical CPUs: %d, memory: %d MB\n", SDL_GetNumLogicalCPUCores(), SDL_GetSystemRAM());
    text += "Log: " + Utf8(g_log.path) + "\n\n";
    WriteLog(text.data(), text.size());
}

// --- Crashes -------------------------------------------------------------

std::atomic<bool> g_crashing{false};

void CrashWrite(const char* text)
{
    const std::size_t size = std::strlen(text);
    WriteLogUnlocked(text, size);
    if (g_log.err.console >= 0) (void)Write(g_log.err.console, text, size);
}

#ifdef _WIN32
// "module.dll+0x1234" for a code address.
void Location(DWORD64 address, char* out, std::size_t size)
{
    HMODULE module = nullptr;
    wchar_t wide[MAX_PATH] = L"?";
    if (GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           reinterpret_cast<LPCWSTR>(address), &module))
        GetModuleFileNameW(module, wide, MAX_PATH);
    const wchar_t* base = wcsrchr(wide, L'\\');
    char name[MAX_PATH];
    WideCharToMultiByte(CP_UTF8, 0, base ? base + 1 : wide, -1, name, sizeof name, nullptr, nullptr);
    std::snprintf(out, size, "%s+0x%llx", name,
                  (unsigned long long)(address - reinterpret_cast<DWORD64>(module)));
}

// One frame up the stack `context` describes.
void Unwind(CONTEXT& context)
{
    DWORD64 image = 0;
    if (const auto* function = RtlLookupFunctionEntry(context.Rip, &image, nullptr))
    {
        void* handler_data = nullptr;
        DWORD64 establisher = 0;
        RtlVirtualUnwind(UNW_FLAG_NHANDLER, image, context.Rip, const_cast<PRUNTIME_FUNCTION>(function), &context,
                         &handler_data, &establisher, nullptr);
    }
    else
    {
        // A leaf function: the return address is on top of the stack.
        context.Rip = *reinterpret_cast<DWORD64*>(context.Rsp);
        context.Rsp += 8;
    }
}

void WriteStack(CONTEXT context)
{
    CrashWrite("Call stack:\n");
    // A call to address 0 still has its return address on the stack: the
    // first frame unwinds like a leaf function.
    for (int frame = 0; frame < 64 && (frame == 0 || context.Rip); ++frame)
    {
        char where[MAX_PATH + 32], line[MAX_PATH + 64];
        Location(context.Rip, where, sizeof where);
        std::snprintf(line, sizeof line, "  #%02d %s\n", frame, where);
        CrashWrite(line);
        Unwind(context);
    }
}

void WriteDump(EXCEPTION_POINTERS* info, DWORD thread)
{
    using DumpFn = BOOL(WINAPI*)(HANDLE, DWORD, HANDLE, MINIDUMP_TYPE, PMINIDUMP_EXCEPTION_INFORMATION,
                                 PMINIDUMP_USER_STREAM_INFORMATION, PMINIDUMP_CALLBACK_INFORMATION);
    const HMODULE dbghelp = LoadLibraryW(L"dbghelp.dll");
    const auto dump = dbghelp ? reinterpret_cast<DumpFn>(
        reinterpret_cast<void*>(GetProcAddress(dbghelp, "MiniDumpWriteDump"))) : nullptr;
    if (!dump || g_log.dump.empty()) return;
    const HANDLE file = CreateFileW(g_log.dump.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                                    FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return;
    MINIDUMP_EXCEPTION_INFORMATION exception{thread, info, FALSE};
    // Full memory info: the address-space layout, e.g. what filled the
    // region below 2 GB that the Wii arenas and game DLLs need.
    const auto type = MINIDUMP_TYPE(MiniDumpWithThreadInfo | MiniDumpWithIndirectlyReferencedMemory
                                    | MiniDumpWithUnloadedModules | MiniDumpWithFullMemoryInfo);
    if (dump(GetCurrentProcess(), GetCurrentProcessId(), file, type, info ? &exception : nullptr, nullptr, nullptr))
        CrashWrite(("Minidump: " + Utf8(g_log.dump) + "\n").c_str());
    CloseHandle(file);
}

// A double-clicked game has no console (recharged.exe is a Windows program);
// one started from a terminal shares the terminal's, which keeps the text.
bool OwnConsole()
{
    DWORD processes[2];
    return GetConsoleProcessList(processes, 2) <= 1 && !std::getenv("RECHARGED_NO_DIALOGS")
        && !std::getenv("MSCHARGED_NO_DIALOGS"); // before the rename (#64)
}

void CrashDialog(const char* headline)
{
    if (!OwnConsole()) return;
    std::wstring text = L"Recharged ";
    wchar_t wide[512];
    MultiByteToWideChar(CP_UTF8, 0, headline, -1, wide, 512);
    text += wide;
    text += L"\n\nA report was saved to:\n" + g_log.path.wstring()
        + L"\n\nPlease attach recharged.log (and recharged-crash.dmp, if present) to your bug report.";
    MessageBoxW(nullptr, text.c_str(), L"Recharged", MB_ICONERROR | MB_OK | MB_SETFOREGROUND);
}

const char* ExceptionName(DWORD code)
{
    switch (code)
    {
    case EXCEPTION_ACCESS_VIOLATION: return "access violation";
    case EXCEPTION_STACK_OVERFLOW: return "stack overflow";
    case EXCEPTION_ILLEGAL_INSTRUCTION: return "illegal instruction";
    case EXCEPTION_INT_DIVIDE_BY_ZERO: return "integer division by zero";
    case EXCEPTION_IN_PAGE_ERROR: return "page could not be read";
    case EXCEPTION_PRIV_INSTRUCTION: return "privileged instruction";
    case 0x20474343: return "uncaught C++ exception";
    case 0xE06D7363: return "uncaught C++ exception (MSVC)";
    case 0xC0000409: return "stack buffer overrun";
    case 0xC0000374: return "heap corruption";
    default: return "exception";
    }
}

// A stack overflow leaves the crashing thread only the stack it reserved
// (InstallCrashHandlers): the minidump and the dialog need more and run on a
// thread of their own.
struct DumpJob
{
    EXCEPTION_POINTERS* info;
    DWORD thread;
};

DWORD WINAPI DumpAndTell(void* job)
{
    WriteDump(static_cast<DumpJob*>(job)->info, static_cast<DumpJob*>(job)->thread);
    CrashDialog("crashed.");
    return 0;
}

LONG WINAPI CrashFilter(EXCEPTION_POINTERS* info)
{
    if (g_crashing.exchange(true)) return EXCEPTION_CONTINUE_SEARCH;
    std::fflush(nullptr);
    Drain();
    const auto& record = *info->ExceptionRecord;
    char where[MAX_PATH + 32], line[MAX_PATH + 160];
    Location(DWORD64(record.ExceptionAddress), where, sizeof where);
    std::snprintf(line, sizeof line, "\n*** Crash: %s (0x%08lx) at %s (thread %lu)\n",
                  ExceptionName(record.ExceptionCode), record.ExceptionCode, where, GetCurrentThreadId());
    CrashWrite(line);
    if (record.ExceptionCode == EXCEPTION_ACCESS_VIOLATION && record.NumberParameters >= 2)
    {
        const auto kind = record.ExceptionInformation[0];
        std::snprintf(line, sizeof line, "Access violation %s address 0x%llx\n",
                      kind == 0 ? "reading" : kind == 1 ? "writing" : "executing",
                      (unsigned long long)record.ExceptionInformation[1]);
        CrashWrite(line);
    }
    WriteStack(*info->ContextRecord);
    DumpJob job{info, GetCurrentThreadId()};
    const HANDLE helper = record.ExceptionCode == EXCEPTION_STACK_OVERFLOW
        ? CreateThread(nullptr, 0, DumpAndTell, &job, 0, nullptr) : nullptr;
    if (helper)
    {
        WaitForSingleObject(helper, INFINITE);
        CloseHandle(helper);
    }
    else
        DumpAndTell(&job);
    return EXCEPTION_EXECUTE_HANDLER;
}

void AbortHandler(int)
{
    if (g_crashing.exchange(true)) return;
    std::fflush(nullptr);
    Drain();
    CrashWrite("\n*** Crash: the program aborted\n");
    CONTEXT context{};
    RtlCaptureContext(&context);
    WriteStack(context);
    WriteDump(nullptr, GetCurrentThreadId());
    CrashDialog("stopped unexpectedly.");
}

void InstallCrashHandlers()
{
    // Stack the system keeps free for CrashFilter when the stack overflows;
    // without it the report itself overflows and nothing is written. Game
    // threads reserve the same (ReserveStackForCrashReports in thread.cpp).
    ULONG guarantee = 32 * 1024;
    SetThreadStackGuarantee(&guarantee);
    SetUnhandledExceptionFilter(CrashFilter);
    std::signal(SIGABRT, AbortHandler);
    // No Windows error-reporting or abort() dialog after ours.
    SetErrorMode(GetErrorMode() | SEM_NOGPFAULTERRORBOX);
    _set_abort_behavior(0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);
}
#else
void WriteNumber(char* out, std::size_t size, const char* format, unsigned long long value)
{
    std::snprintf(out, size, format, value);
}

#if defined(__SWITCH__)
// Horizon delivers no signals for crashes: Atmosphère saves a crash report
// (sdmc:/atmosphere/crash_reports) with the place it happened.
void InstallCrashHandlers() {}
#else
void SignalHandler(int number, siginfo_t* info, void*)
{
    if (!g_crashing.exchange(true))
    {
        Drain();
        char line[256];
        std::snprintf(line, sizeof line, "\n*** Crash: signal %d (%s), address %p\n", number, strsignal(number),
                      info ? info->si_addr : nullptr);
        CrashWrite(line);
#ifdef MSCHARGED_HAS_BACKTRACE
        void* frames[64];
        const int count = backtrace(frames, 64);
        CrashWrite("Call stack:\n");
        for (int n = 0; n < count; ++n)
        {
            Dl_info module{};
            const char* name = "?";
            unsigned long long offset = (unsigned long long)frames[n];
            if (dladdr(frames[n], &module) && module.dli_fname)
            {
                name = std::strrchr(module.dli_fname, '/') ? std::strrchr(module.dli_fname, '/') + 1 : module.dli_fname;
                offset = (unsigned long long)((char*)frames[n] - (char*)module.dli_fbase);
            }
            std::snprintf(line, sizeof line, "  #%02d %s+0x%llx %s\n", n, name, offset,
                          module.dli_sname ? module.dli_sname : "");
            CrashWrite(line);
        }
#endif
        CrashWrite(("A report was saved to " + Utf8(g_log.path) + "\n").c_str());
    }
    // SA_RESETHAND restored the default action: end as the signal would.
    raise(number);
}

void InstallCrashHandlers()
{
    static char alternate[64 * 1024];
    stack_t stack{};
    stack.ss_sp = alternate;
    stack.ss_size = sizeof alternate;
    sigaltstack(&stack, nullptr);
    struct sigaction action{};
    action.sa_sigaction = SignalHandler;
    action.sa_flags = SA_SIGINFO | SA_ONSTACK | SA_RESETHAND;
    sigemptyset(&action.sa_mask);
    for (const int number : {SIGSEGV, SIGBUS, SIGILL, SIGFPE, SIGABRT}) sigaction(number, &action, nullptr);
}
#endif
#endif

// --- Freezes ------------------------------------------------------------

// A game that stops finishing frames and is then closed, by the player or by
// Windows ("not responding"), ends without a crash report (#121). The freeze
// watch notes such a stop in the log while it lasts: after 5 s and again
// after 20 s, on Windows with the main thread's call stack each time.
constexpr double kFreezeReports[] = {5, 20};

struct FreezeWatch
{
    std::atomic<std::uint64_t> frames{0};
    std::mutex mutex;
    std::condition_variable wake;
    bool stopped = false;
#ifdef _WIN32
    HANDLE thread = nullptr; // the thread that finishes the frames
    std::uintptr_t stack_low = 0, stack_high = 0;
    std::vector<unsigned char> copy; // room for its whole stack
#endif
};

// Never destroyed: the watcher may still run while the process ends.
FreezeWatch& Watch()
{
    static auto* watch = new FreezeWatch;
    return *watch;
}

#ifdef _WIN32
// The watched thread's return addresses. While it is suspended nothing here
// may take a lock it could hold (heap, loader, log), or a short stop would
// become a freeze: its registers and stack are only copied, and the copy is
// unwound once it runs again.
int FreezeStack(FreezeWatch& watch, DWORD64* frames, int capacity)
{
    CONTEXT context{};
    context.ContextFlags = CONTEXT_CONTROL | CONTEXT_INTEGER;
    std::uintptr_t top = 0;
    std::size_t size = 0;
    if (SuspendThread(watch.thread) == DWORD(-1)) return 0;
    if (GetThreadContext(watch.thread, &context) && context.Rsp >= watch.stack_low && context.Rsp < watch.stack_high)
    {
        top = context.Rsp;
        size = watch.stack_high - top;
        std::memcpy(watch.copy.data(), reinterpret_cast<const void*>(top), size);
    }
    ResumeThread(watch.thread);
    if (!size) return 0;
    // Addresses within the stack (frame pointers, saved registers) now lead
    // into the copy, which has room below the copied part for the whole stack.
    const auto base = reinterpret_cast<std::uintptr_t>(watch.copy.data());
    const auto moved = [&](DWORD64 value) { return value >= top && value < top + size ? value - top + base : value; };
    for (std::size_t offset = 0; offset + 8 <= size; offset += 8)
    {
        DWORD64 value;
        std::memcpy(&value, watch.copy.data() + offset, 8);
        value = moved(value);
        std::memcpy(watch.copy.data() + offset, &value, 8);
    }
    for (DWORD64* value : {&context.Rsp, &context.Rbp, &context.Rbx, &context.Rsi, &context.Rdi, &context.R12,
                           &context.R13, &context.R14, &context.R15})
        *value = moved(*value);
    int count = 0;
    while (count < capacity && context.Rip && context.Rsp >= base && context.Rsp + 8 <= base + size)
    {
        frames[count++] = context.Rip;
        Unwind(context);
    }
    return count;
}
#endif

void ReportFreeze(FreezeWatch& watch, double seconds, std::uint64_t frames)
{
    std::string text = Line("\n*** Freeze: no frame has finished for %.0f s (after frame %llu)", seconds,
                            (unsigned long long)frames);
#ifdef _WIN32
    DWORD64 stack[64];
    const int count = watch.stack_high ? FreezeStack(watch, stack, 64) : 0;
    if (count) text += "\nMain thread's call stack:";
    for (int n = 0; n < count; ++n)
    {
        char where[MAX_PATH + 32];
        Location(stack[n], where, sizeof where);
        text += Line("\n  #%02d %s", n, where);
    }
#else
    (void)watch;
#endif
    SessionLogLine(text);
}

void WatchFreezes(FreezeWatch* watch)
{
    using Clock = std::chrono::steady_clock;
    std::uint64_t seen = watch->frames;
    auto since = Clock::now();
    std::size_t reports = 0;
    std::unique_lock lock(watch->mutex);
    while (!watch->stopped)
    {
        watch->wake.wait_for(lock, std::chrono::milliseconds(250));
        if (watch->stopped || g_crashing) return;
        const auto frames = watch->frames.load(std::memory_order_relaxed);
        const double stalled = std::chrono::duration<double>(Clock::now() - since).count();
        if (frames != seen)
        {
            seen = frames;
            since = Clock::now();
            if (!reports) continue;
            reports = 0;
            lock.unlock();
            SessionLogLine(Line("Freeze over: a frame finished again after %.1f s", stalled));
            lock.lock();
        }
        else if (reports < std::size(kFreezeReports) && stalled >= kFreezeReports[reports])
        {
            ++reports;
            lock.unlock();
            ReportFreeze(*watch, stalled, frames);
            lock.lock();
        }
    }
}

void StartFreezeWatch(FreezeWatch& watch)
{
#ifdef _WIN32
    ULONG_PTR low = 0, high = 0;
    GetCurrentThreadStackLimits(&low, &high);
    if (high > low
        && DuplicateHandle(GetCurrentProcess(), GetCurrentThread(), GetCurrentProcess(), &watch.thread,
                           THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT | THREAD_QUERY_INFORMATION, FALSE, 0))
    {
        try
        {
            watch.copy.assign(std::size_t(high - low), 0);
            watch.stack_low = low;
            watch.stack_high = high;
        }
        catch (const std::bad_alloc&)
        {
        }
    }
#endif
    try { std::thread(WatchFreezes, &watch).detach(); } catch (const std::system_error&) {}
}

void Terminate()
{
    // An exception nobody caught: name it before the abort handler logs the stack.
    std::string text = "\n*** Uncaught exception";
    if (const auto current = std::current_exception())
    {
        try { std::rethrow_exception(current); }
        catch (const std::exception& error) { text += std::string(": ") + error.what(); }
        catch (...) { text += " (not a std::exception)"; }
    }
    text += "\n";
#if defined(__SWITCH__)
    text += SwitchFatalReport() + "\n";
#endif
    std::fputs(text.c_str(), stderr);
    std::fflush(nullptr);
    std::abort();
}

void SDLCALL SdlLog(void*, int category, SDL_LogPriority priority, const char* message)
{
    static const char* const names[] = {"", "trace", "verbose", "debug", "info", "warning", "error", "critical"};
    std::fprintf(stderr, "[%s] [SDL %d] %s\n", priority < SDL_LOG_PRIORITY_COUNT ? names[priority] : "log", category,
                 message);
}

// Each log of a folder has a lock file that its process holds while it
// writes it (released at EndSessionLog, before a restart or the reopened
// launcher takes it). Held: another Recharged writes that log now (a game
// runs, a Watch link opened a second program).
enum class LogLock { Taken, Held, None };

LogLock TakeLogLock(const fs::path& file)
{
#ifdef _WIN32
    // Not inheritable: a program this one starts holds none.
    const HANDLE lock = CreateFileW(file.c_str(), GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
                                    nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (lock == INVALID_HANDLE_VALUE) return LogLock::None;
    OVERLAPPED region{};
    if (LockFileEx(lock, LOCKFILE_EXCLUSIVE_LOCK | LOCKFILE_FAIL_IMMEDIATELY, 0, 1, 0, &region))
    {
        g_log.lock = lock;
        g_log.locked = true;
        return LogLock::Taken;
    }
    const auto error = GetLastError();
    CloseHandle(lock);
    return error == ERROR_LOCK_VIOLATION || error == ERROR_SHARING_VIOLATION ? LogLock::Held : LogLock::None;
#elif defined(__SWITCH__)
    (void)file; // the console runs one program at a time
    return LogLock::None;
#else
    const int lock = ::open(file.c_str(), O_RDWR | O_CREAT | O_CLOEXEC | O_NOFOLLOW, 0600);
    if (lock < 0) return LogLock::None;
    if (flock(lock, LOCK_EX | LOCK_NB) == 0)
    {
        g_log.lock = lock;
        g_log.locked = true;
        return LogLock::Taken;
    }
    const int error = errno;
    ::close(lock);
    return error == EWOULDBLOCK || error == EAGAIN ? LogLock::Held : LogLock::None;
#endif
}

void ReleaseLogLock()
{
    if (!g_log.locked) return;
    g_log.locked = false;
#ifdef _WIN32
    CloseHandle(g_log.lock);
    g_log.lock = INVALID_HANDLE_VALUE;
#elif !defined(__SWITCH__)
    ::close(g_log.lock);
    g_log.lock = -1;
#endif
}

fs::path ChooseDirectory()
{
    const char* chosen = std::getenv("RECHARGED_LOG_DIR");
    if (!chosen) chosen = std::getenv("MSCHARGED_LOG_DIR"); // before the rename (#64)
    if (chosen && *chosen)
        return std::string(chosen) == "off" ? fs::path() : PathFromUtf8(chosen);
    std::error_code error;
    if (const char* base = SDL_GetBasePath())
    {
        const fs::path directory = PlayerFolder(PathFromUtf8(base)) / "logs";
        fs::create_directories(directory, error);
        const auto probe = directory / ".write-test";
        if (!error && std::ofstream(probe).good())
        {
            fs::remove(probe, error);
            return directory;
        }
    }
    if (char* pref = SDL_GetPrefPath("recharged", "recharged"))
    {
        const fs::path directory = PathFromUtf8(pref) / "logs";
        SDL_free(pref);
        return directory;
    }
    return {};
}
} // namespace

void StartSessionLog(const char* version, int argc, char** argv)
{
    if (g_log.started) return;
    g_log.started = true;
    const fs::path directory = ChooseDirectory();
    if (directory.empty()) return;
    std::error_code error;
    fs::create_directories(directory, error);
    // recharged.log, unless another Recharged writes it now: then this one
    // writes recharged.2.log (or .3, .4) and leaves that log as it is.
    int number = 1;
    for (; number <= 4; ++number)
    {
        const std::string suffix = number == 1 ? "" : "." + std::to_string(number);
        if (TakeLogLock(directory / (".recharged" + suffix + ".lock")) != LogLock::Held) break;
    }
    number = std::min(number, 4);
    const std::string suffix = number == 1 ? "" : "." + std::to_string(number);
    g_log.path = directory / ("recharged" + suffix + ".log");
    g_log.dump = directory / ("recharged-crash" + suffix + ".dmp");
    if (number == 1 && fs::exists(g_log.path, error))
        fs::rename(g_log.path, directory / "recharged.previous.log", error);
    fs::remove(g_log.dump, error);
#ifdef _WIN32
    g_log.file = _wopen(g_log.path.c_str(), _O_WRONLY | _O_CREAT | _O_TRUNC | _O_BINARY, 0644);
#else
    g_log.file = ::open(g_log.path.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
#endif
    if (g_log.file < 0)
    {
        std::fprintf(stderr, "Cannot write the log %s\n", Utf8(g_log.path).c_str());
        g_log.path.clear();
        ReleaseLogLock();
        return;
    }
    Header(version, argc, argv);
    if (number > 1)
    {
        const std::string line = "Another Recharged writes recharged.log now: this one writes "
            + Utf8(g_log.path.filename()) + ".\n";
        WriteLog(line.data(), line.size());
    }
    std::fflush(nullptr);
    Redirect(1, g_log.out);
    Redirect(2, g_log.err);
#ifdef _WIN32
    // The C runtime has no line buffering; unbuffered keeps lines in order.
    std::setvbuf(stdout, nullptr, _IONBF, 0);
#else
    std::setvbuf(stdout, nullptr, _IOLBF, BUFSIZ);
    std::setvbuf(stderr, nullptr, _IOLBF, BUFSIZ);
#endif
    SDL_SetLogOutputFunction(SdlLog, nullptr);
    std::set_terminate(Terminate);
    InstallCrashHandlers();
    std::atexit([] {
        std::fflush(nullptr);
        Drain();
        WriteLog("\n=== Session ended ===\n", 23);
    });
}

fs::path SessionLogPath() { return g_log.file >= 0 ? g_log.path : fs::path(); }

void SetSessionLogTimes(bool on) { g_times = on; }

std::string LogTimeStamp() { return TimeStamp(); }

bool SessionLogTimes() { return g_times; }

void SessionLogLine(const std::string& text)
{
    const std::string line = (g_times ? TimeStamp() : std::string()) + text + "\n";
    std::fflush(nullptr);
    Drain();
    WriteLog(line.data(), line.size());
}

void SessionLogText(const char* text)
{
    SessionLogLine(std::string(text));
}

void LogSessionDisplays(SDL_Window* window)
{
    if (g_log.file < 0) return;
    std::string text = Line("Video driver: %s\n", SDL_GetCurrentVideoDriver() ? SDL_GetCurrentVideoDriver() : "none");
    int count = 0;
    SDL_DisplayID* displays = SDL_GetDisplays(&count);
    const SDL_DisplayID primary = SDL_GetPrimaryDisplay();
    for (int n = 0; displays && n < count; ++n)
    {
        SDL_Rect bounds{}, usable{};
        SDL_GetDisplayBounds(displays[n], &bounds);
        SDL_GetDisplayUsableBounds(displays[n], &usable);
        const SDL_DisplayMode* mode = SDL_GetCurrentDisplayMode(displays[n]);
        const char* name = SDL_GetDisplayName(displays[n]);
        text += Line("Display %d%s: %s, %dx%d at %d,%d (usable %dx%d), mode %dx%d @ %.2f Hz, density %.2f, "
                     "content scale %.2f\n",
                     n + 1, displays[n] == primary ? " (primary)" : "", name ? name : "?", bounds.w, bounds.h,
                     bounds.x, bounds.y, usable.w, usable.h, mode ? mode->w : 0, mode ? mode->h : 0,
                     mode ? double(mode->refresh_rate) : 0.0, mode ? double(mode->pixel_density) : 0.0,
                     double(SDL_GetDisplayContentScale(displays[n])));
    }
    SDL_free(displays);
    if (window)
    {
        int w = 0, h = 0, pw = 0, ph = 0, x = 0, y = 0;
        SDL_GetWindowSize(window, &w, &h);
        SDL_GetWindowSizeInPixels(window, &pw, &ph);
        SDL_GetWindowPosition(window, &x, &y);
        const auto flags = SDL_GetWindowFlags(window);
        int display = 0;
        if (const SDL_DisplayID id = SDL_GetDisplayForWindow(window))
        {
            SDL_DisplayID* all = SDL_GetDisplays(&count);
            for (int n = 0; all && n < count; ++n)
                if (all[n] == id) display = n + 1;
            SDL_free(all);
        }
        text += Line("Window: %dx%d (%dx%d pixels) at %d,%d on display %d, %s\n", w, h, pw, ph, x, y, display,
                     flags & SDL_WINDOW_FULLSCREEN ? "fullscreen" : "windowed");
    }
    SessionLogLine(text.substr(0, text.size() - 1));
}

void FrameFinished()
{
    auto& watch = Watch();
    if (watch.frames.fetch_add(1, std::memory_order_relaxed) == 0) StartFreezeWatch(watch);
}

void StopFreezeWatch()
{
    auto& watch = Watch();
    {
        std::lock_guard lock(watch.mutex);
        watch.stopped = true;
    }
    watch.wake.notify_all();
}

void FlushSessionLog()
{
    std::fflush(nullptr);
    Drain();
}

void EndSessionLog(const char* reason)
{
    StopFreezeWatch();
    if (g_log.file < 0) return;
    FlushSessionLog();
    const std::string line = std::string("\n=== Session ended: ") + reason + " ===\n";
    WriteLog(line.data(), line.size());
    // The pipes' read ends close on exec: a restarted program writing to them
    // would end with SIGPIPE. Replacing fds 1 and 2 also ends the readers.
    for (const auto& [fd, stream] : {std::pair<int, Stream*>{1, &g_log.out}, std::pair<int, Stream*>{2, &g_log.err}})
    {
        if (stream->pipe_read < 0) continue;
#ifdef _WIN32
        if (stream->console >= 0 && _dup2(stream->console, fd) == 0)
            SetStdHandle(fd == 1 ? STD_OUTPUT_HANDLE : STD_ERROR_HANDLE, HANDLE(_get_osfhandle(fd)));
#else
        int console = stream->console;
        if (console < 0) console = ::open("/dev/null", O_WRONLY | O_CLOEXEC);
        if (console >= 0) dup2(console, fd);
#endif
    }
    std::lock_guard lock(g_log.mutex);
#ifdef _WIN32
    _close(g_log.file);
#else
    ::close(g_log.file);
#endif
    g_log.file = -1;
    ReleaseLogLock();
}

namespace
{
void ReportEnd(const std::string& message, bool failure)
{
    StopFreezeWatch(); // the box stops the frames
    std::fprintf(stderr, "%s\n", message.c_str());
#if defined(__SWITCH__)
    std::string damaged;
    if (failure) SessionLogLine(SwitchFatalReport(&damaged));
#endif
    FlushSessionLog();
#ifdef _WIN32
    if (!OwnConsole()) return;
    const int size = MultiByteToWideChar(CP_UTF8, 0, message.c_str(), -1, nullptr, 0);
    std::wstring wide(std::size_t(size > 0 ? size : 1), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, message.c_str(), -1, wide.data(), size);
    wide.resize(wcslen(wide.c_str()));
    std::wstring text = failure ? L"The game stopped with an error:\n\n" + wide : wide;
    if (failure && g_log.file >= 0)
        text += L"\n\nDetails are in:\n" + g_log.path.wstring() + L"\n\nPlease attach that file to your bug report.";
    MessageBoxW(nullptr, text.c_str(), L"Recharged",
                (failure ? MB_ICONERROR : MB_ICONINFORMATION) | MB_OK | MB_SETFOREGROUND);
#elif defined(__SWITCH__)
    // Nothing else shows on the console: its error screen does, with the
    // message behind Details.
    std::string details = message;
    if (!damaged.empty())
        details = "The disc image on the SD card is damaged or was changed: " + damaged
            + " does not match its checksums. Copy the image to the card again.\n\n" + details;
    if (failure && g_log.file >= 0)
        details += "\n\nDetails are in " + g_log.path.string() + ". Please attach that file to your bug report.";
    ErrorApplicationConfig error;
    if (R_SUCCEEDED(errorApplicationCreate(&error, failure ? "The game stopped with an error."
                                                         : "The game cannot show this.", details.c_str())))
        errorApplicationShow(&error);
#endif
}
} // namespace

void ReportFatalError(const std::string& message) { ReportEnd(message, true); }
void ReportRefusal(const std::string& message) { ReportEnd(message, false); }
} // namespace mscharged::platform
