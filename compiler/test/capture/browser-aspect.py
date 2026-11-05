#!/usr/bin/env python3
"""Compare the real Space host's centered scene at equal height and two aspect ratios."""
import json
import pathlib
import struct
import sys
import zlib


def rgba(path):
    data = pathlib.Path(path).read_bytes()
    assert data[:8] == b'\x89PNG\r\n\x1a\n'
    at, compressed = 8, bytearray()
    while at < len(data):
        size = struct.unpack_from('>I', data, at)[0]
        kind, body = data[at + 4:at + 8], data[at + 8:at + 8 + size]
        assert zlib.crc32(kind + body) == struct.unpack_from('>I', data, at + 8 + size)[0]
        if kind == b'IHDR':
            w, h, depth, colour, _, _, interlace = struct.unpack('>IIBBBBB', body)
            assert (depth, colour, interlace) == (8, 6, 0)
        if kind == b'IDAT': compressed.extend(body)
        at += size + 12
    raw = zlib.decompress(compressed)
    stride = w * 4
    assert len(raw) == (stride + 1) * h
    previous, output = [0] * stride, bytearray()
    for y in range(h):
        start = y * (stride + 1)
        kind, row = raw[start], list(raw[start + 1:start + 1 + stride])
        for x in range(stride):
            a, b = (row[x - 4] if x >= 4 else 0), previous[x]
            c = previous[x - 4] if x >= 4 else 0
            if kind == 0: value = 0
            elif kind == 1: value = a
            elif kind == 2: value = b
            elif kind == 3: value = (a + b) // 2
            else:
                assert kind == 4
                p = a + b - c
                distances = [abs(p - a), abs(p - b), abs(p - c)]
                value = [a, b, c][distances.index(min(distances))]
            row[x] = (row[x] + value) & 255
        output.extend(row)
        previous = row
    return w, h, output


summaries = [json.loads(pathlib.Path(path).read_text()) for path in sys.argv[1:]]
assert len(summaries) == 2
for summary, size in zip(summaries, [(640, 480), (854, 480)]):
    assert summary['ok'] and (summary['width'], summary['height']) == size
    assert summary['backend']['requested'] == 'webgl2' and summary['backend']['gpu'] == 'webgl2'
    assert [frame['tick'] for frame in summary['frames']] == [0, 2]
    assert all((f['renderWidth'], f['renderHeight'], f['scaled']) == (*size, False) for f in summary['frames'])
for index in range(2):
    aw, ah, a = rgba(summaries[0]['frames'][index]['path'])
    bw, bh, b = rgba(summaries[1]['frames'][index]['path'])
    assert (aw, ah, bw, bh) == (640, 480, 854, 480)
    total = same = 0
    for y in range(85, 270, 2):
        for x in range(200, 440, 2):
            i, j = (y * aw + x) * 4, (y * bw + x + 107) * 4
            if max(a[i:i + 3]) > 80:
                total += 1
                same += a[i:i + 3] == b[j:j + 3]
    assert total > 2000 and same / total > 0.70, (index, same, total)
    print(f'tick {summaries[0]["frames"][index]["tick"]}: {same}/{total} bright scene pixels match after centering')
