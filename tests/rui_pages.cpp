// The Recharged menu (src/ui/rui_pages): ONLINE, OPTIONS and QUIT RECHARGED,
// and in a match only what it can use, SETTINGS and QUIT RECHARGED (issue
// #259). Its plates are pressed as a player does, in an ImGui frame that
// nothing draws.

#include "ui/rui_pages.h"

#include <cstdio>
#include <optional>
#include <vector>

using namespace mscharged;
using ui::PageId;

namespace
{
int failures = 0;

void Check(bool ok, const char* what, int line)
{
    if (ok) return;
    std::fprintf(stderr, "rui_pages.cpp:%d: %s\n", line, what);
    ++failures;
}
#define CHECK(x) Check((x), #x, __LINE__)

// One frame of a page with a wide screen to draw on; what the player did.
ui::PageActions Frame(PageId id, const ui::PageModel& model, ui::ListState& list, const ui::Input& input)
{
    ImGui::NewFrame();
    ImFont* font = ImGui::GetFont();
    const ui::Fonts fonts{font, font, font, font, font};
    ui::Painter painter;
    painter.draw = ImGui::GetBackgroundDrawList();
    painter.c = {960.0f, 540.0f};
    ui::PageState state;
    ui::PageActions actions;
    {
        ui::List items(painter, fonts, input, list, nullptr, ui::Area{-400.0f, 400.0f, -350.0f, 350.0f});
        ui::DrawPage(id, 0, {}, model, state, items, actions);
    }
    ImGui::EndFrame();
    return actions;
}

// The pages a page's plates open, from its first one down.
std::vector<PageId> Opens(PageId id, const ui::PageModel& model)
{
    ui::ListState list;
    Frame(id, model, list, {}); // counts the items
    const int count = list.count;
    std::vector<PageId> pages;
    for (int n = 0; n < count; ++n)
    {
        list.lit = n;
        ui::Input press;
        press.accept = true;
        const ui::PageActions actions = Frame(id, model, list, press);
        if (actions.open) pages.push_back(*actions.open);
    }
    CHECK(int(pages.size()) == count); // each of them opens a page
    return pages;
}
} // namespace

int main()
{
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.DisplaySize = {1920.0f, 1080.0f};
    io.DeltaTime = 1.0f / 60.0f;
    unsigned char* pixels = nullptr;
    int width = 0, height = 0;
    io.Fonts->GetTexDataAsRGBA32(&pixels, &width, &height);

    const std::vector<PageId> everything{PageId::Online, PageId::Options, PageId::Quit};
    ui::PageModel model;
    model.front_end = true;
    CHECK(Opens(PageId::Menu, model) == everything);
    // The title screen's demo is no match of the player's.
    model.front_end = false;
    CHECK(Opens(PageId::Menu, model) == everything);
    // A match: straight to SETTINGS, nothing online, no gameplay options.
    model.in_match = true;
    CHECK((Opens(PageId::Menu, model) == std::vector<PageId>{PageId::Settings, PageId::Quit}));

    // OPTIONS outside a match: GAMEPLAY and SETTINGS.
    model = {};
    model.front_end = true;
    CHECK((Opens(PageId::Options, model) == std::vector<PageId>{PageId::Gameplay, PageId::Settings}));

    ImGui::DestroyContext();
    if (failures) return 1;
    std::puts("rui_pages: ok");
    return 0;
}
