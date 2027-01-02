#pragma once

#include "runtime/fps_overlay_layout.h"
#include "runtime/watch_bar.h"
#if defined(MSCHARGED_HAS_GAME_OVERLAY)
#include "ui/rui_hud.h"
#include "ui/rui_kit.h"
#endif
#include "platform/system_usage.h"

#include <array>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

struct ImFont;

namespace mscharged::runtime {

class HostMenus;

// What the host draws over the presented picture, in windowed and fullscreen
// mode: the performance overlay (display.fps_overlay: FPS | GPU % | CPU %, then
// in network sessions LAT (round trip, ms) and in network matches with rollback
// DLY (input delay, ms) | RB (rollback frames)), short messages, such as what a display hotkey changed, and
// Recharged's menus. Host presentation only; the game never sees it. Use it on the presentation owner thread,
// between game frames.
class HostOverlay {
public:
    using Clock = std::chrono::steady_clock;

    // font: a TrueType file (the launcher's Roboto); without it the overlay
    // falls back to ImGui's built-in font. menuFont: the menus' (Arial Bold),
    // `font` without it. performance: the performance overlay's corner, or
    // none for messages only.
    HostOverlay(const std::filesystem::path& font, const std::filesystem::path& menuFont,
                std::optional<OverlayCorner> performance);
    ~HostOverlay();
    HostOverlay(const HostOverlay&) = delete;
    HostOverlay& operator=(const HostOverlay&) = delete;

