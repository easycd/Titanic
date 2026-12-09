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

# (공정, 모델, 측면, 차량 기준 x, 라인 중심에서의 거리, 공구, 역할[, 설치])
# 측면: R=차량 우측, L=차량 좌측. 설치: floor, riser(높이), fixed(추종 안 함), gantry(높이)
ROBOTS = [
    ("T02", "r300", "R", -0.35, 3.30, "door_gripper", "프런트 도어 탈거"),
    ("T02", "r80", "R", 2.05, 2.35, "pin_tool", "힌지 핀 분리"),
    ("T02", "r300", "L", -0.35, 3.30, "door_gripper", "프런트 도어 탈거"),
    ("T02", "r80", "L", 2.05, 2.35, "pin_tool", "힌지 핀 분리"),
    ("T03", "r300", "R", -1.55, 3.30, "door_gripper", "리어 도어 탈거"),
    ("T03", "r80", "R", 0.85, 2.35, "pin_tool", "힌지 핀 분리"),
    ("T03", "r300", "L", -1.55, 3.30, "door_gripper", "리어 도어 탈거"),
    ("T03", "r80", "L", 0.85, 2.35, "pin_tool", "힌지 핀 분리"),
    ("T07", "r300", "C", 3.10, 0.00, "headliner_fork", "헤드라이닝 장착", ("gantry", 4.4)),
    ("T09", "r300", "R", 0.90, 3.30, "crashpad_gripper", "크래시패드 장착"),
    ("T12", "r300", "R", 1.60, 3.00, "glass_gripper", "윈드실드 장착", ("riser", 0.6)),
    ("T12", "r20", "R", 1.60, 5.30, "sealer_gun", "실러 도포", ("fixed", 0.5)),
    ("T13", "r300", "R", -2.30, 3.00, "glass_gripper", "리어 글라스 장착", ("riser", 0.6)),
    ("T13", "r20", "R", -2.30, 5.30, "sealer_gun", "실러 도포", ("fixed", 0.5)),
    ("C03", "r80", "R", 1.90, 2.60, "align_tool", "섀시 정렬"),
    ("C03", "r80", "R", -1.90, 2.60, "align_tool", "섀시 정렬"),
    ("C03", "r80", "L", 1.90, 2.60, "align_tool", "섀시 정렬"),
    ("C03", "r80", "L", -1.90, 2.60, "align_tool", "섀시 정렬"),
    ("C04", "r80", "R", 0.45, 2.10, "nutrunner", "배터리 볼트 체결"),
    ("C04", "r80", "R", -0.80, 2.10, "nutrunner", "배터리 볼트 체결"),
    ("C04", "r80", "L", 0.45, 2.10, "nutrunner", "배터리 볼트 체결"),
    ("C04", "r80", "L", -0.80, 2.10, "nutrunner", "배터리 볼트 체결"),
    ("C05", "r80", "R", 2.00, 2.10, "nutrunner", "프런트 서브프레임 체결"),
    ("C05", "r80", "R", -2.00, 2.10, "nutrunner", "리어 서브프레임 체결"),
    ("C05", "r80", "L", 2.00, 2.10, "nutrunner", "프런트 서브프레임 체결"),
    ("C05", "r80", "L", -2.00, 2.10, "nutrunner", "리어 서브프레임 체결"),
    ("C10", "r300", "R", 3.10, 2.90, "fem_gripper", "FEM 장착"),
    ("C13", "r300", "R", 1.62, 2.90, "wheel_gripper", "프런트 휠 장착"),
    ("C13", "r300", "R", -1.62, 2.90, "wheel_gripper", "리어 휠 장착"),
    ("C13", "r300", "L", 1.62, 2.90, "wheel_gripper", "프런트 휠 장착"),
    ("C13", "r300", "L", -1.62, 2.90, "wheel_gripper", "리어 휠 장착"),
    ("F03", "r300", "R", -0.70, 3.30, "seat_gripper", "2열 시트 장착"),
    ("F03", "r300", "L", -0.70, 3.30, "seat_gripper", "2열 시트 장착"),
    ("F04", "r300", "R", 0.55, 3.30, "seat_gripper", "1열 시트 장착"),
    ("F04", "r300", "L", 0.55, 3.30, "seat_gripper", "1열 시트 장착"),
    ("F09", "r300", "R", -0.35, 3.30, "door_gripper", "프런트 도어 장착"),
    ("F09", "r80", "R", 2.05, 2.35, "pin_tool", "힌지 핀 체결"),
    ("F09", "r300", "L", -0.35, 3.30, "door_gripper", "프런트 도어 장착"),
    ("F09", "r80", "L", 2.05, 2.35, "pin_tool", "힌지 핀 체결"),
    ("F10", "r300", "R", -1.55, 3.30, "door_gripper", "리어 도어 장착"),
    ("F10", "r80", "R", 0.85, 2.35, "pin_tool", "힌지 핀 체결"),
    ("F10", "r300", "L", -1.55, 3.30, "door_gripper", "리어 도어 장착"),
    ("F10", "r80", "L", 0.85, 2.35, "pin_tool", "힌지 핀 체결"),
    ("F14", "r20", "R", 1.60, 2.00, "laser_head", "간단차 측정"),
    ("F14", "r20", "R", -1.60, 2.00, "laser_head", "간단차 측정"),
    ("F14", "r20", "L", 1.60, 2.00, "laser_head", "간단차 측정"),
    ("F14", "r20", "L", -1.60, 2.00, "laser_head", "간단차 측정"),
]


