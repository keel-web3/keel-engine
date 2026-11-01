// The ops behind bake's indexed sprites, depth, stages, rays, soft bake and sway: vectors/tools/bake-indexed-ops.ts, op for op.
#include <array>
#include <cmath>
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <vector>

#include "keel/bake_indexed.hpp"
#include "keel/dmath.hpp"
#include "keel/json.hpp"
#include "keel/js_math.hpp"
#include "keel/sha256.hpp"
#include "vectors/maths_draw.hpp"
#include "vectors/vectors.hpp"

namespace keel::vectors {
namespace {

using json::Value;

std::string sha_bytes(const void* p, std::size_t n) { return s(sha256_hex(std::span<const std::uint8_t>(static_cast<const std::uint8_t*>(p), n))); }
template <class T>
std::string sha(const std::vector<T>& a) { return sha_bytes(a.data(), a.size() * sizeof(T)); }
template <class C>
void add(std::vector<double>& out, const C& c) { for (const auto x : c) out.push_back(static_cast<double>(x)); }
int drawn(Draw& r, int n) { return static_cast<int>(std::floor(r() * n)); }
V3d v3(Draw& r, double k) {
  const double a = (r() - 0.5) * k, b = (r() - 0.5) * k, c = (r() - 0.5) * k;
  return {a, b, c};
}
V3d vec(const Value& a) { return {a[0].as_number(), a[1].as_number(), a[2].as_number()}; }
double num(const Value& v, std::string_view k, double fallback = 0) {
  const Value* x = v.find(k);
  return x ? x->as_number() : fallback;
}
BakeBox box_of(const Value& b) {
  BakeBox x;
  x.c = vec(b["c"]);
  x.h = vec(b["h"]);
  x.yaw = num(b, "yaw");
  x.mat = static_cast<int>(num(b, "mat"));
  x.lo = num(b, "lo");
  x.skin = num(b, "skin");
  if (const Value* t = b.find("top")) x.top = std::array<double, 2>{(*t)[0].as_number(), (*t)[1].as_number()};
  if (const Value* k = b.find("kind")) x.wedge = k->as_string() == "wedge";
  return x;
}
BakeWorld world_of_json(const std::string& text) {
  const Value w = json::parse(text);
  BakeWorld out;
  if (const Value* a = w.find("boxes")) for (const Value& b : a->as_array()) out.boxes.push_back(box_of(b));
  if (const Value* a = w.find("wedges")) for (const Value& b : a->as_array()) out.wedges.push_back(box_of(b));
  if (const Value* a = w.find("capsules")) for (const Value& c : a->as_array()) { BakeCapsule x; x.a = vec(c["a"]); x.b = vec(c["b"]); x.r = c["r"].as_number(); x.mat = static_cast<int>(num(c, "mat")); out.capsules.push_back(x); }
  return out;
}
std::vector<double> world_nums(const BakeWorld& w) {
  std::vector<double> out;
  const auto boxes = [&](const std::vector<BakeBox>& list) {
    out.push_back(static_cast<double>(list.size()));
    for (const BakeBox& b : list) {
      add(out, b.c); add(out, b.h);
      for (const double x : {b.yaw, static_cast<double>(b.mat), b.lo, b.skin, b.top ? (*b.top)[0] : 9.0, b.top ? (*b.top)[1] : 9.0, b.wedge ? 1.0 : 0.0}) out.push_back(x);
    }
  };
  boxes(w.boxes);
  boxes(w.wedges);
  out.push_back(static_cast<double>(w.capsules.size()));
  for (const BakeCapsule& c : w.capsules) {
    add(out, c.a); add(out, c.b);
    out.push_back(c.r);
    out.push_back(c.mat);
  }
  return out;
}
IndexedDesign design(const std::string& text) {
  auto world = std::make_shared<const BakeWorld>(world_of_json(text));
  const Bounds b = world_bounds(*world);
  IndexedDesign d0;
  d0.spec.key = "thing";
  d0.spec.clips = {{"idle", 2}, {"walk", 3}};
  d0.spec.height = js::max(0.5, b[4]);
  d0.spec.radius = js::max(0.3, js::max(js::max(-b[0], b[3]), js::max(-b[2], b[5])));
  d0.pose = [world](std::string_view clip, int frame) -> std::shared_ptr<const BakeWorld> {
    if (clip == "idle" && frame == 0) return world;
    return std::make_shared<const BakeWorld>(place_world(*world, {0, frame * 0.05, 0}, 0, 1));
  };
  return d0;
}
PixelView view(Draw& r) {
  PixelViewSpec o;
  o.center = v3(r, 20);
  o.yaw = r() * 7;
  o.pitch = 0.2 + r() * 1.2;
  o.pixels_per_metre = 2 + r() * 40;
  o.width = 64 + drawn(r, 400);
  o.height = 64 + drawn(r, 300);
  return pixel_view(o);
}
std::optional<std::string> opt_text(const Value& v, std::string_view k) {
  const Value* x = v.find(k);
  return x ? std::optional<std::string>(x->as_string()) : std::nullopt;
}

}  // namespace

void add_bake_indexed_ops(Table& t) {
  t["indexed.codec"] = [](const Tokens& in) -> Tokens {
    Draw r = drawer(static_cast<std::uint32_t>(u(in[0])));
    std::vector<double> out;
    for (unsigned long long i = 0; i < u(in[1]); i += 1) {
      const double x0 = r() * 5000 - 50;
      Texel e;
      e.slot = drawn(r, 32);
      e.edge = r() < 0.5;
      e.behind = r() < 0.5;
      e.shade = r() * 300 - 20;
      e.u = r() * 300 - 20;
      e.v = r() * 300 - 20;
      const int h = encode_height(x0);
      out.push_back(h);
      out.push_back(decode_height(h));
      out.push_back(decode_height(drawn(r, 3)));
      add(out, encode_texel(e));
      const int a = drawn(r, 256), b = drawn(r, 256), c = drawn(r, 256), f = drawn(r, 256);
      if (const auto x = decode_texel(a, b, c, f)) { for (const double v : {static_cast<double>(x->slot), x->edge ? 1.0 : 0.0, x->behind ? 1.0 : 0.0, x->shade, x->u, x->v}) out.push_back(v); }
      else out.push_back(-1);
    }
    return {sha(out)};
  };
  t["indexed.trim"] = [](const Tokens& in) -> Tokens {
    Draw r = drawer(static_cast<std::uint32_t>(u(in[0])));
    Tokens out;
    for (unsigned long long i = 0; i < u(in[1]); i += 1) {
      const int src_w = 16 + drawn(r, 32), src_h = 16 + drawn(r, 32);
      std::vector<std::uint8_t> src(static_cast<std::size_t>(src_w) * src_h * 4, 0), heights(src.size(), 0);
      const int sx = drawn(r, 8), sy = drawn(r, 8), w = 4 + drawn(r, src_w - 12), h = 4 + drawn(r, src_h - 12), dots = drawn(r, 30);
      const bool top = r() < 0.5, with_h = r() < 0.5;
      const int ox = drawn(r, 30), oy = drawn(r, 30);
      for (int k = 0; k < dots; k += 1) {
        const int x = sx + drawn(r, w), y = sy + drawn(r, h);
        const std::size_t o = static_cast<std::size_t>(y * src_w + x) * 4;
        for (int c = 0; c < 4; c += 1) src[o + static_cast<std::size_t>(c)] = static_cast<std::uint8_t>(drawn(r, 256));
        heights[o] = static_cast<std::uint8_t>(drawn(r, 256));
        heights[o + 1] = static_cast<std::uint8_t>(drawn(r, 256));
      }
      const BakedSprite b = trim_indexed("t", src, src_w, sx, sy, w, h, ox, oy, top, with_h ? std::span<const std::uint8_t>(heights) : std::span<const std::uint8_t>());
      out.push_back(u(static_cast<unsigned long long>(b.w)));
      out.push_back(u(static_cast<unsigned long long>(b.h)));
      out.push_back(d(b.ax));
      out.push_back(d(b.ay));
      out.push_back(sha(b.rgba));
      out.push_back(b.heights ? sha(*b.heights) : s("-"));
    }
    return out;
  };
  t["indexed.slot-world"] = [](const Tokens& in) -> Tokens { return {sha(world_nums(slot_world(world_of_json(s_of(in[0])))))}; };
  t["depth.view"] = [](const Tokens& in) -> Tokens {
    Draw r = drawer(static_cast<std::uint32_t>(u(in[0])));
    std::vector<double> out;
    for (unsigned long long i = 0; i < u(in[1]); i += 1) {
      const PixelView v = view(r);
      const V3d p = v3(r, 40);
      const double row = r() * v.height, y = r() * 6, px = r() * v.width, yaw = r() * 7;
      for (const DepthAxis axis : {DepthAxis::view, DepthAxis::ground}) {
        out.push_back(point_depth(v, p, axis));
        out.push_back(texel_depth(v, p, row, y, axis));
        out.push_back(texel_depth(v, p, row, y, axis, 0.25));
      }
      out.push_back(anchor_b(v, p));
      out.push_back(row_b(v, row));
      add(out, pixel_point(v, px, row, y));
      add(out, anchor_pixel(v, p));
      const V3d lo = v3(r, 4);
      const double hx = lo[0] + r() * 3, hy = lo[1] + r() * 3, hz = lo[2] + r() * 3;
      const Bounds b{lo[0], lo[1], lo[2], hx, hy, hz};
      add(out, placed_bounds(b, p));
      add(out, placed_bounds(b, p, yaw));
      add(out, bounds_rect(v, b));
    }
    return {sha(out)};
  };
  t["depth.pick"] = [](const Tokens& in) -> Tokens {
    Draw r = drawer(static_cast<std::uint32_t>(u(in[0])));
    std::vector<double> out;
    for (unsigned long long i = 0; i < u(in[1]); i += 1) {
      const PixelView v = view(r);
      const int n = 1 + drawn(r, 5);
      std::vector<std::vector<std::uint8_t>> planes;
      planes.reserve(static_cast<std::size_t>(n) * 2);
      std::vector<PickSprite> list;
      for (int k = 0; k < n; k += 1) {
        PickSprite q;
        const int w = 4 + drawn(r, 16), h = 4 + drawn(r, 16);
        const double ax0 = v.center[0] + (r() - 0.5) * 2, az0 = v.center[2] + (r() - 0.5) * 2;
        q.at = {ax0, 0, az0};
        q.w = w;
        q.h = h;
        q.ax = drawn(r, w);
        q.ay = drawn(r, h);
        const bool with_h = r() < 0.5;
        q.indexed = r() < 0.7;
        q.scale = r() < 0.5 ? 1 : 0.5 + r() * 2;
        planes.emplace_back(static_cast<std::size_t>(w) * h * 4);
        for (auto& b : planes.back()) b = static_cast<std::uint8_t>(drawn(r, 256));
        q.rgba = planes.back();
        planes.emplace_back(static_cast<std::size_t>(w) * h * 2);
        for (auto& b : planes.back()) b = static_cast<std::uint8_t>(drawn(r, 16));
        if (with_h) q.heights = planes.back();
        list.push_back(q);
        add(out, sprite_rect(v, q));
      }
      for (int q = 0; q < 30; q += 1) {
        const double px = v.width / 2 + (r() - 0.5) * 60, py = v.height / 2 + (r() - 0.5) * 60;
        const DepthAxis axis = drawn(r, 2) ? DepthAxis::ground : DepthAxis::view;
        const double limit = r() * 4 - 2;
        if (const auto x = sprite_texel_at(v, list[0], std::floor(px), std::floor(py), axis)) { for (const double y : {x->tx, x->ty, x->y, x->depth}) out.push_back(y); }
        else out.push_back(-1);
        out.push_back(pick_sprite(v, list, px, py, axis));
        out.push_back(pick_sprite(v, list, px, py, axis, [&](double x) { return x > limit; }));
      }
    }
    return {sha(out)};
  };
  t["depth.layers"] = [](const Tokens&) -> Tokens {
    const auto test = [](DepthTest x) { return x == DepthTest::less_equal ? "less-equal" : x == DepthTest::greater ? "greater" : "none"; };
    std::string text;
    for (const OcclusionLayer& l : occlusion_layers()) {
      if (!text.empty()) text += ';';
      text += std::string(l.name) + "|" + test(l.test) + "|" + (l.write ? "true" : "false") + "|" + (l.sort == LayerSort::none ? "none" : "back-to-front");
    }
    return {s(text), s(test(layer_of("through").test)), u(overlay_shows(0) ? 1 : 0), u(overlay_shows(0, true) ? 1 : 0), u(overlay_shows(0, false, true) ? 1 : 0), u(overlay_shows(2) ? 1 : 0), s(sprite_depth_glsl())};
  };
  t["stage.world"] = [](const Tokens& in) -> Tokens {
    const BakeWorld w = world_of_json(s_of(in[0]));
    const auto b = world_bounds(w), e = design_bounds(w);
    Tokens out{d(world_floor(w)), sha(std::vector<double>(b.begin(), b.end())), sha(std::vector<double>(e.begin(), e.end()))};
    for (const double c : {-1.0, 0.0, 0.3, 0.8, 5.0}) out.push_back(sha(world_nums(cut_world(w, c))));
    return out;
  };
  t["stage.fall"] = [](const Tokens& in) -> Tokens {
    const Value o = json::parse(s_of(in[1]));
    FallOptions f;
    if (auto x = opt_text(o, "clip")) f.clip = *x;
    f.frames = num(o, "frames", 4);
    f.from = opt_text(o, "from");
    f.side = opt_text(o, "way").value_or("forward") == "side";
    f.lie = num(o, "lie", 1.4);
    const IndexedDesign x = with_fall(design(s_of(in[0])), f);
    const ClipSpec& clip = x.spec.clips.back();
    Tokens out{s(x.spec.key), s(clip.name), u(static_cast<unsigned long long>(clip.frames)), d(x.spec.radius), u(x.spec.clips.size())};
    for (int i = -1; i <= clip.frames; i += 1) out.push_back(sha(world_nums(*x.pose(clip.name, i))));
    out.push_back(sha(world_nums(*x.pose("walk", 1))));
    return out;
  };
  t["stage.stages"] = [](const Tokens& in) -> Tokens {
    const Value o = json::parse(s_of(in[1]));
    StageOptions f;
    if (auto x = opt_text(o, "clip")) f.clip = *x;
    const std::string m = o["mechanic"].as_string();
    f.mechanic = m == "grow" ? BuildMechanic::grow : m == "warp" ? BuildMechanic::warp : BuildMechanic::scaffold;
    f.scaffold = static_cast<int>(o["scaffold"].as_number());
    if (const Value* a = o.find("accent")) f.accent = static_cast<int>(a->as_number());
    f.from = opt_text(o, "from");
    if (const Value* a = o.find("fractions")) { f.fractions.clear(); for (const Value& v : a->as_array()) f.fractions.push_back(v.as_number()); }
    const IndexedDesign x = with_stages(design(s_of(in[0])), f);
    const ClipSpec& clip = x.spec.clips.back();
    Tokens out{s(x.spec.key), s(clip.name), u(static_cast<unsigned long long>(clip.frames)), d(x.spec.radius)};
    for (int i = -1; i <= clip.frames; i += 1) out.push_back(sha(world_nums(*x.pose(clip.name, i))));
    return out;
  };
  t["ray.world"] = [](const Tokens& in) -> Tokens {
    const BakeWorld w = world_of_json(s_of(in[0]));
    Draw r = drawer(static_cast<std::uint32_t>(u(in[1])));
    std::vector<double> out;
    for (unsigned long long i = 0; i < u(in[2]); i += 1) {
      const V3d o = v3(r, 8), a = v3(r, 2);
      double l = dhypot(a[0], a[1], a[2]);
      if (l == 0) l = 1;
      const V3d dir{a[0] / l, a[1] / l, a[2] / l};
      out.push_back(raycast_world(w, o, dir));
      for (const BakeBox& b : w.boxes) out.push_back(ray_box(b, o, dir));
      for (const BakeBox& b : w.wedges) out.push_back(ray_wedge(b, o, dir));
      for (const BakeCapsule& c : w.capsules) out.push_back(ray_capsule(c.a, c.b, c.r, o, dir));
    }
    return {sha(out), sha(world_nums(place_world(w, {1, 2, 3}, 0.7, 1.5))), sha(world_nums(place_world(w, {0, 0, 0})))};
  };
  t["bake.host.soft"] = [](const Tokens& in) -> Tokens {
    const IndexedDesign src = design(s_of(in[0]));
    Draw r = drawer(static_cast<std::uint32_t>(u(in[1])));
    std::string text;
    const auto put = [&](const std::string& x) { if (!text.empty()) text += ' '; text += x; };
    for (unsigned long long i = 0; i < u(in[2]); i += 1) {
      SoftJob job;
      job.key = "k";
      job.clip = r() < 0.5 ? "idle" : "walk";
      job.frame = drawn(r, 2);
      job.angle = r() * 7;
      job.pixels_per_metre = 4 + r() * 16;
      job.pitch = 0.2 + r() * 1.1;
      const BakedSprite b = soft_bake(src, job);
      put(u(static_cast<unsigned long long>(b.w))); put(u(static_cast<unsigned long long>(b.h))); put(d(b.ax)); put(d(b.ay)); put(sha(b.rgba));
      SoftMaskOptions o;
      o.pixels_per_metre = job.pixels_per_metre;
      o.pitch = job.pitch;
      o.direction = drawn(r, 8);
      const SoftMask m = soft_mask(src, job.clip, job.frame, o);
      put(u(static_cast<unsigned long long>(m.w))); put(u(static_cast<unsigned long long>(m.h))); put(d(m.ax)); put(d(m.ay)); put(sha(m.solid)); put(sha(m.slots));
    }
    return {s(sha256_hex(text))};
  };
  t["bake.host.sway"] = [](const Tokens& in) -> Tokens {
    Draw r = drawer(static_cast<std::uint32_t>(u(in[0])));
    std::vector<double> out;
    SwayInstances inst(8);
    for (unsigned long long i = 0; i < u(in[1]); i += 1) {
      SwayLike sw;
      sw.amp = r() * 2;
      sw.hz = r() * 5;
      sw.bend = r() * 5;
      sw.from = r() * 3;
      const double height = r() < 0.05 ? 0 : r() * 90, k = 1 + r() * 40, p = pack_sway(sw, height, k);
      const UnpackedSway x = unpack_sway(p);
      const double t0 = r() * 40, phase = r() * 3, row = r() * 100, gust = r() * 2, lean = r() * 8 - 4;
      for (const double v : {p, x.amp_px, x.from, x.bend, x.hz, sway_signal_of(t0, x.hz, phase), sway_shift_packed(row, height, p, t0, phase), sway_shift_packed(row, height, p, t0, phase, gust, lean)}) out.push_back(v);
      out.push_back(inst.push(row, t0, phase, 1, 2, 3, 4, 5, 6, 7, 8, gust, lean, p, height) ? 1 : 0);
      if (i % 11 == 10) inst.clear();
    }
    return {sha(out), sha(inst.data)};
  };
}

}  // namespace keel::vectors
