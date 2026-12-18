# Recharged

[![Latest release](https://img.shields.io/github/v/release/previouslevelgames/recharged?label=latest%20release)](https://github.com/previouslevelgames/recharged/releases/latest)
[![Downloads](https://img.shields.io/github/downloads/previouslevelgames/recharged/total?label=downloads)](https://github.com/previouslevelgames/recharged/releases)
[![License CC0 1.0](https://img.shields.io/badge/license-CC0%201.0-lightgrey)](LICENSE)

**Mario Strikers Charged on your PC.** Recharged is a native port of the Wii
game for Windows, Linux, macOS, Steam Deck, iPhone and iPad, and a homebrew
version for Nintendo Switch consoles with custom firmware. It is not an
emulator: the game's own code, reconstructed by
[mscharged-decomp](https://github.com/yannicksuter/mscharged-decomp), is
compiled into a PC program, and Recharged provides what the Wii used to:
graphics, sound, controllers, disc access, saves and the online service
([how it works](docs/ARCHITECTURE.md)).

<p align="center">
  <img src="docs/images/match.jpg" width="840" alt="Mario starts his Super Ability during a match at Bowser Stadium">
</p>

> [!IMPORTANT]
> **The downloads contain no game files.** You need your own, legally obtained
> copy of the game as an `.iso`, `.rvz` or `.wbfs` disc image: USA (`R4QE01`,
> revision 1), Europe (`R4QP01`, revision 1 or 2), Japan (`R4QJ01`) or Korea
> (`R4QK01`). This project cannot help you obtain one.

## Download

Click your system to open the
[**latest release**](https://github.com/previouslevelgames/recharged/releases/latest),
then download the package named below it:

<table>
<tr>
<td align="center" width="20%">
<a href="https://github.com/previouslevelgames/recharged/releases/latest"><img alt="Download for Windows" src="https://img.shields.io/github/v/release/previouslevelgames/recharged?style=for-the-badge&label=Windows&logo=data:image/svg%2Bxml;base64,PHN2ZyB4bWxucz0iaHR0cDovL3d3dy53My5vcmcvMjAwMC9zdmciIHZpZXdCb3g9IjAgMCAyNCAyNCI%2BPHBhdGggZmlsbD0id2hpdGUiIGQ9Ik0wIDBoMTEuNHYxMS40SDB6TTEyLjYgMEgyNHYxMS40SDEyLjZ6TTAgMTIuNmgxMS40VjI0SDB6TTEyLjYgMTIuNkgyNFYyNEgxMi42eiIvPjwvc3ZnPg==&labelColor=0078D4&color=005A9E"></a><br>
Windows 10 / 11, x64<br>
<code>windows-x86_64.zip</code>
</td>
<td align="center" width="20%">
<a href="https://github.com/previouslevelgames/recharged/releases/latest"><img alt="Download for Linux" src="https://img.shields.io/github/v/release/previouslevelgames/recharged?style=for-the-badge&label=Linux&logo=linux&logoColor=black&labelColor=FCC624&color=1F1F1F"></a><br>
Linux x86_64, Vulkan<br>
<code>linux-x86_64.tar.gz</code>
</td>
<td align="center" width="20%">
<a href="https://github.com/previouslevelgames/recharged/releases/latest"><img alt="Download for Steam Deck" src="https://img.shields.io/github/v/release/previouslevelgames/recharged?style=for-the-badge&label=Steam%20Deck&logo=steam&logoColor=white&labelColor=1A9FFF&color=0B6FC0"></a><br>
SteamOS 3.7+, see the <a href="docs/STEAM_DECK.md">guide</a><br>
<code>steamdeck-x86_64.tar.gz</code>
</td>
<td align="center" width="20%">
<a href="https://github.com/previouslevelgames/recharged/releases/latest"><img alt="Download for macOS" src="https://img.shields.io/github/v/release/previouslevelgames/recharged?style=for-the-badge&label=macOS&logo=apple&logoColor=white&labelColor=000000&color=3A3A3C"></a><br>
macOS 15+, Apple Silicon and Intel<br>
<code>macos-universal.dmg</code>
</td>
<td align="center" width="20%">
<a href="https://github.com/previouslevelgames/recharged/releases/latest"><img alt="Download for Nintendo Switch" src="https://img.shields.io/github/v/release/previouslevelgames/recharged?style=for-the-badge&label=Switch&logo=data:image/svg%2Bxml;base64,PHN2ZyB4bWxucz0iaHR0cDovL3d3dy53My5vcmcvMjAwMC9zdmciIHZpZXdCb3g9IjAgMCAyNCAyNCI%2BPHBhdGggZmlsbD0id2hpdGUiIGZpbGwtcnVsZT0iZXZlbm9kZCIgZD0iTTQgNWgxNmE0IDQgMCAwIDEgNCA0djZhNCA0IDAgMCAxLTQgNEg0YTQgNCAwIDAgMS00LTRWOWE0IDQgMCAwIDEgNC00ek03LjUgOGg5djhoLTl6TTIuOCAxMC41YTEuMyAxLjMgMCAxIDAgMi42IDBhMS4zIDEuMyAwIDEgMC0yLjYgMHpNMTguNiAxMy41YTEuMyAxLjMgMCAxIDAgMi42IDBhMS4zIDEuMyAwIDEgMC0yLjYgMHoiLz48L3N2Zz4=&labelColor=E60012&color=9E0010"></a><br>
Homebrew, custom firmware, see the <a href="docs/SWITCH.md">guide</a><br>
<code>switch-aarch64.zip</code>
</td>
</tr>
</table>

1. Unpack the package into a folder of its own. On a Mac, open the disk image
   and drag the **Recharged** folder to **Applications**.
2. Start `recharged` (`recharged.exe` on Windows). On a Mac, start it the first
   time from *Applications → Recharged → Recharged.app* in Finder.
3. In the launcher, add the folder with your game image and press **Play**.

On a Switch, follow the [Switch guide](docs/SWITCH.md) instead. On an iPhone
or iPad, install `ios-arm64.ipa` with a sideloading tool: see the
[iPhone and iPad guide](docs/IOS.md).

**New to Recharged?** The
[Recharged guide on MarioStrikers.gg](https://mariostrikers.gg/msc-recharged-guide#guide-welcome)
takes you from the first start to your first online match: setup, controls,
your online profile, RANKED and tournaments. Our [install guide](docs/INSTALL.md)
covers the first start on Windows and macOS. Once installed, the launcher keeps
Recharged up to date.

## New in 1.2: the Competitive Update

Online play now happens inside the game. Press **F1** (or HOME on a Wii Remote)
for the Recharged Game Menu: friends, RANKED, tournaments and the game's options,
from any of its menus; during a match, the settings.

<table>
<tr>
<td width="50%"><img src="docs/images/private-match.jpg" alt="PRIVATE MATCH: a friend request, and friends with their flags and what they are doing"></td>
<td width="50%"><img src="docs/images/tournament-bracket.jpg" alt="The bracket of a finished double-elimination tournament, in the trophy room"></td>
</tr>
</table>

- **RANKED** plays by the server's official rules. With Discord connected, your
  rank, title and rating from [MarioStrikers.gg](https://mariostrikers.gg)
  show in the game, and its ladder is the leaderboard.
- **Friends and private matches.** Send a friend request, challenge a friend,
  and both games go straight to the captain draft. Rematches take turns at
  picking the stadium and drafting first.
- **Tournaments.** Join from the game, follow the bracket, play your sets from
  the trophy room and lift the trophy at the end.
- **Replays.** Every match, offline and online, is kept with its stats. Live
  matches and whole tournament sets can be watched from the server's **Watch**
  links.
- **Cross-region play.** The US, European, Japanese and Korean versions play
  each other.
- **Faster rendering.** Older PCs get much higher frame rates with the same
  picture: an Intel UHD 620 laptop went from 35 fps to a steady 60.
- **Training** moved into the game: **FREE PLAY** in Strikers 101.

[Competitive play](docs/COMPETITIVE.md) and [replays](docs/REPLAYS.md) go into
the details.

## What you get

- **The whole game**: every mode, all four releases in their own languages,
  and saves like on the Wii.
- **Up to four players** on one PC, with keyboard & mouse, gamepads or real Wii
  Remotes.
- **A sharp picture**: 3D at your window's resolution, 16:9 or 4:3,
  antialiasing, and high frame rates while the game keeps its original speed.
- **Online matches with rollback netcode**, through our own
  [server](https://github.com/previouslevelgames/recharged-wfc-srv).
- **Optional tweaks** such as skipping the intro or unlocking everything, fixes
  for five bugs of the original game, and Dolphin texture packs.
- **Steam Deck** support ([guide](docs/STEAM_DECK.md)), and a homebrew version
  for Switch consoles with custom firmware ([guide](docs/SWITCH.md)).

<table>
<tr>
<td width="50%"><img src="docs/images/bowser-stadium.jpg" alt="Fireballs land on the field at Bowser Stadium"></td>
<td width="50%"><img src="docs/images/launcher.jpg" alt="The launcher's Play page, with the game image found and ready"></td>
</tr>
</table>

The [feature list](docs/FEATURES.md) has the rest, and the
[default controls](docs/FEATURES.md#default-bindings).

## Questions

**Does Recharged change the game?** Rules, physics, timing and presentation
come from the original code. Recharged adds optional tweaks; two of them,
Defence priority and Match point, are on by default, and with all of them off
the game plays as on the Wii. The five bug fixes are always on.

**Something does not work.** See [troubleshooting](docs/TROUBLESHOOTING.md),
and [CONTRIBUTING](CONTRIBUTING.md) for how to report it.

## Built with AI assistance

Recharged is built with AI assistance, and we would rather say so up front.
What AI cannot change is the game itself: its code comes from mscharged-decomp,
reconstructed until it compiles to the exact bytes of the retail Wii
executable. [How we use AI](docs/AI.md), and where we stand.

## Documentation

| Playing | Technical |
| --- | --- |
| [Install guide](docs/INSTALL.md) | [Architecture](docs/ARCHITECTURE.md): how Recharged works |
| [Steam Deck guide](docs/STEAM_DECK.md) | [Building from source](docs/BUILDING.md) |
| [Nintendo Switch guide](docs/SWITCH.md) (homebrew) | [Dependencies](extern/README.md) |
| [iPhone and iPad guide](docs/IOS.md) | [Licenses](LICENSES/README.md) |
| [Features and controls](docs/FEATURES.md) | [AI assistance](docs/AI.md) |
| [Competitive play](docs/COMPETITIVE.md): RANKED, friends, tournaments | [Contributing](CONTRIBUTING.md): reports, ideas, pull requests |
| [Replays](docs/REPLAYS.md): watch your matches again, their stats | |
| [Settings](docs/SETTINGS.md): Wii Remotes, saves, updates, options | |
| [Troubleshooting](docs/TROUBLESHOOTING.md) | |

## Credits

- [mscharged-decomp](https://github.com/yannicksuter/mscharged-decomp): the
  reconstructed source code of the game, the foundation of Recharged, with
  special thanks to its contributors [Jasu14](https://github.com/Jasu14),
  [vZylev](https://github.com/vZylev) and
  [GoldenPalazzo](https://github.com/GoldenPalazzo).
- [MarioStrikers.gg](https://mariostrikers.gg): the Recharged guide and the
  RANKED ladder.
- [Aurora](https://github.com/encounter/aurora) by Luke Street: the
  GameCube/Wii platform layer, with graphics through
  [Dawn](https://dawn.googlesource.com/dawn).
- [SDL](https://libsdl.org), [Dear ImGui](https://github.com/ocornut/imgui),
  [nod](https://github.com/encounter/nod) (reads the ISO/RVZ/WBFS image) and the
  other [libraries](extern/README.md) Recharged is built with.
- Launcher artwork: the header from the game's key art (Nintendo), the icon
  from SteamGridDB by roryypc.
- Everyone who tested Recharged and sent in logs.

## License

Recharged's original code, tools and documentation use
[CC0 1.0 Universal](LICENSE). Third-party material keeps its own terms; see
[license scope and notices](LICENSES/README.md).

Mario Strikers Charged was developed by Next Level Games and published by
Nintendo. Recharged is an unofficial project, unaffiliated with either company.
No game files are included or distributed; the screenshots show the game's own
characters and artwork, which belong to Nintendo.
