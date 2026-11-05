#!/usr/bin/env python3
"""Capture Xenia's D3D12 guest output without a window."""
import hashlib
import importlib.util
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
        for chunk in iter(lambda: f.read(1024 * 1024), b''):
            h.update(chunk)
    return h.hexdigest()

def absolute(value, name):
    if not isinstance(value, str) or not os.path.isabs(value):
        raise ValueError(f'{name} must be an absolute path')
    return Path(value)

def load_owned_process():
    path = Path(__file__).resolve().parent.parent / 'owned-process.py'
    spec = importlib.util.spec_from_file_location('owned_process', path)
    module = importlib.util.module_from_spec(spec); exec(compile(path.read_bytes(), str(path), 'exec'), module.__dict__)
    return module

owned = load_owned_process()

def main(req):
    if os.name != 'nt':
        raise ValueError('Xenia D3D12 capture requires Windows')
    allowed = {'schema', 'tester', 'rom', 'output', 'at', 'width', 'height'}
    if not isinstance(req, dict) or set(req) - allowed or req.get('schema') != 'keel-xenia-capture-request@1':
        raise ValueError('invalid request schema or unsupported option')
    core = absolute(req.get('tester'), 'tester')
    receipt = json.loads(core.with_suffix(core.suffix + '.json').read_text())
    if receipt.get('schema') != VERSION or receipt.get('source') != PIN or receipt.get('sha256') != digest(core):
        raise ValueError('stale or mismatched capture core')
    rom = absolute(req.get('rom'), 'rom'); output = absolute(req.get('output'), 'output')
    if rom.suffix.lower() != '.xex' or not rom.is_file() or rom.stat().st_size > 256 * 1024 * 1024:
        raise ValueError('rom must be an existing XEX no larger than 256 MiB')
    if not output.is_dir():
        raise ValueError('output must be an existing directory')
    ticks = req.get('at')
    if not isinstance(ticks, list) or not 1 <= len(ticks) <= 128 or any(type(t) is not int or t < 0 or t > 1000000 for t in ticks) or sorted(set(ticks)) != ticks:
        raise ValueError('at must be 1-128 strictly increasing presentation indices in 0..1000000')
    width, height = req.get('width'), req.get('height')
    if (width is None) != (height is None) or any(v is not None and (type(v) is not int or not 1 <= v <= 4096) for v in (width, height)):
        raise ValueError('width and height must both be omitted or be integers in 1..4096')
    destinations = [output / f'frame-{t}.ppm' for t in ticks]
    if any(p.exists() for p in destinations):
        raise ValueError('output frame already exists')
    written = []
    try:
        with tempfile.TemporaryDirectory(prefix='keel-xenia-') as scratch:
            root = Path(scratch); game = root / 'game'; game.mkdir()
            local_rom = game / 'game.xex'; shutil.copyfile(rom, local_rom)
            env = os.environ.copy()
            env.update(KEEL_XENIA_ROM=str(local_rom), KEEL_XENIA_FRAMES=','.join(map(str, ticks)), KEEL_XENIA_OUT=str(root))
            args = [str(core), '--gpu=d3d12', '--apu=nop', '--hid=nop', '--discord=false', '--vsync=false', '--allow_game_relative_writes=false', f'--storage_root={root / "storage"}', f'--content_root={root / "content"}', f'--cache_root={root / "cache"}', f'--log_file={root / "xenia.log"}']
            proc = owned.run(args, env=env, cwd=root, timeout=120)
            if proc.returncode:
                log = root / 'xenia.log'
                def tail(path):
                    if not path.exists(): return ''
                    with path.open('rb') as f:
                        f.seek(0, os.SEEK_END); f.seek(max(0, f.tell() - 1500))
                        return f.read().decode(errors='replace')
                raise ValueError(f'xenia failed ({proc.returncode}): {proc.stdout.decode(errors="replace")[-1500:]} {tail(log)}')
            frames = []; pixels = 0
            for tick, dest in zip(ticks, destinations):
                path = root / f'frame-{tick}.ppm'
                if path.stat().st_size > 64 * 1024 * 1024:
                    raise ValueError('capture raster exceeds byte budget')
                data = path.read_bytes(); parts = data.split(b'\n', 3)
                if len(parts) != 4 or parts[0] != b'P6' or parts[2] != b'255':
                    raise ValueError('invalid capture raster')
                w, h = map(int, parts[1].split()); pixels += w*h
                if not (1 <= w <= 4096 and 1 <= h <= 4096) or len(parts[3]) != w*h*3 or pixels > 268435456:
                    raise ValueError('capture raster exceeds bounds or is truncated')
                if width is not None and (w != width or h != height):
                    raise ValueError('requested raster does not match native raster')
                frames.append((tick,dest,data,w,h))
            owned.publish(((dest, data) for _, dest, data, _, _ in frames), written)
            return {'schema': VERSION, 'ok': True, 'source': PIN, 'core': receipt['sha256'], 'rom': digest(rom), 'tickDomain': 'xenia-d3d12-guest-presentation', 'firstFrame': 'first D3D12 guest-output presentation', 'frames': [{'tick': t, 'path': str(p), 'width': w, 'height': h} for t,p,_,w,h in frames], 'errors': []}
    except Exception:
        for path in written:
            path.unlink(missing_ok=True)
        raise

if __name__ == '__main__':
    if sys.argv[1:] == ['--keel-capture-version']:
        print(VERSION); sys.exit(0)
    try:
        if len(sys.argv) != 2:
            raise ValueError('usage: run.py REQUEST.json')
        with owned.interruptible():
            result = main(json.loads(Path(sys.argv[1]).read_text()))
    except Exception as exc:
        result = {'schema': VERSION, 'ok': False, 'errors': [str(exc)]}
    print(json.dumps(result)); sys.exit(0 if result['ok'] else 1)
