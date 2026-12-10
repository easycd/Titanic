"""실제 지도·지형 자료를 받아 공장 좌표로 정리한다.

    python Tools/geo/build.py [--fetch]

출처
  - 건물 윤곽, 도로, 해안선, 물, 토지 이용: OpenStreetMap (© OpenStreetMap contributors, ODbL)
  - 지형 고도: Terrain Tiles (Mapzen, AWS 공개 자료. SRTM 등)
받은 원본은 Intermediate/geo 에 두고, 정리한 결과만 Tools/geo/ulsan.json.gz 로 저장소에 넣는다.

공장 좌표: 의장동(OSM way 1475182588)의 강 쪽 서쪽 모서리가 원점, 강변 벽을 따라 남동쪽이 +X, 내륙 쪽이 +Y.
"""
import gzip
import io
import json
import math
import os
import sys
import urllib.parse
import urllib.request

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, "..", ".."))
RAW = os.path.join(ROOT, "Intermediate", "geo")
OUT = os.path.join(HERE, "ulsan.json.gz")

LAT0, LON0, AZ = 35.5469246, 129.3680021, 136.4056     # 원점의 위경도, +X 의 방위각(도)
BBOX = (35.478, 129.285, 35.616, 129.452)              # 받는 범위 (남, 서, 북, 동)
DEM_Z, DEM_BOX = 12, (35.44, 129.23, 35.66, 129.51)
DEM_STEP, DEM_HALF = 25.0, 10000.0                     # 공장 좌표로 옮긴 고도 격자 간격과 반폭 (m)
SITE_ELEV = 4.0                                        # 공장 지반의 해발 고도 (m). 공장 좌표 z = 해발 - 이 값
EARTH = 6378137.0
AGENT = {"User-Agent": "titanic-twin-geo/1.0"}

QUERY = """[out:json][timeout:175][maxsize:1073741824][bbox:%f,%f,%f,%f];
(way["building"];way["highway"];way["natural"];way["waterway"];way["landuse"];way["railway"];way["man_made"];
 way["leisure"];way["amenity"="parking"];way["power"];node["power"="tower"];node["natural"="tree"];
 relation["natural"];relation["landuse"];relation["building"];relation["waterway"];);
out tags geom;""" % BBOX


def to_model(lat, lon):
    a = math.radians(AZ)
    e = np.radians(np.asarray(lon, float) - LON0) * EARTH * math.cos(math.radians(LAT0))
    n = np.radians(np.asarray(lat, float) - LAT0) * EARTH
    return e * math.sin(a) + n * math.cos(a), -e * math.cos(a) + n * math.sin(a)


def to_ll(x, y):
    a = math.radians(AZ)
    e = np.asarray(x, float) * math.sin(a) - np.asarray(y, float) * math.cos(a)
    n = np.asarray(x, float) * math.cos(a) + np.asarray(y, float) * math.sin(a)
    return LAT0 + np.degrees(n / EARTH), LON0 + np.degrees(e / (EARTH * math.cos(math.radians(LAT0))))


def _tile(lat, lon, z):
    n = 2.0 ** z
    return (np.asarray(lon) + 180) / 360 * n, (1 - np.arcsinh(np.tan(np.radians(lat))) / math.pi) / 2 * n


def fetch():
    os.makedirs(RAW, exist_ok=True)
    path = os.path.join(RAW, "osm.json")
    if not os.path.exists(path):
        req = urllib.request.Request("https://overpass-api.de/api/interpreter",
                                     data=urllib.parse.urlencode({"data": QUERY}).encode(), headers=AGENT)
        with open(path, "wb") as f:
            f.write(urllib.request.urlopen(req, timeout=300).read())
    path = os.path.join(RAW, "dem.npz")
    if not os.path.exists(path):
        from PIL import Image
        x0, y1 = _tile(DEM_BOX[0], DEM_BOX[1], DEM_Z)
        x1, y0 = _tile(DEM_BOX[2], DEM_BOX[3], DEM_Z)
        tx0, tx1, ty0, ty1 = int(x0), int(x1), int(y0), int(y1)
        h = np.zeros(((ty1 - ty0 + 1) * 256, (tx1 - tx0 + 1) * 256), np.float32)
        for tx in range(tx0, tx1 + 1):
            for ty in range(ty0, ty1 + 1):
                url = f"https://s3.amazonaws.com/elevation-tiles-prod/terrarium/{DEM_Z}/{tx}/{ty}.png"
                raw = urllib.request.urlopen(urllib.request.Request(url, headers=AGENT), timeout=60).read()
                a = np.asarray(Image.open(io.BytesIO(raw)).convert("RGB"), np.float32)
                h[(ty - ty0) * 256:(ty - ty0 + 1) * 256, (tx - tx0) * 256:(tx - tx0 + 1) * 256] = \
                    a[..., 0] * 256 + a[..., 1] + a[..., 2] / 256 - 32768
        np.savez_compressed(path, h=h, origin=np.array([tx0, ty0]))


