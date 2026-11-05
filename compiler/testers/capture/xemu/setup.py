#!/usr/bin/env python3
"""Build the opt-in xemu capture core from a clean pinned source checkout."""
import hashlib
import json
import os
import re
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

PIN = 'aa54c34cae1c09410d74c69a44210a9867fe2d16'
VERSION = 'keel-xemu-capture@1'

def call(args, **kwargs):
    return subprocess.run(args, check=True, **kwargs)

def main(source, output):
    source, output = Path(source), Path(output)
    if not source.is_absolute() or not output.is_absolute():
        raise ValueError('source and output must be absolute')
    if output.exists() or output.with_suffix(output.suffix + '.json').exists():
        raise ValueError('output or receipt already exists')
    revision = subprocess.check_output(['git', '-C', str(source), 'rev-parse', 'HEAD'], text=True).strip()
    if revision != PIN or subprocess.check_output(['git', '-C', str(source), 'status', '--porcelain', '--untracked-files=all'], text=True).strip():
        raise ValueError('source is not the clean pinned xemu core')
    for wrap in (source / 'subprojects').glob('*.wrap'):
        dependency = wrap.with_suffix('')
        if not dependency.exists():
            continue
        match = re.search(r'^revision\s*=\s*(\S+)', wrap.read_text(), re.M)
        if not match or not (dependency / '.git').exists():
            raise ValueError(f'unverifiable dependency: {dependency.name}')
        dep_revision = subprocess.check_output(['git', '-C', str(dependency), 'rev-parse', 'HEAD'], text=True).strip()
        if dep_revision != match.group(1) or subprocess.run(['git', '-C', str(dependency), 'diff', '--quiet', 'HEAD', '--']).returncode:
            raise ValueError(f'stale or modified dependency: {dependency.name}')
    output.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix='keel-xemu-build-', dir='/tmp') as tmp:
        root = Path(tmp)
        copy = root / 'source'
        shutil.copytree(source, copy, symlinks=True, ignore=shutil.ignore_patterns('.git', 'build', 'dist', '__pycache__'))
        (copy / 'XEMU_VERSION').write_text('0.8.139')
        (copy / 'XEMU_COMMIT').write_text(PIN)
        call([sys.executable, str(Path(__file__).with_name('patch.py')), str(copy)])
        build = copy / 'build'
        jobs = os.environ.get('KEEL_JOBS', '2')
        if not jobs.isdigit() or not 1 <= int(jobs) <= 16:
            raise ValueError('KEEL_JOBS must be in 1..16')
        args = [str(copy / 'build.sh'), '-j' + jobs]
        if os.environ.get('KEEL_XEMU_PYTHON'):
            args.append('--python=' + os.environ['KEEL_XEMU_PYTHON'])
        call(args, cwd=copy, stdout=sys.stderr, timeout=1800)
        core = build / 'qemu-system-i386'
        digest = hashlib.sha256(core.read_bytes()).hexdigest()
        with tempfile.TemporaryDirectory(prefix='.keel-xemu-', dir=output.parent) as stage_dir:
            stage = Path(stage_dir)
            staged_core, staged_receipt = stage / 'core', stage / 'receipt.json'
            shutil.copy2(core, staged_core)
            staged_receipt.write_text(json.dumps({'schema': VERSION, 'source': PIN, 'sha256': digest}) + '\n')
            linked = False
            try:
                os.link(staged_core, output)
                linked = True
                os.link(staged_receipt, output.with_suffix(output.suffix + '.json'))
            except Exception:
                if linked:
                    output.unlink(missing_ok=True)
                raise
    return {'schema': VERSION, 'ok': True, 'tester': str(output), 'source': PIN, 'sha256': digest, 'errors': []}

if __name__ == '__main__':
    try:
        if len(sys.argv) != 3:
            raise ValueError('usage: setup.py ABSOLUTE_SOURCE ABSOLUTE_OUTPUT')
        result = main(*sys.argv[1:])
    except Exception as exc:
        result = {'schema': VERSION, 'ok': False, 'errors': [str(exc)]}
    print(json.dumps(result))
    sys.exit(0 if result['ok'] else 1)
