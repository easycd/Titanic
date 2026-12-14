"""의장 1라인 배치 정의.

좌표는 건물 남서쪽 모서리가 원점, +X 가 동쪽, +Y 가 북쪽, +Z 가 위. 단위는 m.
시간 0 은 기준 차량(0번)이 트림 라인 시작점에 들어서는 순간이고, 뒤따르는 차량과
캐리어는 같은 경로를 택트만큼 늦게 따라간다.
"""
import math

from path import Path, sample, window

# ---------------------------------------------------------------- 기본 상수
TAKT = 120.0
RATE = 2.0              # 재생 배율. 배치는 TAKT 로 짜고, 실제 생산 택트는 TAKT / RATE (60 s, 시간당 60대)
PITCH = 6.6
V_LINE = PITCH / TAKT

BX, BY = 180.0, 108.0
COL_X = [20.0 * i for i in range(10)]
COL_Y = [18.0 * i for i in range(7)]
COL_SIZE = 0.5
Z_TRUSS = 11.0
Z_ROOF = 13.2
Z_MEZZ = 6.0

# 차량 (원점: 휠베이스 중앙의 지면, +X 가 전방)
# 제원: 전장 5,285 / 전폭 2,030 / 전고 1,815 / 축거 3,245 / 윤거 앞 1,739 뒤 1,747 / 타이어 285/45 R22
CAR_NOSE = 2.57               # 앞뒤 오버행은 옆모습 사진의 비율로 나눴다 (합이 전장)
CAR_TAIL = -2.715
CAR_HALF_W = 1.015
CAR_H = 1.815
WHEELBASE = 3.245
TRACK_F, TRACK_R = 1.739, 1.747
TRACK_W = (TRACK_F + TRACK_R) / 2
WHEEL_R = 0.4075              # 림 반지름 0.2794 + 사이드월 0.285 x 0.45
RIM_R = 0.2794

# 라인 중심
Y_DOOR_L = 26.5
Y_DOOR_R = 30.5
Y_TRIM = 43.5
Y_TRIM_RET = 51.6
Y_CH = 61.5
Y_CH_RET = 68.5
Y_SUB = 69.5
Y_FOH = 79.5
Y_FOH_RET = 87.6
Y_OK = 97.5

N_SLOT = 16
X_T0 = 40.6
X_T1 = X_T0 + N_SLOT * PITCH          # 146.2
X_CL = 143.0                          # 섀시 행거 적재 정지 위치
X_C0 = 139.6
X_C1 = X_C0 - N_SLOT * PITCH          # 34.0
X_CU = 30.0                           # 섀시 행거 하차 정지 위치
X_XFER = 14.0                         # 이송 AGV 남북 통로
X_FL = 30.0                           # FOH 적재 정지 위치
X_F0 = 34.0
X_F1 = X_F0 + N_SLOT * PITCH          # 139.6
X_FU = 144.5                          # FOH 하차 정지 위치
X_PARK = 146.0                        # 주차 로봇 남북 통로
OK_X = [140.0, 126.0, 112.0, 98.0, 82.0, 66.0, 49.0]

# 차량 높이 (원점 z)
Z_TRIM = 0.35
Z_CH_HIGH = 1.65
Z_CH_LOW = 0.60
Z_DECK = 0.30
Z_FOH = 0.50
Z_PARK = 0.05

# 레일 높이 (레일 하단)
Z_RAIL_CAR = 6.0
Z_RAIL_DOOR = 9.5
Z_DOOR_HIGH = 7.0                     # 이동 중 도어 하단 높이
Z_DOOR_LOW = 0.95                     # 작업 위치 도어 하단 높이
HANGER_UP = 2.6                       # 빈 행거 암 하단 높이

# 기준 차량 시각
T_T0 = 0.0
T_T1 = T_T0 + N_SLOT * TAKT           # 1920
T_C0 = 2040.0
T_C1 = T_C0 + N_SLOT * TAKT           # 3960
T_F0 = 4080.0
T_F1 = T_F0 + N_SLOT * TAKT           # 6000


def trim_x(k):
    """트림 k번 공정(1부터) 중심 x."""
    return X_T0 + (k - 0.5) * PITCH


def ch_x(k):
    return X_C0 - (k - 0.5) * PITCH


def foh_x(k):
    return X_F0 + (k - 0.5) * PITCH


