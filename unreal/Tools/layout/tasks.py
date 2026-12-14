"""공정별 로봇 작업. 로봇마다 한 택트 분량의 관절 프로그램과 드는 부품, 부품 거치대 위치를 만든다.

목표 자세는 차량 좌표(차량 원점, +X 전방, +Y 좌측) 또는 월드 좌표의 플랜지 변환으로 적는다.
차량 좌표의 목표는 차량이 움직이는 동안 같이 움직인다.
"""
import math

import numpy as np

import equip as E
import plant as P
from path import sample
from robotics import Program, chain, fk, ik, inv, pose, rot, shift, xf

READY = (0.0, -60.0, 40.0, 0.0, 20.0, 0.0)     # 팔을 접어 행거 아래로 낮춘 대기 자세

# 플랜지에서 공구 끝까지의 거리. 모델링과 같이 쓴다.
TCP = dict(door_gripper=0.35, pin_tool=0.30, glass_gripper=0.30, sealer_gun=0.25, align_tool=0.30,
           wheel_gripper=0.28, laser_head=0.15)
CRASHPAD_REACH = 1.5        # 크래시패드 그리퍼의 빔 길이
SEAT_REACH = 1.01           # 시트 그리퍼의 플랜지에서 시트 중심까지
DOOR_LATERAL = 5.6          # 도어 캐리어 정지 위치 (라인 중심에서)
DOOR_SLOT = dict(rear=0.75, front=-0.75)
DOOR_ORIGIN_Z = 0.45

# 차량 좌표의 부품 기준점
X_DOOR = dict(front=(0.87, -0.26), rear=(-0.26, -1.345))    # 도어의 앞끝과 뒤끝
X_DASH = 0.96               # 크래시패드 앞끝 (차 중심선)
X_SEAT = dict(front=0.03, second=-0.75, third=-1.82)
# 헤드라이닝 패널의 중심 높이, 폭, 두께, 중심 x, 길이. 폭은 A 필러 사이를 지날 수 있는 값이다
HEADLINER = dict(z=1.62, width=0.96, t=0.02, x=-1.02, length=2.38)
HEADLINER_FLANGE = (HEADLINER["x"] + 1.78, 0.0, HEADLINER["z"] - HEADLINER["t"] / 2 - 0.0025 + 0.3625)
FEM_FLANGE = (2.70, 0.0, 1.25)
GLASS_PRESENT = 0.5         # 유리 로봇이 실러 로봇에게 유리를 내미는 위치 (로봇 대기 위치 기준, 라인 방향)
GLASS = dict(
    front=dict(center=(0.578, 0.0, 1.508), n=(0.470, 0.0, 0.883), up=(-0.883, 0.0, 0.470)),
    rear=dict(center=(-2.48, 0.0, 1.51), n=(-0.799, 0.0, 0.601), up=(0.601, 0.0, 0.799)),
)


def unit(v):
    v = np.asarray(v, float)
    return v / np.linalg.norm(v)


