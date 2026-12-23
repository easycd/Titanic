#pragma once

#include "CoreMinimal.h"
#include "GameFramework/HUD.h"
#include "GameFramework/PlayerController.h"
#include "TwinFactory.h"
#include "TwinHUD.generated.h"

class STwinDashboard;
class SWidget;

// 화면에 그릴 차량 표시 하나 (화면 픽셀 위치)
struct FTwinDrawnLabel
{
	FVector2D Screen = FVector2D::ZeroVector;
	FString Vin, Region;
	float Alpha = 1.0f;
};

// 마우스 커서를 늘 보이게 두는 조종자. 화면 버튼을 누를 수 있고, 마우스 버튼을 누른 채 끌면 시점이 돈다.
UCLASS()
class TITANIC_API ATwinPlayerController : public APlayerController
{
	GENERATED_BODY()

public:
	ATwinPlayerController();

	virtual void BeginPlay() override;
};

// 화면 위의 것들: 대시보드 (Dashboard/) 와 차량 위의 VIN·수출 지역 표시.
UCLASS()
class TITANIC_API ATwinHUD : public AHUD
{
	GENERATED_BODY()

public:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void DrawHUD() override;

	// 차량 표시를 보여 주는 거리 (m) 와 한 화면에 그리는 최대 개수
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Twin")
	float LabelRange = 45.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Twin")
	int32 MaxLabels = 40;

	const TArray<FTwinDrawnLabel>& GetDrawnLabels() const { return Drawn; }
	STwinDashboard* GetDashboard() const { return Dashboard.Get(); }

private:

	TSharedPtr<STwinDashboard> Dashboard;
	TSharedPtr<SWidget> LabelLayer;
	TArray<FTwinDrawnLabel> Drawn;
	TArray<FTwinLabel> Labels;
	FVector SeenFrom = FVector::ZeroVector;                // 땅에 붙은 표시를 마지막으로 그린 카메라
	FRotator SeenToward = FRotator::ZeroRotator;
};