def t_trim(k):
    """기준 차량이 트림 k번 공정에 들어서는 시각."""
    return T_T0 + (k - 1) * TAKT


def t_ch(k):
    return T_C0 + (k - 1) * TAKT


def t_foh(k):
    return T_F0 + (k - 1) * TAKT


# ---------------------------------------------------------------- 공정 목록
# (id, 이름, 방식) 방식: robot=로봇 자동, manual=작업자, semi=반자동, auto=자동 설비, buffer=버퍼
TRIM = [
    ("T01", "차체 투입 확인", "manual"),
    ("T02", "프런트 도어 탈거", "robot"),
    ("T03", "리어 도어 탈거", "robot"),
    ("T04", "메인 와이어링", "manual"),
    ("T05", "플로어 와이어링", "manual"),
    ("T06", "방음재·카펫", "manual"),
    ("T07", "헤드라이닝", "robot"),
    ("T08", "페달·스티어링 컬럼", "manual"),
    ("T09", "크래시패드", "robot"),
    ("T10", "센터 콘솔", "manual"),
    ("T11", "필러 트림·시트벨트", "manual"),
    ("T12", "윈드실드 글라스", "robot"),
    ("T13", "리어 글라스", "robot"),
    ("T14", "테일게이트 트림·리어 램프", "manual"),
    ("T15", "실내 조명·선바이저", "manual"),
    ("T16", "트림 검사", "manual"),
]
CHASSIS = [
    ("C01", "브레이크 튜브·냉각 배관", "manual"),
    ("C02", "섀시 모듈 진입", "auto"),
    ("C03", "풀 섀시 매리지 정렬", "robot"),
    ("C04", "풀 섀시 매리지 체결 1", "robot"),
    ("C05", "풀 섀시 매리지 체결 2", "robot"),
    ("C06", "팔레트 분리", "auto"),
    ("C07", "체결 확인·백업 공정", "manual"),
    ("C08", "언더커버", "manual"),
    ("C09", "고전압 커넥터·호스", "manual"),
    ("C10", "FEM", "robot"),
    ("C11", "프런트 범퍼", "semi"),
    ("C12", "리어 범퍼", "semi"),
    ("C13", "휠·타이어", "robot"),
    ("C14", "휠 체결 확인", "manual"),
    ("C15", "언더보디 최종 확인", "manual"),
    ("C16", "버퍼", "buffer"),
]
FOH = [
    ("F01", "러기지 트림·시트벨트", "manual"),
    ("F02", "3열 시트", "semi"),
    ("F03", "2열 시트", "robot"),
    ("F04", "1열 시트", "robot"),
    ("F05", "시트 체결·커넥터", "manual"),
    ("F06", "스티어링 휠·에어백", "manual"),
    ("F07", "와이퍼·카울 커버", "manual"),
    ("F08", "액체 주입", "auto"),
    ("F09", "프런트 도어 장착", "robot"),
    ("F10", "리어 도어 장착", "robot"),
    ("F11", "도어 커넥터·비전 검사", "manual"),
    ("F12", "엠블럼·12V 배터리", "manual"),
    ("F13", "전원 ON·코딩", "manual"),
    ("F14", "간단차 자동 측정", "robot"),
    ("F15", "외관 확인", "manual"),
    ("F16", "버퍼", "buffer"),
]
OK_CELLS = [
    ("K01", "휠 얼라인먼트·헤드램프", "auto"),
    ("K02", "ADAS 보정", "auto"),
    ("K03", "롤 앤 브레이크", "auto"),
    ("K04", "BSR 드럼 롤러", "auto"),
    ("K05", "풍절음 부스", "auto"),
    ("K06", "외관 비전 터널", "auto"),
    ("K07", "OK 테스트", "manual"),
]


def stations():
    out = []
    for i, (sid, name, kind) in enumerate(TRIM, 1):
        out.append(dict(id=sid, name=name, kind=kind, line="trim", x=trim_x(i), y=Y_TRIM, yaw=0.0,
                        t_in=t_trim(i), moving=True))
    for i, (sid, name, kind) in enumerate(CHASSIS, 1):
        out.append(dict(id=sid, name=name, kind=kind, line="chassis", x=ch_x(i), y=Y_CH, yaw=180.0,
                        t_in=t_ch(i), moving=True))
    for i, (sid, name, kind) in enumerate(FOH, 1):
        out.append(dict(id=sid, name=name, kind=kind, line="foh", x=foh_x(i), y=Y_FOH, yaw=0.0,
                        t_in=t_foh(i), moving=True))
    for i, (sid, name, kind) in enumerate(OK_CELLS):
        out.append(dict(id=sid, name=name, kind=kind, line="ok", x=OK_X[i], y=Y_OK, yaw=180.0,
                        t_in=T_OK_IN + i * TAKT, moving=False))
    return out


