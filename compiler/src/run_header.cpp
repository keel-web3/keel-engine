// molten_run.hpp, and the main of a run: what snapshot, step and replay compile beside a build.
// The JSON here is the shape both engines answer in. `compiler/protocol/game.ts` is the same shape, for the TS engine.
#include "tools.hpp"

namespace molten {

const char* const kRunHeader = R"RUNTIME(// molten_run.hpp: reading and writing a world. Written by the molten tools. Do not edit.
#pragma once
#include <charconv>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <memory>
#include <optional>
#include <sstream>
#include <unordered_map>
#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#endif
#include "molten.hpp"

namespace mol {

// JSON in. Inputs and replay files only, so it holds what they hold.
struct Json {
  enum Kind { Null, Bool, Num, Str, Arr, Obj } kind = Null;
  bool yes = false;
  std::string text;  // A string, or a number as it was spelled.
  std::vector<Json> items;
  std::vector<std::pair<std::string, Json>> fields;
  const Json& at(const std::string& name) const {
    static const Json none;
    for (const auto& f : fields) {
      if (f.first == name) return f.second;
    }
    return none;
  }
  bool has(const std::string& name) const { return at(name).kind != Null; }
  double number() const { return std::strtod(text.c_str(), nullptr); }
  long long whole() const { return std::strtoll(text.c_str(), nullptr, 10); }
};

class JsonReader {
 public:
  explicit JsonReader(const std::string& s) : s_(s) {}
  bool bad = false;
  Json value() {
    space();
    Json j;
    if (i_ >= s_.size()) { bad = true; return j; }
    char c = s_[i_];
    if (c == '{') {
      j.kind = Json::Obj;
      i_ += 1;
      space();
      if (peek('}')) { i_ += 1; return j; }
      while (!bad) {
        space();
        std::string name = string_text();
        space();
        if (!peek(':')) { bad = true; break; }
        i_ += 1;
        j.fields.emplace_back(name, value());
        space();
        if (peek(',')) { i_ += 1; continue; }
        if (!peek('}')) bad = true;
        i_ += 1;
        break;
      }
    } else if (c == '[') {
      j.kind = Json::Arr;
      i_ += 1;
      space();
      if (peek(']')) { i_ += 1; return j; }
      while (!bad) {
        j.items.push_back(value());
        space();
        if (peek(',')) { i_ += 1; continue; }
        if (!peek(']')) bad = true;
        i_ += 1;
        break;
      }
    } else if (c == '"') {
      j.kind = Json::Str;
      j.text = string_text();
    } else if (s_.compare(i_, 4, "true") == 0) {
      j.kind = Json::Bool;
      j.yes = true;
      i_ += 4;
    } else if (s_.compare(i_, 5, "false") == 0) {
      j.kind = Json::Bool;
      i_ += 5;
    } else if (s_.compare(i_, 4, "null") == 0) {
      i_ += 4;
    } else {
      size_t from = i_;
      while (i_ < s_.size() && std::string("+-0123456789.eE").find(s_[i_]) != std::string::npos) i_ += 1;
      if (from == i_) bad = true;
      j.kind = Json::Num;
      j.text = s_.substr(from, i_ - from);
    }
    return j;
  }

