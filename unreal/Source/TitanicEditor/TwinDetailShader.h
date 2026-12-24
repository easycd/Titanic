// M_TwinPaint 의 표면 무늬. 재질 그래프의 Custom 노드에 그대로 들어가는 HLSL 이다.
// 입력: Base(색), Metal, Rough, Glow(발광색), Kind(무늬 번호, Tools/modeling/materials.py 의 DETAIL), WP(월드 위치 cm),
//       UV(메시 UV0), VN(정점 법선), T(시간), Atlas(도로 텍스처 T_RoadAtlas)
// 출력: 반환값 = 색, OutRough, OutMetal, OutGlow, OutNormal(월드 법선)
// 무늬는 계산으로 만든다. 도로와 보도만 텍스처(Content/Art/Road/T_RoadAtlas, 출처는 docs/road-model.md)를 읽는다.
#pragma once

#include "CoreMinimal.h"

// 그래프를 다시 만들어야 하는지 판단하는 표시. 셰이더를 고치면 숫자를 올린다.
static const TCHAR* TwinDetailVersion = TEXT("// TwinDetail 11");

// 컴파일러의 문자열 길이 제한 때문에 여러 토막으로 나눠 잇는다.
static const TCHAR* TwinDetailCode =
TEXT(R"HLSL(
struct FTwinDetail
{
	float Hash(float3 p)
	{
		p = frac(p * 0.3183099 + 0.1);
		p *= 17.0;
		return frac(p.x * p.y * p.z * (p.x + p.y + p.z));
	}
	// 값 잡음. xyz = 기울기, w = 값(0~1)
	float4 Noise(float3 x)
	{
		float3 i = floor(x), f = frac(x);
		float3 u = f * f * (3.0 - 2.0 * f), du = 6.0 * f * (1.0 - f);
		float a = Hash(i), b = Hash(i + float3(1, 0, 0)), c = Hash(i + float3(0, 1, 0)), d = Hash(i + float3(1, 1, 0));
		float e = Hash(i + float3(0, 0, 1)), g = Hash(i + float3(1, 0, 1)), h = Hash(i + float3(0, 1, 1)), k = Hash(i + float3(1, 1, 1));
		float k1 = b - a, k2 = c - a, k3 = e - a, k4 = a - b - c + d, k5 = a - c - e + h, k6 = a - b - e + g;
		float k7 = -a + b + c - d + e - g - h + k;
		float v = a + k1 * u.x + k2 * u.y + k3 * u.z + k4 * u.x * u.y + k5 * u.y * u.z + k6 * u.z * u.x + k7 * u.x * u.y * u.z;
		float3 dv = du * float3(k1 + k4 * u.y + k6 * u.z + k7 * u.y * u.z, k2 + k5 * u.z + k4 * u.x + k7 * u.z * u.x,
			k3 + k6 * u.x + k5 * u.y + k7 * u.x * u.y);
		return float4(dv, v);
	}
	float4 Fbm3(float3 x)
	{
		float4 n0 = Noise(x), n1 = Noise(x * 2.03 + 11.0), n2 = Noise(x * 4.11 + 23.0);
		return float4(n0.xyz + n1.xyz * 1.015 + n2.xyz * 1.03, n0.w * 0.5 + n1.w * 0.25 + n2.w * 0.25);
	}
	// 높이의 기울기 g 만큼 법선을 눕힌다
	float3 Bump(float3 n, float3 g)
	{
		return normalize(n - (g - dot(g, n) * n));
	}
};
FTwinDetail D;
float3 P = WP * 0.01;
float3 Nn = normalize(VN);
// 화면 비율을 낮춰 그려도 TSR 이 원래 크기로 되살리므로, 무늬와 선을 지우는 기준은 그린 화소가 아니라 보이는 화소의 크기로 잡는다 (텍스처와 같은 방식)
float Shown = View.MaterialTextureDerivativeMultiply;
float3 dPx = ddx(P) * Shown, dPy = ddy(P) * Shown;
float2 dUx = ddx(UV) * Shown, dUy = ddy(UV) * Shown;
float Px = max(length(dPx), length(dPy));                 // 화소 하나가 덮는 길이 (m)
float3 Col = Base;
OutRough = Rough;
OutMetal = Metal;
OutGlow = Glow;
OutNormal = Nn;
int K = (int)(Kind + 0.5);
if (K == 0)
{
	return Col;
}
// UV 의 u 가 늘어나는 월드 방향
float3 Tu = dPx * dUy.y - dPy * dUx.y;
Tu = dot(Tu, Tu) > 1e-20 ? normalize(Tu) : float3(1, 0, 0);
float Fine = saturate(1.5 - Px * 3.0);                    // 화소가 0.5 m 보다 커지면 잔무늬를 지운다
if (K == 1)                                               // 풀밭, 흙
{
	float4 n1 = D.Fbm3(P * 0.9);
	float n2 = D.Noise(P * 0.07).w, n3 = D.Noise(P * 0.011).w;
	Col *= lerp(1.0, 0.70 + 0.60 * n1.w, Fine) * (0.82 + 0.36 * n2) * (0.88 + 0.24 * n3);
	Col = lerp(Col, Col * float3(1.18, 1.06, 0.70), saturate(n2 * 1.7 - 0.75) * 0.55);
	OutNormal = D.Bump(Nn, n1.xyz * 0.20 * Fine);
}
else if (K == 2)                                          // 숲 (산을 덮은 나무)
{
	float Far = saturate(1.5 - Px * 0.12);
	float4 c1 = D.Fbm3(P * 0.19);
	float c2 = D.Noise(P * 0.021).w, c3 = D.Noise(P * 0.004).w;
	Col *= (0.50 + 1.0 * lerp(0.5, c1.w, Far)) * (0.78 + 0.44 * c2) * (0.85 + 0.3 * c3);
	Col = lerp(Col, Col * float3(1.30, 1.12, 0.55), saturate(c2 * 2.2 - 1.3) * 0.45);
	OutNormal = D.Bump(Nn, c1.xyz * 0.55 * Far);
}
else if (K == 15)                                         // 나무 수관
{
	float4 l1 = D.Fbm3(P * 2.2);
	float l2 = D.Noise(P * 0.3).w;
	float Leaf = saturate(1.5 - Px * 1.5);
	Col *= (0.55 + 0.9 * lerp(0.5, l1.w, Leaf)) * (0.8 + 0.4 * l2);
	OutNormal = D.Bump(Nn, l1.xyz * 0.30 * Leaf);
}
else if (K == 3)                                          // 아스팔트
{
	float g1 = D.Noise(P * 30.0).w, g2 = D.Noise(P * 0.45).w, g3 = D.Noise(P * 0.05).w;
	Col *= lerp(1.0, 0.86 + 0.28 * g1, saturate(1.5 - Px * 40.0)) * (0.85 + 0.30 * g2) * (0.9 + 0.2 * g3);
	OutRough = saturate(Rough - 0.10 + 0.20 * g2);
}
else if (K == 4)                                          // 콘크리트, 보도
{
	float4 s1 = D.Fbm3(P * 0.22);
	float s2 = D.Noise(P * 2.0).w;
	Col *= (0.80 + 0.40 * s1.w) * lerp(1.0, 0.93 + 0.14 * s2, Fine);
	if (abs(Nn.z) > 0.7)
	{
		float2 q = abs(frac(P.xy / 4.0) - 0.5) * 4.0;      // 4 m 줄눈
		float Joint = 1.0 - smoothstep(0.015, 0.015 + Px, min(q.x, q.y));
		Col *= 1.0 - 0.35 * Joint * saturate(1.5 - Px * 12.0);
	}
}
else if (K == 5)                                          // 물
{
	float2 p2 = P.xy;
	float4 w1 = D.Noise(float3(p2 * 0.33 + T * float2(0.22, 0.10), T * 0.20));
	float4 w2 = D.Noise(float3(p2 * 1.05 - T * float2(0.11, 0.27), T * 0.35));
	float4 w3 = D.Noise(float3(p2 * 0.045 + T * 0.015, 3.0));
	float4 w4 = D.Noise(float3(p2 * 0.008, 9.0));
	float Wave = saturate(1.6 - Px * 0.9);
	float2 g = (w1.xy * 0.33 * 0.16 + w2.xy * 1.05 * 0.035) * Wave + w3.xy * 0.045 * 0.5;
	OutNormal = normalize(float3(-g, 1.0));
	Col *= (0.75 + 0.5 * w3.w) * (0.8 + 0.4 * w4.w);
	OutRough = lerp(0.04, 0.16, w3.w) + (1.0 - Wave) * 0.10;
	OutMetal = 0.0;
}
else if (K == 6)                                          // 창이 난 외벽 (UV 는 m)
{
	float2 Cell = float2(3.3, 2.9);
)HLSL")
TEXT(R"HLSL(	float2 f = frac(UV / Cell), id = floor(UV / Cell);
	float2 w = max(abs(dUx), abs(dUy)) / Cell;
	float mx = smoothstep(0.16 - w.x, 0.16 + w.x, f.x) * (1.0 - smoothstep(0.84 - w.x, 0.84 + w.x, f.x));
	float my = smoothstep(0.30 - w.y, 0.30 + w.y, f.y) * (1.0 - smoothstep(0.80 - w.y, 0.80 + w.y, f.y));
	float Lod = saturate(1.3 - max(w.x, w.y) * 2.0);
	float Win = lerp(0.34, mx * my, Lod);
	float r = D.Hash(float3(id, 7.0));
	float Stain = D.Noise(P * float3(0.35, 0.35, 0.12)).w;
	float Slab = (1.0 - smoothstep(0.03, 0.03 + w.y, f.y)) * Lod;
	Col *= (0.86 + 0.24 * Stain) * (1.0 - 0.25 * Slab);
	Col = lerp(Col, float3(0.16, 0.20, 0.24) * (0.6 + 0.8 * r), Win);
	OutRough = lerp(Rough, 0.10, Win);
	OutMetal = lerp(Metal, 0.65, Win);
}
else if (K == 7)                                          // 골강판 벽 (UV 는 m)
{
	float Rib = saturate(1.5 - Px * 14.0);
	float s = sin(UV.x * 6.2832 / 0.30);
	float3 Tw = normalize(cross(float3(0, 0, 1), Nn) + float3(1e-4, 0, 0));
	OutNormal = normalize(Nn + Tw * s * 0.22 * Rib);
	float Stain = D.Noise(P * float3(0.4, 0.4, 0.08)).w;
	float w = max(abs(dUx.y), abs(dUy.y));
	float Seam = 1.0 - smoothstep(0.02, 0.02 + w, abs(frac(UV.y / 4.2) - 0.5) * 4.2);
	Col *= (0.88 + 0.20 * Stain) * (1.0 - 0.30 * Seam * saturate(1.5 - w * 6.0));
	Col *= UV.y < 1.0 ? 0.72 : 1.0;                        // 아래쪽 콘크리트 턱
}
else if (K == 8)                                          // 금속 지붕 (UV 는 m, u 가 박공을 가로지른다)
{
	float Bay = 18.0;
	float t = UV.x / Bay, ft = frac(t);
	float Tilt = saturate(1.5 - Px * 0.25);
	float Side = (ft < 0.5 ? -1.0 : 1.0) * smoothstep(0.0, 0.04, abs(ft - 0.5)) * smoothstep(0.0, 0.04, min(ft, 1.0 - ft));
	float3 n = normalize(Nn + Tu * Side * 0.13 * Tilt);
	float Rib = saturate(1.5 - Px * 7.0);
	n = normalize(n + Tu * sin(UV.x * 6.2832 / 0.6) * 0.15 * Rib);
	OutNormal = n;
	float Panel = D.Hash(float3(floor(t), floor(UV.y / 60.0), 3.0));
	float Stain = D.Fbm3(P * float3(0.10, 0.10, 0.10)).w;
	Col *= (0.90 + 0.16 * Panel) * (0.84 + 0.30 * Stain);
	float wy = max(abs(dUx.x), abs(dUy.x)) / Bay;
	float Sky = (1.0 - smoothstep(0.018, 0.018 + wy, abs(ft - 0.25))) * step(frac(UV.y / 9.0), 0.6);
	Col = lerp(Col, float3(0.62, 0.68, 0.66), Sky * 0.55 * saturate(1.5 - wy * 20.0));
}
else if (K == 9)                                          // 사석, 바위
{
	float4 r1 = D.Fbm3(P * 1.1);
	float r2 = D.Noise(P * 0.15).w;
	Col *= lerp(1.0, 0.55 + 0.90 * r1.w, Fine) * (0.85 + 0.3 * r2);
	OutNormal = D.Bump(Nn, r1.xyz * 0.45 * Fine);
}
else if (K == 10)                                         // 억새, 갈대
{
	float4 r1 = D.Fbm3(P * float3(1.6, 1.6, 0.5));
	float r2 = D.Noise(P * 0.09).w, r3 = D.Noise(P * 0.02).w;
	Col *= lerp(1.0, 0.65 + 0.70 * r1.w, Fine) * (0.75 + 0.5 * r2);
	Col = lerp(Col, Col * float3(0.70, 0.95, 0.60), saturate(r3 * 2.0 - 0.9) * 0.6);
	OutNormal = D.Bump(Nn, r1.xyz * 0.35 * Fine);
}
else if (K == 11)                                         // 유리 커튼월 (UV 는 m)
{
	float2 Cell = float2(1.6, 3.6);
	float2 f = abs(frac(UV / Cell) - 0.5) * Cell;
	float2 w = max(abs(dUx), abs(dUy));
	float Frame = max(1.0 - smoothstep(0.04, 0.04 + w.x, f.x), 1.0 - smoothstep(0.05, 0.05 + w.y, f.y));
	Frame *= saturate(1.5 - max(w.x, w.y) * 5.0);
	float r = D.Hash(float3(floor(UV / Cell), 5.0));
	Col = lerp(float3(0.20, 0.27, 0.31) * (0.8 + 0.4 * r), Base * 0.55, Frame);
	OutRough = lerp(0.07, 0.45, Frame);
	OutMetal = lerp(0.75, 0.3, Frame);
}
else if (K == 12)                                         // 맨땅, 모래
{
	float4 s1 = D.Fbm3(P * 0.6);
	float s2 = D.Noise(P * 0.05).w;
	Col *= lerp(1.0, 0.80 + 0.40 * s1.w, Fine) * (0.85 + 0.3 * s2);
	OutNormal = D.Bump(Nn, s1.xyz * 0.12 * Fine);
}
else if (K == 13)                                         // 논밭
{
	float2 Field = floor(P.xy / 48.0);
	float h1 = D.Hash(float3(Field, 1.0)), h2 = D.Hash(float3(Field, 2.0));
	float a = h2 * 3.1416;
	float Furrow = sin(dot(P.xy, float2(cos(a), sin(a))) * 6.2832 / 1.4);
	Col *= (0.75 + 0.5 * h1) * (1.0 + 0.10 * Furrow * Fine);
	Col = lerp(Col, Col * float3(1.2, 1.05, 0.7), step(0.6, h2) * 0.5);
}
)HLSL")
TEXT(R"HLSL(else if (K == 14)                                         // 야적장 주차 칸 (u 는 칸 너비에 0~1, v 는 칸마다 1)
{
	float g1 = D.Noise(P * 30.0).w, g2 = D.Noise(P * 0.4).w;
	Col *= lerp(1.0, 0.86 + 0.28 * g1, saturate(1.5 - Px * 40.0)) * (0.85 + 0.30 * g2);
	float2 Size = float2(2.75, 5.6);                       // 칸 크기 (m)
	float2 q = float2(UV.x, frac(UV.y));
	float2 d = min(q, 1.0 - q) * Size;                     // 칸 가장자리까지의 거리 (m)
	float2 aw = max(abs(dUx), abs(dUy)) * Size;
	float Line = max(1.0 - smoothstep(0.05, 0.05 + aw.x, d.x), 1.0 - smoothstep(0.05, 0.05 + aw.y, d.y));
	Line *= saturate(1.6 - max(aw.x, aw.y) * 2.2);
	Col = lerp(Col, float3(0.78, 0.78, 0.76), Line * 0.85);
}
)HLSL")
TEXT(R"HLSL(else if (K == 18)                                         // 가로로 댄 단열 패널 외벽 (UV 는 m). 장 1.0 x 6.0 m, 줄눈은 파인 홈
{
	float2 Cell = float2(6.0, 1.0);
	float2 w = max(abs(dUx), abs(dUy));
	float2 f = abs(frac(UV / Cell) - 0.5) * Cell;
	float2 e = Cell * 0.5 - f;                              // 줄눈까지의 거리
	float J = max((1.0 - smoothstep(0.012, 0.012 + w.y, e.y)) * saturate(1.5 - w.y * 7.0), (1.0 - smoothstep(0.010, 0.010 + w.x, e.x)) * saturate(1.5 - w.x * 4.0));
	float r = D.Hash(float3(floor(UV / Cell), 13.0));
	float Micro = saturate(1.5 - w.y * 40.0);
	OutNormal = normalize(Nn + float3(0, 0, 1) * sin(UV.y * 6.2832 / 0.10) * 0.06 * Micro);
	float Streak = D.Noise(P * float3(1.7, 1.7, 0.10)).w, Big = D.Noise(P * 0.06).w;
	Col *= (0.965 + 0.05 * r) * (0.93 + 0.09 * Streak) * (0.96 + 0.08 * Big) * (1.0 - 0.45 * J);
	OutRough = saturate(Rough - 0.06 + 0.12 * Streak);
}
else if (K == 19 || K == 20)                              // 공장 구내 바닥. 19 는 묵은 아스팔트, 20 은 콘크리트 판
{
	float Mid = saturate(1.5 - Px * 1.2);
	float b1 = D.Noise(P * 0.021).w, b2 = D.Noise(P * 0.17).w;
	float4 m1 = D.Noise(P * 1.3);
	float Oil = saturate(D.Noise(P * 0.55 + 31.0).w * 4.0 - 3.05) * Mid;
	Col *= (0.82 + 0.36 * b1) * (0.86 + 0.28 * b2) * lerp(1.0, 0.93 + 0.14 * m1.w, Mid);
	if (K == 19)                                          // 골재는 도로 텍스처의 맨 아스팔트를 좌우로 접어 가며 읽는다
	{
		float2 uv = float2(0.025 + abs(frac(P.x / 2.6) * 2.0 - 1.0) * 0.050, frac(P.y / 10.35) * 0.3348);
		float2 k = float2(0.050 / 1.3, 0.3348 / 10.35);
		float3 Tex = Texture2DSampleGrad(Atlas, AtlasSampler, uv, dPx.xy * k, dPy.xy * k).rgb;
		float3 Low = Texture2DSampleGrad(Atlas, AtlasSampler, uv, float2(0.4 * k.x, 0), float2(0, 0.4 * k.y)).rgb;      // 0.4 m 로 뭉갠 값으로 나눠 반복이 보이는 얼룩을 뺀다
		Col *= lerp(1.0, dot(Tex, 0.3333) / max(dot(Low, 0.3333), 0.005), 0.8 * saturate(1.5 - Px * 6.0)) * 0.85;
		float2 Cell = float2(7.0, 11.0), g = P.xy / Cell + 0.35 * b1, id = floor(g), q = frac(g);      // 덧씌운 자리
		float h = D.Hash(float3(id, 2.0)), aw = Px / 7.0;
		float2 e = float2(0.25 + 0.6 * D.Hash(float3(id, 4.0)), 0.2 + 0.6 * D.Hash(float3(id, 6.0))) + 0.06;
		float2 In = smoothstep(0.06 - aw, 0.06 + aw, q) * (1.0 - smoothstep(e - aw, e + aw, q));
		float Patch = In.x * In.y * step(0.80, h);
		// 포장 이음매(4 m 마다)와 가로 금. 메운 자리라 검다
		float2 c = float2(P.x / 4.0, P.y / 17.0), ci = floor(c);
		float s1 = abs(c.x - round(c.x)) * 4.0 + 0.05 * (m1.w - 0.5);
		float s2 = abs(frac(c.y) - 0.15 - 0.7 * D.Hash(float3(ci, 8.0))) * 17.0 + 0.5 * (m1.w - 0.5) + 0.8 * (b2 - 0.5);
		float Seam = (1.0 - smoothstep(0.012, 0.02 + Px, abs(s1))) * saturate(b2 * 2.5 - 0.7);
		Seam = max(Seam, (1.0 - smoothstep(0.015, 0.025 + Px, abs(s2))) * step(0.55, D.Hash(float3(ci, 5.0))));
		Col *= (1.0 - 0.24 * Patch) * (1.0 - 0.42 * Seam * saturate(1.5 - Px * 10.0));
		OutRough = saturate(Rough - 0.10 * Patch);
	}
	else
	{
		float Grain = D.Noise(P * 34.0).w;
		Col *= lerp(1.0, 0.90 + 0.20 * Grain, saturate(1.5 - Px * 40.0));
		float2 Cell = float2(6.0, 5.0);
		float2 q = (0.5 - abs(frac(P.xy / Cell) - 0.5)) * Cell;
		float Joint = 1.0 - smoothstep(0.012, 0.012 + Px, min(q.x, q.y));
		float r = D.Hash(float3(floor(P.xy / Cell), 9.0));
		float Edge = 1.0 - smoothstep(0.0, 0.5, min(q.x, q.y));       // 줄눈 둘레에 낀 때
		Col *= (0.90 + 0.18 * r) * (1.0 - 0.10 * Edge * Mid) * (1.0 - 0.50 * Joint * saturate(1.5 - Px * 8.0));
	}
	Col *= 1.0 - 0.45 * Oil;
	OutRough = saturate(OutRough - 0.25 * Oil);
}
else if (K == 21)                                         // 태양광 모듈 (UV 는 m). 장 1.13 x 2.28 m
{
	float2 Cell = float2(1.13, 2.28);
	float2 w = max(abs(dUx), abs(dUy)), q = (0.5 - abs(frac(UV / Cell) - 0.5)) * Cell;
	float Frame = max((1.0 - smoothstep(0.018, 0.018 + w.x, q.x)) * saturate(1.5 - w.x * 6.0), (1.0 - smoothstep(0.018, 0.018 + w.y, q.y)) * saturate(1.5 - w.y * 4.0));
	float2 c = abs(frac(UV / float2(0.1883, 0.095)) - 0.5);
	float Grid = max(smoothstep(0.47 - w.x * 5.0, 0.49, c.x), smoothstep(0.46 - w.y * 10.0, 0.49, c.y)) * saturate(1.5 - max(w.x, w.y) * 24.0);
	float r = D.Hash(float3(floor(UV / Cell), 17.0));
	Col *= (0.85 + 0.30 * r) * (1.0 + 0.7 * Grid);
	Col = lerp(Col, float3(0.42, 0.44, 0.46), Frame * 0.8);
	OutRough = lerp(0.16, 0.45, Frame);
}
else if (K == 22)                                         // 골강판 지붕 (UV 는 m, v 가 물이 흐르는 방향). 박공은 메시로 만든다
{
	float w = max(abs(dUx.x), abs(dUy.x));
	float Rib = saturate(1.5 - w * 7.0);
	float s = frac(UV.x / 0.45);
	float Bump = (smoothstep(0.0, 0.12, s) - smoothstep(0.12, 0.24, s));
	OutNormal = normalize(Nn + Tu * (s < 0.12 ? -1.0 : 1.0) * Bump * 0.45 * Rib);
	float Sheet = D.Hash(float3(floor(UV.x / 0.9), floor(UV.y / 12.0), 3.0));
	float Run = D.Noise(float3(UV.x * 1.3, UV.y * 0.06, 2.0)).w, Big = D.Fbm3(P * 0.045).w;
	float Lap = (1.0 - smoothstep(0.03, 0.03 + Px, abs(frac(UV.y / 12.0) - 0.5) * 12.0)) * saturate(1.5 - Px * 5.0);
	Col *= (0.93 + 0.11 * Sheet) * (0.84 + 0.22 * Run) * (0.84 + 0.30 * Big) * (1.0 - 0.25 * Lap);
	Col = lerp(Col, Col * float3(0.78, 0.60, 0.46), saturate(Run * 2.4 - 1.75) * saturate(Big * 3.0 - 1.2) * 0.7);      // 녹물 자국
	OutRough = saturate(Rough + 0.12 * (Run - 0.5));
}
)HLSL")
TEXT(R"HLSL(else if (K == 23)                                         // 배의 외판 (UV 는 배 기준 m, v 가 수면에서 잰 높이). 강판 한 장 11 x 2.5 m
{
	float2 Cell = float2(11.0, 2.5);
	float2 w = max(abs(dUx), abs(dUy));
	float Row = floor(UV.y / Cell.y);
	float2 g = float2(UV.x / Cell.x + 0.5 * frac(Row * 0.5) * 2.0, UV.y / Cell.y);
	float2 q = (0.5 - abs(frac(g) - 0.5)) * Cell;                 // 이음매까지의 거리
	float2 J = (1.0 - smoothstep(0.02, 0.02 + w, q)) * saturate(1.5 - w * 5.0);
	float r = D.Hash(float3(floor(g), 23.0));
	float2 Dent = D.Noise(float3(UV * 0.45, 5.0)).xy * saturate(1.5 - Px * 3.0);      // 강판이 조금씩 우는 모양
	OutNormal = normalize(Nn + Tu * Dent.x * 0.018 + float3(0, 0, 1) * Dent.y * 0.018);
	float Big = D.Fbm3(float3(UV * 0.05, 1.0)).w;
	float Run = D.Noise(float3(UV.x * 1.6, UV.y * 0.10, 2.0)).w, Thin = D.Noise(float3(UV.x * 5.0, UV.y * 0.16, 6.0)).w;
	Col *= (0.97 + 0.05 * r) * (0.88 + 0.22 * Big) * (0.94 + 0.10 * Run) * (1.0 - 0.22 * max(J.x, J.y));
	float Rust = saturate(Run * 2.6 - 1.75) * saturate(Thin * 2.4 - 0.9) * saturate(1.5 - Px * 1.5);
	float Wet = saturate((3.2 - UV.y) / 2.8) * saturate(D.Fbm3(float3(UV.x * 0.5, UV.y * 0.3, 8.0)).w * 3.0 - 1.1);      // 수면 가까이 낀 때
	Col = lerp(Col, float3(0.147, 0.042, 0.012), 0.45 * Rust);
	Col = lerp(Col, float3(0.050, 0.042, 0.023), 0.55 * Wet);
	OutRough = saturate(Rough + 0.10 * (Big - 0.5) + 0.25 * Rust + 0.20 * Wet);
}
)HLSL")
TEXT(R"HLSL(else if (K == 16 || K == 17 || K >= 32)                    // 도로와 보도. 색을 텍스처(Atlas)에서 읽는다. UV 는 (폭 0~1, 길이 m)
{
	// 텍스처 안의 자리는 Tools/modeling/roadkit.py 의 ATLAS 와 같다. 차로 폭 0.1287, 점선 두 마디 0.3348 이 10.35 m
	const float Lane = 0.1287, Tile = 10.35;
	float f = frac(UV.y / Tile);
	float ua, va, su, sv;                                   // 텍스처 좌표와, 띠의 UV 가 1 늘 때 그것이 느는 양
	if (K < 32)                                             // 보도 (폭 2.5 m). 찻길 쪽 0.18 m 는 연석이다. 16 은 연석이 u = 0 쪽
	{
		float sgn = K == 16 ? 1.0 : -1.0;
		float x = (K == 16 ? UV.x : 1.0 - UV.x) * 2.5;
		if (x < 0.18)
		{
			ua = 0.9355 + x / 0.18 * 0.005;
			su = sgn * 2.5 / 0.18 * 0.005;
			va = f;
			sv = 1.0 / Tile;
		}
		else
		{
			ua = 0.766 + (x - 0.18) / 2.32 * 0.1;
			su = sgn * 2.5 / 2.32 * 0.1;
			va = f * 0.516;
			sv = 0.516 / Tile;
		}
	}
	else
	{
		int Bits = K - 32;
		float L = (float)(Bits & 15);
		bool OneWay = (Bits & 16) != 0;
		va = f * 0.3348;
		sv = 0.3348 / Tile;
		if (L < 0.5)                                        // 차선 없는 길: 가장자리 쪽 맨 아스팔트를 좌우로 뒤집어 쓴다
		{
			ua = 0.002 + (1.0 - abs(2.0 * UV.x - 1.0)) * 0.095;
			su = 0.19;
		}
		else                                                // 차로 경계마다 그 선(가장자리, 점선, 중앙선)이 있는 자리를 읽는다
		{
			float t = UV.x * L;
			float k = clamp(round(t), 0.0, L);
			float Mid = OneWay ? L : floor((L + 1.0) * 0.5);
			su = L * Lane;
			if (k < 0.5)
			{
				ua = 0.002 + t * Lane;
			}
			else if (k > L - 0.5)
			{
				ua = 0.496 - (L - t) * Lane;
			}
			else if (!OneWay && abs(k - Mid) < 0.25)
			{
				ua = 0.249 + (t - k) * Lane;
			}
			else
			{
				ua = (k < Mid ? 0.1206 : 0.378) + (t - k) * Lane;
			}
		}
	}
	// 읽는 자리가 띠 안에서 건너뛰므로 흐림 정도는 띠의 UV 기울기로 직접 준다
	float3 Tex = Texture2DSampleGrad(Atlas, AtlasSampler, float2(ua, va), float2(dUx.x * su, dUx.y * sv), float2(dUy.x * su, dUy.y * sv)).rgb;
	Col = Tex * 0.80 * (0.9 + 0.2 * D.Noise(P * 0.4).w) * (0.86 + 0.28 * D.Noise(P * 0.031).w);
	OutRough = 0.86;
	if (K >= 32)                                            // 닳은 자국: 바퀴 자리, 덧씌운 자리, 금. 칠한 선(밝은 화소)도 같이 닳는다
	{
		float L2 = max((float)((K - 32) & 15), 1.0);
		float x = frac(UV.x * L2);                          // 차로 안의 자리
		float Wheel = exp(-pow((abs(x - 0.5) - 0.26) * 9.0, 2.0));
		float n1 = D.Noise(float3(UV.x * L2 * 1.5, UV.y * 0.05, 4.0)).w;
		float n2 = D.Noise(P * 3.1).w;
		float Lum = dot(Col, float3(0.33, 0.34, 0.33));
		float Worn = saturate(n2 * 2.2 - 1.05) * saturate(Lum * 6.0 - 0.6) * saturate(1.5 - Px * 3.0);
		Col = lerp(Col, float3(0.055, 0.056, 0.058), Worn * 0.75);
		Col *= 1.0 - 0.17 * Wheel * (0.5 + n1);
		OutRough -= 0.12 * Wheel;
		float2 c = float2(UV.x * L2, UV.y / 9.0), id = floor(c), q = frac(c);
		float h = D.Hash(float3(id, 21.0)), len = 0.2 + 0.6 * D.Hash(float3(id, 22.0));
		float2 aw = max(abs(dUx), abs(dUy)) * float2(L2, 1.0 / 9.0);
		float2 In = smoothstep(0.08 - aw, 0.08 + aw, q) * (1.0 - smoothstep(float2(0.92, 0.1 + len) - aw, float2(0.92, 0.1 + len) + aw, q));
		Col *= 1.0 - 0.24 * In.x * In.y * step(0.90, h);
		float v = UV.y / 23.0, vi = floor(v);                // 가로 금. 메운 자리라 검고, 23 m 마다 있거나 없다
		float s = abs(v - vi - 0.15 - 0.7 * D.Hash(float3(vi, 8.0, 3.0))) * 23.0 + 0.5 * (n1 - 0.5) + 0.12 * (n2 - 0.5);
		Col *= 1.0 - 0.45 * (1.0 - smoothstep(0.015, 0.025 + Px, abs(s))) * step(0.5, D.Hash(float3(vi, 5.0, 3.0))) * saturate(1.5 - Px * 10.0);
	}
	OutMetal = 0.0;
}
return Col;
)HLSL");
