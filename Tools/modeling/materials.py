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
    "roof_metal": ("c5c9cc", 0.6, 0.5),
    "wood": ("b08a57", 0.0, 0.8),
    "cardboard": ("b7925e", 0.0, 0.85),
    "car_paint": ("dcd6c8", 0.5, 0.10),
    "car_underbody": ("2a2c2f", 0.2, 0.7),
    "car_trim": ("1a1b1d", 0.0, 0.5),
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
    "river_water": ("2b4d55", 0.0, 0.08),
    "turf": ("4f6a3a", 0.0, 1.0),
    "forest_floor": ("3a5230", 0.0, 1.0),
    "riprap": ("7b7972", 0.0, 0.95),
    "sand": ("b7a988", 0.0, 1.0),
    "forest": ("2b4a2c", 0.0, 1.0),
    "leaf_dark": ("2f5a31", 0.0, 0.9),
    "leaf_light": ("5f8a3e", 0.0, 0.9),
    "ground_grey": ("7f817f", 0.0, 0.95),
    "ground_town": ("9a988f", 0.0, 0.95),
    "roof_teal": ("3b8a90", 0.3, 0.55),
    "wall_old": ("c4c8c6", 0.0, 0.8),
    "apartment": ("e2e0d8", 0.0, 0.7),
    "window_dark": ("27323d", 0.0, 0.25),
    "bike_path": ("8a4b3d", 0.0, 0.9),
    "ship_blue": ("1c3f73", 0.0, 0.5),
}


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


def srgb(name):
    hexc = PALETTE[name][0]
    return [int(hexc[i:i + 2], 16) / 255.0 for i in (0, 2, 4)]
