// Titanic.Tour: 정해 둔 시점을 돌며 스크린샷을 찍고 프레임 시간을 로그에 남긴다. 마지막에 Titanic.Verify 를 돌린다.
//   Titanic.Tour [시점당 초] [quit]     결과는 Saved/Screenshots/Tour/
#include "Containers/Ticker.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "DynamicRHI.h"
#include "Misc/Paths.h"
#include "RenderTimer.h"
#include "Titanic.h"
#include "TwinData.h"
#include "TwinFactory.h"
#include "UnrealClient.h"

namespace
{
struct FTourView
{
	const TCHAR* Name;
	FVector Eye, Target;                                   // 공장 좌표 (m)
	double Time;                                           // 옮길 시각 (초). 음수면 그대로 둔다
	float TimeScale;
	bool bEvacuate;
};

const FTourView TourViews[] = {
	{TEXT("01_overview"), {8.0, 30.0, 9.0}, {95.0, 62.0, 0.0}, 30.0, 1.0f, false},
	{TEXT("02_trim_door_robots"), {41.0, 36.5, 3.2}, {52.0, 43.5, 1.2}, 70.0, 1.0f, false},
	{TEXT("03_trim_glass"), {124.0, 37.0, 3.0}, {116.5, 43.5, 1.2}, 60.0, 1.0f, false},
	{TEXT("04_chassis_marriage"), {131.0, 54.5, 2.6}, {119.0, 61.5, 1.6}, 80.0, 1.0f, false},
	{TEXT("05_chassis_wheels"), {66.0, 55.5, 2.6}, {58.0, 61.5, 1.2}, 50.0, 1.0f, false},
	{TEXT("06_final_seats"), {44.0, 73.0, 3.0}, {52.0, 79.5, 1.2}, 60.0, 1.0f, false},
	{TEXT("07_final_doors"), {98.0, 73.5, 3.0}, {90.0, 79.5, 1.2}, 60.0, 1.0f, false},
	{TEXT("08_ok_line"), {150.0, 91.5, 3.5}, {110.0, 97.5, 1.0}, 30.0, 1.0f, false},
	{TEXT("09_worker_close"), {114.1, 96.2, 1.6}, {113.0, 94.3, 1.15}, 20.0, 1.0f, false},
	{TEXT("10_dock"), {150.0, 6.0, 9.5}, {90.0, 30.0, 2.0}, 30.0, 1.0f, false},
	{TEXT("11_outside"), {-60.0, -55.0, 28.0}, {110.0, 60.0, 5.0}, 30.0, 1.0f, false},
	{TEXT("12_aerial"), {-380.0, -620.0, 330.0}, {430.0, 110.0, 0.0}, 30.0, 1.0f, false},     // 강 건너 상공에서 본 EV 공장 전체
	{TEXT("13_riverside"), {230.0, -128.0, 9.0}, {330.0, 40.0, 9.0}, 30.0, 1.0f, false},      // 아산로 강변에서 본 1동
	{TEXT("14_estuary"), {600.0, -420.0, 160.0}, {4000.0, -1500.0, 0.0}, 30.0, 1.0f, false},  // 하류, 울산대교와 바다
	{TEXT("15_region"), {-1700.0, -2900.0, 1700.0}, {900.0, 300.0, 0.0}, 30.0, 1.0f, false},  // 시가지와 산, 하구까지
	{TEXT("16_plant_yard"), {610.0, -30.0, 4.0}, {650.0, 160.0, 12.0}, 30.0, 1.0f, false},    // 동 사이 구내 도로와 공중 통로
	{TEXT("17_export_pier"), {2900.0, -620.0, 170.0}, {3520.0, -160.0, 0.0}, 30.0, 1.0f, false},     // 선적부두와 야적장 전체
	{TEXT("18_carrier_a"), {3240.0, -136.0, 55.0}, {3142.0, -309.0, 10.0}, 30.0, 1.0f, false},      // 야적장 위에서 본 첫째 운반선
	{TEXT("19_carrier_b"), {3353.0, -180.0, 50.0}, {3406.0, -365.0, 10.0}, 30.0, 1.0f, false},      // 뱃머리 쪽에서 본 둘째 운반선
	{TEXT("20_stern_ramp"), {3284.0, -305.0, 4.5}, {3238.0, -324.0, 7.0}, 30.0, 1.0f, false},       // 안벽에 내린 선미 램프
	{TEXT("21_yard_slots"), {3372.0, -212.0, 16.0}, {3520.0, -120.0, 0.0}, 30.0, 1.0f, false},      // EV 공장용 빈 칸과 그 옆 띠
	{TEXT("22_evacuation_start"), {8.0, 30.0, 9.0}, {95.0, 62.0, 0.0}, 95.0, 4.0f, true},
	{TEXT("23_evacuation_exit"), {12.0, 70.0, 5.0}, {0.0, 79.0, 1.0}, -1.0, 4.0f, false},
	{TEXT("24_evacuation_end"), {-30.0, 60.0, 25.0}, {20.0, 79.0, 0.0}, -1.0, 30.0f, false},
};

struct FTour
{
	TWeakObjectPtr<UWorld> World;
	float Hold = 4.0f;
	bool bQuit = false;
	int32 Index = -1;
	float Elapsed = 0.0f, Measured = 0.0f, Worst = 0.0f;
	double Game = 0.0, Render = 0.0, Gpu = 0.0;            // 스레드별 누적 시간 (ms)
	double Evaluate = 0.0, Apply = 0.0;
	int32 Frames = 0;
	bool bShot = false;