# ---------------------------------------------------------------- 차량 경로
T_OK_IN = 6090.0     # 기준 차량이 K01 에 놓이는 시각
T_OK_LEAVE = 6190.0  # K01 을 떠나는 시각
OK_MOVE = 16.0       # 셀 사이 이동 시간


def vehicle_path():
    """기준 차량이 공장에 들어와서 나갈 때까지의 경로. z 는 차량 원점 높이."""
    p = Path(-80.0, -8.0, Y_TRIM, yaw=0.0, z=Z_TRIM)
    p.move(X_T0, Y_TRIM, until=T_T0)                      # 서쪽 문으로 진입
    p.move(X_T1, Y_TRIM, until=T_T1)                      # 트림 라인
    p.arc(X_T1, Y_TRIM + 9.0, 180.0, speed=0.6)           # 섀시 라인 쪽으로 회전
    p.move(X_CL, Y_CH, until=1976.0)
    p.wait(until=1986.0)                                  # 행거 암 닫힘
    p.wait(until=2010.0, z=Z_CH_HIGH)                     # 들어 올림
    p.move(X_C0, Y_CH, until=T_C0)
    t_low = T_C0 + 9 * TAKT                               # C10 진입
    x_low = X_C0 - 9 * PITCH
    p.move(x_low, Y_CH, until=t_low)
    p.move(x_low - V_LINE * 15.0, Y_CH, dur=15.0, z=Z_CH_LOW)   # 행거 하강
    p.move(X_C1, Y_CH, until=T_C1)
    p.move(X_CU, Y_CH, until=3968.0)
    p.wait(until=3978.0, z=Z_DECK)                        # 이송 AGV 에 내려놓음
    p.wait(until=3988.0)                                  # 암 열림
    p.move(X_XFER, Y_CH, until=4004.0)
    p.move(X_XFER, Y_FOH, until=4028.0, yaw=0.0)          # 북쪽으로 이동하며 180도 회전
    p.move(X_FL, Y_FOH, until=4044.0)
    p.wait(until=4054.0)                                  # 타이어 포크 닫힘
    p.wait(until=4060.0, z=Z_FOH)
    p.move(X_F0, Y_FOH, until=T_F0)
    p.move(X_F1, Y_FOH, until=T_F1)                       # FOH 라인
    p.move(X_FU, Y_FOH, until=6010.0)
    p.wait(until=6022.0, z=0.0)                           # 바닥에 내려놓음
    p.wait(until=6042.0)                                  # 포크 열림, 주차 로봇 진입
    p.wait(until=6048.0, z=Z_PARK)
    p.move(X_PARK, 92.0, until=6072.0, yaw=180.0)         # 검차 라인으로 이송
    p.move(X_PARK, Y_OK, until=6080.0)
    p.move(OK_X[0], Y_OK, until=T_OK_IN - 6.0)
    p.wait(until=T_OK_IN, z=0.0)
    for i in range(1, len(OK_X)):
        t_leave = T_OK_LEAVE + (i - 1) * TAKT
        p.wait(until=t_leave)
        p.move(OK_X[i], Y_OK, until=t_leave + OK_MOVE)
    p.wait(until=T_OK_LEAVE + (len(OK_X) - 1) * TAKT)
    p.move(-9.0, Y_OK, speed=2.0)                         # 서쪽 문으로 출고
    return p


def pool(t_start, t_end):
    """경로 길이를 택트의 배수로 올림한 (대수, 주기)."""
    n = int(math.ceil((t_end - t_start) / TAKT - 1e-9))
    return n, n * TAKT


# ---------------------------------------------------------------- 캐리어 경로
def follow(veh, t0, t1, z=0.0, lift_from_z=True, aux=0.0):
    """차량 경로의 [t0, t1] 구간을 캐리어 키로 바꾼다. lift 채널에 차량 높이를 넣는다."""
    out = []
    for k in window(veh.keys, t0, t1):
        out.append([k[0], k[1], k[2], z, k[4], k[3] if lift_from_z else 0.0, aux])
    return out


