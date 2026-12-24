"""Angel Studios / Rockstar San Diego archives: assets_x.dat ("Dave", names packed in 6 bits) and banks.dat ("DAVE").
  python tools/dave.py list assets/assets_x.dat [filter]
  python tools/dave.py extract assets/assets_x.dat out_folder [filter]
Header: magic, entries, table bytes, name bytes. Table at 0x800: name offset, data offset, size, stored size (raw deflate
when smaller). Names follow the table.
"""
import pathlib, struct, sys, zlib
CHARS = "\0 #$()-./?0123456789_abcdefghijklmnopqrstuvwxyz~"
def packed(b, o, prev):
    def six():
        bit = 0
        while True:
            p = o + bit // 8; s = bit % 8
            yield (int.from_bytes(b[p:p + 2].ljust(2, b"\0"), "little") >> s) & 63
            bit += 6
    g = six(); c = next(g); out = ""
    if c >= 0x38:  # shares a prefix with the name before it
        out = prev[:(next(g) - 32) * 8 + c - 0x38]; c = next(g)
    while c:
        out += CHARS[c] if c < len(CHARS) else f"<{c}>"; c = next(g)
    return out
def entries(path):
    with open(path, "rb") as f:
        magic, n, toc, names = struct.unpack("<4sIII", f.read(16))
        assert magic in (b"Dave", b"DAVE"), magic
        f.seek(0x800); t = f.read(toc); s = f.read(names)
    raw = [struct.unpack_from("<4I", t, i * 16) for i in range(n)]
    prev = ""; name = {}
    for e in raw:
        name[e[0]] = prev = packed(s, e[0], prev) if magic == b"Dave" else s[e[0]:s.index(b"\0", e[0])].decode("latin1")
    return [(name[e[0]], *e[1:]) for e in raw]
if __name__ == "__main__":
    cmd, path = sys.argv[1:3]; flt = sys.argv[-1].lower() if len(sys.argv) > (3 if cmd == "list" else 4) else ""
    for name, off, size, stored in entries(path):
        if flt not in name.lower() or (cmd == "extract" and name.endswith("/")): continue  # folders have entries too
        if cmd == "list": print(f"{off:10X} {size:9} {stored:9} {name}")
        else:
            out = (pathlib.Path(sys.argv[3]) / name.lstrip("/")).resolve()
            assert out.is_relative_to(pathlib.Path(sys.argv[3]).resolve()), name
            with open(path, "rb") as f: f.seek(off); d = f.read(stored)
            out.parent.mkdir(parents=True, exist_ok=True)
            out.write_bytes(zlib.decompress(d, -15) if stored < size else d)
