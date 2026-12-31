# Advanced options

Language, Discord, the launcher and your graphics card, and tools for finding a problem.

## Find them

![SETTINGS, ADVANCED in the game](images/game-advanced.jpg)

In the game, press `F1` (`HOME` on a controller) and open **OPTIONS**, **SETTINGS**,
**ADVANCED**. The launcher has an **ADVANCED** page of its own, for updates, files and a full
reset: see [Launcher options](options-launcher.md#advanced).

## Interface

**Menu language** (**Automatic**): the language of everything Recharged adds: the launcher,
the Recharged Game Menu and its messages. Automatic takes your computer's language when
Recharged has it, otherwise English. The game's own texts have
[a language of their own](options-launcher.md#game-language).

**HUD** (**Straight, captain colours**): the scoreboard during a match. It changes at once,
also in the middle of a match.

- **Classic:** the game's own.
- **Straight** or **Slanted:** Recharged's scoreboard, with upright or leaning edges, in
  orange and blue.
- **Straight** or **Slanted, captain colours:** the same in the colours of the two captains.

## Discord

- **Discord status** (on): while Discord runs on your computer, your profile there shows
  that you play Recharged, with the menu you are in, or the match, its score and its time.
  Off, Discord shows nothing. It is missing in builds that do not come from the project.
- **Discord pictures** (on): RANKED shows the players' Discord pictures in place of their
  Miis. It is your choice for your screen only: your opponent decides what theirs shows.

## Launcher

- **Reopen the launcher** (on): closing the game brings you back to the launcher. It shows
  only when you started the game from there.
- **Launcher size** (**Automatic**, 75 to 200 %): makes the launcher larger or smaller.
  Automatic follows the scaling of your screen.

## Graphics

Both count from the next start of the game.

- **Graphics API** (**Automatic**): the way the game talks to your graphics card. You have a
  choice only on Windows. Linux always uses Vulkan, a Mac always Metal.
  - **Automatic** uses Vulkan, and DirectX 12 if Vulkan cannot start.
  - **Vulkan** or **DirectX 12** uses only that one. Try the other one if the game does not
    start or shows glitches.
- **Graphics card** (**Automatic (fastest)**, on Windows and Linux): which card draws the
  game, if your computer has two, as many gaming laptops do. If the slow one draws it,
  choose the fast one here. It says **Not found** when the chosen card is gone, and the game
  then uses the fastest.

## Diagnostics

Leave these alone unless you look for a problem, or somebody asks you for a log. All of
them are off at first.

- **Performance stats** (from the next start): writes down how long every frame took. Each
  run makes two files in the `logs` folder: a table with every frame, and a summary with the
  slowest ones and the time per stadium. It costs almost no speed. Use it when the game
  stutters and the numbers of [the overlay](options-display.md#overlay) do not say why.
- **API validation** (from the next start): checks everything the game tells the graphics
  card, and writes mistakes into the log. **It slows the game down.** For broken graphics
  only, and best when asked.
- **Log detail** (**Info**, from the next start): how much the log says. Each step has
  everything of the one before:
  - **Errors:** only what went wrong.
  - **Warnings:** also what looks wrong.
  - **Info:** also your settings, devices and what the game does.
  - **Debug:** everything, with the time on each line. Good for trouble with online matches.
- **Verbose console:** adds the messages for developers, and the game's own. It also writes
  down every step of connecting a Wii Remote.
- **Log window** (Windows and Mac): shows the log in a window of its own while you play.
  Closing it does not stop the game.

> [!TIP]
> Reporting a problem? Send `logs/recharged.log` from Recharged's folder. The next start
> replaces it, so take it right away. It can contain your user name.
> [How to report a problem](../TROUBLESHOOTING.md#reporting-a-problem).

Switch the diagnostics off again when you are done.
