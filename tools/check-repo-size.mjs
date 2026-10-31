#!/usr/bin/env node
// The repository against the source archive cap: verify-origin refuses an archive over 64 MiB or a checkout over 20,000 files
// (keel-sdk packages/builder/src/module-verification.ts), so every module stops verifying if the repository grows past them.
//
//   node tools/check-repo-size.mjs [--root <dir>] [--max-bytes <n>] [--max-files <n>]
//
// Measures what a source archive would carry: every file git would commit, gzip'd in one tar, the way the forge serves it. Exit 1
// over a cap, or when the SDK beside this repository has moved its caps away from the ones here.

import { execFileSync, spawnSync } from 'node:child_process';
import { existsSync, readFileSync } from 'node:fs';
import { dirname, join, resolve } from 'node:path';
import { fileURLToPath } from 'node:url';

export const ARCHIVE_CAP = Object.freeze({ bytes: 64 * 1024 * 1024, files: 20_000 });
const WARN_SHARE = 0.75;

export function archiveFiles(root) {
  const listed = execFileSync('git', ['ls-files', '--cached', '--others', '--exclude-standard', '-z'], { cwd: root, maxBuffer: 256 * 1024 * 1024 });
  return listed.toString('utf8').split('\0').filter((path) => path && existsSync(join(root, path)));
}

export function archiveBytes(root, files) {
  const tar = spawnSync('tar', ['-cf', '-', '--null', '-T', '-'], { cwd: root, input: files.join('\0'), maxBuffer: 2 * 1024 * 1024 * 1024 });
  if (tar.status !== 0) throw new Error(`tar failed: ${tar.stderr}`);
  const gzip = spawnSync('gzip', ['-9'], { input: tar.stdout, maxBuffer: 2 * 1024 * 1024 * 1024 });
  if (gzip.status !== 0) throw new Error(`gzip failed: ${gzip.stderr}`);
  return gzip.stdout.byteLength;
}

/** The caps as the SDK states them, or null when no SDK sits beside this repository. */
export function sdkCaps(root) {
  const path = join(root, '..', 'keel-sdk', 'packages', 'builder', 'src', 'module-verification.ts');
  if (!existsSync(path)) return null;
  const text = readFileSync(path, 'utf8');
  const bytes = /DEFAULT_MAX_ARCHIVE_BYTES = (\d+) \* (\d+) \* (\d+)/.exec(text);
  const files = /DEFAULT_MAX_FILES = ([\d_]+)/.exec(text);
  if (!bytes || !files) throw new Error('the SDK no longer states its archive caps where this check reads them');
  return { bytes: Number(bytes[1]) * Number(bytes[2]) * Number(bytes[3]), files: Number(files[1].replaceAll('_', '')) };
}

export function measure(root, cap = ARCHIVE_CAP) {
  const files = archiveFiles(root);
  const bytes = archiveBytes(root, files);
  return { files: files.length, bytes, cap, over: bytes > cap.bytes || files.length > cap.files, near: bytes > cap.bytes * WARN_SHARE || files.length > cap.files * WARN_SHARE };
}

function main() {
  const flag = (name) => { const at = process.argv.indexOf(name); return at < 0 ? undefined : process.argv[at + 1]; };
  const root = resolve(flag('--root') ?? join(dirname(fileURLToPath(import.meta.url)), '..'));
  const cap = { bytes: Number(flag('--max-bytes') ?? ARCHIVE_CAP.bytes), files: Number(flag('--max-files') ?? ARCHIVE_CAP.files) };
  const result = measure(root, cap);
  const sdk = sdkCaps(root);
  console.log(`repo archive: ${(result.bytes / 1048576).toFixed(1)} of ${(cap.bytes / 1048576).toFixed(0)} MiB, ${result.files} of ${cap.files} files`);
  if (result.near && !result.over) console.log('warning: past 75% of a cap');
  if (sdk && (sdk.bytes !== ARCHIVE_CAP.bytes || sdk.files !== ARCHIVE_CAP.files)) {
    console.error(`the SDK's caps are ${sdk.bytes} bytes and ${sdk.files} files; this check says ${ARCHIVE_CAP.bytes} and ${ARCHIVE_CAP.files}`);
    process.exit(1);
  }
  if (result.over) { console.error('over the archive cap: verify-origin will refuse this repository'); process.exit(1); }
}

if (process.argv[1] && resolve(process.argv[1]) === fileURLToPath(import.meta.url)) main();
