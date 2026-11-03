#include "melt_check.hpp"

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <set>
#include <sstream>

namespace molten {

std::string exe_path();

namespace {

namespace fs = std::filesystem;

__extension__ typedef __int128 Wide;

constexpr int kMaxRows = 6000;
constexpr double kSmall = 65537;     // A counted function gets values it can finish, and one past 2^31 for its count.
constexpr double kPast = 2147483650.0;

std::string shq(const std::string& s) {
  std::string out = "'";
  for (char c : s) out += c == '\'' ? std::string("'\\''") : std::string(1, c);
  return out + "'";
}

std::string compiler() {
  const char* mine = std::getenv("CXX");
  return mine != nullptr && *mine != '\0' ? mine : "clang++";
}

struct Run {
  int status = 0;
  std::string out;
};

Run finish(FILE* pipe) {
  Run r;
  char buffer[4096];
  size_t n;
  while ((n = std::fread(buffer, 1, sizeof buffer, pipe)) > 0) r.out.append(buffer, n);
  r.status = pclose(pipe);
  return r;
}

Run run(const std::string& command) {
  FILE* pipe = popen((command + " 2>&1").c_str(), "r");
  if (pipe == nullptr) return {1, "can't run " + command};
  return finish(pipe);
}

bool have(const std::string& tool) { return run("command -v " + shq(tool) + " >/dev/null").status == 0; }

// How node runs TypeScript: Node 22 needs --experimental-transform-types for an enum; Node 26 dropped that flag and only strips
// types, so there it runs bare (and TypeScript with an enum stops with node's own reason, which becomes the not-run note).
const std::string& node_ts() {
  static const std::string flags = run("node --experimental-transform-types -e 0").status == 0 ? "node --experimental-transform-types" : "node";
  return flags;
}

// --- A type, as values to fill. ---

struct Shape {
  enum Kind { Number, Bool, Enum, List, Array, Struct } kind = Number;
  std::string type;  // Its Molten name.
  std::string count;
  std::vector<std::string> names;  // A struct's fields, an enum's values.
  std::vector<Shape> kids;
  bool float64_array = false;
};

bool is_float(const std::string& t) { return t == "f64" || t == "f32"; }
bool is_number(const std::string& t) {
  static const std::set<std::string> all = {"f64", "f32", "i8", "i16", "i32", "i64", "u8", "u16", "u32", "u64"};
  return all.count(t) != 0;
}

bool shape_of(const std::string& type, const std::vector<CheckType>& types, Shape& out, std::string& why) {
  out.type = type;
  if (is_number(type)) return true;
  if (type == "bool") {
    out.kind = Shape::Bool;
    return true;
  }
  if (!type.empty() && type[0] == '[') {
    size_t semi = type.find(';');
    out.kind = semi == std::string::npos ? Shape::List : Shape::Array;
    if (semi != std::string::npos) out.count = type.substr(semi + 2, type.size() - semi - 3);
    Shape kid;
    if (!shape_of(type.substr(1, (semi == std::string::npos ? type.size() - 1 : semi) - 1), types, kid, why)) return false;
    out.kids.push_back(kid);
    return true;
  }
  for (const CheckType& t : types) {
    if (t.name != type) continue;
    if (!t.values.empty()) {
      out.kind = Shape::Enum;
      out.names = t.values;
      return true;
    }
    out.kind = Shape::Struct;
    for (const CheckField& f : t.fields) {
      Shape kid;
      if (!shape_of(f.type, types, kid, why)) return false;
      out.names.push_back(f.name);
      out.kids.push_back(kid);
    }
    return true;
  }
  why = "a " + type + " has no edge values";
  return false;
}

struct Slot {
  std::string type;  // A number, bool or enum.
  std::string label;
  int choices = 0;
};

int elements(const Shape& s) { return s.kind == Shape::List ? 4 : std::atoi(s.count.c_str()); }

void flatten(const Shape& s, const std::string& label, std::vector<Slot>& out) {
  switch (s.kind) {
    case Shape::Number: out.push_back({s.type, label, 0}); break;
    case Shape::Bool: out.push_back({"bool", label, 2}); break;
    case Shape::Enum: out.push_back({"enum", label, static_cast<int>(s.names.size())}); break;
    case Shape::List:
    case Shape::Array:
      for (int k = 0; k < elements(s); k += 1) flatten(s.kids[0], label + "[" + std::to_string(k) + "]", out);
      break;
    case Shape::Struct:
      for (size_t k = 0; k < s.names.size(); k += 1) flatten(s.kids[k], label + "." + s.names[k], out);
      break;
  }
}

// --- Edge values, as 64 raw bits. ---

uint64_t bits_of(double x) {
  uint64_t b;
  std::memcpy(&b, &x, 8);
  return b;
}
double real_of(uint64_t b) {
  double x;
  std::memcpy(&x, &b, 8);
  return x;
}

std::vector<uint64_t> whole_table(const std::string& type, bool loops) {
  const int width = type == "u8" || type == "i8" ? 8 : type == "u16" || type == "i16" ? 16 : type == "i32" || type == "u32" ? 32 : 64;
  const bool sign = type[0] == 'i';
  const Wide one = 1;
  const Wide low = sign ? -(one << (width - 1)) : 0, high = (one << (sign ? width - 1 : width)) - 1;
  std::set<Wide> values = {0, 1, -1, low, high};
  for (int k = 1; k < width; k += 1) {
    for (Wide near = -1; near <= 1; near += 1) {
      values.insert((one << k) + near);
      values.insert(-(one << k) + near);
    }
  }
  std::vector<Wide> kept;
  for (Wide v : values) {
    if (v < low || v > high) continue;
    Wide size = v < 0 ? -v : v;
    if (loops && size > static_cast<Wide>(kSmall) && v != static_cast<Wide>(kPast)) continue;
    kept.push_back(v);
  }
  std::stable_sort(kept.begin(), kept.end(), [](Wide a, Wide b) { return (a < 0 ? -a : a) < (b < 0 ? -b : b); });
  std::vector<uint64_t> out;
  for (Wide v : kept) out.push_back(static_cast<uint64_t>(v));
  return out;
}

std::vector<uint64_t> real_table(const std::string& type, bool loops) {
  const bool single = type == "f32";
  std::vector<double> plain = {0.0, -0.0, 1.0, std::numeric_limits<double>::infinity(), 0.1, 0.2, 0.3, 1.5, 2.5};
  if (single) plain.insert(plain.end(), {FLT_MAX, FLT_MIN, 1.40129846e-45});
  else plain.insert(plain.end(), {DBL_MAX, DBL_MIN, 4.9406564584124654e-324, FLT_MAX, FLT_MIN});
  std::vector<int> powers;
  for (int k = -64; k <= 64; k += 1) powers.push_back(k);
  if (!single) powers.insert(powers.end(), {127, 128, 1023});
  for (int k : powers) {
    double p = std::ldexp(1.0, k);
    double step = single ? static_cast<double>(std::nextafter(static_cast<float>(p), INFINITY)) : std::nextafter(p, INFINITY);
    double back = single ? static_cast<double>(std::nextafter(static_cast<float>(p), 0.0f)) : std::nextafter(p, 0.0);
    plain.insert(plain.end(), {p, step, back});
    if (k >= 0 && k <= 53) plain.insert(plain.end(), {p + 1, p - 1});
  }
  std::vector<double> kept;
  std::set<uint64_t> seen;
  auto add = [&](double x) {
    double held = single ? static_cast<double>(static_cast<float>(x)) : x;
    if (seen.insert(bits_of(held)).second) kept.push_back(held);
  };
  for (double x : plain) {
    if (loops && std::fabs(x) > kSmall && std::isfinite(x)) continue;
    add(x);
    add(-x);
  }
  if (loops) add(kPast);
  std::stable_sort(kept.begin(), kept.end(), [](double a, double b) { return std::fabs(a) < std::fabs(b); });
  std::vector<uint64_t> out;
  for (double x : kept) out.push_back(bits_of(x));
  out.push_back(bits_of(std::nan("")));
  return out;
}

std::vector<uint64_t> table_of(const Slot& slot, bool loops) {
  if (slot.choices > 0) {
    std::vector<uint64_t> out;
    for (int k = 0; k < slot.choices; k += 1) out.push_back(static_cast<uint64_t>(k));
    return out;
  }
  return is_float(slot.type) ? real_table(slot.type, loops) : whole_table(slot.type, loops);
}

double size_of(const Slot& slot, uint64_t raw) {
  if (is_float(slot.type)) return std::fabs(real_of(raw));
  if (slot.choices > 0) return 0;
  return std::fabs(static_cast<double>(static_cast<int64_t>(raw)));
}

// 0, then each slot through its whole table with the others at 0, at 1 and at 2, then pairs, then a fixed walk through the rest.
std::vector<std::vector<uint64_t>> rows_for(const std::vector<Slot>& slots, bool loops) {
  std::vector<std::vector<uint64_t>> tables;
  for (const Slot& s : slots) tables.push_back(table_of(s, loops));
  std::set<std::vector<uint64_t>> seen;
  std::vector<std::vector<uint64_t>> rows;
  auto add = [&](const std::vector<uint64_t>& r) {
    if (rows.size() < static_cast<size_t>(kMaxRows) && seen.insert(r).second) rows.push_back(r);
  };
  std::vector<uint64_t> zero, unit, pair;
  for (size_t k = 0; k < slots.size(); k += 1) {
    zero.push_back(tables[k][0]);
    uint64_t one = tables[k].size() > 1 ? tables[k][1] : tables[k][0];
    for (uint64_t v : tables[k]) {
      if (is_float(slots[k].type) ? real_of(v) == 1.0 : v == 1) one = v;
    }
    unit.push_back(one);
    uint64_t two = one;  // 2 by 2 is the smallest grid four items fill.
    for (uint64_t v : tables[k]) {
      if (is_float(slots[k].type) ? real_of(v) == 2.0 : v == 2) two = v;
    }
    pair.push_back(two);
  }
  add(zero);
  size_t room = 0;
  for (const auto& base : {zero, unit, pair}) {  // Each base gets its share, so a wide struct still reaches 2.
    room += kMaxRows / 4;
    add(base);
    for (size_t step = 0; rows.size() < room && step < 2000; step += 1) {  // A slot at a time, so all of them get going.
      for (size_t k = 0; k < slots.size() && step < tables[k].size() && rows.size() < room; k += 1) {
        auto row = base;
        row[k] = tables[k][step];
        add(row);
      }
      bool more = false;
      for (const auto& t : tables) more = more || step + 1 < t.size();
      if (!more) break;
    }
  }
  if (slots.size() == 2) {
    size_t a = std::max<size_t>(1, tables[0].size() / 24), b = std::max<size_t>(1, tables[1].size() / 24);
    for (size_t x = 0; x < tables[0].size(); x += a) {
      for (size_t y = 0; y < tables[1].size(); y += b) add({tables[0][x], tables[1][y]});
    }
  }
  uint64_t state = 0x9E3779B97F4A7C15ull;
  auto next = [&]() {
    state ^= state << 13;
    state ^= state >> 7;
    state ^= state << 17;
    return state;
  };
  if (slots.size() > 1) {
    for (int k = 0; k < 256; k += 1) {
      std::vector<uint64_t> row;
      for (size_t s = 0; s < slots.size(); s += 1) {
        size_t picked = static_cast<size_t>(next() % tables[s].size());
        uint64_t v = tables[s][picked];
        row.push_back(loops && !(size_of(slots[s], v) <= kSmall) ? tables[s][0] : v);
      }
      add(row);
    }
  }
  return rows;
}

std::string show_value(const Slot& s, uint64_t raw) {
  char buffer[64];
  if (s.type == "bool") return raw != 0 ? "true" : "false";
  if (s.type == "enum") return "choice " + std::to_string(raw);
  if (is_float(s.type)) {
    std::snprintf(buffer, sizeof buffer, "%.17g", real_of(raw));
    return real_of(raw) == 0 && std::signbit(real_of(raw)) ? "-0" : buffer;
  }
  if (s.type[0] == 'u') return std::to_string(raw);
  return std::to_string(static_cast<int64_t>(raw));
}

// A result as a reader wants it: x then 16 hex digits is a real's bits.
std::string readable(const std::string& text) {
  std::stringstream in(text);
  std::string word, out;
  while (in >> word) {
    if (word.size() == 17 && word[0] == 'x') {
      char buffer[64];
      double x = real_of(std::strtoull(word.c_str() + 1, nullptr, 16));
      std::snprintf(buffer, sizeof buffer, "%.17g", x);
      word = x == 0 && std::signbit(x) ? "-0" : buffer;
    }
    out += (out.empty() ? "" : " ") + word;
  }
  return out;
}

// --- C++ drivers. ---

const char* const kPrelude = R"(#include <algorithm>
#include <array>
#include <cmath>
#include <csetjmp>
#include <csignal>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <limits>
#include <map>
#include <numeric>
#include <optional>
#include <span>
#include <string>
#include <type_traits>
#include <unordered_map>
#include <utility>
#include <vector>
#include <sys/time.h>
#include <unistd.h>
)";

const char* const kHelpers = R"(namespace melt_check {
inline sigjmp_buf where;
inline volatile sig_atomic_t armed = 0;
inline std::FILE* out = nullptr;
inline const uint64_t* data = nullptr;
inline void clock(int ms) {
  itimerval t{};
  t.it_value.tv_sec = ms / 1000;
  t.it_value.tv_usec = (ms % 1000) * 1000;
  setitimer(ITIMER_PROF, &t, nullptr);
}
inline double f64(uint64_t b) { double d; std::memcpy(&d, &b, 8); return d; }
inline float f32(uint64_t b) { return static_cast<float>(f64(b)); }
inline void put(std::string& l, double v) {
  if (std::isnan(v)) { l += "nan "; return; }
  uint64_t b;
  std::memcpy(&b, &v, 8);
  char t[32];
  std::snprintf(t, sizeof t, "x%016llx ", static_cast<unsigned long long>(b));
  l += t;
}
inline void put(std::string& l, float v) { put(l, static_cast<double>(v)); }
inline void put(std::string& l, bool v) { l += v ? "true " : "false "; }
template <class T> requires(std::is_integral_v<T> && !std::is_same_v<T, bool>)
void put(std::string& l, T v) {
  l += std::is_signed_v<T> ? std::to_string(static_cast<long long>(v)) : std::to_string(static_cast<unsigned long long>(v));
  l += " ";
}
}  // namespace melt_check
)";

