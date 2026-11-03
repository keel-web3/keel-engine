// `molten art-check FILE`: holds the C++ twin in machine_art.cpp to keel-modules' machine-art cases. The file is what
// that module's `node test/cases.mjs` writes: each case's inputs and the digest of its answer.
#include <cstdio>
#include <fstream>

#include "target.hpp"
#include "targets.hpp"

#include "machine_art.hpp"
#include "tools.hpp"

namespace molten {

namespace art {

namespace {

int field(const JsonValue* v, const char* name, int otherwise) {
  const JsonValue* f = v == nullptr ? nullptr : v->find(name);
  return f == nullptr || f->kind != JsonValue::Num ? otherwise : int(f->whole());
}

std::vector<int> ints(const JsonValue* v) {
  std::vector<int> out;
  if (v != nullptr) {
    for (const JsonValue& i : v->items) out.push_back(int(i.whole()));
  }
  return out;
}

Rgb rgb(const JsonValue* v) {
  std::vector<int> c = ints(v);
  return c.size() == 3 ? Rgb{c[0], c[1], c[2]} : Rgb{0, 0, 0};
}

Design design_of(const JsonValue* v) {
  Design d;
  if (v == nullptr) return d;
  d.hull = rgb(v->find("hull"));
  d.trim = rgb(v->find("trim"));
  d.glow = rgb(v->find("glow"));
  return d;
}

std::vector<int> answer(const JsonValue& c) {
  std::string fn = c.str("fn");
  if (fn == "spriteRamp") return sprite_ramp(c.str("model"), design_of(c.find("design")), c.find("accent") != nullptr ? c.str("accent") : "glow");
  if (fn == "pixelSprite") {
    const JsonValue* s = c.find("samples");
    SpriteSamples samples{field(s, "size", 16), field(s, "full", 16), ints(s->find("cover")), ints(s->find("paint")), ints(s->find("light"))};
    return pixel_sprite(samples, sprite_rules(c.find("rules")));
  }
  if (fn == "backdropRamps") {
    std::vector<int> out;
    for (const auto& p : backdrop_ramps(c.str("model"), design_of(c.find("design")), int(c.num("nebulae")))) out.insert(out.end(), p.begin(), p.end());
    return out;
  }
  if (fn == "backdrop") {
    Backdrop b = backdrop(backdrop_rules(c.find("rules")), int(c.num("seed")));
    std::vector<int> out{int(b.tiles.size())};
    for (const auto& t : b.tiles) out.insert(out.end(), t.begin(), t.end());
    out.insert(out.end(), b.map.begin(), b.map.end());
    out.insert(out.end(), b.attrs.begin(), b.attrs.end());
    return out;
  }
  TexturePage p = texture_page(ints(c.find("paint")), int(c.num("width")), design_of(c.find("design")), int(c.num("seed")), texture_rules(c.find("rules")));
  std::vector<int> out = p.pixels;
  for (const Rgb& k : p.palette) out.insert(out.end(), k.begin(), k.end());
  return out;
}

}  // namespace

SpriteRules sprite_rules(const JsonValue* v) {
  SpriteRules r;
  r.cover = field(v, "cover", r.cover);
  r.shadow = field(v, "shadow", r.shadow);
  r.rim = field(v, "rim", r.rim);
  if (v != nullptr && v->find("outline") != nullptr) r.outline = v->str("outline");
  if (v != nullptr && v->find("accent") != nullptr) r.accent = v->str("accent");
  return r;
}

BackdropRules backdrop_rules(const JsonValue* v) {
  BackdropRules r;
  r.width = field(v, "width", r.width);
  r.height = field(v, "height", r.height);
  r.attr = field(v, "attr", r.attr);
  r.tiles = field(v, "tiles", r.tiles);
  r.nebulae = field(v, "nebulae", r.nebulae);
  r.floor = field(v, "floor", r.floor);
  r.stars = field(v, "stars", r.stars);
  return r;
}

TextureRules texture_rules(const JsonValue* v) {
  TextureRules r;
  r.panel = field(v, "panel", r.panel);
  r.colours = field(v, "colours", r.colours);
  r.dither = field(v, "dither", r.dither);
  r.grime = field(v, "grime", r.grime);
  return r;
}

}  // namespace art

int run_art_check(const Args& a) {
  if (a.plain.size() != 1) return usage("art-check takes the cases file that keel-modules' machine-art writes", a.json);
  JsonValue all;
  if (!parse_json(read_file(a.plain[0]), all) || all.str("schema") != "machine-art-cases@1") return usage(a.plain[0] + " isn't machine-art-cases@1", a.json);
  int bad = 0, count = 0;
  for (const JsonValue& c : all.find("cases")->items) {
    std::string got = art::digest(art::answer(c));
    count += 1;
    if (got == c.str("digest")) continue;
    bad += 1;
    std::printf("different: %s gives %s, the module gives %s\n", c.str("name").c_str(), got.c_str(), c.str("digest").c_str());
  }
  std::printf("machine-art: %d of %d cases the same as the module\n", count - bad, count);
  return bad == 0 ? 0 : 1;
}


JsonValue art_picture(const std::string& name, int width, int height, const std::vector<Rgba>& pixels) {
  static const char* digits = "0123456789abcdef";
  std::string hex;
  hex.reserve(pixels.size() * 8);
  for (const Rgba& p : pixels) {
    for (int c : p) hex += digits[(c >> 4) & 15], hex += digits[c & 15];
  }
  JsonValue out;
  out.set("name") = json_text(name);
  out.set("width") = json_number(width);
  out.set("height") = json_number(height);
  out.set("rgba") = json_text(hex);
  return out;
}

int run_art(const Args& a) {
  if (a.plain.size() != 1 || a.target.empty()) return usage("art takes an entry .mol and --target ID", a.json);
  const TargetProfile* t = target_list().find(a.target);
  if (t == nullptr) return tool_error(Code::MOL0602, "<command line>", "`" + a.target + "` isn't a target", a.json);
  JsonValue out;
  out.set("schema") = json_text("molten-art@1");
  out.set("target") = json_text(t->id);
  out.set("label") = json_text(t->label);
  out.set("class") = json_text(t->cls);
  out.set("cut") = json_text(find_class(t->cls)->cut);
  out.set("section") = json_text(class_section(t->cls));
  bool rules = t->art.kind == JsonValue::Obj;
  out.set("rules").kind = JsonValue::Bool;
  out.set("rules").yes = rules;
  if (rules) out.set("art") = t->art;
  int code = -1;
  if (t->cls == "tiles-8") code = art_of_tiles(*t, a.plain[0], a, out);
  else if (t->cls == "early-3d" || t->cls == "fixed-gpu" || t->cls == "early-shaders") code = art_of_early3d(*t, a.plain[0], a, out);
  else out.set("shown").kind = JsonValue::Bool;  // No picture of this class yet: `shown` false.
  if (code != -1) return code;
  const JsonValue* after = out.find("after");
  if (after != nullptr && after->find("sprites")->items.empty() && (after->find("meshes") == nullptr || after->find("meshes")->items.empty())) {
    std::string used;
    for (const JsonValue& v : out.find("sections")->items) used += std::string(used.empty() ? "" : " or ") + "`target " + v.text + "`";
    return tool_error(Code::MOL0516, a.plain[0], "no `fix` line of this game's " + used + " section makes art, so there's no art for " + t->label + " yet", a.json);
  }
  std::string text = write_json(out);
  if (!a.out.empty()) {
    std::ofstream file(a.out, std::ios::binary);
    if (!(file << text << "\n")) return tool_error(Code::MOL0602, a.out, "can't write here", a.json);
  } else {
    std::puts(text.c_str());
  }
  return 0;
}

}  // namespace molten
