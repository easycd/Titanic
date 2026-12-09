"""건물, 바닥 구역, 고정 설비, 소방 설비 배치."""
import math

import equip as E
import plant as P

# 에셋별 외곽 치수 (x 길이, y 길이, 높이). 원점은 바닥 중심이고 +X 가 정면이다.
CATALOG = {
    "rack_flow": (2.4, 0.9, 2.0),
    "rack_pallet": (2.7, 1.1, 4.5),
    "workbench": (1.6, 0.7, 0.9),
    "cabinet_tool": (0.9, 0.5, 1.8),
    "robot_controller": (0.6, 0.8, 1.4),
    "andon_board": (1.8, 0.2, 0.7),
    "kit_cart": (0.8, 1.6, 1.1),
    "feeder_headliner": (2.7, 1.3, 1.95),
    "stand_crashpad": (0.7, 1.9, 1.25),
    "stand_glass_f": (1.2, 1.5, 1.75),
    "stand_glass_r": (0.8, 1.4, 1.75),
    "stand_fem": (0.7, 0.9, 1.5),
    "conveyor_wheel": (1.4, 0.8, 0.7),
    "stand_seat": (0.7, 0.6, 0.52),
    "gantry_headliner": (7.2, 7.4, 5.6),
    "robot_riser_50": (0.6, 0.6, 0.5),
    "stand_battery": (3.0, 1.9, 0.9),
    "stand_pe_module": (2.0, 1.4, 1.0),
    "jib_crane": (0.6, 0.6, 4.5),
    "fill_station": (1.6, 0.9, 2.6),
    "vision_gate": (0.6, 5.0, 3.4),
    "assist_arm": (0.8, 0.8, 3.2),
    "ok_alignment_rig": (6.4, 3.6, 0.35),
    "ok_adas_frame": (1.2, 5.4, 3.6),
    "ok_roll_brake": (6.0, 3.4, 0.3),
    "ok_bsr_drum": (6.0, 3.4, 0.3),
    "ok_wind_booth": (13.0, 7.0, 4.2),
    "ok_vision_tunnel": (8.0, 5.0, 3.4),
    "ok_light_tunnel": (12.0, 6.0, 3.6),
    "asrs_rack": (60.0, 1.4, 5.2),
    "asrs_crane": (2.2, 1.2, 5.2),
    "conveyor_roller": (6.0, 1.0, 0.8),
    "drop_lifter": (2.6, 2.6, 8.4),
    "charger_amr": (0.9, 0.5, 1.3),
    "car_lift": (4.6, 3.0, 2.0),
    "room_start_lounge": (16.0, 14.0, 3.4),
    "room_onoff_lounge": (16.0, 14.0, 6.8),
    "stair_mezz": (9.0, 1.6, 6.0),
    "fire_extinguisher": (0.3, 0.3, 0.6),
    "fire_hydrant_box": (0.7, 0.25, 1.3),
    "fire_alarm": (0.25, 0.1, 0.25),
    "exit_sign": (0.5, 0.08, 0.22),
    "emergency_light": (0.3, 0.12, 0.15),
    "fire_blanket_box": (1.2, 0.5, 1.0),
    "immersion_tank": (6.2, 2.8, 1.6),
    "eyewash": (0.5, 0.5, 2.2),
    "aed_box": (0.4, 0.2, 0.5),
    "light_curtain_post": (0.1, 0.1, 2.0),
}

MEZZ = dict(x0=20.0, x1=160.0, y0=0.0, y1=18.0, z=P.Z_MEZZ)