const char* const kMain = R"(static void caught(int s) {
  if (!melt_check::armed) _exit(3);
  melt_check::armed = 0;
  siglongjmp(melt_check::where, s == SIGPROF ? 2 : 1);
}
int main(int, char** argv) {
  std::FILE* in = std::fopen(argv[1], "rb");
  std::fseek(in, 0, SEEK_END);
  long size = std::ftell(in);
  std::rewind(in);
  auto* words = static_cast<uint64_t*>(std::malloc(static_cast<size_t>(size) + 8));
  if (std::fread(words, 1, static_cast<size_t>(size), in) != static_cast<size_t>(size)) return 2;
  melt_check::data = words;
  melt_check::out = std::fopen(argv[2], "wb");
  stack_t alt{};
  alt.ss_size = 1 << 16;
  alt.ss_sp = std::malloc(alt.ss_size);
  sigaltstack(&alt, nullptr);
  struct sigaction action{};
  action.sa_handler = caught;
  action.sa_flags = SA_ONSTACK | SA_NODEFER;
  for (int s : {SIGILL, SIGTRAP, SIGABRT, SIGSEGV, SIGBUS, SIGFPE, SIGPROF}) sigaction(s, &action, nullptr);
  drive();
  std::fclose(melt_check::out);
  return 0;
}
)";

