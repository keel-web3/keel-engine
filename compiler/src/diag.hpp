// Diagnostics: a stable code from catalog.def, where it happened, and the specific detail.
#pragma once
#include <string>
#include <vector>

#include "span.hpp"

namespace molten {

enum class Code {
#define ENTRY(code, title, why, fix, safe) code,
#include "catalog.def"
#undef ENTRY
};

struct CatalogEntry {
  Code code;
  const char* name;
  const char* title;
  const char* why;
  const char* fix;
  bool safe;
};

// A code nothing raises any more. Its entry stays, so old reports and suppressions still name it.
bool retired(Code code);

const std::vector<CatalogEntry>& catalog();
const CatalogEntry& catalog_entry(Code code);

struct Diagnostic {
  Code code;
  Span span;
  std::string message;
};

// A notice says something worth knowing that isn't a problem, such as an upgrade waiting (MOL0807). It never stops a command
// or changes its exit code: the output lists it with severity "notice", after any problems. Each is kept once per run.
struct Notice {
  Diagnostic d;
  std::string file;
};
void add_notice(Code code, const Span& span, std::string message, const std::string& file);
const std::vector<Notice>& notices();

class Diagnostics {
 public:
  void add(Code code, const Span& span, std::string message);
  const std::vector<Diagnostic>& all() const { return items_; }
  bool empty() const { return items_.empty(); }
  // Same inputs, same order: sorted by file, position and code, with exact repeats removed.
  void sort();

 private:
  std::vector<Diagnostic> items_;
};

}  // namespace molten
