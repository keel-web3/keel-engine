// packages/codec/src/retro.ts.
#include <algorithm>
#include <stdexcept>
#include <string>

#include "keel/retro.hpp"

namespace keel {
namespace {

constexpr std::uint16_t kNoBase = 65535;

Bytes pack_runs(ByteView f) {
  Bytes o;
  const std::size_t size = f.size();
  const auto run = [&](std::size_t i) {
    std::size_t n = 1;
    while (n < 128 && i + n < size && f[i + n] == f[i]) ++n;
    return n;
  };
  std::size_t at = 0;
  while (at < size) {
    const std::size_t n = run(at);
    if (n >= 3) {
      o.push_back(static_cast<std::uint8_t>(128 | (n - 1)));
      o.push_back(f[at]);
      at += n;
    } else {
      const std::size_t s = at;
      at += n;
      while (at < size && at - s < 128 && run(at) < 3) at += std::min(run(at), 128 - (at - s));
      o.push_back(static_cast<std::uint8_t>(at - s - 1));
      o.insert(o.end(), f.begin() + static_cast<std::ptrdiff_t>(s), f.begin() + static_cast<std::ptrdiff_t>(at));
    }
  }
  return o;
}

Bytes pack_copies(ByteView f) {
  std::array<int, 256> previous{}, last{};
  last.fill(-1);
  for (int i = 0; i < 256; ++i) {
    previous[static_cast<std::size_t>(i)] = last[f[static_cast<std::size_t>(i)]];
    last[f[static_cast<std::size_t>(i)]] = i;
  }
  std::array<int, 257> cost{};
  std::array<std::uint8_t, 256> kind{}, len{}, dist{};
  const auto byte = [&](int i) { return f[static_cast<std::size_t>(i)]; };
  for (int at = 255; at >= 0; --at) {
    const auto here = static_cast<std::size_t>(at);
    int best = 65535;
    const auto pick = [&](int k, int n, int d, int c) {
      const int v = c + cost[static_cast<std::size_t>(at + n)];
      if (v < best) {
        best = v;
        kind[here] = static_cast<std::uint8_t>(k);
        len[here] = static_cast<std::uint8_t>(n);
        dist[here] = static_cast<std::uint8_t>(d);
      }
    };
    int run = 1;
    while (run < 66 && at + run < 256 && byte(at + run) == byte(at)) ++run;
    if (byte(at) == 0) {
      for (int n = 1; n <= std::min(run, 64); ++n) pick(3, n, 0, 1);
    }
    for (int n = 3; n <= run; ++n) pick(1, n, 0, 2);
    int longest = 2;
    for (int before = previous[here]; before >= 0 && longest < 66; before = previous[static_cast<std::size_t>(before)]) {
      const int d = at - before;
      int n = 1;
      while (n < 66 && at + n < 256 && byte(at + n) == byte(at + n - d)) ++n;
      if (n > longest) {
        for (int k = longest + 1; k <= n; ++k) pick(2, k, d - 1, 2);
        longest = n;
      }
    }
    for (int n = 1; n <= 64 && at + n <= 256; ++n) pick(0, n, 0, n + 1);
    cost[here] = best;
  }
  Bytes o;
  for (int at = 0; at < 256;) {
    const auto here = static_cast<std::size_t>(at);
    const int k = kind[here], n = len[here];
    o.push_back(static_cast<std::uint8_t>(k * 64 + (k == 1 || k == 2 ? n - 3 : n - 1)));
    if (k == 0) o.insert(o.end(), f.begin() + at, f.begin() + at + n);
    else if (k == 1) o.push_back(byte(at));
    else if (k == 2) o.push_back(dist[here]);
    at += n;
  }
  return o;
}

Bytes xored(ByteView a, ByteView b) {
  Bytes out(a.size());
  for (std::size_t n = 0; n < a.size(); ++n) out[n] = a[n] ^ b[n];
  return out;
}

template <class Offsets>
void finish_clip(RetroClip& clip, const Offsets& offsets) {
  if (offsets.back() > 65535) throw std::runtime_error("retro clip exceeds bank address range");
  for (const std::size_t o : offsets) clip.offsets.push_back(static_cast<std::uint16_t>(o));
}

void put16(Bytes& out, std::size_t at, int v) {
  out[at] = static_cast<std::uint8_t>(v);
  out[at + 1] = static_cast<std::uint8_t>(v >> 8);
}
int get16(ByteView b, std::size_t at) { return b[at] | (b[at + 1] << 8); }

}  // namespace

Bytes encode_retro_frame(ByteView frame) {
  if (frame.size() != 256) throw std::runtime_error("retro frame must contain 256 bytes");
  const Bytes runs = pack_runs(frame), copies = pack_copies(frame);
  int mode = 0;
  ByteView bytes = frame;
  if (runs.size() < bytes.size()) {
    mode = 1;
    bytes = runs;
  }
  if (copies.size() < bytes.size()) {
    mode = 2;
    bytes = copies;
  }
  Bytes out{static_cast<std::uint8_t>(mode)};
  out.insert(out.end(), bytes.begin(), bytes.end());
  return out;
}

Bytes decode_retro_frame(ByteView packet) {
  Bytes o(256, 0);
  if (packet.empty()) throw std::runtime_error("missing retro mode");
  const int mode = packet[0];
  if (mode == 0) {
    if (packet.size() != 257) throw std::runtime_error("invalid raw frame");
    std::copy(packet.begin() + 1, packet.end(), o.begin());
    return o;
  }
  if (mode != 1 && mode != 2) throw std::runtime_error("unsupported retro mode");
  std::size_t at = 1, w = 0;
  while (at < packet.size()) {
    const int c = packet[at++];
    std::size_t n;
    int k;
    if (mode == 1) {
      k = c & 128 ? 1 : 0;
      n = static_cast<std::size_t>((c & 127) + 1);
    } else {
      k = c >> 6;
      n = static_cast<std::size_t>((c & 63) + (k == 1 || k == 2 ? 3 : 1));
    }
    if (w + n > 256) throw std::runtime_error("retro frame overflow");
    if (k == 0) {
      if (at + n > packet.size()) throw std::runtime_error("truncated literal");
      std::copy_n(packet.begin() + static_cast<std::ptrdiff_t>(at), n, o.begin() + static_cast<std::ptrdiff_t>(w));
      at += n;
      w += n;
    } else if (k == 3) {
      w += n;  // Already zero.
    } else {
      if (at >= packet.size()) throw std::runtime_error("truncated command");
      const int v = packet[at++];
      if (k == 1) {
        std::fill_n(o.begin() + static_cast<std::ptrdiff_t>(w), n, static_cast<std::uint8_t>(v));
        w += n;
      } else {
        const std::size_t d = static_cast<std::size_t>(v) + 1;
        if (d > w) throw std::runtime_error("invalid back reference");
        for (; n; --n, ++w) o[w] = o[w - d];
      }
    }
  }
  if (w != 256) throw std::runtime_error("incomplete retro frame");
  return o;
}

RetroClip encode_retro_clip(std::span<const Bytes> frames, int views, int anchor_phases) {
  if (views < 1 || views > 16 || frames.empty() || frames.size() % static_cast<std::size_t>(views) || frames.size() > 256) throw std::runtime_error("invalid retro clip dimensions");
  if (anchor_phases < 1 || anchor_phases > 16) throw std::runtime_error("invalid anchor interval");
  RetroClip clip;
  clip.bases.assign(frames.size(), kNoBase);
  std::vector<std::size_t> offsets{0};
  const std::size_t cycle = static_cast<std::size_t>(views * anchor_phases), v = static_cast<std::size_t>(views);
  for (std::size_t i = 0; i < frames.size(); ++i) {
    Bytes p = encode_retro_frame(frames[i]);
    const std::size_t base = i / cycle * cycle + i % v;
    if (i != base) {
      Bytes d = encode_retro_frame(xored(frames[i], frames[base]));
      if (d.size() + 12 < p.size()) {
        p = std::move(d);
        clip.bases[i] = static_cast<std::uint16_t>(base);
      }
    }
    clip.data.insert(clip.data.end(), p.begin(), p.end());
    offsets.push_back(offsets.back() + p.size());
  }
  finish_clip(clip, offsets);
  clip.frames = static_cast<int>(frames.size());
  clip.views = views;
  return clip;
}

RetroClip encode_retro_clip_adaptive(std::span<const Bytes> frames) {
  if (frames.empty() || frames.size() > 256) throw std::runtime_error("invalid retro clip dimensions");
  RetroClip clip;
  clip.bases.assign(frames.size(), kNoBase);
  std::vector<std::size_t> offsets{0}, keys;
  for (std::size_t i = 0; i < frames.size(); ++i) {
    Bytes p = encode_retro_frame(frames[i]);
    std::optional<std::size_t> base;
    for (const std::size_t k : keys) {
      Bytes d = encode_retro_frame(xored(frames[i], frames[k]));
      if (d.size() + 12 < p.size()) {
        p = std::move(d);
        base = k;
      }
    }
    if (base) clip.bases[i] = static_cast<std::uint16_t>(*base);
    else keys.push_back(i);
    clip.data.insert(clip.data.end(), p.begin(), p.end());
    offsets.push_back(offsets.back() + p.size());
  }
  finish_clip(clip, offsets);
  clip.frames = static_cast<int>(frames.size());
  clip.views = 1;
  return clip;
}

Bytes decode_retro_clip_frame(const RetroClip& c, int frame) {
  const auto count = static_cast<std::size_t>(c.frames);
  if (frame < 0 || frame >= c.frames || c.offsets.size() != count + 1 || c.bases.size() != count) throw std::runtime_error("invalid retro frame index");
  const auto read = [&](std::size_t i) {
    const std::size_t a = c.offsets[i], b = c.offsets[i + 1];
    if (a >= b || b > c.data.size()) throw std::runtime_error("invalid retro offsets");
    return decode_retro_frame(ByteView(c.data).subspan(a, b - a));
  };
  const auto at = static_cast<std::size_t>(frame);
  Bytes o = read(at);
  const std::size_t b = c.bases[at];
  if (b != kNoBase) {
    if (b >= count || b == at || c.bases[b] != kNoBase) throw std::runtime_error("chained retro dependency");
    const Bytes anchor = read(b);
    for (std::size_t i = 0; i < 256; ++i) o[i] ^= anchor[i];
  }
  return o;
}

Bytes encode_retro_asset(const RetroAsset& asset) {
  const std::size_t views = asset.frames.size();
  if (views != 8 && views != 16) throw std::runtime_error("asset requires eight or sixteen views");
  bool bad = asset.shade_masks.size() != views;
  for (const int v : asset.palette) bad = bad || v < 0 || v > 32767;
  if (bad) throw std::runtime_error("invalid retro palette or masks");
  std::vector<Bytes> packets;
  std::size_t size = 14 + views * 4;
  for (const Bytes& f : asset.frames) {
    packets.push_back(encode_retro_frame(f));
    size += packets.back().size();
  }
  Bytes out(size, 0);
  out[0] = 75;
  out[1] = 84;
  out[2] = kRetroCodecVersion;
  out[3] = static_cast<std::uint8_t>(views);
  for (std::size_t i = 0; i < 4; ++i) put16(out, 4 + i * 2, asset.palette[i]);
  for (std::size_t i = 0; i < views; ++i) put16(out, 12 + i * 2, asset.shade_masks[i]);
  std::size_t at = 14 + views * 4;
  for (std::size_t i = 0; i < views; ++i) {
    put16(out, 12 + views * 2 + i * 2, static_cast<int>(at));
    std::copy(packets[i].begin(), packets[i].end(), out.begin() + static_cast<std::ptrdiff_t>(at));
    at += packets[i].size();
  }
  put16(out, 12 + views * 4, static_cast<int>(at));
  return out;
}

RetroAssetFrame decode_retro_asset_frame(ByteView bytes, int view) {
  const std::size_t views = bytes.size() > 3 ? bytes[3] : 0;
  if (bytes.size() < 14 + views * 4 || bytes[0] != 75 || bytes[1] != 84 || bytes[2] != kRetroCodecVersion || (views != 8 && views != 16) || view < 0 || static_cast<std::size_t>(view) >= views) throw std::runtime_error("invalid retro asset");
  const std::size_t table = 12 + views * 2, head = 14 + views * 4;
  std::size_t last = head;
  for (std::size_t i = 0; i <= views; ++i) {
    const auto at = static_cast<std::size_t>(get16(bytes, table + i * 2));
    if ((i == 0 ? at != head : at <= last) || at > bytes.size()) throw std::runtime_error("invalid asset offsets");
    if (i == views && at != bytes.size()) throw std::runtime_error("trailing retro asset");
    last = at;
  }
  const auto v = static_cast<std::size_t>(view);
  const auto a = static_cast<std::size_t>(get16(bytes, table + v * 2)), b = static_cast<std::size_t>(get16(bytes, table + v * 2 + 2));
  RetroAssetFrame out;
  for (std::size_t i = 0; i < 4; ++i) {
    out.palette[i] = get16(bytes, 4 + i * 2);
    if (out.palette[i] > 32767) throw std::runtime_error("invalid RGB555");
  }
  out.shade_mask = get16(bytes, 12 + v * 2);
  out.tiles = decode_retro_frame(bytes.subspan(a, b - a));
  return out;
}

}  // namespace keel
