// The engine's own schemas: objects and placements, looks and pins and
// populations, world settings and snapshots, particle saves, script blocks
// and bytecode, music recipes and songs and sfx settings, the builder's voxels
// and op lists, hybrid population records. See README "Engine schemas" for
// why they live here.

export { coord, dhalf3, dir3, dvec3, half3, id, local, localDelta, lvec3, oklch, seedAny, seedText, signed, size, sizeDelta, unit, vec3, yaw } from "./common.ts";
export { OBJECT, OBJECT_COLLIDER, OBJECT_PART, OBJECT_SOCKET, PLACED, mm, objectRecordOf, objectSpecOf, placedRecordOf } from "./object.ts";
export type { InstanceLike, ObjectDefLike, ObjectRecord, PlacedRecord } from "./object.ts";
export {
  ATTRIBUTE_PIN, ENTITY_MAKE, ENTITY_PINS, FINISHES, LOOK, LOOK_ROLES, PATTERNS, PINS, PIN_ANY, POPULATION, PROFILES, ROLE_LOOK,
  lookOfRecord, lookRecordOf, populationRecordOf,
} from "./look.ts";
export type { LookLike, LookRecord, PopulationLike, PopulationRecord } from "./look.ts";
export { SETTINGS, SETTINGS_LAYER, WORLD_SNAPSHOT } from "./world.ts";
export type { WorldSnapshotRecord } from "./world.ts";
export { PARTICLES, PARTICLE_POOL, PARTICLE_STATE } from "./particles.ts";
export type { ParticlePoolRecord } from "./particles.ts";
export { ARITH, BLOCKS, BYTECODE, COMPARE, EVENTS, EXPR, INSTR, LOGIC, OPS, STMT, compileScript, createScriptVM, decompileScript } from "./script.ts";
export type { Blocks, Bytecode, Expr, Handler, Instr, OpName, Script, ScriptHost, ScriptVM, Stmt } from "./script.ts";
export {
  BAND_INPUT, MOOD, MOOD_SPEC, MUSIC_PINS, MUSIC_RECIPE, SFX_SETTINGS, SFX_STYLE, SONG, diatonic, moodOfRecipe, planOfSong, recipeOfMood, songOf,
  BACKBEATS, BASS_NAMES, BASS_STYLES, COMPS, KEYS_NAMES, KIT_NAMES, LEAD_NAMES, LOOP_NAMES, MODE_NAMES, MODE_STEPS, ROOM_KINDS, SECTIONS, SFX_NAMES, SPREADS,
  STYLE_NAMES, SURFACES, WEATHER_KINDS,
} from "./audio.ts";
export type { BandTables, MusicRecipe, SfxSettings, Song } from "./audio.ts";
export { VOXELS, opListSchema, voxelRecordOf } from "./voxel.ts";
export { JOINT_LIMIT, JOINT_TYPES, RIG_JOINTS } from "./rig.ts";
export type { JointLimitRecord, RigJointsRecord } from "./rig.ts";
export { SET_SHELL } from "./set.ts";
export { ANCHOR_KINDS, CLASSED_LAYER, CLASS_TABLE, CLASS_TABLE_1_0, CLASS_TABLE_1_1, CLASS_TABLE_1_2, CLASS_TABLE_1_3, CLASS_TABLE_1_4, CLASS_TABLE_LAYOUTS, SIT_BODY, SIT_BODY_1, CLOTH_SETTLE, COLLISION_EVENT, COLLISION_EVENT_1, COLLISION_EVENT_2, COLLISION_EVENT_3, COLLISION_EVENT_4, COLLISION_PROXY, COLLISION_REPORT, COLLISION_REPORT_1, COLLISION_REPORT_2, COLLISION_REPORT_3, COLLISION_REPORT_4, COLLISION_REPORT_LAYOUTS, COLLISION_TIER, CONTACT_OVERRIDE, CONTACT_TUCK, CONTACT_WORLD, CONTACT_WORLD_1, CONTACT_WORLD_LAYOUTS, EVENT_SIDE, PROXY_CHAIN, PROXY_CHAIN_1, PROXY_CHAIN_LAYOUTS, PROXY_SHAPE, TIER_PIN, collisionLength, CONTACT_INSTANCE, CONTACT_LAW_PATCH, CONTACT_PRIM, CONTACT_TYPE, DERIVE_SPEC, PAIR_RULE, SURFACE_CLASS, TYPED_ANCHOR, contactCoord, contactDir, contactLength, contactMu, contactShare } from "./contact.ts";
export type { ClassTableRecord, CollisionEventRecord, CollisionReportRecord, ContactInstanceRecord, ContactTypeRecord } from "./contact.ts";
export { HYBRID_POPULATION, POPULATION_RECIPE, UNIT_ANIM, UNIT_EXCEPTION, UNIT_PART, UNIT_PINS } from "./hybrid.ts";
export type { HybridRecord, UnitExceptionRecord, UnitPinsRecord } from "./hybrid.ts";
export { SPECIMEN_PROGRAM, SPECIMEN_PROGRAM_LEGACY, SPECIMEN_PROGRAM_NATIVE, SPECIMEN_PROGRAM_NATIVE_PRE_TIER, SPECIMEN_PROGRAM_PLACEMENT } from "./specimen.ts";
export type { OpFieldType, OpTable, VoxelModelLike, VoxelRecord } from "./voxel.ts";

