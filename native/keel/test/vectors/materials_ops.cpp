// The ops behind packages/materials: vectors/tools/materials-ops.ts, op for op. Atlases go through save and load and exemplars through
// their KMX2 bytes, so a matching answer shows both; a family and a cell are generated alone where the TS reads them from the whole.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <memory>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

#include "keel/json.hpp"
#include "keel/materials.hpp"
#include "keel/sha256.hpp"
#include "vectors/maths_draw.hpp"
#include "vectors/vectors.hpp"

namespace keel::vectors {
namespace {

using json::Value;
using namespace keel::materials;

template <class T>
std::string sha(const std::vector<T>& a) {
  return s(sha256_hex(std::span<const std::uint8_t>(reinterpret_cast<const std::uint8_t*>(a.data()), a.size() * sizeof(T))));
}
MaterialPalette palette_of(const Value& v) {
  MaterialPalette p;
  for (const Value& c : v["ramp"].as_array()) p.ramp.push_back(c.as_string());
  if (const Value* a = v.find("accent")) {
    std::vector<std::string> list;
    for (const Value& c : a->as_array()) list.push_back(c.as_string());
    p.accent = std::move(list);
  }
  return p;
}
MaterialAtlasOptions options_of(const Value& v) {
  MaterialAtlasOptions o;
  if (const Value* x = v.find("families")) {
    o.families.clear();
    for (const Value& f : x->as_array()) o.families.push_back(f.as_string());
  }
  if (const Value* x = v.find("columns")) o.columns = static_cast<int>(x->as_number());
  if (const Value* x = v.find("pixels")) o.pixels = static_cast<int>(x->as_number());
  if (const Value* x = v.find("size")) o.size = static_cast<int>(x->as_number());
  if (const Value* x = v.find("seed")) o.seed = x->as_number();
  if (const Value* x = v.find("variance")) o.variance = x->as_number();
  if (const Value* x = v.find("palettes"))
    for (const auto& [name, p] : x->as_object()) o.palettes[name] = palette_of(p);
  return o;
}
MaterialAtlasOptions options_of(const std::string& token) { return options_of(json::parse(s_of(token))); }
MaterialAtlas reloaded(const MaterialAtlas& a) { return load_atlas(save_atlas(a)); }

Raster sheet_of(const std::string& token) {
  const Value spec = json::parse(s_of(token));
  const Raster art = paint_procedural_atlas(options_of(spec["atlas"])).art;
  const int width = static_cast<int>(spec["width"].as_number()), height = static_cast<int>(spec["height"].as_number());
  Raster image = spec["way"].as_string() == "nearest" ? resample_nearest(art, width, height) : resample_area(art, width, height);
  Draw r = drawer(spec.find("seed") ? static_cast<std::uint32_t>(spec["seed"].as_number()) : 1);
  const Value* noise = spec.find("noise");
  const Value* holes = spec.find("holes");
  for (std::size_t i = 0; i < image.rgba.size(); i += 4) {
    if (noise != nullptr)
      for (int k = 0; k < 3; k += 1) image.rgba[i + k] = static_cast<std::uint8_t>(std::max(0.0, std::min(255.0, std::floor(image.rgba[i + k] + (r() - 0.5) * noise->as_number()))));
    if (holes != nullptr) {
      const int h = static_cast<int>(holes->as_number());
      if (static_cast<int>(((i >> 2) % image.width) % h) < (h >> 1)) image.rgba[i + 3] = 0;
    }
  }
  return image;
}

MaterialLayer step_of(const Value& v) {
  MaterialLayer step;
  step.layer = v["layer"].as_string();
  if (const Value* x = v.find("band")) step.band = x->as_number();
  if (const Value* x = v.find("share")) step.share = x->as_number();
  if (const Value* x = v.find("target")) step.target = x->as_string();
  if (const Value* x = v.find("painter")) step.painter = x->as_string();
  if (const Value* x = v.find("layers")) {
    std::vector<std::string> list;
    for (const Value& n : x->as_array()) list.push_back(n.as_string());
    step.layers = std::move(list);
  }
  return step;
}

std::shared_ptr<MaterialExemplar> exemplar_of(const std::string& token) {
  const Value spec = json::parse(s_of(token));
  auto out = std::make_shared<MaterialExemplar>();
  out->pixels = static_cast<int>(spec["pixels"].as_number());
  out->columns = static_cast<int>(spec["columns"].as_number());
  out->blocks = static_cast<int>(spec["blocks"].as_number());
  Draw r = drawer(static_cast<std::uint32_t>(spec["seed"].as_number()));
  const int side = out->pixels * out->columns;
  for (const Value& f : spec["families"].as_array()) {
    ExemplarFamily family;
    family.name = f["name"].as_string();
    for (const Value& l : f["layers"].as_array()) {
      ExemplarLayer layer;
      layer.name = l["name"].as_string();
      const Value* count = l.find("colours");
      if (count == nullptr) {
        layer.is_palette = false;
        layer.scale = static_cast<int>(l["scale"].as_number());
        const std::size_t samples = samples_per_side(side, layer.scale);
        layer.values.resize(samples * samples);
        for (std::uint8_t& v : layer.values) v = static_cast<std::uint8_t>(std::floor(r() * 256));
      } else {
        const int colours = static_cast<int>(count->as_number()), half = colours >> 1;
        layer.palette.resize(static_cast<std::size_t>(colours) * 4);
        layer.indices.resize(static_cast<std::size_t>(side) * side);
        const Value* holes = l.find("holes");
        for (int i = 0; i < colours; i += 1) {
          const double t = r();
          const std::array<double, 3> c = i < half ? std::array<double, 3>{200 * t, 60 * t, 30 * t} : std::array<double, 3>{30 * t, 200 * t, 60 * t};
          for (int k = 0; k < 3; k += 1) layer.palette[i * 4 + k] = static_cast<std::uint8_t>(std::floor(c[k]));
          layer.palette[i * 4 + 3] = holes != nullptr && r() < holes->as_number() ? 0 : 255;
        }
        for (int i = 0; i < side * side; i += 1) {
          const int cell = i / side / out->pixels * out->columns + (i % side) / out->pixels;
          layer.indices[i] = static_cast<std::uint8_t>(static_cast<int>(std::floor(r() * half)) + (cell % 2) * (colours - half));
        }
      }
      family.layers.push_back(std::move(layer));
    }
    for (const Value& c : f["compose"].as_array()) {
      Composite step{c["layer"].as_string(), c["blend"].as_string(), std::nullopt};
      if (const Value* x = c.find("strength")) step.strength = x->as_number();
      family.compose.push_back(std::move(step));
    }
    for (const Value& m : f["recipe"].as_array()) family.recipe.push_back(step_of(m));
    if (const Value* x = f.find("finish")) {
      Finish finish;
      const int colours = static_cast<int>((*x)["colours"].as_number());
      const Value* holes = x->find("holes");
      finish.palette.resize(static_cast<std::size_t>(colours) * 4);
      for (int i = 0; i < colours * 4; i += 1) finish.palette[i] = i % 4 == 3 ? (holes != nullptr && holes->as_bool() && i == 3 ? 0 : 255) : static_cast<std::uint8_t>(std::floor(r() * 256));
      finish.dither = (*x)["dither"].as_string();
      finish.amount = (*x)["amount"].as_number();
      finish.clean = (*x)["clean"].as_bool();
      family.finish = std::move(finish);
    }
    out->families.push_back(std::move(family));
  }
  check_exemplar(*out);
  return out;
}

std::string join(const std::vector<std::string>& v, const char* by = ",") {
  std::string out;
  for (std::size_t i = 0; i < v.size(); i += 1) out += (i ? by : "") + v[i];
  return out;
}
std::string num(int v) { return std::to_string(v); }
std::string join(const std::vector<int>& v) {
  std::vector<std::string> t;
  for (const int x : v) t.push_back(num(x));
  return join(t);
}
std::string score_text(const GauntletScore& g) {
  std::vector<std::string> parts;
  for (const FamilyScore& f : g.families) parts.push_back(join({f.name, d(f.meanCell), d(f.palette), d(f.edge), d(f.fine), d(f.coarse), d(f.spread), d(f.cellStd), join(f.failures), f.pass ? "1" : "0"}, "|"));
  parts.push_back(g.pass ? "1" : "0");
  return join(parts, ";");
}
std::string step_text(const MaterialLayer& m) {
  const bool shares = m.layer == "quilt" || m.layer == "lean" || m.layer == "paint";
  return join({m.layer, m.band ? d(*m.band) : "-", shares ? d(m.share) : "-", m.target ? *m.target : "-", m.layers ? join(*m.layers, "+") : "-"}, ":");
}
std::string family_plan_text(const FamilyPlan& f) {
  std::vector<std::string> steps, compose;
  for (const MaterialLayer& m : f.recipe) steps.push_back(step_text(m));
  for (const Composite& c : f.compose) compose.push_back(c.layer + ":" + c.blend);
  return join({f.lightLayer ? "1" : "0", num(f.lightScale), join(f.albedoColours), join(steps), join(compose), f.finish ? join({f.finish->dither, d(f.finish->amount), f.finish->clean ? "1" : "0", join(f.finish->colours)}, ":") : "-"}, "|");
}
std::string plan_text(const SheetPlan& p) {
  std::vector<std::string> families;
  for (const FamilyPlan& f : p.families) families.push_back(family_plan_text(f));
  return num(p.pixels) + "|" + p.sample + "|" + join(families, "/");
}
std::string evidence_text(const BlockEvidence& e) { return join({d(e.staggeredGaps), d(e.gaps), d(e.rowLightRange), d(e.hueSplit), d(e.rimContrast), d(e.lightStrength)}); }

}  // namespace

void add_materials_ops(Table& t) {
  t["materials.atlas"] = [](const Tokens& in) -> Tokens {
    const MaterialAtlas a = reloaded(paint_procedural_atlas(options_of(in.at(0))));
    return {u(a.width), u(a.height), u(a.blocks), s(join(a.families)), sha(a.rgba), sha(a.art.rgba), u(a.art.width), u(a.art.height)};
  };
  t["materials.family"] = [](const Tokens& in) -> Tokens { return {sha(paint_family(options_of(in.at(0)), static_cast<int>(u(in.at(1)))).rgba)}; };
  t["materials.cell"] = [](const Tokens& in) -> Tokens {
    const MaterialAtlasOptions o = options_of(in.at(0));
    const int f = static_cast<int>(u(in.at(1))), c = static_cast<int>(u(in.at(2)));
    MaterialAtlas shell;
    shell.families = o.families;
    shell.columns = o.columns;
    shell.blocks = static_cast<int>(std::ceil(std::sqrt(static_cast<double>(o.families.size()))));
    shell.pixels = o.pixels;
    const CellRegion r = material_cell(shell, o.families[f], c);
    const int cells = o.columns * o.columns;
    return {d(r.x), d(r.y), d(r.w), d(r.h), sha(paint_cell(o, f, c % cells).rgba)};
  };
  t["materials.field"] = [](const Tokens& in) -> Tokens {
    Draw r = drawer(static_cast<std::uint32_t>(u(in.at(3))));
    return {sha(paint_material_field(s_of(in.at(0)), static_cast<int>(u(in.at(1))), static_cast<int>(u(in.at(2))), r, d(in.at(4))))};
  };
  t["materials.parts"] = [](const Tokens& in) -> Tokens {
    Tokens out;
    for (const MaterialPart& p : material_parts(paint_procedural_atlas(options_of(in.at(0))))) out.push_back(s(p.path + "|" + p.kind + "|" + std::to_string(p.id)));
    return out;
  };
  t["materials.steps"] = [](const Tokens& in) -> Tokens {
    const MaterialAtlasOptions o = options_of(in.at(0));
    MaterialAtlasSteps steps(o);
    std::vector<std::string> progress;
    unsigned long long count = 0;
    bool more = true;
    while (more) {
      more = steps.step();
      count += 1;
      progress.push_back(d(steps.progress()));
    }
    return {u(count), s(join(progress)), sha(steps.finish().rgba)};
  };
  t["materials.shared"] = [](const Tokens& in) -> Tokens {
    const MaterialAtlasOptions o = options_of(in.at(0));
    const auto a = shared_procedural_atlas(o), b = shared_procedural_atlas(o);
    return {sha(a->rgba), u(a == b ? 1 : 0)};
  };
  t["materials.raster"] = [](const Tokens& in) -> Tokens {
    Draw r = drawer(static_cast<std::uint32_t>(u(in.at(0))));
    const int w = static_cast<int>(u(in.at(1))), h = static_cast<int>(u(in.at(2))), colours = static_cast<int>(u(in.at(3))), tw = static_cast<int>(u(in.at(4))), th = static_cast<int>(u(in.at(5)));
    Raster image{w, h, Bytes(static_cast<std::size_t>(w) * h * 4)};
    for (int i = 0; i < w * h; i += 1) {
      const int x = i % w, y = i / w, c = ((x >> 2) + (y >> 3)) % 5;
      image.rgba[i * 4] = static_cast<std::uint8_t>(std::floor(c * 40 + r() * 30));
      image.rgba[i * 4 + 1] = static_cast<std::uint8_t>(std::floor((4 - c) * 30 + r() * 40));
      image.rgba[i * 4 + 2] = static_cast<std::uint8_t>(std::floor(r() * 90));
      image.rgba[i * 4 + 3] = r() < 0.1 ? 0 : 255;
    }
    const Quantized q = quantize(image.rgba, colours);
    return {sha(q.palette), sha(q.indices), sha(sample_mode(q.indices, w, h, tw, th)), sha(palette_raster(q.palette, q.indices, w, h).rgba), sha(resample_area(image, tw, th).rgba), sha(resample_nearest(image, tw, th).rgba)};
  };
  t["materials.upsample"] = [](const Tokens& in) -> Tokens {
    Draw r = drawer(static_cast<std::uint32_t>(u(in.at(0))));
    const int n = static_cast<int>(u(in.at(1)));
    Bytes v(static_cast<std::size_t>(n) * n);
    for (std::uint8_t& x : v) x = static_cast<std::uint8_t>(std::floor(r() * 256));
    return {sha(upsample(v, n, static_cast<int>(u(in.at(2))), static_cast<int>(u(in.at(3)))))};
  };
  t["materials.exemplar"] = [](const Tokens& in) -> Tokens {
    const auto e = exemplar_of(in.at(0));
    const Bytes bytes = encode_material_exemplar(*e);
    ExemplarAtlasOptions o;
    o.exemplar = std::make_shared<MaterialExemplar>(decode_material_exemplar(bytes));
    o.size = static_cast<int>(u(in.at(1)));
    o.seed = d(in.at(2));
    o.variance = d(in.at(3));
    o.unfinished = u(in.at(4)) == 1;
    const MaterialAtlas a = reloaded(recombine_material_atlas(o));
    return {sha(bytes), u(a.width), u(a.height), sha(a.rgba), sha(a.art.rgba)};
  };
  t["materials.exemplar.family"] = [](const Tokens& in) -> Tokens {
    ExemplarAtlasOptions o;
    o.exemplar = exemplar_of(in.at(0));
    o.size = 64;
    o.seed = d(in.at(1));
    o.variance = d(in.at(2));
    return {sha(recombine_family(o, static_cast<int>(u(in.at(3)))).rgba)};
  };
  t["materials.analyze"] = [](const Tokens& in) -> Tokens {
    const SheetAnalysis a = analyze_material_sheet(sheet_of(in.at(0)));
    Tokens out{s(a.kind), u(a.width), u(a.height), u(a.blocks.x), u(a.blocks.y), u(a.columns), u(a.evidence.transparent ? 1 : 0), a.evidence.knee ? u(static_cast<unsigned long long>(*a.evidence.knee)) : s("-"), d(a.evidence.cellTexels), s(a.rule), d(a.texelsPerArtPixel), u(a.colours), s(plan_text(a.plan))};
    for (const BlockAnalysis& b : a.blockAnalyses) out.push_back(s(join({num(b.index), num(b.x), num(b.y), b.colour, join(b.looksLike), evidence_text(b.evidence), join(b.rules)}, "|")));
    return out;
  };
  t["materials.distill"] = [](const Tokens& in) -> Tokens {
    const Raster image = sheet_of(in.at(0));
    const SheetAnalysis a = analyze_material_sheet(image);
    DistillOptions o;
    const std::string names = s_of(in.at(1));
    for (std::size_t at = 0;;) {
      const std::size_t comma = names.find(',', at);
      o.names.push_back(names.substr(at, comma - at));
      if (comma == std::string::npos) break;
      at = comma + 1;
    }
    o.blocks = a.blocks;
    o.columns = a.columns;
    o.plan = a.plan;
    const Distilled r = distill_material(image, o);
    const Bytes bytes = encode_material_exemplar(*r.exemplar);
    const auto again = [&](double seed, double variance) {
      ExemplarAtlasOptions e;
      e.exemplar = std::make_shared<MaterialExemplar>(decode_material_exemplar(bytes));
      e.seed = seed;
      e.variance = variance;
      e.size = 128;
      return sha(recombine_material_atlas(e).art.rgba);
    };
    return {sha(bytes), s(score_text(r.fidelity)), s(score_text(r.finished)), again(1, 0), again(7, 0.5), again(99, 1)};
  };
  t["materials.gauntlet"] = [](const Tokens& in) -> Tokens {
    MaterialAtlasOptions o = options_of(in.at(0));
    o.seed = static_cast<double>(u(in.at(1)));
    const MaterialAtlas a = paint_procedural_atlas(o);
    o.seed = static_cast<double>(u(in.at(2)));
    const MaterialAtlas b = paint_procedural_atlas(o);
    const MaterialLayout layout{a.blocks, a.columns, a.pixels, a.families};
    const Raster ra{a.width, a.height, a.rgba}, rb{b.width, b.height, b.rgba};
    return {s(score_text(score_material(a.art, b.art, layout))), s(score_text(score_material(ra, rb, layout)))};
  };
  t["materials.rules"] = [](const Tokens& in) -> Tokens {
    Draw r = drawer(static_cast<std::uint32_t>(u(in.at(0))));
    std::vector<BlockEvidence> blocks;
    for (unsigned long long i = 0; i < u(in.at(1)); i += 1) {
      BlockEvidence e;
      e.gaps = r() < 0.5 ? 0 : std::floor(r() * 9);
      e.staggeredGaps = r();
      e.rowLightRange = r() * 0.5;
      e.hueSplit = r() * 24;
      e.rimContrast = r() * 0.5;
      e.lightStrength = r() * 0.12;
      blocks.push_back(e);
    }
    SheetEvidence sheet;
    sheet.transparent = u(in.at(2)) == 1;
    if (u(in.at(3)) != 0) sheet.knee = static_cast<double>(u(in.at(3)));
    sheet.cellTexels = d(in.at(4));
    const MaterialPlan p = plan_material(sheet, blocks);
    std::vector<std::string> fired;
    for (const auto& b : p.fired.blocks) fired.push_back(join(b));
    return {s(p.fired.sheet), s(join(fired, ";")), s(plan_text(p.plan))};
  };
}

}  // namespace keel::vectors
