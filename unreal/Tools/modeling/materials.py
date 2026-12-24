"""재질 팔레트. color 는 sRGB 16진수, m=metallic, r=roughness, a=alpha, e=발광 세기."""

PALETTE = {
    "steel": ("8a8f94", 0.9, 0.45),
    "steel_dark": ("3a3d42", 0.8, 0.5),
    "galvanized": ("b9bec2", 0.8, 0.55),
    "aluminum": ("c9ccd0", 1.0, 0.35),
    "chrome": ("e8e8e8", 1.0, 0.1),
    "copper": ("b87333", 1.0, 0.35),
    "paint_white": ("e9eaec", 0.0, 0.5),
    "paint_grey": ("9aa0a6", 0.0, 0.5),
    "paint_dark": ("2b2e33", 0.0, 0.5),
    "paint_blue": ("1f5fbf", 0.0, 0.45),
    "paint_navy": ("002c5f", 0.0, 0.45),
    "paint_green": ("2f7d4f", 0.0, 0.5),
    "safety_yellow": ("f2c200", 0.0, 0.5),
    "safety_orange": ("f07c1a", 0.0, 0.5),
    "safety_red": ("c8201e", 0.0, 0.5),
    "safety_green": ("1f9d55", 0.0, 0.5),
    "robot_yellow": ("f4b400", 0.0, 0.4),
    "robot_white": ("eceff1", 0.0, 0.35),
    "rubber": ("18191b", 0.0, 0.9),
    "plastic_black": ("222326", 0.0, 0.6),
    "plastic_grey": ("6c7076", 0.0, 0.6),
    "plastic_white": ("dcdedf", 0.0, 0.55),
    "plastic_blue": ("2a6fb5", 0.0, 0.55),
    "plastic_yellow": ("e3b100", 0.0, 0.55),
    "glass": ("9fc6d9", 0.0, 0.05, 0.3),
    "glass_dark": ("1c2a33", 0.0, 0.05, 0.65),
    "concrete": ("a9aaa6", 0.0, 0.9),
    "asphalt": ("3a3c3f", 0.0, 0.95),
    "grass": ("5d7a3c", 0.0, 1.0),
    "leaf": ("3f6b34", 0.0, 0.9),
    "bark": ("5a4632", 0.0, 0.9),
    "floor_epoxy": ("8d9891", 0.0, 0.55),
    "floor_green": ("2e8b57", 0.0, 0.6),
    "floor_blue": ("2f6fb0", 0.0, 0.6),
    "line_yellow": ("f0c808", 0.0, 0.6),
    "line_white": ("f2f2f2", 0.0, 0.6),
    "line_red": ("c8201e", 0.0, 0.6),
    "panel_white": ("e4e6e3", 0.2, 0.6),
    "panel_grey": ("b4b8ba", 0.3, 0.6),
    "wood": ("b08a57", 0.0, 0.8),
    "cardboard": ("b7925e", 0.0, 0.85),
    "car_paint": ("dcd6c8", 0.5, 0.06),
    "car_underbody": ("2a2c2f", 0.2, 0.7),
    "car_trim": ("1a1b1d", 0.0, 0.5),
    "car_glass": ("0c1216", 0.0, 0.06),
    "car_clad": ("4a4d50", 0.0, 0.6),
    "car_satin": ("9a9c99", 0.6, 0.4),
    "car_gloss_black": ("0b0c0e", 0.3, 0.12),
    "car_chrome": ("d8dadc", 1.0, 0.15),
    "tire": ("141516", 0.0, 0.85),
    "brake_disc": ("7d8085", 1.0, 0.4),
    "car_interior": ("54483f", 0.0, 0.7),
    "leather": ("5a4636", 0.0, 0.6),
    "fabric_grey": ("77797c", 0.0, 0.9),
    "headliner": ("cfcac0", 0.0, 0.95),
    "battery_case": ("34373b", 0.6, 0.5),
    "hv_orange": ("ff6a00", 0.0, 0.5),
    "lamp_white": ("ffffff", 0.0, 0.3, 1.0, 4.0),
    "lamp_red": ("ff2a1a", 0.0, 0.3, 1.0, 3.0),
    "lamp_amber": ("ffb020", 0.0, 0.3, 1.0, 3.0),
    "lamp_green": ("30e060", 0.0, 0.3, 1.0, 3.0),
    "lamp_blue": ("3090ff", 0.0, 0.3, 1.0, 3.0),
    "screen": ("1b4f8a", 0.0, 0.2, 1.0, 1.5),
    "sign_green": ("0a8f4a", 0.0, 0.4, 1.0, 1.5),
    "sign_red": ("c8201e", 0.0, 0.5),
    "skin": ("e6b895", 0.0, 0.7),
    "workwear": ("5d7088", 0.0, 0.85),
    "workwear_dark": ("3c4858", 0.0, 0.85),
    "hair": ("1d1a18", 0.0, 0.6),
    "lip": ("95574c", 0.0, 0.6),
    "vest": ("e8d21a", 0.0, 0.75),
    "helmet": ("f4f4f2", 0.0, 0.4),
    "shoe": ("1b1b1d", 0.0, 0.7),
    "water": ("3b7ea8", 0.0, 0.05, 0.5),
    # 외부(a_site): 색은 정점별 배율로 주고, 무늬는 아래 DETAIL 번호에 따라 셰이더가 그린다
    "g_soft": ("ffffff", 0.0, 1.0),
    "g_canopy": ("ffffff", 0.0, 1.0),
    "g_hard": ("ffffff", 0.0, 0.92),
    "g_rock": ("ffffff", 0.0, 0.95),
    "g_reed": ("ffffff", 0.0, 1.0),
    "g_bare": ("ffffff", 0.0, 1.0),
    "g_farm": ("ffffff", 0.0, 1.0),
    "g_water": ("ffffff", 0.0, 0.08),
    "g_asphalt": ("ffffff", 0.0, 0.9),
    "g_park": ("ffffff", 0.0, 0.9),
    "b_wall": ("ffffff", 0.0, 0.8),
    "b_panel": ("ffffff", 0.15, 0.6),
    "b_roof": ("ffffff", 0.25, 0.5),
    "b_flat": ("ffffff", 0.0, 0.9),
    "b_glass": ("ffffff", 0.0, 0.2),
    "b_iso": ("ffffff", 0.1, 0.5),                  # 가로로 댄 단열 패널
    "b_rib": ("ffffff", 0.25, 0.5),                 # 골강판 지붕 (박공은 메시로 만든다)
    "b_solar": ("ffffff", 0.35, 0.16),
    "g_plant": ("ffffff", 0.0, 0.92),               # 공장 구내의 묵은 아스팔트
    "g_slab": ("ffffff", 0.0, 0.88),                # 건물 둘레의 콘크리트 판
    "t_leaf": ("ffffff", 0.0, 0.9),
    "t_matte": ("ffffff", 0.0, 0.85),
    "t_gloss": ("ffffff", 0.4, 0.32),
    "t_lit": ("ffffff", 0.0, 0.85, 1.0, 0.45),      # 스스로 조금 빛나는 면 (배 안, 바닥 표시)
    "t_metal": ("ffffff", 0.7, 0.45),
    "ship_hull": ("ffffff", 0.0, 0.42),             # 배의 외판. UV 는 배 기준 m
    "road_0": ("37383a", 0.0, 0.88),
    "road_1": ("37383a", 0.0, 0.88),
    "road_2": ("37383a", 0.0, 0.88),
    "road_3": ("37383a", 0.0, 0.88),
    "road_4": ("37383a", 0.0, 0.88),
    "road_5": ("37383a", 0.0, 0.88),
    "road_6": ("37383a", 0.0, 0.88),
    "road_7": ("37383a", 0.0, 0.88),
    "road_8": ("37383a", 0.0, 0.88),
    "road_o1": ("37383a", 0.0, 0.88),
    "road_o2": ("37383a", 0.0, 0.88),
    "road_o3": ("37383a", 0.0, 0.88),
    "road_o4": ("37383a", 0.0, 0.88),
    "walk_l": ("8c8a82", 0.0, 0.9),                 # 보도. 연석이 띠의 왼쪽(l) 또는 오른쪽(r) 가장자리에 있다
    "walk_r": ("8c8a82", 0.0, 0.9),
}