 private:
  bool peek(char c) const { return i_ < s_.size() && s_[i_] == c; }
  void space() {
    while (i_ < s_.size() && std::string(" \n\r\t").find(s_[i_]) != std::string::npos) i_ += 1;
  }
  std::string string_text() {
    std::string out;
    if (!peek('"')) { bad = true; return out; }
    i_ += 1;
    while (i_ < s_.size() && s_[i_] != '"') {
      if (s_[i_] == '\\' && i_ + 1 < s_.size()) {
        i_ += 1;
        char c = s_[i_];
        out += c == 'n' ? '\n' : c == 't' ? '\t' : c == 'r' ? '\r' : c;
      } else {
        out += s_[i_];
      }
      i_ += 1;
    }
    i_ += 1;
    return out;
  }
  const std::string& s_;
  size_t i_ = 0;
};

// A real number as JavaScript prints it, so both engines write the same bytes. A number JSON can't hold is a string.
inline std::string real_text(double x) {
  if (std::isnan(x)) return "\"nan\"";
  if (std::isinf(x)) return x > 0 ? "\"inf\"" : "\"-inf\"";
  if (x == 0) return "0";
  char buffer[64];
  auto end = std::to_chars(buffer, buffer + sizeof(buffer), x, std::chars_format::scientific).ptr;
  std::string all(buffer, end);
  std::string sign = all[0] == '-' ? "-" : "";
  if (!sign.empty()) all.erase(0, 1);
  size_t e = all.find('e');
  int power = std::atoi(all.c_str() + e + 1);
  std::string digits = all.substr(0, e);
  if (digits.size() > 1) digits.erase(1, 1);
  int k = int(digits.size()), n = power + 1;
  if (k <= n && n <= 21) return sign + digits + std::string(size_t(n - k), '0');
  if (0 < n && n <= 21) return sign + digits.substr(0, size_t(n)) + "." + digits.substr(size_t(n));
  if (-6 < n && n <= 0) return sign + "0." + std::string(size_t(-n), '0') + digits;
  std::string out = sign + digits.substr(0, 1);
  if (k > 1) out += "." + digits.substr(1);
  return out + "e" + (n - 1 >= 0 ? "+" : "-") + std::to_string(std::abs(n - 1));
}

inline std::string text_json(const std::string& s) {
  std::string out = "\"";
  for (unsigned char c : s) {
    if (c == '"' || c == '\\') { out += '\\'; out += char(c); }
    else if (c == '\n') out += "\\n";
    else if (c == '\t') out += "\\t";
    else if (c < 0x20) { char b[8]; std::snprintf(b, sizeof b, "\\u%04x", c); out += b; }
    else out += char(c);
  }
  return out + "\"";
}

template <class T> struct is_list : std::false_type {};
template <class T> struct is_list<std::vector<T>> : std::true_type {};
template <class T> struct is_opt : std::false_type {};
template <class T> struct is_opt<std::optional<T>> : std::true_type {};
template <class T> struct is_arr : std::false_type {};
template <class T, size_t N> struct is_arr<std::array<T, N>> : std::true_type {};
template <class T> struct is_row : std::false_type {};
template <class F> struct is_row<Row<F>> : std::true_type {};

template <class T> void to_json(std::string& out, const T& x);

struct JsonFields {
  std::string& out;
  bool first = true;
  bool plain = false;  // A handle is a bare number, not an object.
  void handle(uint64_t h) { plain = true; out += std::to_string(h); }
  template <class T> void field(const char* name, const T& x) {
    out += first ? "{" : ",";
    first = false;
    out += text_json(name) + ":";
    to_json(out, x);
  }
};

// Whole numbers past 2^53 are strings, because a JS number can't hold them.
inline std::string whole_text(long long v) { return v > 9007199254740992ll || v < -9007199254740992ll ? "\"" + std::to_string(v) + "\"" : std::to_string(v); }
inline std::string whole_text(unsigned long long v) { return v > 9007199254740992ull ? "\"" + std::to_string(v) + "\"" : std::to_string(v); }

template <class T> void to_json(std::string& out, const T& x) {
  if constexpr (std::is_same_v<T, bool>) out += x ? "true" : "false";
  else if constexpr (std::is_integral_v<T> && std::is_signed_v<T>) out += whole_text((long long)x);
  else if constexpr (std::is_integral_v<T>) out += whole_text((unsigned long long)x);
  else if constexpr (std::is_floating_point_v<T>) out += real_text(double(x));
  else if constexpr (std::is_same_v<T, std::string>) out += text_json(x);
  else if constexpr (std::is_same_v<T, Vec3>) {
    out += "[" + real_text(x.x) + "," + real_text(x.y) + "," + real_text(x.z) + "]";
  } else if constexpr (std::is_enum_v<T>) out += text_json(mol_names(static_cast<T*>(nullptr))[size_t(x)]);
  else if constexpr (is_row<T>::value) out += std::to_string(x.i);
  else if constexpr (is_opt<T>::value) {
    if (x) to_json(out, *x);
    else out += "null";
  } else if constexpr (is_list<T>::value || is_arr<T>::value) {
    out += "[";
    for (size_t i = 0; i < x.size(); i += 1) {
      if (i > 0) out += ",";
      typename T::value_type item = x[i];
      to_json(out, item);
    }
    out += "]";
  } else {
    JsonFields f{out};
    mol_fields(const_cast<T&>(x), f);
    if (!f.plain) out += f.first ? "{}" : "}";
  }
}

// The digest walks the same values in the same order, as bits, so it doesn't depend on how numbers print.
struct Digest {
  uint64_t h = 0xcbf29ce484222325ull;
  void byte(uint8_t b) { h ^= b; h *= 0x100000001b3ull; }
  void word(uint64_t w) { for (int i = 0; i < 64; i += 8) byte((w >> i) & 255); }
  void real(double x) { word(std::bit_cast<uint64_t>(x)); }
  void text(const std::string& s) { word(s.size()); for (unsigned char c : s) byte(c); }
};

template <class T> void digest(Digest& d, const T& x);

struct DigestFields {
  Digest& d;
  void handle(uint64_t h) { d.word(h); }
  template <class T> void field(const char*, const T& x) { digest(d, x); }
};

template <class T> void digest(Digest& d, const T& x) {
  if constexpr (std::is_same_v<T, bool>) d.byte(x ? 1 : 0);
  else if constexpr (std::is_integral_v<T>) d.word(uint64_t(int64_t(x)));
  else if constexpr (std::is_floating_point_v<T>) d.real(double(x));
  else if constexpr (std::is_same_v<T, std::string>) d.text(x);
  else if constexpr (std::is_same_v<T, Vec3>) { d.real(x.x); d.real(x.y); d.real(x.z); }
  else if constexpr (std::is_enum_v<T>) d.word(uint64_t(x));
  else if constexpr (is_row<T>::value) d.word(x.i);
  else if constexpr (is_opt<T>::value) {
    d.byte(x ? 1 : 0);
    if (x) digest(d, *x);
  } else if constexpr (is_list<T>::value || is_arr<T>::value) {
    d.word(x.size());
    for (size_t i = 0; i < x.size(); i += 1) {
      typename T::value_type item = x[i];
      digest(d, item);
    }
  } else {
    DigestFields f{d};
    mol_fields(const_cast<T&>(x), f);
  }
}

template <class T> void from_json(const Json& j, T& x);

struct ReadFields {
  const Json& j;
  void handle(uint64_t& h) { h = uint64_t(std::strtoull(j.text.c_str(), nullptr, 10)); }
  template <class T> void field(const char* name, T& x) {
    if (j.has(name)) from_json(j.at(name), x);
  }
};

template <class T> void from_json(const Json& j, T& x) {
  if constexpr (std::is_same_v<T, bool>) x = j.yes;
  else if constexpr (std::is_integral_v<T> && std::is_signed_v<T>) x = T(std::strtoll(j.text.c_str(), nullptr, 10));
  else if constexpr (std::is_integral_v<T>) x = T(std::strtoull(j.text.c_str(), nullptr, 10));
  else if constexpr (std::is_floating_point_v<T>) x = T(j.number());
  else if constexpr (std::is_same_v<T, std::string>) x = j.text;
  else if constexpr (std::is_same_v<T, Vec3>) {
    if (j.items.size() == 3) x = Vec3{j.items[0].number(), j.items[1].number(), j.items[2].number()};
  } else if constexpr (std::is_enum_v<T>) {
    auto names = mol_names(static_cast<T*>(nullptr));
    for (size_t i = 0; i < names.size(); i += 1) {
      if (names[i] == j.text) x = T(i);
    }
  } else if constexpr (is_row<T>::value) {
  } else if constexpr (is_opt<T>::value) {
    if (j.kind == Json::Null) { x = std::nullopt; return; }
    typename T::value_type v{};
    from_json(j, v);
    x = v;
  } else if constexpr (is_list<T>::value) {
    x.clear();
    for (const Json& item : j.items) {
      typename T::value_type v{};
      from_json(item, v);
      x.push_back(v);
    }
  } else if constexpr (is_arr<T>::value) {
    for (size_t i = 0; i < x.size() && i < j.items.size(); i += 1) from_json(j.items[i], x[i]);
  } else {
    ReadFields f{j};
    mol_fields(x, f);
  }
}

struct SeedField {
  uint32_t seed;
  void handle(uint64_t&) {}
  template <class T> void field(const char* name, T& x) {
    if constexpr (std::is_integral_v<T>) {
      if (std::string(name) == "seed") x = T(seed);
    }
  }
};
template <class T> void set_seed(T& event, uint32_t seed) {
  SeedField f{seed};
  mol_fields(event, f);
}

// The tables as JSON columns.
struct TablesJson {
  std::string out = "[";
  bool first_table = true, first_column = true;
  void table(const char* name, const char* module, size_t count) {
    if (!first_table) out += "}},";
    first_table = false;
    first_column = true;
    out += "{\"name\":" + text_json(name) + ",\"module\":" + text_json(module) + ",\"count\":" + std::to_string(count) + ",\"columns\":{";
  }
  template <class C> void column(const char* name, const C& column) {
    out += first_column ? "" : ",";
    first_column = false;
    out += text_json(name) + ":";
    to_json(out, column);
  }
  std::string done() { return out + (first_table ? "]" : "}}]"); }
};

struct TablesDigest {
  Digest d;
  void table(const char* name, const char*, size_t count) { d.text(name); d.word(count); }
  template <class C> void column(const char* name, const C& column) { d.text(name); digest(d, column); }
};

// Each let, by table and row.
struct LetsJson {
  std::string out = "{";
  bool first_table = true, open_row = false, first_let = true, any_row = false;
  void lets_of(const char* table) {
    if (open_row) out += "}";
    open_row = false;
    if (!first_table) out += "],";
    first_table = false;
    any_row = false;
    out += text_json(table) + ":[";
  }
  void row(size_t) {
    if (open_row) out += "},";
    open_row = true;
    first_let = true;
    out += "{";
  }
  template <class T> void let(const char* name, const T& value) {
    out += first_let ? "" : ",";
    first_let = false;
    out += text_json(name) + ":";
    to_json(out, value);
  }
  std::string done() { return out + (open_row ? "}" : "") + (first_table ? "}" : "]}"); }
};

inline std::string hex16(uint64_t v) {
  char b[17];
  std::snprintf(b, sizeof b, "%016llx", (unsigned long long)v);
  return b;
}

}  // namespace mol
)RUNTIME";

