/*
    miniaudio.c - implementation TU for the vendored miniaudio.

    OGG/Vorbis support is enabled by declaring stb_vorbis (header part)
    before miniaudio's implementation, and compiling stb_vorbis's
    implementation in this same translation unit, as miniaudio's docs
    require. See third_party/README.md for versions and licenses.
*/

#define STB_VORBIS_HEADER_ONLY
#include "../stb/stb_vorbis.c"

#define STB_VORBIS_INCLUDE_STB_VORBIS_H // tells miniaudio: vorbis is available
#define MINIAUDIO_IMPLEMENTATION
#include "miniaudio.h"

#undef STB_VORBIS_HEADER_ONLY // now the full implementation
#include "../stb/stb_vorbis.c"
