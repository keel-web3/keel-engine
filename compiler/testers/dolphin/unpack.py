# Takes a Dolphin RAM file apart: the report as NAME.sav, and the screen, which is in RAM as Y Cb Y Cr, as NAME.ppm.
import struct, sys
ram = open(sys.argv[1], 'rb').read()
report, size, screen, width, height = struct.unpack_from('>5I', ram, 0x1804)
open(sys.argv[2] + '.sav', 'wb').write(ram[report & 0x1FFFFFF:(report & 0x1FFFFFF) + size])
clip = lambda v: 0 if v < 0 else 255 if v > 255 else int(v)
out = bytearray()
for y in range(height):
    at = (screen & 0x1FFFFFF) + y * width * 2
    for x in range(0, width, 2):
        y0, cb, y1, cr = ram[at + x * 2:at + x * 2 + 4]
        for l in (y0, y1):
            l = 1.164 * (l - 16)
            out += bytes((clip(l + 1.596 * (cr - 128)), clip(l - 0.392 * (cb - 128) - 0.813 * (cr - 128)), clip(l + 2.017 * (cb - 128))))
open(sys.argv[2] + '.ppm', 'wb').write(b'P6\n%d %d\n255\n' % (width, height) + bytes(out))
