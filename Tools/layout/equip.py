"""로봇, 펜스, 작업자, 공정 설비 배치."""
import plant as P

# 로봇 종류별 제원 (가반하중 kg, 도달 반경 m). 모델링과 검사에서 같이 쓴다.
ROBOT_SPEC = {
    # d1: J2 축 높이, a1: J1-J2 수평 거리, a2: 상완 길이, a3: 팔꿈치 오프셋, d4: 전완 길이, d6: 손목-플랜지
    "r300": dict(payload=300, reach=3.10, base=0.90, d1=0.675, a1=0.35, a2=1.15, a3=0.25, d4=1.30, d6=0.24),
    "r80": dict(payload=80, reach=2.10, base=0.60, d1=0.52, a1=0.20, a2=0.85, a3=0.15, d4=0.85, d6=0.16),
    "r20": dict(payload=20, reach=1.80, base=0.40, d1=0.45, a1=0.15, a2=0.75, a3=0.12, d4=0.72, d6=0.10),
}
# 관절 범위 (도). 영점은 상완이 수직, 전완이 +X 수평인 자세.
JOINT_LIMITS = [(-185, 185), (-80, 140), (-200, 75), (-360, 360), (-125, 125), (-360, 360)]
H_TRACK = 0.30       # 주행축 위 로봇 베이스 높이

TRACK_START = 10.0   # 공정 진입 후 추종을 시작하는 시각
TRACK_TIME = 85.0    # 차량과 같이 움직이는 시간
TRACK_LEN = P.V_LINE * TRACK_TIME

LINES = {
    "trim": dict(y=P.Y_TRIM, dir=1, x0=P.X_T0, tin=P.t_trim, xs=P.trim_x),
    "chassis": dict(y=P.Y_CH, dir=-1, x0=P.X_C0, tin=P.t_ch, xs=P.ch_x),
    "foh": dict(y=P.Y_FOH, dir=1, x0=P.X_F0, tin=P.t_foh, xs=P.foh_x),
}

