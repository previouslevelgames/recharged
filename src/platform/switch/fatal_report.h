#pragma once

#include <string>

namespace mscharged::platform
{
// What the log keeps after an error ended the game: where the last exceptions
// were thrown and which disc files the game opened last.
std::string SwitchFatalReport();
} // namespace mscharged::platform
