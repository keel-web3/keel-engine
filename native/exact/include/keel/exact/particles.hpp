// CPU reference for the particle frame passed to MeshPass::draw_particles.
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <span>
#include <string>
#include <utility>
#include "keel/exact/raster.hpp"
#include "keel/gpu/mesh_pass.hpp"

namespace keel::exact {
inline bool particle_scene(Image& image, const gpu::ParticleCamera& camera, const gpu::ParticleFrame& frame,
                           std::span<const std::array<std::uint8_t, 3>> palette,
                           std::span<const std::pair<std::string, std::array<int, 2>>> ramps, std::string& why) {
  why.clear();
  if (frame.count < 0 || std::size_t(frame.count) * 16 > frame.slots.size() || camera.width != image.width || camera.height != image.height ||
      !camera.eye || !camera.fov || !camera.near || !camera.far || !camera.contract || !std::isfinite(*camera.fov) || !(*camera.fov > 0 && *camera.fov < 3.141592653589793) ||
      !std::isfinite(*camera.near) || !std::isfinite(*camera.far) || !(*camera.near > 0 && *camera.far > *camera.near) || !std::isfinite(frame.now)) {
    why = "invalid or unsupported exact particle frame or camera";
    return false;
  }
  const double focal = image.height * 0.5 / std::tan(*camera.fov * 0.5);
  for (const auto& axis : {camera.right, camera.up, camera.forward, *camera.eye})
    if (!std::all_of(axis.begin(), axis.end(), [](double v) { return std::isfinite(v); })) { why = "particle camera is not finite"; return false; }
  const auto dot = [](const auto& a, const auto& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; };
  static constexpr int bayer[16] = {0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5};
  const auto threshold = [&](int x, int y) { return (bayer[(x & 3) + (y & 3) * 4] + 0.5) / 16.0; };
  constexpr std::size_t style_size = gpu::detail::kStyleWidth * 4;
  for (int i = 0; i < frame.count; ++i) {
    const float* slot = frame.slots.data() + std::size_t(i) * 16;
    if (!std::all_of(slot, slot + 16, [](float v) { return std::isfinite(v); })) { why = "particle slot is not finite"; return false; }
    const double age = frame.now - slot[15], life = slot[7];
    if (life <= 0 || age < 0 || age >= life) continue;
    if (slot[12] < 0 || slot[12] >= gpu::detail::kMaxStyles || slot[13] < 0 || slot[13] > 255) { why = "invalid particle style or random byte"; return false; }
    const int style_index = int(slot[12] + 0.5f);
    const std::size_t start = std::size_t(style_index) * style_size;
    if (start + style_size > frame.styles.size() || std::size_t(style_index) >= frame.ramps.size()) { why = "particle style or ramp is missing"; return false; }
    const float* style = frame.styles.data() + start;
    if (!std::all_of(style, style + style_size, [](float v) { return std::isfinite(v); })) { why = "particle style is not finite"; return false; }
    const float* k0 = style + gpu::detail::kCurveSamples * 4;
    const float* k1 = k0 + 4;
    const float* k2 = k1 + 4;
    const float* k3 = k2 + 4;
    if ((k1[2] > 0.5f && std::fabs(k1[2] - 2.f) >= 0.5f) || k1[3] != 0 || k2[2] != 0 || k3[0] != 0 || k3[1] != 0 || k3[2] != 0 || k3[3] != 0) {
      why = "sprite, relief, soft, drag, spin, gravity or noise particles are not supported by the exact renderer";
      return false;
    }
    auto ramp = std::find_if(ramps.begin(), ramps.end(), [&](const auto& r) { return r.first == frame.ramps[std::size_t(style_index)]; });
    if (ramp == ramps.end() || ramp->second[0] < 0 || ramp->second[1] < 1 || std::size_t(ramp->second[0]) + std::size_t(ramp->second[1]) > palette.size()) {
      why = "particle palette ramp is unavailable";
      return false;
    }
    const double sample = age / life * (gpu::detail::kCurveSamples - 1);
    const int a = int(sample), b = std::min(a + 1, gpu::detail::kCurveSamples - 1);
    const double blend = sample - a;
    const auto curve = [&](int c) { return style[a * 4 + c] * (1 - blend) + style[b * 4 + c] * blend; };
    const double alpha = curve(2);
    if (alpha <= 0) continue;
    const double tau = frame.now - slot[3], t = std::min(tau, double(slot[11]));
    const bool frozen = tau >= slot[11];
    std::array<double, 3> p{}, vel{};
    for (int k = 0; k < 3; ++k) { p[k] = slot[k] + slot[4 + k] * t - (*camera.eye)[k]; vel[k] = frozen ? 0 : slot[4 + k]; }
    const double depth = dot(p, camera.forward);
    if (depth <= *camera.near || depth > *camera.far) continue;
    const double k = focal / depth;
    const double sx = image.width * 0.5 + dot(p, camera.right) * k, sy = image.height * 0.5 - dot(p, camera.up) * k;
    const unsigned random = unsigned(slot[13] + 0.5f);
    const double r1 = random / 255.0, r2 = ((random * 151u + 71u) & 255u) / 255.0;
    const double raw_size = (k0[0] * (1 - r1) + k0[1] * r1) * curve(0) * slot[14] / 16.0 * k;
    if (!std::isfinite(raw_size) || std::fabs(raw_size) > 32768 || !std::isfinite(sx) || !std::isfinite(sy) || std::fabs(sx) > 1e7 || std::fabs(sy) > 1e7) {
      why = "particle projection is out of range";
      return false;
    }
    const int size = std::max(1, int(std::floor(raw_size + 0.5)));
    const double vx = dot(vel, camera.right) * k * k2[0], vy = -dot(vel, camera.up) * k * k2[0];
    const double length = std::sqrt(vx * vx + vy * vy);
    if (!std::isfinite(length) || length > 1e7) { why = "particle streak is out of range"; return false; }
    const bool streak = length > size;
    const double ax = streak ? vx / length : 1, ay = streak ? vy / length : 0;
    const double hx = std::floor(sx) + 0.5, hy = std::floor(sy) + 0.5;
    const double tx = streak ? hx - ax * length : std::floor(sx - size * 0.5 + 0.5);
    const double ty = streak ? hy - ay * length : std::floor(sy - size * 0.5 + 0.5);
    const int x0 = std::max(0, int(std::floor(streak ? std::min(hx, tx) - size : tx)));
    const int x1 = std::min(image.width - 1, int(std::ceil(streak ? std::max(hx, tx) + size : tx + size)));
    const int y0 = std::max(0, int(std::floor(streak ? std::min(hy, ty) - size : ty)));
    const int y1 = std::min(image.height - 1, int(std::ceil(streak ? std::max(hy, ty) + size : ty + size)));
    const double light = std::clamp((k0[2] * (1 - r2) + k0[3] * r2) * curve(1), 0.0, 1.0);
    const double actual_depth = std::max(0.0, depth - k2[1]) * 256.0;
    if (!std::isfinite(actual_depth) || actual_depth > std::numeric_limits<std::uint32_t>::max()) { why = "particle depth is out of range"; return false; }
    for (int y = y0; y <= y1; ++y) for (int x = x0; x <= x1; ++x) {
      const double qx = x + 0.5, qy = y + 0.5;
      double along = 1;
      if (streak) {
        along = ((qx - tx) * ax + (qy - ty) * ay) / length;
        const double side = (qx - tx) * -ay + (qy - ty) * ax;
        if (along < 0 || along > 1 || std::fabs(side) > size * 0.5) continue;
      } else {
        const double dx = std::floor(qx - tx) + 0.5 - size * 0.5, dy = std::floor(qy - ty) + 0.5 - size * 0.5, r = size * 0.5;
        if (qx < tx || qx >= tx + size || qy < ty || qy >= ty + size || (size >= 3 && dx * dx + dy * dy > r * r - r * 0.3)) continue;
      }
      const int bottom = image.height - 1 - y;
      const auto at = std::size_t(bottom) * image.width + x;
      if (actual_depth >= image.depth[at]) continue;
      const double a = alpha * (streak ? 0.3 + 0.7 * along : 1);
      if (a < 1 && a <= threshold(x, bottom)) continue;
      const double shade = std::clamp(light * (streak ? 0.75 + 0.25 * along : 1), 0.0, 1.0) * (ramp->second[1] - 1);
      int index = int(std::floor(shade));
      if (shade - index > threshold(x + 2, bottom + 1)) ++index;
      index = std::min(index, ramp->second[1] - 1);
      const auto& colour = palette[std::size_t(ramp->second[0] + index)];
      for (int channel = 0; channel < 3; ++channel) image.rgba[at * 4 + channel] = colour[std::size_t(channel)];
      image.rgba[at * 4 + 3] = 255;
      image.depth[at] = static_cast<std::uint32_t>(actual_depth);
    }
  }
  return true;
}
}  // namespace keel::exact
