# Steam Deck

Recharged runs natively on SteamOS: no Proton and no compiling. You install it
once in Desktop Mode, add it to Steam, and from then on start it from your
library in Gaming Mode.

**Quick version** for people who have added non-Steam games before:

1. Download `recharged-<version>-steamdeck-x86_64.tar.gz` from the
   [latest release](https://github.com/previouslevelgames/recharged/releases/latest)
   and extract it to `~/Games/recharged`.
2. *Games → Add a Non-Steam Game to My Library*, add `recharged`, leave
   *Compatibility* off.
3. Controller layout: the **Gamepad** template.
4. Start it, choose your disc image on the launcher's **Game** page, press
   **Play**: the Deck's gamepad plays as player 1.

The steps in detail:

## 1. What you need

- SteamOS 3.7 or newer. Check for updates in Gaming Mode under
  *Settings → System*.
- Your own **Mario Strikers Charged disc image**, as `.iso`, `.rvz` or
  `.wbfs`: the USA version (game ID `R4QE01`, revision 1) or the European version
  (`R4QP01`, revision 1 or 2). Renaming a file changes nothing. For legal
  reasons, we cannot supply game files or give any information on how to obtain
  or create them.
- Optional: a USB or Bluetooth mouse and keyboard make the setup easier.

## 2. Switch to Desktop Mode

Press the STEAM button, then *Power → Switch to Desktop*. In Desktop Mode the
right trackpad moves the mouse, R2 left-clicks, L2 right-clicks and
STEAM + X shows the on-screen keyboard.

## 3. Download and extract

In the Deck's browser open the
[latest release](https://github.com/previouslevelgames/recharged/releases/latest)
and download the file ending in **`steamdeck-x86_64.tar.gz`**. The Deck needs
this package, not the `linux-x86_64` one: it is made for SteamOS's system
libraries.

Open the file manager (Dolphin), create the folder `Games/recharged` in your
Home folder, i.e. `/home/deck/Games/recharged`. Open the downloaded `.tar.gz`
and *Extract* it there. Keep all files together, including `assets`. If the
archive adds one more folder level, use the folder that contains the
`recharged` program from now on.

## 4. Put your disc image in place

Copy your `.iso`, `.rvz` or `.wbfs` to the Deck, for example from a USB drive, into a
`game` folder: `/home/deck/Games/recharged/game/Mario Strikers Charged.iso`.
Spaces in the name are fine. Do not extract or mount it: Recharged reads the
image directly, every time you play, so it has to stay where it is.

If your disc image is already on the microSD card, you can choose it there
instead; there is no need for a second copy.

## 5. Add the game to Steam

Still in Desktop Mode, open Steam and choose *Games → Add a Non-Steam Game to
My Library → Browse*. Select the **`recharged`** file (the program, without an
extension; not the disc image and not the archive) and choose
*Add Selected Programs*.

Then open the new entry's *Properties*:

- Rename it, for example to *Mario Strikers Charged*.
- *Target* must be the `recharged` program and *Start In* its folder. Older
  versions called it `mscharged`; after updating, change *Target* to
  `recharged`.
- Leave *Launch Options* empty.
- Leave *Compatibility* **unchecked**: this is a native Linux program, Proton
  is not needed.

If Steam later returns straight to the Play button, the file is not marked as
a program: in Dolphin right-click `recharged`, *Properties → Permissions*, and
enable *Is executable*.

## 6. Artwork (optional)

Non-Steam games start with a blank library tile. To give it artwork, search
for *Mario Strikers Charged* on [SteamGridDB](https://www.steamgriddb.com) and
download a grid image, hero and logo. In Steam's library (Desktop Mode),
right-click the game → *Manage → Set custom artwork* for the grid image; on
the game's page, right-click the empty banner for *Set Custom Background*
and the title for *Set Custom Logo*. The
[Decky Loader](https://decky.xyz) plugin *SteamGridDB* does the same from
Gaming Mode.

## 7. Choose the controller layout

Double-click *Return to Gaming Mode* on the desktop. Open *Library →
Non-Steam*, select the game, open the controller icon and apply the
**Gamepad** template. Steam then presents the Deck's sticks and buttons to the
game as a standard gamepad.

The launcher works with these controls too: the D-pad or left stick moves
between the buttons, A presses, B goes back to the page's entry on the left,
L1 and R1 turn the pages and the right stick scrolls. To click with the
trackpad as well, choose *Edit Layout → Trackpads*: right trackpad *As Mouse*,
click *Left Mouse Click*, and keep the rest of the Gamepad template.

## 8. First start: disc and controls

Start the game from your library. The launcher appears first.

1. On the **Game** page, the image in the `game` folder is already chosen
   (its row is marked). Otherwise pick its folder with **Change...**, for
   example on the microSD card, and click the image.
2. Leave the controls as they are: the Deck's gamepad plays as player 1 by
   itself. Keep the *Default* gamepad profile at first.
3. Press **Play**. The first start shows *Preparing graphics* while the
   shaders are compiled; let it finish. Later starts reuse them.

In Gaming Mode the game runs fullscreen. Use the right stick as the Wii
pointer and A to select. Steam's layout makes the Deck a gamepad, and while
keyboard & mouse play alone (the default) a gamepad that connects plays as
player 1. With a controller connected to the Deck as well, press a button on it
before using the Deck's own controls: it then plays as player 1. Who plays is
set in the game's main menu → **OPTIONS** → **SETTINGS** → *Controls* (or
L3 + R3 → **OPTIONS**).

The default mapping (the Classic Controller mod's, Xbox-style as on the Deck):

| Deck | Wii input |
| --- | --- |
| Left stick | Nunchuk stick (move) and Wii pointer |
| Right stick, D-pad | Wii D-pad (deke, slide tackle) |
| R1 | Wii D-pad right (deke) |
| A / B | Wii A (confirm) / B (back) |
| R2 | Wii B |
| ☰ menu / View | Wii 1, and + / − (switch stadiums) |
| X | Nunchuk C |
| L2 | Nunchuk Z |
| Y | Shake Wii Remote (hit an opponent) |
| L1 | Shake Nunchuk (switch items) |
| L3 + R3 (both sticks pressed in) | HOME: the Recharged Game Menu |

Steam keeps the Deck's STEAM button for itself, so the Recharged Game Menu
(all settings, online play) opens with both sticks pressed in together; F1 on
a keyboard opens it too. The top-left corner shows these buttons after the start.

The built-in *Classic 1.1* profile keeps the mapping of versions up to 1.1.5.

Nothing has to be shaken physically: the shake actions are buttons. To change
the mapping, open the game's **Settings → Controls → Gamepad 1** (a change to a
built-in profile makes your own copy).

From now on, start the game from your library and press **Play**.

To skip the launcher, type `--play` into the game's *Launch Options* (its
*Properties* in Steam): the game then starts straight away with the image
chosen on the **Game** page. Clear it again to change settings or to update.

## Updates, saves, music and removal

- **Updates:** when a new release is out, the launcher installs it in place by
  itself, shows its notes (the right stick scrolls them) and restarts. Your
  settings and saves stay. Online play needs the newest release. With
  `--play` the launcher does not run, so start once without it to update.
- **Saves** are in `/home/deck/Games/recharged/data/nand`.
  Copy that folder to back them up.
- **Your own music:** in Desktop Mode, copy MP3, OGG, FLAC or WAV files into
  `/home/deck/Games/recharged/music`. Then choose them in the game's
  **Settings → Sound → Own music**, in Gaming Mode too.
- **Removal:** in Steam choose *Manage → Remove non-Steam game from your
  library*, then delete the folder (back up the saves first).

## Troubleshooting

| Problem | Check |
| --- | --- |
| Buttons do nothing | Steam layout is *Gamepad*, and the game's Settings → Controls has the gamepad as player 1 |
| A connected controller does nothing in the menus | Press a button on it before using the Deck's own controls, or give it player 1 in the game's Settings → Controls |
| The game ignores the gamepad | Quit and start the game through Steam in Gaming Mode |
| The launcher ignores the buttons | Steam layout is *Gamepad* (step 7); holding STEAM, the right trackpad is a mouse and R2 clicks |
| Disc is rejected | It must be the USA version (R4QE01, revision 1) or the European one (R4QP01, revision 1 or 2) |
| Steam returns straight to Play | *Is executable*, *Target* and *Start In* (step 5) |
| Stalls or crashes | Attach `logs/recharged.log` from the game folder to an [issue](https://github.com/previouslevelgames/recharged/issues) |

More in the general [troubleshooting](TROUBLESHOOTING.md) page.
