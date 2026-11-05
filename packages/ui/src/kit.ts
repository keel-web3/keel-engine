// UI kits (M18, the `keel/ui:kit` recipe in generators.json): a theme, a family and a seed give a game's whole UI kit --
// the frames, fills, dividers, icons and cursors its widgets draw with. This is the recipe in TS; molten's C++ twin is
// compiler/src/ui_kit.hpp, and the two write the same keel-ui-kit@1 bytes (compiler/test/ui/kit.mjs holds them to it).
// Everything a kit is comes from this package: frameShape and frameTemplate (frames.ts) make each piece's role
// template, the colours are frameColours' roles from the theme's own colours, the fills are frames.ts's with chrome.ts's
// Bayer dither, and the icons are iconMask's grammar in an iconfamily.ts family, shaded as shadeIcon shades them. The
// masks are drawn here with the float rasteriser, so compiler/tools/ui_kit.mjs pins them (KIT_ART) for the C++.
//
//   const kit = generateKit({ family: "scifi", seed: 7, theme })   // theme: the layer's 18 values (KIT_THEME)
//   kitJson(kit)                                                     // keel-ui-kit@1

import { frameShape, frameTemplate } from "./frames.ts";
import type { FrameShape } from "./frames.ts";
import { iconMask } from "./icons.ts";
import { crisp, rasterize } from "./raster.ts";
import type { Contour } from "./raster.ts";
import type { Corner, Fill, Theme } from "./theme.ts";

export const KIT_RECIPE = "keel/ui:kit";
export const KIT_VERSIONS = [1] as const;
export const KIT_FAMILIES = ["clean", "scifi", "fantasy", "pixel"] as const;
export type KitFamily = (typeof KIT_FAMILIES)[number];
/** The layer's theme keys, in order (molten's `theme`), and its defaults. */
export const KIT_THEME_KEYS = ["ink", "dim", "surface", "raised", "accent", "good", "bad", "line", "shade", "gap", "pad", "radius", "border", "text", "title", "small", "outline", "shadow"] as const;
export const KIT_THEME: readonly number[] = [0xe8eef6, 0x93a1b5, 0x161d2a, 0x25324a, 0xffb347, 0x6fdc8c, 0xff6b6b, 0x3a4a66, 0xa0000000, 8, 12, 6, 2, 22, 34, 16, 0, 0];
export const KIT_ICONS = ["check", "close", "menu", "settings", "pause", "play", "health", "alert", "chat", "timer"] as const;
const ICON_FAMILIES = ["plain", "crystalline", "arcane"] as const;
const ICON_SIZE = 16, ICON_VARIANTS = 4, POINTER_SIZE = 12, POINTER_VARIANTS = 4, TARGET_SIZE = 15, TARGET_VARIANTS = 2;
const CORNERS: readonly Corner[] = ["flat", "bevel", "inset", "notched", "rivets", "glow", "round"];
const FILLS: readonly Fill[] = ["solid", "dither", "gradient", "scan"];
const DIVIDERS = ["plain", "notched", "diamond", "dashed"] as const;
const TONES = ["accent", "good", "bad", "ink"] as const;
const ICON_TONES = [1, 2, 3, 3, 0, 0, 2, 0, 3, 0];
const ROLE_COUNT = 14;
const R = { none: 0, outline: 1, border: 2, borderLight: 3, borderDark: 4, bevelLight: 5, bevelDark: 6, inner: 7, fill: 8, glow: 9, shadow: 10, rivetLight: 11, rivetMid: 12, rivetDark: 13 } as const;

// --- The masks (pinned for the C++ by compiler/tools/ui_kit.mjs). ---

const maskOf = (shapes: readonly Contour[], n: number): Uint8Array => crisp(rasterize(shapes.map((c) => c.map((v) => v * n)), n, n), n, n, { threshold: 0.45 });

