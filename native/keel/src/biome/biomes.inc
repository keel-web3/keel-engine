// BIOMES in packages/biome/src/biomes.ts, written out once as data: the shared ramps and tint lists are spelled in each place.
out.push_back(BiomeSpec{.id = "rainforest", .label = "Tropical rainforest", .temperature = 26, .rain = 3200, .relief = {.kind = "hills", .amp = 3, .scale = 26}, .ground = {
  GroundLayer{.name = "soil", .ramp = std::array<std::string, 4>{"#2e2218", "#3e2e20", "#4e3c2c", "#604a36"}, .pattern = "speckle", .shell = GroundShell{.kind = "litter", .scale = 7, .height = 0.5, .give = 0.2}},
  GroundLayer{.name = "moss", .ramp = std::array<std::string, 4>{"#2a4a26", "#3a6030", "#4c7a38", "#609044"}, .pattern = "noise", .when = GroundRule{.patches = Range{7, 0.45}}, .shell = GroundShell{.kind = "moss", .scale = 5, .give = 0.2}},
  GroundLayer{.name = "stone", .ramp = std::array<std::string, 4>{"#2a282c", "#37353a", "#47454a", "#59565c"}, .pattern = "noise", .when = GroundRule{.slope = Range{0.8, 9}}}}, .depth = 0.16, .plants = {
  PlantRule{.kind = "monstera", .per100 = 7, .size = Range{0.8, 1.6}, .on = std::vector<std::string>{"soil", "moss"}, .stand = 6},
  PlantRule{.kind = "banana", .per100 = 2.5, .size = Range{2.2, 3.6}, .stand = 8},
  PlantRule{.kind = "tree-fern", .per100 = 2.5, .size = Range{2, 3.4}},
  PlantRule{.kind = "fern", .per100 = 16, .size = Range{0.5, 1}, .stand = 5, .tints = std::vector<std::string>{"#2f6a34", "#3a7a3c", "#28583a"}},
  PlantRule{.kind = "taro", .per100 = 7, .size = Range{0.8, 1.4}, .stand = 5, .tints = std::vector<std::string>{"#2f6a34", "#3a7a3c", "#28583a"}},
  PlantRule{.kind = "heliconia", .per100 = 3, .size = Range{1, 1.7}, .blooms = std::vector<std::string>{"#d8342a", "#f0a030"}},
  PlantRule{.kind = "bromeliad", .per100 = 4, .size = Range{0.3, 0.5}, .blooms = std::vector<std::string>{"#e0407a"}},
  PlantRule{.kind = "orchid", .per100 = 3, .size = Range{0.4, 0.6}, .blooms = std::vector<std::string>{"#d97ad8", "#f4f0e4"}},
  PlantRule{.kind = "mossy-log", .per100 = 0.7, .size = Range{0.5, 0.7}, .wide = 1.2, .tints = std::vector<std::string>{"#2f6a34", "#3a7a3c", "#28583a"}},
  PlantRule{.kind = "bracket", .per100 = 2, .size = Range{0.12, 0.2}, .blooms = std::vector<std::string>{"#d8944a"}},
  PlantRule{.kind = "liana", .per100 = 9, .size = Range{2.5, 4.5}, .tints = std::vector<std::string>{"#2f6a34", "#3a7a3c", "#28583a"}, .hangFrom = 5.5},
  PlantRule{.kind = "aerial-roots", .per100 = 3, .size = Range{2, 3.5}, .hangFrom = 5},
  PlantRule{.kind = "mossy-boulder", .per100 = 1, .size = Range{0.5, 1.1}, .tints = std::vector<std::string>{"#2f6a34", "#3a7a3c", "#28583a"}}}, .vines = BiomeVines{.per100 = 1, .on = "mossy-boulder", .tint = "#3a7a3c"}, .trees = std::vector<TreeRule>{TreeRule{.species = "mango", .per100 = 1}, TreeRule{.species = "fig", .per100 = 0.8}, TreeRule{.species = "palm", .per100 = 0.4}}, .light = {.sun = "#ffe8b8", .power = 2, .sky = "#c6e0b8", .earth = "#2c3a22", .fog = "#8fae84", .haze = Range{10, 62}}, .wind = 0.12});
out.push_back(BiomeSpec{.id = "monsoon", .label = "Monsoon forest", .temperature = 25, .rain = 1800, .relief = {.kind = "hills", .amp = 4, .scale = 28}, .ground = {
  GroundLayer{.name = "soil", .ramp = std::array<std::string, 4>{"#8e4a2a", "#a95c34", "#c07444", "#d48c58"}, .pattern = "speckle", .shell = GroundShell{.kind = "litter", .scale = 6, .height = 0.6, .give = 0.2}},
  GroundLayer{.name = "grass", .ramp = std::array<std::string, 4>{"#3e6a2e", "#4f7f36", "#62933e", "#78a84a"}, .pattern = "tufts", .when = GroundRule{.patches = Range{8, 0.5}}, .shell = GroundShell{.kind = "fuzz", .scale = 24, .height = 0.7}}}, .plants = {
  PlantRule{.kind = "bamboo", .per100 = 3, .size = Range{4, 7}, .stand = 9},
  PlantRule{.kind = "banana", .per100 = 1.5, .size = Range{2, 3}},
  PlantRule{.kind = "fern", .per100 = 7, .size = Range{0.5, 0.9}},
  PlantRule{.kind = "taro", .per100 = 5, .size = Range{0.7, 1.2}, .stand = 4},
  PlantRule{.kind = "cycad", .per100 = 1.5, .size = Range{1, 1.8}},
  PlantRule{.kind = "lily", .per100 = 3, .size = Range{0.6, 1}, .stand = 4, .blooms = std::vector<std::string>{"#f08a30", "#f4f0e4"}},
  PlantRule{.kind = "boulder", .per100 = 0.5, .size = Range{0.5, 1}}}, .trees = std::vector<TreeRule>{TreeRule{.species = "mango", .per100 = 0.8}}, .light = {.sun = "#ffe2b0", .power = 2.4, .sky = "#dbe9ff", .earth = "#6e6a5c", .fog = "#b8c8a8", .haze = Range{16, 78}}, .wind = 0.2});
out.push_back(BiomeSpec{.id = "mangrove", .label = "Mangrove coast", .temperature = 27, .rain = 2200, .relief = {.kind = "hummocks", .amp = 0.8, .scale = 13}, .water = BiomeWater{.level = 0.02, .color = "#4a6a58", .clarity = 0.72}, .ground = {
  GroundLayer{.name = "mud", .ramp = std::array<std::string, 4>{"#2e261c", "#3e3324", "#4e422e", "#5e5038"}, .pattern = "noise", .shell = GroundShell{.kind = "mounds", .scale = 2.4, .height = 0.6, .give = 0}},
  GroundLayer{.name = "sand", .ramp = std::array<std::string, 4>{"#8a8678", "#a29e8e", "#b8b4a4", "#cecabc"}, .pattern = "speckle", .when = GroundRule{.shore = Range{0.12, 9}}}}, .depth = 0.1, .plants = {
  PlantRule{.kind = "mangrove", .per100 = 4, .size = Range{2.2, 4.4}, .wide = 1.1, .water = "shore", .stand = 12, .tints = std::vector<std::string>{"#2f6a34", "#3a7a3c", "#28583a"}, .bears = true},
  PlantRule{.kind = "sedge", .per100 = 4, .size = Range{0.5, 0.8}, .water = "shore"},
  PlantRule{.kind = "driftwood", .per100 = 0.5, .size = Range{0.2, 0.3}, .wide = 0.9},
  PlantRule{.kind = "aerial-roots", .per100 = 2.5, .size = Range{1, 1.8}, .hangFrom = 2.2}}, .light = {.sun = "#fff0c8", .power = 2.8, .sky = "#d4ecec", .earth = "#6e6a5c", .fog = "#cfe2d8", .haze = Range{18, 90}}, .wind = 0.22});