class Ctx:
    def __init__(self, robot, veh_keys):
        self.r = robot
        self.line = E.line_of(robot["station"])
        ln = E.LINES[self.line]
        self.k = E.station_index(robot["station"])
        self.t_in = ln["tin"](self.k)
        self.dir = ln["dir"]
        self.yl = ln["y"]
        self.sgn = 1 if robot["y"] > self.yl else -1      # 로봇이 라인 북쪽이면 +1
        self.s = -1 if robot["side"] == "R" else 1        # 차량 좌표의 측면 부호
        self.spec = E.ROBOT_SPEC[robot["model"]]
        self.veh = veh_keys
        self.far = np.array([0.0, float(self.sgn), 0.0])  # 라인에서 멀어지는 방향
        self.down = np.array([float(self.dir), 0.0, 0.0]) # 라인 진행 방향

    def car(self, tau):
        x, y, z, yaw, _, _ = sample(self.veh, self.t_in + tau)
        return xf((x, y, z), rot("z", yaw))

    def base(self, tau):
        r = self.r
        x = E.robot_base_x(r, self.t_in + tau)
        m = xf((x, r["y"], r["z"]), rot("z", r["yaw"]))
        return m @ xf(r=rot("x", 180.0)) if r["mount"] == "gantry" else m

    def point(self, down, lateral, z):
        """로봇 대기 위치 기준의 월드 점. down 은 라인 진행 방향, lateral 은 라인 중심에서의 거리."""
        return np.array([self.r["x"] + self.dir * down, self.yl + self.sgn * lateral, z])

    def polar(self, radius, ang, z):
        """베이스 좌표의 플랜지 자세. 플랜지가 바깥을 본다."""
        a = math.radians(ang)
        return pose((radius * math.cos(a), radius * math.sin(a), z), (math.cos(a), math.sin(a), 0.0))

    def side_angle(self, downstream):
        """베이스 좌표에서 라인 하류(또는 상류) 쪽 방위각."""
        v = self.down if downstream else -self.down
        local = rot("z", self.r["yaw"]).T @ v
        return math.degrees(math.atan2(local[1], local[0]))

    def program(self, home=READY, elbow=1):
        frames = dict(base=self.base, car=self.car)
        return Program(self.spec, E.JOINT_LIMITS, frames, home, P.TAKT, elbow)

    def joints(self, frame, target, tau, seed, elbow=1):
        """목표 자세의 관절각. 대기 자세를 정할 때 쓴다."""
        f = np.eye(4) if frame == "world" else self.car(tau)
        q = ik(self.spec, inv(self.base(tau)) @ f @ target, seed, E.JOINT_LIMITS, elbow)
        if q is None:
            raise ValueError(f"{self.r['id']}: 대기 자세에 닿지 않음")
        return q


# ---------------------------------------------------------------- 도어
def door_task(c):
    front = c.r["station"] in ("T02", "F09")
    remove = c.r["station"][0] == "T"
    s = c.s
    name = f"gv90_door_{'f' if front else 'r'}{'l' if s > 0 else 'r'}"
    xd = sum(X_DOOR["front" if front else "rear"]) / 2
    door = xf((xd, s * 0.95, 0.75))
    grip = pose((xd, s * (0.95 + 0.058 + TCP["door_gripper"]), 0.75), (0, -s, 0))
    part = inv(grip) @ door
    pre = shift(grip, dy=s * 0.45)
    if remove:
        stop = P.X_DOOR_FRONT if front else P.X_DOOR_REAR
    else:
        stop = P.X_DOOR_ON_FRONT if front else P.X_DOOR_ON_REAR
    slot = DOOR_SLOT["front" if front else "rear"]
    door_w = xf((stop - slot, c.yl + c.sgn * DOOR_LATERAL, P.Z_DOOR_LOW + DOOR_ORIGIN_Z), rot("z", 180.0))
    hang = door_w @ inv(part)
    hang_pre = shift(hang, dx=-0.30, local=True)
    # 캐리어는 로봇 뒤에 선다. 탈거는 하류 쪽, 장착은 상류 쪽으로 돌아야 1축이 차량 쪽을 지나지 않는다
    mid = c.polar(1.05, c.side_angle(downstream=remove) * 4 / 3, 1.15)
    p = c.program()
    if remove:
        p.q(14, READY).ptp(26, "car", pre).lin(34, "car", grip).hold(P.T_GRAB)
        p.grab(P.T_GRAB, name, part)
        p.lin(50, "car", pre).ptp(60, "base", mid).ptp(72, "world", hang_pre).lin(80, "world", hang)
        p.hold(P.T_HANG).release(P.T_HANG)
        p.lin(92, "world", hang_pre).q(110, READY)
    else:
        p.q(4, READY).ptp(12, "base", mid).ptp(19, "world", hang_pre).lin(25, "world", hang).hold(P.T_UNHOOK)
        p.grab(P.T_UNHOOK, name, part)
        out = shift(grip, dy=s * 1.10)                    # 개구부 바로 바깥. 여기서부터 곧게 들어간다
        p.lin(35, "world", hang_pre).ptp(42, "base", mid).ptp(49, "car", out).lin(55, "car", pre)
        p.lin(60, "car", grip).hold(66)
        p.release(P.T_PLACE)
        p.lin(70, "car", pre).q(84, READY)
    return p, None


