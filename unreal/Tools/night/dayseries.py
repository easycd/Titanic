"""day.txt 로 찍은 하루 사진을 시각 순서로 한 장에 모은다: python dayseries.py -> Saved/day_east.jpg, day_west.jpg"""
import os
from PIL import Image, ImageDraw, ImageFont
HERE = os.path.dirname(os.path.abspath(__file__))
S = os.path.join(HERE, "..", "..", "Saved")
names = [l.split("|")[0] for l in open(os.path.join(HERE, "day.txt"), encoding="utf-8") if l.startswith("day_")]
font = ImageFont.truetype("C:/Windows/Fonts/malgun.ttf", 26)
W, H, N = 480, 270, 6
for side in ("east", "west"):
    use = [n for n in names if n.endswith(side)]
    out = Image.new("RGB", (W * N, H * -(-len(use) // N)))
    for i, n in enumerate(use):
        im = Image.open(os.path.join(S, "Screenshots", "Shots", n + ".png")).convert("RGB").resize((W, H), Image.LANCZOS)
        ImageDraw.Draw(im).text((8, 2), ("다음 날 " if n[4] == "n" else "") + n[5:7] + ":" + n[7:9], fill=(255, 235, 120), font=font, stroke_width=2, stroke_fill=(0, 0, 0))
        out.paste(im, (i % N * W, i // N * H))
    out.save(os.path.join(S, f"day_{side}.jpg"), quality=88)