out.push_back(BiomeSpec{.id = "swamp", .label = "Cypress swamp", .temperature = 19, .rain = 1400, .relief = {.kind = "hummocks", .amp = 1, .scale = 11}, .water = BiomeWater{.level = 0.05, .color = "#39402a", .clarity = 0.82}, .ground = {
  GroundLayer{.name = "peat", .ramp = std::array<std::string, 4>{"#20180f", "#2c2216", "#3a2e1e", "#483a26"}, .pattern = "noise", .shell = GroundShell{.kind = "mounds", .scale = 3, .height = 0.5, .give = 0}},
  GroundLayer{.name = "moss", .ramp = std::array<std::string, 4>{"#2a4a26", "#3a6030", "#4c7a38", "#609044"}, .pattern = "noise", .when = GroundRule{.shore = Range{0.04, 9}, .patches = Range{4, 0.7}}, .shell = GroundShell{.kind = "moss", .scale = 6, .give = 0.2}},
  GroundLayer{.name = "sedges", .ramp = std::array<std::string, 4>{"#23452a", "#2f5832", "#3c6a38", "#4c7c40"}, .pattern = "tufts", .when = GroundRule{.shore = Range{0.15, 9}}, .shell = GroundShell{.kind = "fuzz", .scale = 20, .height = 0.8}}}, .depth = 0.14, .plants = {
  PlantRule{.kind = "cattail", .per100 = 22, .size = Range{1.2, 1.9}, .water = "shore", .stand = 6},
  PlantRule{.kind = "reed", .per100 = 11, .size = Range{1.3, 2.1}, .water = "shore", .stand = 5},
  PlantRule{.kind = "sedge", .per100 = 13, .size = Range{0.5, 0.9}, .water = "shore"},
  PlantRule{.kind = "palmetto", .per100 = 5, .size = Range{0.9, 1.5}, .stand = 7},
  PlantRule{.kind = "water-lily", .per100 = 9, .size = Range{0.7, 1.1}, .water = "float", .stand = 6, .blooms = std::vector<std::string>{"#f4f0e4", "#f2b6c8"}},
  PlantRule{.kind = "lily-pad", .per100 = 18, .size = Range{0.6, 1}, .water = "float", .stand = 6},
  PlantRule{.kind = "horsetail", .per100 = 8, .size = Range{0.4, 0.8}, .water = "shore"},
  PlantRule{.kind = "pitcher-plant", .per100 = 3, .size = Range{0.3, 0.5}, .on = std::vector<std::string>{"moss"}, .blooms = std::vector<std::string>{"#8a3a46", "#a8bf5a"}},
  PlantRule{.kind = "mossy-log", .per100 = 0.8, .size = Range{0.5, 0.7}, .wide = 1.1, .tints = std::vector<std::string>{"#4a7a44", "#5a8a48", "#3e6a42"}},
  PlantRule{.kind = "spanish-moss", .per100 = 8, .size = Range{1.2, 2.3}, .hangFrom = 3.8},
  PlantRule{.kind = "bolete", .per100 = 3, .size = Range{0.14, 0.25}, .blooms = std::vector<std::string>{"#a8743a"}},
  PlantRule{.kind = "stump", .per100 = 0.6, .size = Range{0.4, 0.9}, .water = "shore", .tints = std::vector<std::string>{"#4a7a44", "#5a8a48", "#3e6a42"}}}, .trees = std::vector<TreeRule>{TreeRule{.species = "willow", .per100 = 0.9, .on = std::vector<std::string>{"moss", "sedges"}}}, .light = {.sun = "#efe6b8", .power = 1.7, .sky = "#b8c6a8", .earth = "#2a2a1c", .fog = "#a4ae88", .haze = Range{8, 50}}, .wind = 0.08});
out.push_back(BiomeSpec{.id = "bog", .label = "Peat bog", .temperature = 7, .rain = 1100, .relief = {.kind = "hummocks", .amp = 0.9, .scale = 9}, .water = BiomeWater{.level = -0.08, .color = "#2e2a1c", .clarity = 0.9}, .ground = {
  GroundLayer{.name = "peat", .ramp = std::array<std::string, 4>{"#20180f", "#2c2216", "#3a2e1e", "#483a26"}, .pattern = "noise"},
  GroundLayer{.name = "sphagnum", .ramp = std::array<std::string, 4>{"#6a7a2a", "#8a8e32", "#a89a3a", "#c0a84a"}, .pattern = "noise", .when = GroundRule{.shore = Range{0.02, 9}}, .shell = GroundShell{.kind = "moss", .scale = 9, .give = 0.15}},
  GroundLayer{.name = "heath", .ramp = std::array<std::string, 4>{"#4a3a3e", "#5e4648", "#6e5650", "#80685a"}, .pattern = "tufts", .when = GroundRule{.shore = Range{0.28, 9}}, .shell = GroundShell{.kind = "fuzz", .scale = 18, .height = 0.8}}}, .depth = 0.14, .plants = {
  PlantRule{.kind = "sphagnum", .per100 = 8, .size = Range{0.25, 0.5}, .wide = 1.5, .tints = std::vector<std::string>{"#8a8e32", "#a8863a", "#a85a3a"}},
  PlantRule{.kind = "sedge", .per100 = 18, .size = Range{0.4, 0.7}, .water = "shore", .tints = std::vector<std::string>{"#b9a658", "#c9b76a", "#a8964e"}},
  PlantRule{.kind = "heather", .per100 = 9, .size = Range{0.3, 0.5}, .on = std::vector<std::string>{"heath"}, .stand = 5, .tints = std::vector<std::string>{"#5e7a4c", "#6e8452", "#4e6a48"}, .blooms = std::vector<std::string>{"#a85a9a", "#c47ab0"}},
  PlantRule{.kind = "pitcher-plant", .per100 = 2.5, .size = Range{0.2, 0.35}, .on = std::vector<std::string>{"sphagnum"}, .blooms = std::vector<std::string>{"#8a3a46"}},
  PlantRule{.kind = "cattail", .per100 = 3, .size = Range{0.9, 1.3}, .water = "shore", .stand = 4}}, .light = {.sun = "#f4e8d0", .power = 1.6, .sky = "#c0c8c8", .earth = "#3a3428", .fog = "#b8bcb4", .haze = Range{14, 74}}, .wind = 0.35});
out.push_back(BiomeSpec{.id = "marsh", .label = "Salt marsh", .temperature = 13, .rain = 900, .relief = {.kind = "hummocks", .amp = 0.7, .scale = 16}, .water = BiomeWater{.level = 0, .color = "#5a7a7e", .clarity = 0.6}, .ground = {
  GroundLayer{.name = "mud", .ramp = std::array<std::string, 4>{"#2e261c", "#3e3324", "#4e422e", "#5e5038"}, .pattern = "noise", .shell = GroundShell{.kind = "cracks", .scale = 2.2, .height = 0.3, .give = 0}},
  GroundLayer{.name = "cordgrass", .ramp = std::array<std::string, 4>{"#8a7a44", "#a08e50", "#b6a35e", "#c9b76e"}, .pattern = "tufts", .when = GroundRule{.shore = Range{0.03, 9}}, .shell = GroundShell{.kind = "fuzz", .scale = 20}}}, .plants = {
  PlantRule{.kind = "reed", .per100 = 30, .size = Range{1.2, 1.9}, .water = "shore", .stand = 8, .tints = std::vector<std::string>{"#b9a658", "#c9b76a", "#a8964e"}},
  PlantRule{.kind = "sedge", .per100 = 34, .size = Range{0.5, 0.9}, .water = "shore", .tints = std::vector<std::string>{"#b9a658", "#c9b76a", "#a8964e"}},
  PlantRule{.kind = "saltbush", .per100 = 3, .size = Range{0.4, 0.7}, .tints = std::vector<std::string>{"#8d9c7c", "#9aa78a", "#7c8a70"}},
  PlantRule{.kind = "driftwood", .per100 = 0.4, .size = Range{0.2, 0.28}}}, .light = {.sun = "#fff2d8", .power = 2.8, .sky = "#d8e6ee", .earth = "#6e6a5c", .fog = "#d8e0dc", .haze = Range{24, 100}}, .wind = 0.5});