def station_index(sid):
    return int(sid[1:])


def side_sign(line, side):
    """측면을 +Y(북)/-Y(남) 부호로 바꾼다. 차량이 +X 를 보면 좌측이 북쪽이다."""
    if side == "C":
        return 0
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
        ln = LINES[line_of(sid)]
        k = station_index(sid)
        d = ln["dir"]
        t_in = ln["tin"](k)
        slot_x0 = ln["x0"] + d * (k - 1) * P.PITCH       # 공정 진입 시 차량 중심 x
        car_x_start = slot_x0 + d * P.V_LINE * TRACK_START
        sgn = side_sign(line_of(sid), side)
        home_x = car_x_start + d * car_dx                 # 차량 전방이 d 방향
        counts[sid] = counts.get(sid, 0) + 1
        fixed = mount[0] == "fixed"
        if fixed:                                         # 고정 로봇은 공정 중앙에 둔다
            home_x = ln["xs"](k) + d * car_dx
        out.append(dict(
            id=f"{sid}-R{counts[sid]}", station=sid, model=model, side=side, tool=tool, role=role,
            x=round(home_x, 3), y=round(ln["y"] + sgn * lateral, 3),
            z=mount[1] if mount[0] in ("riser", "fixed", "gantry") else 0.0,
            yaw=0.0 if sgn == 0 else (90.0 if sgn < 0 else -90.0),   # 라인 쪽을 본다
            mount=mount[0], car_dx=car_dx, lateral=lateral,
            track=None if fixed else dict(dir=d, length=round(TRACK_LEN, 3), t_in=t_in,
                                         t_start=TRACK_START, t_track=TRACK_TIME, period=P.TAKT),
        ))
    return out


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
        f = max(0.0, 1.0 - (tau - b) / 18.0)
    return robot["x"] + tr["dir"] * tr["length"] * f


# ---------------------------------------------------------------- 펜스
FENCE_LATERAL = {"trim": (6.5, 6.5), "chassis": (5.6, 4.3), "foh": (6.4, 6.5)}   # (북, 남)


def robot_cells():
    """연속된 로봇 공정을 하나의 셀로 묶는다. 셀마다 펜스를 두른다."""
    cells = []
    for line, table in (("trim", P.TRIM), ("chassis", P.CHASSIS), ("foh", P.FOH)):
        ln = LINES[line]
        run = []
        for i, (sid, _, kind) in enumerate(table, 1):
            if kind == "robot":
                run.append(i)
            if run and (kind != "robot" or i == len(table)):
                a = ln["x0"] + ln["dir"] * (run[0] - 1) * P.PITCH
                b = ln["x0"] + ln["dir"] * run[-1] * P.PITCH
                n, s = FENCE_LATERAL[line]
                cells.append(dict(id=f"{table[run[0] - 1][0]}-{table[run[-1] - 1][0]}", line=line,
                                  x0=min(a, b), x1=max(a, b), y0=ln["y"] - s, y1=ln["y"] + n,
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
            lateral = 0.55 if under else 1.75
            for j, (sgn, car_dx) in enumerate(((1, 0.35), (-1, -0.45))):
                x = slot_x0 + d * (P.V_LINE * 15.0 + car_dx)
                walk = dict(dir=d, speed=P.V_LINE, t_in=ln["tin"](i), t_start=15.0, t_work=85.0, period=P.TAKT)
                add(f"W-{sid}-{j + 1}", x, ln["y"] + sgn * lateral, -90.0 * sgn, name, sid, walk)

    # 도어 라인: 내려온 도어의 안쪽 면을 보고 선다
    for side, y, sgn in (("R", P.Y_DOOR_R, 1), ("L", P.Y_DOOR_L, -1)):
        for j in range(6):
            x = P.DOOR_LINE_X[0] + 5.0 + j * 9.0
            add(f"W-D{side}-{j + 1}", x, y + sgn * 1.1, -90.0 * sgn, "도어 트림", f"D{side}")

    for i, (sid, name, kind) in enumerate(P.OK_CELLS):
        add(f"W-{sid}-1", P.OK_X[i] + 1.0, P.Y_OK - 3.2, 90.0, name, sid, pose="inspect")
    add("W-K07-2", P.OK_X[6] - 1.5, P.Y_OK + 3.0, -90.0, "OK 테스트", "K07", pose="inspect")
    add("W-K07-3", P.OK_X[6] + 3.6, P.Y_OK + 2.2, -135.0, "OK 테스트", "K07", pose="inspect")

    for j in range(6):                                    # 키트 피킹 존
        add(f"W-KIT-{j + 1}", 100.0 + j * 8.0, 9.0, 90.0 if j % 2 else -90.0, "키트 피킹", "KIT")
    for j, (x, y) in enumerate(((168.0, 80.5), (172.0, 84.0))):
        add(f"W-FKIT-{j + 1}", x, y, 180.0, "키트 피킹", "FKIT")
    for j, x in enumerate((111.5, 117.5, 123.5)):         # 섀시 모듈 서브 라인
        add(f"W-SUB-{j + 1}", x, P.Y_SUB + 1.7, -90.0, "섀시 모듈 조립", "SUB")
    return out
