#pragma once

#include <string>

namespace mscharged::platform
{
// What the log keeps after an error ended the game: where the last exceptions
// were thrown, which disc files the game opened last and whether what it read
// last matches the disc's checksums. `damaged` gets the first file that does not.
std::string SwitchFatalReport(std::string* damaged = nullptr);
} // namespace mscharged::platform
