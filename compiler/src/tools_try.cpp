// `try`: change a number without editing a file, and see what it does. A probe build reads each number by its place in
// the source, so one compile serves every trial. Same bits as the plain build when nothing is changed.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>
#include <set>
#include <sstream>

#include "json.hpp"
#include "tools.hpp"

namespace molten {

int try_art(const Args& a);

// NUMBER=VALUE, where NUMBER is file:line:col or a const whose value is one number.
std::string resolve_set(const std::string& set, const std::vector<ProbeNumber>& numbers) {
  size_t eq = set.rfind('=');
  if (eq == std::string::npos) return set;
  std::string name = set.substr(0, eq), value = set.substr(eq + 1);
  for (const ProbeNumber& n : numbers) {
    if (n.in == "const " + name) return n.key + "=" + value;
  }
  return set;
}

namespace {

struct Trial {
  std::string env;
  FILE* pipe = nullptr;
  std::string output;
};

// Plays many trials at once. Each answer is the JSON of one path at one frame, or empty if that value stopped the run.
std::vector<std::string> play_all(const Slice& slice, const std::string& file, long long frame, const std::string& path, const std::vector<std::string>& tries) {
  std::vector<std::string> answers(tries.size());
  const size_t width = 8;
  for (size_t at = 0; at < tries.size(); at += width) {
    std::vector<FILE*> pipes;
    size_t end = std::min(tries.size(), at + width);
    for (size_t i = at; i < end; i += 1) {
      // The shell's own word about a crash goes too: a trial value that crashes is an answer, counted below.
      std::string command = "exec 2>/dev/null; MOLTEN_TRY=" + shell_quote(tries[i]) + " " + shell_quote(slice.exe) + " " + shell_quote(file) + " " + std::to_string(frame);
      pipes.push_back(popen(command.c_str(), "r"));
    }
    for (size_t i = at; i < end; i += 1) {
      FILE* pipe = pipes[i - at];
      if (pipe == nullptr) continue;
      std::string output;
      char buffer[65536];
      size_t got;
      while ((got = std::fread(buffer, 1, sizeof(buffer), pipe)) > 0) output.append(buffer, got);
      if (pclose(pipe) != 0) continue;
      std::stringstream in(output);
      std::string line;
      while (std::getline(in, line)) {
        JsonValue v;
        if (!parse_json(line, v) || v.find("schema") == nullptr) continue;
        JsonValue value;
        std::string error;
        if (lookup(v, path, value, error)) answers[i] = write_json(value);
      }
    }
  }
  return answers;
}

bool number_of(const std::string& text, double& out) {
  char* end = nullptr;
  out = std::strtod(text.c_str(), &end);
  return end != text.c_str() && *end == 0;
}

std::string figures(double v) {
  char b[64];
  std::snprintf(b, sizeof(b), "%.10g", v);
  return b;
}

// How many figures a value needs: what's typed by hand is short.
int figures_in(double v) {
  for (int n = 1; n < 12; n += 1) {
    char b[64];
    std::snprintf(b, sizeof(b), "%.*g", n, v);
    if (std::abs(std::strtod(b, nullptr) - v) <= std::abs(v) * 1e-9) return n;
  }
  return 12;
}

struct Result {
  const ProbeNumber* number = nullptr;
  std::string moved_to;
  double solved = 0, off = 0;
  bool have_solved = false, exact = false;
};

int try_run(const Args& a) {
  std::string file = a.opt("replay");
  std::string asked = a.plain.empty() ? "" : a.plain[0];
  std::string path = asked, want_text;
  size_t eq = asked.rfind('=');
  if (eq != std::string::npos) {
    path = asked.substr(0, eq);
    want_text = asked.substr(eq + 1);
  }
  JsonValue replay;
  bool ok = false;
  std::string text = read_file(file, &ok);
  if (!ok || !parse_json(text, replay)) return tool_error(Code::MOL0614, file, "can't read " + file, a.json);
  Slice slice;
  int code = build_slice(replay_entry(file, replay), a.json, slice, true);
  if (code != -1) return code;
  long long frame = std::strtoll(a.opt("frame", replay.str("frames")).c_str(), nullptr, 10);
  std::string fixed;
  for (const std::string& s : a.sets) fixed += (fixed.empty() ? "" : ";") + resolve_set(s, slice.numbers);
  std::vector<std::string> first = play_all(slice, file, frame, path, {fixed});
  if (first[0].empty()) return tool_error(Code::MOL0614, file, "`" + path + "` has no value at frame " + std::to_string(frame) + " here", a.json);
  std::string now = first[0];
  double want = 0, have = 0;
  bool solving = !want_text.empty() && number_of(want_text, want) && number_of(now, have);
  // --set plays that change and says what it gives. Searching is for when nothing's been chosen.
  if (!a.sets.empty()) {
    JsonValue out;
    out.set("path") = json_text(path);
    out.set("frame") = json_number(frame);
    JsonValue parsed;
    parse_json(now, parsed);
    out.set("value") = parsed;
    bool hit = false;
    if (!want_text.empty()) {
      hit = solving ? have == want || std::abs(have - want) <= std::abs(want) * 1e-12 : want_text == now;
      out.set("want") = json_text(want_text);
      out.set("matches").kind = JsonValue::Bool;
      out.set("matches").yes = hit;
    }
    if (a.json) std::puts(write_json(out).c_str());
    else std::printf("%s at frame %lld with %s: %s%s\n", path.c_str(), frame, fixed.c_str(), now.c_str(), want_text.empty() ? "" : hit ? ", as wanted" : ", not as wanted");
    return 0;
  }
  // Numbers repeat when a piece is lowered twice. One place, one trial.
  std::vector<const ProbeNumber*> numbers;
  std::set<std::string> seen;
  for (const ProbeNumber& n : slice.numbers) {
    if (seen.insert(n.key).second) numbers.push_back(&n);
  }
  std::string prefix = fixed.empty() ? "" : fixed + ";";
  std::vector<std::string> tries;
  std::vector<double> values;
  for (const ProbeNumber* n : numbers) {
    double v = n->value == 0 ? 0.1 : n->value * 1.1;
    if (n->kind.find("i") == 0 || n->kind.find("u") == 0) v = n->value == 0 ? 1 : std::round(n->value * 1.1) == n->value ? n->value + 1 : std::round(n->value * 1.1);
    values.push_back(v);
    tries.push_back(prefix + n->key + "=" + figures(v));
  }
  std::vector<std::string> moved = play_all(slice, file, frame, path, tries);
  std::vector<Result> results;
  size_t crashed = 0;
  for (size_t i = 0; i < numbers.size(); i += 1) {
    crashed += moved[i].empty();
    if (moved[i].empty() || moved[i] == now) continue;
    Result r;
    r.number = numbers[i];
    r.moved_to = moved[i];
    results.push_back(r);
  }
  // A number that moves the value is walked towards what's wanted, a few steps at a time.
  if (solving) {
    struct Walk {
      double x0, y0, x1, y1;
      bool done = false;
    };
    std::vector<Walk> walks;
    for (Result& r : results) {
      double y1 = 0;
      number_of(r.moved_to, y1);
      size_t index = size_t(std::find(numbers.begin(), numbers.end(), r.number) - numbers.begin());
      walks.push_back({r.number->value, have, values[index], y1, false});
    }
    for (int step = 0; step < 14; step += 1) {
      std::vector<std::string> round;
      std::vector<size_t> who;
      for (size_t i = 0; i < walks.size(); i += 1) {
        Walk& w = walks[i];
        if (w.done || w.y1 == w.y0 || !std::isfinite(w.y1)) continue;
        double next = w.x1 + (want - w.y1) * (w.x1 - w.x0) / (w.y1 - w.y0);
        if (!std::isfinite(next) || next == w.x1) continue;
        // Short values are tried at once, so a hand-typed number lands exactly.
        char b[32];
        std::snprintf(b, sizeof(b), "%.4g", next);
        double shorter = std::strtod(b, nullptr);
        if (step >= 4 && std::abs(shorter - next) <= std::abs(next) * 1e-3) next = shorter;
        w.x0 = w.x1;
        w.y0 = w.y1;
        w.x1 = next;
        round.push_back(prefix + results[i].number->key + "=" + figures(next));
        who.push_back(i);
      }
      if (round.empty()) break;
      std::vector<std::string> got = play_all(slice, file, frame, path, round);
      for (size_t k = 0; k < who.size(); k += 1) {
        Walk& w = walks[who[k]];
        double y = 0;
        if (got[k].empty() || !number_of(got[k], y)) {
          w.done = true;
          continue;
        }
        w.y1 = y;
        Result& r = results[who[k]];
        r.have_solved = true;
        r.solved = w.x1;
        r.off = std::abs(y - want);
        if (y == want || r.off <= std::abs(want) * 1e-12) {
          r.exact = true;
          w.done = true;
        }
      }
    }
    std::stable_sort(results.begin(), results.end(), [](const Result& x, const Result& y) {
      if (x.exact != y.exact) return x.exact;
      if (x.exact) {
        int fx = figures_in(x.solved), fy = figures_in(y.solved);
        if (fx != fy) return fx < fy;
      }
      return x.off < y.off;
    });
  }
  JsonValue out;
  out.set("path") = json_text(path);
  out.set("frame") = json_number(frame);
  JsonValue parsed;
  parse_json(now, parsed);
  out.set("value") = parsed;
  if (!want_text.empty()) {
    out.set("want") = json_text(want_text);
    out.set("matches").kind = JsonValue::Bool;
    out.set("matches").yes = want_text == now;
  }
  out.set("tried") = json_number(static_cast<long long>(numbers.size()));
  out.set("crashed") = json_number(static_cast<long long>(crashed));
  JsonValue& list = out.set("numbers");
  list.kind = JsonValue::Arr;
  for (const Result& r : results) {
    JsonValue v;
    v.set("number") = json_text(r.number->key);
    v.set("written") = json_text(r.number->text);
    v.set("in") = json_text(r.number->in);
    v.set("line") = json_text(r.number->line);
    JsonValue to;
    parse_json(r.moved_to, to);
    v.set("nudged") = to;
    if (r.have_solved) {
      v.set("solved") = json_text(figures(r.solved));
      v.set("exact").kind = JsonValue::Bool;
      v.set("exact").yes = r.exact;
    }
    list.items.push_back(v);
  }
  if (a.json) {
    std::puts(write_json(out).c_str());
    return 0;
  }
  std::printf("%s at frame %lld: %s%s%s\n", path.c_str(), frame, now.c_str(), want_text.empty() ? "" : ", want ", want_text.c_str());
  std::printf("%zu of %zu numbers move it", results.size(), numbers.size());
  if (crashed > 0) std::printf(" (%zu stopped the run when changed, and aren't listed)", crashed);
  if (solving) std::printf(", most likely first");
  std::puts(":");
  size_t shown = 0;
  for (const Result& r : results) {
    if (shown >= 24) break;
    shown += 1;
    std::printf("  %s %s", r.number->key.c_str(), r.number->text.c_str());
    if (r.exact) std::printf(" -> %s gives it exactly", figures(r.solved).c_str());
    else if (r.have_solved) std::printf(" -> %s gets within %s", figures(r.solved).c_str(), figures(r.off).c_str());
    std::printf("  (%s) [%s]\n", r.number->in.c_str(), r.number->line.c_str());
  }
  if (results.size() > shown) std::printf("  and %zu more: --json\n", results.size() - shown);
  return 0;
}

}  // namespace

int run_try(const Args& a) {
  if (!a.bad.empty()) return usage("unknown option " + a.bad, a.json);
  if (!a.opt("replay").empty()) return try_run(a);
  if (a.plain.empty()) return usage("try takes PATH=VALUE with --replay FILE, or a recipe path", a.json);
  return try_art(a);
}

}  // namespace molten
