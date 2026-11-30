// The legibility guard: given how big a feature is on screen, which route its pixels take this frame.
//
// Sizes are in OUTPUT pixels (the canvas's), so a rule means the same thing at any scene scale. The scene
// pass draws on a coarser grid: `scenePx` output pixels per scene pixel (the look's own pixel size divided
// by the adaptive scale). The crisp layer draws on `crispPx` output pixels per crisp pixel (1 at full
// output resolution). The decision is the same one the GPU makes per fragment (CRISP_GLSL crispRoute), so
// a piece can also make it once per node on the CPU (for LOD choices, or for a font's size ladder).

import { pixelsPerMetre } from "@keel-engine/lod";
import type { LodView } from "@keel-engine/lod";
import type { CrispRoute, ImportanceRule } from "./importance.ts";

/** A class's rule as one rung applies it (see ladder.ts): the rule, and whether the crisp layer may take it. */
export interface RungRule extends ImportanceRule {
  /** 0: this rung keeps it off the crisp layer (stays protected in the scene, or stylized). */
  readonly layer: boolean;
}

export interface RouteContext {
  /** Output pixels per scene pixel. */
  readonly scenePx: number;
  /** Output pixels per crisp-layer pixel (1 full resolution); 0 or absent: no crisp layer this frame. */
  readonly crispPx?: number;
}

export interface RouteDecision {
  /** Where its pixels go. "dissolve": smaller than legible at any resolution, so it is part of the world. */
  readonly route: CrispRoute | "dissolve";
  /** Exempt from the scene pass's stylization (cel, palette, dither, ink). */
  readonly exempt: boolean;
  /** Drawn on the crisp layer. */
  readonly layer: boolean;
  /** Its feature in the pixels it is drawn at (scene or crisp pixels). */
  readonly px: number;
  /**
   * The legibility guard's hint: how much bigger the feature would have to be drawn to reach the rule's minPx in
   * the pixels it lands on (1: it is legible). A generator with a size ladder (bigger, fewer glyphs; a simpler
   * face) picks its rung from this, as SKYWAY's cockpit screens pick their LOD rows.
   */
  readonly enlarge: number;
}

/**
 * The route a feature `outPx` output pixels tall takes under `rule`.
 *   stylize -> the world's treatment.
 *   below dissolvePx -> dissolve (the world's treatment: no resolution would make it read).
 *   crisp   -> exempt, and on the crisp layer whenever there is one.
 *   protect -> exempt; on the crisp layer only when the scene's pixels are too coarse for it (under minPx).
 */
export function routeFor(rule: RungRule | ImportanceRule, outPx: number, ctx: RouteContext): RouteDecision {
  const scenePx = Math.max(ctx.scenePx, 1e-6), crispPx = ctx.crispPx ?? 0;
  const inScene = outPx / scenePx;
  const allowLayer = crispPx > 0 && ("layer" in rule ? rule.layer : true);
  const guard = (px: number): number => (rule.minPx > 0 && px < rule.minPx ? rule.minPx / Math.max(px, 1e-6) : 1);
  if (rule.route === "stylize") return { route: "stylize", exempt: false, layer: false, px: inScene, enlarge: 1 };
  if (rule.dissolvePx > 0 && outPx < rule.dissolvePx) return { route: "dissolve", exempt: false, layer: false, px: inScene, enlarge: rule.dissolvePx / Math.max(outPx, 1e-6) };
  const layer = allowLayer && (rule.route === "crisp" || inScene < rule.minPx);
  const px = layer ? outPx / crispPx : inScene;
  return { route: layer ? "crisp" : "protect", exempt: true, layer, px, enlarge: guard(px) };
}

/** Output pixels a feature `metres` tall covers at `distance` (radial, as keel/lod measures it) in a view. */
export function featurePixels(view: LodView, metres: number, distance: number): number {
  return metres * pixelsPerMetre(view, distance);
}

/** Output pixels a feature `texels` tall in an atlas covers, when `texelsPerPixel` atlas texels fall on one output pixel. */
export function texelPixels(texels: number, texelsPerPixel: number): number {
  return texels / Math.max(texelsPerPixel, 1e-6);
}