out.push_back(BiomeSpec{.id = "deciduous", .label = "Temperate forest", .temperature = 11, .rain = 1000, .relief = {.kind = "hills", .amp = 3, .scale = 24}, .ground = {
  GroundLayer{.name = "soil", .ramp = std::array<std::string, 4>{"#2e2218", "#3e2e20", "#4e3c2c", "#604a36"}, .pattern = "speckle"},
  GroundLayer{.name = "litter", .ramp = std::array<std::string, 4>{"#4a3220", "#6a4628", "#8a5c30", "#a8743a"}, .pattern = "noise", .when = GroundRule{.patches = Range{9, 0.75}}, .shell = GroundShell{.kind = "litter", .scale = 8, .height = 0.7, .give = 0.3}},
  GroundLayer{.name = "moss", .ramp = std::array<std::string, 4>{"#2a4a26", "#3a6030", "#4c7a38", "#609044"}, .pattern = "noise", .when = GroundRule{.patches = Range{4, 0.2}}, .shell = GroundShell{.kind = "moss", .scale = 6, .give = 0.2}}}, .depth = 0.15, .plants = {
  PlantRule{.kind = "fern", .per100 = 10, .size = Range{0.5, 1}, .stand = 6, .tints = std::vector<std::string>{"#5f8f3e", "#74a548", "#4f7f3a"}},
  PlantRule{.kind = "bluebell", .per100 = 28, .size = Range{0.25, 0.38}, .stand = 7, .blooms = std::vector<std::string>{"#5a5ad8"}},
  PlantRule{.kind = "holly", .per100 = 1.5, .size = Range{1.2, 2.2}, .tints = std::vector<std::string>{"#2f6a34", "#3a7a3c", "#28583a"}},
  PlantRule{.kind = "rhododendron", .per100 = 1, .size = Range{1.5, 2.4}, .tints = std::vector<std::string>{"#2f6a34", "#3a7a3c", "#28583a"}, .blooms = std::vector<std::string>{"#c85aa0"}},
  PlantRule{.kind = "bramble", .per100 = 2, .size = Range{0.7, 1.1}, .stand = 5},
  PlantRule{.kind = "mossy-log", .per100 = 0.6, .size = Range{0.5, 0.7}},
  PlantRule{.kind = "stump", .per100 = 0.5, .size = Range{0.4, 0.7}, .tints = std::vector<std::string>{"#2f6a34", "#3a7a3c", "#28583a"}},
  PlantRule{.kind = "toadstool", .per100 = 3, .size = Range{0.14, 0.26}, .blooms = std::vector<std::string>{"#c8342a"}},
  PlantRule{.kind = "bolete", .per100 = 3, .size = Range{0.14, 0.24}, .blooms = std::vector<std::string>{"#8a5a30"}},
  PlantRule{.kind = "ivy-curtain", .per100 = 2, .size = Range{1.2, 2.2}, .tints = std::vector<std::string>{"#2f6a34", "#3a7a3c", "#28583a"}, .hangFrom = 3},
  PlantRule{.kind = "mossy-boulder", .per100 = 0.7, .size = Range{0.5, 1}, .tints = std::vector<std::string>{"#2f6a34", "#3a7a3c", "#28583a"}}}, .vines = BiomeVines{.per100 = 0.7, .on = "mossy-boulder", .tint = "#2f6a34"}, .trees = std::vector<TreeRule>{TreeRule{.species = "oak", .per100 = 0.8}, TreeRule{.species = "maple", .per100 = 0.5}, TreeRule{.species = "birch", .per100 = 0.3}}, .light = {.sun = "#fff0c8", .power = 2.3, .sky = "#dbe9ff", .earth = "#6e6a5c", .fog = "#c0d2c0", .haze = Range{12, 76}}, .wind = 0.25});
out.push_back(BiomeSpec{.id = "temperate-rainforest", .label = "Temperate rainforest", .temperature = 9, .rain = 2800, .relief = {.kind = "hills", .amp = 4, .scale = 22}, .ground = {
  GroundLayer{.name = "soil", .ramp = std::array<std::string, 4>{"#2e2218", "#3e2e20", "#4e3c2c", "#604a36"}, .pattern = "speckle"},
  GroundLayer{.name = "moss", .ramp = std::array<std::string, 4>{"#2a4a26", "#3a6030", "#4c7a38", "#609044"}, .pattern = "noise", .when = GroundRule{.patches = Range{7, 0.85}}, .shell = GroundShell{.kind = "moss", .scale = 4.5, .give = 0.15}}}, .depth = 0.18, .plants = {
  PlantRule{.kind = "fern", .per100 = 34, .size = Range{0.7, 1.5}, .tints = std::vector<std::string>{"#2f6a34", "#3a7a3c", "#28583a"}},
  PlantRule{.kind = "mossy-log", .per100 = 1.2, .size = Range{0.6, 0.9}},
  PlantRule{.kind = "stump", .per100 = 1, .size = Range{0.6, 1.2}, .tints = std::vector<std::string>{"#2f6a34", "#3a7a3c", "#28583a"}},
  PlantRule{.kind = "mossy-boulder", .per100 = 1.2, .size = Range{0.6, 1.4}, .tints = std::vector<std::string>{"#2f6a34", "#3a7a3c", "#28583a"}},
  PlantRule{.kind = "bolete", .per100 = 4, .size = Range{0.14, 0.26}, .blooms = std::vector<std::string>{"#b8884a"}},
  PlantRule{.kind = "spanish-moss", .per100 = 7, .size = Range{1, 2}, .tints = std::vector<std::string>{"#5f8f3e", "#74a548", "#4f7f3a"}, .hangFrom = 3.6}}, .trees = std::vector<TreeRule>{TreeRule{.species = "redwood", .per100 = 0.6}, TreeRule{.species = "spruce", .per100 = 0.5}}, .light = {.sun = "#e8ecd0", .power = 1.6, .sky = "#b8cbb8", .earth = "#26301e", .fog = "#a8bca8", .haze = Range{8, 56}}, .wind = 0.12});
out.push_back(BiomeSpec{.id = "taiga", .label = "Boreal taiga", .temperature = -2, .rain = 500, .relief = {.kind = "hills", .amp = 3, .scale = 26}, .ground = {
  GroundLayer{.name = "needles", .ramp = std::array<std::string, 4>{"#3a2c22", "#4e3c2c", "#5e4a36", "#705840"}, .pattern = "speckle", .shell = GroundShell{.kind = "litter", .scale = 14, .height = 0.4, .give = 0.2}},
  GroundLayer{.name = "moss", .ramp = std::array<std::string, 4>{"#3e5a34", "#4e6e3c", "#628044", "#76904e"}, .pattern = "noise", .when = GroundRule{.patches = Range{6, 0.55}}, .shell = GroundShell{.kind = "moss", .scale = 6, .give = 0.2}},
  GroundLayer{.name = "snow", .ramp = std::array<std::string, 4>{"#d6e2ec", "#e4ecf3", "#f0f5f9", "#fbfdff"}, .pattern = "noise", .when = GroundRule{.patches = Range{10, 0.18}}, .shell = GroundShell{.kind = "mounds", .scale = 1.6, .height = 0.16, .give = 0.6}}}, .plants = {
  PlantRule{.kind = "blueberry", .per100 = 10, .size = Range{0.3, 0.5}, .stand = 6, .tints = std::vector<std::string>{"#5e7a4c", "#6e8452", "#4e6a48"}},
  PlantRule{.kind = "fern", .per100 = 4, .size = Range{0.4, 0.7}, .tints = std::vector<std::string>{"#5e7a4c", "#6e8452", "#4e6a48"}},
  PlantRule{.kind = "juniper", .per100 = 2, .size = Range{0.4, 0.9}, .tints = std::vector<std::string>{"#2f6a34", "#3a7a3c", "#28583a"}},
  PlantRule{.kind = "mossy-boulder", .per100 = 0.8, .size = Range{0.5, 1.1}, .tints = std::vector<std::string>{"#5e7a4c", "#6e8452", "#4e6a48"}},
  PlantRule{.kind = "mossy-log", .per100 = 0.6, .size = Range{0.4, 0.6}}}, .trees = std::vector<TreeRule>{TreeRule{.species = "spruce", .per100 = 1.1}, TreeRule{.species = "pine", .per100 = 0.6}, TreeRule{.species = "birch", .per100 = 0.2}}, .light = {.sun = "#fff0d4", .power = 2.2, .sky = "#d0dceb", .earth = "#6e6a5c", .fog = "#ccd8e2", .haze = Range{16, 84}}, .wind = 0.3});
out.push_back(BiomeSpec{.id = "tundra", .label = "Arctic tundra", .temperature = -10, .rain = 220, .relief = {.kind = "hummocks", .amp = 1.4, .scale = 15}, .ground = {
  GroundLayer{.name = "gravel", .ramp = std::array<std::string, 4>{"#55524e", "#6c6965", "#84807b", "#9c9892"}, .pattern = "speckle", .shell = GroundShell{.kind = "pebbles", .scale = 8, .give = 0}},
  GroundLayer{.name = "lichen", .ramp = std::array<std::string, 4>{"#6a7056", "#808668", "#969c78", "#b0b48c"}, .pattern = "noise", .when = GroundRule{.patches = Range{7, 0.62}}, .shell = GroundShell{.kind = "moss", .scale = 8, .height = 0.7, .give = 0.05}},
  GroundLayer{.name = "sedge", .ramp = std::array<std::string, 4>{"#6a6238", "#807844", "#968c50", "#aaa05c"}, .pattern = "tufts", .when = GroundRule{.patches = Range{5, 0.28}}, .shell = GroundShell{.kind = "fuzz", .scale = 16, .height = 0.75}},
  GroundLayer{.name = "snow", .ramp = std::array<std::string, 4>{"#d6e2ec", "#e4ecf3", "#f0f5f9", "#fbfdff"}, .pattern = "noise", .when = GroundRule{.patches = Range{8, 0.13}}, .shell = GroundShell{.kind = "mounds", .scale = 1.4, .height = 0.16, .give = 0.5}}}, .depth = 0.1, .plants = {
  PlantRule{.kind = "dwarf-willow", .per100 = 7, .size = Range{0.15, 0.3}, .stand = 6, .tints = std::vector<std::string>{"#5e7a4c", "#6e8452", "#4e6a48"}},
  PlantRule{.kind = "sedge", .per100 = 15, .size = Range{0.2, 0.35}, .on = std::vector<std::string>{"sedge", "lichen"}, .tints = std::vector<std::string>{"#b9a658", "#c9b76a", "#a8964e"}},
  PlantRule{.kind = "gentian", .per100 = 3, .size = Range{0.1, 0.16}, .stand = 4, .blooms = std::vector<std::string>{"#4a5ad8"}},
  PlantRule{.kind = "edelweiss", .per100 = 3, .size = Range{0.08, 0.14}, .tints = std::vector<std::string>{"#8d9c7c", "#9aa78a", "#7c8a70"}, .blooms = std::vector<std::string>{"#f4f0e4"}},
  PlantRule{.kind = "boulder", .per100 = 1.2, .size = Range{0.3, 1}},
  PlantRule{.kind = "scree", .per100 = 0.5, .size = Range{0.2, 0.4}, .wide = 1.2}}, .light = {.sun = "#fff4e0", .power = 2.4, .sky = "#d8e4f0", .earth = "#6e6a5c", .fog = "#dde6ee", .haze = Range{26, 120}}, .wind = 0.6});
