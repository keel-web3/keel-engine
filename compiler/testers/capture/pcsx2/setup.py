#!/usr/bin/env python3
"""Build a capture-only PCSX2 GS runner from a pinned source checkout."""
import hashlib
import json
import os
from pathlib import Path
import shlex
import shutil
import subprocess
import sys
import tempfile

PIN = 'fd9d310ccbb6b8b62c976da8886a3c8fd3a10ff3'
VERSION = 'keel-pcsx2-capture@1'

def hash_file(path):
    with open(path, 'rb') as f:
        return hashlib.file_digest(f, 'sha256').hexdigest()

def main(source, output):
    source, output = Path(source), Path(output)
    if not source.is_absolute() or not output.is_absolute():
        raise ValueError('source and output must be absolute')
    if output.exists():
        raise ValueError('output already exists')
    rev = subprocess.check_output(['git', '-C', str(source), 'rev-parse', 'HEAD'], text=True).strip()
    if rev != PIN or subprocess.check_output(['git', '-C', str(source), 'status', '--porcelain', '--untracked-files=all'], text=True).strip():
        raise ValueError('source is not the clean pinned PCSX2 core')
    jobs = os.environ.get('KEEL_JOBS', '2')
    if not jobs.isdigit() or not 1 <= int(jobs) <= 16:
        raise ValueError('KEEL_JOBS must be in 1..16')
    output.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix='keel-ps2-build-', dir='/tmp') as tmp:
        root = Path(tmp); copy = root / 'source'; build = root / 'build'
        shutil.copytree(source, copy, symlinks=True, ignore=shutil.ignore_patterns('.git', 'build', '__pycache__'))
        subprocess.run([sys.executable, str(Path(__file__).with_name('patch.py')), str(copy)], check=True)
        args = ['cmake', '-S', str(copy), '-B', str(build), '-G', 'Ninja', '-DENABLE_QT_UI=OFF', '-DENABLE_TESTS=OFF', '-DENABLE_GSRUNNER=ON', '-DCMAKE_BUILD_TYPE=Release', '-DX11_API=ON', '-DWAYLAND_API=OFF', '-DUSE_BACKTRACE=OFF']
        args += shlex.split(os.environ.get('KEEL_PCSX2_CMAKE_ARGS', ''))
        subprocess.run(args, check=True, stdout=sys.stderr, timeout=600)
        subprocess.run(['cmake', '--build', str(build), '--target', 'pcsx2-gsrunner', '--parallel', jobs], check=True, stdout=sys.stderr, timeout=1800)
        with tempfile.TemporaryDirectory(prefix='.keel-ps2-', dir=output.parent) as staging:
            stage = Path(staging) / 'bundle'; stage.mkdir()
            core = stage / 'pcsx2-gsrunner'; shutil.copy2(build / 'bin/pcsx2-gsrunner', core)
            shutil.copytree(copy / 'bin/resources', stage / 'resources')
            resources = {str(p.relative_to(stage)): hash_file(p) for p in sorted((stage / 'resources').rglob('*')) if p.is_file()}
            (stage / 'receipt.json').write_text(json.dumps({'schema': VERSION, 'source': PIN, 'sha256': hash_file(core), 'resources': resources}) + '\n')
            # rename cannot replace a nonempty directory; reserve the name first.
            os.mkdir(output)
            try:
                for item in stage.iterdir():
                    os.rename(item, output / item.name)
            except Exception:
                shutil.rmtree(output)
                raise
    return {'schema': VERSION, 'ok': True, 'tester': str(output / 'pcsx2-gsrunner'), 'source': PIN, 'errors': []}

if __name__ == '__main__':
    try:
        if len(sys.argv) != 3:
            raise ValueError('usage: setup.py ABSOLUTE_SOURCE ABSOLUTE_OUTPUT_DIRECTORY')
        result = main(*sys.argv[1:])
    except Exception as exc:
        result = {'schema': VERSION, 'ok': False, 'errors': [str(exc)]}
    print(json.dumps(result)); sys.exit(0 if result['ok'] else 1)
