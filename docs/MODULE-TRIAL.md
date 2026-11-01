# Module trial

Sprint 6. Every engine module got a WASM attempt and a decision, with numbers. `node tools/module-trial.mjs` makes this file, and raw results are in `docs/evidence/sprint-6/`.

## How to read it

- **Speed machine:** MacBook-Pro-3.local, Apple M3 Pro, 11 cores, 18 GB, Node v22.23.2. 1-minute load 3.9 at the start and 5.4 at the end.
- **Second machine:** Chads-MacBook-Pro-3.local, Apple M4 Max, 14 cores, 36 GB, Node v22.22.1. 1-minute load 24.6 at the start and 37.3 at the end.
- **Forms:** JS is the shipped catalog bytes. WASM is a standalone part. `-Oz` is built for size and `-O3` for speed, both with LTO and WebAssembly exceptions. Glue is the minified JavaScript that joins a part to its module, start-up code included.
- **A floor:** a part with no kernels at all is 7,089 bytes, 2,615 brotli, at -Oz. Static linking repeats libc and core in each part, so that repeats too.
- **Speed:** median of 9 rounds, JS and WASM taking turns, in Node, JS from readable source. Speed is JS time over WASM time, so above 1 WASM wins. Cold is a fresh process: the part's start plus the first call, median of 5.
- **Boundary:** WASM time through the glue less the same kernel run with nothing crossing. `nop` is an empty call.
- **Rule:** a kernel stays if its result equals TS to the bit, its module's contract vectors pass with the override in place, its shared suites pass under the parts' flags, it has no behaviour difference, and it is at least 1.25 times faster warm on both machines. A module is dual if any kernel stays. No form wins on size: JS stays underneath, so a dual module is always larger than JS.

## Result

46 catalog `keel/` modules, plus the two tree libraries outside the catalog and the 10 packs and AI that aren't in the plan's 46. 24 dual, 19 stay JS, 3 not converted, 10 not tried. Of the two tree libraries, one kernel earned its place and has no envelope to go in, and the other stays JS.

## Modules

