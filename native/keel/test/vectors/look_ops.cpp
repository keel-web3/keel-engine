// The ops behind the looks and sprites suites: vectors/tools/look-ops.ts, op for op.
#include <cstdint>
#include <span>
#include <stdexcept>

#include "keel/codec.hpp"
#include "keel/dither.hpp"
#include "keel/json.hpp"
#include "keel/look_table.hpp"
#include "keel/sha256.hpp"
#include "keel/specimen.hpp"
#include "keel/specimen_read.hpp"
#include "keel/sprite.hpp"
#include "vectors/vectors.hpp"

namespace keel::vectors {
namespace {

using json::Value;

template <class T>
std::string sha(const std::vector<T>& a) {
  return s(sha256_hex(std::span<const std::uint8_t>(reinterpret_cast<const std::uint8_t*>(a.data()), a.size() * sizeof(T))));
}
Value parsed(const std::string& token) { return json::parse(s_of(token)); }
double num(const Value& v, std::string_view key, double fallback) {
  const Value* f = v.find(key);
  return f && !f->is_null() ? f->as_number() : fallback;
}
template <class T>
T must(std::optional<T> v, const std::string& what) {
  if (!v) throw std::runtime_error("no such name: " + what);
  return *v;
}

RoleLook role_of(const Value& v) {
  RoleLook r;
  r.hue = v["hue"].as_number();
  r.chroma = v["chroma"].as_number();
  r.light = v["light"].as_number();
  r.span = v["span"].as_number();
  r.finish = must(look_finish_named(v["finish"].as_string()), "finish");
  const Value& p = v["pattern"];
  r.pattern = {must(pattern_named(p["kind"].as_string()), "pattern"), p["freq"].as_number(), p["angle"].as_number(), p["width"].as_number(), p["shift"].as_number()};
  return r;
}

std::optional<SlotPaint> slot_of(const Value& v) {
  if (v.is_null()) return std::nullopt;
  SlotPaint p;
  p.look = role_of(v["look"]);
  if (const Value* i = v.find("ink"); i && !i->is_null()) p.ink = role_of(*i);
  if (const Value* x = v.find("screen")) p.screen = must(paint_screen_named(x->as_string()), "screen");
  if (const Value* x = v.find("dither")) p.dither = x->as_number();
  if (const Value* x = v.find("sheen")) p.sheen = must(paint_sheen_named(x->as_string()), "sheen");
  if (const Value* x = v.find("mirror")) p.mirror = x->as_number();
  if (const Value* x = v.find("space")) p.body_space = x->as_string() == "body";
  if (const Value* x = v.find("detail")) {
    WallDetail w;
    w.material = must(wall_material_named((*x)["material"].as_string()), "wall");
    if (const Value* g = x->find("grime")) w.grime = g->as_number();
    if (const Value* f = x->find("foot")) w.foot = f->as_number();
    if (const Value* e = x->find("edge")) w.edge = e->as_bool();
    w.scale = num(*x, "scale", 1);
    p.detail = w;
  }
  if (const Value* x = v.find("decal")) {
    SlotDecal d;
    const Value& source = (*x)["decal"];
    d.decal.width = static_cast<int>(source["width"].as_number());
    d.decal.height = static_cast<int>(source["height"].as_number());
    for (const Value& b : source["texels"].as_array()) d.decal.texels.push_back(static_cast<std::uint8_t>(b.as_number()));
    for (std::size_t i = 0; i < 4; ++i) d.rect[i] = (*x)["rect"][i].as_number();
    if (const Value* f = x->find("flipU")) d.flip_u = f->as_bool();
    if (const Value* f = x->find("flipV")) d.flip_v = f->as_bool();
    for (const Value& i : (*x)["inks"].as_array()) d.inks.push_back(role_of(i));
    p.decal = d;
  }
  return p;
}

template <class T>
void push_texture(Tokens& out, const T& t) {
  out.push_back(u(static_cast<unsigned long long>(t.width)));
  out.push_back(u(static_cast<unsigned long long>(t.height)));
}

LookTable table_of(const Tokens& in, Tokens* returned) {
  LookTable t(static_cast<int>(u(in.at(0))));
  const Value calls = parsed(in.at(1));
  for (const Value& c : calls.as_array()) {
    if (const Value* add = c.find("add")) {
      LayerPaint layer;
      for (const Value& v : add->as_array()) layer.push_back(slot_of(v));
      const int at = t.add(layer);
      if (returned) returned->push_back(u(static_cast<unsigned long long>(at)));
    } else {
      const int at = t.ramp(role_of(c["ramp"]));
      if (returned) returned->push_back(u(static_cast<unsigned long long>(at)));
    }
  }
  return t;
}

Tokens one_texture(const Tokens& in) {
  const LookTable t = table_of(in, nullptr);
  const std::string name = s_of(in.at(2));
  Tokens out;
  const auto words = [&](const LookTextures::Words& x) { push_texture(out, x); out.push_back(sha(x.data)); };
  const auto rgba = [&](const LookTextures::Rgba8& x) { push_texture(out, x); out.push_back(sha(x.rgba)); };
  if (name == "palette") rgba(t.palette());
  else if (name == "decals") rgba(t.decal_texture());
  else if (name == "looks") words(t.texture());
  else if (name == "paints") words(t.paint_texture());
  else if (name == "places") words(t.place_texture());
  else throw std::runtime_error("no texture " + name);
  return out;
}

Tokens table(const Tokens& in) {
  Tokens out;
  const LookTable t = table_of(in, &out);
  for (const int n : {t.count(), t.colours(), t.ramps(), t.paints(), t.decals(), t.placements(), t.version()}) out.push_back(u(static_cast<unsigned long long>(n)));
  const auto palette = t.palette();
  push_texture(out, palette);
  out.push_back(sha(palette.rgba));
  const auto looks = t.texture();
  push_texture(out, looks);
  out.push_back(sha(looks.data));
  const auto paints = t.paint_texture();
  push_texture(out, paints);
  out.push_back(sha(paints.data));
  const auto places = t.place_texture();
  push_texture(out, places);
  out.push_back(sha(places.data));
  const auto decals = t.decal_texture();
  push_texture(out, decals);
  out.push_back(sha(decals.rgba));
  return out;
}

Tokens roles(const Tokens& in) {
  const Value v = parsed(in.at(0));
  Look look;
  for (const Value& n : v["order"].as_array()) {
    const LookRole r = must(look_role_named(n.as_string()), "role");
    const Value& one = v["roles"][n.as_string()];
    look.order.push_back(r);
    look.roles[r] = role_of(one);
    if (const Value* ink = one["pattern"].find("ink"); ink && !ink->is_null()) look.pattern_ink[r] = must(look_role_named(ink->as_string()), "role");
  }
  LookTable t(5);
  Tokens out{u(static_cast<unsigned long long>(t.add(paint_roles(look))))};
  const auto paints = t.paint_texture();
  push_texture(out, paints);
  out.push_back(sha(paints.data));
  const auto looks = t.texture();
  push_texture(out, looks);
  out.push_back(sha(looks.data));
  return out;
}

Program program_of(const std::string& token) { return read_specimen(program_from_json(parsed(token))); }

}  // namespace

void add_look_ops(Table& t) {
  t["look.table"] = table;
  t["look.texture"] = one_texture;
  t["look.roles"] = roles;
  t["screen.tile"] = [](const Tokens& in) {
    const ScreenId id = must(screen_named(s_of(in.at(0))), "screen");
    std::vector<double> out(64 * 64);
    for (int y = 0; y < 64; ++y)
      for (int x = 0; x < 64; ++x) out[static_cast<std::size_t>(y * 64 + x)] = screen_at(id, x, y);
    return Tokens{sha(out)};
  };
  t["sprite.framing"] = [](const Tokens& in) {
    const Program p = program_of(in.at(0));
    const SpriteFraming f = sprite_framing(p, compile_object(p, s_of(in.at(1))), static_cast<int>(u(in.at(2))));
    return Tokens{d(f.zoom), d(f.row), d(f.center[0]), d(f.center[1]), d(f.center[2]), d(f.shadow.cx), d(f.shadow.cy), d(f.shadow.rx), d(f.shadow.ry), d(f.body.side), d(f.body.up), d(f.body.down)};
  };
  t["sprite.draw"] = [](const Tokens& in) {
    SpriteLook look = kSpriteLook;
    const std::string name = s_of(in.at(6));
    if (name == "noshadows") look.shadows = false;
    if (name == "nocast") look.cast = false;
    const SpriteView v = specimen_sprite(program_of(in.at(0)), s_of(in.at(1)), static_cast<int>(u(in.at(3))), static_cast<int>(u(in.at(4))), static_cast<int>(u(in.at(5))), static_cast<int>(u(in.at(2))), kSpriteCamera, look);
    return Tokens{sha(v.pixels), sha(v.shades)};
  };
  t["sprite.audit"] = [](const Tokens& in) {
    const SpecimenAudit a = audit_specimen(program_of(in.at(0)), s_of(in.at(1)));
    return Tokens{d(a.turn_ratio), d(a.thinnest_view), d(a.fill_width), d(a.fill_height), d(a.unique_phases), d(a.moving_pixels), d(a.loop_closes ? 1 : 0), d(a.outline_share), d(a.body_pixels)};
  };
}

}  // namespace keel::vectors
