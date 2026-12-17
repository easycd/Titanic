// 야적장 물류를 화면에 그린다. 이송 중인 차, 주차 로봇, 셔틀, 운전 작업자는 액터로, 칸에 선 차와 갈 칸의 표시는 인스턴스로 놓는다.
#pragma once

#include "CoreMinimal.h"
#include "UObject/StrongObjectPtr.h"
#include "TwinScene.h"
#include "TwinYard.h"

class AActor;
class ATwinUnit;
class UHierarchicalInstancedStaticMeshComponent;
class UMaterialInstanceDynamic;
class UProceduralMeshComponent;
class UStaticMesh;
class UStaticMeshComponent;
class UWorld;

class FTwinYardView
{
public:
	struct FBody
	{
		TWeakObjectPtr<ATwinUnit> Unit;
		TArray<TWeakObjectPtr<UStaticMeshComponent>> Parts;
		Twin::FMat4 Root = Twin::FMat4::Identity();
		TArray<Twin::FMat4> Local;
		bool bVisible = true, bPlaced = false;
		int64 Sequence = MIN_int64;
		int32 Kind = 0;                                        // 차종 (Kinds 의 번호)
		FVector HalfSize = FVector::ZeroVector;                // 충돌 상자의 반 크기 (cm), 중심 높이는 HalfSize.Z
	};

	// 차종마다 다른 것: 모델, 충돌 상자, 축 사이 거리의 반
	struct FCarKind
	{
		FString Model;
		TWeakObjectPtr<UStaticMesh> Mesh;
		FVector HalfSize = FVector::ZeroVector;
		double AxleHalf = 0.0;
	};

	// 색과 차종은 차 순번으로 묻는다
	using FColorOf = TFunctionRef<FLinearColor(int64)>;
	using FKindOf = TFunctionRef<int32(int64)>;

	// Models 는 car_models.json. 거기 적힌 모델이 없는 차종은 GV90 모양으로 그린다
	bool Init(UWorld* World, AActor* Owner, const Twin::FScene& Scene, const Twin::FYardFlow& Flow, const Twin::JValue& Models,
		TFunctionRef<UStaticMesh*(const FString&)> FindMesh);
	void Update(const Twin::FScene& Scene, const Twin::FYardFlow& Flow, const Twin::FYardFrame& Frame, double Clock, FColorOf ColorOf, FKindOf KindOf);
	int32 KindOfModel(const FString& Model) const;         // 차종 이름으로 찾는 번호. 모르는 이름은 0 (GV90)
	void Destroy();

	// 지금 보이는 움직이는 것들 (검사용)
	void Bodies(TArray<const FBody*>& Out) const;
	int32 NumParked() const { return ParkedCount; }
	int32 NumMoving() const { return MovingCars; }

private:
	FBody Spawn(const FString& Id, int32 Asset, const Twin::FScene& Scene);
	void Place(FBody& Body, const Twin::FMat4& Root, const Twin::FMat4* Worlds, int32 Num, bool bVisible);
	void RebuildParked(const Twin::FYardFlow& Flow, double T, FColorOf ColorOf, FKindOf KindOf);
	void UpdateMarks(const Twin::FYardFlow& Flow, const Twin::FYardFrame& Frame);

	TWeakObjectPtr<UWorld> World;
	TWeakObjectPtr<AActor> Owner;
	TWeakObjectPtr<AActor> ParkedActor;
	TFunction<UStaticMesh*(const FString&)> MeshOf;
	int32 CarAsset = INDEX_NONE, RobotAsset = INDEX_NONE, ShuttleAsset = INDEX_NONE, WorkerAsset = INDEX_NONE;
	TArray<FBody> Cars, Robots, Shuttles, Drivers;
	TArray<FCarKind> Kinds;                                // 0 번은 GV90
	TMap<FString, int32> KindByModel;
	TMap<uint64, TWeakObjectPtr<UHierarchicalInstancedStaticMeshComponent>> ParkedByColor;       // 차종과 색이 같은 차끼리 한 묶음
	int32 ParkedStamp = -1, ParkedCount = 0, MovingCars = 0;
	TWeakObjectPtr<UStaticMesh> CarMesh;
	// 갈 칸의 표시. 차가 오는 중이면 빨간 차, 로봇이 들고 가는 중이면 초록 차와 거기까지의 유도선이다. 물체가 아니라서 충돌은 없다
	TWeakObjectPtr<AActor> MarkActor;
	TWeakObjectPtr<UHierarchicalInstancedStaticMeshComponent> Marks[2];      // 0 빨강, 1 초록
	TWeakObjectPtr<UProceduralMeshComponent> Guide;
	TStrongObjectPtr<UMaterialInstanceDynamic> MarkMaterial[2];
	TArray<int32> MarkSlots[2];
	bool bGuide = false;
};
