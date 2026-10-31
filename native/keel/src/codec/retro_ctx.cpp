// packages/codec/src/retro-ctx.ts: keel-retro-ctx v2.
#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <numeric>
#include <stdexcept>

#include "keel/retro.hpp"
#include "keel/sha256.hpp"

namespace keel {
namespace {

// Pinned literals of .75 * 2^(-2c/3): these numbers decide coded bytes.
constexpr std::array<double, kCtxClasses> kPlps = {0.75,0.4724703937105774,0.29763769724403744,0.1875,0.11811759842764438,0.07440942431100935,0.046875,0.029529399606911085,0.01860235607775234,0.01171875,0.007382349901727771,0.004650589019438085,0.0029296875,0.001845587475431944,0.0011626472548595208,0.000732421875};
constexpr int kEven = 1;

std::array<std::uint16_t, kCtxClasses * 4> make_qtab() {
  std::array<std::uint16_t, kCtxClasses * 4> q{};
  for (std::size_t c = 0; c < kCtxClasses; ++c) {
    for (std::size_t b = 0; b < 4; ++b) q[c * 4 + b] = static_cast<std::uint16_t>(std::max(1.0, std::round(kPlps[c] * static_cast<double>(0x8000 + b * 0x2000 + 0x1000))));
  }
  return q;
}
const std::array<std::uint16_t, kCtxClasses * 4> kQtab = make_qtab();
int qtab(int cls, std::uint32_t r) { return kQtab[static_cast<std::size_t>(cls * 4 + ((r >> 13) & 3))]; }

int at_px(const Bytes& px, int x, int y) { return x < 0 || y < 0 || x > 31 ? 0 : px[static_cast<std::size_t>(y * 32 + x)]; }
int ctx_of(const Bytes& cur, const Bytes& prev, int x, int y) {
  return at_px(cur, x - 1, y) | at_px(cur, x, y - 1) << 2 | at_px(cur, x + 1, y - 1) << 4 | at_px(prev, x, y) << 6 | at_px(prev, x + 1, y) << 8 | at_px(cur, x - 1, y - 1) << 10 |
         (at_px(prev, x, y - 1) == at_px(cur, x, y - 1) ? 1 : 0) << 12;
}
std::array<std::uint8_t, 16> changed_rows(const Bytes& cur, const Bytes& prev) {
  std::array<std::uint8_t, 16> r{};
  for (std::size_t i = 0; i < 1024; ++i) {
    if (cur[i] != prev[i]) r[((i >> 8) << 2) | ((i & 31) >> 3)] |= static_cast<std::uint8_t>(1 << ((i >> 5) & 7));
  }
  return r;
}
int row_key(const std::array<std::uint8_t, 16>& rows, std::size_t t, int ry) { return (ry ? (rows[t] >> (ry - 1)) & 1 : 1) * 2 + (ry == 7 ? 1 : 0); }

class Enc {
 public:
  void code(bool lps, int cls) {
    const std::uint32_t q = static_cast<std::uint32_t>(qtab(cls, r_));
    if (!lps) {
      r_ -= q;
    } else {
      low_ += r_ - q;
      r_ = q;
      if (low_ >= 0x10000) {
        low_ -= 0x10000;
        carry();
      }
    }
    while (r_ < 0x8000) {
      r_ <<= 1;
      push((low_ >> 15) & 1);
      low_ = (low_ << 1) & 0xffff;
    }
  }
  Bytes finish() {
    for (int k = 15; k >= 0; --k) push((low_ >> k) & 1);
    while (!out_.empty() && !out_.back()) out_.pop_back();
    return out_;
  }

 private:
  void push(std::uint32_t b) {
    if (!(bits_ & 7)) out_.push_back(0);
    if (b) out_.back() |= static_cast<std::uint8_t>(128 >> (bits_ & 7));
    ++bits_;
  }
  void carry() {
    std::int64_t i = static_cast<std::int64_t>(bits_) - 1;
    const auto mask = [](std::int64_t b) { return static_cast<std::uint8_t>(128 >> (b & 7)); };
    while (i >= 0 && (out_[static_cast<std::size_t>(i >> 3)] & mask(i))) {
      out_[static_cast<std::size_t>(i >> 3)] &= static_cast<std::uint8_t>(~mask(i));
      --i;
    }
    if (i < 0) throw std::runtime_error("ctx coder carry overflow");
    out_[static_cast<std::size_t>(i >> 3)] |= mask(i);
  }
  Bytes out_;
  std::size_t bits_ = 0;
  std::uint32_t low_ = 0, r_ = 0xffff;
};

class Dec {
 public:
  explicit Dec(ByteView d) : d_(d) {
    for (int k = 0; k < 16; ++k) v_ = (v_ << 1) | bit();
  }
  bool code(int cls) {
    const std::uint32_t q = static_cast<std::uint32_t>(qtab(cls, r_)), m = r_ - q;
    bool lps = false;
    if (v_ < m) {
      r_ = m;
    } else {
      v_ -= m;
      r_ = q;
      lps = true;
    }
    while (r_ < 0x8000) {
      r_ <<= 1;
      v_ = ((v_ << 1) | bit()) & 0xffff;
    }
    return lps;
  }

