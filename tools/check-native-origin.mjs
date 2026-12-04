#!/usr/bin/env node
// Decision A at the door: keel-engine is public and MIT, so nothing enters its C++ folders without a stated origin.
//
//   node tools/check-native-origin.mjs [--root <dir>]      KEEL_PRIVATE_DIR adds the check against a companion checkout
//
// native/ORIGIN.json lists every file under native/: where it came from, its licence and its bytes. A file it doesn't list fails,
// and so does one that changed without its entry changing. vectors/, recipes/ and compiler/ are written here, so they aren't listed,
// but all four folders are scanned for the things that must never appear: private formats, includes of private modules and KILN.
// With a companion checkout, no file may match one of its files byte for byte.

import { execFileSync } from 'node:child_process';
import { createHash } from 'node:crypto';
import { existsSync, readFileSync } from 'node:fs';
import { basename, dirname, extname, join, resolve } from 'node:path';
import { fileURLToPath } from 'node:url';

const SCANNED = ['native', 'vectors', 'recipes', 'compiler'];
const LICENCES = [/^MIT\b/, /^Sun fdlibm notice\b/];
const PRIVATE_FORMATS = new Set(['.kuip', '.kcat']);
const PRIVATE_NAMES = new Set(['house.inc']);
const PRIVATE_INCLUDE = /#\s*include\s+"keel\/(?:ui\/|catalogue|gen\b|pack\b|paint\b|scene\b|sculpt\b|toon\b|rig2d\b|rig3d\b|model\b|motion\b|recipe\b|character_sprites\b)/;
const KILN = /\bkiln[_/:]|engine\/kiln|github\.com\/Ravonus\/kiln/i;
const TEXT = new Set(['.c', '.h', '.cpp', '.hpp', '.inc', '.glsl', '.vert', '.frag', '.txt', '.cmake', '.md', '.mjs', '.ts', '.json', '.vec', '.def', '.mol', '.sh', '']);

const sha256 = (bytes) => createHash('sha256').update(bytes).digest('hex');

function listed(root) {
  return execFileSync('git', ['ls-files', '--cached', '--others', '--exclude-standard', '-z', '--', ...SCANNED], { cwd: root, maxBuffer: 256 * 1024 * 1024 })
    .toString('utf8').split('\0').filter((path) => path && existsSync(join(root, path)));
}

function checkManifest(root, files, problems) {
  const path = join(root, 'native', 'ORIGIN.json');
  if (!existsSync(path)) { if (files.some((f) => f.startsWith('native/'))) problems.push('native/ORIGIN.json is missing'); return; }
  const origin = JSON.parse(readFileSync(path, 'utf8'));
  const authored = new Set(origin.authored ?? []);
  const entries = new Map((origin.files ?? []).map((entry) => [entry.path, entry]));
  for (const file of files) {
    if (!file.startsWith('native/') || file === 'native/ORIGIN.json' || authored.has(file)) continue;
    const entry = entries.get(file);
    if (!entry) { problems.push(`${file}: no origin entry`); continue; }
    if (!LICENCES.some((licence) => licence.test(entry.licence ?? ''))) problems.push(`${file}: licence ${entry.licence} isn't one this repository may hold`);
    if (!entry.ancestor) problems.push(`${file}: no public ancestor stated`);
    if (entry.sha256 !== sha256(readFileSync(join(root, file)))) problems.push(`${file}: bytes differ from its origin entry`);
  }
  for (const entry of entries.values()) if (!files.includes(entry.path)) problems.push(`${entry.path}: listed but absent`);
  for (const file of authored) if (!files.includes(file)) problems.push(`${file}: listed but absent`);
}

function checkContent(root, files, problems) {
  for (const file of files) {
    const extension = extname(file).toLowerCase();
    if (PRIVATE_FORMATS.has(extension) || PRIVATE_NAMES.has(basename(file))) problems.push(`${file}: a private format or file`);
    if (!TEXT.has(extension)) continue;
    const text = readFileSync(join(root, file), 'utf8');
    if (PRIVATE_INCLUDE.test(text)) problems.push(`${file}: includes a private module`);
    if (KILN.test(text)) problems.push(`${file}: mentions KILN code`);
  }
}

function checkCompanion(root, files, privateDir, problems) {
  const origin = JSON.parse(readFileSync(join(privateDir, 'ORIGIN.json'), 'utf8'));
  const held = new Map(origin.files.map((entry) => [entry.sha256, entry.path]));
  for (const file of files) {
    const match = held.get(sha256(readFileSync(join(root, file))));
    if (match) problems.push(`${file}: the same bytes as private ${match}`);
  }
}

export function checkOrigin(root, privateDir) {
  const files = listed(root);
  const problems = [];
  checkManifest(root, files, problems);
  checkContent(root, files, problems);
  if (privateDir) checkCompanion(root, files, privateDir, problems);
  return { files: files.length, problems };
}

function main() {
  const at = process.argv.indexOf('--root');
  const root = resolve(at < 0 ? join(dirname(fileURLToPath(import.meta.url)), '..') : process.argv[at + 1]);
  const privateDir = process.env.KEEL_PRIVATE_DIR || undefined;
  const { files, problems } = checkOrigin(root, privateDir);
  for (const problem of problems) console.error(problem);
  console.log(`native origin: ${files} files checked, ${problems.length} problem(s)${privateDir ? ', against the companion' : ', no companion given'}`);
  process.exit(problems.length ? 1 : 0);
}

if (process.argv[1] && resolve(process.argv[1]) === fileURLToPath(import.meta.url)) main();