out.push_back(BiomeSpec{.id = "meadow", .label = "Alpine meadow", .temperature = 3, .rain = 1100, .relief = {.kind = "hills", .amp = 6, .scale = 30}, .ground = {
  GroundLayer{.name = "turf", .ramp = std::array<std::string, 4>{"#3e6a2e", "#4f7f36", "#62933e", "#78a84a"}, .pattern = "tufts", .shell = GroundShell{.kind = "fuzz", .scale = 26}},
  GroundLayer{.name = "rock", .ramp = std::array<std::string, 4>{"#55524e", "#6c6965", "#84807b", "#9c9892"}, .pattern = "cobble", .when = GroundRule{.slope = Range{0.62, 9}}, .shell = GroundShell{.kind = "strata", .scale = 3, .height = 0.7, .give = 0}}}, .plants = {
  PlantRule{.kind = "gentian", .per100 = 16, .size = Range{0.12, 0.2}, .stand = 6, .blooms = std::vector<std::string>{"#3a4ad8"}},
  PlantRule{.kind = "edelweiss", .per100 = 6, .size = Range{0.1, 0.16}, .on = std::vector<std::string>{"rock", "turf"}, .tints = std::vector<std::string>{"#8d9c7c", "#9aa78a", "#7c8a70"}},
  PlantRule{.kind = "crocus", .per100 = 12, .size = Range{0.12, 0.18}, .stand = 5, .blooms = std::vector<std::string>{"#a07ae0", "#f4f0e4"}},
  PlantRule{.kind = "lupin", .per100 = 6, .size = Range{0.5, 0.8}, .stand = 5, .blooms = std::vector<std::string>{"#5a5ae0", "#c868b8"}},
  PlantRule{.kind = "bunchgrass", .per100 = 18, .size = Range{0.3, 0.55}, .tints = std::vector<std::string>{"#5f8f3e", "#74a548", "#4f7f3a"}},
  PlantRule{.kind = "juniper", .per100 = 1, .size = Range{0.3, 0.6}, .tints = std::vector<std::string>{"#2f6a34", "#3a7a3c", "#28583a"}},
  PlantRule{.kind = "boulder", .per100 = 0.8, .size = Range{0.4, 1.1}}}, .cover = BiomeCover{.kinds = {{"grass", 7}, {"tall-grass", 2}, {"clover", 2}, {"wildflower", 1}, {"daisy", 1}}, .per1 = 3, .on = Names{"turf"}, .size = Range{0.2, 0.36}, .tints = Names{"#5f8f3e", "#74a548", "#4f7f3a"}, .blooms = std::vector<std::string>{"#f4f0e4", "#f2b6c8", "#b7a6f0", "#f5c84c", "#ef8a6a"}}, .trees = std::vector<TreeRule>{TreeRule{.species = "spruce", .per100 = 0.1}}, .light = {.sun = "#fff6e4", .power = 3.2, .sky = "#c8def8", .earth = "#6e6a5c", .fog = "#d4e4f2", .haze = Range{30, 140}}, .wind = 0.45});
out.push_back(BiomeSpec{.id = "mountains", .label = "High mountains", .temperature = -4, .rain = 1300, .relief = {.kind = "ridges", .amp = 16, .scale = 34}, .ground = {
  GroundLayer{.name = "scree", .ramp = std::array<std::string, 4>{"#55524e", "#6c6965", "#84807b", "#9c9892"}, .pattern = "speckle", .shell = GroundShell{.kind = "pebbles", .scale = 4, .give = 0}},
  GroundLayer{.name = "turf", .ramp = std::array<std::string, 4>{"#23452a", "#2f5832", "#3c6a38", "#4c7c40"}, .pattern = "tufts", .when = GroundRule{.height = Range{-9, 3.5}, .slope = Range{0, 0.9}}, .shell = GroundShell{.kind = "fuzz", .scale = 22}},
  GroundLayer{.name = "cliff", .ramp = std::array<std::string, 4>{"#2a282c", "#37353a", "#47454a", "#59565c"}, .pattern = "stripes", .when = GroundRule{.slope = Range{1, 99}}, .shell = GroundShell{.kind = "strata", .scale = 1.6, .give = 0}},
  GroundLayer{.name = "snow", .ramp = std::array<std::string, 4>{"#d6e2ec", "#e4ecf3", "#f0f5f9", "#fbfdff"}, .pattern = "noise", .when = GroundRule{.height = Range{6, 99}, .slope = Range{0, 1.5}}, .shell = GroundShell{.kind = "mounds", .scale = 1, .height = 0.16, .give = 0.4}}}, .depth = 0.2, .plants = {
  PlantRule{.kind = "scree", .per100 = 2, .size = Range{0.3, 0.7}, .wide = 1.3, .on = std::vector<std::string>{"scree"}, .slope = 1.2},
  PlantRule{.kind = "boulder", .per100 = 1.2, .size = Range{0.5, 1.8}, .slope = 1.2},
  PlantRule{.kind = "bunchgrass", .per100 = 12, .size = Range{0.25, 0.5}, .on = std::vector<std::string>{"turf"}, .tints = std::vector<std::string>{"#5e7a4c", "#6e8452", "#4e6a48"}},
  PlantRule{.kind = "juniper", .per100 = 2.5, .size = Range{0.3, 0.7}, .on = std::vector<std::string>{"turf"}, .tints = std::vector<std::string>{"#2f6a34", "#3a7a3c", "#28583a"}},
  PlantRule{.kind = "edelweiss", .per100 = 4, .size = Range{0.1, 0.16}, .on = std::vector<std::string>{"turf", "scree"}, .tints = std::vector<std::string>{"#8d9c7c", "#9aa78a", "#7c8a70"}},
  PlantRule{.kind = "gentian", .per100 = 5, .size = Range{0.1, 0.16}, .on = std::vector<std::string>{"turf"}, .stand = 4, .blooms = std::vector<std::string>{"#3a4ad8"}}}, .trees = std::vector<TreeRule>{TreeRule{.species = "pine", .per100 = 0.2, .on = std::vector<std::string>{"turf"}}}, .light = {.sun = "#fff8ec", .power = 3.4, .sky = "#b8d4f6", .earth = "#6e6a5c", .fog = "#d8e6f4", .haze = Range{40, 170}}, .wind = 0.65});
out.push_back(BiomeSpec{.id = "glacier", .label = "Ice sheet", .temperature = -25, .rain = 150, .relief = {.kind = "crags", .amp = 4, .scale = 22}, .ground = {
  GroundLayer{.name = "ice", .ramp = std::array<std::string, 4>{"#7fb0c8", "#9cc6d8", "#bcdce8", "#dcf0f6"}, .pattern = "noise", .shell = GroundShell{.kind = "cracks", .scale = 0.9, .height = 0.5, .give = 0}},
  GroundLayer{.name = "snow", .ramp = std::array<std::string, 4>{"#d6e2ec", "#e4ecf3", "#f0f5f9", "#fbfdff"}, .pattern = "noise", .when = GroundRule{.slope = Range{0, 0.7}, .patches = Range{10, 0.65}}, .shell = GroundShell{.kind = "ripples", .scale = 2.2, .height = 0.08, .give = 0.1}}}, .depth = 0.16, .plants = {
  PlantRule{.kind = "ice-block", .per100 = 0.6, .size = Range{0.4, 1.3}, .tints = std::vector<std::string>{"#a9d3e6"}}}, .light = {.sun = "#fff8f0", .power = 3.4, .sky = "#cfe2f8", .earth = "#a8c0d4", .fog = "#e4eef6", .haze = Range{24, 120}}, .wind = 0.75});
