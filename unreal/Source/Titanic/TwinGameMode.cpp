#include "TwinGameMode.h"

#include "Engine/Engine.h"
#include "HAL/IConsoleManager.h"
#include "Titanic.h"
#include "TwinFactory.h"
#include "TwinHUD.h"
#include "TwinPawn.h"

namespace
{
// 엔진의 메모리 정리(가비지 컬렉션)는 0.1초쯤 멈춘다. 화면이 멈춰 있을 때 해 두면 보이지 않는다.
// 재생 중에는 gc.TimeBetweenPurgingPendingKillObjects (DefaultEngine.ini) 가 지났을 때만 한다.
TAutoConsoleVariable<float> CVarGCPaused(TEXT("Titanic.GCPaused"), 60.0f, TEXT("재생이 멈췄을 때 메모리를 정리하는 가장 짧은 간격(초). 0 이면 하지 않는다"));

constexpr double GCSettle = 0.5;                          // 멈추고 이만큼 뒤에. 누른 단추와 열린 창이 먼저 그려지게 한다
}

ATwinGameMode::ATwinGameMode()
{
	DefaultPawnClass = ATwinPawn::StaticClass();
	PlayerControllerClass = ATwinPlayerController::StaticClass();
	HUDClass = ATwinHUD::StaticClass();
	PrimaryActorTick.bCanEverTick = true;
}

void ATwinGameMode::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	const double Now = FPlatformTime::Seconds();
	const ATwinFactory* Factory = ATwinFactory::Find(GetWorld());
	if (!Factory || !Factory->bPaused)
	{
		PausedAt = 0.0;
		bCleaned = false;
		return;
	}
	PausedAt = PausedAt > 0.0 ? PausedAt : Now;
	const float Every = CVarGCPaused.GetValueOnGameThread();
	if (GEngine && Every > 0.0f && !bCleaned && Now - PausedAt >= GCSettle && Now - CleanedAt >= Every)
	{
		bCleaned = true;                                    // 한 번 멈출 때 한 번
		CleanedAt = Now;
		GEngine->ForceGarbageCollection(false);
		UE_LOG(LogTitanic, Log, TEXT("재생이 멈춘 동안 메모리를 정리한다"));
	}
}
