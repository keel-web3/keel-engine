export function bytes_add(a: Uint8Array): number { return a[0] + a[1]; }
export function bytes_mul(a: Uint8Array): number { return a[0] * a[1]; }
export function bytes_sub(a: Uint8Array): number { return a[0] - a[1]; }
export function ints_mul(a: Int32Array): number { return a[0] * a[1]; }
export function ints_add1(a: Int32Array): number { return a[0] + 1; }
export function words_add(a: Uint32Array): number { return a[0] + a[1]; }
export function floats_add(a: Float32Array): number { return a[0] + a[1]; }
export function floats_mul(a: Float32Array): number { return a[0] * a[1]; }
export function floats_half(a: Float32Array): number { return a[0] * 0.1; }
export function let_mul(): number { const n = 100000 * 100000; return n; }
export function let_add(): number { const n = 2000000000 + 2000000000; return n; }
export function ret_mul(): number { return 100000 * 100000; }
export function neg_zero(): number { return -0; }
export function neg_zero_let(): number { const x = -0; return 1 / x; }
export function neg_zero_mul(a: number): number { return 1 / (a * -0); }
export function count_half(n: number): number { let s = 0; for (let i = 0; i < n; i++) { s = s + 1; } return s; }
export function count_big(n: number): number { let s = 0; for (let i = 0; i < n; i++) { s = s + 1; } return s; }
export function sep(): number { return 1_000_000; }
export function binlit(): number { return 0b101; }
export function octlit(): number { return 0o17; }
export function bigint_lit(): number { return Number(10n); }
export const HEXC = 0xFFFFFFFF;
export function hexc(): number { return HEXC + 1; }
export const SMALL = 0.1;
export const BIG = 9007199254740993;
export function big(): number { return BIG; }
export function let_big(): number { const n = 3000000000; return n; }
export function mix3(a: number, b: number, c: number): number { return Math.min(a, b, c); }
export function round_half(a: number): number { return Math.floor(a / 2); }
export function len(a: Uint8Array): number { return a.length; }
export function product_big(a: number, b: number): number { return a * b; }
export function word_or(a: number): number { return a | 0; }
export function word_unsigned(a: number): number { return a >>> 0; }
export function word_bits(a: number, b: number): number { return (a & 255) | (b ^ 15); }
export function word_shift(a: number, n: number): number { return (a << 3) + (a >> n) + (a >>> 28); }
export function word_sum(a: number): number { return (a | 0) + (a | 0); }
export function word_imul(a: number, b: number): number { return Math.imul(a, b); }
export function word_clz(a: number): number { return Math.clz32(a); }
export function word_fround(a: number): number { return Math.fround(a) + 0.1; }
export function word_trunc(a: number): number { return 1 / Math.trunc(a); }
export function word_compare(a: number): number { return (a >>> 0) > (a | 0) ? 1 : 0; }
export function word_step(a: number): number { let h = a; h ^= h >>> 16; h |= 1; h <<= 2; return h >>> 0; }
