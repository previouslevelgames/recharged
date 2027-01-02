# Replays

Recharged keeps the matches you play as replays, offline and online. You can
watch a match again from the launcher or the main menu, as fast as four times the normal speed,
look through its stats (goals, shots, items, each player's numbers), or send
the file to a friend who has the same game.

## What is recorded

- **Recorded:** Domination matches (exhibition matches), the
  matches of the Road to the Striker Cup, and online and LAN matches: each
  game of a set is a replay of its own, with every player's inputs as the
  match confirmed them.
- **Not recorded:** Training, the Striker Challenges, Strikers 101 and the demo matches
  of the title screen.

A replay is written when its match ends, or when you close the game during
the match. A match left within its first second is not kept. Replays go to the
`replays` folder beside the program:

```
replays/replay_20261122-172740.msc   (the date and time the match ended)
```

A replay is small, about 5 KB per minute of play. It holds what the match
started from (the teams, stadium, rules, cheats, gameplay tweaks and the
match's random seed), the inputs of every human player and the match's stats.
The CPU players need no inputs: the game makes the same decisions again from
the same start. A replay holds no account or save data; an online match's
replay names its two players (their profile names in a set, else their Miis'
names), an offline one names nobody.

## Watching a replay

In the launcher, go to **Replays**. The page lists your replays,
newest first, each on one line with its captains and score, the date, the
match's length and whether it was Training; click one, then **Watch**. The
chart button at the end of a line shows the match's stats. **Open folder**
opens the `replays` folder.

In the game, **REPLAYS** at the left edge of the main menu shows the same list.
Pick a match to see its stats, then **WATCH**. A replay of another region's game
plays when its image is in your game folder.

You can also:

- drop a `.msc` file on the launcher's window, or on the game's;
- open a `.msc` file with Recharged (choose the Recharged program in your
  system's *Open with*, or drop the file on the program);
- start it from a terminal: `recharged --replay FILE` or just
  `recharged FILE.msc`.

If you have unsaved changes in the launcher, it asks about them first, as
**Play** does.

The game goes straight into the match, without the menus. Move the mouse to
pause it, to play it faster or to open its options (see
[below](#pause-speed-and-options)). When the replay ends and the winners have celebrated,
*Replay finished* appears and the window closes a few seconds later; close it
to stop sooner. A match watched live is the exception: its window stays open
with the results (see below).

A replay never reads or writes your save. A Cup match plays back as a
single match, so watching it does not change your Cup.

### Pause, speed and options

Move the mouse over the window, and buttons appear at the bottom right: pause,
**1×**, **2×** and **4×** for the speed, and **Options**. Leave the mouse still
for five seconds and they fade away again, the mouse pointer too, so nothing
covers the match while you watch or stream it. They also show for the first
five seconds.

**Options**, or **F1** at any time, opens the watch options:

- **Sound:** mute, the volume, and the levels of the music, the effects, the
  voices, the crowd and the rest;
- **Picture:** the HUD's look, the players' names and flags, fullscreen and the
  performance numbers.

They change at once and are saved with your settings, except fullscreen, which
is for that window only. A replay waits while the options are open and then goes
on at the speed it had. A match watched live has the **Options** button only: it
plays on behind them.

Two keys do the most common things without the options: **M** turns the sound
off and on again, for that window only, and **O** hides or shows the players of
a match from the online server.

### A new window, or the one you have

You choose where a replay or a live match opens: **NEW WINDOW** beside **WATCH**
in the game, **Open in a new window** where the launcher asks before it opens a
replay or a live match. It is one setting for all of them, and Recharged
remembers it (`new_window` [below](#keeping-replays)).

- **On:** it opens in a window of its own, and your game or the launcher stays
  open. The new window runs from a copy of your save and takes only the keyboard
  (your Wii Remotes and gamepads stay with your game), and it has no competitive
  play, online pages or Discord status of its own.
- **Off:** it opens in the Recharged you have open. The game's menus make room
  for it and come back after it; press **Escape** or hold **B** to go back
  sooner. From the launcher, the launcher comes back.

Until you choose, the game's own menus open a new window, and everything else
uses the Recharged that is open.

A **Watch** link or a `.msc` file you open from outside follows the same
setting. When it uses the open Recharged, it plays in the window you already
watch in, else in the launcher, else in the game while its menus show. A match
you play is never interrupted, and neither is a Cup, a Striker Challenge or a
search for a RANKED match: then it opens in a new window. While you watch,
the next link or file goes on in the same window, and a replay opened that way
stays with its results, **WATCH AGAIN** and **EXIT**. If a match cannot be
shown, your game comes back and says why. On a Mac, macOS gives links and files
to the Recharged that already runs; during a match, open them again afterwards.

### A match watched live

A match watched live (the online server's **Watch** link) plays about two
seconds behind the players. The players' games send the match unevenly (a
step only once both have its inputs), so it keeps those seconds in hand and
plays a little slower or faster to stay smooth; it waits only when the match
itself stood still for the players. When it is more than four seconds
behind, it catches up faster with the sound off, and further behind as fast
as your computer can: cutscenes that can be
skipped are skipped, and the corner shows how far behind it still is and
about when it is live. When you join a match that is already well under way
(more than half a minute behind), a catch-up screen shows the score, how far
it got and about when it is live instead of the match racing by. Not
drawing the match lets your computer catch up faster, and it poses the
players on more of its processor's cores. While your computer still loads
something the match needs (a cutscene, from a slow drive), it waits for it,
and after ten seconds plays on at normal speed until it has loaded.

Cutscenes play as the players saw them: a part of one a player skipped
(a goal's celebration, its replay) is skipped in the replay too, at the same
moment.

A match watched live uses the *Static 1* camera, which shows the most of the
field, whatever camera you play with. A replay from a file uses your own.

The scoreboard is the one you play with (**HUD** in the game's Settings →
Advanced), with the players' names and the games each has won in a set. The HUD
key (**H**) hides it, names included.

A match from the online server (its **Watch** link, or **Replay** of a game it
kept) shows who plays it in a bar at the bottom: the players' flags, and in a
set which game of how many this is (*GAME 2 · BEST OF 3*). Before the kickoff,
and all match with **HUD** on Classic, the bar has their names and the games
each has won too. **O** hides the names and flags and shows them again;
Recharged remembers it for the next games you watch (`show_players` below).
The bar needs an online server of version 1.3.7 or later; with an older one it
stays away.

### Live games

The launcher's **Live** page lists the RANKED matches and tournament sets being
played on the online server: both players with their flags, their captains and
sidekicks, the score of the game being played and the games each has won, the
tournament and its round, and how many watch. Pick one, then **Watch**: it plays
as a match watched live (above). A friends' set is private and not listed,
unless both sides switched **Anyone can watch** on, when it was sent and when it
was accepted: then it is listed as a *Friendly*, and its replays are public on
the server for a week. While there is something to watch, the page's icon in the sidebar pulses
until you open the page. A match is listed as soon as both players have chosen their captains
(*About to begin*): the window waits at the title and shows who plays, then the
match plays from its kickoff. This needs an online server of version 1.3.48 or
later, and players whose Recharged is 1.2.12 or later; other matches are listed
from their kickoff. The server may limit how many watch a game: when its seats
are taken, its line says *Full*; try again when someone leaves. The page needs
an online server of version 1.3.22 or later.

**WATCH LIVE** at the left edge of the game's main menu shows the same list, and
its icon pulses the same way. The match you pick opens in a new window or in
your game's place, as **NEW WINDOW** says ([above](#a-new-window-or-the-one-you-have)).
Beside a new window your game is silent, and your controllers steer the window
in front: hold B to close it. It also closes when a match of your own begins.

### Watching a whole set, or streaming it

A set's games play one after the other in the same window: it never closes
and opens again between them, so a capture in streaming software (OBS and the
like) keeps running for the whole set. Each game counts the set's games as the
players' game did (*WINS SERIES 2-0*). Once the winners have celebrated, a
results screen covers the window (the players' own screens after the game are
of no use to a spectator): both players with their flags, the games each has won,
the game's final score with its captains, and in turn pages of the game's
stats (goals, shots, possession, passes, hits, steals, items) and of the set's
games so far. It says what comes next (*Waiting for game 2*); as the next game
begins, it goes on in the same match, as the players' did, from that game's
kickoff. The sound is off while the results show. A match watched live plays the
stream as smoothly as it can: it cannot be paused or sped up, but it has the
same [options](#pause-speed-and-options). **M** is handy when the stream has
music or commentary of its own.

After the last game the results stay, with the winner, and offer **WATCH
AGAIN** and **EXIT**. **WATCH AGAIN** plays the match from its start like a
replay, or all the games of the set you watched; **EXIT** closes the window.
Click one, or use the arrow keys and Enter (Escape exits), or a controller's
D-pad and A (B exits). If the connection to the server breaks for good, the
results of the last game stay too, say so, and offer the same.

`results_stats` and `results_motion` (below) leave out the stats pages (only
the score then) and the pages' movement (they show still).

## Match stats

In the launcher, the chart button of a replay's line opens its stats on the
Replays page (**Replays**, Escape or B go back to the list; **Watch** plays it).
In the game, they are on the match's page in **REPLAYS**, under **WATCH**: scroll
down through them.

- **The match:** who played (online, their names; offline, the controllers
  or the CPU), the captains and sidekicks, the score, the date, the stadium,
  how long it was played and by which rules.
- **Match summary:** both sides' numbers side by side: goals, shots, shots on
  goal, possession, passes, interceptions, hits, steals, dekes, items,
  Skillshots, Mega Strikes and fouls.
- **Goals:** each goal in order, with its time, scorer, assist, kind
  (one-timer, Skillshot, Mega Strike, own goal) and the score after it.
- **Timeline:** the goals, items, hits, steals and fouls of both sides along
  the match; in the launcher, point at one to see what it was.
- **Shots:** where each shot was taken, on the field to scale; a filled dot
  scored. In the launcher, point at a dot for its time, kind and shooter.
- **Items:** each side's items, the most used first.
- **Players:** each player's goals, assists, shots, passes, hits, steals and
  items.

The numbers are the game's own: its stats keeper counts them while the match is
played, and Recharged keeps them in the replay. Replays from before match stats
have none (their chart button in the launcher stays grey). The captains' faces
and the sidekicks' pictures come from your game image; without one, initials
stand in.

### The game image a replay needs

A replay plays with the release of the game it was recorded with, for
example *USA*; either European revision plays the other's. An online match
plays by one set of rules on both machines, and every release can play by the
European rules that RANKED and matches between two releases use, so their
replays play with any release. The launcher prefers the image the replay was
recorded with: your chosen game image when it fits, otherwise a fitting image
from your game folder ([game images](SETTINGS.md#game-images)), without
changing your choice. When none fits, it says which release the replay needs.

From a terminal, `recharged --replay FILE` (or `recharged FILE.msc`) goes
through the launcher the same way. With `--disc IMAGE` as well, the game
starts at once with that image, without the launcher; when the replay cannot
play with it, it shows a message naming the release the replay needs.

### Settings during a replay

The match plays with the gameplay tweaks it was recorded with, whatever yours
are now: Fast terrain, Mirror match, Training's options and so on. An online
match plays by the rules it had online: the gameplay tweaks that online play
switches off stay off, and a set plays by its rule set's tweaks. What only
changes how the game looks or how fast you get through the start stays yours:
Skip intro, Fast menus, Stats first, and whether the HUD shows (the HUD key,
H unless you changed it, still switches it).

## Keeping replays

```ini
[replays]
record = true   # false: no new replays are kept
keep = 100      # the newest 100 stay, older ones are deleted; 0 keeps all
show_players = true  # a watched online match shows its players (O switches it)
results_stats = true   # a watched set's results also show the game's stats
results_motion = true  # the results' pages fly in; false shows them still
new_window = auto  # true: live matches and replays open in a new window; false: in the open one
```

**Keep replays** in **Replays** is `record`. It decides only what
stays on this PC: online games go to the server either way, which streams them
to spectators while they are played and keeps the ones it asks for. Only files
whose names begin with `replay_` count for `keep` and are ever deleted: to keep
a replay for good, rename it (for example `final-6-0.msc`) or move it elsewhere.
Renamed replays still show in the launcher and play the same way.

## Sharing replays

Send the `.msc` file. Your friend needs the same release of the game (the
launcher's Play page shows yours, for example *Europe, revision 2*), or any
release for a RANKED match or one between two releases, and, for the replay to
play exactly as it happened, the same version of Recharged.

## When a replay plays differently

The game is deterministic: the same start and the same inputs give the same
match. A replay recorded by another version of Recharged can still differ,
for example when a fix changed how something plays. Twice a second, the game
compares its own state with the recording. When they no longer agree,
the game says *This replay no longer matches its recording.* and goes on; from
there the players' recorded inputs no longer fit what happens on the field.

The log (`logs/recharged.log`) has a line for each replay:

```
Replay: ended after 7176 of 7176 steps; 288 of 288 checks matched the recording
```

A replay that cannot be read (a damaged or cut file) does not start the game;
the launcher says why.

## Command line

| Option | What it does |
| --- | --- |
| `--replay FILE` | Plays the replay `FILE` |
| `FILE.msc` | The same, for a `.msc` file given alone |
| `--disc IMAGE` | Plays it with this game image, without the launcher |

All the program's options are in [settings](SETTINGS.md#command-line-options).

## How it works

The original game contains an input recorder its developers used, which no
menu of the retail game reaches. When a match loads, the game gives it a
fresh random seed and hands the recorder the match's setup. Then, for each of
the 50 game steps per second, it records the inputs it applies for every
human player, with the game's checksum and frame. To play a recording back,
the game reads those inputs instead of the controllers, and it can run extra
steps per frame to play faster.

Recharged turns this recorder on and keeps what it writes in the replay file
(the game's [tweak series](ARCHITECTURE.md) holds the hooks). It also stores
what the game's own setup leaves out: all gameplay settings and cheats, the
mode, the gameplay tweaks, Training's options and the CPU difficulty the
match loaded with. To start a replay, the game passes the title screen, sets
the recorded match up without the save and loads it; the original loading
then reads the recorded seed and setup.

### The file

A `.msc` file is little-endian:

| Bytes | What |
| --- | --- |
| 8 | `MSCRPLY` and the byte 0x1A |
| 2 | File version (1) |
| 2 | Size of the header that follows |
| header | The Recharged version that recorded it (one length byte, then the text), the game ID (6 characters, such as `R4QE01`), the revision (1 byte), the time it was made (8 bytes, seconds since 1970), the size of the match data and of its compressed form (4 bytes each), then a summary for the launcher's list: the match's steps (4 bytes), the home and away captains and the stadium (2 bytes each), the two scores (2 bytes each) and a flags byte (bit 0: Training, bit 1: an online or LAN match, bit 2: the match's stats are in the match data); in replays with stats or names, then each side's player name (its kind, one length byte, the UTF-8 text) |
| rest | The match data, compressed with zlib |

A reader skips header bytes it does not know, so later versions can add to
the header. The match data begin with the setup (which also lists the parts of
cutscenes the players skipped, and when, and ends with the match's stats),
then one record per game step: one byte when no input changed, otherwise only
the bytes that changed, and every 25 steps the checksum and seed the replay is
compared with.
