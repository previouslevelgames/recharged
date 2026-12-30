#include "platform/private_file.h"

#include "platform/path.h"

#include <fstream>
#include <stdexcept>
#include <system_error>

#ifndef _WIN32
#include <fcntl.h>
#include <unistd.h>
#endif

namespace mscharged::platform
{
void WritePrivateFile(const std::filesystem::path& file, const std::string& text)
{
    std::filesystem::create_directories(file.parent_path());
    auto temporary = file;
    temporary += ".new";
#ifdef _WIN32
    {
        std::ofstream stream(temporary, std::ios::binary | std::ios::trunc);
        if (!stream.write(text.data(), std::streamsize(text.size())))
            throw std::runtime_error("Cannot write " + PathUtf8(temporary));
    }
#else
    // Made readable by this user only before the token is in it.
    std::filesystem::remove(temporary);
    const int descriptor = ::open(temporary.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0600);
    if (descriptor < 0) throw std::runtime_error("Cannot write " + PathUtf8(temporary));
    const bool written = ::write(descriptor, text.data(), text.size()) == ssize_t(text.size());
    if (::close(descriptor) != 0 || !written)
    {
        std::error_code ignored;
        std::filesystem::remove(temporary, ignored);
        throw std::runtime_error("Cannot write " + PathUtf8(temporary));
    }
#endif
    std::filesystem::rename(temporary, file);
}
}
