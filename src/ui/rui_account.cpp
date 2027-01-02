#include "ui/rui_pages.h"

#include "bootstrap/texts.h"

#include <algorithm>
#include <cmath>
#include <string>

// ACCOUNT: the player's profile made in the game, where no launcher does it
// (a console). First a name and a face, or Discord by a phone; then the name,
// the face and the Discord account of the profile.
namespace mscharged::ui
{
namespace
{
using texts::T;
using Stage = overlay::ConsoleProfileModel::Stage;

// The player's face, large, their name beside it.
void Face(const PageModel& model, List& list)
{
    const auto panel = list.Strip(188.0f);
    if (!panel.shown) return;
    const auto& profile = model.account;
    Person person;
    person.image = model.image && !profile.face.empty() ? (*model.image)(profile.face) : ImTextureID(0);
    person.initials = profile.name.substr(0, 1);
    const float radius = 84.0f, mid = (panel.top + panel.bottom) * 0.5f, x = panel.x0 + 24.0f;
    DrawPerson(panel.p, panel.fonts.plate, x + radius, mid, radius, person);
    const float left = x + radius * 2.0f + 40.0f;
    panel.p.Text(panel.fonts.name, 46.0f, left, mid,
                 FitWidth(panel.p, panel.fonts.name, 46.0f, profile.name.c_str(), panel.x1 - left).c_str(),
                 panel.p.Col(255, 255, 255), 0.0f);
}

// The code on white, as large as its panel, its modules whole screen pixels.
void DrawQr(const Painter& p, const overlay::QrCode& qr, float x, float y, float side)
{
    const float module = std::max(1.0f, std::floor(side * p.s / float(qr.size + 8)));
    const float whole = module * float(qr.size + 8);
    const ImVec2 corner = p.At(x, y);
    const ImVec2 from{std::floor(corner.x + (side * p.s - whole) * 0.5f),
                      std::floor(corner.y + (side * p.s - whole) * 0.5f)};
    p.draw->AddRectFilled(from, {from.x + whole, from.y + whole}, p.Col(255, 255, 255));
    for (int row = 0; row < qr.size; ++row)
        for (int column = 0; column < qr.size; ++column)
        {
            if (!qr.Dark(column, row)) continue;
            int end = column + 1;
            while (end < qr.size && qr.Dark(end, row)) ++end;
            p.draw->AddRectFilled({from.x + float(column + 4) * module, from.y + float(row + 4) * module},
                                  {from.x + float(end + 4) * module, from.y + float(row + 5) * module}, p.Col(0, 0, 0));
            column = end;
        }
}

void Scan(const PageModel& model, List& list, PageActions& actions)
{
    const auto& profile = model.account;
    const float side = 420.0f;
    const auto panel = list.Block(side + 32.0f);
    if (panel.shown)
    {
        const auto& p = panel.p;
        float left = panel.x0 + 24.0f;
        if (profile.qr)
        {
            DrawQr(p, *profile.qr, panel.x0 + 16.0f, panel.top + 16.0f, side);
            left += side + 24.0f;
        }
        const float width = panel.x1 - 24.0f - left;
        float y = panel.top + 48.0f;
        y += p.Wrapped(panel.fonts.name, 38.0f, left, y, width, T("switch.profile.scan_title"), p.Col(255, 255, 255));
        y += 20.0f;
        y += p.Wrapped(panel.fonts.row, 30.0f, left, y, width, T("switch.profile.scan_steps"), p.Col(215, 222, 226));
        p.Text(panel.fonts.title, 84.0f, left, y + 76.0f, profile.code.c_str(), p.Col(255, 214, 80), 0.0f);
    }
    if (list.Plate(T("menus.footer.back"))) actions.account.stop = true;
    list.Note(T("switch.profile.scan_url", {{"url", profile.url}}).c_str());
}
} // namespace

bool TypedField(const PageModel& model, List& list, const char* label, std::string& text, const char* placeholder,
                std::size_t max)
{
    const bool pressed = list.TextField(label, text, placeholder, max);
    return pressed && (!model.type_text || model.type_text(label, text, max));
}

void DrawAccount(const PageModel& model, PageState& state, List& list, PageActions& actions)
{
    const auto& profile = model.account;
    auto& chosen = actions.account;
    // Opened again: SIGN OUT asks again.
    const int frame = ImGui::GetFrameCount();
    if (state.account.drawn + 1 < frame) state.account.confirm = false;
    state.account.drawn = frame;
    if (profile.locked)
    {
        list.Note(T("switch.profile.busy"));
        return;
    }
    switch (profile.stage)
    {
    case Stage::Connecting: list.Note(T("switch.profile.connecting")); return;
    case Stage::NoAnswer: list.Note(T("switch.profile.no_answer")); return;
    case Stage::Scan: Scan(model, list, actions); return;
    case Stage::Choice:
        list.Caption(T("match_setup.profile_page.choice.title"));
        list.Note(T("match_setup.profile_page.choice.text", {{"other", profile.other}, {"this", profile.name}}).c_str());
        if (list.Plate(T("match_setup.profile_page.choice.yes"), nullptr, !profile.working)) chosen.merge = true;
        if (list.Plate(T("match_setup.profile_page.choice.no"), nullptr, !profile.working)) chosen.merge = false;
        return;
    case Stage::Restart:
        list.Note(T("switch.profile.restart", {{"name", profile.name}}).c_str());
        if (list.Plate(T("menus.menu.quit"))) actions.open = PageId::Quit;
        return;
    case Stage::Make:
    case Stage::Account: break;
    }

    const bool make = profile.stage == Stage::Make;
    list.Caption(T("switch.profile.your_mii"));
    Face(model, list);
    std::string name = state.account.typed;
    if (make || state.account.typed_from != profile.name) name = profile.name;
    const bool entered =
        TypedField(model, list, T("switch.profile.name"), name, T("match_setup.profile_page.create.name_hint"), 32);
    if (make)
    {
        if (name != profile.name) chosen.name = name;
    }
    else if (entered && name != profile.name) chosen.name = name;
    state.account.typed = name;
    state.account.typed_from = profile.name;
    if (!profile.note.empty()) list.Note(profile.note.c_str());
    if (list.Plate(T("switch.profile.another_face"), nullptr, !profile.working)) chosen.face = true;
    if (!profile.error.empty()) list.Note(profile.error.c_str());
    if (make)
    {
        const bool ready = profile.blocked.empty() && !profile.working;
        const char* label = profile.working      ? T("switch.profile.working")
                            : profile.continuing ? T("switch.profile.continue")
                                                 : T("switch.profile.create");
        if (list.Plate(label,
                       profile.continuing ? T("switch.profile.continue_about") : T("switch.profile.create_go_about"),
                       ready))
            chosen.create = true;
        // (A plate that cannot be pressed says nothing itself.)
        if (!profile.blocked.empty() && profile.blocked != profile.note) list.Note(profile.blocked.c_str());
    }
    else if (profile.changed) list.Note(T("switch.profile.next_start"));
    if (!profile.discord_offered) return;

    list.Caption(T("switch.profile.discord"));
    if (make)
    {
        list.Note(T("switch.profile.discord_note"));
        if (list.Plate(T("switch.profile.sign_in"), T("switch.profile.phone_about"), !profile.working))
            chosen.discord = true;
    }
    else if (profile.discord_name.empty())
    {
        list.Note(T("switch.profile.no_discord"));
        if (list.Plate(T("switch.profile.connect"), T("switch.profile.phone_about"), !profile.working))
            chosen.discord = true;
    }
    else
    {
        list.Note(T("switch.profile.connected", {{"name", profile.discord_name}}).c_str());
        if (list.Plate(state.account.confirm ? T("switch.profile.sign_out_sure") : T("switch.profile.sign_out"),
                       T("switch.profile.sign_out_about"), !profile.working))
        {
            if (state.account.confirm) chosen.sign_out = true;
            state.account.confirm = !state.account.confirm;
        }
    }
}
} // namespace mscharged::ui
