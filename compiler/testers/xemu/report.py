# Waits for the game's flag at physical 0x02000000 over xemu's monitor, then keeps its report in a file.
import os, re, socket, struct, sys, time
path, out, limit, emu = sys.argv[1], sys.argv[2], int(sys.argv[3]), int(sys.argv[4])
AT = 0x02000000

def say(s, line):
    s.sendall(line.encode() + b"\n")
    got = b""
    s.settimeout(5)
    while not got.endswith(b"(qemu) "):
        more = s.recv(65536)
        if not more:
            raise OSError("monitor closed")
        got += more
    return got.decode(errors="replace")

def word(s, at):
    text = say(s, "xp /1xw 0x%x" % at)
    return int(re.findall(r"[0-9a-f]+: (0x[0-9a-f]+)", text)[-1], 16)

end = time.time() + limit
s = None
while time.time() < end:
    try:
        os.kill(emu, 0)
    except OSError:
        print("xemu stopped")
        sys.exit(1)
    try:
        if s is None:
            s = socket.socket(socket.AF_UNIX)
            s.settimeout(5)
            s.connect(path)
            say(s, "")
        if word(s, AT) == 0x4D4F4C54:
            size = word(s, AT + 4)
            dump = out + ".ram"
            say(s, 'pmemsave 0x%x %d "%s"' % (AT + 8, size, dump))
            os.rename(dump, out + ".sav")
            sys.exit(0)
    except (OSError, IndexError):
        s = None
    time.sleep(1)
print("no report")
sys.exit(1)
