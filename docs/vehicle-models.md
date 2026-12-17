# 밖에서 구한 차량 모델

GV90 은 직접 만들었고, 나머지 다섯 차종은 Sketchfab 에서 받은 모델을 야적장용으로 고쳐 쓴다.

## 출처와 라이선스

| 차종 | 원본 | 만든 사람 | 라이선스 |
| --- | --- | --- | --- |
| 아이오닉 5 | [Hyundai Ioniq 5 - Lowpoly](https://sketchfab.com/3d-models/hyundai-ioniq-5-lowpoly-675e78311e8440d88714bd212cb7a8fb) | andikapratamaw | CC BY 4.0 |
| GV80 | [Genesis_gv80_2021_3d_model](https://sketchfab.com/3d-models/genesis-gv80-2021-3d-model-c8fc05e17c364c76aca835a2d1a93465) | AcidicCrate7514 | CC BY 4.0 |
| 투싼 | [2022 Hyundai Tucson L 270T](https://sketchfab.com/3d-models/2022-hyundai-tucson-l-270t-6e69767042b2453ea91d533076821636) | Ddiaz Design | CC BY-NC-SA 4.0 |
| 팰리세이드 | [Hyundai Palisade (2026)](https://sketchfab.com/3d-models/hyundai-palisade-2026-850061b870fd409a9cac87860708245c) | geyges | Sketchfab Standard |
| G80 | [Genesis G80](https://sketchfab.com/3d-models/genesis-g80-e9abf10cfee04ea480951d3c2f71f060) | Nieve5677 | CC BY 4.0 |

투싼은 비상업 조건이고 고친 결과물도 같은 조건(CC BY-NC-SA 4.0)을 따른다. 팰리세이드의 Sketchfab Standard 는 모델 파일을 다시 나눠 주는 것을 허용하지 않는다. 이 저장소는 교육용 프로젝트라 넣어 두었지만, 다른 곳에 쓰려면 원본 라이선스를 먼저 확인해야 한다. 원본 파일은 저장소에 없다.

## 고친 내용

`Tools/modeling/import_cars.py` 가 원본을 읽어 `SourceArt/Imported/<이름>.npz` 로 바꾼다.

- 앞이 +X, 위가 +Z, 원점이 두 축의 가운데 바닥이 되게 옮겼다 (GV90 과 같은 기준). 크기는 원본 그대로이고 실제 제원과 2% 안에서 맞는다.
- 재질을 프로젝트의 팔레트로 바꿨다. 차체 도장은 `car_paint` 라서 차마다 색을 바꿀 수 있다. 원본의 텍스처는 쓰지 않고, 아이오닉 5 만 텍스처 색을 정점 색으로 옮겼다.
- 밖에서 보이지 않는 면(실내, 겹친 안쪽 면)을 버리고 삼각형 수를 줄였다. 유리는 불투명한 짙은 색이다. 전조등 덮개는 뺐다.

| 차종 | 원본 삼각형 | 고친 뒤 | 길이 × 폭 × 높이 (m) | 축거 (m) |
| --- | --- | --- | --- | --- |
| 아이오닉 5 | 1.2만 | 10.8만 (텍스처를 옮기려고 쪼갬) | 4.66 × 1.91 × 1.63 | 3.02 |
| GV80 | 90.7만 | 18.8만 | 4.93 × 1.97 × 1.72 | 2.95 |
| 투싼 | 33.2만 | 15.5만 | 4.64 × 1.87 × 1.68 | 2.75 |
| 팰리세이드 | 63.7만 | 17.0만 | 5.08 × 2.00 × 1.82 | 2.97 |
| G80 | 40.9만 | 18.9만 | 5.00 × 1.97 × 1.52 | 3.00 |

폭은 사이드미러를 뺀 값이다. 먼 차는 GV90 과 같이 엔진이 줄인 단계(LOD)로 그린다.

## 다시 만들기

    python Tools/modeling/import_cars.py <원본 GLB 가 있는 폴더> [ioniq5 gv80 tucson palisade g80]
    python Tools/modeling/build.py _yard

원본 파일 이름은 `ioniq_5.glb`, `gv80.glb`, `tucson.glb`, `palisade.glb`, `g80.glb` 이다. `fast-simplification` 과 `Pillow` 가 있어야 한다. 그다음 에디터에서 에셋을 다시 만든다 ([unreal.md](unreal.md)).
