// GameCube adapters in Wii U mode: the Linux probe on a made-up sysfs tree and
// device nodes, the Windows driver rule and the log line.
#include "platform/gamecube_adapter.h"

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string>

#if defined(__linux__)
#include <unistd.h>
#endif

using namespace mscharged::platform;
namespace fs = std::filesystem;

namespace {
void Require(bool condition, const std::string& message) {
    if (!condition) throw std::runtime_error(message);
}

void Write(const fs::path& path, const std::string& text) {
    fs::create_directories(path.parent_path());
    std::ofstream(path) << text;
}

// One USB device folder as the kernel writes it (values end with a newline).
void Device(const fs::path& devices, const std::string& name, const std::string& vendor, const std::string& product,
            int bus, int device) {
    Write(devices / name / "idVendor", vendor + "\n");
    Write(devices / name / "idProduct", product + "\n");
    Write(devices / name / "busnum", std::to_string(bus) + "\n");
    Write(devices / name / "devnum", std::to_string(device) + "\n");
}

void LinuxProbe(const fs::path& root) {
#if defined(__linux__)
    const fs::path devices = root / "sys/bus/usb/devices";
    const fs::path nodes = root / "dev/bus/usb";
    fs::remove_all(root);
    Require(FindGameCubeAdaptersLinux(devices, nodes).empty(), "No sysfs folder lists no adapter");

    Device(devices, "usb1", "1d6b", "0002", 1, 1);   // a root hub
    Device(devices, "1-3", "057e", "0306", 1, 2);    // another Nintendo device
    Device(devices, "1-4", "057E", "0337", 1, 4);    // the adapter (upper-case hex is accepted)
    Write(devices / "1-4:1.0/bInterfaceClass", "03\n"); // its interface: no idVendor
    Device(devices, "3-1.2", "057e", "0337", 3, 17); // a second adapter, behind a hub
    Write(nodes / "001/004", "");
    fs::permissions(nodes / "001/004", fs::perms::owner_read | fs::perms::owner_write);
    // 003/017 is missing: the program cannot open it either.

    const auto adapters = FindGameCubeAdaptersLinux(devices, nodes);
    Require(adapters.size() == 2, "Two adapters, got " + std::to_string(adapters.size()));
    Require(adapters[0].where == (nodes / "001/004").string(), "First node: " + adapters[0].where);
    Require(!adapters[0].blocked, "A readable and writable node is open to the program");
    Require(adapters[1].where == (nodes / "003/017").string(), "Second node: " + adapters[1].where);
    Require(adapters[1].blocked, "A missing node is blocked");

    // A node only root may write: blocked (root itself may open anything).
    fs::permissions(nodes / "001/004", fs::perms::owner_read);
    if (::geteuid() != 0)
        Require(FindGameCubeAdaptersLinux(devices, nodes)[0].blocked, "A read-only node is blocked");
    fs::permissions(nodes / "001/004", fs::perms::owner_read | fs::perms::owner_write);
    fs::remove_all(root);
#else
    (void)root;
#endif
}

void WindowsDrivers() {
    Require(LibusbDriverService("WinUSB") && LibusbDriverService("winusb"), "WinUSB opens the adapter");
    Require(LibusbDriverService("libusbK") && LibusbDriverService("libusb0"), "libusb's own drivers open it");
    Require(!LibusbDriverService("HidUsb"), "The HID driver Windows installs does not");
    Require(!LibusbDriverService(""), "No driver does not");
}

void LogLine() {
    GameCubeAdapterState state;
    Require(DescribeGameCubeAdapters(state).empty(), "No adapter, no log line");
    state.adapters.push_back({"HidUsb", true});
    Require(DescribeGameCubeAdapters(state) ==
                "GameCube adapter (Wii U mode): 1 plugged in, but this build has no libusb: switch the adapter to PC "
                "mode, if it has one",
            "Without libusb: " + DescribeGameCubeAdapters(state));
    state.library = "libusb-1.0.dll";
    const std::string line = DescribeGameCubeAdapters(state);
    const std::string end = "; SDL loads libusb-1.0.dll";
    Require(line.rfind("GameCube adapter (Wii U mode): 1 plugged in; HidUsb (", 0) == 0 &&
                line.find("docs/SETTINGS.md") != std::string::npos && line.size() > end.size() &&
                line.compare(line.size() - end.size(), end.size(), end) == 0,
            "Blocked adapter: " + line);
    state.adapters[0] = {"/dev/bus/usb/001/004", false};
    Require(DescribeGameCubeAdapters(state) ==
                "GameCube adapter (Wii U mode): 1 plugged in; /dev/bus/usb/001/004; SDL loads libusb-1.0.dll",
            "Open adapter: " + DescribeGameCubeAdapters(state));
    Require(state.Blocked() == 0, "Nothing blocked");
}
} // namespace

int main(int argc, char** argv) {
    try {
        LinuxProbe(argc > 1 ? fs::path(argv[1]) : fs::temp_directory_path() / "recharged-gamecube-adapter-test");
        WindowsDrivers();
        LogLine();
    } catch (const std::exception& error) {
        std::fprintf(stderr, "gamecube_adapter: %s\n", error.what());
        return 1;
    }
    std::puts("gamecube_adapter: ok");
    return 0;
}