// game.cpp: game_snapshot, game_step and a main that plays a replay file. The same two calls stand in the TS engine.
const char* const kRunMain = R"RUNTIME(
#ifdef MOLTEN_SAVE_STORE
#include "keel/platform/save.hpp"
keel::platform::SaveStore& MOLTEN_SAVE_STORE();
#endif
namespace molten_game {

struct Failure {
  std::string table, what;
  uint64_t row = 0;
};

struct Game {
  World w;
  uint32_t seed = 0;
  int64_t frame = 0;  // Steps taken. It's the tick until a pause stops the tick and not the frame.
  std::vector<Failure> failed;
  std::string bad;
  long failures = 0;
/*UI-GAME*/};

inline Game* the_game = nullptr;

inline void note_failure(mol::Report& report, const char* what, uint64_t row) {
  the_game->failures += 1;
  if (the_game->failed.size() < 64) the_game->failed.push_back({report.table, what, row});
}

inline void new_game(Game& g, uint32_t seed) {
  g.seed = seed;
  molten_world::start(g.w);
  begin(g.w, seed);
  settle(g.w);
}

inline std::string digest_of(Game& g) {
  mol::TablesDigest v;
  v.d.word(uint64_t(g.w.tick));
  tables(g.w, v);
  return mol::hex16(v.d.h);
}

// game_snapshot: the same tables on either engine. lets are worked out from the table as it stands.
inline std::string game_snapshot(Game& g, bool with_lets = true) {
  mol::TablesJson t;
  tables(g.w, t);
  std::string out = "{\"schema\":\"molten-snapshot@1\",\"engine\":\"cpp\",\"frame\":" + std::to_string(g.frame) + ",\"tick\":" + std::to_string(g.w.tick) + ",\"seed\":" + std::to_string(g.seed) + ",\"digest\":\"" + digest_of(g) + "\",\"tables\":" + t.done();
  if (with_lets) {
    mol::LetsJson l;
    lets(g.w, l);
    out += ",\"lets\":" + l.done();
  }
  return out + "}";
}

/*UI-FNS*/inline void apply_input(Game& g, const mol::Json& j) {
  bool known = false;
  if (j.has("set")) known = set_input(j.at("set").text, j.at("value"));
  else if (j.has("send")) { known = do_send(g.w, j.at("send").text, j); settle(g.w); }
  else if (j.has("spawn")) { known = do_spawn(g.w, j.at("spawn").text, j.at("value")); settle(g.w); }
  else if (j.has("action")) { known = do_action(g.w, j.at("action").text, j.at("value")); settle(g.w); }/*UI-INPUT*/
  if (!known && g.bad.empty()) g.bad = "input at frame " + std::to_string(g.frame) + " names nothing this build has: " + j.at("set").text + j.at("send").text + j.at("spawn").text + j.at("action").text/*UI-NAME*/;
}

inline void one_frame(Game& g, const std::vector<const mol::Json*>& inputs) {
/*UI-FRAME*/  for (const mol::Json* j : inputs) apply_input(g, *j);
#ifdef MOLTEN_PROBE
  molp::frame_now = g.frame + 1;
#endif
  molten_world::step(g.w);
  g.frame += 1;
  for (const mol::KnownMiss& k : mol::known_missed) {
    g.failures += 1;
    if (g.failed.size() < 64) g.failed.push_back({k.table, k.what, k.row});
  }
  mol::known_missed.clear();
  static mol::Report report;
  report = mol::Report{};
  report.on_fail = note_failure;
  check_always(g.w, report);
}

// game_step: run `ticks` frames with these inputs, and say what the world is.
inline std::string game_step(Game& g, const mol::Json& request) {
  int64_t ticks = request.at("ticks").whole();
  for (int64_t k = 0; k < ticks; k += 1) {
    std::vector<const mol::Json*> now;
    for (const mol::Json& j : request.at("inputs").items) {
      if (j.at("frame").whole() == g.frame) now.push_back(&j);
    }
    one_frame(g, now);
  }
  return game_snapshot(g);
}

// A host's place to keep text by name. Having none is fine: a sandboxed page can't keep, and the game still plays.
class SaveStore {
 public:
  virtual ~SaveStore() = default;
  virtual std::optional<std::string> read(const std::string& name) = 0;
  virtual void write(const std::string& name, const std::string& text) = 0;
  virtual void clear(const std::string& name) = 0;
};

struct SavedJson {
  std::string out = "{";
  std::string store;  // A build has one store: the compiler refuses a second name.
  bool first = true;
  template <class T> void var(const char* name_of_store, const char* name, const T& value) {
    store = name_of_store;
    out += (first ? "" : ",") + mol::text_json(name) + ":";
    first = false;
    mol::to_json(out, value);
  }
};

struct SavedRead {
  const mol::Json& vars;
  bool whole = true;
  std::vector<std::function<void()>> sets;
  template <class T> void var(const char*, const char* name, T& value) {
    if (!vars.has(name)) { whole = false; return; }
    // Read into a copy, so a save that fails part way leaves the game as it was.
    auto copy = std::make_shared<T>(value);
    mol::from_json(vars.at(name), *copy);
    sets.push_back([&value, copy] { value = *copy; });
  }
};

inline std::string save_sum(const std::string& text) {
  mol::Digest d;
  d.text(text);
  return mol::hex16(d.h);
}

// One file's text: what `save` keeps, and a sum over it so a damaged file is refused and not half read.
inline std::string save_text(Game& g) {
  SavedJson s;
  saved(g.w, s);
  std::string vars = s.out + "}";
  return "{\"schema\":\"molten-save@1\",\"store\":" + mol::text_json(s.store) + ",\"sum\":\"" + save_sum(vars) + "\",\"vars\":" + vars + "}";
}

inline std::string save_name(Game& g) {
  SavedJson s;
  saved(g.w, s);
  return s.store;
}

// True if the text was a good save of this game, and is now in it. False leaves the game alone: a bad save starts a new game, never a broken one.
inline bool load_text(Game& g, const std::string& text) {
  mol::JsonReader reader(text);
  mol::Json j = reader.value();
  if (reader.bad || !j.has("schema") || !j.has("vars") || !j.has("sum") || !j.has("store")) return false;
  if (j.at("schema").text != "molten-save@1" || j.at("store").text != save_name(g)) return false;
  size_t from = text.find("\"vars\":");
  if (from == std::string::npos || text.empty() || text.back() != '}') return false;
  if (save_sum(text.substr(from + 7, text.size() - from - 8)) != j.at("sum").text) return false;
  SavedRead r{j.at("vars")};
  saved(g.w, r);
  if (!r.whole) return false;
  for (auto& set : r.sets) set();
  return true;
}

// A store for a host: writes only what changed.
struct Keeper {
  SaveStore* store = nullptr;
  std::string last;
  bool restore(Game& g) {
    if (store == nullptr || save_name(g).empty()) return false;
    std::optional<std::string> text = store->read(save_name(g));
    if (!text || !load_text(g, *text)) return false;
    last = *text;
    return true;
  }
  void keep(Game& g) {
    if (store == nullptr || save_name(g).empty()) return;
    std::string now = save_text(g);
    if (now == last) return;
    store->write(save_name(g), now);
    last = std::move(now);
  }
  void forget(Game& g) {
    if (store != nullptr && !save_name(g).empty()) store->clear(save_name(g));
    last.clear();
  }
};

#ifdef __EMSCRIPTEN__
// A page: localStorage, and any throw from it means nothing's kept. These run inside try, so a blocked store only reads as empty.
EM_JS(char*, molten_store_read, (const char* name), {
  try {
    const value = localStorage.getItem(UTF8ToString(name));
    if (value === null) return 0;
    const size = lengthBytesUTF8(value) + 1, at = _malloc(size);
    stringToUTF8(value, at, size);
    return at;
  } catch (e) { return 0; }
});
EM_JS(void, molten_store_write, (const char* name, const char* text), {
  try { localStorage.setItem(UTF8ToString(name), UTF8ToString(text)); } catch (e) {}
});
EM_JS(void, molten_store_clear, (const char* name), {
  try { localStorage.removeItem(UTF8ToString(name)); } catch (e) {}
});
class HostStore final : public SaveStore {
 public:
  explicit HostStore(std::string prefix) : prefix_(std::move(prefix)) {}
  std::optional<std::string> read(const std::string& name) override {
    char* at = molten_store_read((prefix_ + name).c_str());
    if (at == nullptr) return std::nullopt;
    std::string out = at;
    std::free(at);
    return out;
  }
  void write(const std::string& name, const std::string& text) override { molten_store_write((prefix_ + name).c_str(), text.c_str()); }
  void clear(const std::string& name) override { molten_store_clear((prefix_ + name).c_str()); }
 private:
  std::string prefix_;
};
#elif defined(MOLTEN_SAVE_STORE)
// A platform layer's store: the save's text in keel-save@1, in two slots, in pieces that fit a field.
class HostStore final : public SaveStore {
 public:
  explicit HostStore(std::string) {}
  std::optional<std::string> read(const std::string& name) override {
    keel::platform::SaveSlots slots(MOLTEN_SAVE_STORE(), name);
    const keel::platform::LoadResult got = slots.load();
    if (!got.save) return std::nullopt;
    std::string out;
    for (int i = 0; const keel::platform::SaveField* field = got.save->find("molten." + std::to_string(i)); i += 1) out.append(field->bytes.begin(), field->bytes.end());
    return out;
  }
  void write(const std::string& name, const std::string& text) override {
    keel::platform::Save save;
    save.name = name, save.version = 1;
    for (size_t at = 0; at < text.size(); at += kPiece) save.set_text("molten." + std::to_string(at / kPiece), std::string_view(text).substr(at, kPiece));
    keel::platform::SaveSlots(MOLTEN_SAVE_STORE(), name).write(std::move(save));
  }
  void clear(const std::string& name) override {
    MOLTEN_SAVE_STORE().remove(name + ".0");
    MOLTEN_SAVE_STORE().remove(name + ".1");
  }
 private:
  static constexpr size_t kPiece = 60000;
};
#else
// A folder: one file a store, written beside itself and moved into place, so a crash mid-write leaves the last save.
class HostStore final : public SaveStore {
 public:
  explicit HostStore(std::string folder) : folder_(std::move(folder)) {}
  std::optional<std::string> read(const std::string& name) override {
    std::ifstream in(path(name), std::ios::binary);
    if (!in) return std::nullopt;
    std::stringstream buffer;
    buffer << in.rdbuf();
    return buffer.str();
  }
  void write(const std::string& name, const std::string& text) override {
    std::error_code ec;
    std::filesystem::create_directories(folder_, ec);
    const std::string temp = path(name) + ".new";
    { std::ofstream(temp, std::ios::binary) << text; }
    std::filesystem::rename(temp, path(name), ec);
  }
  void clear(const std::string& name) override {
    std::error_code ec;
    std::filesystem::remove(path(name), ec);
  }
 private:
  std::string path(const std::string& name) const { return folder_ + "/" + name + ".save"; }
  std::string folder_;
};
#endif

}  // namespace molten_game