| Module | JS raw | JS br | WASM -Oz raw | WASM -Oz br | WASM -O3 raw | WASM -O3 br | Glue br | Shipped part br | Dual adds br | Best kernel, speed | Nop ns | Its boundary | Contract | Stays | Kept | Parts |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | --- | ---: | ---: | --- | --- | --- | --- |
| ai/herd | 7,467 | 3,188 | - | - | - | - | - | - | - | - | - | - | - | not tried | Not one of the 46. Small steering loops over a body contract. No kernel tried. | - |
| ai/wander | 6,508 | 2,819 | - | - | - | - | - | - | - | - | - | - | - | not tried | Not one of the 46. Small steering loops over a body contract. No kernel tried. | - |
| keel/ads | 8,890 | 3,611 | 7,817 | 3,047 | 8,382 | 3,145 | 666 | - | - | pickSlot 0.43x | 2.3 | 1.1 us | 3 of 3 | JS | No kernel reached the rule | no C++ library, so no manifest |
| keel/alchemy | 16,555 | 6,361 | 13,563 | 5,190 | 14,599 | 5,481 | 870 | 5,217 | 6,087 | evalExpr 2.77x | 2.6 | 523 ns | 3 of 3 | **dual** | evalExpr | no C++ library, so no manifest |
| keel/architecture | 126,031 | 42,579 | 46,329 | 25,269 | 61,683 | 27,914 | 993 | - | - | trafficSignSolids 1.22x | 2.5 | 1.7 us | 4 of 4 | JS | No kernel reached the rule | `block[n]`, `block[n].lot[key]`, `block[n].lot[key].<name>[i]`, `street.chunk[i]`, and 1 more |
| keel/arena | 7,356 | 2,547 | 15,079 | 6,183 | 16,611 | 6,462 | 1,071 | 5,929 | 7,000 | entrantsDigest 5.17x | 2.6 | 1.7 ms | 2 of 2 | **dual** | settlementTree, entrantsDigest | no C++ library, so no manifest |
| keel/audio | 156,455 | 51,704 | 23,213 | 10,103 | 28,772 | 11,220 | 713 | - | - | pluck 0.99x | 2.6 | 36.3 us | 5 of 5 | JS | No kernel reached the rule | no C++ library, so no manifest |
| keel/bake | 320,096 | 99,984 | 49,152 | 20,158 | 63,709 | 23,029 | 1,213 | 22,386 | 23,528 | poseMatrices 2.76x | 3.7 | 10.7 us | 4 of 4 | **dual** | lookMesh, poseMatrices | `<joint>.<finish>.<kind>[n]`, `<joint>.<finish>.<kind>[n]`, `<joint>.<kind>[n]` |
| keel/biome | 38,772 | 10,833 | 17,750 | 7,491 | 19,705 | 7,586 | 581 | - | - | reliefHeight land hills 0.39x | 2.6 | 25.1 us | 5 of 5 | JS | No kernel reached the rule | `ground.<name>`, `shells`, `trees.<species>`, `plants.<kind>[n]`, and 3 more |
| keel/builder | 134,667 | 41,867 | 18,006 | 7,146 | 19,673 | 7,223 | 797 | 6,870 | 7,667 | greedyBoxes 5.56x | 3.3 | 587.7 us | 4 of 4 | **dual** | greedyBoxes | no C++ library, so no manifest |
| keel/camera | 17,838 | 6,992 | 37,719 | 14,969 | 49,628 | 17,286 | 968 | 13,796 | 14,697 | armPath 2.16x | 3.7 | 2.4 us | 4 of 4 | **dual** | armPath, bonnetCrest | `orbit`, `chase`, `first`, `frame`, and 2 more |
| keel/capture | 11,662 | 4,744 | 50,876 | 18,552 | 67,888 | 22,490 | 991 | 22,066 | 23,057 | exportGameBoyBackground 4.20x | 2.6 | 0 ns | 4 of 4 | **dual** | exportGameBoyBackground | no C++ library, so no manifest |
| keel/city | 93,897 | 33,825 | 170,534 | 69,755 | 306,372 | 91,436 | 1,549 | 43,950 | 45,098 | generateCityWorld 2.07x | 3.6 | 83.8 us | 6 of 6 | **dual** | generateCityWorld | `road.<class>[n]`, `district[n]`, `block[n]`, `block[n].lot[block:k:row]`, and 9 more |
| keel/codec | 131,911 | 41,085 | 199,981 | 73,126 | 359,237 | 101,086 | 1,114 | 78,990 | 79,981 | encodeRetroClip 2.80x | 2.6 | 15.1 us | 5 of 5 | **dual** | encodeRetroClip | none, by its manifest |
| keel/controls | 31,557 | 9,650 | 7,729 | 2,918 | 8,001 | 2,931 | 533 | - | - | stickValue 0.28x | 3.5 | 35 ns | 3 of 3 | JS | No kernel reached the rule | no C++ library, so no manifest |
| keel/core | 64,290 | 26,585 | 50,400 | 23,155 | 67,932 | 26,173 | 1,381 | 15,499 | 16,331 | encodeGif 1.81x | 3.8 | 94.1 us | 7 of 7 | **dual** | encodeGif | none, by its manifest |
| keel/decal | 9,564 | 3,830 | 27,220 | 12,184 | 35,208 | 13,673 | 990 | 12,975 | 13,965 | rasterize 4.47x | 2.4 | 16.3 us | 2 of 2 | **dual** | rasterize, imageTexels | no C++ library, so no manifest |
| keel/driver | 7,577 | 3,125 | 29,633 | 11,987 | 34,480 | 12,940 | 1,545 | 12,590 | 14,130 | drive 4.89x | 2.6 | 156 ns | 4 of 4 | **dual** | drive | no C++ library, so no manifest |
| keel/elevation | 18,552 | 6,792 | 17,475 | 7,252 | 18,256 | 7,277 | 621 | - | - | addHills 1.21x | 2.5 | 36.8 us | 3 of 3 | JS | No kernel reached the rule | none, by its manifest |
| keel/entity | 61,419 | 19,919 | - | - | - | - | - | - | - | - | - | - | - | not converted | Rigs wait on the owner's decision. Its C++ library holds only what `bake` needs, and animation has no vectors. | none, by its manifest |
| keel/flora | 61,191 | 19,793 | 328,523 | 101,862 | 469,004 | 124,079 | 1,339 | - | - | motion frame 1.57x | 2.9 | 1.6 us | 4 of 4 | JS | Held back: a body list refilled in place while asleep wakes it, unlike TS | `<kind>`, `<kind>.tube[n]`, `<kind>.leaf[n]`, `<kind>.lump[n]`, and 3 more |
| keel/handheld | 35,899 | 12,041 | 17,567 | 7,131 | 19,936 | 7,201 | 881 | 6,859 | 7,740 | domeKey 3.53x | 4.5 | 28.1 us | 4 of 4 | **dual** | domeKey | no C++ library, so no manifest |
| keel/import | 115,700 | 39,388 | 29,570 | 11,681 | 39,219 | 13,511 | 1,443 | 13,309 | 14,752 | voxelize 1.61x | 14.6 | 2.9 ms | 5 of 5 | **dual** | voxelize | no C++ library, so no manifest |
| keel/input | 6,865 | 2,921 | 26,476 | 11,078 | 33,072 | 12,337 | 1,406 | - | - | sample 0.68x | 3.6 | 564 ns | 4 of 4 | JS | No kernel reached the rule | none, by its manifest |
| keel/level | 65,385 | 21,358 | 318,680 | 116,813 | 652,403 | 177,516 | 1,092 | - | - | generateLevel 3.67x | 3.8 | 5.3 ms | 4 of 4 | JS | Held back: terrain.version comes back 0, and report times are 0 | `terrain`, `things.<id>`, `scatter.<id>`, `roads.<id>`, and 5 more |
| keel/lit | 423,740 | 97,075 | 45,467 | 18,834 | 65,158 | 22,570 | 896 | - | - | earcut 1.05x | 2.6 | 51.2 us | 5 of 5 | JS | No kernel reached the rule | `box.px, box.nx, box.py, box.ny, box.pz, box.nz`, `cylinder.side, cylinder.top, cylinder.bottom, cone.side, cone.top, cone.bottom`, `extrude.caps, extrude.walls`, `shape.group<i>`, and 1 more |
| keel/lod | 6,210 | 2,546 | 7,896 | 2,993 | 7,884 | 2,969 | 481 | - | - | boxDistance 0.72x | 3.8 | 14 ns | 5 of 5 | JS | No kernel reached the rule | none, by its manifest |
| keel/materials | 45,649 | 15,539 | 75,841 | 29,847 | 109,671 | 35,825 | 933 | 15,220 | 15,887 | resampleArea 4.72x | 2.6 | 37.5 us | 4 of 4 | **dual** | quantize, resampleArea | `<family>`, `<family>.cell[n]`, `<family>.<layer>` |
| keel/object | 41,197 | 13,818 | - | - | - | - | - | - | - | - | - | - | - | not converted | Models wait on the owner's decision, and it has no C++ library. `world`, `level` and `builder` owe it, see Sprint 2's list. | no C++ library, so no manifest |
| keel/particles | 81,586 | 23,881 | 36,236 | 15,238 | 45,068 | 17,055 | 1,672 | - | - | createParticles frame 0.34x | 3.8 | 32.9 us | 4 of 4 | JS | No kernel reached the rule | none, by its manifest |
| keel/physics | 10,443 | 4,056 | 40,285 | 16,671 | 46,552 | 17,836 | 1,653 | - | - | createCharacter step 2.76x | 2.6 | 32.5 us | 4 of 4 | JS | Held back: copies the world once, where TS reads boxes live | none, by its manifest |
| keel/pipeline | 5,046 | 2,002 | 22,436 | 8,857 | 35,457 | 11,146 | 649 | - | - | canonicalJson 0.80x | 2.6 | 4.6 us | 1 of 1 | JS | No kernel reached the rule | no C++ library, so no manifest |
| keel/proof | 13,680 | 5,375 | 14,220 | 5,460 | 15,567 | 6,029 | 500 | 5,256 | 5,756 | keccak256 4k 7.19x | 3.4 | 1.8 us | 3 of 3 | **dual** | keccak256 seed, keccak256 4k | no C++ library, so no manifest |
| keel/render | 69,558 | 21,106 | 30,799 | 15,477 | 39,243 | 17,368 | 546 | - | - | screenTile 0.39x | 3.8 | 120.9 us | 4 of 4 | JS | No kernel reached the rule | no C++ library, so no manifest |
| keel/replay | 7,309 | 3,070 | 17,025 | 6,942 | 20,560 | 7,701 | 1,036 | 6,505 | 7,541 | transcriptNext 4.14x | 2.6 | 457 ns | 4 of 4 | **dual** | transcriptNext, decodeTape, createHasher f64s | no C++ library, so no manifest |
| keel/road | 12,023 | 4,854 | 36,310 | 15,396 | 44,944 | 17,188 | 1,298 | 13,937 | 15,118 | pathThrough 2.69x | 2.6 | 11.5 us | 4 of 4 | **dual** | pathThrough, locate | `<class>[n]` |
| keel/runtime | 10,389 | 3,620 | 32,725 | 13,443 | 34,722 | 13,648 | 597 | - | - | satisfies 1.09x | 2.6 | 3.5 us | 5 of 5 | JS | No kernel reached the rule | no C++ library, so no manifest |
| keel/scene | 30,317 | 11,257 | - | - | - | - | - | - | - | - | - | - | - | not converted | Models wait on the owner's decision, and it has no C++ library. Sprint 2 lists it as owed by `entity` and `world`. | no C++ library, so no manifest |
| keel/studio | 62,007 | 19,515 | 25,899 | 10,329 | 28,367 | 10,846 | 1,148 | 10,040 | 11,188 | loft 3.12x | 2.6 | 24.7 us | 4 of 4 | **dual** | loft, transformMesh | no C++ library, so no manifest |
| keel/targets | 3,401 | 1,357 | 16,334 | 6,432 | 17,192 | 6,441 | 1,108 | - | - | resolveTarget 0.39x | 2.6 | 1.3 us | 1 of 1 | JS | No kernel reached the rule | no C++ library, so no manifest |
| keel/terrain | 138,178 | 43,553 | 41,744 | 16,435 | 54,467 | 18,702 | 1,363 | 17,743 | 19,019 | autoTile 8.06x | 2.3 | 490.0 us | 4 of 4 | **dual** | flowField, autoTile | `chunk[c].tile[i,j].top`, `chunk[c].tile[i,j].side.<n/e/s/w>`, `chunk[c].tile[i,j].water`, `chunk[c].tile[i,j].fall.<n/e/s/w>`, and 5 more |
| keel/tiles | 18,840 | 6,743 | 30,784 | 13,269 | 38,896 | 14,961 | 951 | 9,283 | 10,100 | importTileAtlas 2.48x | 3.8 | 165.5 us | 4 of 4 | **dual** | importTileAtlas | `<material>`, `<system>.tile[n]` |
| keel/tree-mechanics | 15,340 | 5,788 | 59,642 | 24,337 | 80,135 | 27,964 | 1,764 | - | - | update 0.26x | 2.6 | 0 ns | 5 of 5 | JS | No kernel reached the rule | `limb[b], limb[b].limb[c]` |
| keel/ui | 188,864 | 61,327 | 20,060 | 8,074 | 21,662 | 8,397 | 799 | 7,820 | 8,619 | rasterize 3.51x | 2.6 | 3.7 us | 4 of 4 | **dual** | rasterize, crisp | no C++ library, so no manifest |
| keel/vehicle | 24,140 | 9,672 | 34,269 | 14,222 | 38,290 | 15,448 | 1,610 | 14,933 | 16,543 | stepVehicle 8.22x | 2.6 | 40.5 us | 5 of 5 | **dual** | stepVehicle | no C++ library, so no manifest |
| keel/view | 15,055 | 6,074 | 20,765 | 8,491 | 22,010 | 8,727 | 956 | - | - | terrainChunkMesh 2.57x | 3.3 | 226.6 us | 4 of 4 | JS | Held back: asks material once per type and part, not once per tile | no C++ library, so no manifest |
| keel/world | 31,920 | 11,467 | 62,698 | 31,222 | 97,853 | 36,031 | 652 | 35,412 | 36,064 | namedStream.f 3.49x | 2.6 | 13 ns | 4 of 4 | **dual** | namedStream.f, worldSeed, parseLocks | `system.input`, `system.control`, `system.physics`, `system.animation`, and 2 more |
| keel/worldgen | 223,253 | 68,758 | 220,789 | 86,164 | 360,338 | 114,647 | 949 | 113,407 | 114,341 | generateDungeon 2.73x | 2.6 | 97.9 us | 4 of 4 | **dual** | overworld.block, generateDungeon | `chunks.<cx>,<cz>`, `regions.<id>`, `stages.<id>`, `structures.<id>`, and 4 more |
| packs/animals | 8,207 | 2,854 | - | - | - | - | - | - | - | - | - | - | - | not tried | Not one of the 46. A pack is generators and data for `bake`, `object` or `entity`, so it follows them. No kernel tried. | - |
| packs/buildings | 103,655 | 26,909 | - | - | - | - | - | - | - | - | - | - | - | not tried | Not one of the 46. A pack is generators and data for `bake`, `object` or `entity`, so it follows them. No kernel tried. | - |
| packs/cloth | 30,476 | 8,493 | - | - | - | - | - | - | - | - | - | - | - | not tried | Not one of the 46. A pack is generators and data for `bake`, `object` or `entity`, so it follows them. No kernel tried. | - |
| packs/creatures | 40,573 | 13,017 | - | - | - | - | - | - | - | - | - | - | - | not tried | Not one of the 46. A pack is generators and data for `bake`, `object` or `entity`, so it follows them. No kernel tried. | - |
| packs/dungeon | 67,420 | 16,552 | - | - | - | - | - | - | - | - | - | - | - | not tried | Not one of the 46. A pack is generators and data for `bake`, `object` or `entity`, so it follows them. No kernel tried. | - |
| packs/foliage | 36,807 | 9,805 | - | - | - | - | - | - | - | - | - | - | - | not tried | Not one of the 46. A pack is generators and data for `bake`, `object` or `entity`, so it follows them. No kernel tried. | - |
| packs/humans | 4,495 | 1,760 | - | - | - | - | - | - | - | - | - | - | - | not tried | Not one of the 46. A pack is generators and data for `bake`, `object` or `entity`, so it follows them. No kernel tried. | - |
| packs/vehicles | 189,162 | 58,931 | - | - | - | - | - | - | - | - | - | - | - | not tried | Not one of the 46. A pack is generators and data for `bake`, `object` or `entity`, so it follows them. No kernel tried. | - |
| keel/tree-growth | - | - | 113,459 | 35,067 | 167,212 | 42,035 | 1,377 | - | - | growTree 1.32x | 2.6 | 161.0 us | - | earns, no catalog entry | growTree | `trunk`, `limb[b]`, `limb[b].branch[c]`, `<part>.leaf[i], .blossom[i], .fruit[i]`, and 1 more |
| keel/tree-render | - | - | 28,868 | 12,703 | 34,372 | 13,789 | 846 | - | - | writeSegment 0.72x | 3.8 | 76 ns | - | JS | No kernel reached the rule | `wood[node]`, `root[i].piece[p]`, `shard[i][k]`, `leaf[slot]`, and 3 more |

