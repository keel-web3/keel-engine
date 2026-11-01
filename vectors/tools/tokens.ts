// The typed tokens of keel-vectors@1 (format: ../README.md), shared by every ops file.

export type Tokens = string[];
export type Op = (input: Tokens) => Tokens;

export function d(x: number): string {
  if (Number.isNaN(x)) return "d:nan";
  const b = Buffer.alloc(8);
  b.writeDoubleBE(x);
  return `d:${b.toString("hex")}`;
}
export function dOf(token: string): number {
  return token === "d:nan" ? Number.NaN : Buffer.from(token.slice(2), "hex").readDoubleBE();
}
export const u = (x: number | bigint): string => `u:${x}`;
export const uOf = (token: string): number => Number(token.slice(2));
export const s = (text: string): string =>
  `s:${[...Buffer.from(text, "utf8")].map((b) => (/[A-Za-z0-9\-_.:]/.test(String.fromCharCode(b)) ? String.fromCharCode(b) : `%${b.toString(16).toUpperCase().padStart(2, "0")}`)).join("")}`;
export const sOf = (token: string): string => Buffer.from(token.slice(2).replace(/%([0-9A-F]{2})/g, (_, h: string) => String.fromCharCode(Number.parseInt(h, 16))), "latin1").toString("utf8");
