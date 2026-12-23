"""Saved/Screenshots/Shots 의 사진을 한 장에 모은다: python sheet.py 이름 이름 ... -> Saved/sheet.jpg"""
import os
import sys
from PIL import Image, ImageDraw

S = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "Saved")
D = os.path.join(S, "Screenshots", "Shots")
names = sys.argv[1:] or sorted(f[:-4] for f in os.listdir(D) if f.endswith(".png"))
W, H, N = 960, 540, 2
out = Image.new("RGB", (W * N, H * -(-len(names) // N)))
for i, n in enumerate(names):
    p = os.path.join(D, n + ".png")
    if os.path.exists(p):
        im = Image.open(p).convert("RGB").resize((W, H))
        ImageDraw.Draw(im).text((10, 8), n, fill=(255, 0, 255))
        out.paste(im, (i % N * W, i // N * H))
out.save(os.path.join(S, "sheet.jpg"), quality=85)