	void Enter(ATwinFactory& Factory)
	{
		const FTourView& View = TourViews[Index];
		if (View.Time >= 0.0)
		{
			Factory.SetSimTime(View.Time);
		}
		Factory.TimeScale = View.TimeScale;
		if (View.bEvacuate)
		{
			Factory.StartEvacuation();
		}
		if (APlayerController* Player = World->GetFirstPlayerController())
		{
			const FVector Eye = TwinData::ToPoint(View.Eye.X, View.Eye.Y, View.Eye.Z);
			const FVector Target = TwinData::ToPoint(View.Target.X, View.Target.Y, View.Target.Z);
			if (APawn* Pawn = Player->GetPawnOrSpectator())
			{
				Pawn->SetActorLocation(Eye, false, nullptr, ETeleportType::TeleportPhysics);
			}
			Player->SetControlRotation((Target - Eye).Rotation());
		}
		Elapsed = Measured = Worst = 0.0f;
		Game = Render = Gpu = Evaluate = Apply = 0.0;
		Frames = 0;
		bShot = false;
	}

	bool Tick(float DeltaTime)
	{
		ATwinFactory* Factory = ATwinFactory::Find(World.Get());
		if (!Factory)
		{
			return false;
		}
		if (Index < 0)
		{
			Index = 0;
			Enter(*Factory);
			return true;
		}
		Elapsed += DeltaTime;
		if (Elapsed > Hold * 0.5f && !bShot)
		{
			Measured += DeltaTime;
			Worst = FMath::Max(Worst, DeltaTime);
			Game += FPlatformTime::ToMilliseconds(GGameThreadTime);
			Render += FPlatformTime::ToMilliseconds(GRenderThreadTime);
			Gpu += FPlatformTime::ToMilliseconds(RHIGetGPUFrameCycles());
			Evaluate += Factory->GetEvaluateMs();
			Apply += Factory->GetApplyMs();
			++Frames;
		}
		if (Elapsed >= Hold && !bShot)
		{
			const FTourView& View = TourViews[Index];
			const float Average = Frames > 0 ? Measured / Frames : 0.0f;
			const double Count = FMath::Max(Frames, 1);
			UE_LOG(LogTitanic, Display, TEXT("둘러보기 %s: 평균 %.1f ms (%.0f fps), 최대 %.1f ms, 게임 %.1f / 렌더 %.1f / GPU %.1f ms, 계산 %.1f / 이동 %.1f ms, 시각 %.1f s, 집결 %d / %d명"),
				View.Name, Average * 1000.0f, Average > 0.0f ? 1.0f / Average : 0.0f, Worst * 1000.0f, Game / Count, Render / Count, Gpu / Count, Evaluate / Count, Apply / Count,
				Factory->GetSimTime(), Factory->GetNumEvacuated(), Factory->GetNumWorkers());
			FScreenshotRequest::RequestScreenshot(
				FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("Screenshots"), TEXT("Tour"), FString(View.Name) + TEXT(".png")), false, false);
			bShot = true;
		}
		if (Elapsed < Hold + 0.5f)
		{
			return true;
		}
		if (++Index < UE_ARRAY_COUNT(TourViews))
		{
			Enter(*Factory);
			return true;
		}
		Factory->EndEvacuation();
		Factory->TimeScale = 1.0f;
		Factory->Verify();
		if (bQuit)
		{
			FPlatformMisc::RequestExit(false);
		}
		return false;
	}
};

FAutoConsoleCommandWithWorldAndArgs GCmdTour(
	TEXT("Titanic.Tour"), TEXT("시점을 돌며 스크린샷과 프레임 시간을 남긴다. 인자: [시점당 초] [quit]"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		TSharedRef<FTour> Tour = MakeShared<FTour>();
		Tour->World = World;
		for (const FString& Arg : Args)
		{
			if (Arg == TEXT("quit"))
			{
				Tour->bQuit = true;
			}
			else if (FCString::Atof(*Arg) > 0.0f)
			{
				Tour->Hold = FCString::Atof(*Arg);
			}
		}
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Tour](float DeltaTime) { return Tour->Tick(DeltaTime); }));
	}));
}
