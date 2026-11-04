// WAV in and out, OGG Vorbis in (stb_vorbis, built at the end of this file), resampling and channels. Every sample is a float in -1..1
// on the way through; whole PCM only at the end, rounded one fixed way.
#pragma STDC FP_CONTRACT OFF
#include <algorithm>
#include <cmath>
#include <cstring>

#include "../include/keel/media.hpp"

#define STB_VORBIS_HEADER_ONLY
#define STB_VORBIS_NO_STDIO
#include "../third_party/stb/stb_vorbis.c"

namespace keel::media {

namespace {

uint32_t le32(const uint8_t* p) { return uint32_t(p[0]) | (uint32_t(p[1]) << 8) | (uint32_t(p[2]) << 16) | (uint32_t(p[3]) << 24); }
uint16_t le16(const uint8_t* p) { return uint16_t(p[0] | (p[1] << 8)); }

void wput16(std::vector<uint8_t>& o, uint32_t v) { o.push_back(uint8_t(v)), o.push_back(uint8_t(v >> 8)); }
void wput32(std::vector<uint8_t>& o, uint32_t v) { wput16(o, v & 0xffff), wput16(o, v >> 16); }

}  // namespace

bool is_wav(const uint8_t* d, std::size_t n) { return n >= 12 && std::memcmp(d, "RIFF", 4) == 0 && std::memcmp(d + 8, "WAVE", 4) == 0; }
bool is_ogg(const uint8_t* d, std::size_t n) { return n >= 4 && std::memcmp(d, "OggS", 4) == 0; }

bool decode_wav(const uint8_t* d, std::size_t n, Sound& out, std::string& error) {
  if (!is_wav(d, n)) {
    error = "not a RIFF WAVE file";
    return false;
  }
  int format = 0, channels = 0, rate = 0, bits = 0;
  const uint8_t* data = nullptr;
  std::size_t data_size = 0;
  for (std::size_t p = 12; p + 8 <= n;) {
    std::size_t len = le32(d + p + 4);
    const uint8_t* body = d + p + 8;
    std::size_t have = std::min(len, n - p - 8);
    if (std::memcmp(d + p, "fmt ", 4) == 0 && have >= 16) {
      format = le16(body), channels = le16(body + 2), rate = int(le32(body + 4)), bits = le16(body + 14);
      if (format == 0xfffe && have >= 26) format = le16(body + 24);  // WAVE_FORMAT_EXTENSIBLE: the sub-format's first word.
    } else if (std::memcmp(d + p, "data", 4) == 0) {
      data = body, data_size = have;
    }
    p += 8 + len + (len & 1);
  }
  if (format == 0 || data == nullptr) {
    error = "no fmt or data chunk";
    return false;
  }
  bool pcm = format == 1 && (bits == 8 || bits == 16 || bits == 24 || bits == 32);
  bool ieee = format == 3 && (bits == 32 || bits == 64);
  if (!pcm && !ieee) {
    error = "format " + std::to_string(format) + " at " + std::to_string(bits) + " bits: only PCM 8, 16, 24 and 32 and IEEE float 32 and 64 are read";
    return false;
  }
  if (channels < 1 || channels > 8 || rate < 1 || rate > 384000) {
    error = std::to_string(channels) + " channels at " + std::to_string(rate) + " Hz isn't a sound this reads";
    return false;
  }
  const std::size_t step = std::size_t(bits / 8);
  const std::size_t count = data_size / step / std::size_t(channels) * std::size_t(channels);
  out = Sound{};
  out.rate = rate, out.channels = channels, out.bits = bits, out.floating = ieee, out.format = "wav";
  out.samples.resize(count);
  for (std::size_t i = 0; i < count; i += 1) {
    const uint8_t* s = data + i * step;
    float v = 0;
    if (ieee && bits == 32) {
      uint32_t w = le32(s);
      std::memcpy(&v, &w, 4);
    } else if (ieee) {
      uint64_t w = uint64_t(le32(s)) | (uint64_t(le32(s + 4)) << 32);
      double x = 0;
      std::memcpy(&x, &w, 8);
      v = float(x);
    } else if (bits == 8) {
      v = float(int(s[0]) - 128) / 128.0f;
    } else if (bits == 16) {
      v = float(int16_t(le16(s))) / 32768.0f;
    } else if (bits == 24) {
      int32_t w = int32_t((uint32_t(s[0]) << 8) | (uint32_t(s[1]) << 16) | (uint32_t(s[2]) << 24)) >> 8;
      v = float(double(w) / 8388608.0);
    } else {
      v = float(double(int32_t(le32(s))) / 2147483648.0);
    }
    if (!(v == v)) v = 0;  // NaN.
    out.samples[i] = std::max(-1.0f, std::min(1.0f, v));
  }
  return true;
}

bool decode_ogg(const uint8_t* d, std::size_t n, Sound& out, std::string& error) {
  if (!is_ogg(d, n)) {
    error = "not an Ogg stream";
    return false;
  }
  if (n > std::size_t(0x7fffffff)) {
    error = "larger than 2 GB";
    return false;
  }
  int code = 0;
  stb_vorbis* v = stb_vorbis_open_memory(d, int(n), &code, nullptr);
  if (v == nullptr) {
    error = "not Ogg Vorbis, or a broken one (stb_vorbis error " + std::to_string(code) + ")";
    return false;
  }
  stb_vorbis_info info = stb_vorbis_get_info(v);
  out = Sound{};
  out.rate = int(info.sample_rate), out.channels = info.channels, out.bits = 32, out.floating = true, out.format = "ogg";
  std::vector<float> buffer(std::size_t(4096 * std::max(1, info.channels)));
  for (;;) {
    int frames = stb_vorbis_get_samples_float_interleaved(v, info.channels, buffer.data(), int(buffer.size()));
    if (frames <= 0) break;
    out.samples.insert(out.samples.end(), buffer.begin(), buffer.begin() + long(frames) * info.channels);
  }
  stb_vorbis_close(v);
  for (float& s : out.samples) s = s == s ? std::max(-1.0f, std::min(1.0f, s)) : 0.0f;
  if (out.channels < 1 || out.rate < 1) {
    error = "no channels or no rate";
    return false;
  }
  return true;
}

bool decode_audio(const uint8_t* d, std::size_t n, Sound& out, std::string& error) {
  if (is_wav(d, n)) return decode_wav(d, n, out, error);
  if (is_ogg(d, n)) return decode_ogg(d, n, out, error);
  error = "neither WAV nor Ogg Vorbis";
  return false;
}

std::vector<uint8_t> encode_wav(int rate, int channels, int bits, const std::vector<float>& samples) {
  const uint32_t step = bits == 8 ? 1 : 2;
  const uint32_t size = uint32_t(samples.size()) * step;
  std::vector<uint8_t> o;
  o.reserve(44 + size);
  o.insert(o.end(), {'R', 'I', 'F', 'F'});
  wput32(o, 36 + size + (size & 1));
  o.insert(o.end(), {'W', 'A', 'V', 'E', 'f', 'm', 't', ' '});
  wput32(o, 16), wput16(o, 1), wput16(o, uint32_t(channels)), wput32(o, uint32_t(rate));
  wput32(o, uint32_t(rate) * uint32_t(channels) * step), wput16(o, uint32_t(channels) * step), wput16(o, step * 8);
  o.insert(o.end(), {'d', 'a', 't', 'a'});
  wput32(o, size);
  for (float s : samples) {
    double x = std::max(-1.0, std::min(1.0, double(s)));
    if (bits == 8) {
      long v = std::lround(x * 127.0) + 128;
      o.push_back(uint8_t(std::max(0L, std::min(255L, v))));
    } else {
      long v = std::max(-32768L, std::min(32767L, std::lround(x * 32767.0)));
      wput16(o, uint32_t(uint16_t(int16_t(v))));
    }
  }
  if (size & 1) o.push_back(0);
  return o;
}

std::vector<float> resample(const std::vector<float>& in, int channels, int from, int to) {
  if (from == to || from <= 0 || to <= 0 || channels <= 0) return in;
  const std::size_t frames = in.size() / std::size_t(channels);
  if (frames == 0) return {};
  const std::size_t outf = std::size_t((uint64_t(frames) * uint64_t(to) + uint64_t(from) - 1) / uint64_t(from));
  std::vector<float> out(outf * std::size_t(channels));
  for (std::size_t i = 0; i < outf; i += 1) {
    // Where frame i falls in the source, as a whole frame and a fraction in 1/to steps: exact, with no float drift.
    uint64_t at = uint64_t(i) * uint64_t(from);
    std::size_t a = std::size_t(at / uint64_t(to));
    double t = double(at % uint64_t(to)) / double(to);
    std::size_t b = std::min(a + 1, frames - 1);
    for (int c = 0; c < channels; c += 1) {
      double x = in[a * std::size_t(channels) + std::size_t(c)], y = in[b * std::size_t(channels) + std::size_t(c)];
      out[i * std::size_t(channels) + std::size_t(c)] = float(x + (y - x) * t);
    }
  }
  return out;
}

std::vector<float> rechannel(const std::vector<float>& in, int from, int to) {
  if (from == to || from <= 0 || to <= 0) return in;
  const std::size_t frames = in.size() / std::size_t(from);
  std::vector<float> out(frames * std::size_t(to));
  for (std::size_t i = 0; i < frames; i += 1) {
    if (to == 1) {
      double sum = 0;
      for (int c = 0; c < from; c += 1) sum += in[i * std::size_t(from) + std::size_t(c)];
      out[i] = float(sum / from);
    } else {
      for (int c = 0; c < to; c += 1) out[i * std::size_t(to) + std::size_t(c)] = in[i * std::size_t(from) + std::size_t(c < from ? c : from - 1)];
    }
  }
  return out;
}

}  // namespace keel::media

// stb_vorbis's implementation, last, so its macros reach nothing above. Warnings are its own: not ours to change.
#undef STB_VORBIS_HEADER_ONLY
#if defined(__clang__)
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Weverything"
#elif defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wall"
#pragma GCC diagnostic ignored "-Wextra"
#pragma GCC diagnostic ignored "-Wpedantic"
#elif defined(_MSC_VER)
#pragma warning(push, 0)
#endif
#include "../third_party/stb/stb_vorbis.c"
#if defined(__clang__)
#pragma clang diagnostic pop
#elif defined(__GNUC__)
#pragma GCC diagnostic pop
#elif defined(_MSC_VER)
#pragma warning(pop)
#endif
