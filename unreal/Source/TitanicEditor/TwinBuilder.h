// 모델 임포트와 레벨 생성. 에디터 콘솔의 Titanic.Build 와 TitanicBuild 커맨드렛이 같이 쓴다.
#pragma once

#include "CoreMinimal.h"
#include "TwinScene.h"

class UMaterial;
class UMaterialInterface;
class UPackage;
class UStaticMesh;
class UWorld;
struct FTwinGlb;
struct FTwinGlbMaterial;

class FTwinBuilder
{
public:
	// bMeshes: SourceArt/Models 의 GLB 를 /Game/Meshes 로 임포트한다 (재질은 /Game/Materials)
	// bLevel:  /Game/Maps/Factory 에 건물과 고정 설비, 조명, TwinFactory 를 놓는다
	// Only:    비어 있지 않으면 이름에 이 글자가 들어간 GLB 만 임포트한다 (쉼표로 여러 개). 나머지 메시는 그대로 둔다
	bool Run(bool bMeshes, bool bLevel, const FString& Only = FString());

	// 별, 달, 새 등, 바닥 빛 지도와 그 재질 (SourceArt/Night). 다른 에셋은 건드리지 않는다 (TwinNight.cpp)
	bool BuildNight();

private:
	bool ImportMeshes(const FString& Only);
	bool BuildLevel();

	// bClip: 디지털 보기로 바뀌는 동안 경계선의 한쪽만 그리는 판 (이름 끝에 Clip)
	UMaterial* MasterMaterial(bool bTranslucent, bool bClip = false);
	UMaterial* PaintMaterial(bool bClip = false);
	class UTexture2D* RoadAtlas();
	void DigitalMaterials();
	UMaterialInterface* Material(const FTwinGlbMaterial& Source);
	UStaticMesh* ImportMesh(const FString& MeshName, const FTwinGlb& Glb, const Twin::FPartDef* Part);
	UStaticMesh* ImportLook(const FString& MeshName, const FTwinGlb& Glb, UMaterialInterface* Look);
	void PlaceStatics(UWorld* World);
	void PlaceTrees(UWorld* World);
	void PlaceEnvironment(UWorld* World);

	Twin::FScene Scene;
	TMap<FString, UMaterialInterface*> Materials;
	TArray<UPackage*> Touched;
};