def _line(geom):
    x, y = to_model([p["lat"] for p in geom], [p["lon"] for p in geom])
    pts = [[round(float(a), 1), round(float(b), 1)] for a, b in zip(x, y)]
    out = [pts[0]]
    for p in pts[1:]:
        if p != out[-1]:
            out.append(p)
    return out


def _rings(members, role):
    """관계의 조각난 길을 이어 닫힌 고리로 만든다."""
    parts = [_line(m["geometry"]) for m in members if m.get("geometry") and m.get("role", "outer") == role]
    rings = []
    while parts:
        ring = parts.pop()
        grown = True
        while ring[0] != ring[-1] and grown:
            grown = False
            for i, p in enumerate(parts):
                if p[0] == ring[-1]:
                    ring += p[1:]
                elif p[-1] == ring[-1]:
                    ring += p[-2::-1]
                elif p[-1] == ring[0]:
                    ring = p[:-1] + ring
                elif p[0] == ring[0]:
                    ring = p[:0:-1] + ring
                else:
                    continue
                parts.pop(i)
                grown = True
                break
        if len(ring) >= 4 and ring[0] == ring[-1]:
            rings.append(ring)
    return rings


def _num(text, default=None):
    try:
        return float(str(text).replace("m", "").split(";")[0])
    except (TypeError, ValueError):
        return default


AREA_KINDS = {
    "wood": "wood", "forest": "wood", "scrub": "scrub", "heath": "scrub", "grass": "grass", "meadow": "grass",
    "grassland": "grass", "farmland": "farm", "allotments": "farm", "wetland": "reed", "beach": "sand", "sand": "sand",
    "bare_rock": "rock", "residential": "residential", "industrial": "industrial", "commercial": "commercial",
    "retail": "commercial", "construction": "bare", "greenfield": "bare", "landfill": "bare", "railway": "rail_yard",
    "cemetery": "grass", "park": "park", "pitch": "pitch", "golf_course": "grass", "garden": "park",
}


