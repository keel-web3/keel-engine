// packs/humans: a person and anthro cats, foxes, bunnies, bears, mice, frogs and dogs (body/humanoid@1.0.0).
export { pack } from "./pack.ts";
export { default as human } from "./entities/human.ts";
export { default as anthroCat } from "./entities/anthro-cat.ts";
export { default as anthroFox } from "./entities/anthro-fox.ts";
export { default as anthroBunny } from "./entities/anthro-bunny.ts";
export { default as anthroBear } from "./entities/anthro-bear.ts";
export { default as anthroMouse } from "./entities/anthro-mouse.ts";
export { default as anthroFrog } from "./entities/anthro-frog.ts";
export { default as anthroDog } from "./entities/anthro-dog.ts";
export { anthro, person } from "./species.ts";
export type { CharacterOptions } from "./species.ts";
export { IDLE_STATES_OF_PACK, IDLE_STYLES, idlesFor } from "./idles.ts";
export { HUMANS_CATALOGUE, HUMAN_CHILD_6, HUMAN_FEMALE_ADULT, HUMAN_MALE_ADULT, HUMAN_POPULATIONS, HUMAN_SEGMENTS, HUMAN_SOURCES, humanPopulation, solveHuman } from "./populations.ts";