## Kernels

| Module | Kernel | Workload | Equal | Extra inputs | JS | WASM -O3 | WASM -Oz | Inner | Boundary | Speed | Other machine | Cold JS ms | Cold WASM ms | Stays | Why not |
| --- | --- | --- | --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | --- | --- |
| ads | pickSlot | one ray against 64 slots | yes | 4,000 | 510 ns | 1.2 us | 1.2 us | 129 ns | 1.1 us | 0.43x | 0.46x | 0.16 | 1.55 | no | under 1.25x |
| alchemy | evalExpr | one 32 node formula over eight variables | yes | 649 | 1.7 us | 595 ns | 608 ns | 72 ns | 523 ns | 2.77x | 2.70x | 0.08 | 20.32 | yes |  |
| architecture | frameOf | one lot with two fronts | yes | 0 | 79 ns | 217 ns | 223 ns | 3 ns | 214 ns | 0.36x | 0.17x | 0.04 | 0.70 | no | under 1.25x |
| architecture | trafficSignSolids | one 'speed' sign, its pole, plate and digits | yes | 2,200 | 4.2 us | 3.4 us | 3.8 us | 1.8 us | 1.7 us | 1.22x | 1.08x | 0.83 | 1.81 | no | under 1.25x |
| arena | settlementTree | 10,000 leaves | yes | 234 | 24.7 ms | 5.6 ms | 5.7 ms | 5.4 ms | 198.8 us | 4.38x | 6.47x | 31.95 | 14.57 | yes |  |
| arena | entrantsDigest | 10,000 entrants | yes | 229 | 45.6 ms | 8.8 ms | 9.8 ms | 7.1 ms | 1.7 ms | 5.17x | 6.88x | 57.35 | 20.54 | yes |  |
| audio | partials | one piano note: 18 partials, 3.2 s at 44100 | yes | 248 | 6.1 ms | 6.5 ms | 7.8 ms | 6.5 ms | 58.0 us | 0.94x | 0.97x | 13.63 | 15.00 | no | under 1.25x |
| audio | pluck | one guitar note: Karplus-Strong, 2.6 s at 44100 | yes | 249 | 442.9 us | 449.1 us | 480.8 us | 412.8 us | 36.3 us | 0.99x | 0.97x | 2.00 | 1.72 | no | under 1.25x |
| bake | lookMesh | 30 boxes, 8 wedges, 60 capsules, around 12, rings 3, with its automatic shader detail | yes | 235 | 1.3 ms | 593.0 us | 783.4 us | 512.6 us | 80.4 us | 2.23x | 2.09x | 10.62 | 3.24 | yes |  |
| bake | poseMatrices | the same 98 solids to a second pose | yes | 0 | 44.6 us | 16.2 us | 24.9 us | 5.5 us | 10.7 us | 2.76x | 2.73x | 1.30 | 1.54 | yes |  |
| bake | mulMatrix | one float32 product, a draw's per-object call | yes | 0 | 119 ns | 292 ns | 314 ns | 16 ns | 276 ns | 0.41x | 0.25x | 0.07 | 0.78 | no | under 1.25x |
| biome | reliefHeight land hills | reliefHeight per cell over a 129 by 129 land, hills, one call a cell in both forms | yes | 0 | 628.4 us | 1.6 ms | 3.2 ms | 1.6 ms | 25.1 us | 0.39x | 0.38x | 3.81 | 3.43 | no | under 1.25x |
| biome | reliefHeight land crags | reliefHeight per cell over a 129 by 129 land, crags, one call a cell in both forms | yes | 0 | 2.4 ms | 9.2 ms | 11.9 ms | 8.7 ms | 447.0 us | 0.26x | 0.19x | 5.93 | 10.99 | no | under 1.25x |
| biome | fbm | one 4 octave call | yes | 0 | 27 ns | 88 ns | 155 ns | 80 ns | 9 ns | 0.31x | 0.29x | 0.06 | 0.57 | no | under 1.25x |
| builder | greedyBoxes | a 64 by 16 by 64 walled yard, all six axis orders | yes | 224 | 10.6 ms | 1.9 ms | 2.2 ms | 1.3 ms | 587.7 us | 5.56x | 5.25x | 24.22 | 5.84 | yes |  |
| camera | dirOf | one yaw and pitch | yes | 0 | 6 ns | 506 ns | 516 ns | 108 ns | 398 ns | 0.01x | 0.01x | 0.02 | 1.77 | no | under 1.25x |
| camera | armPath | one arm 8 m long through 65 solids and a floor, the world marshalled per call | yes | 6,000 | 86.3 us | 40.0 us | 47.2 us | 37.7 us | 2.4 us | 2.16x | 2.31x | 2.13 | 2.17 | yes |  |
| camera | bonnetCrest | one mesh of 19,200 triangles | yes | 0 | 6.5 ms | 5.1 ms | 6.7 ms | 4.7 ms | 360.4 us | 1.29x | 1.82x | 12.86 | 10.57 | yes |  |
| capture | exportGameBoyBackground | a 320 by 288 scene to the 160 by 144 CGB background | yes | 262 | 16.8 ms | 4.0 ms | 5.8 ms | 4.1 ms | 0 ns | 4.20x | 5.74x | 36.25 | 8.15 | yes |  |
| city | groundAt | one point past the edge of a site that stays the same | yes | 0 | 118 ns | 96 ns | 100 ns | 62 ns | 33 ns | 1.23x | 0.97x | 0.20 | 1.13 | no | under 1.25x |
| city | generateCity | the 1500 m city of 'neon', whole: roads, blocks, lots, districts | yes | 8,010 | 37.3 ms | 30.6 ms | 36.8 ms | 29.2 ms | 1.4 ms | 1.22x | 1.15x | 79.58 | 51.05 | no | under 1.25x |
| city | generateCityWorld | the world of 'neon': its places and every link's road and deck | yes | 0 | 1.4 ms | 684.2 us | 951.4 us | 600.4 us | 83.8 us | 2.07x | 2.00x | 14.35 | 5.23 | yes |  |
| codec | sha256 | 1 MiB | yes | 0 | 5.2 ms | 4.3 ms | 4.5 ms | 4.3 ms | 47.2 us | 1.19x | 1.24x | 11.68 | 7.07 | no | under 1.25x |
| codec | decode | one specimen program document, the old-main golden | yes | 3 | 5.1 us | 28.8 us | 49.2 us | 22.1 us | 6.7 us | 0.18x | 0.17x | 1.58 | 2.23 | no | under 1.25x |
| codec | encodeRetroClip | 64 frames of 256 bytes, 4 views | yes | 0 | 17.2 ms | 6.2 ms | 10.3 ms | 6.1 ms | 15.1 us | 2.80x | 2.60x | 27.31 | 10.44 | yes |  |
| controls | stickValue | one thumb position | yes | 20,000 | 11 ns | 40 ns | 40 ns | 5 ns | 35 ns | 0.28x | 0.34x | 0.06 | 18.27 | no | under 1.25x |
| core | createQuantizer quantize | one 320 by 180 frame, five layers | yes | 0 | 13.9 ms | 80.9 ms | 81.0 ms | 79.9 ms | 976.9 us | 0.17x | 0.14x | 18.35 | 82.26 | no | under 1.25x |
| core | encodeGif | 24 frames of 160 by 120, 32 colours | yes | 0 | 6.3 ms | 3.5 ms | 4.7 ms | 3.4 ms | 94.1 us | 1.81x | 1.67x | 14.72 | 7.68 | yes |  |
| core | fbm2 | one point, 3 octaves | yes | 0 | 54 ns | 50 ns | 95 ns | 40 ns | 10 ns | 1.07x | 1.28x | 0.12 | 3.68 | no | under 1.25x |
| decal | rasterize | two lines, 28 glyphs, every style, scale 4 | yes | 318 | 685.3 us | 153.3 us | 409.5 us | 137.0 us | 16.3 us | 4.47x | 4.29x | 4.46 | 2.76 | yes |  |
| decal | imageTexels | 256 by 256 RGBA down to 64 by 64, four inks | yes | 272 | 761.2 us | 336.3 us | 351.0 us | 316.2 us | 20.1 us | 2.26x | 2.42x | 5.96 | 2.05 | yes |  |
| driver | drive | one frame, with a mind, three cars of traffic, on a spline loop | yes | 1,510 | 13.6 us | 2.8 us | 3.3 us | 2.6 us | 156 ns | 4.89x | 5.89x | 0.58 | 3.37 | yes |  |
| driver | mistakeAt | one roll, on a corner at speed | yes | 4,009 | 59 ns | 52 ns | 60 ns | 19 ns | 33 ns | 1.14x | 1.15x | 0.09 | 1.84 | no | under 1.25x |
| elevation | addHills | 256 by 256 grid, 4 octaves | yes | 0 | 4.8 ms | 4.0 ms | 8.0 ms | 4.0 ms | 36.8 us | 1.21x | 1.34x | 8.90 | 7.00 | no | under 1.25x |
| flora | plantGeometry | the mangrove catalogue plant at detail 1 | yes | 788 | 2.2 ms | 2.2 ms | 2.5 ms | 2.2 ms | 29.3 us | 1.02x | 0.98x | 10.35 | 9.59 | no | under 1.25x |
| flora | motion frame | setBodies and step(1/60) of the 96 by 96 spring field, the bytes in the real texture | yes | 0 | 195.8 us | 124.5 us | 175.5 us | 123.0 us | 1.6 us | 1.57x | 1.29x | 4.72 | 1.93 | no | a body list refilled in place while asleep wakes it, unlike TS |
| flora | motion.at | one bend read, the small per-plant per-frame call | yes | 0 | 6 ns | 33 ns | 38 ns | 2 ns | 31 ns | 0.18x | 0.16x | 0.04 | 1.51 | no | under 1.25x |
| handheld | domeKey | one A button at the solo level of detail: radius 4.75, 56 segments, bevel 7 | yes | 251 | 139.5 us | 39.5 us | 97.8 us | 11.4 us | 28.1 us | 3.53x | 2.30x | 1.40 | 15.57 | yes |  |
| import | voxelize | the module's statue STL, 56 voxels tall sizing to 1.4 m, flood fill | yes | 258 | 10.1 ms | 6.3 ms | 7.9 ms | 3.4 ms | 2.9 ms | 1.61x | 1.56x | 48.47 | 12.05 | yes |  |
| input | codeOf | one key name to its code | yes | 0 | 8 ns | 233 ns | 242 ns | 16 ns | 217 ns | 0.03x | 0.02x | 0.02 | 1.82 | no | under 1.25x |
| input | sample | one key, a mouse move, a pad of 4 axes and 11 buttons, then one sample | yes | 12,000 | 469 ns | 688 ns | 773 ns | 123 ns | 564 ns | 0.68x | 0.44x | 0.40 | 2.61 | no | under 1.25x |
| level | canonical | one point under wedges of 5 | yes | 0 | 85 ns | 95 ns | 102 ns | 39 ns | 56 ns | 0.89x | 0.70x | 0.20 | 1.60 | no | under 1.25x |
| level | generateLevel | one 128 by 128 two-player level; both sides then take toDocument | yes | 5,024 | 64.8 ms | 17.7 ms | 26.1 ms | 12.4 ms | 5.3 ms | 3.67x | 3.88x | 138.13 | 35.00 | no | terrain.version comes back 0, and report times are 0 |
| level | encodeLevel | one 128 by 128 level's document, packed | yes | 0 | 728.4 us | 7.5 ms | 11.9 ms | 588.1 us | 6.9 ms | 0.10x | 0.09x | 7.40 | 15.95 | no | under 1.25x |
| lit | torus | 1 by 0.4, 64 radial by 256 tubular segments, 65 thousand floats | yes | 0 | 1.9 ms | 11.7 ms | 12.7 ms | 11.7 ms | 66.6 us | 0.16x | 0.16x | 8.67 | 15.82 | no | under 1.25x |
| lit | earcut | a polygon of 944 points with 12 holes | yes | 0 | 221.0 us | 210.8 us | 241.1 us | 159.7 us | 51.2 us | 1.05x | 0.87x | 3.37 | 2.95 | no | under 1.25x |
| lit | Matrix4.multiplyMatrices | one product of two affine matrices | yes | 0 | 18 ns | 87 ns | 88 ns | 12 ns | 75 ns | 0.21x | 0.20x | 0.06 | 1.67 | no | under 1.25x |
| lod | boxDistance | one point to one box | yes | 0 | 14 ns | 19 ns | 21 ns | 6 ns | 14 ns | 0.72x | 0.66x | 0.03 | 4.58 | no | under 1.25x |
| materials | paintProceduralAtlas | 512 wide, four families, 6 by 6 cells of 16 pixels | yes | 0 | 35.4 ms | 178.9 ms | 179.0 ms | 178.6 ms | 275.9 us | 0.20x | 0.19x | 68.51 | 199.85 | no | under 1.25x |
| materials | quantize | a 192 by 192 atlas to 16 colours | yes | 0 | 16.5 ms | 6.5 ms | 9.1 ms | 6.4 ms | 40.9 us | 2.55x | 2.53x | 23.95 | 33.42 | yes |  |
| materials | resampleArea | 512 by 512 to 128 by 128 | yes | 0 | 3.9 ms | 816.4 us | 1.6 ms | 778.9 us | 37.5 us | 4.72x | 4.56x | 7.19 | 21.36 | yes |  |
| particles | createParticles frame | emit 20, step and list a pool holding about 900 live particles, the draws from one seeded stream | yes | 805 | 50.1 us | 147.9 us | 162.8 us | 115.0 us | 32.9 us | 0.34x | 0.36x | 0.08 | 1.73 | no | under 1.25x |
| particles | motionAt | one closed form sample with drag and turn | yes | 0 | 90 ns | 596 ns | 616 ns | 506 ns | 90 ns | 0.15x | 0.13x | 0.09 | 1.21 | no | under 1.25x |
| physics | createCharacter step | one second of game: 120 steps, 64 solids and a rail, the world made once | yes | 2,096 | 1.8 ms | 638.8 us | 792.3 us | 606.3 us | 32.5 us | 2.76x | 2.87x | 15.39 | 3.74 | no | copies the world once, where TS reads boxes live |
| physics | boxDistance | one point to one turned box | yes | 0 | 63 ns | 75 ns | 76 ns | 22 ns | 53 ns | 0.85x | 0.77x | 0.17 | 1.61 | no | under 1.25x |
| pipeline | canonicalJson | one stage identity: six modules, three inputs, options | yes | 20,023 | 7.8 us | 9.7 us | 11.0 us | 5.2 us | 4.6 us | 0.80x | 0.95x | 0.17 | 22.86 | no | under 1.25x |
| proof | keccak256 seed | one 84 byte message | yes | 1,274 | 5.5 us | 1.0 us | 1.7 us | 683 ns | 350 ns | 5.30x | 4.58x | 0.40 | 7.47 | yes |  |
| proof | keccak256 4k | one 4096 byte message | yes | 1,274 | 162.3 us | 22.6 us | 43.8 us | 20.8 us | 1.8 us | 7.19x | 6.58x | 5.56 | 7.59 | yes |  |
| render | screenTile | all 13 screens at the 192 square tile | yes | 256 | 5.0 ms | 13.1 ms | 13.6 ms | 12.9 ms | 120.9 us | 0.39x | 0.36x | 7.48 | 16.05 | no | under 1.25x |
| replay | transcriptNext | one link over 120 input words | yes | 260 | 12.0 us | 2.9 us | 3.0 us | 2.4 us | 457 ns | 4.14x | 4.98x | 0.40 | 4.87 | yes |  |
| replay | decodeTape | a tape of 2000 runs, as base64url | yes | 819 | 229.1 us | 145.7 us | 143.2 us | 3.6 us | 142.1 us | 1.57x | 1.63x | 1.93 | 5.71 | yes |  |
| replay | createHasher f64s | a checksum over 256 doubles | yes | 260 | 12.4 us | 3.2 us | 4.3 us | 2.6 us | 592 ns | 3.82x | 4.17x | 0.21 | 4.88 | yes |  |
| road | fieldWindow | 512 by 512 texels over a city of 60 roads | yes | 0 | 74.8 ms | 49.2 ms | 59.0 ms | 48.3 ms | 835.8 us | 1.52x | 1.24x | 81.31 | 52.05 | no | under 1.25x on the other machine |
| road | pathThrough | a closed 24 point circuit, about 2.5 km of samples | yes | 0 | 334.1 us | 124.2 us | 148.6 us | 112.7 us | 11.5 us | 2.69x | 2.29x | 4.07 | 2.04 | yes |  |
| road | locate | one point near a 2.5 km path, with a hint | yes | 0 | 390 ns | 147 ns | 193 ns | 110 ns | 37 ns | 2.65x | 2.26x | 0.21 | 1.58 | yes |  |
| runtime | satisfies | eight version and range pairs of the repository's forms | yes | 61,083 | 4.4 us | 4.1 us | 4.5 us | 509 ns | 3.5 us | 1.09x | 0.54x | 0.40 | 4.32 | no | under 1.25x |
| studio | loft | a shell half: 4 cornered body at 14 steps a corner, 7 step round bevels, both caps | yes | 432 | 261.4 us | 83.8 us | 141.9 us | 59.1 us | 24.7 us | 3.12x | 2.70x | 4.07 | 19.59 | yes |  |
| studio | transformMesh | the same shell moved by a turn and a shift | yes | 477 | 49.4 us | 17.4 us | 20.8 us | 10.1 us | 7.2 us | 2.85x | 2.42x | 0.83 | 18.97 | yes |  |
| targets | resolveTarget | one age against one device | yes | 20,768 | 569 ns | 1.4 us | 1.5 us | 106 ns | 1.3 us | 0.39x | 0.27x | 0.19 | 1.07 | no | under 1.25x |
| terrain | flowField | 256 by 256 map, one goal | yes | 0 | 5.8 ms | 3.3 ms | 3.9 ms | 3.2 ms | 121.7 us | 1.73x | 1.49x | 14.19 | 4.40 | yes |  |
| terrain | autoTile | 256 by 256 map, the default rules | yes | 7 | 97.3 ms | 12.1 ms | 22.7 ms | 11.6 ms | 490.0 us | 8.06x | 7.78x | 106.68 | 14.79 | yes |  |
| terrain | steer | one unit's heading on the 256 by 256 field | yes | 0 | 37 ns | 47 ns | 53 ns | 12 ns | 34 ns | 0.79x | 0.75x | 0.10 | 0.74 | no | under 1.25x |
| tiles | paintTileAtlas | blob47 at 32 texels a tile | yes | 0 | 15.3 ms | 166.6 ms | 166.6 ms | 166.3 ms | 347.5 us | 0.09x | 0.09x | 17.83 | 169.96 | no | under 1.25x |
| tiles | importTileAtlas | a 768 by 576 RPG Maker A2 sheet, 48 texels a tile, 4 variants | yes | 0 | 764.2 us | 308.3 us | 1.4 ms | 142.8 us | 165.5 us | 2.48x | 2.77x | 2.15 | 2.25 | yes |  |
| tiles | blobIndex | one neighbour mask | yes | 0 | 5 ns | 6 ns | 8 ns | 0 ns | 5 ns | 0.87x | 0.86x | 0.01 | 1.58 | no | under 1.25x |
| tree-mechanics | update | one step of a tree of 1652 internodes with 3304 leaves, wind, snow and a load, no breaks | yes | 438 | 703.9 us | 2.7 ms | 2.8 ms | 2.7 ms | 0 ns | 0.26x | 0.24x | 13.32 | 15.39 | no | under 1.25x |
| tree-mechanics | gustAt | one call | yes | 0 | 5 ns | 266 ns | 278 ns | 255 ns | 11 ns | 0.02x | 0.02x | 0.02 | 8.96 | no | under 1.25x |
| ui | rasterize | a 64 pixel icon of 9 contours, 5 sub-scanlines | yes | 272 | 254.2 us | 72.4 us | 71.2 us | 68.7 us | 3.7 us | 3.51x | 3.78x | 2.33 | 1.06 | yes |  |
| ui | crisp | the same icon's 64 by 64 coverage, with dropout control | yes | 265 | 28.3 us | 15.0 us | 16.2 us | 13.8 us | 1.2 us | 1.89x | 1.79x | 0.52 | 0.82 | yes |  |
| vehicle | stepVehicle | 60 steps of the default coupe on FLAT, arcade 0.6 | yes | 11,480 | 1.6 ms | 191.2 us | 326.4 us | 150.7 us | 40.5 us | 8.22x | 9.65x | 11.05 | 3.50 | yes |  |
| view | terrainChunkMesh | one 32 by 32 chunk of a 64 by 64 bumpy map | yes | 239 | 1.7 ms | 641.4 us | 932.5 us | 414.9 us | 226.6 us | 2.57x | 2.40x | 5.98 | 1.96 | no | asks material once per type and part, not once per tile |
| world | namedStream.f | one draw from a stream made once | yes | 4,019 | 111 ns | 32 ns | 36 ns | 19 ns | 13 ns | 3.49x | 5.11x | 0.04 | 0.73 | yes |  |
| world | worldSeed | one text seed to bytes32 | yes | 0 | 1.9 us | 681 ns | 793 ns | 386 ns | 295 ns | 2.77x | 2.17x | 0.08 | 0.94 | yes |  |
| world | parseLocks | six locks of lock text, ~150 characters | yes | 0 | 13.6 us | 6.6 us | 8.3 us | 3.4 us | 3.2 us | 2.06x | 2.48x | 0.12 | 2.38 | yes |  |
| worldgen | simplex2 | one point | yes | 0 | 25 ns | 29 ns | 53 ns | 22 ns | 7 ns | 0.88x | 0.87x | 0.08 | 1.51 | no | under 1.25x |
| worldgen | overworld.block | one 64 by 64 block, all stages, default params | yes | 26 | 22.6 ms | 13.2 ms | 21.3 ms | 13.1 ms | 30.4 us | 1.72x | 1.78x | 49.66 | 18.21 | yes |  |
| worldgen | generateDungeon | one 84 by 64 rooms dungeon | yes | 0 | 919.4 us | 337.2 us | 444.1 us | 239.3 us | 97.9 us | 2.73x | 2.98x | 5.20 | 4.78 | yes |  |
| tree-growth | growTree | an oak of up to 3000 internodes | yes | 207 | 41.8 ms | 31.7 ms | 31.7 ms | 31.6 ms | 161.0 us | 1.32x | - | 80.24 | 49.37 | yes |  |
| tree-growth | treeFrame | one pose of that oak at cycle 90 | yes | 0 | 1.7 ms | 3.7 ms | 3.7 ms | 3.8 ms | 0 ns | 0.45x | - | 6.04 | 18.24 | no | under 1.25x |
| tree-growth | cycleAt | one call | yes | 0 | 71 ns | 749 ns | 712 ns | 708 ns | 41 ns | 0.10x | - | 0.06 | 16.26 | no | under 1.25x |
| tree-render | crownShade | every leaf slot of a 3000 internode oak, grown by the JavaScript tree-growth | yes | 0 | 2.7 ms | 6.9 ms | 7.4 ms | 7.0 ms | 0 ns | 0.38x | - | 13.47 | 13.03 | no | under 1.25x |
| tree-render | writeSegment | one wood instance | yes | 0 | 68 ns | 94 ns | 105 ns | 18 ns | 76 ns | 0.72x | - | 0.11 | 4.74 | no | under 1.25x |
| tree-render | sway | one joint's wind offset | yes | 0 | 150 ns | 2.5 us | 2.5 us | 2.3 us | 164 ns | 0.06x | - | 0.10 | 3.78 | no | under 1.25x |