int main(int argc, char** argv) {
  using namespace molten_game;
  if (argc < 2) return 2;
  std::ifstream in(argv[1], std::ios::binary);
  std::stringstream buffer;
  buffer << in.rdbuf();
  std::string text = buffer.str();
  mol::JsonReader reader(text);
  mol::Json run = reader.value();
  if (reader.bad || !in) {
    std::puts("{\"type\":\"done\",\"bad\":\"the replay file doesn't parse\"}");
    return 3;
  }
  std::vector<int64_t> at;
  for (int i = 2; i < argc; i += 1) at.push_back(std::strtoll(argv[i], nullptr, 10));
  static Game game;
  the_game = &game;
  new_game(game, uint32_t(run.at("seed").whole()));
  int64_t frames = run.at("frames").whole();
  std::map<int64_t, std::vector<const mol::Json*>> inputs;
  for (const mol::Json& j : run.at("inputs").items) inputs[j.at("frame").whole()].push_back(&j);
  std::string checkpoints;
  auto stops = [&](int64_t frame) {
    if (std::find(at.begin(), at.end(), frame) != at.end()) std::printf("%s\n", game_snapshot(game).c_str());
    if (frame % 60 == 0 && frame != 0) checkpoints += (checkpoints.empty() ? "\"" : ",\"") + std::to_string(frame) + "\":\"" + digest_of(game) + "\"";
  };
  stops(0);
  size_t told = 0;
  for (int64_t f = 0; f < frames; f += 1) {
    one_frame(game, inputs[f]);
    for (; told < game.failed.size(); told += 1) {
      const Failure& x = game.failed[told];
      std::printf("{\"type\":\"always\",\"frame\":%lld,\"tick\":%lld,\"table\":%s,\"row\":%llu,\"what\":%s}\n", (long long)game.frame, (long long)game.w.tick, mol::text_json(x.table).c_str(), (unsigned long long)x.row, mol::text_json(x.what).c_str());
    }
    stops(game.frame);
  }
  std::string counts;
  mol::TablesJson none;
  (void)none;
#ifdef MOLTEN_PROBE
  molp::dump();
#endif
  std::printf("{\"type\":\"done\",\"frames\":%lld,\"tick\":%lld,\"digest\":\"%s\",\"failures\":%ld,\"checkpoints\":{%s}", (long long)game.frame, (long long)game.w.tick, digest_of(game).c_str(), game.failures, checkpoints.c_str());
  if (!game.bad.empty()) std::printf(",\"bad\":%s", mol::text_json(game.bad).c_str());
  std::puts("}");
  return 0;
}
)RUNTIME";