/** cursors.ts's pointer, at a variant's tail, slant and notch. */
function pointerMask(v: number): Uint8Array {
  const slant = 0.2 + (0.1 * v) / 3, tail = 0.52 + (0.14 * v) / 3, notch = 0.55 + (0.15 * v) / 3;
  const arrow: Contour = [0.04, 0.02, 0.04, 0.9, 0.04 + slant, 0.9 - slant * 0.9, 0.04 + slant + 0.16, 0.98, 0.04 + slant + 0.32, 0.9, 0.04 + slant + 0.18, notch + 0.06, tail + 0.12, notch];
  return maskOf([arrow], POINTER_SIZE);
}
/** cursors.ts's crosshair: a ring (with a gap each way for the second variant), four ticks and a centre dot. */
function targetMask(v: number): Uint8Array {
  const n = TARGET_SIZE, c = (n - 1) / 2, r = c - 1.5, ringGap = v + 1;
  const m = new Uint8Array(n * n);
  for (let y = 0; y < n; y += 1) for (let x = 0; x < n; x += 1) {
    const d = Math.hypot(x - c, y - c);
    const onAxis = x === c || y === c;
    if (Math.abs(d - r) < 0.62 && !(onAxis && ringGap > 1)) m[y * n + x] = 1;
    if (onAxis && d >= r - 2.5 && d <= r + 1.2 && d > 2) m[y * n + x] = 1;
    if (d < 0.6) m[y * n + x] = 1;
  }
  return m;
}

/** Every mask a kit can take: [icon family][icon][variant], the pointer's variants and the crosshair's. */
export const KIT_ART = (() => {
  const icons: Uint8Array[] = [];
  for (const family of ICON_FAMILIES) for (const name of KIT_ICONS) for (let v = 0; v < ICON_VARIANTS; v += 1) icons.push(iconMask(name, ICON_SIZE, `kit/${v}`, undefined, 1, family));
  const pointers = Array.from({ length: POINTER_VARIANTS }, (_, v) => pointerMask(v));
  const targets = Array.from({ length: TARGET_VARIANTS }, (_, v) => targetMask(v));
  return { icons, pointers, targets, sizes: { icon: ICON_SIZE, pointer: POINTER_SIZE, target: TARGET_SIZE } };
})();

// --- Whole maths: the streams, the digests and the colours, as ui_kit.hpp has them. ---

function stream(seed: number, name: string): () => number {
  let h = 2166136261;
  for (const b of new TextEncoder().encode(`keel/ui/kit/${name}`)) h = Math.imul(h ^ b, 16777619) >>> 0;
  let s = (h ^ seed) >>> 0;
  return () => {
    s = (s + 0x6d2b79f5) >>> 0;
    let t = s;
    t = Math.imul(t ^ (t >>> 15), t | 1) >>> 0;
    t = (t ^ (t + Math.imul(t ^ (t >>> 7), t | 61))) >>> 0;
    return (t ^ (t >>> 14)) >>> 0;
  };
}
const pick = <T>(seed: number, name: string, from: readonly T[]): T => from[stream(seed, name)() % from.length]!;

function fnv64(bytes: Iterable<number>): bigint {
  let h = 0xcbf29ce484222325n;
  for (const b of bytes) h = ((h ^ BigInt(b)) * 0x100000001b3n) & 0xffffffffffffffffn;
  return h;
}
const hex64 = (v: bigint): string => v.toString(16).padStart(16, "0");
const fnvText = (s: string): string => hex64(fnv64(new TextEncoder().encode(s)));

const argb = (c: number): number => (c > 0xffffff ? c : (c | 0xff000000) >>> 0);
const opaque = (c: number): number => (argb(c) | 0xff000000) >>> 0;
function mix(a: number, b: number, t: number): number {
  let out = (a & 0xff000000) >>> 0;
  for (let s = 0; s <= 16; s += 8) {
    const x = (a >>> s) & 255, y = (b >>> s) & 255;
    out = (out | (((x * (256 - t) + y * t + 128) >> 8) << s)) >>> 0;
  }
  return out;
}
const BLACK = 0xff000000, WHITE = 0xffffffff;
const lightTone = (c: number): boolean => ((((c >>> 16) & 255) * 2 + ((c >>> 8) & 255) * 5 + (c & 255)) >> 3) > 128;
const ramp4 = (c: number): number[] => [mix(c, BLACK, 144), mix(c, BLACK, 72), c, mix(c, WHITE, 96)];

interface Ramps { s: number[]; a: number[]; good: number[]; bad: number[]; ink: number[]; outline: number; shade: number; light: boolean }
function rampsOf(t: readonly number[], family: number): Ramps {
  const surface = opaque(t[2]!), raised = opaque(t[3]!), ink = opaque(t[0]!);
  const s = [mix(surface, BLACK, 160), mix(surface, BLACK, 72), surface, raised, mix(raised, ink, 64), mix(raised, ink, 128)];
  const a = ramp4(opaque(t[4]!));
  return { s, a, good: ramp4(opaque(t[5]!)), bad: ramp4(opaque(t[6]!)), ink: ramp4(ink), outline: family === 1 ? a[0]! : s[0]!, shade: argb(t[8]!), light: lightTone(surface) };
}

