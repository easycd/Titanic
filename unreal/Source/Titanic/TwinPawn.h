#pragma once

#include "CoreMinimal.h"
#include "GameFramework/SpectatorPawn.h"
#include "TwinPawn.generated.h"

// 공장 안을 날아다니며 둘러보는 카메라.
// WASD 이동, 마우스 시점, E 대피/복귀, P 일시정지, - = 배속 조절.
UCLASS()
class TITANIC_API ATwinPawn : public ASpectatorPawn
{
	GENERATED_BODY()

public:
	ATwinPawn();

	virtual void SetupPlayerInputComponent(UInputComponent* PlayerInputComponent) override;

private:
	void ToggleEvacuation();
	void TogglePause();
	void Faster();
	void Slower();
};
