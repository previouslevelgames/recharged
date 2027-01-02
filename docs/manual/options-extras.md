# Extras and texture packs

New images for the whole game, how to manage them, and what else needs extra files.

## Find them

![The Extras page with texture packs](images/launcher-extras.jpg)

In the launcher, open **CONFIGURATION**, **EXTRAS**. A texture pack replaces the game's images
with sharper ones. **It changes only the look**, so you can use packs online too, and your
opponent does not need them.

> [!NOTE]
> **On a Nintendo Switch** there is no launcher. Copy the pack onto the SD card instead, see
> [HD texture packs on the Switch](../SWITCH.md#hd-texture-packs).

## The options

| Option | What it does |
| --- | --- |
| Texture packs | **On** or off, for all packs together. Off shows the game's own images |
| The folder | Where your packs are, `texture_packs` in Recharged's folder at first. Click it or **Change...** to use another one, such as Dolphin's `Load/Textures` |
| The round arrow | Looks for packs again, after you changed files yourself |
| **Open** | Shows the folder, and makes it when it is missing |
| IN USE | Switches one pack on or off |
| ORDER | Drag a pack up or down. **Where two packs replace the same image, the higher one wins** |
| The three dots | Move up, Move down, and Show in folder |
| **Download** | Gets an HD pack for you, see [below](#download-an-hd-pack) |

Changes count from the next start of the game. Press **SAVE** first, or let **PLAY** ask you.

## Download an HD pack

When the online server offers a pack, the page shows its name, who made it and its size.
Press **Download** and choose (**Visit page** there opens the author's own page):

- **Install it for me:** the launcher puts the pack into your folder and switches it on.
- **Only download the file:** the `.zip` file goes into your Downloads folder, or another one
  you choose. Drop it onto the page when you want to install it.

You can hide the window while it downloads. **PLAY** closes the launcher and pauses the
download: press **Continue** on this page afterwards. If the download page refuses the file,
too many players wanted it that day. Try again later, or press **Open in browser**.

On a Steam Deck in Game Mode, the launcher always installs the pack for you.

## Which packs work

Packs made for the **Dolphin** emulator, as a folder or a `.zip` file. Inside are images
with names such as `tex1_128x128_..._14.png`, or `.dds`. They are usually in a folder called
`R4Q`, for all versions of the game, or after one version, such as `R4QE01` (USA) or
`R4QP01` (Europe).

Drop the folder or the `.zip` file onto the page: the launcher copies it into your folder.
The table shows how many images it found. **Cannot be read** means the file is damaged or not
a pack.

## Memory and loading

- The packs load while the game starts, so a large one makes the start longer.
- A large pack needs about **1 GB of memory**. Recharged never uses more than a quarter of
  your memory, or 2 GB.
- What does not fit loads during play. Such an image can show its old look for a moment.
- Packs need no converting. Recharged compresses the images itself as it loads them, so they
  need less of your graphics card.

## If something looks wrong

- **Some images are the old ones:** the pack has none for them. Images with text need one
  for each language.
- **Two packs mix:** put the one you like better higher, or switch the other one off.
- **The game stutters or stops:** try it once with **Texture packs** off. Please do this too
  before you report a problem.

## Other looks

These need no files, and are in the [gameplay options](options-gameplay.md#matches): **Blue
Peach**, **Robot goalies** and the away kits of **Mirror match**.

**Super Team** turns a team into the robots of the first Super Mario Strikers. It is not
finished, and needs a disc image of that GameCube game, so it is only in
[the settings file](options-file.md#super-team).

## For pack makers

With `dump_textures = true` in [the settings file](options-file.md#texture-packs), the game
saves every image that no pack replaces into `data/texture_dumps`, with the name your pack
needs.
