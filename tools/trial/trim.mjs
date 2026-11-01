// What ships in a dual envelope: the part cut down to the kernels that earned their place, and the glue cut to match.
// The trial's repeat entries and every kernel that lost go, so a part holds only code that a host calls.
import { execFileSync } from "node:child_process";
import { readFileSync, writeFileSync } from "node:fs";
import { createRequire } from "node:module";
import { join } from "node:path";

const require = createRequire(import.meta.url);

/** The glue's source with only the named overrides left. Everything they no longer use is dropped by the bundler. */
export function trimGlue(root, source, keep) {
  const ts = require(join(root, "node_modules/typescript"));
  const file = ts.createSourceFile("glue.mjs", source, ts.ScriptTarget.ES2022, true, ts.ScriptKind.JS);
  const cuts = [];
  let found = false;
  const objectOf = (node) => {
    if (ts.isObjectLiteralExpression(node)) return node;
    if (ts.isParenthesizedExpression(node)) return objectOf(node.expression);
    if (ts.isBlock(node)) { const r = node.statements.find(ts.isReturnStatement); return r?.expression ? objectOf(r.expression) : null; }
    return null;
  };
  const visit = (node) => {
    if (ts.isVariableDeclaration(node) && node.name.getText() === "overrides" && node.initializer && ts.isArrowFunction(node.initializer)) {
      const object = objectOf(node.initializer.body);
      if (!object) throw new Error("the glue's overrides isn't an object literal");
      found = true;
      for (const p of object.properties) {
        const name = p.name?.getText().replace(/["']/g, "");
        if (name === undefined) throw new Error("the glue's overrides has a spread");
        if (!keep.includes(name)) cuts.push([p.getFullStart(), p.getEnd()]);
      }
      const list = object.properties;
      void list;
    }
    ts.forEachChild(node, visit);
  };
  visit(file);
  if (!found) throw new Error("no overrides in the glue");
  let out = source;
  for (const [a, b] of cuts.reverse()) {
    let end = b;
    while (/[\s]/.test(out[end] ?? "")) end += 1;
    if (out[end] === ",") end += 1;
    out = out.slice(0, a) + out.slice(end);
  }
  return out;
}

export const exportsUsed = (glue) => [...new Set(glue.match(/\bkp_[a-z0-9_]+/g) ?? [])];

function uleb(bytes, at) {
  let value = 0, shift = 0, b;
  do { b = bytes[at]; at += 1; value += (b & 0x7f) * 2 ** shift; shift += 7; } while (b & 0x80);
  return [value, at];
}
const toUleb = (n) => { const o = []; do { let b = n & 0x7f; n = Math.floor(n / 128); if (n) b |= 0x80; o.push(b); } while (n); return o; };

/** The module with only these exports left. wasm-opt then removes whatever nothing reaches. */
export function trimExports(wasm, keep) {
  let at = 8;
  const head = wasm.subarray(0, 8), parts = [head];
  while (at < wasm.length) {
    const id = wasm[at];
    const [size, body] = uleb(wasm, at + 1);
    const end = body + size;
    if (id !== 7) { parts.push(wasm.subarray(at, end)); at = end; continue; }
    let [count, p] = uleb(wasm, body);
    const kept = [];
    for (let i = 0; i < count; i += 1) {
      const start = p;
      const [length, q] = uleb(wasm, p);
      const name = Buffer.from(wasm.subarray(q, q + length)).toString("utf8");
      p = q + length + 1;
      [, p] = uleb(wasm, p);
      if (keep.has(name)) kept.push(wasm.subarray(start, p));
    }
    const payload = Buffer.concat([Buffer.from(toUleb(kept.length)), ...kept]);
    parts.push(Buffer.from([7, ...toUleb(payload.length)]), payload);
    at = end;
  }
  return Buffer.concat(parts);
}

export function shrink(input, output, keepExports, flag = "-O3") {
  const binaryen = execFileSync("em-config", ["BINARYEN_ROOT"], { encoding: "utf8" }).trim();
  const keep = new Set(["memory", "_initialize", "kp_alloc", "kp_free", "kp_out_ptr", "kp_out_len", "kp_error_ptr", "kp_error_len", "kp_nop", ...keepExports]);
  writeFileSync(output, trimExports(readFileSync(input), keep));
  execFileSync(join(binaryen, "bin/wasm-opt"), [output, "-o", output, "--all-features", flag, "--remove-unused-module-elements", "--strip-debug", "--strip-producers"], { stdio: "pipe" });
}