def trim_agv_path(veh):
    """차체 AGV. 도장 공장에서 차체를 싣고 들어와 섀시 행거에 넘기고 돌아간다."""
    p = Path(-80.0, -8.0, Y_TRIM, yaw=0.0, lift=Z_TRIM)
    p.extend(follow(veh, -80.0, 2010.0)[1:])
    p.keys[-1][5] = Z_TRIM                                 # 차체는 행거가 들고 AGV 는 그대로
    for k in p.keys:
        if k[0] > 1986.0:
            k[5] = Z_TRIM
    p.wait(until=2012.0)
    p.move(150.0, Y_CH, speed=1.0)
    p.move(150.0, Y_TRIM_RET, speed=1.0)
    p.move(-8.0, Y_TRIM_RET, speed=1.2)                    # 복귀 통로로 서쪽 문까지
    p.move(-8.0, Y_TRIM, dur=10.0, yaw=0.0)                # 도장 공장 쪽에서 다음 차체를 싣는다
    return p


def chassis_hanger_path(veh):
    """섀시 행거. 적재 위치에서 차체를 받아 라인을 지나고 하차 위치에서 내려놓는다.
    aux: 0=암 열림, 1=닫힘."""
    p = Path(1960.0, X_CL, Y_CH, yaw=180.0, z=Z_RAIL_CAR, lift=Z_TRIM, aux=0.0)
    p.wait(until=1976.0)
    p.wait(until=1986.0, aux=1.0)
    p.extend(follow(veh, 1986.0, 3978.0, z=Z_RAIL_CAR, aux=1.0)[1:])
    p.wait(until=3988.0, aux=0.0)
    p.wait(until=4000.0)                                   # 이송 AGV 가 빠져나감
    p.wait(dur=10.0, lift=HANGER_UP)
    p.move(26.5, Y_CH, speed=0.5)
    p.arc(26.5, (Y_CH + Y_CH_RET) / 2, -180.0, speed=0.5)
    p.move(146.5, Y_CH_RET, speed=0.8)
    p.arc(146.5, (Y_CH + Y_CH_RET) / 2, -180.0, speed=0.5)
    p.move(X_CL, Y_CH, speed=0.4)
    p.wait(dur=10.0, lift=Z_TRIM)
    return p


def transfer_agv_path(veh):
    """이송 AGV. 섀시 라인 끝에서 차량을 받아 FOH 적재 위치까지 옮긴다."""
    p = Path(3960.0, X_CU, Y_CH, yaw=180.0)
    p.wait(until=3988.0)
    p.extend(follow(veh, 3988.0, 4060.0, lift_from_z=False)[1:])
    p.wait(until=4062.0)
    p.move(X_FL, Y_CH, speed=1.0, yaw=180.0)               # 남쪽으로 곧장 복귀
    return p


def foh_hanger_path(veh):
    """FOH 행거. 타이어를 받쳐 든다. aux: 0=포크 열림, 1=닫힘."""
    p = Path(4030.0, X_FL, Y_FOH, yaw=0.0, z=Z_RAIL_CAR, lift=Z_DECK, aux=0.0)
    p.wait(until=4044.0)
    p.wait(until=4054.0, aux=1.0)
    p.extend(follow(veh, 4054.0, 6022.0, z=Z_RAIL_CAR, aux=1.0)[1:])
    p.wait(until=6030.0, aux=0.0)
    p.wait(until=6042.0, lift=HANGER_UP)
    p.move(148.5, Y_FOH, speed=0.5)
    p.arc(148.5, (Y_FOH + Y_FOH_RET) / 2, 180.0, speed=0.5)
    p.move(26.0, Y_FOH_RET, speed=0.8)
    p.arc(26.0, (Y_FOH + Y_FOH_RET) / 2, 180.0, speed=0.5)
    p.move(X_FL, Y_FOH, speed=0.4)
    p.wait(dur=10.0, lift=Z_DECK)
    return p


# 주차 로봇은 앞뒤 축에 한 대씩 들어간다. offset 은 차량 원점 기준 x.
PARK_WAIT = (152.5, 79.5)


