// Group scopes and the fact filter. One parser serves `target where`, `molten targets --where` and the named groups.
#include "target_groups.hpp"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <memory>

#include "targets.hpp"

namespace molten {

namespace {

const std::vector<std::pair<std::string, std::string>>& groups() {
  // Each named group is a filter, so a group means one thing and `targets --where` can show it.
  static const std::vector<std::pair<std::string, std::string>> list = {
      {"all", ""},
      {"3d", "draws in [polygons, gpu-fixed, gpu-shaders, gpu-modern]"},
      {"2d", "draws == tiles"},
      {"retro", "draws in [tiles, polygons, gpu-fixed]"},  // No programmable pixel stage: tiles, early 3D, fixed GPU.
      {"handheld", "handheld == true"},
  };
  return list;
}

enum class Type { Number, Word, Bool };

bool fact_type(const std::string& fact, Type& type) {
  static const char* const numbers[] = {"width", "height", "bits", "depth", "colours", "ram"};
  static const char* const words[] = {"id", "class", "cpu", "draws"};
  static const char* const bools[] = {"fpu", "handheld", "clock", "entropy", "deterministic_only"};
  for (const char* n : numbers) {
    if (fact == n) return type = Type::Number, true;
  }
  for (const char* n : words) {
    if (fact == n) return type = Type::Word, true;
  }
  for (const char* n : bools) {
    if (fact == n) return type = Type::Bool, true;
  }
  return false;
}

bool as_number(const std::string& text, double& out) {
  if (text.empty()) return false;
  char* end = nullptr;
  out = std::strtod(text.c_str(), &end);
  return end != nullptr && *end == '\0' && (std::isdigit(static_cast<unsigned char>(text[0])) || text[0] == '-' || text[0] == '.');
}

struct Tok {
  std::string text;
  bool quoted = false;
};

bool lex(const std::string& s, std::vector<Tok>& out, std::string& why) {
  size_t i = 0;
  auto word_char = [](char c) { return std::isalnum(static_cast<unsigned char>(c)) || c == '_' || c == '-' || c == '.'; };
  while (i < s.size()) {
    char c = s[i];
    if (std::isspace(static_cast<unsigned char>(c))) {
      i += 1;
    } else if (c == '"') {
      size_t end = s.find('"', i + 1);
      if (end == std::string::npos) return why = "a quote isn't closed", false;
      out.push_back({s.substr(i + 1, end - i - 1), true});
      i = end + 1;
    } else if (c == '(' || c == ')' || c == '[' || c == ']' || c == ',') {
      out.push_back({std::string(1, c)});
      i += 1;
    } else if (c == '=' || c == '!' || c == '<' || c == '>') {
      bool two = i + 1 < s.size() && s[i + 1] == '=';
      std::string op = s.substr(i, two ? 2 : 1);
      if (op == "=" || op == "!") return why = "`" + op + "` isn't a comparison: use ==, !=, <, <=, > or >=", false;
      out.push_back({op});
      i += op.size();
    } else if (word_char(c)) {
      size_t end = i;
      while (end < s.size() && word_char(s[end])) end += 1;
      out.push_back({s.substr(i, end - i)});
      i = end;
    } else {
      return why = std::string("`") + c + "` has no place in a filter", false;
    }
  }
  return true;
}

// A target's fact, or nothing while checking a filter's shape.
struct Facts {
  const TargetProfile* t = nullptr;
  std::map<std::string, std::string>* read = nullptr;
  std::string get(const std::string& fact) const {
    std::string v = fact_text(*t, fact);
    if (read != nullptr) (*read)[fact] = v;
    return v;
  }
};

class Reader {
 public:
  Reader(std::vector<Tok> toks, Facts facts) : toks_(std::move(toks)), facts_(facts) {}
  std::string why;

  bool run(bool& value) {
    value = either();
    if (!why.empty()) return false;
    if (at_ < toks_.size()) return fail("`" + toks_[at_].text + "` follows a whole filter: join with `and` or `or`"), false;
    return true;
  }

 private:
  std::vector<Tok> toks_;
  Facts facts_;
  size_t at_ = 0;

  bool checking() const { return facts_.t == nullptr; }
  bool fail(const std::string& message) {
    if (why.empty()) why = message;
    return false;
  }
  bool is(const char* text) const { return at_ < toks_.size() && !toks_[at_].quoted && toks_[at_].text == text; }
  bool take(const char* text) {
    if (!is(text)) return false;
    at_ += 1;
    return true;
  }

  // `and` binds tighter than `or`. Both sides are always read, so a check sees every fact.
  bool either() {
    bool v = both();
    while (why.empty() && take("or")) {
      bool r = both();
      v = v || r;
    }
    return v;
  }
  bool both() {
    bool v = negated();
    while (why.empty() && take("and")) {
      bool r = negated();
      v = v && r;
    }
    return v;
  }
  bool negated() {
    if (take("not")) return !negated();
    return atom();
  }

  bool value(Tok& out) {
    if (at_ >= toks_.size()) return fail("a value is missing at the end");
    out = toks_[at_];
    if (!out.quoted && (out.text == "(" || out.text == ")" || out.text == "[" || out.text == "]" || out.text == "," || out.text == "and" || out.text == "or" || out.text == "not")) {
      return fail("a value is missing before `" + out.text + "`");
    }
    at_ += 1;
    return true;
  }