## What the numbers say

- **Long kernels win, short calls lose.** Of 27 kernels under 1 us in JS, 2 earned a place. An empty call costs 2 to 15 ns. Marshalling is the real cost: 18 kernels are faster than JS inside WASM and slower through the glue.
- **`keel::jsmath` costs more than the boundary.** 20 kernels run slower than JS with nothing crossing, including `lit` torus, `tree-mechanics`, `biome` relief, atlas painting and the quantizer. C++ repeats V8's fused multiply-adds to match its bits, and WebAssembly has no fused instruction, so `std::fma`, `sin` and `pow` run in software. Under load, `std::fma` took 28.6 ns against 4.1 ns for a plain multiply-add. That was traced for `paintTileAtlas` and the quantizer, and is inferred for the rest. Relaxed SIMD's fused add is allowed to differ by host, so it can't hold bits.
- **-O3 beats -Oz here.** A kernel's median time is 1.16x longer at -Oz, and up to 4.52x. -O3 costs a median 11% more brotli bytes. Shipped parts are -O3.
- **Nothing wins on size.** A part replaces no JavaScript, because the JS stays underneath. The 24 dual modules add 1,527,752 raw bytes, 534,209 brotli. In 15 of them the added bytes are more than the module's own JS. `worldgen` adds 114,341 brotli, `codec` 79,981, `city` 45,098.
- **Every part repeats libc and its libraries.** That breaks "nothing is stored twice" between parts. One shared part is Sprint 5's question.
- **Cold is often worse.** 20 of the 39 kept kernels lose on a first call, because the part has to start. `evalExpr` is 0.1 ms in JS against 20.3 ms cold. Warm decides here, as the rule says, and a one-shot use should stay JS.