# (공정, 모델, 측면, 차량 기준 x, 라인 중심에서의 거리, 공구, 역할[, 설치[, 추종 (시작, 시간)]])
# 측면: R=차량 우측, L=차량 좌측. 설치: floor, riser(높이), fixed(높이, 추종 안 함), gantry(높이, 거꾸로 매달림)
XC = P.WHEELBASE / 2
ROBOTS = [
    ("T02", "r300", "R", -0.35, 3.30, "door_gripper", "프런트 도어 탈거"),
    ("T02", "r80", "R", 2.05, 2.35, "pin_tool", "힌지 핀 분리"),
    ("T02", "r300", "L", -0.35, 3.30, "door_gripper", "프런트 도어 탈거"),
    ("T02", "r80", "L", 2.05, 2.35, "pin_tool", "힌지 핀 분리"),
    ("T03", "r300", "R", -1.55, 3.30, "door_gripper", "리어 도어 탈거"),
    ("T03", "r80", "R", 0.85, 2.35, "pin_tool", "힌지 핀 분리"),
    ("T03", "r300", "L", -1.55, 3.30, "door_gripper", "리어 도어 탈거"),
    ("T03", "r80", "L", 0.85, 2.35, "pin_tool", "힌지 핀 분리"),
    ("T07", "r300", "R", 2.50, 0.70, "headliner_fork", "헤드라이닝 장착", ("gantry", 4.4), (0.0, 70.0)),
    ("T09", "r300", "R", -0.97, 3.30, "crashpad_gripper", "크래시패드 장착", ("floor", 0.0), (25.0, 70.0)),
    ("T12", "r300", "R", 1.60, 2.40, "glass_gripper", "윈드실드 장착", ("riser", 0.6)),
    ("T12", "r20", "R", 2.65, 5.00, "sealer_gun", "실러 도포", ("fixed", 0.5)),
    ("T13", "r300", "L", -2.30, 2.40, "glass_gripper", "리어 글라스 장착", ("riser", 0.6)),
    ("T13", "r20", "L", -1.25, 5.00, "sealer_gun", "실러 도포", ("fixed", 0.5)),
    ("C03", "r80", "R", 2.03, 2.10, "align_tool", "섀시 정렬"),
    ("C03", "r80", "R", -2.03, 2.10, "align_tool", "섀시 정렬"),
    ("C03", "r80", "L", 2.03, 2.10, "align_tool", "섀시 정렬"),
    ("C03", "r80", "L", -2.03, 2.10, "align_tool", "섀시 정렬"),
    ("C04", "r80", "R", 0.45, 2.10, "nutrunner", "배터리 볼트 체결"),
    ("C04", "r80", "R", -0.60, 2.10, "nutrunner", "배터리 볼트 체결"),
    ("C04", "r80", "L", 0.45, 2.10, "nutrunner", "배터리 볼트 체결"),
    ("C04", "r80", "L", -0.60, 2.10, "nutrunner", "배터리 볼트 체결"),
    ("C05", "r80", "R", 2.00, 2.10, "nutrunner", "프런트 서브프레임 체결"),
    ("C05", "r80", "R", -2.00, 2.10, "nutrunner", "리어 서브프레임 체결"),
    ("C05", "r80", "L", 2.00, 2.10, "nutrunner", "프런트 서브프레임 체결"),
    ("C05", "r80", "L", -2.00, 2.10, "nutrunner", "리어 서브프레임 체결"),
    ("C10", "r300", "R", 1.75, 2.30, "fem_gripper", "FEM 장착", ("riser", 0.6)),
    ("C13", "r300", "R", XC, 3.00, "wheel_gripper", "프런트 휠 장착", ("floor", 0.0), (28.0, 68.0)),
    ("C13", "r300", "R", -XC, 3.00, "wheel_gripper", "리어 휠 장착", ("floor", 0.0), (28.0, 68.0)),
    ("C13", "r300", "L", XC, 3.00, "wheel_gripper", "프런트 휠 장착", ("floor", 0.0), (28.0, 68.0)),
    ("C13", "r300", "L", -XC, 3.00, "wheel_gripper", "리어 휠 장착", ("floor", 0.0), (28.0, 68.0)),
    ("F03", "r300", "R", 0.78, 3.30, "seat_gripper", "2열 시트 장착", ("floor", 0.0), (35.0, 60.0)),
    ("F03", "r300", "L", 0.78, 3.30, "seat_gripper", "2열 시트 장착", ("floor", 0.0), (35.0, 60.0)),
    ("F04", "r300", "R", -1.00, 3.30, "seat_gripper", "1열 시트 장착", ("floor", 0.0), (35.0, 60.0)),
    ("F04", "r300", "L", -1.00, 3.30, "seat_gripper", "1열 시트 장착", ("floor", 0.0), (35.0, 60.0)),
    ("F09", "r300", "R", -0.35, 3.30, "door_gripper", "프런트 도어 장착"),
    ("F09", "r80", "R", 1.55, 2.35, "pin_tool", "힌지 핀 체결"),
    ("F09", "r300", "L", -0.35, 3.30, "door_gripper", "프런트 도어 장착"),
    ("F09", "r80", "L", 1.55, 2.35, "pin_tool", "힌지 핀 체결"),
    ("F10", "r300", "R", -1.55, 3.30, "door_gripper", "리어 도어 장착"),
    ("F10", "r80", "R", 0.85, 2.35, "pin_tool", "힌지 핀 체결"),
    ("F10", "r300", "L", -1.55, 3.30, "door_gripper", "리어 도어 장착"),
    ("F10", "r80", "L", 0.85, 2.35, "pin_tool", "힌지 핀 체결"),
    ("F14", "r20", "R", 0.75, 2.00, "laser_head", "간단차 측정"),
    ("F14", "r20", "R", -0.75, 2.00, "laser_head", "간단차 측정"),
    ("F14", "r20", "L", 0.75, 2.00, "laser_head", "간단차 측정"),
    ("F14", "r20", "L", -0.75, 2.00, "laser_head", "간단차 측정"),
]
T_RETURN = 18.0                     # 추종을 마치고 시작점으로 돌아오는 시간
TRACK_W = {"r300": 1.0, "r80": 0.7, "r20": 0.7}          # 주행축 폭
CARRIAGE = {"r300": (1.30, 1.15), "r80": (0.90, 0.80), "r20": (0.90, 0.80)}   # 대차 크기 (측면 방향, 주행 방향)
TRACK_END = 0.8                     # 주행 구간 양 끝의 여유


def station_index(sid):
    return int(sid[1:])


def side_sign(line, side):
    """측면을 +Y(북)/-Y(남) 부호로 바꾼다. 차량이 +X 를 보면 좌측이 북쪽이다."""
    left_is_north = LINES[line]["dir"] > 0
    return 1 if (side == "L") == left_is_north else -1


def line_of(sid):
    return {"T": "trim", "C": "chassis", "F": "foh"}[sid[0]]