# 벽 개구부: (벽, 중심 위치, 폭, 높이, 바닥 높이, 종류)
OPENINGS = [
    ("W", P.Y_TRIM, 4.2, 4.0, 0.0, "agv"),
    ("W", P.Y_TRIM_RET, 3.6, 3.2, 0.0, "agv"),
    ("W", P.Y_OK, 5.0, 4.0, 0.0, "vehicle"),
    ("W", 14.0, 1.8, 2.3, 0.0, "exit"),
    ("W", 72.0 + 7.0, 1.8, 2.3, 0.0, "exit"),
    ("E", 10.0, 5.0, 4.5, 0.0, "truck"),
    ("E", 27.0, 1.8, 2.3, 0.0, "exit"),
    ("E", 63.0, 1.8, 2.3, 0.0, "exit"),
    ("E", 99.0, 1.8, 2.3, 0.0, "exit"),
    ("S", 10.0, 1.8, 2.3, 0.0, "exit"),
    ("S", 170.0, 1.8, 2.3, 0.0, "exit"),
    ("N", 30.0, 1.8, 2.3, 0.0, "exit"),
    ("N", 70.0, 1.8, 2.3, 0.0, "exit"),
    ("N", 110.0, 1.8, 2.3, 0.0, "exit"),
    ("N", 150.0, 1.8, 2.3, 0.0, "exit"),
] + [("S", x, 4.0, 4.5, P.Z_MEZZ, "dock") for x in (50.0, 70.0, 90.0, 110.0, 130.0)] \
  + [("S", x, 1.8, 2.3, P.Z_MEZZ, "exit") for x in (30.0, 150.0)]


def building():
    cols = [dict(x=x, y=y) for x in P.COL_X for y in P.COL_Y]
    mezz_cols = [dict(x=x, y=9.0) for x in P.COL_X if MEZZ["x0"] <= x <= MEZZ["x1"]]
    mezz_cols += [dict(x=x, y=y) for x in range(30, 160, 20) for y in (0.0, 9.0, 18.0)]
    return dict(
        size=[P.BX, P.BY], col_x=P.COL_X, col_y=P.COL_Y, col_size=P.COL_SIZE,
        z_truss=P.Z_TRUSS, z_roof=P.Z_ROOF, columns=cols,
        mezzanine=dict(MEZZ, columns=mezz_cols),
        openings=[dict(wall=w, pos=c, width=wd, height=h, sill=s, kind=k) for w, c, wd, h, s, k in OPENINGS],
        skylights=[dict(x=x + 10.0, y=y + 9.0, w=12.0, d=3.0) for x in P.COL_X[:-1] for y in P.COL_Y[1:-1]],
        window_band=dict(z0=7.2, z1=10.2, walls=["N", "S"]),
        sprinklers=dict(z=P.Z_TRUSS - 0.4, x0=2.5, dx=5.0, nx=36, y0=2.25, dy=4.5, ny=24),
        lights=dict(z=P.Z_TRUSS - 0.6, x0=5.0, dx=10.0, nx=18, y0=4.5, dy=9.0, ny=12),
    )


def exits():
    """대피에 쓰는 1층 출입구 좌표."""
    out = []
    for w, c, wd, h, s, k in OPENINGS:
        if k != "exit" or s > 0:
            continue
        x, y = {"W": (0.0, c), "E": (P.BX, c), "S": (c, 0.0), "N": (c, P.BY)}[w]
        out.append(dict(id=f"EXIT-{w}{int(c)}", x=x, y=y, wall=w))
    return out


