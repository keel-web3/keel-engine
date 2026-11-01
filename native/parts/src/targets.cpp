// keel/targets: resolveTarget, an age capped by a device. It only says yes: any refusal returns 0 and JavaScript throws its own error.
// Numbers cross as flat doubles, ids and inputs as one text with zero bytes between them (see the glue).
#include "kp.hpp"

#include <cmath>
#include <string_view>
#include <vector>

namespace {
struct Side {
  const double* q;  // detail, mesh, views, phases, variants, particles
  double surfaces;
  bool stereo;
  const double* renderers;
  int renderer_count;
  std::vector<std::string_view> input;
};

bool safe(double v) { return std::floor(v) == v && std::fabs(v) <= 9007199254740991.0; }
bool lower(char c) { return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9'); }
// /^[a-z0-9]+(?:-[a-z0-9]+)*$/
bool id_ok(std::string_view s) {
  if (s.empty() || !lower(s.front()) || !lower(s.back())) return false;
  for (std::size_t i = 0; i < s.size(); i += 1) {
    if (lower(s[i])) continue;
    if (s[i] != '-' || !lower(s[i + 1])) return false;
  }
  return true;
}
double js_min(double a, double b) {
  if (a == 0 && b == 0) return std::signbit(a) ? a : b;
  return a < b ? a : b;
}

// One side's numbers: the six of its quality, surfaces, stereo, a count of renderers, then those.
const double* read_side(const double* p, const double* end, Side& s) {
  if (end - p < 9) return nullptr;
  s.q = p;
  const double detail = p[0];
  if (detail != 0 && detail != 1 && detail != 2) return nullptr;
  for (int i = 2; i < 6; i += 1) if (!safe(p[i]) || p[i] < (i == 5 ? 0 : 1)) return nullptr;
  s.surfaces = p[6];
  if (!safe(s.surfaces) || s.surfaces < 1) return nullptr;
  s.stereo = p[7] != 0;
  s.renderer_count = static_cast<int>(p[8]);
  s.renderers = p + 9;
  if (s.renderer_count < 1 || end - s.renderers < s.renderer_count) return nullptr;
  return s.renderers + s.renderer_count;
}

// Fills `to` with renderer, then the six of the plan's quality, then the reduced fields as a mask.
bool resolve(const double* f, std::size_t count, std::string_view text, double* to) {
  const double* end = f + count;
  Side age, device;
  const double* p = read_side(f, end, age);
  if (!p) return false;
  p = read_side(p, end, device);
  if (!p || end - p < 6) return false;
  const double object_bytes = p[0], bundle_bytes = p[1], has_triangles = p[2], triangles = p[3];
  const int age_inputs = static_cast<int>(p[4]), device_inputs = static_cast<int>(p[5]);
  if (!safe(object_bytes) || object_bytes < 1 || !safe(bundle_bytes) || bundle_bytes < 1) return false;
  if (has_triangles != 0 && (!safe(triangles) || triangles < 0)) return false;

  std::vector<std::string_view> words;
  words.reserve(2 + age_inputs + device_inputs);
  for (std::size_t from = 0;;) {
    const std::size_t zero = text.find('\0', from);
    words.push_back(text.substr(from, zero == std::string_view::npos ? zero : zero - from));
    if (zero == std::string_view::npos) break;
    from = zero + 1;
  }
  if (words.size() != static_cast<std::size_t>(2 + age_inputs + device_inputs)) return false;
  if (!id_ok(words[0]) || !id_ok(words[1])) return false;
  for (std::size_t i = 2; i < words.size(); i += 1) if (words[i].empty()) return false;

  if (age.surfaces > device.surfaces || (age.stereo && !device.stereo)) return false;
  for (int i = 0; i < age_inputs; i += 1) {
    bool found = false;
    for (int k = 0; k < device_inputs && !found; k += 1) found = words[2 + i] == words[2 + age_inputs + k];
    if (!found) return false;
  }
  double renderer = -1;
  for (int i = 0; i < age.renderer_count && renderer < 0; i += 1) {
    for (int k = 0; k < device.renderer_count; k += 1) if (age.renderers[i] == device.renderers[k]) { renderer = age.renderers[i]; break; }
  }
  if (renderer < 0) return false;

  to[0] = renderer;
  int reduced = 0;
  for (int i = 0; i < 6; i += 1) {
    to[i + 1] = js_min(age.q[i], device.q[i]);
    if (to[i + 1] != age.q[i]) reduced |= 1 << i;
  }
  to[7] = reduced;
  return true;
}

std::vector<double> held_numbers;
std::string_view held_text;
std::vector<char> held_bytes;
}  // namespace

/** 1 with eight doubles as the result, 0 for JavaScript to answer. */
KP_EXPORT int kp_resolve_target(const double* f, std::size_t count, const char* text, std::size_t bytes) {
  double to[8];
  if (!resolve(f, count, kp::text(text, bytes), to)) return 0;
  kp::out(to, sizeof to);
  return 1;
}
KP_EXPORT void kp_resolve_prepare(const double* f, std::size_t count, const char* text, std::size_t bytes) {
  held_numbers.assign(f, f + count);
  held_bytes.assign(text, text + bytes);
  held_text = {held_bytes.data(), held_bytes.size()};
}
KP_EXPORT double kp_resolve_repeat(int n) {
  double sum = 0, to[8];
  for (int i = 0; i < n; i += 1) {
    // A new view count each turn, or the compiler lifts the check out of the loop.
    held_numbers[2] = 2 + (i & 7);
    if (resolve(held_numbers.data(), held_numbers.size(), held_text, to)) sum += to[3] + to[7];
  }
  return sum;
}
