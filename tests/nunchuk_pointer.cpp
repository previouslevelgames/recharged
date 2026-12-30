// Pointing with the Nunchuk's stick (nunchuk_pointer.h, issue #279): the
// stick's sums, and the Remote the game sees level while it points.
#include "platform/nunchuk_pointer.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
using namespace mscharged::platform;
using Vector = std::array<float, 3>;
unsigned checks{};
void Check(bool value, const std::string& message) {
    ++checks;
    if (!value) throw std::runtime_error(message);
}
bool Near(float a, float b, float slack = 0.005f) { return std::abs(a - b) <= slack; }
bool Same(const Vector& a, const Vector& b) { return a == b; }
float Length(const Vector& v) { return std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]); }
constexpr float kStep = 1.0f / 200;

void Stick() {
    NunchukPointer pointer;
    // The game wants no pointer: it waits in the middle.
    for (int n = 0; n < 100; ++n) MoveNunchukPointer(pointer, 100, 0, false, false, 100, kStep);
    Check(pointer.x == 0.5f && pointer.y == 0.5f, "the pointer moved while the game wants none");
    // On: it starts in the middle, then half a picture takes 0.4 s.
    MoveNunchukPointer(pointer, 100, 0, true, false, 100, kStep);
    Check(pointer.x == 0.5f, "the pointer did not start in the middle");
    for (int n = 0; n < 40; ++n) MoveNunchukPointer(pointer, 100, 0, true, false, 100, kStep);
    Check(Near(pointer.x, 0.75f) && pointer.y == 0.5f, "0.2 s to the right at 100 %");
    for (int n = 0; n < 200; ++n) MoveNunchukPointer(pointer, 100, 0, true, false, 100, kStep);
    Check(pointer.x == 1.0f, "the pointer left the picture");
    // Up on the stick is up on the picture; twice the speed, twice as far.
    for (int n = 0; n < 20; ++n) MoveNunchukPointer(pointer, 0, 71, true, false, 200, kStep);
    Check(pointer.x == 1.0f && Near(pointer.y, 0.25f), "0.1 s up at 200 %");
    // At rest inside the game's own dead zone; half way is slower.
    const float y = pointer.y;
    for (int n = 0; n < 100; ++n) MoveNunchukPointer(pointer, -10, 10, true, false, 100, kStep);
    Check(pointer.x == 1.0f && pointer.y == y, "a resting stick moved the pointer");
    for (int n = 0; n < 40; ++n) MoveNunchukPointer(pointer, -43, 0, true, false, 100, kStep);
    Check(Near(pointer.x, 0.875f), "half the way is half the speed");
    // Held (Recharged's own pages), it stays put; a pause is no jump.
    const float x = pointer.x;
    for (int n = 0; n < 100; ++n) MoveNunchukPointer(pointer, -100, -100, true, true, 100, kStep);
    Check(pointer.x == x && pointer.y == y, "a held pointer moved");
    MoveNunchukPointer(pointer, -100, 0, true, false, 100, 5.0f);
    Check(Near(pointer.x, x - 0.125f), "a pause moved the pointer across the picture");
    // The game wants it again: back in the middle.
    MoveNunchukPointer(pointer, 0, 0, false, false, 100, kStep);
    MoveNunchukPointer(pointer, 100, 0, true, false, 100, kStep);
    Check(pointer.x == 0.5f && pointer.y == 0.5f, "the pointer did not go back to the middle");
}

// The most the game's shake detection sees change over its 80 ms.
float Swing(const std::vector<Vector>& seen) {
    float most = 0;
    for (std::size_t n = 0; n < seen.size(); ++n)
        for (std::size_t before = 1; before <= 16 && before <= n; ++before) {
            Vector change;
            for (int axis = 0; axis < 3; ++axis) change[axis] = seen[n][axis] - seen[n - before][axis];
            most = std::max(most, Length(change));
        }
    return most;
}

