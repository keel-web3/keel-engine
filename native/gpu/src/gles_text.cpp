#include "gles_text.hpp"

namespace keel::gpu::detail {
namespace {
struct GlesText {
  std::string_view name;
  std::span<const std::string_view> chunks;
};
#include "generated/gles_text.inc"
}  // namespace

std::string gles_shader_text(std::string_view name) {
  std::string out;
  for (const GlesText& t : kGlesTexts)
    if (t.name == name)
      for (std::string_view c : t.chunks) out += c;
  return out;
}
std::vector<std::string_view> gles_shader_names() {
  std::vector<std::string_view> out;
  for (const GlesText& t : kGlesTexts) out.push_back(t.name);
  return out;
}

}  // namespace keel::gpu::detail
