#pragma once

#include <array>
#include <optional>

namespace mscharged::platform {
// Pointing with a Wii Remote's Nunchuk stick instead of the sensor bar
// (controls.nunchuk_pointer, issue #279), for players whose Remote cannot see
// one. It moves the pointer as a gamepad's pointer stick does; the game still
// gets the stick itself.

struct NunchukPointer {
    float x = 0.5f, y = 0.5f; // across the picture, y down
    bool wanted = false;      // the game wanted a pointer at the last report
};
// One report: the stick in counts from its centre (right and up positive, about
// 100 at the rim), at `speed` percent (controls.pointer_speed). The pointer
// waits in the middle until the game wants one (menus, the goalie's Mega Strike
// save) and stays put while `held`, when Recharged's own pages have the stick.
void MoveNunchukPointer(NunchukPointer& pointer, int stick_x, int stick_y, bool wanted, bool held, int speed,
                        float seconds);

// Original KPAD drops the pointer of a Remote rolled by more than about 25
// degrees or tilted up or down by more than about 45: a sensor bar would be out
// of its sight. A stick needs no aiming, so while it points the game sees the
// Remote level however it is held. Shakes keep their strength, and the change
// between the two is slow enough not to look like one.
class RemoteLevel {
public:
    // The acceleration to report for `sample` (WPAD's axes, 1 = 1 g, a level
    // Remote reads 0, 0, 1). Not levelling, it is the sample itself.
    std::array<float, 3> Update(const std::array<float, 3>& sample, bool level, float seconds);
    // The game sees the Remote level now. Until then it must see no pointer:
    // KPAD would take a sensor bar for one upside down and keep it so for a
    // second.
    bool Level() const { return level_; }

private:
    std::optional<std::array<float, 3>> gravity_; // where up is, smoothed, of length 1
    std::array<float, 4> turn_{1, 0, 0, 0};       // from the real Remote to the one shown (a quaternion)
    bool level_ = false, over_ = false;           // shown level; held upside down
};
} // namespace mscharged::platform
