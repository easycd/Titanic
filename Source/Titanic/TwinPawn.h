#pragma once

#include "CoreMinimal.h"
#include "GameFramework/SpectatorPawn.h"
#include "TwinPawn.generated.h"

// 화면 버튼과 숫자 키로 바로 가는 곳
UENUM(BlueprintType)
enum class ETwinPlace : uint8
{
	Factory,                                               // 공장 내부
	LineOff,                                               // 완성차 출구
	Yard,                                                  // 야적장 입구 인계 구역
	Pier,                                                  // 선적부두
};

// 공장 안팎을 날아다니며 둘러보는 카메라.
// WASD 이동, 마우스 버튼을 누른 채 끌면 시점, 휠과 [ ] 로 카메라 속도, 1~4 로 장소 이동, E 대피/복귀, G 디지털 보기, P 일시정지, - = 배속.
UCLASS()
class TITANIC_API ATwinPawn : public ASpectatorPawn
{
	GENERATED_BODY()

public:
	ATwinPawn();

	virtual void SetupPlayerInputComponent(UInputComponent* PlayerInputComponent) override;

	UFUNCTION(BlueprintCallable, Category = "Twin")
	void GoToPlace(ETwinPlace Place);

	// 카메라가 나는 속도 (m/s). 2 에서 400 사이로 맞춘다.
	UFUNCTION(BlueprintCallable, Category = "Twin")
	void SetCameraSpeed(float MetersPerSecond);

	UFUNCTION(BlueprintPure, Category = "Twin")
	float GetCameraSpeed() const;

private:
	void ToggleEvacuation();
	void ToggleDigital();
	void TogglePause();
	void Faster();
	void Slower();
	void SpeedUp();
	void SpeedDown();
	void GoFactory() { GoToPlace(ETwinPlace::Factory); }
	void GoLineOff() { GoToPlace(ETwinPlace::LineOff); }
	void GoYard() { GoToPlace(ETwinPlace::Yard); }
	void GoPier() { GoToPlace(ETwinPlace::Pier); }
};
