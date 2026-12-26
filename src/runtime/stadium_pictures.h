#pragma once

#include "resources/stadium_pictures.h"

#include <imgui.h>

#include <atomic>
#include <map>
#include <mutex>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

namespace mscharged::runtime
{
// The stadiums' pictures from the player's own disc for the menus' STADIUM
// PREFERENCES, read on a thread of their own the first time. On the host
// loop's thread.
class StadiumPictures
{
public:
    using Log = std::function<void(const std::string& line)>;

    StadiumPictures(std::filesystem::path disc, Log log) : disc_(std::move(disc)), log_(std::move(log)) {}
    ~StadiumPictures();
    StadiumPictures(const StadiumPictures&) = delete;
    StadiumPictures& operator=(const StadiumPictures&) = delete;

    void Read();
    // 0 until it is read, and for one the disc does not have.
    ImTextureID Picture(std::string_view stadium);

private:
    const std::filesystem::path disc_;
    const Log log_;
    std::atomic<bool> stop_{false};
    std::mutex mutex_;
    std::vector<resources::StadiumPicture> read_; // not yet textures
    std::thread reader_;
    std::map<std::string, ImTextureID, std::less<>> textures_;
};
} // namespace mscharged::runtime
