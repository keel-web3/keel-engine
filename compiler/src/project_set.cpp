// molten project set and unset: one field of molten.json, one writer for agents and the editor alike. The text is
// changed only where the value is, so spacing, key order and one-line entries stay as written, and a set then an unset
// gives back the same bytes. The result is checked as `molten project` and `molten check` would check it, and only a
// result that brings no new problem is written: to a file beside it, then renamed over it.
#include <unistd.h>

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <set>
#include <sstream>

#include "activity.hpp"
#include "cameras.hpp"
#include "json.hpp"
#include "project_file.hpp"
#include "tools.hpp"
#include "weights.hpp"

namespace fs = std::filesystem;

namespace molten {

std::string diagnostic_json(const Diagnostic& d, const std::string& file, const char* severity);
void print_diagnostic(const Diagnostic& d, const std::string& file);

namespace {

// A field `project set` writes: what it takes, in words, and the JSON it writes for a value, or false for one it
// doesn't take. A new field is one more line here, once molten.json reads it.
struct Field {
  const char* name;
  const char* takes;
  bool (*literal)(const std::string& value, std::string& out);
};

const Field kFields[] = {
    {"deterministic", "true or false: false lets a rule or an on read `now` and `entropy()`",
     [](const std::string& v, std::string& out) {
       out = v;
       return v == "true" || v == "false";
     }},
    {"weight", "the level of a piece that says none: core, faithful, close, loose or extra",
     [](const std::string& v, std::string& out) {
       out = json_string(v);
       return weight_level(v) >= 0;
     }},
    {"record", "true or false: true keeps a tape of every Play in the editor, so it can go back to any tick",
     [](const std::string& v, std::string& out) {
       out = v;
       return v == "true" || v == "false";
     }},
    {"cameras", "the camera kinds the game can use, joined by commas: follow,orbit,side_scroller (see `molten support`)",
     [](const std::string& v, std::string& out) {
       std::string list, kind;
       std::istringstream in(v);
       while (std::getline(in, kind, ',')) {
         if (camera_kind(kind) == nullptr) return false;
         list += (list.empty() ? "" : ", ") + json_string(kind);
       }
       out = "[" + list + "]";
       return !list.empty();
     }},
};

const Field* field_named(const std::string& name) {
  for (const Field& f : kFields) {
    if (name == f.name) return &f;
  }
  return nullptr;
}

// A JSON value where it sits in the text: [start, end), and for a member, its key's quotes at [key_start, key_end).
struct Spot {
  char kind = 0;  // '{', '[', '"', or 'v' for a number, true, false or null.
  size_t start = 0, end = 0;
  std::string text;  // A string's contents.
  std::string key;
  size_t key_start = 0, key_end = 0;
  std::vector<Spot> kids;  // An object's members or an array's items, in order.

  int index(const std::string& name) const {
    for (size_t i = 0; i < kids.size(); i += 1) {
      if (kids[i].key == name) return static_cast<int>(i);
    }
    return -1;
  }
};

class Scan {
 public:
  explicit Scan(const std::string& s) : s_(s) {}
  bool whole(Spot& out) {
    if (!value(out)) return false;
    space();
    return i_ == s_.size();
  }

 private:
  const std::string& s_;
  size_t i_ = 0;

