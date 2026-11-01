// Compiles the live GLSL ES 3.00 shaders in a real browser: no glslc exists, so WebGL2 is the compiler. For every shader and program:
// compile, link, and each std140 member's offset as the driver lays it out against the generated table (the table's block size is the
// driver's rounded up to a vec4, which set_uniforms may bind). Also runs the functions of
// exact.glsl on the GPU and compares them with JavaScript's Math.
//
//   node native/tools/meshpass/gen-shaders.mjs --gles --dump <dir>
//   node native/tools/meshpass/compile-gles.mjs <dir> [--browser <path>] [--angle metal|swiftshader] [--out <dir>]
//   node native/tools/meshpass/compile-gles.mjs --page <file.html> ...   runs a page instead, printing its <pre id="keel-result">
//
// Prints what the page found; fails when anything didn't compile, link or match. --out keeps a PNG a page returned.

import { spawnSync } from "node:child_process";
import { existsSync, mkdtempSync, readFileSync, rmSync, writeFileSync } from "node:fs";
import { homedir, tmpdir } from "node:os";
import { join } from "node:path";

const args = process.argv.slice(2);
const option = (name, fallback) => (args.includes(name) ? args[args.indexOf(name) + 1] : fallback);
const page = option("--page", null);
const angle = option("--angle", "metal");
const out = option("--out", null);
const browser = option("--browser", ["/Applications/Google Chrome.app/Contents/MacOS/Google Chrome", join(homedir(), "Library/Caches/ms-playwright/chromium-1248/chrome-mac-arm64/Chromium.app/Contents/MacOS/Chromium")].find(existsSync));
if (!browser) throw new Error("no browser: pass --browser");

function run(file) {
  const profile = mkdtempSync(join(process.env.TMPDIR ?? tmpdir(), "keel-gles-"));
  const r = spawnSync(browser, ["--headless=new", `--user-data-dir=${profile}`, "--no-first-run", "--disable-extensions", "--ignore-gpu-blocklist", "--enable-gpu", "--use-gl=angle", `--use-angle=${angle}`, "--enable-unsafe-swiftshader", "--virtual-time-budget=60000", "--dump-dom", `file://${file}`], { encoding: "utf8", timeout: 180000, maxBuffer: 256 * 1024 * 1024 });
  rmSync(profile, { recursive: true, force: true });
  const m = /<pre id="keel-result">([\s\S]*?)<\/pre>/.exec(r.stdout ?? "");
  if (!m) throw new Error(`no result from the page: ${(r.stderr ?? "").slice(-600)} ${r.error ?? ""}`);
  return m[1].replace(/&lt;/g, "<").replace(/&gt;/g, ">").replace(/&quot;/g, '"').replace(/&amp;/g, "&");
}

if (page) {
  const text = run(page);
  const png = /^PNG (.*)$/m.exec(text);
  console.log(text.replace(/^PNG .*$/m, `PNG ${png ? png[1].length : 0} base64 chars`));
  if (out && png) writeFileSync(join(out, "smoke-webgl2.png"), Buffer.from(png[1], "base64"));
  process.exit(/result: ok/.test(text) ? 0 : 1);
}

const dir = args.find((a) => !a.startsWith("--") && existsSync(join(a, "set.json")));
if (!dir) throw new Error("usage: compile-gles.mjs <dump dir>");
const set = JSON.parse(readFileSync(join(dir, "set.json"), "utf8"));