out.push_back(BiomeSpec{.id = "prairie", .label = "Tallgrass prairie", .temperature = 11, .rain = 800, .relief = {.kind = "plain", .amp = 2, .scale = 34}, .ground = {
  GroundLayer{.name = "soil", .ramp = std::array<std::string, 4>{"#3a2a20", "#4e3a2a", "#604836", "#725842"}, .pattern = "speckle"},
  GroundLayer{.name = "grass", .ramp = std::array<std::string, 4>{"#8a7a44", "#a08e50", "#b6a35e", "#c9b76e"}, .pattern = "tufts", .when = GroundRule{.patches = Range{7, 0.94}}, .shell = GroundShell{.kind = "fuzz", .scale = 22}}}, .plants = {
  PlantRule{.kind = "feathergrass", .per100 = 120, .size = Range{0.8, 1.3}, .tints = std::vector<std::string>{"#b9a658", "#c9b76a", "#a8964e"}},
  PlantRule{.kind = "wheatgrass", .per100 = 70, .size = Range{0.7, 1.1}, .stand = 8, .tints = std::vector<std::string>{"#b9a658", "#c9b76a", "#a8964e"}},
  PlantRule{.kind = "coneflower", .per100 = 7, .size = Range{0.6, 0.9}, .stand = 5, .blooms = std::vector<std::string>{"#c868a8", "#f0c040"}},
  PlantRule{.kind = "sunflower", .per100 = 2.5, .size = Range{1, 1.6}, .stand = 5, .blooms = std::vector<std::string>{"#f5c830"}},
  PlantRule{.kind = "lupin", .per100 = 2.5, .size = Range{0.5, 0.8}, .stand = 4, .blooms = std::vector<std::string>{"#5a5ae0"}}}, .cover = BiomeCover{.kinds = {{"grass", 7}, {"tall-grass", 3}, {"wildflower", 1}}, .per1 = 2.6, .on = Names{"grass"}, .size = Range{0.25, 0.4}, .tints = Names{"#b9a658", "#c9b76a", "#a8964e"}, .blooms = std::vector<std::string>{"#f4f0e4", "#f2b6c8", "#b7a6f0", "#f5c84c", "#ef8a6a"}}, .light = {.sun = "#fff0c8", .power = 3.1, .sky = "#dbe9ff", .earth = "#6e6a5c", .fog = "#e0dec0", .haze = Range{30, 140}}, .wind = 0.55});
out.push_back(BiomeSpec{.id = "plains", .label = "Green plains", .temperature = 12, .rain = 650, .relief = {.kind = "plain", .amp = 2.4, .scale = 30}, .ground = {
  GroundLayer{.name = "soil", .ramp = std::array<std::string, 4>{"#3a2a20", "#4e3a2a", "#604836", "#725842"}, .pattern = "speckle"},
  GroundLayer{.name = "grass", .ramp = std::array<std::string, 4>{"#3e6a2e", "#4f7f36", "#62933e", "#78a84a"}, .pattern = "tufts", .when = GroundRule{.patches = Range{8, 0.96}}, .shell = GroundShell{.kind = "fuzz", .scale = 26}}}, .plants = {
  PlantRule{.kind = "bunchgrass", .per100 = 24, .size = Range{0.35, 0.65}, .tints = std::vector<std::string>{"#5f8f3e", "#74a548", "#4f7f3a"}},
  PlantRule{.kind = "daisy", .per100 = 14, .size = Range{0.2, 0.32}, .stand = 7},
  PlantRule{.kind = "poppy", .per100 = 8, .size = Range{0.3, 0.5}, .stand = 6, .blooms = std::vector<std::string>{"#d8342a"}},
  PlantRule{.kind = "dandelion", .per100 = 6, .size = Range{0.14, 0.24}, .blooms = std::vector<std::string>{"#f5c830", "#e8e6dc"}},
  PlantRule{.kind = "hydrangea", .per100 = 0.4, .size = Range{0.7, 1.1}, .tints = std::vector<std::string>{"#5f8f3e", "#74a548", "#4f7f3a"}, .blooms = std::vector<std::string>{"#8a9ae0"}},
  PlantRule{.kind = "boxwood", .per100 = 0.5, .size = Range{0.7, 1.1}, .tints = std::vector<std::string>{"#2f6a34", "#3a7a3c", "#28583a"}},
  PlantRule{.kind = "boulder", .per100 = 0.2, .size = Range{0.4, 0.9}}}, .cover = BiomeCover{.kinds = {{"grass", 8}, {"tall-grass", 2}, {"clover", 3}, {"daisy", 0.8}, {"wildflower", 0.8}}, .per1 = 3, .on = Names{"grass"}, .size = Range{0.2, 0.34}, .tints = Names{"#5f8f3e", "#74a548", "#4f7f3a"}, .blooms = std::vector<std::string>{"#f4f0e4", "#f2b6c8", "#b7a6f0", "#f5c84c", "#ef8a6a"}}, .trees = std::vector<TreeRule>{TreeRule{.species = "oak", .per100 = 0.08}}, .light = {.sun = "#fff2dc", .power = 3.2, .sky = "#dbe9ff", .earth = "#6e6a5c", .fog = "#c6dbe8", .haze = Range{30, 110}}, .wind = 0.4});
out.push_back(BiomeSpec{.id = "steppe", .label = "Cold steppe", .temperature = 5, .rain = 320, .relief = {.kind = "plain", .amp = 3, .scale = 36}, .ground = {
  GroundLayer{.name = "soil", .ramp = std::array<std::string, 4>{"#6a5c44", "#7c6c50", "#8e7e5c", "#a09068"}, .pattern = "speckle", .shell = GroundShell{.kind = "pebbles", .scale = 9, .height = 0.35, .give = 0}},
  GroundLayer{.name = "grass", .ramp = std::array<std::string, 4>{"#7c7a50", "#908c5c", "#a3a068", "#b6b276"}, .pattern = "tufts", .when = GroundRule{.patches = Range{6, 0.68}}, .shell = GroundShell{.kind = "fuzz", .scale = 18, .height = 0.8}}}, .plants = {
  PlantRule{.kind = "feathergrass", .per100 = 60, .size = Range{0.4, 0.75}, .tints = std::vector<std::string>{"#a3a068", "#b6b276"}},
  PlantRule{.kind = "sagebrush", .per100 = 5, .size = Range{0.4, 0.8}, .tints = std::vector<std::string>{"#8d9c7c", "#9aa78a", "#7c8a70"}},
  PlantRule{.kind = "tumbleweed", .per100 = 0.6, .size = Range{0.4, 0.7}, .tints = std::vector<std::string>{"#a68f62"}},
  PlantRule{.kind = "allium", .per100 = 3, .size = Range{0.3, 0.45}, .stand = 5, .blooms = std::vector<std::string>{"#b87ad0"}},
  PlantRule{.kind = "boulder", .per100 = 0.2, .size = Range{0.3, 0.8}}}, .light = {.sun = "#fff0d8", .power = 3.2, .sky = "#d8e4f0", .earth = "#6e6a5c", .fog = "#dcd8c8", .haze = Range{34, 150}}, .wind = 0.65});
out.push_back(BiomeSpec{.id = "savanna", .label = "Savanna", .temperature = 25, .rain = 800, .relief = {.kind = "plain", .amp = 2.4, .scale = 34}, .ground = {
  GroundLayer{.name = "earth", .ramp = std::array<std::string, 4>{"#8e4a2a", "#a95c34", "#c07444", "#d48c58"}, .pattern = "speckle", .shell = GroundShell{.kind = "cracks", .scale = 2, .height = 0.3, .give = 0}},
  GroundLayer{.name = "grass", .ramp = std::array<std::string, 4>{"#8a7a44", "#a08e50", "#b6a35e", "#c9b76e"}, .pattern = "tufts", .when = GroundRule{.patches = Range{7, 0.8}}, .shell = GroundShell{.kind = "fuzz", .scale = 18}}}, .plants = {
  PlantRule{.kind = "tussock", .per100 = 70, .size = Range{0.6, 1.2}, .tints = std::vector<std::string>{"#b9a658", "#c9b76a", "#a8964e"}},
  PlantRule{.kind = "pampas", .per100 = 3, .size = Range{1.2, 1.9}, .stand = 8, .tints = std::vector<std::string>{"#b9a658", "#c9b76a", "#a8964e"}},
  PlantRule{.kind = "saltbush", .per100 = 1.5, .size = Range{0.5, 0.9}, .tints = std::vector<std::string>{"#8d9c7c", "#9aa78a", "#7c8a70"}},
  PlantRule{.kind = "aloe", .per100 = 1.5, .size = Range{0.5, 0.9}, .blooms = std::vector<std::string>{"#e0542a"}},
  PlantRule{.kind = "termite-mound", .per100 = 0.25, .size = Range{1, 2.2}},
  PlantRule{.kind = "boulder", .per100 = 0.3, .size = Range{0.5, 1.4}, .tints = std::vector<std::string>{"#8d9c7c", "#9aa78a", "#7c8a70"}}}, .trees = std::vector<TreeRule>{TreeRule{.species = "acacia", .per100 = 0.18}, TreeRule{.species = "baobab", .per100 = 0.04}}, .light = {.sun = "#ffe8b0", .power = 3.4, .sky = "#e0e4cc", .earth = "#6e6a5c", .fog = "#e8d8b0", .haze = Range{30, 130}}, .wind = 0.4});