def pin_task(c):
    front = c.r["station"] in ("T02", "F09")
    remove = c.r["station"][0] == "T"
    s = c.s
    xh = X_DOOR["front" if front else "rear"][0]
    # FOH 의 프런트 핀 로봇은 행거 기둥과 도어 사이에 서서 거의 옆에서 들어간다
    a = unit((-0.25, -s * 0.97, 0.0)) if front and not remove else unit((-0.6, -s * 0.8, 0.0))

    def at(z, back):
        tip = np.array([xh, s * 1.02, z]) - a * (TCP["pin_tool"] + 0.008 + back)
        return pose(tip, a)

    t0 = 16.0 if remove else 62.0
    p = c.program()
    out = 0.3 if front and not remove else 0.5
    p.q(t0 - 10, READY).ptp(t0 - 3, "car", at(0.55, out)).lin(t0, "car", at(0.55, 0.2))
    p.lin(t0 + 4, "car", at(0.55, 0.0)).hold(t0 + 9)
    p.lin(t0 + 11, "car", at(0.55, 0.2)).lin(t0 + 14, "car", at(0.95, 0.2)).lin(t0 + 17, "car", at(0.95, 0.0))
    p.hold(t0 + 22).lin(t0 + 24, "car", at(0.95, 0.2)).lin(t0 + 27, "car", at(0.95, out)).q(t0 + 36, READY)
    return p, None


# ---------------------------------------------------------------- 유리
def glass_task(c):
    g = GLASS["rear" if c.r["station"] == "T13" else "front"]
    name = "gv90_glass_rear" if c.r["station"] == "T13" else "gv90_windshield"
    center, n, up = (np.asarray(g[k], float) for k in ("center", "n", "up"))
    place = pose(center + n * (0.012 + TCP["glass_gripper"]), -n, up)
    part = inv(place)
    pre = shift(place, *(n * 0.40))
    yaw_car = 0.0 if c.dir > 0 else 180.0
    stage = xf(c.point(-1.15, 4.3, 1.40)) @ xf(r=rot("z", yaw_car + 180.0)) @ xf(-center)
    pick = stage @ inv(part)
    pick_pre = shift(pick, dx=-0.45, local=True)
    present = pose(c.point(GLASS_PRESENT, 3.9 - 0.012 - TCP["glass_gripper"], c.r["z"] + 1.0), c.far)
    up_side = c.side_angle(downstream=False)                # 거치대, 실러, 차량을 모두 상류 쪽 반 바퀴 안에서 오간다
    mid = c.polar(1.25, up_side, 1.3)
    home = c.joints("world", pick_pre, 0.0, (1.6 * up_side, 10.0, 0.0, 0.0, 60.0, 0.0))
    p = c.program(home)
    p.lin(5, "world", pick).hold(8)
    p.grab(7, name, part, stage=stage, stage_from=80.0)
    p.lin(12, "world", pick_pre).ptp(21, "world", present).hold(45).ptp(51, "base", mid)
    p.ptp(56, "car", pre).lin(60, "car", place).hold(66).release(P.T_PLACE)
    p.lin(69, "car", pre).ptp(82, "base", mid).ptp(114, "world", pick_pre).hold(P.TAKT)
    fixture = dict(asset="stand_glass_r" if c.r["station"] == "T13" else "stand_glass_f", ref=center, half=0.9)
    return p, fixture


