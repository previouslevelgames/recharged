# Display options

The camera, the window, how sharp the picture is and how smooth it moves.

## Find them

![SETTINGS, DISPLAY in the game](images/game-display.jpg)

In the game, press `F1` (`HOME` on a controller) and open **OPTIONS**, **SETTINGS**,
**DISPLAY**. They count at once, and the **bold** choice is the default. **Antialiasing** and
the size of the window are in the [launcher](options-launcher.md#graphics).

Not sure what to change? [Picture and speed](picture-and-speed.md) has short advice for
a smoother or a prettier game.

## Match camera

| Option | Choices | What it does |
| --- | --- | --- |
| Camera | STATIC, **DYNAMIC** | DYNAMIC zooms in and out with the play. STATIC stays at the zoom level below |
| Zoom level | 1 to 5, **3** | How far the camera is from the play. 1 shows the most of the field, 5 is the closest |

You cannot change them during an online match.

## Window

- **Fullscreen** (off by default): fills the whole screen. This option counts for every
  start. `Alt` + `Enter` (or `F11`, except on a Mac) switches for this run only.
- **Picture** (**16:9** by default): what happens when your screen or window has another
  shape than the game.
  - **16:9** keeps the shape, with black bars where the screen is wider or taller.
  - **Stretch** fills the window and pulls the picture into its shape.
  - **Wider view** fills the screen in matches without stretching: you see more of the
    stadium. It is for ultrawide screens and the Steam Deck, and has to be
    [switched on first](options-file.md#the-picture). The menus stay 16:9.

`F` switches between the kept shape and the filled window while you play, for this run.

## Rendering

- **3D resolution** (**Full** by default): how sharp players and stadiums are drawn. It is
  what costs your graphics card the most.
  - **Full** uses every pixel of your window.
  - **Native** is the Wii's 640 x 448, and **2x**, **3x** and **4x** are multiples of it.
  - `Page Up` and `Page Down` change it while you play, for this run.
- **Picture style** (**MODERN** by default): MODERN is crisp. TV adds the Wii's flicker
  filter and the softness of an old television.
- **TV border** (off by default, only with TV): shows the empty border a Wii sends around
  its picture. A television hides it.
- **Upscaling** (**SHARP** by default): how a picture with a lower 3D resolution fills the
  window. SHARP keeps the pixels square, SMOOTH blends them.
- **Performance mode** (off by default, from the next match): lighter matches for weaker
  computers. It leaves out the crowd, the characters around the field, the effects of the
  stadium, bloom, heat haze, blur, stadium shadows and antialiasing. Hazards, lightning,
  debris and the shadows of the ball and the players stay. The game plays the same.

## Motion

- **VSync** (on by default): shows each frame in step with the screen, so no picture is torn
  in two. Off can feel a little more direct, with tearing.
- **Frame rate** (**Original (60)** by default): more frames make the motion smoother. The
  game never runs faster.
  - **Display rate** follows your screen, for example 144.
  - **30**, **60**, **120** and **144 FPS** are fixed limits. 30 saves power on a laptop.
  - **Unlimited** has no limit. With VSync on, your screen's rate stays the limit.
  - Online matches draw at most 60, whatever you choose. Your opponent can use another rate.
- **In the background** (**30** by default): the most frames while you use another window, to
  save power. **NO LIMIT** turns it off. The game keeps its speed.

## Overlay

**Performance numbers** (off by default) shows small numbers in a corner, and **Corner**
says which one (**top right** by default). In a match they move just under Recharged's HUD
where they would cover it:

| Number | Meaning |
| --- | --- |
| FPS | Frames per second. 60 is what you want |
| GPU, CPU | How busy your graphics card and processor are, with all other programs |
| LAT | Online: how long a message takes to your opponent and back, in milliseconds |
| DLY | Online: the delay of your own buttons, in milliseconds |
| RB | Online: how many steps the game had to guess ahead at most. High numbers mean a shaky connection |

GPU near 100 and FPS below 60? Lower the **3D resolution** or the
[antialiasing](options-launcher.md#antialiasing).
