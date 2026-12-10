// The ground's memory of being moved, a grid of damped springs stepped at a fixed rate: packages/flora/src/motion.ts.
#include <algorithm>
#include <cmath>
#include <stdexcept>

#include "keel/dmath.hpp"
#include "keel/flora.hpp"
#include "keel/js_math.hpp"
#include "keel/jsmath.hpp"
#include "keel/plain.hpp"

namespace keel::flora {
namespace {

using lit::Vector4;
constexpr double kStep = 1.0 / 60.0, kRest = 1e-4;
constexpr int kMaxSteps = 6;

lit::Uniform& named(lit::Uniforms& all, std::string_view name) {
  for (auto& [key, value] : all)
    if (key == name) return value;
  throw std::runtime_error("No uniform " + std::string(name) + ".");
}

}  // namespace

FloraMotion::FloraMotion(const FloraMotionSpec& spec) : spec_(spec) {
  const auto [x0, z0, x1, z1] = spec_.bounds;
  if (!(x1 > x0 && z1 > z0)) throw std::range_error("A motion field needs bounds with some size.");
  const double cells = spec_.cells;
  if (cells != std::floor(cells) || cells < 4 || cells > 512) throw std::range_error("A motion field is 4..512 cells on a side.");
  n_ = static_cast<int>(cells);
  fade_ = jsmath::exp(-kStep / js::max(0.05, spec_.recovery));
  sx_ = n_ / (x1 - x0);
  sz_ = n_ / (z1 - z0);
  const std::size_t all = static_cast<std::size_t>(n_) * n_;
  for (auto* field : {&dx_, &dz_, &vx_, &vz_, &press_, &fx_, &fz_}) field->assign(all, 0);
  bytes_.assign(all * 4, 0);
  for (std::size_t i = 0; i < all; i += 1) {
    bytes_[i * 4] = 128;
    bytes_[i * 4 + 1] = 128;
    bytes_[i * 4 + 3] = 255;
  }
  attach();
}

void FloraMotion::attach() {
  lit::TextureOptions options = lit::DataTexture::data_options();
  options.magFilter = "linear";
  options.minFilter = "linear";
  const std::vector<double> values(bytes_.begin(), bytes_.end());
  texture_ = std::make_shared<lit::DataTexture>(lit::TypedArray(lit::ArrayKind::u8, values), n_, n_, options);
  texture_->needsUpdate();
  const auto [x0, z0, x1, z1] = spec_.bounds;
  uniforms_ = std::make_shared<lit::Uniforms>(lit::Uniforms{
      {"uFloraWind", {Vector4(0, 1, 0, 0)}},
      {"uFloraFrame", {Vector4(x0, z0, 1 / (x1 - x0), 1 / (z1 - z0))}},
      {"uFloraMotion", {lit::TexturePtr(texture_)}},
  });
}

template <class Visit>
void FloraMotion::under(double x, double z, double radius, Visit visit) {
  const double x0 = spec_.bounds[0], z0 = spec_.bounds[1];
  const int i0 = static_cast<int>(js::max(0, std::floor((x - radius - x0) * sx_))), i1 = static_cast<int>(js::min(n_ - 1, std::ceil((x + radius - x0) * sx_)));
  const int j0 = static_cast<int>(js::max(0, std::floor((z - radius - z0) * sz_))), j1 = static_cast<int>(js::min(n_ - 1, std::ceil((z + radius - z0) * sz_)));
  for (int j = j0; j <= j1; j += 1) {
    for (int i = i0; i <= i1; i += 1) {
      const double wx = x0 + (i + 0.5) / sx_ - x, wz = z0 + (j + 0.5) / sz_ - z, d = dhypot(wx, wz);
      if (d >= radius) continue;
      const double u = js::min(1, js::max(0, (d - radius * 0.3) / (radius * 0.7)));
      const double w = 1 - u * u * (3 - 2 * u);
      visit(j * n_ + i, w, d > 1e-5 ? wx / d : 0, d > 1e-5 ? wz / d : 0);
    }
  }
}

void FloraMotion::solve() {
  const int n = n_;
  const double k = spec_.stiffness, c = spec_.damping, q = spec_.coupling;
  std::fill(fx_.begin(), fx_.end(), 0.f);
  std::fill(fz_.begin(), fz_.end(), 0.f);
  for (const FloraBody& body : bodies_) {
    const double strength = body.strength, drag = 1.6 * strength;
    under(body.x, body.z, body.radius, [&](int i, double w, double ax, double az) {
      fx_[i] = static_cast<float>(static_cast<double>(fx_[i]) + (ax * 0.9 * strength * k + body.vx * drag * k * 0.1) * w);
      fz_[i] = static_cast<float>(static_cast<double>(fz_[i]) + (az * 0.9 * strength * k + body.vz * drag * k * 0.1) * w);
      press_[i] = static_cast<float>(js::max(static_cast<double>(press_[i]), js::min(1, w * strength)));
    });
  }
  double energy = static_cast<double>(bodies_.size());
  for (int j = 0; j < n; j += 1) {
    for (int i = 0; i < n; i += 1) {
      const int o = j * n + i;
      const int l = i > 0 ? o - 1 : o, r = i < n - 1 ? o + 1 : o, d = j > 0 ? o - n : o, u = j < n - 1 ? o + n : o;
      const double ox = dx_[o], oz = dz_[o];
      const double lx = static_cast<double>(dx_[l]) + dx_[r] + dx_[d] + dx_[u] - 4 * ox, lz = static_cast<double>(dz_[l]) + dz_[r] + dz_[d] + dz_[u] - 4 * oz;
      vx_[o] = static_cast<float>(static_cast<double>(vx_[o]) + (static_cast<double>(fx_[o]) - k * ox - c * static_cast<double>(vx_[o]) + q * lx) * kStep);
      vz_[o] = static_cast<float>(static_cast<double>(vz_[o]) + (static_cast<double>(fz_[o]) - k * oz - c * static_cast<double>(vz_[o]) + q * lz) * kStep);
      const double vxo = vx_[o], vzo = vz_[o];
      energy += vxo * vxo + vzo * vzo + ox * ox + oz * oz;
    }
  }
  for (int o = 0; o < n * n; o += 1) {
    dx_[o] = static_cast<float>(static_cast<double>(dx_[o]) + static_cast<double>(vx_[o]) * kStep);
    dz_[o] = static_cast<float>(static_cast<double>(dz_[o]) + static_cast<double>(vz_[o]) * kStep);
    press_[o] = static_cast<float>(static_cast<double>(press_[o]) * fade_);
    energy += press_[o];
  }
  awake_ = energy > kRest * n;
}

void FloraMotion::upload() {
  const int all = n_ * n_;
  for (int o = 0; o < all; o += 1) {
    bytes_[o * 4] = static_cast<std::uint8_t>(128 + jsmath::round(js::max(-1, js::min(1, static_cast<double>(dx_[o]))) * 127));
    bytes_[o * 4 + 1] = static_cast<std::uint8_t>(128 + jsmath::round(js::max(-1, js::min(1, static_cast<double>(dz_[o]))) * 127));
    bytes_[o * 4 + 2] = static_cast<std::uint8_t>(jsmath::round(js::min(1, static_cast<double>(press_[o])) * 255));
  }
  texture_->image()->data->bytes = bytes_;
  texture_->needsUpdate();
}

void FloraMotion::setWind(double strength, double direction) {
  auto& wind = std::get<Vector4>(named(*uniforms_, "uFloraWind").value);
  wind.x = js::max(0, strength);
  wind.y = jsmath::cos(direction);
  wind.z = jsmath::sin(direction);
}

void FloraMotion::setTime(double seconds) { std::get<Vector4>(named(*uniforms_, "uFloraWind").value).w = seconds; }

void FloraMotion::setBodies(std::vector<FloraBody> bodies) {
  bodies_ = std::move(bodies);
  if (!bodies_.empty()) awake_ = true;
}

void FloraMotion::impact(const FloraImpact& blow) {
  const double strength = blow.strength;
  under(blow.x, blow.z, blow.radius, [&](int i, double w, double ax, double az) {
    vx_[i] = static_cast<float>(static_cast<double>(vx_[i]) + (blow.direction ? jsmath::cos(*blow.direction) : ax) * w * strength * 9);
    vz_[i] = static_cast<float>(static_cast<double>(vz_[i]) + (blow.direction ? jsmath::sin(*blow.direction) : az) * w * strength * 9);
    press_[i] = static_cast<float>(js::min(1, static_cast<double>(press_[i]) + w * strength * 0.8));
  });
  awake_ = true;
}

void FloraMotion::step(double dt) {
  if (!awake_) {
    carry_ = 0;
    return;
  }
  carry_ = js::min(carry_ + js::max(0, dt), kStep * kMaxSteps);
  bool moved = false;
  while (carry_ >= kStep) {
    carry_ -= kStep;
    solve();
    moved = true;
  }
  if (moved) upload();
}

std::array<double, 3> FloraMotion::at(double x, double z) const {
  const double i = std::floor((x - spec_.bounds[0]) * sx_), j = std::floor((z - spec_.bounds[1]) * sz_);
  if (i < 0 || j < 0 || i >= n_ || j >= n_) return {0, 0, 0};
  const std::size_t o = static_cast<std::size_t>(j * n_ + i);
  return {dx_[o], dz_[o], press_[o]};
}

Bytes FloraMotion::save() const {
  PlainWriter w;
  w.value(spec_);
  w.value(carry_);
  w.value<std::uint8_t>(awake_ ? 1 : 0);
  for (const auto* field : {&dx_, &dz_, &vx_, &vz_, &press_}) w.array(*field);
  w.array(bytes_);
  w.array(bodies_);
  const auto& wind = std::get<Vector4>(named(*uniforms_, "uFloraWind").value);
  w.value(std::array<double, 4>{wind.x, wind.y, wind.z, wind.w});
  return w.take();
}

std::shared_ptr<FloraMotion> FloraMotion::load(std::span<const std::uint8_t> bytes) {
  PlainReader r(bytes);
  auto m = std::make_shared<FloraMotion>(r.value<FloraMotionSpec>());
  m->carry_ = r.value<double>();
  m->awake_ = r.value<std::uint8_t>() != 0;
  for (auto* field : {&m->dx_, &m->dz_, &m->vx_, &m->vz_, &m->press_}) *field = r.array<float>();
  m->bytes_ = r.array<std::uint8_t>();
  m->bodies_ = r.array<FloraBody>();
  const auto wind = r.value<std::array<double, 4>>();
  std::get<Vector4>(named(*m->uniforms_, "uFloraWind").value) = Vector4(wind[0], wind[1], wind[2], wind[3]);
  m->texture_->image()->data->bytes = m->bytes_;
  return m;
}

}  // namespace keel::flora