def sealer_task(c):
    """고정 로봇이 유리 로봇이 내민 유리 안쪽 둘레에 실러를 바른다."""
    mate = next(r for r in c.all if r["station"] == c.r["station"] and r["tool"] == "glass_gripper")
    mc = Ctx(mate, c.veh)
    glass_c = mc.point(GLASS_PRESENT, 3.9, mate["z"] + 1.0)
    inner = glass_c + mc.far * 0.02
    # 유리는 좌우로 휘어 있어, 가운데에서 du 만큼 벗어나면 bow * du² 만큼 안쪽으로 다가온다
    w, h, bow = (0.50, 0.20, 0.17) if c.r["station"] == "T12" else (0.45, 0.17, 0.14)

    def at(du, dv):
        return pose(inner + mc.far * (TCP["sealer_gun"] + bow * du * du) + mc.down * du + np.array([0, 0, dv]), -mc.far)

    back = shift(at(-w, -h), dx=-0.20, local=True)
    home = (mc.side_angle(downstream=True),) + READY[1:]   # 유리 로봇이 거치대로 돌아가는 쪽을 비켜 선다
    p = c.program(home)
    p.q(15, home).ptp(23, "world", back).lin(25, "world", at(-w, -h)).lin(27, "world", at(0.0, -h)).lin(29, "world", at(w, -h))
    p.lin(33, "world", at(w, h)).lin(35.5, "world", at(0.0, h)).lin(38, "world", at(-w, h)).lin(42, "world", at(-w, -h))
    p.lin(44, "world", back)
    p.q(52, home)
    return p, None


# ---------------------------------------------------------------- 헤드라이닝
def headliner_task(c):
    """갠트리에 매달린 로봇이 헤드라이닝을 윈드실드 개구부로 밀어 넣는다. 공구는 플랜지 아래로 처진다."""
    fin = pose(HEADLINER_FLANGE, (0, 0, -1), (-1, 0, 0))
    part = inv(fin)
    low_in = shift(fin, dz=-0.10)
    pre = shift(low_in, dx=3.05)                           # 패널 뒤끝이 윈드실드 개구부에 걸치는 위치
    over = shift(low_in, dx=3.30, dz=0.22)                 # 앞 차 뒤끝 위, A 필러 앞. 여기까지 옆으로 들어온다
    high = shift(pre, dz=0.45)
    slot_x0 = E.LINES[c.line]["x0"] + c.dir * (c.k - 1) * P.PITCH
    pick_pt = np.array([slot_x0 + c.dir * 4.2, c.yl + c.sgn * 2.3, HEADLINER_FLANGE[2] - 0.10 + P.Z_TRIM])
    pick = pose(pick_pt, (0, 0, -1), -c.down)
    wait = shift(pick, dz=-0.15)
    stage = pick @ part
    home = c.joints("world", pick, 0.0, (150.0, 0.0, 10.0, 0.0, -100.0, 0.0))
    p = c.program(home)
    p.lin(5, "world", shift(pick, dz=0.24)).lin(16, "car", over).lin(20, "car", pre).lin(34, "car", low_in).lin(37, "car", fin).hold(44)
    p.lin(46, "car", low_in).lin(56, "car", pre).lin(60, "car", high)
    side = inv(c.base(0.0)) @ wait                        # 복귀하는 동안은 베이스 기준으로 움직인다
    p.lin(74, "base", side).hold(100).lin(106, "world", pick).hold(P.TAKT)        # 받침판이 하류 쪽에서 피더 밑으로 든다
    p.grab(110, "gv90_headliner", part, stage=stage, stage_from=62.0).release(P.T_PLACE_HEAD)
    fixture = dict(asset="feeder_headliner", ref=(HEADLINER["x"], 0.0, HEADLINER["z"]), half=1.4)
    return p, fixture


