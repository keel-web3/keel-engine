// packages/materials/src/exemplar.ts: the plain form of an exemplar, "KMX2", a JSON header and each layer's packed bytes.
// keel/materials needs nothing, so the header's JSON is written and read here: the reader takes only the plain form the encoder
// writes (no string escapes), which is every header there is.
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <map>
#include <set>
#include <stdexcept>

#include "keel/js_number.hpp"
#include "keel/materials.hpp"

namespace keel::materials {

namespace {

bool name_ok(std::string_view s) {
  if (s.empty() || s.size() > 32 || s[0] < 'a' || s[0] > 'z') return false;
  return std::all_of(s.begin(), s.end(), [](char c) { return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-'; });
}
bool share_ok(double v) { return v >= 0 && v <= 1; }
bool painter_ok(std::string_view p) {
  const auto& all = material_families();
  return std::find(all.begin(), all.end(), p) != all.end();
}
bool blend_ok(std::string_view b) { return b == "base" || b == "multiply" || b == "screen" || b == "add" || b == "over"; }
bool dither_ok(std::string_view d) { return d == "none" || d == "bayer2" || d == "bayer4" || d == "bayer8"; }
bool band_ok(const std::optional<double>& b) { return !b || (std::floor(*b) == *b && *b >= 0 && *b <= 64); }
bool names_ok(const std::optional<std::vector<std::string>>& n) { return !n || std::all_of(n->begin(), n->end(), [](const std::string& s) { return name_ok(s); }); }
bool target_ok(const std::optional<std::string>& t) { return !t || name_ok(*t); }

std::string hex(std::span<const std::uint8_t> bytes) {
  static const char* digits = "0123456789abcdef";
  std::string out;
  for (const std::uint8_t b : bytes) {
    out += digits[b >> 4];
    out += digits[b & 15];
  }
  return out;
}
Bytes unhex(const std::string& text) {
  const auto digit = [](char c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1; };
  bool ok = !text.empty() && text.size() % 8 == 0;
  for (const char c : text) ok = ok && digit(c) >= 0;
  if (!ok) throw std::invalid_argument("An exemplar palette is lowercase rrggbbaa colours.");
  Bytes out(text.size() / 2);
  for (std::size_t i = 0; i < out.size(); i += 1) out[i] = static_cast<std::uint8_t>(digit(text[i * 2]) * 16 + digit(text[i * 2 + 1]));
  return out;
}

std::string quoted(std::string_view s) { return '"' + std::string(s) + '"'; }

// ---- the header's JSON

struct Json {
  enum Kind { Null, Bool, Number, Text, List, Object } kind = Null;
  bool flag = false;
  double number = 0;
  std::string text;
  std::vector<Json> list;
  std::map<std::string, Json> fields;
  const Json* get(std::string_view key) const {
    const auto it = fields.find(std::string(key));
    return it == fields.end() ? nullptr : &it->second;
  }
};

class JsonReader {
 public:
  explicit JsonReader(std::string_view text) : t_(text) {}
  Json document() {
    Json v = value();
    space();
    if (at_ != t_.size()) fail();
    return v;
  }

 private:
  [[noreturn]] static void fail() { throw std::invalid_argument("The exemplar header isn't plain JSON."); }
  void space() {
    while (at_ < t_.size() && (t_[at_] == ' ' || t_[at_] == '\n' || t_[at_] == '\t' || t_[at_] == '\r')) at_ += 1;
  }
  bool eat(char c) {
    space();
    if (at_ < t_.size() && t_[at_] == c) {
      at_ += 1;
      return true;
    }
    return false;
  }
  std::string string() {
    if (!eat('"')) fail();
    const std::size_t end = t_.find('"', at_);
    if (end == std::string_view::npos) fail();
    std::string out(t_.substr(at_, end - at_));
    if (out.find('\\') != std::string::npos) fail();
    at_ = end + 1;
    return out;
  }
  Json value() {
    space();
    if (at_ >= t_.size()) fail();
    Json v;
    const char c = t_[at_];
    if (c == '{') {
      at_ += 1;
      v.kind = Json::Object;
      if (eat('}')) return v;
      do {
        std::string key = string();
        if (!eat(':')) fail();
        v.fields[std::move(key)] = value();
      } while (eat(','));
      if (!eat('}')) fail();
    } else if (c == '[') {
      at_ += 1;
      v.kind = Json::List;
      if (eat(']')) return v;
      do v.list.push_back(value());
      while (eat(','));
      if (!eat(']')) fail();
    } else if (c == '"') {
      v.kind = Json::Text;
      v.text = string();
    } else if (t_.substr(at_, 4) == "true" || t_.substr(at_, 5) == "false") {
      v.kind = Json::Bool;
      v.flag = c == 't';
      at_ += v.flag ? 4 : 5;
    } else if (t_.substr(at_, 4) == "null") {
      at_ += 4;
    } else {
      std::size_t end = at_;
      while (end < t_.size() && (t_[end] == '-' || t_[end] == '+' || t_[end] == '.' || t_[end] == 'e' || t_[end] == 'E' || (t_[end] >= '0' && t_[end] <= '9'))) end += 1;
      if (end == at_) fail();
      v.kind = Json::Number;
      const std::string text(t_.substr(at_, end - at_));
      char* stop = nullptr;
      v.number = std::strtod(text.c_str(), &stop);
      if (stop != text.c_str() + text.size()) fail();
      at_ = end;
    }
    return v;
  }

  std::string_view t_;
  std::size_t at_ = 0;
};

const Json& need(const Json& o, std::string_view key) {
  const Json* v = o.get(key);
  if (v == nullptr) throw std::invalid_argument("The exemplar header lacks " + std::string(key) + ".");
  return *v;
}
const std::string& text_of(const Json& j) {
  if (j.kind != Json::Text) throw std::invalid_argument("The exemplar header has a non-text where text belongs.");
  return j.text;
}
double number_of(const Json& j) {
  if (j.kind != Json::Number) throw std::invalid_argument("The exemplar header has a non-number where a number belongs.");
  return j.number;
}
std::optional<double> maybe_number(const Json& o, std::string_view key) {
  const Json* v = o.get(key);
  return v == nullptr ? std::nullopt : std::optional<double>(number_of(*v));
}
std::optional<std::string> maybe_text(const Json& o, std::string_view key) {
  const Json* v = o.get(key);
  return v == nullptr ? std::nullopt : std::optional<std::string>(text_of(*v));
}

}  // namespace

const MaterialLayer& check_layer(const MaterialLayer& l) {
  const bool ok = ((l.layer == "strips" || l.layer == "cells") && band_ok(l.band) && names_ok(l.layers)) || (l.layer == "quilt" && share_ok(l.share) && names_ok(l.layers)) ||
                  (l.layer == "lean" && share_ok(l.share) && target_ok(l.target)) || (l.layer == "paint" && share_ok(l.share) && painter_ok(l.painter) && target_ok(l.target));
  if (!ok) throw std::invalid_argument("Invalid material recipe step " + l.layer + ".");
  return l;
}

const MaterialExemplar& check_exemplar(const MaterialExemplar& e) {
  if (e.pixels < 4 || e.pixels > 64) throw std::range_error("An exemplar cell is 4..64 art pixels a side.");
  if (e.columns < 1 || e.columns > 16) throw std::range_error("An exemplar block is 1..16 cells a side.");
  if (e.blocks < 1 || e.blocks > 8) throw std::range_error("An exemplar sheet is 1..8 blocks wide.");
  if (e.families.empty() || e.families.size() > 64) throw std::range_error("An exemplar has 1..64 families.");
  const int side = e.pixels * e.columns;
  std::set<std::string> family_names;
  for (const ExemplarFamily& f : e.families) {
    if (!name_ok(f.name) || !family_names.insert(f.name).second) throw std::invalid_argument("Exemplar family names are unique lowercase slugs, not " + f.name + ".");
    std::set<std::string> layer_names;
    for (const ExemplarLayer& l : f.layers) {
      if (!name_ok(l.name) || !layer_names.insert(l.name).second) throw std::invalid_argument("The " + f.name + " layers need unique lowercase names, not " + l.name + ".");
      if (l.is_palette) {
        if (l.palette.size() % 4 != 0 || l.palette.empty() || l.palette.size() > 1024) throw std::range_error("The " + f.name + " " + l.name + " palette has 1..256 RGBA colours.");
        if (l.indices.size() != static_cast<std::size_t>(side) * side) throw std::range_error("The " + f.name + " " + l.name + " layer is side x side indices.");
        const std::size_t colours = l.palette.size() / 4;
        for (const std::uint8_t i : l.indices)
          if (i >= colours) throw std::range_error("The " + f.name + " " + l.name + " layer names a colour its palette lacks.");
      } else {
        if (l.scale < 1 || l.scale > side) throw std::range_error("The " + f.name + " " + l.name + " scale is out of range.");
        const std::size_t samples = samples_per_side(side, l.scale);
        if (l.values.size() != samples * samples) throw std::range_error("The " + f.name + " " + l.name + " layer has the wrong sample count.");
      }
    }
    if (f.compose.empty() || f.compose[0].blend != "base") throw std::invalid_argument("The " + f.name + " composite starts with a base layer.");
    for (const Composite& c : f.compose)
      if (!layer_names.count(c.layer) || !blend_ok(c.blend) || (c.strength && !share_ok(*c.strength))) throw std::invalid_argument("Invalid " + f.name + " composite step.");
    for (const MaterialLayer& step : f.recipe) {
      check_layer(step);
      const bool moves = step.layer != "lean" && step.layer != "paint";
      std::vector<std::string> named;
      if (moves && step.layers) named = *step.layers;
      else if (!moves && step.target) named = {*step.target};
      for (const std::string& n : named)
        if (!layer_names.count(n)) throw std::invalid_argument("The " + f.name + " recipe names a layer it lacks: " + n + ".");
    }
    if (f.finish) {
      if (f.finish->palette.size() % 4 != 0 || f.finish->palette.size() < 8 || f.finish->palette.size() > 1024) throw std::range_error("The " + f.name + " finish palette has 2..256 RGBA colours.");
      if (!dither_ok(f.finish->dither) || !share_ok(f.finish->amount)) throw std::invalid_argument("Invalid " + f.name + " finish.");
    }
  }
  return e;
}

Bytes encode_material_exemplar(const MaterialExemplar& e) {
  check_exemplar(e);
  std::vector<Bytes> bodies;
  std::string h = "{\"pixels\":" + js::number_text(e.pixels) + ",\"columns\":" + js::number_text(e.columns) + ",\"blocks\":" + js::number_text(e.blocks) + ",\"families\":[";
  for (std::size_t fi = 0; fi < e.families.size(); fi += 1) {
    const ExemplarFamily& f = e.families[fi];
    if (fi > 0) h += ',';
    h += "{\"name\":" + quoted(f.name) + ",\"layers\":[";
    for (std::size_t li = 0; li < f.layers.size(); li += 1) {
      const ExemplarLayer& l = f.layers[li];
      if (li > 0) h += ',';
      h += "{\"name\":" + quoted(l.name);
      if (!l.is_palette) {
        bodies.push_back(l.values);
        h += ",\"kind\":\"scalar\",\"scale\":" + js::number_text(l.scale) + '}';
        continue;
      }
      if (l.palette.size() / 4 > 16) bodies.push_back(l.indices);
      else {
        Bytes packed((l.indices.size() + 1) / 2);
        for (std::size_t i = 0; i < l.indices.size(); i += 1) packed[i >> 1] = static_cast<std::uint8_t>(packed[i >> 1] | (i % 2 == 0 ? l.indices[i] << 4 : l.indices[i]));
        bodies.push_back(std::move(packed));
      }
      h += ",\"kind\":\"palette\",\"palette\":" + quoted(hex(l.palette)) + '}';
    }
    h += "],\"compose\":[";
    for (std::size_t i = 0; i < f.compose.size(); i += 1) {
      const Composite& c = f.compose[i];
      if (i > 0) h += ',';
      h += "{\"layer\":" + quoted(c.layer) + ",\"blend\":" + quoted(c.blend);
      if (c.strength) h += ",\"strength\":" + js::number_text(*c.strength);
      h += '}';
    }
    h += "],\"recipe\":[";
    for (std::size_t i = 0; i < f.recipe.size(); i += 1) {
      const MaterialLayer& s = f.recipe[i];
      if (i > 0) h += ',';
      h += "{\"layer\":" + quoted(s.layer);
      if (s.layer == "paint") h += ",\"painter\":" + quoted(s.painter);
      if (s.band) h += ",\"band\":" + js::number_text(*s.band);
      if (s.layer == "quilt" || s.layer == "lean" || s.layer == "paint") h += ",\"share\":" + js::number_text(s.share);
      if (s.layers) {
        h += ",\"layers\":[";
        for (std::size_t k = 0; k < s.layers->size(); k += 1) h += (k > 0 ? "," : "") + quoted((*s.layers)[k]);
        h += ']';
      }
      if (s.target) h += ",\"target\":" + quoted(*s.target);
      h += '}';
    }
    h += ']';
    if (f.finish) {
      h += ",\"finish\":{\"palette\":" + quoted(hex(f.finish->palette)) + ",\"dither\":" + quoted(f.finish->dither) + ",\"amount\":" + js::number_text(f.finish->amount) + ",\"clean\":" + (f.finish->clean ? "true" : "false") + '}';
    }
    h += '}';
  }
  h += "]}";
  Bytes out{0x4b, 0x4d, 0x58, 0x32};
  const std::uint32_t length = static_cast<std::uint32_t>(h.size());
  for (int shift = 24; shift >= 0; shift -= 8) out.push_back(static_cast<std::uint8_t>(length >> shift));
  out.insert(out.end(), h.begin(), h.end());
  for (const Bytes& body : bodies) out.insert(out.end(), body.begin(), body.end());
  return out;
}

MaterialExemplar decode_material_exemplar(std::span<const std::uint8_t> bytes) {
  if (bytes.size() < 8 || bytes[0] != 0x4b || bytes[1] != 0x4d || bytes[2] != 0x58 || bytes[3] != 0x32) throw std::invalid_argument("Not a KEEL material exemplar (KMX2).");
  const std::size_t length = (static_cast<std::size_t>(bytes[4]) << 24) | (static_cast<std::size_t>(bytes[5]) << 16) | (static_cast<std::size_t>(bytes[6]) << 8) | bytes[7];
  if (8 + length > bytes.size()) throw std::range_error("The exemplar header runs past its bytes.");
  const Json header = JsonReader(std::string_view(reinterpret_cast<const char*>(bytes.data()) + 8, length)).document();
  const Json& families = need(header, "families");
  if (families.kind != Json::List) throw std::invalid_argument("An exemplar header lists its families.");
  MaterialExemplar out;
  out.pixels = static_cast<int>(number_of(need(header, "pixels")));
  out.columns = static_cast<int>(number_of(need(header, "columns")));
  out.blocks = static_cast<int>(number_of(need(header, "blocks")));
  if (out.pixels < 1 || out.columns < 1) check_exemplar(out);
  const std::size_t side = static_cast<std::size_t>(out.pixels) * out.columns;
  std::size_t at = 8 + length;
  const auto take = [&](std::size_t size, const std::string& what) {
    if (at + size > bytes.size()) throw std::range_error(what + " runs past the exemplar's bytes.");
    Bytes body(bytes.begin() + at, bytes.begin() + at + size);
    at += size;
    return body;
  };
  for (const Json& f : families.list) {
    ExemplarFamily family;
    family.name = text_of(need(f, "name"));
    if (const Json* layers = f.get("layers"); layers != nullptr && layers->kind == Json::List) {
      for (const Json& l : layers->list) {
        ExemplarLayer layer;
        layer.name = text_of(need(l, "name"));
        const std::string what = "The " + family.name + " " + layer.name + " layer";
        const std::string& kind = text_of(need(l, "kind"));
        if (kind == "scalar") {
          layer.is_palette = false;
          layer.scale = static_cast<int>(number_of(need(l, "scale")));
          if (layer.scale < 1) throw std::range_error("The " + family.name + " " + layer.name + " scale is out of range.");
          const std::size_t samples = samples_per_side(static_cast<int>(side), layer.scale);
          layer.values = take(samples * samples, what);
        } else if (kind == "palette") {
          layer.palette = unhex(text_of(need(l, "palette")));
          if (layer.palette.size() / 4 > 16) layer.indices = take(side * side, what);
          else {
            const Bytes body = take((side * side + 1) / 2, what);
            layer.indices.resize(side * side);
            for (std::size_t i = 0; i < side * side; i += 1) layer.indices[i] = i % 2 == 0 ? body[i >> 1] >> 4 : body[i >> 1] & 15;
          }
        } else throw std::invalid_argument("Unknown layer kind " + kind + ".");
        family.layers.push_back(std::move(layer));
      }
    }
    if (const Json* compose = f.get("compose"); compose != nullptr && compose->kind == Json::List) {
      for (const Json& c : compose->list) family.compose.push_back({text_of(need(c, "layer")), text_of(need(c, "blend")), maybe_number(c, "strength")});
    }
    if (const Json* recipe = f.get("recipe"); recipe != nullptr && recipe->kind == Json::List) {
      for (const Json& s : recipe->list) {
        MaterialLayer step;
        step.layer = text_of(need(s, "layer"));
        step.band = maybe_number(s, "band");
        if (const Json* names = s.get("layers"); names != nullptr) {
          std::vector<std::string> list;
          for (const Json& n : names->list) list.push_back(text_of(n));
          step.layers = std::move(list);
        }
        step.share = maybe_number(s, "share").value_or(-1);
        step.target = maybe_text(s, "target");
        step.painter = maybe_text(s, "painter").value_or("");
        family.recipe.push_back(std::move(step));
      }
    }
    if (const Json* finish = f.get("finish"); finish != nullptr) {
      family.finish = Finish{unhex(text_of(need(*finish, "palette"))), text_of(need(*finish, "dither")), number_of(need(*finish, "amount")), need(*finish, "clean").flag};
    }
    out.families.push_back(std::move(family));
  }
  if (at != bytes.size()) throw std::range_error("The exemplar has bytes past its last layer.");
  check_exemplar(out);
  return out;
}

std::vector<MaterialPart> exemplar_parts(const MaterialExemplar& e) {
  std::vector<MaterialPart> out;
  for (int f = 0; f < static_cast<int>(e.families.size()); f += 1) {
    out.push_back({e.families[f].name, "family", f, f, -1});
    for (int l = 0; l < static_cast<int>(e.families[f].layers.size()); l += 1) out.push_back({e.families[f].name + "." + e.families[f].layers[l].name, "layer", l, f, -1});
  }
  return out;
}

}  // namespace keel::materials