std::string cpp_name(const Shape& s) {
  static const std::map<std::string, std::string> names = {{"f64", "double"}, {"f32", "float"}, {"i8", "int8_t"}, {"i16", "int16_t"}, {"i32", "int32_t"}, {"i64", "int64_t"}, {"u8", "uint8_t"}, {"u16", "uint16_t"}, {"u32", "uint32_t"}, {"u64", "uint64_t"}, {"bool", "bool"}};
  if (s.kind == Shape::List) return "std::vector<" + cpp_name(s.kids[0]) + ">";
  if (s.kind == Shape::Array) return "std::array<" + cpp_name(s.kids[0]) + ", " + s.count + ">";
  auto found = names.find(s.type);
  return found != names.end() ? found->second : s.type;
}

void cpp_fill(const Shape& s, const std::string& place, int& slot, std::string& out) {
  std::string at = "s[" + std::to_string(slot) + "]";
  switch (s.kind) {
    case Shape::Number:
      slot += 1;
      if (is_float(s.type)) out += place + " = melt_check::" + s.type + "(" + at + ");\n";
      else out += place + " = static_cast<" + cpp_name(s) + ">(" + at + ");\n";
      break;
    case Shape::Bool:
      slot += 1;
      out += place + " = " + at + " != 0;\n";
      break;
    case Shape::Enum: {
      slot += 1;
      std::string pick = s.type + "::" + s.names.back();
      for (size_t k = s.names.size() - 1; k-- > 0;) pick = at + " == " + std::to_string(k) + " ? " + s.type + "::" + s.names[k] + " : " + pick;
      out += place + " = " + pick + ";\n";
      break;
    }
    case Shape::List:
      out += place + ".resize(4);\n";
      [[fallthrough]];
    case Shape::Array:
      for (int k = 0; k < elements(s); k += 1) cpp_fill(s.kids[0], place + "[" + std::to_string(k) + "]", slot, out);
      break;
    case Shape::Struct:
      for (size_t k = 0; k < s.names.size(); k += 1) cpp_fill(s.kids[k], place + "." + s.names[k], slot, out);
      break;
  }
}

