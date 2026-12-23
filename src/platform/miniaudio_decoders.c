/* miniaudio's decoders (extern/miniaudio), for the players' own songs: MP3,
   FLAC and WAV, and OGG through its stb_vorbis. SDL plays them; its own audio
   devices, mixer and encoders stay out. */
#define STB_VORBIS_HEADER_ONLY
#include "extras/stb_vorbis.c"

#define MINIAUDIO_IMPLEMENTATION
#include "miniaudio.h"

#undef STB_VORBIS_HEADER_ONLY
#include "extras/stb_vorbis.c"
