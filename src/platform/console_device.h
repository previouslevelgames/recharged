#pragma once

#include <cstddef>
#include <string>

// What a console has in the place of a keyboard and a launcher's settings.
namespace mscharged::platform
{
// The name of the console's user who plays; empty when it is not known.
std::string ConsoleUserName();
// The console's own keyboard, over the game until it is done: `text` (at most
// `max` characters) is there to change. False when the player left it, with
// `text` as it was.
bool TypeOnConsole(const char* title, std::string& text, std::size_t max);
} // namespace mscharged::platform
