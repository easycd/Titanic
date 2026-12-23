#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "TwinGameMode.generated.h"

UCLASS()
class TITANIC_API ATwinGameMode : public AGameModeBase
{
	GENERATED_BODY()

public:
	ATwinGameMode();

	virtual void Tick(float DeltaSeconds) override;

private:
	double PausedAt = 0.0, CleanedAt = 0.0;               // 재생이 멈춘 때, 마지막으로 정리한 때 (실제 시각)
	bool bCleaned = false;                                 // 이번에 멈춘 동안 정리했나
};
