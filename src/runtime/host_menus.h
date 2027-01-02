#pragma once

#include "bootstrap/sound_groups.h"
#include "platform/menu_snapshot.h"
#include "runtime/menu_input.h"
#include "ui/rui_kit.h"
#include "ui/rui_pages.h"
#include "ui/text_glow.h"

#include <array>
#include <chrono>
#include <functional>
#include <optional>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace mscharged::runtime {
// The trophy TOURNAMENT shows (eCupPersona: the Next Level Games cup's), and
// whose ceremony ends a tournament's last game.
inline constexpr int kTournamentTrophy = 5;


// The game's pictures as ImGui textures: the original, decoded once and kept
// (the overlay cannot free a texture), and a texture pack's replacement of
// it, looked up again now and then (a streamed one comes in a little later,
// at first as a small thumbnail). The menus' and the HUD's; a watched match
// has the HUD without the menus.
class GameTextures {
public:
    GameTextures(ChargedMenuTextureFunction texture, ChargedMenuTextureObjectsFunction textureObjects)
        : texture_(texture), textureObjects_(textureObjects) {}
    // The overlay's texture of a game texture, null when the game has none or
    // it cannot be read.
    void* Get(unsigned key);

private:
    using Clock = std::chrono::steady_clock;
    struct Texture {
        void* original = nullptr;
        bool decoded = false;
        void* replacement = nullptr;
        Clock::time_point looked{};
    };
    ChargedMenuTextureFunction texture_;
    ChargedMenuTextureObjectsFunction textureObjects_;
    std::unordered_map<unsigned, Texture> textures_;
};

// Recharged's menus in the look of the game's (the UI kit, src/ui): one TV
// set over the game, with a stack of pages in it.
// - The Recharged menu (F1 or HOME anywhere): ONLINE, OPTIONS, QUIT RECHARGED;
//   in a match SETTINGS and QUIT RECHARGED, what a match can use (issue #259),
//   and over one in play it pauses the game. In an online match the game's
//   pause opens the match menu instead (nothing pauses).
// - A question over everything (a challenge, a set's end): the prompt page.
// With the development switch "Override retail menus" they also stand in for
// the game's own:
// - The match's pause menu: the game's own scene, undrawn, drawn here with the
//   game's header, its buttons where its pointers find them and its players'
//   hands (the game keeps its input: pointing, hovering with its sound,
//   pressing, resuming). Its Audio and Visual Options open SETTINGS on SOUND
//   or DISPLAY in the same TV (the module takes those presses).
// - The front end's Options (the main menu's OPTIONS): the game's scene runs
//   undrawn (its camera move, its way back), and the OPTIONS hub stands in
//   for it: GAMEPLAY, SETTINGS, and CREDITS and BACK handed back to it.
// - The main menu's ONLINE (the globe): the ONLINE hub stands in for the
//   game's way (its login).
// - The game's own online menu (NINTENDO WFC CENTRAL), where the game comes
//   back to after an online match, a RANKED search's Back and the trophy
//   room's way out: the game's scene waits undrawn (issue #219) and the
//   ONLINE hub stands in for it, on QUICK PLAY after Play RANKED and on
//   PRIVATE MATCH after a set (SetOnlineLanding); its BACK leaves for the
//   main menu, as the game's Log Out.
// - The game's online draft screen, a RANKED search and its draft: the
//   game's scene runs undrawn (tweak patch 0140) and DOMINATION DRAFT stands
//   in for it, the players' cards in the TV (in the search the player's own
//   and the rows still to come); its BACK leaves the search as the screen's
//   own, while it can. The game's countdown stays in its corner.
// - The ONLINE hub's TOURNAMENT: into the trophy room, from the game's online
//   menu, or from the main menu (the game logs in on the way with the
//   player's own Mii, its Mii screens unseen), and the TOURNAMENT page over
//   it once the camera is on the trophy; its BACK (or B) goes back out, to
//   where it came from.
// While a page shows, the menus have the input (MenuInput::OpenPages): the
// D-pad, the arrows and the mouse light an item, A presses, left and right
// change a value, B goes back a page (to the pause menu, the cursor on the
// button that opened it), the pause button resumes the match from any page.
// The mouse and each player's Wii Remote that points at the picture draw the
// player's own hand (MenuInput::Hands); the pages follow the one that moved
// or pressed last. Use it on the presentation owner thread, between game
// frames.
class HostMenus {
public:
    using Clock = std::chrono::steady_clock;

