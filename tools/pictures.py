"""The game's menu pictures: the loose ones of assets_x.dat (texture_x/*.tex) and those inside the menu movies
(flash/*.xbck), under the names the port knows textures by (gpu/texturedumper, Key).
  python tools/pictures.py list [filter]             key, size, format and where each is
  python tools/pictures.py sheet out.png [filter]    contact sheet in out/shots, with the start of each key
The filter is a part of a file's name or of a key. Vehicles' movies are alike: only the first of each kind is read.
"""
import io, pathlib, re, struct, sys
import numpy as np
from PIL import Image, ImageDraw
import dave
ROOT = pathlib.Path(__file__).resolve().parent.parent
MASK = (1 << 64) - 1
P8, DXT1, DXT3, DXT5 = 0x0B, 0x0C, 0x0E, 0x0F
NAMES = {P8: "P8", DXT1: "DXT1", DXT3: "DXT3", DXT5: "DXT5"}
LOOSE = {1: P8, 14: P8, 22: DXT1, 24: DXT3, 26: DXT5}  # a .tex says its format in a way of its own
def size(w, h, f): return w * h // 2 if f == DXT1 else w * h
def places(w, h):
    """where the console keeps each pixel: the bits of x and y take turns"""
    x = np.zeros(w, int); y = np.zeros(h, int); to = 0; bit = 1
    while bit < max(w, h):
        if bit < w: x |= np.where(np.arange(w) & bit, 1 << to, 0); to += 1
        if bit < h: y |= np.where(np.arange(h) & bit, 1 << to, 0); to += 1
        bit <<= 1
    return y[:, None] + x[None, :]
def digest(data, h=1469598103934665603):
    """gpu/shaders.cpp, Hash"""
    k0, k1 = 0x9E3779B97F4A7C15, 0xE7037ED1A0B428DB
    def mix(a, b): r = a * b; return (r ^ r >> 64) & MASK
    seed = h ^ k0; whole = len(data) // 16 * 2
    words = struct.unpack_from(f"<{whole}Q", data)
    for x, y in zip(words[::2], words[1::2]): seed = mix(x ^ k1, y ^ seed)
    if r := len(data) - whole * 8:
        rest = data[-r:]
        x, y = (struct.unpack("<Q", rest[:8])[0], struct.unpack("<Q", rest[-8:])[0]) if r >= 8 else (int.from_bytes(rest, "little"), 0)
        seed = mix(x ^ k1, y ^ seed ^ r)
    return mix(seed ^ k0, len(data) ^ k1)
def key(w, h, f, data, palette=None):
    k = digest(data, digest(struct.pack("<3I", f, w, h)))
    return digest(palette, k) if palette else k
def loose():
    path = ROOT / "assets/assets_x.dat"
    with open(path, "rb") as file:
        for name, off, size_, stored in dave.entries(path):
            if not re.match(r"/?texture_x/.*\.tex$", name): continue
            file.seek(off); d = file.read(stored)
            if stored < size_: d = dave.zlib.decompress(d, -15)
            w, h, f = struct.unpack_from("<3H", d); f = LOOSE.get(f)
            if not f: continue
            palette = d[14:14 + 1024] if f == P8 else None
            d = d[14 + len(palette or b""):][:size(w, h, f)]
            if f == P8:
                swizzled = np.empty(w * h, np.uint8); swizzled[places(w, h)] = np.frombuffer(d, np.uint8).reshape(h, w)
                d = swizzled.tobytes()
            yield name.rsplit("/", 1)[-1][:-4], w, h, f, d, palette
def movies():
    seen = set()
    for path in sorted((ROOT / "assets/flash").glob("*.xbck")):
        kind = re.sub(r"_vp_.*", "", path.stem)
        if kind in seen: continue
        seen.add(kind); d = path.read_bytes(); base = None
        for o in range(0, len(d) - 20, 4):
            common, data, lock, format_, linear = struct.unpack_from("<5I", d, o)
            w, h, f = 1 << (format_ >> 20 & 15), 1 << (format_ >> 24 & 15), format_ >> 8 & 255
            if common >> 16 != 4 or not 0 < common & 0xFFFF < 64 or lock or linear or format_ >> 4 & 15 != 2: continue
            if f not in (DXT1, DXT3, DXT5) or w > 512 or h > 512: continue  # P8: the letters
            if base is None: base = data - (o + 20 + 127 & ~127)  # the first one's pixels follow it
            at = data - base
            if 0 <= at <= len(d) - size(w, h, f): yield path.stem, w, h, f, d[at:at + size(w, h, f)], None
def decode(w, h, f, data, palette):
    if f == P8:
        colors = np.frombuffer(palette, np.uint8).reshape(256, 4)[:, [2, 1, 0, 3]]
        return Image.fromarray(colors[np.frombuffer(data, np.uint8)[places(w, h)]])
    head = struct.pack("<4s7I44x2I4s5I5I", b"DDS ", 124, 0x1007, h, w, 0, 0, 0, 32, 4, NAMES[f].encode(), 0, 0, 0, 0, 0, 0x1000, 0, 0, 0, 0)
    return Image.open(io.BytesIO(head + data)).convert("RGBA")
def pictures(part=""):
    found = {}
    for name, *rest in (*loose(), *movies()):
        found.setdefault(key(*rest), (name, *rest))
    return {k: v for k, v in found.items() if part.lower() in v[0].lower() or part.upper() in f"{k:016X}"}
def sheet(found, out, side=96, across=16):
    rows = -(-len(found) // across); page = Image.new("RGB", (across * side, rows * (side + 26)), (60, 70, 95)); draw = ImageDraw.Draw(page)
    for i, (k, (name, *rest)) in enumerate(found.items()):
        x, y = i % across * side, i // across * (side + 26); picture = decode(*rest)
        s = min((side - 4) / picture.width, (side - 4) / picture.height)
        picture = picture.resize((max(1, int(picture.width * s)), max(1, int(picture.height * s))), Image.NEAREST)
        page.paste(picture, (x + 2, y + 2), picture); draw.text((x + 2, y + side), f"{k:016X}"[:8] + f"\n{name[:15]}", "white", spacing=0)
    page.save(ROOT / "out/shots" / out)
if __name__ == "__main__":
    if len(sys.argv) < 2: sys.exit(__doc__)
    found = pictures(sys.argv[-1] if len(sys.argv) > (2 if sys.argv[1] == "list" else 3) else "")
    if sys.argv[1] == "sheet": sheet(found, sys.argv[2])
    else:
        for k, (name, w, h, f, *_) in found.items(): print(f"{k:016X} {w}x{h} {NAMES[f]} {name}")
