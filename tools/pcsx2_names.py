"""The table that lets the port read texture packs made for PCSX2: which of our textures each of their names stands for
(src/common/pcsx2_names.inc). The names are hashes of the PS2 version's data and alike in every pack for one release of
the game, so one complete pack is enough to make it. Its pictures are compared with every texture of assets/.
  python tools/pcsx2_names.py <pack folder> [sheet.png [from to]]   writes the table; pictures pairs of that likeness
"""
import io, pathlib, re, struct, sys, zlib
from concurrent.futures import ProcessPoolExecutor
import numpy as np
from PIL import Image, ImageDraw
import dave, pictures
ROOT = pathlib.Path(__file__).resolve().parent.parent; ASSETS = ROOT / "assets"; MASK = (1 << 64) - 1
SMALL, LARGE = 16, 64            # sides the pictures are compared at: all with all, then the likeliest again
LEAST, ALPHA, NEAR = 0.62, 40, 0.12  # likeness and difference in alpha of a pair; how close to the best another name is
FLAT = 3                         # deviation: a texture of one colour has no likeness to anything
OWN = ("fonts/", "prompt_")      # letters and buttons: the port draws these itself, the PS2's are of its own controller
P4, P8 = 16, pictures.P8
order = {}
def swizzle(px, w, h):
    if (w, h) not in order: order[w, h] = pictures.places(w, h)
    out = np.empty(w * h, np.uint8); out[order[w, h]] = px.reshape(h, w); return out.tobytes()