    struct Game {
        ChargedMenuTextureFunction texture = nullptr;
        ChargedMenuCommandFunction command = nullptr;
        ChargedMenuTextureObjectsFunction texture_objects = nullptr;
    };
    // What of the pages' model the pages shown need this frame (building it
    // all costs; the rest stays as made).
    struct ModelNeeds {
        // Online and Ranked: an online page is in the stack, or the menu shows
        // outside a match (its ONLINE says how many friend requests wait).
        bool online = false;
        bool leaderboard = false; // the leaderboard shows (its data is fetched)
        bool stats = false;       // the player's records show (they are fetched)
        bool titles = false;      // the titles to pick show (they are fetched)
        bool stadiums = false;    // STADIUM PREFERENCES or how many are chosen shows (they are fetched)
        bool draft = false;       // DOMINATION DRAFT shows: its players' cards (ui::PageModel::draft)
        int draft_connection = 0; // and the RANKED queue's match is there (ChargedMenuSnapshot::draft_connection)
        std::int64_t rush_standings = 0; // the LEADERBOARD shows this Ranked Rush's standings (0: none)
        bool settings = false;    // the settings: the Settings or Training page shows
        bool live = false;        // WATCH LIVE, REPLAYS or their question shows: the games to watch
        // FIND A PLAYER looks for players by this part of a name (empty: it
        // doesn't): while its page is in the stack.
        std::string find_players;
    };
    // The host's side: each frame's model of the pages, and what to do with
    // a change of its settings and options.
    struct Host {
        // The pages' model (the overlay's: settings, options, Online, Ranked).
        std::function<void(ui::PageModel&, const ModelNeeds&)> model;
        // A picture's texture (an avatar, "mii:own", the flags), 0 for none.
        std::function<ImTextureID(const std::string&)> image;
        // What the player did on the online pages, by the model they were
        // drawn from; true when the menus close (the game is off to RANKED).
        std::function<bool(const overlay::OnlinePanelActions&, const overlay::RankedActions&,
                           const overlay::GameOverlayModel&)>
            online;
        // live: a slider being moved (applied now, saved once it stops).
        std::function<void(const overlay::GameSettingChange&)> setting;
        std::function<void(const overlay::GameOptionChange&)> option;
        // ACCOUNT's (a console's: ui::PageModel::account).
        std::function<void(const overlay::ConsoleProfileAction&)> account;
        // A save's own volume bars are lowered: Recharged's sound levels take
        // them over (TakeGameVolumes), as the menus then set them full.
        std::function<void(const GameVolumes&)> game_volumes;
        // The game ends, as when its window is closed (QUIT RECHARGED).
        std::function<void()> quit;
        // The TOURNAMENT page's model, each frame; `open` while the room's
        // pages are in the stack (the server is asked often only then); `shown`: the
        // key of the TOURNAMENT page on top (a tournament's id, empty for the
        // player's own). None: sample data.
        std::function<void(ui::TournamentModel&, bool open, const std::string& shown)> tournament;
        // The TOURNAMENTS page's model, each frame. None: the room opens
        // TOURNAMENT straight away.
        std::function<void(ui::TournamentListModel&)> tournaments;
        // TOURNAMENT's READY: the player's next set starts (true: the game
        // goes on from the trophy room into its RANKED search, and the pages
        // go). None, or false: nothing starts.
        std::function<bool()> tournament_ready;
        // TOURNAMENT's JOIN (true) or LEAVE (false), for the profile
        // server's tournaments. None: not shown.
        std::function<void(bool join)> tournament_entry;
        // The player forfeits the online match (the match menu's FORFEIT):
        // the host tells the server, then calls LeaveMatch. None: the match
        // is left at once.
        std::function<void()> forfeit;
        // WATCH LIVE's TUNE IN and REPLAYS: the game of that key
        // (ui::LiveModel) is watched, in a window of its own; the pages go.
        std::function<void(const std::string& key)> watch;
        // The menus of a watched match: F1 or HOME opens and closes WATCH
        // OPTIONS, their only page. The match stays in sight around a smaller
        // TV (its HUD at the top, its buttons at the bottom), and the mouse
        // keeps its system cursor.
        bool watching = false;
    };

