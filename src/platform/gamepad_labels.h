#pragma once

#include "bootstrap/texts.h"
#include "platform/gamepad_bindings.h"

#include <SDL3/SDL.h>

#include <string>
#include <string_view>

// Gamepad inputs named as the launcher and the game's BUTTONS pages show
// them, by the kind of controller (texts in settings.json's controls.pad).
namespace mscharged::platform {

// A gamepad input as printed on that kind of controller.
inline std::string GamepadInputLabel(GamepadInput input, SDL_GamepadType type)
{
    const bool ps = type == SDL_GAMEPAD_TYPE_PS3 || type == SDL_GAMEPAD_TYPE_PS4 || type == SDL_GAMEPAD_TYPE_PS5;
    const bool nintendo = type == SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_PRO
        || type == SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_LEFT
        || type == SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_RIGHT
        || type == SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_PAIR;
    const bool gamecube = type == SDL_GAMEPAD_TYPE_GAMECUBE;
    const auto pick = [&](const char* xbox, const char* playstation, const char* switch_,
                          const char* cube = nullptr) {
        return std::string(gamecube && cube ? cube : ps ? playstation : nintendo || gamecube ? switch_ : xbox);
    };
    if (input == kGamepadTriggerBase + SDL_GAMEPAD_AXIS_LEFT_TRIGGER) return pick("LT", "L2", "ZL", "L");
    if (input == kGamepadTriggerBase + SDL_GAMEPAD_AXIS_RIGHT_TRIGGER) return pick("RT", "R2", "ZR", "R");
    if (IsGamepadStickDirection(input))
    {
        const int direction = input - kGamepadStickBase;
        const std::string stick = direction >= RightStickUp
            ? pick(texts::T("settings.controls.pad.right_stick"), texts::T("settings.controls.pad.right_stick"),
                   texts::T("settings.controls.pad.right_stick"), texts::T("settings.controls.pad.c_stick"))
            : std::string(texts::T("settings.controls.pad.left_stick"));
        switch (direction % 4)
        {
        case 0: return texts::T("settings.controls.pad.stick_up", {{"stick", stick}});
        case 1: return texts::T("settings.controls.pad.stick_down", {{"stick", stick}});
        case 2: return texts::T("settings.controls.pad.stick_left", {{"stick", stick}});
        default: return texts::T("settings.controls.pad.stick_right", {{"stick", stick}});
        }
    }
    if (input < 0 || input >= SDL_GAMEPAD_BUTTON_COUNT) return texts::T("settings.controls.pad.not_set");
    const auto button = SDL_GamepadButton(input);
    if (button <= SDL_GAMEPAD_BUTTON_NORTH)
    {
        switch (SDL_GetGamepadButtonLabelForType(type, button))
        {
        case SDL_GAMEPAD_BUTTON_LABEL_A: return "A";
        case SDL_GAMEPAD_BUTTON_LABEL_B: return "B";
        case SDL_GAMEPAD_BUTTON_LABEL_X: return "X";
        case SDL_GAMEPAD_BUTTON_LABEL_Y: return "Y";
        case SDL_GAMEPAD_BUTTON_LABEL_CROSS: return texts::T("settings.controls.pad.cross");
        case SDL_GAMEPAD_BUTTON_LABEL_CIRCLE: return texts::T("settings.controls.pad.circle");
        case SDL_GAMEPAD_BUTTON_LABEL_SQUARE: return texts::T("settings.controls.pad.square");
        case SDL_GAMEPAD_BUTTON_LABEL_TRIANGLE: return texts::T("settings.controls.pad.triangle");
        default: break;
        }
        static const char* const face[] = {"A", "B", "X", "Y"};
        return face[button];
    }
    switch (button)
    {
    case SDL_GAMEPAD_BUTTON_BACK:
        return pick(texts::T("settings.controls.pad.back"), texts::T("settings.controls.pad.share"),
                    texts::T("settings.controls.pad.minus"));
    case SDL_GAMEPAD_BUTTON_GUIDE:
        return pick(texts::T("settings.controls.pad.guide"), "PS", texts::T("settings.controls.pad.home"));
    case SDL_GAMEPAD_BUTTON_START:
        return pick(texts::T("settings.controls.pad.start"), texts::T("settings.controls.pad.options"),
                    texts::T("settings.controls.pad.plus"), texts::T("settings.controls.pad.start"));
    case SDL_GAMEPAD_BUTTON_LEFT_STICK:
        return pick(texts::T("settings.controls.pad.left_stick_click"), "L3",
                    texts::T("settings.controls.pad.left_stick_click"));
    case SDL_GAMEPAD_BUTTON_RIGHT_STICK:
        return pick(texts::T("settings.controls.pad.right_stick_click"), "R3",
                    texts::T("settings.controls.pad.right_stick_click"));
    case SDL_GAMEPAD_BUTTON_LEFT_SHOULDER: return pick("LB", "L1", "L");
    case SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER: return pick("RB", "R1", "R", "Z");
    case SDL_GAMEPAD_BUTTON_DPAD_UP: return texts::T("settings.controls.pad.dpad_up");
    case SDL_GAMEPAD_BUTTON_DPAD_DOWN: return texts::T("settings.controls.pad.dpad_down");
    case SDL_GAMEPAD_BUTTON_DPAD_LEFT: return texts::T("settings.controls.pad.dpad_left");
    case SDL_GAMEPAD_BUTTON_DPAD_RIGHT: return texts::T("settings.controls.pad.dpad_right");
    case SDL_GAMEPAD_BUTTON_MISC1:
        return pick(texts::T("settings.controls.pad.share"), texts::T("settings.controls.pad.mic"),
                    texts::T("settings.controls.pad.capture"));
    case SDL_GAMEPAD_BUTTON_MISC3:
        return gamecube ? texts::T("settings.controls.pad.r_click") : texts::T("settings.controls.pad.misc3");
    case SDL_GAMEPAD_BUTTON_MISC4:
        return gamecube ? texts::T("settings.controls.pad.l_click") : texts::T("settings.controls.pad.misc4");
    case SDL_GAMEPAD_BUTTON_RIGHT_PADDLE1: return texts::T("settings.controls.pad.paddle", {{"paddle", "R1"}});
    case SDL_GAMEPAD_BUTTON_LEFT_PADDLE1: return texts::T("settings.controls.pad.paddle", {{"paddle", "L1"}});
    case SDL_GAMEPAD_BUTTON_RIGHT_PADDLE2: return texts::T("settings.controls.pad.paddle", {{"paddle", "R2"}});
    case SDL_GAMEPAD_BUTTON_LEFT_PADDLE2: return texts::T("settings.controls.pad.paddle", {{"paddle", "L2"}});
    case SDL_GAMEPAD_BUTTON_TOUCHPAD: return texts::T("settings.controls.pad.touchpad");
    default: return texts::T("settings.controls.pad.button", {{"number", std::to_string(int(button))}});
    }
}

// A binding's inputs, "A / RT".
inline std::string GamepadBindingLabel(const GamepadBinding& binding, SDL_GamepadType type)
{
    std::string text = GamepadInputLabel(binding[0], type);
    for (std::size_t n = 1; n < GamepadBindingSize(binding); ++n)
        text += " / " + GamepadInputLabel(binding[n], type);
    return text;
}

// The controller whose names a profile of `kind` (Settings::PadProfile's
// controller: xbox, nintendo, gamecube) shows while no such pad is connected.
inline SDL_GamepadType GamepadTypeOfKind(std::string_view kind)
{
    return kind == "nintendo" ? SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_PRO
        : kind == "gamecube"  ? SDL_GAMEPAD_TYPE_GAMECUBE
                              : SDL_GAMEPAD_TYPE_STANDARD;
}

} // namespace mscharged::platform
