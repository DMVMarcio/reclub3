"""Reads values from an F3 capture's memory.bin.   python -I tools/mem.py <capture folder|last> <address>[:count] ..."""
import os, struct, sys

root = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "out", "build", "release", "captures")
folder = sys.argv[1]
if folder == "last":
    folder = max((os.path.join(root, d) for d in os.listdir(root)), key=os.path.getmtime)
ranges = [tuple(int(x, 16) for x in l.split()) for l in open(os.path.join(folder, "memory.txt")).read().splitlines()[1:] if len(l.split()) == 3]
mem = open(os.path.join(folder, "memory.bin"), "rb")
for arg in sys.argv[2:]:
    at, _, count = arg.partition(":")
    at = int(at, 16)
    for i in range(int(count or "1", 0)):
        a, raw = at + i * 4, b"\0" * 4
        for start, size, offset in ranges:
            if start <= a < start + size:
                mem.seek(offset + a - start)
                raw = mem.read(4)
        print("%08X  %08X  %.6g" % (a, struct.unpack("<I", raw)[0], struct.unpack("<f", raw)[0]))
