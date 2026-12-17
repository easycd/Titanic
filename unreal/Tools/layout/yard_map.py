"""선적부두 야적장 지도.  python Tools/layout/yard_map.py [출력 경로]

layout.json 의 야적장 칸, 운반선, 완성차 도로와 Tools/geo 의 지도 자료로 그린다.
실제 방위(위가 북쪽)로 돌려서 그린다. 기본 출력은 ../docs/yard-map.png.
"""
import gzip
import json
import math
import os
import sys

from PIL import Image, ImageDraw, ImageFont

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, "..", ".."))
sys.path.insert(0, HERE)
import yard as Y  # noqa: E402

SS = 2                          # 이만큼 크게 그린 뒤 줄여서 선을 부드럽게
W, H = 2400, 1500               # 최종 크기 (px)
SCALE = 0.92                    # m 당 px (최종 크기 기준)
LOT_COLOR = {"A": (52, 120, 200), "B": (32, 150, 110), "C": (220, 130, 40)}
FONT_PATHS = ["/usr/share/fonts/truetype/wqy/wqy-zenhei.ttc", "C:/Windows/Fonts/malgun.ttf",
              "/System/Library/Fonts/AppleSDGothicNeo.ttc", "NanumGothic.ttf"]


def _font(size):
    for p in FONT_PATHS:
        try:
            return ImageFont.truetype(p, size * SS)
        except OSError:
            pass
    return ImageFont.load_default()


def _shade(c, k):
    return tuple(int(v + (255 - v) * k) for v in c)


class Map:
    def __init__(self, frame, center):
        a = math.radians(frame["az"])                  # +X 의 방위각. +Y 는 그보다 90도 작다
        self.ex, self.nx = math.sin(a), math.cos(a)
        self.ey, self.ny = math.sin(a - math.pi / 2), math.cos(a - math.pi / 2)
        self.c = self.en(*center)

    def en(self, x, y):
        return (x * self.ex + y * self.ey, x * self.nx + y * self.ny)

    def px(self, x, y):
        e, n = self.en(x, y)
        return ((W / 2 + (e - self.c[0]) * SCALE) * SS, (H / 2 - (n - self.c[1]) * SCALE) * SS)

    def pts(self, p):
        return [self.px(q[0], q[1]) for q in p]


def _rect(cx, cy, yaw, length, width):
    """중심, 길이 방향 yaw(도), 길이, 폭으로 네 꼭짓점."""
    a = math.radians(yaw)
    ux, uy = math.cos(a), math.sin(a)
    vx, vy = -uy, ux
    hl, hw = length / 2, width / 2
    return [(cx + ux * sl * hl + vx * sw * hw, cy + uy * sl * hl + vy * sw * hw)
            for sl, sw in ((1, 1), (1, -1), (-1, -1), (-1, 1))]


def _label(d, xy, text, font, fill, halo=(255, 255, 255), anchor="mm"):
    d.text(xy, text, font=font, fill=fill, anchor=anchor, stroke_width=3 * SS, stroke_fill=halo)


