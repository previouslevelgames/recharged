# How options work

Where each option is, when a change counts, and why an option may be missing on your
screen.

## Where the options are

| Place | How to get there | What is there |
| --- | --- | --- |
| The game's menu | `F1` (`HOME` on a controller), **OPTIONS** | [Gameplay](options-gameplay.md), [display](options-display.md), [sound](options-sound.md), [controls](options-controls.md), [advanced](options-advanced.md) |
| The launcher | **GAME**, **CONFIGURATION** | [Your game, saves, the window, updates](options-launcher.md) and [texture packs](options-extras.md) |
| Before a match | **DOMINATION**, **PRIVATE MATCH** | [The rules and cheats of that match](options-match.md) |
| The file `recharged.ini` | Any text editor | [Everything, and a few options no menu has](options-file.md) |

In the game, choose an option and read the box on the left: it explains the option in
a line or two. These pages say more. The **bold** choice in a table is the default.

Looking for one option? See [Options A to Z](options-a-z.md).

## When a change counts

- **At once:** most options of the game's menu. They are saved as soon as you change
  them.
- **From the next match:** the gameplay options that change matches, and **Performance
  mode**. A match keeps the options it started with.
- **From the next start of the game:** **Skip intro**, **Antialiasing**, the graphics API
  and card, the sensor bar, and most of the diagnostics.

In the launcher, press **SAVE** (`Ctrl` + `S`) to keep your changes, or **REVERT** to drop
them. With unsaved changes, **PLAY** asks first.

## During a match

`F1` shows only **SETTINGS** while a match runs, not the gameplay options. An offline match
is paused meanwhile. **An online match goes on**, so open the menu only when you have
time.

## Why an option is missing

Some options show only where they can do something:

| Option | It shows |
| --- | --- |
| Gameplay options | Outside matches |
| Camera, Zoom level | Outside online matches |
| Wider view | After you switch it on in [the settings file](options-file.md#the-picture) |
| TV border | With **Picture style** on TV |
| Upscaling | With **Picture style** on MODERN and a **3D resolution** other than Full |
| Corner | With **Performance numbers** on |
| Reset the levels | After you changed a sound level |
| Own music | On Windows and Linux, not on a Steam Deck |
| Bluetooth | On Windows. Elsewhere, pair in your system's settings |
| A gamepad's page | Once the gamepad is connected or chosen for a player |
| Gyro speed | With **Gyro pointer** on |
| Reopen the launcher | When you started the game from the launcher |
| Graphics API | A choice only on Windows |
| Graphics card | On Windows and Linux |
| Log window | On Windows and Mac |
| Display (launcher) | With more than one screen |

## Back to the defaults

- **Everything:** in the launcher, **CONFIGURATION**, **ADVANCED**, **Restore defaults**,
  then **SAVE**. Your game image and game folder stay.
- **Sound levels, keys, hotkeys:** each of these pages has its own reset button.
- **Gameplay, for one run:** start with `--no-tweaks`. See
  [Start options](options-file.md#start-options).