  void space() {
    while (i_ < s_.size() && (s_[i_] == ' ' || s_[i_] == '\n' || s_[i_] == '\r' || s_[i_] == '\t')) i_ += 1;
  }
  bool string(std::string& out) {
    if (i_ >= s_.size() || s_[i_] != '"') return false;
    for (i_ += 1; i_ < s_.size(); i_ += 1) {
      char c = s_[i_];
      if (c == '"') {
        i_ += 1;
        return true;
      }
      if (c == '\\' && i_ + 1 < s_.size()) {
        char e = s_[++i_];
        out += e == 'n' ? '\n' : e == 't' ? '\t' : e == 'r' ? '\r' : e == 'b' ? '\b' : e == 'f' ? '\f' : e;
        if (e == 'u') {
          out += s_.substr(i_ + 1, 4);  // Kept as written: the names compared here are plain.
          i_ += 4;
        }
        continue;
      }
      out += c;
    }
    return false;
  }
  bool value(Spot& out) {
    space();
    if (i_ >= s_.size()) return false;
    out.start = i_;
    char c = s_[i_];
    if (c == '"') {
      out.kind = '"';
      if (!string(out.text)) return false;
    } else if (c == '{' || c == '[') {
      out.kind = c;
      char close = c == '{' ? '}' : ']';
      i_ += 1;
      space();
      if (i_ < s_.size() && s_[i_] == close) {
        i_ += 1;
      } else {
        while (true) {
          Spot kid;
          if (c == '{') {
            space();
            kid.key_start = i_;
            if (!string(kid.key)) return false;
            kid.key_end = i_;
            space();
            if (i_ >= s_.size() || s_[i_] != ':') return false;
            i_ += 1;
          }
          if (!value(kid)) return false;
          out.kids.push_back(std::move(kid));
          space();
          if (i_ < s_.size() && s_[i_] == ',') {
            i_ += 1;
            continue;
          }
          if (i_ < s_.size() && s_[i_] == close) {
            i_ += 1;
            break;
          }
          return false;
        }
      }
    } else {
      out.kind = 'v';
      while (i_ < s_.size() && std::string(",]} \n\r\t").find(s_[i_]) == std::string::npos) i_ += 1;
      if (i_ == out.start) return false;
    }
    out.end = i_;
    return true;
  }
};

struct Edit {
  const std::string& s;
  std::string raw(const Spot& v) const { return s.substr(v.start, v.end - v.start); }
  // What's between member i and the next: a comma and the spacing a person put there.
  std::string gap(const Spot& a, const Spot& b) const { return s.substr(a.end, b.key_start - a.end); }
  std::string colon(const Spot& m) const { return s.substr(m.key_end, m.start - m.key_end); }
  // What goes before a member added after member i of `obj`: the gap beside it, or the spacing after `{`.
  std::string sep(const Spot& obj, size_t i) const {
    if (i + 1 < obj.kids.size()) return gap(obj.kids[i], obj.kids[i + 1]);
    if (i > 0) return gap(obj.kids[i - 1], obj.kids[i]);
    std::string ws = s.substr(obj.start + 1, obj.kids[0].key_start - obj.start - 1);
    return "," + (ws.empty() ? std::string(" ") : ws);
  }
  // The text with member `key` added after member i of `obj`.
  std::string insert(const Spot& obj, size_t i, const std::string& key, const std::string& literal) const {
    if (obj.kids.empty()) return s.substr(0, obj.start + 1) + json_string(key) + ": " + literal + s.substr(obj.start + 1);
    const Spot& at = obj.kids[i];
    return s.substr(0, at.end) + sep(obj, i) + json_string(key) + colon(at) + literal + s.substr(at.end);
  }
  // The text with member i of `obj` gone, with the gap that came with it.
  std::string remove(const Spot& obj, size_t i) const {
    if (i > 0) return s.substr(0, obj.kids[i - 1].end) + s.substr(obj.kids[i].end);
    if (obj.kids.size() > 1) return s.substr(0, obj.kids[0].key_start) + s.substr(obj.kids[1].key_start);
    return s.substr(0, obj.kids[0].key_start) + s.substr(obj.kids[0].end);
  }
  std::string replace(const Spot& v, const std::string& with) const { return s.substr(0, v.start) + with + s.substr(v.end); }
};

struct Outcome {
  bool ok = false, changed = false;
  std::string file, field, target, old_value, new_value;  // Values as JSON; empty for none.
  bool has_target = false;
  size_t standing = 0;
  Items diagnostics;
};

int finish(const Outcome& o, bool json) {
  if (json) {
    auto value = [](const std::string& v) { return v.empty() ? std::string("null") : v; };
    std::string out = std::string("{\"ok\":") + (o.ok ? "true" : "false") + ",\"changed\":" + (o.changed ? "true" : "false") +
                      ",\"file\":" + json_string(o.file) + ",\"field\":" + json_string(o.field) +
                      ",\"target\":" + (o.has_target ? json_string(o.target) : "null") + ",\"old\":" + value(o.old_value) +
                      ",\"new\":" + value(o.new_value) + ",\"standing\":" + std::to_string(o.standing) + ",\"diagnostics\":[";
    for (size_t i = 0; i < o.diagnostics.size(); i += 1) out += (i > 0 ? ",\n" : "\n") + diagnostic_json(o.diagnostics[i].first, o.diagnostics[i].second, "error");
    std::fputs((out + "]}\n").c_str(), stdout);
  } else {
    for (const auto& item : o.diagnostics) print_diagnostic(item.first, item.second);
    if (o.ok) {
      std::string where = o.file + (o.has_target ? " targets `" + o.target + "`" : "") + ": " + o.field;
      std::string was = o.old_value.empty() ? "unset" : o.old_value;
      if (!o.changed) std::printf("%s is %s already\n", where.c_str(), o.new_value.empty() ? "unset" : o.new_value.c_str());
      else std::printf("%s %s (was %s)\n", where.c_str(), o.new_value.empty() ? "unset" : o.new_value.c_str(), was.c_str());
      if (o.standing > 0) std::printf("  %zu problem%s it already had remain%s: run `molten check`\n", o.standing, o.standing == 1 ? "" : "s", o.standing == 1 ? "s" : "");
    }
  }
  return o.ok ? 0 : 1;
}

int refuse(Outcome& o, Code code, const std::string& where, const std::string& message, bool json) {
  Diagnostics d;
  d.add(code, Span{}, message);
  o.diagnostics.emplace_back(d.all()[0], where);
  o.ok = false;
  return finish(o, json);
}

// What `molten project` and `molten check` say of the project at `at`, each problem once.
Items problems_of(const std::string& at) {
  Items items = project_problems(at);
  ProjectFile p = find_project_file(at);
  std::error_code ec;
  if (p.found && p.error.empty() && !p.entry.empty() && fs::is_regular_file(p.entry, ec)) {
    Args check;
    check.plain = {p.entry};
    for (auto& item : check_items(check)) {
      // A problem both report, such as a bad molten.json, once.
      auto same = [&](const auto& x) {
        const std::string &a = x.first.message, &b = item.first.message;
        auto ends = [](const std::string& s, const std::string& tail) { return s.size() >= tail.size() && s.compare(s.size() - tail.size(), tail.size(), tail) == 0; };
        return x.first.code == item.first.code && (ends(a, b) || ends(b, a));
      };
      if (std::none_of(items.begin(), items.end(), same)) items.push_back(item);
    }
  }
  return items;
}

std::string key_of(const std::pair<Diagnostic, std::string>& item) {
  const Diagnostic& d = item.first;
  return std::string(catalog_entry(d.code).name) + "\t" + item.second + "\t" + std::to_string(d.span.line) + ":" + std::to_string(d.span.col) + "\t" + d.message;
}

}  // namespace

int run_project_set(const Args& a) {
  bool set = a.plain[0] == "set";
  Outcome o;
  o.has_target = !a.target.empty();
  o.target = a.target;
  const char* form = set ? "project set [PATH] FIELD VALUE [--target T]" : "project unset [PATH] FIELD [--target T]";
  if (!a.bad.empty()) return refuse(o, Code::MOL0604, "<command line>", "unknown option " + a.bad + ": " + form, a.json);
  size_t want = set ? 3 : 2;
  if (a.plain.size() != want && a.plain.size() != want + 1) return refuse(o, Code::MOL0604, "<command line>", std::string("it's ") + form, a.json);
  size_t at = a.plain.size() - want + 1;  // The field.
  std::string path = at == 2 ? a.plain[1] : ".";
  o.field = a.plain[at];
  const Field* field = field_named(o.field);
  if (field == nullptr) {
    std::string names;
    for (const Field& f : kFields) names += std::string(names.empty() ? "" : " or ") + f.name;
    return refuse(o, Code::MOL0604, "<command line>", "project " + std::string(set ? "set" : "unset") + " writes " + names + ", not `" + o.field + "`", a.json);
  }

  ProjectFile p = find_project_file(path);
  if (!p.found) return refuse(o, Code::MOL0731, path, "there's no molten.json here or above it: `molten new NAME` makes a project", a.json);
  o.file = p.path;
  std::string literal;
  if (set && !field->literal(a.plain[at + 1], literal)) {
    return refuse(o, Code::MOL0730, p.path, o.field + " is " + field->takes + ", not `" + a.plain[at + 1] + "`", a.json);
  }
  bool read_ok = false;
  std::string text = read_file(p.path, &read_ok);
  Spot root;
  if (!read_ok || !Scan(text).whole(root) || root.kind != '{') {
    return refuse(o, Code::MOL0730, p.path, "it isn't a JSON object, so there's no field to set: fix it by hand, or remake it with `molten new`", a.json);
  }

  // The object the field is in: the file's, or its targets entry for --target.
  Edit edit{text};
  const Spot* obj = &root;
  const Spot* bare = nullptr;  // A target written as its name alone.
  const Spot* targets = nullptr;
  if (o.has_target) {
    int ti = root.index("targets");
    std::vector<std::string> names;
    if (ti >= 0 && root.kids[ti].kind == '[') {
      targets = &root.kids[ti];
      for (const Spot& t : targets->kids) {
        std::string name = t.kind == '"' ? t.text : t.kind == '{' && t.index("target") >= 0 ? t.kids[t.index("target")].text : "";
        if (!name.empty()) names.push_back(name);
        if (name != o.target || bare != nullptr || obj != &root) continue;
        if (t.kind == '"') bare = &t;
        else obj = &t;
      }
    }
    if (bare == nullptr && obj == &root) {
      std::string list;
      for (size_t i = 0; i < names.size(); i += 1) list += (i == 0 ? "" : i + 1 == names.size() ? " and " : ", ") + names[i];
      std::string message = names.empty() ? "molten.json names no targets, so there's no `" + o.target + "` to set " + o.field + " on: add it to \"targets\" first"
                                           : "targets names " + list + ", not `" + o.target + "`: give --target one of those, or add `" + o.target + "` to \"targets\" first";
      return refuse(o, Code::MOL0731, p.path, message, a.json);
    }
  }

  std::string next = text;
  int fi = bare != nullptr ? -1 : obj->index(o.field);
  if (fi >= 0) o.old_value = edit.raw(obj->kids[fi]);
  o.new_value = set ? literal : "";
  if (set && fi >= 0) {
    next = edit.replace(obj->kids[fi], literal);
  } else if (set && bare != nullptr) {
    // "gbc" becomes { "target": "gbc", FIELD: VALUE }, in the shape of a one-line entry beside it, else the file's.
    std::string open = "{ ", close = " }", between = ", ";
    std::string colon = root.kids.empty() ? ": " : edit.colon(root.kids[0]);
    if (root.kids.size() > 1 && edit.gap(root.kids[0], root.kids[1]).find_first_of(" \n\t") == std::string::npos) {
      open = "{";
      close = "}";
      between = ",";
    }
    for (const Spot& t : targets->kids) {
      if (t.kind != '{' || t.kids.empty() || edit.raw(t).find('\n') != std::string::npos) continue;
      open = text.substr(t.start, t.kids[0].key_start - t.start);
      close = text.substr(t.kids.back().end, t.end - t.kids.back().end);
      colon = edit.colon(t.kids[0]);
      if (t.kids.size() > 1) between = edit.gap(t.kids[0], t.kids[1]);
      break;
    }
    next = edit.replace(*bare, open + "\"target\"" + colon + edit.raw(*bare) + between + json_string(o.field) + colon + literal + close);
  } else if (set) {
    // A person puts it at the end of a target's entry, and at the top beside the fields set here, else after "entry",
    // else after the last plain value.
    size_t after = obj->kids.empty() ? 0 : obj->kids.size() - 1;
    if (obj == &root) {
      int found = -1;
      for (size_t i = 0; i < root.kids.size(); i += 1) {
        if (field_named(root.kids[i].key) != nullptr) found = static_cast<int>(i);
      }
      if (found < 0) found = root.index("entry");
      for (size_t i = 0; found < 0 && i < root.kids.size(); i += 1) {
        size_t j = root.kids.size() - 1 - i;
        if (root.kids[j].kind == '"' || root.kids[j].kind == 'v') found = static_cast<int>(j);
      }
      if (found >= 0) after = static_cast<size_t>(found);
    }
    next = edit.insert(*obj, after, o.field, literal);
  } else if (fi >= 0) {
    // A target left with only its name is its name again.
    int ni = obj->index("target");
    if (obj != &root && obj->kids.size() == 2 && ni >= 0 && ni != fi) next = edit.replace(*obj, edit.raw(obj->kids[ni]));
    else next = edit.remove(*obj, static_cast<size_t>(fi));
  }
  if (next == text) {
    o.ok = true;
    return finish(o, a.json);
  }

  // Checked as it would be, before it's written: a problem it didn't have refuses it.
  std::string folder = fs::path(p.path).parent_path().string();
  if (folder.empty()) folder = ".";
  set_project_text(p.path, &next);
  Items after = problems_of(folder);
  set_project_text(p.path, nullptr);
  if (!after.empty()) {
    std::set<std::string> had;
    for (const auto& item : problems_of(folder)) had.insert(key_of(item));
    for (const auto& item : after) {
      if (had.count(key_of(item)) == 0) o.diagnostics.push_back(item);
    }
    o.standing = after.size() - o.diagnostics.size();
    if (!o.diagnostics.empty()) return finish(o, a.json);
  }

  // Beside it, then renamed over it, so a reader never sees half a file. A linked molten.json stays linked.
  std::error_code ec;
  fs::path real = fs::weakly_canonical(p.path, ec);
  if (ec) real = p.path;
  fs::path temp = real.parent_path() / (".molten.json." + std::to_string(getpid()) + ".tmp");
  {
    std::ofstream out(temp, std::ios::binary);
    out << next;
    out.close();
    if (!out) {
      fs::remove(temp, ec);
      return refuse(o, Code::MOL0603, temp.string(), "couldn't write beside molten.json, so it's as it was", a.json);
    }
  }
  fs::permissions(temp, fs::status(real, ec).permissions(), ec);
  fs::rename(temp, real, ec);
  if (ec) {
    fs::remove(temp, ec);
    return refuse(o, Code::MOL0603, p.path, "couldn't replace molten.json, so it's as it was", a.json);
  }
  o.ok = true;
  o.changed = true;
  activity_touch(p.path);
  return finish(o, a.json);
}

}  // namespace molten