# ---------------------------------------------------------------- 크래시패드
def crashpad_task(c):
    s = c.s
    fin = pose((X_DASH - 0.65, s * CRASHPAD_REACH, 1.0), (0, -s, 0))
    part = inv(fin)
    fwd = shift(fin, dz=0.05)
    inside = shift(fwd, dx=-0.40)
    pre = shift(inside, dy=s * 2.0)
    pick = pose(c.point(0.9, c.r["lateral"] + 1.5, 1.0 + P.Z_TRIM), c.down)
    pick_up = shift(pick, dz=0.30)
    pick_pre = shift(pick, dy=-s * 0.50, local=True)      # 받침이 패드 밑으로 들도록 차량 후방 쪽에서 민다
    stage = pick @ part
    home = c.joints("world", pick_pre, 0.0, (-150.0, 0.0, 10.0, 0.0, 30.0, 0.0))
    p = c.program(home)
    p.q(6, home).lin(12, "world", pick).hold(16)
    p.grab(15, "gv90_crashpad", part, stage=stage, stage_from=84.0)
    p.lin(20, "world", pick_up).ptp(36, "car", pre).lin(48, "car", inside).lin(54, "car", fwd)
    p.lin(56, "car", fin).hold(63).release(P.T_PLACE)
    p.lin(67, "car", shift(fin, dx=-0.40)).lin(78, "car", shift(pre, dz=-0.05))
    p.ptp(114, "world", pick_pre).hold(P.TAKT)
    fixture = dict(asset="stand_crashpad", ref=(X_DASH - 0.23, 0.0, 1.02), half=1.0)
    return p, fixture


# ---------------------------------------------------------------- 시트
def seat_task(c):
    s = c.s
    second = c.r["station"] == "F03"
    x_fin, y_seat, x_in = (X_SEAT["second"], 0.44, -0.63) if second else (X_SEAT["front"], 0.43, 0.21)
    name = "gv90_seat_second" if second else "gv90_seat_front"
    fin = pose((x_fin, s * (y_seat + SEAT_REACH), 0.42 + 0.17), (0, -s, 0))
    part = inv(fin) @ xf((x_fin, s * y_seat, 0.42))
    inside = pose((x_in, s * (y_seat + SEAT_REACH), 0.42 + 0.17 + 0.08), (0, -s, 0))
    pre = shift(inside, dy=s * 1.10)
    downstream = c.r["car_dx"] < x_in              # 거치대는 삽입 위치와 같은 쪽 바깥에 둔다
    d = c.down if downstream else -c.down
    pick = pose(c.point(0.0, c.r["lateral"] + 1.2, 0.50 + 0.17) + d * 1.4, d)   # 손목이 1축 뒤쪽 한계를 넘지 않는 쪽
    pick_pre = shift(pick, dx=-0.90, local=True)
    stage = pick @ part
    a0 = c.side_angle(downstream)
    over = c.polar(1.3, a0, 1.6)                          # 거치대 쪽 옆, 시트보다 높은 곳
    pick_hi = shift(pick_pre, dz=1.25)
    home = c.joints("world", pick_pre, 0.0, (a0 + (40.0 if a0 > 0 else -40.0), 20.0, 20.0, 0.0, -40.0, 0.0))
    p = c.program(home)
    p.q(18, home).lin(24, "world", pick).hold(27)
    p.grab(26, name, part, stage=stage, stage_from=86.0)
    p.lin(30, "world", shift(pick, dz=0.10)).ptp(38, "base", over).ptp(48, "car", pre).lin(57, "car", inside)
    p.lin(61, "car", shift(fin, dz=0.08)).lin(64, "car", fin).hold(69).release(P.T_PLACE_SEAT)
    p.lin(79, "car", shift(fin, dy=s * 1.10)).ptp(96, "base", over)
    p.lin(106, "base", inv(c.base(0.0)) @ pick_hi).hold(113)  # 놓인 시트 위를 넘어와, 베이스가 돌아온 뒤 내려앉는다
    p.lin(118, "world", pick_pre).hold(P.TAKT)
    fixture = dict(asset="stand_seat", ref=(0.0, 0.0, 0.0), half=0.6)
    return p, fixture