def parking_robot_path(veh, axle_x):
    """주차 로봇 한 대. 차량 앞쪽(동쪽)에서 밑으로 들어가 타이어를 들고 검차 라인에 내려놓는다.
    aux: 0=암 접힘, 1=타이어 고정."""
    wait_x = PARK_WAIT[0] + (1.8 if axle_x > 0 else 0.0)
    p = Path(6020.0, wait_x, Y_FOH, yaw=0.0)
    p.wait(until=6030.0)
    p.move(X_FU + axle_x, Y_FOH, until=6040.0)
    p.wait(until=6046.0, aux=1.0)
    # 차량과 같이 움직인다. 차량이 돌면 로봇 위치도 차량 기준으로 돈다.
    times = sorted({k[0] for k in window(veh.keys, 6046.0, T_OK_IN)} | set(range(6047, int(T_OK_IN))))
    for t in times:                                        # 차량이 도는 동안은 1초 간격으로 축 위치를 따라간다
        x, y, z, yaw_deg, _, _ = sample(veh.keys, t)
        yaw = math.radians(yaw_deg)
        p.keys.append([float(t), x + axle_x * math.cos(yaw), y + axle_x * math.sin(yaw), 0.0, yaw_deg, z, 1.0])
    p.wait(dur=5.0, aux=0.0)
    # 차량 뒤쪽(동쪽)으로 빠져나와 대기 위치로 돌아간다.
    p.move(X_PARK + 6.0 + (0.0 if axle_x > 0 else 1.8), Y_OK, speed=1.0)
    p.move(wait_x, Y_FOH, speed=1.0, yaw=0.0)
    return p


def marriage_agv_path(veh):
    """매리지 AGV. 서브 라인에서 섀시 모듈을 싣고 C02 에서 차체 밑으로 들어가 C06 에서 빠진다.
    lift: 팔레트 상승량 (0~1)."""
    x_join = 132.6                                         # 로봇 셀 동쪽 펜스 밖에서 라인에 든다
    t_join = t_ch(2) + (X_C0 - PITCH - x_join) / V_LINE
    t_up, t_down, t_leave = t_ch(3) + 25.0, t_ch(6) - 12.0, t_ch(6) + 78.0     # 셀 서쪽 펜스를 지난 뒤 빠진다
    p = Path(t_join - 14.0, x_join, Y_SUB, yaw=180.0)
    p.move(x_join, Y_CH, until=t_join)
    p.extend(follow(veh, t_join, t_leave, lift_from_z=False)[1:])
    for t, lift in ((t_up, 0.0), (t_up + 15.0, 1.0), (t_down, 1.0), (t_down + 10.0, 0.0)):
        _insert_key(p, t, lift=lift)
    for key in p.keys:
        if t_up + 15.0 < key[0] < t_down:
            key[5] = 1.0
    x_out = p.pos[0]
    p.move(x_out, Y_SUB, dur=12.0)
    for sx in (110.0, 116.0, 122.0):                       # 배터리, 리어 모듈, 프런트 모듈 적재
        p.move(sx, Y_SUB, speed=0.5)
        p.wait(dur=45.0)
    p.move(x_join, Y_SUB, speed=0.5)
    return p


def _insert_key(p, t, **ch):
    from path import sample
    idx = {"lift": 5, "aux": 6}
    vals = [t] + sample(p.keys, t)
    for name, v in ch.items():
        vals[idx[name]] = v
    for i, k in enumerate(p.keys):
        if k[0] > t:
            p.keys.insert(i, vals)
            return
    p.keys.append(vals)


def foh_kit_agv_path():
    """FOH 키트 AGV. 차량 뒤 1.3m 틈에서 키트 카트를 싣고 같이 이동한다."""
    off = CAR_TAIL - 0.66
    p = Path(T_F0 - 40.0, 22.0, Y_FOH_RET, yaw=0.0)
    p.move(X_F0 + off, 84.5, until=T_F0 + 2.0)
    p.move(X_F0 + off + V_LINE * 12.0, Y_FOH, until=T_F0 + 12.0)      # 차량이 앞으로 빠진 뒤 뒤에 붙는다
    p.move(X_F1 + off, Y_FOH, until=T_F1)
    p.move(X_F1 + off + 3.0, Y_FOH - 3.2, speed=0.6)
    p.move(166.0, Y_FOH - 3.2, speed=1.0)
    p.move(166.0, 83.0, speed=1.0)                         # 키트 존에서 카트 교체
    p.wait(dur=75.0)                                       # 복귀 통로를 건너는 주차 로봇과 엇갈리게 출발한다
    p.move(166.0, Y_FOH_RET, speed=1.0, yaw=180.0)
    p.move(22.0, Y_FOH_RET, speed=1.2)
    p.wait(dur=5.0, yaw=0.0)
    return p


