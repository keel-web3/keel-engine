# Reads the game's report from RPCS3's TTY.log, where the PS3 build prints it as hex lines: "molten-report OFFSET HEX" and
# then "molten-report-end SIZE". report.py PID OUT LIMIT TTY_LOG: waits up to LIMIT seconds, or until RPCS3 stops.
import os, sys, time
pid, out, limit, tty = int(sys.argv[1]), sys.argv[2], int(sys.argv[3]), sys.argv[4]

def read():
    try:
        text = open(tty, "rb").read().decode("latin-1")
    except OSError:
        return None
    parts, size = {}, None
    for line in text.splitlines():
        w = line.split()
        if len(w) == 3 and w[0] == "molten-report":
            parts[int(w[1])] = bytes.fromhex(w[2])
        elif len(w) == 2 and w[0] == "molten-report-end":
            size = int(w[1])
    if size is None:
        return None
    data = b"".join(parts[k] for k in sorted(parts))
    if len(data) != size or data[:4] != b"MOLT":
        print("a broken report: %d of %d bytes" % (len(data), size))
        sys.exit(1)
    return data

end = time.time() + limit
while time.time() < end:
    report = read()
    if report is not None:
        open(out + ".sav", "wb").write(report)
        sys.exit(0)
    try:
        os.kill(pid, 0)
    except OSError:
        print("RPCS3 stopped")
        sys.exit(1)
    time.sleep(2)
print("no report")
sys.exit(1)
