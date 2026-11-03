# Game logic testing: running small contained pieces fast

Web research, November 2026. `[n]` cites the source list. **[UNVERIFIED]** means only a secondary source or a search excerpt backed the claim, or the primary could not be read. "Steal" lines are this document's judgment, not sourced facts.

**Bottom line.** The strongest pattern is a tiny authored world, a scripted input tape, a tick-bounded assertion and a state hash. Factorio and Minecraft use it. Determinism then makes everything else cheap: fork, shrink, bisect, explore. A deterministic engine can also count work instead of timing it, which removes the largest class of flakiness.

## Shipped games and engines

**Factorio.** The closest match to this engine.
- Each integration test "creates a small map, places couple of objects on the map, runs updates", checks conditions, then compares a CRC with saved values; values are regenerated when logic changes [1]. Unit tests skip graphics and prototypes, so they stay fast [1].
- Heavy mode saves and reloads every tick and compares the map CRC before and after: "super slow" but critical for determinism [2]. It took about 530 s on a 10-core i9-7900X, 400 s on an 18-core i9-9980XE, and 450 s on a Ryzen 3900X after a RAM swap from 600 s [2]. Tests run after each commit [2].
- Test dependencies are ordered so a failure comes with its prerequisites already passing, giving the simplest failing case [3]. GUI tests send real low-level input events with graphics off [3]. Each bug gets a test before its fix [3].
- Replay with per-tick CRC gives two saves from the same tick to diff; the first divergent tick usually differs by one variable [4]. Peers once compared CRCs every tick, with a fast heuristic CRC in play and a full CRC for debugging [5].
- No current test count was found. Do not quote one.
- *Steal:* the map, inputs, assert, CRC shape; save/reload-every-tick; dependency-ordered failures.

**Minecraft GameTest.** Each test is a saved structure template, ticks with `succeedWhen`, and fails at `timeoutTicks`; tests group into batches, and non-required failures are logged without failing the batch [6]. Source is Forge docs, not Mojang's. *Steal:* the test fixture is a level file that designers author in the editor. Tick timeouts, not wall clock.

**Sea of Thieves (Rare).** Gameplay tests existed from the start [7]. Most are C++ unit tests, for example a skeleton equipping the expected item [8]. About 10,000 tests by GDC 2019 per talk slides [9]; "hundreds of thousands" later [10]. Small tests about every 20 minutes, multiplayer and performance overnight, a core set before check-in [8][9]. The "23,000 tests" figure could not be confirmed. *Steal:* tiers by cost; test from day one.

**League of Legends (Riot).** About 5,500 test cases per build in about 18 minutes, 100,000 cases a day, in Python [11]. Setup, execute, verify, teardown; **no pure sleep, every wait is conditional** [11]. New tests sit in staging for a week before they can block [11]. Determinism was motivated by fast repeatable tests [12].

The divergence loop is the prize: 2,000 to 3,000 real games a day are replayed and diffed, 6 s per loop, on dedicated server-like hardware [13]. State is logged as JSON key-values, on change only, and only the first divergence matters [13]. One bug hit about 1 game in 5,000 and came from an uninitialized vector y; binary search over 580,000 constructions took about 20 iterations [13]. *Steal:* the first-divergence report; staged promotion; bisect instrumentation itself with replays.

**Overwatch and Rocket League.** Replay work at Blizzard: replays "prove invaluable" for reproduction and must evolve with the netcode [14] **[UNVERIFIED: excerpt only]**. Figures of 46 client systems and 103 component types come from a third party [15] **[UNVERIFIED]**. **Nothing public was found on Psyonix's test systems.** RocketSim is a community reimplementation validated against a recorded replay, not Psyonix's [16]. *Steal:* replays as a first-class reproduction format, nothing more specific.

**Unreal.** The Automation System sits on the Functional Testing Framework; levels can be tested from Blueprint, and Automation Spec gives BDD [17]. Gauntlet runs sessions and checks results across platforms, with a TestController plugin; it needs a cooked build and does not make one [18]. *Steal:* the split between in-process tests and an outer orchestrator for multi-instance runs.

**Unity.** `[UnityTest]` is a coroutine in play mode, so tests advance by yields such as `WaitForFixedUpdate`; edit mode tests run in the editor update loop [19]. Graphics tests compare with reference images using deltaE: `PerPixelCorrectnessThreshold`, `AverageCorrectnessThreshold`, later `IncorrectPixelsThreshold`; a size mismatch fails [20]. *Steal:* separate per-pixel and average thresholds. *Avoid:* tests that depend on real frame pacing.

