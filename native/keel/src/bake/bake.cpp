// The CPU half of packages/bake/src/bake.ts, budget.ts and cache.ts.
#include <algorithm>
#include <cmath>
#include <cstring>
#include <stdexcept>
#include <unordered_set>

#include "keel/dmath.hpp"
#include "keel/js_math.hpp"
#include "keel/jsmath.hpp"
#include "keel/sprite_store.hpp"

namespace keel {
namespace {

constexpr double kHit = 0.0015;  // the raymarcher's hit test: distance < 0.0015 x t
constexpr double kFar = 140;     // the renderer's far limit: the eye must stay inside it

// JSON.stringify over a value in its own key order (json::canonical sorts).
void stringify(std::string& out, const json::Value& v) {
  switch (v.type()) {
    case json::Type::null: out += "null"; return;
    case json::Type::boolean: out += v.as_bool() ? "true" : "false"; return;
    case json::Type::number: out += std::isfinite(v.as_number()) ? json::number_text(v.as_number()) : "null"; return;
    case json::Type::string: json::write_quoted(out, v.as_string()); return;
    case json::Type::array: {
      out += '[';
      bool first = true;
      for (const json::Value& x : v.as_array()) {
        if (!first) out += ',';
        first = false;
        stringify(out, x);
      }
      out += ']';
      return;
    }
    case json::Type::object: {
      out += '{';
      bool first = true;
      for (const auto& [k, x] : v.as_object()) {
        if (!first) out += ',';
        first = false;
        json::write_quoted(out, k);
        out += ':';
        stringify(out, x);
      }
      out += '}';
      return;
    }
  }
}

int byte_or(std::span<const std::uint8_t> src, std::size_t o, int absent) { return o < src.size() ? src[o] : absent; }

}  // namespace

double bake_distance(double k) { return js::min(90, js::max(6, 1 / (kHit * k))); }

BakeSize bake_size(int job_w, int job_h, int margin) {
  const int w = job_w + 2 * margin;
  return {w + (w & 1), job_h + 2 * margin};
}

BakeCamera bake_camera(const SpriteJob& job, const BakeCameraOptions& o) {
  const double k = job.pixels_per_metre;
  const BakeSize size = bake_size(job.w, job.h, o.margin);
  const double W = size.width, H = size.height;
  const double D = js::min(kFar * 0.8, o.distance ? *o.distance : bake_distance(k));
  const double yaw = -kPi - job.angle;
  const double sy = jsmath::sin(yaw), cy = jsmath::cos(yaw), sp = jsmath::sin(job.pitch), cp = jsmath::cos(job.pitch);
  const V3d fwd{sy * cp, -sp, cy * cp}, right{cy, 0, -sy};
  const V3d up{fwd[1] * right[2] - fwd[2] * right[1], fwd[2] * right[0] - fwd[0] * right[2], fwd[0] * right[1] - fwd[1] * right[0]};
  const double rk = js::max(0, (job.w - 2) / 2.0);
  const double ox = W / 2;
  const double oy = H - o.margin - 1 - std::ceil(rk * sp);
  const double u = (oy - H / 2) / k;
  const V3d target{up[0] * u, up[1] * u, up[2] * u};
  const V3d eye{target[0] - fwd[0] * D, target[1] - fwd[1] * D, target[2] - fwd[2] * D};
  const double fov = 2 * jsmath::atan(H / k / 2 / D);
  const V3d sun{right[0] * o.sun[0] - sy * o.sun[2], o.sun[1], right[2] * o.sun[0] - cy * o.sun[2]};
  return {size.width, size.height, eye, target, fov, sun, ox, oy, kHit * D, yaw};
}

BakeWorld thinned(const BakeWorld& world, double eps) {
  if (eps <= 0) return world;
  BakeWorld out = world;
  const auto box = [&](BakeBox& b) {
    for (double& x : b.h) x = js::max(1e-4, x - eps);
  };
  for (BakeCapsule& c : out.capsules) c.r = js::max(1e-4, c.r - eps);
  for (BakeBox& b : out.boxes) box(b);
  for (BakeBox& b : out.wedges) box(b);
  return out;
}

std::uint32_t key_colour_for(std::span<const std::array<int, 3>> colours) {
  std::unordered_set<std::uint32_t> used;
  for (const auto& c : colours) used.insert((static_cast<std::uint32_t>(c[0] & 255) << 16) | (static_cast<std::uint32_t>(c[1] & 255) << 8) | static_cast<std::uint32_t>(c[2] & 255));
  // Magenta first -- nobody paints with it -- then walk until one's free.
  for (std::uint64_t i = 0; i < (1u << 24); i += 1) {
    const auto k = static_cast<std::uint32_t>((0xff00ffull + i * 0x010203ull) & 0xffffffull);
    if (used.count(k) == 0) return k;
  }
  throw std::runtime_error("No free key colour: the palette uses every colour.");
}

BakedSprite trim_sprite(std::string key, std::span<const std::uint8_t> src, int src_width, int sx, int sy, int w, int h, std::uint32_t key_colour, double ox, double oy, bool top_down,
                        std::span<const std::uint8_t> heights) {
  const int kr = static_cast<int>((key_colour >> 16) & 255), kg = static_cast<int>((key_colour >> 8) & 255), kb = static_cast<int>(key_colour & 255);
  const auto row_at = [&](int i) { return top_down ? sy + i : sy + h - 1 - i; };
  const auto keyed = [&](std::size_t o) { return byte_or(src, o, -1) == kr && byte_or(src, o + 1, -1) == kg && byte_or(src, o + 2, -1) == kb; };
  int x0 = w, y0 = h, x1 = -1, y1 = -1;
  for (int i = 0; i < h; i += 1) {
    std::size_t o = static_cast<std::size_t>(row_at(i) * src_width + sx) * 4;
    for (int x = 0; x < w; x += 1, o += 4) {
      if (keyed(o)) continue;
      if (x < x0) x0 = x;
      if (x > x1) x1 = x;
      if (i < y0) y0 = i;
      y1 = i;
    }
  }
  BakedSprite out;
  out.key = std::move(key);
  if (x1 < 0) {  // nothing there: one clear pixel, anchored
    out.w = 1;
    out.h = 1;
    out.ax = ox;
    out.ay = oy;
    out.rgba.assign(4, 0);
    return out;
  }
  const int tw = x1 - x0 + 1, th = y1 - y0 + 1;
  out.w = tw;
  out.h = th;
  out.ax = ox - x0;
  out.ay = oy - y0;
  out.rgba.assign(static_cast<std::size_t>(tw) * th * 4, 0);
  const bool plane = !heights.empty();
  if (plane) out.heights.emplace(static_cast<std::size_t>(tw) * th * 2, std::uint8_t{0});
  for (int i = 0; i < th; i += 1) {
    std::size_t o = static_cast<std::size_t>(row_at(y0 + i) * src_width + sx + x0) * 4, d = static_cast<std::size_t>(i) * tw * 4;
    for (int x = 0; x < tw; x += 1, o += 4, d += 4) {
      if (keyed(o)) continue;
      out.rgba[d] = static_cast<std::uint8_t>(byte_or(src, o, 0));
      out.rgba[d + 1] = static_cast<std::uint8_t>(byte_or(src, o + 1, 0));
      out.rgba[d + 2] = static_cast<std::uint8_t>(byte_or(src, o + 2, 0));
      out.rgba[d + 3] = 255;
      if (plane) {
        const std::size_t p = (static_cast<std::size_t>(i) * tw + x) * 2;
        (*out.heights)[p] = static_cast<std::uint8_t>(byte_or(heights, o, 0));
        (*out.heights)[p + 1] = static_cast<std::uint8_t>(byte_or(heights, o + 1, 0));
      }
    }
  }
  return out;
}

BakeAtlas atlas_of(std::vector<std::shared_ptr<const BakedSprite>> list, const PackOptions& pack) {
  std::stable_sort(list.begin(), list.end(), [](const auto& a, const auto& b) { return json::js_less(a->key, b->key); });
  std::vector<AtlasRect> rects;
  rects.reserve(list.size());
  for (const auto& s : list) rects.push_back({s->w, s->h});
  const Atlas packed = pack_atlas(rects, pack);
  const bool with_heights = std::any_of(list.begin(), list.end(), [](const auto& s) { return s->heights.has_value(); });
  BakeAtlas out;
  out.fill = packed.fill;
  for (const AtlasSize& p : packed.pages) {
    AtlasPage page;
    page.width = std::max(1, p.w);
    page.height = std::max(1, p.h);
    const std::size_t n = static_cast<std::size_t>(page.width) * page.height;
    page.rgba.assign(n * 4, 0);
    if (with_heights) page.heights.emplace(n * 2, std::uint8_t{0});
    out.pages.push_back(std::move(page));
  }
  for (std::size_t i = 0; i < list.size(); i += 1) {
    const BakedSprite& s = *list[i];
    const AtlasPlace& pl = packed.places[i];
    AtlasPage& page = out.pages[static_cast<std::size_t>(pl.page)];
    for (int y = 0; y < s.h; y += 1) std::memcpy(&page.rgba[static_cast<std::size_t>((pl.y + y) * page.width + pl.x) * 4], &s.rgba[static_cast<std::size_t>(y) * s.w * 4], static_cast<std::size_t>(s.w) * 4);
    if (s.heights && page.heights) {
      for (int y = 0; y < s.h; y += 1) std::memcpy(&(*page.heights)[static_cast<std::size_t>((pl.y + y) * page.width + pl.x) * 2], &(*s.heights)[static_cast<std::size_t>(y) * s.w * 2], static_cast<std::size_t>(s.w) * 2);
    }
    out.sprites.emplace_back(s.key, SpriteRect{pl.page, pl.x, pl.y, s.w, s.h, s.ax, s.ay});
  }
  return out;
}

std::string bake_style_key(const BakeStyle& o) {
  std::string out = "{\"s\":";
  if (o.style.is_null()) out += "{\"screen\":4,\"dither\":0.9,\"outline\":1}";
  else stringify(out, o.style);
  out += ",\"f\":";
  if (o.fx.is_null()) out += "[]";
  else stringify(out, o.fx);
  out += ",\"l\":[" + json::number_text(o.sun[0]) + ',' + json::number_text(o.sun[1]) + ',' + json::number_text(o.sun[2]) + "],\"c\":" + (o.compensate ? "true" : "false") + ",\"d\":";
  out += o.distance ? json::number_text(*o.distance) : std::string("null");
  out += ",\"m\":" + std::to_string(o.margin.value_or(3)) + "}";
  return out;
}

void FrameBudget::work(double ms) {
  if (!(ms >= 0)) return;
  if (!primed_) {
    cost_ = ms;
    primed_ = true;
  } else {
    cost_ = ms > cost_ ? cost_ + (ms - cost_) * 0.75 : cost_ + (ms - cost_) * 0.04;
  }
}

void FrameBudget::spent(double ms) {
  if (!(ms >= 0)) return;
  baking_ = baking_ * 0.9 + ms * 0.1;
  used_ = given_ > 0 ? used_ * 0.9 + js::min(1, ms / given_) * 0.1 : used_;
}

double FrameBudget::slice(bool hidden, bool loading) {
  if (hidden) {
    given_ = 0;
    return 0;
  }
  if (loading) {
    given_ = o_.loading;
    return o_.loading;
  }
  given_ = js::max(o_.floor, js::min(o_.ceiling, o_.frame - o_.margin - cost_));
  return given_;
}

SpriteCache::Sprite SpriteCache::get(const std::string& key) const {
  const auto it = map_.find(key);
  return it == map_.end() ? nullptr : it->second;
}

void SpriteCache::add(std::span<const Sprite> sprites) {
  const auto cost = [](const BakedSprite& s) { return static_cast<double>(s.rgba.size()) + (s.heights ? static_cast<double>(s.heights->size()) : 0); };
  for (const Sprite& s : sprites) {
    if (const auto it = map_.find(s->key); it != map_.end()) bytes_ -= cost(*it->second);
    map_[s->key] = s;
    bytes_ += cost(*s);
  }
}

void SpriteCache::add(BakedSprite sprite) {
  const Sprite s = std::make_shared<const BakedSprite>(std::move(sprite));
  add(std::span<const Sprite>(&s, 1));
}

int SpriteCache::drop(const std::function<bool(const std::string&)>& which) {
  int n = 0;
  for (auto it = map_.begin(); it != map_.end();) {
    if (!which || which(it->first)) {
      bytes_ -= static_cast<double>(it->second->rgba.size()) + (it->second->heights ? static_cast<double>(it->second->heights->size()) : 0);
      it = map_.erase(it);
      n += 1;
    } else {
      ++it;
    }
  }
  return n;
}

std::vector<SpriteCache::Sprite> SpriteCache::all() const {
  std::vector<Sprite> out;
  out.reserve(map_.size());
  for (const auto& [k, s] : map_) out.push_back(s);
  return out;
}

std::vector<SpriteCache::Sprite> SpriteCache::pick(std::span<const std::string> keys) const {
  std::vector<Sprite> out;
  std::unordered_set<std::string> seen;
  for (const std::string& k : keys) {
    if (!seen.insert(k).second) continue;
    Sprite s = get(k);
    if (!s) throw std::range_error("Sprite \"" + k + "\" isn't baked.");
    out.push_back(std::move(s));
  }
  return out;
}

BakeAtlas SpriteCache::atlas(const PackOptions& pack) const { return atlas_of(all(), pack); }
BakeAtlas SpriteCache::atlas(std::span<const std::string> keys, const PackOptions& pack) const { return atlas_of(pick(keys), pack); }

namespace {
SavedBake saved_of(BakeAtlas a) {
  SavedBake out;
  out.pages = std::move(a.pages);
  for (auto& [k, r] : a.sprites) out.table.push_back({std::move(k), r});
  return out;
}
}  // namespace

SavedBake SpriteCache::save(const PackOptions& pack) const { return saved_of(atlas(pack)); }
SavedBake SpriteCache::save(std::span<const std::string> keys, const PackOptions& pack) const { return saved_of(atlas(keys, pack)); }

int SpriteCache::load(const SavedBake& saved) {
  if (saved.format != kBakeFormat) throw std::invalid_argument("Not a bake: format \"" + saved.format + "\" (want \"keel-bake@1\").");
  for (BakedSprite& s : sprites_of(saved)) add(std::move(s));
  return static_cast<int>(saved.table.size());
}

std::vector<BakedSprite> sprites_of(const SavedBake& saved) {
  std::vector<BakedSprite> out;
  out.reserve(saved.table.size());
  for (const SavedRow& row : saved.table) {
    const SpriteRect& r = row.rect;
    const AtlasPage* p = r.page >= 0 && static_cast<std::size_t>(r.page) < saved.pages.size() ? &saved.pages[static_cast<std::size_t>(r.page)] : nullptr;
    if (!p || r.x + r.w > p->width || r.y + r.h > p->height) throw std::range_error("Sprite \"" + row.key + "\" lies outside its page.");
    BakedSprite s;
    s.key = row.key;
    s.w = r.w;
    s.h = r.h;
    s.ax = r.ax;
    s.ay = r.ay;
    s.rgba.resize(static_cast<std::size_t>(r.w) * r.h * 4);
    for (int y = 0; y < r.h; y += 1) std::memcpy(&s.rgba[static_cast<std::size_t>(y) * r.w * 4], &p->rgba[static_cast<std::size_t>((r.y + y) * p->width + r.x) * 4], static_cast<std::size_t>(r.w) * 4);
    if (p->heights) {
      s.heights.emplace(static_cast<std::size_t>(r.w) * r.h * 2, std::uint8_t{0});
      for (int y = 0; y < r.h; y += 1) std::memcpy(&(*s.heights)[static_cast<std::size_t>(y) * r.w * 2], &(*p->heights)[static_cast<std::size_t>((r.y + y) * p->width + r.x) * 2], static_cast<std::size_t>(r.w) * 2);
    }
    out.push_back(std::move(s));
  }
  return out;
}

std::vector<std::pair<std::string, SpriteRect>> rects_of(const SavedBake& saved) {
  std::vector<std::pair<std::string, SpriteRect>> out;
  for (const SavedRow& r : saved.table) out.emplace_back(r.key, r.rect);
  return out;
}

std::vector<std::uint8_t> encode_bake(const SavedBake& saved) {
  const bool heights = !saved.pages.empty() && std::all_of(saved.pages.begin(), saved.pages.end(), [](const AtlasPage& p) { return p.heights.has_value(); });
  std::string head = "{\"format\":";
  json::write_quoted(head, saved.format);
  head += ",\"pages\":[";
  for (std::size_t i = 0; i < saved.pages.size(); i += 1) head += (i ? ",[" : "[") + std::to_string(saved.pages[i].width) + ',' + std::to_string(saved.pages[i].height) + ']';
  head += "],\"table\":[";
  for (std::size_t i = 0; i < saved.table.size(); i += 1) {
    const SavedRow& t = saved.table[i];
    head += i ? ",[" : "[";
    json::write_quoted(head, t.key);
    const SpriteRect& r = t.rect;
    head += ',' + std::to_string(r.page) + ',' + std::to_string(r.x) + ',' + std::to_string(r.y) + ',' + std::to_string(r.w) + ',' + std::to_string(r.h) + ',' + json::number_text(r.ax) + ',' + json::number_text(r.ay) + ']';
  }
  head += ']';
  if (heights) head += ",\"heights\":true";
  head += '}';
  std::vector<std::uint8_t> out{0x4b, 0x42, 0x41, 0x4b};
  const auto n = static_cast<std::uint32_t>(head.size());
  for (int i = 0; i < 4; i += 1) out.push_back(static_cast<std::uint8_t>(n >> (8 * i)));
  out.insert(out.end(), head.begin(), head.end());
  for (const AtlasPage& p : saved.pages) out.insert(out.end(), p.rgba.begin(), p.rgba.end());
  if (heights) for (const AtlasPage& p : saved.pages) out.insert(out.end(), p.heights->begin(), p.heights->end());
  return out;
}

SavedBake decode_bake(std::span<const std::uint8_t> bytes) {
  static constexpr std::uint8_t magic[4] = {0x4b, 0x42, 0x41, 0x4b};
  if (bytes.size() < 8 || std::memcmp(bytes.data(), magic, 4) != 0) throw std::invalid_argument("Not an encoded bake.");
  const std::size_t n = bytes[4] | (bytes[5] << 8) | (bytes[6] << 16) | (static_cast<std::size_t>(bytes[7]) << 24);
  const std::string text(reinterpret_cast<const char*>(bytes.data() + 8), std::min(n, bytes.size() - 8));
  const json::Value head = json::parse(text);
  if (head["format"].as_string() != kBakeFormat) throw std::invalid_argument("Not a bake: format \"" + head["format"].as_string() + "\".");
  SavedBake out;
  out.format = head["format"].as_string();
  std::size_t o = 8 + n;
  const auto cut = [&](std::size_t len) {
    if (o + len > bytes.size()) throw std::range_error("The encoded bake is cut short.");
    std::vector<std::uint8_t> v(bytes.begin() + static_cast<std::ptrdiff_t>(o), bytes.begin() + static_cast<std::ptrdiff_t>(o + len));
    o += len;
    return v;
  };
  for (const json::Value& p : head["pages"].as_array()) {
    AtlasPage page;
    page.width = static_cast<int>(p[0].as_number());
    page.height = static_cast<int>(p[1].as_number());
    page.rgba = cut(static_cast<std::size_t>(page.width) * page.height * 4);
    out.pages.push_back(std::move(page));
  }
  const json::Value* heights = head.find("heights");
  if (heights && heights->as_bool()) for (AtlasPage& p : out.pages) p.heights = cut(static_cast<std::size_t>(p.width) * p.height * 2);
  for (const json::Value& t : head["table"].as_array()) {
    const auto num = [&](std::size_t i) { return t[i].as_number(); };
    out.table.push_back({t[0].as_string(), {static_cast<int>(num(1)), static_cast<int>(num(2)), static_cast<int>(num(3)), static_cast<int>(num(4)), static_cast<int>(num(5)), num(6), num(7)}});
  }
  return out;
}

}  // namespace keel