const PIECES = ["panel", "dialog", "button", "button.focus", "button.off", "slot", "slot.focus", "bar.track", "bar.fill", "bar.low", "tooltip", "alert", "knob", "divider"] as const;
const PIECE_KIND = ["panel", "panel", "button", "button", "button", "inset", "inset", "inset", "header", "header", "tooltip", "tooltip", "button", "header"] as const;
const PIECE_STATE = ["normal", "normal", "normal", "active", "disabled", "normal", "active", "normal", "normal", "normal", "normal", "normal", "primary", "normal"] as const;

/** frames.ts frameColours' roles from the kit's ramps, with the fill's kind and level (16ths); role 0 holds the fill's other colour. */
function coloursOf(p: Ramps, fill: number, level: number, piece: number): { role: number[]; fill: number; level: number } {
  const s = p.s, a = p.a;
  const r = new Array<number>(ROLE_COUNT).fill(0);
  r[R.outline] = p.outline; r[R.border] = s[1]!; r[R.borderLight] = s[4]!; r[R.borderDark] = s[1]!; r[R.bevelLight] = s[3]!; r[R.bevelDark] = s[1]!; r[R.inner] = s[0]!;
  r[R.fill] = s[2]!; r[R.glow] = a[2]!; r[R.shadow] = p.shade; r[R.rivetLight] = s[5]!; r[R.rivetMid] = s[3]!; r[R.rivetDark] = s[0]!;
  let alt = s[1]!;
  let f = fill, l = level;
  if (p.light) { r[R.border] = s[3]!; r[R.borderDark] = s[1]!; r[R.bevelLight] = s[5]!; r[R.bevelDark] = s[3]!; r[R.inner] = s[1]!; alt = s[3]!; }
  const kind = PIECE_KIND[piece], state = PIECE_STATE[piece];
  const accentBorder = (ramp: number[]): void => { r[R.border] = ramp[2]!; r[R.borderLight] = ramp[3]!; r[R.borderDark] = ramp[1]!; };
  if (kind === "header") { r[R.fill] = s[3]!; alt = s[2]!; f = fill === 3 ? 3 : 0; }
  else if (kind === "inset") { r[R.fill] = p.light ? s[4]! : s[0]!; alt = p.light ? s[3]! : s[1]!; r[R.bevelLight] = s[3]!; r[R.bevelDark] = s[0]!; f = 0; l = 0; }
  else if (kind === "tooltip") { r[R.fill] = s[1]!; alt = s[0]!; r[R.border] = a[1]!; f = 0; }
  else if (kind === "button") {
    r[R.fill] = s[3]!; alt = s[2]!; r[R.bevelLight] = s[4]!; r[R.bevelDark] = s[1]!; r[R.border] = s[1]!; f = fill === 3 ? 3 : fill === 2 ? 2 : 0; l = 5;
    if (state === "disabled") { r[R.fill] = s[2]!; alt = s[1]!; r[R.bevelLight] = s[2]!; r[R.bevelDark] = s[1]!; r[R.border] = s[1]!; f = 1; l = 8; }
    else if (state === "active") { accentBorder(a); r[R.outline] = a[0]!; r[R.glow] = a[2]!; }
    else if (state === "primary") { r[R.fill] = a[1]!; alt = a[0]!; r[R.bevelLight] = a[3]!; r[R.bevelDark] = a[0]!; r[R.border] = a[0]!; r[R.borderLight] = a[3]!; r[R.borderDark] = a[0]!; }
  }
  if (piece === 1 || piece === 11) accentBorder(a);
  if (piece === 6) { accentBorder(a); r[R.outline] = a[0]!; }
  if (piece === 8 || piece === 9) {
    const g = piece === 8 ? p.good : p.bad;
    r[R.fill] = g[2]!; alt = g[1]!; r[R.border] = g[1]!; r[R.bevelLight] = g[3]!; r[R.bevelDark] = g[0]!; r[R.outline] = g[0]!;
  }
  if (piece === 13) { r[R.border] = s[0]!; r[R.borderLight] = s[4]!; r[R.glow] = a[2]!; }
  r[R.none] = alt;
  return { role: r, fill: f, level: l };
}

