#pragma once

#include "CoreMinimal.h"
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
