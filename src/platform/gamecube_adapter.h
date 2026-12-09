#pragma once

// GameCube controller adapters in Wii U mode: Nintendo's Wii U GameCube
// Controller Adapter (057E:0337) and third-party adapters switched to their
// "Wii U" mode. They are no plain HID gamepads: SDL reaches them only through
// libusb (cmake/LibUSB.cmake) and then shows each controller in the adapter as
// a gamepad of its own. Adapters in "PC" mode are four ordinary HID gamepads
// and need none of this.
//
// What the program can tell about such adapters on this computer, for the
// log and the launcher's Players card: whether this build has libusb, how
// many adapters are plugged in and whether the program may open them.

#include <filesystem>
#include <string>
#include <vector>

namespace mscharged::platform {

inline constexpr unsigned kGameCubeAdapterVendor = 0x057e;
inline constexpr unsigned kGameCubeAdapterProduct = 0x0337;

struct GameCubeAdapter {
    // Linux: the device node, e.g. /dev/bus/usb/001/004. Windows: the device's
    // driver service (HidUsb as plugged in, WinUSB after Zadig).
    std::string where;
    // The program cannot open it: Linux, no read/write access to the device
    // node (no udev rule); Windows, a driver libusb cannot use.
    bool blocked = false;
};

struct GameCubeAdapterState {
    // The libusb SDL loads ("libusb-1.0.so.0", "libusb-1.0.dll"); empty when
    // this build has none (macOS, or built without libusb's files).
    std::string library;
    std::vector<GameCubeAdapter> adapters;

    int Blocked() const;
};

// Looks at the USB devices (Linux: sysfs, Windows: SetupAPI). Cheap enough for
// a launcher poll every few seconds; finds nothing on other systems.
GameCubeAdapterState ProbeGameCubeAdapters();
// The Linux part, with the folders a test can replace (/sys/bus/usb/devices,
// /dev/bus/usb).
std::vector<GameCubeAdapter> FindGameCubeAdaptersLinux(const std::filesystem::path& devices,
                                                       const std::filesystem::path& nodes);
// Windows: whether libusb can open a device with this driver service.
bool LibusbDriverService(const std::string& service);
// One log line for the session log, empty without an adapter.
std::string DescribeGameCubeAdapters(const GameCubeAdapterState& state);

// The udev rule from docs/SETTINGS.md (GameCube adapters): lets the logged-in
// user open the adapter. Steam installs the same rule.
inline constexpr const char* kGameCubeAdapterUdevCommands =
    "sudo tee /etc/udev/rules.d/60-recharged-gamecube-adapter.rules >/dev/null <<'EOF'\n"
    "SUBSYSTEM==\"usb\", ENV{DEVTYPE}==\"usb_device\", ATTRS{idVendor}==\"057e\", ATTRS{idProduct}==\"0337\", "
    "TAG+=\"uaccess\"\n"
    "EOF\n"
    "sudo udevadm control --reload-rules && sudo udevadm trigger --subsystem-match=usb\n";

} // namespace mscharged::platform
