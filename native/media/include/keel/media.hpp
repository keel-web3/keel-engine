// keel_media: the files a game imports, decoded the same way by the molten tools (`molten import`) and native hosts.
//
//   PNG     decode (every colour type and depth, tRNS, Adam7) to RGBA8; encode RGBA8 with stored deflate, so the bytes
//           depend only on the pixels
//   WAV     decode PCM 8/16/24/32 and IEEE float 32/64; encode PCM 8 or 16
//   OGG     Vorbis decode through stb_vorbis v1.22 (third_party/stb, public domain or MIT)
//   fonts   TrueType (.ttf) and OpenType CFF (.otf) through stb_truetype v1.26 (same licence): facts, and glyphs packed
//           into an atlas as 1-bit bitmaps, alpha or signed distance fields, with metrics as keel-font@1 JSON
//
// Nothing here reads the clock, a file or a global: the same bytes in give the same bytes out. Floating point is built
// with contraction off (the native CMake does it for every target; the sources say it again with a pragma).
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace keel::media {

struct Image {
  int width = 0;
  int height = 0;
  std::vector<uint8_t> rgba;  // width * height * 4, rows top to bottom.
};

bool decode_png(const uint8_t* data, std::size_t size, Image& out, std::string& error);
std::vector<uint8_t> encode_png(const Image& image);
bool is_png(const uint8_t* data, std::size_t size);

// zlib (RFC 1950) and raw deflate (RFC 1951). The Adler-32 isn't checked.
bool inflate_zlib(const uint8_t* data, std::size_t size, std::vector<uint8_t>& out, std::string& error);

struct Sound {
  int rate = 0;
  int channels = 0;
  int bits = 0;           // The source's sample size: 8, 16, 24, 32 or 64.
  bool floating = false;  // The source's samples were IEEE float.
  std::string format;     // "wav" or "ogg".
  std::vector<float> samples;  // Interleaved, -1..1, frames * channels.
  std::size_t frames() const { return channels > 0 ? samples.size() / std::size_t(channels) : 0; }
};

bool decode_wav(const uint8_t* data, std::size_t size, Sound& out, std::string& error);
bool decode_ogg(const uint8_t* data, std::size_t size, Sound& out, std::string& error);
bool decode_audio(const uint8_t* data, std::size_t size, Sound& out, std::string& error);  // WAV or OGG, by its bytes.
bool is_wav(const uint8_t* data, std::size_t size);
bool is_ogg(const uint8_t* data, std::size_t size);

// Samples to whole PCM, rounded half away from zero and clamped. bits is 8 (unsigned, as WAV keeps it) or 16.
std::vector<uint8_t> encode_wav(int rate, int channels, int bits, const std::vector<float>& samples);
// Linear resampling, then a channel count: 1 takes the mean, 2 copies a mono source.
std::vector<float> resample(const std::vector<float>& samples, int channels, int from_rate, int to_rate);
std::vector<float> rechannel(const std::vector<float>& samples, int from, int to);

struct FontFacts {
  std::string format;  // "ttf" or "otf" (CFF outlines).
  std::string family;  // The name table's family, or "".
  int glyphs = 0;
  int units_per_em = 0;
  int ascent = 0, descent = 0, line_gap = 0;  // Font units.
};

bool is_font(const uint8_t* data, std::size_t size);
bool font_facts(const std::vector<uint8_t>& font, FontFacts& out, std::string& error);

struct Glyph {
  int code = 0;
  int font = 0;  // 0: the font; 1 on: its fallbacks, in order. -1: in none of them, so it's left out of the atlas.
  int x = 0, y = 0, w = 0, h = 0;  // In the atlas.
  int xoff = 0, yoff = 0;          // From the pen on the baseline to the box's top left, pixels.
  int advance = 0;                 // Pixels, rounded.
};

struct Atlas {
  Image image;  // White, with the glyphs in alpha.
  std::string mode;  // bitmap (alpha 0 or 255), alpha, or sdf (128 on the edge, spread pixels each side).
  int size = 0, spread = 0;
  int ascent = 0, descent = 0, line_gap = 0;  // Pixels at size.
  std::vector<Glyph> glyphs;
};

// The glyphs for `codes`, from the first font that has each, at `px` pixels high (ascent to descent). Sorted by code.
bool font_atlas(const std::vector<std::vector<uint8_t>>& fonts, const std::vector<int>& codes, int px, const std::string& mode, int spread, Atlas& out, std::string& error);
// The atlas's metrics as keel-font@1 JSON, keys in a fixed order.
std::string font_json(const Atlas& atlas, const FontFacts& facts);

}  // namespace keel::media
