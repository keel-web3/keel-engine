// AGENTS.md comes from here. Each bad line in kBad is the line the compiler flags in that code's fixture,
// and test/run.mjs holds them to it, so the guide can't drift from the compiler.
#include <cstdio>
#include <fstream>

#include "tools.hpp"

namespace molten {

namespace {

struct Bad {
  const char* code;
  const char* line;
  const char* fix;
};

const Bad kBad[] = {
    {"MOL0110", "const A i32 = 1", "`const A: i32 = 1`"},
    {"MOL0111", "class Ship {", "`kind Ship {`"},
    {"MOL0112", "return a && b", "`a and b`, `a or b`, `!a`"},
    {"MOL0201", "const A: i32 = B", "the name doesn't exist: `molten outline`"},
    {"MOL0301", "const A: bool = 1", "the types differ"},
    {"MOL0302", "return a + b", "`f64(a) + b`: numbers never mix on their own"},
    {"MOL0305", "const A: u8 = 300", "it doesn't fit"},
    {"MOL0319", "return u8(x)", "say how: `u8(x, wrap)` or `u8(x, clamp)`"},
    {"MOL0320", "hp = hp - 255", "`max(0, hp - 255)`: a write must fit its range"},
    {"MOL0323", "return a << n", "prove the count: `a << (n & 7)`"},
    {"MOL0308", "fn f(a: i32) -> i32 {", "return on every path"},
    {"MOL0401", "b = b + 1", "only a rule in its kind writes a var"},
    {"MOL0402", "game.said = game.said + 1", "`send` to the owner"},
    {"MOL0403", "prey.team = 1", "`send prey.key hit { ... }`"},
    {"MOL0405", "return clock()", "time is `tick`"},
    {"MOL0406", "return random()", "randomness comes from a seed"},
    {"MOL0407", "rule update {", "name what it does"},
    {"MOL0410", "a = a + 1", "`let` never changes: use `var` or `fold`"},
    {"MOL0510", "return sin(a)", "use your own exact maths in a shader"},
    {"MOL0526", "x = x + sparks", "core reads only core: mark `sparks` core"},
};

const char kTop[] = R"(# Molten, for agents

Molten is a game language: tables of things, rules on a fixed tick, art from a seed. You change `.mol` files. Don't read the compiler: every question below has a command. `--json` gives the whole answer.

## The loop

1. Reproduce. `molten replay RUN.run.json`. If it holds but the report says it's wrong, pin it beside the entry: `molten replay RUN.run.json --expect 'Ship[2].shield=4200' [--frame N] --save NAME.replay.json` then `molten replay NAME.replay.json --mark-fail`. For art: `molten step ENTRY --ticks 1 --save NAME.replay.json`, add `"expect":[{"see":"PATH","pixels":"HEX"}]` to the file, and mark it the same way. `see` gives bounds too, in model units.
2. `molten why 'Ship.heat' --replay RUN --frame 300 --row 1` gives the chain behind a value with real numbers, who writes it, and what each fn got and made on that frame: `--into FN` opens one, `--depth N` goes deeper. `why Ship.design --replay RUN --row 1` shows the fns that made its art. `see Ship.heat --replay RUN` graphs a value. Find the first frame it goes wrong.
3. Which number? Don't guess, and don't edit. `molten try 'Ship[1].speed=214.6' --replay RUN --frame 300` tries every number in the build and says which give that value. For art: `molten try 'ship(seed: 7, role: fighter).fin' --pixels HEX`. `--set NUMBER=VALUE` plays one change: NUMBER is a const or `flight.mol:21:26`.
4. `molten impact PATH` before you change a shared thing. `molten check ENTRY` after every edit. Quote paths: `'Ship[1]'`.
5. `molten test ENTRY` must pass, and it fails with no replay. Edit a replay after marking it and it needs `--update`. After a change you meant, `replay RUN --update` restamps the old run's digest.

A run breaks an `always` (MOL0615) or an `expect` (MOL0617) and names the frame and row. `replay` says nothing about what no line checks.

## Commands

Paths: `Ship`, `Ship.heat`, `Ship[2].flight.at`, `ship(seed: 7, role: fighter).gun[0]`. FILE is an entry `.mol` or a folder, the current one by default.

| Command | Answers |
| --- | --- |
| `check FILE` | is it valid |
| `fmt FILE --write` | one format |
| `outline NAME [FILE]` | a declaration's shape, no bodies |
| `parts RECIPE [FILE] --seed N --ARG V` | what a recipe holds; give every argument |
| `step ENTRY --ticks N [--seed N] [--set input.fire=true] [--input JSON] --save RUN.run.json` | play and keep it |
| `step --replay RUN --ticks N [--set ...]` | play on, added to the file |
| `snapshot --replay RUN [PATH] [--frame N]` | every table and let, or one path |
| `replay RUN [--mark-fail]` | same tables and ticks; or mark that it fails, before you fix it |
| `test ENTRY` | every `*.replay.json` beside it failed once and holds now |
| `why PATH [FILE] [--replay RUN --frame N --row N]` | the chain behind a value; for a recipe path, what it reaches |
| `try PATH=VALUE --replay RUN [--frame N] [--set N=V]` | which number gives that value |
| `try RECIPE_PATH [FILE] [--pixels HEX] [--set N=V]` | which numbers move this art, or give those pixels |
| `impact PATH [FILE]` | every read and write, through lets and faces |
| `explain PATH|MOLxxxx|FILE.hpp:LINE` | source beside its C++; a code; the Molten behind a line |
| `see PATH [FILE] --seed N [-o PNG]` | a part as a picture, and a pixel digest |
| `see Ship.heat --replay RUN --row N` | a value over a run, as a graph and as numbers |
| `diff PATH [FILE] --before OLD_FILE --seed N` | parts and pixels changed from an older copy |
| `diff --replay RUN --before OLD_ENTRY` | the first frame two versions split |
| `targets` | each target, and what's proven |
| `project set|unset FIELD [VALUE] [--target T]` | molten.json's `deterministic` or `weight`, checked |
| `numbers ENTRY [--target T]` | what each value holds |
| `fit ENTRY --target T [--budget N]` | kept, lowered, dropped, real costs |
| `build --target T ENTRY -o DIR [--replay R]` | a ROM of its class's cut |
| `level check|edit|palette` | a map, undoable edits, what to place |
| `triggers|graph|edit ENTRY` | triggers, the logic graph, undoable edits |
| `activity post KIND TEXT` | tell the editor: start, step, blocked, done |

A run file: `{"schema":"molten-replay@1","entry":"ship.mol","seed":7,"frames":600,"inputs":[...],"expect":[...]}`. An input lands before its frame: `{"frame":10,"set":"input.fire","value":true}`, `{"frame":10,"send":"hit","to":3,"value":{...}}`, `{"frame":0,"spawn":"Ship","value":{...}}`, `{"frame":5,"action":"game.undock","value":{}}`. An expect: `{"frame":600,"path":"Ship[1].shield","equals":4200}`, or `atLeast`, `atMost`. A stub the engine owns goes in `ENTRY.host.hpp` beside the entry.

## The language

```
module demo                       // one per file

const RATE: num = 1
type Hit { energy: f64 }          // a value
type Mode = idle | hunt           // an enum
event hit { energy: num }         // a message

face Ships {                      // what other kinds may read
  shield: num
}

fn twice(a: f64) -> f64 {         // pure: no state, no clock, no random
  return a * 2
}

core kind Ship {                  // a table, at a level: core, faithful, close, loose or extra
  key id: u32                     // its row key
  in seed: u32                    // set at spawn, then fixed
  var shield: num = 100           // written only by its kind
  let share = shield / 100        // worked out each tick, never stored
  join Ships { shield }           // publishes to the face
  always shield in 0..100         // checked after every tick

  rule recharge when shield < 100 {   // runs every tick, in file order
    shield = min(100, shield + RATE)
  }
  on hit(h) {                     // last tick's sends land before rules
    shield = shield - h.energy
    end                           // this row goes after the tick
  }
}
```

- One tick: sends land in key order, rules run in file order, ends and spawns apply, faces are taken. A write is seen at once inside its rule, by other kinds only through a face, a tick later.
- To change another row, `send KEY event { ... }`. To add one, `spawn Kind { ... }`.
- A loop with state in a `fn`: `fold(i in 0..n, s = 0, s + i)`. Make a long step a named fn. `for x in list { }` walks; nothing else loops.
- `T?` is optional: `none`, `if x != none`.
- Every `int` and `real` has a range: `int in 0..1000` (`wraps`, `saturates`, `exact`), `real in -8..8 step 1/256`; writes must fit. `u8`..`i64` wrap. A lossy conversion says how: `u8(x, clamp)`. `div` and `rem` are whole.
- `every 6` on a rule runs it each 6th tick. `tick` is the clock, and `TICK` ticks make a second. `input.fire` and `input.stick` are the player's.
- `recipe r(seed: u32) { part hull = ... tag armour }` is art from a key. `shader f(a: i32) -> i32 level 2 { }` has render levels: 1 is exact maths, 2 and 3 whole.

## Errors you'll hit

Each bad line here is tested against the compiler.

| Code | Bad line | Do |
| --- | --- | --- |
)";

const char kEnd[] = R"(
More: `molten codes`, `molten explain CODE`.
)";

