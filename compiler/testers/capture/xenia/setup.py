#!/usr/bin/env python3
"""Build the opt-in Xenia D3D12 capture core on Windows."""
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

PIN = '93694643967809a787c450a8683ff51e4085f033'
VERSION = 'keel-xenia-capture@1'

def digest(path):
    h = hashlib.sha256()
    with open(path, 'rb') as f:
        for chunk in iter(lambda: f.read(1024*1024), b''):
            h.update(chunk)
    return h.hexdigest()

def main(source, output):
    if os.name != 'nt':
        raise ValueError('Xenia D3D12 setup requires Windows')
    source, output = Path(source), Path(output)
    if not source.is_absolute() or not output.is_absolute():
        raise ValueError('source and output must be absolute')
    receipt = output.with_suffix(output.suffix + '.json')
    if output.suffix.lower() != '.exe' or output.resolve().is_relative_to(source.resolve()):
        raise ValueError('output must be an .exe outside the source checkout')
    if output.exists() or receipt.exists():
        raise ValueError('output or receipt already exists')
    revision = subprocess.check_output(['git', '-C', str(source), 'rev-parse', 'HEAD'], text=True).strip()
    if revision != PIN or subprocess.check_output(['git', '-C', str(source), 'status', '--porcelain', '--untracked-files=all'], text=True).strip():
        raise ValueError('source is not the clean pinned Xenia core')
    modules = subprocess.check_output(['git', '-C', str(source), 'submodule', 'status'], text=True)
    if not modules or any(line and line[0] != ' ' for line in modules.splitlines()):
        raise ValueError('Xenia source submodules are absent or mismatched')
    msbuild = Path(os.environ.get('KEEL_MSBUILD', ''))
    if not msbuild.is_absolute() or not msbuild.is_file():
        raise ValueError('KEEL_MSBUILD must name the absolute MSBuild.exe path')
    jobs = os.environ.get('KEEL_JOBS', '2')
    if not jobs.isdigit() or not 1 <= int(jobs) <= 16:
        raise ValueError('KEEL_JOBS must be in 1..16')
    output.parent.mkdir(parents=True, exist_ok=True)
    if shutil.disk_usage(output.parent).free < 8 * 1024**3:
        raise ValueError('setup requires at least 8 GiB free for source and build scratch')
    with tempfile.TemporaryDirectory(prefix='keel-xenia-build-', dir=output.parent) as tmp:
        root = Path(tmp); copy = root / 'source'
        def ignore(folder, names):
            ignored = {'.git', '__pycache__'} & set(names)
            if Path(folder) == source:
                ignored |= {'build'} & set(names)
            return ignored
        shutil.copytree(source, copy, symlinks=False, ignore=ignore)
        subprocess.run([sys.executable, str(Path(__file__).with_name('patch.py')), str(copy)], check=True)
        subprocess.run([sys.executable, 'xenia-build.py', 'premake'], cwd=copy, check=True, stdout=sys.stderr, stderr=sys.stderr, timeout=600)
        version = copy / 'build/version.h'
        text = version.read_text()
        markers = {'#define XE_BUILD_BRANCH "tarball"': '#define XE_BUILD_BRANCH "capture"',
                   '#define XE_BUILD_COMMIT ":(-dont-do-this"': f'#define XE_BUILD_COMMIT "{PIN}"',
                   '#define XE_BUILD_COMMIT_SHORT ":("': f'#define XE_BUILD_COMMIT_SHORT "{PIN[:7]}"'}
        for old, new in markers.items():
            if text.count(old) != 1:
                raise ValueError('unexpected generated Xenia version metadata')
            text = text.replace(old, new)
        version.write_text(text)
        subprocess.run([str(msbuild), str(copy / 'build/xenia-app.vcxproj'), '/m:' + jobs, '/p:Configuration=Release Windows', '/p:Platform=x64', '/p:PreferredToolArchitecture=x64', '/v:minimal'], cwd=copy, check=True, stdout=sys.stderr, stderr=sys.stderr, timeout=1800)
        core = copy / 'build/bin/Windows/Release/xenia_canary.exe'
        sha = digest(core); staged = root / 'core.exe'; shutil.copy2(core, staged)
        staged_receipt = root / 'receipt.json'; staged_receipt.write_text(json.dumps({'schema': VERSION, 'source': PIN, 'sha256': sha}) + '\n')
        linked = False
        try:
            os.link(staged, output); linked = True
            os.link(staged_receipt, receipt)
        except Exception:
            if linked: output.unlink(missing_ok=True)
            raise
    return {'schema': VERSION, 'ok': True, 'tester': str(output), 'source': PIN, 'sha256': sha, 'errors': []}

if __name__ == '__main__':
    try:
        if len(sys.argv) != 3:
            raise ValueError('usage: setup.py ABSOLUTE_SOURCE ABSOLUTE_OUTPUT_EXE')
        result = main(*sys.argv[1:])
    except Exception as exc:
        result = {'schema': VERSION, 'ok': False, 'errors': [str(exc)]}
    print(json.dumps(result)); sys.exit(0 if result['ok'] else 1)
