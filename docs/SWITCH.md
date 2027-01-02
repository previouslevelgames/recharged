# Nintendo Switch (homebrew)

> [!IMPORTANT]
> **The Switch version of Recharged is homebrew.** It is not an official
> Nintendo Switch game: it is not on the eShop, there is no installable
> version (`.nsp`) and an unmodified Switch cannot start it. It runs only on a
> console with custom firmware (Atmosphère) and the Homebrew Menu, which
> starts `recharged.nro` from the SD card. Setting up custom firmware is not
> covered here.

Every Recharged release has a Switch package.

## What you need

- **A Switch with custom firmware:** Atmosphère with the Homebrew Menu.
- **Your own disc image** of Mario Strikers Charged as `.rvz`, `.iso` or
  `.wbfs`: USA (game ID `R4QE01`, revision 1), Europe, as *Mario Strikers
  Charged Football* (`R4QP01`, revision 1 or 2), Japan (`R4QJ01`) or Korea
  (`R4QK01`). No game files are included, and for legal reasons we cannot give
  any information on how to obtain or create them.
- **Room on the SD card** for the image: about 1.8 GB as `.rvz`, 2.1 GB as
  `.wbfs` and 4.7 GB as `.iso`.

## Install

1. Download `recharged-<version>-switch-aarch64.zip` from the
   [latest release](https://github.com/previouslevelgames/recharged/releases/latest).
2. Unpack it to the root of the SD card. This creates `/switch/recharged/`
   with `recharged.nro`.
3. Copy the disc image to `/switch/recharged/game/`. A FAT32 card holds no
   file over 4 GB: an `.rvz` or `.wbfs` fits, an `.iso` needs an exFAT card.
   A `.wbfs` split into `.wbfs` and `.wbf1` works too. Recharged plays the
   first supported image in that folder; to pick another one, set
   `[game] disc` in `recharged.ini`.

To update, unpack a newer package the same way and replace the files. Your
settings, saves and logs stay.

## Start

Hold **R** while starting any game from the HOME Menu, then pick **Recharged**
in the Homebrew Menu. This is title mode, which gives homebrew the console's
full memory. Started from the Album, homebrew gets only a few hundred MB, and
Recharged stops with the message *Recharged needs the full memory of title
mode*.

The first start prepares the graphics shaders, which takes a while. The
controllers play in the console's player order. To quit, close Recharged from
the HOME Menu like a game.

## The Recharged menu

Press **both sticks in** (L3 + R3) to open the Recharged menu, in the game's
menus and in a match. It has the settings, the gameplay options and
everything online, and it closes with the same two sticks or **B**.

The menu is in the console's language if Recharged has it, else in English.
OPTIONS, SETTINGS, ADVANCED has a setting for it.

## Play online

You play with and against everyone else, on PC, Mac and Steam Deck too. The
console needs an internet connection.

1. Open the Recharged menu, then **ONLINE**, then **CREATE PROFILE**.
2. Enter a name. The console's keyboard opens when you press **A** on it.
   **ANOTHER FACE** gives your Mii a new face.
3. Press **CREATE PROFILE**. You can now add friends, challenge them, play in
   parties and see the leaderboards.

**Discord** is needed for RANKED and tournaments, and it keeps your profile
safe. Press **SIGN IN WITH DISCORD** (or **CONNECT DISCORD** later, in
MY PROFILE, ACCOUNT), scan the code with your phone and sign in there.

**You have a profile on a PC already?** Connect Discord there first, then sign
in with Discord on the Switch. Your Mii and friend code come along. Close
Recharged and start it again when it asks you to.

Without Discord the profile lives on this SD card only: keep a copy of the
`data/` folder.

## Watch matches

Point at a button on the left of the main menu and press **A**:

- **WATCH LIVE** lists the matches being played right now.
- **REPLAYS** has the matches you played: their stats, and **WATCH**.

The match plays in the Recharged you have open. When it is over, you see its
stats, and **EXIT** takes you back to the main menu. You cannot watch while you
wait for a RANKED opponent or an answer to a challenge.

| While you watch | |
|---|---|
| Hold **B** for a second | Back to the main menu |
| Left and right, then **A** | The buttons in the corner: pause and speed (replays only), options |
| **L3 + R3** | The options |

- **Joining late:** the match first catches up, which takes longer than on a PC.
- **Files from a PC:** copy a `.msc` file into `/switch/recharged/replays/`. A
  match played offline needs the same release of the game (USA, Europe, Japan or
  Korea) as yours.

## HD texture packs

Texture packs made for Dolphin work on the Switch too. Copy the pack's folder,
or its `.zip` file as it is, into `/switch/recharged/texture_packs/`. That is
all: Recharged finds it at the next start. Nothing needs converting, Recharged
compresses the images itself as it loads them.

- **Loading:** the images load while you play, the menus' first. Until one is
  ready, you see the game's own texture, so you see a mix for a while.
- **Memory:** the Switch has less memory than a PC. If a pack needs more than
  there is, some textures keep their original look.
- **Switch it off:** take the pack out of the folder, or set
  `texture_packs = false` under `[mods]` in `recharged.ini`.

## Settings and saves

All in `/switch/recharged/`:

- **Settings:** in the Recharged menu (L3 + R3), under OPTIONS. They are
  kept in `recharged.ini`, which you can also edit on a PC: the keys are in
  [Settings](SETTINGS.md).
- **Pointer speed:** a stick moves the pointer, twice as fast as on a PC. To
  change that, use **Pointer speed** in SETTINGS, CONTROLS.
- **Saves:** in `data/`.
- **Log:** `logs/recharged.log`. After a crash, attach it and Atmosphère's
  report from `/atmosphere/crash_reports/` to the bug report.
- **Performance stats:** with `frame_logging = true` under `[advanced]` in
  `recharged.ini`, each session also writes `logs/frame-times_*.csv` and, when
  the game is closed, a `.csv.summary.txt` beside it (see
  [Settings](SETTINGS.md)); each row also says whether the Switch was docked.
