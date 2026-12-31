# Launcher options

Your game, its window, updates and your files: every option of the launcher.

## Save or revert

The launcher keeps your changes only when you press **SAVE** (`Ctrl` + `S`). **REVERT** drops
them. With unsaved changes, **PLAY** asks first. The light bulb next to **REVERT** opens the
welcome guide again.

## Game images

![The Game page with a game image](images/launcher-game.jpg)

**GAME** lists the images of Mario Strikers Charged it finds. The marked one is what
**PLAY** starts: click another one to change it.

- **Game folder:** where it looks. Click it, or **Change...**, to choose another one.
- **Subfolders** (on): also looks in folders inside it, up to four levels deep.
- **Choose file...:** plays an image from anywhere else. You can also drop it onto the
  launcher.
- The round arrow looks through the folder again.

## Game language

**Text language** (**Automatic**): the language of the game's own texts. Automatic takes your
computer's language if your version of the game has it, otherwise English.

| Version | Languages |
| --- | --- |
| USA | English, French, Spanish |
| Europe | English, German, French, Spanish, Italian |
| Japan, Korea | Only their own |

## Save data

- **Save folder** (empty means `data/nand` in Recharged's folder): where your progress and
  trophies are. **A new folder starts without saves**, and the old one keeps its own.
  **Default** goes back.
- **Open folder:** shows the saves, for a backup of your own.
- **Import from Dolphin:** copies your save from the Dolphin emulator. Your current one is
  backed up first.

Each version of the game has saves of its own, as on the Wii.

## Graphics

![The Graphics page of the launcher](images/launcher-graphics.jpg)

**CONFIGURATION**, **GRAPHICS**. Everything else about the picture is
[in the game](options-display.md).

- **Window size** (**1280 x 720**): how large the window opens the first time. After that it
  opens as you left it.
- **Fullscreen resolution** (**Desktop**): Desktop is the sharpest, and the one to keep.
  Another one switches your screen to it while you play.
- **Display:** which screen the game opens on. It shows only with several screens.
- **Antialiasing** (**4x MSAA**): see below.
- **Graphics API** and **Graphics card:** the same as
  [in the game](options-advanced.md#graphics), for when the game does not start.
- **Shader cache, Clear:** deletes the prepared graphics. The next start prepares them again
  and takes longer. Try it when effects look wrong after a new graphics driver. Saves and
  settings stay.

## Antialiasing

It smooths the jagged edges of players and stadiums. It counts from the next start.

| Choice | What you get | Cost |
| --- | --- | --- |
| Off | Jagged edges | None |
| FXAA | Smooths the finished picture. Text and fine detail get a little softer | Nearly none |
| **4x MSAA** | Smooth edges on players and stadiums | Some |
| 4x MSAA + FXAA | Both | Some |
| 4x SSAA | The smoothest, also inside images, such as stripes on banners | The most |

## Advanced

![The Advanced page of the launcher](images/launcher-advanced.jpg)

**CONFIGURATION**, **ADVANCED**.

- **Menu language** and **Launcher size:** the same as
  [in the game](options-advanced.md#interface). They count at once.
- **Updates:** the status, and **Check now**. The launcher installs a new version by itself
  when it starts. You can play online only with the newest one.
- **Settings file** and **Logs:** **Open folder** shows where they are.
- **Restore defaults:** puts back every option, also the game's. Your game image and game
  folder stay. Press **SAVE** to keep the result.

## Other pages

- **PLAY, the bell on the RANKED box:** the
  [notification sound](options-sound.md#notification-sound), off or on.
- **PLAY, Release or Test:** **Release** is the official version. **Test** adds test builds,
  to try a change before it is out. Its menu lists them when there are several.
- **REPLAYS, Keep replays** (on): keeps a replay of each match on your computer.
- **REPLAYS and LIVE, Open in a new window:** the launcher asks before it opens a match. With
  this on, the match opens in a window of its own and the launcher stays open. Off, it opens in
  the Recharged you have open. The game has the same switch beside **WATCH**, as **NEW WINDOW**.
- **ONLINE, MATCH RULES:** your [presets for private matches](options-match.md#presets).
- **ONLINE, SIDEKICKS:** the three sidekicks each captain starts with. The change goes into
  your save, and the game's own sidekick screen shows it too.
- **CONFIGURATION, EXTRAS:** [texture packs](options-extras.md).

## With RecompLauncher

Do you start Recharged from [RecompLauncher](https://recomplauncher.com)? Then two things
differ:

- **RecompLauncher installs the new versions.** The ADVANCED page has no **Updates**.
- **Your files are in its folder:** settings, saves, replays, texture packs, music and logs are
  in `recompdata`, inside the folder of the game.
