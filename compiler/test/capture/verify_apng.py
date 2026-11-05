#!/usr/bin/env python3
"""Check CLI summary and decode APNG RGBA frames against their source PNGs."""
import json
import pathlib
import struct
import sys
import zlib

summary = json.loads(pathlib.Path(sys.argv[1]).read_text())
expected = [int(n) for n in sys.argv[2].split(',')]
fps = int(sys.argv[3])
assert summary['ok'] and summary['schema'] == 'molten-capture@1'
assert summary['target'] == (sys.argv[4] if len(sys.argv) > 4 else 'native') and summary['fps'] == fps
assert [frame['tick'] for frame in summary['frames']] == expected
assert summary['errors'] == []


def chunks(path):
    data = pathlib.Path(path).read_bytes()
    assert data[:8] == b'\x89PNG\r\n\x1a\n'
    pos = 8
    while pos < len(data):
        size = struct.unpack_from('>I', data, pos)[0]
        kind = data[pos + 4:pos + 8]
        body = data[pos + 8:pos + 8 + size]
        assert zlib.crc32(kind + body) == struct.unpack_from('>I', data, pos + 8 + size)[0]
        yield kind, body
        pos += size + 12
    assert pos == len(data)


def decode(data, width, height):
    raw = zlib.decompress(data)
    stride = width * 4
    assert len(raw) == (stride + 1) * height
    previous = [0] * stride
    pixels = bytearray()
    for y in range(height):
        pos = y * (stride + 1)
        kind = raw[pos]
        row = list(raw[pos + 1:pos + 1 + stride])
        for x in range(stride):
            a = row[x - 4] if x >= 4 else 0
            b = previous[x]
            c = previous[x - 4] if x >= 4 else 0
            if kind == 0:
                value = 0
            elif kind == 1:
                value = a
            elif kind == 2:
                value = b
            elif kind == 3:
                value = (a + b) // 2
            else:
                assert kind == 4
                p = a + b - c
                distances = [abs(p - a), abs(p - b), abs(p - c)]
                value = [a, b, c][distances.index(min(distances))]
            row[x] = (row[x] + value) & 255
        pixels.extend(row)
        previous = row
    return pixels


streams = []
for kind, body in chunks(summary['clip']):
    if kind == b'IHDR':
        width, height, depth, colour, _, _, interlace = struct.unpack('>IIBBBBB', body)
        assert (width, height) == (summary['width'], summary['height'])
        assert (depth, colour, interlace) == (8, 6, 0)
    elif kind == b'acTL':
        assert struct.unpack('>II', body)[0] == len(expected)
    elif kind == b'fcTL':
        assert struct.unpack('>HH', body[20:24]) == (1, fps)
        streams.append([])
    elif kind == b'IDAT':
        streams[-1].append(body)
    elif kind == b'fdAT':
        streams[-1].append(body[4:])
assert len(streams) == len(expected)
for frame, stream in zip(summary['frames'], streams):
    source = b''.join(body for kind, body in chunks(frame['path']) if kind == b'IDAT')
    assert decode(b''.join(stream), width, height) == decode(source, width, height)
print('APNG frames, timing, CRCs and decoded RGBA pixels match the PNGs')
