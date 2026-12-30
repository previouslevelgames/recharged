# Features

What Recharged, the native PC port of Mario Strikers Charged, offers. The game
itself is the original: its modes, rules, physics, timing and presentation
come from the reconstructed source, unchanged.

## The game

- **Every offline mode** of the original: Domination (exhibition matches),
  the Road to the Striker Cup with its Fire, Crystal and Striker cups,
  Strikers 101 lessons and challenges, the Hall of Fame, cheats, options and
  credits.
- **Up to four players** on one machine, in any mix of keyboard & mouse,
  gamepads and Wii Remotes.
- **Saves** like on the Wii: progress, unlocks, trophies and options are
  stored in Recharged's own data folder.
- **The USA, European, Japanese and Korean releases.** The European version,
  *Mario Strikers Charged Football*, runs in its 60 Hz mode and keeps its own
  saves; its first revision plays with the code of the second. The Japanese
  and Korean versions (the Korean one is *Mario Power Soccer*) keep their own
  saves too.
- **Languages** of the disc: English, French and Spanish with the USA release;
  English, German, French, Spanish and Italian with the European one; Japanese
  and Korean with the Japanese and Korean ones.
- **Movies, music and sound** as on the console.
- **The logo reads Mario Strikers RECHARGED** on the title screen, in the main
  menu and on the captain select of the USA, European and Japanese releases:
  the game's own animated letters, with an R and an E in front of CHARGED
  ([#63](https://github.com/previouslevelgames/recharged/issues/63)). The
  Korean release keeps its own *Mario Power Soccer* logo.
- **RANDOM on the captain select**: a light jumps between the captains and
  picks one for you. Press the blue **RANDOM** button on your team's screen, or
  + (Start on a gamepad, Tab on the keyboard) from anywhere on the page; press
  it again for another captain. It works in every mode, online too, for each
  player on their own controller, and only picks captains you could pick
  yourself ([#277](https://github.com/previouslevelgames/recharged/issues/277)).

## Controls

- **Keyboard & mouse** play as a Wii Remote with Nunchuk; the mouse is the
  pointer, shown by the game's own hand (the system cursor stays hidden over
  the game). Every key can be changed in the game's
  **SETTINGS → Controls**, up to two per action,
  and every mouse button (left, right, middle, Mouse 4, Mouse 5) can take a
  key's place ([#62](https://github.com/previouslevelgames/recharged/issues/62));
  left and right click are A and B while no action takes them.
  On the game's friend code screen the number keys type a code, Ctrl+V
  (Cmd+V on a Mac) pastes one, spaces and dashes included, Backspace removes
  the last digit and Delete clears the code.
- **Gamepads**: Xbox, PlayStation, Switch Pro, GameCube (USB adapter in PC
  mode, or in Wii U mode on Linux and Windows:
  [GameCube controller adapters](SETTINGS.md#gamecube-controller-adapters)) and
  other standard controllers stand in for the Wii Remote with Nunchuk the game
  is played with, with rumble (its strength can be set). A stick moves the
  pointer, or the gyro of a controller that has one (PlayStation,
  Switch Pro): turn it to point, like a Wii Remote
  ([#14](https://github.com/previouslevelgames/recharged/issues/14)).
  **Gamepad profiles** say which controller button presses each Wii button: a
  built-in Default with the layout of the Classic Controller mod for the Wii
  game (the left stick moves and points, the right stick is the D-pad), given
  to each controller family by its labels (Nintendo's A is its right button),
  the built-in Classic 1.1 (the earlier Default), plus up to 16 named
  profiles (up to three buttons per Wii button, or none, and one button can
  press several; the sticks can be split, swapped or shared, and a stick
  pushed one way can press a button, such as the right stick as the D-pad for
  dekes). A profile also sets the sticks'
  inner and outer dead zones and the triggers' press point, tried live on the
  controller in the game's **SETTINGS → Controls**, which also picks a gamepad's
  profile, changes its buttons, and renames or deletes it; the defaults play like a Nunchuk on the Wii
  ([#62](https://github.com/previouslevelgames/recharged/issues/62)). A
  profile belongs to one kind of controller (Xbox and PlayStation share
  profiles), so each gamepad is offered the profiles that fit it; they are
  kept for the next session. A worn controller's sticks can be **calibrated**
  there: where they rest and how far they go in every direction
  ([#284](https://github.com/previouslevelgames/recharged/issues/284)).
- **Real Wii Remotes with Nunchuk**, paired over **Bluetooth** or through a
  **Mayflash DolphinBar** (mode 4): pointer, rumble, the Remote speaker and
  battery level, with the sensor bar above or below the screen and the Wii's
  sensitivity and speaker volume settings
  ([#60](https://github.com/previouslevelgames/recharged/issues/60)). Without a
  sensor bar, the Nunchuk's stick can point instead
  ([#279](https://github.com/previouslevelgames/recharged/issues/279)).
- **Mouse beside a controller**: player 1 on a Wii Remote or gamepad can
  also point and press A/B with the mouse. With keyboard & mouse as another
  player, it stays theirs where they use it: choosing teams and sides, and in
  a match they play.
- **Controllers join while the game runs**, as on a Wii: one switched on
  later takes its player or the next free one (player 1 while keyboard &
  mouse play alone, so a Steam Deck needs no setup), and **SETTINGS →
  Controls** in the game changes who plays as which player at once. The
  controllers in a GameCube adapter in Wii U mode play only once chosen there,
  so the adapter can stay plugged in.

### Default bindings

| Wii input | Keyboard / mouse | Gamepad (Xbox names) |
| --- | --- | --- |
| Pointer | Mouse | Left stick or gyro |
| A | Enter, Space or left click | A |
| B | Esc, Backspace or right click | B or RT |
| D-pad | Arrow keys | D-pad or right stick; RB is right |
| Nunchuk stick | W A S D | Left stick |
| Nunchuk C / Z | C / V | X / LT |
| 1 (pause) / 2 | Z / X | Start or Back / none |
| + / − / HOME | Tab / - / Home | Start / Back / Guide |
| Shake Remote / Nunchuk | E / Q | Y / LB |

**Hotkeys** work whoever plays: **P** saves a screenshot, **H** shows or hides
the HUD in a match, **F** stretches the picture over the window or gives it
back its shape, **Page Up** and **Page Down** raise and lower the 3D resolution,
**Alt+Enter** (Option+Return on a Mac), and **F11** on Windows and Linux,
switches between fullscreen and a window, and **F1** (or HOME on a controller) opens the **Recharged Game Menu** over the
blurred game, in the game's own look (point at it with a Wii Remote, as at the game's menus): on **ONLINE** your set, a RANKED match from anywhere in the menus,
a private match against a friend or anyone found by name, [2v2 in a party](COMPETITIVE.md#play-2v2-in-a-party), and the leaderboards; on **OPTIONS** the gameplay options (**F2** opens them there) and
the display, sound, controller and advanced settings, which change while the
game runs (the launcher keeps only what the game needs before it starts). During
a match it has what a match can use: those settings, and quitting. An offline
match pauses while it is open; in an online match
the game's pause button opens a menu to continue or forfeit. Each can be changed under the game's Settings → Controls → Hotkeys, to a key alone or with
Ctrl, Shift or Alt.

**No HUD** (the game's Settings → Controls → *HUD at kickoff* off):
matches start without the scoreboard (score, clock, items, ability meter),
the player markers and the captions (replay label, goal banner, super ability
card), for clean recordings and screenshots; the HUD key shows them. The Mega
Strike meter and the goalie's Mega Strike defence stay, as you need them to
play.

## Picture and sound

- Vulkan on Linux, Vulkan or DirectX 12 on Windows (Graphics → Rendering
  → Graphics API), Metal on macOS; on PCs with two GPUs, a choice of graphics
  card (Graphics → Rendering → Graphics card).
- Window or fullscreen on any monitor, at a resolution your graphics card
  offers (fullscreen keeps the display's own unless you pick another);
  Alt+Enter switches while playing. The window reopens at the size and place
  you left it at.
- **16:9** (the game's widescreen layout) or **4:3**, both keeping their shape:
  the window keeps it when resized, so the picture fills it without bars.
  **Stretch** fills any window or display instead, and the optional **wider
  view** fills it in matches without stretching by showing more of the
  stadium; F switches while playing.
- **3D at full resolution** (default) instead of the Wii's 640 x 448,
  or fixed 2x-4x for slower graphics cards; Page Up and Page Down change it
  while playing. Menus and the HUD keep their original artwork.
- Picture styles: **Modern** (default) draws the game's picture crisp, straight
  into the window; **Original TV** keeps the console's TV look, optionally with
  the empty border a Wii sends around its picture.
- **Antialiasing**: 4x MSAA by default, or FXAA, 4x MSAA + FXAA, or 4x SSAA,
  which also smooths the edges inside textures (Graphics → Screen → Antialiasing).
- **Performance mode** (the game's Settings → Display): lighter matches without
  antialiasing, crowd, background NPCs, ambient effects, bloom or stadium
  shadows. Gameplay, hazards and their effects remain unchanged.
- **Frame rates**: the console's 60 FPS by default, or 30, 60, 120, 144, your
  display's refresh rate or unlimited (the game's Settings → Display). The game keeps its
  own speed: matches still simulate at their fixed 50 Hz and every frame is
  drawn from the game's own blend of its last two steps, so the extra frames
  are real motion, not interpolation added by Recharged.
  In online matches with rollback the rate is held to 60 FPS, as above it a
  rollback no longer fits in a frame. Each player's rate is their own: it does
  not have to match the opponent's.
- V-sync and a performance overlay (FPS, CPU and GPU load) in any corner.
- Master volume, mute and **sound levels** (the game's Settings → Sound): music, sound effects,
  voices, the crowd, menus and HUD, cutscenes and movies each from 0 to 100 %,
  in place of the game's own music, effect and voice options.
- A notification sound for challenges and RANKED, on or off in Settings → Sound
  or with the bell in the launcher's RANKED box.
- **[Own music](SETTINGS.md#audio)** (Settings → Sound → Own music, Windows, Linux and Steam Deck): your
  own MP3, OGG, FLAC and WAV files in place of the menus' and the stadiums' music, each place with its own
  song. **F3** switches them off and on.
- **Screenshots** with the P key, or the one chosen under Settings → Controls → Hotkeys.

## Optional tweaks

Off by default, except Match point; with all
of them off the game plays as on the Wii. Nine fixes of the original game are always
on: a goal net no longer stays dented after a
goal ([#19](https://github.com/previouslevelgames/recharged/issues/19)),
electrocuted players flash with the game's lightning texture instead of a
debug texture ([#33](https://github.com/previouslevelgames/recharged/issues/33)),
the NK ("No Kritter") bug is gone: a Boo deke into his own goalie, a
teleport into a goal or a Chain Chomp hit during a deke no longer lets later
shots pass through the goalies
([#38](https://github.com/previouslevelgames/recharged/issues/38)),
no star with "x3" flashes in the top corners when the HUD leaves the
screen after a goal
([#68](https://github.com/previouslevelgames/recharged/issues/68)),
the item a team uses next no longer vanishes from the HUD when Bowser,
Wario, Waluigi or Petey start their super ability right after getting it
([#178](https://github.com/previouslevelgames/recharged/issues/178)),
a v, w or y no longer covers the l, i or j before it, as in "Silver"
([#211](https://github.com/previouslevelgames/recharged/issues/211)),
one shake of the Wii Remote no longer hits twice when you switch to another
player during the hit ("hit switching",
[#228](https://github.com/previouslevelgames/recharged/issues/228)),
Secure Stadiums keeps Thunder Island's wind off for the whole match: none
starts any more when a player comes back after Diddy Kong's Super Ability or
a fall ([#283](https://github.com/previouslevelgames/recharged/issues/283)),
and the scroll bar of the game's own leaderboard stays
on its track after a page change
([#215](https://github.com/previouslevelgames/recharged/issues/215)).
The game's **OPTIONS → GAMEPLAY** (or `[gameplay]` in `recharged.ini`) turns them on; the Super Team,
still unfinished, only `super_team = true` in `recharged.ini`:

- **Skip intro**: start at the main menu, without the notice screens, studio
  logo, intro movie and title screen.
- **Fast menus**: skip menu transitions, also in the pause menu and on the
  screens after a match (matches, movies and credits unchanged).
- **Stats first**: after a VS or online match, the newspaper opens on its
  last page, the match stats (POST MATCH SUMMARY), instead of its title and
  headline; scrolling up still shows the result pages. It changes only your
  own screen, so it acts online too.
- **No Mega Strikes** for both teams, the usual competitive rule. Skillshots
  stay, and Strikers 101 lessons keep their own rules.
- **Unlock everything**: all characters, stadiums and cheats, through the
  game's own unlock switch; the save is not changed.
- **CPU vs CPU**: in Domination, press Done on Choose Sides without picking a
  side and the CPU plays both teams. Choose Sides in the pause menu can also
  hand a match over to the CPU. Training always needs a side played.
- **Fast terrain**: every stadium plays like the fast, dry field of Bowser
  Stadium: the same running speed, ball roll and bounce, no sliding on ice or
  mud and no slow sand in the Sand Tomb. Stadium looks and hazards stay;
  online matches are unchanged.
- **Thunder Island walls**: Thunder Island's open sides get the electric
  fence of every other stadium, invisible but with its sparks: the ball and
  items bounce off it, and players knocked into it are electrocuted instead
  of falling off the island. Online matches are unchanged.
- **Secure stadiums**: the game's Secure Stadium cheat in every offline
  match, not only in Domination when chosen in its cheats menu: no
  lightning, wind or flying debris, solar flares, bubbling lava, Storm Ship
  tilt, Thwomps or sand patches. The electric fences stay, so it combines
  with Thunder Island walls. Striker Challenges keep their rules; online
  matches are unchanged.
- **Match point**: in a match to a number of goals, the kickoff that finds
  both teams one goal from winning plays overtime's siren and sudden death
  music, which replaces the stadium's music until the match ends, and the HUD
  shows SUDDEN DEATH instead of "First to". A team alone one goal from
  winning changes nothing. Only sound and HUD change. On by default.
- **Training**: Strikers 101's **TRAINING** (トレーニング on the Japanese
  game, 연습 on the Korean one), at the bottom right of its lessons, starts a
  training match through Domination's captains, sidekicks, sides and stadium. Its sides are one side only, the other team's card shows
  COM: the other team is the opponent. Your team starts every kickoff with the
  chosen item (any power-up, three or five of a shell, banana or Bob-omb where
  the game gives that many, a giant one, or your captain's own) and keeps every
  item it uses, in a match to 10 goals that never ends on them (between the scores
  the HUD shows the button's text), without the cheats of the saved Gameplay options. Only as many of the opponent's four
  fielders as you choose play (none by default; the rest vanish at every
  kickoff, as in the Strikers 101 lessons), at the skill you choose, and its
  goalie can be taken out of the goal; a goal can go straight to the next
  kickoff, without its celebration and replay (a Mega Strike's goal keeps its
  own). The pause menu's **TRAINING OPTIONS** (in place of its Statistics)
  set the item, the opponent's fielders, skill and goalie and the goals'
  celebrations: at once (a goalie taken out with the ball in its hands goes
  once it lets go), the fielders and a goalie put back from the next
  kickoff, and they are kept for the next training. Leaving the match goes back to the lessons.
  Every other match is unchanged.
- **Mirror match**: both teams can pick the same captain in Domination. The
  away team wears an away kit, in the menus as on the field: the game's own,
  or for Mario, Luigi, Wario and Waluigi, who have none, one made from their
  own kit (Mario blue, Luigi sky blue, Wario blue, Waluigi orange). Peach
  wears her blue kit; its menu pictures and Mega Strike hand are made the
  same way. Online matches are unchanged, unless a battle's rules have Mirror
  match: then both players can draft the same captain, and each sees their
  own team in its usual kit and the opponent's in the away kit
  ([competitive play](COMPETITIVE.md)).
- **Blue Peach**: Peach's team wears her blue and yellow kit (Peach, her
  sidekicks and her goalie), in the menus from captain select on and on the
  field. The game has it on the disc but only uses it against a captain of her
  colours, and nobody else is pink. Her menu pictures and Mega Strike hand have
  no blue version: Recharged makes them, as for Mirror match. Her stadium
  banners and crowd stay pink. Shy Guy's blue kit was never finished on the
  disc (red and yellow): Recharged makes it from his pink one in the colours of
  her other sidekicks, also for Mirror match
  ([#176](https://github.com/previouslevelgames/recharged/issues/176)).
- **Robot goalies**: both goalies wear the robot Kritter skin of the Super
  Team, the hidden robot team of Super Mario Strikers on the GameCube. The
  game's disc still holds its texture, unused and made for the older game's
  goalie; Recharged lays it onto Charged's goalie (assets/gameplay). Only the
  look changes.
- **Super Team** (work in progress): the captain and sidekicks of a team (the away team, the home
  team or both: `super_team_side = away`, `home` or `both`) become the Super Team's robots. Their model comes from your own
  Super Mario Strikers (GameCube) disc image: the launcher finds one in your
  game folder (`[game] gamecube_disc` sets another). Each robot is fitted
  to its character's size and keeps the character's animations and play;
  Bowser, Petey Piranha and Boo keep their own look.

`--no-tweaks` turns them off for one run.

## Launcher

A start window that checks your game image, explains what is missing, and keeps
what the game needs before it starts: your player profile, match rules and
sidekicks, graphics, texture packs and advanced options. Controls, sound and
the gameplay tweaks are in the game's own **OPTIONS**. It asks before
playing with unsaved changes. Everything is also stored in `recharged.ini`
beside the program ([settings](SETTINGS.md)).

Its **game images** table lists the Mario Strikers Charged images in your game
folder, with their region, revision, game ID, format and size and the small
banner the game uses for its save, read from your own image. Click the one to
play; images of versions this build cannot run yet are listed with the reason
([game images](SETTINGS.md#game-images)).

Under **Online**, its **Sidekicks** page sets the sidekicks each
captain starts with, on a pitch laid out like the team plays, with the game's
own icons of the captains and sidekicks from your game image, sharper where a
texture pack you use has them: click a sidekick to put another one there. The
game's sidekick screen then starts from that lineup, and what you choose there
shows on the page: both are the lineups in your own game save
([saves](SETTINGS.md#saves)).

Its **Match rules** page keeps presets of a battle's rules: series, time or
goals, the stadium, the gameplay tweaks both teams play with and the stadium,
player and power-up cheats (all of them whether your save has unlocked them or
not). A challenge starts from one and can still change any rule; ranked matches and tournaments bring their own rules.
**Retail ranked** (the game's own ranked rules: best of 3, 3 minutes, a random
stadium) is built in, read-only and always there, with the server's own rule
sets, such as **Competitive** (**Copy** makes one your own); yours are files
of their own ([saves](SETTINGS.md#saves)).

It also **updates Recharged**: when a newer release is out it installs it in
place by itself, with the release notes, and restarts; only the program's own
files are replaced. Online play needs the newest release, so players of
different versions never meet. **Release / Test** on the Play page switches between
official releases and test builds of changes not yet released, and back,
asking before it installs anything; with several changes in testing, Test
lets you choose which one to follow ([updates](SETTINGS.md#updates)).

## Replays

Every match, offline and online, is kept as a small replay file (a few KB a
minute: the match's start, the players' inputs and the match's stats). The
launcher's Replays page and **REPLAYS** on the game's main menu list them;
watching one plays the match again, up to
four times as fast, and pauses it. Each replay's match stats show in both:
the score and who played, both sides' numbers side by side, the goals, a
timeline, where each shot was taken, the items and each player's numbers.
You can send a replay to a friend with the same game ([replays](REPLAYS.md)).
The Live page lists the RANKED matches and tournament sets being played online,
and friends' sets whose players both let anyone watch, with the players,
captains, sidekicks and score: pick one to watch it as it is played
([live games](REPLAYS.md#live-games)). **WATCH LIVE** at the left edge of
the game's main menu shows the same list. Live matches and replays open in a new
window or in the Recharged you have open, as you like
([replays](REPLAYS.md#a-new-window-or-the-one-you-have)).

## Texture packs

Texture packs made for Dolphin replace the game's textures, from a folder or
straight from their `.zip` file, with several packs in an order you choose
(Extras → Mods, [settings](SETTINGS.md#texture-packs)). The launcher's
Sidekicks page also shows a pack's pictures of the captains' heads and the
sidekicks' icons (PNG images).

## Online play

The game's own online play works again through the project's server: Nintendo
Wi-Fi Connection has shut down, so the game's connection names resolve to our
server instead. It is set up already; only a private instance of the server
([recharged-wfc-srv](https://github.com/previouslevelgames/recharged-wfc-srv))
needs `[online] server` ([settings](SETTINGS.md#online)). Friend
codes are typed on the game's friend code screen, as described under Controls.
The main menu's NINTENDO Wi-Fi CONNECTION button says **PLAY ONLINE** (in the
game's language: ONLINE SPIELEN, JOUER EN LIGNE, JUGAR EN LÍNEA, GIOCA ONLINE,
オンラインプレイ, ONLINE 대전) and opens Recharged's online menu, which also takes the place of the game's own
wherever the game comes back to it, after an online match, a set or a search
([#219](https://github.com/previouslevelgames/recharged/issues/219)).

The launcher's Play page shows the server's message when it has one (a
restart, an event: its admins post it; the close button hides it until they
post another).

Network matches use **rollback**, on by default. A step whose inputs have not
arrived from the other player runs with predicted ones (the player's last
input repeated) and is replayed when the real ones arrive and differ, instead
of the game waiting for them. The input delay starts at one step and adapts to
the connection by itself. Every player in the match needs rollback on. The
performance overlay shows the connection's round trip, the input delay and how
far the prediction went (LAT, DLY and RB). The frame rate is held to 60 FPS in
these matches (see Picture and sound).

When a player's connection drops for a moment, the match waits for it and goes
on: a message counts down the 20 seconds it has, and only then the match ends
([#245](https://github.com/previouslevelgames/recharged/issues/245)).

A match also goes on while the online server restarts, for an update for example:
the game signs in again by itself, and the result counts as usual.

Before an online match, the game's CONNECTION QUALITY screen shows the
round trip in ms beside its stars, and the stars rate it by how rollback plays
it: four stars and a green number under 80 ms, three and yellow under 150 ms,
two and orange under 250 ms, one and red above
([#226](https://github.com/previouslevelgames/recharged/issues/226)).

The match starts only once both players have chosen **ACCEPT** there. A player
who doesn't answer within 30 seconds leaves the RANKED search, and the other
one's search goes on by itself. A sound tells you that an opponent is found,
and the taskbar does while the game is in the background
([#249](https://github.com/previouslevelgames/recharged/issues/249)).

**STADIUM PREFERENCES** (the Recharged menu's ONLINE, PLAY, and the launcher's
Online player profile) marks up to three stadiums you would like to meet more
often in RANKED and up to three less often. The server draws each match's
stadium with both players' marks in mind and keeps yours in your profile
([#278](https://github.com/previouslevelgames/recharged/issues/278)).

**RANKED queue** (servers from 1.3.43): **RANKED MATCH** puts the player in the
server's queue and leaves them where they are, to play against the computer,
train or take Strikers 101 meanwhile; the bottom-right corner shows the wait
with **LEAVE**. When an opponent is found, the game ends what the player is
playing and goes to RANKED, where CONNECTION QUALITY asks as usual. A cup or the
Striker Challenges ask first, as they take the player out of the queue; a match
of players at one PC is not stopped and keeps the place. Opponents close in ELO
come first, and the search widens the longer they wait. Someone waiting shows
in the game's corner and in the launcher as *Someone wants to play RANKED*, with
**TAKE IT**; the launcher's Play page has **QUEUE RANKED**. A match that falls
through asks whether the player stays in the queue. More in the manual
([Wait for RANKED](manual/ranked-queue.md)) and under
[Competitive play](COMPETITIVE.md#the-ranked-queue).

## Discord status

While the Discord app runs on the same computer, your Discord profile shows the
menu you are in or the match you play, with its mode, stadium, captains, score
and match time, and during an online set your opponent and the games won so
far ([settings](SETTINGS.md#discord-status)).

**COMMUNITY** at the left edge of the main menu opens the invite to the Mario
Strikers community's Discord server in your browser: point at it and press A,
as on the menu's own buttons. Players of the whole series meet
there, with tournaments and matchmaking.

## Achievements

Sign in with your free [RetroAchievements](https://retroachievements.org) account on
the launcher's **Achievements** page, and what you do in the game unlocks the
achievements its community made for Mario Strikers Charged. A card in the game's
corner tells you about each one; the page lists them all, with those you have.
They count in offline play, not online, in training or in a replay, and options
that change a match pause them ([settings](SETTINGS.md#achievements)). Not on the
Nintendo Switch.

## Not supported (yet)

- **Mods.** A modding framework is in the works; until then, the optional
  tweaks above change the game and texture packs change its look.
