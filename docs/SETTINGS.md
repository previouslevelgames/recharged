# Settings

Everything the launcher and the game's menus set is saved in `recharged.ini`
beside the program; [`recharged.ini.example`](../recharged.ini.example)
explains every key. The launcher keeps what the game must know before it starts
or needs files and folders; everything that can change while the game runs is
in the game: **OPTIONS** in its main menu, or **F1** (HOME) → **OPTIONS** from
any menu, with **GAMEPLAY** and **SETTINGS** (*Display*, *Sound*, *Controls*,
*Advanced*); during a match **F1** (HOME) → **SETTINGS**. This
page covers the settings that need more than a label: game images, graphics,
audio, Wii Remotes, saves, texture packs, updates and command-line options. For installing, see the
[install guide](INSTALL.md); for the full list of features and controls, the
[feature list](FEATURES.md).

## What is stored where

Everything stays in the program folder:

| Path | Contents |
| --- | --- |
| `recharged.ini` | Your settings (older versions: `mscharged.ini`, copied at the first start) |
| `data/nand/` | The game's Wii saves (or the folder set under *Game → Save data*) |
| `data/pipeline_cache.db` | Compiled shaders for your graphics card |
| `data/launcher/` | What the launcher found in your game images, and their banners |
| `data/online/` | Your competitive play and RetroAchievements sign-ins and your Discord friends' link, one file each per settings file (readable only by you) |
| `texture_packs/` | Texture packs (or the folder set under *Extras → Mods*) |
| `data/texture_dumps/` | The game's textures, when `[mods] dump_textures` is on |
| `replays/` | A replay of every offline match ([replays](REPLAYS.md)) |
| `logs/recharged.log` | The log of the last run |
| `screenshots/` | Screenshots taken with the screenshot key (**P** by default), in the folder the game was started from |

Updates replace only the program's own files; these stay. If the program
folder is not writable, the log goes to your user's application data folder
instead.