def robots():
    out = []
    counts = {}
    for row in ROBOTS:
        sid, model, side, car_dx, lateral, tool, role = row[:7]
        mount = row[7] if len(row) > 7 else ("floor", 0.0)
        t_start, t_track = row[8] if len(row) > 8 else (TRACK_START, TRACK_TIME)
        ln = LINES[line_of(sid)]
        k = station_index(sid)
        d = ln["dir"]
        slot_x0 = ln["x0"] + d * (k - 1) * P.PITCH        # 공정 진입 시 차량 중심 x
        sgn = side_sign(line_of(sid), side)
        fixed = mount[0] == "fixed"
        if fixed:                                         # 고정 로봇의 x 는 공정 시작점 기준
            home_x = slot_x0 + d * car_dx
        else:
            home_x = slot_x0 + d * (P.V_LINE * t_start + car_dx)   # 차량 전방이 d 방향
        counts[sid] = counts.get(sid, 0) + 1
        z = {"floor": H_TRACK, "riser": H_TRACK + mount[1], "fixed": mount[1], "gantry": mount[1]}[mount[0]]
        out.append(dict(
            id=f"{sid}-R{counts[sid]}", station=sid, model=model, side=side, tool=tool, role=role,
            x=round(home_x, 3), y=round(ln["y"] + sgn * lateral, 3), z=z,
            yaw=90.0 if sgn < 0 else -90.0,               # 라인 쪽을 본다
            mount=mount[0], riser=mount[1] if mount[0] in ("riser", "fixed") else 0.0,
            car_dx=car_dx, lateral=lateral, extras=_extras(model, mount), t_in=ln["tin"](k),
            track=None if fixed else dict(dir=d, length=round(P.V_LINE * t_track, 3), t_in=ln["tin"](k),
                                         t_start=t_start, t_track=t_track, t_return=T_RETURN, period=P.TAKT),
        ))
    return out


def _extras(model, mount):
    """로봇 베이스와 같이 움직이는 부속 (에셋, 원점 높이)."""
    small = "" if model == "r300" else "_s"
    if mount[0] == "floor":
        return [dict(asset="robot_carriage" + small, z=H_TRACK)]
    if mount[0] == "riser":
        return [dict(asset="robot_carriage" + small, z=H_TRACK),
                dict(asset=f"robot_riser_{int(mount[1] * 100)}", z=H_TRACK)]
    if mount[0] == "gantry":
        return [dict(asset="gantry_carriage", z=mount[1])]
    return []


def robot_base_x(robot, t):
    """t 시각의 로봇 베이스 x. 추종 구간에는 라인 속도로 움직이고 남은 시간에 돌아온다."""
    tr = robot["track"]
    if tr is None:
        return robot["x"]
    tau = (t - tr["t_in"]) % tr["period"]
    a, b = tr["t_start"], tr["t_start"] + tr["t_track"]
    if tau < a:
        f = 0.0
    elif tau < b:
        f = (tau - a) / tr["t_track"]
    else:
        f = max(0.0, 1.0 - (tau - b) / tr["t_return"])
    return robot["x"] + tr["dir"] * tr["length"] * f


def track_segments(robot_list=None):
    """바닥 주행축 구간. 같은 줄에서 겹치는 구간은 하나로 잇는다. (x0, x1, y, 폭, 케이블 쪽 부호) 목록."""
    rows = {}
    for r in robot_list or robots():
        if r["track"] is None or r["mount"] == "gantry":
            continue
        a = r["x"]
        b = r["x"] + r["track"]["dir"] * r["track"]["length"]
        rows.setdefault((r["y"], TRACK_W[r["model"]]), []).append((min(a, b) - TRACK_END, max(a, b) + TRACK_END, r))
    out = []
    for (y, w), spans in rows.items():
        spans.sort(key=lambda s: s[0])
        cur = list(spans[0][:2]) + [spans[0][2]]
        for a, b, r in spans[1:]:
            if a <= cur[1] + 0.3:
                cur[1] = max(cur[1], b)
            else:
                out.append((cur[0], cur[1], y, w, cur[2]))
                cur = [a, b, r]
        out.append((cur[0], cur[1], y, w, cur[2]))
    res = []
    for x0, x1, y, w, r in out:
        ln = LINES[line_of(r["station"])]
        outer = 1 if y > ln["y"] else -1                 # 라인 반대쪽
        cable = outer if w >= 1.0 else -outer            # 큰 로봇은 바깥쪽, 작은 로봇은 안쪽에 케이블 베어
        res.append(dict(x0=round(x0, 3), x1=round(x1, 3), y=y, width=w, cable=cable))
    return res