/** Each function: GLSL calling it on x and y, the JavaScript it should match, and inputs. */
const MATHS = `
const range = (lo, hi, n) => Array.from({ length: n }, (_, i) => lo + (hi - lo) * (i + 0.5) / n);
const TESTS = [
  ["ksin", "ksin(x)", Math.sin, range(-20, 20, 512)], ["kcos", "kcos(x)", Math.cos, range(-20, 20, 512)], ["ktan", "ktan(x)", Math.tan, range(-1.4, 1.4, 512)],
  ["katan", "katan(x)", Math.atan, range(-40, 40, 512)], ["kasin", "kasin(x)", Math.asin, range(-0.99, 0.99, 512)], ["kacos", "kacos(x)", Math.acos, range(-0.99, 0.99, 512)],
  ["katan2", "katan2(x, y)", Math.atan2, range(-7, 7, 512), (i) => Math.sin(i * 1.7) * 5],
  ["kexp", "kexp(x)", Math.exp, range(-20, 20, 512)], ["kexp2", "kexp2(x)", (x) => 2 ** x, range(-20, 20, 512)], ["klog", "klog(x)", Math.log, range(0.001, 900, 512)], ["klog2", "klog2(x)", Math.log2, range(0.001, 900, 512)],
  ["kpow", "kpow(x, y)", Math.pow, range(0.01, 20, 512), (i) => (i % 7) * 0.45 - 1], ["ksqrt", "ksqrt(x)", Math.sqrt, range(0.0001, 5000, 512)], ["kinversesqrt", "kinversesqrt(x)", (x) => 1 / Math.sqrt(x), range(0.001, 5000, 512)],
];
function exact(gl, source) {
  const out = [];
  if (!gl.getExtension("EXT_color_buffer_float")) return [{ name: "no EXT_color_buffer_float: maths not run" }];
  const sections = new Map();
  let current = null;
  for (const l of source.split("\\n")) {
    const m = /^\\/\\/@ (\\w+)/.exec(l);
    if (m) { current = m[1]; sections.set(current, ""); } else if (current && !l.startsWith("//")) sections.set(current, sections.get(current) + l + "\\n");
  }
  const all = [...sections.values()].filter((_, i) => [...sections.keys()][i] !== "ktexarray").join("");
  const compile = (type, text) => { const s = gl.createShader(type); gl.shaderSource(s, text); gl.compileShader(s); if (!gl.getShaderParameter(s, gl.COMPILE_STATUS)) throw new Error(gl.getShaderInfoLog(s)); return s; };
  const vs = compile(gl.VERTEX_SHADER, "#version 300 es\\nvoid main() { vec2 p = vec2(gl_VertexID == 1 ? 3.0 : -1.0, gl_VertexID == 2 ? 3.0 : -1.0); gl_Position = vec4(p, 0.0, 1.0); }");
  const target = gl.createTexture(), input = gl.createTexture(), fb = gl.createFramebuffer();
  gl.bindTexture(gl.TEXTURE_2D, target);
  gl.texImage2D(gl.TEXTURE_2D, 0, gl.RGBA32F, 512, 1, 0, gl.RGBA, gl.FLOAT, null);
  gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MIN_FILTER, gl.NEAREST);
  gl.bindFramebuffer(gl.FRAMEBUFFER, fb);
  gl.framebufferTexture2D(gl.FRAMEBUFFER, gl.COLOR_ATTACHMENT0, gl.TEXTURE_2D, target, 0);
  gl.viewport(0, 0, 512, 1);
  gl.bindVertexArray(gl.createVertexArray());
  for (const [name, call, f, xs, ys] of TESTS) {
    const fs = compile(gl.FRAGMENT_SHADER, "#version 300 es\\nprecision highp float;\\nprecision highp int;\\nprecision highp sampler2D;\\nprecision highp sampler2DArray;\\n" + all + "uniform sampler2D uIn;\\nout vec4 o;\\nvoid main() { vec4 t = texelFetch(uIn, ivec2(gl_FragCoord.xy), 0); float x = t.x, y = t.y; o = vec4(" + call + ", 0.0, 0.0, 1.0); }");
    const p = gl.createProgram();
    gl.attachShader(p, vs); gl.attachShader(p, fs); gl.linkProgram(p);
    if (!gl.getProgramParameter(p, gl.LINK_STATUS)) { out.push({ name, error: gl.getProgramInfoLog(p) }); continue; }
    const data = new Float32Array(512 * 4);
    xs.forEach((x, i) => { data[i * 4] = x; data[i * 4 + 1] = ys ? ys(i) : 0; });
    gl.bindTexture(gl.TEXTURE_2D, input);
    gl.texImage2D(gl.TEXTURE_2D, 0, gl.RGBA32F, 512, 1, 0, gl.RGBA, gl.FLOAT, data);
    gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MIN_FILTER, gl.NEAREST);
    gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MAG_FILTER, gl.NEAREST);
    gl.useProgram(p);
    gl.drawArrays(gl.TRIANGLES, 0, 3);
    const got = new Float32Array(512 * 4);
    gl.readPixels(0, 0, 512, 1, gl.RGBA, gl.FLOAT, got);
    let worst = 0, at = 0;
    xs.forEach((_, i) => {
      const want = f(data[i * 4], data[i * 4 + 1]);
      // (In units of float's last place at the answer, floored at a small absolute size: near a zero of sin the answer is small and an absolute error is what counts.)
      const ulp = Math.max(Math.abs(want), 1e-3) * 1.1920929e-7;
      const e = Math.abs(got[i * 4] - want) / ulp;
      if (!(e <= worst)) { worst = e; at = i; }
    });
    out.push({ name, worstUlps: Number(worst.toFixed(2)), at: data[at * 4], got: got[at * 4], want: f(data[at * 4], data[at * 4 + 1]) });
  }
  return out;
}
`;

