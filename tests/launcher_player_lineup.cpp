#include "launcher/player_lineup.h"

#include <cstdio>
#include <stdexcept>
#include <string>

using namespace mscharged::launcher;

namespace
{
void Require(bool condition, const std::string& message)
{
    if (!condition) throw std::runtime_error(message);
}

void RequireNote(const std::string& note, const std::string& expected)
{
    Require(note == expected, "Note \"" + note + "\" is not \"" + expected + "\"");
}

void RequireBrief(const ControllersBrief& brief, const std::string& missing, const std::string& instead)
{
    Require(brief.missing == missing && brief.instead == instead,
            "Brief \"" + brief.missing + " / " + brief.instead + "\" is not \"" + missing + " / " + instead + "\"");
}

const std::string kRemote = "remote-9ce635c69076";
const std::string kOtherRemote = "remote-0019fd1a2b3c";
auto Connected(bool value) { return [value](const std::string&) { return value; }; }
} // namespace

int main()
{
    try
    {
        // A single player whose Wii Remote is off: keyboard & mouse stands in
        // as player 1, and the Remote joins as player 1 when it connects.
        std::array<std::string, 4> players{kRemote, "off", "off", "off"};
        auto lineup = PredictLineup(players, Connected(false), 0);
        Require(lineup.missing[0] && lineup.player[0] == 0 && lineup.keyboard_stands_in,
                "A missing remote keeps player 1, keyboard & mouse stands in");
        RequireNote(MissingControllersNote(players, lineup),
                    "Player 1's Wii Remote is not connected. It joins when it connects; until then keyboard & mouse "
                    "play as player 1.");
        RequireBrief(MissingControllersBrief(players, lineup), "Wii Remote not connected",
                     "keyboard & mouse plays until then");
        // Not checked yet (or connected): nothing is missing and nothing is said.
        lineup = PredictLineup(players, Connected(true), 0);
        Require(!lineup.missing[0] && lineup.player[0] == 0 && !lineup.keyboard_stands_in, "Connected remote plays");
        RequireNote(MissingControllersNote(players, lineup), "");
        RequireBrief(MissingControllersBrief(players, lineup), "", "");

        // Player 2's DolphinBar remote is missing: it keeps player 2.
        players = {"keyboard", "remote2", "off", "off"};
        lineup = PredictLineup(players, Connected(false), 0);
        Require(!lineup.missing[0] && lineup.missing[1] && lineup.player[0] == 0 && lineup.player[1] == 1 &&
                    !lineup.keyboard_stands_in,
                "Player 2 waits as player 2");
        RequireNote(MissingControllersNote(players, lineup),
                    "Player 2's Wii Remote is not connected. It joins as player 2 when it connects.");
        RequireBrief(MissingControllersBrief(players, lineup), "Player 2's Wii Remote not connected",
                     "joins when it connects");

        // Gamepads stay in gamepad order, as in the game: with one connected,
        // gamepad 1 plays (as player 1) and player 1's gamepad 2 joins as
        // player 2.
        players = {"gamepad2", "gamepad1", "off", "off"};
        lineup = PredictLineup(players, Connected(true), 1);
        Require(lineup.missing[0] && !lineup.missing[1] && lineup.player[1] == 0 && lineup.player[0] == 1,
                "Gamepad players keep gamepad order");
        RequireNote(MissingControllersNote(players, lineup),
                    "Player 1's gamepad 2 is not connected. It joins as player 2 when it connects.");
        RequireBrief(MissingControllersBrief(players, lineup), "Player 1's gamepad 2 not connected",
                     "joins when it connects");
        Require(!PredictLineup(players, Connected(true), 2).missing[0], "Two gamepads: both play");

        // Two missing, two connected: the connected ones close up, the
        // missing ones follow in lineup order.
        players = {kRemote, "keyboard", kOtherRemote, "gamepad1"};
        lineup = PredictLineup(players, [](const std::string& id) { return id == kOtherRemote; }, 0);
        Require(lineup.missing[0] && !lineup.missing[1] && !lineup.missing[2] && lineup.missing[3] &&
                    lineup.player[1] == 0 && lineup.player[2] == 1 && lineup.player[0] == 2 && lineup.player[3] == 3,
                "The others close up in order");
        RequireNote(MissingControllersNote(players, lineup),
                    "Player 1's Wii Remote and player 4's gamepad 1 are not connected. They join as players 3 and 4 "
                    "when they connect.");
        RequireBrief(MissingControllersBrief(players, lineup), "2 controllers not connected",
                     "they join when they connect");

        // The longest note: every controller missing, nobody to close up.
        players = {kRemote, "gamepad1", "off", "off"};
        lineup = PredictLineup(players, Connected(false), 0);
        Require(lineup.missing[0] && lineup.missing[1] && lineup.player[0] == 0 && lineup.player[1] == 1 &&
                    lineup.keyboard_stands_in,
                "Worst case: keyboard & mouse stands in, both wait in order");
        RequireNote(MissingControllersNote(players, lineup),
                    "Player 1's Wii Remote and player 2's gamepad 1 are not connected. They join when they connect; "
                    "until then keyboard & mouse play as player 1.");
        RequireNote(MissingControllersNote({"keyboard", "off", "off", "off"}, PredictLineup({"keyboard", "off", "off", "off"}, Connected(false), 0)),
                    "");
        // A gamepad alone: its own name, capitalised.
        players = {"gamepad1", "off", "off", "off"};
        RequireBrief(MissingControllersBrief(players, PredictLineup(players, Connected(false), 0)), "Gamepad 1 not connected",
                     "keyboard & mouse plays until then");

        // Controllers in a GameCube adapter (Wii U mode), by port (#243).
        using namespace mscharged;
        Require(GamepadSlotOf("gamepad1") == 0 && GamepadSlotOf("gamepad4") == 3 && GamepadSlotOf("gamecube1") == 4
                    && GamepadSlotOf("gamecube4") == 7 && GamepadSlotOf("gamecube5") == -1 && GamepadSlotOf("gamecube0") == -1
                    && GamepadSlotOf("gamecube") == -1 && GamepadSlotOf("gamepad5") == -1 && GamepadSlotOf("keyboard") == -1
                    && GamepadSlotOf("") == -1 && GamepadSlotOf("off") == -1 && GamepadSlotOf(kRemote) == -1,
                "A gamepad's id gives another slot");
        for (std::size_t slot = 0; slot < kGamepadSlots; ++slot)
            Require(GamepadSlotOf(GamepadSlotId(slot)) == int(slot) && IsGameCubeSlot(slot) == (slot >= 4)
                        && GamepadSlotNumber(slot) == slot % 4 + 1,
                    "A slot's id does not lead back to it");
        Require(GameCubePortSlot(0) == 4 && GameCubePortSlot(3) == 7 && !IsGameCubeSlot(8)
                    && GamepadSlotText(1) == "Gamepad 2" && GamepadSlotText(5) == "GameCube controller 2",
                "An adapter port's slot or name differs");
        // Its controller answers by port; the gamepads counted are the others,
        // so one gamepad connected is gamepad 1 whatever is in the adapter.
        players = {"gamecube2", "gamepad1", "gamecube1", "off"};
        const auto port2 = [](const std::string& id) { return id == "gamecube2"; };
        lineup = PredictLineup(players, port2, 1);
        Require(!lineup.missing[0] && !lineup.missing[1] && lineup.missing[2] && lineup.player[0] == 0
                    && lineup.player[1] == 1 && lineup.player[2] == 2 && !lineup.keyboard_stands_in,
                "An adapter port plays when its controller is there");
        RequireNote(MissingControllersNote(players, lineup),
                    "Player 3's GameCube controller (port 1) is not connected. It joins as player 3 when it connects.");
        RequireBrief(MissingControllersBrief(players, lineup), "Player 3's GameCube controller (port 1) not connected",
                     "joins when it connects");
        lineup = PredictLineup(players, port2, 0);
        Require(lineup.missing[1] && lineup.missing[2] && lineup.player[0] == 0, "An adapter controller counted as gamepad 1");
        players = {"gamecube3", "off", "off", "off"};
        lineup = PredictLineup(players, port2, 1);
        Require(lineup.missing[0] && lineup.keyboard_stands_in, "Another gamepad stood in for the adapter's controller");
        RequireBrief(MissingControllersBrief(players, lineup), "GameCube controller (port 3) not connected",
                     "keyboard & mouse plays until then");
        // An adapter controller nobody chose changes nothing in the lineup.
        lineup = PredictLineup({"keyboard", "off", "off", "off"}, Connected(true), 0);
        Require(lineup.player == std::array<int, 4>{0, -1, -1, -1} && !lineup.keyboard_stands_in,
                "Keyboard & mouse alone stay player 1");

        Require(JoinList({"a"}) == "a" && JoinList({"a", "b"}) == "a and b" && JoinList({"a", "b", "c"}) == "a, b and c",
                "Lists read naturally");

        // The game's PLAYERS page: a choice swaps with the player who had the
        // controller, OFF takes a player out and the others move up, and
        // nobody left means keyboard & mouse as player 1.
        using mscharged::platform::ChoosePlayer;
        using Lineup = std::array<std::string, 4>;
        Require(ChoosePlayer({"keyboard", "gamepad1", "off", "off"}, 0, "gamepad1") ==
                    Lineup{"gamepad1", "keyboard", "off", "off"},
                "Choosing another player's controller swaps the two");
        Require(ChoosePlayer({"keyboard", "gamecube1", "gamecube2", "off"}, 0, "gamecube2") ==
                    Lineup{"gamecube2", "gamecube1", "keyboard", "off"},
                "Adapter controllers swap like any other");
        Require(ChoosePlayer({"keyboard", "gamepad1", "off", "off"}, 2, kRemote) ==
                    Lineup{"keyboard", "gamepad1", kRemote, "off"},
                "A free controller takes the player");
        Require(ChoosePlayer({"keyboard", "off", "off", "off"}, 3, kRemote) == Lineup{"keyboard", kRemote, "off", "off"},
                "Players close up from player 1");
        Require(ChoosePlayer({"keyboard", "gamepad1", kRemote, "off"}, 0, "off") ==
                    Lineup{"gamepad1", kRemote, "off", "off"},
                "OFF takes the player out and the others move up");
        Require(ChoosePlayer({"gamepad1", "off", "off", "off"}, 0, "off") == Lineup{"keyboard", "off", "off", "off"},
                "Nobody left: keyboard & mouse are player 1");
        Require(ChoosePlayer({"", "gamepad2", "off", "off"}, 1, "gamepad2") == Lineup{"gamepad2", "off", "off", "off"},
                "Empty entries count as off");
        // Changed while the game runs: the connected ones close up, the
        // others wait in order.
        const auto live = mscharged::platform::PlanPlayers(Lineup{"gamepad1", "keyboard", kRemote, "off"},
            [](const std::string& id) { return id == kRemote; });
        Require(live.channel[1] == 0 && live.channel[2] == 1 && live.channel[0] == 2 && live.waiting[0] &&
                    !live.waiting[2] && !live.keyboard_stands_in,
                "A live change places players by the start rule");
        // Keyboard & mouse alone hand player 1 to a controller that joins;
        // a lineup chosen with a controller in it stays.
        using mscharged::platform::KeyboardAlone;
        Require(KeyboardAlone({"keyboard", "off", "off", "off"}) && KeyboardAlone({"keyboard", "", "", ""}),
                "Keyboard & mouse alone is the default lineup");
        Require(!KeyboardAlone({"keyboard", "gamepad1", "off", "off"}) && !KeyboardAlone({"gamepad1", "off", "off", "off"})
                    && !KeyboardAlone({"keyboard", "off", "off", kRemote}),
                "A lineup with a controller stays as chosen");
        // A Steam Deck with a pad: its built-in controls and the pad join
        // together. The first takes player 1, the other keeps playing; the
        // one pressed first takes player 1 while player 1's is unused.
        using mscharged::platform::ControllerForPlayer1;
        const Lineup deck{"keyboard", "gamepad1", "gamepad2", "off"};
        const std::array<bool, 4> none{};
        Require(ControllerForPlayer1(deck, none, 0xE) == 1, "The controller that joined first takes player 1");
        const auto handed = ChoosePlayer(deck, 0, "gamepad1");
        Require(handed == Lineup{"gamepad1", "keyboard", "gamepad2", "off"},
                "Keyboard & mouse take its place, the other controller keeps playing");
        Require(ControllerForPlayer1(handed, none, 1u << 2) == 2 &&
                    ChoosePlayer(handed, 0, "gamepad2") == Lineup{"gamepad2", "keyboard", "gamepad1", "off"},
                "The controller pressed first takes player 1 from the unused one");
        Require(ControllerForPlayer1(handed, none, 1u << 1) == -1 && ControllerForPlayer1(handed, none, 0) == -1 &&
                    ControllerForPlayer1(handed, {false, false, true, false}, 1u << 2) == -1 &&
                    ControllerForPlayer1({"keyboard", "off", kRemote, "off"}, none, 0xE) == 2,
                "Keyboard & mouse, nobody or a controller not connected never take player 1; a Remote does");
        // The mouse beside a controller (issue #235): player 1's, however many
        // play; keyboard & mouse keep it for themselves.
        using mscharged::platform::MousePointerChannel;
        Require(MousePointerChannel({"gamepad1", "", "", ""}) == 0 && MousePointerChannel({kRemote, "off", "off", "off"}) == 0,
                "The mouse points for a controller playing alone");
        Require(MousePointerChannel({"gamepad2", "gamepad1", "", ""}) == 0 &&
                    MousePointerChannel({"gamepad1", kRemote, kOtherRemote, "gamepad2"}) == 0,
                "The mouse points for player 1 with more controllers in the lineup");
        Require(MousePointerChannel({"gamepad1", "keyboard", "", ""}) == -1 && MousePointerChannel({"keyboard", "", "", ""}) == -1 &&
                    MousePointerChannel({"", "", "", ""}) == -1,
                "The mouse is keyboard & mouse's while they play, and nobody's without players");
        // Keyboard & mouse beside player 1's controller: whose hand the mouse
        // moves by what the game shows.
        using mscharged::platform::MouseHand;
        using mscharged::platform::MouseMovesPlayer1;
        MouseHand hand;
        hand.keyboard = 2;
        hand.player1 = true;
        hand.waiting = 0b1110; // the main menu takes player 1's hand only
        Require(MouseMovesPlayer1(hand, false) && MouseMovesPlayer1(hand, true), "A menu of player 1's takes the mouse");
        hand.waiting = 0b1111; // a screen comes or goes
        Require(!MouseMovesPlayer1(hand, false) && MouseMovesPlayer1(hand, true), "No hand counts: the mouse stays where it is");
        hand.waiting = 0; // choosing captains
        Require(!MouseMovesPlayer1(hand, true), "Where every hand counts the mouse is keyboard & mouse's");
        hand.choosing_sides = true;
        hand.player1_points = true;
        Require(!MouseMovesPlayer1(hand, true), "Keyboard & mouse join a side with the mouse");
        hand.player1_points = false;
        Require(MouseMovesPlayer1(hand, false), "The mouse joins a side for a Remote without a sensor bar first");
        hand.sides[0] = 0;
        Require(!MouseMovesPlayer1(hand, true), "Then keyboard & mouse can join");
        hand.choosing_sides = false;
        hand.match = true;
        Require(MouseMovesPlayer1(hand, false), "Keyboard & mouse without a side: the mouse is player 1's in the match");
        hand.match_menu = true;
        Require(MouseMovesPlayer1(hand, false), "And in its pause menu");
        hand.sides[2] = 1;
        Require(!MouseMovesPlayer1(hand, true), "Keyboard & mouse's own hand in the pause menu of their match");
        hand.waiting = 0b1110;
        Require(MouseMovesPlayer1(hand, false), "A question only player 1 answers takes the mouse");
        hand.match_menu = false;
        Require(!MouseMovesPlayer1(hand, true), "Keyboard & mouse that play the match keep their mouse");
        hand = {};
        hand.waiting = 0b1110;
        hand.keyboard = 1;
        Require(!MouseMovesPlayer1(hand, true), "Nobody's hand to move without player 1's controller");
        hand.player1 = true;
        hand.keyboard = 0;
        Require(!MouseMovesPlayer1(hand, true), "Keyboard & mouse as player 1 have their own mouse");
        std::puts("Launcher player lineup passed (missing remotes and gamepads wait, gamepad order, close-up, "
                  "stand-in, notes, short notes, in-game choices, keyboard alone, the mouse beside player 1).");
        return 0;
    }
    catch (const std::exception& error)
    {
        std::fprintf(stderr, "%s\n", error.what());
        return 1;
    }
}
