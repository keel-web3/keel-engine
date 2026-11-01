// packages/materials/src/rules.ts: how an exact sheet becomes a generative one. Every rule reads measured evidence, decides one
// part of the plan and says why; plan_material reports which fired.
#include <algorithm>
#include <cmath>

#include "keel/js_math.hpp"
#include "keel/materials.hpp"

namespace keel::materials {

namespace {

constexpr RuleText kSheetRules[] = {
    {"sprite-sheet", "more than 5% of the sheet is transparent", "keep each art pixel's exact colour and alpha (mode), one palette layer per family, no light layer, no dither", "Sprites are objects with holes: their silhouettes and alpha must survive exactly."},
    {"pixel-art-source", "the sheet rebuilds from a coarse art resolution almost exactly (it is pixel art scaled up)", "distil at that art resolution by mode, keep the artist's palette, no light layer, no dither", "The pixels and palette are the artist's decisions; varying the arrangement must not repaint them."},
    {"painted-source", "no coarse art resolution rebuilds the sheet (it is painted, or drawn at full size)", "distil at 24 art pixels a cell (at most the cell's texels / 1.5; 16 is chunkier and smaller, 32 finer), by area mean; finish as pixel art: a palette of 16..32 colours, a bayer4 dither at 0.35, lone pixels cleaned", "Averaging a painting down blurs it; snapping smooth tones to a short palette through a fixed dither turns that blur into crisp pixel clusters, as a pixel artist would."},
};

constexpr RuleText kBlockRules[] = {
    {"separable-light", "the sheet is painted and its smooth light varies by more than 6% (mounds, pillows, rims, banding)", "split the block into albedo (its colour, light divided out) and light (a scalar layer, a sample every 4 art pixels), composited by multiply", "Light and colour then vary apart: cells can move under a light that stays, a painter can relight cells, and the finish dithers the shading."},
    {"staggered-plates", "gap rows cut the cell columns, mostly with no gap beside them in the next column", "recipe: strips (restack whole plates, cut only at their gaps)", "Bark, planks and brick courses run across cells; swapping cells would cut a plate mid-length."},
    {"framed-cells", "cell edges are over 25% darker than cell middles, and no plates run across cells", "recipe: cells (whole cells move), no quilting", "A framed cell holds one whole object (a rosette, a pillow): a seam through it always shows."},
    {"open-texture", "no frames and no plates: a continuous texture", "recipe: cells, then quilt 40% of them along their darkest seam", "Without frames a seam can wander through the darkest pixels and hide, making cells the exemplar never had."},
    {"banded-light", "the block's rows change light by more than 25% down the block (a snow bank, a lit wall)", "cells stay in their own row (band 0) and plates within a row of where they were (band 1), colour and light together", "The banding belongs to the place in the block; a cell's own light (its leaf's highlight, its pillow's top) belongs to the cell, so the two never part. A plate is a cell long or more and carries its own shading, so a row's drift keeps the banding within a cell."},
    {"two-hues", "the cells' chroma splits into two clusters more than 12 apart, after each row's mean is removed", "recipe: lean 20% of cells to the other hue; the albedo keeps at least 32 colours, 16 or so a hue", "Autumn's reds among oranges, light and deep greens: a cell's hue is part of what varies. A leaning cell trades each colour for the other hue's of nearest light, so each hue needs a full ramp or leaned cells flatten."},
};

MaterialLayer moved(const char* layer, double band) {
  MaterialLayer s;
  s.layer = layer;
  s.band = band;
  return s;
}
MaterialLayer shared(const char* layer, double share) {
  MaterialLayer s;
  s.layer = layer;
  s.share = share;
  return s;
}

}  // namespace

std::span<const RuleText> sheet_rules() { return kSheetRules; }
std::span<const RuleText> block_rules() { return kBlockRules; }

MaterialPlan plan_material(const SheetEvidence& sheet, std::span<const BlockEvidence> blocks) {
  const int painted = static_cast<int>(js::max(4, js::min(24, std::floor(sheet.cellTexels / 1.5))));
  std::string rule;
  MaterialPlan out;
  std::optional<PlanFinish> finish;
  if (sheet.transparent) {
    rule = "sprite-sheet";
    out.plan.pixels = sheet.knee ? static_cast<int>(*sheet.knee) : painted;
    out.plan.sample = "mode";
  } else if (sheet.knee) {
    rule = "pixel-art-source";
    out.plan.pixels = static_cast<int>(*sheet.knee);
    out.plan.sample = "mode";
  } else {
    rule = "painted-source";
    out.plan.pixels = painted;
    out.plan.sample = "mean";
    finish = PlanFinish{"bayer4", 0.35, true, {16, 24, 32}};
  }
  out.fired.sheet = rule;
  for (const BlockEvidence& e : blocks) {
    FamilyPlan plan;
    plan.albedoColours = {16, 24, 32, 48, 64, 96, 128};
    plan.finish = finish;
    std::vector<std::string> ids;
    const bool plated = e.gaps > 0 && e.staggeredGaps > 0.6;
    if (rule == "painted-source" && e.lightStrength > 0.06) {
      plan.lightLayer = true;
      plan.lightScale = 4;
      ids.push_back("separable-light");
    }
    if (plated) {
      plan.recipe.push_back(moved("strips", 1));
      ids.push_back("staggered-plates");
    }
    if (!plated && e.rimContrast > 0.25) {
      plan.recipe.push_back(moved("cells", 1));
      ids.push_back("framed-cells");
    }
    if (!plated && e.rimContrast <= 0.25) {
      plan.recipe.push_back(moved("cells", 1));
      plan.recipe.push_back(shared("quilt", 0.4));
      ids.push_back("open-texture");
    }
    if (e.rowLightRange > 0.25) {
      for (MaterialLayer& step : plan.recipe) {
        if (step.layer == "cells") step.band = 0;
        else if (step.layer == "strips") step.band = 1;
      }
      ids.push_back("banded-light");
    }
    if (e.hueSplit >= 12) {
      std::erase_if(plan.albedoColours, [](int c) { return c < 32; });
      MaterialLayer step = shared("lean", 0.2);
      if (plan.lightLayer) step.target = "albedo";
      plan.recipe.push_back(std::move(step));
      ids.push_back("two-hues");
    }
    plan.compose = {{"albedo", "base", std::nullopt}};
    if (plan.lightLayer) plan.compose.push_back({"light", "multiply", std::nullopt});
    out.fired.blocks.push_back(std::move(ids));
    out.plan.families.push_back(std::move(plan));
  }
  return out;
}

}  // namespace keel::materials