    // A new measurement, in frames per second.
    void SetRate(double rate);
    // The performance numbers in `corner`, or none (the game's Settings switch them).
    void SetPerformance(std::optional<OverlayCorner> corner);
    // The network numbers: none outside network sessions (LAT, DLY and RB
    // hidden), a latency alone in one, all three in a match with rollback.
    struct Network {
        bool session = false;
        std::optional<double> latency_ms;
        bool rollback = false;
        std::optional<double> delay_ms;
        std::optional<double> rollback_frames;
    };
    void SetNetwork(const Network& network);
    // Shows `text` for a moment (kMessageTime, or `time`), replacing the
    // message shown before.
    static constexpr Clock::duration kMessageTime = std::chrono::milliseconds(2500);
    void ShowMessage(std::string text, Clock::time_point now, Clock::duration time = kMessageTime);
    // A lasting hint in the top-left corner (the menus' key while the game is
    // in its menus): its keys as keycaps, then `text`. Hidden while the menus
    // show; messages show below it. None hides it. With `until` it shows until
    // then, fades out and is gone.
    struct Hint {
        std::vector<std::string> keys;
        std::string text;
        std::optional<Clock::time_point> until;
        bool operator==(const Hint&) const = default;
    };
    void SetHint(std::optional<Hint> hint);
    // Status cards in the bottom-right corner, on plates in the menus' look:
    // a small gold title above the text; with `action` a button under them
    // (its label; `hint` beside it), which the host makes clickable
    // (StatusButtons). Lasting cards (`lasting`: a request that waits for its
    // answer, the player's RANKED search, someone who waits for RANKED) stay
    // at the corner while the host gives them. News (a friend's) stack above
    // them, the newest lowest and the older ones moving up, and fade out after
    // kNewsTime; one that did stays gone while the host gives its `key`. A
    // card fades in and out, and the cards over a card that goes move down.
    // Above the performance numbers when they share the corner. Hidden while
    // the menus show, and the cards' clocks wait meanwhile.
    struct Status {
        std::string title;
        std::string text;
        std::string action; // the button's label, or empty for none
        std::string hint;   // small, beside the button
        std::string key;    // which card it is, while its words change
        bool lasting = false;
        bool operator==(const Status&) const = default;
    };
    static constexpr Clock::duration kNewsTime = std::chrono::seconds(15);
    void SetStatuses(std::vector<Status> statuses);
    // The player came back (to the main menu): news that faded out show
    // again, and those still shown get their whole time again.
    void RenewNews(Clock::time_point now);
    // The mouse (or on the main menu its player's hand) is over the button of
    // the card `key` (empty: of none): it lights up.
    void SetStatusHover(std::string key);
    // The cards' buttons where they were drawn last, in surface pixels (left,
    // top, right, bottom), with their card's key; none while none shows.
    // `ready` once the card has stood still a moment: a click on a card that
    // just came or moved under the pointer does nothing.
    struct StatusButton {
        std::string key;
        std::array<float, 4> area{};
        bool ready = false;
    };
    const std::vector<StatusButton>& StatusButtons() const { return statusButtons_; }
    // The buttons at the left edge of the game's main menu (ui/side_buttons.h):
    // WATCH LIVE, whose icon pulses while there are games to watch, REPLAYS
    // and COMMUNITY, the Discord server. The host makes them clickable
    // (SideButtonAreas). They fade in; hidden while the menus show. None
    // hides them.
    enum SideButton { kWatchLive = 0, kReplays = 1, kCommunity = 2, kSideButtonCount };
    struct SideButtons {
        std::string watch;     // its label; empty: not there
        std::string replays;   // the same
        std::string community;
        int live = 0;          // games to watch now
        bool operator==(const SideButtons&) const = default;
    };
    void SetSideButtons(std::optional<SideButtons> buttons, Clock::time_point now);
    // The one the main menu's player points at (-1: none): it lights up and
    // reaches out.
    void SetSideButtonHover(int button) { sideHover_ = button; }
    // Where each was drawn last, in surface pixels (left, top, right,
    // bottom); none while it is not shown.
    const std::array<std::optional<std::array<float, 4>>, kSideButtonCount>& SideButtonAreas() const
    {
        return sideAreas_;
    }
    // Tips on the game's main menu: words on its background in the row of
    // its BACK, `label` small and gold before them. One at a time: it fades
    // in, stays a while, fades out and is away for longer, then the next
    // comes. None hides them; another list starts with its first. Hidden
    // while the menus show.
    void SetTips(std::string label, std::vector<std::string> tips, Clock::time_point now);
    // A live replay that catches up with its match: a screen over the whole
    // picture (the match draws nothing behind it) with a gold title, the
    // score, how far it got and when it is live, and a bar for that. Over it
    // only messages and the performance numbers. None hides it.
    struct CatchUp {
        std::string title;
        std::string score;    // empty: not known yet
        std::string progress; // how far it got, when it is live
        int percent = 0;      // of the way to the live match, 0..100
        bool operator==(const CatchUp&) const = default;
    };
    void SetCatchUp(std::optional<CatchUp> catchUp);
    // A watched match's players and how far its set is: a bar at the bottom,
    // each side's flag and name in the middle of its half (a team's two
    // players one above the other), the games each side won between them
    // and above them which game of how many it is. Hidden while the menus or
    // the catch-up screen show. None hides it. While the HUD (SetHud) is on
    // the screen, which has the names and the games won, it is a small bar of
    // the flags and which game it is.
    struct Scorebug {
        struct Side {
            std::string name;
            std::string country; // its flag's code (overlay/flags.h), or empty
            int wins = 0;
            // A team's second player, under the first: an online partner,
            // or a guest at the first's computer (no flag, a lighter grey).
            std::string partner;
            std::string partner_country;
            bool partner_guest = false;
            bool operator==(const Side&) const = default;
        };
        Side home, away;
        bool set = false;    // a set of more games: the games won and the caption show
        std::string caption; // which game of how many
        // Whether the names and the games won show while our scoreboard is not
        // on the screen; if not, the bar is only there beside it.
        bool whole = true;
        bool operator==(const Scorebug&) const = default;
    };
    void SetScorebug(std::optional<Scorebug> scorebug);
    // A watched match between its games and after its last: a screen over the
    // whole picture (the finished game stands, or the next loads, behind it).
    // At the top its title, both players with their flags and in a set the
    // games each has won; under them pages in turn: the last game's score
    // with its captains, its stats side by side, and the set's games. With
    // `motion` each page's parts fly in. Over it only messages and the
    // performance numbers. None hides it.
    struct Results {
        struct Side {
            std::string name;    // the player, else the captain
            std::string country; // its flag's code (overlay/flags.h), or empty
            std::string captain; // the last game's captain, or empty
            int goals = 0;       // in the last game
            int wins = 0;        // games won in the set
            // A team's second player, as the scorebug's.
            std::string partner;
            std::string partner_country;
            bool partner_guest = false;
            bool operator==(const Side&) const = default;
        };
        Side home, away;
        bool set = false;      // a set of more games: the games won show
        bool score = true;     // the last game's score; false before a set's first game
        std::string upcoming;  // without a score: the game to come, large on its page
        std::string title;     // gold, at the top
        std::string headline;  // under the players: the set's winner, or empty
        std::string status;    // at the bottom: what comes next
        std::vector<std::string> actions; // buttons under it, side by side (their labels)
        int selected = 0;      // the button that is lit
        std::string score_title; // the score page's
        struct Row {
            std::string label;
            int home = 0, away = 0;
            bool percent = false;
            bool operator==(const Row&) const = default;
        };
        std::string stats_title;
        std::vector<Row> stats; // the stats page; none: no such page
        struct Game {
            std::string label;  // which game
            int home = 0, away = 0;
            bool operator==(const Game&) const = default;
        };
        std::string set_title;
        std::vector<Game> games; // the set's page; none: no such page
        bool motion = true;
        Clock::time_point since{}; // when it came up: its pages turn from then
        bool operator==(const Results&) const = default;
    };
    void SetResults(std::optional<Results> results);
#if defined(MSCHARGED_HAS_GAME_OVERLAY)
    // Recharged's HUD (ui/rui_hud.h): the match's scoreboard at the top of
    // the game's picture, under the menus; none hides it. Hidden under the
    // results and catch-up screens.
    void SetHud(std::optional<ui::HudModel> hud);
    // The HUD shows without the menus (a watched match has none): its fonts,
    // which are theirs, are made with the overlay's from the first frame on.
    void ShowHudAlone();
#endif
    // A watched match's buttons in the bottom-right corner (watch_bar.h), in
    // the menus' look: OPTIONS with its key, before it a replay's pause and
    // speeds with the one it plays at lit. Over everything of the match's, the
    // watch options too. `level`: how far they have faded in, 0 to 1.
    struct WatchBar {
        std::string options;        // its label
        std::string key;            // its key, or empty
        bool playback = false;      // a replay plays: its buttons show
        bool paused = false;
        int speed = kWatchNormal;   // the button of the speed it plays at, or goes on with
        int hover = -1;             // the button under the mouse
        bool chosen = false;        // or the one a controller lit: with an outline
        float level = 0.0f;
        bool operator==(const WatchBar&) const = default;
    };
    void SetWatchBar(std::optional<WatchBar> bar);
    // Where each was drawn last, in surface pixels (left, top, right,
    // bottom); none while it is not shown.
    const std::array<std::optional<std::array<float, 4>>, kWatchButtonCount>& WatchBarAreas() const
    {
        return watchAreas_;
    }
    // Where the results' buttons were drawn last, in surface pixels (left,
    // top, right, bottom); empty while none show.
    const std::vector<std::array<float, 4>>& ResultsActionAreas() const { return resultsActions_; }
    // The flags' atlas (overlay/flags.h) for the scorebug; without it a
    // country shows as its letters.
    void SetFlagAtlas(void* texture) { flagAtlas_ = texture; }
    // Recharged's menus, drawn while shown under the performance numbers and
    // messages; null for none.
    void SetMenus(HostMenus* menus);
    // Rebuild only when a displayed value, the message's fade or the window's
    // pixel size changes, and every call while the menus show. Unknown
    // measurements show N/A, including during the first sample window.
    void Update(std::uint32_t surface_width, std::uint32_t surface_height, Clock::time_point now);

private:
    void BuildFonts(float size, float menuScale);
    void DrawCatchUp(const CatchUp& catchUp, std::uint32_t surface_width, std::uint32_t surface_height, float size);
    void DrawScorebug(const Scorebug& scorebug, std::uint32_t surface_width, std::uint32_t surface_height, float size);
    void DrawScorebugFlags(const Scorebug& scorebug, std::uint32_t surface_width, std::uint32_t surface_height,
                           float size);
    void DrawWatchBar(const WatchBar& bar, std::uint32_t surface_width, std::uint32_t surface_height, float size,
                      const FpsOverlayLayout* bottomRightPerformance);
    void DrawResults(const Results& results, std::uint32_t surface_width, std::uint32_t surface_height, float size,
                     Clock::time_point now);