# ---------------------------------------------------------------- FEM
def fem_task(c):
    s = c.s
    fin = pose(FEM_FLANGE, (0, 0, -1), (1, 0, 0))
    part = inv(fin)
    pre_c = shift(fin, dx=0.45)
    pre_out = shift(pre_c, dy=s * 2.45)
    pick = pose(c.point(0.0, c.r["lateral"] + 1.6, FEM_FLANGE[2] + P.Z_CH_LOW), (0, 0, -1), c.far)
    pick_up = shift(pick, dz=0.35)
    pick_pre = shift(pick, *(c.far * 0.50))               # 포크가 FEM 밑으로 들도록 앞쪽에서 민다
    stage = pick @ part
    home = c.joints("world", pick_pre, 0.0, (-178.0, 20.0, -10.0, 0.0, 80.0, 0.0))
    p = c.program(home)
    p.q(2, home).lin(5, "world", pick).hold(8)
    p.grab(7, "gv90_fem", part, stage=stage, stage_from=86.0)
    p.lin(11, "world", pick_up).ptp(28, "car", pre_out).lin(44, "car", pre_c).lin(54, "car", fin).hold(66)
    p.release(P.T_PLACE)
    p.lin(70, "car", pre_c).lin(82, "car", pre_out).ptp(114, "world", pick_pre).hold(P.TAKT)
    fixture = dict(asset="stand_fem", ref=(2.40, 0.0, 0.69), half=1.0)
    return p, fixture


# ---------------------------------------------------------------- 휠
def wheel_task(c):
    s = c.s
    xw = math.copysign(E.XC, c.r["car_dx"])
    yw = (P.TRACK_F if xw > 0 else P.TRACK_R) / 2
    wheel = xf((xw, s * yw, P.WHEEL_R), rot("z", 0.0 if s > 0 else 180.0))
    fin = pose((xw, s * (yw + 0.1425 + TCP["wheel_gripper"]), P.WHEEL_R), (0, -s, 0))
    part = inv(fin) @ wheel
    pre = shift(fin, dy=s * 0.35)
    pick = pose(c.point(0.0, c.r["lateral"] + 1.75, P.Z_CH_LOW + P.WHEEL_R), c.far)
    pick_pre = shift(pick, dx=-0.40, local=True)
    stage = pick @ part
    out_side = c.r["car_dx"] > 0                          # 짝 로봇의 반대쪽(차량 앞뒤 바깥)으로 돈다
    mid = c.polar(1.3, c.side_angle(downstream=out_side), 0.75)
    a0 = c.side_angle(downstream=out_side)
    home = c.joints("world", pick_pre, 0.0, (2 * a0, 0.0, 10.0, 0.0, -10.0, 0.0))
    p = c.program(home)
    p.q(1, home).lin(4, "world", pick).hold(6)
    p.grab(5, "gv90_wheel", part, stage=stage, stage_from=84.0)
    p.lin(9, "world", pick_pre).ptp(22, "base", mid).ptp(40, "car", pre).lin(56, "car", fin).hold(66)
    p.release(P.T_PLACE)
    p.lin(70, "car", pre).ptp(84, "base", mid).ptp(114, "world", pick_pre).hold(P.TAKT)
    fixture = dict(asset="conveyor_wheel", ref=(0.0, 0.0, 0.0), half=0.75)
    return p, fixture


# ---------------------------------------------------------------- 섀시 매리지
PALLET_LOCATOR = (2.03, 0.62, 0.13)      # 팔레트 정렬 블록 중심 (차량 좌표, 좌우 대칭)


def align_task(c):
    s = c.s
    xa = math.copysign(PALLET_LOCATOR[0], c.r["car_dx"])
    tip = np.array([xa, s * (PALLET_LOCATOR[1] + 0.065 + TCP["align_tool"]), PALLET_LOCATOR[2]])
    touch = pose(tip, (0, -s, 0))
    pre = shift(touch, dy=s * 0.25)
    p = c.program()
    p.q(34, READY).ptp(42, "car", pre).lin(46, "car", touch).hold(80).lin(84, "car", pre).q(94, READY)
    return p, None


NUT_X, NUT_Z = 0.30, 0.22       # 앵글 너트러너: 플랜지에서 스핀들까지, 스핀들 길이


