# Finds the game's report in Cemu's memory: the page starts MOLT, then TLOM, then the size as a big-endian word, then a
# zero word, and the report follows. Cemu keeps guest memory in its own process, so this reads /proc/PID/mem.
import os, re, struct, sys, time
pid, out, limit = int(sys.argv[1]), sys.argv[2], int(sys.argv[3])
HEAD = b"MOLTTLOM"
CHUNK = 64 << 20

def pids(top):
    # The AppImage's AppRun starts Cemu itself as a child.
    found = [top]
    for p in os.listdir("/proc"):
        if p.isdigit():
            try:
                stat = open("/proc/%s/stat" % p).read()
            except OSError:
                continue
            if int(stat[stat.rindex(")") + 2:].split()[1]) in found:
                found.append(int(p))
    return found

def scan(p):
    try:
        maps = open("/proc/%d/maps" % p).read().splitlines()
        mem = open("/proc/%d/mem" % p, "rb", 0)
    except OSError:
        return None
    with mem:
        for line in maps:
            parts = line.split()
            if not parts[1].startswith("rw") or len(parts) > 5 and parts[5].startswith("["):
                continue
            lo, hi = (int(x, 16) for x in parts[0].split("-"))
            at = lo
            while at < hi:
                size = min(CHUNK + 4096, hi - at)
                try:
                    mem.seek(at)
                    data = mem.read(size)
                except OSError:
                    break
                i = data.find(HEAD)
                while i >= 0:
                    if i + 16 <= len(data):
                        length, zero = struct.unpack_from(">II", data, i + 8)
                        if zero == 0 and 32 <= length < (1 << 20):
                            mem.seek(at + i + 16)
                            report = mem.read(length)
                            if report[:4] == b"MOLT":
                                return report
                    i = data.find(HEAD, i + 1)
                at += CHUNK
    return None

end = time.time() + limit
while time.time() < end:
    try:
        os.kill(pid, 0)
    except OSError:
        print("Cemu stopped")
        sys.exit(1)
    for p in pids(pid):
        report = scan(p)
        if report is not None:
            open(out + ".sav", "wb").write(report)
            sys.exit(0)
    time.sleep(3)
print("no report")
sys.exit(1)