 private:
  std::uint32_t bit() {
    const std::size_t i = at_++;
    return (i >> 3) < d_.size() ? (d_[i >> 3] >> (7 - (i & 7))) & 1u : 0u;
  }
  ByteView d_;
  std::size_t at_ = 0;
  std::uint32_t r_ = 0xffff, v_ = 0;
};

bool same_frames(const std::vector<CtxFrame>& a, const std::vector<CtxFrame>& b) {
  if (a.size() != b.size()) return false;
  for (std::size_t i = 0; i < a.size(); ++i) {
    if (a[i].mask != b[i].mask || a[i].tiles != b[i].tiles) return false;
  }
  return true;
}

}  // namespace

int ctx_class_of(double p) {
  const double q = std::max(1e-5, std::min(.75, p));
  int best = 0;
  double bd = std::numeric_limits<double>::infinity();
  for (int c = 0; c < kCtxClasses; ++c) {
    const double a = kPlps[static_cast<std::size_t>(c)], d = a > q ? a / q : q / a;
    if (d < bd) {
      bd = d;
      best = c;
    }
  }
  return best;
}

Bytes encode_ctx_model(const CtxModel& m) {
  Bytes o(kCtxModelBytes, 0);
  std::copy(m.ctx.begin(), m.ctx.end(), o.begin());
  const std::size_t n = kCtxSize;
  o[n] = static_cast<std::uint8_t>(m.d2);
  std::copy(m.tile.begin(), m.tile.end(), o.begin() + kCtxSize + 1);
  std::copy(m.row.begin(), m.row.end(), o.begin() + kCtxSize + 3);
  o[n + 7] = static_cast<std::uint8_t>(m.mask);
  return o;
}

CtxModel decode_ctx_model(ByteView b) {
  if (b.size() != kCtxModelBytes) throw std::runtime_error("invalid ctx model");
  const std::size_t n = kCtxSize;
  CtxModel m;
  m.ctx.assign(b.begin(), b.begin() + kCtxSize);
  m.d2 = b[n] & 15;
  std::copy_n(b.begin() + kCtxSize + 1, 2, m.tile.begin());
  std::copy_n(b.begin() + kCtxSize + 3, 4, m.row.begin());
  m.mask = b[n + 7];
  return m;
}

std::uint32_t ctx_model_id(const CtxModel& m) {
  const auto h = sha256(encode_ctx_model(m));
  return (static_cast<std::uint32_t>(h[0]) << 24) | (static_cast<std::uint32_t>(h[1]) << 16) | (static_cast<std::uint32_t>(h[2]) << 8) | h[3];
}

Bytes ctx_pixels(ByteView f) {
  Bytes px(1024, 0);
  for (int t = 0; t < 16; ++t) {
    for (int y = 0; y < 8; ++y) {
      const int lo = f[static_cast<std::size_t>(t * 16 + y * 2)], hi = f[static_cast<std::size_t>(t * 16 + y * 2 + 1)];
      for (int x = 0; x < 8; ++x) px[static_cast<std::size_t>(((t >> 2) * 8 + y) * 32 + (t & 3) * 8 + x)] = static_cast<std::uint8_t>(((lo >> (7 - x)) & 1) | (((hi >> (7 - x)) & 1) << 1));
    }
  }
  return px;
}

Bytes ctx_tiles(ByteView px) {
  Bytes f(256, 0);
  for (int t = 0; t < 16; ++t) {
    for (int y = 0; y < 8; ++y) {
      int lo = 0, hi = 0;
      for (int x = 0; x < 8; ++x) {
        const int q = px[static_cast<std::size_t>(((t >> 2) * 8 + y) * 32 + (t & 3) * 8 + x)];
        lo |= (q & 1) << (7 - x);
        hi |= (q >> 1) << (7 - x);
      }
      f[static_cast<std::size_t>(t * 16 + y * 2)] = static_cast<std::uint8_t>(lo);
      f[static_cast<std::size_t>(t * 16 + y * 2 + 1)] = static_cast<std::uint8_t>(hi);
    }
  }
  return f;
}

Bytes encode_ctx_chain(const CtxFrame& key, std::span<const CtxFrame> frames, const CtxModel& m) {
  if (frames.empty()) return {};
  Enc e;
  Bytes prev = ctx_pixels(key.tiles);
  int prev_tiles = 0xffff, mask = key.mask;
  for (const CtxFrame& f : frames) {
    Bytes cur = ctx_pixels(f.tiles);
    const auto rows = changed_rows(cur, prev);
    int flags = 0;
    for (int t = 0; t < 16; ++t) {
      const int b = rows[static_cast<std::size_t>(t)] ? 1 : 0, c = m.tile[static_cast<std::size_t>((prev_tiles >> t) & 1)];
      e.code(b != c >> 7, c & 15);
      flags |= b << t;
    }
    prev_tiles = flags;
    e.code((f.mask != mask) != ((m.mask >> 7) != 0), m.mask & 15);
    if (f.mask != mask) {
      for (int t = 0; t < 16; ++t) e.code((((f.mask ^ mask) >> t) & 1) == 1, kEven);
      mask = f.mask;
    }
    for (int y = 0; y < 32; ++y) {
      for (int tx = 0; tx < 4; ++tx) {
        const int t = (y >> 3) * 4 + tx;
        if (!((flags >> t) & 1)) continue;
        const auto ti = static_cast<std::size_t>(t);
        const int ry = y & 7, changed = (rows[ti] >> ry) & 1, rc = m.row[static_cast<std::size_t>(row_key(rows, ti, ry))];
        e.code(changed != rc >> 7, rc & 15);
        if (!changed) continue;
        for (int x = tx * 8; x < tx * 8 + 8; ++x) {
          const int c = m.ctx[static_cast<std::size_t>(ctx_of(cur, prev, x, y))], v = cur[static_cast<std::size_t>(y * 32 + x)], v0 = c & 3, v1 = (c >> 2) & 3;
          if (v == v0) {
            e.code(false, c >> 4);
            continue;
          }
          e.code(true, c >> 4);
          if (v == v1) {
            e.code(false, m.d2);
            continue;
          }
          e.code(true, m.d2);
          int r0 = -1;
          for (int k = 0; k < 4; ++k) {
            if (k != v0 && k != v1) {
              r0 = k;
              break;
            }
          }
          e.code(v != r0, kEven);
        }
      }
    }
    prev = std::move(cur);
  }
  return e.finish();
}

std::vector<CtxFrame> decode_ctx_chain(ByteView bytes, const CtxFrame& key, int count, const CtxModel& m) {
  Dec d(bytes);
  std::vector<CtxFrame> out;
  Bytes prev = ctx_pixels(key.tiles);
  int prev_tiles = 0xffff, mask = key.mask;
  for (int n = 0; n < count; ++n) {
    int flags = 0;
    for (int t = 0; t < 16; ++t) {
      const int c = m.tile[static_cast<std::size_t>((prev_tiles >> t) & 1)];
      if (d.code(c & 15) != ((c >> 7) != 0)) flags |= 1 << t;
    }
    prev_tiles = flags;
    if (d.code(m.mask & 15) != ((m.mask >> 7) != 0)) {
      int x = 0;
      for (int t = 0; t < 16; ++t) {
        if (d.code(kEven)) x |= 1 << t;
      }
      mask ^= x;
    }
    Bytes cur = prev;
    std::array<std::uint8_t, 16> rows{};
    for (int y = 0; y < 32; ++y) {
      for (int tx = 0; tx < 4; ++tx) {
        const int t = (y >> 3) * 4 + tx;
        if (!((flags >> t) & 1)) continue;
        const auto ti = static_cast<std::size_t>(t);
        const int ry = y & 7, rc = m.row[static_cast<std::size_t>(row_key(rows, ti, ry))];
        if (d.code(rc & 15) == ((rc >> 7) != 0)) continue;
        rows[ti] |= static_cast<std::uint8_t>(1 << ry);
        for (int x = tx * 8; x < tx * 8 + 8; ++x) {
          const int c = m.ctx[static_cast<std::size_t>(ctx_of(cur, prev, x, y))], v0 = c & 3, v1 = (c >> 2) & 3;
          int v;
          if (!d.code(c >> 4)) {
            v = v0;
          } else if (!d.code(m.d2)) {
            v = v1;
          } else {
            int r0 = -1, r1 = -1;
            for (int k = 0; k < 4; ++k) {
              if (k != v0 && k != v1) {
                if (r0 < 0) r0 = k;
                else r1 = k;
              }
            }
            v = d.code(kEven) ? r1 : r0;
          }
          cur[static_cast<std::size_t>(y * 32 + x)] = static_cast<std::uint8_t>(v);
        }
      }
    }
    out.push_back({ctx_tiles(cur), mask});
    prev = std::move(cur);
  }
  return out;
}

CtxModel train_ctx_model(std::span<const CtxChain> chains) {
  std::vector<double> cnt(kCtxSize * 4, 0.0);
  double tile[2][2] = {}, row[4][2] = {}, mask[2] = {}, n2 = 0, l2 = 0;
  for (const CtxChain& ch : chains) {
    Bytes prev = ctx_pixels(ch.key.tiles);
    int prev_tiles = 0xffff, mk = ch.key.mask;
    for (const CtxFrame& f : ch.frames) {
      Bytes cur = ctx_pixels(f.tiles);
      const auto rows = changed_rows(cur, prev);
      int flags = 0;
      for (int t = 0; t < 16; ++t) {
        const int b = rows[static_cast<std::size_t>(t)] ? 1 : 0;
        ++tile[(prev_tiles >> t) & 1][b];
        flags |= b << t;
      }
      prev_tiles = flags;
      ++mask[f.mask != mk ? 1 : 0];
      mk = f.mask;
      for (int y = 0; y < 32; ++y) {
        for (int tx = 0; tx < 4; ++tx) {
          const int t = (y >> 3) * 4 + tx;
          if (!((flags >> t) & 1)) continue;
          const auto ti = static_cast<std::size_t>(t);
          const int ry = y & 7, changed = (rows[ti] >> ry) & 1;
          ++row[row_key(rows, ti, ry)][changed];
          if (!changed) continue;
          for (int x = tx * 8; x < tx * 8 + 8; ++x) ++cnt[static_cast<std::size_t>(ctx_of(cur, prev, x, y) * 4 + cur[static_cast<std::size_t>(y * 32 + x)])];
        }
      }
      prev = std::move(cur);
    }
  }
  CtxModel m;
  m.ctx.assign(kCtxSize, 0);
  for (std::size_t c = 0; c < kCtxSize; ++c) {
    const double t[4] = {cnt[c * 4], cnt[c * 4 + 1], cnt[c * 4 + 2], cnt[c * 4 + 3]};
    std::array<int, 4> ord{0, 1, 2, 3};
    std::stable_sort(ord.begin(), ord.end(), [&](int a, int b) { return t[b] < t[a]; });
    const double s = t[0] + t[1] + t[2] + t[3];
    m.ctx[c] = static_cast<std::uint8_t>(ord[0] | ord[1] << 2 | ctx_class_of(s != 0 ? (s - t[ord[0]] + .4) / (s + .8) : .5) << 4);
    n2 += s - t[ord[0]];
    l2 += t[ord[2]] + t[ord[3]];
  }
  const auto flag = [](const double* f) {
    const double no = f[0], yes = f[1];
    return (yes > no ? 1 : 0) << 7 | ctx_class_of((std::min(no, yes) + .4) / (no + yes + .8));
  };
  m.d2 = ctx_class_of((l2 + .4) / (n2 + .8));
  for (std::size_t i = 0; i < 2; ++i) m.tile[i] = static_cast<std::uint8_t>(flag(tile[i]));
  for (std::size_t i = 0; i < 4; ++i) m.row[i] = static_cast<std::uint8_t>(flag(row[i]));
  m.mask = flag(mask);
  return m;
}

CtxClipCode encode_ctx_clip(const CtxClip& c, const CtxModel& m) {
  CtxClipCode code{encode_retro_frame(c.key.tiles), encode_ctx_chain(c.key, c.rest, m), encode_ctx_chain(c.key, c.turn, m)};
  if (decode_retro_frame(code.key) != c.key.tiles || !same_frames(decode_ctx_chain(code.rest, c.key, static_cast<int>(c.rest.size()), m), c.rest) ||
      !same_frames(decode_ctx_chain(code.turn, c.key, static_cast<int>(c.turn.size()), m), c.turn)) {
    throw std::runtime_error("keel-retro-ctx round trip changed the clip");
  }
  return code;
}

CtxClip decode_ctx_clip(const CtxClipCode& code, int key_mask, int rest_count, int turn_count, const CtxModel& m) {
  CtxClip c;
  c.key = {decode_retro_frame(code.key), key_mask};
  c.rest = decode_ctx_chain(code.rest, c.key, rest_count, m);
  c.turn = decode_ctx_chain(code.turn, c.key, turn_count, m);
  return c;
}

}  // namespace keel
