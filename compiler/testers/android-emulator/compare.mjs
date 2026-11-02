// Holds the app's replay to the same Molten source run natively: every checkpoint's digest, the last digest, the failures, and what the
// validation layer said. Usage: node compare.mjs CUT_DIR REPORT REPLAY MOLTEN
import { execFileSync, spawnSync } from 'node:child_process';
import { existsSync, mkdirSync, readFileSync, writeFileSync } from 'node:fs';
import { join } from 'node:path';

const [dir, reportFile, replay] = process.argv.slice(2);
const app = JSON.parse(readFileSync(reportFile, 'utf8'));
if (app.type !== 'done') {
  console.error(`the app didn't finish its replay: ${JSON.stringify(app)}`);
  process.exit(1);
}
const source = join(dir, 'source');
const exe = join(dir, 'native-run');
execFileSync('clang++', ['-std=c++20', '-O1', '-ffp-contract=off', '-w', '-I', source, join(source, 'game.cpp'), '-o', exe]);
const ran = spawnSync(exe, [replay], { encoding: 'utf8', maxBuffer: 1 << 28 });
const line = ran.stdout.split('\n').find((text) => text.startsWith('{"type":"done"'));
if (!line) {
  console.error(`no native run: ${ran.stderr}`);
  process.exit(1);
}
const native = JSON.parse(line);
const different = [];
let compared = 0;
for (const [frame, digest] of Object.entries(app.checkpoints)) {
  if (native.checkpoints[frame] === undefined) continue;
  compared += 1;
  if (native.checkpoints[frame] !== digest) different.push(`frame ${frame}: ${digest}, native ${native.checkpoints[frame]}`);
}
const whole = app.frames === native.frames;
if (whole && app.digest !== native.digest) different.push(`last digest ${app.digest}, native ${native.digest}`);
const validation = Number(readFileSync(reportFile.replace(/\.sav$/, '.validation'), 'utf8').trim() || 0);
// A release APK carries no validation layer, so its 0 says nothing about the layer: the report says which it was.
const layerFile = reportFile.replace(/\.sav$/, '.layer');
const layer = existsSync(layerFile) ? readFileSync(layerFile, 'utf8').trim() === 'yes' : true;
const result = { frames: app.frames, tick: app.tick, digest: app.digest, nativeDigest: native.digest, compared, different: different.length, failures: app.failures, bad: app.bad, validationLayer: layer, validation, ms: app.ms, shots: app.shots };
writeFileSync(join(dir, 'report.json'), `${JSON.stringify(result, null, 2)}\n`);
for (const d of different.slice(0, 12)) console.error(d);
console.log(JSON.stringify(result));
process.exit(different.length === 0 && app.failures === 0 && compared > 0 && validation === 0 ? 0 : 1);