  // Whether a literal can be this fact's value, so a typo is an error, not a scope that reaches nothing.
  bool fits(const std::string& fact, Type type, const Tok& v) {
    double n = 0;
    if (v.text == "any" || v.text == "none") return true;
    if (type == Type::Number && !as_number(v.text, n)) return fail("`" + fact + "` is a number, and `" + v.text + "` isn't");
    if (type == Type::Bool && v.text != "true" && v.text != "false") return fail("`" + fact + "` is true or false");
    if (fact == "draws") {
      static const char* const draws[] = {"tiles", "polygons", "gpu-fixed", "gpu-shaders", "gpu-modern"};
      if (std::none_of(draws, draws + 5, [&](const char* d) { return v.text == d; })) {
        return fail("`" + v.text + "` isn't a way to draw: tiles, polygons, gpu-fixed, gpu-shaders, gpu-modern or none");
      }
    }
    if (fact == "class" && find_class(v.text) == nullptr) {
      std::string all;
      for (const TargetClass& c : target_classes()) all += (all.empty() ? "" : ", ") + c.id;
      return fail("`" + v.text + "` isn't a class: " + all);
    }
    return true;
  }

  static bool equal(const std::string& fact_value, const std::string& literal) {
    double a = 0, b = 0;
    if (as_number(fact_value, a) && as_number(literal, b)) return a == b;
    return fact_value == literal;
  }

  bool atom() {
    if (take("(")) {
      bool v = either();
      if (!take(")")) return fail("a `(` isn't closed");
      return v;
    }
    if (at_ >= toks_.size()) return fail("the filter ends where a fact should be");
    Tok fact = toks_[at_];
    Type type;
    if (fact.quoted || !fact_type(fact.text, type)) {
      std::string all;
      for (const std::string& f : fact_names()) all += (all.empty() ? "" : ", ") + f;
      return fail("`" + fact.text + "` isn't a fact: " + all);
    }
    at_ += 1;
    std::string have = checking() ? "" : facts_.get(fact.text);
    if (take("in")) {
      if (!take("[")) return fail("`in` takes a list: `draws in [tiles, polygons]`");
      bool any = false;
      while (why.empty()) {
        Tok v;
        if (!value(v) || !fits(fact.text, type, v)) return false;
        any = any || (!checking() && equal(have, v.text));
        if (take("]")) break;
        if (!take(",")) return fail("a list reads `[a, b]`");
      }
      return any;
    }
    static const char* const ops[] = {"==", "!=", "<=", ">=", "<", ">"};
    for (const char* op : ops) {
      if (!take(op)) continue;
      Tok v;
      if (!value(v) || !fits(fact.text, type, v)) return false;
      std::string o = op;
      if (o == "==") return !checking() && equal(have, v.text);
      if (o == "!=") return !checking() && !equal(have, v.text);
      double a = 0, b = 0;
      if (type != Type::Number || !as_number(v.text, b)) return fail("`" + o + "` compares numbers");
      // A fact that's `any` or `none` is no number, so it's never above or below one.
      if (checking() || !as_number(have, a)) return false;
      return o == "<" ? a < b : o == "<=" ? a <= b : o == ">" ? a > b : a >= b;
    }
    if (type != Type::Bool) return fail("`" + fact.text + "` needs a comparison: `" + fact.text + " == ...`");
    return !checking() && have == "true";
  }
};

bool evaluate(const std::string& text, Facts facts, bool& value, std::string& why) {
  std::vector<Tok> toks;
  if (!lex(text, toks, why)) return false;
  if (toks.empty()) return why = "the filter is empty", false;
  Reader r(std::move(toks), facts);
  bool ok = r.run(value);
  why = r.why;
  return ok;
}

}  // namespace

const std::vector<std::string>& fact_names() {
  static const std::vector<std::string> names = {"id", "class", "width", "height", "bits", "cpu", "fpu", "draws", "depth", "colours", "handheld", "clock", "entropy", "deterministic_only", "ram"};
  return names;
}

const std::vector<std::string>& group_names() {
  static const std::vector<std::string> names = [] {
    std::vector<std::string> out;
    for (const auto& [name, filter] : groups()) out.push_back(name);
    return out;
  }();
  return names;
}

bool is_group(const std::string& name) {
  const auto& names = group_names();
  return std::find(names.begin(), names.end(), name) != names.end();
}

std::string group_filter(const std::string& name) {
  for (const auto& [group, filter] : groups()) {
    if (group == name) return filter;
  }
  return "";
}

std::string fact_text(const TargetProfile& t, const std::string& fact) {
  if (fact == "id") return t.id;
  if (fact == "class") return t.cls;
  if (fact == "ram") {
    auto at = t.budgets.find("ram");
    return at == t.budgets.end() ? "any" : std::to_string(at->second);
  }
  const JsonValue* v = t.facts.find(fact);
  if (v == nullptr || v->kind == JsonValue::Null) return "any";
  if (v->kind == JsonValue::Bool) return v->yes ? "true" : "false";
  return v->text;
}

std::string filter_problem(const std::string& text) {
  bool value = false;
  std::string why;
  evaluate(text, Facts{}, value, why);
  return why;
}

bool filter_matches(const std::string& text, const TargetProfile& t, std::map<std::string, std::string>* read) {
  bool value = false;
  std::string why;
  return evaluate(text, Facts{&t, read}, value, why) && value;
}

bool scope_reaches(const std::string& name, const std::string& filter, const TargetProfile& t, std::map<std::string, std::string>* read) {
  if (name == "all") return true;
  if (name == "where") return filter_matches(filter, t, read);
  return is_group(name) && filter_matches(group_filter(name), t, read);
}

}  // namespace molten
