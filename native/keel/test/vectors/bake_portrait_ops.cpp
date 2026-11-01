// The ops behind bake's shapes (what needs no rig) and portraits: vectors/tools/bake-portrait-ops.ts, op for op.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <vector>

#include "keel/bake_portrait.hpp"
#include "keel/bake_shapes.hpp"
#include "keel/json.hpp"
#include "keel/sha256.hpp"
#include "vectors/maths_draw.hpp"
#include "vectors/vectors.hpp"

namespace keel::vectors {
namespace {

int drawn(Draw& r, int n) { return static_cast<int>(std::floor(r() * n)); }
template <class T>
std::string sha(const std::vector<T>& a) { return s(sha256_hex(std::span<const std::uint8_t>(reinterpret_cast<const std::uint8_t*>(a.data()), a.size() * sizeof(T)))); }
std::string hash(const std::vector<std::string>& a) {
  std::string o;
  for (std::size_t i = 0; i < a.size(); i += 1) {
    if (i) o += ' ';
    o += a[i];
  }
  return s(sha256_hex(o));
}
template <class C>
void add(std::vector<double>& out, const C& c) { for (const auto x : c) out.push_back(static_cast<double>(x)); }
std::string join_nums(std::span<const int> a) {
  std::string o;
  for (std::size_t i = 0; i < a.size(); i += 1) {
    if (i) o += ',';
    o += std::to_string(a[i]);
  }
  return o;
}
std::string num(double x) { return json::number_text(x); }

PortraitTextures tex(Draw& r) {
  PortraitTextures t;
  t.looks.assign(4096 * 4, 0);
  t.paints.assign(16 * 8, 0);
  t.palette.assign(256 * 4, 0);
  t.look_w = 4096;
  for (std::size_t i = 0; i < 64; i += 1) {
    const bool empty = r() < 0.1;
    const int p = 1 + drawn(r, 16);
    t.looks[i] = empty ? 0 : static_cast<std::uint32_t>(p);
  }
  for (std::size_t p = 0; p < 16; p += 1) {
    const int base = drawn(r, 200), len = 1 + drawn(r, 8), fin = drawn(r, 5), kind = drawn(r, 8), freq = drawn(r, 16), ang = drawn(r, 16), width = drawn(r, 16), shift = drawn(r, 16), base2 = drawn(r, 200), len2 = drawn(r, 3) * 2;
    t.paints[p * 8] = static_cast<std::uint32_t>(base);
    t.paints[p * 8 + 1] = static_cast<std::uint32_t>(len | (fin << 8));
    t.paints[p * 8 + 2] = static_cast<std::uint32_t>(kind | (freq << 4) | (ang << 8) | (width << 12));
    t.paints[p * 8 + 3] = static_cast<std::uint32_t>(shift);
    t.paints[p * 8 + 4] = static_cast<std::uint32_t>(base2);
    t.paints[p * 8 + 5] = static_cast<std::uint32_t>(len2);
  }
  for (auto& b : t.palette) b = static_cast<std::uint8_t>(drawn(r, 256));
  return t;
}
PortraitSprite sprite(Draw& r, int w, int h, bool plain) {
  PortraitSprite o{w, h, std::vector<std::uint8_t>(static_cast<std::size_t>(w) * h * 4, 0)};
  const int cx = w / 2 + drawn(r, 5) - 2, top = 2 + drawn(r, 6), hw = 4 + drawn(r, 8), hh = 5 + drawn(r, 8);
  const bool snout = r() < 0.5;
  const int eyes = drawn(r, 4);
  const bool worn = r() < 0.3;
  for (int y = 0; y < h; y += 1) for (int x = 0; x < w; x += 1) {
    const int g = drawn(r, 256), b = drawn(r, 256), a = drawn(r, 256);
    const bool edge = r() < 0.1;
    int slot = -1;
    const int dx = std::abs(x - cx), dy = y - top;
    if (dy >= 0 && dy < hh && dx < hw) {
      slot = 0;
      if (snout && dy >= hh - 3 && dx < 4) slot = 1;
      if (eyes > 0 && dy == 2 && (dx == 2 || (eyes > 1 && dx == 3) || (eyes > 2 && dx == 4))) slot = 3;
      if (worn && dy < 3) slot = 30;
    } else if (y >= top + hh && dx < hw + 6 && y < h - 2) slot = 8 + (y % 3);
    const std::size_t i = static_cast<std::size_t>(y * w + x) * 4;
    if (plain) {
      o.rgba[i] = static_cast<std::uint8_t>(g);
      o.rgba[i + 1] = static_cast<std::uint8_t>(b);
      o.rgba[i + 2] = static_cast<std::uint8_t>(a);
      o.rgba[i + 3] = slot >= 0 ? 255 : 0;
      continue;
    }
    if (slot < 0) continue;
    o.rgba[i] = static_cast<std::uint8_t>((slot + 1) | (edge ? 128 : 0));
    o.rgba[i + 1] = static_cast<std::uint8_t>(g);
    o.rgba[i + 2] = static_cast<std::uint8_t>(b);
    o.rgba[i + 3] = static_cast<std::uint8_t>(a);
  }
  return o;
}
PortraitSubject subject(Draw& r, int i) {
  PortraitSubject o;
  o.kind = static_cast<PortraitKind>(drawn(r, 3));
  const int frames = 1 + drawn(r, 6);
  o.spec.symmetric = r() < 0.2;
  o.spec.height = 0.6 + r() * 3;
  o.spec.radius = 0.2 + r() * 1.5;
  const bool has_head = r() < 0.6;
  const double head = 0.1 + r() * 0.3;
  o.hero = r() < 0.3;
  o.quadruped = r() < 0.3;
  const bool stage = r() < 0.4;
  const int sf = 1 + drawn(r, 3);
  o.spec.key = "s\xc3\xa9" + std::to_string(i);
  o.spec.clips = {{"idle", frames, false}, {"walk", 2, false}, {"up", sf, false}};
  if (has_head) o.head = PortraitHead{{0, 1, 0}, head};
  if (stage) o.stage = "up";
  return o;
}

}  // namespace

void add_bake_portrait_ops(Table& t) {
  t["shape.slots"] = [](const Tokens& in) -> Tokens {
    std::string slots, roles, mats;
    for (const std::string_view x : body_slots) slots += (slots.empty() ? "" : ",") + std::string(x);
    for (const std::string_view x : worn_roles) roles += (roles.empty() ? "" : ",") + std::string(x);
    for (const auto& [k, v] : entity_materials()) mats += (mats.empty() ? "" : ",") + k + "=" + std::to_string(v);
    Tokens out{u(worn_slot), s(slots), s(roles), s(mats)};
    const json::Value list = json::parse(s_of(in[0]));
    for (const json::Value& p : list.as_array()) {
      out.push_back(u(static_cast<unsigned long long>(slot_of_part(p.as_string()))));
      out.push_back(u(static_cast<unsigned long long>(worn_slot_of(p.as_string()))));
      out.push_back(u(static_cast<unsigned long long>(slot_of_role(p.as_string()))));
    }
    const auto cl = [](const std::vector<ClipSpec>& c) {
      std::string o;
      for (const ClipSpec& x : c) o += (o.empty() ? "" : ",") + x.name + ":" + std::to_string(x.frames);
      return o;
    };
    out.push_back(s(cl(humanoid_bake_clips())));
    out.push_back(s(cl(quadruped_bake_clips())));
    out.push_back(s(cl(action_bake_clips(false))));
    out.push_back(s(cl(action_bake_clips(true))));
    return out;
  };
  t["shape.hash"] = [](const Tokens& in) -> Tokens { return {s(content_hash(s_of(in[0])))}; };
  t["shape.maths"] = [](const Tokens& in) -> Tokens {
    Draw r = drawer(static_cast<std::uint32_t>(u(in[0])));
    std::vector<double> out;
    for (unsigned long long i = 0; i < u(in[1]); i += 1) {
      ClipInfo c;
      c.frames = 1 + drawn(r, 12);
      c.cycle = r() < 0.4 ? 0 : r() * 4;
      c.period = 0.2 + r() * 5;
      const double dist = r() * 100, time = r() * 100;
      out.push_back(frame_of(c, dist, time));
      const int dirs = 1 + drawn(r, 16), dir = drawn(r, dirs);
      const double pitch = r() * 1.5;
      const DirectionAxes a = direction_axes(dir, dirs, pitch);
      add(out, a.right);
      add(out, a.up);
      add(out, a.forward);
    }
    return {sha(out)};
  };
  t["shape.socket"] = [](const Tokens& in) -> Tokens {
    Draw r = drawer(static_cast<std::uint32_t>(u(in[0])));
    std::vector<std::string> out;
    for (unsigned long long i = 0; i < u(in[1]); i += 1) {
      SocketShape q;
      q.name = "head";
      const double s0 = r() < 0.1 ? 0 : r() * 2, s1 = r() * 2, s2 = r() * 2;
      q.size = {s0, s1, s2};
      const double a0 = r() - 0.5, a1 = r() - 0.5, a2 = r() - 0.5;
      q.at = {a0, a1, a2};
      if (r() < 0.05) q.out = {0, 0, 0};
      else {
        const double o0 = r() - 0.5, o1 = r() - 0.5, o2 = r() - 0.5;
        q.out = {o0, o1, o2};
      }
      const SocketClass c = socket_class(q, "humanoid");
      out.push_back(s(c.key));
      for (const double x : c.size) out.push_back(d(x));
    }
    return {hash(out)};
  };
  t["shape.attribute"] = [](const Tokens& in) -> Tokens {
    Draw r = drawer(static_cast<std::uint32_t>(u(in[0])));
    std::vector<std::string> out;
    static const char* roles[5] = {"primary", "metal", "trim", "dark", "glow"};
    for (unsigned long long i = 0; i < u(in[1]); i += 1) {
      AttributePieces p;
      const int nc = drawn(r, 4), nb = drawn(r, 3);
      for (int k = 0; k < nc; k += 1) {
        AttributeCapsule c;
        for (auto& x : c.a) x = r() - 0.5;
        for (auto& x : c.b) x = r() - 0.5;
        c.r = r() * 0.3;
        const bool has_role = r() < 0.7;
        const char* role = roles[drawn(r, 5)];
        if (has_role) c.role = role;
        p.capsules.push_back(c);
      }
      for (int k = 0; k < nb; k += 1) {
        AttributeBox b;
        for (auto& x : b.c) x = r() - 0.5;
        for (auto& x : b.h) x = r() * 0.3;
        const bool has_yaw = r() < 0.5;
        const double yaw = r() * 3;
        if (has_yaw) b.yaw = yaw;
        b.role = roles[drawn(r, 5)];
        p.boxes.push_back(b);
      }
      const AttributeShapeDesign a = attribute_shape("hat" + std::to_string(i), "head", p);
      std::vector<double> nums;
      for (const BakeCapsule& c : a.world->capsules) {
        add(nums, c.a);
        add(nums, c.b);
        nums.push_back(c.r);
        nums.push_back(c.mat);
      }
      for (const BakeBox& b : a.world->boxes) {
        add(nums, b.c);
        add(nums, b.h);
        nums.push_back(b.yaw);
        nums.push_back(b.mat);
      }
      std::string list;
      for (const std::string& x : a.roles) list += (list.empty() ? "" : ",") + x;
      out.push_back(s(a.spec.key));
      out.push_back(d(a.lift));
      out.push_back(d(a.spec.height));
      out.push_back(d(a.spec.radius));
      out.push_back(s(list));
      out.push_back(sha(nums));
    }
    return {hash(out)};
  };
  t["bake.host.entity-palette"] = [](const Tokens& in) -> Tokens {
    Draw r = drawer(static_cast<std::uint32_t>(u(in[0])));
    std::vector<double> out;
    std::string ramps;
    for (unsigned long long i = 0; i < u(in[1]); i += 1) {
      const auto c = [&]() -> Oklch {
        const double L = r(), C = r() * 0.3, h = r() * 360;
        return {L, C, h};
      };
      EntityColours e;
      e.dark = c(); e.fur = c(); e.fur_alt = c(); e.cloth = c(); e.cloth_alt = c(); e.accent = c(); e.blush = c(); e.hair = c();
      const int n = 2 + drawn(r, 6);
      const EntityPalette p = entity_palette(e, n);
      for (const RGB& x : p.palette.colours) add(out, x);
      std::string a;
      for (const auto& [k, v] : p.palette.ramps) a += (a.empty() ? "" : ",") + k + std::to_string(v[0]) + "." + std::to_string(v[1]);
      std::string b;
      for (const BakeMaterial& m : p.materials) b += (b.empty() ? "" : ",") + m.ramp + (m.light ? num(*m.light) : "");
      ramps += a + b;
    }
    return {sha(out), s(ramps)};
  };
  t["bake.host.portrait-paint"] = [](const Tokens& in) -> Tokens {
    Draw r = drawer(static_cast<std::uint32_t>(u(in[0])));
    std::vector<std::string> out;
    for (unsigned long long i = 0; i < u(in[1]); i += 1) {
      const PortraitTextures table = tex(r);
      const int w = 8 + drawn(r, 60), h = 8 + drawn(r, 60);
      const bool plain = r() < 0.2;
      const PortraitSprite sp = sprite(r, w, h, plain);
      PaintOptions o;
      o.outline = drawn(r, 3);
      o.dither = r();
      o.ox = drawn(r, 9);
      o.oy = drawn(r, 9);
      std::vector<std::uint8_t> fin(static_cast<std::size_t>(w) * h);
      o.finishes = fin;
      const auto pic = paint_indexed(sp, plain ? -1 : 0, table, o);
      out.push_back(sha(pic));
      out.push_back(sha(fin));
    }
    return {hash(out)};
  };
  t["bake.host.portrait-plan"] = [](const Tokens& in) -> Tokens {
    Draw r = drawer(static_cast<std::uint32_t>(u(in[0])));
    std::vector<std::string> out;
    for (unsigned long long i = 0; i < u(in[1]); i += 1) {
      const PortraitSubject su = subject(r, static_cast<int>(i));
      const PortraitPlan p = portrait_plan(su);
      for (const std::string& x : {d(p.k), d(p.pitch), u(static_cast<unsigned long long>(p.dirs)), s(join_nums(p.views)), s(p.clip), s(join_nums(p.frames))}) out.push_back(x);
      for (const SpriteJob& j : p.jobs) for (const std::string& x : {s(j.key), d(j.angle), u(static_cast<unsigned long long>(j.w)), u(static_cast<unsigned long long>(j.h)), u(static_cast<unsigned long long>(j.frame)), u(static_cast<unsigned long long>(j.direction))}) out.push_back(x);
    }
    return {hash(out)};
  };
  t["bake.host.portrait"] = [](const Tokens& in) -> Tokens {
    Draw r = drawer(static_cast<std::uint32_t>(u(in[0])));
    const PortraitTextures table = tex(r);
    const int W = static_cast<int>(u(in[1])), H = static_cast<int>(u(in[2]));
    Portraits P([table] { return table; }, W, H);
    std::vector<std::string> out;
    std::vector<std::uint32_t> previous;
    for (int i = 0; i < 8; i += 1) {
      const PortraitSubject su = subject(r, i);
      out.push_back(u(P.ready(su) ? 1 : 0));
      out.push_back(u(P.sheet(su, 0) ? 1 : 0));
      const std::vector<SpriteJob> jobs = P.need(su);
      const std::size_t again = P.need(su).size();
      P.forget(su);
      const std::size_t back = P.need(su).size();
      out.push_back(u(jobs.size()));
      out.push_back(u(again));
      out.push_back(u(back));
      out.push_back(u(P.offer("other", {1, 1, std::vector<std::uint8_t>(4)}) ? 1 : 0));
      const bool plain = su.kind == PortraitKind::prop;
      for (const SpriteJob& j : jobs) {
        const int sw = 24 + drawn(r, 90), sh = 24 + drawn(r, 90);
        P.offer(j.key, sprite(r, sw, sh, plain));
      }
      const int look = plain ? -1 : 0;
      const auto sheet = P.sheet(su, look);
      out.push_back(u(P.sheet(su, look) == sheet ? 1 : 0));
      out.push_back(s(sheet->key));
      for (const std::uint32_t x : {sheet->dark, sheet->light, sheet->mean, sheet->seed}) out.push_back(u(x));
      out.push_back(u(sheet->stages.size()));
      out.push_back(sha(portrait_mask(*sheet)));
      for (const PortraitView& v : sheet->views) {
        for (const auto& q : v.frames) out.push_back(sha(q));
        for (const auto& q : v.closed) out.push_back(sha(q));
        for (const auto* a : {&v.eyes, &v.mouth, &v.lights, &v.metal, &v.visor, &v.vents, &v.body}) out.push_back(sha(*a));
      }
      for (const auto& st : sheet->stages) out.push_back(sha(st));
      std::vector<std::uint32_t> px(static_cast<std::size_t>(W) * H);
      for (int f = 0; f < 40; f += 1) {
        PortraitState st;
        st.t = r() * 30;
        st.seed = drawn(r, 1000);
        const bool has_talk = r() < 0.5;
        const double talk = r() * 1.2 - 0.2;
        const bool has_for = r() < 0.3;
        const double talk_for = 0.2 + r();
        st.hp01 = r() < 0.3 ? 1 : r();
        st.flash = r() < 0.7 ? 0 : r();
        const int t0 = drawn(r, 256), t1 = drawn(r, 256), t2 = drawn(r, 256);
        st.team = {static_cast<double>(t0), static_cast<double>(t1), static_cast<double>(t2)};
        st.working = r() < 0.5;
        if (r() < 0.5) st.stage = drawn(r, 5) - 1;
        if (has_talk) st.talk = talk;
        if (has_for) st.talk_for = talk_for;
        draw_portrait(*sheet, st, px);
        out.push_back(sha(px));
        if (!previous.empty() && f % 13 == 0) {
          const int shift = drawn(r, 3);
          const auto mask = portrait_mask(*sheet);
          out.push_back(d(portrait_distance(px, previous, std::nullopt, shift, W)));
          out.push_back(d(portrait_distance(px, previous, PortraitMasks{mask, mask}, shift, W)));
        }
        previous = px;
      }
    }
    return {hash(out), s(join_nums(head_slots()))};
  };
  t["bake.host.head-of"] = [](const Tokens& in) -> Tokens {
    Draw r = drawer(static_cast<std::uint32_t>(u(in[0])));
    std::vector<double> out;
    for (unsigned long long i = 0; i < u(in[1]); i += 1) {
      const int n = drawn(r, 6);
      std::vector<BakeCapsule> caps;
      for (int k = 0; k < n; k += 1) {
        BakeCapsule c;
        for (auto& x : c.a) x = r();
        for (auto& x : c.b) x = r();
        c.r = r() * 0.2;
        c.mat = drawn(r, 32);
        caps.push_back(c);
      }
      if (const auto h = head_of(caps)) {
        add(out, h->c);
        out.push_back(h->r);
      } else out.push_back(-1);
    }
    return {sha(out)};
  };
}

}  // namespace keel::vectors
