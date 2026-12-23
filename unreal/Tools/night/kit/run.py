"""블렌더에서 단계를 차례로 실행한다. MCP 의 execute_blender_code 에 아래 두 줄을 넣는다.

    exec(open(r"<저장소>\\unreal\\Tools\\night\\kit\\run.py", encoding="utf-8").read(), {"KIT": r"<저장소>\\unreal\\Tools\\night\\kit"})
    bpy.app.driver_namespace["run"]("s1_fixture", "s2_mast_shaft", "s3_mast_head", "s4_road_lamp", "s5_moon_sculpt", "s6_moon_paint", "s7_stars", "s8_export")

새로 켠 블렌더에서 쓴다. 기본 장면의 물체는 지운다. 단계 사이에 화면을 보며 고친 뒤 그 단계부터 다시 실행해도 된다.
"""
import bpy

bpy.app.driver_namespace["K"] = KIT
bpy.app.driver_namespace["kit"] = {}
for o in [o for o in bpy.data.objects if o.name in ("Cube", "Light", "Camera")]:
    bpy.data.objects.remove(o)


def run(*steps):
    space = bpy.app.driver_namespace["kit"]
    for c in bpy.context.view_layer.layer_collection.children:
        c.exclude = False
    for step in ("s0_common",) + steps:
        with open(f"{bpy.app.driver_namespace['K']}\\{step}.py", encoding="utf-8") as f:
            exec(compile(f.read(), step, "exec"), space)
    return space


bpy.app.driver_namespace["run"] = run