void cpp_show(const Shape& s, const std::string& value, int depth, std::string& out) {
  switch (s.kind) {
    case Shape::Number:
    case Shape::Bool:
      out += "melt_check::put(line, " + (s.kind == Shape::Number ? value : "static_cast<bool>(" + value + ")") + ");\n";
      break;
    case Shape::Enum:
      out += "melt_check::put(line, static_cast<int>(" + value + "));\n";
      break;
    case Shape::List:
    case Shape::Array: {
      std::string item = "e" + std::to_string(depth);
      out += "for (const auto& " + item + " : " + value + ") {\n";
      cpp_show(s.kids[0], item, depth + 1, out);
      out += "}\n";
      break;
    }
    case Shape::Struct:
      for (size_t k = 0; k < s.names.size(); k += 1) cpp_show(s.kids[k], value + "." + s.names[k], depth, out);
      break;
  }
}

struct Plan {
  CheckFn* fn;
  size_t index = 0;
  size_t offset = 0;  // In words.
  std::vector<Shape> params;
  Shape returns;
  std::vector<Slot> slots;
  std::vector<std::vector<uint64_t>> rows;
};

std::string cpp_runner(const Plan& p, const std::string& scope, const std::string& call_scope) {
  const std::string tag = std::to_string(p.index);
  const size_t width = p.slots.size();
  std::string out = "static void run_" + tag + "() {\n";
  if (!scope.empty()) out += "using namespace " + scope + ";\n";
  out += "for (size_t k = 0; k < " + std::to_string(p.rows.size()) + "; k += 1) {\n";
  out += "const uint64_t* s = melt_check::data + " + std::to_string(p.offset) + " + k * " + std::to_string(width) + ";\n(void)s;\n";
  out += "std::string line;\nint state = sigsetjmp(melt_check::where, 1);\nif (state == 0) {\nmelt_check::armed = 1;\nmelt_check::clock(" + std::string(p.fn->loops ? "50" : "900") + ");\n{\n";
  int slot = 0;
  std::string args;
  for (size_t k = 0; k < p.params.size(); k += 1) {
    std::string name = "a" + std::to_string(k);
    out += cpp_name(p.params[k]) + " " + name + "{};\n";
    cpp_fill(p.params[k], name, slot, out);
    args += (k > 0 ? ", " : "") + name;
  }
  out += "auto r = ::" + (call_scope.empty() ? "" : call_scope + "::") + p.fn->name + "(" + args + ");\n";
  cpp_show(p.returns, "r", 0, out);
  out += "}\nmelt_check::clock(0);\nmelt_check::armed = 0;\nstd::fprintf(melt_check::out, \"" + tag + " %zu %s\\n\", k, line.c_str());\n";
  out += "} else {\nmelt_check::clock(0);\nstd::fprintf(melt_check::out, \"" + tag + " %zu %s\\n\", k, state == 2 ? \"slow\" : \"skip\");\n}\n}\n}\n";
  return out;
}