    HostMenus(Game game, MenuInput& input, Host host);
    ~HostMenus();
    HostMenus(const HostMenus&) = delete;
    HostMenus& operator=(const HostMenus&) = delete;

    // A question over everything (a challenge, a set's end) while `prompt`
    // has one, as the prompt page; its answer once given (1 its first
    // button, 2 its second; B and BACK: its `back`), once. `pause`: a new one pauses
    // the offline match in play (the RANKED queue's offer).
    void SetPrompt(std::optional<overlay::OverlayPrompt> prompt, bool pause = false);
    // The offline match in play is quit for the RANKED match the queue found,
    // as its pause menu's QUIT and YES: true once sent (the game's pause
    // menu is at rest); else false (a prompt that paused it shows first).
    bool QuitMatch();
    // A match plays (offline or online), as the game's last snapshot says.
    bool InMatch() const { return menu_.match != 0; }
    // The paused offline match goes on (as its pause menu's Resume), if its
    // pause menu is at rest.
    void ResumeMatch();
    // The player waits in the RANKED queue: the game's main menu then hands
    // its cup and Striker Challenges over (tweak patch 0148) for a question
    // first (TakeStartQuestion).
    void SetQueueAsks(bool asks);
    // The main menu item (2 the cup, 3 the Striker Challenges) the player
    // pressed while queued, once: the question whether to leave the queue
    // for it.
    std::optional<int> TakeStartQuestion() { return std::exchange(startQuestion_, std::nullopt); }
    // The main menu item goes on as the player pressed it (the queue left).
    void PressMainItem(int item);
    // The RANKED queue's match fell through on the way: DOMINATION DRAFT's
    // search is left for the main menu, as its BACK leaves it (when it can),
    // whatever lies over it. 1: left; 0: not yet (it connects); -1: no
    // DOMINATION DRAFT.
    int LeaveDraftForQueue();
    std::optional<int> TakePromptAnswer();
    // The stadium the player stepped to on the prompt's row (OverlayPrompt::
    // stadium; the prompt shows it at once), once.
    std::optional<std::string> TakePromptStadium();
    // The party's second player at this computer (P2), by the WPAD channel
    // of their controller (-1 for none): the party bar shows them, and their
    // hold of - takes them out.
    void SetPartyGuest(int channel) { partyGuest_ = channel; }
    // While the party bar shows: + held for a second on a channel after the
    // first (a second controller) makes its player P2, - held on P2's takes
    // them out. The channel that joined (-1: P2 out), once.
    std::optional<int> TakePartyGuest() { return std::exchange(partyGuestTaken_, std::nullopt); }
    // Every page goes (a set going on into the game).
    void CloseAll();
    // The corner's box about friends was clicked: the Recharged menu opens
    // on FRIEND LIST, with ONLINE under it (B goes back through them).
    // Nothing while a page or a question shows.
    void OpenFriends();
    // The main menu's WATCH LIVE button: the games being played now, over the
    // main menu. Nothing while a page or a question shows.
    void OpenLive();
    // Its REPLAYS button: the player's replays, the same way.
    void OpenReplays();
    // A party invite was accepted here: ONLINE shows, with the party bar
    // (the player sees the party they joined). Over the main menu as its
    // globe opens it; out of the Options to the main menu first; back to
    // ONLINE when it is under the pages; over any other screen of the front
    // end as the Recharged menu's ONLINE. Nothing in a match.
    void ShowParty();
    // A watched match's menus (Host::watching), and WATCH OPTIONS opened or
    // closed by its button in the corner.
    bool Watching() const { return host_.watching; }
    void ToggleWatchOptions(int channel = -1);
    // A page of `id` is in the stack.
    bool HasPage(ui::PageId id) const;
    // The page on top is of `id`: its key ("" for one without); none otherwise.
    std::optional<std::string> TopPageKey(ui::PageId id) const;
    // The set READY started is done, or its search was left: still in the
    // trophy room, its page comes again; out of it (the walk left the
    // game's online menu, `from_match` or not), the room is asked again
    // once the game's online menu is at rest (the game comes back to it).
    void TournamentSetDone(bool from_match);
    // A tournament set READY asked for goes (both players are ready): it goes
    // on from the trophy room, which stays; only the pages go.
    void TournamentSetStarts();
    // The trophy room shows (its camera there), as the game's last snapshot says.
    bool InTrophyRoom() const;
    // Where the ONLINE hub standing in for the game's online menu opens the
    // next time it comes (once): ui::PageId::Play (QUICK PLAY, after Play
    // RANKED) or ui::PageId::PrivateMatch (after a set of the
    // player's); ui::PageId::Online, the hub itself, otherwise.
    void SetOnlineLanding(ui::PageId page);
    // The Recharged menu has opened from its keys (F1, HOME, F2) in this run.
    bool KeyOpened() const { return keyOpened_; }
    // The game leaves the online match the player forfeited (Host::forfeit).
    void LeaveMatch();
    // Each host frame, after the game's frame and MenuInput::Service: the
    // game's menu as it is now (null with the switch off).
    void Service(const ChargedMenuSnapshot* menu, Clock::time_point now);
    bool IsShown() const { return shown_; }
    // Inside the host overlay's ImGui frame while shown.
    void Draw(float width, float height, const ui::Fonts& fonts);
    // The host draws something of its own on the game's menus (the
    // main menu's side buttons): the game hands its players'
    // cursors over (CHARGED_MENU_CURSORS_ON_TOP) for DrawGameCursors to
    // draw them on top, its menus left as they are.
    void SetCursorsOnTop(bool on);
    // The game left its players' cursors out of the frame just read and Draw
    // does not draw them (no page of these shows): DrawGameCursors does.
    bool GameCursorsToDraw() const;
    // Those cursors as the game drew them, last in the host overlay's ImGui
    // frame: over everything of the host's.
    void DrawGameCursors(float width, float height);
    // The main menu's player as the game's main menu takes them (its buttons'
    // way), for the host's own things on it (its side buttons), in the
    // overlay's surface pixels (`width` x `height`): where they point (their
    // hand: a Wii Remote, a gamepad's pointer, the mouse where it is theirs),
    // none while the main menu is not at rest or they point nowhere.
    std::optional<ImVec2> MainMenuPointer(float width, float height) const;
    // Where their last A press on the main menu at rest was, once per new
    // press since the last call (the game's menu took it too); none without.
    std::optional<ImVec2> TakeMainMenuPress(float width, float height);
    // The overlay's texture of a game texture, made once (0 when the game has
    // none or it cannot be read), a texture pack's image of it when there is
    // one. Recharged's HUD draws the game's pictures with it too.
    void* Texture(unsigned key);

private:
    // How a page at the stack's bottom came (the pages over it came from it).
    enum class Origin {
        None,      // opened from another page
        Recharged, // the Recharged menu (F1, HOME) or the online match's menu
        Pause,     // the pause menu's Audio or Visual Options, or a training match's TRAINING OPTIONS
        Anchored,  // stands in for the front end's Options scene
        Wheel,     // stands in for the main menu's globe
        TrophyRoom, // over the trophy room (TOURNAMENT)
        OnlineMenu, // stands in for the game's online menu (its scene undrawn, issue #219)
        Draft,      // stands in for the game's online draft screen (its scene undrawn, tweak patch 0140)
    };
    // TOURNAMENT's way into the trophy room.
    enum class TournamentWay {
        None,
        Walk, // from the main menu: the room asked, through the game's login unseen until it is in
        Room, // from the game's online menu: the room asked, until the camera is on the trophy
    };
    struct Page {
        ui::PageId id;
        int category = 0; // the one shown of its categories
        std::string key;  // which (a player's)
        Origin origin = Origin::None;
        ui::ListState list;
    };
    // One Draw's timing (the game's MENU IN / MENU OUT) and where the game's
    // picture is.
    struct Frame {
        float elapsed, dim, drop, content, pageIn;
        float unit;    // screen pixels per front end unit
        // Across, for what the game draws (its cursors): its units are
        // narrower than high in widescreen (854 across the picture, 448 up).
        float unitAcross;
        ImVec2 middle; // the picture's middle on the screen
        float width;   // the picture's width on the screen
        ImVec2 FromUnits(float x, float y) const { return {middle.x + x * unit, middle.y - y * unit}; }
        ImVec2 ToUnits(ImVec2 at) const { return {(at.x - middle.x) / unit, (middle.y - at.y) / unit}; }
        ImVec2 FromGameUnits(float x, float y) const { return {middle.x + x * unitAcross, middle.y - y * unit}; }
        ImVec2 ToGameUnits(ImVec2 at) const { return {(at.x - middle.x) / unitAcross, (middle.y - at.y) / unit}; }
    };
    // The TV as this Draw lays it out.
    struct Tv {
        ui::Painter set, screen, body; // the frame; what sits on the screen; the page's content
        float half;                    // the frame's half width
        float screenBottom;
        float contentTop; // where the page's items start
        bool compact;     // a question's TV
    };

