# Waits for the ROM's flag at 0x01E00000 over PCSX2's PINE socket, then keeps its report in a file.
import os, socket, struct, sys, time
path, out, limit, emu = sys.argv[1], sys.argv[2], int(sys.argv[3]), int(sys.argv[4])
READ32, READ64 = 2, 3

def ask(s, op, at):
    s.sendall(struct.pack("<IBI", 9, op, at))
    want = 13 if op == READ64 else 9
    got = b""
    while len(got) < want:
        more = s.recv(want - len(got))
        if not more:
            raise OSError("socket closed")
        got += more
    if got[4] != 0:
        raise OSError("PINE refused")
    return got[5:]

def word(s, at):
    return struct.unpack("<I", ask(s, READ32, at))[0]

end = time.time() + limit
s = None
while time.time() < end:
    try:
        os.kill(emu, 0)
    except OSError:
        print("PCSX2 stopped")
        sys.exit(1)
    try:
        if s is None:
            s = socket.socket(socket.AF_UNIX)
            s.settimeout(5)
            s.connect(path)
        if word(s, 0x01E00000) == 0x4D4F4C54:
            start, size = word(s, 0x01E00004), word(s, 0x01E00008)
            data = b"".join(ask(s, READ64, start + i) for i in range(0, size, 8))[:size]
            with open(out + ".sav", "wb") as f:
                f.write(data)
            sys.exit(0)
    except OSError:
        s = None
    time.sleep(0.5)
print("no report")
sys.exit(1)
