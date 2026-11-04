#include "diag.hpp"

#include <algorithm>
#include <tuple>

namespace molten {

const std::vector<CatalogEntry>& catalog() {
  static const std::vector<CatalogEntry> entries = {
#define ENTRY(code, title, why, fix, safe) {Code::code, #code, title, why, fix, safe},
#include "catalog.def"
#undef ENTRY
  };
  return entries;
}

const CatalogEntry& catalog_entry(Code code) { return catalog()[static_cast<size_t>(code)]; }

bool retired(Code code) { return code == Code::MOL0501 || code == Code::MOL0522; }

void Diagnostics::add(Code code, const Span& span, std::string message) {
#ifdef MOLTEN_SILENCE
  // Only for test/mutants.mjs, which proves each code's fixture fails without it.
  if (code == Code::MOLTEN_SILENCE) return;
#endif
  items_.push_back({code, span, std::move(message)});
}

namespace {
std::vector<Notice>& notice_list() {
  static std::vector<Notice> list;
  return list;
}
}  // namespace

void add_notice(Code code, const Span& span, std::string message, const std::string& file) {
#ifdef MOLTEN_SILENCE
  if (code == Code::MOLTEN_SILENCE) return;
#endif
  for (const Notice& n : notice_list()) {
    if (n.d.code == code && n.file == file && n.d.span.line == span.line && n.d.span.col == span.col && n.d.message == message) return;
  }
  notice_list().push_back({{code, span, std::move(message)}, file});
}

const std::vector<Notice>& notices() { return notice_list(); }

void Diagnostics::sort() {
  auto key = [](const Diagnostic& d) {
    return std::make_tuple(d.span.file, d.span.line, d.span.col, static_cast<int>(d.code), d.message);
  };
  std::stable_sort(items_.begin(), items_.end(), [&](const Diagnostic& a, const Diagnostic& b) { return key(a) < key(b); });
  items_.erase(std::unique(items_.begin(), items_.end(), [&](const Diagnostic& a, const Diagnostic& b) { return key(a) == key(b); }), items_.end());
}

}  // namespace molten