**Godot.** gdUnit4 has a scene runner that simulates frames and input, with JUnit output [21] **[UNVERIFIED: older listing]**. GUT offers `wait_physics_frames`, and its Quick Start advises at least two frames because one can flake [22]. *Avoid:* that advice shows the cost of an engine-owned loop. Here the test should own the stepping.

## Determinism checks

**Rollback synctest.** `ggpo_start_synctest` exists in GGPO [23], but details below come from GGRS, its Rust reimplementation. Every frame it rolls back `check_distance` frames, resimulates, and compares checksums; distance must be at least 2 and under the prediction window; docs use 7 [24][25]. Only checksummed state is checked, and per-component checksums narrow the source [26]. Common causes: unstable query order, unregistered components, `Local<T>`, floats, OS RNG, wall time in the sim [26]. Snapshots are pruned before a desync report, so the diverging frame cannot be inspected [26]. *Steal:* a synctest mode; per-table hashes; keep the diverging frame. Do not repeat that limitation.

NetherRealm's rollback talk (up to 8 frames in 16 ms) exists [27]; reports of 30 ms first attempts and two man-years on serialization are secondary [28] **[UNVERIFIED]**. A table engine avoids most of that retrofit cost.

**Deterministic simulation.** TigerBeetle's VOPR stubs clock, network and disk; 3.3 s of simulation covers 39 minutes of real time, about 700x by this document's arithmetic, on 10 simulators around the clock [29]. FoundationDB is credited as inspiration [29]. *Steal:* treat time and IO as injected inputs.

## Search-based testing

**Property and stateful testing.** Hypothesis generates action sequences, not just data. Rules chain, `@invariant` runs after every step, preconditions skip invalid rules, bundles share generated values, and failures print a short reproducing program [30]. A maintainer warns state outside the machine breaks shrinking replays [31]. *Steal:* rules are input actions, invariants are table queries, and shrinking an input tape is trivial.

**Antithesis.** A deterministic hypervisor makes every found bug reproducible [32]. It beat Super Mario Bros. in about 45 minutes on a 2018-era workstation CPU with one or two hints: X, Y and level addresses [33]. A Kaizo hack ran with zero tuning [33]. **Sometimes assertions** prove a situation occurred; coverage covers locations, these cover situations [34]. *Steal:* sometimes assertions, as they stop a fuzzer from passing vacuously and supply exploration goals. Also: a few state hints are enough.

**Go-Explore.** Remember states, return, then explore from promising ones; 43k+ mean on Montezuma's Revenge without domain knowledge, about 4x the prior best, 650k+ with it [35]. Later versions report figures near 60k, so cite the version [35]. *Steal:* the archive, not the ML. Restoring a saved state is the return step, and it needs no learned policy.

**Curiosity bots.** EA SEED trains RL agents to maximize state coverage [36], reports more coverage and exploits found [37], and CCPT explores near expert trajectories [38]. Wuji pairs evolutionary search with DRL, studied 1,349 real bugs, and found 3 new ones in commercial games [39]. Ubisoft runs overnight bots for content checks [40] **[UNVERIFIED: press]**. *Steal late:* RL cost is high and bug counts are modest. Try archive search first.

**Snapshot forking.** Dirty-page reset on Apple M3: 1,309 versus 271 execs/s for full copy, 4.8x; 44 to 50 dirty pages; 36 µs p50 reset [41]. A TPM target gained 10.3x [41]. Nyx-Net resets a whole VM about 12,000 times a second on small targets, with copy-on-write secondary snapshots [42]. A `snapshot()` syscall gave AFL 12.6x [43]. Massive ECS reports 10,000 entities with 15 components saved 12 times in 3 ms, likely total, unclear [44] **[UNVERIFIED: vendor benchmark]**. Lagless copies one ArrayBuffer [45].

No source measured ECS-column copy-on-write. This transfer is inference: track dirty rows or chunks per table, then memcpy only those. *Steal:* make the reset cheaper than running a test, and branching becomes the default.

**Model checking and exhaustive rules.** Perft counts legal move leaves to a fixed depth against published values; split perft compares per root move to isolate the bug; depth 3 from the start is 8,902 [46][47]. Symbolic model checking of checkers dates to 2001 [48]. Ludii's formal rules allow machine checks [49]. Magic: The Gathering is Turing complete, so general checking cannot be promised [50]. No TLA+ or SMT game-rule work was found. *Steal:* small bounded models and golden state counts. Hash visited states over tiny scenarios; a rule change that alters a count needs review.

## Test quality and upkeep