## Where this falls short

- **Speed is Node on two Macs.** No browser, Windows or phone number exists. Parts need WebAssembly exceptions, and no browser has loaded one yet.
- **The second machine was busy,** with a 1-minute load of 25 to 37. The plan's overload rule didn't stop the run, and turns between forms share the noise, but small differences there mean little.
- **Kernel speed isn't scene speed.** The plan's risk table says whole-scene measurement decides, and none was taken. An override reaches callers through the module's exports only, so a module's own internal calls stay JS.
- **A part isn't a conversion.** Kernels don't meet "Every converted module": no per-part generation, paths, save and reload or part ids come with them, and a dual module's surface is still mostly JS.
- **Ports have no shared suite.** `alchemy`, `arena`, `builder`, `capture`, `decal`, `driver`, `handheld`, `import`, `proof`, `replay`, `studio`, `ui` and `vehicle` have no C++ library, so these kernels are held only by contract vectors and at least 200 seeded inputs in `tools/trial/`. That isn't the drift guard shared vectors give.
- **Contract vectors may not reach a kernel.** Many only check the export surface. The bit check and shared suites do the real holding.
- **Some glue assumes readonly inputs.** `road` and `driver` copy a `Path` once by identity, and `stepVehicle` reads a spec each step as if it won't change. The types say readonly, but typed array contents can still be written.
- **Rebuilds match on this Mac only,** with emcc 6.0.5. No other compiler was tried.

## Kernels held back

These won on speed and have a behaviour difference, so they aren't in a dual envelope. Each needs a glue change, and they're some of the best wins.

| Kernel | Speed | Difference |
| --- | --- | --- |
| `physics` createCharacter step | 2.8x | Copies the world once, where TS reads boxes live |
| `level` generateLevel | 3.7x | `terrain.version` comes back 0, and report times are 0 |
| `view` terrainChunkMesh | 2.5x | Asks `material` once per type and part, not per tile |
| `flora` motion frame | 1.5x | A list refilled in place while asleep wakes it |

## Bugs found in TS, left alone

- `keel/ui` `crisp` never returns when `cov` has NaN or is shorter than `w * h`.
- `keel/decal` `rasterize` never returns with `scale: Infinity`.
- `codec` `fromJSON` puts a union's tag last, where `decode` puts it first.

No bit difference between TS and C++ turned up anywhere.
