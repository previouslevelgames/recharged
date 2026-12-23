#include "platform/game_release.h"
#include "platform/replay_image.h"

#include <cstdio>

// The image a replay picked on REPLAYS plays on (issue #210).
using namespace mscharged;

namespace
{
int failures = 0;
void Check(bool good, const char* what)
{
    if (good) return;
    ++failures;
    std::fprintf(stderr, "FAIL: %s\n", what);
}
platform::ReplayImage Image(const char* path, const char* id, std::uint8_t revision)
{
    DiscInfo info{};
    info.game_id = id;
    info.revision = revision;
    return {path, info};
}
} // namespace

int main()
{
    using platform::BestReplayImage;
    const std::vector<platform::ReplayImage> images{Image("us", "R4QE01", 1), Image("eu1", "R4QP01", 1),
                                                    Image("eu2", "R4QP01", 2), Image("us again", "R4QE01", 1)};
    Check(BestReplayImage(images, "R4QE01", 1, 0) == "us", "its own release, the first of two");
    Check(BestReplayImage(images, "R4QP01", 2, 0) == "eu2", "its own revision before the other one");
    Check(BestReplayImage({images[0], images[1]}, "R4QP01", 2, 0) == "eu1", "the other revision runs the same game");
    Check(BestReplayImage({images[0]}, "R4QP01", 2, 0).empty(), "another release does not play it");
    Check(BestReplayImage({images[0]}, "R4QP01", 2, kSimEuropeRev2) == "us", "but a network match by rules it runs too");
    Check(BestReplayImage({}, "R4QE01", 1, 0).empty() && BestReplayImage(images, "R4QE01", -1, 0).empty(), "none");
    if (!failures) std::puts("replay image: all checks passed");
    return failures ? 1 : 0;
}
