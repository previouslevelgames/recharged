#include "platform/gamecube_adapter.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <fstream>
#include <system_error>

#if defined(__linux__)
#include <unistd.h>
#elif defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <setupapi.h>
#endif

#ifndef MSCHARGED_LIBUSB_LIBRARY
#define MSCHARGED_LIBUSB_LIBRARY ""
#endif

namespace mscharged::platform {
namespace {

std::string Lower(std::string text) {
    std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) { return char(std::tolower(c)); });
    return text;
}

#if defined(__linux__)
std::string ReadLine(const std::filesystem::path& path) {
    std::ifstream stream(path);
    std::string line;
    std::getline(stream, line);
    while (!line.empty() && std::isspace(static_cast<unsigned char>(line.back()))) line.pop_back();
    return line;
}
#endif

#if defined(_WIN32)
std::string Narrow(const wchar_t* text) {
    std::string result;
    for (; text && *text; ++text) result += *text < 128 ? char(*text) : '?';
    return result;
}

std::vector<GameCubeAdapter> FindGameCubeAdaptersWindows() {
    std::vector<GameCubeAdapter> adapters;
    HDEVINFO set = SetupDiGetClassDevsW(nullptr, L"USB", nullptr, DIGCF_PRESENT | DIGCF_ALLCLASSES);
    if (set == INVALID_HANDLE_VALUE) return adapters;
    SP_DEVINFO_DATA device{};
    device.cbSize = sizeof(device);
    for (DWORD index = 0; SetupDiEnumDeviceInfo(set, index, &device); ++index) {
        wchar_t ids[1024]{};
        if (!SetupDiGetDeviceRegistryPropertyW(set, &device, SPDRP_HARDWAREID, nullptr,
                                               reinterpret_cast<BYTE*>(ids), sizeof(ids) - sizeof(wchar_t), nullptr))
            continue;
        // A list of IDs, the first one the most exact: USB\VID_057E&PID_0337&REV_0100.
        const std::string id = Lower(Narrow(ids));
        if (id.rfind("usb\\vid_057e&pid_0337", 0) != 0) continue;
        wchar_t service[256]{};
        GameCubeAdapter adapter;
        if (SetupDiGetDeviceRegistryPropertyW(set, &device, SPDRP_SERVICE, nullptr, reinterpret_cast<BYTE*>(service),
                                              sizeof(service) - sizeof(wchar_t), nullptr))
            adapter.where = Narrow(service);
        adapter.blocked = !LibusbDriverService(adapter.where);
        adapters.push_back(std::move(adapter));
    }
    SetupDiDestroyDeviceInfoList(set);
    return adapters;
}
#endif

} // namespace

int GameCubeAdapterState::Blocked() const {
    return int(std::count_if(adapters.begin(), adapters.end(), [](const auto& adapter) { return adapter.blocked; }));
}

std::vector<GameCubeAdapter> FindGameCubeAdaptersLinux(const std::filesystem::path& devices,
                                                       const std::filesystem::path& nodes) {
    std::vector<GameCubeAdapter> adapters;
#if defined(__linux__)
    std::error_code error;
    for (const auto& entry : std::filesystem::directory_iterator(devices, error)) {
        const auto& path = entry.path();
        // Interfaces (1-2:1.0) have no idVendor; devices (1-2, usb1) do.
        if (Lower(ReadLine(path / "idVendor")) != "057e" || Lower(ReadLine(path / "idProduct")) != "0337") continue;
        int bus = 0, device = 0;
        if (std::sscanf(ReadLine(path / "busnum").c_str(), "%d", &bus) != 1 ||
            std::sscanf(ReadLine(path / "devnum").c_str(), "%d", &device) != 1)
            continue;
        char node[16];
        std::snprintf(node, sizeof(node), "%03d/%03d", bus, device);
        GameCubeAdapter adapter;
        adapter.where = (nodes / node).string();
        adapter.blocked = ::access(adapter.where.c_str(), R_OK | W_OK) != 0;
        adapters.push_back(std::move(adapter));
    }
    std::sort(adapters.begin(), adapters.end(), [](const auto& a, const auto& b) { return a.where < b.where; });
#else
    (void)devices;
    (void)nodes;
#endif
    return adapters;
}

bool LibusbDriverService(const std::string& service) {
    // libusb's Windows backend: WinUSB (Zadig's default), libusbK and libusb0.
    // Through the HID driver Windows gives the adapter, libusb writes exactly
    // the bytes it gets, and Windows expects a write as long as the adapter's
    // longest output report: SDL's one-byte start command (0x13) is not
    // expected to get through. Dolphin's setup asks for WinUSB as well.
    const std::string name = Lower(service);
    return name == "winusb" || name == "libusbk" || name == "libusb0";
}

GameCubeAdapterState ProbeGameCubeAdapters() {
    GameCubeAdapterState state;
    state.library = MSCHARGED_LIBUSB_LIBRARY;
#if defined(__linux__)
    state.adapters = FindGameCubeAdaptersLinux("/sys/bus/usb/devices", "/dev/bus/usb");
#elif defined(_WIN32)
    state.adapters = FindGameCubeAdaptersWindows();
#endif
    return state;
}

std::string DescribeGameCubeAdapters(const GameCubeAdapterState& state) {
    if (state.adapters.empty()) return {};
    std::string line = "GameCube adapter (Wii U mode): " + std::to_string(state.adapters.size()) + " plugged in";
    if (state.library.empty())
        return line + ", but this build has no libusb: switch the adapter to PC mode, if it has one";
    for (const auto& adapter : state.adapters) {
        line += "; " + (adapter.where.empty() ? std::string("unknown driver") : adapter.where);
        if (!adapter.blocked) continue;
#if defined(_WIN32)
        line += " (needs the WinUSB driver: docs/SETTINGS.md, GameCube adapters)";
#else
        line += " (no access: udev rule in docs/SETTINGS.md, GameCube adapters)";
#endif
    }
    return line + "; SDL loads " + state.library;
}

} // namespace mscharged::platform
