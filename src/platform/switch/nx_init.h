#pragma once

#include <cstdint>

// The CPU runs boosted from start until the graphics are prepared for the game.
extern "C" void charged_switch_end_startup_boost(void);
// And again while the game's task state (nlTaskManager) is a loading one.
extern "C" void charged_switch_follow_loading(unsigned task_state);
// The screen neither dims nor sleeps without a press while a match is watched.
extern "C" void charged_switch_stay_awake(bool on);
// The bytes left in the program's heap, which the graphics' memory comes from too.
extern "C" std::uint64_t charged_switch_free_memory(void);
