# License scope and third-party notices

## Original project work

Recharged's original code, tools and documentation (this repository) are
dedicated to the public domain under [CC0 1.0 Universal](../LICENSE), to the
extent their authors hold the relevant rights. The root `LICENSE` contains the
dedication text; the [Creative Commons legal code](https://creativecommons.org/publicdomain/zero/1.0/legalcode.en)
is the official reference. Material submitted for inclusion in the project is
dedicated under the same terms, to the extent the submitter holds the rights.

This dedication does not cover third-party source, the reconstructed game code,
game assets or trademarks, and the project grants no rights on behalf of their
owners. Mario Strikers Charged was developed by Next Level Games and published
by Nintendo; Recharged is an unofficial project, unaffiliated with either
company.

## Game data

No disc images or game files are part of this repository or its packages.
Players supply their own copy of the game.

## What the packages contain

Each release package contains the program and game module, built from this
repository, the pinned decompilation and the dependencies below, plus the
notices for everything it includes:

| In the package | Contents |
| --- | --- |
| `LICENSE`, `LICENSES/README.md` | This project's dedication and this overview |
| `LICENSES/dependencies/` | The license and notice files of every prepared source dependency, including nested components and build-time tools |
| `LICENSES/rust/` | `Cargo.lock` and the notices of every Rust crate in nod's dependency graph |
| `LICENSES/toolchain/` (Windows) | The LLVM-MinGW C++ runtime (`libc++`, `libunwind`) and mingw-w64 runtime and winpthreads notices |
| `LICENSES/dxc/`, `LICENSES/windows-sdk/` (Windows) | The notices of the bundled Microsoft DirectX shader compilers |
| `assets/launcher/` | Launcher artwork with its provenance, and the Roboto (Apache 2.0) and Liberation Sans (SIL OFL 1.1) fonts with their texts |
| `assets/flags/` | The flags beside players' names, drawn from [flag-icons](https://github.com/lipis/flag-icons) with its MIT license |
| `assets/ranks/` | The rank icons of mariostrikers.gg's ladder, which the site made for Recharged and gave the project to ship |
| `assets/seasons/` | The logos of mariostrikers.gg's seasons, the site's own work |
| `assets/rushes/` | The logos of Recharged's Ranked Rushes |
| `assets/stadiums/` | Views of the game's stadiums that GoldCobra rendered for Recharged (see [Application artwork](#application-artwork)) |
| `LICENSES/discord-social-sdk/` | The open source notices of the Discord Social SDK, in packages that include it (see below) |
| `SOURCE-MANIFEST.json` | The exact source commits, patches and file hashes of the build |

The notice collection is deliberately broad: it does not assert that every
prepared component is linked into the program.

## Principal licenses

The full terms are in each dependency's checkout and in the packages; this
table names the principal ones.

| Source | License |
| --- | --- |
| Charged decompilation | CC0 for original contributions, with separate third-party notices. The reconstructed game code is not relicensed by this project. |
| Aurora | MIT, copyright Luke Street |
| Dawn | BSD-style terms; nested sources keep their own notices |
| SDL | zlib; bundled third-party code keeps the notices in its source files |
| libusb (Windows, `libusb-1.0.dll`) | LGPL 2.1 or later; a separate DLL that SDL loads at run time and that can be replaced; changed as `patches/libusb` shows |
| miniaudio (Windows and Linux) | MIT No Attribution (selected from it or public domain), copyright David Reid; its stb_vorbis: public domain (selected from it or MIT), Sean Barrett |
| Dear ImGui | MIT |
| nod | MIT or Apache 2.0; its Rust crates have their own terms |
| Corrosion | MIT |
| FreeType | FreeType License (selected from FTL or GPL); contributed components have additional notices |
| libpng | PNG notices |
| zlib-ng | zlib |
| Zstandard | BSD (selected from BSD or GPL) |
| SQLite | Public domain |
| fmt | MIT terms and exception |
| xxHash | BSD |
| Tracy | BSD |
| Monocypher (`src/third_party/monocypher`, its Ed25519 check) | CC0 1.0 (selected from BSD-2-Clause or CC0); its `LICENCE.md` is in the packages at the same path |
| Abseil | Apache 2.0 |
| LLVM-MinGW runtime (Windows) | Apache 2.0 with LLVM exception (`libc++`, `libunwind`); mingw-w64 runtime and winpthreads notices |
| DirectX shader compilers (Windows) | Microsoft DXC and Windows SDK redistributables; versions and hashes in [windows_graphics.json](../tools/windows_graphics.json) |

Portions of this software are copyright © 2026 The FreeType Project
(https://freetype.org). All rights reserved.

## Discord Social SDK

Official packages include the Discord Social SDK (`discord_partner_sdk.dll`,
`libdiscord_partner_sdk.dylib` or `libdiscord_partner_sdk.so`) for the
launcher's Discord friends. It is Discord's proprietary library, distributed
under the [Discord Social SDK Terms](https://support-dev.discord.com/hc/en-us/articles/30225844245271-Discord-Social-SDK-Terms)
as part of Recharged only: it is outside the CC0 dedication, may not be
redistributed on its own, and is not part of this repository. The notices of
the open source software inside it are in `LICENSES/discord-social-sdk/`.
Builds from source go without it unless it is downloaded separately
([BUILDING.md](../docs/BUILDING.md)).

## Application artwork

The launcher header (`assets/launcher/header_back.png` and `header_front.png`) is
made from Nintendo's key art for Mario Strikers Charged, as the
[Super Mario Wiki](https://www.mariowiki.com/File:MSC_Scene.jpg) keeps it. Its
gold strokes (`header_strokes.png`) were supplied by the project owner; their
creator and terms are not recorded yet, and they are outside the CC0 dedication.
The application icon (`assets/launcher/icon.png` and its Windows `.ico`
conversion) comes from
[SteamGridDB icon 103028, uploaded by roryypc](https://www.steamgriddb.com/icon/103028).
Both are third-party artwork outside the CC0 dedication; their sources do not
specify a redistribution license. The Recharged logo
(`assets/launcher/logo.png`) is outside the CC0 dedication too. The screenshots
`docs/images/launcher.jpg` and `docs/manual/images/launcher-*.jpg` show the
launcher with this header and the logo. The other screenshots in `docs/images/`
and `docs/manual/images/` show the game: its characters, stadiums and artwork
belong to Nintendo and are outside the CC0 dedication too. See
[artwork provenance](../assets/launcher/README.md).

The stadium pictures (`assets/stadiums/`) are not files of the game: GoldCobra
rendered them for Recharged, from views the game never shows. The stadiums in
them belong to Nintendo, so they are outside the CC0 dedication too
([provenance](../assets/stadiums/README.md)).

Discord's logo (the outline of its symbol in `src/launcher/discord_symbol.cpp`,
as [Discord's brand page](https://discord.com/branding) publishes it) is
Discord's trademark, shown as its brand guidelines allow on the buttons and the
badge that link to Discord. It is outside the CC0 dedication.

The launcher's Roboto Medium font comes from the pinned Dear ImGui font bundle
and uses Apache 2.0, as recorded in its
font inventory. The font, its embedded notices
and the full [Apache 2.0 text](Apache-2.0.txt) are copied beside the program
in `assets/launcher/`. It is outside the CC0 dedication.

The font of the launcher and the menus, Liberation Sans Bold (`assets/launcher/LiberationSans-Bold.ttf`),
uses the [SIL Open Font License 1.1](OFL-Liberation.txt), copied beside the
program as `LICENSE-LIBERATION`. It is outside the CC0 dedication. Where the
computer has Arial Bold installed, Recharged reads that font from there instead;
Arial is not part of this repository or its packages.

## Adding a dependency

Record its upstream source, purpose, pinned commit and license in
[`extern/README.md`](../extern/README.md) and here, keep its notices, and make
sure packaging collects them (`tools/package_build.py`). Include dependencies
that upstream build systems bring in. When distributing a build, include the
license texts and notices for the material actually distributed, and
corresponding source or relinking materials where a license requires them.