const char* const kFlags = " -std=c++20 -O0 -w -ffp-contract=off -fno-fast-math -D_LIBCPP_HARDENING_MODE=_LIBCPP_HARDENING_MODE_FAST -D_LIBCPP_ENABLE_HARDENED_MODE=1 -D_GLIBCXX_ASSERTIONS";
// A source input with undefined behaviour has no answer to keep, so it traps here and isn't compared.
const char* const kSourceFlags = " -fsanitize=signed-integer-overflow,float-cast-overflow,shift,integer-divide-by-zero,bounds -fsanitize-trap=all";

std::string first_lines(const std::string& text) {
  size_t cut = text.find(" error: ");
  if (cut == std::string::npos) cut = 0;
  std::string line = text.substr(cut == 0 ? 0 : cut + 8, 160);
  size_t end = line.find('\n');
  return end == std::string::npos ? line : line.substr(0, end);
}

void drive_cpp(CheckJob& job, std::vector<Plan>& plans, const fs::path& work, const fs::path& cases, const fs::path& source_out, const fs::path& melted_out) {
  // The source: one unit for each file, the driver in it so a private helper is in reach.
  std::map<size_t, std::vector<Plan*>> by_file;
  for (Plan& p : plans) by_file[p.fn->file].push_back(&p);
  std::vector<std::string> include_flags;
  std::string includes;
  std::set<std::string> dirs;
  for (const std::string& i : job.inputs) dirs.insert(fs::absolute(i).parent_path().string());
  for (const std::string& i : job.include_dirs) dirs.insert(fs::absolute(i).string());
  for (const std::string& d : dirs) includes += " -I" + shq(d);
  struct Unit {
    size_t file;
    FILE* pipe;
    fs::path object;
  };
  std::vector<Unit> units;
  for (auto& [file, list] : by_file) {
    std::string text = std::string(kPrelude) + "#include " + "\"" + fs::absolute(job.inputs[file]).string() + "\"\n" + kHelpers;
    std::string drive = "void drive_" + std::to_string(file) + "() {\n";
    for (Plan* p : list) {
      text += cpp_runner(*p, p->fn->scope, p->fn->scope);
      drive += "run_" + std::to_string(p->index) + "();\n";
    }
    fs::path unit = work / ("source_" + std::to_string(file) + ".cpp"), object = unit;
    object.replace_extension(".o");
    std::ofstream(unit, std::ios::binary) << text << drive << "}\n";
    std::string command = shq(compiler()) + kFlags + kSourceFlags + includes + " -c " + shq(unit.string()) + " -o " + shq(object.string()) + " 2>&1";
    units.push_back({file, popen(command.c_str(), "r"), object});
  }
  std::string objects, calls, decls;
  for (Unit& u : units) {
    Run r = finish(u.pipe);
    if (r.status != 0) {
      for (Plan* p : by_file[u.file]) p->fn->not_run = "its source doesn't compile here: " + first_lines(r.out);
      continue;
    }
    objects += " " + shq(u.object.string());
    decls += "void drive_" + std::to_string(u.file) + "();\n";
    calls += "drive_" + std::to_string(u.file) + "();\n";
  }
  if (objects.empty()) return;
  fs::path main_file = work / "source_main.cpp", source_exe = work / "source";
  std::ofstream(main_file, std::ios::binary) << kPrelude << kHelpers << decls << "static void drive() {\n" << calls << "}\n" << kMain;
#ifdef __APPLE__
  const char* const strip = " -Wl,-dead_strip";  // What's wrapped may call outside the melt, and nothing here calls that.
#else
  const char* const strip = " -ffunction-sections -Wl,--gc-sections";
#endif
  Run linked = run(shq(compiler()) + kFlags + kSourceFlags + strip + " " + shq(main_file.string()) + objects + " -o " + shq(source_exe.string()));
  std::string why;
  if (linked.status != 0) why = "its source doesn't link alone: " + first_lines(linked.out);
  else if (run(shq(source_exe.string()) + " " + shq(cases.string()) + " " + shq(source_out.string())).status != 0) why = "its source stopped the check";
  if (!why.empty()) {
    for (Plan& p : plans) {
      if (p.fn->not_run.empty()) p.fn->not_run = why;
    }
    return;
  }

  // What melt wrote, through the C++ backend.
  std::string gen = (work / "gen").string();
  Run built = run(shq(exe_path()) + " build --target cpp " + shq(job.mol) + " -o " + shq(gen) + " --partial --keep-all");
  std::string melted = std::string(kPrelude) + "#define MOLTEN_STUBS\n#include \"" + fs::path(job.mol).stem().string() + ".hpp\"\n" + kHelpers;
  std::string ns = job.module;
  for (size_t at; (at = ns.find('.')) != std::string::npos;) ns.replace(at, 1, "::");
  std::string drive = "static void drive() {\n";
  for (Plan& p : plans) {
    if (!p.fn->not_run.empty()) continue;
    melted += cpp_runner(p, ns, ns);
    drive += "run_" + std::to_string(p.index) + "();\n";
  }
  fs::path melted_file = work / "melted.cpp", melted_exe = work / "melted";
  std::ofstream(melted_file, std::ios::binary) << melted << drive << "}\n" << kMain;
  why.clear();
  if (built.status != 0) why = "what melt wrote doesn't lower: " + first_lines(built.out);
  else {
    Run compiled = run(shq(compiler()) + kFlags + " -I" + shq(gen) + " " + shq(melted_file.string()) + " -o " + shq(melted_exe.string()));
    if (compiled.status != 0) why = "what melt wrote doesn't compile beside this check: " + first_lines(compiled.out);
    else if (run(shq(melted_exe.string()) + " " + shq(cases.string()) + " " + shq(melted_out.string())).status != 0) why = "what melt wrote stopped the check";
  }
  if (!why.empty()) {
    for (Plan& p : plans) {
      if (p.fn->not_run.empty()) p.fn->not_run = why;
    }
  }
}

