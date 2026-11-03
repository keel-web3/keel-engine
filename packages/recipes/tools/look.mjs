#!/usr/bin/env node
// Look at a recipe: check it, describe it, and render it from named views (and an animation as a strip of frames)
// into PNGs and one contact sheet, headless. What an agent runs to see what it made before calling it done.
//
//   node packages/recipes/tools/look.mjs <recipe.json> [options]
//     --views front,left,top,three-quarter   named views, turntable:N, or yaw/pitch as "40/20" (default: the usual six)
//     --animation walk [--frames 8]          an animation, as a strip of frames (from --strip-view, default three-quarter)
//     --at 0.3                               draw the views at this time in the animation (default: at rest)
//     --look realism|<pixel style>           plain colour (default) or one of voxel-dither's styles
//     --size 320  --seed 7  --detail 3  --no-floor  --out <dir>
//   node packages/recipes/tools/look.mjs --check <recipe.json>      problems only (exit 1 if any)
//   node packages/recipes/tools/look.mjs --describe <recipe.json>   the description only
//   node packages/recipes/tools/look.mjs --kinds | --reference [format]
//
// Prints JSON: { ok, format, title, description, views: [{ name, file }], strip: [...], sheet } (or { ok: false, errors }).
// Rendering needs Playwright (playwright or playwright-core; else KEEL_PLAYWRIGHT=<its directory>) and its Chromium.
import "./engine-resolve.mjs";
import { createServer } from "node:http";
import { existsSync, mkdirSync, readFileSync, statSync, writeFileSync, readdirSync } from "node:fs";
import { tmpdir } from "node:os";
import { dirname, extname, join, resolve } from "node:path";
import { fileURLToPath, pathToFileURL } from "node:url";
import { spawnSync } from "node:child_process";

const here = dirname(fileURLToPath(import.meta.url));
const recipes = await import("@keel-engine/recipes");
await import("@keel-engine/recipes/builder");
const { DEFAULT_VIEWS, buildRecipe, checkRecipe, describeViewable, kindOf, recipeKinds, viewAngles, viewCamera, viewableBounds } = recipes;

// ---------------------------------------------------------------- arguments

const args = process.argv.slice(2), flags = new Map(), files = [];
for (let i = 0; i < args.length; i += 1) {
  const a = args[i];
  if (!a.startsWith("--")) files.push(a);
  else if (["--check", "--describe", "--kinds", "--no-floor"].includes(a)) flags.set(a.slice(2), true);
  else if (a === "--reference") flags.set("reference", args[i + 1] && !args[i + 1].startsWith("--") && !args[i + 1].endsWith(".json") ? args[++i] : true);
  else flags.set(a.slice(2), args[++i]);
}
const print = (value) => process.stdout.write(`${JSON.stringify(value, null, 2)}\n`);

if (flags.has("kinds")) {
  print(recipeKinds().map((k) => ({ format: k.format, title: k.title, summary: k.summary })));
  process.exit(0);
}
if (flags.has("reference")) {
  const want = flags.get("reference");
  print(want === true ? recipeKinds().map((k) => k.reference()) : kindOf({ format: want }).reference());
  process.exit(0);
}
if (!files[0]) {
  process.stderr.write("Usage: look.mjs <recipe.json> [--views ...] [--animation name --frames n] [--look style] (or --kinds, --reference, --check, --describe)\n");
  process.exit(2);
}
const recipe = JSON.parse(readFileSync(files[0], "utf8"));
const checked = checkRecipe(recipe);
if (!checked.ok) {
  print({ ok: false, errors: checked.errors });
  process.exit(1);
}
const viewable = buildRecipe(recipe, { seed: flags.get("seed"), detail: flags.has("detail") ? Number(flags.get("detail")) : undefined });
const description = describeViewable(viewable);
if (flags.has("check")) {
  print({ ok: true, format: viewable.format, title: viewable.title });
  process.exit(0);
}
if (flags.has("describe")) {
  print({ ok: true, format: viewable.format, title: viewable.title, description });
  process.exit(0);
}

// ---------------------------------------------------------------- frames

const size = Number(flags.get("size") ?? 320), animation = flags.get("animation"), at = Number(flags.get("at") ?? 0);
const views = viewAngles((flags.get("views")?.split(",") ?? DEFAULT_VIEWS).map((v) => {
  const m = /^(-?[\d.]+)\/(-?[\d.]+)$/.exec(v.trim());
  return m ? { yaw: Number(m[1]), pitch: Number(m[2]) } : v.trim();
}));
const stripView = viewAngles([flags.get("strip-view") ?? "three-quarter"])[0];
const anim = animation ? viewable.animations.find((a) => a.name === animation) : undefined;
if (animation && !anim) {
  print({ ok: false, errors: [{ path: "--animation", message: `No animation "${animation}"; there are ${viewable.animations.map((a) => a.name).join(", ") || "none"}` }] });
  process.exit(1);
}
const count = anim ? Math.max(1, Math.min(48, Number(flags.get("frames") ?? 8))) : 0;
const times = Array.from({ length: count }, (_, i) => (anim.length * i) / count);