out.push_back(BiomeSpec{.id = "chaparral", .label = "Mediterranean scrub", .temperature = 16, .rain = 450, .relief = {.kind = "hills", .amp = 5, .scale = 24}, .ground = {
  GroundLayer{.name = "earth", .ramp = std::array<std::string, 4>{"#7a5a3a", "#8e6e48", "#a28256", "#b69664"}, .pattern = "speckle", .shell = GroundShell{.kind = "pebbles", .scale = 10, .height = 0.4, .give = 0}},
  GroundLayer{.name = "grass", .ramp = std::array<std::string, 4>{"#8a7a44", "#a08e50", "#b6a35e", "#c9b76e"}, .pattern = "tufts", .when = GroundRule{.patches = Range{5, 0.45}}, .shell = GroundShell{.kind = "fuzz", .scale = 16, .height = 0.7}},
  GroundLayer{.name = "rock", .ramp = std::array<std::string, 4>{"#7c7468", "#90887a", "#a49c8c", "#b8b0a0"}, .pattern = "cobble", .when = GroundRule{.slope = Range{0.8, 99}}}}, .plants = {
  PlantRule{.kind = "lavender", .per100 = 12, .size = Range{0.35, 0.6}, .stand = 6, .tints = std::vector<std::string>{"#8d9c7c", "#9aa78a", "#7c8a70"}, .blooms = std::vector<std::string>{"#8a6ad8"}},
  PlantRule{.kind = "manzanita", .per100 = 3, .size = Range{1, 1.9}, .tints = std::vector<std::string>{"#5a7a50"}},
  PlantRule{.kind = "sagebrush", .per100 = 4, .size = Range{0.4, 0.8}, .tints = std::vector<std::string>{"#8d9c7c", "#9aa78a", "#7c8a70"}},
  PlantRule{.kind = "oleander", .per100 = 1, .size = Range{1.2, 2}, .tints = std::vector<std::string>{"#2f6a34", "#3a7a3c", "#28583a"}, .blooms = std::vector<std::string>{"#e87aa0", "#f4f0e4"}},
  PlantRule{.kind = "gorse", .per100 = 3, .size = Range{0.6, 1.1}, .stand = 5, .tints = std::vector<std::string>{"#2f6a34", "#3a7a3c", "#28583a"}, .blooms = std::vector<std::string>{"#f0c830"}},
  PlantRule{.kind = "yucca", .per100 = 0.8, .size = Range{0.8, 1.5}, .tints = std::vector<std::string>{"#8d9c7c", "#9aa78a", "#7c8a70"}},
  PlantRule{.kind = "boulder", .per100 = 0.8, .size = Range{0.4, 1.1}, .tints = std::vector<std::string>{"#8d9c7c", "#9aa78a", "#7c8a70"}}}, .trees = std::vector<TreeRule>{TreeRule{.species = "lemon", .per100 = 0.05}, TreeRule{.species = "fig", .per100 = 0.05}}, .light = {.sun = "#fff0c0", .power = 3.4, .sky = "#cfe2f6", .earth = "#6e6a5c", .fog = "#e6dfca", .haze = Range{30, 130}}, .wind = 0.4});
out.push_back(BiomeSpec{.id = "fynbos", .label = "Fynbos heath", .temperature = 16, .rain = 700, .relief = {.kind = "hills", .amp = 5, .scale = 26}, .ground = {
  GroundLayer{.name = "sand", .ramp = std::array<std::string, 4>{"#8a8678", "#a29e8e", "#b8b4a4", "#cecabc"}, .pattern = "speckle", .shell = GroundShell{.kind = "pebbles", .scale = 9, .height = 0.3, .give = 0}},
  GroundLayer{.name = "scrub", .ramp = std::array<std::string, 4>{"#4c5a3c", "#5e6e46", "#708050", "#82925a"}, .pattern = "tufts", .when = GroundRule{.patches = Range{6, 0.66}}, .shell = GroundShell{.kind = "fuzz", .scale = 18}}}, .plants = {
  PlantRule{.kind = "protea", .per100 = 4, .size = Range{0.9, 1.5}, .stand = 6, .tints = std::vector<std::string>{"#8d9c7c", "#9aa78a", "#7c8a70"}, .blooms = std::vector<std::string>{"#d85a80", "#f0a0a8"}},
  PlantRule{.kind = "heather", .per100 = 26, .size = Range{0.3, 0.55}, .stand = 6, .tints = std::vector<std::string>{"#5e7a4c", "#6e8452", "#4e6a48"}, .blooms = std::vector<std::string>{"#d87aa0", "#f4f0e4"}},
  PlantRule{.kind = "tussock", .per100 = 16, .size = Range{0.4, 0.7}, .tints = std::vector<std::string>{"#8a9060"}},
  PlantRule{.kind = "bird-of-paradise", .per100 = 1.2, .size = Range{0.7, 1.1}, .blooms = std::vector<std::string>{"#f08a30"}},
  PlantRule{.kind = "boulder", .per100 = 0.6, .size = Range{0.4, 1}, .tints = std::vector<std::string>{"#8d9c7c", "#9aa78a", "#7c8a70"}}}, .light = {.sun = "#fff4dc", .power = 3.2, .sky = "#d0e4f4", .earth = "#6e6a5c", .fog = "#dde4e0", .haze = Range{28, 120}}, .wind = 0.55});
out.push_back(BiomeSpec{.id = "moor", .label = "Heather moor", .temperature = 8, .rain = 1200, .relief = {.kind = "hills", .amp = 4, .scale = 30}, .ground = {
  GroundLayer{.name = "peat", .ramp = std::array<std::string, 4>{"#20180f", "#2c2216", "#3a2e1e", "#483a26"}, .pattern = "noise"},
  GroundLayer{.name = "heath", .ramp = std::array<std::string, 4>{"#4a3a44", "#5e4650", "#705660", "#84686c"}, .pattern = "tufts", .when = GroundRule{.patches = Range{8, 0.8}}, .shell = GroundShell{.kind = "fuzz", .scale = 18, .height = 0.8}},
  GroundLayer{.name = "rock", .ramp = std::array<std::string, 4>{"#55524e", "#6c6965", "#84807b", "#9c9892"}, .pattern = "noise", .when = GroundRule{.slope = Range{0.6, 99}}}}, .plants = {
  PlantRule{.kind = "heather", .per100 = 60, .size = Range{0.3, 0.55}, .tints = std::vector<std::string>{"#5e7a4c", "#6e8452", "#4e6a48"}, .blooms = std::vector<std::string>{"#a85aa8", "#c47ac0"}},
  PlantRule{.kind = "gorse", .per100 = 3, .size = Range{0.6, 1.1}, .stand = 6, .tints = std::vector<std::string>{"#2f6a34", "#3a7a3c", "#28583a"}, .blooms = std::vector<std::string>{"#f0c830"}},
  PlantRule{.kind = "tussock", .per100 = 16, .size = Range{0.4, 0.7}, .tints = std::vector<std::string>{"#b9a658", "#c9b76a", "#a8964e"}},
  PlantRule{.kind = "mossy-boulder", .per100 = 0.9, .size = Range{0.5, 1.3}, .tints = std::vector<std::string>{"#5e7a4c", "#6e8452", "#4e6a48"}}}, .light = {.sun = "#ece6d8", .power = 1.9, .sky = "#b8c0cc", .earth = "#3a3430", .fog = "#b8bec4", .haze = Range{14, 80}}, .wind = 0.7});