def zones():
    z = []

    def add(zid, x0, y0, x1, y1, kind, color=(170, 170, 170)):
        z.append(dict(id=zid, rect=[x0, y0, x1, y1], kind=kind, color=list(color)))

    green, blue, red = (60, 160, 90), (70, 120, 210), (210, 70, 60)
    add("WALK-W", 2.0, 2.0, 4.0, P.BY - 2.0, "walkway", green)
    add("WALK-E", P.BX - 4.0, 2.0, P.BX - 2.0, P.BY - 2.0, "walkway", green)
    add("WALK-S", 2.0, 18.6, P.BX - 2.0, 20.2, "walkway", green)
    add("WALK-N", 2.0, P.BY - 3.6, P.BX - 2.0, P.BY - 2.0, "walkway", green)
    add("AGV-TRIM-RET", 4.5, P.Y_TRIM_RET - 1.1, 151.2, P.Y_TRIM_RET + 1.1, "agv", blue)
    add("AGV-XFER", P.X_XFER - 1.4, P.Y_CH - 1.4, P.X_FL + 1.4, P.Y_FOH + 1.4, "agv", blue)
    add("AGV-SUB", 103.0, P.Y_SUB - 1.2, 132.5, P.Y_SUB + 1.2, "agv", blue)
    add("AGV-KIT-N", 20.0, P.Y_FOH_RET - 0.8, 168.0, P.Y_FOH_RET + 0.8, "agv", blue)
    add("AMR-W", 6.5, 20.5, 9.5, 92.0, "agv", blue)
    add("AMR-E", 162.5, 2.0, 165.5, 72.0, "agv", blue)
    add("AMR-TRIM-S", 9.5, 33.6, 162.5, 35.6, "agv", blue)
    add("AMR-CH-S", 9.5, 53.0, 100.0, 54.6, "agv", blue)
    add("ASRS", 26.0, 3.0, 92.0, 16.0, "storage")
    add("KIT", 94.0, 2.5, 150.0, 16.5, "kit")
    add("KIT-FOH", 167.0, 74.0, 178.0, 88.0, "kit")
    add("SPECIAL", 164.0, 91.5, 178.0, 106.0, "special")
    add("BACKUP-T", 62.0, 46.6, 72.0, 49.8, "backup", red)
    add("BACKUP-C", 86.0, 57.3, 100.0, 59.4, "backup", red)
    add("BACKUP-F", 60.0, 82.6, 72.0, 85.6, "backup", red)
    add("PARK", 143.0, 77.0, 157.0, 82.0, "agv", blue)
    for c in E.robot_cells():
        add("CELL-" + c["id"], c["x0"], c["y0"], c["x1"], c["y1"], "robot_cell", (230, 150, 0))
    return z


def track_asset(seg):
    return f"robot_track_{int(seg['width'] * 100)}_{int(round((seg['x1'] - seg['x0']) * 100))}"


def _rect(x, y, lx, ly, yaw):
    c, s = math.cos(math.radians(yaw)), math.sin(math.radians(yaw))
    pts = []
    for dx, dy in ((-lx / 2, -ly / 2), (lx / 2, -ly / 2), (lx / 2, ly / 2), (-lx / 2, ly / 2)):
        pts.append([round(x + dx * c - dy * s, 3), round(y + dx * s + dy * c, 3)])
    return pts