// molten_probe.hpp: what a build for `why` and `try` adds. A number can change by name, and a fn says what it saw.
const char* const kProbeHeader = R"RUNTIME(// molten_probe.hpp: numbers by name, and a trace of one row's fns. Written by the molten tools. Do not edit.
#pragma once
#include <cstdio>
#include <cstdlib>
#include <map>
#include <string>
#include "molten.hpp"

namespace mol {
template <class T> void to_json(std::string& out, const T& x);
}

namespace molp {

// MOLTEN_TRY is key=value;key=value. Nothing else reads it.
inline const std::map<std::string, double>& tries() {
  static const std::map<std::string, double> table = [] {
    std::map<std::string, double> out;
    const char* text = std::getenv("MOLTEN_TRY");
    std::string all = text == nullptr ? "" : text;
    size_t at = 0;
    while (at < all.size()) {
      size_t end = all.find(';', at);
      std::string one = all.substr(at, end == std::string::npos ? std::string::npos : end - at);
      size_t eq = one.find('=');
      if (eq != std::string::npos) out[one.substr(0, eq)] = std::strtod(one.c_str() + eq + 1, nullptr);
      if (end == std::string::npos) break;
      at = end + 1;
    }
    return out;
  }();
  return table;
}

template <class T> inline T num(const char* key, T written) {
  const auto& table = tries();
  if (table.empty()) return written;
  auto hit = table.find(key);
  return hit == table.end() ? written : T(hit->second);
}

struct Want {
  bool on = false;
  std::string table;
  size_t row = 0;
  long long frame = 0;
};

inline const Want& want() {
  static const Want w = [] {
    Want out;
    const char* text = std::getenv("MOLTEN_TRACE");
    if (text == nullptr) return out;
    char table[128] = {0};
    unsigned long long row = 0;
    long long frame = 0;
    if (std::sscanf(text, "%127s %llu %lld", table, &row, &frame) == 3) {
      out.on = true;
      out.table = table;
      out.row = size_t(row);
      out.frame = frame;
    }
    return out;
  }();
  return w;
}

inline long long frame_now = 0;
inline bool tracing = false;
inline std::string log;
inline size_t events = 0;

inline void event(const std::string& text) {
  if (events > 200000) return;
  log += (events == 0 ? "" : ",") + text;
  events += 1;
}

inline void row(const char* table, const char* id, size_t r) {
  const Want& w = want();
  tracing = w.on && r == w.row && frame_now == w.frame && w.table == table;
  if (tracing) event(std::string("{\"t\":\"rule\",\"name\":\"") + id + "\"}");
}

inline void spawn(const char* table, const char* id, size_t r) {
  const Want& w = want();
  tracing = w.on && r == w.row && w.table == table;
  if (tracing) event(std::string("{\"t\":\"rule\",\"name\":\"") + id + "\"}");
}

inline void stop() { tracing = false; }

inline void dump() {
  if (want().on) std::printf("{\"type\":\"trace\",\"events\":[%s]}\n", log.c_str());
}

// One call of a fn. Its arguments and lets go out only while the row asked for is running.
struct Fn {
  bool on;
  Fn(const char* name, const char* file, int line) : on(tracing) {
    if (on) event(std::string("{\"t\":\"call\",\"fn\":\"") + name + "\",\"file\":\"" + file + "\",\"line\":" + std::to_string(line) + "}");
  }
  ~Fn() {
    if (on) event("{\"t\":\"end\"}");
  }
  template <class T> void arg(const char* name, const T& x) {
    if (!on) return;
    std::string text;
    mol::to_json(text, x);
    event(std::string("{\"t\":\"arg\",\"name\":\"") + name + "\",\"value\":" + text + "}");
  }
  template <class T> void let(const char* name, int line, const T& x) {
    if (!on) return;
    std::string text;
    mol::to_json(text, x);
    event(std::string("{\"t\":\"let\",\"name\":\"") + name + "\",\"line\":" + std::to_string(line) + ",\"value\":" + text + "}");
  }
  template <class T> T ret(const T& x) {
    if (on) {
      std::string text;
      mol::to_json(text, x);
      event("{\"t\":\"ret\",\"value\":" + text + "}");
    }
    return x;
  }
};

}  // namespace molp
)RUNTIME";

}  // namespace molten
