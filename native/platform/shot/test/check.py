#!/usr/bin/env python3
"""Run the offscreen App fixture and exercise the request and refusal contract."""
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
    for update, word in [({'exact': True}, 'exact'), ({'target': 'other'}, 'target'),
                         ({'tape': '/missing'}, 'tape'), ({'object': 'Ship#0'}, 'object'),
                         ({'at': [60, 0]}, 'sorted'), ({'input': '/missing'}, 'cannot read')]:
        summary = run({**request, **update}, False)
        assert word in summary['errors'][0], summary
    seeded = run({**request, 'seed': 7}, True)
    assert len(seeded['frames']) == 2
    replay = root / 'input.json'
    replay.write_text(json.dumps({'schema': 'molten-replay@1', 'seed': 7, 'frames': 60, 'inputs': []}))
    assert len(run({**request, 'input': str(replay), 'seed': 7}, True)['frames']) == 2
    replay.write_text(json.dumps({'schema': 'molten-replay@1', 'entry': '/elsewhere', 'seed': 7, 'frames': 60, 'inputs': []}))
    assert 'entry does not match' in run({**request, 'input': str(replay)}, False)['errors'][0]
    replay.write_text(json.dumps({'schema': 'molten-replay@1', 'seed': 7, 'frames': 60, 'inputs': []}))
    mismatch = run({**request, 'input': str(replay), 'seed': 8}, False)
    assert 'seeds differ' in mismatch['errors'][0]
    print('offscreen App PNG, seed, scripted input, and eight refusal cases pass:', p0, p60)