def bolt_targets(robot):
    """너트러너가 죄는 볼트 위치 (차량 좌표 x 목록, |y|, z)."""
    if robot["station"] == "C04":
        xs = (0.15, 0.45, 0.75) if robot["car_dx"] > 0 else (-0.85, -0.55, -0.25)
        return xs, 0.74, 0.205
    sg = 1.0 if robot["car_dx"] > 0 else -1.0
    return (sg * (E.XC - 0.35), sg * (E.XC + 0.25)), 0.50, 0.225


def nutrunner_task(c):
    """차 밑으로 팔을 수평으로 넣고 스핀들을 위로 올려 죈다."""
    s = c.s
    xs, y, z = bolt_targets(c.r)

    def at(x, drop, out=0.0):
        return pose((x, s * (y + NUT_X + out), z - 0.006 - NUT_Z - drop), (0, -s, 0))

    each = 42.0 / len(xs)
    p = c.program()
    p.q(8, READY).ptp(15, "car", at(xs[0], 0.12, 0.45)).lin(18, "car", at(xs[0], 0.12))
    t = 18.0
    for i, x in enumerate(xs):
        if i:
            p.lin(t + 3, "car", at(x, 0.12))
            t += 3
        p.lin(t + 3, "car", at(x, 0.0)).hold(t + each - 6).lin(t + each - 3, "car", at(x, 0.12))
        t += each - 3
    p.lin(t + 3, "car", at(xs[-1], 0.12, 0.45)).q(t + 11, READY)
    return p, None


# ---------------------------------------------------------------- 간단차 측정
def laser_task(c):
    s = c.s
    x0 = c.r["car_dx"]

    def at(dx, z):
        return pose((x0 + dx, s * (P.CAR_HALF_W + 0.12 + TCP["laser_head"]), z), (0, -s, 0))

    p = c.program()
    p.q(12, READY).ptp(20, "car", at(-0.45, 0.90)).lin(40, "car", at(0.45, 0.90)).lin(44, "car", at(0.45, 1.15))
    p.lin(64, "car", at(-0.45, 1.15)).q(76, READY)
    return p, None


TASKS = dict(door_gripper=door_task, pin_tool=pin_task, glass_gripper=glass_task, sealer_gun=sealer_task,
             headliner_fork=headliner_task, crashpad_gripper=crashpad_task, seat_gripper=seat_task,
             fem_gripper=fem_task, wheel_gripper=wheel_task, align_tool=align_task, nutrunner=nutrunner_task,
             laser_head=laser_task)


# 공구와 든 부품을 감싸는 상자 (플랜지 좌표, x0 x1 y0 y1 z0 z1). 셀 크기를 정할 때 쓴다.
TOOL_BOX = dict(
    door_gripper=(0, 0.52, -0.60, 0.60, -0.72, 0.72), pin_tool=(0, 0.30, -0.10, 0.10, -0.10, 0.15),
    glass_gripper=(0, 0.45, -0.65, 0.65, -0.55, 0.55), sealer_gun=(0, 0.25, -0.10, 0.10, -0.10, 0.20),
    headliner_fork=(0, 0.52, -0.50, 0.50, -0.10, 3.10), crashpad_gripper=(0, 2.40, -0.72, 0.06, -0.26, 0.30),
    seat_gripper=(0, 1.36, -0.50, 0.50, -0.20, 0.95), fem_gripper=(0, 0.92, -0.87, 0.87, -0.47, 0.10),
    wheel_gripper=(0, 0.58, -0.42, 0.42, -0.42, 0.42), align_tool=(0, 0.30, -0.09, 0.09, -0.09, 0.09),
    nutrunner=(0, 0.36, -0.10, 0.10, -0.08, 0.24), laser_head=(0, 0.15, -0.10, 0.10, -0.10, 0.10))