**Golden images.** FLIP predicts where a viewer sees a difference when flipping images, outputs an error map, is BSD-3, and has a pip tool [51][52]. It misses masking and needs HDR-FLIP for HDR [51]. No source covered thresholds for CI. *Steal:* byte hashes for the logic and any CPU or fixed-point renderer; FLIP only across GPUs. Store the map as the failure artifact.

**Mutation testing.** Google: 16,935,148 mutants across 776,740 changelists, 2,110,489 surfaced; at most one mutant per covered changed line; median per changelist fell from 820 to 77 to 7 with suppression; 82% productive overall, 89% after refinement; the paper's baseline is inconsistently 15% or 80% [53]. Over 100 rules suppress arid code such as logging [53]. *Steal:* diff-scoped, at review time, on rule loops, with arid suppression. Never on the whole codebase.

**Flaky tests.** Google's 1.5% of runs and almost 16% of tests are quoted in Lam et al. [54] **[UNVERIFIED: primary body unreadable]**. An 84% transition figure could not be confirmed. Reruns apply only to tests marked flaky or on request [55]. Luo et al.'s 45% async-wait share is secondary [56] **[UNVERIFIED]**. *Steal:* ban sleeps and wall clock from the sim. Fail hard on any nondeterminism, because it is a bug here, not noise. Quarantine belongs only at GPU and network edges, with an owner and return date.

## Retro

- **Result protocol.** Blargg ROMs write status to $6000: $80 running, $81 reset request, $00 pass, other failure, with text copied to memory so a broken PPU can still report [57] **[UNVERIFIED: secondary readme and wrapper]**. nestest compares against a known-good log; some emulators hash screenshots of result screens [58].
- **Mooneye.** `LD B,B` as a breakpoint; pass leaves Fibonacci in registers (3, 5, 8, 13, 21, 34); cycle budget timeout [59] **[UNVERIFIED: community wiki]**.
- **Cycle budgets.** `sim65 -c` prints cycles, `-x` stops after a cycle count, and $FFC0 maps a cycle counter [60]. Mesen `--testRunner` runs a ROM and Lua headlessly; `emu.stop(N)` sets the exit code, -1 on timeout [61] **[UNVERIFIED: third-party notes]**. No published per-frame CI example was found.
- *Steal:* tests that report through a tiny memory-mapped status, workable with rendering dead. Assert exact op or cycle counts, which never flake and catch performance regressions in the same run.

## Ranked: top 8 for this engine

The engine is deterministic, table-based, with byte-exact replays across C++, WASM and JS. Ranking is judgment.

1. **Scenario tests forked from memory.** A designer-authored mini world, input tape, `succeedWhen` query, tick timeout and per-table hash. Fork via memcpy of tables so the reset costs less than the test. (Factorio, GameTest, snapshot fuzzing.)
2. **First-divergence reporter across runtimes.** Run C++, WASM and JS on one tape; report tick, table, row and column, and keep both frames. Add Factorio's save/reload-every-tick and synctest as modes. (Factorio, Riot, GGRS.)
3. **Stateful fuzz that shrinks to a replay.** Rules are inputs, invariants are table queries. Each shrunk failure becomes a permanent test by saving its tape. (Hypothesis.)
4. **Snapshot-tree exploration with sometimes assertions.** A Go-Explore archive keyed on a few designer hints, with no ML. Sometimes assertions set goals and prove reachability. (Go-Explore, Antithesis.)
5. **Exact work budgets as assertions.** Per-tick op, row and byte counts, deterministic on every runtime and free of timing noise. Whole-scene device evidence still decides FPS claims. (sim65, Mooneye.)
6. **Replay corpus with bisection.** Rerun real sessions on every build, as Riot does. Bisect by tick, then by rule. Add content-tagged sets for changed tables.
7. **Bounded enumeration with golden counts.** For tiny scenarios, exhaust the inputs and pin state and terminal counts; split by first action to localize. (Perft, model checking.)
8. **Diff-scoped mutation of rule loops.** One mutant per changed line in review, with a mutation meaning a loop bound, comparison or column swap. It tests whether scenarios 1 to 7 catch real logic changes. (Google.)

Golden images and curiosity bots are left out. Hashes cover logic better, FLIP suffices at the GPU edge, and RL costs more than archive search for this engine.

## Sources

