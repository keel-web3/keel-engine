// The ops behind bake's plans, atlases, queue, budget and cache: vectors/tools/bake-store-ops.ts, op for op.
#include <cmath>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

#include "keel/json.hpp"
#include "keel/sha256.hpp"
#include "keel/sprite_store.hpp"
#include "vectors/maths_draw.hpp"
#include "vectors/vectors.hpp"

namespace keel::vectors {
namespace {

using json::Value;

template <class T>
std::string sha(const std::vector<T>& a) {
  return s(sha256_hex(std::span<const std::uint8_t>(reinterpret_cast<const std::uint8_t*>(a.data()), a.size() * sizeof(T))));
}
int drawn(Draw& r, int n) { return static_cast<int>(std::floor(r() * n)); }
std::vector<std::uint8_t> bytes(Draw& r, std::size_t n) {
  std::vector<std::uint8_t> b(n);
  for (auto& x : b) x = static_cast<std::uint8_t>(std::floor(r() * 256));
  return b;
}
BakedSprite sprite(Draw& r, std::string key, bool heights) {
  BakedSprite t;
  t.key = std::move(key);
  t.w = 1 + drawn(r, 24);
  t.h = 1 + drawn(r, 24);
  t.ax = drawn(r, 40) - 8;
  t.ay = drawn(r, 40) - 8;
  t.rgba = bytes(r, static_cast<std::size_t>(t.w) * t.h * 4);
  if (heights) t.heights = bytes(r, static_cast<std::size_t>(t.w) * t.h * 2);
  return t;
}
std::string job_text(const SpriteJob& j) {
  return j.key + "#" + j.design + "#" + j.clip + "#" + std::to_string(j.frame) + "#" + std::to_string(j.direction) + "#" + d(j.angle) + "#" + std::to_string(j.w) + "#" + std::to_string(j.h) + "#" + d(j.pixels_per_metre) + "#" + d(j.pitch) + "#" + j.style;
}
void page_bytes(Tokens& out, const SavedBake& saved) {
  for (const AtlasPage& p : saved.pages) {
    out.push_back(u(static_cast<unsigned long long>(p.width)));
    out.push_back(u(static_cast<unsigned long long>(p.height)));
    out.push_back(sha(p.rgba));
    out.push_back(p.heights ? sha(*p.heights) : s("-"));
  }
}
std::string table_text(const SavedBake& saved) {
  std::string t = "[";
  for (std::size_t i = 0; i < saved.table.size(); i += 1) {
    const SpriteRect& r = saved.table[i].rect;
    t += i ? ",[" : "[";
    json::write_quoted(t, saved.table[i].key);
    t += "," + std::to_string(r.page) + "," + std::to_string(r.x) + "," + std::to_string(r.y) + "," + std::to_string(r.w) + "," + std::to_string(r.h) + "," + json::number_text(r.ax) + "," + json::number_text(r.ay) + "]";
  }
  return t + "]";
}
PackOptions pack_of(const Tokens& t, std::size_t i) { return {static_cast<int>(u(t[i])), static_cast<int>(u(t[i + 1])), u(t[i + 2]) == 1}; }
BakeWorld world_of_json(const Value& w) {
  BakeWorld out;
  const auto v3 = [](const Value& a) { return std::array<double, 3>{a[0].as_number(), a[1].as_number(), a[2].as_number()}; };
  const auto box = [&](const Value& b) { BakeBox x; x.c = v3(b["c"]); x.h = v3(b["h"]); if (const Value* y = b.find("yaw")) x.yaw = y->as_number(); return x; };
  if (const Value* a = w.find("boxes")) for (const Value& b : a->as_array()) out.boxes.push_back(box(b));
  if (const Value* a = w.find("wedges")) for (const Value& b : a->as_array()) out.wedges.push_back(box(b));
  if (const Value* a = w.find("capsules")) for (const Value& c : a->as_array()) out.capsules.push_back({v3(c["a"]), v3(c["b"]), c["r"].as_number(), 0});
  return out;
}

}  // namespace

void add_bake_store_ops(Table& t) {
  t["store.plan"] = [](const Tokens& in) -> Tokens {
    std::vector<DesignSpec> designs;
    const Value list = json::parse(s_of(in[0]));
    for (const Value& v : list.as_array()) {
      DesignSpec x;
      x.key = v["key"].as_string();
      for (const Value& c : v["clips"].as_array()) x.clips.push_back({c["name"].as_string(), static_cast<int>(c["frames"].as_number())});
      x.height = v["height"].as_number();
      x.radius = v["radius"].as_number();
      if (const Value* y = v.find("symmetric")) x.symmetric = y->as_bool();
      designs.push_back(std::move(x));
    }
    const Value o = json::parse(s_of(in[1]));
    BakeOptions b;
    b.pixels_per_metre = o["pixelsPerMetre"].as_number();
    if (const Value* x = o.find("directions")) b.directions = static_cast<int>(x->as_number());
    if (const Value* x = o.find("pitch")) b.pitch = x->as_number();
    if (const Value* x = o.find("style")) b.style = x->as_string();
    const BakePlan p = plan_bake(designs, b);
    std::string jobs, per;
    for (std::size_t i = 0; i < p.sprites.size(); i += 1) jobs += (i ? "\n" : "") + job_text(p.sprites[i]);
    for (std::size_t i = 0; i < p.per_design.size(); i += 1) per += (i ? ";" : "") + p.per_design[i].first + "=" + std::to_string(p.per_design[i].second);
    return {s(jobs), s(per)};
  };
  t["store.box"] = [](const Tokens& in) -> Tokens {
    Draw r = drawer(static_cast<std::uint32_t>(u(in[0])));
    std::vector<double> out;
    for (unsigned long long i = 0; i < u(in[1]); i += 1) {
      const double height = r() * 12, radius = r() * 6, k = 1 + r() * 96, pitch = r() * 1.4;
      const SpriteBox b = sprite_box(height, radius, k, pitch);
      const double yaw = (r() - 0.5) * 20, cam = (r() - 0.5) * 20;
      const int dirs = 1 + drawn(r, 32);
      out.push_back(b.w);
      out.push_back(b.h);
      out.push_back(direction_for(yaw, cam, dirs));
    }
    return {sha(out)};
  };
  t["store.key"] = [](const Tokens& in) -> Tokens {
    return {s(sprite_key(s_of(in[0]), s_of(in[1]), static_cast<int>(u(in[2])), static_cast<int>(u(in[3])), static_cast<int>(u(in[4])), d(in[5]), d(in[6]), s_of(in[7])))};
  };
  t["store.atlas"] = [](const Tokens& in) -> Tokens {
    Draw r = drawer(static_cast<std::uint32_t>(u(in[0])));
    const int spread = static_cast<int>(u(in[5]));
    std::vector<AtlasRect> rects;
    for (unsigned long long i = 0; i < u(in[1]); i += 1) {
      const int w = 1 + drawn(r, spread), h = 1 + drawn(r, spread);
      rects.push_back({w, h});
    }
    const Atlas a = pack_atlas(rects, pack_of(in, 2));
    std::vector<double> places, pages;
    for (const AtlasPlace& p : a.places) { places.push_back(p.page); places.push_back(p.x); places.push_back(p.y); }
    for (const AtlasSize& p : a.pages) { pages.push_back(p.w); pages.push_back(p.h); }
    return {sha(places), sha(pages), d(a.fill)};
  };
  t["store.shelf"] = [](const Tokens& in) -> Tokens {
    Draw r = drawer(static_cast<std::uint32_t>(u(in[0])));
    ShelfAtlas a({static_cast<int>(u(in[2])), static_cast<int>(u(in[3])), static_cast<int>(u(in[4]))});
    std::vector<ShelfRect> held;
    std::vector<double> out;
    for (unsigned long long i = 0; i < u(in[1]); i += 1) {
      const double pick = r();
      const int w = 1 + drawn(r, 60), h = 1 + drawn(r, 60);
      const double at = r();
      if (pick < 0.55) {
        out.push_back(a.fits(w, h) ? 1 : 0);
        if (const auto got = a.alloc(w, h)) {
          held.push_back(*got);
          for (const int x : {got->page, got->x, got->y, got->w, got->h}) out.push_back(x);
        } else {
          out.push_back(-1);
        }
      } else if (!held.empty()) {
        const auto k = static_cast<std::size_t>(std::floor(at * static_cast<double>(held.size())));
        const ShelfRect gone = held[k];
        held.erase(held.begin() + static_cast<std::ptrdiff_t>(k));
        a.free(gone);
      }
      if (pick > 0.995) { a.clear(); held.clear(); }
      out.push_back(a.pages());
      out.push_back(a.bytes());
      out.push_back(a.used());
    }
    return {sha(out)};
  };
  t["store.queue"] = [](const Tokens& in) -> Tokens {
    struct J { std::string key, design; };
    Draw r = drawer(static_cast<std::uint32_t>(u(in[0])));
    BakeQueue<J> q;
    std::string out;
    bool any = false;
    const auto put = [&](const std::string& x) { if (any) out += ';'; out += x; any = true; };
    for (unsigned long long i = 0; i < u(in[1]); i += 1) {
      const double pick = r();
      const std::string design = "d" + std::to_string(drawn(r, 6));
      const int a = drawn(r, 12), n = drawn(r, 5), prio = drawn(r, 7) - 3;
      if (pick < 0.5) {
        std::vector<J> jobs;
        for (int k = 0; k < n; k += 1) jobs.push_back({design + "/" + std::to_string(a + k), design});
        if (a & 1) q.enqueue(std::span<const J>(jobs), prio); else q.enqueue(std::span<const J>(jobs));
      } else if (pick < 0.7) {
        q.prioritise(design, prio);
      } else if (pick < 0.92) {
        std::string keys;
        for (const J& j : q.take(n)) keys += (keys.empty() ? "" : ",") + j.key;
        put(keys);
      } else if (pick < 0.98) {
        const std::string tail = std::to_string(a % 10);
        put("c" + std::to_string(q.clear([&](const J& j) { return j.key.size() >= tail.size() && j.key.compare(j.key.size() - tail.size(), tail.size(), tail) == 0; })));
      } else if (pick < 0.99) {
        put("C" + std::to_string(q.clear()));
      }
      put(std::to_string(q.size()) + "." + std::to_string(q.size(design)) + "." + (q.has(design + "/" + std::to_string(a)) ? "1" : "0"));
    }
    return {s(out)};
  };
  t["store.budget"] = [](const Tokens& in) -> Tokens {
    Draw r = drawer(static_cast<std::uint32_t>(u(in[0])));
    const Value o = json::parse(s_of(in[2]));
    FrameBudgetOptions f;
    if (const Value* x = o.find("frame")) f.frame = x->as_number();
    if (const Value* x = o.find("margin")) f.margin = x->as_number();
    if (const Value* x = o.find("floor")) f.floor = x->as_number();
    if (const Value* x = o.find("ceiling")) f.ceiling = x->as_number();
    if (const Value* x = o.find("loading")) f.loading = x->as_number();
    FrameBudget b(f);
    std::vector<double> out;
    for (unsigned long long i = 0; i < u(in[1]); i += 1) {
      const double pick = r(), ms = (r() - 0.1) * 20;
      if (pick < 0.4) b.work(ms); else if (pick < 0.7) b.spent(ms); else out.push_back(b.slice(pick > 0.95, pick > 0.9 && pick <= 0.95));
      out.push_back(b.cost());
      out.push_back(b.baking());
      out.push_back(b.used());
    }
    return {sha(out), d(b.frame())};
  };
  t["store.camera-size"] = [](const Tokens& in) -> Tokens {
    Draw r = drawer(static_cast<std::uint32_t>(u(in[0])));
    std::vector<double> out;
    for (unsigned long long i = 0; i < u(in[1]); i += 1) {
      const int w = 2 + drawn(r, 200), h = 2 + drawn(r, 200), m = drawn(r, 6);
      const BakeSize z = bake_size(w, h, m);
      out.push_back(z.width);
      out.push_back(z.height);
      out.push_back(bake_distance(0.5 + r() * 200));
    }
    return {sha(out)};
  };
  t["bake.host.camera"] = [](const Tokens& in) -> Tokens {
    Draw r = drawer(static_cast<std::uint32_t>(u(in[0])));
    std::vector<double> out;
    for (unsigned long long i = 0; i < u(in[1]); i += 1) {
      SpriteJob job;
      job.w = 2 + drawn(r, 200);
      job.h = 2 + drawn(r, 200);
      job.pixels_per_metre = 1 + r() * 120;
      job.angle = r() * 7;
      job.pitch = r() * 1.4;
      BakeCameraOptions o;
      o.margin = drawn(r, 6);
      const bool far = r() < 0.5;
      const double distance = 5 + r() * 200;
      const double s0 = r() - 0.5, s1 = r(), s2 = r() - 0.5;
      o.sun = {s0, s1, s2};
      if (far) o.distance = distance;
      const BakeCamera c = bake_camera(job, o);
      out.push_back(c.width);
      out.push_back(c.height);
      for (const double x : c.eye) out.push_back(x);
      for (const double x : c.target) out.push_back(x);
      out.push_back(c.fov);
      for (const double x : c.sun) out.push_back(x);
      out.push_back(c.ox);
      out.push_back(c.oy);
      out.push_back(c.eps);
      out.push_back(c.yaw);
    }
    return {sha(out)};
  };
  t["store.thinned"] = [](const Tokens& in) -> Tokens {
    const BakeWorld w = thinned(world_of_json(json::parse(s_of(in[0]))), d(in[1]));
    const auto list = [](auto append) { std::string x = "["; append(x); return x + "]"; };
    const auto num = [](std::string& x, double v, bool& first) { if (!first) x += ','; first = false; x += json::number_text(v); };
    std::string a = list([&](std::string& x) {
      bool one = true;
      for (const BakeBox& b : w.boxes) { x += one ? "[" : ",["; one = false; bool first = true; for (const double v : b.c) num(x, v, first); for (const double v : b.h) num(x, v, first); num(x, b.yaw, first); x += ']'; }
    });
    std::string e = list([&](std::string& x) {
      bool one = true;
      for (const BakeBox& b : w.wedges) { x += one ? "[" : ",["; one = false; bool first = true; for (const double v : b.c) num(x, v, first); for (const double v : b.h) num(x, v, first); x += ']'; }
    });
    std::string c = list([&](std::string& x) {
      bool one = true;
      for (const BakeCapsule& b : w.capsules) { x += one ? "[" : ",["; one = false; bool first = true; for (const double v : b.a) num(x, v, first); for (const double v : b.b) num(x, v, first); num(x, b.r, first); x += ']'; }
    });
    return {s("[" + a + "," + e + "," + c + "]")};
  };
  t["store.key-colour"] = [](const Tokens& in) -> Tokens {
    std::vector<std::array<int, 3>> c;
    const Value list = json::parse(s_of(in[0]));
    for (const Value& v : list.as_array()) c.push_back({static_cast<int>(v[0].as_number()), static_cast<int>(v[1].as_number()), static_cast<int>(v[2].as_number())});
    return {u(key_colour_for(c))};
  };
  t["store.trim"] = [](const Tokens& in) -> Tokens {
    Draw r = drawer(static_cast<std::uint32_t>(u(in[0])));
    Tokens out;
    for (unsigned long long i = 0; i < u(in[1]); i += 1) {
      const int src_w = 16 + drawn(r, 32), src_h = 16 + drawn(r, 32);
      const std::uint32_t key = 0x102030;
      std::vector<std::uint8_t> src(static_cast<std::size_t>(src_w) * src_h * 4, 0), heights(src.size(), 0);
      for (std::size_t p = 0; p < src.size() / 4; p += 1) { src[p * 4] = 0x10; src[p * 4 + 1] = 0x20; src[p * 4 + 2] = 0x30; }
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
      const BakedSprite b = trim_sprite("t", src, src_w, sx, sy, w, h, key, ox, oy, top, with_h ? std::span<const std::uint8_t>(heights) : std::span<const std::uint8_t>());
      out.push_back(u(static_cast<unsigned long long>(b.w)));
      out.push_back(u(static_cast<unsigned long long>(b.h)));
      out.push_back(d(b.ax));
      out.push_back(d(b.ay));
      out.push_back(sha(b.rgba));
      out.push_back(b.heights ? sha(*b.heights) : s("-"));
    }
    return out;
  };
  t["store.cache"] = [](const Tokens& in) -> Tokens {
    Draw r = drawer(static_cast<std::uint32_t>(u(in[0])));
    const int count = static_cast<int>(u(in[1]));
    const bool with_heights = u(in[2]) == 1;
    const PackOptions pack = pack_of(in, 3);
    SpriteCache cache;
    std::vector<std::string> keys;
    Tokens out;
    for (int i = 0; i < count; i += 1) {
      std::string key = "s" + std::to_string(drawn(r, count));
      cache.add(sprite(r, key, with_heights));
      if (i % 3 == 0) keys.push_back(key);
    }
    out.push_back(u(cache.size()));
    out.push_back(d(cache.bytes()));
    struct J { std::string key; };
    const std::vector<J> jobs{{"s0"}, {"s1"}, {"s1"}, {"s2"}, {"zz"}};
    std::string miss;
    for (const J& j : cache.missing(std::span<const J>(jobs))) miss += (miss.empty() ? "" : ",") + j.key;
    out.push_back(s(miss));
    out.push_back(u(static_cast<unsigned long long>(cache.drop([](const std::string& k) { return !k.empty() && k.back() == '7'; }))));
    out.push_back(u(cache.size()));
    out.push_back(d(cache.bytes()));
    std::vector<std::string> kept;
    for (const std::string& k : keys) if (cache.has(k)) kept.push_back(k);
    const SavedBake saved = cache.save(kept, pack), all = cache.save(pack);
    page_bytes(out, saved);
    page_bytes(out, all);
    out.push_back(s(table_text(saved)));
    out.push_back(d(cache.atlas(kept, pack).fill));
    const std::vector<std::uint8_t> encoded = encode_bake(all);
    const SavedBake back = decode_bake(encoded);
    SpriteCache again;
    const int n = again.load(back);
    out.push_back(sha(encoded));
    out.push_back(u(static_cast<unsigned long long>(n)));
    out.push_back(u(again.size()));
    out.push_back(d(again.bytes()));
    out.push_back(sha(encode_bake(again.save(pack))));
    std::string rects = "[";
    bool first = true;
    for (const auto& [k, v] : rects_of(saved)) {
      rects += first ? "[" : ",[";
      first = false;
      json::write_quoted(rects, k);
      rects += "," + std::to_string(v.page) + "," + std::to_string(v.x) + "," + std::to_string(v.y) + "," + std::to_string(v.w) + "," + std::to_string(v.h) + "," + json::number_text(v.ax) + "," + json::number_text(v.ay) + "]";
    }
    out.push_back(s(rects + "]"));
    for (const BakedSprite& b : sprites_of(saved)) {
      out.push_back(sha(b.rgba));
      out.push_back(b.heights ? sha(*b.heights) : s("-"));
    }
    std::vector<std::shared_ptr<const BakedSprite>> reversed;
    for (BakedSprite& b : sprites_of(all)) reversed.insert(reversed.begin(), std::make_shared<const BakedSprite>(std::move(b)));
    const BakeAtlas a = atlas_of(reversed, pack);
    out.push_back(sha(a.pages.empty() ? std::vector<std::uint8_t>{} : a.pages[0].rgba));
    return out;
  };
  t["store.style-key"] = [](const Tokens& in) -> Tokens {
    const Value o = json::parse(s_of(in[0]));
    BakeStyle b;
    if (const Value* x = o.find("style")) b.style = *x;
    if (const Value* x = o.find("fx")) b.fx = *x;
    if (const Value* x = o.find("sun")) b.sun = {(*x)[0].as_number(), (*x)[1].as_number(), (*x)[2].as_number()};
    if (const Value* x = o.find("compensate")) b.compensate = x->as_bool();
    if (const Value* x = o.find("distance")) b.distance = x->as_number();
    if (const Value* x = o.find("margin")) b.margin = static_cast<int>(x->as_number());
    return {s(bake_style_key(b))};
  };
}

}  // namespace keel::vectors