    // F1, HOME, F2 or the game's pause (MenuInput::SetMenuKeys).
    void MenuKey(MenuInput::MenuKey key, int channel);
    void Command(int kind, int which = 0, int value = 0);
    void Play(ui::Sound sound);
    void Push(ui::PageId id, int category = 0, std::string key = {}, Origin origin = Origin::None);
    void Pop();
    // All pages go (the Recharged menu closing, the match resuming); the game's
    // own options are saved when a page changed them.
    void ClearPages();
    // Whether a page that came from `origin` is in the stack.
    bool Opened(Origin origin) const;
    bool RechargedOpen() const { return Opened(Origin::Recharged); }
    // The Recharged menu and its pages go, back to what was open under it.
    void CloseRecharged();
    // On the way out of a forfeited match: the pages stay as they are.
    bool Leaving() const;
    void Apply(const ui::PageActions& actions, bool live, const overlay::GameOverlayModel& model);
    void Back();
    // Back to the nearest page `id` under the one on top; without one, back a page.
    void BackTo(ui::PageId id);
    void Resume();
    // The match's pause menu is under the pages (Recharged's or the game's own).
    bool PauseUnder() const { return menu_.pause_under != 0; }
    // A match started or ended: the Recharged menu's buttons change, and the
    // pages a match does not have (LeftOutOfMatch) go from the stack while
    // one is played.
    void ServiceMatchPages(Clock::time_point now);
    // The game's own volume bars, which no menu shows any more, into
    // Recharged's sound levels when a save has them lowered (issue #257).
    void ServiceGameVolumes();
    // The prompt's page on top while it asks; gone once it doesn't.
    void ShowPrompt(Clock::time_point now);
    void* NoiseTexture();