def prepare():
    with open(os.path.join(RAW, "osm.json"), encoding="utf-8") as f:
        elements = json.load(f)["elements"]
    out = dict(coast=[], water=[], buildings=[], roads=[], rails=[], areas=[], tanks=[], towers=[], trees=[],
               tree_rows=[], piers=[], lines=[], aisles=[], parking=[])
    for e in elements:
        t = e.get("tags", {})
        if e["type"] == "node":
            x, y = to_model(e["lat"], e["lon"])
            (out["towers"] if t.get("power") == "tower" else out["trees"]).append([round(float(x), 1), round(float(y), 1)])
            continue
        if e["type"] == "relation":
            outer, inner = _rings(e.get("members", []), "outer"), _rings(e.get("members", []), "inner")
        else:
            g = _line(e["geometry"])
            outer, inner = ([g] if len(g) >= 4 and g[0] == g[-1] else []), []
        line = None if e["type"] == "relation" else _line(e["geometry"])
        nat, land = t.get("natural"), t.get("landuse")
        if nat == "coastline" and line:
            out["coast"].append(line)
        elif "building" in t:
            for ring in outer:
                out["buildings"].append(dict(p=ring[:-1], k=t["building"], lv=_num(t.get("building:levels")),
                                             h=_num(t.get("height")), min=_num(t.get("min_level"), 0), id=e["id"]))
        elif t.get("man_made") in ("storage_tank", "gasometer", "silo") and outer:
            a = np.asarray(outer[0][:-1])
            c = a.mean(axis=0)
            out["tanks"].append([round(float(c[0]), 1), round(float(c[1]), 1),
                                 round(float(np.hypot(*(a - c).T).mean()), 1), _num(t.get("height"))])
        elif nat == "water" or t.get("waterway") in ("riverbank", "dock") or land in ("basin", "reservoir"):
            for ring in outer:
                out["water"].append(dict(p=ring[:-1], holes=[r[:-1] for r in inner] if e["type"] == "relation" else []))
        elif "highway" in t and line:
            if t["highway"] in ("proposed", "construction", "platform", "rest_area", "elevator", "corridor"):
                continue
            if t.get("service") == "parking_aisle":
                out["aisles"].append(line)
                continue
            out["roads"].append(dict(p=line, c=t["highway"], l=_num(t.get("lanes")), b=1 if t.get("bridge") else 0,
                                     t=1 if t.get("tunnel") else 0, o=1 if t.get("oneway") == "yes" else 0,
                                     ly=_num(t.get("layer"), 0), w=_num(t.get("width")), a=1 if t.get("area") == "yes" else 0))
        elif t.get("railway") in ("rail", "light_rail") and line:
            out["rails"].append(dict(p=line, b=1 if t.get("bridge") else 0, t=1 if t.get("tunnel") else 0))
        elif t.get("man_made") in ("pier", "breakwater", "groyne", "quay") and line:
            out["piers"].append(dict(p=line, k=t["man_made"], closed=1 if line[0] == line[-1] else 0))
        elif t.get("power") == "line" and line:
            out["lines"].append(line)
        elif nat == "tree_row" and line:
            out["tree_rows"].append(line)
        elif t.get("amenity") == "parking":
            for ring in outer:
                out["parking"].append(ring[:-1])
        else:
            kind = AREA_KINDS.get(nat) or AREA_KINDS.get(land) or AREA_KINDS.get(t.get("leisure"))
            if kind:
                for ring in outer:
                    out["areas"].append(dict(p=ring[:-1], k=kind))

    # 고도 격자를 공장 좌표로 옮긴다 (쌍선형 보간)
    dem = np.load(os.path.join(RAW, "dem.npz"))
    h, (tx0, ty0) = dem["h"], dem["origin"]
    n = int(2 * DEM_HALF / DEM_STEP) + 1
    axis = -DEM_HALF + np.arange(n) * DEM_STEP
    gx, gy = np.meshgrid(axis, axis)
    lat, lon = to_ll(gx, gy)
    tx, ty = _tile(lat, lon, DEM_Z)
    u = np.clip((tx - tx0) * 256 - 0.5, 0, h.shape[1] - 1.001)
    v = np.clip((ty - ty0) * 256 - 0.5, 0, h.shape[0] - 1.001)
    iu, iv = u.astype(int), v.astype(int)
    fu, fv = u - iu, v - iv
    z = (h[iv, iu] * (1 - fu) + h[iv, iu + 1] * fu) * (1 - fv) + (h[iv + 1, iu] * (1 - fu) + h[iv + 1, iu + 1] * fu) * fv
    out["dem"] = dict(x0=-DEM_HALF, y0=-DEM_HALF, step=DEM_STEP, n=n,
                      z=np.round((z - SITE_ELEV) * 10).astype(int).ravel().tolist())     # 0.1 m 단위, 행은 y 순서
    out["frame"] = dict(lat0=LAT0, lon0=LON0, az=AZ, site_elev=SITE_ELEV,
                        source="OpenStreetMap contributors (ODbL), Terrain Tiles (Mapzen/AWS)")
    with gzip.open(OUT, "wt", encoding="utf-8", compresslevel=9) as f:
        json.dump(out, f, separators=(",", ":"))
    print({k: len(v) for k, v in out.items() if isinstance(v, list)}, "->", os.path.getsize(OUT), "bytes")


if __name__ == "__main__":
    if "--fetch" in sys.argv or not os.path.exists(os.path.join(RAW, "osm.json")) or not os.path.exists(os.path.join(RAW, "dem.npz")):
        fetch()
    prepare()