def loose(d):
    """a .tex: like tools/pictures.py, and the letters in 16 colours, whose last one fills the rest of the palette"""
    w, h, f = struct.unpack_from("<3H", d)
    if f == P4:
        b = np.frombuffer(d[78:78 + w * h // 2], np.uint8); px = np.empty(w * h, np.uint8)
        if len(b) * 2 == w * h: px[::2], px[1::2] = b & 15, b >> 4; yield w, h, P8, swizzle(px, w, h), d[14:78] + d[74:78] * 240
        return
    if not (f := pictures.LOOSE.get(f)): return
    palette = d[14:1038] if f == P8 else None; b = d[14 + len(palette or b""):][:pictures.size(w, h, f)]
    if len(b) == pictures.size(w, h, f): yield w, h, f, swizzle(np.frombuffer(b, np.uint8), w, h) if f == P8 else b, palette
def headers(d):
    """D3DTexture resources in a file: their place, address and description"""
    a = np.frombuffer(d[:len(d) // 4 * 4], "<u4"); c = a[:-4]
    for i in np.nonzero((c >> 16 == 4) & (c & 0xFFFF > 0) & (c & 0xFFFF < 64) & (a[2:-2] == 0) & (a[4:] == 0) & (a[3:-1] >> 4 & 15 == 2))[0]:
        f = int(a[i + 3]); w, h, kind = 1 << (f >> 20 & 15), 1 << (f >> 24 & 15), f >> 8 & 255
        if kind in (pictures.DXT1, pictures.DXT3, pictures.DXT5) and w <= 1024 and h <= 1024: yield int(i) * 4, int(a[i + 1]), w, h, kind
def packed(name, d):
    """an .xbck, all pixels by address from the first one's; the pages of an .xbpf, pixels right after each header"""
    base = None
    for o, data, w, h, f in headers(d):
        after = o + 20 + 127 & ~127
        if base is None: base = data - after
        at = after if name.endswith(".xbpf") else data - base
        if 0 <= at <= len(d) - pictures.size(w, h, f): yield w, h, f, d[at:at + pictures.size(w, h, f)], None
def shrink(im, side): return np.asarray(im.resize((side, side), Image.BOX if min(im.size) >= side else Image.BILINEAR), np.uint8).copy()
def game_part(job):
    archive, files = job; out = {}; source = open(archive, "rb") if archive else None
    for name, off, size, stored in files:
        if source: source.seek(off); d = source.read(stored); d = zlib.decompress(d, -15) if stored < size else d
        else: d = pathlib.Path(name).read_bytes()
        for t in loose(d) if name.endswith(".tex") else packed(name, d):
            if (k := pictures.key(*t)) not in out: im = pictures.decode(*t).convert("RGBA"); out[k] = name.replace("\\", "/"), shrink(im, SMALL), shrink(im, LARGE)
    return out
def game(run):
    jobs = []; kinds = (".tex", ".xbck", ".xbpf")
    for a in sorted(ASSETS.glob("assets_x.dat*")):
        files = [e for e in dave.entries(a) if e[0].endswith(kinds)]; jobs += [(a, files[i::8]) for i in range(8)]
    files = [(str(p), 0, 0, 0) for s in ("flash", "media", "resources") for p in (ASSETS / s).rglob("*") if p.suffix in kinds and "decal" not in p.name]
    jobs += [(None, files[i::8]) for i in range(8)]; found = {}
    for part in run(game_part, jobs):
        for k, v in part.items(): found.setdefault(k, v)
    return {k: v for k, v in found.items() if not any(o in v[0] for o in OWN)}
def ident(stem):
    """src/common/pcsx2_names.cpp, Ident: the two hashes of a name in one"""
    texture, palette = (*(int(p, 16) for p in stem.split("-")[:-1]), 0)[:2]
    return (texture ^ palette * 0x9E3779B97F4A7C15 & MASK) & MASK
def theirs(job):
    path, side = job
    try:
        with open(path, "rb") as f:
            head = f.read(128)
            if head[:4] == b"DDS " and head[84:88] == b"DXT5":  # only as fine a level as it takes
                h, w = struct.unpack("<II", head[12:20]); levels = max(struct.unpack("<I", head[28:32])[0], 1); at = 128
                for l in range(levels):
                    x, y = max(w >> l, 1), max(h >> l, 1); n = (x + 3) // 4 * ((y + 3) // 4) * 16
                    if max(x, y) <= side * 2 or l == levels - 1: break
                    at += n
                f.seek(at); b = bytearray(head); b[12:20] = struct.pack("<II", y, x); b[28:32] = struct.pack("<I", 1)
                im = Image.open(io.BytesIO(bytes(b) + f.read(n)))
            else: im = Image.open(path)
            a = shrink(im.convert("RGBA"), side)
    except Exception: return None
    a[..., 3] = np.minimum(a[..., 3] * (255 / 128), 255)  # 128 is opaque on the PS2
    return a
def unit(x): x = x.reshape(len(x), -1); x = x - x.mean(1, keepdims=True); return x / np.maximum(np.linalg.norm(x, axis=1, keepdims=True), 1e-3)
def likely(ours, them, most=8):
    """for each of ours the places of those most like it, by distance and by shape"""
    def faded(x): y = x.copy(); y[..., :3] *= .25 + .75 * x[..., 3:] / 255; y[..., 3] *= .5; return y.reshape(len(x), -1)
    a, b = faded(ours), faded(them); far = (a ** 2).sum(1)[:, None] + (b ** 2).sum(1)[None] - 2 * a @ b.T; alike = unit(ours[..., :3]) @ unit(them[..., :3]).T
    return [np.union1d(np.argpartition(f, most)[:most], np.argpartition(-s, most)[:most]) for f, s in zip(far, alike)]
def likeness(x, y):
    """(likeness, difference in alpha, deviation of x); what neither shows counts little"""
    x, y = x.astype(np.float32), y.astype(np.float32); w = np.maximum(x[..., 3:], y[..., 3:]) / 255 * .9 + .1; u, v = x[..., :3], y[..., :3]
    du, dv = u - (u * w).sum((0, 1)) / w.sum(), v - (v * w).sum((0, 1)) / w.sum(); own = (du * du * w).sum(); all_ = w.sum() * 3
    shape = (du * dv * w).sum() / max(np.sqrt(own * (dv * dv * w).sum()), 1e-3); far = np.sqrt((((u - v) ** 2) * w).sum() / all_); alpha = np.sqrt(((x[..., 3] - y[..., 3]) ** 2).mean())
    return shape - far / 150 - alpha / 400, alpha, np.sqrt(own / all_)
def main(folder, page=None, low=LEAST, high=2):
    files = [p for p in pathlib.Path(folder).rglob("*") if p.suffix.lower() in (".dds", ".png") and re.fullmatch(r"([0-9a-f]{1,16}-){1,2}[0-9a-f]{8}", p.stem)]
    assert files, "no images with PCSX2's names"
    with ProcessPoolExecutor(12) as pool:
        run = lambda f, jobs: pool.map(f, jobs, chunksize=1 if f is game_part else 64)
        ours = game(run); small = list(run(theirs, [(p, SMALL) for p in files])); files, small = zip(*((p, s) for p, s in zip(files, small) if s is not None))
        near = likely(np.stack([v[1] for v in ours.values()]).astype(np.float32), np.stack(small).astype(np.float32))
        need = sorted({int(j) for n in near for j in n}); large = dict(zip(need, run(theirs, [(files[j], LARGE) for j in need])))
    rows = {}; pairs = []; shown = 0
    for (k, (name, _, mine)), those in zip(ours.items(), near):
        found = sorted(((*likeness(mine, large[int(j)]), int(j)) for j in those), reverse=True)
        if found[0][2] < FLAT: continue
        shown += 1; good = [f for f in found if f[0] >= max(LEAST, found[0][0] - NEAR) and f[1] <= ALPHA][:3]
        for rank, f in enumerate(good): rows[ident(files[f[3]].stem), k] = rank
        pairs.append((found[0], name, mine, large[found[0][3]]))
    with open(ROOT / "src/common/pcsx2_names.inc", "w", newline="\n") as out:
        out.write("// made by tools/pcsx2_names.py: a name of PCSX2's, our key, and how many names suit that key better\n")
        for (theirs_, k), rank in sorted(rows.items()): out.write(f"{{0x{theirs_:016X}, 0x{k:016X}, {rank}}},\n")
    print(f"{len(ours)} textures, {shown} not flat, {len({k for _, k in rows})} with a picture among {len(files)}; {len(rows)} rows")
    if not page: return
    some = [p for p in pairs if low <= p[0][0] < high]; np.random.default_rng(1).shuffle(some); some = some[:72]
    sheet = Image.new("RGB", (12 * 150, 6 * 96), (70, 40, 70)); draw = ImageDraw.Draw(sheet)
    for i, (f, name, x, y) in enumerate(some):
        at = i % 12 * 150, i // 12 * 96
        for j, s in enumerate((x, y)): im = Image.fromarray(s); sheet.paste(im, (at[0] + j * 73, at[1]), im)
        draw.text((at[0], at[1] + 66), f"{f[0]:.2f} alpha {f[1]:.0f}\n{name.split('/')[-1][:20]}", "white", spacing=0)
    sheet.save(ROOT / "out/shots" / page)
if __name__ == "__main__":
    if len(sys.argv) < 2: sys.exit(__doc__)
    main(*sys.argv[1:3], *map(float, sys.argv[3:5]))
