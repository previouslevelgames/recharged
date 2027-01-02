# Switch build notices

The Switch program links these libraries statically from the pinned devkitPro
image (`tools/switch/toolchain.env`), which ships no notices for them:

| Library | License | Text |
| --- | --- | --- |
| libnx, the Switch system library | ISC | `libnx.txt` |
| SDL2 2.28.5 (devkitPro's `switch-sdl2`), under sdl3on2 | zlib | `SDL2.txt` |
| deko3d 0.5.0 (devkitPro's `deko3d`), the Switch graphics API the program draws with | zlib | `deko3d.txt` |
| libcurl 7.69.1 (devkitPro's `switch-curl`), for web requests over the console's own TLS | curl license (MIT-style) | `curl.txt` |
| bzip2 1.0.8 (devkitPro's `switch-bzip2`), for bzip2 RVZ and WIA images | bzip2 license (BSD-style) | `bzip2.txt` |
| liblzma 5.8.2 from XZ Utils (devkitPro's `switch-liblzma`), for LZMA RVZ and WIA images | 0BSD | `liblzma.txt` |

The disc reader (`src/platform/wii_disc`) reads discs in nod's place and keeps
nod's C API header: nod's MIT license, from its pinned `extern/nod`, is `nod.txt`.
Its RVZ and WIA support follows nod's reader. Zstandard, its third codec, is the
prepared `zstd` source dependency, with its notices in `LICENSES/dependencies`.

SDL2's EGL video driver is replaced by a stub (`src/platform/switch/egl_stub.c`),
so no Mesa library is linked. The shader tools (Tint from Dawn, SPIRV-Cross and
uam) are prepared source dependencies, with their notices in `LICENSES/dependencies`.
