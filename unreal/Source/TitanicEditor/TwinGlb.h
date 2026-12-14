// SourceArt/Models 의 GLB 읽기. Tools/modeling/gltf.py 가 쓰는 형식만 다룬다:
// 메시 하나, 재질마다 프리미티브 하나, float32 위치/법선/UV(+선택 COLOR_0), uint32 인덱스.
#pragma once

#include "CoreMinimal.h"

struct FTwinGlbMaterial
{
	FString Name;
	FLinearColor Color = FLinearColor::Gray;               // 선형 색, A 는 불투명도
	float Metallic = 0.0f;
	float Roughness = 0.5f;
	float Emissive = 0.0f;                                 // 발광 세기 (색은 Color 를 따른다)
	int32 Detail = 0;                                      // 셰이더가 그리는 표면 무늬 번호 (0 은 없음)
	bool bTranslucent = false;
};

struct FTwinGlbPrimitive
{
	int32 Material = 0;
	TArray<FVector3f> Positions;                           // 언리얼 좌표 (cm)
	TArray<FVector3f> Normals;
	TArray<FVector2f> UVs;
	TArray<FVector3f> Tints;                               // 정점별 색 배율. 없으면 비어 있다
	TArray<uint32> Indices;                                // 언리얼 감기 방향
};

struct FTwinGlb
{
	TArray<FTwinGlbMaterial> Materials;
	TArray<FTwinGlbPrimitive> Primitives;
};

bool LoadTwinGlb(const FString& Path, FTwinGlb& Out, FString& OutError);
