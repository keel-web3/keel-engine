// keel/bake's draw-mesh.ts data preparation, mesh-instances.ts's rule and bloom.ts's has_bloom.
#include <algorithm>
#include <cmath>
#include <limits>

#include "keel/bake_draw.hpp"
#include "keel/bake_indexed.hpp"
#include "keel/colour.hpp"
#include "keel/dmath.hpp"
#include "keel/js_math.hpp"
#include "keel/jsmath.hpp"

namespace keel {
namespace {

using js::max;
using js::min;
constexpr double inf = std::numeric_limits<double>::infinity();
using MatrixRef = std::shared_ptr<const std::array<double, 16>>;

double geometry_bytes(const LookMesh& m) {
  return 4.0 * static_cast<double>(m.positions.size() + m.normals.size() + m.attrs.size() + m.bodies.size() + m.indices.size() + (m.facade ? m.facade->size() : 0) + (m.capsule_shader ? m.capsule_shader->a.size() + m.capsule_shader->b.size() : 0));
}
Span span_of(const MatrixRef& m) { return Span(m->data(), 16); }
Span low(const Bounds& b) { return Span(b.data(), 3); }
Span high(const Bounds& b) { return Span(b.data() + 3, 3); }

bool same_region_land_state(const MeshDraw& a, const MeshDraw& b, double count) {
  if (!a.region_land_batch || !b.region_land_batch || !a.seam || *a.seam == 0 || a.seam != b.seam || !a.range || !b.range) return false;
  if (a.mesh != b.mesh || a.matrix != b.matrix || a.look != b.look || a.bloom != b.bloom || a.chunk != b.chunk) return false;
  const auto only_region_fields = [](const MeshDraw& d) { return !d.lod && !d.anchor && !d.parts && !d.glow && !d.owner && !d.light && !d.flash && !d.fade && !d.snow && !d.wipe && !d.fade_invert && !d.marked; };
  if (!only_region_fields(a) || !only_region_fields(b)) return false;
  const double ao = (*a.range)[0], an = (*a.range)[1], bo = (*b.range)[0], bn = (*b.range)[1];
  return ao >= 0 && an > 0 && bo >= 0 && bn > 0 && ao + an == bo && bo + bn <= count;
}

struct Selected {
  const MeshDraw* draw = nullptr;
  std::string mesh;
  int shader = -1;
  std::optional<std::string> polygon;
};

MeshPlan plan(const MeshTable& T, const Projection& proj, double view_yaw, std::span<const MeshDraw> input, const MeshPlanStyle& style, double W, double H) {
  MeshPlan P;
  P.view = proj;
  MeshPlanStats& stats = P.stats;
  const bool persp = proj.persp;
  std::vector<std::pair<const MeshDraw*, Bounds>> posed;
  const auto bounds_for = [&](const MeshDraw& d, const std::string& mesh) -> Bounds {
    const MeshTable::Geometry& g = *T.find(mesh);
    if (d.range && d.range_bounds && !d.parts) return *d.range_bounds;
    if (!d.parts || d.parts->size() < 16) return g.bounds;
    for (const auto& q : posed) if (q.first == &d) return q.second;
    const Bounds b = posed_bounds(g.parts, *d.parts);
    posed.emplace_back(&d, b);
    return b;
  };
  std::vector<const MeshDraw*> submitted, shown;
  for (const MeshDraw& d : input) {
    const MeshTable::Geometry* g = T.find(d.mesh);
    if (g && g->count > 0 && d.fade.value_or(1) > 0 && (d.range ? (*d.range)[1] : 1) > 0) submitted.push_back(&d);
  }
  if (style.cull) {
    const Planes planes = frustum_of(proj);
    for (const MeshDraw* d : submitted) {
      const Bounds b = bounds_for(*d, d->mesh);
      const MeshTable::Geometry& g = *T.find(d->mesh);
      const double a = d->lod ? d->lod->error : 0, c = !d->parts && !d->range && style.shader_lod != ShaderLodMode::off && g.candidate >= 0 ? g.error : 0, lod_error = max(a, c);
      const std::array<double, 16>& m = *d->matrix;
      const double pad = lod_error != 0 ? lod_error * dhypot(std::array<double, 9>{m[0], m[1], m[2], m[4], m[5], m[6], m[8], m[9], m[10]}) : 0;
      if (visible(planes, low(b), high(b), span_of(d->matrix), pad)) shown.push_back(d);
    }
  } else shown = submitted;
  stats.drawn = static_cast<double>(shown.size());
  stats.culled = static_cast<double>(input.size() - shown.size());
  if (shown.empty() && !style.after) {
    P.empty = true;
    return P;
  }
  const bool automatic = style.shader_lod != ShaderLodMode::on;
  std::vector<char> prospects(shown.size() + 1, 0);
  if (automatic && style.shader_lod != ShaderLodMode::off && style.lod && T.analytic_ready() && shown.size() >= 8) {
    std::size_t start = 0;
    for (std::size_t i = 0; i <= shown.size(); i += 1) {
      bool prospect = false;
      if (i < shown.size()) {
        const MeshDraw& d = *shown[i];
        const MeshTable::Geometry& fine = *T.find(d.mesh);
        const bool explicit_shader = d.lod && d.lod->shader;
        const MeshTable::Geometry* gpu = explicit_shader ? T.find(d.lod->shader->mesh) : fine.candidate >= 0 ? &T.geometry(fine.candidate) : nullptr;
        prospect = !d.parts && !d.range && gpu && gpu->analytic && fine.count >= 4096 * 3 && gpu->count < fine.count * .75 && shader_lod_footprint_eligible(proj, low(fine.bounds), high(fine.bounds), span_of(d.matrix), explicit_shader ? d.lod->shader->max_pixels : fine.max_pixels);
      }
      if (!prospect) {
        if (i - start >= 8) std::fill(prospects.begin() + static_cast<std::ptrdiff_t>(start), prospects.begin() + static_cast<std::ptrdiff_t>(i), 1);
        start = i + 1;
      }
    }
  }
  std::vector<Selected> draws;
  for (std::size_t index = 0; index < shown.size(); index += 1) {
    const MeshDraw& d = *shown[index];
    Selected out{&d, d.mesh, -1, std::nullopt};
    if (!style.lod || d.parts || d.range) {
      draws.push_back(std::move(out));
      continue;
    }
    const MeshTable::Geometry& fine = *T.find(d.mesh);
    const MeshTable::Geometry* coarse = d.lod ? T.find(d.lod->mesh) : nullptr;
    const bool polygon = d.lod && coarse && projected_mesh_error(proj, low(fine.bounds), high(fine.bounds), span_of(d.matrix), d.lod->error) < .25;
    if (style.shader_lod != ShaderLodMode::off && T.analytic_ready() && (!automatic || prospects[index] == 1)) {
      const bool explicit_shader = d.lod && d.lod->shader;
      int gpu = -1;
      if (explicit_shader) {
        const int id = T.id_of(d.lod->shader->mesh);
        if (id >= 0 && T.geometry(id).analytic) gpu = id;
      } else if (fine.candidate >= 0) gpu = fine.candidate;
      const double against = polygon ? coarse->count : fine.count;
      if (gpu >= 0 && (!automatic || against >= 4096 * 3) && T.geometry(gpu).count < against * .75 && shader_lod_eligible(proj, low(fine.bounds), high(fine.bounds), span_of(d.matrix), explicit_shader ? d.lod->shader->error : fine.error, explicit_shader ? d.lod->shader->max_pixels : fine.max_pixels)) {
        stats.reduced += 1;
        stats.shader_reduced += 1;
        out.shader = gpu;
        if (polygon) out.polygon = d.lod->mesh;
        draws.push_back(std::move(out));
        continue;
      }
    }
    if (polygon) {
      stats.reduced += 1;
      out.mesh = d.lod->mesh;
    }
    draws.push_back(std::move(out));
  }
  // A run of eight, or the pipeline switches cost more than the vertices saved.
  if (automatic && stats.shader_reduced != 0) {
    for (std::size_t start = 0; start < draws.size();) {
      if (draws[start].shader < 0) {
        start += 1;
        continue;
      }
      std::size_t end = start + 1;
      while (end < draws.size() && draws[end].shader >= 0) end += 1;
      if (end - start < 8) for (std::size_t i = start; i < end; i += 1) {
        const Selected d = draws[i];
        draws[i] = Selected{shown[i], d.polygon ? *d.polygon : shown[i]->mesh, -1, std::nullopt};
        stats.shader_reduced -= 1;
        if (!d.polygon) stats.reduced -= 1;
      }
      start = end;
    }
  }
  const V3d sun = style.sun ? *style.sun : default_mesh_sun(proj, view_yaw);
  double sl = dhypot(sun[0], sun[1], sun[2]);
  if (sl == 0 || std::isnan(sl)) sl = 1;
  P.sun = {sun[0] / sl, sun[1] / sl, sun[2] / sl};
  const double shadow_k = style.shadows ? max(0.0, min(1.0, style.shadow_strength.value_or(0.75))) : 0;
  const double size = max(256.0, min(4096.0, style.shadow_size.value_or(1024)));
  std::vector<ShadowBox> receivers, candidates;
  const auto box = [&](const MeshDraw& d) {
    ShadowBox b;
    b.matrix = *d.matrix;
    b.bounds = bounds_for(d, d.mesh);
    return b;
  };
  for (const MeshDraw* d : shown) receivers.push_back(box(*d));
  for (const MeshDraw* d : submitted) candidates.push_back(box(*d));
  std::optional<ShadowView> shadow;
  if (shadow_k > 0) shadow = shadow_view(receivers, candidates, sun, size, style.shadow_cull);
  stats.shadow_drawn = shadow ? static_cast<double>(shadow->casters.size()) : 0;
  P.shadow_k = shadow ? shadow_k : 0;
  if (shadow) {
    P.sun_matrix = shadow->matrix;
    std::array<double, 16> light{};
    for (std::size_t i = 0; i < 16; i += 1) light[i] = static_cast<double>(shadow->matrix[i]);
    for (const std::size_t at : shadow->casters) {
      const MeshDraw& d = *submitted[at];
      int gid = T.id_of(d.mesh);
      const MeshTable::Geometry* g = &T.geometry(gid);
      if (style.shadow_lod && d.lod && !d.parts && !d.range && !g->analytic) {
        const int cid = T.id_of(d.lod->mesh);
        if (cid >= 0 && !T.geometry(cid).analytic && T.geometry(cid).count < g->count * .75) {
          const ShadowError budget = shadow_mesh_error(light, span_of(d.matrix), low(g->bounds), high(g->bounds), d.lod->error, size);
          if (budget.pixels < .25 && budget.depth < .00012) {
            gid = cid;
            g = &T.geometry(cid);
            stats.shadow_reduced += 1;
          }
        }
      }
      const double off = d.range ? (*d.range)[0] : 0, cnt = d.range ? (*d.range)[1] : g->count, count = max(0.0, min(cnt, g->count - off));
      P.shadows.push_back({gid, off, count, d.matrix, d.parts && d.parts->size() >= 16 ? d.parts : nullptr});
      stats.shadow_triangles += count / 3;
    }
  }
  // Draws sharing a seam write the first one's id: one surface to the outline.
  std::vector<std::pair<double, double>> seams;
  for (std::size_t i = 0; i < draws.size(); i += 1) {
    const std::optional<double>& seam = draws[i].draw->seam;
    if (!seam || *seam == 0) continue;
    const bool seen = std::any_of(seams.begin(), seams.end(), [&](const auto& q) { return q.first == *seam; });
    if (!seen) seams.emplace_back(*seam, static_cast<double>(i));
  }
  const auto draw_id = [&](const MeshDraw& d, std::size_t i) {
    if (d.seam && *d.seam != 0) for (const auto& q : seams) if (q.first == *d.seam) return q.second;
    return static_cast<double>(i);
  };
  const auto gpu_of = [&](const Selected& q) { return q.shader >= 0 ? q.shader : T.id_of(q.mesh); };
  const auto anchor_of = [&](const MeshDraw& d) -> V3d {
    if (d.anchor) return {(*d.anchor)[0], (*d.anchor)[1], (*d.anchor)[2]};
    const std::array<double, 16>& m = *d.matrix;
    return {m[12], m[13], m[14]};
  };
  double triangles = 0;
  for (std::size_t i = 0; i < draws.size(); i += 1) {
    const MeshDraw& d = *draws[i].draw;
    const int gid = gpu_of(draws[i]);
    const MeshTable::Geometry& g = T.geometry(gid);
    int instances = 1;
    if (style.mesh_instances && T.batch_ready(g.analytic)) {
      while (instances < kMeshInstanceLimit && i + static_cast<std::size_t>(instances) < draws.size()) {
        const Selected& next = draws[i + static_cast<std::size_t>(instances)];
        if (gpu_of(next) != gid || !compatible_mesh_instances(d, *next.draw)) break;
        instances += 1;
      }
      if (instances < 4) instances = 1;
    }
    const bool batch = instances > 1;
    MeshSubmission S;
    S.geometry = gid;
    S.instances = instances;
    S.analytic = g.analytic;
    if (g.analytic) S.analytic_bounds = g.analytic_bounds;
    const V3d at = anchor_of(d);
    const V3d a = proj.project(at);
    const double ax = a[0], ay = a[1], sx = std::floor(ax + 0.5), sy = std::floor(ay + 0.5);
    if (!batch) {
      S.model = d.matrix;
      S.snap = {persp ? 0 : sx - ax, persp ? 0 : -(sy - ay)};
      S.anchor = {sx, sy};
      S.look = d.look;
      S.draw = draw_id(d, i);
    }
    S.owner = d.owner.value_or(0);
    S.chunk = max(1.0, min(31.0, js_round(d.chunk.value_or(1))));
    S.marked = d.marked ? 1 : 0;
    S.snow = style.weather ? max(0.0, min(1.0, d.snow.value_or(1))) : 0;
    S.wipe = d.wipe ? *d.wipe : std::array<double, 2>{-1, 0};
    S.fx = {d.light.value_or(1), d.flash.value_or(0), d.fade_invert ? -d.fade.value_or(1) : d.fade.value_or(1), style.ambient};
    S.glow = d.glow;
    if (d.parts && d.parts->size() >= 16) S.parts = d.parts;
    const double off = d.range ? (*d.range)[0] : 0, cnt = d.range ? (*d.range)[1] : g.count;
    double n = max(0.0, min(cnt, g.count - off));
    if (style.region_land_batch && d.region_land_batch && d.range && n == cnt) {
      while (i + 1 < draws.size() && same_region_land_state(*draws[i].draw, *draws[i + 1].draw, g.count)) {
        i += 1;
        n += (*draws[i].draw->range)[1];
      }
    }
    S.offset = off;
    S.count = n;
    if (batch) {
      S.batch_at = P.batch.size();
      for (int j = 0; j < instances; j += 1) {
        const std::size_t row = i + static_cast<std::size_t>(j);
        const MeshDraw& item = *draws[row].draw;
        const V3d spot = proj.project(anchor_of(item));
        const double x = spot[0], y = spot[1], xx = std::floor(x + .5), yy = std::floor(y + .5);
        const std::size_t base = P.batch.size();
        P.batch.resize(base + 24, 0);
        for (std::size_t k = 0; k < 16; k += 1) P.batch[base + k] = static_cast<float>((*item.matrix)[k]);
        P.batch[base + 16] = static_cast<float>(item.look);
        P.batch[base + 17] = static_cast<float>(draw_id(item, row));
        P.batch[base + 18] = static_cast<float>(persp ? 0 : xx - x);
        P.batch[base + 19] = static_cast<float>(persp ? 0 : -(yy - y));
        P.batch[base + 20] = static_cast<float>(xx);
        P.batch[base + 21] = static_cast<float>(yy);
      }
      stats.instanced += instances;
      i += static_cast<std::size_t>(instances - 1);
    }
    stats.submissions += 1;
    triangles += n / 3 * instances;
    P.submissions.push_back(std::move(S));
  }
  stats.triangles = triangles;
  for (const Selected& q : draws) P.chunk_max = max(P.chunk_max, min(31.0, js_round(q.draw->chunk.value_or(1))));
  const double reach = style.bloom;
  bool any = false;
  const auto burns = [](const MeshDraw& d) { return d.bloom && has_bloom(*d.bloom); };
  for (const Selected& q : draws) {
    P.bloom_rows.push_back(q.draw->bloom);
    any = any || burns(*q.draw);
  }
  if (reach > 0 && style.bloom_scissor) {
    double left = W, bottom = H, right = 0, top = 0;
    for (const Selected& q : draws) {
      const MeshDraw& d = *q.draw;
      if (!burns(d)) continue;
      if (d.seam && *d.seam != 0) {
        left = bottom = 0;
        right = W;
        top = H;
        break;
      }
      const Bounds b = bounds_for(d, q.mesh);
      const std::array<double, 4> r = screen_bounds(proj, low(b), high(b), span_of(d.matrix), min(static_cast<double>(kBloomReach), js_round(reach)) + 1);
      if (r[2] == 0 || r[3] == 0 || std::isnan(r[2]) || std::isnan(r[3])) continue;
      left = min(left, r[0]);
      bottom = min(bottom, r[1]);
      right = max(right, r[0] + r[2]);
      top = max(top, r[1] + r[3]);
    }
    P.bloom_rect = std::array<double, 4>{left, bottom, max(0.0, right - left), max(0.0, top - bottom)};
  }
  stats.bloom_pixels = reach > 0 && any ? (P.bloom_rect ? (*P.bloom_rect)[2] * (*P.bloom_rect)[3] : W * H) : 0;
  return P;
}

}  // namespace

bool has_bloom(std::span<const double> row) {
  const std::size_t end = std::min(row.size(), static_cast<std::size_t>(kSlots * 4));
  for (std::size_t i = 3; i < end; i += 4) if (js_round(row[i] * 255) > 0) return true;
  return false;
}

bool compatible_mesh_instances(const MeshDraw& a, const MeshDraw& b) {
  return !a.parts && !b.parts && !a.range && !b.range && !a.region_land_batch && !b.region_land_batch && a.glow == b.glow && a.owner.value_or(0) == b.owner.value_or(0) && a.light.value_or(1) == b.light.value_or(1) && a.flash.value_or(0) == b.flash.value_or(0) && a.fade.value_or(1) == b.fade.value_or(1) && a.fade_invert == b.fade_invert && a.chunk.value_or(1) == b.chunk.value_or(1) && a.marked == b.marked && a.snow.value_or(1) == b.snow.value_or(1) && (a.wipe ? (*a.wipe)[0] : -1) == (b.wipe ? (*b.wipe)[0] : -1) && (a.wipe ? (*a.wipe)[1] : 0) == (b.wipe ? (*b.wipe)[1] : 0);
}

BloomPlan plan_bloom(const BloomPlanInput& in) {
  constexpr double tile = 16, reduce = 4;
  BloomPlan P;
  bool any = false;
  for (const auto& row : in.rows) any = any || (row && has_bloom(*row));
  if (!(in.reach > 0) || !any || (in.rect && ((*in.rect)[2] == 0 || (*in.rect)[3] == 0))) return P;
  const std::size_t n = in.rows.size(), slots = static_cast<std::size_t>(kSlots);
  std::vector<std::uint8_t> table(n * slots * 4, 0);
  for (std::size_t i = 0; i < n; i += 1) {
    if (!in.rows[i]) continue;
    const std::vector<double>& row = *in.rows[i];
    for (std::size_t s = 0; s < slots && s * 4 + 3 < row.size(); s += 1) for (std::size_t c = 0; c < 4; c += 1) table[(i * slots + s) * 4 + c] = static_cast<std::uint8_t>(max(0.0, min(255.0, js_round(row[s * 4 + c] * 255))));
  }
  const std::array<double, 4> full{0, 0, in.width, in.height}, r = in.rect ? *in.rect : full, c = in.clip ? *in.clip : full;
  const double x = max(r[0], c[0]), y = max(r[1], c[1]), w = max(0.0, min(r[0] + r[2], c[0] + c[2]) - x), h = max(0.0, min(r[1] + r[3], c[1] + c[3]) - y);
  P.table = std::move(table);
  P.rows = n;
  if (w == 0 || h == 0) return P;
  P.draws = true;
  P.area = {x, y, w, h};
  P.scissored = in.rect.has_value() || in.clip.has_value();
  const double radius = max(0.0, min(static_cast<double>(kBloomReach), js_round(in.reach)));
  P.radius = radius;
  P.separable = in.separable && in.cache && radius > 1 && w * h >= 4096;
  P.cached = in.cache && radius > 1 && w * h >= 4096;
  if (P.cached) {
    const double tx = std::floor(x / tile), ty = std::floor(y / tile), tr = std::ceil((x + w) / tile), tt = std::ceil((y + h) / tile), step = P.separable ? 1 : reduce;
    const double sx = max(0.0, std::floor((tx * tile - radius) / step) * step), sy = max(0.0, std::floor((ty * tile - radius) / step) * step);
    const double ex = min(in.width, std::ceil((tr * tile + radius) / step) * step), ey = min(in.height, std::ceil((tt * tile + radius) / step) * step);
    P.emission = {sx, sy, ex - sx, ey - sy};
    P.mask_size = {std::ceil(in.width / tile), std::ceil(in.height / tile)};
    if (P.separable) P.horizontal = {x, sy, w, min(in.height, y + h + radius) - sy};
    else {
      P.reduced_size = {std::ceil(in.width / reduce), std::ceil(in.height / reduce)};
      P.reduction = {sx / reduce, sy / reduce, std::ceil(ex / reduce) - sx / reduce, std::ceil(ey / reduce) - sy / reduce};
      P.mask = {tx, ty, tr - tx, tt - ty};
    }
  }
  return P;
}

int MeshTable::upload(const LookMesh& mesh) {
  Geometry g;
  g.count = static_cast<double>(mesh.indices.size());
  g.bytes = geometry_bytes(mesh);
  g.bounds = {inf, inf, inf, -inf, -inf, -inf};
  for (std::size_t v = 0; v + 2 < mesh.positions.size(); v += 3) for (std::size_t a = 0; a < 3; a += 1) {
    const double q = static_cast<double>(mesh.positions[v + a]);
    if (q < g.bounds[a]) g.bounds[a] = q;
    if (q > g.bounds[a + 3]) g.bounds[a + 3] = q;
  }
  g.parts = part_bounds(mesh);
  g.analytic = mesh.capsule_shader != nullptr;
  if (mesh.capsule_shader) g.analytic_bounds = mesh.capsule_shader->bounds;
  const int id = static_cast<int>(all_.size());
  all_.push_back(std::move(g));
  if (mesh.capsule_shader) analytic_ = true;
  if (prepared_) {
    if (mesh.capsule_shader) analytic_batch_ = true;
    else batch_ = true;
  }
  if (shader_lod_ && mesh.shader_detail) {
    analytic_ = true;
    const int candidate = upload(mesh.shader_detail->mesh);
    Geometry& held = all_[static_cast<std::size_t>(id)];
    held.candidate = candidate;
    held.error = mesh.shader_detail->error;
    held.max_pixels = mesh.shader_detail->max_pixels;
  }
  return id;
}
void MeshTable::set(const std::string& key, const LookMesh* mesh) {
  for (std::size_t i = 0; i < keys_.size(); i += 1) if (keys_[i].first == key) {
    keys_.erase(keys_.begin() + static_cast<std::ptrdiff_t>(i));
    break;
  }
  if (mesh) {
    const int id = upload(*mesh);
    keys_.emplace_back(key, id);
  }
}
void MeshTable::prepare_instances() {
  prepared_ = true;
  batch_ = true;
  if (analytic_) analytic_batch_ = true;
}
int MeshTable::id_of(const std::string& key) const {
  for (const auto& q : keys_) if (q.first == key) return q.second;
  return -1;
}
const MeshTable::Geometry* MeshTable::find(const std::string& key) const {
  const int id = id_of(key);
  return id < 0 ? nullptr : &all_[static_cast<std::size_t>(id)];
}

MeshPlan plan_mesh_draw(const MeshTable& table, const Projection& view, std::span<const MeshDraw> draws, const MeshPlanStyle& style, double width, double height) {
  return plan(table, view, jsmath::atan2(view.forward[0], view.forward[2]), draws, style, width, height);
}
MeshPlan plan_mesh_draw(const MeshTable& table, const PixelView& view, std::span<const MeshDraw> draws, const MeshPlanStyle& style, double width, double height) {
  return plan(table, projection_of(shot_of_view(view), width, height, max(width, height) / view.pixels_per_metre * 4), view.yaw, draws, style, width, height);
}

}  // namespace keel