def draw(out_path):
    with open(os.path.join(ROOT, "Content", "Data", "layout.json"), encoding="utf-8") as f:
        yard = json.load(f)["yard"]
    with gzip.open(os.path.join(ROOT, "Tools", "geo", "ulsan.json.gz"), "rt", encoding="utf-8") as f:
        geo = json.load(f)

    m = Map(yard["frame"], (0.0, 0.0))
    e = [m.en(x, y) for z in yard["zones"] for x, y in z["polygon"]]
    m.c = ((min(a for a, _ in e) + max(a for a, _ in e)) / 2 + 60.0, (min(b for _, b in e) + max(b for _, b in e)) / 2 + 30.0)
    img = Image.new("RGB", (W * SS, H * SS), (238, 236, 230))
    d = ImageDraw.Draw(img)
    big, mid, small = _font(30), _font(19), _font(14)

    def visible(p):
        q = m.pts(p)
        xs, ys = [a for a, _ in q], [b for _, b in q]
        return max(xs) > 0 and min(xs) < W * SS and max(ys) > 0 and min(ys) < H * SS

    # 바탕: 물, 땅 쓰임, 건물, 도로
    for a in geo["areas"]:
        col = {"park": (214, 228, 200), "wood": (200, 220, 190), "grass": (214, 228, 200),
               "farm": (232, 230, 210), "industrial": (230, 226, 222)}.get(a["k"])
        if col and len(a["p"]) > 2 and visible(a["p"]):
            d.polygon(m.pts(a["p"]), fill=col)
    # 강: 해안선을 벽으로 두고 운반선 자리에서 채운다
    mask = Image.new("L", img.size, 0)
    md = ImageDraw.Draw(mask)
    for line in geo["coast"]:
        if visible(line):
            md.line(m.pts(line), fill=1, width=2 * SS)
    s0 = yard["ships"][0]
    ImageDraw.floodfill(mask, tuple(int(v) for v in m.px(s0["x"], s0["y"])), 2)
    img.paste((178, 208, 232), (0, 0), mask.point(lambda v: 255 if v else 0))
    for w in geo["water"]:
        if visible(w["p"]):
            d.polygon(m.pts(w["p"]), fill=(178, 208, 232))
            for h in w["holes"]:
                d.polygon(m.pts(h), fill=(238, 236, 230))
    for b in geo["buildings"]:
        if visible(b["p"]):
            d.polygon(m.pts(b["p"]), fill=(214, 208, 202), outline=(190, 184, 178))
    road_w = {"motorway": 9, "trunk": 8, "primary": 7, "secondary": 6, "tertiary": 5}
    for r in sorted(geo["roads"], key=lambda r: road_w.get(r["c"], 3)):
        if visible(r["p"]):
            wd = road_w.get(r["c"], 3)
            d.line(m.pts(r["p"]), fill=(255, 255, 255), width=wd * SS, joint="curve")

    # 주차장 윤곽과 칸
    for z in yard["zones"]:
        col = LOT_COLOR[z["id"]]
        d.polygon(m.pts(z["polygon"]), fill=_shade(col, 0.82), outline=_shade(col, 0.4), width=2 * SS)
    parts = {}
    for sid, part, band, col, k, x, y, yaw, lot in Y.slots(yard):
        n = int(part[1:])
        c = _shade(LOT_COLOR[lot], 0.15 if n % 2 else 0.42)
        d.polygon(m.pts(_rect(x, y, yaw, yard["slot"]["pitch"] - 0.6, yard["slot"]["width"] - 0.5)), fill=c)
        s = parts.setdefault(part, [0.0, 0.0, 0, lot])
        s[0] += x
        s[1] += y
        s[2] += 1

    # 안벽과 운반선
    d.line(m.pts(yard["quay"]["line"]), fill=(90, 90, 90), width=4 * SS)
    for s in yard["ships"]:
        hull = _rect(s["x"], s["y"], s["yaw"], s["length"], s["beam"])
        d.polygon(m.pts(hull), fill=(250, 250, 250), outline=(40, 60, 110), width=3 * SS)
        _label(d, m.px(s["x"], s["y"]), f"운반선 {s['id']}", mid, (40, 60, 110))

    # 완성차 도로(공장 → 인계 구역)와 선적 도로
    for src in yard["flow"]["sources"]:
        for path in src["drive"].values():
            for p in path:
                if len(p) > 1:
                    d.line(m.pts(p), fill=(230, 90, 60), width=4 * SS, joint="curve")
    load = yard["flow"]["load"]
    for line in [sh["line"] for sh in load["ships"]] + [k["line"] for k in load["links"]]:
        d.line(m.pts(line), fill=(140, 60, 170), width=5 * SS, joint="curve")

    # 인계 자리와 로봇 대기 자리
    for hub in yard["flow"]["hubs"]:
        for x, y, yaw in hub["bays"]:
            d.polygon(m.pts(_rect(x, y, yaw, 6.0, 2.9)), fill=(40, 180, 70), outline=(20, 100, 40))
        for x, y, yaw in hub["homes"]:
            d.polygon(m.pts(_rect(x, y, yaw, 4.7, 2.1)), fill=(90, 90, 90))
        bx = sum(b[0] for b in hub["bays"]) / len(hub["bays"])
        by = sum(b[1] for b in hub["bays"]) / len(hub["bays"])
        px, py = m.px(bx, by)
        _label(d, (px - 14 * SS, py), f"인계 구역 {hub['id']}", small, (20, 100, 40), anchor="rm")

    # 구역 이름
    for part, (sx, sy, n, lot) in sorted(parts.items()):
        _label(d, m.px(sx / n, sy / n), part, mid, _shade(LOT_COLOR[lot], -0.0))
    for z in yard["zones"]:
        cnt = sum(p[2] for k, p in parts.items() if p[3] == z["id"])
        q = m.pts(z["polygon"])
        xs, ys = [a for a, _ in q], [b for _, b in q]
        cx, cy = (min(xs) + max(xs)) / 2, (min(ys) + max(ys)) / 2
        at, anchor = {"A": ((min(xs) - 30 * SS, cy + 60 * SS), "rm"),       # 강 쪽
                      "B": ((cx, max(ys) + 34 * SS), "mm"),                  # 아래
                      "C": ((cx + 120 * SS, cy - 40 * SS), "lm")}[z["id"]]   # 오른쪽
        _label(d, at, f"{z['id']} {z['name']}", big, LOT_COLOR[z["id"]], anchor=anchor)
        _label(d, (at[0], at[1] + 36 * SS), f"{cnt:,}칸", mid, LOT_COLOR[z["id"]], anchor=anchor)

    # 범례, 축척, 방위
    lx, ly = 40 * SS, (H - 250) * SS
    d.rectangle([lx - 16 * SS, ly - 16 * SS, lx + 380 * SS, (H - 24) * SS], fill=(255, 255, 255), outline=(180, 180, 180))
    rows = [("box", LOT_COLOR["A"], "A 주차장 (A1~A6)"), ("box", LOT_COLOR["B"], "B 주차장 (B1~B6)"),
            ("box", LOT_COLOR["C"], "C 주차장 (C1~C6)"), ("line", (230, 90, 60), "완성차 도로 (공장 → 인계 구역)"),
            ("line", (140, 60, 170), "선적 도로 (→ 운반선 선미 램프, C → A 연결 도로)"), ("box", (40, 180, 70), "인계 자리, 회색은 주차 로봇 대기 자리")]
    for i, (kind, col, text) in enumerate(rows):
        y = ly + i * 34 * SS
        if kind == "box":
            d.rectangle([lx, y, lx + 26 * SS, y + 18 * SS], fill=col)
        else:
            d.line([(lx, y + 9 * SS), (lx + 26 * SS, y + 9 * SS)], fill=col, width=5 * SS)
        d.text((lx + 38 * SS, y + 9 * SS), text, font=small, fill=(40, 40, 40), anchor="lm")

    sx, sy = (W - 300) * SS, (H - 50) * SS
    length = 200 * SCALE * SS
    d.rectangle([sx, sy, sx + length / 2, sy + 8 * SS], fill=(40, 40, 40))
    d.rectangle([sx + length / 2, sy, sx + length, sy + 8 * SS], fill=(255, 255, 255), outline=(40, 40, 40))
    for v, t in ((0, "0"), (0.5, "100"), (1, "200 m")):
        _label(d, (sx + length * v, sy - 16 * SS), t, small, (40, 40, 40))
    nx, ny = (W - 70) * SS, 90 * SS
    d.polygon([(nx, ny - 40 * SS), (nx - 16 * SS, ny + 14 * SS), (nx, ny + 2 * SS), (nx + 16 * SS, ny + 14 * SS)], fill=(40, 40, 40))
    _label(d, (nx, ny + 36 * SS), "북", mid, (40, 40, 40))

    _label(d, (40 * SS, 40 * SS), f"울산 수출 선적부두 야적장 · 칸 {sum(p[2] for p in parts.values()):,} · 구역 {len(parts)} · 주차 로봇 {sum(len(h['homes']) for h in yard['flow']['hubs'])}조", big, (30, 30, 30), anchor="lm")
    _label(d, (40 * SS, 78 * SS), "칸 번호는 구역-열-칸 (예 B3-117-5). 같은 주차장 안의 구역은 진하기를 번갈아 칠함", small, (80, 80, 80), anchor="lm")
    _label(d, (W * SS - 20 * SS, H * SS - 14 * SS), "지도 자료 © OpenStreetMap contributors", _font(11), (120, 120, 120), anchor="rb")

    img.resize((W, H), Image.LANCZOS).quantize(256, dither=Image.Dither.NONE).save(out_path, optimize=True)   # 256색이면 크기가 1/3
    return out_path


if __name__ == "__main__":
    out = sys.argv[1] if len(sys.argv) > 1 else os.path.join(ROOT, "..", "docs", "yard-map.png")
    print(draw(out))