    std::optional<OverlayCorner> performance_;
    std::optional<platform::SystemUsageMonitor> usage_;
    std::vector<unsigned char> fontData_, menuFontData_;
    std::optional<int> value_;
    Network network_;
    std::string message_;
    std::optional<Hint> hint_, shownHint_;
    // The status cards: as the host gives them, and as shown (bottom first),
    // each with when it came, since when it fades out, and its lift above
    // the corner (now, at the start of its move, its goal).
    struct Card {
        Status status;
        Clock::time_point since{}, news{}; // came; a news card's time counts from `news`
        std::optional<Clock::time_point> leaving;
        bool given = true, spent = false, placed = false, ready = false;
        float raise = 0, from = 0, target = 0;
        Clock::time_point moved{};
        int opacity = 0;
    };
    struct DrawnCard {
        Status status;
        int opacity = 0;
        float raise = 0;
        bool hover = false;
        bool operator==(const DrawnCard&) const = default;
    };
    void UpdateCards(Clock::time_point now, bool shown, float cardSize);
    std::vector<Status> statuses_;
    std::vector<Card> cards_;
    std::vector<std::string> spent_; // news that faded out, while the host still gives them
    std::optional<Clock::time_point> cardsHidden_;
    std::vector<DrawnCard> shownCards_;
    std::string statusHover_;
    std::vector<StatusButton> statusButtons_;
    std::optional<SideButtons> sideButtons_, shownSideButtons_;
    Clock::time_point sideSince_{}, sideDrawn_{};
    int sideHover_ = -1;
    std::array<float, kSideButtonCount> sideLit_{}; // how far each has reached out, 0 to 1
    int shownSideOpacity_ = 0;
    void* sideSurface_ = nullptr; // their picture, made once
    std::string tipLabel_;
    std::vector<std::string> tips_;
    Clock::time_point tipsSince_{};
    std::string shownTip_;
    int shownTipOpacity_ = 0;
    int shownHintOpacity_ = 0;
    std::array<float, 4> shownPicture_{};
    std::array<std::optional<std::array<float, 4>>, kSideButtonCount> sideAreas_{};
    std::optional<CatchUp> catchUp_, shownCatchUp_;
    std::optional<Scorebug> scorebug_, shownScorebug_;
    std::optional<Results> results_, shownResults_;
    int shownResultsPage_ = -1;
    std::vector<std::array<float, 4>> resultsActions_;
    std::optional<WatchBar> watchBar_, shownWatchBar_;
    std::array<std::optional<std::array<float, 4>>, kWatchButtonCount> watchAreas_{};
    std::optional<OverlayArea> scorebugArea_; // where the scorebug was drawn last
    void* flagAtlas_ = nullptr, *shownFlagAtlas_ = nullptr;
    HostMenus* menus_ = nullptr;
    bool shownMenus_ = false;
    bool shownCursors_ = false;
    Clock::time_point messageShown_{};
    Clock::duration messageTime_ = kMessageTime;
    std::array<std::optional<int>, kMaxPerformanceMetrics> shownValues_{};
    std::size_t shownCount_ = 0;
    std::string shownMessage_;
    int shownOpacity_ = 0;
    bool drawn_ = false;
    std::uint32_t shownWidth_ = 0;
    std::uint32_t shownHeight_ = 0;
    float builtSize_ = 0.0f;
    float builtMenuScale_ = 0.0f;
    std::uint32_t settlingHeight_ = 0; // a window being resized: its height, and when that counts
    Clock::time_point settlesAt_{};
    ImFont* number_ = nullptr;
    ImFont* label_ = nullptr;
    ImFont* messageFont_ = nullptr;
    // A watched match's screens and bar, in the menus' font (Arial Bold):
    ImFont* watchedText_ = nullptr;    // their texts
    ImFont* catchUpFont_ = nullptr;    // the catch-up screen's score
    ImFont* scorebugName_ = nullptr;   // the scorebug's names
    ImFont* scorebugNumber_ = nullptr; // and its games won
    ImFont* resultsName_ = nullptr;    // the results screen's names
    ImFont* resultsRow_ = nullptr;     // its captains and stats' labels
    ImFont* resultsNumber_ = nullptr;  // its games won and stats
    ImFont* resultsScore_ = nullptr;   // its score (large)
#if defined(MSCHARGED_HAS_GAME_OVERLAY)
    // Recharged's menus' (bold): their title, plates, rows and small lines.
    ui::Fonts menuFonts_{};
    std::optional<ui::HudModel> hud_, shownHud_;
    bool hudAlone_ = false;
#endif
};

} // namespace mscharged::runtime
