"""배치 평면도를 PNG 로 그린다."""
from PIL import Image, ImageDraw, ImageFont

import plant as P

S = 10          # px per m
M = 40          # margin px

COLORS = {
    "vehicle": (20, 20, 20),
    "trim_agv": (30, 90, 200),
    "chassis_hanger": (200, 120, 0),
    "transfer_agv": (30, 90, 200),
    "foh_hanger": (190, 60, 30),
    "park_front": (120, 120, 120),
    "park_rear": (120, 120, 120),
    "marriage_agv": (0, 140, 140),
    "foh_kit_agv": (0, 150, 60),
    "door_r": (150, 60, 170),
    "door_l": (210, 80, 150),
}


def px(x, y):
    return M + x * S, M + (P.BY - y) * S


def draw(layout, out_path):
    img = Image.new("RGB", (int(P.BX * S + 2 * M), int(P.BY * S + 2 * M)), (250, 250, 248))
    d = ImageDraw.Draw(img)
    try:
        font = ImageFont.truetype("DejaVuSans.ttf", 12)
    except OSError:
        font = ImageFont.load_default()
    d.rectangle([px(0, P.BY), px(P.BX, 0)], outline=(60, 60, 60), width=3)
    for y in P.COL_Y:
        d.line([px(0, y), px(P.BX, y)], fill=(225, 225, 225))
    for x in P.COL_X:
        for y in P.COL_Y:
            cx, cy = px(x, y)
            d.rectangle([cx - 3, cy - 3, cx + 3, cy + 3], fill=(90, 90, 90))
    for z in layout.get("zones", []):
        x0, y0, x1, y1 = z["rect"]
        d.rectangle([px(x0, y1), px(x1, y0)], outline=tuple(z.get("color", (170, 170, 170))), width=1)
        d.text(px(x0 + 0.3, y1 - 0.3), z["id"], fill=(120, 120, 120), font=font)
    for st in layout["stations"]:
        h = 2.6 if st["moving"] else 3.5
        w = P.PITCH / 2 if st["moving"] else 5.0
        fill = {"robot": (255, 224, 170), "manual": (214, 232, 255), "semi": (226, 240, 210),
                "auto": (235, 220, 245), "buffer": (238, 238, 238)}[st["kind"]]
        d.rectangle([px(st["x"] - w, st["y"] + h), px(st["x"] + w, st["y"] - h)], fill=fill, outline=(150, 150, 150))
        d.text(px(st["x"] - 1.4, st["y"] + h + 1.6), st["id"], fill=(40, 40, 40), font=font)
    for tid, tr in layout["tracks"].items():
        pts = [px(k[1], k[2]) for k in tr["keys"]]
        d.line(pts, fill=COLORS.get(tid, (0, 0, 0)), width=2 if tid != "vehicle" else 1)
    for x0, y0, x1, y1 in layout.get("fences", []):
        d.line([px(x0, y0), px(x1, y1)], fill=(200, 140, 0), width=2)
    for r in layout.get("robots", []):
        cx, cy = px(r["x"], r["y"])
        d.ellipse([cx - 5, cy - 5, cx + 5, cy + 5], fill=(240, 150, 0), outline=(120, 70, 0))
    for pr in layout.get("props", []):
        fp = pr.get("footprint")
        if fp:
            d.polygon([px(x, y) for x, y in fp], outline=(130, 130, 130))
    for w in layout.get("workers", []):
        cx, cy = px(w["x"], w["y"])
        d.ellipse([cx - 3, cy - 3, cx + 3, cy + 3], fill=(0, 110, 60))
    img.save(out_path)
