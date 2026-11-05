#!/usr/bin/env python3
"""Capture xemu guest textures at frontend presentation callbacks."""
import hashlib
import json
import os
import signal
from pathlib import Path
import subprocess
import sys
import tempfile

VERSION = 'keel-xemu-capture@1'
PIN = 'aa54c34cae1c09410d74c69a44210a9867fe2d16'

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
    allowed = {'schema', 'tester', 'qemuImg', 'bootrom', 'flashrom', 'disk', 'rom', 'output', 'at', 'width', 'height'}
    if not isinstance(req, dict) or set(req) - allowed or req.get('schema') != 'keel-xemu-capture-request@1':
        raise ValueError('invalid request schema or unsupported option')
    tester = absolute(req.get('tester'), 'tester')
    receipt = json.loads(tester.with_suffix(tester.suffix + '.json').read_text())
    if receipt.get('schema') != VERSION or receipt.get('source') != PIN or receipt.get('sha256') != digest(tester):
        raise ValueError('stale or mismatched capture core')
    qemu_img = absolute(req.get('qemuImg'), 'qemuImg')
    rom = absolute(req.get('rom'), 'rom')
    output = absolute(req.get('output'), 'output')
    if not output.is_dir():
        raise ValueError('output must be an existing directory')
    roots = [Path.home() / '.keel/testers', Path('/root/work/tools/xbox-tester-only/files')]
    firmware = []
    for key in ('bootrom', 'flashrom', 'disk'):
        path = absolute(req.get(key), key).resolve(strict=True)
        if not any(path.is_relative_to(root.resolve()) for root in roots) or not path.is_file():
            raise ValueError(f'{key} must be an owner-local configured tester file')
        firmware.append(path)
    ticks = req.get('at')
    if not isinstance(ticks, list) or not 1 <= len(ticks) <= 128 or any(type(t) is not int or t < 0 or t > 1000000 for t in ticks) or sorted(set(ticks)) != ticks:
        raise ValueError('at must be 1-128 strictly increasing presentation indices in 0..1000000')
    width, height = req.get('width'), req.get('height')
    if (width is None) != (height is None) or any(v is not None and (type(v) is not int or not 1 <= v <= 4096) for v in (width, height)):
        raise ValueError('width and height must both be omitted or be integers in 1..4096')
    destinations = [output / f'frame-{tick}.ppm' for tick in ticks]
    if any(p.exists() for p in destinations):
        raise ValueError('output frame already exists')
    written = []
    try:
        with tempfile.TemporaryDirectory(prefix='keel-xemu-') as scratch:
            root = Path(scratch)
            overlay = root / 'disk.qcow2'
            overlay_result = run_owned([str(qemu_img), 'create', '-f', 'qcow2', '-F', 'qcow2', '-b', str(firmware[2]), str(overlay)], stdout=subprocess.PIPE, stderr=subprocess.PIPE, timeout=30)
            overlay_result.check_returncode()
            config = root / 'xemu.toml'
            quote = lambda value: json.dumps(str(value))
            config.write_text('[general]\nshow_welcome = false\nskip_boot_anim = true\n[general.updates]\ncheck = false\n[sys.files]\n' + ''.join(f'{key} = {quote(value)}\n' for key, value in [('bootrom_path', firmware[0]), ('flashrom_path', firmware[1]), ('hdd_path', overlay), ('dvd_path', rom)]))
            env = os.environ.copy()
            env.pop('DISPLAY', None); env.pop('WAYLAND_DISPLAY', None)
            env.update(HOME=str(root), SDL_VIDEODRIVER='offscreen', SDL_AUDIODRIVER='dummy', LIBGL_ALWAYS_SOFTWARE='1', KEEL_XEMU_FRAMES=','.join(map(str, ticks)), KEEL_XEMU_OUT=str(root))
            proc = run_owned([str(tester), '-config_path', str(config)], env=env, stdout=subprocess.DEVNULL, stderr=subprocess.PIPE, timeout=120)
            if proc.returncode:
                raise ValueError(f'xemu failed ({proc.returncode}): {proc.stderr.decode(errors="replace")[-1500:]}')
            frames = []
            pixels = 0
            for tick, dest in zip(ticks, destinations):
                data = (root / f'frame-{tick}.ppm').read_bytes()
                parts = data.split(b'\n', 3)
                if len(parts) != 4 or parts[0] != b'P6' or parts[2] != b'255':
                    raise ValueError('invalid capture raster')
                w, h = map(int, parts[1].split())
                pixels += w * h
                if not (1 <= w <= 4096 and 1 <= h <= 4096) or len(parts[3]) != w*h*3 or pixels > 268435456:
                    raise ValueError('capture raster exceeds bounds or is truncated')
                if width is not None and (w != width or h != height):
                    raise ValueError('requested raster does not match native raster')
                frames.append((tick, dest, data, w, h))
            for tick, dest, data, w, h in frames:
                with open(dest, 'xb') as f:
                    written.append(dest)
                    f.write(data)
            return {'schema': VERSION, 'ok': True, 'source': PIN, 'core': receipt['sha256'], 'rom': digest(rom), 'tickDomain': 'xemu-frontend-presentation', 'firstFrame': 'first frontend presentation callback', 'frames': [{'tick': t, 'path': str(p), 'width': w, 'height': h} for t,p,_,w,h in frames], 'errors': []}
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
    print(json.dumps(result))
    sys.exit(0 if result['ok'] else 1)
