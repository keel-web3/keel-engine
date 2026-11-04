// keel_media inside molten: native/media's sources, built here so the compiler stays one clang++ line. The same code
// is the keel_media library native hosts link (native/media/CMakeLists.txt). audio.cpp goes last: stb_vorbis's macros
// end with it.
#include "../../native/media/src/png.cpp"
#include "../../native/media/src/font.cpp"
#include "../../native/media/src/audio.cpp"