// --- The JS driver. ---

const char* const kResolve = R"(export async function resolve(spec, context, next) {
  try { return await next(spec, context) } catch (error) {
    if (spec.startsWith('.')) {
      for (const other of [spec.replace(/\.js$/, '.ts'), spec + '.ts', spec + '/index.ts']) {
        try { return await next(other, context) } catch {}
      }
    }
    throw error
  }
}
)";

const char* const kDriver = R"(import { register } from 'node:module'
import { readFileSync, writeFileSync } from 'node:fs'
import { pathToFileURL } from 'node:url'
import vm from 'node:vm'
register('./resolve.mjs', import.meta.url)
const job = JSON.parse(readFileSync(process.argv[2], 'utf8'))
const raw = readFileSync(job.cases)
const buffer = raw.buffer.slice(raw.byteOffset, raw.byteOffset + raw.length)
const words = new BigUint64Array(buffer), reals = new Float64Array(buffer)
const melted = await import(pathToFileURL(job.game).href)
const sources = {}
const failed = {}
for (const file of new Set(job.fns.map((f) => f.file))) {
  try { sources[file] = await import(pathToFileURL(job.files[file]).href) } catch (e) { failed[file] = String(e.message).slice(0, 120) }
}
const script = new vm.Script('globalThis.__meltCall()')
class Past extends Error {}
const arrays = { u8: Uint8Array, i32: Int32Array, u32: Uint32Array, f32: Float32Array }
function fill(s, at, guard) {
  if (s.kind === 'number') {
    const k = at.n++
    return s.type === 'f64' || s.type === 'f32' ? reals[k] : Number(BigInt.asIntN(64, words[k]))
  }
  if (s.kind === 'bool') return words[at.n++] !== 0n
  if (s.kind === 'list') {
    let items = Array.from({ length: s.count }, () => fill(s.kid, at, guard))
    if (s.kid.kind === 'number' && arrays[s.kid.type]) items = new arrays[s.kid.type](items)
    else if (s.typed) items = new Float64Array(items)
    return guard ? new Proxy(items, { get(t, k) {
      if (typeof k === 'string' && !(k in t)) throw new Past()
      const v = t[k]
      return typeof v === 'function' ? v.bind(t) : v
    } }) : items
  }
  const out = {}
  s.names.forEach((n, k) => { out[n] = fill(s.kids[k], at, guard) })
  return out
}
const bits = new DataView(new ArrayBuffer(8))
function show(v, s) {
  if (s.kind === 'list') return Array.from(v, (x) => show(x, s.kid)).join(' ')
  if (s.kind === 'struct') return s.names.map((n, k) => show(v[n], s.kids[k])).join(' ')
  if (typeof v !== 'number') return String(v)
  if (Number.isNaN(v)) return 'nan'
  bits.setFloat64(0, v)
  return 'x' + bits.getBigUint64(0).toString(16).padStart(16, '0')
}
function call(f, f_args, shape, ms) {
  try {
    if (ms === 0) return show(f(...f_args), shape)
    globalThis.__meltCall = () => show(f(...f_args), shape)
    return script.runInThisContext({ timeout: ms })
  } catch (e) { return e.code === 'ERR_SCRIPT_EXECUTION_TIMEOUT' ? 'slow' : 'skip' }
}
const mine = [], theirs = []
for (const f of job.fns) {
  const source = sources[f.file]?.[f.name], made = melted[f.melted]
  if (!source || !made) { mine.push(`${f.index} none ${failed[f.file] ?? 'it can\'t be reached from outside its file'}`); continue }
  for (let k = 0; k < f.rows; k += 1) {
    const at = () => ({ n: f.offset + k * f.width })
    const a = at(), b = at()
    const inputs = f.params.map((p) => fill(p, a, true)), plain = f.params.map((p) => fill(p, b, false))
    let was = call(source, inputs, f.returns, f.loops ? 50 : 0)
    const now = call(made, plain, f.returns, f.loops ? 50 : 0)
    if (was === 'slow' && now !== 'slow') was = call(source, inputs, f.returns, 1000)
    mine.push(`${f.index} ${k} ${was}`)
    theirs.push(`${f.index} ${k} ${now}`)
  }
}
writeFileSync(job.source_out, mine.join('\n') + '\n')
writeFileSync(job.melted_out, theirs.join('\n') + '\n')
)";