Started by [RecompLauncher](https://recomplauncher.com), all of this and the
`music` folder are in the folder it keeps for the game (`recompdata` in the
game's folder, named by `RECOMPLAUNCHER_DATA`) instead, and RecompLauncher
installs the updates.

## Game images

*Game → Game images* is one table of the Mario Strikers Charged images
(`.iso`, `.rvz`, `.wbfs`) in your game folder: title, region, revision, game
ID, format, size and file name. Click a column title to sort by it.

**Choosing the image.** Click an image to play it: its row is marked, and Play
starts it from then on (`[game] disc`, saved with your settings). Sorting or
refreshing never changes it. **Choose file...** (or dropping an image onto the
launcher) plays an image from outside your game folder; it stays chosen until
you click another image, whatever folder you select. Images of versions this
build cannot run yet are listed with the reason and cannot be chosen. If the
chosen image moves or its drive is not connected, its row and the Play page say
so; click the row (or **Locate...**) to find it, use a copy of the same
release, or choose another image. Recharged never switches to another image by
itself.

**Game folder.** By default the `game` folder beside the program; clicking it
(or **Change...**, or dropping a folder onto the launcher) selects another one,
and *Subfolders* also lists the images up to four levels below it. The list
always shows the folder as it is now: it is read again at every start, when you
select a folder or switch *Subfolders*, and with the refresh button. When the
new folder or setting leaves out the chosen image, the folder's first playable
image takes its place, or none when the folder has none. A folder on a drive or
memory card that is not connected shows *Not found* until it is. Images of
other games are left out.

**Banners.** The small horizontal pictures are the banners the game puts into
its Wii save, one per region. The launcher reads each one from your own image
and keeps a copy in `data/launcher/banners/`; Recharged ships no game artwork
and downloads nothing.

The folder is stored as `[game] folder` and `folder_subfolders` in
`recharged.ini`; a relative folder counts from the settings file, like the
disc.

## Graphics

**Graphics API.** Linux uses Vulkan and macOS uses Metal. On Windows,
**Graphics → Rendering → Graphics API** chooses Automatic, Vulkan or DirectX 12 for the next
start (`[display] backend = auto`, `vulkan` or `d3d12`). Automatic uses Vulkan
and switches to DirectX 12 when Vulkan cannot start, for example when the
graphics driver is too old for it. A chosen API is never switched: if it fails,
the game says so. Keep the shader compiler DLLs from the Windows package beside
`recharged.exe`.

**Graphics card** (Windows and Linux, **Graphics → Rendering → Graphics card**,
`[display] gpu`). *Automatic* draws with the fastest card; on a PC with two
(a gaming laptop, say) you can choose one. The launcher lists the cards
Windows offers (on Linux, those with a Vulkan driver) and stores the choice as
the card's PCI ID, such as `10de:1f99`. A card switched off in Device Manager or
by a laptop's GPU mode is not listed, and a chosen card that the graphics API
does not offer falls back to *Automatic*.

**Preparing graphics.** Before the game starts, Recharged builds the game's
drawing and effect pipelines for your graphics card: the ones listed in the
package's `assets/graphics/initial_pipeline_cache.db`, recorded from runs
through every stadium and captain, plus any others the game has used on this
PC. The first start compiles them all once, on several processor cores; later
starts load them from the cache. A new graphics driver can trigger a new
compile. Nothing is prepared during play: a pipeline missing from the list
compiles when it is first drawn, which can cause one short stutter, and is
prepared from the next start on. The log records each one
(`Graphics: new pipeline compiled while drawing in … ms`); attaching such a
log to an issue gets the pipeline added to the package for everyone.

**Clear shader cache** (Graphics → Rendering) removes the compiled
shaders and the pipelines learned on this PC. The next start prepares the
bundled list again. Saves, settings and frame recordings are kept.

**Frame rate** (Settings → Display → Frame rate, `[display] frame_rate`) draws above the
console's 60 FPS: `display` follows the refresh rate of the window's display,
`unlimited` sets no limit, and a number from 30 to 1000 caps the rate. VSync
holds any rate to the display's. The game keeps its own speed; movies and
everything else timed by the Wii's video signal stay at their real rate. The
log's `Frame rate:` line shows how frames are paced.

**In the background** (Settings → Display, `[display] background_throttle`
and `background_frame_rate`: 15, 30 by default, or 60; *No limit* turns it off)
draws at most that many frames per second while the game's window is minimized or another window has
the focus, to save power. The chosen frame rate returns as soon as you go
back to the game. Under gamescope (Steam's Game Mode, or gamescope on a
desktop) the game always looks focused and visible, so it keeps its frame
rate there. The game keeps
its own speed, online matches included; a few effects that change once per
frame, such as blinking images, run slower while in the background.

**Picture** (Settings → Display → Picture, `[display] aspect`). **16:9** (the
default) is the game's widescreen layout and **4:3** its original one; both
keep their shape. A window keeps that shape when you resize it, so the picture
fills it; a display of another shape (16:10, 21:9) shows bars beside or above
and below the picture. **Stretch** (`stretch`) fills the whole window or
display, changing the picture's shape: it uses the 16:9 layout, or 4:3 on
screens closer to that shape. **Wider view** (`wider_view = true`, with 16:9)
fills a screen of another shape in matches without stretching: the game shows
more of the stadium at the sides of a wider screen (21:9) or above and below a
taller one (16:10, the Steam Deck), with the HUD in the 16:9 middle. Menus keep
their 16:9 picture. **F** switches the stretched picture or the wider view on
and off while playing, for that run.

**3D resolution** (Settings → Display → 3D resolution, `[display] resolution`). **Full**
(`window`, the default) draws the game at the resolution its picture has on the
screen, the sharpest. **Native** is the Wii's 640 x 448 and **2x-4x** its
multiples, for slower graphics cards. **Page Up** and **Page Down** change it
while playing, for that run.

**Picture style** (Settings → Display → Picture style, `[display] picture`). **Modern**
draws the game's picture crisp, straight into the window; when the 3D
resolution is not Full, **Upscaling** scales it to the screen smoothly
(`clean`) or with square pixels (`sharp`, the default). **Original TV**
(`soft`) adds the Wii's flicker filter and a TV's softness. **TV border**
(`tv_border = true`) also shows the empty border a Wii sends around its
picture, which a TV hides.

**Window size** and **Fullscreen resolution** (launcher: Graphics → Screen) list the
sizes your graphics card offers for the display. The window's size (`[display] width` and
`height`), of the picture's shape while the window keeps it; a size larger
than a window can take there opens as the largest window that fits. The game
window also opens at the size and place you leave it at
(`remember_window = false` turns that off; the place is `position`). Wayland
desktops place windows themselves. In fullscreen the screen has its resolution
(`fullscreen_resolution`): **Desktop** (`desktop`, the default) keeps the
display's own; another (`1280x720`) switches the display to it while the game
runs. A resolution of another shape than the display may be stretched by the
display or shown with bars.

**Fullscreen** (Settings → Display → Fullscreen, `[display] fullscreen`) covers
the whole display, at the resolution chosen for it, and is kept for the next
start. **Alt+Enter** (Option+Return on a Mac, the `fullscreen` hotkey) switches
between fullscreen and a window for that run only; that Enter never presses A.
On Windows and Linux **F11** does the same, unless you gave F11 to a button or
another hotkey.
**Display** (Graphics → Screen, `[display] monitor`) chooses the screen the game
opens on when there are several.

**Antialiasing** (launcher: Graphics → Screen → Antialiasing, `[display] antialiasing`,
from the next start) smooths
jagged edges. **4x MSAA** (`4x`, the default) smooths the edges of 3D shapes.
**FXAA** (`fxaa`) smooths the finished picture at almost no cost, but softens
fine detail and text a little. **4x MSAA + FXAA** (`4x_fxaa`) does both.
**4x SSAA** (`4x_ssaa`) shades each of the 4 samples of a pixel, which also
smooths the edges inside textures, such as stripes on banners; it costs the most.
**Off** (`off`) is the lightest. Multisampling always uses 4 samples: the
graphics layer offers no 2x or 8x.

**Performance mode** (Settings → Display, `[display] performance_mode`, from
the next match; the antialiasing from the next start) lightens matches for weaker PCs: no
antialiasing, crowd, background NPCs, ambient stadium effects, bloom, heat
distortion, depth of field or stadium shadows. Gameplay is untouched: hazards,
lightning, wind, debris, character and ball shadows stay, and so do the effects
that show them. It keeps your 3D render size, leaves the menus as they are, and
restores your antialiasing preference when turned off.

**Performance numbers** (Settings → Display, `[display] fps_overlay` and
`fps_overlay_corner`) show `FPS | GPU | CPU` in a corner of your
choice, also in fullscreen, and `LAT` in a network session and `DLY` and `RB`
in a network match with rollback. GPU and CPU are total system usage, including
other apps; drivers that hide the GPU counters show `N/A`. **LAT** is the
slowest connection's round trip in milliseconds, measured by the game's own
ping every two seconds. **DLY** is your input delay in milliseconds. **RB** is
the most steps the game predicted at once since the last reading.

## Audio

**Master volume** and **Mute** (Settings → Sound) set the game's whole output.
**Sound levels** (Settings → Sound, `[audio] music_volume` to `movie_volume`) set each kind
of sound from 0 to 100 % of the level the game gives it, for example to turn
the music down for a recording while voices and effects stay:

| Level | Sounds |
| --- | --- |
| Music | Menu and match music |
| Sound effects | Kicks, tackles, items, the electric fence, stadium and weather sounds |
| Voices | The characters' voice lines, also in the menus |
| Crowd | The stadium crowd's cheering and chants |
| Menus & HUD | Menu clicks and prompts, the studio logo's jingle, the sounds of the match's on-screen display |
| Cutscenes | Captain introductions, goal celebrations, Mega Strikes and the scenes after a match, with their own music and voices |
| Movies | The intro movie, the stadium previews and the credits |

They change at once, for what plays on the PC only: the sounds the
game also plays on a Wii Remote's speaker keep their level there, which the
Remote's **Speaker volume** sets. They replace the music, sound effect and
voice settings of the game's own *Audio Options*, which open this page: a save
that has those turned down hands them over to the levels here (its effects
also to Crowd and Menus & HUD) and gets them back to full. Only with the game's
own menus (`override_retail_menus = false`, the Switch version) do they still
apply on top. The log's `Sound levels:` line lists the levels in use.

**Notification sound** (Settings → Sound, `[audio] notification_sound`) is the
chime when someone challenges you, accepts your challenge or wants to play
RANKED. The bell at the top right of the launcher's RANKED box turns it off or
on with one click. It plays at the master volume and not when muted.

**Own music** (Settings → Sound → Own music, `[music]`) plays your own songs in
place of the game's music, on Windows and Linux (the Steam Deck too). The songs
are the MP3, OGG, FLAC and WAV files of the `music` folder beside the program;
**OPEN MUSIC FOLDER** shows it, and a song dropped on the game's window is
copied into it. Steam's Gaming Mode can't show folders: there, copy songs in
Desktop Mode. Each place has its own: the title screen, the main menu, the pause
menu, the other menus' music, each stadium and overtime. A song starts, pauses
and ends where the game's own music does, and starts again when it ends. It is
as loud as **Music** and the master volume say. Seven stadiums (Battle Dome,
Bowser Stadium, Crater Field, Konga Coliseum, Pipeline Central, The Palace and
The Underground) have no music, only a recording of the crowd: the song plays
over it.

`enabled = false`, the page's switch and the `own_music` hotkey (**F3**) bring
the game's own music back without forgetting the songs. The game itself runs
the same with and without them, so matches, replays and online play are not
affected. A song that is missing or cannot be read leaves its place with the
game's music; the log's `Own music:` lines say which place.

## Wii Remotes

Real Wii Remotes (or Wii Remote Plus) with a Nunchuk work on Linux and
Windows, either through a **Mayflash DolphinBar** in mode 4 or paired directly
over **Bluetooth**. On macOS they are untested. MotionPlus and other
extensions are not supported.

- **DolphinBar:** press SYNC on the bar, then SYNC under the Remote's battery
  cover.
- **Bluetooth on Windows:** the game's **Settings → Controls → Bluetooth**
  connects and pairs Remotes itself, without the Windows Bluetooth settings:
  - **Sync** pairs a Remote for good, as on a Wii: press Sync, then the red
    SYNC button under the Remote's battery cover. From then on any button
    connects it. Sync ends once it has found
    a Remote, after at most about 12 s.
  - **Continuous scanning** (`[controls] bluetooth_search`, on by default)
    searches while the Bluetooth page is open, and during a game while a
    player's Remote has dropped out. A
    Remote whose red SYNC button you press is paired for good, as with Sync;
    one you press 1+2 on is only connected, until it turns off. **Search
    once** searches once.
  - The Bluetooth page says whether a Remote was paired or only connected. A Remote that connects during a
    game takes the next free player.
  - **Forget paired Remotes** forgets every Wii Remote Windows remembers, for one that no longer connects (for example
    after it was synced with a Wii again); sync it again afterwards.

  Searching can briefly disturb other Bluetooth devices such as headphones.
- **Bluetooth elsewhere:** press SYNC and connect "Nintendo RVL-CNT-01" in
  your system's Bluetooth settings (no PIN).

Over Bluetooth the Remote needs a separate sensor bar for its pointer.
The game's **Settings → Controls** has the Wii's own Remote settings (the
sensor bar and sensitivity count from the next start):

- **Sensor bar** (`controls.sensor_bar`): whether the bar sits at the
  `bottom` or `top` of the screen. It must be in view of the Remote's camera
  (sit about 1 m or more away when it is on top).
- **Sensitivity** (`controls.ir_sensitivity`, 1-5, default 3): how readily
  the camera sees the bar, as in the Wii's sensor bar settings. Raise it when
  the pointer drops out far from the bar, lower it when lamps or windows
  disturb it.
- **Nunchuk pointer** (`controls.nunchuk_pointer`, off): the Nunchuk's stick
  moves the pointer instead of the sensor bar, for players who have no bar or
  sit where the Remote cannot see it. It starts in the middle in every menu and
  in the goalie's Mega Strike save, moves at the **Pointer speed** below, and
  works however you hold the Remote. It counts at once and for every Wii Remote
  with a Nunchuk; one without keeps the sensor bar
  ([#279](https://github.com/previouslevelgames/recharged/issues/279)).
- **Speaker volume** (`controls.speaker_volume`, 0-100, default 70 like the
  Wii): the game plays some sounds on each player's Remote as well as on the
  TV. 0 sends no sound to the Remotes (turning the speakers off or on counts
  from the next start, a new volume at once). How clean it sounds depends on the
  Bluetooth link; turn it down or off if it crackles. The log
  (`logs/recharged.log`) says when the connection was too slow for it.

**Rumble** (Settings → Controls) switches rumble for Wii Remotes and gamepads
(`controls.rumble`) and sets how strongly gamepads rumble
(`controls.rumble_strength`, 0-100). A Wii Remote's motor is either on or
off. A connected Wii Remote lights the light of its player, in the launcher
too (all lights off when it does not play); with rumble on it rumbles briefly
when it becomes a player: in the launcher, when the game starts, and when it
connects again during a game.

**Pointer speed** (Settings → Controls; `controls.pointer_speed`,
25-300 %, default 100, on the Switch 200): how fast a gamepad's stick, or the
Nunchuk's with **Nunchuk pointer** on, moves the pointer. At 100 %, a stick
pushed all the way takes it across the picture in 0.8 seconds. Raise it if a
Mega Strike's balls are too fast for your stick; tilting the stick less still
moves the pointer slower.

**Who plays:** each of players 1-4 is keyboard & mouse, a Wii Remote, a
gamepad, or off (`controls.player1` to `player4`: `keyboard`, `remote1`-`remote4`
for DolphinBar slots, `remote-<address>` for a Bluetooth Remote,
`gamepad1`-`gamepad4`, `gamecube1`-`gamecube4` for the ports of a GameCube
adapter in Wii U mode, `off`). Players fill in order.

**Switching controllers on during the game.** A controller of the lineup that
is not connected when the game starts joins when it connects: the connected
ones close up from player 1, the missing ones keep the players after them.
While none is connected, keyboard & mouse plays as player 1 and hands it over
when player 1's controller connects. The same happens when player 1's
controller switches off or loses its connection during the game: 3 seconds
later keyboard & mouse take over player 1 until it is back. A Wii Remote or
gamepad that is not in the lineup takes the next free player when it
connects, as on a Wii; that does not change the lineup. Only while keyboard &
mouse play alone (the default lineup: player 1 `keyboard`, the others `off`)
does the first such controller play as player 1 instead, with keyboard & mouse
as player 2, so a Steam Deck or a PC played with a controller needs no setup.
With more than one, such as a Steam Deck's own controls and a pad in your
hands, the others keep playing, and as long as player 1's controller has not
been used, a button pressed on another one gives that one player 1 (they swap
players). Neither happens during a match, where it would swap the sides. A
lineup chosen with a controller in it, such as keyboard & mouse as player 1 and
a gamepad as player 2, stays as it is. Controllers in a
[GameCube adapter in Wii U mode](#gamecube-controller-adapters) never join by
themselves: choose them for a player first.

**Changing players.** *Controls* in the game's **SETTINGS** lists players 1-4
with their controllers and each Remote's battery level (also the ones that
joined freely); choose
a player to give them keyboard & mouse, a connected Wii Remote or gamepad, or
**OFF**. A controller that already plays as another player swaps places with
this player's, and the players close up by the same rule as at start. The
change counts at once and is saved as the lineup. A controller that is
connected but no longer in the lineup sits out until it connects again. The
players cannot change during a network match.

**Keys and gamepad profiles** (`[keyboard]`, `[gamepad_profileN]`) are set in
the game's *Controls* → **Buttons**. Each action takes up to two keys, or up to
three gamepad inputs; the middle and side mouse buttons (`Mouse Middle`,
`Mouse 4`, `Mouse 5`) can take a key's place, while left and right click stay
A and B. *Keyboard & mouse* lists the actions; choose one, then a key, and press the new
key or mouse button. It counts at once and is saved; a left or right click
stops waiting. Keys show the names of your keyboard layout (QWERTZ, AZERTY,
...); the settings file keeps the key positions by their US names, so it
works with every layout. One gamepad input can press several actions at once (a press does
all of them). *Gamepad N* picks the gamepad's profile and changes its sticks,
dead zones, trigger press point and gyro pointer, with its sticks and triggers
shown live (while that page shows, they press and steer nothing; its D-pad and
buttons work the page), and under *Buttons* which
gamepad inputs press each Wii button: choose one, then press the new input on
that gamepad (it waits ten seconds; meanwhile that gamepad presses nothing
else). **Name** renames the gamepad's own profile or deletes it (its gamepads
then play with Default). A gamepad profile also sets, for both sticks:

- **Inner dead zone** (`inner_deadzone`, 0-30 %, default 15): the stick rests
  until it is tilted this far. Raise it if a worn stick drifts.
- **Outer dead zone** (`outer_deadzone`, 70-100 %, default 71): from this tilt
  on the stick is pushed all the way. The defaults play like a Nunchuk on the
  Wii; the game's own Nunchuk dead zone is already included, so these are the
  only ones you feel.
- **Trigger press point** (`trigger_press`, 10-90 %, default 50): a trigger
  bound to a button presses it past this much of its travel.

**Stick calibration** (*Gamepad N* → *Stick calibration*, while the gamepad is
connected) is for a stick that drifts, or that plays stronger to one side than
to the other. The page shows both sticks as the controller reports them, where
each rests (the cross) and its edge.

- **Set center**: let go of both sticks. After about a second, where they rest
  is their middle. A stick that moves, or rests more than 40 % off, keeps its
  old one.
- **Calibrate range**: roll each stick slowly round its edge twice, then choose
  **Save range**. Its edge is then full tilt in every direction, however far
  the stick really gets there. A stick that was not rolled all the way round
  keeps its old range; going back saves nothing.
- **Reset calibration**: both sticks play as the controller reports them.

Set the center first; setting it again later keeps the range. Both come before
the dead zones, so a calibrated stick may do with a smaller inner dead zone,
and they count wherever the stick does: moving, pointing, as buttons and with
the real Nunchuk stick. The calibration belongs to the controller, not to its
profile: each controller keeps its own, told by its serial number (stored as a
short hash) or, in a GameCube adapter, by its port. Some have no serial number,
such as Xbox controllers on Windows; every controller of that model then has
the same calibration, and the page says so. A controller in a GameCube adapter
learns its range while you play, so roll its sticks round once before you
calibrate. Wii Remotes and Nunchuks need none: they bring their own from the
factory, and the game uses it.

The settings file keeps up to 16 controllers in `[stick_calibrationN]`
sections, the one calibrated last at the end. Centers (x, y) and ranges (32
directions, the first to the right, then clockwise, or `none`) are in
thousandths of the controller's own range.

**Real Nunchuk stick** (`octagon_stick`, off by default) makes the Nunchuk
stick play like a real one. The controller's round travel is stretched onto
the Nunchuk's octagonal gate, and the game applies its own dead zone of 15
counts on each axis, so a nearly straight push reads straight. The two dead
zones then shape the pointer stick only.

**Sticks** (`sticks`): which stick moves the Nunchuk stick and which the
pointer. `split` (Nunchuk left): the left stick moves the Nunchuk stick and the
right one points; `swapped` (Nunchuk right) the other way round; `shared`: the
left stick does both, as the Classic Controller mod for the Wii game does, and
the right stick is free. Settings files from before it say `swap_sticks = true`
for swapped, and their profiles stay split otherwise. A stick pointer, like
the gyro pointer, starts in the middle whenever the game turns the pointer on
(menus, a goalie's Mega Strike defence); in a match the game reads no pointer,
so the left stick moving it meanwhile changes nothing. It is the game's
pointer only: the mouse cursor never moves.

**Sticks as buttons**: pushing a stick one way past half its travel can press
any action, like a button (`rightstick_up`, `leftstick_left` and so on in the
INI). To bind one, select the action and push the stick. With shared sticks
or the gyro pointer on, **Right stick as D-pad** puts the free stick on the
D-pad: in a match the D-pad dekes with the ball and slide-tackles without it. A stick that
also moves the Nunchuk stick or the pointer does both at once; the profile page
says so.

**Gyro pointer** (`gyro_pointer`, off by default): a controller with a gyro,
such as a PlayStation or Switch Pro controller, points by turning it, like a
Wii Remote, instead of with the stick. **Gyro speed** (`gyro_speed`, 25-300 %,
default 100): at 100 %, turning the controller about 25 degrees moves the
pointer across the picture. **Recenter pointer** (`recenter_pointer`, default
the right stick click) puts it back in the middle; it also goes there whenever
the game turns the pointer on, as at the start of a goalie's Mega Strike
defence. A controller without a gyro points with its stick. Controllers seen
through Steam Input usually show the game no gyro.

The profile page shows both sticks and triggers live with these settings, and
the gyro pointer when it is on.
**Default** is the layout of the Classic Controller mod for the Wii game, by
the controller's labels: A and B (the right trigger presses B too), X for C,
the left trigger for Z, Y to shake the Remote and the left bumper to shake the
Nunchuk; the D-pad, the right stick and the right bumper (a deke) press the
D-pad; Start and Back press 1, and + and − as well (they switch stadiums and do
nothing in a match); 2 is unused. The left stick moves both the Nunchuk stick
and the pointer (`sticks = shared`). A Nintendo controller gets the same
labels in its own places; a GameCube controller has Start for 1 and +, X for
C, Y and Z for the shakes, R for the deke and the C-stick for the D-pad.

The built-in profiles never change: **Default**, and **Classic 1.1**, the
Default of versions up to 1.1.5, both laid out for the connected controller,
plus any that come with the game; changing one makes your own copy. Their
names are taken: an own profile that already had one gets a number added.

**Hotkeys** (the game's Settings → Controls → Hotkeys, `[hotkeys]`) work in the game window whoever
plays: **P** saves a screenshot (`screenshot`), **H** shows or hides the HUD in
a match (`hud`), **F** stretches the picture over the window or gives it back
its shape (`stretch`), **Page Up** and **Page Down** raise and lower the 3D
resolution (`resolution_up`, `resolution_down`), and **Alt+Enter**
(Option+Return on a Mac) switches between fullscreen and a window
(`fullscreen`), as **F11** does on Windows and Linux; the last four last for the run. **F1** opens and closes the
**Recharged Game Menu** (`panel`) in the game's own look; HOME on any controller
does the same (on a Steam Deck, whose Guide button Steam keeps, both sticks
pressed in together: L3 + R3), and **F2** opens it on the gameplay options (`game_options`).
**F3** switches between your own songs and the game's music (`own_music`, Windows and Linux). The menu
has **ONLINE**, **OPTIONS** and **QUIT RECHARGED**. During a match it has only
**SETTINGS** and **QUIT RECHARGED** (with **F2** too): nothing online can start
then, and the match keeps the gameplay options it started with.

- **ONLINE** (the **PLAY ONLINE** page): your set, then **QUICK PLAY** with
  **RANKED MATCH** (the game's online RANKED from anywhere in its menus: it
  takes the game by itself into a RANKED search, with your own Mii (else the
  Mii online last in the game, else its first Mii; the game's Mii list never
  shows); from another menu it goes on once you are back on the main
  menu or the online menu (or the screen after its RANKED MATCH or FRIEND
  MATCH), and until then **RANKED MATCH** opens a page with
  **STOP** (starting another match calls it off too); it is grey when the game started without the launcher signed in
  to the server (*Needs signing in*), since a RANKED draft needs the
  server's ticket of your ELO; on a server where RANKED is for Discord
  players, from WFC server 1.3.9, it is grey without Discord: *Needs
  Discord*, connect it in the launcher; the game's own RANKED MATCH in its
  online menu says so in a popup instead of searching),
  **PRIVATE MATCH** (a challenge to answer, your friends online and your last
  opponents of a set, to challenge by rules you choose), and after a set
  played in this game **REMATCH** with your opponent's name (the set again by
  its rules; whose turn it is picks the stadium). A challenge or a rematch you
  send closes the menu: a box in the bottom-right corner shows it until it is
  answered (a challenge or rematch at most a minute), with **CANCEL** (a
  click, or **CANCEL REQUEST** on QUICK PLAY),
  **LEADERBOARD** (this season's and today's leaders and your place, with a
  player profile; on a server with mariostrikers.gg, its MSC 1v1 ladder of
  the season instead, whole: place, name, rank, record and ELO), and
  **FRIEND LIST** (party invites and friend requests to you, while there are
  any; your friends, online or not, and your requests waiting for an answer;
  **ADD FRIEND**, which finds anyone by a name typed, as forgiving as it can
  be; your last opponents of a set who aren't friends; and the players you
  blocked; a player's page sends, accepts or declines a friend request,
  invites to your party, and removes or blocks them). Wherever
  the game comes back to its own online menu (after an online match or a set,
  a search left with **Back**, an error), ONLINE shows in its place:
  **QUICK PLAY** after a RANKED match or a set against a random opponent,
  **PRIVATE MATCH** after a friend's set; its **BACK** leaves for the main
  menu.
  A player on another version of the game carries its tag (US, EU, JP, KR); a
  set between two versions plays by the European one.
- **OPTIONS**: **GAMEPLAY**, the gameplay options (saved at once, counting
  from the next match; Fast menus, Stats first and Unlock everything at once,
  Skip intro from the next start; online matches play by their own rules), and
  **SETTINGS**: *Display* (fullscreen, the picture's shape and style, the 3D
  resolution, Performance mode, VSync, the frame rate, the performance
  numbers), *Sound* (master volume, mute, the notification sound, the sound
  levels, your own music), *Controls* (who plays as players 1-4, rumble, the HUD at kickoff,
  the mouse pointer, the Wii Remote settings) and *Advanced* (the Discord
  status, the launcher, the graphics API and card, the diagnostics).

The D-pad, the arrow keys or the mouse pick an item, A or Enter presses it, − and
+ (Q and E) switch a page's categories, and B, Escape or Backspace go back a
page. A Wii Remote points at the items as in the game's menus, and so does a
gamepad's pointer stick or gyro (not a stick shared with the Nunchuk stick):
the player's hand shows once it moves, and A presses what it points at; after
the D-pad, A presses the lit item until the hand moves again. The mouse points
only as in the game: for the keyboard & mouse player, or with **Mouse pointer**
on for player 1's controller (Settings → Controls, at once). With both, the mouse
is player 1's on the menus that listen to player 1 only and in a match that
keyboard & mouse do not play. A Wii Remote without a sensor bar joins a side
with the mouse first, then keyboard & mouse can. When the game's menus first show
after the start, the top-left corner shows the menu's keys (F1 or HOME; L3 + R3 on a Steam Deck) for a
few seconds, until you have opened the menu once (`panel_hint` in
`[hotkeys]`; set it to `true` to see it again). A challenge you sent from the
menu closes it when it is
accepted: the game goes on into the set. While it is open the game behind it is
blurred and gets no input: online matches go on, and an offline match is
paused (opened during a goal's celebration, from the next kick-off on). In an online match the game's pause button (1 on a
Wii Remote) opens a small menu instead, **CONTINUE** or **FORFEIT**: the match
goes on meanwhile, and a forfeit ends it for both players as a loss for you (a
set's opponent wins the set; their game tells them).
Choose a hotkey, then press the
new key, alone or with Ctrl, Shift or Alt (Control or Option on a Mac); Escape
keeps the old one and Backspace or Delete leaves it unused. In the file a hotkey is a key
name after the `Ctrl+`, `Shift+` and `Alt+` it needs (`Ctrl+Shift+F12`), or
`none`. A hotkey's key does not reach the game, so a key pressed alone cannot
be a key of keyboard & mouse too; with Ctrl, Shift or Alt it can. The Windows
and Command keys stay with the system. A settings file whose keyboard & mouse
keys already use F, F1, F3, Page Up or Page Down keeps them, with that hotkey unused.
With **HUD at kickoff** off (Settings → Controls, `show_hud = false`), every match
starts without the scoreboard, player markers and captions, for clean
recordings; the HUD key shows them, and the Mega Strike meter stays.

**HUD** (the game's Settings → Advanced, `[interface] hud`, `straight-captain`
by default) is the match's scoreboard: `classic` the game's own; `straight` or
`slanted` Recharged's bar across the top of the picture (with Recharged's
menus), its scores in orange and blue, or in the captains' colours with
`straight-captain` and `slanted-captain`. It changes at once. Replays and
matches you watch show the same one.

**Linux permissions.** If a Remote is connected but cannot be opened, the
game's Settings → Controls says so and copies these commands. Run them once, then
reconnect the bar or Remote:

```sh
sudo tee /etc/udev/rules.d/60-recharged-wiimote.rules >/dev/null <<'EOF'
KERNEL=="hidraw*", SUBSYSTEM=="hidraw", KERNELS=="*057E:0306*", TAG+="uaccess"
KERNEL=="hidraw*", SUBSYSTEM=="hidraw", KERNELS=="*057E:0330*", TAG+="uaccess"
EOF
sudo udevadm control --reload-rules && sudo udevadm trigger --subsystem-match=hidraw
```

For diagnosis, the game's **Settings → Advanced → Verbose console** (or `RECHARGED_WIIMOTE_DEBUG=1`)
logs every step of the Remote setup, including the devices the launcher sees
and how each Remote answers.

## GameCube controller adapters

GameCube controllers play through a USB adapter, as gamepads with the GameCube
layout of the gamepad profiles.

- **PC mode** (third-party adapters such as Mayflash's, with a mode switch):
  the adapter is four ordinary gamepads, on every system. An empty port counts
  as a gamepad once a button is pressed on it.
- **Wii U mode** (Nintendo's Wii U GameCube Controller Adapter, or a
  third-party adapter switched to Wii U): each controller plugged into it is a
  gamepad of its own, with rumble while the adapter's second USB plug (the
  black one) is connected too. On Linux and Windows; on macOS use PC mode.

An adapter in Wii U mode can stay plugged in without getting in the way: its
controllers play only once you choose them for a player. The game's Settings →
Controls lists them by their port, as *GameCube controller (port 1)* to *(port
4)*; choose a player, then the controller. The game remembers it for the next
start, and each port keeps its own gamepad profile. A button pressed on one
that doesn't play yet shows a short message. An adapter in PC mode can't be
told from other gamepads, so its controllers join like those.

The log (`logs/recharged.log`) says at each start whether the game could open
it (`GameCube adapter (Wii U mode): ...`). Only one program can use the adapter
at a time: close Dolphin while playing.

**Linux.** Your user needs access to the adapter. Steam installs the right
udev rule; without it the game's Settings → Controls says this user can't
open the adapter and copies these commands. Run them once, then plug the adapter in
again:

```sh
sudo tee /etc/udev/rules.d/60-recharged-gamecube-adapter.rules >/dev/null <<'EOF'
SUBSYSTEM=="usb", ENV{DEVTYPE}=="usb_device", ATTRS{idVendor}=="057e", ATTRS{idProduct}=="0337", TAG+="uaccess"
EOF
sudo udevadm control --reload-rules && sudo udevadm trigger --subsystem-match=usb
```

**Windows.** Windows gives the adapter a driver the game cannot use; the
game's Settings → Controls then says so and opens Zadig's website. Install the WinUSB
driver for it once with [Zadig](https://zadig.akeo.ie/): in its *Options* menu
pick *List All Devices*, choose **WUP-028**, select **WinUSB** and press
**Replace Driver**, then plug the adapter in again. Dolphin uses the same
driver, so an adapter set up for Dolphin works as it is. The game ships
`libusb-1.0.dll` for it.

## Saves

The game keeps its Wii saves (`Strikers2` and `banner.bin`) in `data/nand` in
the program folder, or in the folder set under **Game → Save data**
(`[game] save_folder`). A new folder starts without saves; the old folder
keeps its saves. Each version has its own saves, as on the Wii: the USA
version uses the folder itself, the European version its `R4QP` subfolder
(shared by both European revisions), the Japanese and Korean versions their
`R4QJ` and `R4QK` subfolders.

Earlier builds called the data folder `original-main-credits-data`; the first
start of a newer build renames it to `data`. Switched back to an earlier
build, the game starts without saves until `data` gets its old name again.

**Import from Dolphin** copies the save Dolphin keeps for the game
(`<Dolphin user folder>/Wii/title/00010000/52345145/data` for the USA version,
`.../52345150/data` for the European one, `.../5234514a/data` and
`.../5234514b/data` for the Japanese and Korean ones) byte for byte. The
launcher finds Dolphin's usual folders by itself; otherwise choose Dolphin's
user folder or that save folder. The current save is first copied to
`backups/` in the save folder. Dolphin's encrypted `data.bin` exports are not
supported.

**Sidekicks** changes the lineups the game keeps in `Strikers2`: the three
sidekicks each captain starts with, which the game's sidekick screen shows and
replaces with what you choose there. The launcher writes them into the save
with the checksum the game checks and changes nothing else, so the save stays
one the game, Dolphin and a Wii read. The first change of each launcher session
copies the save to `backups/` in the save folder. Until the game has saved once
there is no save, and so nothing to change.

**Match rules** keeps presets of a battle's rules, which a challenge
starts from (see *Online*); they don't touch the game
save, whose own match settings the game's settings screen changes. Every cheat
can be chosen, whether the save has unlocked it or not. Besides the built-in
Retail ranked and the server's own rule sets, such as Competitive (all read-only;
**Copy** makes one of your own), presets are files in `match-presets/` beside
`recharged.ini`, one per preset, named after it (`quick-3.ini`):

```ini
name = "Quick 3"
best_of = 3                # 1, 3, 5 or 7 (9 plays 7)
win_by = goals             # time or goals
minutes = 3                # 2 to 5, with win_by = time
goals = 3                  # 3 to 10, with win_by = goals
stadium_cheat = secure     # none, secure, power, voltage, tilt, white_ball
player_cheat = none        # none, devastating, safe, skill_shot, glass_jaw
powerup_cheat = none       # none, explosives, freezing, shells, giant, accelerator,
                           # peelin_out, heat_seekers, bombs_away, super, infinite,
                           # butterfingers
stadium = random           # random or a stadium (the_palace, ...)
tweaks = fast_terrain      # fast_terrain, no_mega_strikes, thunder_island_walls,
                           # mirror_match, comma-separated
```

Settings left out are a new save's. A file the page cannot read is listed
under the presets, and left alone. The cheats' names here are the game's
own enums' (`ENV_CHEAT_WHITE_BALL`, `white_ball`); the page shows the menu's
(Always White Ball). `glass_jaw` is Classic Mode, `heat_seekers` Seek and
Destroy, `super` Super Captains and `butterfingers` No Power-Ups.

## Texture packs

Texture packs replace the game's textures with sharper images; they change
only how the game looks. Recharged reads packs made for Dolphin: a pack is a
folder or a `.zip` file of images named `tex1_<size>_<hash>_<format>.png` (or
`.dds`), usually in a folder named `R4Q` (all versions) or after one version
(`R4QE01`, `R4QP01`). Drop the pack's folder or `.zip` file onto **Extras →
Mods**, which copies it into `texture_packs` in the program folder (`[mods]
texture_folder`; you can choose another folder there), or put it there
yourself. The list there switches packs on and off; drag a pack (or use its
menu) to change the order: where two packs replace the same texture, the
higher one wins. A Dolphin `Load/Textures` folder works as the packs folder too.

Recharged reads the packs' images into memory while the game starts, menus and
HUD first, so a texture shows its replacement from the first moment. The images
wait there compressed: a large pack (800 images, over 5 GB unpacked) takes about
1 GB, and never more than a quarter of the computer's memory or 2 GB. Images
beyond that load when they are first shown, and such a texture can show its
original look for a moment before its replacement appears.

Packs with `.dds` images (BC1, BC3 or BC7) load faster and use less graphics
memory than `.png` ones. The images match the game's textures by their
contents, so textures with text need images for each language. Mirror match's
away kits recolour the pack's image of the home kit (in a picture the pack drew
anew, its kit is found by colour); the Super Team keeps its own look. Outside
matches a recoloured image shows only once it is ready, so the game can stop
for a moment the first time one appears; during a match they load in the
background too.

The launcher's **Sidekicks** page draws the captains' heads and the sidekicks'
icons from the packs switched on there, in their order, when a pack has `.png`
images of them; without one it draws the game's own pictures.

**Dump textures** (`[mods] dump_textures = true`, only in `recharged.ini`) is
for pack makers: each texture no pack replaces is saved to `data/texture_dumps`
as a `.dds` file named as packs need it.

## Replays

Every offline match (Domination and the Cup's matches; not Training) is kept as a
replay: `replays/replay_<date>-<time>.msc` beside the program, about 5 KB a
minute. Watch them in the launcher's **Replays** page, where **Keep
replays** is `record`.

```ini
[replays]
record = true   # false keeps no replays on this PC
keep = 100      # the newest 100 stay, older ones are deleted; 0 keeps all
show_players = true  # a watched online match shows its players (O switches it)
results_stats = true   # a watched set's results also show the game's stats
results_motion = true  # the results' pages fly in; false shows them still
new_window = auto  # true: live matches and replays open in a new window; false: in the open one
```

**Open in a new window** (**NEW WINDOW** in the game) is `new_window`: `auto`,
until you choose, opens a new window from the game's menus and uses the open
Recharged for everything else
([replays](REPLAYS.md#a-new-window-or-the-one-you-have)).

Online games go to the server whatever `record` says: it streams them to
spectators and keeps the ones it asks for. Only files whose names begin with
`replay_` are ever deleted: rename a replay
to keep it. Watching, the speed keys, the match stats, the game image a
replay needs and sharing replays are explained in [replays](REPLAYS.md).

## Discord status

While the Discord app runs on the same computer, your Discord profile shows
what you are playing: the menu you are in, or the match with its mode,
stadium, captains, score and match time. During a set (Online) it shows
your opponent and the games won so far, and while the set waits in the
launcher what it waits for (your opponent's answer, getting ready); a
challenge to you shows only once you accept it. The game talks only to the Discord
app on your computer, which shows the status to your friends. Switch it off in
the game's **Settings → Advanced** (`[discord] rich_presence`); Discord's own
activity privacy setting hides it too. Builds that do not come from the
project's releases and test builds have no Discord application and show no
status, unless `[discord] application_id` names one.

The rows of the game's RANKED search and draft show the players who play
with Discord by their Discord picture in place of their Mii: yours, and your
opponent's in a set or a RANKED match (on WFC servers that send them). A player
without Discord, or whose picture can't be loaded, keeps their Mii. It is
your own choice for your screen: **Settings → Advanced → Discord pictures**
(`[discord] pictures`) switches it off, at once; what your opponent sees is
theirs to choose.

## Achievements

[RetroAchievements](https://retroachievements.org) is a free community site with
achievements for classic games. Sign in on the launcher's **Achievements** page:
your password goes to the site once and is not kept, only the sign-in the site
gives back. From then on the game signs in by itself, and **Sign out** ends it.
There is no other switch.

Which achievements there are, and what unlocks them, is the site's. Its set is
made for the USA disc, revision 1; for a disc the site does not know the page
says so and nothing is unlocked. Achievements are *softcore* there, as in every
native port.

They count in offline play: Domination, the cups, the Striker Challenges and
Strikers 101's lessons. They do not count online or on LAN, in training matches,
in the title screen's demo matches and while a replay plays. These gameplay
options pause them, also for the rest of a match in which one was on: No Mega
Strikes, CPU vs CPU, Fast terrain, Thunder Island walls and Secure stadiums.
Options for the look, the menus, the unlocks and Mirror match do not.

Without a connection to the site an unlock waits and is sent again until it
arrives, as long as the game stays open.

## Online

`[online]` keys in `recharged.ini`; the launcher has no page for them.

**Server** (`server`) is the host name or address the game's Nintendo Wi-Fi
Connection names resolve to, and where the series you play online and the
error codes the online menus show you are reported. The launcher asks it how
many players are online, for the Play page. It is already set to the
project's server, so you only change it to play on a private instance of the
server ([recharged-wfc-srv](https://github.com/previouslevelgames/recharged-wfc-srv)).
Left out or empty, it is the project's server too.

**Rollback** (`rollback`, on by default) makes network matches predict the
inputs still on their way and go back when they differ, instead of waiting for
them. Every machine in the match needs it on; the input delay adapts to the
latency by itself. The environment's `RECHARGED_ROLLBACK`, when set, wins over
the file.

`rollback_log` names a log file for rollback; its counts (rollbacks, how far
the prediction went, desyncs, the cost of a rollback) go to `<file>.summary`
beside it. `rollback_test = true` (or `RECHARGED_ROLLBACK_TEST`) instead rolls
every match back while it is played, offline too, and checks that the replays
agree: a test of the rollback, not for playing. Saving the settings never
writes `rollback_test` or `rollback_log`.

## Competitive play

Sets against other Recharged players are played by the rules of the project's
online server, `https://rechargedwfc.net`. The launcher's **Online** pages set
them up: **Player profile** (your name and face, your Discord account or
Connect Discord, your title, your flag, the server, and
Switch profile, which also ends the Discord link on this computer),
**Match rules** (the presets a challenge starts from, see *Match settings*,
and the server's rule sets) and **Sidekicks**. Your friends, quick
matches, your set, the RANKED leaderboards and the events are in the
Recharged Game Menu (**F1** or HOME, see Hotkeys). A dot before
**Online** in the sidebar shows the sign-in: green signed in, red not; signed
out, **Player profile** shows what playing online brings and its two ways in,
**Connect Discord** and **Play with a Mii**, and the pages that need the
sign-in point there. A private server's `https://` address (from its admins) goes in
`[online] profile_server`; only the file changes it. When that server's admins
post a message (a restart, an event), the Play page shows it at its top
until it ends. A set is a series against
one player, by the rules its challenge set: game length or goal limit, the
games of the series, the stadium, the game's stadium, player and power-up
cheats, and the *Competitive gameplay* tweaks both teams play with (the skill
level is only for the CPU).

1. Make your profile on **Online** → **Online player profile**. A profile is a
   name (yours alone on the server: nobody else can take it) and a face, a Mii
   the game shows too, named after you (cut to a Mii's 10 characters). Discord
   is optional. The page offers, from the top:
   - **Welcome back**: the profiles of this computer's game save. **Continue**
     signs in with that Mii's online data, without starting the game.
   - **Connect Discord**: the browser opens a page that shows a code; go on
     only if it is the code the launcher shows. A Discord account that has a
     profile brings it back on any computer: its name, face and friend code
     (the Mii and its online data come into the game save). A new one makes a
     profile, whose name and face you choose next (**Finish your profile**).
   - **Create a profile**: a name and a face (**Another face** rolls a new
     one, **Edit face** opens the Mii editor), or a Mii of this computer.
     Without Discord the profile lives in this computer's game folder.
   - **Import from Dolphin or an old Recharged folder**: the Miis that have
     been online there come into this computer's save with their friend codes;
     their profiles then show under Welcome back.

   Signed in, the profile shows its name (**Edit name**), its face (**Edit
   face**) and Discord: **Connect Discord** keeps the
   profile on any computer and brings your Discord friends, **Disconnect**
   takes it off again (once your Mii has played online). Connecting a Discord
   account that has a profile of its own: a profile made a moment ago goes
   into it at once; one that has played asks whether it goes into it (its
   name, face and friend code win, the sets of both stay). Importing while
   signed in asks the same for an imported profile. The profile's Mii is kept
   as `[online] mii` (its create ID) and plays your sets and online games.
   **Switch profile** signs out: Continue brings the profile back on this
   computer once its Mii has been online, Discord on any other.
2. Challenge a player who has Recharged open from the Recharged Game Menu:
   **Challenge** opens the challenge's setup. It starts from the preset used
   last (`[online] challenge_rules`): one of the server's rule sets or one of
   your own (**Match rules**). Every rule can change there for this challenge
   only, the preset stays as it is; **Send challenge** sends it, and the
   player you challenge sees the rules before accepting.
   **Anyone can watch**, off to start with, asks them to open the set to
   everyone, live and as a replay. They see that you want it, and the same
   switch: only when both of you say yes is the set listed, else it stays
   private ([live games](REPLAYS.md#live-games)). Your choice is kept as
   `[online] challenge_viewable` and is where the next challenge, rematch or
   answer starts from. It needs an online server of version 1.3.49 or later,
   and Recharged 1.2.12 or later on both sides.
   They accept or decline on a card over their game while it is in its menus
   (A accepts, B declines; the game waits behind the card), or, with only the
   launcher open (*In the launcher*), in a dialog there: its Accept starts the
   game straight into the set, Decline (Escape, B) says no. The list says what
   each player does, the mode first and then where in it: *Domination ·
   choosing teams*, *Striker Cup · Cup Central*, *Strikers 101 · in a lesson*,
   *Ranked · looking for a match*, *Vs CPU · playing* and so on (an older
   Recharged just *In the game* or *Playing a match*). A set says its step
   against the opponent: *Set · challenged by Mario*, then *Set vs Mario ·
   connecting*, *choosing teams*, *game 2 of 3* and *between games* (servers
   from 1.2.12 on). A player in a match, in an online draft or in a set can be
   challenged once it is over.
   A chime plays, and the window flashes when it is in the background, when
   someone challenges you and when your challenge is accepted (at the master
   volume, not when muted, nor with the notification sound off).
3. Once they accept, both games go on by themselves: the launcher starts the
   set's game, and a game that already runs (the challenge was accepted on its
   card) goes on from its main menu or online menu, without closing. The game
   signs in to the online server with your own Mii (in the online menu, with
   the Mii it uses) and goes straight to the captain draft against your
   opponent, where you choose your captain and sidekicks. It passes the menus
   on its way unseen: you see the frontend move to the online area, the
   login's Connecting screen and the draft. (When your Mii from the launcher
   is not on this computer, the Mii online last in the game plays, else its
   first Mii.) A game that is
   elsewhere in its menus says so: back on the main menu or the online menu
   (or the screen after its RANKED MATCH or FRIEND MATCH, one player or two),
   it goes on. The search's **Back** leads back to **PRIVATE MATCH** (**QUICK
   PLAY** for a random opponent), and an error there on to the main menu. **Not ready** in the Recharged Game Menu
   holds the set until you press **Ready to play!** again.
4. After the series both games report the result and stay online, on
   **PRIVATE MATCH** (**QUICK PLAY** after a set against a random opponent),
   with a card: **Rematch** challenges your opponent again by the same rules,
   and once they accept, the next set goes on into RANKED. The rematch is the
   other player's turn: whoever drafted second in the set picks the stadium
   on the card (or in the launcher's dialog) with their **Rematch** or
   **Accept**, and drafts first; the side changes with the first pick (whoever
   drafts first plays away). A new challenge is its
   challenger's turn (they set up the stadium). A forfeited set has a rematch
   too. A set that stopped
   (a message in the game, or the games didn't meet) offers **Play it again**,
   your Ready to play! for it. **Not now** (B) leaves it; closing a set's game
   opens the launcher again. When one player leaves the set (**Back** in the
   search, **Not ready**, or closing the game), it is called off for both: the
   other game hears it within seconds, leaves the search and the online menus
   for the main menu, nobody else is met, and a message tells who left: such a
   set has no rematch, challenge them again. Both can challenge someone else
   at once.
   A game broken off during the match (a game closed or lost its connection)
   counts at its score then once a third of it was played and a goal was
   scored: a third of its clock, or for a goal limit a third of the goals by
   the leader. Before that it doesn't count, and a set without a game that
   counts ends without a result. A game that closes during the match reports
   the game it broke off, so the set ends at once for both; the other game,
   after the game's own message that the connection was lost, goes back to the
   main menu. When the other player's game went away without a report, the
   set is settled from the one report a minute later, or once their report
   hasn't come within 5 minutes.
5. One game runs per game folder: while one runs, a second Recharged of the
   same folder doesn't start the game. A replay or a **Watch** link starts
   anyway, beside it or in its place (see [Replays](REPLAYS.md)). A second game of
   yours in a set (from another folder or computer) takes the set over, and the
   first leaves it.

Your **friends** are kept on the server, so they follow you to every
computer. A friend request from a player's screen in the Recharged Game Menu
makes one once they accept it, and **REMOVE FRIEND** ends a friendship for
both. The players you blocked (**BLOCK PLAYER**) are kept there too. Playing
someone doesn't make them a friend; only friends challenge each other.

With Discord you need no Mii of your own: the launcher makes one from your
Discord account, named after your Discord name, the same on every computer,
when you play while signed in (Player profile shows it as **Your Mii**;
**Edit** changes its face, the name stays your Discord name). It is an
ordinary Mii: it shows in the game's Mii lists. Playing with a
Mii, your sets go with the Mii you chose.

### Miis and the Mii editor

The launcher shows every Mii with its face, drawn from the Mii parts on your
game image just as the game draws its Mii pictures; before the image is
chosen (or when it can't be read) a Mii shows as a figure on its favourite
colour.

**Edit** (on Player profile's Your Mii, and **Edit face** for a new Mii)
opens the **Mii editor**: no Mii Channel needed. The
head shows large, with the expression you pick under it; the sections beside
it hold the face (shape, skin, make-up), hair (style, colour, parting),
eyebrows, eyes, nose, mouth, glasses, facial hair, mole, and the name (up to
10 characters) and favourite colour. Parts show as pictures of the head with
each one; sizes and positions are sliders. **Undo** takes back the last
change, **Start over** goes back to the Mii as it was, **Random** rolls a
whole new face (name and favourite colour stay), **Cancel** or the back arrow
leaves it. **Save Mii** writes the Mii into the Wii's Mii database in the save folder (the
previous database is copied to `backups/` first), in its own place: the Mii
keeps who it is online, with its friend code and profile.

A set lasts while both have Recharged open; closing it ends your sets that
have no result yet. Every other game, and the game's own online menu, stay as
in the original. The log's `Competitive:` lines tell what it did.

## The launcher

**Menu language** (Advanced → Interface, also in the game's Settings → Advanced,
`[interface] language`, `auto` by default) is the language of Recharged's own
menus and messages, in the launcher and in the game, and changes at once:
`auto` follows the PC's language when Recharged has it, else English. The game's
own texts follow its text language. The translations are files in
`assets/lang` beside the program (one folder per language); `assets/lang/README.md`
explains how to make one.

**Reopen the launcher** (the game's Settings → Advanced, `[launcher] reopen_after_game`,
on by default) opens the launcher again when you close a game started from it. A
game that stops with an error message closes without it, and so does one started
with `--play` or `--disc`. Settings saved by an earlier version keep it off until
you switch it on.

**Gamepads** work in the launcher as well as the mouse: the D-pad or left
stick moves between the buttons, A presses, B goes back to the page's entry
in the sidebar, LB and RB turn the pages and the right stick scrolls. On the
keyboard the arrow keys, Space and Escape do the same.

The **welcome guide** opens over the launcher at its first start
(`[launcher] show_welcome`); **Get started** closes it for good. The light bulb
in the bar at the bottom of every page, beside **Revert**, opens it again.

## Updates

At each start the launcher asks GitHub whether a newer build exists (one
anonymous request). When it finds one, it installs it by itself and shows the
release notes meanwhile: it downloads the package for your system, checks its
SHA-256 and every file, replaces only the program's own files and restarts the
launcher; if anything fails, the old files come back. Settings, saves, caches
and logs stay. The round arrow button on the Play page checks again, the same
way, and its tooltip tells the result of the last check.

Players of different versions can go out of sync online, so **online play
needs the newest release**. When the update fails or is cancelled, or the
check cannot reach GitHub, a message says so: online play stays off until the
update is in. **Check for updates** tries again, and so does the next start of
the launcher; everything offline keeps working. The game checks by itself too,
also when it starts without the launcher, and **Online** in its main menu
then says why it stays closed; so do the game menu's online pages (no
challenge, Ready to play! or RANKED MATCH; declining and withdrawing
still work) and the launcher's challenges. A folder that was not unpacked from a package,
or is not writable, cannot update itself: download the new version and unpack
it over the folder. Test builds update themselves the same way but are never
kept offline; local builds only ask.

**Release / Test** on the Play page (`[launcher] update_channel`) chooses what
to follow: official releases, or also the **test builds** of changes that are
not released yet, with the change's description as notes. Switching asks
whether to install the other channel's build; *Later* keeps the build and
the choice you had. With no test build to switch to, Test goes back to
Release by itself; when the check fails it stays on Test, says so, and a
click on the message tries again. On a test build, *Release*
offers the way back to the latest release. A test build moves on to the
release that contains it, and the switch then goes back to Release.

Several changes can be tested at once, such as the next bug-fix release and a
bigger feature release. Then **Test** gets a menu (click it again) listing the
test build of each, newest version first; choose one to read its notes and
switch to it (`[launcher] test_build`). You keep getting the updates of the
test build you chose, then its release; the launcher never moves you to
another one by itself.

## Command-line options

The launcher is optional: starting `recharged` with a disc image goes straight
into the game, with the settings from `recharged.ini`:

```sh
./recharged --disc "/path/to/Mario Strikers Charged.rvz"
```

`--play` does the same with the image chosen in the launcher (a Steam
*Launch Option*, for example). Without the launcher there are no automatic
updates: start without it now and then.

These options override the INI for one run, without saving:

| Option | Effect |
| --- | --- |
| `--disc FILE` (or `--disk`) | Start the game with this disc image |
| `--window`, `--fullscreen` | Window or fullscreen |
| `--size WIDTHxHEIGHT` | Window size, e.g. `--size 1280x720` |
| `--aspect 16:9\|4:3\|stretch\|auto` | Aspect ratio (`auto`: 16:9 or 4:3, whichever is closer to the screen's shape) |
| `--frame-rate original\|display\|unlimited\|FPS` | Frame rate |
| `--no-tweaks` | All `[gameplay]` tweaks off (the bug fixes stay) |
| `--replay FILE` | Play a replay ([replays](REPLAYS.md)); a `.msc` file alone does the same |
| `--config FILE` | Use another INI file |
| `--play` | Start the game with the image chosen in the launcher (the launcher opens when none is chosen) |
| `--launcher` | Open the launcher even with `--disc` or `--play` |

`recharged --help` lists them all.

## Logs and frame recordings

Each run writes `logs/recharged.log` beside the program: settings, devices,
graphics adapter, warnings and errors. Attach it to an
[issue](https://github.com/previouslevelgames/recharged/issues) when reporting a
problem; it can contain your user name in paths. **Log detail** (the game's
Settings → Advanced, `[advanced] log_level`) and the game's **Verbose console**
add more detail. With Log detail at *Debug*
(`[advanced] log_level = debug`) every line begins with its time, and the log
also gets the WFC library's reports of the online login and of finding and
connecting to an opponent. The lines of competitive sets (`Competitive:`)
always have their time.

On Windows and macOS no console or Terminal window opens with the game.
**Log window** (the game's Settings → Advanced, `[advanced] log_window`,
off by default) shows the log as it is written, in a separate window (Terminal
on macOS). Closing that window or selecting text in it does not stop or slow
the game; it closes when the game ends (on Windows it stays open after an
error until you press a key). Started from cmd or PowerShell, `recharged.exe`
also prints to that console, whose prompt returns at once
(`start /wait recharged.exe` waits for the game). On macOS the `recharged`
file beside the app runs it in Terminal with the output there.

**Performance stats** (the game's Settings → Advanced, from the next start,
`[advanced] frame_logging`) records frame times: each session writes a
`frame-times_<timestamp>_<process>.csv` in the `logs` folder beside the program
(next to `recharged.log`), with one row per game frame (frame time, game-thread
and process CPU, presents, draws, pipeline creations), and a `.csv.summary.txt`
with the distribution and longest frames on exit. Each row also names the arena
being played, and the summary starts with the version and settings, then
repeats the figures for every arena, so testers can compare arenas. The rows
and the summary also show where each frame's time goes: the game's own work
(drawing, the rest of the frame, its sound) and its waits, the graphics
threads' work, the waits for the GPU and presenting. **Frame
recordings → Open folder** opens that location.
