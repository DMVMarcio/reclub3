"""The Portuguese of the game's texts (src/common/portuguese.inc). The file has no text of the game, only a code of each.
  python tools/translation.py sheet [filter]    write out/translation.tsv: the player's English texts beside ours
  python tools/translation.py pack              read the sheet, edited, back into portuguese.inc
  python tools/translation.py check             texts without a translation, codes of no text, and marks lost on the way
In the sheet a line end inside a text is \\n and a text left empty stays in English.
"""
import csv, io, pathlib, re, struct, sys, zlib
import dave
ROOT = pathlib.Path(__file__).resolve().parent.parent
ARCHIVE = ROOT / "assets/assets_x.dat"
FILE = ROOT / "src/common/portuguese.inc"
SHEET = ROOT / "out/translation.tsv"
TABLES = ("fonts/mcstrings_x.strtbl", "fonts/mcloadstrings_x.strtbl")
MARKS = re.compile("%[ds]|[⃞∆⊗└┘╚╝〇]")  # values and button signs
COMMANDS = {"", "time correction", "position", "size", "english"}
def code(text):  # FNV-1a over 16-bit units, as in src/common/translation.cpp
    h = 0xCBF29CE484222325
    for (unit,) in struct.iter_unpack("<H", text.encode("utf-16-le")): h = (h ^ unit) * 0x100000001B3 & (1 << 64) - 1
    return h
def files():
    with open(ARCHIVE, "rb") as f:
        for name, off, size, stored in dave.entries(ARCHIVE):
            name = name.lstrip("/")
            if name in TABLES or re.fullmatch(r"tune/subtitle/.*_x\.csv", name):
                f.seek(off); d = f.read(stored)
                yield name, zlib.decompress(d, -15) if stored < size else d
def table(b):
    """English is the first language: records of id, groups, font, text, two scales and two offsets"""
    at = struct.unpack_from("<I", b, 4)[0]; count = struct.unpack_from("<I", b, at)[0]; at += 4
    for _ in range(count):
        at += 6; at += 4 + struct.unpack_from("<I", b, at)[0]
        n = struct.unpack_from("<I", b, at)[0]; at += 4
        yield b[at:at + 2 * n].decode("utf-16-le").split("\0")[0]; at += 2 * n + 10
def texts():
    """every English text once, tables first, with the file it was first seen in"""
    all = dict(files()); seen = {}
    for name in sorted(all, key=lambda n: (TABLES.index(n) if n in TABLES else 9, n)):
        lines = table(all[name]) if name in TABLES else \
            (r[1] for r in csv.reader(io.StringIO(all[name].decode("latin-1"), newline="")) if len(r) > 1)
        for text in lines:
            if name in TABLES or text.strip().lower() not in COMMANDS: seen.setdefault(text, name)
    return seen
def ours():
    return {int(c, 16): t.replace('\\"', '"').replace("\\n", "\n").replace("\\\\", "\\")
            for c, t in re.findall(r'^\{(0x\w+), u"(.*)"\},$', FILE.read_text("utf-8"), re.M)} if FILE.exists() else {}
def write(pairs):
    """pairs of English and Portuguese, in the order of texts()"""
    rows = {}
    for english, text in pairs:
        if text and text != english:
            escaped = text.replace("\\", "\\\\").replace('"', '\\"').replace("\n", "\\n")
            assert rows.setdefault(code(english), escaped) == escaped, english
    FILE.write_text("// written by tools/translation.py\n" + "".join(f'{{0x{c:016X}, u"{t}"}},\n' for c, t in rows.items()),
                    "utf-8", newline="\n")
    print(len(rows), "texts in", FILE.relative_to(ROOT))
if __name__ == "__main__":
    sys.stdout.reconfigure(encoding="utf-8")
    cmd = sys.argv[1] if len(sys.argv) > 1 else ""
    if cmd == "sheet":
        have = ours(); flt = sys.argv[2].lower() if len(sys.argv) > 2 else ""; n = 0
        SHEET.parent.mkdir(exist_ok=True)
        with open(SHEET, "w", encoding="utf-8-sig", newline="") as f:
            out = csv.writer(f, delimiter="\t"); out.writerow(("file", "english", "portuguese"))
            for text, name in texts().items():
                row = [name, *(t.replace("\n", "\\n") for t in (text, have.get(code(text), "")))]
                if flt in " ".join(row).lower(): out.writerow(row); n += 1
        print(n, "texts in", SHEET.relative_to(ROOT))
    elif cmd == "pack":
        with open(SHEET, encoding="utf-8-sig", newline="") as f:
            edited = {r[1].replace("\\n", "\n"): r[2].replace("\\n", "\n") for r in list(csv.reader(f, delimiter="\t"))[1:]}
        have = ours()  # a filtered sheet leaves the others as they are
        write((t, edited.get(t, have.get(code(t), ""))) for t in texts())
    elif cmd == "check":
        have = ours(); all = {code(t): t for t in texts()}
        for c, t in all.items():
            if c not in have: print("English:", repr(t))
            elif sorted(MARKS.findall(t)) != sorted(MARKS.findall(have[c])): print("marks:", repr(t), repr(have[c]))
        print(len(have), "of", len(all), "texts translated;", len(have.keys() - all.keys()), "codes of no text")
    else: print(__doc__)
