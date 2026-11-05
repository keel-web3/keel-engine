"""Own the Windows runner tree and stop it if its WSL caller disappears."""
import importlib.util
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import threading
import time
import ctypes
from ctypes import wintypes

root = Path(sys.argv[1]).resolve()
root.mkdir()
(root / 'heartbeat').write_text('alive', encoding='utf-8')
try:
    print('ready', flush=True)
except BrokenPipeError:
    shutil.rmtree(root, ignore_errors=True)
    sys.exit(1)
job = None
proc = None
tail = bytearray()
abandoned = False
try:
    while not (root / 'config.json').exists():
        try:
            stale = time.time() - (root / 'heartbeat').stat().st_mtime > 8
        except FileNotFoundError:
            stale = True
        if stale:
            abandoned = True
            sys.exit(1)
        time.sleep(0.1)
    config = json.loads((root / 'config.json').read_text(encoding='utf-8'))
    source = root / 'capture' / 'owned-process.py'
    spec = importlib.util.spec_from_file_location('owned_process', source)
    owned = importlib.util.module_from_spec(spec)
    exec(compile(source.read_bytes(), str(source), 'exec'), owned.__dict__)
    job = owned.WindowsJob()
    job.k.QueryInformationJobObject.argtypes = (wintypes.HANDLE, ctypes.c_int, wintypes.LPVOID, wintypes.DWORD, wintypes.LPVOID)
    job.k.QueryInformationJobObject.restype = wintypes.BOOL
    env = os.environ.copy()
    env['PATH'] = str(Path(sys.executable).parent) + os.pathsep + env.get('PATH', '')
    env['TEMP'] = env['TMP'] = env['TMPDIR'] = str(root / 'temp')
    cmd = [config['node'], str(root / 'capture' / 'run.mjs'), str(root / 'request.json'), str(root / 'summary.json')]
    proc = subprocess.Popen(cmd, cwd=root, env=env, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                            creationflags=subprocess.CREATE_NO_WINDOW | 0x4)
    job.attach_and_resume(proc)
    (root / 'ready.json').write_text(json.dumps({'runnerPid': proc.pid, 'supervisorPid': os.getpid()}), encoding='utf-8')
    def drain():
        for data in iter(lambda: proc.stdout.read(8192), b''):
            tail.extend(data)
            if len(tail) > 65536:
                del tail[:-65536]
    reader = threading.Thread(target=drain, daemon=True)
    reader.start()
    while proc.poll() is None:
        class PidList(ctypes.Structure):
            _fields_ = [('assigned', wintypes.DWORD), ('count', wintypes.DWORD), ('pids', ctypes.c_size_t * 128)]
        pids = PidList()
        if job.k.QueryInformationJobObject(job.handle, 3, ctypes.byref(pids), ctypes.sizeof(pids), None):
            (root / 'job-pids.json').write_text(json.dumps(list(pids.pids[:pids.count])), encoding='utf-8')
        heartbeat = root / 'heartbeat'
        try:
            stale = time.time() - heartbeat.stat().st_mtime > 8
        except FileNotFoundError:
            stale = True
        if stale:
            abandoned = True
            job.stop()
            break
        time.sleep(0.2)
    proc.wait(timeout=10)
    reader.join(timeout=2)
    (root / 'diagnostics.log').write_bytes(tail)
    (root / 'exit.json').write_text(json.dumps({'status': proc.returncode, 'abandoned': abandoned}), encoding='utf-8')
    sys.exit(proc.returncode or 0)
finally:
    if job:
        job.close()
    if abandoned:
        # Windows may keep executable and cache handles briefly after job termination.
        for _ in range(100):
            shutil.rmtree(root, ignore_errors=True)
            if not root.exists():
                break
            time.sleep(0.1)