# ---------------------------------------------------------------- 펜스
FENCE_LATERAL = {"trim": (6.2, 6.5), "chassis": (6.1, 6.1), "foh": (6.4, 6.5)}   # (북, 남)


FIXTURES = []        # 로봇이 부품을 집는 거치대. tasks.build() 가 채운다.
SWEEPS = {}          # 로봇 id -> 한 택트 동안 팔과 공구가 지나는 범위 (x0, x1). tasks.build() 가 채운다.
CELL_MARGIN = 0.35   # 로봇이 지나는 범위와 펜스 사이


DOOR_STOPS = {"T02": P.X_DOOR_FRONT, "T03": P.X_DOOR_REAR, "F09": P.X_DOOR_ON_FRONT, "F10": P.X_DOOR_ON_REAR}
DOOR_CARRIER_HALF = 1.4


def robot_cells():
    """연속된 로봇 공정을 하나의 셀로 묶는다. 셀은 로봇 주행 구간과 거치대를 모두 감싼다."""
    cells = []
    rb = robots()
    for line, table in (("trim", P.TRIM), ("chassis", P.CHASSIS), ("foh", P.FOH)):
        ln = LINES[line]
        run = []
        for i, (sid, _, kind) in enumerate(table, 1):
            if kind == "robot":
                run.append(i)
            if run and (kind != "robot" or i == len(table)):
                a = ln["x0"] + ln["dir"] * (run[0] - 1) * P.PITCH
                b = ln["x0"] + ln["dir"] * run[-1] * P.PITCH
                x0, x1 = min(a, b), max(a, b)
                ids = {table[k - 1][0] for k in run}
                for r in rb:
                    if r["station"] not in ids:
                        continue
                    end = r["x"] + (r["track"]["dir"] * r["track"]["length"] if r["track"] else 0.0)
                    lo, hi = SWEEPS.get(r["id"], (min(r["x"], end) - 0.85, max(r["x"], end) + 0.85))
                    x0 = min(x0, lo - CELL_MARGIN)
                    x1 = max(x1, hi + CELL_MARGIN)
                for sid in ids & set(DOOR_STOPS):          # 내려와 서 있는 도어 캐리어도 셀 안에 둔다
                    x0 = min(x0, DOOR_STOPS[sid] - DOOR_CARRIER_HALF - CELL_MARGIN)
                    x1 = max(x1, DOOR_STOPS[sid] + DOOR_CARRIER_HALF + CELL_MARGIN)
                for f in FIXTURES:
                    if f["tag"] in ids:
                        x0 = min(x0, f["x"] - f["half"] - CELL_MARGIN)
                        x1 = max(x1, f["x"] + f["half"] + CELL_MARGIN)
                n, s = FENCE_LATERAL[line]
                cells.append(dict(id=f"{table[run[0] - 1][0]}-{table[run[-1] - 1][0]}", line=line,
                                  x0=round(x0, 2), x1=round(x1, 2), y0=ln["y"] - s, y1=ln["y"] + n,
                                  y_line=ln["y"]))
                run = []
    return cells


PASS_HALF = 1.9     # 차량이 지나는 개구부 반폭


def fences():
    """펜스 구간 (x0, y0, x1, y1) 목록과 차량 통로의 라이트 커튼 위치."""
    segs, curtains = [], []
    for c in robot_cells():
        x0, x1, y0, y1, yl = c["x0"], c["x1"], c["y0"], c["y1"], c["y_line"]
        segs.append((x0, y0, x1, y0))
        segs.append((x0, y1, x1, y1))
        for x in (x0, x1):
            segs.append((x, y0, x, yl - PASS_HALF))
            segs.append((x, yl + PASS_HALF, x, y1))
            curtains.append(dict(x=x, y=yl, half=PASS_HALF))
    return segs, curtains


# ---------------------------------------------------------------- 작업자
WORKER_DX = ((0.35, 1.2, -0.5, 2.0, -1.4, -2.2), (-0.45, 0.9, -1.3, 1.8, 2.3, -2.1))   # 차량 기준 x 후보 (북, 남)