# 셰이더(TwinDetailShader.h)가 그리는 표면 무늬 번호. 도로는 32 + 차로 수 (+16 이면 일방통행)
# 도로(road_*)와 보도(walk_*)는 색을 텍스처(SourceArt/Road/RoadAtlas.png)에서 읽는다. 위의 색은 미리보기용이다.
DETAIL = {
    "g_soft": 1, "g_canopy": 2, "g_asphalt": 3, "g_hard": 4, "b_flat": 4, "g_water": 5, "b_wall": 6, "b_panel": 7,
    "b_roof": 8, "g_rock": 9, "g_reed": 10, "b_glass": 11, "g_bare": 12, "g_farm": 13, "g_park": 14, "t_leaf": 15,
    "b_iso": 18, "g_plant": 19, "g_slab": 20, "b_solar": 21, "b_rib": 22, "ship_hull": 23,
}
DETAIL.update({f"road_{n}": 32 + n for n in range(0, 9)})
DETAIL.update({f"road_o{n}": 48 + n for n in range(1, 5)})
DETAIL.update({"walk_l": 16, "walk_r": 17})


def srgb_to_linear(c):
    return c / 12.92 if c <= 0.04045 else ((c + 0.055) / 1.055) ** 2.4


def get(name):
    """(선형 RGBA, metallic, roughness, 발광 RGB)."""
    spec = PALETTE[name]
    hexc = spec[0]
    rgb = [int(hexc[i:i + 2], 16) / 255.0 for i in (0, 2, 4)]
    lin = [srgb_to_linear(c) for c in rgb]
    alpha = spec[3] if len(spec) > 3 else 1.0
    emis = spec[4] if len(spec) > 4 else 0.0
    return lin + [alpha], spec[1], spec[2], [c * emis for c in lin]


def tint(hexc):
    """sRGB 16진 색을 정점 색 배율(선형 RGB)로."""
    return [srgb_to_linear(int(hexc[i:i + 2], 16) / 255.0) for i in (0, 2, 4)]


def srgb(name):
    hexc = PALETTE[name][0]
    return [int(hexc[i:i + 2], 16) / 255.0 for i in (0, 2, 4)]