import type { Registry } from "../document.ts";
import { OBJECT, PLACED } from "./object.ts";
import { ATTRIBUTE_PIN, ENTITY_MAKE, LOOK, POPULATION } from "./look.ts";
import { SETTINGS, WORLD_SNAPSHOT } from "./world.ts";
import { PARTICLES, PARTICLE_POOL } from "./particles.ts";
import { BLOCKS, BYTECODE } from "./script.ts";
import { MUSIC_RECIPE, SFX_SETTINGS, SONG } from "./audio.ts";
import { SPECIMEN_PROGRAM, SPECIMEN_PROGRAM_NATIVE, SPECIMEN_PROGRAM_NATIVE_PRE_TIER, SPECIMEN_PROGRAM_PLACEMENT } from "./specimen.ts";
import { VOXEL_CONSTRUCTION } from "./construction.ts";
import { VOXELS } from "./voxel.ts";
import { RIG_JOINTS } from "./rig.ts";
import { SET_SHELL } from "./set.ts";
import { CLASS_TABLE, COLLISION_REPORT, SIT_BODY, CONTACT_INSTANCE, CONTACT_TYPE, CONTACT_WORLD, PROXY_CHAIN } from "./contact.ts";
import { HYBRID_POPULATION } from "./hybrid.ts";
import { SCHEMA_SCHEMA } from "../canonical.ts";

/** Every engine schema, by its name. */
export const ENGINE_SCHEMAS = {
  "keel/codec/schema": SCHEMA_SCHEMA,
  "keel/object": OBJECT, "keel/object/placed": PLACED,
  "keel/look": LOOK, "keel/entity/make": ENTITY_MAKE, "keel/attribute/pin": ATTRIBUTE_PIN, "keel/population": POPULATION, "keel/population/hybrid": HYBRID_POPULATION,
  "keel/world/settings": SETTINGS, "keel/world/snapshot": WORLD_SNAPSHOT,
  "keel/particles/save": PARTICLES, "keel/particles/pool": PARTICLE_POOL,
  "keel/script/blocks": BLOCKS, "keel/script/bytecode": BYTECODE,
  "keel/audio/recipe": MUSIC_RECIPE, "keel/audio/song": SONG, "keel/audio/sfx": SFX_SETTINGS,
  "keel/builder/voxels": VOXELS,
  "keel/builder/construction": VOXEL_CONSTRUCTION,
  "keel/rig/joints": RIG_JOINTS,
  "keel/set/shell": SET_SHELL,
  "keel/surface-classes": CLASS_TABLE, "keel/contact-type": CONTACT_TYPE, "keel/contact-instance": CONTACT_INSTANCE,
  "keel/collision-proxies": PROXY_CHAIN, "keel/sit-body": SIT_BODY, "keel/contact-world": CONTACT_WORLD, "keel/collision-report": COLLISION_REPORT,
  "keel/bake/specimen/native-pre-tier": SPECIMEN_PROGRAM_NATIVE_PRE_TIER,
  "keel/bake/specimen/native": SPECIMEN_PROGRAM_NATIVE,
  "keel/bake/specimen@2": SPECIMEN_PROGRAM_PLACEMENT,
  // Register the older main last: its historical name@1 remains the default.
  "keel/bake/specimen": SPECIMEN_PROGRAM,
} as const;

/** Register every engine schema by id, explicit catalogue key and name@version.
 * Native specimen layouts share historical name@1 identities; their explicit keys disambiguate them. */
export function registerEngineSchemas(registry: Registry): string[] {
  return Object.entries(ENGINE_SCHEMAS).map(([key,s]) => registry.register(s,key));
}


export { VOXEL_CONSTRUCTION } from "./construction.ts";
