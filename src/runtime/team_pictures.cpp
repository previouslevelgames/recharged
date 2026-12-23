#include "runtime/team_pictures.h"

#include "launcher/game_pictures.h"
#include "platform/disc.h"

#include <aurora/imgui.h>

#include <exception>

namespace mscharged::runtime
{
TeamPictures::TeamPictures(std::filesystem::path disc, Log log) : disc_(std::move(disc)), log_(std::move(log)) {}

TeamPictures::~TeamPictures()
{
    if (reader_.joinable()) reader_.join();
}

void TeamPictures::Read()
{
    if (reader_.joinable() || disc_.empty()) return;
    reader_ = std::thread([bundles = bundles_, disc = disc_, log = log_] {
        constexpr std::size_t kMost = 32u << 20;
        try
        {
            const auto main = ReadDiscFile(disc, launcher::kMainPictureBundle, kMost);
            for (std::size_t team = 0; team < bundles->heads.size(); ++team)
            {
                const auto head = launcher::BundleEntry({main.data(), main.size()},
                                                        launcher::CaptainHeadHash(int(team)));
                bundles->heads[team].assign(head.data, head.data + head.size);
            }
            bundles->sidekicks = ReadDiscFile(disc, launcher::kSidekickPictureBundle, kMost);
        }
        catch (const std::exception& error)
        {
            log(std::string("Menus: the teams' pictures cannot be read: ") + error.what());
        }
        bundles->ready = true;
    });
}

ImTextureID TeamPictures::Picture(int team, int sidekick)
{
    if (!bundles_->ready || team < 0 || team >= int(bundles_->heads.size())) return 0;
    const auto [made, first] = textures_.try_emplace({team, sidekick}, ImTextureID(0));
    if (first)
    {
        const auto& head = bundles_->heads[std::size_t(team)];
        const auto& bundle = bundles_->sidekicks;
        const launcher::ByteView texture = sidekick < 0
            ? launcher::ByteView{head.data(), head.size()}
            : launcher::BundleEntry({bundle.data(), bundle.size()}, launcher::SidekickPicturePath(sidekick, team));
        launcher::Picture picture;
        if (!texture.empty() && launcher::DecodePicture(texture, picture))
            made->second = aurora_imgui_add_texture(std::uint32_t(picture.width), std::uint32_t(picture.height),
                                                    picture.rgba.data());
    }
    return made->second;
}
} // namespace mscharged::runtime