# 도어 캐리어 정지 위치
X_DOOR_REAR = trim_x(3) + 1.25     # 탈거 로봇의 하류 쪽 뒤. 도어를 거는 동안 로봇 1축이 뒤쪽 한계를 넘지 않는다
X_DOOR_FRONT = trim_x(2) + 0.9
X_DOOR_ON_REAR = 93.4      # 장착 로봇의 상류 쪽 뒤. 공정 초반에 닿는다
X_DOOR_ON_FRONT = 86.55
DOOR_LINE_X = (52.0, 108.0)  # 도어 라인에서 도어를 내려 작업하는 구간
R_ARC = 3.7


def _creep(p, points, t_end, low=None):
    """points 를 차례로 지나 t_end 에 도착하도록 등속으로 움직인다.
    points 항목은 ("line", x, y) 또는 ("arc", cx, cy, sweep)."""
    lens = []
    x, y = p.pos
    for pt in points:
        if pt[0] == "line":
            lens.append(math.hypot(pt[1] - x, pt[2] - y))
            x, y = pt[1], pt[2]
        else:
            r = math.hypot(x - pt[1], y - pt[2])
            lens.append(abs(math.radians(pt[3])) * r)
            a = math.atan2(y - pt[2], x - pt[1]) + math.radians(pt[3])
            x, y = pt[1] + r * math.cos(a), pt[2] + r * math.sin(a)
    total = sum(lens)
    t0 = p.t
    acc = 0.0
    for pt, ln in zip(points, lens):
        acc += ln
        t = t0 + (t_end - t0) * acc / total
        if pt[0] == "line":
            lift = pt[3] if len(pt) > 3 else None
            p.move(pt[1], pt[2], until=t, lift=lift)
        else:
            p.arc(pt[1], pt[2], pt[3], until=t)
    return p


def door_carrier_path(side):
    """도어 캐리어. side 는 'R'(차량 우측, 라인 남쪽) 또는 'L'.
    리어 도어를 먼저 받고 한 칸 서쪽으로 가서 두 대 뒤 차량의 프런트 도어를 받는다.
    FOH 에서도 같은 순서로 내주기 때문에 도어는 원래 차량으로 돌아간다."""
    t_rear_off = t_trim(3)        # 240
    t_front_off = t_trim(2) + 2 * TAKT
    t_rear_on = t_foh(10)         # 5160
    t_front_on = t_foh(9) + 2 * TAKT
    if side == "R":
        y_a, y_line, y_b = Y_TRIM - 5.6, Y_DOOR_R, Y_FOH - 5.6
        x_w, x_e, x_back = 47.0, 126.5, 70.0
    else:
        y_a, y_line, y_b = Y_TRIM + 5.6, Y_DOOR_L, Y_FOH + 5.6
        x_w, x_e, x_back = 39.7, 130.3, 65.6
    r = R_ARC
    hi, lo = Z_DOOR_HIGH, Z_DOOR_LOW
    p = Path(t_rear_off - 5.0, x_back - r, y_a, yaw=180.0, z=Z_RAIL_DOOR, lift=hi)
    p.move(X_DOOR_REAR, y_a, until=t_rear_off + 5.0)
    p.wait(until=t_rear_off + 15.0, lift=lo)
    p.wait(until=t_rear_off + 115.0)                       # 앞 캐리어가 프런트 자리를 비울 때까지 기다린다
    p.move(X_DOOR_FRONT, y_a, until=t_front_off + 10.0)
    p.wait(until=t_front_off + 105.0)
    p.wait(until=t_front_off + 120.0, lift=hi)
    p.move(X_DOOR_FRONT - 3.3, y_a, dur=8.0)               # 뒤 캐리어가 들어올 자리를 비운다
    if side == "R":
        pts = [("line", x_w, y_a), ("arc", x_w, y_a - r, 180.0)]
    else:
        pts = [("line", x_w, y_a), ("arc", x_w, y_a - r, 90.0), ("line", x_w - r, y_line + r),
               ("arc", x_w, y_line + r, 90.0)]
    pts += [
        ("line", DOOR_LINE_X[0] - 4.0, y_line),
        ("line", DOOR_LINE_X[0], y_line, lo),
        ("line", DOOR_LINE_X[1], y_line, lo),
        ("line", DOOR_LINE_X[1] + 4.0, y_line, hi),
        ("line", x_e, y_line),
        ("arc", x_e, y_line + r, 90.0),
        ("line", x_e + r, y_b - r),
        ("arc", x_e, y_b - r, 90.0),
        ("line", X_DOOR_ON_REAR + 4.0, y_b),
    ]
    _creep(p, pts, t_rear_on - 25.0)
    p.wait(until=t_rear_on - 6.0)
    p.move(X_DOOR_ON_REAR, y_b, until=t_rear_on + 5.0)
    p.wait(until=t_rear_on + 15.0, lift=lo)
    p.wait(until=t_rear_on + 112.0)
    p.move(X_DOOR_ON_FRONT, y_b, until=t_front_on + 10.0)
    p.wait(until=t_front_on + 105.0)
    p.wait(until=t_front_on + 120.0, lift=hi)
    p.move(x_back + r, y_b, speed=0.5)
    p.arc(x_back + r, y_b - r, 90.0, speed=0.5)
    p.move(x_back, y_a + r, speed=0.5)
    arrive = p.t + math.pi / 2 * r / 0.5
    phase = (arrive - p.keys[0][0]) % TAKT                  # 앞 캐리어가 출발 자리를 떠난 뒤에 들어간다
    if phase < 15.0:
        p.wait(dur=15.0 - phase)
    p.arc(x_back - r, y_a + r, -90.0, speed=0.5)
    return p