void Level(const Vector& held, const std::string& name) {
    RemoteLevel remote;
    std::vector<Vector> seen;
    // A hand trembles a little.
    const auto sample = [&](int n) {
        const float shiver = 0.02f * std::sin(float(n));
        return Vector{held[0] + shiver, held[1] - shiver, held[2] + shiver};
    };
    int n = 0;
    for (; n < 200; ++n) Check(Same(remote.Update(sample(n), false, kStep), sample(n)), name + ": changed while not pointing");
    for (; n < 700; ++n) seen.push_back(remote.Update(sample(n), true, kStep));
    for (int last = 0; last < 100; ++last)
        Check(seen[seen.size() - 1 - last][2] > 0.95f, name + ": not level while pointing");
    // Half a second is enough even upside down.
    Check(seen[110][2] > 0.95f, name + ": level too late");
    // A shake while pointing keeps its strength.
    const float hit = 2.5f;
    const Vector shaken{held[0] + hit * 0.6f, held[1], held[2] + hit * 0.8f};
    const Vector before = remote.Update(held, true, kStep), after = remote.Update(shaken, true, kStep);
    Check(Near(Length({after[0] - before[0], after[1] - before[1], after[2] - before[2]}), hit, 0.05f),
          name + ": a shake lost its strength");
    for (int k = 0; k < 200; ++k) remote.Update(sample(++n), true, kStep);
    // Back to the real one, exactly, within two seconds.
    for (int k = 0; k < 500; ++k) seen.push_back(remote.Update(sample(++n), false, kStep));
    const Vector still = sample(++n);
    Check(Same(remote.Update(still, false, kStep), still), name + ": not the real motion afterwards");
    Check(Swing({seen.begin(), seen.begin() + 500}) < 0.65f && Swing({seen.begin() + 500, seen.end()}) < 0.65f,
          name + ": the change looks like a shake (" + std::to_string(Swing(seen)) + " g)");
}

void QuickTurn() {
    // Just after pointing, on its way back to the real motion, the Remote is
    // turned over at once: the game sees that turn, and nothing of its own
    // afterwards but the slow way back.
    RemoteLevel remote;
    for (int n = 0; n < 400; ++n) remote.Update({0.94f, 0, 0.34f}, true, kStep);
    Check(remote.Level(), "not level before the turn");
    for (int n = 0; n < 40; ++n) remote.Update({0.94f, 0, 0.34f}, false, kStep);
    Check(!remote.Level(), "still level while no pointer is wanted");
    std::vector<Vector> seen;
    for (int n = 0; n < 400; ++n) seen.push_back(remote.Update({-0.94f, 0, 0.34f}, false, kStep));
    Check(Swing(seen) < 0.2f, "a second swing after the turn (" + std::to_string(Swing(seen)) + " g)");
    Check(Same(seen.back(), {-0.94f, 0, 0.34f}), "not the real motion after the turn");
}

void Falling() {
    // Never a direction to level by: the samples pass.
    RemoteLevel remote;
    for (int n = 0; n < 20; ++n)
        Check(Same(remote.Update({0, 0, 0}, true, kStep), Vector{0, 0, 0}), "a falling Remote was turned");
    // The first report has no time before it.
    RemoteLevel fresh;
    const auto first = fresh.Update({1, 0, 0}, true, 0);
    Check(Near(first[0], 1) && Near(first[2], 0), "the first report jumped");
}
} // namespace

int main() {
    try {
        Stick();
        Level({0, 0, 1}, "level");
        Level({1, 0, 0}, "on its side");
        Level({0, 1, 0}, "pointing up");
        Level({0, -0.94f, 0.34f}, "pointing at the floor");
        Level({0, 0, -1}, "upside down");
        Level({0.5f, -0.5f, -0.70f}, "any which way");
        Level({0.02f, -0.34f, -0.94f}, "upside down, its nose low");
        QuickTurn();
        Falling();
    } catch (const std::exception& error) {
        std::fprintf(stderr, "Nunchuk pointer: %s\n", error.what());
        return 1;
    }
    std::printf("Nunchuk pointer: %u checks\n", checks);
    return 0;
}
