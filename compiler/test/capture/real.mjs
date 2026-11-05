// Uses a prebuilt real T01 fixture host; the CLI's full build path is checked separately.
import { strict as assert } from 'node:assert';
import { mkdtempSync, readFileSync, rmSync, writeFileSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { join, resolve } from 'node:path';
import { spawnSync } from 'node:child_process';
import { inflateSync } from 'node:zlib';

const [molten, entry, host, glue] = process.argv.slice(2).map(x => resolve(x));
const dir = mkdtempSync(join(tmpdir(), 'real capture '));
const env = { ...process.env, MOLTEN_CAPTURE_TEST_HOST: host, KEEL_APP_GLUE: glue };
function call(...options) {
  const result = spawnSync(molten, ['shot', entry, '--size', '32x24', '-o', dir, ...options, '--json'], { encoding: 'utf8', env });
  const summary = JSON.parse(result.stdout);
  assert.equal(summary.schema, 'molten-capture@1');
  assert.equal(summary.entry, entry);
  assert.equal(summary.target, 'native');
  assert.equal(summary.width, 32);
  assert.equal(summary.height, 24);
  assert.ok(Array.isArray(summary.frames) && Array.isArray(summary.errors));
  return { result, summary };
}
function pixel(path) {
  const png = readFileSync(path);
  let pos = 8, payload = [];
  while (pos < png.length) {
    const len = png.readUInt32BE(pos), type = png.toString('ascii', pos + 4, pos + 8);
    if (type === 'IDAT') payload.push(png.subarray(pos + 8, pos + 8 + len));
    pos += 12 + len;
  }
  const raw = inflateSync(Buffer.concat(payload));
  assert.equal(raw[0], 0);
  return [...raw.subarray(1, 5)];
}
try {
  let { result, summary } = call('--at', '0,2');
  assert.equal(result.status, 0, result.stderr);
  assert.deepEqual(summary.frames.map(f => f.tick), [0, 2]);
  assert.deepEqual(pixel(summary.frames[0].path), [77, 102, 153, 255]);
  const replay = join(dir, 'nonzero seed.json');
  writeFileSync(replay, JSON.stringify({ schema: 'molten-replay@1', seed: 19, frames: 2, inputs: [] }));
  for (const options of [['--input', replay], ['--input', replay, '--seed', '19']]) {
    ({ result, summary } = call('--at', '0,2', ...options));
    assert.equal(result.status, 0, result.stderr);
    assert.deepEqual(summary.frames.map(f => f.tick), [0, 2]);
    assert.deepEqual(pixel(summary.frames[0].path), [19, 102, 153, 255]);
  }
  ({ result, summary } = call('--input', replay, '--seed', '20'));
  assert.notEqual(result.status, 0);
  assert.equal(summary.code, 'CAPTURE_ERROR');
  assert.match(summary.errors[0], /seeds differ/);
  ({ result, summary } = call('--exact'));
  assert.notEqual(result.status, 0);
  assert.equal(summary.code, 'CAPTURE_HOST_ERROR');
  assert.match(summary.errors[0], /exact/);
  console.log('real fixture host: default, nonzero input seed, matching override and refusals pass');
} finally {
  rmSync(dir, { recursive: true, force: true });
}