std::string guide() {
  std::string out = kTop;
  for (const Bad& b : kBad) {
    if (*b.line == 0) continue;
    out += "| " + std::string(b.code) + " | `" + b.line + "` | " + b.fix + " |\n";
  }
  return out + kEnd;
}

}  // namespace

int run_agents(const Args& a) {
  if (!a.bad.empty()) return usage("unknown option " + a.bad, a.json);
  std::string text = guide();
  if (text.size() > 8192) return tool_error(Code::MOL0604, "<agents>", "the guide is " + std::to_string(text.size()) + " bytes, and its limit is 8192", a.json);
  if (a.json) {
    std::string out = "[";
    bool first = true;
    for (const Bad& b : kBad) {
      if (*b.line == 0) continue;
      out += std::string(first ? "" : ",") + "{\"code\":\"" + b.code + "\",\"line\":";
      std::string quoted;
      for (const char* c = b.line; *c != 0; c += 1) {
        if (*c == '"' || *c == '\\') quoted += '\\';
        quoted += *c;
      }
      out += "\"" + quoted + "\"}";
      first = false;
    }
    std::printf("{\"bytes\":%zu,\"errors\":%s]}\n", text.size(), out.c_str());
    return 0;
  }
  if (a.check) {
    bool ok = false;
    std::string have = read_file(a.plain.empty() ? "AGENTS.md" : a.plain[0], &ok);
    if (!ok || have != text) return tool_error(Code::MOL0603, "AGENTS.md", "AGENTS.md is stale: run `molten agents -o AGENTS.md`", a.json);
    return 0;
  }
  if (!a.out.empty()) {
    std::ofstream(a.out, std::ios::binary) << text;
    return 0;
  }
  std::fputs(text.c_str(), stdout);
  return 0;
}

}  // namespace molten