const html = `<!doctype html><meta charset="utf-8"><body><canvas id="c"></canvas><script>
const SET = ${JSON.stringify(set).replace(/</g, "\\u003c")};
const EXACT = ${JSON.stringify(readFileSync(new URL("../../gpu/shaders_gles/exact.glsl", import.meta.url), "utf8")).replace(/</g, "\\u003c")};
${MATHS}
const r = { renderer: "", version: "", compiled: 0, compileFailed: [], linked: 0, linkFailed: [], offsets: 0, offsetsWrong: [], maths: [] };
const gl = document.getElementById("c").getContext("webgl2");
if (!gl) r.renderer = "no WebGL2";
else {
  const info = gl.getExtension("WEBGL_debug_renderer_info");
  r.renderer = info ? gl.getParameter(info.UNMASKED_RENDERER_WEBGL) : gl.getParameter(gl.RENDERER) + " (masked)";
  r.version = gl.getParameter(gl.VERSION);
  const shaders = new Map();
  for (const s of SET.shaders) {
    const h = gl.createShader(s.stage === "vert" ? gl.VERTEX_SHADER : gl.FRAGMENT_SHADER);
    gl.shaderSource(h, s.glsl);
    gl.compileShader(h);
    if (gl.getShaderParameter(h, gl.COMPILE_STATUS)) r.compiled++;
    else r.compileFailed.push(s.id + ": " + gl.getShaderInfoLog(h).slice(0, 400));
    shaders.set(s.id, h);
  }
  for (const [v, f] of SET.programs) {
    const p = gl.createProgram();
    gl.attachShader(p, shaders.get(v));
    gl.attachShader(p, shaders.get(f));
    gl.linkProgram(p);
    if (!gl.getProgramParameter(p, gl.LINK_STATUS)) { r.linkFailed.push(v + " + " + f + ": " + gl.getProgramInfoLog(p).slice(0, 400)); continue; }
    r.linked++;
    for (const [id, block, inst] of [[v, "KeelVertex", "kv"], [f, "KeelFragment", "kf"]]) {
      const s = SET.shaders.find((x) => x.id === id);
      if (!s.fields.length) continue;
      const names = s.fields.map((m) => block + "." + m.name + (m.count ? "[0]" : ""));
      const indices = gl.getUniformIndices(p, names);
      const offsets = gl.getActiveUniforms(p, indices, gl.UNIFORM_OFFSET);
      const strides = gl.getActiveUniforms(p, indices, gl.UNIFORM_ARRAY_STRIDE);
      s.fields.forEach((m, i) => {
        r.offsets++;
        if (offsets[i] !== m.offset || (m.count && strides[i] !== m.stride)) r.offsetsWrong.push(id + "." + m.name + ": driver " + offsets[i] + "/" + strides[i] + ", table " + m.offset + "/" + m.stride);
      });
      const index = gl.getUniformBlockIndex(p, block);
      if (index !== gl.INVALID_INDEX) { const size = gl.getActiveUniformBlockParameter(p, index, gl.UNIFORM_BLOCK_DATA_SIZE); if (size > s.size || s.size - size >= 16) r.offsetsWrong.push(id + " block size: driver " + size + ", table " + s.size); }
    }
  }
  try { r.maths = exact(gl, EXACT); } catch (e) { r.maths = [{ name: "exact.glsl", error: String(e).slice(0, 600) }]; }
}
const pre = document.createElement("pre"); pre.id = "keel-result"; pre.textContent = JSON.stringify(r, null, 1); document.body.appendChild(pre);
</script>`;
const file = join(mkdtempSync(join(process.env.TMPDIR ?? tmpdir(), "keel-gles-page-")), "compile.html");
writeFileSync(file, html);
const r = JSON.parse(run(file));
console.log(`browser ${browser}\nrenderer ${r.renderer}\nversion ${r.version}\nshaders compiled ${r.compiled} of ${set.shaders.length}\nprograms linked ${r.linked} of ${set.programs.length}\nstd140 members checked ${r.offsets}, wrong ${r.offsetsWrong.length}`);
for (const line of [...r.compileFailed, ...r.linkFailed, ...r.offsetsWrong]) console.log(`  ${line}`);
for (const m of r.maths) console.log(`  ${m.name}: ${m.error ?? m.worstUlps + " ulps worst" + (m.at !== undefined ? ` (at ${m.at}: got ${m.got}, want ${m.want})` : "")}`);
process.exit(r.compiled === set.shaders.length && r.linked === set.programs.length && !r.offsetsWrong.length ? 0 : 1);
