# Troubleshooting

Solutions to the problems that come up most. If yours is not here, open an
[issue](https://github.com/previouslevelgames/recharged/issues) and attach
`logs/recharged.log` from the program folder (see
[reporting a problem](#reporting-a-problem)). Steam Deck specifics are at the
end of the [Steam Deck guide](STEAM_DECK.md#troubleshooting), iPhone and iPad
ones at the end of the [iPhone and iPad guide](IOS.md#8-troubleshooting).

## The launcher does not accept my disc

Recharged runs **Mario Strikers Charged for the USA (game ID `R4QE01`,
revision 1), for Europe (`R4QP01`, revisions 1 and 2), for Japan (`R4QJ01`)
and for Korea (`R4QK01`, *Mario Power Soccer*)**. The launcher's
**Game** page shows the ID and revision of every image in your game folder;
images of versions this build cannot run are listed with the reason but cannot
be chosen.

- **Another ID or revision:** not supported. Renaming the file does not
  change the version inside it.
- **"This build accepts ISO, RVZ and WBFS disc images":** only complete
  `.iso`, `.rvz` and `.wbfs` images work; other formats (`.ciso`, `.wia`,
  `.gcz`) and extracted disc folders are not supported. A WBFS image split into
  parts (`.wbfs`, `.wbf1`, ...) works when all parts stay side by side; choose
  the `.wbfs` file.
- **"Expected a Mario Strikers Charged Wii image":** the file is another game
  or not a Wii disc image.
- **"Cannot be read":** the file is incomplete or damaged, for example after an
  interrupted copy or on a failing drive. We cannot help with the image itself.
- The image must stay where you chose it: Recharged reads it every time you
  play. If it moves or its drive is not connected, the launcher says so and
  offers **Locate...**, a copy of the same release from your game folder, or
  another image; it never switches to another image by itself.
- A game folder on a drive or memory card shows *Not found* while it is not
  connected. Its images come back when it is.

## The first start takes a while

The first start shows **Preparing graphics** while the shaders for your
graphics card are compiled. This runs once (and again after a graphics driver
update); later starts load them from the cache within seconds.

## A short stutter during play

A stutter the first time an effect appears usually means a shader was missing
from the package's list and had to be compiled on the spot. It is compiled
only once per PC. The log records it as
`Graphics: new pipeline compiled while drawing`; attaching that log to an
issue gets it added to the package, so nobody else sees the stutter.

## Online matches stutter or freeze for a moment

`logs/recharged.log` says why. After a match it has one line with its totals,
and one line for each wait of a tenth of a second or more:

```
Network: the match waited 214 ms for the other player (round trip 62 ms)
Network: a match of 412 s: waited 18 times for the other player, 1.2 s in all ...; frames of this PC over 40 ms in play: 3, the longest 52 ms
```

- **Many waits** mean the connection loses or holds back data, yours or the
  other player's. Use a cable instead of Wi-Fi, and stop downloads and
  streams during a match.
- **Many frames over 40 ms** mean this PC is too slow at times: see
  [A short stutter during play](#a-short-stutter-during-play), and close other
  programs.

Both players should run the newest version: it copes better with a bad
connection when both sides have it.

## Windows: SmartScreen blocks the program

The builds are not signed. Choose *More info → Run anyway*. Antivirus programs
can also quarantine new unsigned programs; restore the file and allow it.

## Windows: the game stops with a message about graphics

- On the launcher's **Advanced** page, set **Graphics API** to **Automatic**
  (it tries DirectX 12 when Vulkan cannot start) or to **DirectX 12**.
- Update the graphics driver, from the GPU maker (Intel, AMD, NVIDIA) or the
  PC maker. Vulkan refuses Intel drivers below 101.2111, the last two parts of
  the driver version (as in 31.0.**101.2111**).
- On a laptop with two GPUs, **Graphics → Rendering → Graphics card** chooses the one that
  draws. If only the built-in GPU is listed, the other one is switched off:
  check Device Manager → Display adapters and the laptop's GPU mode (Hybrid or
  dedicated rather than integrated only).

## macOS: the app cannot be opened

The packages on the release page are signed and notarized by Apple: macOS
only asks whether to open an app from the internet. A build from elsewhere (your
own, or one from a fork) is not signed. Allow it under *System Settings →
Privacy & Security* (*Open Anyway*), or run in Terminal:

```sh
xattr -dr com.apple.quarantine <unpacked folder>
```

While the folder still carries that quarantine mark, macOS starts
`Recharged.app` from a temporary read-only copy, where it cannot see its
modules, settings and saves. Recharged then offers to remove the mark from its
folder and start again; choose *Allow and restart*, or run the command above.

## macOS: controllers do nothing

macOS only lets an app read gamepads and Wii Remotes after you allow **Input
Monitoring** for it, in *System Settings → Privacy & Security*: for
Recharged, or for Terminal if you start `./recharged` there. Quit and restart the
game afterwards, then unplug and reconnect the controller: one that was
already connected stays silent until it is opened again.

## Linux: the program does not start

- Mark it executable: `chmod +x recharged`.
- An error about `GLIBC`, `GLIBCXX` or `CXXABI` versions means your
  distribution is older than the build machine (Ubuntu 24.04): the package
  needs glibc 2.39 and the GCC 14 C++ runtime or newer. Build the game
  yourself instead (docs/BUILDING.md).
- A message about Vulkan means the graphics driver lacks Vulkan support:
  install Mesa's Vulkan driver for your GPU (`mesa-vulkan-drivers`,
  `vulkan-radeon`, `vulkan-intel` or similar) or your GPU vendor's driver.

## A gamepad does nothing

- In the game's **Settings → Controls** (F1 or HOME → OPTIONS), give the
  gamepad to a player (`gamepad1` is the first connected one). Players fill in
  order: player 1 must be set before player 2 plays.
- Its **Gamepad N** page shows the sticks and triggers move.
- A gamepad that is not connected when the game starts joins when it connects;
  until then the next controller, or keyboard & mouse, plays as player 1.
- Many menus listen to player 1 only. With keyboard & mouse alone in the lineup
  (the default) and two controllers, such as a pad beside a Steam Deck's own
  controls, press a button on the one you play with first: it takes player 1.
- On a Steam Deck, or with Steam running, Steam Input must present the
  controller as a gamepad.

## GameCube controllers in an adapter do nothing

An adapter in PC mode works like any gamepad. In Wii U mode (Nintendo's
adapter, or a third-party one switched to Wii U) its controllers play only once
you choose them: in the game's **Settings → Controls** pick a player, then
**GameCube controller (port 1)** to **(port 4)**.

If they are not in that list, the adapter needs access on Linux or the WinUSB
driver on Windows; the same page says which is missing, and
[GameCube controller adapters](SETTINGS.md#gamecube-controller-adapters)
explains both. On macOS, switch the adapter to PC mode. Close Dolphin while
playing: only one program can use the adapter.

## A Wii Remote is not found

See [Wii Remotes](SETTINGS.md#wii-remotes): the DolphinBar must be in mode 4,
and on Linux the udev rule there must be installed once. On Windows, pair the
Remote in the game's **Settings → Controls → Bluetooth**: press **Sync**, then the red SYNC button under its
battery cover (1+2 connects it only until it turns off). If a paired Remote no
longer connects, press **Forget paired Remotes** and sync it again. Over
Bluetooth the Remote needs a sensor bar for its pointer. The game's
**Settings → Controls** shows each player's Remote and its battery.

## No sound

The game plays through your system's default audio device. Check
**Mute**, **Master volume** and the **Sound levels** in the game's
**Settings → Sound** (F1 or HOME → OPTIONS).

## Resetting the settings

**Advanced → Reset → Restore defaults** resets every setting except your disc.
To start completely fresh, quit and delete `recharged.ini` from the program
folder. Saves are separate and stay.

## Reporting a problem

Open an [issue](https://github.com/previouslevelgames/recharged/issues) with:

- the version (launcher **About** page, or the first line of the log),
- your system and graphics card,
- the controllers you used, and what you did when the problem appeared,
- `logs/recharged.log` from the program folder (it is replaced on the next
  start, so copy it first). On Windows a crash also leaves
  `recharged-crash.dmp` there; attach it too.

The log can contain your user name in file paths.