def _work_window(line, i, car_dx):
    """수작업 공정 i 에서 차량 기준 car_dx 위치의 작업자가 로봇 셀에 들지 않고 따라 걸을 수 있는 시간 (시작, 길이)."""
    ln = LINES[line]
    d = ln["dir"]
    u0, u1 = (i - 1) * P.PITCH + 0.35, i * P.PITCH - 0.35     # 옆 공정 작업자와 겹치지 않게 제 칸 안에서만 걷는다
    mid = (i - 0.5) * P.PITCH
    for c in robot_cells():
        if c["line"] != line:
            continue
        a, b = sorted(((c["x0"] - ln["x0"]) * d, (c["x1"] - ln["x0"]) * d))
        if b <= u0 or a >= u1:
            continue
        if (a + b) / 2 < mid:
            u0 = max(u0, b + 0.7)
        else:
            u1 = min(u1, a - 0.7)
    base = (i - 1) * P.PITCH + car_dx
    lo = max(12.0, (u0 - base) / P.V_LINE)
    hi = min(104.0, (u1 - base) / P.V_LINE)
    return lo, max(0.0, min(85.0, hi - lo))


def workers():
    """작업자 위치. 이동 라인의 작업자는 차량을 따라 걷다가 공정 시작점으로 돌아온다."""
    out = []

    def add(wid, x, y, yaw, role, station=None, walk=None, pose="work"):
        out.append(dict(id=wid, x=round(x, 2), y=round(y, 2), yaw=yaw, role=role, station=station,
                        walk=walk, pose=pose))

    for line, table in (("trim", P.TRIM), ("chassis", P.CHASSIS), ("foh", P.FOH)):
        ln = LINES[line]
        d = ln["dir"]
        for i, (sid, name, kind) in enumerate(table, 1):
            if kind not in ("manual", "semi"):
                continue
            slot_x0 = ln["x0"] + d * (i - 1) * P.PITCH
            under = line == "chassis" and i <= 9          # 행거가 높은 구간은 차 밑에서 작업
            lateral = 0.55 if under else 1.70
            for j, sgn in enumerate((1, -1)):
                best = None
                for dx in WORKER_DX[j]:
                    if under and abs(dx) > 1.0:
                        continue
                    t0, dur = _work_window(line, i, dx)
                    if best is None or dur > best[2] + 1e-6:
                        best = (dx, t0, dur)
                    if dur >= 70.0:
                        break
                car_dx, t0, dur = best
                x = slot_x0 + d * (P.V_LINE * t0 + car_dx)
                walk = dict(dir=d, speed=P.V_LINE, t_in=ln["tin"](i), t_start=round(t0, 1), t_work=round(dur, 1),
                            period=P.TAKT)
                add(f"W-{sid}-{j + 1}", x, ln["y"] + sgn * lateral, -90.0 * sgn, name, sid, walk)

    # 도어 라인: 내려온 도어의 안쪽 면을 보고 선다
    for side, y, sgn in (("R", P.Y_DOOR_R, 1), ("L", P.Y_DOOR_L, -1)):
        for j in range(6):
            x = P.DOOR_LINE_X[0] + 5.0 + j * 9.0
            add(f"W-D{side}-{j + 1}", x, y + sgn * 1.1, -90.0 * sgn, "도어 트림", f"D{side}")

    for i, (sid, name, kind) in enumerate(P.OK_CELLS):
        lat = 4.3 if sid == "K05" else 3.2               # 수밀 부스는 벽 밖에서 본다
        add(f"W-{sid}-1", P.OK_X[i] + 1.0, P.Y_OK - lat, 90.0, name, sid, pose="inspect")
    add("W-K07-2", P.OK_X[6] - 1.5, P.Y_OK + 3.0, -90.0, "OK 테스트", "K07", pose="inspect")
    add("W-K07-3", P.OK_X[6] + 3.6, P.Y_OK + 2.2, -135.0, "OK 테스트", "K07", pose="inspect")

    for j in range(6):                                    # 키트 피킹 존
        add(f"W-KIT-{j + 1}", 100.0 + j * 8.0, 9.0, 90.0 if j % 2 else -90.0, "키트 피킹", "KIT")
    for j, (x, y) in enumerate(((168.0, 80.5), (172.0, 84.0))):
        add(f"W-FKIT-{j + 1}", x, y, 180.0, "키트 피킹", "FKIT")
    for j, x in enumerate((112.6, 118.3, 125.0)):         # 섀시 모듈 서브 라인
        add(f"W-SUB-{j + 1}", x, P.Y_SUB + 1.7, -90.0, "섀시 모듈 조립", "SUB")
    return out
