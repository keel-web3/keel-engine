// BIOMES in packages/biome/src/biomes.ts, written out as plain statements, a function a biome: MSVC 14.29's code generator stops on them as nested designated initialisers.
void biome_0(std::vector<BiomeSpec>& out) {
  BiomeSpec b;
  b.id = "rainforest"; b.label = "Tropical rainforest"; b.temperature = 26.0; b.rain = 3200.0;
  b.relief.kind = "hills"; b.relief.amp = 3.0; b.relief.scale = 26.0;
  { GroundLayer l; l.name = "soil"; l.ramp = std::array<std::string, 4>{"#2e2218", "#3e2e20", "#4e3c2c", "#604a36"}; l.pattern = "speckle"; GroundShell s; s.kind = "litter"; s.scale = 7.0; s.height = 0.5; s.give = 0.2; l.shell = std::move(s); b.ground.push_back(std::move(l)); }
  { GroundLayer l; l.name = "moss"; l.ramp = std::array<std::string, 4>{"#2a4a26", "#3a6030", "#4c7a38", "#609044"}; l.pattern = "noise"; GroundRule w; w.patches = Range{7.0, 0.45}; l.when = w; GroundShell s; s.kind = "moss"; s.scale = 5.0; s.give = 0.2; l.shell = std::move(s); b.ground.push_back(std::move(l)); }
  { GroundLayer l; l.name = "stone"; l.ramp = std::array<std::string, 4>{"#2a282c", "#37353a", "#47454a", "#59565c"}; l.pattern = "noise"; GroundRule w; w.slope = Range{0.8, 9.0}; l.when = w; b.ground.push_back(std::move(l)); }
  b.depth = 0.16;
  { PlantRule p; p.kind = "monstera"; p.per100 = 7.0; p.size = Range{0.8, 1.6}; p.stand = 6.0; p.on = Names{"soil", "moss"}; b.plants.push_back(std::move(p)); }
  { PlantRule p; p.kind = "banana"; p.per100 = 2.5; p.size = Range{2.2, 3.6}; p.stand = 8.0; b.plants.push_back(std::move(p)); }
  { PlantRule p; p.kind = "tree-fern"; p.per100 = 2.5; p.size = Range{2.0, 3.4}; b.plants.push_back(std::move(p)); }
  { PlantRule p; p.kind = "fern"; p.per100 = 16.0; p.size = Range{0.5, 1.0}; p.stand = 5.0; p.tints = Names{"#2f6a34", "#3a7a3c", "#28583a"}; b.plants.push_back(std::move(p)); }
  { PlantRule p; p.kind = "taro"; p.per100 = 7.0; p.size = Range{0.8, 1.4}; p.stand = 5.0; p.tints = Names{"#2f6a34", "#3a7a3c", "#28583a"}; b.plants.push_back(std::move(p)); }
  { PlantRule p; p.kind = "heliconia"; p.per100 = 3.0; p.size = Range{1.0, 1.7}; p.blooms = Names{"#d8342a", "#f0a030"}; b.plants.push_back(std::move(p)); }
  { PlantRule p; p.kind = "bromeliad"; p.per100 = 4.0; p.size = Range{0.3, 0.5}; p.blooms = Names{"#e0407a"}; b.plants.push_back(std::move(p)); }
  { PlantRule p; p.kind = "orchid"; p.per100 = 3.0; p.size = Range{0.4, 0.6}; p.blooms = Names{"#d97ad8", "#f4f0e4"}; b.plants.push_back(std::move(p)); }
  { PlantRule p; p.kind = "mossy-log"; p.per100 = 0.7; p.size = Range{0.5, 0.7}; p.wide = 1.2; p.tints = Names{"#2f6a34", "#3a7a3c", "#28583a"}; b.plants.push_back(std::move(p)); }
  { PlantRule p; p.kind = "bracket"; p.per100 = 2.0; p.size = Range{0.12, 0.2}; p.blooms = Names{"#d8944a"}; b.plants.push_back(std::move(p)); }
  { PlantRule p; p.kind = "liana"; p.per100 = 9.0; p.size = Range{2.5, 4.5}; p.hangFrom = 5.5; p.tints = Names{"#2f6a34", "#3a7a3c", "#28583a"}; b.plants.push_back(std::move(p)); }
  { PlantRule p; p.kind = "aerial-roots"; p.per100 = 3.0; p.size = Range{2.0, 3.5}; p.hangFrom = 5.0; b.plants.push_back(std::move(p)); }
  { PlantRule p; p.kind = "mossy-boulder"; p.per100 = 1.0; p.size = Range{0.5, 1.1}; p.tints = Names{"#2f6a34", "#3a7a3c", "#28583a"}; b.plants.push_back(std::move(p)); }
  { BiomeVines v; v.per100 = 1.0; v.on = "mossy-boulder"; v.tint = "#3a7a3c"; b.vines = std::move(v); }
  b.trees.emplace();
  { TreeRule r; r.species = "mango"; r.per100 = 1.0; b.trees->push_back(std::move(r)); }
  { TreeRule r; r.species = "fig"; r.per100 = 0.8; b.trees->push_back(std::move(r)); }
  { TreeRule r; r.species = "palm"; r.per100 = 0.4; b.trees->push_back(std::move(r)); }
  b.light.sun = "#ffe8b8"; b.light.power = 2.0; b.light.sky = "#c6e0b8"; b.light.earth = "#2c3a22"; b.light.fog = "#8fae84"; b.light.haze = Range{10.0, 62.0};
  b.wind = 0.12;
  out.push_back(std::move(b));
}
void biome_1(std::vector<BiomeSpec>& out) {
  BiomeSpec b;
  b.id = "monsoon"; b.label = "Monsoon forest"; b.temperature = 25.0; b.rain = 1800.0;
  b.relief.kind = "hills"; b.relief.amp = 4.0; b.relief.scale = 28.0;
  { GroundLayer l; l.name = "soil"; l.ramp = std::array<std::string, 4>{"#8e4a2a", "#a95c34", "#c07444", "#d48c58"}; l.pattern = "speckle"; GroundShell s; s.kind = "litter"; s.scale = 6.0; s.height = 0.6; s.give = 0.2; l.shell = std::move(s); b.ground.push_back(std::move(l)); }
  { GroundLayer l; l.name = "grass"; l.ramp = std::array<std::string, 4>{"#3e6a2e", "#4f7f36", "#62933e", "#78a84a"}; l.pattern = "tufts"; GroundRule w; w.patches = Range{8.0, 0.5}; l.when = w; GroundShell s; s.kind = "fuzz"; s.scale = 24.0; s.height = 0.7; l.shell = std::move(s); b.ground.push_back(std::move(l)); }
  { PlantRule p; p.kind = "bamboo"; p.per100 = 3.0; p.size = Range{4.0, 7.0}; p.stand = 9.0; b.plants.push_back(std::move(p)); }
  { PlantRule p; p.kind = "banana"; p.per100 = 1.5; p.size = Range{2.0, 3.0}; b.plants.push_back(std::move(p)); }
  { PlantRule p; p.kind = "fern"; p.per100 = 7.0; p.size = Range{0.5, 0.9}; b.plants.push_back(std::move(p)); }
  { PlantRule p; p.kind = "taro"; p.per100 = 5.0; p.size = Range{0.7, 1.2}; p.stand = 4.0; b.plants.push_back(std::move(p)); }
  { PlantRule p; p.kind = "cycad"; p.per100 = 1.5; p.size = Range{1.0, 1.8}; b.plants.push_back(std::move(p)); }
  { PlantRule p; p.kind = "lily"; p.per100 = 3.0; p.size = Range{0.6, 1.0}; p.stand = 4.0; p.blooms = Names{"#f08a30", "#f4f0e4"}; b.plants.push_back(std::move(p)); }
  { PlantRule p; p.kind = "boulder"; p.per100 = 0.5; p.size = Range{0.5, 1.0}; b.plants.push_back(std::move(p)); }
  b.trees.emplace();
  { TreeRule r; r.species = "mango"; r.per100 = 0.8; b.trees->push_back(std::move(r)); }
  b.light.sun = "#ffe2b0"; b.light.power = 2.4; b.light.sky = "#dbe9ff"; b.light.earth = "#6e6a5c"; b.light.fog = "#b8c8a8"; b.light.haze = Range{16.0, 78.0};
  b.wind = 0.2;
  out.push_back(std::move(b));
}
void biome_2(std::vector<BiomeSpec>& out) {
  BiomeSpec b;
  b.id = "mangrove"; b.label = "Mangrove coast"; b.temperature = 27.0; b.rain = 2200.0;
  b.relief.kind = "hummocks"; b.relief.amp = 0.8; b.relief.scale = 13.0;
  { BiomeWater w; w.level = 0.02; w.color = "#4a6a58"; w.clarity = 0.72; b.water = std::move(w); }
  { GroundLayer l; l.name = "mud"; l.ramp = std::array<std::string, 4>{"#2e261c", "#3e3324", "#4e422e", "#5e5038"}; l.pattern = "noise"; GroundShell s; s.kind = "mounds"; s.scale = 2.4; s.height = 0.6; s.give = 0.0; l.shell = std::move(s); b.ground.push_back(std::move(l)); }
  { GroundLayer l; l.name = "sand"; l.ramp = std::array<std::string, 4>{"#8a8678", "#a29e8e", "#b8b4a4", "#cecabc"}; l.pattern = "speckle"; GroundRule w; w.shore = Range{0.12, 9.0}; l.when = w; b.ground.push_back(std::move(l)); }
  b.depth = 0.1;
  { PlantRule p; p.kind = "mangrove"; p.per100 = 4.0; p.size = Range{2.2, 4.4}; p.wide = 1.1; p.stand = 12.0; p.tints = Names{"#2f6a34", "#3a7a3c", "#28583a"}; p.water = "shore"; p.bears = true; b.plants.push_back(std::move(p)); }
  { PlantRule p; p.kind = "sedge"; p.per100 = 4.0; p.size = Range{0.5, 0.8}; p.water = "shore"; b.plants.push_back(std::move(p)); }
  { PlantRule p; p.kind = "driftwood"; p.per100 = 0.5; p.size = Range{0.2, 0.3}; p.wide = 0.9; b.plants.push_back(std::move(p)); }
  { PlantRule p; p.kind = "aerial-roots"; p.per100 = 2.5; p.size = Range{1.0, 1.8}; p.hangFrom = 2.2; b.plants.push_back(std::move(p)); }
  b.light.sun = "#fff0c8"; b.light.power = 2.8; b.light.sky = "#d4ecec"; b.light.earth = "#6e6a5c"; b.light.fog = "#cfe2d8"; b.light.haze = Range{18.0, 90.0};
  b.wind = 0.22;
  out.push_back(std::move(b));
}
void biome_3(std::vector<BiomeSpec>& out) {
  BiomeSpec b;
  b.id = "swamp"; b.label = "Cypress swamp"; b.temperature = 19.0; b.rain = 1400.0;
  b.relief.kind = "hummocks"; b.relief.amp = 1.0; b.relief.scale = 11.0;
  { BiomeWater w; w.level = 0.05; w.color = "#39402a"; w.clarity = 0.82; b.water = std::move(w); }
  { GroundLayer l; l.name = "peat"; l.ramp = std::array<std::string, 4>{"#20180f", "#2c2216", "#3a2e1e", "#483a26"}; l.pattern = "noise"; GroundShell s; s.kind = "mounds"; s.scale = 3.0; s.height = 0.5; s.give = 0.0; l.shell = std::move(s); b.ground.push_back(std::move(l)); }
  { GroundLayer l; l.name = "moss"; l.ramp = std::array<std::string, 4>{"#2a4a26", "#3a6030", "#4c7a38", "#609044"}; l.pattern = "noise"; GroundRule w; w.shore = Range{0.04, 9.0}; w.patches = Range{4.0, 0.7}; l.when = w; GroundShell s; s.kind = "moss"; s.scale = 6.0; s.give = 0.2; l.shell = std::move(s); b.ground.push_back(std::move(l)); }
  { GroundLayer l; l.name = "sedges"; l.ramp = std::array<std::string, 4>{"#23452a", "#2f5832", "#3c6a38", "#4c7c40"}; l.pattern = "tufts"; GroundRule w; w.shore = Range{0.15, 9.0}; l.when = w; GroundShell s; s.kind = "fuzz"; s.scale = 20.0; s.height = 0.8; l.shell = std::move(s); b.ground.push_back(std::move(l)); }
  b.depth = 0.14;
  { PlantRule p; p.kind = "cattail"; p.per100 = 22.0; p.size = Range{1.2, 1.9}; p.stand = 6.0; p.water = "shore"; b.plants.push_back(std::move(p)); }
  { PlantRule p; p.kind = "reed"; p.per100 = 11.0; p.size = Range{1.3, 2.1}; p.stand = 5.0; p.water = "shore"; b.plants.push_back(std::move(p)); }
  { PlantRule p; p.kind = "sedge"; p.per100 = 13.0; p.size = Range{0.5, 0.9}; p.water = "shore"; b.plants.push_back(std::move(p)); }
  { PlantRule p; p.kind = "palmetto"; p.per100 = 5.0; p.size = Range{0.9, 1.5}; p.stand = 7.0; b.plants.push_back(std::move(p)); }
  { PlantRule p; p.kind = "water-lily"; p.per100 = 9.0; p.size = Range{0.7, 1.1}; p.stand = 6.0; p.blooms = Names{"#f4f0e4", "#f2b6c8"}; p.water = "float"; b.plants.push_back(std::move(p)); }
  { PlantRule p; p.kind = "lily-pad"; p.per100 = 18.0; p.size = Range{0.6, 1.0}; p.stand = 6.0; p.water = "float"; b.plants.push_back(std::move(p)); }
  { PlantRule p; p.kind = "horsetail"; p.per100 = 8.0; p.size = Range{0.4, 0.8}; p.water = "shore"; b.plants.push_back(std::move(p)); }
  { PlantRule p; p.kind = "pitcher-plant"; p.per100 = 3.0; p.size = Range{0.3, 0.5}; p.on = Names{"moss"}; p.blooms = Names{"#8a3a46", "#a8bf5a"}; b.plants.push_back(std::move(p)); }
  { PlantRule p; p.kind = "mossy-log"; p.per100 = 0.8; p.size = Range{0.5, 0.7}; p.wide = 1.1; p.tints = Names{"#4a7a44", "#5a8a48", "#3e6a42"}; b.plants.push_back(std::move(p)); }
  { PlantRule p; p.kind = "spanish-moss"; p.per100 = 8.0; p.size = Range{1.2, 2.3}; p.hangFrom = 3.8; b.plants.push_back(std::move(p)); }
  { PlantRule p; p.kind = "bolete"; p.per100 = 3.0; p.size = Range{0.14, 0.25}; p.blooms = Names{"#a8743a"}; b.plants.push_back(std::move(p)); }
  { PlantRule p; p.kind = "stump"; p.per100 = 0.6; p.size = Range{0.4, 0.9}; p.tints = Names{"#4a7a44", "#5a8a48", "#3e6a42"}; p.water = "shore"; b.plants.push_back(std::move(p)); }
  b.trees.emplace();
  { TreeRule r; r.species = "willow"; r.per100 = 0.9; r.on = Names{"moss", "sedges"}; b.trees->push_back(std::move(r)); }
  b.light.sun = "#efe6b8"; b.light.power = 1.7; b.light.sky = "#b8c6a8"; b.light.earth = "#2a2a1c"; b.light.fog = "#a4ae88"; b.light.haze = Range{8.0, 50.0};
  b.wind = 0.08;
  out.push_back(std::move(b));
}
void biome_4(std::vector<BiomeSpec>& out) {
  BiomeSpec b;
  b.id = "bog"; b.label = "Peat bog"; b.temperature = 7.0; b.rain = 1100.0;
  b.relief.kind = "hummocks"; b.relief.amp = 0.9; b.relief.scale = 9.0;
  { BiomeWater w; w.level = -0.08; w.color = "#2e2a1c"; w.clarity = 0.9; b.water = std::move(w); }
  { GroundLayer l; l.name = "peat"; l.ramp = std::array<std::string, 4>{"#20180f", "#2c2216", "#3a2e1e", "#483a26"}; l.pattern = "noise"; b.ground.push_back(std::move(l)); }
  { GroundLayer l; l.name = "sphagnum"; l.ramp = std::array<std::string, 4>{"#6a7a2a", "#8a8e32", "#a89a3a", "#c0a84a"}; l.pattern = "noise"; GroundRule w; w.shore = Range{0.02, 9.0}; l.when = w; GroundShell s; s.kind = "moss"; s.scale = 9.0; s.give = 0.15; l.shell = std::move(s); b.ground.push_back(std::move(l)); }
  { GroundLayer l; l.name = "heath"; l.ramp = std::array<std::string, 4>{"#4a3a3e", "#5e4648", "#6e5650", "#80685a"}; l.pattern = "tufts"; GroundRule w; w.shore = Range{0.28, 9.0}; l.when = w; GroundShell s; s.kind = "fuzz"; s.scale = 18.0; s.height = 0.8; l.shell = std::move(s); b.ground.push_back(std::move(l)); }
  b.depth = 0.14;
  { PlantRule p; p.kind = "sphagnum"; p.per100 = 8.0; p.size = Range{0.25, 0.5}; p.wide = 1.5; p.tints = Names{"#8a8e32", "#a8863a", "#a85a3a"}; b.plants.push_back(std::move(p)); }
  { PlantRule p; p.kind = "sedge"; p.per100 = 18.0; p.size = Range{0.4, 0.7}; p.tints = Names{"#b9a658", "#c9b76a", "#a8964e"}; p.water = "shore"; b.plants.push_back(std::move(p)); }
  { PlantRule p; p.kind = "heather"; p.per100 = 9.0; p.size = Range{0.3, 0.5}; p.stand = 5.0; p.on = Names{"heath"}; p.tints = Names{"#5e7a4c", "#6e8452", "#4e6a48"}; p.blooms = Names{"#a85a9a", "#c47ab0"}; b.plants.push_back(std::move(p)); }
  { PlantRule p; p.kind = "pitcher-plant"; p.per100 = 2.5; p.size = Range{0.2, 0.35}; p.on = Names{"sphagnum"}; p.blooms = Names{"#8a3a46"}; b.plants.push_back(std::move(p)); }
  { PlantRule p; p.kind = "cattail"; p.per100 = 3.0; p.size = Range{0.9, 1.3}; p.stand = 4.0; p.water = "shore"; b.plants.push_back(std::move(p)); }
  b.light.sun = "#f4e8d0"; b.light.power = 1.6; b.light.sky = "#c0c8c8"; b.light.earth = "#3a3428"; b.light.fog = "#b8bcb4"; b.light.haze = Range{14.0, 74.0};
  b.wind = 0.35;
  out.push_back(std::move(b));
}
void biome_5(std::vector<BiomeSpec>& out) {
  BiomeSpec b;
  b.id = "marsh"; b.label = "Salt marsh"; b.temperature = 13.0; b.rain = 900.0;
  b.relief.kind = "hummocks"; b.relief.amp = 0.7; b.relief.scale = 16.0;
  { BiomeWater w; w.level = 0.0; w.color = "#5a7a7e"; w.clarity = 0.6; b.water = std::move(w); }
  { GroundLayer l; l.name = "mud"; l.ramp = std::array<std::string, 4>{"#2e261c", "#3e3324", "#4e422e", "#5e5038"}; l.pattern = "noise"; GroundShell s; s.kind = "cracks"; s.scale = 2.2; s.height = 0.3; s.give = 0.0; l.shell = std::move(s); b.ground.push_back(std::move(l)); }
  { GroundLayer l; l.name = "cordgrass"; l.ramp = std::array<std::string, 4>{"#8a7a44", "#a08e50", "#b6a35e", "#c9b76e"}; l.pattern = "tufts"; GroundRule w; w.shore = Range{0.03, 9.0}; l.when = w; GroundShell s; s.kind = "fuzz"; s.scale = 20.0; l.shell = std::move(s); b.ground.push_back(std::move(l)); }
  { PlantRule p; p.kind = "reed"; p.per100 = 30.0; p.size = Range{1.2, 1.9}; p.stand = 8.0; p.tints = Names{"#b9a658", "#c9b76a", "#a8964e"}; p.water = "shore"; b.plants.push_back(std::move(p)); }
  { PlantRule p; p.kind = "sedge"; p.per100 = 34.0; p.size = Range{0.5, 0.9}; p.tints = Names{"#b9a658", "#c9b76a", "#a8964e"}; p.water = "shore"; b.plants.push_back(std::move(p)); }
  { PlantRule p; p.kind = "saltbush"; p.per100 = 3.0; p.size = Range{0.4, 0.7}; p.tints = Names{"#8d9c7c", "#9aa78a", "#7c8a70"}; b.plants.push_back(std::move(p)); }
  { PlantRule p; p.kind = "driftwood"; p.per100 = 0.4; p.size = Range{0.2, 0.28}; b.plants.push_back(std::move(p)); }
  b.light.sun = "#fff2d8"; b.light.power = 2.8; b.light.sky = "#d8e6ee"; b.light.earth = "#6e6a5c"; b.light.fog = "#d8e0dc"; b.light.haze = Range{24.0, 100.0};
  b.wind = 0.5;
  out.push_back(std::move(b));
}
void biome_6(std::vector<BiomeSpec>& out) {
  BiomeSpec b;
  b.id = "deciduous"; b.label = "Temperate forest"; b.temperature = 11.0; b.rain = 1000.0;
  b.relief.kind = "hills"; b.relief.amp = 3.0; b.relief.scale = 24.0;
  { GroundLayer l; l.name = "soil"; l.ramp = std::array<std::string, 4>{"#2e2218", "#3e2e20", "#4e3c2c", "#604a36"}; l.pattern = "speckle"; b.ground.push_back(std::move(l)); }
  { GroundLayer l; l.name = "litter"; l.ramp = std::array<std::string, 4>{"#4a3220", "#6a4628", "#8a5c30", "#a8743a"}; l.pattern = "noise"; GroundRule w; w.patches = Range{9.0, 0.75}; l.when = w; GroundShell s; s.kind = "litter"; s.scale = 8.0; s.height = 0.7; s.give = 0.3; l.shell = std::move(s); b.ground.push_back(std::move(l)); }
  { GroundLayer l; l.name = "moss"; l.ramp = std::array<std::string, 4>{"#2a4a26", "#3a6030", "#4c7a38", "#609044"}; l.pattern = "noise"; GroundRule w; w.patches = Range{4.0, 0.2}; l.when = w; GroundShell s; s.kind = "moss"; s.scale = 6.0; s.give = 0.2; l.shell = std::move(s); b.ground.push_back(std::move(l)); }
  b.depth = 0.15;
  { PlantRule p; p.kind = "fern"; p.per100 = 10.0; p.size = Range{0.5, 1.0}; p.stand = 6.0; p.tints = Names{"#5f8f3e", "#74a548", "#4f7f3a"}; b.plants.push_back(std::move(p)); }
  { PlantRule p; p.kind = "bluebell"; p.per100 = 28.0; p.size = Range{0.25, 0.38}; p.stand = 7.0; p.blooms = Names{"#5a5ad8"}; b.plants.push_back(std::move(p)); }
  { PlantRule p; p.kind = "holly"; p.per100 = 1.5; p.size = Range{1.2, 2.2}; p.tints = Names{"#2f6a34", "#3a7a3c", "#28583a"}; b.plants.push_back(std::move(p)); }
  { PlantRule p; p.kind = "rhododendron"; p.per100 = 1.0; p.size = Range{1.5, 2.4}; p.tints = Names{"#2f6a34", "#3a7a3c", "#28583a"}; p.blooms = Names{"#c85aa0"}; b.plants.push_back(std::move(p)); }
  { PlantRule p; p.kind = "bramble"; p.per100 = 2.0; p.size = Range{0.7, 1.1}; p.stand = 5.0; b.plants.push_back(std::move(p)); }
  { PlantRule p; p.kind = "mossy-log"; p.per100 = 0.6; p.size = Range{0.5, 0.7}; b.plants.push_back(std::move(p)); }
  { PlantRule p; p.kind = "stump"; p.per100 = 0.5; p.size = Range{0.4, 0.7}; p.tints = Names{"#2f6a34", "#3a7a3c", "#28583a"}; b.plants.push_back(std::move(p)); }
  { PlantRule p; p.kind = "toadstool"; p.per100 = 3.0; p.size = Range{0.14, 0.26}; p.blooms = Names{"#c8342a"}; b.plants.push_back(std::move(p)); }
  { PlantRule p; p.kind = "bolete"; p.per100 = 3.0; p.size = Range{0.14, 0.24}; p.blooms = Names{"#8a5a30"}; b.plants.push_back(std::move(p)); }
  { PlantRule p; p.kind = "ivy-curtain"; p.per100 = 2.0; p.size = Range{1.2, 2.2}; p.hangFrom = 3.0; p.tints = Names{"#2f6a34", "#3a7a3c", "#28583a"}; b.plants.push_back(std::move(p)); }
  { PlantRule p; p.kind = "mossy-boulder"; p.per100 = 0.7; p.size = Range{0.5, 1.0}; p.tints = Names{"#2f6a34", "#3a7a3c", "#28583a"}; b.plants.push_back(std::move(p)); }
  { BiomeVines v; v.per100 = 0.7; v.on = "mossy-boulder"; v.tint = "#2f6a34"; b.vines = std::move(v); }
  b.trees.emplace();
  { TreeRule r; r.species = "oak"; r.per100 = 0.8; b.trees->push_back(std::move(r)); }
  { TreeRule r; r.species = "maple"; r.per100 = 0.5; b.trees->push_back(std::move(r)); }
  { TreeRule r; r.species = "birch"; r.per100 = 0.3; b.trees->push_back(std::move(r)); }
  b.light.sun = "#fff0c8"; b.light.power = 2.3; b.light.sky = "#dbe9ff"; b.light.earth = "#6e6a5c"; b.light.fog = "#c0d2c0"; b.light.haze = Range{12.0, 76.0};
  b.wind = 0.25;
  out.push_back(std::move(b));
}
void biome_7(std::vector<BiomeSpec>& out) {
  BiomeSpec b;
  b.id = "temperate-rainforest"; b.label = "Temperate rainforest"; b.temperature = 9.0; b.rain = 2800.0;
  b.relief.kind = "hills"; b.relief.amp = 4.0; b.relief.scale = 22.0;
  { GroundLayer l; l.name = "soil"; l.ramp = std::array<std::string, 4>{"#2e2218", "#3e2e20", "#4e3c2c", "#604a36"}; l.pattern = "speckle"; b.ground.push_back(std::move(l)); }
  { GroundLayer l; l.name = "moss"; l.ramp = std::array<std::string, 4>{"#2a4a26", "#3a6030", "#4c7a38", "#609044"}; l.pattern = "noise"; GroundRule w; w.patches = Range{7.0, 0.85}; l.when = w; GroundShell s; s.kind = "moss"; s.scale = 4.5; s.give = 0.15; l.shell = std::move(s); b.ground.push_back(std::move(l)); }
  b.depth = 0.18;
  { PlantRule p; p.kind = "fern"; p.per100 = 34.0; p.size = Range{0.7, 1.5}; p.tints = Names{"#2f6a34", "#3a7a3c", "#28583a"}; b.plants.push_back(std::move(p)); }
  { PlantRule p; p.kind = "mossy-log"; p.per100 = 1.2; p.size = Range{0.6, 0.9}; b.plants.push_back(std::move(p)); }
  { PlantRule p; p.kind = "stump"; p.per100 = 1.0; p.size = Range{0.6, 1.2}; p.tints = Names{"#2f6a34", "#3a7a3c", "#28583a"}; b.plants.push_back(std::move(p)); }
  { PlantRule p; p.kind = "mossy-boulder"; p.per100 = 1.2; p.size = Range{0.6, 1.4}; p.tints = Names{"#2f6a34", "#3a7a3c", "#28583a"}; b.plants.push_back(std::move(p)); }
  { PlantRule p; p.kind = "bolete"; p.per100 = 4.0; p.size = Range{0.14, 0.26}; p.blooms = Names{"#b8884a"}; b.plants.push_back(std::move(p)); }
  { PlantRule p; p.kind = "spanish-moss"; p.per100 = 7.0; p.size = Range{1.0, 2.0}; p.hangFrom = 3.6; p.tints = Names{"#5f8f3e", "#74a548", "#4f7f3a"}; b.plants.push_back(std::move(p)); }
  b.trees.emplace();
  { TreeRule r; r.species = "redwood"; r.per100 = 0.6; b.trees->push_back(std::move(r)); }
  { TreeRule r; r.species = "spruce"; r.per100 = 0.5; b.trees->push_back(std::move(r)); }
  b.light.sun = "#e8ecd0"; b.light.power = 1.6; b.light.sky = "#b8cbb8"; b.light.earth = "#26301e"; b.light.fog = "#a8bca8"; b.light.haze = Range{8.0, 56.0};
  b.wind = 0.12;
  out.push_back(std::move(b));
}
void biome_8(std::vector<BiomeSpec>& out) {
  BiomeSpec b;
  b.id = "taiga"; b.label = "Boreal taiga"; b.temperature = -2.0; b.rain = 500.0;
  b.relief.kind = "hills"; b.relief.amp = 3.0; b.relief.scale = 26.0;
  { GroundLayer l; l.name = "needles"; l.ramp = std::array<std::string, 4>{"#3a2c22", "#4e3c2c", "#5e4a36", "#705840"}; l.pattern = "speckle"; GroundShell s; s.kind = "litter"; s.scale = 14.0; s.height = 0.4; s.give = 0.2; l.shell = std::move(s); b.ground.push_back(std::move(l)); }
  { GroundLayer l; l.name = "moss"; l.ramp = std::array<std::string, 4>{"#3e5a34", "#4e6e3c", "#628044", "#76904e"}; l.pattern = "noise"; GroundRule w; w.patches = Range{6.0, 0.55}; l.when = w; GroundShell s; s.kind = "moss"; s.scale = 6.0; s.give = 0.2; l.shell = std::move(s); b.ground.push_back(std::move(l)); }
  { GroundLayer l; l.name = "snow"; l.ramp = std::array<std::string, 4>{"#d6e2ec", "#e4ecf3", "#f0f5f9", "#fbfdff"}; l.pattern = "noise"; GroundRule w; w.patches = Range{10.0, 0.18}; l.when = w; GroundShell s; s.kind = "mounds"; s.scale = 1.6; s.height = 0.16; s.give = 0.6; l.shell = std::move(s); b.ground.push_back(std::move(l)); }
  { PlantRule p; p.kind = "blueberry"; p.per100 = 10.0; p.size = Range{0.3, 0.5}; p.stand = 6.0; p.tints = Names{"#5e7a4c", "#6e8452", "#4e6a48"}; b.plants.push_back(std::move(p)); }
  { PlantRule p; p.kind = "fern"; p.per100 = 4.0; p.size = Range{0.4, 0.7}; p.tints = Names{"#5e7a4c", "#6e8452", "#4e6a48"}; b.plants.push_back(std::move(p)); }
  { PlantRule p; p.kind = "juniper"; p.per100 = 2.0; p.size = Range{0.4, 0.9}; p.tints = Names{"#2f6a34", "#3a7a3c", "#28583a"}; b.plants.push_back(std::move(p)); }
  { PlantRule p; p.kind = "mossy-boulder"; p.per100 = 0.8; p.size = Range{0.5, 1.1}; p.tints = Names{"#5e7a4c", "#6e8452", "#4e6a48"}; b.plants.push_back(std::move(p)); }
  { PlantRule p; p.kind = "mossy-log"; p.per100 = 0.6; p.size = Range{0.4, 0.6}; b.plants.push_back(std::move(p)); }
  b.trees.emplace();
  { TreeRule r; r.species = "spruce"; r.per100 = 1.1; b.trees->push_back(std::move(r)); }
  { TreeRule r; r.species = "pine"; r.per100 = 0.6; b.trees->push_back(std::move(r)); }
  { TreeRule r; r.species = "birch"; r.per100 = 0.2; b.trees->push_back(std::move(r)); }
  b.light.sun = "#fff0d4"; b.light.power = 2.2; b.light.sky = "#d0dceb"; b.light.earth = "#6e6a5c"; b.light.fog = "#ccd8e2"; b.light.haze = Range{16.0, 84.0};
  b.wind = 0.3;
  out.push_back(std::move(b));
}
void biome_9(std::vector<BiomeSpec>& out) {
  BiomeSpec b;
  b.id = "tundra"; b.label = "Arctic tundra"; b.temperature = -10.0; b.rain = 220.0;
  b.relief.kind = "hummocks"; b.relief.amp = 1.4; b.relief.scale = 15.0;
  { GroundLayer l; l.name = "gravel"; l.ramp = std::array<std::string, 4>{"#55524e", "#6c6965", "#84807b", "#9c9892"}; l.pattern = "speckle"; GroundShell s; s.kind = "pebbles"; s.scale = 8.0; s.give = 0.0; l.shell = std::move(s); b.ground.push_back(std::move(l)); }
  { GroundLayer l; l.name = "lichen"; l.ramp = std::array<std::string, 4>{"#6a7056", "#808668", "#969c78", "#b0b48c"}; l.pattern = "noise"; GroundRule w; w.patches = Range{7.0, 0.62}; l.when = w; GroundShell s; s.kind = "moss"; s.scale = 8.0; s.height = 0.7; s.give = 0.05; l.shell = std::move(s); b.ground.push_back(std::move(l)); }
  { GroundLayer l; l.name = "sedge"; l.ramp = std::array<std::string, 4>{"#6a6238", "#807844", "#968c50", "#aaa05c"}; l.pattern = "tufts"; GroundRule w; w.patches = Range{5.0, 0.28}; l.when = w; GroundShell s; s.kind = "fuzz"; s.scale = 16.0; s.height = 0.75; l.shell = std::move(s); b.ground.push_back(std::move(l)); }
  { GroundLayer l; l.name = "snow"; l.ramp = std::array<std::string, 4>{"#d6e2ec", "#e4ecf3", "#f0f5f9", "#fbfdff"}; l.pattern = "noise"; GroundRule w; w.patches = Range{8.0, 0.13}; l.when = w; GroundShell s; s.kind = "mounds"; s.scale = 1.4; s.height = 0.16; s.give = 0.5; l.shell = std::move(s); b.ground.push_back(std::move(l)); }
  b.depth = 0.1;
  { PlantRule p; p.kind = "dwarf-willow"; p.per100 = 7.0; p.size = Range{0.15, 0.3}; p.stand = 6.0; p.tints = Names{"#5e7a4c", "#6e8452", "#4e6a48"}; b.plants.push_back(std::move(p)); }
  { PlantRule p; p.kind = "sedge"; p.per100 = 15.0; p.size = Range{0.2, 0.35}; p.on = Names{"sedge", "lichen"}; p.tints = Names{"#b9a658", "#c9b76a", "#a8964e"}; b.plants.push_back(std::move(p)); }
  { PlantRule p; p.kind = "gentian"; p.per100 = 3.0; p.size = Range{0.1, 0.16}; p.stand = 4.0; p.blooms = Names{"#4a5ad8"}; b.plants.push_back(std::move(p)); }
  { PlantRule p; p.kind = "edelweiss"; p.per100 = 3.0; p.size = Range{0.08, 0.14}; p.tints = Names{"#8d9c7c", "#9aa78a", "#7c8a70"}; p.blooms = Names{"#f4f0e4"}; b.plants.push_back(std::move(p)); }
  { PlantRule p; p.kind = "boulder"; p.per100 = 1.2; p.size = Range{0.3, 1.0}; b.plants.push_back(std::move(p)); }
  { PlantRule p; p.kind = "scree"; p.per100 = 0.5; p.size = Range{0.2, 0.4}; p.wide = 1.2; b.plants.push_back(std::move(p)); }
  b.light.sun = "#fff4e0"; b.light.power = 2.4; b.light.sky = "#d8e4f0"; b.light.earth = "#6e6a5c"; b.light.fog = "#dde6ee"; b.light.haze = Range{26.0, 120.0};
  b.wind = 0.6;
  out.push_back(std::move(b));
}
void biome_10(std::vector<BiomeSpec>& out) {
  BiomeSpec b;
  b.id = "meadow"; b.label = "Alpine meadow"; b.temperature = 3.0; b.rain = 1100.0;
  b.relief.kind = "hills"; b.relief.amp = 6.0; b.relief.scale = 30.0;
  { GroundLayer l; l.name = "turf"; l.ramp = std::array<std::string, 4>{"#3e6a2e", "#4f7f36", "#62933e", "#78a84a"}; l.pattern = "tufts"; GroundShell s; s.kind = "fuzz"; s.scale = 26.0; l.shell = std::move(s); b.ground.push_back(std::move(l)); }
  { GroundLayer l; l.name = "rock"; l.ramp = std::array<std::string, 4>{"#55524e", "#6c6965", "#84807b", "#9c9892"}; l.pattern = "cobble"; GroundRule w; w.slope = Range{0.62, 9.0}; l.when = w; GroundShell s; s.kind = "strata"; s.scale = 3.0; s.height = 0.7; s.give = 0.0; l.shell = std::move(s); b.ground.push_back(std::move(l)); }
  { PlantRule p; p.kind = "gentian"; p.per100 = 16.0; p.size = Range{0.12, 0.2}; p.stand = 6.0; p.blooms = Names{"#3a4ad8"}; b.plants.push_back(std::move(p)); }
  { PlantRule p; p.kind = "edelweiss"; p.per100 = 6.0; p.size = Range{0.1, 0.16}; p.on = Names{"rock", "turf"}; p.tints = Names{"#8d9c7c", "#9aa78a", "#7c8a70"}; b.plants.push_back(std::move(p)); }
  { PlantRule p; p.kind = "crocus"; p.per100 = 12.0; p.size = Range{0.12, 0.18}; p.stand = 5.0; p.blooms = Names{"#a07ae0", "#f4f0e4"}; b.plants.push_back(std::move(p)); }
  { PlantRule p; p.kind = "lupin"; p.per100 = 6.0; p.size = Range{0.5, 0.8}; p.stand = 5.0; p.blooms = Names{"#5a5ae0", "#c868b8"}; b.plants.push_back(std::move(p)); }
  { PlantRule p; p.kind = "bunchgrass"; p.per100 = 18.0; p.size = Range{0.3, 0.55}; p.tints = Names{"#5f8f3e", "#74a548", "#4f7f3a"}; b.plants.push_back(std::move(p)); }
  { PlantRule p; p.kind = "juniper"; p.per100 = 1.0; p.size = Range{0.3, 0.6}; p.tints = Names{"#2f6a34", "#3a7a3c", "#28583a"}; b.plants.push_back(std::move(p)); }
  { PlantRule p; p.kind = "boulder"; p.per100 = 0.8; p.size = Range{0.4, 1.1}; b.plants.push_back(std::move(p)); }
  { BiomeCover c; c.kinds.emplace_back("grass", 7.0); c.kinds.emplace_back("tall-grass", 2.0); c.kinds.emplace_back("clover", 2.0); c.kinds.emplace_back("wildflower", 1.0); c.kinds.emplace_back("daisy", 1.0); c.per1 = 3.0; c.on = Names{"turf"}; c.size = Range{0.2, 0.36}; c.tints = Names{"#5f8f3e", "#74a548", "#4f7f3a"}; c.blooms = Names{"#f4f0e4", "#f2b6c8", "#b7a6f0", "#f5c84c", "#ef8a6a"}; b.cover = std::move(c); }
  b.trees.emplace();
  { TreeRule r; r.species = "spruce"; r.per100 = 0.1; b.trees->push_back(std::move(r)); }
  b.light.sun = "#fff6e4"; b.light.power = 3.2; b.light.sky = "#c8def8"; b.light.earth = "#6e6a5c"; b.light.fog = "#d4e4f2"; b.light.haze = Range{30.0, 140.0};
  b.wind = 0.45;
  out.push_back(std::move(b));
}
void biome_11(std::vector<BiomeSpec>& out) {
  BiomeSpec b;
  b.id = "mountains"; b.label = "High mountains"; b.temperature = -4.0; b.rain = 1300.0;
  b.relief.kind = "ridges"; b.relief.amp = 16.0; b.relief.scale = 34.0;
  { GroundLayer l; l.name = "scree"; l.ramp = std::array<std::string, 4>{"#55524e", "#6c6965", "#84807b", "#9c9892"}; l.pattern = "speckle"; GroundShell s; s.kind = "pebbles"; s.scale = 4.0; s.give = 0.0; l.shell = std::move(s); b.ground.push_back(std::move(l)); }
  { GroundLayer l; l.name = "turf"; l.ramp = std::array<std::string, 4>{"#23452a", "#2f5832", "#3c6a38", "#4c7c40"}; l.pattern = "tufts"; GroundRule w; w.height = Range{-9.0, 3.5}; w.slope = Range{0.0, 0.9}; l.when = w; GroundShell s; s.kind = "fuzz"; s.scale = 22.0; l.shell = std::move(s); b.ground.push_back(std::move(l)); }
  { GroundLayer l; l.name = "cliff"; l.ramp = std::array<std::string, 4>{"#2a282c", "#37353a", "#47454a", "#59565c"}; l.pattern = "stripes"; GroundRule w; w.slope = Range{1.0, 99.0}; l.when = w; GroundShell s; s.kind = "strata"; s.scale = 1.6; s.give = 0.0; l.shell = std::move(s); b.ground.push_back(std::move(l)); }
  { GroundLayer l; l.name = "snow"; l.ramp = std::array<std::string, 4>{"#d6e2ec", "#e4ecf3", "#f0f5f9", "#fbfdff"}; l.pattern = "noise"; GroundRule w; w.height = Range{6.0, 99.0}; w.slope = Range{0.0, 1.5}; l.when = w; GroundShell s; s.kind = "mounds"; s.scale = 1.0; s.height = 0.16; s.give = 0.4; l.shell = std::move(s); b.ground.push_back(std::move(l)); }
  b.depth = 0.2;
  { PlantRule p; p.kind = "scree"; p.per100 = 2.0; p.size = Range{0.3, 0.7}; p.wide = 1.3; p.slope = 1.2; p.on = Names{"scree"}; b.plants.push_back(std::move(p)); }
  { PlantRule p; p.kind = "boulder"; p.per100 = 1.2; p.size = Range{0.5, 1.8}; p.slope = 1.2; b.plants.push_back(std::move(p)); }
  { PlantRule p; p.kind = "bunchgrass"; p.per100 = 12.0; p.size = Range{0.25, 0.5}; p.on = Names{"turf"}; p.tints = Names{"#5e7a4c", "#6e8452", "#4e6a48"}; b.plants.push_back(std::move(p)); }
  { PlantRule p; p.kind = "juniper"; p.per100 = 2.5; p.size = Range{0.3, 0.7}; p.on = Names{"turf"}; p.tints = Names{"#2f6a34", "#3a7a3c", "#28583a"}; b.plants.push_back(std::move(p)); }
  { PlantRule p; p.kind = "edelweiss"; p.per100 = 4.0; p.size = Range{0.1, 0.16}; p.on = Names{"turf", "scree"}; p.tints = Names{"#8d9c7c", "#9aa78a", "#7c8a70"}; b.plants.push_back(std::move(p)); }
  { PlantRule p; p.kind = "gentian"; p.per100 = 5.0; p.size = Range{0.1, 0.16}; p.stand = 4.0; p.on = Names{"turf"}; p.blooms = Names{"#3a4ad8"}; b.plants.push_back(std::move(p)); }
  b.trees.emplace();
  { TreeRule r; r.species = "pine"; r.per100 = 0.2; r.on = Names{"turf"}; b.trees->push_back(std::move(r)); }
  b.light.sun = "#fff8ec"; b.light.power = 3.4; b.light.sky = "#b8d4f6"; b.light.earth = "#6e6a5c"; b.light.fog = "#d8e6f4"; b.light.haze = Range{40.0, 170.0};
  b.wind = 0.65;
  out.push_back(std::move(b));
}
void biome_12(std::vector<BiomeSpec>& out) {
  BiomeSpec b;
  b.id = "glacier"; b.label = "Ice sheet"; b.temperature = -25.0; b.rain = 150.0;
  b.relief.kind = "crags"; b.relief.amp = 4.0; b.relief.scale = 22.0;
  { GroundLayer l; l.name = "ice"; l.ramp = std::array<std::string, 4>{"#7fb0c8", "#9cc6d8", "#bcdce8", "#dcf0f6"}; l.pattern = "noise"; GroundShell s; s.kind = "cracks"; s.scale = 0.9; s.height = 0.5; s.give = 0.0; l.shell = std::move(s); b.ground.push_back(std::move(l)); }
  { GroundLayer l; l.name = "snow"; l.ramp = std::array<std::string, 4>{"#d6e2ec", "#e4ecf3", "#f0f5f9", "#fbfdff"}; l.pattern = "noise"; GroundRule w; w.slope = Range{0.0, 0.7}; w.patches = Range{10.0, 0.65}; l.when = w; GroundShell s; s.kind = "ripples"; s.scale = 2.2; s.height = 0.08; s.give = 0.1; l.shell = std::move(s); b.ground.push_back(std::move(l)); }
  b.depth = 0.16;
  { PlantRule p; p.kind = "ice-block"; p.per100 = 0.6; p.size = Range{0.4, 1.3}; p.tints = Names{"#a9d3e6"}; b.plants.push_back(std::move(p)); }
  b.light.sun = "#fff8f0"; b.light.power = 3.4; b.light.sky = "#cfe2f8"; b.light.earth = "#a8c0d4"; b.light.fog = "#e4eef6"; b.light.haze = Range{24.0, 120.0};
  b.wind = 0.75;
  out.push_back(std::move(b));
}
void biome_13(std::vector<BiomeSpec>& out) {
  BiomeSpec b;
  b.id = "prairie"; b.label = "Tallgrass prairie"; b.temperature = 11.0; b.rain = 800.0;
  b.relief.kind = "plain"; b.relief.amp = 2.0; b.relief.scale = 34.0;
  { GroundLayer l; l.name = "soil"; l.ramp = std::array<std::string, 4>{"#3a2a20", "#4e3a2a", "#604836", "#725842"}; l.pattern = "speckle"; b.ground.push_back(std::move(l)); }
  { GroundLayer l; l.name = "grass"; l.ramp = std::array<std::string, 4>{"#8a7a44", "#a08e50", "#b6a35e", "#c9b76e"}; l.pattern = "tufts"; GroundRule w; w.patches = Range{7.0, 0.94}; l.when = w; GroundShell s; s.kind = "fuzz"; s.scale = 22.0; l.shell = std::move(s); b.ground.push_back(std::move(l)); }
  { PlantRule p; p.kind = "feathergrass"; p.per100 = 120.0; p.size = Range{0.8, 1.3}; p.tints = Names{"#b9a658", "#c9b76a", "#a8964e"}; b.plants.push_back(std::move(p)); }
  { PlantRule p; p.kind = "wheatgrass"; p.per100 = 70.0; p.size = Range{0.7, 1.1}; p.stand = 8.0; p.tints = Names{"#b9a658", "#c9b76a", "#a8964e"}; b.plants.push_back(std::move(p)); }
  { PlantRule p; p.kind = "coneflower"; p.per100 = 7.0; p.size = Range{0.6, 0.9}; p.stand = 5.0; p.blooms = Names{"#c868a8", "#f0c040"}; b.plants.push_back(std::move(p)); }
  { PlantRule p; p.kind = "sunflower"; p.per100 = 2.5; p.size = Range{1.0, 1.6}; p.stand = 5.0; p.blooms = Names{"#f5c830"}; b.plants.push_back(std::move(p)); }
  { PlantRule p; p.kind = "lupin"; p.per100 = 2.5; p.size = Range{0.5, 0.8}; p.stand = 4.0; p.blooms = Names{"#5a5ae0"}; b.plants.push_back(std::move(p)); }
  { BiomeCover c; c.kinds.emplace_back("grass", 7.0); c.kinds.emplace_back("tall-grass", 3.0); c.kinds.emplace_back("wildflower", 1.0); c.per1 = 2.6; c.on = Names{"grass"}; c.size = Range{0.25, 0.4}; c.tints = Names{"#b9a658", "#c9b76a", "#a8964e"}; c.blooms = Names{"#f4f0e4", "#f2b6c8", "#b7a6f0", "#f5c84c", "#ef8a6a"}; b.cover = std::move(c); }
  b.light.sun = "#fff0c8"; b.light.power = 3.1; b.light.sky = "#dbe9ff"; b.light.earth = "#6e6a5c"; b.light.fog = "#e0dec0"; b.light.haze = Range{30.0, 140.0};
  b.wind = 0.55;
  out.push_back(std::move(b));
}
void biome_14(std::vector<BiomeSpec>& out) {
  BiomeSpec b;
  b.id = "plains"; b.label = "Green plains"; b.temperature = 12.0; b.rain = 650.0;
  b.relief.kind = "plain"; b.relief.amp = 2.4; b.relief.scale = 30.0;
  { GroundLayer l; l.name = "soil"; l.ramp = std::array<std::string, 4>{"#3a2a20", "#4e3a2a", "#604836", "#725842"}; l.pattern = "speckle"; b.ground.push_back(std::move(l)); }
  { GroundLayer l; l.name = "grass"; l.ramp = std::array<std::string, 4>{"#3e6a2e", "#4f7f36", "#62933e", "#78a84a"}; l.pattern = "tufts"; GroundRule w; w.patches = Range{8.0, 0.96}; l.when = w; GroundShell s; s.kind = "fuzz"; s.scale = 26.0; l.shell = std::move(s); b.ground.push_back(std::move(l)); }
  { PlantRule p; p.kind = "bunchgrass"; p.per100 = 24.0; p.size = Range{0.35, 0.65}; p.tints = Names{"#5f8f3e", "#74a548", "#4f7f3a"}; b.plants.push_back(std::move(p)); }
  { PlantRule p; p.kind = "daisy"; p.per100 = 14.0; p.size = Range{0.2, 0.32}; p.stand = 7.0; b.plants.push_back(std::move(p)); }
  { PlantRule p; p.kind = "poppy"; p.per100 = 8.0; p.size = Range{0.3, 0.5}; p.stand = 6.0; p.blooms = Names{"#d8342a"}; b.plants.push_back(std::move(p)); }
  { PlantRule p; p.kind = "dandelion"; p.per100 = 6.0; p.size = Range{0.14, 0.24}; p.blooms = Names{"#f5c830", "#e8e6dc"}; b.plants.push_back(std::move(p)); }
  { PlantRule p; p.kind = "hydrangea"; p.per100 = 0.4; p.size = Range{0.7, 1.1}; p.tints = Names{"#5f8f3e", "#74a548", "#4f7f3a"}; p.blooms = Names{"#8a9ae0"}; b.plants.push_back(std::move(p)); }
  { PlantRule p; p.kind = "boxwood"; p.per100 = 0.5; p.size = Range{0.7, 1.1}; p.tints = Names{"#2f6a34", "#3a7a3c", "#28583a"}; b.plants.push_back(std::move(p)); }
  { PlantRule p; p.kind = "boulder"; p.per100 = 0.2; p.size = Range{0.4, 0.9}; b.plants.push_back(std::move(p)); }
  { BiomeCover c; c.kinds.emplace_back("grass", 8.0); c.kinds.emplace_back("tall-grass", 2.0); c.kinds.emplace_back("clover", 3.0); c.kinds.emplace_back("daisy", 0.8); c.kinds.emplace_back("wildflower", 0.8); c.per1 = 3.0; c.on = Names{"grass"}; c.size = Range{0.2, 0.34}; c.tints = Names{"#5f8f3e", "#74a548", "#4f7f3a"}; c.blooms = Names{"#f4f0e4", "#f2b6c8", "#b7a6f0", "#f5c84c", "#ef8a6a"}; b.cover = std::move(c); }
  b.trees.emplace();
  { TreeRule r; r.species = "oak"; r.per100 = 0.08; b.trees->push_back(std::move(r)); }
  b.light.sun = "#fff2dc"; b.light.power = 3.2; b.light.sky = "#dbe9ff"; b.light.earth = "#6e6a5c"; b.light.fog = "#c6dbe8"; b.light.haze = Range{30.0, 110.0};
  b.wind = 0.4;
  out.push_back(std::move(b));
}
void biome_15(std::vector<BiomeSpec>& out) {
  BiomeSpec b;
  b.id = "steppe"; b.label = "Cold steppe"; b.temperature = 5.0; b.rain = 320.0;
  b.relief.kind = "plain"; b.relief.amp = 3.0; b.relief.scale = 36.0;
  { GroundLayer l; l.name = "soil"; l.ramp = std::array<std::string, 4>{"#6a5c44", "#7c6c50", "#8e7e5c", "#a09068"}; l.pattern = "speckle"; GroundShell s; s.kind = "pebbles"; s.scale = 9.0; s.height = 0.35; s.give = 0.0; l.shell = std::move(s); b.ground.push_back(std::move(l)); }
  { GroundLayer l; l.name = "grass"; l.ramp = std::array<std::string, 4>{"#7c7a50", "#908c5c", "#a3a068", "#b6b276"}; l.pattern = "tufts"; GroundRule w; w.patches = Range{6.0, 0.68}; l.when = w; GroundShell s; s.kind = "fuzz"; s.scale = 18.0; s.height = 0.8; l.shell = std::move(s); b.ground.push_back(std::move(l)); }
  { PlantRule p; p.kind = "feathergrass"; p.per100 = 60.0; p.size = Range{0.4, 0.75}; p.tints = Names{"#a3a068", "#b6b276"}; b.plants.push_back(std::move(p)); }
  { PlantRule p; p.kind = "sagebrush"; p.per100 = 5.0; p.size = Range{0.4, 0.8}; p.tints = Names{"#8d9c7c", "#9aa78a", "#7c8a70"}; b.plants.push_back(std::move(p)); }
  { PlantRule p; p.kind = "tumbleweed"; p.per100 = 0.6; p.size = Range{0.4, 0.7}; p.tints = Names{"#a68f62"}; b.plants.push_back(std::move(p)); }
  { PlantRule p; p.kind = "allium"; p.per100 = 3.0; p.size = Range{0.3, 0.45}; p.stand = 5.0; p.blooms = Names{"#b87ad0"}; b.plants.push_back(std::move(p)); }
  { PlantRule p; p.kind = "boulder"; p.per100 = 0.2; p.size = Range{0.3, 0.8}; b.plants.push_back(std::move(p)); }
  b.light.sun = "#fff0d8"; b.light.power = 3.2; b.light.sky = "#d8e4f0"; b.light.earth = "#6e6a5c"; b.light.fog = "#dcd8c8"; b.light.haze = Range{34.0, 150.0};
  b.wind = 0.65;
  out.push_back(std::move(b));
}
void biome_16(std::vector<BiomeSpec>& out) {
  BiomeSpec b;
  b.id = "savanna"; b.label = "Savanna"; b.temperature = 25.0; b.rain = 800.0;
  b.relief.kind = "plain"; b.relief.amp = 2.4; b.relief.scale = 34.0;
  { GroundLayer l; l.name = "earth"; l.ramp = std::array<std::string, 4>{"#8e4a2a", "#a95c34", "#c07444", "#d48c58"}; l.pattern = "speckle"; GroundShell s; s.kind = "cracks"; s.scale = 2.0; s.height = 0.3; s.give = 0.0; l.shell = std::move(s); b.ground.push_back(std::move(l)); }
  { GroundLayer l; l.name = "grass"; l.ramp = std::array<std::string, 4>{"#8a7a44", "#a08e50", "#b6a35e", "#c9b76e"}; l.pattern = "tufts"; GroundRule w; w.patches = Range{7.0, 0.8}; l.when = w; GroundShell s; s.kind = "fuzz"; s.scale = 18.0; l.shell = std::move(s); b.ground.push_back(std::move(l)); }
  { PlantRule p; p.kind = "tussock"; p.per100 = 70.0; p.size = Range{0.6, 1.2}; p.tints = Names{"#b9a658", "#c9b76a", "#a8964e"}; b.plants.push_back(std::move(p)); }
  { PlantRule p; p.kind = "pampas"; p.per100 = 3.0; p.size = Range{1.2, 1.9}; p.stand = 8.0; p.tints = Names{"#b9a658", "#c9b76a", "#a8964e"}; b.plants.push_back(std::move(p)); }
  { PlantRule p; p.kind = "saltbush"; p.per100 = 1.5; p.size = Range{0.5, 0.9}; p.tints = Names{"#8d9c7c", "#9aa78a", "#7c8a70"}; b.plants.push_back(std::move(p)); }
  { PlantRule p; p.kind = "aloe"; p.per100 = 1.5; p.size = Range{0.5, 0.9}; p.blooms = Names{"#e0542a"}; b.plants.push_back(std::move(p)); }
  { PlantRule p; p.kind = "termite-mound"; p.per100 = 0.25; p.size = Range{1.0, 2.2}; b.plants.push_back(std::move(p)); }
  { PlantRule p; p.kind = "boulder"; p.per100 = 0.3; p.size = Range{0.5, 1.4}; p.tints = Names{"#8d9c7c", "#9aa78a", "#7c8a70"}; b.plants.push_back(std::move(p)); }
  b.trees.emplace();
  { TreeRule r; r.species = "acacia"; r.per100 = 0.18; b.trees->push_back(std::move(r)); }
  { TreeRule r; r.species = "baobab"; r.per100 = 0.04; b.trees->push_back(std::move(r)); }
  b.light.sun = "#ffe8b0"; b.light.power = 3.4; b.light.sky = "#e0e4cc"; b.light.earth = "#6e6a5c"; b.light.fog = "#e8d8b0"; b.light.haze = Range{30.0, 130.0};
  b.wind = 0.4;
  out.push_back(std::move(b));
}
void biome_17(std::vector<BiomeSpec>& out) {
  BiomeSpec b;
  b.id = "chaparral"; b.label = "Mediterranean scrub"; b.temperature = 16.0; b.rain = 450.0;
  b.relief.kind = "hills"; b.relief.amp = 5.0; b.relief.scale = 24.0;
  { GroundLayer l; l.name = "earth"; l.ramp = std::array<std::string, 4>{"#7a5a3a", "#8e6e48", "#a28256", "#b69664"}; l.pattern = "speckle"; GroundShell s; s.kind = "pebbles"; s.scale = 10.0; s.height = 0.4; s.give = 0.0; l.shell = std::move(s); b.ground.push_back(std::move(l)); }
  { GroundLayer l; l.name = "grass"; l.ramp = std::array<std::string, 4>{"#8a7a44", "#a08e50", "#b6a35e", "#c9b76e"}; l.pattern = "tufts"; GroundRule w; w.patches = Range{5.0, 0.45}; l.when = w; GroundShell s; s.kind = "fuzz"; s.scale = 16.0; s.height = 0.7; l.shell = std::move(s); b.ground.push_back(std::move(l)); }
  { GroundLayer l; l.name = "rock"; l.ramp = std::array<std::string, 4>{"#7c7468", "#90887a", "#a49c8c", "#b8b0a0"}; l.pattern = "cobble"; GroundRule w; w.slope = Range{0.8, 99.0}; l.when = w; b.ground.push_back(std::move(l)); }
  { PlantRule p; p.kind = "lavender"; p.per100 = 12.0; p.size = Range{0.35, 0.6}; p.stand = 6.0; p.tints = Names{"#8d9c7c", "#9aa78a", "#7c8a70"}; p.blooms = Names{"#8a6ad8"}; b.plants.push_back(std::move(p)); }
  { PlantRule p; p.kind = "manzanita"; p.per100 = 3.0; p.size = Range{1.0, 1.9}; p.tints = Names{"#5a7a50"}; b.plants.push_back(std::move(p)); }
  { PlantRule p; p.kind = "sagebrush"; p.per100 = 4.0; p.size = Range{0.4, 0.8}; p.tints = Names{"#8d9c7c", "#9aa78a", "#7c8a70"}; b.plants.push_back(std::move(p)); }
  { PlantRule p; p.kind = "oleander"; p.per100 = 1.0; p.size = Range{1.2, 2.0}; p.tints = Names{"#2f6a34", "#3a7a3c", "#28583a"}; p.blooms = Names{"#e87aa0", "#f4f0e4"}; b.plants.push_back(std::move(p)); }
  { PlantRule p; p.kind = "gorse"; p.per100 = 3.0; p.size = Range{0.6, 1.1}; p.stand = 5.0; p.tints = Names{"#2f6a34", "#3a7a3c", "#28583a"}; p.blooms = Names{"#f0c830"}; b.plants.push_back(std::move(p)); }
  { PlantRule p; p.kind = "yucca"; p.per100 = 0.8; p.size = Range{0.8, 1.5}; p.tints = Names{"#8d9c7c", "#9aa78a", "#7c8a70"}; b.plants.push_back(std::move(p)); }
  { PlantRule p; p.kind = "boulder"; p.per100 = 0.8; p.size = Range{0.4, 1.1}; p.tints = Names{"#8d9c7c", "#9aa78a", "#7c8a70"}; b.plants.push_back(std::move(p)); }
  b.trees.emplace();
  { TreeRule r; r.species = "lemon"; r.per100 = 0.05; b.trees->push_back(std::move(r)); }
  { TreeRule r; r.species = "fig"; r.per100 = 0.05; b.trees->push_back(std::move(r)); }
  b.light.sun = "#fff0c0"; b.light.power = 3.4; b.light.sky = "#cfe2f6"; b.light.earth = "#6e6a5c"; b.light.fog = "#e6dfca"; b.light.haze = Range{30.0, 130.0};
  b.wind = 0.4;
  out.push_back(std::move(b));
}
void biome_18(std::vector<BiomeSpec>& out) {
  BiomeSpec b;
  b.id = "fynbos"; b.label = "Fynbos heath"; b.temperature = 16.0; b.rain = 700.0;
  b.relief.kind = "hills"; b.relief.amp = 5.0; b.relief.scale = 26.0;
  { GroundLayer l; l.name = "sand"; l.ramp = std::array<std::string, 4>{"#8a8678", "#a29e8e", "#b8b4a4", "#cecabc"}; l.pattern = "speckle"; GroundShell s; s.kind = "pebbles"; s.scale = 9.0; s.height = 0.3; s.give = 0.0; l.shell = std::move(s); b.ground.push_back(std::move(l)); }
  { GroundLayer l; l.name = "scrub"; l.ramp = std::array<std::string, 4>{"#4c5a3c", "#5e6e46", "#708050", "#82925a"}; l.pattern = "tufts"; GroundRule w; w.patches = Range{6.0, 0.66}; l.when = w; GroundShell s; s.kind = "fuzz"; s.scale = 18.0; l.shell = std::move(s); b.ground.push_back(std::move(l)); }
  { PlantRule p; p.kind = "protea"; p.per100 = 4.0; p.size = Range{0.9, 1.5}; p.stand = 6.0; p.tints = Names{"#8d9c7c", "#9aa78a", "#7c8a70"}; p.blooms = Names{"#d85a80", "#f0a0a8"}; b.plants.push_back(std::move(p)); }
  { PlantRule p; p.kind = "heather"; p.per100 = 26.0; p.size = Range{0.3, 0.55}; p.stand = 6.0; p.tints = Names{"#5e7a4c", "#6e8452", "#4e6a48"}; p.blooms = Names{"#d87aa0", "#f4f0e4"}; b.plants.push_back(std::move(p)); }
  { PlantRule p; p.kind = "tussock"; p.per100 = 16.0; p.size = Range{0.4, 0.7}; p.tints = Names{"#8a9060"}; b.plants.push_back(std::move(p)); }
  { PlantRule p; p.kind = "bird-of-paradise"; p.per100 = 1.2; p.size = Range{0.7, 1.1}; p.blooms = Names{"#f08a30"}; b.plants.push_back(std::move(p)); }
  { PlantRule p; p.kind = "boulder"; p.per100 = 0.6; p.size = Range{0.4, 1.0}; p.tints = Names{"#8d9c7c", "#9aa78a", "#7c8a70"}; b.plants.push_back(std::move(p)); }
  b.light.sun = "#fff4dc"; b.light.power = 3.2; b.light.sky = "#d0e4f4"; b.light.earth = "#6e6a5c"; b.light.fog = "#dde4e0"; b.light.haze = Range{28.0, 120.0};
  b.wind = 0.55;
  out.push_back(std::move(b));
}
void biome_19(std::vector<BiomeSpec>& out) {
  BiomeSpec b;
  b.id = "moor"; b.label = "Heather moor"; b.temperature = 8.0; b.rain = 1200.0;
  b.relief.kind = "hills"; b.relief.amp = 4.0; b.relief.scale = 30.0;
  { GroundLayer l; l.name = "peat"; l.ramp = std::array<std::string, 4>{"#20180f", "#2c2216", "#3a2e1e", "#483a26"}; l.pattern = "noise"; b.ground.push_back(std::move(l)); }
  { GroundLayer l; l.name = "heath"; l.ramp = std::array<std::string, 4>{"#4a3a44", "#5e4650", "#705660", "#84686c"}; l.pattern = "tufts"; GroundRule w; w.patches = Range{8.0, 0.8}; l.when = w; GroundShell s; s.kind = "fuzz"; s.scale = 18.0; s.height = 0.8; l.shell = std::move(s); b.ground.push_back(std::move(l)); }
  { GroundLayer l; l.name = "rock"; l.ramp = std::array<std::string, 4>{"#55524e", "#6c6965", "#84807b", "#9c9892"}; l.pattern = "noise"; GroundRule w; w.slope = Range{0.6, 99.0}; l.when = w; b.ground.push_back(std::move(l)); }
  { PlantRule p; p.kind = "heather"; p.per100 = 60.0; p.size = Range{0.3, 0.55}; p.tints = Names{"#5e7a4c", "#6e8452", "#4e6a48"}; p.blooms = Names{"#a85aa8", "#c47ac0"}; b.plants.push_back(std::move(p)); }
  { PlantRule p; p.kind = "gorse"; p.per100 = 3.0; p.size = Range{0.6, 1.1}; p.stand = 6.0; p.tints = Names{"#2f6a34", "#3a7a3c", "#28583a"}; p.blooms = Names{"#f0c830"}; b.plants.push_back(std::move(p)); }
  { PlantRule p; p.kind = "tussock"; p.per100 = 16.0; p.size = Range{0.4, 0.7}; p.tints = Names{"#b9a658", "#c9b76a", "#a8964e"}; b.plants.push_back(std::move(p)); }
  { PlantRule p; p.kind = "mossy-boulder"; p.per100 = 0.9; p.size = Range{0.5, 1.3}; p.tints = Names{"#5e7a4c", "#6e8452", "#4e6a48"}; b.plants.push_back(std::move(p)); }
  b.light.sun = "#ece6d8"; b.light.power = 1.9; b.light.sky = "#b8c0cc"; b.light.earth = "#3a3430"; b.light.fog = "#b8bec4"; b.light.haze = Range{14.0, 80.0};
  b.wind = 0.7;
  out.push_back(std::move(b));
}
void biome_20(std::vector<BiomeSpec>& out) {
  BiomeSpec b;
  b.id = "desert"; b.label = "Sonoran desert"; b.temperature = 22.0; b.rain = 220.0;
  b.relief.kind = "plain"; b.relief.amp = 3.0; b.relief.scale = 30.0;
  { GroundLayer l; l.name = "sand"; l.ramp = std::array<std::string, 4>{"#a07e56", "#b89668", "#ccae7c", "#dcc290"}; l.pattern = "speckle"; GroundShell s; s.kind = "pebbles"; s.scale = 7.0; s.height = 0.4; s.give = 0.0; l.shell = std::move(s); b.ground.push_back(std::move(l)); }
  { GroundLayer l; l.name = "hardpan"; l.ramp = std::array<std::string, 4>{"#8a6a4a", "#a0805a", "#b4946a", "#c6a87a"}; l.pattern = "noise"; GroundRule w; w.patches = Range{8.0, 0.32}; l.when = w; GroundShell s; s.kind = "cracks"; s.scale = 1.7; s.height = 0.4; s.give = 0.0; l.shell = std::move(s); b.ground.push_back(std::move(l)); }
  { PlantRule p; p.kind = "saguaro"; p.per100 = 1.0; p.size = Range{3.0, 6.0}; p.wide = 1.1; b.plants.push_back(std::move(p)); }
  { PlantRule p; p.kind = "barrel"; p.per100 = 3.0; p.size = Range{0.4, 0.8}; p.blooms = Names{"#f0c040", "#e0542a"}; b.plants.push_back(std::move(p)); }
  { PlantRule p; p.kind = "prickly-pear"; p.per100 = 3.0; p.size = Range{0.7, 1.2}; p.blooms = Names{"#f0c040"}; b.plants.push_back(std::move(p)); }
  { PlantRule p; p.kind = "ocotillo"; p.per100 = 1.5; p.size = Range{2.0, 3.2}; p.tints = Names{"#5f8f3e", "#74a548", "#4f7f3a"}; b.plants.push_back(std::move(p)); }
  { PlantRule p; p.kind = "creosote"; p.per100 = 5.0; p.size = Range{0.8, 1.5}; p.tints = Names{"#6a7a48"}; b.plants.push_back(std::move(p)); }
  { PlantRule p; p.kind = "agave"; p.per100 = 2.0; p.size = Range{0.5, 0.9}; b.plants.push_back(std::move(p)); }
  { PlantRule p; p.kind = "yucca"; p.per100 = 1.0; p.size = Range{1.0, 1.8}; p.tints = Names{"#8d9c7c", "#9aa78a", "#7c8a70"}; b.plants.push_back(std::move(p)); }
  { PlantRule p; p.kind = "sandstone"; p.per100 = 0.6; p.size = Range{0.4, 1.1}; b.plants.push_back(std::move(p)); }
  { PlantRule p; p.kind = "tumbleweed"; p.per100 = 0.8; p.size = Range{0.3, 0.6}; b.plants.push_back(std::move(p)); }
  b.light.sun = "#fff0c8"; b.light.power = 3.8; b.light.sky = "#dfe6ee"; b.light.earth = "#a08a68"; b.light.fog = "#ecdcc0"; b.light.haze = Range{34.0, 150.0};
  b.wind = 0.3;
  out.push_back(std::move(b));
}
void biome_21(std::vector<BiomeSpec>& out) {
  BiomeSpec b;
  b.id = "erg"; b.label = "Sand sea"; b.temperature = 29.0; b.rain = 40.0;
  b.relief.kind = "dunes"; b.relief.amp = 6.0; b.relief.scale = 26.0;
  { GroundLayer l; l.name = "sand"; l.ramp = std::array<std::string, 4>{"#c08a48", "#d6a25c", "#e6b870", "#f2cc88"}; l.pattern = "stripes"; l.scale = 0.6; GroundShell s; s.kind = "ripples"; s.scale = 7.0; s.height = 0.7; s.give = 0.04; l.shell = std::move(s); b.ground.push_back(std::move(l)); }
  { PlantRule p; p.kind = "spinifex"; p.per100 = 0.8; p.size = Range{0.3, 0.6}; p.tints = Names{"#a8a460"}; b.plants.push_back(std::move(p)); }
  { PlantRule p; p.kind = "tumbleweed"; p.per100 = 0.3; p.size = Range{0.3, 0.5}; b.plants.push_back(std::move(p)); }
  b.light.sun = "#ffefc4"; b.light.power = 4.0; b.light.sky = "#eadfca"; b.light.earth = "#c49a60"; b.light.fog = "#f0dcb4"; b.light.haze = Range{30.0, 130.0};
  b.wind = 0.7;
  out.push_back(std::move(b));
}
void biome_22(std::vector<BiomeSpec>& out) {
  BiomeSpec b;
  b.id = "badlands"; b.label = "Red badlands"; b.temperature = 14.0; b.rain = 260.0;
  b.relief.kind = "terraces"; b.relief.amp = 6.0; b.relief.scale = 26.0;
  { GroundLayer l; l.name = "clay"; l.ramp = std::array<std::string, 4>{"#8e4a2a", "#a95c34", "#c07444", "#d48c58"}; l.pattern = "stripes"; GroundShell s; s.kind = "cracks"; s.scale = 1.6; s.height = 0.4; s.give = 0.0; l.shell = std::move(s); b.ground.push_back(std::move(l)); }
  { GroundLayer l; l.name = "cliff"; l.ramp = std::array<std::string, 4>{"#6e3a26", "#8a4a2e", "#a65e3a", "#c07a50"}; l.pattern = "stripes"; l.scale = 1.5; GroundRule w; w.slope = Range{0.7, 99.0}; l.when = w; GroundShell s; s.kind = "strata"; s.scale = 1.8; s.give = 0.0; l.shell = std::move(s); b.ground.push_back(std::move(l)); }
  { PlantRule p; p.kind = "sagebrush"; p.per100 = 4.0; p.size = Range{0.3, 0.7}; p.slope = 0.5; p.tints = Names{"#8d9c7c", "#9aa78a", "#7c8a70"}; b.plants.push_back(std::move(p)); }
  { PlantRule p; p.kind = "yucca"; p.per100 = 0.8; p.size = Range{0.5, 1.1}; p.slope = 0.5; p.tints = Names{"#8d9c7c", "#9aa78a", "#7c8a70"}; b.plants.push_back(std::move(p)); }
  { PlantRule p; p.kind = "sandstone"; p.per100 = 1.5; p.size = Range{0.4, 1.4}; b.plants.push_back(std::move(p)); }
  { PlantRule p; p.kind = "bunchgrass"; p.per100 = 5.0; p.size = Range{0.25, 0.4}; p.slope = 0.5; p.tints = Names{"#b9a658", "#c9b76a", "#a8964e"}; b.plants.push_back(std::move(p)); }
  b.trees.emplace();
  { TreeRule r; r.species = "pine"; r.per100 = 0.03; b.trees->push_back(std::move(r)); }
  b.light.sun = "#ffe8c0"; b.light.power = 3.6; b.light.sky = "#dfe2e6"; b.light.earth = "#8a5a40"; b.light.fog = "#e8cfb0"; b.light.haze = Range{34.0, 140.0};
  b.wind = 0.45;
  out.push_back(std::move(b));
}
void biome_23(std::vector<BiomeSpec>& out) {
  BiomeSpec b;
  b.id = "salt-flat"; b.label = "Salt flat"; b.temperature = 16.0; b.rain = 90.0;
  b.relief.kind = "plain"; b.relief.amp = 0.25; b.relief.scale = 40.0;
  { GroundLayer l; l.name = "salt"; l.ramp = std::array<std::string, 4>{"#c8c4b8", "#dcd8cc", "#ece8dc", "#fbf9f0"}; l.pattern = "noise"; GroundShell s; s.kind = "cracks"; s.scale = 0.8; s.height = 0.7; s.give = 0.0; l.shell = std::move(s); b.ground.push_back(std::move(l)); }
  b.depth = 0.06;
  { PlantRule p; p.kind = "saltbush"; p.per100 = 0.2; p.size = Range{0.2, 0.4}; p.tints = Names{"#8d9c7c", "#9aa78a", "#7c8a70"}; b.plants.push_back(std::move(p)); }
  b.light.sun = "#fff6e4"; b.light.power = 3.8; b.light.sky = "#c8def6"; b.light.earth = "#d8d4c8"; b.light.fog = "#ecf0f2"; b.light.haze = Range{40.0, 170.0};
  b.wind = 0.5;
  out.push_back(std::move(b));
}
void biome_24(std::vector<BiomeSpec>& out) {
  BiomeSpec b;
  b.id = "beach"; b.label = "Tropical beach"; b.temperature = 27.0; b.rain = 1500.0;
  b.relief.kind = "hills"; b.relief.amp = 1.8; b.relief.scale = 24.0;
  { BiomeWater w; w.level = -0.2; w.color = "#3ab4c0"; w.clarity = 0.5; b.water = std::move(w); }
  { GroundLayer l; l.name = "sand"; l.ramp = std::array<std::string, 4>{"#b89a62", "#cfb47c", "#e0c992", "#efdfb0"}; l.pattern = "speckle"; GroundShell s; s.kind = "ripples"; s.scale = 5.0; s.height = 0.4; s.give = 0.03; l.shell = std::move(s); b.ground.push_back(std::move(l)); }
  { GroundLayer l; l.name = "grass"; l.ramp = std::array<std::string, 4>{"#3e6a2e", "#4f7f36", "#62933e", "#78a84a"}; l.pattern = "tufts"; GroundRule w; w.shore = Range{0.7, 9.0}; l.when = w; GroundShell s; s.kind = "fuzz"; s.scale = 18.0; s.height = 0.8; l.shell = std::move(s); b.ground.push_back(std::move(l)); }
  { PlantRule p; p.kind = "marram"; p.per100 = 16.0; p.size = Range{0.5, 0.9}; p.stand = 6.0; p.on = Names{"sand", "grass"}; p.tints = Names{"#8fa058"}; p.water = "dry"; b.plants.push_back(std::move(p)); }
  { PlantRule p; p.kind = "bird-of-paradise"; p.per100 = 1.2; p.size = Range{0.8, 1.3}; p.on = Names{"grass"}; p.blooms = Names{"#f08a30"}; b.plants.push_back(std::move(p)); }
  { PlantRule p; p.kind = "banana"; p.per100 = 1.0; p.size = Range{2.0, 3.0}; p.on = Names{"grass"}; b.plants.push_back(std::move(p)); }
  { PlantRule p; p.kind = "driftwood"; p.per100 = 0.4; p.size = Range{0.2, 0.3}; p.on = Names{"sand"}; b.plants.push_back(std::move(p)); }
  { PlantRule p; p.kind = "boulder"; p.per100 = 0.2; p.size = Range{0.4, 0.9}; p.tints = Names{"#8d9c7c", "#9aa78a", "#7c8a70"}; b.plants.push_back(std::move(p)); }
  b.trees.emplace();
  { TreeRule r; r.species = "palm"; r.per100 = 0.2; r.on = Names{"grass", "sand"}; b.trees->push_back(std::move(r)); }
  b.light.sun = "#fff4cc"; b.light.power = 3.6; b.light.sky = "#bfe6f8"; b.light.earth = "#6e6a5c"; b.light.fog = "#d4eef4"; b.light.haze = Range{34.0, 150.0};
  b.wind = 0.45;
  out.push_back(std::move(b));
}
void biome_25(std::vector<BiomeSpec>& out) {
  BiomeSpec b;
  b.id = "dunes"; b.label = "Coastal dunes"; b.temperature = 13.0; b.rain = 800.0;
  b.relief.kind = "dunes"; b.relief.amp = 3.0; b.relief.scale = 18.0;
  { GroundLayer l; l.name = "sand"; l.ramp = std::array<std::string, 4>{"#b89a62", "#cfb47c", "#e0c992", "#efdfb0"}; l.pattern = "stripes"; l.scale = 0.8; GroundShell s; s.kind = "ripples"; s.scale = 6.0; s.height = 0.6; s.give = 0.04; l.shell = std::move(s); b.ground.push_back(std::move(l)); }
  { PlantRule p; p.kind = "marram"; p.per100 = 42.0; p.size = Range{0.6, 1.0}; p.stand = 7.0; p.tints = Names{"#8fa058", "#a0a86a"}; b.plants.push_back(std::move(p)); }
  { PlantRule p; p.kind = "saltbush"; p.per100 = 1.5; p.size = Range{0.4, 0.7}; p.tints = Names{"#8d9c7c", "#9aa78a", "#7c8a70"}; b.plants.push_back(std::move(p)); }
  { PlantRule p; p.kind = "driftwood"; p.per100 = 0.2; p.size = Range{0.18, 0.26}; b.plants.push_back(std::move(p)); }
  b.light.sun = "#fff2d8"; b.light.power = 3.0; b.light.sky = "#d0e4f0"; b.light.earth = "#6e6a5c"; b.light.fog = "#e0e6e4"; b.light.haze = Range{26.0, 120.0};
  b.wind = 0.7;
  out.push_back(std::move(b));
}
void biome_26(std::vector<BiomeSpec>& out) {
  BiomeSpec b;
  b.id = "volcanic"; b.label = "Volcanic field"; b.temperature = 12.0; b.rain = 1000.0;
  b.relief.kind = "crags"; b.relief.amp = 5.0; b.relief.scale = 20.0;
  { GroundLayer l; l.name = "ash"; l.ramp = std::array<std::string, 4>{"#1e1c1e", "#2a282a", "#383538", "#484448"}; l.pattern = "speckle"; GroundShell s; s.kind = "pebbles"; s.scale = 6.0; s.give = 0.0; l.shell = std::move(s); b.ground.push_back(std::move(l)); }
  { GroundLayer l; l.name = "lava"; l.ramp = std::array<std::string, 4>{"#2a282c", "#37353a", "#47454a", "#59565c"}; l.pattern = "cobble"; GroundRule w; w.patches = Range{7.0, 0.45}; l.when = w; GroundShell s; s.kind = "cracks"; s.scale = 0.9; s.height = 0.8; s.give = 0.0; l.shell = std::move(s); b.ground.push_back(std::move(l)); }
  { GroundLayer l; l.name = "moss"; l.ramp = std::array<std::string, 4>{"#4a5a3a", "#5e7044", "#72844e", "#869858"}; l.pattern = "noise"; GroundRule w; w.patches = Range{5.0, 0.14}; l.when = w; GroundShell s; s.kind = "moss"; s.scale = 6.0; s.give = 0.1; l.shell = std::move(s); b.ground.push_back(std::move(l)); }
  b.depth = 0.18;
  { PlantRule p; p.kind = "basalt"; p.per100 = 1.5; p.size = Range{0.5, 1.5}; b.plants.push_back(std::move(p)); }
  { PlantRule p; p.kind = "fern"; p.per100 = 2.5; p.size = Range{0.3, 0.6}; p.on = Names{"moss"}; p.tints = Names{"#5f8f3e", "#74a548", "#4f7f3a"}; b.plants.push_back(std::move(p)); }
  { PlantRule p; p.kind = "bunchgrass"; p.per100 = 2.0; p.size = Range{0.2, 0.4}; p.on = Names{"moss"}; p.tints = Names{"#b9a658", "#c9b76a", "#a8964e"}; b.plants.push_back(std::move(p)); }
  b.light.sun = "#f8dcc0"; b.light.power = 2.0; b.light.sky = "#a8a8b4"; b.light.earth = "#2a2426"; b.light.fog = "#8e8a8e"; b.light.haze = Range{14.0, 80.0};
  b.wind = 0.35;
  out.push_back(std::move(b));
}
void biome_27(std::vector<BiomeSpec>& out) {
  BiomeSpec b;
  b.id = "karst"; b.label = "Karst limestone"; b.temperature = 18.0; b.rain = 1500.0;
  b.relief.kind = "crags"; b.relief.amp = 8.0; b.relief.scale = 18.0;
  { GroundLayer l; l.name = "limestone"; l.ramp = std::array<std::string, 4>{"#7c7c76", "#92928a", "#a8a8a0", "#c0c0b6"}; l.pattern = "stripes"; GroundShell s; s.kind = "strata"; s.scale = 2.0; s.give = 0.0; l.shell = std::move(s); b.ground.push_back(std::move(l)); }
  { GroundLayer l; l.name = "scrub"; l.ramp = std::array<std::string, 4>{"#3e6a2e", "#4f7f36", "#62933e", "#78a84a"}; l.pattern = "tufts"; GroundRule w; w.slope = Range{0.0, 0.6}; l.when = w; GroundShell s; s.kind = "fuzz"; s.scale = 22.0; l.shell = std::move(s); b.ground.push_back(std::move(l)); }
  b.depth = 0.16;
  { PlantRule p; p.kind = "fern"; p.per100 = 10.0; p.size = Range{0.4, 0.8}; p.on = Names{"scrub"}; p.tints = Names{"#5f8f3e", "#74a548", "#4f7f3a"}; b.plants.push_back(std::move(p)); }
  { PlantRule p; p.kind = "ivy-curtain"; p.per100 = 5.0; p.size = Range{1.0, 2.2}; p.slope = 3.0; p.hangFrom = 2.4; p.on = Names{"limestone"}; p.tints = Names{"#5f8f3e", "#74a548", "#4f7f3a"}; b.plants.push_back(std::move(p)); }
  { PlantRule p; p.kind = "bamboo"; p.per100 = 1.5; p.size = Range{3.0, 5.0}; p.stand = 7.0; p.on = Names{"scrub"}; b.plants.push_back(std::move(p)); }
  { PlantRule p; p.kind = "mossy-boulder"; p.per100 = 1.0; p.size = Range{0.5, 1.3}; p.tints = Names{"#5f8f3e", "#74a548", "#4f7f3a"}; b.plants.push_back(std::move(p)); }
  { PlantRule p; p.kind = "orchid"; p.per100 = 3.0; p.size = Range{0.3, 0.5}; p.on = Names{"scrub"}; p.blooms = Names{"#e87ab0"}; b.plants.push_back(std::move(p)); }
  { BiomeVines v; v.per100 = 1.0; v.on = "mossy-boulder"; v.tint = "#4f7f3a"; v.bloom = "#e8a0c8"; b.vines = std::move(v); }
  b.light.sun = "#f6efd8"; b.light.power = 2.2; b.light.sky = "#c4d4d0"; b.light.earth = "#6e6a5c"; b.light.fog = "#c0d0cc"; b.light.haze = Range{12.0, 74.0};
  b.wind = 0.25;
  out.push_back(std::move(b));
}
void biome_28(std::vector<BiomeSpec>& out) {
  BiomeSpec b;
  b.id = "oasis"; b.label = "Desert oasis"; b.temperature = 27.0; b.rain = 80.0;
  b.relief.kind = "hills"; b.relief.amp = 2.2; b.relief.scale = 26.0;
  { BiomeWater w; w.level = -0.1; w.color = "#2a7a6a"; w.clarity = 0.55; b.water = std::move(w); }
  { GroundLayer l; l.name = "sand"; l.ramp = std::array<std::string, 4>{"#b89a62", "#cfb47c", "#e0c992", "#efdfb0"}; l.pattern = "stripes"; GroundShell s; s.kind = "ripples"; s.scale = 6.0; s.height = 0.5; s.give = 0.04; l.shell = std::move(s); b.ground.push_back(std::move(l)); }
  { GroundLayer l; l.name = "grass"; l.ramp = std::array<std::string, 4>{"#3e6a2e", "#4f7f36", "#62933e", "#78a84a"}; l.pattern = "tufts"; GroundRule w; w.shore = Range{0.0, 0.75}; l.when = w; GroundShell s; s.kind = "fuzz"; s.scale = 22.0; l.shell = std::move(s); b.ground.push_back(std::move(l)); }
  { PlantRule p; p.kind = "papyrus"; p.per100 = 26.0; p.size = Range{1.3, 2.2}; p.stand = 5.0; p.water = "shore"; b.plants.push_back(std::move(p)); }
  { PlantRule p; p.kind = "reed"; p.per100 = 18.0; p.size = Range{1.1, 1.8}; p.stand = 4.0; p.water = "shore"; b.plants.push_back(std::move(p)); }
  { PlantRule p; p.kind = "banana"; p.per100 = 2.0; p.size = Range{2.0, 3.0}; p.on = Names{"grass"}; b.plants.push_back(std::move(p)); }
  { PlantRule p; p.kind = "lily-pad"; p.per100 = 8.0; p.size = Range{0.6, 1.0}; p.stand = 5.0; p.water = "float"; b.plants.push_back(std::move(p)); }
  { PlantRule p; p.kind = "agave"; p.per100 = 0.8; p.size = Range{0.5, 0.8}; p.on = Names{"sand"}; b.plants.push_back(std::move(p)); }
  b.trees.emplace();
  { TreeRule r; r.species = "palm"; r.per100 = 0.5; r.on = Names{"grass"}; b.trees->push_back(std::move(r)); }
  b.light.sun = "#fff0c0"; b.light.power = 3.8; b.light.sky = "#dce6ee"; b.light.earth = "#b49a70"; b.light.fog = "#ecdcc0"; b.light.haze = Range{30.0, 140.0};
  b.wind = 0.3;
  out.push_back(std::move(b));
}
void biome_29(std::vector<BiomeSpec>& out) {
  BiomeSpec b;
  b.id = "bamboo"; b.label = "Bamboo grove"; b.temperature = 15.0; b.rain = 1500.0;
  b.relief.kind = "hills"; b.relief.amp = 2.5; b.relief.scale = 22.0;
  { GroundLayer l; l.name = "litter"; l.ramp = std::array<std::string, 4>{"#7a6a3e", "#8e7c4a", "#a29056", "#b4a262"}; l.pattern = "noise"; GroundShell s; s.kind = "litter"; s.scale = 16.0; s.height = 0.4; s.give = 0.3; l.shell = std::move(s); b.ground.push_back(std::move(l)); }
  { GroundLayer l; l.name = "moss"; l.ramp = std::array<std::string, 4>{"#2a4a26", "#3a6030", "#4c7a38", "#609044"}; l.pattern = "noise"; GroundRule w; w.patches = Range{5.0, 0.3}; l.when = w; GroundShell s; s.kind = "moss"; s.scale = 6.0; s.give = 0.2; l.shell = std::move(s); b.ground.push_back(std::move(l)); }
  { PlantRule p; p.kind = "bamboo"; p.per100 = 13.0; p.size = Range{4.5, 8.0}; p.wide = 1.1; b.plants.push_back(std::move(p)); }
  { PlantRule p; p.kind = "fern"; p.per100 = 7.0; p.size = Range{0.4, 0.8}; p.tints = Names{"#5f8f3e", "#74a548", "#4f7f3a"}; b.plants.push_back(std::move(p)); }
  { PlantRule p; p.kind = "hosta"; p.per100 = 5.0; p.size = Range{0.3, 0.5}; p.stand = 4.0; p.tints = Names{"#2f6a34", "#3a7a3c", "#28583a"}; b.plants.push_back(std::move(p)); }
  { PlantRule p; p.kind = "bolete"; p.per100 = 2.0; p.size = Range{0.1, 0.2}; p.blooms = Names{"#a8743a"}; b.plants.push_back(std::move(p)); }
  { PlantRule p; p.kind = "mossy-boulder"; p.per100 = 0.5; p.size = Range{0.4, 0.9}; p.tints = Names{"#2f6a34", "#3a7a3c", "#28583a"}; b.plants.push_back(std::move(p)); }
  b.light.sun = "#f6f2c8"; b.light.power = 2.2; b.light.sky = "#c8dcb8"; b.light.earth = "#343a22"; b.light.fog = "#b8ceac"; b.light.haze = Range{10.0, 66.0};
  b.wind = 0.3;
  out.push_back(std::move(b));
}