out.push_back(BiomeSpec{.id = "desert", .label = "Sonoran desert", .temperature = 22, .rain = 220, .relief = {.kind = "plain", .amp = 3, .scale = 30}, .ground = {
  GroundLayer{.name = "sand", .ramp = std::array<std::string, 4>{"#a07e56", "#b89668", "#ccae7c", "#dcc290"}, .pattern = "speckle", .shell = GroundShell{.kind = "pebbles", .scale = 7, .height = 0.4, .give = 0}},
  GroundLayer{.name = "hardpan", .ramp = std::array<std::string, 4>{"#8a6a4a", "#a0805a", "#b4946a", "#c6a87a"}, .pattern = "noise", .when = GroundRule{.patches = Range{8, 0.32}}, .shell = GroundShell{.kind = "cracks", .scale = 1.7, .height = 0.4, .give = 0}}}, .plants = {
  PlantRule{.kind = "saguaro", .per100 = 1, .size = Range{3, 6}, .wide = 1.1},
  PlantRule{.kind = "barrel", .per100 = 3, .size = Range{0.4, 0.8}, .blooms = std::vector<std::string>{"#f0c040", "#e0542a"}},
  PlantRule{.kind = "prickly-pear", .per100 = 3, .size = Range{0.7, 1.2}, .blooms = std::vector<std::string>{"#f0c040"}},
  PlantRule{.kind = "ocotillo", .per100 = 1.5, .size = Range{2, 3.2}, .tints = std::vector<std::string>{"#5f8f3e", "#74a548", "#4f7f3a"}},
  PlantRule{.kind = "creosote", .per100 = 5, .size = Range{0.8, 1.5}, .tints = std::vector<std::string>{"#6a7a48"}},
  PlantRule{.kind = "agave", .per100 = 2, .size = Range{0.5, 0.9}},
  PlantRule{.kind = "yucca", .per100 = 1, .size = Range{1, 1.8}, .tints = std::vector<std::string>{"#8d9c7c", "#9aa78a", "#7c8a70"}},
  PlantRule{.kind = "sandstone", .per100 = 0.6, .size = Range{0.4, 1.1}},
  PlantRule{.kind = "tumbleweed", .per100 = 0.8, .size = Range{0.3, 0.6}}}, .light = {.sun = "#fff0c8", .power = 3.8, .sky = "#dfe6ee", .earth = "#a08a68", .fog = "#ecdcc0", .haze = Range{34, 150}}, .wind = 0.3});
out.push_back(BiomeSpec{.id = "erg", .label = "Sand sea", .temperature = 29, .rain = 40, .relief = {.kind = "dunes", .amp = 6, .scale = 26}, .ground = {
  GroundLayer{.name = "sand", .ramp = std::array<std::string, 4>{"#c08a48", "#d6a25c", "#e6b870", "#f2cc88"}, .pattern = "stripes", .scale = 0.6, .shell = GroundShell{.kind = "ripples", .scale = 7, .height = 0.7, .give = 0.04}}}, .plants = {
  PlantRule{.kind = "spinifex", .per100 = 0.8, .size = Range{0.3, 0.6}, .tints = std::vector<std::string>{"#a8a460"}},
  PlantRule{.kind = "tumbleweed", .per100 = 0.3, .size = Range{0.3, 0.5}}}, .light = {.sun = "#ffefc4", .power = 4, .sky = "#eadfca", .earth = "#c49a60", .fog = "#f0dcb4", .haze = Range{30, 130}}, .wind = 0.7});
out.push_back(BiomeSpec{.id = "badlands", .label = "Red badlands", .temperature = 14, .rain = 260, .relief = {.kind = "terraces", .amp = 6, .scale = 26}, .ground = {
  GroundLayer{.name = "clay", .ramp = std::array<std::string, 4>{"#8e4a2a", "#a95c34", "#c07444", "#d48c58"}, .pattern = "stripes", .shell = GroundShell{.kind = "cracks", .scale = 1.6, .height = 0.4, .give = 0}},
  GroundLayer{.name = "cliff", .ramp = std::array<std::string, 4>{"#6e3a26", "#8a4a2e", "#a65e3a", "#c07a50"}, .pattern = "stripes", .scale = 1.5, .when = GroundRule{.slope = Range{0.7, 99}}, .shell = GroundShell{.kind = "strata", .scale = 1.8, .give = 0}}}, .plants = {
  PlantRule{.kind = "sagebrush", .per100 = 4, .size = Range{0.3, 0.7}, .slope = 0.5, .tints = std::vector<std::string>{"#8d9c7c", "#9aa78a", "#7c8a70"}},
  PlantRule{.kind = "yucca", .per100 = 0.8, .size = Range{0.5, 1.1}, .slope = 0.5, .tints = std::vector<std::string>{"#8d9c7c", "#9aa78a", "#7c8a70"}},
  PlantRule{.kind = "sandstone", .per100 = 1.5, .size = Range{0.4, 1.4}},
  PlantRule{.kind = "bunchgrass", .per100 = 5, .size = Range{0.25, 0.4}, .slope = 0.5, .tints = std::vector<std::string>{"#b9a658", "#c9b76a", "#a8964e"}}}, .trees = std::vector<TreeRule>{TreeRule{.species = "pine", .per100 = 0.03}}, .light = {.sun = "#ffe8c0", .power = 3.6, .sky = "#dfe2e6", .earth = "#8a5a40", .fog = "#e8cfb0", .haze = Range{34, 140}}, .wind = 0.45});
out.push_back(BiomeSpec{.id = "salt-flat", .label = "Salt flat", .temperature = 16, .rain = 90, .relief = {.kind = "plain", .amp = 0.25, .scale = 40}, .ground = {
  GroundLayer{.name = "salt", .ramp = std::array<std::string, 4>{"#c8c4b8", "#dcd8cc", "#ece8dc", "#fbf9f0"}, .pattern = "noise", .shell = GroundShell{.kind = "cracks", .scale = 0.8, .height = 0.7, .give = 0}}}, .depth = 0.06, .plants = {
  PlantRule{.kind = "saltbush", .per100 = 0.2, .size = Range{0.2, 0.4}, .tints = std::vector<std::string>{"#8d9c7c", "#9aa78a", "#7c8a70"}}}, .light = {.sun = "#fff6e4", .power = 3.8, .sky = "#c8def6", .earth = "#d8d4c8", .fog = "#ecf0f2", .haze = Range{40, 170}}, .wind = 0.5});
out.push_back(BiomeSpec{.id = "beach", .label = "Tropical beach", .temperature = 27, .rain = 1500, .relief = {.kind = "hills", .amp = 1.8, .scale = 24}, .water = BiomeWater{.level = -0.2, .color = "#3ab4c0", .clarity = 0.5}, .ground = {
  GroundLayer{.name = "sand", .ramp = std::array<std::string, 4>{"#b89a62", "#cfb47c", "#e0c992", "#efdfb0"}, .pattern = "speckle", .shell = GroundShell{.kind = "ripples", .scale = 5, .height = 0.4, .give = 0.03}},
  GroundLayer{.name = "grass", .ramp = std::array<std::string, 4>{"#3e6a2e", "#4f7f36", "#62933e", "#78a84a"}, .pattern = "tufts", .when = GroundRule{.shore = Range{0.7, 9}}, .shell = GroundShell{.kind = "fuzz", .scale = 18, .height = 0.8}}}, .plants = {
  PlantRule{.kind = "marram", .per100 = 16, .size = Range{0.5, 0.9}, .on = std::vector<std::string>{"sand", "grass"}, .water = "dry", .stand = 6, .tints = std::vector<std::string>{"#8fa058"}},
  PlantRule{.kind = "bird-of-paradise", .per100 = 1.2, .size = Range{0.8, 1.3}, .on = std::vector<std::string>{"grass"}, .blooms = std::vector<std::string>{"#f08a30"}},
  PlantRule{.kind = "banana", .per100 = 1, .size = Range{2, 3}, .on = std::vector<std::string>{"grass"}},
  PlantRule{.kind = "driftwood", .per100 = 0.4, .size = Range{0.2, 0.3}, .on = std::vector<std::string>{"sand"}},
  PlantRule{.kind = "boulder", .per100 = 0.2, .size = Range{0.4, 0.9}, .tints = std::vector<std::string>{"#8d9c7c", "#9aa78a", "#7c8a70"}}}, .trees = std::vector<TreeRule>{TreeRule{.species = "palm", .per100 = 0.2, .on = std::vector<std::string>{"grass", "sand"}}}, .light = {.sun = "#fff4cc", .power = 3.6, .sky = "#bfe6f8", .earth = "#6e6a5c", .fog = "#d4eef4", .haze = Range{34, 150}}, .wind = 0.45});
out.push_back(BiomeSpec{.id = "dunes", .label = "Coastal dunes", .temperature = 13, .rain = 800, .relief = {.kind = "dunes", .amp = 3, .scale = 18}, .ground = {
  GroundLayer{.name = "sand", .ramp = std::array<std::string, 4>{"#b89a62", "#cfb47c", "#e0c992", "#efdfb0"}, .pattern = "stripes", .scale = 0.8, .shell = GroundShell{.kind = "ripples", .scale = 6, .height = 0.6, .give = 0.04}}}, .plants = {
  PlantRule{.kind = "marram", .per100 = 42, .size = Range{0.6, 1}, .stand = 7, .tints = std::vector<std::string>{"#8fa058", "#a0a86a"}},
  PlantRule{.kind = "saltbush", .per100 = 1.5, .size = Range{0.4, 0.7}, .tints = std::vector<std::string>{"#8d9c7c", "#9aa78a", "#7c8a70"}},
  PlantRule{.kind = "driftwood", .per100 = 0.2, .size = Range{0.18, 0.26}}}, .light = {.sun = "#fff2d8", .power = 3, .sky = "#d0e4f0", .earth = "#6e6a5c", .fog = "#e0e6e4", .haze = Range{26, 120}}, .wind = 0.7});