    // Draw's steps.
    Frame Locate(float width, float height, Clock::time_point now) const;
    Tv LayOut(const Frame& frame, Clock::time_point now);
    void DrawHeader(const Frame& frame, const Tv& tv);
    ModelNeeds Needs() const;
    void BuildModel(ui::PageModel& model);
    ui::Input ReadInput();
    // The page on top with its categories and footer, then what the player
    // did; whether the hand is over an item.
    bool DrawTopPage(const Tv& tv, const ui::Fonts& fonts, const ui::Input& in, const ui::PageModel& model,
                     Clock::time_point now);
    void DrawPauseButtons(const Frame& frame, const Tv& tv, const ui::Fonts& fonts);
    void DrawHands(const Frame& frame, const ui::Input& in, bool overItem);
    // One quad of a cursor as the game drew it, moved by (dx, dy) units.
    void DrawCursorQuad(ImDrawList* draw, const Frame& frame, const ChargedMenuSnapshot::Quad& quad, float dx,
                        float dy);
    // The hand the mouse draws: the keyboard player's, else the one of the
    // player the game's menus follow, else any player's.
    const std::vector<ChargedMenuSnapshot::Quad>& MouseHand() const;

    Game game_;
    MenuInput& input_;
    Host host_;
    ChargedMenuSnapshot menu_{};
    bool known_ = false; // menu_ is the game's (else all zero)
    bool inMatch_ = false; // a match is played (menu_.match), as the pages have it
    float feHeight_ = 448.0f; // the game's front end: its screen is 448 rows
    float feWidth_ = 0.0f;    // and its picture this many units across (0: not known yet)
    std::vector<Page> pages_;
    // The front end's Options hub went (BACK, CREDITS): it comes again only
    // with the scene's next visit.
    bool anchorDone_ = false;
    // CREDITS chosen over the main menu: its OPTIONS were pressed, the
    // Options' Credits follow once that scene takes input (until then).
    std::optional<Clock::time_point> creditsWalk_;
    // The party bar: P2's channel, the hold of + or - under way (its channel,
    // since when, done until released) and what it gave, to take.
    int partyGuest_ = -1;
    int partyHold_ = -1;
    bool partyHoldLeave_ = false, partyHoldDone_ = false;
    Clock::time_point partyHoldSince_{};
    std::optional<int> partyGuestTaken_;
    // The holds of + and - for the frame (the bar's ring: 0-1, and whose).
    float ServicePartyHolds(const ui::PageModel& model, Clock::time_point now, int* member);
    // The bar shows: an online page is in the stack, the server knows parties.
    bool PartyBarShown(const ui::PageModel& model) const;
    // The prompt: its question, its answer to take. One that went still
    // shows on its page until the next Service takes the page away: the
    // frame between (which a game loading can hold on the screen) would
    // otherwise show an empty page.
    std::optional<overlay::OverlayPrompt> prompt_, promptGone_;
    std::optional<int> promptAnswer_;
    std::optional<std::string> promptStadium_;
    // TOURNAMENT's way into the trophy room, since when.
    TournamentWay tournament_ = TournamentWay::None;
    bool tournamentPage_ = false; // TournamentSetDone: the page comes again in the room
    // The way into the room ends on the player's own TOURNAMENT (their set's
    // card asked, or the room comes again after a set).
    bool tournamentOwn_ = false;
    // The room's BACK goes to the main menu (it came from there), not to the
    // game's online menu.
    bool roomFromMain_ = false;
    std::string bracketPicked_; // the BRACKET's set whose games are listed
    // TournamentSetDone: the room again until then (none: not asked).
    std::optional<Clock::time_point> tournamentReturn_;
    Clock::time_point tournamentSettled_{}; // TournamentSetDone: the room's state taken from then
    ui::TournamentModel tournamentModel_;
    ui::TournamentListModel tournamentListModel_;
    // The room's first page: TOURNAMENTS (with the player's own TOURNAMENT
    // over it after a set, `own`), or TOURNAMENT alone without a list.
    void PushRoomPages(bool own);
    Clock::time_point tournamentAt_{};
    void Tournament(TournamentWay way);
    // The trophy room's way: follows the game (its login, the room's camera).
    void ServiceTournament(Clock::time_point now);
    // The ONLINE hub in place of the game's online menu: once the menu is at
    // rest with nothing of ours over it, a moment (an action that closed these
    // pages takes the game away from it first); gone with the menu.
    void ServiceOnlineMenu(Clock::time_point now);
    // ShowParty's way to ONLINE, once the prompt has gone.
    void ServicePartyShow(Clock::time_point now);
    // ShowParty asked since then (to give up after a while), the Options
    // left for it.
    std::optional<Clock::time_point> partyShow_;
    bool partyShowLeftOptions_ = false;
    // DOMINATION DRAFT in place of the game's online draft screen: from the
    // screen's start (nothing of ours over it) until it goes.
    void ServiceDraft();
    std::optional<Clock::time_point> onlineRestSince_;
    ui::PageId onlineLanding_ = ui::PageId::Online; // SetOnlineLanding
    // The game hands its players' cursors over while a page shows, and for
    // the host's own things on its menus (SetCursorsOnTop).
    bool cursors_ = false;
    bool cursorsOnTop_ = false;
    ui::PageState pageState_;
    std::optional<unsigned> taken_; // the module's count of taken presses, once known
    std::optional<bool> queueAsks_; // what the module was told (CHARGED_MENU_QUEUE_ASKS)
    std::optional<int> startQuestion_; // a main menu item taken for the queue's question
    std::optional<unsigned> mainPresses_; // its count of the main menu's presses (TakeMainMenuPress), once known
    int channel_ = -1;
    bool pausePress_ = false;
    bool capturePageShown_ = false; // RECHARGED_CAPTURE_PAGE opened its page
    // RECHARGED_CAPTURE_PAGE=draft opened DOMINATION DRAFT with made-up
    // players: in a search (0) or in the draft (1).
    std::optional<int> draftSample_;
    bool keyOpened_ = false;        // KeyOpened
    // The player forfeited the online match: on the way out (the game leaves
    // it once the host has told the server).
    bool forfeitAsked_ = false;
    // The game's own options changed on a page: saved when it goes.
    bool gameChanged_ = false;
    // ServiceGameVolumes took a save's bars: full in the game, but in its save
    // only once the game saves next.
    bool gameVolumesTaken_ = false;
    // A slider moved live: its change again, saved, once it rests.
    std::optional<overlay::GameSettingChange> pendingSave_;
    Clock::time_point lastLive_{};
    // The TV: shown, since when; leaving (its MENU OUT), since when; the
    // page on top since when (its content comes in).
    bool shown_ = false, leaving_ = false;
    Clock::time_point shownAt_{}, leavingAt_{}, pageAt_{};
    // The frame's half width now (design pixels): it widens for the pages
    // with categories and narrows again.
    float halfWidth_ = ui::kStandardHalfWidth;
    // The screen's and the frame's bottom edges (a question's TV is shorter),
    // and when the TV was last drawn (it opens at its size).
    float screenBottom_ = ui::kScreenBottom, frameBottom_ = ui::kFrameBottom;
    Clock::time_point drawnAt_{};
    bool blurred_ = false;
    // The mouse moved since the pages took the input: its hand shows. Moving
    // is told from where it was when they took it (ImGui's own delta misses
    // the first event after an unknown position).
    bool pointerShown_ = false;
    std::optional<ImVec2> lastPointer_;
    // The player whose hand the pages follow (MenuInput::Hands), -1 the mouse.
    int pointerHand_ = -1;
    // The last hand of each player as the game drew it, around its pointer,
    // and this frame's (kept between frames for their room).
    std::array<std::vector<ChargedMenuSnapshot::Quad>, 4> hands_, newHands_;
    GameTextures textures_;
    void* noise_ = nullptr;
    bool noiseMade_ = false;
    // The titles' glows (mariostrikers.gg's blur), a texture each: kept too.
    ui::TextGlows glows_;
    // The game's header picture once seen (the front end has none of its own).
    void* header_ = nullptr;
};

} // namespace mscharged::runtime