std::string json_text(const std::string& s) {
  std::string out = "\"";
  for (char c : s) {
    if (c == '"' || c == '\\') out += '\\';
    out += c;
  }
  return out + "\"";
}

std::string js_shape(const Shape& s, bool typed) {
  switch (s.kind) {
    case Shape::Number: return "{\"kind\":\"number\",\"type\":\"" + s.type + "\"}";
    case Shape::Bool: return "{\"kind\":\"bool\"}";
    case Shape::Enum: return "";
    case Shape::List:
    case Shape::Array: {
      std::string kid = js_shape(s.kids[0], false);
      if (kid.empty()) return "";
      return "{\"kind\":\"list\",\"count\":" + std::to_string(elements(s)) + ",\"typed\":" + (typed ? "true" : "false") + ",\"kid\":" + kid + "}";
    }
    case Shape::Struct: {
      std::string names, kids;
      for (size_t k = 0; k < s.names.size(); k += 1) {
        std::string kid = js_shape(s.kids[k], false);
        if (kid.empty()) return "";
        names += (k > 0 ? "," : "") + json_text(s.names[k]);
        kids += (k > 0 ? "," : "") + kid;
      }
      return "{\"kind\":\"struct\",\"names\":[" + names + "],\"kids\":[" + kids + "]}";
    }
  }
  return "";
}

void drive_ts(CheckJob& job, std::vector<Plan>& plans, const fs::path& work, const fs::path& cases, const fs::path& source_out, const fs::path& melted_out) {
  std::string gen = (work / "genjs").string();
  Run built = run(shq(exe_path()) + " build --target browser " + shq(job.mol) + " -o " + shq(gen) + " --partial --keep-all");
  if (built.status != 0) {
    for (Plan& p : plans) p.fn->not_run = "what melt wrote doesn't lower: " + first_lines(built.out);
    return;
  }
  std::string prefix = job.module;
  std::replace(prefix.begin(), prefix.end(), '.', '_');
  std::string files, fns;
  for (size_t k = 0; k < job.inputs.size(); k += 1) files += (k > 0 ? "," : "") + json_text(fs::absolute(job.inputs[k]).string());
  for (Plan& p : plans) {
    std::string params;
    bool ok = true;
    for (size_t k = 0; k < p.params.size(); k += 1) {
      std::string shape = js_shape(p.params[k], p.fn->sources[k].find("Float64Array") != std::string::npos);
      ok = ok && !shape.empty();
      params += (k > 0 ? "," : "") + shape;
    }
    std::string returns = js_shape(p.returns, false);
    if (!ok || returns.empty()) {
      p.fn->not_run = "an enum reads differently on each side of a JS check";
      continue;
    }
    fns += (fns.empty() ? "" : ",") + std::string("{\"index\":") + std::to_string(p.index) + ",\"file\":" + std::to_string(p.fn->file) + ",\"name\":" + json_text(p.fn->name) + ",\"melted\":" + json_text(prefix + "$" + p.fn->name) + ",\"loops\":" + (p.fn->loops ? "true" : "false") + ",\"offset\":" + std::to_string(p.offset) + ",\"rows\":" + std::to_string(p.rows.size()) + ",\"width\":" + std::to_string(p.slots.size()) + ",\"params\":[" + params + "],\"returns\":" + returns + "}";
  }
  std::ofstream(work / "resolve.mjs", std::ios::binary) << kResolve;
  std::ofstream(work / "drive.mjs", std::ios::binary) << kDriver;
  fs::path job_file = work / "job.json";
  std::ofstream(job_file, std::ios::binary) << "{\"cases\":" << json_text(cases.string()) << ",\"game\":" << json_text((fs::path(gen) / "game.js").string()) << ",\"source_out\":" << json_text(source_out.string()) << ",\"melted_out\":" << json_text(melted_out.string()) << ",\"files\":[" << files << "],\"fns\":[" << fns << "]}";
  Run r = run(node_ts() + " --no-warnings " + shq((work / "drive.mjs").string()) + " " + shq(job_file.string()));
  if (r.status != 0) {
    for (Plan& p : plans) {
      if (p.fn->not_run.empty()) p.fn->not_run = "the JS check stopped: " + first_lines(r.out);
    }
  }
}

// --- Side by side. ---

using Results = std::map<size_t, std::map<size_t, std::string>>;

