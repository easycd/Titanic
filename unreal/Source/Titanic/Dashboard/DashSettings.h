// 대시보드 설정. Config/DefaultGame.ini 의 [/Script/Titanic.TwinDashboardSettings] 에서 바꾼다.
#pragma once

#include "CoreMinimal.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "UObject/Object.h"
#include "DashSettings.generated.h"

UCLASS(config = Game, defaultconfig)
class TITANIC_API UTwinDashboardSettings : public UObject
{
	GENERATED_BODY()

public:
	// 대응안을 계산하는 서버 (docs/dashboard/api.md)
	UPROPERTY(config, EditAnywhere, Category = "Server")
	FString ServerUrl = TEXT("http://localhost:8080");

	// 쓰는 서버 주소. 실행 인자 -ServerUrl=<주소> 가 있으면 설정보다 먼저다 (Shipping 빌드는 -ini: 인자를 받지 않는다)
	static FString Server()
	{
		FString Url;
		return FParse::Value(FCommandLine::Get(), TEXT("-ServerUrl="), Url) && !Url.IsEmpty() ? Url : GetDefault<UTwinDashboardSettings>()->ServerUrl;
	}

	// 서버에 닿지 않으면 가짜 응답으로 화면을 채운다. 꺼져 있으면 연결 실패로 보인다. 콘솔: Titanic.Dashboard fake on | off
	UPROPERTY(config, EditAnywhere, Category = "Server")
	bool bFakeWhenOffline = false;

	// 위쪽 줄에 보이는 시나리오
	UPROPERTY(config, EditAnywhere, Category = "Scenario")
	FString ScenarioId = TEXT("SC-01");

	UPROPERTY(config, EditAnywhere, Category = "Scenario")
	FString ScenarioName = TEXT("기본 운영");

	// 처음부터 시뮬레이션 모드(생산계획서와 시작 상태)로 시작한다. 콘솔: Titanic.Sim on | off
	UPROPERTY(config, EditAnywhere, Category = "Scenario")
	bool bSimulation = false;

	// 시작 상태 파일 (api.md 의 yard 모양 JSON). 상대 경로는 Content/Data 기준. 비어 있거나 파일이 없으면 빈 야적장으로 시작한다.
	// 콘솔: Titanic.StartState <경로 | off>
	UPROPERTY(config, EditAnywhere, Category = "Scenario")
	FString StartState;
};
