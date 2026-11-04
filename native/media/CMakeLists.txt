# keel_media: the files a game imports (PNG, WAV, OGG Vorbis, TTF and OTF), decoded the same way by the molten tools and
# native hosts. See include/keel/media.hpp. Not a port of a TS module, so it sits outside keel_module. stb_vorbis and
# stb_truetype are vendored in third_party/stb (public domain or MIT, see third_party/stb/README.md); each is built inside
# the one source that uses it, so nothing else sees their macros.
add_library(keel_media STATIC src/png.cpp src/audio.cpp src/font.cpp)
target_include_directories(keel_media PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include")
if(MSVC)
  target_compile_options(keel_media PRIVATE /W4)
else()
  target_compile_options(keel_media PRIVATE -Wall -Wextra -Wpedantic)
endif()
