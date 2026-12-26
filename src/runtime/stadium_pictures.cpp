#include "runtime/stadium_pictures.h"

#include <aurora/imgui.h>

namespace mscharged::runtime
{
StadiumPictures::~StadiumPictures()
{
    stop_ = true;
    if (reader_.joinable()) reader_.join();
}

void StadiumPictures::Read()
{
    if (reader_.joinable() || disc_.empty()) return;
    reader_ = std::thread([this] {
        resources::ReadStadiumPictures(
            disc_,
            [this](resources::StadiumPicture picture) {
                std::lock_guard<std::mutex> lock(mutex_);
                read_.push_back(std::move(picture));
            },
            log_, stop_);
    });
}

ImTextureID StadiumPictures::Picture(std::string_view stadium)
{
    std::vector<resources::StadiumPicture> read;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        read.swap(read_);
    }
    for (const auto& picture : read)
        textures_[picture.stadium] = aurora_imgui_add_texture(std::uint32_t(picture.width),
                                                              std::uint32_t(picture.height), picture.rgba.data());
    const auto found = textures_.find(stadium);
    return found == textures_.end() ? ImTextureID(0) : found->second;
}
} // namespace mscharged::runtime
