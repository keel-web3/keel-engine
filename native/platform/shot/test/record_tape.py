#!/usr/bin/env python3
"""Record a fresh tape from a built play-enabled desktop App, without OS input."""
import argparse
import hashlib
import json
import os
import pathlib
import queue
import struct
import subprocess
import tempfile
import threading
import time

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument('--app', required=True, type=pathlib.Path, help='play-enabled desktop executable')
parser.add_argument('--output', required=True, type=pathlib.Path, help='new tape path; must not exist')
parser.add_argument('--ticks', type=int, default=60)
parser.add_argument('--seed', type=int, help='optional explicit uint32 seed; omitted keeps the App default')
parser.add_argument('--width', type=int, default=640)
parser.add_argument('--height', type=int, default=360)
parser.add_argument('--tap-center', action='store_true')
parser.add_argument('--timeout', type=float, default=120)
args = parser.parse_args()
app, output = args.app.resolve(), args.output.absolute()
if not app.is_file() or not os.access(app, os.X_OK): parser.error('--app must name an executable')
if output.exists(): parser.error('--output already exists')
if not 0 <= args.ticks <= 1000000: parser.error('--ticks must be 0..1000000')
if args.seed is not None and not 0 <= args.seed <= 4294967295: parser.error('--seed must be 0..4294967295')
if not 1 <= args.width <= 4096 or not 1 <= args.height <= 4096: parser.error('picture dimensions must be 1..4096')
if args.timeout <= 0: parser.error('--timeout must be positive')

with tempfile.TemporaryDirectory(prefix='keel-record-tape-') as scratch:
    scratch = pathlib.Path(scratch)
    frames, tape = scratch / 'frames.bin', scratch / 'session tape.txt'
    env = dict(os.environ, KEEL_EDITOR_FRAMES=str(frames), KEEL_SAVE_DIR=str(scratch / 'saves'), KEEL_NO_REPLAY='1')
    env.pop('KEEL_EDITOR_SEED', None)
    app_process = subprocess.Popen([str(app), '--record'], stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                                   stderr=subprocess.STDOUT, text=True, bufsize=1, env=env)
    replies = queue.Queue()
    transcript = []

    def collect():
        for line in app_process.stdout:
            transcript.append(line)
            replies.put(line)

    threading.Thread(target=collect, daemon=True).start()

    def send(line):
        app_process.stdin.write(line + '\n')
        app_process.stdin.flush()

    def wait_reply(prefix):
        end = time.monotonic() + args.timeout
        while time.monotonic() < end:
            try:
                line = replies.get(timeout=.2)
                if line.startswith(prefix): return line.strip()
                if line.startswith(("Couldn't", 'Refused ')): raise RuntimeError(line.strip())
            except queue.Empty:
                if app_process.poll() is not None: raise RuntimeError('desktop app exited early')
        raise RuntimeError('no desktop reply: ' + prefix)

    def wait_frame(tick=None, after=0):
        end = time.monotonic() + args.timeout
        while time.monotonic() < end:
            try:
                with frames.open('rb') as f: header = f.read(20)
                if len(header) == 20:
                    frame, width, height, at, length = struct.unpack('<5I', header)
                    if frame > after and (tick is None or at == tick): return frame
            except FileNotFoundError:
                pass
            if app_process.poll() is not None: raise RuntimeError('desktop app exited early')
            time.sleep(.05)
        raise RuntimeError(f'no desktop frame at tick {tick}')

    try:
        send('p 1')
        send(f's {args.width} {args.height}')
        frame = wait_frame()
        if args.seed is not None:
            send(f'seed {args.seed}')
            wait_reply(f'Seeded {args.seed}:')
            frame = wait_frame(0, frame)
        send('g 0')
        frame = wait_frame(0, frame)
        if args.tap_center: send('c 0.5 0.5')
        if args.ticks:
            send('\n'.join('n' for _ in range(args.ticks)))
            wait_frame(args.ticks, frame)
        send('w ' + str(tape))
        wait_reply('Saved the tape,')
        raw = tape.read_bytes()
        lines = raw.decode('utf-8').splitlines()
        header = lines[0].split()
        if len(header) != 3 or header[:2] != ['keel-tape', '1']: raise RuntimeError('saved tape has no valid header')
        seed = int(header[2])
        if not 0 <= seed <= 4294967295 or (args.seed is not None and seed != args.seed): raise RuntimeError('saved tape has the wrong seed')
        runs = sum(int(line.split()[1]) for line in lines if line.startswith('r '))
        if runs != args.ticks: raise RuntimeError('saved tape has the wrong tick count')
        records = {}
        for line in lines:
            if line.startswith(('source ', 'render ', 'start ')):
                kind = line.split(' ', 1)[0]
                if kind in records: raise RuntimeError('saved tape repeats ' + kind)
                records[kind] = line.split()
        for kind in ('source', 'render'):
            if kind not in records or len(records[kind]) != 2 or len(records[kind][1]) != 64:
                raise RuntimeError('saved tape has no ' + kind + ' digest')
            int(records[kind][1], 16)
        if 'start' not in records or len(records['start']) != 3:
            raise RuntimeError('saved tape has no frame-zero input record')
        start = bytes.fromhex(records['start'][2])
        if hashlib.sha256(start).hexdigest() != records['start'][1] or json.loads(start) != []:
            raise RuntimeError('manual Play imported replay controls; use a build with the KEEL_NO_REPLAY fix')
        if args.tap_center and not any(line.startswith('c 0 ') for line in lines):
            raise RuntimeError('saved tape has no requested frame-zero tap')
        app_process.stdin.close()
        if app_process.wait(timeout=20) != 0:
            raise RuntimeError('desktop app failed after saving its tape')
        output.parent.mkdir(parents=True, exist_ok=True)
        created = False
        try:
            with output.open('xb') as f:
                created = True
                f.write(raw)
        except BaseException:
            if created: output.unlink(missing_ok=True)
            raise
        print(json.dumps({'tape': str(output), 'sha256': hashlib.sha256(raw).hexdigest(), 'seed': seed,
                          'ticks': runs, 'sourceIdentity': records['source'][1],
                          'renderSourceIdentity': records['render'][1], 'start': json.loads(start),
                          'appSha256': hashlib.sha256(app.read_bytes()).hexdigest()}, sort_keys=True))
    except Exception as error:
        raise SystemExit(str(error) + '\n' + ''.join(transcript[-20:])) from error
    finally:
        if app_process.stdin and not app_process.stdin.closed: app_process.stdin.close()
        try:
            app_process.wait(timeout=20)
        except subprocess.TimeoutExpired:
            app_process.terminate()
            try: app_process.wait(timeout=10)
            except subprocess.TimeoutExpired:
                app_process.kill()
                app_process.wait()