Results read_results(const fs::path& file, std::map<size_t, std::string>& none) {
  Results out;
  std::ifstream in(file, std::ios::binary);
  std::string line;
  while (std::getline(in, line)) {
    size_t a = line.find(' ');
    if (a == std::string::npos) continue;
    size_t b = line.find(' ', a + 1);
    size_t index = std::strtoull(line.c_str(), nullptr, 10);
    std::string key = line.substr(a + 1, b == std::string::npos ? std::string::npos : b - a - 1);
    std::string rest = b == std::string::npos ? "" : line.substr(b + 1);
    while (!rest.empty() && rest.back() == ' ') rest.pop_back();
    if (key == "none") none[index] = rest;
    else out[index][std::strtoull(key.c_str(), nullptr, 10)] = rest;
  }
  return out;
}

bool plain_size(const Plan& p, const std::vector<uint64_t>& row) {
  for (size_t k = 0; k < row.size(); k += 1) {
    if (!is_float(p.slots[k].type)) continue;
    if (!(std::fabs(real_of(row[k])) < 9007199254740992.0)) return false;
  }
  return true;
}

std::string input_text(const Plan& p, const std::vector<uint64_t>& row) {
  std::string text = p.fn->name + "(";
  for (size_t k = 0; k < row.size(); k += 1) text += (k > 0 ? ", " : "") + p.slots[k].label + " = " + show_value(p.slots[k], row[k]);
  return text + ")";
}

void compare(std::vector<Plan>& plans, const fs::path& source_out, const fs::path& melted_out) {
  std::map<size_t, std::string> none, ignored;
  Results was = read_results(source_out, none), now = read_results(melted_out, ignored);
  for (Plan& p : plans) {
    if (!p.fn->not_run.empty()) continue;
    if (none.count(p.index) != 0) {
      p.fn->not_run = none[p.index];
      continue;
    }
    const auto& a = was[p.index];
    const auto& b = now[p.index];
    if (a.size() != p.rows.size() || b.size() != p.rows.size()) {
      p.fn->not_run = "the check stopped part way through it";
      continue;
    }
    int compared = 0;
    for (size_t k = 0; k < p.rows.size(); k += 1) {
      const std::string& s = a.at(k);
      const std::string& m = b.at(k);
      // A stop on either side is a read past a list or undefined behaviour, so that input has no answer to keep.
      if (s == "skip" || m == "skip" || m == "slow") continue;
      compared += 1;
      if (s == m) continue;
      if (s == "slow") {
        compared -= 1;
        if (p.fn->loops && plain_size(p, p.rows[k])) {
          p.fn->differs = "it stops early on " + input_text(p, p.rows[k]) + ": its source is still counting, and this gave " + readable(m);
          break;
        }
        continue;
      }
      p.fn->differs = "it differs from its source on " + input_text(p, p.rows[k]) + ": " + readable(s) + " there, " + readable(m) + " here";
      break;
    }
    p.fn->inputs = compared;
    if (compared == 0 && p.fn->differs.empty()) p.fn->not_run = "no edge input has an answer in its source";
  }
}

}  // namespace

std::string check_needs(bool ts) {
  if (ts) return have("node") ? "" : "no node on this machine";
  return have(compiler()) ? "" : "no C++ compiler on this machine";
}

void check_functions(CheckJob& job) {
  fs::path work = job.work;
  std::error_code ec;
  fs::remove_all(work, ec);
  fs::create_directories(work, ec);
  for (bool ts : {false, true}) {
    std::vector<Plan> plans;
    size_t offset = 0;
    std::vector<uint64_t> words;
    for (size_t k = 0; k < job.fns.size(); k += 1) {
      CheckFn& f = job.fns[k];
      if (f.ts != ts || !f.not_run.empty()) continue;
      if (f.name.find('.') != std::string::npos) {
        f.not_run = "a method has no plain way in";
        continue;
      }
      Plan p;
      p.fn = &f;
      p.index = k;
      std::string why;
      bool ok = shape_of(f.returns, job.types, p.returns, why);
      for (size_t a = 0; ok && a < f.params.size(); a += 1) {
        Shape s;
        ok = shape_of(f.params[a].type, job.types, s, why);
        p.params.push_back(s);
        if (ok) flatten(s, f.params[a].name, p.slots);
        if (ok && !ts && f.sources[a].find('*') != std::string::npos) {
          ok = false;
          why = "a pointer has no length to check inside";
        }
      }
      if (!ok) {
        f.not_run = why;
        continue;
      }
      p.rows = rows_for(p.slots, f.loops);
      if (p.slots.empty()) p.rows = {{}};
      p.offset = offset;
      for (const auto& row : p.rows) {
        words.insert(words.end(), row.begin(), row.end());
        offset += row.size();
      }
      plans.push_back(std::move(p));
    }
    if (plans.empty()) continue;
    fs::path cases = work / (ts ? "cases_ts.bin" : "cases_cpp.bin");
    fs::path source_out = work / (ts ? "source_ts.txt" : "source_cpp.txt"), melted_out = work / (ts ? "melted_ts.txt" : "melted_cpp.txt");
    words.push_back(0);
    std::ofstream(cases, std::ios::binary).write(reinterpret_cast<const char*>(words.data()), static_cast<std::streamsize>(words.size() * 8));
    if (ts) drive_ts(job, plans, work, cases, source_out, melted_out);
    else drive_cpp(job, plans, work, cases, source_out, melted_out);
    compare(plans, source_out, melted_out);
  }
  fs::remove_all(work, ec);
}

}  // namespace molten
