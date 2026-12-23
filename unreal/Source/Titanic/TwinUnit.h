#pragma once

#include "CoreMinimal.h"
#include "Components/StaticMeshComponent.h"
#include "GameFramework/Actor.h"
#include "TwinUnit.generated.h"

class UStaticMesh;
class UStaticMeshComponent;

UENUM(BlueprintType)
enum class ETwinUnitKind : uint8
{
	Vehicle,
	Carrier,
	Robot,
	Staged,
	Worker,
};

// 움직이는 부품 하나. 충돌체는 프레임마다 옮기지 않고 몇 프레임에 나눠 따라오게 한다.
// 충돌체를 옮기는 비용이 크고, 쓰이는 때(차를 누를 때, 점검)는 드물어서 그때는 SyncAll 로 먼저 맞춘다.
UCLASS()
class TITANIC_API UTwinPart : public UStaticMeshComponent
{
	GENERATED_BODY()

public:
	static void SyncAll();                                 // 밀린 충돌체를 모두 제자리로
	static void SyncSome();                                // 밀린 순서대로 일부만 (프레임마다 부른다). Titanic.BodyEvery 가 0 이면 하지 않는다

protected:
	virtual void OnUpdateTransform(EUpdateTransformFlags UpdateTransformFlags, ETeleportType Teleport = ETeleportType::None) override;

private:
	void Sync();

	bool bStale = false;
};

// 같이 움직이는 묶음 하나. 차량 한 대, 캐리어 한 대, 로봇 한 대, 작업자 한 명이 각각 액터가 된다.
UCLASS(NotPlaceable)
class TITANIC_API ATwinUnit : public AActor
{
	GENERATED_BODY()

public:
	ATwinUnit();

	UStaticMeshComponent* AddPart(const FString& PartName, UStaticMesh* Mesh);

	// 배치 데이터의 이름. 예: vehicle#3, robot:T02-R1, worker:W-T01-1
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Twin")
	FString UnitId;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Twin")
	ETwinUnitKind Kind = ETwinUnitKind::Carrier;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Twin")
	TObjectPtr<USceneComponent> Root;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Twin")
	TArray<TObjectPtr<UStaticMeshComponent>> Parts;
};
