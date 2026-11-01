import assert from 'node:assert/strict';
import { execFileSync } from 'node:child_process';
import { createHash } from 'node:crypto';
import { mkdtempSync, mkdirSync, rmSync, writeFileSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import test from 'node:test';
import { checkOrigin } from '../check-native-origin.mjs';
import { ARCHIVE_CAP, measure } from '../check-repo-size.mjs';

const sha256 = (text) => createHash('sha256').update(text).digest('hex');

function repository(files) {
  const root = mkdtempSync(join(tmpdir(), 'keel-gates-'));
  execFileSync('git', ['init', '-q'], { cwd: root });
  for (const [path, text] of Object.entries(files)) {
    mkdirSync(join(root, path, '..'), { recursive: true });
    writeFileSync(join(root, path), text);
  }
  return root;
}

const entry = (path, text, extra = {}) => ({ path, sha256: sha256(text), licence: 'MIT', ancestor: 'packages/core/src/rng.ts', ...extra });
const origin = (files, authored = []) => JSON.stringify({ files, authored });

test('origin passes a listed file and fails an unlisted, changed or wrongly licensed one', () => {
  const clean = repository({ 'native/a.cpp': 'int a;\n', 'native/ORIGIN.json': origin([entry('native/a.cpp', 'int a;\n')]) });
  assert.deepEqual(checkOrigin(clean).problems, []);
  rmSync(clean, { recursive: true });

  const unlisted = repository({ 'native/a.cpp': 'int a;\n', 'native/b.cpp': 'int b;\n', 'native/ORIGIN.json': origin([entry('native/a.cpp', 'int a;\n')]) });
  assert.match(checkOrigin(unlisted).problems.join(), /b\.cpp: no origin entry/);
  rmSync(unlisted, { recursive: true });

  const changed = repository({ 'native/a.cpp': 'int a = 1;\n', 'native/ORIGIN.json': origin([entry('native/a.cpp', 'int a;\n')]) });
  assert.match(checkOrigin(changed).problems.join(), /bytes differ/);
  rmSync(changed, { recursive: true });

  const licensed = repository({ 'native/a.cpp': 'int a;\n', 'native/ORIGIN.json': origin([entry('native/a.cpp', 'int a;\n', { licence: 'GPL-3.0' })]) });
  assert.match(checkOrigin(licensed).problems.join(), /licence/);
  rmSync(licensed, { recursive: true });
});

test('origin refuses private formats, private includes and KILN in every scanned folder', () => {
  const root = repository({
    'native/ORIGIN.json': origin([], ['native/a.cpp']),
    'native/a.cpp': '#include "keel/ui/pack.hpp"\n',
    'vectors/ui-0.kuip': 'x',
    'compiler/src/b.cpp': '// from engine/kiln\n',
    'recipes/c.md': '#include "keel/sculpt.hpp"\n',
  });
  const problems = checkOrigin(root).problems.join('\n');
  assert.match(problems, /a\.cpp: includes a private module/);
  assert.match(problems, /ui-0\.kuip: a private format/);
  assert.match(problems, /b\.cpp: mentions KILN/);
  assert.match(problems, /c\.md: includes a private module/);
  rmSync(root, { recursive: true });
});

test('origin refuses a file the companion holds', () => {
  const root = repository({ 'native/a.cpp': 'secret\n', 'native/ORIGIN.json': origin([], ['native/a.cpp']) });
  const companion = repository({ 'ORIGIN.json': JSON.stringify({ files: [{ path: 'native/z.cpp', sha256: sha256('secret\n') }] }) });
  assert.match(checkOrigin(root, companion).problems.join(), /same bytes as private native\/z\.cpp/);
  rmSync(root, { recursive: true });
  rmSync(companion, { recursive: true });
});

test('size check counts untracked files git would commit, and not ignored ones', () => {
  const root = repository({ '.gitignore': 'native/build/\n', 'a.txt': 'a', 'native/build/huge.bin': 'x'.repeat(4096) });
  const result = measure(root, ARCHIVE_CAP);
  assert.equal(result.files, 2);
  assert.equal(result.over, false);
  assert.equal(measure(root, { bytes: 10, files: 100 }).over, true);
  assert.equal(measure(root, { bytes: ARCHIVE_CAP.bytes, files: 1 }).over, true);
  rmSync(root, { recursive: true });
});