# ---------------------------------------------------------------- 부품 시각표
T_PLACE = 62.0      # 로봇 공정에서 부품이 차량에 붙는 시각 (공정 진입 기준)
T_PLACE_HEAD = 42.0 # 헤드라이닝
T_PLACE_SEAT = 66.0 # 시트
T_GRAB = 45.0       # 도어 탈거 로봇이 도어를 차량에서 떼는 시각
T_HANG = 88.0       # 도어를 캐리어에 거는 시각
T_UNHOOK = 30.0     # 도어 장착 로봇이 캐리어에서 도어를 떼는 시각
INF = 1e9


def bom():
    """차량 부품이 차량에 붙어 있는 시간 구간 (기준 차량 시각)."""
    on = {}

    def since(name, t):
        on[name] = [[t, INF]]

    on["body"] = [[-INF, INF]]
    for side in "lr":
        on[f"door_f{side}"] = [[-INF, t_trim(2) + T_GRAB], [t_foh(9) + T_PLACE, INF]]
        on[f"door_r{side}"] = [[-INF, t_trim(3) + T_GRAB], [t_foh(10) + T_PLACE, INF]]
    since("carpet", t_trim(6) + 60.0)
    since("headliner", t_trim(7) + T_PLACE_HEAD)
    since("crashpad", t_trim(9) + T_PLACE)
    since("console", t_trim(10) + 60.0)
    since("windshield", t_trim(12) + T_PLACE)
    since("glass_rear", t_trim(13) + T_PLACE)
    since("glass_qtr", t_trim(14) + 60.0)
    since("chassis", t_ch(3) + 40.0)
    since("fem", t_ch(10) + T_PLACE)
    since("bumper_f", t_ch(11) + 60.0)
    since("bumper_r", t_ch(12) + 60.0)
    for w in ("wheel_fl", "wheel_fr", "wheel_rl", "wheel_rr"):
        since(w, t_ch(13) + T_PLACE)
    since("seat_3", t_foh(2) + 70.0)
    since("seat_2l", t_foh(3) + T_PLACE_SEAT)
    since("seat_2r", t_foh(3) + T_PLACE_SEAT)
    since("seat_fl", t_foh(4) + T_PLACE_SEAT)
    since("seat_fr", t_foh(4) + T_PLACE_SEAT)
    since("steering", t_foh(6) + 60.0)
    return on


