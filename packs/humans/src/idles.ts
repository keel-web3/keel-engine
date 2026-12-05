// The pack's idles: how each of its characters keeps alive in a held state (keel/entity idles.ts idleLayers) --
// standing about, leaning on something, sat in a chair, sat at a wheel, a hand-off. One style per character, on the
// engine's layers: a bear breathes slow and shifts rarely, a mouse is quick and fidgety, a frog blinks less.
//
//   const idle = idlesFor("human", "seated-car", { seed, enter });
//   const s = idle.at(t);   // then layerIdle(spec, heldPose, s, "seated-car"), or map s onto your own rig

import { IDLE_SETS, idleLayers, idleStyle } from "@keel-engine/entity";
import type { IdleLayer, IdlePlayer, IdleState, IdleStyle } from "@keel-engine/entity";

/** Each character's idle style (the engine's default with what makes it theirs). */
export const IDLE_STYLES: Readonly<Record<string, IdleStyle>> = {
  human: idleStyle(),
  "anthro-cat": idleStyle({ breathsPerMin: 13, fixation: [0.8, 3.6], blinkEvery: [3, 8], fidgets: { hair: 1.6, sleeve: 0.5, phone: 0.6 } }),
  "anthro-fox": idleStyle({ tempo: 1.1, gazeYaw: 0.55, fixation: [0.4, 2.2], fidgets: { hair: 1.3, keys: 1 } }),
  "anthro-bunny": idleStyle({ breathsPerMin: 15.5, tempo: 1.2, shiftEvery: [4, 7], fixation: [0.3, 1.6], fidgets: { hair: 1.5, glasses: 0.3 } }),
  "anthro-bear": idleStyle({ breathsPerMin: 12.5, chest: 0.008, tempo: 0.85, shiftEvery: [6, 10], shiftTravel: 0.035, fixation: [0.9, 3.5], fidgetEvery: [9, 20] }),
  "anthro-mouse": idleStyle({ breathsPerMin: 15.5, tempo: 1.3, shiftEvery: [4, 6], fixation: [0.3, 1.2], fidgetEvery: [4, 10], fidgets: { hair: 1.8, sleeve: 1.4 } }),
  "anthro-frog": idleStyle({ breathsPerMin: 12.5, blinkEvery: [4, 9], fixation: [1, 4], shiftEvery: [7, 10], fidgets: { glasses: 0.2, hair: 0.2 } }),
  "anthro-dog": idleStyle({ tempo: 1.1, gazeYaw: 0.5, fidgets: { keys: 1.2, phone: 0.8 } }),
};

/** The held states the pack's characters idle in, and what each must keep (the engine's sets). */
export const IDLE_STATES_OF_PACK: readonly IdleState[] = Object.keys(IDLE_SETS) as IdleState[];

/** A character's idle in a held state: seeded, deterministic, blended in from `enter`; `authored` layers stay off. */
export function idlesFor(entityId: string, state: IdleState, opts: {
  seed?: number; enter?: number; blendIn?: number; blendOut?: number; authored?: readonly IdleLayer[]; style?: Partial<IdleStyle>;
} = {}): IdlePlayer {
  const base = IDLE_STYLES[entityId];
  if (!base) throw new TypeError(`packs/humans has no character "${entityId}" (${Object.keys(IDLE_STYLES).join(", ")}).`);
  const { style, ...rest } = opts;
  return idleLayers(state, { ...rest, style: style ? idleStyle({ ...base, ...style, fidgets: { ...base.fidgets, ...style.fidgets } }) : base });
}
