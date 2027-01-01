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

- **Settings:** copy `recharged.ini.example` to `recharged.ini` and edit it
  on a PC. Without it, Recharged uses the default settings. The keys are in
  [Settings](SETTINGS.md).
- **Pointer speed:** a stick moves the pointer, twice as fast as on a PC. To
  change that, add `pointer_speed` (25-300, default 200) under `[controls]` in
  `recharged.ini`.
- **Saves:** in `data/`.
- **Log:** `logs/recharged.log`. After a crash, attach it and Atmosphère's
  report from `/atmosphere/crash_reports/` to the bug report.
- **Performance stats:** with `frame_logging = true` under `[advanced]` in
  `recharged.ini`, each session also writes `logs/frame-times_*.csv` and, when
  the game is closed, a `.csv.summary.txt` beside it (see
  [Settings](SETTINGS.md)); each row also says whether the Switch was docked.
