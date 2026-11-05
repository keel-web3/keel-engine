#!/usr/bin/env python3
"""Capture PCSX2's merged GS output at presentation callbacks."""
import hashlib
import json
import os
import signal
from pathlib import Path
import struct
import subprocess
import sys
import tempfile

PIN = 'fd9d310ccbb6b8b62c976da8886a3c8fd3a10ff3'
VERSION = 'keel-pcsx2-capture@1'

def digest(path):
    with open(path, 'rb') as f:
        return hashlib.file_digest(f, 'sha256').hexdigest()

def absolute(value, name):
    if not isinstance(value, str) or not os.path.isabs(value):
        raise ValueError(f'{name} must be an absolute path')
    return Path(value)

def run_owned(args, *, timeout, **kwargs):
    """Bound the entire owned emulator process group, including TERM-resistant children."""
    proc = subprocess.Popen(args, start_new_session=True, **kwargs)
    try:
        stdout, stderr = proc.communicate(timeout=timeout)
    except subprocess.TimeoutExpired:
        try:
            os.killpg(proc.pid, signal.SIGTERM)
        except ProcessLookupError:
            pass
        try:
            proc.communicate(timeout=2)
        except subprocess.TimeoutExpired:
            pass
        finally:
            try:
                os.killpg(proc.pid, signal.SIGKILL)
            except ProcessLookupError:
                pass
            proc.communicate()
        raise subprocess.TimeoutExpired(args, timeout)
    return subprocess.CompletedProcess(args, proc.returncode, stdout, stderr)

def main(req):
    allowed = {'schema', 'tester', 'bios', 'rom', 'output', 'at', 'width', 'height'}
    if not isinstance(req, dict) or set(req) - allowed or req.get('schema') != 'keel-pcsx2-capture-request@1':
        raise ValueError('invalid request schema or unsupported option')
    bundle = absolute(req.get('tester'), 'tester'); core = bundle / 'pcsx2-gsrunner'
    receipt = json.loads((bundle / 'receipt.json').read_text())
    resources = {str(p.relative_to(bundle)): digest(p) for p in sorted((bundle / 'resources').rglob('*')) if p.is_file()}
    if receipt.get('schema') != VERSION or receipt.get('source') != PIN or receipt.get('sha256') != digest(core) or not resources or receipt.get('resources') != resources:
        raise ValueError('stale or mismatched capture core or resources')
    bios = absolute(req.get('bios'), 'bios').resolve(strict=True)
    roots = [Path.home() / '.keel/testers', Path('/root/work/tools/ps2-tester-only/bios')]
    if not bios.is_file() or not any(bios.is_relative_to(root.resolve()) for root in roots):
        raise ValueError('bios must be an owner-local configured tester file')
    rom = absolute(req.get('rom'), 'rom'); output = absolute(req.get('output'), 'output')
    if not output.is_dir():
        raise ValueError('output must be an existing directory')
    ticks = req.get('at')
    if not isinstance(ticks, list) or not 1 <= len(ticks) <= 128 or any(type(t) is not int or t < 0 or t > 1000000 for t in ticks) or sorted(set(ticks)) != ticks:
        raise ValueError('at must be 1-128 strictly increasing presentation indices in 0..1000000')
    width, height = req.get('width'), req.get('height')
    if (width is None) != (height is None) or any(v is not None and (type(v) is not int or not 1 <= v <= 4096) for v in (width, height)):
        raise ValueError('width and height must both be omitted or be integers in 1..4096')
    destinations = [output / f'frame-{t}.png' for t in ticks]
    if any(p.exists() for p in destinations):
        raise ValueError('output frame already exists')
    written = []
    try:
        with tempfile.TemporaryDirectory(prefix='keel-ps2-') as scratch:
            root = Path(scratch); (root / 'config').mkdir(); (root / 'bios').mkdir()
            (root / 'bios/ps2-bios.bin').symlink_to(bios)
            env = os.environ.copy(); env.pop('DISPLAY', None); env.pop('WAYLAND_DISPLAY', None)
            env.update(HOME=str(root), XDG_CONFIG_HOME=str(root / 'config'), XDG_DATA_HOME=str(root / 'data'), KEEL_PS2_BIOS_DIR=str(root / 'bios'), KEEL_PS2_FRAMES=','.join(map(str, ticks)), KEEL_PS2_OUT=str(root))
            proc = run_owned([str(core), '-surfaceless', '-renderer', 'vulkan', '--', str(rom)], env=env, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=120)
            if proc.returncode:
                raise ValueError(f'pcsx2 failed ({proc.returncode}): {proc.stdout.decode(errors="replace")[-1500:]}')
            frames = []; pixels = 0
            for tick, dest in zip(ticks, destinations):
                path = root / f'frame-{tick}.png'
                if path.stat().st_size > 128 * 1024 * 1024:
                    raise ValueError('capture raster exceeds byte budget')
                data = path.read_bytes()
                if len(data) < 24 or data[:8] != b'\x89PNG\r\n\x1a\n' or data[12:16] != b'IHDR':
                    raise ValueError('invalid capture raster')
                w, h = struct.unpack('>II', data[16:24]); pixels += w * h
                if not (1 <= w <= 4096 and 1 <= h <= 4096) or pixels > 268435456:
                    raise ValueError('capture raster exceeds pixel bounds')
                if width is not None and (w != width or h != height):
                    raise ValueError('requested raster does not match native raster')
                frames.append((tick, dest, data, w, h))
            for tick, dest, data, w, h in frames:
                with open(dest, 'xb') as f:
                    written.append(dest); f.write(data)
            return {'schema': VERSION, 'ok': True, 'source': PIN, 'core': receipt['sha256'], 'rom': digest(rom), 'tickDomain': 'pcsx2-gs-presentation', 'firstFrame': 'first GS presentation callback with an allocated output', 'frames': [{'tick': t, 'path': str(p), 'width': w, 'height': h} for t,p,_,w,h in frames], 'errors': []}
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
        result = main(json.loads(Path(sys.argv[1]).read_text()))
    except Exception as exc:
        result = {'schema': VERSION, 'ok': False, 'errors': [str(exc)]}
    print(json.dumps(result)); sys.exit(0 if result['ok'] else 1)