// (One box for every frame, so the camera holds still while the thing moves.)
const boxes = [viewableBounds(viewable, animation, at), ...times.map((t) => viewableBounds(viewable, animation, t))];
const box = { min: [0, 1, 2].map((i) => Math.min(...boxes.map((b) => b.min[i]))), max: [0, 1, 2].map((i) => Math.max(...boxes.map((b) => b.max[i]))) };
const placedAt = (t) => viewable.pose(animation, t).map((p) => ({ mesh: p.mesh, matrix: [...p.matrix], colour: p.colour }));
const frames = [
  ...views.map((v) => ({ label: v.name, placed: placedAt(anim ? at : undefined), camera: viewCamera(v, box) })),
  ...times.map((t) => ({ label: `${animation} ${t.toFixed(2)} s`, placed: placedAt(t), camera: viewCamera(stripView, box) })),
];
const meshes = Object.fromEntries([...viewable.meshes].map(([id, m]) => [id, { positions: [...m.positions], normals: [...m.normals], indices: [...m.indices] }]));
const reach = Math.max(...box.max.map((v, i) => v - box.min[i]));

// ---------------------------------------------------------------- the page

const dist = join(here, "dist/views.js");
const newest = (dir) => Math.max(...readdirSync(dir, { recursive: true }).filter((f) => /\.(ts|mjs)$/.test(f)).map((f) => statSync(join(dir, f)).mtimeMs));
if (!existsSync(dist) || statSync(dist).mtimeMs < Math.max(statSync(join(here, "views.ts")).mtimeMs, newest(join(here, "../../lit/src")))) {
  const r = spawnSync(process.execPath, [join(here, "build.mjs")], { stdio: ["ignore", "inherit", "inherit"] });
  if (r.status !== 0) process.exit(r.status ?? 1);
}
const types = { ".html": "text/html", ".js": "text/javascript", ".map": "application/json" };
const server = createServer((req, res) => {
  const file = join(here, decodeURIComponent(new URL(req.url, "http://x").pathname));
  if (!file.startsWith(here) || !existsSync(file) || statSync(file).isDirectory()) { res.writeHead(404).end(); return; }
  res.writeHead(200, { "content-type": types[extname(file)] ?? "application/octet-stream" }).end(readFileSync(file));
});
await new Promise((done) => server.listen(0, "127.0.0.1", done));

async function playwright() {
  for (const name of ["playwright", "playwright-core"]) {
    try { return await import(name); } catch { /* next */ }
  }
  const dir = process.env.KEEL_PLAYWRIGHT;
  if (dir) return import(pathToFileURL(join(resolve(dir), JSON.parse(readFileSync(join(dir, "package.json"), "utf8")).main ?? "index.js")).href);
  throw new Error("Rendering needs Playwright: install playwright, or set KEEL_PLAYWRIGHT to a playwright-core directory");
}
const pw = await playwright(), chromium = pw.chromium ?? pw.default?.chromium;
const browser = await chromium.launch({ args: ["--enable-unsafe-swiftshader", "--ignore-gpu-blocklist"] });
try {
  const page = await browser.newPage();
  const problems = [];
  page.on("pageerror", (e) => problems.push(e.message));
  await page.goto(`http://127.0.0.1:${server.address().port}/views.html`);
  await page.waitForFunction(() => window.__views?.ready, null, { timeout: 30000 }).catch(() => { throw new Error(`The views page didn't start: ${problems.join("; ")}`); });
  const input = { meshes, frames, size, look: flags.get("look") ?? "realism", floor: flags.has("no-floor") ? null : box.min[1], reach };
  const images = await page.evaluate((i) => window.__views.render(i), input);
  const title = `${viewable.title}${flags.get("look") ? ` (${flags.get("look")})` : ""}`;
  const sheet = await page.evaluate(([im, labels, cols, t]) => window.__views.sheet(im, labels, cols, t), [images, frames.map((f) => f.label), Math.min(4, Math.max(3, Math.ceil(Math.sqrt(images.length)))), title]);

  const id = recipe.id ?? recipe.program?.id ?? "recipe";
  const out = resolve(flags.get("out") ?? join(tmpdir(), "keel-looks", id));
  mkdirSync(out, { recursive: true });
  const save = (name, url) => {
    const file = join(out, `${name.replace(/[^a-z0-9.-]+/gi, "-").replace(/^-|-$/g, "")}.png`);
    writeFileSync(file, Buffer.from(url.split(",")[1], "base64"));
    return file;
  };
  const files = frames.map((f, i) => ({ name: f.label, file: save(f.label, images[i]) }));
  print({
    ok: true, format: viewable.format, title: viewable.title, description,
    views: files.slice(0, views.length), strip: files.slice(views.length), sheet: save("sheet", sheet),
    ...(problems.length ? { pageErrors: problems } : {}),
  });
} finally {
  await browser.close();
  server.close();
}
