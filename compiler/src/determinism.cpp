#include "determinism.hpp"


#include "targets.hpp"
#include "weights.hpp"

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
  if (const ProjectTarget* e = most_specific(p, *t, [](const ProjectTarget& x) { return x.deterministic >= 0; })) {
    d.value = e->deterministic == 1;
    d.from = "target override";
    d.why = "targets entry `" + e->name + "` says \"deterministic\": " + truth(d.value);
  }
  return d;
}

const ProjectTarget* most_specific(const ProjectFile& p, const TargetProfile& t, bool (*says)(const ProjectTarget&)) {
  const ProjectTarget* found = nullptr;
  int best = 0;  // 3 names the machine, 2 its class, 1 its lane.
  for (const ProjectTarget& e : p.targets) {
    if (!says(e)) continue;
    int rank = e.name == t.id ? 3 : e.name == t.cls ? 2 : e.name == t.lane ? 1 : 0;
    if (rank <= best) continue;
    best = rank;
    found = &e;
  }
  return found;
}

WeightDefault weight_default_for(const ProjectFile& p, const TargetProfile* t) {
  WeightDefault w;
  w.value = p.says_weight ? p.weight : 0;
  if (!p.found) w.why = "there's no molten.json, and a piece with no word is core";
  else if (p.says_weight) w.why = "molten.json says \"weight\": \"" + std::string(weight_word(p.weight)) + "\"";
  else w.why = "molten.json doesn't say, and a piece with no word is core";
  if (t == nullptr) return w;
  if (const ProjectTarget* e = most_specific(p, *t, [](const ProjectTarget& x) { return x.weight >= 0; })) {
    w.value = e->weight;
    w.from = "target override";
    w.why = "targets entry `" + e->name + "` says \"weight\": \"" + weight_word(e->weight) + "\"";
  }
  return w;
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

}  // namespace molten
