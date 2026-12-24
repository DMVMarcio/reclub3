"""Puts pictures side by side, a row per folder of out/shots.   python tools/sheet.py <out.png> <folder> ..."""
import glob, os, re, sys
from PIL import Image, ImageDraw

W, H = 320, 180
shots = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "out", "shots")
rows = [(f, sorted(glob.glob(os.path.join(shots, f, "shot_*.png")), key=lambda p: int(re.findall(r"\d+", os.path.basename(p))[0]))) for f in sys.argv[2:]]
sheet = Image.new("RGB", (W * max(len(r) for _, r in rows), H * len(rows)))
draw = ImageDraw.Draw(sheet)
for y, (name, files) in enumerate(rows):
    for x, f in enumerate(files):
        sheet.paste(Image.open(f).convert("RGB").resize((W, H)), (x * W, y * H))
        draw.text((x * W + 4, y * H + 4), name + " " + re.findall(r"\d+", os.path.basename(f))[0], fill=(0, 255, 0))
sheet.save(os.path.join(shots, sys.argv[1]))
