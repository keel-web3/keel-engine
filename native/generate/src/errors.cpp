#include <array>
#include <utility>

#include "keel/generate/error.hpp"
#include "keel/json.hpp"

namespace keel::generate {
namespace {
struct Row {
  std::string_view code, why, fix;
};
constexpr Row kRows[] = {
#define E(code, why, fix) {#code, why, fix},
#include "errors.inc"
#undef E
};
}  // namespace

Error::Error(std::string code, std::string why, std::string fix, std::string detail)
    : std::runtime_error(code + " " + why + (detail.empty() ? "" : " (" + detail + ")") + " Fix: " + fix), code_(std::move(code)), why_(std::move(why)), fix_(std::move(fix)), detail_(std::move(detail)) {}

std::string Error::json() const {
  return json::canonical(json::Object{{"code", code_}, {"why", why_}, {"fix", fix_}, {"detail", detail_}});
}

void fail(std::string_view code, std::string detail) {
  for (const Row& row : kRows) {
    if (row.code == code) throw Error(std::string(row.code), std::string(row.why), std::string(row.fix), std::move(detail));
  }
  throw Error(std::string(code), "An error with no catalog entry.", "Add it to src/errors.inc.", std::move(detail));
}

}  // namespace keel::generate