out.push_back(BiomeSpec{.id = "volcanic", .label = "Volcanic field", .temperature = 12, .rain = 1000, .relief = {.kind = "crags", .amp = 5, .scale = 20}, .ground = {
  GroundLayer{.name = "ash", .ramp = std::array<std::string, 4>{"#1e1c1e", "#2a282a", "#383538", "#484448"}, .pattern = "speckle", .shell = GroundShell{.kind = "pebbles", .scale = 6, .give = 0}},
  GroundLayer{.name = "lava", .ramp = std::array<std::string, 4>{"#2a282c", "#37353a", "#47454a", "#59565c"}, .pattern = "cobble", .when = GroundRule{.patches = Range{7, 0.45}}, .shell = GroundShell{.kind = "cracks", .scale = 0.9, .height = 0.8, .give = 0}},
  GroundLayer{.name = "moss", .ramp = std::array<std::string, 4>{"#4a5a3a", "#5e7044", "#72844e", "#869858"}, .pattern = "noise", .when = GroundRule{.patches = Range{5, 0.14}}, .shell = GroundShell{.kind = "moss", .scale = 6, .give = 0.1}}}, .depth = 0.18, .plants = {
  PlantRule{.kind = "basalt", .per100 = 1.5, .size = Range{0.5, 1.5}},
  PlantRule{.kind = "fern", .per100 = 2.5, .size = Range{0.3, 0.6}, .on = std::vector<std::string>{"moss"}, .tints = std::vector<std::string>{"#5f8f3e", "#74a548", "#4f7f3a"}},
  PlantRule{.kind = "bunchgrass", .per100 = 2, .size = Range{0.2, 0.4}, .on = std::vector<std::string>{"moss"}, .tints = std::vector<std::string>{"#b9a658", "#c9b76a", "#a8964e"}}}, .light = {.sun = "#f8dcc0", .power = 2, .sky = "#a8a8b4", .earth = "#2a2426", .fog = "#8e8a8e", .haze = Range{14, 80}}, .wind = 0.35});
out.push_back(BiomeSpec{.id = "karst", .label = "Karst limestone", .temperature = 18, .rain = 1500, .relief = {.kind = "crags", .amp = 8, .scale = 18}, .ground = {
  GroundLayer{.name = "limestone", .ramp = std::array<std::string, 4>{"#7c7c76", "#92928a", "#a8a8a0", "#c0c0b6"}, .pattern = "stripes", .shell = GroundShell{.kind = "strata", .scale = 2, .give = 0}},
  GroundLayer{.name = "scrub", .ramp = std::array<std::string, 4>{"#3e6a2e", "#4f7f36", "#62933e", "#78a84a"}, .pattern = "tufts", .when = GroundRule{.slope = Range{0, 0.6}}, .shell = GroundShell{.kind = "fuzz", .scale = 22}}}, .depth = 0.16, .plants = {
  PlantRule{.kind = "fern", .per100 = 10, .size = Range{0.4, 0.8}, .on = std::vector<std::string>{"scrub"}, .tints = std::vector<std::string>{"#5f8f3e", "#74a548", "#4f7f3a"}},
  PlantRule{.kind = "ivy-curtain", .per100 = 5, .size = Range{1, 2.2}, .on = std::vector<std::string>{"limestone"}, .slope = 3, .tints = std::vector<std::string>{"#5f8f3e", "#74a548", "#4f7f3a"}, .hangFrom = 2.4},
  PlantRule{.kind = "bamboo", .per100 = 1.5, .size = Range{3, 5}, .on = std::vector<std::string>{"scrub"}, .stand = 7},
  PlantRule{.kind = "mossy-boulder", .per100 = 1, .size = Range{0.5, 1.3}, .tints = std::vector<std::string>{"#5f8f3e", "#74a548", "#4f7f3a"}},
  PlantRule{.kind = "orchid", .per100 = 3, .size = Range{0.3, 0.5}, .on = std::vector<std::string>{"scrub"}, .blooms = std::vector<std::string>{"#e87ab0"}}}, .vines = BiomeVines{.per100 = 1, .on = "mossy-boulder", .tint = "#4f7f3a", .bloom = "#e8a0c8"}, .light = {.sun = "#f6efd8", .power = 2.2, .sky = "#c4d4d0", .earth = "#6e6a5c", .fog = "#c0d0cc", .haze = Range{12, 74}}, .wind = 0.25});
out.push_back(BiomeSpec{.id = "oasis", .label = "Desert oasis", .temperature = 27, .rain = 80, .relief = {.kind = "hills", .amp = 2.2, .scale = 26}, .water = BiomeWater{.level = -0.1, .color = "#2a7a6a", .clarity = 0.55}, .ground = {
  GroundLayer{.name = "sand", .ramp = std::array<std::string, 4>{"#b89a62", "#cfb47c", "#e0c992", "#efdfb0"}, .pattern = "stripes", .shell = GroundShell{.kind = "ripples", .scale = 6, .height = 0.5, .give = 0.04}},
  GroundLayer{.name = "grass", .ramp = std::array<std::string, 4>{"#3e6a2e", "#4f7f36", "#62933e", "#78a84a"}, .pattern = "tufts", .when = GroundRule{.shore = Range{0, 0.75}}, .shell = GroundShell{.kind = "fuzz", .scale = 22}}}, .plants = {
  PlantRule{.kind = "papyrus", .per100 = 26, .size = Range{1.3, 2.2}, .water = "shore", .stand = 5},
  PlantRule{.kind = "reed", .per100 = 18, .size = Range{1.1, 1.8}, .water = "shore", .stand = 4},
  PlantRule{.kind = "banana", .per100 = 2, .size = Range{2, 3}, .on = std::vector<std::string>{"grass"}},
  PlantRule{.kind = "lily-pad", .per100 = 8, .size = Range{0.6, 1}, .water = "float", .stand = 5},
  PlantRule{.kind = "agave", .per100 = 0.8, .size = Range{0.5, 0.8}, .on = std::vector<std::string>{"sand"}}}, .trees = std::vector<TreeRule>{TreeRule{.species = "palm", .per100 = 0.5, .on = std::vector<std::string>{"grass"}}}, .light = {.sun = "#fff0c0", .power = 3.8, .sky = "#dce6ee", .earth = "#b49a70", .fog = "#ecdcc0", .haze = Range{30, 140}}, .wind = 0.3});
out.push_back(BiomeSpec{.id = "bamboo", .label = "Bamboo grove", .temperature = 15, .rain = 1500, .relief = {.kind = "hills", .amp = 2.5, .scale = 22}, .ground = {
  GroundLayer{.name = "litter", .ramp = std::array<std::string, 4>{"#7a6a3e", "#8e7c4a", "#a29056", "#b4a262"}, .pattern = "noise", .shell = GroundShell{.kind = "litter", .scale = 16, .height = 0.4, .give = 0.3}},
  GroundLayer{.name = "moss", .ramp = std::array<std::string, 4>{"#2a4a26", "#3a6030", "#4c7a38", "#609044"}, .pattern = "noise", .when = GroundRule{.patches = Range{5, 0.3}}, .shell = GroundShell{.kind = "moss", .scale = 6, .give = 0.2}}}, .plants = {
  PlantRule{.kind = "bamboo", .per100 = 13, .size = Range{4.5, 8}, .wide = 1.1},
  PlantRule{.kind = "fern", .per100 = 7, .size = Range{0.4, 0.8}, .tints = std::vector<std::string>{"#5f8f3e", "#74a548", "#4f7f3a"}},
  PlantRule{.kind = "hosta", .per100 = 5, .size = Range{0.3, 0.5}, .stand = 4, .tints = std::vector<std::string>{"#2f6a34", "#3a7a3c", "#28583a"}},
  PlantRule{.kind = "bolete", .per100 = 2, .size = Range{0.1, 0.2}, .blooms = std::vector<std::string>{"#a8743a"}},
  PlantRule{.kind = "mossy-boulder", .per100 = 0.5, .size = Range{0.4, 0.9}, .tints = std::vector<std::string>{"#2f6a34", "#3a7a3c", "#28583a"}}}, .light = {.sun = "#f6f2c8", .power = 2.2, .sky = "#c8dcb8", .earth = "#343a22", .fog = "#b8ceac", .haze = Range{10, 66}}, .wind = 0.3});