def door_payload(side):
    """도어 캐리어가 도어를 걸고 있는 구간 (캐리어 0번 시각). 프런트 도어는 두 대 뒤 차량의 것이다."""
    s = side.lower()
    return [
        dict(asset=f"gv90_door_r{s}", slot="rear", t_on=t_trim(3) + T_HANG, t_off=t_foh(10) + T_UNHOOK),
        dict(asset=f"gv90_door_f{s}", slot="front", t_on=t_trim(2) + 2 * TAKT + T_HANG,
             t_off=t_foh(9) + 2 * TAKT + T_UNHOOK),
    ]


# ---------------------------------------------------------------- 묶음
AMR_LANE = dict(x_w=(7.25, 8.75), x_e=(163.25, 164.75), y_s=(34.1, 35.1), y_top=90.0, y_home=6.0)


def amr_path():
    """부품 공급 AMR. 키트 존에서 나와 트림 남쪽 통로와 서쪽 통로를 한 방향으로 돈다.
    통로마다 가는 길과 오는 길이 나뉘어 있어 서로 마주치지 않는다."""
    L = AMR_LANE
    v, turn, stop = 1.2, 3.0, 20.0
    (xw_n, xw_s), (xe_s, xe_n), (y_w, y_e) = L["x_w"], L["x_e"], L["y_s"]
    p = Path(0.0, xe_n, L["y_home"], yaw=90.0)
    p.wait(dur=30.0)                                       # 키트 싣기
    p.move(xe_n, y_w, speed=v).wait(dur=turn, yaw=180.0)
    for x in (120.0, 80.0, 40.0):                          # 트림 라인 사이드 공급
        p.move(x, y_w, speed=v).wait(dur=stop)
    p.move(xw_n, y_w, speed=v).wait(dur=turn, yaw=90.0)
    for y in (57.0, 75.0):                                 # 섀시, FOH 쪽 공급
        p.move(xw_n, y, speed=v).wait(dur=stop)
    p.move(xw_n, L["y_top"], speed=v).wait(dur=turn, yaw=0.0)
    p.move(xw_s, L["y_top"], speed=v).wait(dur=turn, yaw=-90.0)
    p.move(xw_s, y_e, speed=v).wait(dur=turn, yaw=0.0)
    p.move(xe_s, y_e, speed=v).wait(dur=turn, yaw=-90.0)
    p.move(xe_s, L["y_home"], speed=v).wait(dur=turn, yaw=0.0)
    p.move(xe_n, L["y_home"], speed=v).wait(dur=turn, yaw=90.0)
    return p


def tracks():
    veh = vehicle_path()
    out = {}

    def add(tid, path, carrier, count=None, payload=None):
        keys = path.cleaned()
        t0, t1 = keys[0][0], keys[-1][0]
        n, period = pool(t0, t1)
        if count is not None:
            if count < n:
                raise ValueError(f"{tid}: {count}대로는 주기를 못 채움 (최소 {n})")
            n, period = count, count * TAKT
        out[tid] = dict(id=tid, carrier=carrier, count=n, period=period, t_start=t0, keys=keys,
                        payload=payload or [])

    add("vehicle", veh, "gv90")
    add("trim_agv", trim_agv_path(veh), "agv_body")
    add("chassis_hanger", chassis_hanger_path(veh), "hanger_body")
    add("transfer_agv", transfer_agv_path(veh), "agv_transfer")
    add("foh_hanger", foh_hanger_path(veh), "hanger_tire")
    add("park_front", parking_robot_path(veh, WHEELBASE / 2), "parking_robot")
    add("park_rear", parking_robot_path(veh, -WHEELBASE / 2), "parking_robot")
    mp = marriage_agv_path(veh)
    t_loaded = next(k[0] for k in mp.keys if abs(k[1] - 122.0) < 1e-6 and abs(k[2] - Y_SUB) < 1e-6) + 40.0
    add("marriage_agv", mp, "agv_marriage",
        payload=[dict(asset="gv90_chassis", slot="pallet", t_on=t_loaded, t_off=INF),
                 dict(asset="gv90_chassis", slot="pallet", t_on=-INF, t_off=t_ch(3) + 40.0)])
    add("foh_kit_agv", foh_kit_agv_path(), "agv_kit")
    add("amr", amr_path(), "amr")
    add("door_r", door_carrier_path("R"), "door_carrier_r", payload=door_payload("R"))
    add("door_l", door_carrier_path("L"), "door_carrier_l", payload=door_payload("L"))
    out["vehicle"]["bom"] = bom()
    return out