def props():
    out = []
    n = {}

    def add(asset, x, y, yaw=0.0, z=0.0, tag=None):
        n[asset] = n.get(asset, 0) + 1
        lx, ly, lz = CATALOG[asset]
        out.append(dict(id=f"{asset}-{n[asset]:03d}", asset=asset, x=round(x, 3), y=round(y, 3), z=round(z, 3),
                        yaw=yaw, tag=tag, footprint=_rect(x, y, lx, ly, yaw)))

    # 공정별 설비
    for line, table in (("trim", P.TRIM), ("chassis", P.CHASSIS), ("foh", P.FOH)):
        ln = E.LINES[line]
        yl = ln["y"]
        lat = {"trim": 4.7, "chassis": 4.1, "foh": 4.7}[line]
        for i, (sid, name, kind) in enumerate(table, 1):
            xc = ln["xs"](i)
            if kind in ("manual", "semi"):
                add("rack_flow", xc - 1.3, yl + lat, 180.0, tag=sid)
                add("rack_flow", xc - 1.3, yl - lat, 0.0, tag=sid)
                add("cabinet_tool", xc + 1.6, yl + lat + 0.1, 180.0, tag=sid)
                add("workbench", xc + 1.4, yl - lat, 0.0, tag=sid)
            if i % 4 == 2:
                add("andon_board", xc, yl + 2.9, 90.0, z=4.2, tag=sid)

    for r in E.robots():                                   # 로봇 제어반은 펜스 밖에 둔다
        ln = E.LINES[E.line_of(r["station"])]
        cell = next(c for c in E.robot_cells() if c["x0"] - 0.1 <= ln["xs"](E.station_index(r["station"])) <= c["x1"] + 0.1
                    and c["line"] == E.line_of(r["station"]))
        north = r["y"] >= ln["y"]
        y = cell["y1"] + 0.40 if north else cell["y0"] - 0.40
        k = sum(1 for p in out if p["asset"] == "robot_controller" and p["tag"] == r["station"] and (p["y"] > ln["y"]) == north)
        x = ln["xs"](E.station_index(r["station"])) - 2.4 + 1.0 * k
        if E.line_of(r["station"]) == "foh" and not north and 106.0 < x < 124.6:
            x = 125.2 + 1.0 * k                            # 섀시 서브 라인 작업대를 피한다
        add("robot_controller", x, y, 90.0 if north else -90.0, tag=r["station"])

    c = P.ch_x
    for sy in (1, -1):
        add("assist_arm", c(11) - 1.5, P.Y_CH + sy * 2.9, tag="C11")
        add("assist_arm", c(12) + 1.5, P.Y_CH + sy * 2.9, tag="C12")
    f = P.foh_x
    for sy in (1, -1):
        add("fill_station", f(8), P.Y_FOH + sy * 3.1, 90.0 * -sy, tag="F08")
    add("assist_arm", f(2) - 2.9, P.Y_FOH + 2.9, tag="F02")
    add("vision_gate", P.X_F0 + 10 * P.PITCH + 0.6, P.Y_FOH, 0.0, tag="F11")

    # 로봇이 부품을 집는 거치대, 주행축, 받침대
    for fx in E.FIXTURES:
        add(fx["asset"], fx["x"], fx["y"], fx["yaw"], tag=fx["tag"])
    for seg in E.track_segments():
        name = track_asset(seg)
        CATALOG[name] = (seg["x1"] - seg["x0"], seg["width"] + 0.3, 0.3)
        add(name, (seg["x0"] + seg["x1"]) / 2, seg["y"], 0.0 if seg["cable"] < 0 else 180.0, tag="TRACK")
    for r in E.robots():
        if r["mount"] == "fixed":
            add("robot_riser_50", r["x"], r["y"], r["yaw"], tag=r["station"])
        if r["mount"] == "gantry":
            add("gantry_headliner", r["x"] + r["track"]["dir"] * r["track"]["length"] / 2, P.Y_TRIM, 0.0,
                tag=r["station"])

    # 섀시 모듈 서브 라인
    add("stand_battery", 110.0, P.Y_SUB + 2.05, 0.0, tag="SUB")
    add("stand_pe_module", 116.0, P.Y_SUB + 2.0, 0.0, tag="SUB")
    add("stand_pe_module", 122.0, P.Y_SUB + 2.0, 0.0, tag="SUB")
    for x in (108.0, 114.0, 124.0):
        add("jib_crane", x, P.Y_SUB + 1.6, tag="SUB")

    # 검차 라인
    for asset, i, dx in (("ok_alignment_rig", 0, 0.0), ("ok_adas_frame", 1, -4.6), ("ok_roll_brake", 2, 0.0),
                         ("ok_bsr_drum", 3, 0.0), ("ok_wind_booth", 4, 0.0), ("ok_vision_tunnel", 5, 0.0),
                         ("ok_light_tunnel", 6, 0.0)):
        add(asset, P.OK_X[i] + dx, P.Y_OK, 0.0, tag=P.OK_CELLS[i][0])

    # 자동 창고와 키트 존
    for y in (5.0, 8.6, 11.4, 15.0):
        add("asrs_rack", 58.0, y, 0.0, tag="ASRS")
    for y in (6.8, 13.2):
        add("asrs_crane", 40.0 if y < 10 else 70.0, y, 0.0, tag="ASRS")
    for x in (96.0, 104.0):
        add("conveyor_roller", x, 16.9, 0.0, tag="ASRS")
    for j in range(8):
        add("rack_flow", 100.0 + j * 6.0, 6.2, 90.0, tag="KIT")
        add("rack_flow", 100.0 + j * 6.0, 11.8, -90.0, tag="KIT")
    for j in range(10):
        add("kit_cart", 99.0 + j * 2.2, 15.2, 0.0, tag="KIT")
    for j in range(4):
        add("rack_flow", 170.0 + j * 2.6, 75.2, 90.0, tag="FKIT")
        add("kit_cart", 169.5 + j * 2.2, 86.2, 90.0, tag="FKIT")
    add("drop_lifter", 60.0, 16.4, 0.0, tag="DOCK")
    add("drop_lifter", 122.0, 16.4, 0.0, tag="DOCK")
    for j in range(6):
        add("charger_amr", 167.5 + j * 1.8, 1.0, 90.0, tag="AMR")

    # 스페셜 라인, 라운지, 계단
    add("car_lift", 168.5, 95.5, 0.0, tag="SPECIAL")
    add("car_lift", 168.5, 102.0, 0.0, tag="SPECIAL")
    for j in range(3):
        add("rack_flow", 176.6, 94.0 + j * 4.0, 180.0, tag="SPECIAL")
    add("room_start_lounge", 170.0, 46.0, 0.0, tag="LOUNGE")
    add("room_onoff_lounge", 12.5, 27.5, 0.0, tag="LOUNGE")
    add("stair_mezz", 12.0, 5.0, 0.0, tag="MEZZ")
    add("stair_mezz", 168.0, 8.5, 180.0, tag="MEZZ")

    # 라이트 커튼
    _, curtains = E.fences()
    for cu in curtains:
        for sy in (1, -1):
            add("light_curtain_post", cu["x"], cu["y"] + sy * cu["half"], tag="FENCE")

    # 소방: 기둥마다 소화기, 한 칸 건너 옥내 소화전과 경보기
    for ix, x in enumerate(P.COL_X):
        for iy, y in enumerate(P.COL_Y):
            edge_x, edge_y = x in (0.0, P.BX), y in (0.0, P.BY)
            ex = x + (0.45 if x < P.BX else -0.45)
            ey = y + (0.45 if y < P.BY else -0.45)
            add("fire_extinguisher", ex, ey, tag="FIRE")
            if (ix % 2 == 1 and iy % 2 == 1) or (edge_x and iy % 2 == 1) or (edge_y and ix % 2 == 1):
                hx = x + (0.38 if not edge_x else (0.2 if x == 0 else -0.2))
                hy = y - 0.45 if not edge_y else (y + 0.5 if y == 0 else y - 0.5)
                if edge_x and not edge_y:
                    hy = y + 0.9
                add("fire_hydrant_box", hx, hy, 90.0 if edge_x else 0.0, tag="FIRE")
                add("fire_alarm", hx, hy, 90.0 if edge_x else 0.0, z=1.9, tag="FIRE")
    for ex in exits():
        yaw = {"W": 0.0, "E": 180.0, "S": 90.0, "N": -90.0}[ex["wall"]]
        dx = {"W": 0.12, "E": -0.12}.get(ex["wall"], 0.0)
        dy = {"S": 0.12, "N": -0.12}.get(ex["wall"], 0.0)
        add("exit_sign", ex["x"] + dx, ex["y"] + dy, yaw, z=2.5, tag="FIRE")
        add("emergency_light", ex["x"] + dx, ex["y"] + dy, yaw, z=2.9, tag="FIRE")
    add("fire_blanket_box", 106.0, P.Y_SUB + 2.4, 0.0, tag="FIRE")
    add("fire_blanket_box", 118.0, 57.0, 0.0, tag="FIRE")
    add("immersion_tank", 150.0, 70.0, 0.0, tag="FIRE")
    add("eyewash", f(8) + 2.4, P.Y_FOH + 4.9, tag="FIRE")
    add("eyewash", 126.5, P.Y_SUB + 2.4, tag="FIRE")
    add("aed_box", 162.2, 46.0, 0.0, z=1.2, tag="FIRE")
    add("aed_box", 20.6, 27.5, 0.0, z=1.2, tag="FIRE")
    return out
