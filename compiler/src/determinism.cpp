#include "determinism.hpp"

#include <algorithm>

#include "targets.hpp"

namespace molten {

namespace {

// A true-or-false fact, or `fallback` when the profile doesn't say.
bool fact(const TargetProfile& t, const char* name, bool fallback) {
  const JsonValue* v = t.facts.find(name);
  return v != nullptr && v->kind == JsonValue::Bool ? v->yes : fallback;
}

// The C++ and browser classes run a host with a clock and randomness. A class whose cut lowers to C has neither yet.
bool host_has_them(const TargetProfile& t) {
  const TargetClass* c = find_class(t.cls);
  return c != nullptr && !c->shares_c;
}

}  // namespace

bool always_deterministic(const TargetProfile& t) { return fact(t, "deterministic_only", false); }
bool has_clock(const TargetProfile& t) { return fact(t, "clock", host_has_them(t)); }
bool has_entropy(const TargetProfile& t) { return fact(t, "entropy", host_has_them(t)); }

Determinism determinism_for(const ProjectFile& p, const TargetProfile* t) {
  Determinism d;
  d.value = p.deterministic;
  d.from = "project default";
  if (!p.found) d.why = "there's no molten.json, and a game is deterministic unless it says otherwise";
  else if (p.says_deterministic) d.why = "molten.json says \"deterministic\": " + std::string(truth(p.deterministic));
  else d.why = "molten.json doesn't say, and a game is deterministic unless it says otherwise";
  if (t == nullptr) return d;
  d.machine = t->id;
  d.label = t->label;
  d.clock = has_clock(*t);
  d.entropy = has_entropy(*t);
  int best = 0;  // 3 names the machine, 2 its class, 1 its lane.
  bool named = false;
  for (const ProjectTarget& e : p.targets) {
    named = named || e.name == t->id;
    if (e.deterministic < 0) continue;
    int rank = e.name == t->id ? 3 : e.name == t->cls ? 2 : e.name == t->lane ? 1 : 0;
    if (rank <= best) continue;
    best = rank;
    d.value = e.deterministic == 1;
    d.from = "target override";
    d.why = "targets entry `" + e.name + "` says \"deterministic\": " + truth(d.value);
  }
  if (always_deterministic(*t)) {
    if (!d.value && named) {
      d.refused = "targets names `" + t->id + "`, and " + t->label + " is always deterministic, so it can't take false (" + d.why +
                  "): give its entry \"deterministic\": true, as {\"target\": \"" + t->id + "\", \"deterministic\": true}";
    }
    d.value = true;
    d.from = "forced by target";
    d.why = t->label + " is always deterministic: its profile says deterministic_only";
  }
  return d;
}

std::vector<const TargetProfile*> machines_named(const std::string& name) {
  std::vector<const TargetProfile*> out;
  const TargetList& list = target_list();
  if (const TargetProfile* t = list.find(name); t != nullptr) return {t};
  for (const TargetProfile& t : list.targets) {
    if (t.cls == name || t.lane == name) out.push_back(&t);
  }
  return out;
}

std::vector<std::string> determinism_refusals(const ProjectFile& p) {
  std::vector<std::string> out, seen;
  const TargetList& list = target_list();
  for (const ProjectTarget& e : p.targets) {
    const TargetProfile* t = list.find(e.name);
    if (t == nullptr || std::find(seen.begin(), seen.end(), t->id) != seen.end()) continue;
    seen.push_back(t->id);
    Determinism d = determinism_for(p, t);
    if (!d.refused.empty()) out.push_back(d.refused);
  }
  return out;
}

}  // namespace molten
