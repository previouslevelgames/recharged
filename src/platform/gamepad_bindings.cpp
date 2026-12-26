#include "platform/gamepad_bindings.h"

#include "platform/sha256.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>

namespace mscharged::platform {
namespace {
constexpr const char* kStickDirectionNames[GamepadStickDirectionCount] = {
    "leftstick_up", "leftstick_down", "leftstick_left", "leftstick_right",
    "rightstick_up", "rightstick_down", "rightstick_left", "rightstick_right"};
} // namespace

GamepadInput ParseGamepadInput(std::string_view name) {
    for (int n = 0; n < GamepadStickDirectionCount; ++n)
        if (name == kStickDirectionNames[n]) return kGamepadStickBase + n;
    const std::string text(name);
    const SDL_GamepadButton button = SDL_GetGamepadButtonFromString(text.c_str());
    if (button != SDL_GAMEPAD_BUTTON_INVALID) return GamepadInput(button);
    const SDL_GamepadAxis axis = SDL_GetGamepadAxisFromString(text.c_str());
    if (axis == SDL_GAMEPAD_AXIS_LEFT_TRIGGER || axis == SDL_GAMEPAD_AXIS_RIGHT_TRIGGER)
        return kGamepadTriggerBase + GamepadInput(axis);
    return kGamepadNone;
}

std::string GamepadInputName(GamepadInput input) {
    const char* name = nullptr;
    if (input >= 0 && input < SDL_GAMEPAD_BUTTON_COUNT)
        name = SDL_GetGamepadStringForButton(SDL_GamepadButton(input));
    else if (input == kGamepadTriggerBase + SDL_GAMEPAD_AXIS_LEFT_TRIGGER ||
             input == kGamepadTriggerBase + SDL_GAMEPAD_AXIS_RIGHT_TRIGGER)
        name = SDL_GetGamepadStringForAxis(SDL_GamepadAxis(input - kGamepadTriggerBase));
    else if (IsGamepadStickDirection(input))
        name = kStickDirectionNames[input - kGamepadStickBase];
    return name ? name : "";
}

std::size_t GamepadBindingSize(const GamepadBinding& binding) {
    return std::size_t(std::count_if(binding.begin(), binding.end(), [](GamepadInput input) { return input != kGamepadNone; }));
}

bool GamepadBindingHas(const GamepadBinding& binding, GamepadInput input) {
    return input != kGamepadNone && std::find(binding.begin(), binding.end(), input) != binding.end();
}

void RemoveGamepadInput(GamepadBinding& binding, GamepadInput input) {
    if (input == kGamepadNone) return;
    GamepadBinding kept = kNoGamepadBinding;
    std::size_t used = 0;
    for (const GamepadInput other : binding)
        if (other != kGamepadNone && other != input) kept[used++] = other;
    binding = kept;
}

bool AddGamepadInput(GamepadBinding& binding, GamepadInput input) {
    const std::size_t used = GamepadBindingSize(binding);
    if (input == kGamepadNone || GamepadBindingHas(binding, input) || used == binding.size()) return false;
    binding[used] = input;
    return true;
}

GamepadBinding ParseGamepadBinding(std::string_view text) {
    GamepadBinding binding = kNoGamepadBinding;
    while (!text.empty() && GamepadBindingSize(binding) < binding.size()) {
        const auto bar = text.find('|');
        auto name = text.substr(0, bar);
        text = bar == std::string_view::npos ? std::string_view{} : text.substr(bar + 1);
        while (!name.empty() && name.front() == ' ') name.remove_prefix(1);
        while (!name.empty() && name.back() == ' ') name.remove_suffix(1);
        if (name.empty()) continue;
        AddGamepadInput(binding, ParseGamepadInput(name));
    }
    return binding;
}

std::string FormatGamepadBinding(const GamepadBinding& binding) {
    std::string text;
    for (const GamepadInput input : binding) {
        const auto name = GamepadInputName(input);
        if (name.empty()) continue;
        if (!text.empty()) text += " | ";
        text += name;
    }
    return text.empty() ? "none" : text;
}

namespace {
bool IsNone(std::string_view text) {
    while (!text.empty() && text.front() == ' ') text.remove_prefix(1);
    while (!text.empty() && text.back() == ' ') text.remove_suffix(1);
    return text == "none";
}
} // namespace

GamepadBindings ParseGamepadBindings(const std::array<std::string, GamepadActionCount>& texts) {
    GamepadBindings bindings{};
    for (std::size_t n = 0; n < GamepadActionCount; ++n) {
        bindings[n] = ParseGamepadBinding(texts[n]);
        if (bindings[n][0] == kGamepadNone && !IsNone(texts[n]))
            bindings[n] = ParseGamepadBinding(kGamepadActions[n].defaults);
    }
    return bindings;
}

GamepadBindings DefaultGamepadBindings() { return DefaultGamepadBindings(GamepadFamily::Xbox); }

GamepadBindings DefaultGamepadBindings(GamepadFamily family, GamepadLayout layout) {
    return ParseGamepadBindings(DefaultGamepadInputs(family, layout));
}

GamepadBindings DefaultGamepadBindings(SDL_GamepadType type, GamepadLayout layout) {
    return ParseGamepadBindings(DefaultGamepadInputs(type, layout));
}

GamepadProfile GamepadLayoutProfile(GamepadFamily family, GamepadLayout layout) {
    GamepadProfile profile{DefaultGamepadBindings(family, layout), GamepadLayoutSticks(layout), true};
    profile.layout = layout;
    return profile;
}

GamepadProfile GamepadLayoutProfile(SDL_GamepadType type, GamepadLayout layout) {
    GamepadProfile profile{DefaultGamepadBindings(type, layout), GamepadLayoutSticks(layout), true};
    profile.layout = layout;
    return profile;
}

GamepadFamily GamepadFamilyOf(SDL_GamepadType type) {
    switch (type) {
    case SDL_GAMEPAD_TYPE_PS3:
    case SDL_GAMEPAD_TYPE_PS4:
    case SDL_GAMEPAD_TYPE_PS5: return GamepadFamily::PlayStation;
    case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_PRO:
    case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_LEFT:
    case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_RIGHT:
    case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_PAIR: return GamepadFamily::Nintendo;
    case SDL_GAMEPAD_TYPE_GAMECUBE: return GamepadFamily::GameCube;
    default: return GamepadFamily::Xbox;
    }
}

SDL_GamepadType GamepadFamilyType(GamepadFamily family) {
    switch (family) {
    case GamepadFamily::PlayStation: return SDL_GAMEPAD_TYPE_PS5;
    case GamepadFamily::Nintendo: return SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_PRO;
    case GamepadFamily::GameCube: return SDL_GAMEPAD_TYPE_GAMECUBE;
    default: return SDL_GAMEPAD_TYPE_XBOXONE;
    }
}

const char* GamepadFamilyName(GamepadFamily family) {
    switch (family) {
    case GamepadFamily::PlayStation: return "PlayStation";
    case GamepadFamily::Nintendo: return "Nintendo";
    case GamepadFamily::GameCube: return "GameCube";
    default: return "Xbox";
    }
}

const char* GamepadProfileKind(GamepadFamily family) {
    switch (family) {
    case GamepadFamily::Nintendo: return "nintendo";
    case GamepadFamily::GameCube: return "gamecube";
    default: return "xbox";
    }
}

GamepadFamily GamepadFamilyOfKind(std::string_view kind) {
    if (kind == "nintendo") return GamepadFamily::Nintendo;
    if (kind == "gamecube") return GamepadFamily::GameCube;
    return GamepadFamily::Xbox;
}

const char* GamepadKindName(std::string_view kind) {
    if (kind == "nintendo") return "Nintendo";
    if (kind == "gamecube") return "GameCube";
    return "Xbox and PlayStation";
}

std::array<std::string, GamepadActionCount> DefaultGamepadInputs(GamepadFamily family, GamepadLayout layout) {
    std::array<std::string, GamepadActionCount> inputs;
    for (std::size_t n = 0; n < GamepadActionCount; ++n)
        inputs[n] = layout == GamepadLayout::Classic ? kGamepadActions[n].classic : kGamepadActions[n].defaults;
    // SDL names are positions: a = bottom, b = right, x = left, y = top face button.
    if (layout == GamepadLayout::Default) {
        if (family == GamepadFamily::Nintendo) {
            // By its labels, the Classic Controller's own places: A right, B
            // bottom, X (C) on top, Y (Shake Remote) on the left.
            inputs[GamepadActionA] = "b";
            inputs[GamepadActionB] = "a | righttrigger";
            inputs[GamepadActionC] = "y";
            inputs[GamepadActionShakeRemote] = "x";
        } else if (family == GamepadFamily::GameCube) {
            // A bottom, B left, X right, Y top; L/R the analog triggers, Z the
            // right shoulder button, the C-stick the right stick. Start is
            // its only button for 1 and +; it has none for - and HOME.
            inputs[GamepadActionA] = "a";
            inputs[GamepadActionB] = "x";
            inputs[GamepadActionOne] = "start";
            inputs[GamepadActionMinus] = "none";
            inputs[GamepadActionHome] = "none";
            inputs[GamepadActionRight] = "dpright | rightstick_right | righttrigger";
            inputs[GamepadActionC] = "b";
            inputs[GamepadActionShakeRemote] = "y";
            inputs[GamepadActionShakeNunchuk] = "rightshoulder";
            inputs[GamepadActionRecenterPointer] = "none";
        }
        return inputs;
    }
    if (family == GamepadFamily::Nintendo) {
        // Nintendo prints A on the right and B at the bottom, X on top and Y on the left.
        inputs[GamepadActionA] = "b";
        inputs[GamepadActionB] = "a";
        inputs[GamepadActionOne] = "x";
        inputs[GamepadActionTwo] = "y";
    } else if (family == GamepadFamily::GameCube) {
        // GameCube (USB adapter): A bottom, B left, X right, Y top; L/R are
        // the analog triggers and Z the right shoulder button. It has no
        // buttons left for 1, - and HOME, and no stick buttons (nor a gyro).
        inputs[GamepadActionA] = "a";
        inputs[GamepadActionB] = "x";
        inputs[GamepadActionOne] = "none";
        inputs[GamepadActionTwo] = "y";
        inputs[GamepadActionMinus] = "none";
        inputs[GamepadActionHome] = "none";
        inputs[GamepadActionC] = "lefttrigger";
        inputs[GamepadActionZ] = "rightshoulder";
        inputs[GamepadActionShakeRemote] = "righttrigger";
        inputs[GamepadActionShakeNunchuk] = "b";
        inputs[GamepadActionRecenterPointer] = "none";
    }
    return inputs;
}

std::array<std::string, GamepadActionCount> DefaultGamepadInputs(SDL_GamepadType type, GamepadLayout layout) {
    auto inputs = DefaultGamepadInputs(GamepadFamilyOf(type), layout);
    if (type != SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_LEFT &&
        type != SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_RIGHT) {
        return inputs;
    }
    // Single horizontal Joy-Con: one stick (shared for move + aim), four face
    // buttons, SL/SR shoulders, stick click, and +/- Start. No triggers,
    // right stick, or D-pad exist in sideways mode.
    inputs[GamepadActionA] = "b";
    inputs[GamepadActionB] = "a";
    inputs[GamepadActionPlus] = "start";
    inputs[GamepadActionMinus] = "none";
    inputs[GamepadActionUp] = "none";
    inputs[GamepadActionDown] = "none";
    inputs[GamepadActionLeft] = "none";
    inputs[GamepadActionRecenterPointer] = "none";
    if (layout == GamepadLayout::Default) {
        inputs[GamepadActionOne] = "start";
        inputs[GamepadActionRight] = "rightshoulder"; // SR: deke
        inputs[GamepadActionC] = "y";
        inputs[GamepadActionZ] = "leftshoulder"; // SL: lob pass / chip ahead
        inputs[GamepadActionShakeRemote] = "x";
        inputs[GamepadActionShakeNunchuk] = "leftstick"; // stick click: swap items
    } else {
        inputs[GamepadActionOne] = "x";
        inputs[GamepadActionTwo] = "y";
        inputs[GamepadActionRight] = "none";
        inputs[GamepadActionC] = "leftshoulder";
        inputs[GamepadActionZ] = "leftstick";
        inputs[GamepadActionShakeRemote] = "rightshoulder";
        inputs[GamepadActionShakeNunchuk] = "none";
    }
    return inputs;
}

Sint16 GamepadTriggerThreshold(int press) {
    // 50 % is kGamepadTriggerPressed, the threshold before press points.
    return Sint16(std::min(std::clamp(press, 0, 100) * 32768 / 100, 32767));
}

bool IsGamepadStickDirection(GamepadInput input) {
    return input >= kGamepadStickBase && input < kGamepadStickBase + GamepadStickDirectionCount;
}

StickTilt GamepadStickRaw(SDL_Gamepad* pad, bool right) {
    const auto axis = [&](SDL_GamepadAxis which) {
        return std::clamp(float(SDL_GetGamepadAxis(pad, which)) / 32767.0f, -1.0f, 1.0f);
    };
    return {axis(right ? SDL_GAMEPAD_AXIS_RIGHTX : SDL_GAMEPAD_AXIS_LEFTX),
            axis(right ? SDL_GAMEPAD_AXIS_RIGHTY : SDL_GAMEPAD_AXIS_LEFTY)};
}

GamepadCalibrationKey GamepadCalibrationId(SDL_Gamepad* pad, int gamecube_port) {
    const auto vendor = SDL_GetGamepadVendor(pad), product = SDL_GetGamepadProduct(pad);
    char model[16];
    std::snprintf(model, sizeof model, "%04x:%04x", unsigned(vendor), unsigned(product));
    if (gamecube_port >= 0) return {std::string(model) + ":port" + std::to_string(gamecube_port + 1), false};
    // Hashed: for a Bluetooth controller it is its address.
    const char* serial = SDL_GetGamepadSerial(pad);
    if (serial && *serial) return {std::string(model) + ":" + Sha256Hex(serial).substr(0, 12), false};
    if (vendor || product) return {model, true};
    // Without its maker's ids the name has to do.
    const char* name = SDL_GetGamepadName(pad);
    return {std::string(model) + ":" + Sha256Hex(name ? name : "").substr(0, 12), true};
}

bool GamepadStickDirectionHeld(SDL_Gamepad* pad, GamepadInput input, bool held, const StickCalibrations& calibrations) {
    if (!IsGamepadStickDirection(input)) return false;
    const int direction = input - kGamepadStickBase;
    const bool right_stick = direction >= RightStickUp;
    const auto raw = GamepadStickRaw(pad, right_stick);
    const auto stick = CalibratedStick(calibrations[right_stick], raw.x, raw.y);
    // SDL's y axes point down.
    float lean = 0;
    switch (direction % 4) {
    case 0: lean = -stick.y; break;
    case 1: lean = stick.y; break;
    case 2: lean = -stick.x; break;
    default: lean = stick.x; break;
    }
    return lean >= (held ? kStickDirectionRelease : kStickDirectionPress);
}

bool GamepadInputHeld(SDL_Gamepad* pad, GamepadInput input, int press) {
    if (input >= 0 && input < SDL_GAMEPAD_BUTTON_COUNT) return SDL_GetGamepadButton(pad, SDL_GamepadButton(input));
    if (input >= kGamepadTriggerBase && input < kGamepadTriggerBase + SDL_GAMEPAD_AXIS_COUNT)
        return SDL_GetGamepadAxis(pad, SDL_GamepadAxis(input - kGamepadTriggerBase)) > GamepadTriggerThreshold(press);
    return GamepadStickDirectionHeld(pad, input);
}

bool GamepadBindingHeld(SDL_Gamepad* pad, const GamepadBinding& binding, int press) {
    return std::any_of(binding.begin(), binding.end(),
                       [&](GamepadInput input) { return input != kGamepadNone && GamepadInputHeld(pad, input, press); });
}

StickTilt ApplyStickDeadzones(float x, float y, int inner, int outer) {
    const float length = std::hypot(x, y);
    const float start = std::clamp(inner, 0, 100) / 100.0f;
    const float full = std::max(std::clamp(outer, 0, 100) / 100.0f, start + 0.01f);
    if (!(length > start)) return {};
    const float scale = std::min(1.0f, (length - start) / (full - start)) / length;
    return {x * scale, y * scale};
}

std::array<std::int8_t, 2> NunchukStickCounts(StickTilt tilt) {
    const auto counts = [](float value) {
        const long moved = std::lround(std::clamp(value, -1.0f, 1.0f) * kNunchukStickReachCounts);
        if (moved == 0) return std::int8_t(0);
        return std::int8_t(moved > 0 ? moved + kNunchukStickDeadCounts : moved - kNunchukStickDeadCounts);
    };
    return {counts(tilt.x), counts(tilt.y)};
}

std::array<std::int8_t, 2> OctagonNunchukStickCounts(StickTilt tilt) {
    const float length = std::hypot(tilt.x, tilt.y);
    if (!(length > 0)) return {0, 0};
    // The gate is nearest the centre halfway between two of its corners,
    // 22.5 degrees off the eight directions.
    constexpr float eighth = 0.785398163f;
    const float off = std::fmod(std::atan2(std::abs(tilt.y), std::abs(tilt.x)), eighth) - eighth / 2;
    const float scale = std::min(length, 1.0f) * kNunchukGateCounts * std::cos(eighth / 2) / std::cos(off) / length;
    return {std::int8_t(std::lround(tilt.x * scale)), std::int8_t(std::lround(tilt.y * scale))};
}

float NunchukStickPushed(std::array<std::int8_t, 2> counts) {
    const auto axis = [](int value) {
        return std::abs(value) < kNunchukStickDeadCounts ? 0 : value > 0 ? value - kNunchukStickDeadCounts
                                                                         : value + kNunchukStickDeadCounts;
    };
    return std::min(1.0f, std::hypot(float(axis(counts[0])), float(axis(counts[1]))) / kNunchukStickReachCounts);
}
} // namespace mscharged::platform
