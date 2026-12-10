// Speech text front end for lip-sync: subtitle text -> words and pauses -> ARPAbet phones (see pronounce.ts for tiers).
export * from "./arpabet.ts";
export * from "./normalize.ts";
export * from "./rules.ts";
export * from "./lexpack.ts";
export * from "./loader.ts";
export * from "./exceptions.ts";
export * from "./pronounce.ts";
export { PROJECT_LEXICON } from "./lexicon.ts";
export { CORE_PACK_WORDS, CORE_PACK_SHA256, FULL_PACK_PIN } from "./core-pack.ts";
export { NRL_RULES, type NrlRule } from "./nrl-rules.ts";
export * from "./lipsync.ts";
