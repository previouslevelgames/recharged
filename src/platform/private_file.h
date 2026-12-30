#pragma once

#include <filesystem>
#include <string>

namespace mscharged::platform
{
// Writes `text` to `file` through a new file that only this user can read
// (it holds a token) and a rename; its folder is made. Throws
// std::runtime_error or std::filesystem::filesystem_error.
void WritePrivateFile(const std::filesystem::path& file, const std::string& text);
}
