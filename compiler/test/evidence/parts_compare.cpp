// Everything the hierarchy can ask for, in the same lines parts-expected.mjs prints from the real generator.
// Build with -DGUN to run the gun alone from gun.mol, whose build holds no other part.
#include <cstdio>
#include <string>
#include <vector>
#ifdef GUN
#include "gun.hpp"
#else
#include "fleet.hpp"
#endif
using Rows = std::vector<mol::Part>;
static void line(const char* what, const Rows& rows) {
  std::vector<float> whole;
  printf("%s %zu", what, rows.size());
  for (const auto& p : rows) whole.insert(whole.end(), p.art.begin(), p.art.end());
  printf(" %016llx", (unsigned long long)mol::fnv(whole.data(), whole.size() * 4));
  for (const auto& p : rows) printf(" %s:%d:%d:%llu:%016llx", p.path.c_str(), p.number, p.parent, (unsigned long long)p.size, (unsigned long long)p.digest);
  puts("");
}
int main() {
#ifdef GUN
  auto rows = space::gun::show_0();
  line("gun", rows);
#else
  using space::ships::ShipRole;
  using namespace space::fleet;
  for (int i = 0; i < 20; i += 1) {
    uint32_t seed = uint32_t(i + 1) * 0x9e3779b1u;
    line("every", show_0(seed, ShipRole::fighter));
    line("every", show_0(seed, ShipRole::gunship));
    line("every", show_0(seed, ShipRole::freighter));
    line("one-role", show_1(seed));
  }
  line("one-seed", show_2());
  auto each = show_3();
  Rows run;
  for (size_t i = 0; i < each.size(); i += 1) {
    if (i > 0 && each[i].number == 0) { line("each", run); run.clear(); }
    run.push_back(each[i]);
  }
  line("each", run);
  auto arg = show_4();
  mol::Select s;
  s.path = "gun";
  s.index = 1;
  auto whole = space::ship::ship_recipe{7u, ShipRole::gunship, 1.5}.parts(s);
  auto plain = space::ship::ship_recipe{7u, ShipRole::gunship, 1.0}.parts(s);
  printf("arg %zu %d %d\n", arg.size(), arg[0].digest == whole[0].digest, arg[0].digest != plain[0].digest);
  line("where", show_5());
#endif
}
