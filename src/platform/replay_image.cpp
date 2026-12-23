#include "platform/replay_image.h"

#include "platform/game_release.h"

namespace mscharged::platform
{
std::filesystem::path BestReplayImage(const std::vector<ReplayImage>& images, const std::string& game_id,
                                      int revision, std::uint32_t network_rules)
{
    if (revision < 0 || revision > 255) return {};
    for (const int pass : {0, 1, 2})
        for (const auto& image : images)
        {
            if (!SupportedRelease(image.info)) continue;
            const bool fits = pass == 0
                ? image.info.game_id == game_id && image.info.revision == revision
                : ReplayPlaysOn(game_id, std::uint8_t(revision), pass == 2 ? network_rules : 0, image.info);
            if (fits) return image.path;
        }
    return {};
}
} // namespace mscharged::platform
