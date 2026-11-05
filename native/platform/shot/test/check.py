#!/usr/bin/env python3
"""Run the offscreen App fixture and exercise the request and refusal contract."""
import hashlib
import json
import pathlib
import struct
import subprocess
import sys
import tempfile
import zlib

binary = pathlib.Path(sys.argv[1]).resolve()
with tempfile.TemporaryDirectory(prefix='keel-shot-test-') as temp:
    root = pathlib.Path(temp)
    request = {'schema': 'molten-capture-request@1', 'entry': '/fixture', 'output': str(root / 'out'),
               'at': [0, 60], 'width': 32, 'height': 24, 'exact': False, 'target': 'native'}
    def run(value, ok):
        (root / 'request.json').write_text(json.dumps(value))
        result = subprocess.run([str(binary), str(root / 'request.json'), str(root / 'summary.json')], capture_output=True, text=True)
        summary = json.loads((root / 'summary.json').read_text())
        assert (result.returncode == 0) == ok, (result.returncode, summary, result.stderr)
        assert summary['ok'] == ok and summary['schema'] == 'molten-capture@1'
        return summary
    summary = run(request, True)
    render = summary['renderSourceIdentity']
    assert len(render) == 64 and summary['renderSourceScope'] == 'keel-render-sources@1'
    assert [x['tick'] for x in summary['frames']] == [0, 60]
    def pixel(path):
        data = pathlib.Path(path).read_bytes()
        assert data[:8] == b'\x89PNG\r\n\x1a\n'
        pos, payload = 8, b''
        while pos < len(data):
            n = struct.unpack('>I', data[pos:pos+4])[0]
            kind = data[pos+4:pos+8]
            if kind == b'IDAT': payload += data[pos+8:pos+8+n]
            pos += n + 12
        raw = zlib.decompress(payload)
        assert raw[0] == 0
        return tuple(raw[1:5])
    p0, p60 = [pixel(f['path']) for f in summary['frames']]
    assert p0 != p60 and p0[3] == p60[3] == 255, (p0, p60)
    assert p0[1] == 102 and p60[1] == 153, 'fresh frame-zero input did not reach the first step'
    for update, word in [({'target': 'other'}, 'target'),
                         ({'tape': '/missing'}, 'tape'), ({'object': 'Ship#0'}, 'object'),
                         ({'at': [60, 0]}, 'sorted'), ({'input': '/missing'}, 'cannot read')]:
        summary = run({**request, **update}, False)
        assert word in summary['errors'][0], summary
    summary = run(request, True)
    assert summary['frames'][0]['objects'][0]['id'] == 'Ship#7'
    assert summary['frames'][0]['objects'][0]['visibility'] == 'visible'
    assert summary['frames'][0]['objects'][1]['visibility'] == 'unknown'
    framed = run({**request, 'object': 'Ship#7'}, True)
    assert framed['frames'][0]['framing'] == {'object': 'Ship#7', 'from': 'triangles'}
    assert framed['frames'][0]['objects'][0]['visibility'] == 'visible'
    named = run({**request, 'camera': 'test'}, True)
    assert named['frames'][0]['camera']['eye'] == [2, 3, 10]
    assert 'camera' in run({**request, 'camera': 'missing'}, False)['errors'][0]
    exact = run({**request, 'exact': True}, True)
    assert [pixel(f['path']) for f in exact['frames']] == [p0, p60]
    exact_bytes = [pathlib.Path(f['path']).read_bytes() for f in exact['frames']]
    repeated = run({**request, 'exact': True}, True)
    assert exact_bytes == [pathlib.Path(f['path']).read_bytes() for f in repeated['frames']]
    blocked = root / 'partial output'
    (blocked / 'frame-60.png').mkdir(parents=True)
    partial = run({**request, 'output': str(blocked)}, False)
    assert 'cannot write' in partial['errors'][0]
    assert [f['tick'] for f in partial['frames']] == [0]
    assert (blocked / 'frame-60.png').is_dir()
    assert not list(blocked.glob('*.tmp.*'))
    seeded = run({**request, 'seed': 7}, True)
    assert len(seeded['frames']) == 2
    assert pixel(seeded['frames'][1]['path']) == p60
    assert len(run({**request, 'seed': 4294967295}, True)['frames']) == 2
    assert 'invalid seed' in run({**request, 'seed': 4294967296}, False)['errors'][0]
    for update, word in [({'at': list(range(1001))}, '1000 frames'),
                         ({'width': 4096, 'height': 4096, 'at': list(range(17))}, 'pixel frame budget'),
                         ({'width': 4097}, 'width'), ({'at': [1000001]}, 'tick')]:
        refused = root / 'bounded-output'
        assert word in run({**request, 'output': str(refused), **update}, False)['errors'][0]
        assert not refused.exists()
    huge = root / 'huge-input.json'
    with huge.open('wb') as f: f.truncate(8 * 1024 * 1024 + 1)
    assert 'size limit' in run({**request, 'output': str(root / 'huge-output'), 'input': str(huge)}, False)['errors'][0]
    assert not (root / 'huge-output').exists()
    huge_tape = root / 'huge-tape.txt'
    with huge_tape.open('wb') as f: f.truncate(24 * 1024 * 1024 + 1)
    assert 'size limit' in run({**request, 'output': str(root / 'huge-tape-output'), 'tape': str(huge_tape)}, False)['errors'][0]
    assert not (root / 'huge-tape-output').exists()
    replay = root / 'input.json'
    replay.write_text(json.dumps({'schema': 'molten-replay@1', 'seed': 7, 'frames': 60, 'inputs': []}))
    assert len(run({**request, 'input': str(replay), 'seed': 7}, True)['frames']) == 2
    replay.write_text(json.dumps({'schema': 'molten-replay@1', 'entry': '/elsewhere', 'seed': 7, 'frames': 60, 'inputs': []}))
    assert 'entry does not match' in run({**request, 'input': str(replay)}, False)['errors'][0]
    replay.write_text(json.dumps({'schema': 'molten-replay@1', 'seed': 7, 'frames': 60, 'inputs': []}))
    mismatch = run({**request, 'input': str(replay), 'seed': 8}, False)
    assert 'seeds differ' in mismatch['errors'][0]
    replay.write_text(json.dumps({'schema': 'molten-replay@1', 'seed': 4294967295, 'frames': 60, 'inputs': []}))
    assert len(run({**request, 'input': str(replay), 'seed': 4294967295}, True)['frames']) == 2
    replay.write_text(json.dumps({'schema': 'molten-replay@1', 'seed': 4294967296, 'frames': 60, 'inputs': []}))
    assert 'invalid input seed' in run({**request, 'input': str(replay)}, False)['errors'][0]
    def encoded(tag, text):
        data = text.encode()
        return f'{tag} {hashlib.sha256(data).hexdigest()} {data.hex()}\n'
    tape = root / 'play tape.txt'
    source = 'a' * 64
    text = (f'keel-tape 1 7\nr 60 1 0 0 0 0\nc 0 12 8 32 24\nv test.value 1\nsource {source}\nrender {render}\n'
            + encoded('start', '[]') + encoded('level', 'edited level') + 'proof false\n')
    tape.write_text(text)
    taped = run({**request, 'tape': str(tape), 'seed': 7}, True)
    assert pixel(taped['frames'][0]['path']) == (51, 153, 204, 255)
    assert pixel(taped['frames'][1]['path']) == (204, 153, 204, 255)
    first = [pathlib.Path(f['path']).read_bytes() for f in taped['frames']]
    again = run({**request, 'tape': str(tape), 'seed': 7}, True)
    assert first == [pathlib.Path(f['path']).read_bytes() for f in again['frames']]
    tape.write_text(text.replace('v test.value 1', 'v test.shader 1'))
    refused = run({**request, 'exact': True, 'output': str(root / 'live-texture'), 'tape': str(tape)}, False)
    assert 'live texture has no exact CPU form' in refused['errors'][0]
    assert not (root / 'live-texture' / 'frame-0.png').exists()
    for broken, word in [(text.replace(source, 'b' * 64), 'source digest'),
                         (text.replace(render, 'f' * 64 if render != 'f' * 64 else 'e' * 64), 'render source digest'),
                         (text.replace('r 60', 'r 1000001'), 'pad run'),
                         (text.replace('c 0 12 8 32 24', 'c 0 12 8'), 'tap without'),
                         (text.replace('c 0 12 8 32 24', 'c 0 12 8 5000 24'), 'tap picture exceeds'),
                         (text.replace('test.value 1', 'no.such 1'), 'tuning refused'),
                         (text.replace('proof false', 'proof true'), 'proof flag'),
                         (text.replace(encoded('start', '[]'), encoded('start', '[{"frame":1,"set":"input.x"}]')), 'frame-zero'),
                         (text.replace('keel-tape 1 7', 'keel-tape 1 7 9'), 'seed')]:
        tape.write_text(broken)
        refused = root / 'refused'
        assert word in run({**request, 'output': str(refused), 'tape': str(tape)}, False)['errors'][0]
        assert not refused.exists()
    tape.write_text(text.replace(f'render {render}\n', ''))
    assert run({**request, 'tape': str(tape)}, True)['tapeRenderSourceIdentity'] == 'unavailable'
    assert 'legacy tape' in run({**request, 'exact': True, 'tape': str(tape)}, False)['errors'][0]
    print('offscreen PNG, tape replay, real camera hooks, object summaries and refusal cases pass:', p0, p60)
