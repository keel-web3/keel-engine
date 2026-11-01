// The ops behind packages/level: vectors/tools/level-ops.ts, op for op.
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <span>
#include <string>
#include <vector>

#include "keel/json.hpp"
#include "keel/level.hpp"
#include "keel/sha256.hpp"
#include "vectors/vectors.hpp"

namespace keel::vectors {
namespace {

using namespace keel::level;
using json::Value;

std::string sha_bytes(std::span<const std::uint8_t> a) { return s(sha256_hex(a)); }
std::string digest(const Value& v) {
  const std::string text = json::canonical(json::parse(world::stringify(v)));
  return sha_bytes(std::span<const std::uint8_t>(reinterpret_cast<const std::uint8_t*>(text.data()), text.size()));
}
std::string digest_text(const std::string& text) { return sha_bytes(std::span<const std::uint8_t>(reinterpret_cast<const std::uint8_t*>(text.data()), text.size())); }
Value parsed(const std::string& token) { return json::parse(s_of(token)); }

class Hills : public LevelWorld {
 public:
  std::string key() const override { return "hills"; }
  void fill(terrain::Terrain& t, const std::string&, double sea) override {
    for (int j = 0; j < t.depth; ++j)
      for (int i = 0; i < t.width; ++i) {
        const int h = ((i >> 3) + (j >> 4)) % 4;
        t.set_height(i, j, h);
        t.set_type(i, j, h >= 3 ? "rock" : h == 0 ? "dirt" : "grass");
        if (h < sea) t.set_water(i, j, static_cast<int>(sea));
      }
  }
  std::optional<std::string> type_at(int i, int, int h) override {
    if (i % 2) return h > 2 ? std::optional<std::string>("rock") : std::nullopt;
    return "grass";
  }
  void finish(Level& level) override {
    level.meta.set("finished", true);
    level.markers.push_back({"world-mark", "note", {1, 2, 3}, {}, Value(json::Object{{"a", 1}})});
  }
};

GenerateOptions options_of(const Value& o) {
  GenerateOptions g;
  g.seed = o["seed"].as_string();
  g.width = static_cast<int>(o["width"].as_number());
  g.depth = static_cast<int>(o["depth"].as_number());
  if (const Value* v = o.find("players")) g.players = static_cast<int>(v->as_number());
  if (const Value* v = o.find("teamSize")) g.team_size = static_cast<int>(v->as_number());
  if (const Value* v = o.find("tileSize")) g.tile_size = v->as_number();
  if (const Value* v = o.find("stepHeight")) g.step_height = v->as_number();
  if (const Value* v = o.find("chunk")) g.chunk = static_cast<int>(v->as_number());
  if (const Value* v = o.find("locks")) g.locks = v->as_string();
  else if (const Value* x = o.find("settings")) {
    world::SettingsOptions so;
    if (const Value* p = x->find("project")) so.project = *p;
    if (const Value* p = x->find("scopes"))
      for (const auto& kv : p->as_object()) so.scopes.push_back(kv);
    g.settings = std::make_shared<world::Settings>(std::move(so));
  }
  if (const Value* v = o.find("id")) g.id = v->as_string();
  if (const Value* v = o.find("name")) g.name = v->as_string();
  if (const Value* v = o.find("attempt")) g.attempt = v->as_number();
  if (const Value* v = o.find("world"); v && v->as_bool()) g.world = std::make_shared<Hills>();
  if (const Value* v = o.find("content")) {
    std::vector<std::string> names;
    for (const Value& n : v->as_array()) names.push_back(n.as_string());
    g.content = chain_content({ContentResolver{[names](const std::string&) { return names; }}});
  }
  return g;
}
Value instance_json(const ScatterInstance& p) {
  return Value(json::Object{{"id", p.id}, {"region", p.region}, {"rule", p.rule}, {"pack", p.pack}, {"object", p.object}, {"pos", Value(json::Array{p.pos[0], p.pos[1], p.pos[2]})}, {"yaw", p.yaw}, {"scale", p.scale}});
}
Value instances_json(const std::vector<ScatterInstance>& list) {
  json::Array out;
  for (const ScatterInstance& p : list) out.push_back(instance_json(p));
  return Value(std::move(out));
}
Value finite_or_text(double v) { return std::isinf(v) ? Value("Infinity") : Value(v); }
std::string fairness_text(const Level& level) {
  const FairnessReport r = fairness(level);
  json::Array players;
  for (const PlayerMetrics& m : r.players)
    players.emplace_back(json::Object{{"player", m.player}, {"toNatural", finite_or_text(m.to_natural)}, {"toEnemy", finite_or_text(m.to_enemy)}, {"toMiddle", finite_or_text(m.to_middle)}, {"choke", m.choke}, {"resources", m.resources}, {"height", m.height}});
  json::Object spread;
  const char* names[] = {"toNatural", "toEnemy", "toMiddle", "choke", "resources", "height"};
  for (std::size_t i = 0; i < 6; ++i) spread.emplace_back(names[i], finite_or_text(r.spread[i]));
  return json::canonical(Value(json::Object{{"players", Value(std::move(players))}, {"spread", Value(std::move(spread))}, {"worst", Value(json::Object{{"metric", r.worst_metric}, {"spread", finite_or_text(r.worst_spread)}})},
                                            {"pass", r.pass}, {"tolerance", r.tolerance}, {"connected", r.connected}}));
}
Tokens level_out(const Level& level, const std::vector<std::string>& warnings) {
  const Value doc = level.to_document();
  json::Array list;
  for (const std::string& w : warnings) list.emplace_back(w);
  return {sha_bytes(encode_level(doc)), digest(doc), digest(instances_json(expand_all(level))), s(fairness_text(level)), s(world::stringify(Value(std::move(list))))};
}
Value errors_json(const std::vector<LevelOpError>& list) {
  json::Array out;
  for (const LevelOpError& e : list) out.push_back(error_json(e));
  return Value(std::move(out));
}
Value result_json(const LevelOpResult& r) { return r.ok ? Value(json::Object{{"ok", true}, {"event", change_json(r.event)}}) : Value(json::Object{{"ok", false}, {"error", error_json(r.error)}}); }
template <class T>
Value number_list(const std::vector<T>& v) {
  json::Array out;
  for (const T x : v) out.emplace_back(static_cast<double>(x));
  return Value(std::move(out));
}
terrain::PathGrid grid_of(const Level& l) { return l.path_grid(); }

}  // namespace

void add_level_ops(Table& t) {
  t["level.generate"] = [](const Tokens& in) {
    const Generated r = generate_level(options_of(parsed(in.at(0))));
    return level_out(*r.level, r.warnings);
  };
  t["level.steps"] = [](const Tokens& in) {
    LevelSteps steps(options_of(parsed(in.at(0))));
    std::string names;
    while (!steps.done()) names += (names.empty() ? "" : ",") + steps.next();
    const Generated r = steps.take();
    return Tokens{sha_bytes(encode_level(r.level->to_document())), s(names)};
  };
  t["level.fair"] = [](const Tokens& in) {
    const FairResult r = generate_fair(options_of(parsed(in.at(0))), [](const Level& l) {
      const FairnessReport f = fairness(l);
      return std::pair<bool, double>(f.pass, f.worst_spread);
    }, static_cast<double>(u(std::string_view(in.at(1)))));
    return Tokens{sha_bytes(encode_level(r.generated.level->to_document())), d(r.attempt), u(r.pass ? 1 : 0), d(r.spread)};
  };
  t["level.document"] = [](const Tokens& in) {
    const Generated r = generate_level(options_of(parsed(in.at(0))));
    const Value doc = r.level->to_document();
    const auto bytes = encode_level(doc);
    const auto back = Level::of(decode_level(bytes));
    return Tokens{sha_bytes(encode_level(back->to_document())), sha_bytes(encode_level(doc, codec::HeaderMode::self)), sha_bytes(encode_level(doc, codec::HeaderMode::none)), digest(instances_json(expand_all(*back))), u(static_cast<unsigned long long>(back->version()))};
  };
  t["level.alone"] = [](const Tokens& in) {
    const Generated r = generate_level(options_of(parsed(in.at(0))));
    std::string out;
    for (const ScatterRegion& region : r.level->scatter) out += (out.empty() ? "" : ",") + digest(instances_json(expand_scatter(*r.level, region)));
    return Tokens{s(out)};
  };
  t["level.ops"] = [](const Tokens& in) {
    const Generated g = generate_level(options_of(parsed(in.at(0))));
    Level& level = *g.level;
    const bool atomic = u(std::string_view(in.at(2))) == 1;
    json::Array log;
    level.on_change([&](const LevelChange& c) { log.emplace_back(json::Array{"changed", change_json(c)}); });
    const Value list = parsed(in.at(1));
    for (const Value& c : list.as_array()) {
      const std::string& cmd = c[std::size_t{0}].as_string();
      const Value payload = c.as_array().size() > 1 ? c[1] : Value(nullptr);
      if (cmd == "run") {
        const LevelRunResult r = run_level_ops(level, payload, atomic);
        json::Array events;
        for (const LevelChange& e : r.events) events.push_back(change_json(e));
        log.emplace_back(json::Object{{"ok", r.ok}, {"errors", errors_json(r.errors)}, {"events", Value(std::move(events))}});
      } else if (cmd == "stream") stream_level_ops(level, payload, [&](const LevelOpResult& r) { log.push_back(result_json(r)); });
      else if (cmd == "one") log.push_back(result_json(apply_level_op(level, payload)));
      else if (cmd == "validate") {
        const Validated v = validate_level_ops(payload);
        log.emplace_back(json::Object{{"ok", v.ok}, {"errors", errors_json(v.errors)}});
      } else if (cmd == "style") {
        const Thing* th = level.thing(payload.as_string());
        log.emplace_back(th ? level.style_of(*th) : level.style_of());
      } else if (cmd == "ref") {
        const Thing* th = level.thing(payload.as_string());
        if (!th) log.emplace_back(nullptr);
        else {
          const ContentRef r = level.ref_of(*th);
          log.emplace_back(json::Object{{"pack", r.pack}, {"object", r.object}, {"pins", r.pins}, {"look", r.look}, {"style", r.style}, {"seed", r.seed}});
        }
      } else if (cmd == "blocked") log.emplace_back(digest(number_list(level.blocked())));
      else if (cmd == "mask") log.emplace_back(digest(number_list(clear_mask(level, payload.as_number()))));
      else if (cmd == "grid") {
        const terrain::PathGrid pg = grid_of(level);
        log.emplace_back(digest(Value(json::Array{number_list(pg.cost), number_list(pg.links)})));
      }
    }
    if (const char* path = std::getenv("KEEL_WORLD_DUMP")) {
      std::ofstream file(path, std::ios::app);
      for (const Value& v : log) file << json::canonical(json::parse(world::stringify(v))) << "\n";
    }
    const double version = level.version();
    return Tokens{digest(Value(std::move(log))), sha_bytes(encode_level(level.to_document())), d(version)};
  };
  t["level.reference"] = [](const Tokens&) { return Tokens{digest_text(level_op_reference()), digest(level_ops()), digest(biomes())}; };
  t["level.errors"] = [](const Tokens& in) {
    try {
      Level::of(parsed(in.at(0)));
      return Tokens{s("ok")};
    } catch (const std::exception& e) {
      return Tokens{s(e.what())};
    }
  };
  t["level.poisson"] = [](const Tokens& in) {
    world::NamedStream S(s_of(in.at(0)), s_of(in.at(1)));
    const auto pts = poisson_disk({0, 0, d(std::string_view(in.at(3))), d(std::string_view(in.at(4)))}, d(std::string_view(in.at(2))), S);
    json::Array list;
    for (const auto& p : pts) list.emplace_back(json::Array{p[0], p[1]});
    const auto f = bulk_stream(S);
    f();
    f();
    const double third = f();
    return Tokens{digest(Value(std::move(list))), d(third), u(static_cast<unsigned long long>(S.cursor))};
  };
  t["level.symmetry"] = [](const Tokens& in) {
    const std::string name = s_of(in.at(0));
    const auto n = static_cast<int>(u(std::string_view(in.at(1)))), w = static_cast<int>(u(std::string_view(in.at(2)))), depth = static_cast<int>(u(std::string_view(in.at(3))));
    json::Array list;
    for (const auto& p : symmetric_positions(n, name, w, depth, d(std::string_view(in.at(4))), d(std::string_view(in.at(5))))) list.emplace_back(json::Array{p[0], p[1]});
    std::vector<double> folded;
    for (double j = 0.5; j < depth; j += 3)
      for (double i = 0.5; i < w; i += 3) {
        const auto p = canonical(i, j, w / 2.0, depth / 2.0, name, n);
        folded.push_back(p[0]);
        folded.push_back(p[1]);
      }
    return Tokens{digest(Value(std::move(list))), sha_bytes(std::span<const std::uint8_t>(reinterpret_cast<const std::uint8_t*>(folded.data()), folded.size() * sizeof(double)))};
  };
  t["level.roads"] = [](const Tokens& in) {
    const Generated r = generate_level(options_of(parsed(in.at(0))));
    const Value af = parsed(in.at(1)), bf = parsed(in.at(2));
    const Tile a{static_cast<int>(af[std::size_t{0}].as_number()), static_cast<int>(af[1].as_number())}, b{static_cast<int>(bf[std::size_t{0}].as_number()), static_cast<int>(bf[1].as_number())};
    RoadOptions o;
    o.max_span = static_cast<int>(u(std::string_view(in.at(3))));
    o.water = d(std::string_view(in.at(4)));
    const auto path = road_path(r.level->terrain, a, b, o);
    Value p(nullptr);
    if (path) {
      json::Array list;
      for (const Tile& x : *path) list.emplace_back(json::Array{x[0], x[1]});
      p = Value(std::move(list));
    }
    json::Array net;
    for (const auto& e : road_network({a, b, {10, 3}, {3, 10}, {20, 20}}, 2)) net.emplace_back(json::Array{e[0], e[1]});
    return Tokens{digest(p), digest(Value(std::move(net)))};
  };
  t["level.choose"] = [](const Tokens& in) {
    auto set = std::make_shared<world::Settings>();
    set->lock("scene", "locked", Value(7));
    const Chooser C(s_of(in.at(0)), set, static_cast<double>(u(std::string_view(in.at(1)))));
    const world::Thing thing("lake-0", {"lake"});
    const std::vector<Value> a{"x", "y", "z"}, b{1, 2, 3};
    const std::vector<double> weights{0, 0, 1};
    json::Array out;
    out.push_back(C.choose("a", a));
    out.push_back(C.choose("b", b, thing, std::span<const double>(weights)));
    out.push_back(C.int_("c", 1, 99));
    out.push_back(C.between("d", 0, 1, thing));
    out.push_back(C.chance("e", 0.5));
    out.push_back(C.propose("locked", 3));
    out.push_back(C.propose("free", 3, thing));
    world::NamedStream S = C.stream("s");
    out.emplace_back(S.f());
    out.push_back(set->to_json());
    return Tokens{digest(Value(std::move(out)))};
  };
  t["level.content"] = [](const Tokens& in) {
    const std::string p = s_of(in.at(0));
    const auto text = [](const std::vector<std::string>& list) {
      json::Array a;
      for (const std::string& n : list) a.emplace_back(n);
      return s(world::stringify(Value(std::move(a))));
    };
    return Tokens{text(placeholder_content().list(p)), text(chain_content({placeholder_content(), placeholder_content()}).list(p)), text(content_houses())};
  };
  t["level.empty"] = [](const Tokens& in) {
    const Value o = parsed(in.at(0));
    LevelSpec spec;
    spec.width = static_cast<int>(o["width"].as_number());
    spec.depth = static_cast<int>(o["depth"].as_number());
    Level L(spec);
    return Tokens{sha_bytes(encode_level(L.to_document())), s(L.style_of()), s(L.name)};
  };
}

}  // namespace keel::vectors
