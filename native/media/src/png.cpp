// PNG in and out, and the inflate it needs. After packages/ui/src/import/inflate.ts (tinf's design) and
// packages/import/src/png.ts: canonical Huffman tables per block, a bit reader, the five filters, Adam7.
#include <algorithm>
#include <array>
#include <cstring>

#include "../include/keel/media.hpp"

namespace keel::media {

namespace {

struct Bits {
  const uint8_t* src;
  std::size_t size, pos = 0;
  uint32_t bit = 0;
  int count = 0;
  bool bad = false;
  int get(int n) {
    while (count < n) {
      if (pos >= size) {
        bad = true;
        return 0;
      }
      bit |= uint32_t(src[pos++]) << count;
      count += 8;
    }
    int v = int(bit & ((1u << n) - 1u));
    bit >>= n;
    count -= n;
    return v;
  }
};

struct Tree {
  std::array<uint16_t, 16> counts{};
  std::vector<uint16_t> symbols;
};

Tree build(const uint8_t* lengths, int n) {
  Tree t;
  t.symbols.assign(std::size_t(n), 0);
  for (int i = 0; i < n; i += 1) t.counts[lengths[i]] += 1;
  t.counts[0] = 0;
  std::array<uint16_t, 16> offs{};
  for (int i = 1; i < 16; i += 1) offs[i] = uint16_t(offs[i - 1] + t.counts[i - 1]);
  for (int i = 0; i < n; i += 1)
    if (lengths[i] != 0) t.symbols[offs[lengths[i]]++] = uint16_t(i);
  return t;
}

int decode_sym(Bits& b, const Tree& t) {
  int code = 0, first = 0, index = 0;
  for (int len = 1; len < 16; len += 1) {
    code |= b.get(1);
    int count = t.counts[std::size_t(len)];
    if (code - first < count) return t.symbols[std::size_t(index + code - first)];
    index += count;
    first = (first + count) << 1;
    code <<= 1;
    if (b.bad) return -1;
  }
  return -1;
}

const int kLenBase[29] = {3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258};
const int kLenExtra[29] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
const int kDistBase[30] = {1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193, 257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577};
const int kDistExtra[30] = {0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13};
const int kOrder[19] = {16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15};

bool inflate_raw(const uint8_t* src, std::size_t size, std::vector<uint8_t>& out, std::string& error) {
  Bits b{src, size};
  uint8_t fixed_lit[288], fixed_dist[30];
  std::memset(fixed_lit, 8, 144);
  std::memset(fixed_lit + 144, 9, 112);
  std::memset(fixed_lit + 256, 7, 24);
  std::memset(fixed_lit + 280, 8, 8);
  std::memset(fixed_dist, 5, 30);
  for (;;) {
    int last = b.get(1);
    int type = b.get(2);
    if (b.bad) break;
    if (type == 0) {
      b.bit = 0, b.count = 0;
      if (b.pos + 4 > size) break;
      std::size_t len = std::size_t(src[b.pos]) | (std::size_t(src[b.pos + 1]) << 8);
      b.pos += 4;
      if (b.pos + len > size) break;
      out.insert(out.end(), src + b.pos, src + b.pos + len);
      b.pos += len;
    } else if (type == 1 || type == 2) {
      Tree lit, dist;
      if (type == 1) {
        lit = build(fixed_lit, 288), dist = build(fixed_dist, 30);
      } else {
        int hlit = b.get(5) + 257, hdist = b.get(5) + 1, hclen = b.get(4) + 4;
        uint8_t cl[19] = {};
        for (int i = 0; i < hclen; i += 1) cl[kOrder[i]] = uint8_t(b.get(3));
        Tree clt = build(cl, 19);
        std::vector<uint8_t> lens(std::size_t(hlit + hdist), 0);
        for (int i = 0; i < hlit + hdist;) {
          int sym = decode_sym(b, clt);
          if (sym < 0 || b.bad) {
            error = "a bad Huffman code";
            return false;
          }
          int repeat = 0, value = 0;
          if (sym < 16) repeat = 1, value = sym;
          else if (sym == 16) {
            if (i == 0) {
              error = "a repeat with nothing before it";
              return false;
            }
            repeat = b.get(2) + 3, value = lens[std::size_t(i - 1)];
          } else if (sym == 17) repeat = b.get(3) + 3;
          else repeat = b.get(7) + 11;
          if (i + repeat > hlit + hdist) {
            error = "code lengths run past their table";
            return false;
          }
          for (; repeat > 0; repeat -= 1) lens[std::size_t(i++)] = uint8_t(value);
        }
        lit = build(lens.data(), hlit), dist = build(lens.data() + hlit, hdist);
      }
      for (;;) {
        int sym = decode_sym(b, lit);
        if (sym < 0 || b.bad) {
          error = "a bad Huffman code";
          return false;
        }
        if (sym < 256) {
          out.push_back(uint8_t(sym));
          continue;
        }
        if (sym == 256) break;
        int li = sym - 257;
        if (li >= 29) {
          error = "a bad length code";
          return false;
        }
        std::size_t len = std::size_t(kLenBase[li] + b.get(kLenExtra[li]));
        int di = decode_sym(b, dist);
        if (di < 0 || di >= 30) {
          error = "a bad distance code";
          return false;
        }
        std::size_t d = std::size_t(kDistBase[di] + b.get(kDistExtra[di]));
        if (d > out.size()) {
          error = "a copy from before the start";
          return false;
        }
        for (std::size_t k = 0; k < len; k += 1) out.push_back(out[out.size() - d]);
      }
    } else {
      error = "a bad block type";
      return false;
    }
    if (last) return true;
  }
  error = "the data ends early";
  return false;
}

uint32_t crc32(const uint8_t* data, std::size_t size, uint32_t crc = 0xffffffffu) {
  for (std::size_t i = 0; i < size; i += 1) {
    crc ^= data[i];
    for (int k = 0; k < 8; k += 1) crc = (crc >> 1) ^ (0xedb88320u & (0u - (crc & 1u)));
  }
  return crc;
}

uint32_t be32(const uint8_t* p) { return (uint32_t(p[0]) << 24) | (uint32_t(p[1]) << 16) | (uint32_t(p[2]) << 8) | uint32_t(p[3]); }

void put32(std::vector<uint8_t>& out, uint32_t v) {
  for (int s = 24; s >= 0; s -= 8) out.push_back(uint8_t(v >> s));
}

void chunk(std::vector<uint8_t>& out, const char* type, const std::vector<uint8_t>& body) {
  put32(out, uint32_t(body.size()));
  std::size_t at = out.size();
  out.insert(out.end(), type, type + 4);
  out.insert(out.end(), body.begin(), body.end());
  put32(out, ~crc32(out.data() + at, out.size() - at));
}

int paeth(int a, int b, int c) {
  int p = a + b - c, pa = p > a ? p - a : a - p, pb = p > b ? p - b : b - p, pc = p > c ? p - c : c - p;
  return pa <= pb && pa <= pc ? a : pb <= pc ? b : c;
}

}  // namespace

bool is_png(const uint8_t* d, std::size_t n) {
  static const uint8_t sig[8] = {137, 80, 78, 71, 13, 10, 26, 10};
  return n >= 8 && std::memcmp(d, sig, 8) == 0;
}

bool inflate_zlib(const uint8_t* data, std::size_t size, std::vector<uint8_t>& out, std::string& error) {
  if (size < 2 || (data[0] & 0x0f) != 8 || ((unsigned(data[0]) << 8) | data[1]) % 31 != 0) {
    error = "not a zlib stream";
    return false;
  }
  return inflate_raw(data + 2, size - 2, out, error);
}

bool decode_png(const uint8_t* d, std::size_t n, Image& out, std::string& error) {
  if (!is_png(d, n)) {
    error = "not a PNG";
    return false;
  }
  std::size_t p = 8;
  int width = 0, height = 0, depth = 0, colour = 0, interlace = 0;
  std::vector<uint8_t> idat, palette, trns;
  bool ended = false;
  while (p + 12 <= n) {
    uint32_t len = be32(d + p);
    if (p + 12 + std::size_t(len) > n) break;
    const uint8_t* type = d + p + 4;
    const uint8_t* body = d + p + 8;
    if (std::memcmp(type, "IHDR", 4) == 0 && len >= 13) {
      width = int(be32(body)), height = int(be32(body + 4)), depth = body[8], colour = body[9], interlace = body[12];
    } else if (std::memcmp(type, "PLTE", 4) == 0) {
      palette.assign(body, body + len);
    } else if (std::memcmp(type, "tRNS", 4) == 0) {
      trns.assign(body, body + len);
    } else if (std::memcmp(type, "IDAT", 4) == 0) {
      idat.insert(idat.end(), body, body + len);
    } else if (std::memcmp(type, "IEND", 4) == 0) {
      ended = true;
      break;
    }
    p += 12 + std::size_t(len);
  }
  if (!ended || width <= 0 || height <= 0) {
    error = "no IHDR, IDAT and IEND: the file is cut short";
    return false;
  }
  if (width > 16384 || height > 16384) {
    error = "larger than 16384 pixels a side";
    return false;
  }
  int channels = colour == 0 ? 1 : colour == 2 ? 3 : colour == 3 ? 1 : colour == 4 ? 2 : colour == 6 ? 4 : 0;
  bool depth_ok = depth == 8 || (depth == 16 && colour != 3) || ((depth == 1 || depth == 2 || depth == 4) && (colour == 0 || colour == 3));
  if (channels == 0 || !depth_ok) {
    error = "colour type " + std::to_string(colour) + " at depth " + std::to_string(depth) + " isn't a PNG's";
    return false;
  }
  if (colour == 3 && palette.empty()) {
    error = "a palette image with no PLTE";
    return false;
  }
  std::vector<uint8_t> raw;
  if (!inflate_zlib(idat.data(), idat.size(), raw, error)) {
    error = "its pixels won't inflate: " + error;
    return false;
  }
  const int bpp = std::max(1, channels * depth / 8);  // Bytes a pixel, for the filters: at least 1.
  out.width = width, out.height = height;
  out.rgba.assign(std::size_t(width) * std::size_t(height) * 4, 0);
  auto sample = [&](const uint8_t* row, int x, int c) -> int {
    if (depth == 8) return row[x * channels + c];
    if (depth == 16) return row[(x * channels + c) * 2];  // High byte.
    int per = 8 / depth, shift = (per - 1 - x % per) * depth;
    return (row[x / per] >> shift) & ((1 << depth) - 1);
  };
  auto sample16 = [&](const uint8_t* row, int x, int c) -> int { return depth == 16 ? (row[(x * channels + c) * 2] << 8) | row[(x * channels + c) * 2 + 1] : sample(row, x, c); };
  auto put = [&](int x, int y, const uint8_t* row, int rx) {
    uint8_t* px = &out.rgba[(std::size_t(y) * std::size_t(width) + std::size_t(x)) * 4];
    int scale = depth < 8 ? 255 / ((1 << depth) - 1) : 1;
    if (colour == 3) {
      int i = sample(row, rx, 0);
      if (std::size_t(i) * 3 + 2 < palette.size()) px[0] = palette[std::size_t(i) * 3], px[1] = palette[std::size_t(i) * 3 + 1], px[2] = palette[std::size_t(i) * 3 + 2];
      px[3] = std::size_t(i) < trns.size() ? trns[std::size_t(i)] : 255;
      return;
    }
    if (colour == 0 || colour == 4) {
      int g = sample(row, rx, 0) * scale;
      px[0] = px[1] = px[2] = uint8_t(g);
      px[3] = colour == 4 ? uint8_t(sample(row, rx, 1)) : 255;
      if (colour == 0 && trns.size() >= 2 && sample16(row, rx, 0) == ((trns[0] << 8) | trns[1])) px[3] = 0;
      return;
    }
    for (int c = 0; c < 3; c += 1) px[c] = uint8_t(sample(row, rx, c));
    px[3] = colour == 6 ? uint8_t(sample(row, rx, 3)) : 255;
    if (colour == 2 && trns.size() >= 6 && sample16(row, rx, 0) == ((trns[0] << 8) | trns[1]) && sample16(row, rx, 1) == ((trns[2] << 8) | trns[3]) && sample16(row, rx, 2) == ((trns[4] << 8) | trns[5])) px[3] = 0;
  };
  // One pass (Adam7 has seven): unfilter its rows, then place its pixels.
  std::size_t at = 0;
  auto pass = [&](int x0, int y0, int dx, int dy) -> bool {
    int w = (width - x0 + dx - 1) / dx, h = (height - y0 + dy - 1) / dy;
    if (w <= 0 || h <= 0) return true;
    std::size_t stride = (std::size_t(w) * std::size_t(channels) * std::size_t(depth) + 7) / 8;
    std::vector<uint8_t> prev(stride, 0), row(stride, 0);
    for (int y = 0; y < h; y += 1) {
      if (at + 1 + stride > raw.size()) return false;
      int filter = raw[at];
      std::memcpy(row.data(), &raw[at + 1], stride);
      at += 1 + stride;
      for (std::size_t i = 0; i < stride; i += 1) {
        int a = i >= std::size_t(bpp) ? row[i - std::size_t(bpp)] : 0, b = prev[i], c = i >= std::size_t(bpp) ? prev[i - std::size_t(bpp)] : 0;
        int v = row[i];
        if (filter == 1) v += a;
        else if (filter == 2) v += b;
        else if (filter == 3) v += (a + b) >> 1;
        else if (filter == 4) v += paeth(a, b, c);
        else if (filter != 0) return false;
        row[i] = uint8_t(v);
      }
      for (int x = 0; x < w; x += 1) put(x0 + x * dx, y0 + y * dy, row.data(), x);
      std::swap(prev, row);
    }
    return true;
  };
  bool ok = true;
  if (interlace == 1) {
    const int passes[7][4] = {{0, 0, 8, 8}, {4, 0, 8, 8}, {0, 4, 4, 8}, {2, 0, 4, 4}, {0, 2, 2, 4}, {1, 0, 2, 2}, {0, 1, 1, 2}};
    for (const auto& q : passes) ok = ok && pass(q[0], q[1], q[2], q[3]);
  } else {
    ok = pass(0, 0, 1, 1);
  }
  if (!ok) {
    error = "its rows are cut short or use a filter that isn't one";
    return false;
  }
  return true;
}

std::vector<uint8_t> encode_png(const Image& im) {
  std::vector<uint8_t> raw;
  raw.reserve(std::size_t(im.height) * (std::size_t(im.width) * 4 + 1));
  for (int y = 0; y < im.height; y += 1) {
    raw.push_back(0);
    const uint8_t* row = im.rgba.data() + std::size_t(y) * std::size_t(im.width) * 4;
    raw.insert(raw.end(), row, row + std::size_t(im.width) * 4);
  }
  std::vector<uint8_t> z{0x78, 0x01};
  std::size_t blocks = raw.empty() ? 1 : (raw.size() + 65534) / 65535;
  for (std::size_t i = 0; i < blocks; i += 1) {
    std::size_t from = i * 65535, len = std::min<std::size_t>(65535, raw.size() - from);
    z.push_back(i + 1 == blocks ? 1 : 0);
    z.push_back(uint8_t(len & 255)), z.push_back(uint8_t(len >> 8));
    z.push_back(uint8_t(~len & 255)), z.push_back(uint8_t((~len >> 8) & 255));
    z.insert(z.end(), raw.begin() + long(from), raw.begin() + long(from + len));
  }
  uint32_t a = 1, b = 0;
  for (uint8_t v : raw) a = (a + v) % 65521, b = (b + a) % 65521;
  put32(z, (b << 16) | a);
  std::vector<uint8_t> out{137, 80, 78, 71, 13, 10, 26, 10};
  std::vector<uint8_t> head;
  put32(head, uint32_t(im.width)), put32(head, uint32_t(im.height));
  head.insert(head.end(), {8, 6, 0, 0, 0});
  chunk(out, "IHDR", head);
  chunk(out, "IDAT", z);
  chunk(out, "IEND", {});
  return out;
}

}  // namespace keel::media
