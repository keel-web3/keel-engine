// The ops behind bake's sprite stream: vectors/tools/bake-stream-ops.ts, op for op.
#include <cmath>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "keel/bake_stream.hpp"
#include "keel/json.hpp"
#include "keel/sha256.hpp"
#include "vectors/maths_draw.hpp"
#include "vectors/vectors.hpp"

namespace keel::vectors {
namespace {

int drawn(Draw& r, int n) { return static_cast<int>(std::floor(r() * n)); }
template <class T>
std::string sha(const std::vector<T>& a) { return s(sha256_hex(std::span<const std::uint8_t>(reinterpret_cast<const std::uint8_t*>(a.data()), a.size() * sizeof(T)))); }
std::string join(const std::vector<std::string>& a, const char* sep) {
  std::string o;
  for (std::size_t i = 0; i < a.size(); i += 1) {
    if (i) o += sep;
    o += a[i];
  }
  return o;
}
std::string num(double x) { return json::number_text(x); }
std::string itext(long long x) { return std::to_string(x); }

StreamDesign design(Draw& r, int i) {
  StreamDesign x;
  const int n = 1 + drawn(r, 3);
  x.spec.key = "d" + std::to_string(i);
  for (int c = 0; c < n; c += 1) {
    const int frames = 1 + drawn(r, 5);
    x.spec.clips.push_back({"c" + std::to_string(c), frames, false});
  }
  x.spec.height = 0.5 + r() * 2.5;
  x.spec.radius = 0.2 + r() * 0.8;
  x.spec.symmetric = r() < 0.3;
  const int t = drawn(r, 5);
  const double w = r();
  const bool has_w = r() < 0.5, has_up = r() < 0.3;
  const double up = 1 + r() * 3;
  const bool has_max = r() < 0.3;
  const double max = 6 + r() * 30;
  const bool has_hints = r() < 0.5, player = r() < 0.2;
  const int count = 1 + drawn(r, 3);
  static const char* kinds[4] = {"entity", "attribute", "prop", "ambient"};
  const int kind = drawn(r, 4);
  if (t < 3) x.tier = static_cast<BakeTier>(t);
  if (has_w) x.weight = w;
  if (has_up) x.upscale = up;
  if (has_max) x.max_scale = max;
  if (has_hints) {
    x.has_hints = true;
    x.hints.player = player;
    x.hints.count = count;
    x.hints.kind = kinds[kind];
  }
  return x;
}

}  // namespace

void add_bake_stream_ops(Table& t) {
  t["stream.tier"] = [](const Tokens& in) -> Tokens {
    Draw r = drawer(static_cast<std::uint32_t>(u(in[0])));
    std::vector<std::string> out;
    for (unsigned long long i = 0; i < u(in[1]); i += 1) {
      const StreamDesign x = design(r, static_cast<int>(i));
      const int mode = drawn(r, 4);
      const double value = r() * 3 - 1;
      const BakeTier name = static_cast<BakeTier>(drawn(r, 3));
      const bool nan = r() < 0.2;
      TierSettings st;
      st.get = [&](std::string_view k, std::string_view, std::span<const std::string>) -> TierSetting {
        if (k == "bake.tier") return mode == 3 ? std::string("nope") : std::string(bake_tier_name(name));
        return nan ? std::nan("") : value;
      };
      if (mode == 2) st.locked = [](std::string_view, std::string_view, std::span<const std::string>) { return true; };
      const ResolvedTier q = infer_tier(x, mode == 0 ? nullptr : &st);
      out.push_back(std::string(bake_tier_name(q.tier)));
      out.push_back(d(q.weight));
      out.push_back(q.from == TierFrom::design ? "design" : q.from == TierFrom::settings ? "settings" : "inferred");
    }
    return {s(sha256_hex(join(out, " ")))};
  };
  t["stream.play"] = [](const Tokens& in) -> Tokens {
    Draw r = drawer(static_cast<std::uint32_t>(u(in[0])));
    const int n = 3 + drawn(r, 6);
    SpriteStreamOptions o;
    for (int i = 0; i < n; i += 1) o.designs.push_back(design(r, i));
    const std::vector<double> ladder{8, 12, 16, 24, 32};
    std::vector<std::string> log;
    o.ladder = ladder;
    o.directions = r() < 0.5 ? 8 : 4;
    o.style = [](const DesignSpec& spec, double k) { return spec.key + ":" + num(k); };
    o.memory = static_cast<double>(u(in[2]));
    o.page_size = static_cast<int>(u(in[3]));
    o.on_pages = [&](int a, int b) { log.push_back("p" + itext(a) + "," + itext(b)); };
    o.on_write = [&](const ShelfRect& q, std::span<const std::uint8_t>, const std::vector<std::uint8_t>* heights) { log.push_back("w" + itext(q.page) + "," + itext(q.x) + "," + itext(q.y) + "," + itext(q.w) + "," + itext(q.h) + "," + (heights ? "1" : "0")); };
    SpriteStream stream(o);
    double now = 0;
    stream.set_scale(ladder[static_cast<std::size_t>(drawn(r, 5))], now);
    const auto push = [&] {
      const StreamStats q = stream.stats();
      std::vector<std::string> baked;
      for (const auto& [k, v] : q.baked) baked.push_back(num(k) + "=" + itext(v));
      log.push_back(join({d(q.view), d(q.target), d(q.pending), u(q.slots), join(baked, ","), u(q.in_flight), u(q.queued), u(q.visible_missing), u(q.pages), d(q.bytes), d(q.used), u(q.evictions), u(q.full ? 1 : 0), u(q.preload.done), u(q.preload.total), u(stream.backlog()), u(stream.missing_visible())}, " "));
      log.push_back(sha(stream.lut));
      log.push_back(sha(stream.exact));
    };
    for (unsigned long long i = 0; i < u(in[1]); i += 1) {
      now += 16 + r() * 60;
      if (r() < 0.08) stream.set_scale(ladder[static_cast<std::size_t>(drawn(r, 5))], now);
      stream.begin(now);
      const int marks = drawn(r, 12);
      for (int k = 0; k < marks; k += 1) {
        const int q = drawn(r, stream.slots());
        stream.seen[static_cast<std::size_t>(q)] = stream.stamp();
        const int q2 = drawn(r, stream.slots());
        stream.near[static_cast<std::size_t>(q2)] = stream.stamp();
      }
      stream.update(now);
      if (r() < 0.05) {
        const int m = drawn(r, 3);
        const bool f = r() < 0.5, vis = r() < 0.5, ne = r() < 0.5, vc = r() < 0.5, cl = r() < 0.5;
        PreloadSpec p;
        p.full = m == 0 ? std::vector<BakeTier>{} : m == 1 ? std::vector<BakeTier>{BakeTier::main} : std::vector<BakeTier>{BakeTier::main, BakeTier::foreground};
        p.visible_designs = vis;
        p.all_frames = f;
        p.neighbours = ne;
        p.visible_clips = vc;
        if (cl) p.clips = std::vector<std::string>{"c1"};
        log.push_back(u(stream.preload(p)));
      }
      const std::optional<int> mr = r() < 0.3 ? std::optional<int>(8) : std::nullopt;
      const int wait = drawn(r, 7);
      const std::vector<StreamJob> jobs = stream.take(wait, mr);
      log.push_back(u(stream.waiting(mr)));
      for (const StreamJob& j : jobs) {
        log.push_back(join({j.key, j.design, j.clip, itext(j.frame), itext(j.direction), d(j.angle), itext(j.w), itext(j.h), d(j.pixels_per_metre), j.style, itext(j.slot), itext(j.rank), stream.wanted(j) ? "1" : "0"}, "|"));
        const double a = r();
        if (a < 0.1) {
          stream.cancel(j);
          continue;
        }
        BakedSprite sprite;
        sprite.key = j.key;
        sprite.w = 3 + drawn(r, 40);
        sprite.h = 3 + drawn(r, 40);
        sprite.ax = r() * sprite.w;
        sprite.ay = r() * sprite.h;
        if (r() < 0.3) sprite.heights = std::vector<std::uint8_t>{};
        log.push_back(u(stream.put(j, sprite) ? 1 : 0));
      }
      if (i % 7 == 0) {
        log.push_back(u(stream.resolve() ? 1 : 0));
        push();
      }
      if (i % 13 == 0) {
        const int q = drawn(r, stream.slots());
        const double k = ladder[static_cast<std::size_t>(drawn(r, 5))];
        log.push_back(u(stream.has(q, k) ? 1 : 0));
      }
    }
    push();
    for (int i = 0; i < n; i += 1) log.push_back(join({itext(stream.base[static_cast<std::size_t>(i)]), itext(stream.clip_base(i, 0)), itext(stream.directions(i)), itext(stream.slot_of(i, 0, 0, 0)), std::string(bake_tier_name(stream.tier_of(i).tier))}, "|"));
    return {s(sha256_hex(join(log, "\n")))};
  };
  t["stream.ladder"] = [](const Tokens& in) -> Tokens {
    const json::Value list = json::parse(s_of(in[0]));
    SpriteStreamOptions o;
    for (const json::Value& v : list.as_array()) o.ladder.push_back(v.as_number());
    try {
      SpriteStream stream(o);
      return {u(1)};
    } catch (const std::range_error&) {
      return {u(0)};
    }
  };
}

}  // namespace keel::vectors