/** icons.ts shadeIcon (solid) as roles: 1 outline, 2 shade, 3 face, 4 light, 5 shine; n + 2 a side. */
export function shadeRoles(mask: Uint8Array, n: number): Uint8Array {
  const S = n + 2;
  const out = new Uint8Array(S * S);
  const at = (x: number, y: number): number => (x >= 0 && y >= 0 && x < n && y < n ? mask[y * n + x]! : 0);
  let shine = -1;
  for (let y = -1; y <= n; y += 1) for (let x = -1; x <= n; x += 1) {
    const o = (y + 1) * S + (x + 1);
    if (!at(x, y)) { if (at(x - 1, y) || at(x + 1, y) || at(x, y - 1) || at(x, y + 1)) out[o] = 1; continue; }
    const tl = !at(x - 1, y) || !at(x, y - 1), br = !at(x + 1, y) || !at(x, y + 1);
    out[o] = tl && br ? 4 : br ? 2 : tl ? 4 : 3;
    if (shine < 0 && tl && !br && at(x + 1, y) && at(x, y + 1)) shine = o;
  }
  if (shine >= 0 && n >= 10) out[shine] = 5;
  return out;
}

// --- The kit. ---

export interface KitOptions {
  readonly family: KitFamily;
  /** 0 .. 4294967295. */
  readonly seed: number;
  readonly version?: number;
  /** The layer's 18 theme values (KIT_THEME_KEYS); left out, its defaults. */
  readonly theme?: readonly number[];
}
interface KitIcon { name: string; kind: "icon" | "cursor"; tone: number; variant: number; size: number; hot?: [number, number]; roles: Uint8Array }
export interface Kit {
  readonly version: number;
  readonly family: KitFamily;
  readonly seed: number;
  readonly theme: readonly number[];
  readonly key: string;
  readonly frame: FrameShape;
  readonly fill: Fill;
  readonly level: number;
  readonly divider: (typeof DIVIDERS)[number];
  readonly pixel: boolean;
  readonly icons: readonly KitIcon[];
  /** The kit's JSON, keel-ui-kit@1, and its digest. */
  readonly json: string;
  readonly digest: string;
}