def _joints_at(keys, tau):
    for a, b in zip(keys, keys[1:]):
        if a[0] <= tau <= b[0]:
            f = (tau - a[0]) / max(b[0] - a[0], 1e-9)
            return [a[k] + (b[k] - a[k]) * f for k in range(1, 7)]
    return keys[-1][1:7] if tau > keys[-1][0] else keys[0][1:7]


def sweep(c, keys):
    """한 택트 동안 로봇 팔, 공구, 든 부품이 지나는 x 범위."""
    pad = 0.40 if c.r["model"] == "r300" else 0.28
    b = TOOL_BOX[c.r["tool"]]
    corners = np.array([(x, y, z, 1.0) for x in b[0:2] for y in b[2:4] for z in b[4:6]])
    lo, hi = 1e9, -1e9
    for tau in np.arange(0.0, P.TAKT, 1.0):
        base = c.base(tau)
        m1, m2, m3, m4 = chain(c.spec, _joints_at(keys, tau))
        xs = [base[0, 3] - 0.70, base[0, 3] + 0.70]
        for m in (m1, m2, m3):
            x = (base @ m)[0, 3]
            xs += [x - pad, x + pad]
        xs += list((corners @ (base @ m4).T)[:, 0])
        lo, hi = min(lo, min(xs)), max(hi, max(xs))
    return round(float(lo), 3), round(float(hi), 3)


def _m34(m):
    return [round(float(v), 5) for v in np.asarray(m)[:3, :].reshape(-1)]


JOINT_SPEED = {          # 관절 최고 속도 (deg/s)
    "r300": (105, 101, 107, 122, 113, 175),
    "r80": (120, 115, 120, 190, 180, 260),
    "r20": (170, 170, 180, 360, 360, 450),
}


def too_fast(model, keys):
    """관절 속도 한계를 넘는 구간. 1축이 한계를 넘어 반대로 도는 경로가 여기서 걸린다."""
    k = np.asarray(keys, float)
    v = np.abs(np.diff(k[:, 1:], axis=0)) / np.diff(k[:, 0])[:, None]
    out = []
    for j, lim in enumerate(JOINT_SPEED[model]):
        i = int(np.argmax(v[:, j]))
        if v[i, j] > lim:
            out.append(f"{j + 1}축 {v[i, j]:.0f} deg/s ({k[i, 0]:.1f} s)")
    return out


def build(robots, veh_keys):
    """로봇 목록에 프로그램과 부품을 채우고 거치대 목록과 오류 목록을 돌려준다."""
    fixtures, errors = [], []
    E.SWEEPS.clear()
    for r in robots:
        c = Ctx(r, veh_keys)
        c.all = robots
        try:
            prog, fixture = TASKS[r["tool"]](c)
            keys = prog.solve()
        except ValueError as e:
            errors.append(str(e))
            r["program"], r["payload"] = None, []
            continue
        errors += [f"{r['id']} ({r['role']}): {e}" for e in prog.errors]
        errors += [f"{r['id']} ({r['role']}): 속도 초과 {e}" for e in too_fast(r["model"], keys)]
        r["program"] = dict(period=P.TAKT, keys=keys)
        E.SWEEPS[r["id"]] = sweep(c, keys)
        r["payload"] = []
        for pl in prog.payload:
            r["payload"].append(dict(
                asset=pl["asset"], grip=_m34(pl["grip"]), t_on=pl["t_on"], t_off=pl["t_off"],
                stage=None if pl["stage"] is None else _m34(pl["stage"]), stage_from=pl["stage_from"]))
            if fixture is not None:
                ref = pl["stage"] @ np.append(np.asarray(fixture["ref"], float), 1.0)
                yaw = math.degrees(math.atan2(pl["stage"][1, 0], pl["stage"][0, 0]))
                fixtures.append(dict(asset=fixture["asset"], x=round(float(ref[0]), 3), y=round(float(ref[1]), 3),
                                     z=round(float(ref[2]), 3), yaw=round(yaw, 2), tag=r["station"],
                                     half=fixture["half"], robot=r["id"]))
    return fixtures, errors
