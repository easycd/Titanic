// 대시보드 설정. Config/DefaultGame.ini 의 [/Script/Titanic.TwinDashboardSettings] 에서 바꾼다.
#pragma once

#include "CoreMinimal.h"
#include "UObject/Object.h"
#include "DashSettings.generated.h"

UCLASS(config = Game, defaultconfig)
class TITANIC_API UTwinDashboardSettings : public UObject
{
	GENERATED_BODY()

public:
	// 대응안을 계산하는 서버 (docs/dashboard/api.md). 닿지 않으면 가짜 응답으로 화면을 채운다
	UPROPERTY(config, EditAnywhere, Category = "Server")
	FString ServerUrl = TEXT("http://localhost:8080");

	// 위쪽 줄에 보이는 시나리오
	UPROPERTY(config, EditAnywhere, Category = "Scenario")
	FString ScenarioId = TEXT("SC-01");

	UPROPERTY(config, EditAnywhere, Category = "Scenario")
	FString ScenarioName = TEXT("기본 운영");
};