/** A kit from its recipe's inputs: the same inputs give the same kit (and the same bytes as molten's). */
export function generateKit(o: KitOptions): Kit {
  const version = o.version ?? 1;
  if (!(KIT_VERSIONS as readonly number[]).includes(version)) throw new RangeError(`keel/ui:kit makes versions ${KIT_VERSIONS.join(", ")}, not ${version}`);
  const family = KIT_FAMILIES.indexOf(o.family);
  if (family < 0) throw new RangeError(`No kit family "${o.family}" (known: ${KIT_FAMILIES.join(", ")}).`);
  const seed = o.seed >>> 0;
  const theme = [...(o.theme ?? KIT_THEME)].slice(0, 18);
  while (theme.length < 18) theme.push(KIT_THEME[theme.length]!);
  const corners = [["round", "round", "flat"], ["notched", "glow", "bevel"], ["rivets", "round", "bevel"], ["flat", "bevel", "inset", "notched"]] as const;
  const corner = pick(seed, "corner", corners[family]!) as Corner;
  const pixel = family === 3;
  const radius = Math.min(24, Math.max(0, theme[11]!)), border = Math.min(6, Math.max(1, theme[12]!));
  const f = { corner, radius: pixel ? Math.min(4, Math.trunc(radius / 2)) : corner === "notched" ? Math.max(2, Math.trunc(radius / 2) + 1) : radius, border: pixel ? 1 : border, bevel: 0, inner: false, glow: 0, shadow: 0, rivets: 0, sunk: false };
  let fill: number, divider: number;
  if (family === 0) { f.shadow = pick(seed, "shadow", [0, 1]); fill = pick(seed, "fill", [0, 2]); divider = 0; }
  else if (family === 1) { f.bevel = pick(seed, "bevel", [0, 1]); f.inner = pick(seed, "inner", [1, 0]) !== 0; f.glow = pick(seed, "glow", [1, 2]); fill = pick(seed, "fill", [3, 2, 0]); divider = 1; }
  else if (family === 2) { f.bevel = pick(seed, "bevel", [1, 2]); f.inner = true; f.shadow = pick(seed, "shadow", [1, 2]); f.rivets = corner === "rivets" ? pick(seed, "rivets", [6, 8]) : 0; fill = pick(seed, "fill", [1, 2]); divider = 2; }
  else { f.bevel = pick(seed, "bevel", [0, 1]); f.inner = pick(seed, "inner", [0, 1]) !== 0; f.shadow = pick(seed, "shadow", [0, 1]); fill = pick(seed, "fill", [0, 1]); divider = 3; }
  const level = fill === 1 ? pick(seed, "level", [3, 4, 5]) : 4;
  const iconFamily = family === 1 ? 1 : family === 2 ? 2 : 0;
  const icons: KitIcon[] = KIT_ICONS.map((name, i) => {
    const variant = stream(seed, `icon/${name}`)() % ICON_VARIANTS;
    return { name: `icon.${name}`, kind: "icon", tone: ICON_TONES[i]!, variant, size: ICON_SIZE + 2, roles: shadeRoles(KIT_ART.icons[(iconFamily * KIT_ICONS.length + i) * ICON_VARIANTS + variant]!, ICON_SIZE) };
  });
  const pv = stream(seed, "cursor/pointer")() % POINTER_VARIANTS, tv = stream(seed, "cursor/target")() % TARGET_VARIANTS, c = (TARGET_SIZE - 1) / 2;
  icons.push({ name: "cursor.pointer", kind: "cursor", tone: 3, variant: pv, size: POINTER_SIZE + 2, hot: [1, 1], roles: shadeRoles(KIT_ART.pointers[pv]!, POINTER_SIZE) });
  icons.push({ name: "cursor.target", kind: "cursor", tone: 0, variant: tv, size: TARGET_SIZE + 2, hot: [c + 1, c + 1], roles: shadeRoles(KIT_ART.targets[tv]!, TARGET_SIZE) });
  const key = fnvText(`keel/ui:kit@${version}|${o.family}|${seed}|${theme.join(",")}`);

  // keel-ui-kit@1, in ui_kit.hpp's key order.
  const sh = (s: FrameShape, sunk: boolean): string => `{"corner":"${s.corner}","radius":${s.radius},"border":${s.border},"bevel":${s.bevel},"inner":${s.inner},"glow":${s.glow},"shadow":${s.shadow},"rivets":${s.rivets}${sunk ? `,"sunk":${s.sunk}` : ""}}`;
  const colour = (c: number): string => `#${(c & 0xffffff).toString(16).padStart(6, "0")}${(c >>> 24).toString(16).padStart(2, "0")}`;
  const ramps = rampsOf(theme, family);
  const frameTheme = { frame: { ...f, fill: FILLS[fill]!, screen: "bayer4" } } as unknown as Theme;
  let text = `{"schema":"keel-ui-kit@1","recipe":"${KIT_RECIPE}","version":${version},"family":"${o.family}","seed":${seed},"key":"${key}","theme":[${theme.join(",")}],"frame":${sh(f, false)},"fill":{"kind":"${FILLS[fill]}","level":${level}},"divider":"${DIVIDERS[divider]}","pixel":${pixel},"pieces":[`;
  PIECES.forEach((name, p) => {
    const col = coloursOf(ramps, fill, level, p);
    text += `${p ? "," : ""}{"name":"${name}","kind":"${p === 13 ? "divider" : "frame"}"`;
    if (p !== 13) {
      const s = frameShape(frameTheme, PIECE_KIND[p]!, PIECE_STATE[p]!);
      const t = frameTemplate(s);
      text += `,"of":"${PIECE_KIND[p]}","state":"${PIECE_STATE[p]}","shape":${sh(s, true)},"size":${t.size},"template":"${hex64(fnv64(t.roles))}","fill":"${FILLS[col.fill]}","level":${col.level}`;
    } else {
      text += `,"style":"${DIVIDERS[divider]}"`;
    }
    text += `,"colours":[${col.role.map((c) => `"${colour(c)}"`).join(",")}]}`;
  });
  const roles = (r: Uint8Array): string => Array.from(r, (v) => String(v)).join("");
  for (const ic of icons) text += `,{"name":"${ic.name}","kind":"${ic.kind}","tone":"${TONES[ic.tone]}","variant":${ic.variant},"size":${ic.size}${ic.hot ? `,"hot":[${ic.hot[0]},${ic.hot[1]}]` : ""},"roles":"${roles(ic.roles)}"}`;
  const digest = fnvText(text + "]");
  text += `],"digest":"${digest}"}`;
  return { version, family: o.family, seed, theme, key, frame: { ...f, corner: CORNERS[CORNERS.indexOf(corner)]! }, fill: FILLS[fill]!, level, divider: DIVIDERS[divider]!, pixel, icons, json: text, digest };
}

/** keel-ui-kit@1. */
export const kitJson = (kit: Kit): string => kit.json;