1. https://factorio.com/blog/post/fff-60
2. https://www.factorio.com/blog/post/fff-315
3. https://www.factorio.com/blog/post/fff-366
4. https://factorio.com/blog/post/fff-47
5. https://factorio.com/blog/post/fff-55
6. https://docs.minecraftforge.net/en/1.21.x/misc/gametest/
7. https://gdcvault.com/play/1026366/Automated-Testing-of-Gameplay-Features
8. https://gamedeveloper.com/design/how-rare-automates-testing-for-ai-and-more-in-sea-of-thieves-part-4-of-4-
9. https://sambuz.com/doc/automated-testing-for-multiplayer-game-ai-automated-ppt-presentation-901544
10. https://learn.microsoft.com/en-us/shows/pure-virtual-cpp-2024/automated-testing-of-shader-code
11. https://www.riotgames.com/en/news/automated-testing-league-legends
12. https://technology.riotgames.com/node/67
13. https://www.riotgames.com/en/news/determinism-league-legends-fixing-divergences
14. https://gdcvault.com/play/1024053/contactUs
15. https://edgegap.com/blog/game-backend-deep-dive-overwatch-2016-netcode-architecture-rollback
16. https://www.github.com/ZealanL/RocketSim
17. https://dev.epicgames.com/documentation/unreal-engine/automation-test-framework-in-unreal-engine
18. https://dev.epicgames.com/documentation/unreal-engine/gauntlet-automation-framework-overview-in-unreal-engine
19. https://docs.unity3d.com/Packages/com.unity.test-framework@1.0/manual/reference-attribute-unitytest.html
20. https://docs.unity3d.com/Packages/com.unity.testframework.graphics@7.7/api/UnityEngine.TestTools.Graphics.ImageComparisonSettings.html
21. https://godotengine.org/asset-library/asset/edit/6705
22. https://gut.readthedocs.io/en/latest/Quick-Start.html
23. https://rust-digger.code-maven.com/src/ggpo-sys-0.1.0/libggpo/doc/README.md
24. https://docs.rs/ggrs/0.3.0/ggrs/fn.start_synctest_session.html
25. https://docs.rs/crate/ggrs/0.13.0/source/docs/sessions.md
26. https://docs.rs/crate/bevy_ggrs/latest/source/docs/debugging-desyncs.md
27. https://gdcvault.com/play/1025021/8-Frames-in-16ms-Rollback
28. https://edgegap.com/blog/game-backend-deep-dive-mortal-kombat-x-injustice-2-rollback
29. https://tigerbeetle.com/blog/2023-07-11-we-put-a-distributed-database-in-the-browser
30. https://hypothesis.readthedocs.io/en/latest/stateful.html
31. https://github.com/pydata/xarray/pull/10946
32. https://antithesis.com/docs/introduction/how_antithesis_works.md
33. https://antithesis.com/blog/sdtalk/
34. https://antithesis.com/docs/best_practices/sometimes_assertions/
35. https://arxiv.org/abs/1901.10995v4
36. https://arxiv.org/pdf/2103.13798
37. https://arxiv.org/pdf/2103.15819
38. https://arxiv.org/pdf/2202.10057v1.pdf
39. https://2019.ase-conferences.org/details/ase-2019-papers/39/Wuji-Automatic-Online-Combat-Game-Testing-Using-Evolutionary-Deep-Reinforcement-Lear
40. https://www.pressreader.com/australia/edge/20230323/284356908750314
41. https://vadika.github.io/ignition/benchmarks/fuzzing.html
42. https://arxiv.org/pdf/2111.03013
43. https://gts3.org/assets/papers/2017/xu:os-fuzz-slides.pdf
44. https://github.com/nilpunch/massive
45. https://www.pkgstats.com/pkg:@lagless/core
46. https://www.chessprogramming.org/Perft
47. https://docs.rs/crate/perftree/0.1.2/target-redirect/perftree/index.html
48. https://es.cs.rptu.de/publications/datarsg/BSWZ01.pdf
49. https://www.emergentmind.com/topics/ludii-general-game-playing-system
50. https://ar5iv.labs.arxiv.org/html/1904.09828
51. https://developer.nvidia.com/blog/flip-a-difference-evaluator-for-alternating-images
52. https://www.github.com/NVlabs/flip
53. https://ar5iv.labs.arxiv.org/html/2102.11378
54. https://cs.gmu.edu/~winglam/publications/2020/LamETAL20FaTB.pdf
55. https://testing.googleblog.com/2016/05/flaky-tests-at-google-and-how-we.html
56. https://contextqa.com/blog/what-is-flaky-test-automation-fix/
57. https://docs.rs/crate/neser/latest/source/src/nes/integration_tests/rom_test_runner.rs
58. https://www.nesdev.org/wiki/Emulator_tests
59. https://deepwiki.com/Gekkio/mooneye-gb/6.1-mooneye-test-suite
60. https://git.byronlathi.com/bslathi19/cc65/raw/branch/master/doc/sim65.sgml
61. https://skillsmp.com/skills/jonathanpeppers-dotnes-github-skills-nes-emu-debug-skill-md
