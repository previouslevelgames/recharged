# The settings file

Where your settings are saved, the few options no menu has, and the start options.

## recharged.ini

All options are in one text file, `recharged.ini` in Recharged's folder. In the launcher,
**CONFIGURATION**, **ADVANCED**, **Open folder** shows it.

1. Close the game and the launcher.
2. Open the file with a text editor.
3. Change a value, or add the line under its `[heading]`, then save.

The launcher tells you when a value does not work, and starts the game only once it is right. To start from scratch, delete the
file: Recharged makes a new one. The file `recharged.ini.example` next to it explains every
line.

The tables below have only what **no menu** offers.

## The picture

Under `[display]`:

| Line | What it does |
| --- | --- |
| `wider_view = true` | Adds **Wider view** to **Picture** in the [display options](options-display.md#window), and starts with it: more of the stadium on ultrawide screens and the Steam Deck |
| `aspect = 4:3` | The game's old shape for square screens, with bars at the sides. `auto` takes 16:9 or 4:3 after your screen |
| `frame_rate = 90` | Any limit from 30 to 1000. The menu offers the common ones |
| `remember_window = false` | The window always opens at the chosen size, not as you left it |

## Super Team

Under `[gameplay]`, a work in progress: a team's captain and sidekicks become the robots of
the first Super Mario Strikers. It needs your own disc image of that GameCube game. Put it
into your game folder: the launcher finds it there.

| Line | What it does |
| --- | --- |
| `super_team = true` | Switches it on, from the next start |
| `super_team_side = away` | Which team: `away`, `home` or `both` |

Bowser, Petey Piranha and Boo keep their own look.

## Replays

Under `[replays]`:

| Line | What it does |
| --- | --- |
| `keep = 100` | How many replays stay. Older ones are deleted, `0` keeps all. A replay you rename is never deleted |
| `show_players = true` | The players' names and flags while you watch an online match. `O` switches it too |
| `results_stats = true` | The results of a watched set also show the game's stats |
| `results_motion = true` | The results fly in. `false` shows them still |
| `new_window = auto` | `true` opens live matches and replays in a new window, `false` in the Recharged you have open. **NEW WINDOW** beside **WATCH** switches it too |

## Texture packs

Under `[mods]`, `dump_textures = true` saves every image of the game that no pack replaces.
It is for people who make [texture packs](options-extras.md#for-pack-makers).

## The hint at the start

Under `[hotkeys]`, `panel_hint = true` shows the key of the Recharged Game Menu once more in
the corner when the game starts. The game switches it off by itself after you opened the
menu.

## Start options

Add them after the program's name, for example in a shortcut or in Steam's launch options.
They count for that start only, and change nothing in the file.

| Option | What it does |
| --- | --- |
| `--play` | Starts the game right away with the image chosen in the launcher |
| `--disc FILE` | Starts this disc image |
| `--launcher` | Opens the launcher, also with one of the two above |
| `--window`, `--fullscreen` | A window, or the whole screen |
| `--size 1280x720` | The size of the window |
| `--aspect 16:9` | `16:9`, `4:3`, `stretch` or `auto` |
| `--frame-rate 144` | A number, `original`, `display` or `unlimited` |
| `--no-tweaks` | All gameplay options off |
| `--replay FILE` | Plays a replay |
| `--config FILE` | Uses another settings file |

> [!IMPORTANT]
> With `--play` or `--disc` the launcher does not open, so nothing updates itself. Start
> Recharged without them now and then, or online play stays closed.
