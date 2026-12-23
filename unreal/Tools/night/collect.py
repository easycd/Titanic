"""review.txt 로 찍은 사진을 검토용 jpg 로 옮긴다: python collect.py 받을폴더"""
import os
import sys
from PIL import Image
HERE = os.path.dirname(os.path.abspath(__file__))
S, OUT = os.path.join(HERE, "..", "..", "Saved"), sys.argv[1]
os.makedirs(OUT, exist_ok=True)
for line in open(os.path.join(HERE, "review.txt"), encoding="utf-8"):
    n = line.split("|")[0]
    if not n[:2].isdigit():
        continue
    im, p, q = Image.open(os.path.join(S, "Screenshots", "Shots", n + ".png")).convert("RGB"), os.path.join(OUT, n + ".jpg"), 92
    im.save(p, quality=q)
    while os.path.getsize(p) > 1_500_000:
        q -= 6
        im.save(p, quality=q)
    Image.open(p).load()
    print(n, im.size, os.path.getsize(p) // 1024, "KB")
