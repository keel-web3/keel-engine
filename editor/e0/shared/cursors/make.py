# Draws the KEEL cursor set at 1x, 2x and 3x, plus Windows .cur files. Run with python3. [private]
import os, struct
from io import BytesIO
from PIL import Image, ImageDraw

here = os.path.dirname(os.path.abspath(__file__))
LIGHT, DARK, ACCENT = (242, 243, 245, 255), (8, 9, 11, 255), (141, 155, 255, 255)
SS = 8  # drawn large, then shrunk, for clean edges

def shape(d, s, draw):
    # Outline first, then the same shapes inset as the fill.
    draw(d, s, DARK, 1.1)
    draw(d, s, LIGHT, 0)

def poly(d, s, pts, col, grow):
    q = [(x * s, y * s) for x, y in pts]
    d.line(q + q[:2], fill=col, width=int(max(1, grow * 2 * s)), joint='curve') if grow else None
    d.polygon(q, fill=col)

def rr(d, s, x0, y0, x1, y1, r, col, grow):
    d.rounded_rectangle([(x0 - grow) * s, (y0 - grow) * s, (x1 + grow) * s, (y1 + grow) * s], (r + grow) * s, fill=col)

def arrow(d, s, c, g):
    poly(d, s, [(4, 3), (4, 23), (9, 18.5), (12.5, 26), (16, 24.5), (12.8, 17.2), (19.5, 17)], c, g)

def fingers(d, s, c, g, tops):
    for i, top in enumerate(tops):
        x = 8.5 + i * 3.6
        rr(d, s, x, top, x + 3, 19, 1.5, c, g)
    rr(d, s, 8.5, 14, 22, 25, 4, c, g)

def hand(d, s, c, g):
    rr(d, s, 11.5, 3, 14.8, 19, 1.6, c, g)
    rr(d, s, 15, 10, 18, 19, 1.5, c, g)
    rr(d, s, 18.2, 11, 21.2, 19, 1.5, c, g)
    rr(d, s, 8, 14, 22, 25, 4, c, g)

def grab(d, s, c, g):
    fingers(d, s, c, g, [6, 4.5, 5, 7])
    poly(d, s, [(9, 16), (5, 12.5), (4, 14.5), (8.5, 22)], c, g)

def grabbing(d, s, c, g):
    fingers(d, s, c, g, [10.5, 10, 10, 11])

def dock(d, s, c, g):
    grabbing(d, s, c, g)
    if not g:
        rr(d, s, 20, 20, 28, 28, 0.5, DARK, 1)
        rr(d, s, 20, 20, 28, 28, 0.5, ACCENT, 0)
        rr(d, s, 21.5, 21.5, 26.5, 23.5, 0, DARK, 0)

def ew(d, s, c, g):
    rr(d, s, 8, 14.8, 24, 17.2, 0, c, g)
    poly(d, s, [(10, 10), (10, 22), (3, 16)], c, g)
    poly(d, s, [(22, 10), (22, 22), (29, 16)], c, g)
    if not g: rr(d, s, 15.4, 9, 16.6, 23, 0, ACCENT, 0)

def ns(d, s, c, g):
    rr(d, s, 14.8, 8, 17.2, 24, 0, c, g)
    poly(d, s, [(10, 10), (22, 10), (16, 3)], c, g)
    poly(d, s, [(10, 22), (22, 22), (16, 29)], c, g)
    if not g: rr(d, s, 9, 15.4, 23, 16.6, 0, ACCENT, 0)

def text(d, s, c, g):
    rr(d, s, 15, 6, 17, 26, 0, c, g)
    rr(d, s, 11.5, 4.5, 20.5, 6.5, 0.5, c, g)
    rr(d, s, 11.5, 25.5, 20.5, 27.5, 0.5, c, g)

def cross(d, s, c, g):
    for box in [(15, 3, 17, 12.5), (15, 19.5, 17, 29), (3, 15, 12.5, 17), (19.5, 15, 29, 17)]:
        rr(d, s, *box, 0, c, g)
    if not g: rr(d, s, 14.9, 14.9, 17.1, 17.1, 1, ACCENT, 0)

SET = {'arrow': (arrow, 4, 3), 'hand': (hand, 13, 3), 'grab': (grab, 15, 12), 'grabbing': (grabbing, 15, 14), 'dock': (dock, 15, 14),
       'ew': (ew, 16, 16), 'ns': (ns, 16, 16), 'text': (text, 16, 16), 'cross': (cross, 16, 16)}

def image(fn, size):
    big = Image.new('RGBA', (size * SS, size * SS), (0, 0, 0, 0))
    shape(ImageDraw.Draw(big), size * SS / 32, fn)
    return big.resize((size, size), Image.LANCZOS)

for name, (fn, hx, hy) in SET.items():
    blobs = []
    for scale in (1, 2, 3):
        im = image(fn, 32 * scale)
        im.save(os.path.join(here, name + ('.png' if scale == 1 else f'@{scale}x.png')), optimize=True)
        b = BytesIO(); im.save(b, 'PNG'); blobs.append((32 * scale, hx * scale, hy * scale, b.getvalue()))
    head = struct.pack('<HHH', 0, 2, len(blobs))
    at = 6 + 16 * len(blobs)
    for size, x, y, data in blobs:
        head += struct.pack('<BBBBHHII', size % 256, size % 256, 0, 0, x, y, len(data), at)
        at += len(data)
    with open(os.path.join(here, name + '.cur'), 'wb') as f:
        f.write(head + b''.join(b[3] for b in blobs))
