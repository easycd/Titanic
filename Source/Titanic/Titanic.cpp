#include "Titanic.h"

#include "Engine/World.h"
#include "HAL/IConsoleManager.h"
#include "Modules/ModuleManager.h"
#include "TwinFactory.h"

IMPLEMENT_PRIMARY_GAME_MODULE(FDefaultGameModuleImpl, Titanic, "Titanic");

DEFINE_LOG_CATEGORY(LogTitanic);

namespace
{
void WithFactory(UWorld* World, TFunctionRef<void(ATwinFactory&)> Fn)
{
	if (ATwinFactory* Factory = ATwinFactory::Find(World))
	{
		Fn(*Factory);
	}
	else
	{
		UE_LOG(LogTitanic, Warning, TEXT("레벨에 TwinFactory 액터가 없습니다."));
	}
}

FAutoConsoleCommandWithWorldAndArgs GCmdEvacuate(
	TEXT("Titanic.Evacuate"), TEXT("라인을 멈추고 작업자를 비상구로 대피시킨다."),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>&, UWorld* World)
	{
		WithFactory(World, [](ATwinFactory& F) { F.StartEvacuation(); });
	}));

FAutoConsoleCommandWithWorldAndArgs GCmdResume(
	TEXT("Titanic.Resume"), TEXT("대피를 끝내고 라인을 다시 돌린다."),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>&, UWorld* World)
	{
		WithFactory(World, [](ATwinFactory& F) { F.EndEvacuation(); });
	}));

FAutoConsoleCommandWithWorldAndArgs GCmdTimeScale(
	TEXT("Titanic.TimeScale"), TEXT("시뮬레이션 배속. 예: Titanic.TimeScale 10"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		if (Args.Num() > 0)
		{
			const float Scale = FMath::Clamp(FCString::Atof(*Args[0]), 0.0f, 120.0f);
			WithFactory(World, [Scale](ATwinFactory& F) { F.TimeScale = Scale; });
		}
	}));

FAutoConsoleCommandWithWorldAndArgs GCmdTime(
	TEXT("Titanic.Time"), TEXT("시뮬레이션 시각(초)을 옮긴다. 예: Titanic.Time 600"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		if (Args.Num() > 0)
		{
			const double Seconds = FCString::Atod(*Args[0]);
			WithFactory(World, [Seconds](ATwinFactory& F) { F.SetSimTime(Seconds); });
		}
	}));

FAutoConsoleCommandWithWorldAndArgs GCmdVerify(
	TEXT("Titanic.Verify"), TEXT("엔진 안의 충돌체 위치가 배치 데이터와 같은지 대조한다. 플레이 중에 실행한다."),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>&, UWorld* World)
	{
		WithFactory(World, [](ATwinFactory& F) { F.Verify(); });
	}));

FAutoConsoleCommandWithWorldAndArgs GCmdPause(
	TEXT("Titanic.Pause"), TEXT("시뮬레이션을 멈추거나 다시 돌린다."),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>&, UWorld* World)
	{
		WithFactory(World, [](ATwinFactory& F) { F.bPaused = !F.bPaused; });
	}));
}
