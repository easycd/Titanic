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
#include "TwinDigitalView.h"
#include "TwinFactory.h"
#include "TwinPawn.h"
#include "UnrealClient.h"

namespace
{
struct FTourView
{
	const TCHAR* Name;
	FVector Eye, Target;                                   // 공장 좌표 (m)
	double Time;                                           // 옮길 시각 (초). 음수면 그대로 둔다
	float TimeScale;
	bool bUI = false;                                      // 화면의 버튼까지 찍는다
	int32 Digital = 0;                                     // 1 이면 디지털 보기, 2 면 바뀌는 도중
	double Loading = 0.0;                                  // 양수면 선적을 시작하고 그만큼 지난 시각으로 간다 (초)
	int32 Keep = -1;                                       // 0 이상이면 선적 전에 운반선의 층마다 그만큼만 남기고 채운다
	int32 Follow = 0;                                      // 차를 눌러 따라가는 모습: 1 라인의 차, 2 움직이는 차, 3 세워 둔 차
};

const FTourView TourViews[] = {
	{TEXT("01_overview"), {8.0, 30.0, 9.0}, {95.0, 62.0, 0.0}, 30.0, 1.0f},
	{TEXT("02_trim_door_robots"), {41.0, 36.5, 3.2}, {52.0, 43.5, 1.2}, 70.0, 1.0f},
	{TEXT("03_trim_glass"), {124.0, 37.0, 3.0}, {116.5, 43.5, 1.2}, 60.0, 1.0f},
	{TEXT("04_chassis_marriage"), {131.0, 54.5, 2.6}, {119.0, 61.5, 1.6}, 80.0, 1.0f},
	{TEXT("05_chassis_wheels"), {66.0, 55.5, 2.6}, {58.0, 61.5, 1.2}, 50.0, 1.0f},
	{TEXT("06_final_seats"), {44.0, 73.0, 3.0}, {52.0, 79.5, 1.2}, 60.0, 1.0f},
	{TEXT("07_final_doors"), {98.0, 73.5, 3.0}, {90.0, 79.5, 1.2}, 60.0, 1.0f},
	{TEXT("08_ok_line"), {150.0, 91.5, 3.5}, {110.0, 97.5, 1.0}, 30.0, 1.0f},
	{TEXT("09_worker_close"), {114.1, 96.2, 1.6}, {113.0, 94.3, 1.15}, 20.0, 1.0f},
	{TEXT("10_dock"), {150.0, 6.0, 9.5}, {90.0, 30.0, 2.0}, 30.0, 1.0f},
	{TEXT("11_outside"), {-60.0, -55.0, 28.0}, {110.0, 60.0, 5.0}, 30.0, 1.0f},
	{TEXT("12_aerial"), {-380.0, -620.0, 330.0}, {430.0, 110.0, 0.0}, 30.0, 1.0f},     // 강 건너 상공에서 본 EV 공장 전체
	{TEXT("13_riverside"), {230.0, -128.0, 9.0}, {330.0, 40.0, 9.0}, 30.0, 1.0f},      // 아산로 강변에서 본 1동
	{TEXT("14_estuary"), {600.0, -420.0, 160.0}, {4000.0, -1500.0, 0.0}, 30.0, 1.0f},  // 하류, 울산대교와 바다
	{TEXT("15_region"), {-1700.0, -2900.0, 1700.0}, {900.0, 300.0, 0.0}, 30.0, 1.0f},  // 시가지와 산, 하구까지
	{TEXT("16_plant_yard"), {610.0, -30.0, 4.0}, {650.0, 160.0, 12.0}, 30.0, 1.0f},    // 동 사이 구내 도로와 공중 통로
	{TEXT("17_export_pier"), {2900.0, -620.0, 170.0}, {3520.0, -160.0, 0.0}, 30.0, 1.0f},     // 선적부두와 야적장 전체
	{TEXT("18_carrier_a"), {3240.0, -136.0, 55.0}, {3142.0, -309.0, 10.0}, 30.0, 1.0f},      // 야적장 위에서 본 첫째 운반선
	{TEXT("19_carrier_b"), {3353.0, -180.0, 50.0}, {3406.0, -365.0, 10.0}, 30.0, 1.0f},      // 뱃머리 쪽에서 본 둘째 운반선
	{TEXT("20_stern_ramp"), {3284.0, -305.0, 4.5}, {3238.0, -324.0, 7.0}, 30.0, 1.0f},       // 안벽에 내린 선미 램프
	{TEXT("21_ship_main_deck"), {3220.0, -326.0, 3.6}, {3122.0, -305.0, 3.4}, 30.0, 1.0f},   // 선미 문 안쪽 주갑판
	{TEXT("22_ship_car_deck"), {3200.0, -321.5, 8.4}, {3122.0, -305.0, 7.6}, 30.0, 1.0f},    // 위층 차량 갑판과 경사로
	{TEXT("23_yard_slots"), {3372.0, -212.0, 16.0}, {3520.0, -120.0, 0.0}, 30.0, 1.0f},      // EV 공장용 빈 칸과 그 옆 띠
	{TEXT("24_transfer_road"), {-70.0, 130.0, 22.0}, {-30.0, 20.0, 0.0}, 30.0, 1.0f},        // 완성차 출구에서 남쪽 구내 도로로 나가는 길
	{TEXT("25_transfer_road_east"), {1150.0, 60.0, 40.0}, {1300.0, -20.0, 0.0}, 30.0, 1.0f}, // 순환로에서 동쪽 구내 도로로 이은 곳
	{TEXT("26_line_off_drivers"), {-22.0, 86.0, 4.5}, {-8.0, 95.5, 1.0}, 30.0, 1.0f},         // 완성차 출구와 운전 작업자 대기 자리
	{TEXT("27_handover"), {3340.0, -162.0, 11.0}, {3362.0, -146.0, 0.0}, 30.0, 1.0f, true},        // 야적장 입구 인계 자리와 주차 로봇
	{TEXT("28_parking_robots"), {3371.0, -190.0, 7.0}, {3398.0, -170.0, 0.0}, 30.0, 1.0f},   // 통로를 따라 칸에 세우는 로봇
	{TEXT("29_shuttle_stop"), {3344.0, -122.0, 5.0}, {3353.0, -131.0, 1.0}, 30.0, 1.0f},     // 셔틀 정류장
	{TEXT("30_parked_labels"), {3376.0, -150.0, 5.0}, {3392.0, -160.0, 1.0}, 30.0, 1.0f, true},    // 세워 둔 차와 VIN 표시
	{TEXT("30_factory_exit"), {2185.0, -62.0, 9.0}, {2162.0, -38.0, 1.0}, 30.0, 1.0f},          // 4공장 완성차 출구와 구내 도로로 이은 길
	{TEXT("30_handover_riverside"), {2254.0, -150.0, 14.0}, {2284.0, -116.0, 0.0}, 30.0, 1.0f},  // 강변 야적 구역의 인계 자리
	{TEXT("30_slot_marks"), {3364.0, -176.0, 12.0}, {3400.0, -150.0, 0.0}, 30.0, 1.0f},         // 갈 칸의 빨간 표시, 초록 표시와 유도선
	{TEXT("31_screen_buttons"), {41.0, 36.5, 3.2}, {52.0, 43.5, 1.2}, 70.0, 1.0f, true},     // 화면 버튼과 차량 표시
	{TEXT("32_digital_factory"), {41.0, 36.5, 3.2}, {52.0, 43.5, 1.2}, 70.0, 1.0f, true, 1},  // 디지털 보기: 파란 선, 작업자 숨김
	{TEXT("33_digital_switching"), {8.0, 30.0, 9.0}, {95.0, 62.0, 0.0}, 30.0, 1.0f, false, 2},  // 왼쪽에서 오른쪽으로 바뀌는 도중
	{TEXT("33_digital_switching_outside"), {-60.0, -55.0, 28.0}, {110.0, 60.0, 5.0}, 30.0, 1.0f, false, 2},  // 공장 밖: 배경도 띠가 지나간 자리에서 사라진다
	{TEXT("34_digital_yard"), {3340.0, -95.0, 28.0}, {3420.0, -200.0, 0.0}, 30.0, 1.0f, true, 1},
	{TEXT("35_digital_road"), {-70.0, -40.0, 30.0}, {120.0, 40.0, 0.0}, 30.0, 1.0f, false, 1},  // 공장 밖: 완성차 도로만 선으로
	{TEXT("35_follow_line"), {8.0, 30.0, 9.0}, {95.0, 62.0, 0.0}, 30.0, 1.0f, true, 0, 0.0, -1, 1},              // 라인 위의 차를 누른 모습
	{TEXT("35_follow_parked"), {3340.0, -95.0, 28.0}, {3420.0, -200.0, 0.0}, 30.0, 1.0f, true, 0, 0.0, -1, 3},
	{TEXT("36_loading_road"), {3386.0, -216.0, 9.0}, {3367.0, -200.0, 0.0}, 30.0, 1.0f, true, 0, 300.0, 2},            // 로봇이 차를 든 채 선적 도로로 나간다
	{TEXT("37_loading_quay"), {3560.0, -292.0, 55.0}, {3495.0, -345.0, 0.0}, -1.0, 1.0f, true, 0, 420.0},          // 부두 야적장 통로를 지나 둘째 운반선 선미로
	{TEXT("38_loading_ramp"), {3549.0, -352.0, 4.5}, {3515.0, -369.0, 2.5}, -1.0, 1.0f, false, 0, 30.0},           // 안벽에서 선미 램프로 오르는 로봇
	{TEXT("39_loading_deck"), {3379.8, -363.4, 3.9}, {3353.6, -342.5, 2.3}, -1.0, 1.0f, false, 0, 600.0},          // 주갑판에 뱃머리 쪽부터 세운 차
	{TEXT("41_loading_inner_ramp"), {3458.5, -382.6, 3.7}, {3432.7, -383.9, 5.0}, -1.0, 1.0f, false, 0, 1500.0},      // 주갑판에서 위층으로 오르는 뱃전 경사로
	{TEXT("42_loading_upper_deck"), {3408.8, -376.1, 8.5}, {3391.6, -355.7, 7.5}, -1.0, 1.0f, false, 0, 3000.0},      // 위층의 가로 통로와 세운 차
	{TEXT("44_follow_carried"), {3386.0, -216.0, 12.0}, {3367.0, -200.0, 0.0}, -1.0, 1.0f, true, 0, 0.0, -1, 2},     // 선적 중에 로봇이 든 차를 따라간다
	{TEXT("43_loading_all_decks"), {3560.0, -292.0, 55.0}, {3495.0, -345.0, 0.0}, -1.0, 1.0f, true, 0, 9000.0},        // 모든 층에 다 실은 뒤
	{TEXT("40_digital_loading"), {3386.0, -216.0, 12.0}, {3367.0, -200.0, 0.0}, -1.0, 1.0f, false, 1, 20.0},       // 디지털 보기의 선적 도로와 대기 자리 테두리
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
	int32 PendingFollow = 0;
	double LoadStart = -1.0;

	void Enter(ATwinFactory& Factory)
	{
		const FTourView& View = TourViews[Index];
		if (View.Time >= 0.0)
		{
			Factory.SetSimTime(View.Time / Factory.GetRate());     // 시점의 시각은 배치 자료 기준이다
		}
		Factory.TimeScale = View.TimeScale;
		if (View.Loading > 0.0)
		{
			if (!Factory.IsShipLoading())
			{
				if (View.Keep >= 0)
				{
					Factory.FillShipDecks(View.Keep);
				}
				Factory.StartShipLoading();
				LoadStart = Factory.GetSimTime();
			}
			Factory.SetSimTime(Factory.GetSimTime() + View.Loading);
		}
		if (FTwinDigitalView* Digital = Factory.GetDigitalView())
		{
			Digital->Duration = FTwinDigitalView::DefaultDuration;
			Digital->Set(View.Digital == 1, true);
			if (View.Digital == 2)
			{
				Digital->Duration = Hold * 2.0f;                // 찍는 순간에 절반쯤 바뀌어 있다
				Digital->Set(true);
			}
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
			if (ATwinPawn* Pawn = Cast<ATwinPawn>(Player->GetPawnOrSpectator()))
			{
				Pawn->StopFollowing();
				PendingFollow = View.Follow;                        // 시각을 옮긴 뒤의 차들이 놓이고 나서 고른다
			}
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
			if (Factory->IsSimulation())
			{
				Factory->SetSimulation(false);             // 시점의 시각은 실시간 모드에 맞춘 값이다
			}
			Enter(*Factory);
			return true;
		}
		Elapsed += DeltaTime;
		if (PendingFollow > 0 && Elapsed > 0.5f)
		{
			APlayerController* Player = World->GetFirstPlayerController();
			ATwinPawn* Pawn = Player ? Cast<ATwinPawn>(Player->GetPawnOrSpectator()) : nullptr;
			int64 Sequence = 0;
			if (Pawn && Factory->FindVehicle(FString(), PendingFollow, Sequence))
			{
				Pawn->Follow(Sequence);
			}
			PendingFollow = 0;
		}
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
			UE_LOG(LogTitanic, Display, TEXT("둘러보기 %s: 평균 %.1f ms (%.0f fps), 최대 %.1f ms, 게임 %.1f / 렌더 %.1f / GPU %.1f ms, 계산 %.1f / 이동 %.1f ms, 시각 %.1f s"),
				View.Name, Average * 1000.0f, Average > 0.0f ? 1.0f / Average : 0.0f, Worst * 1000.0f, Game / Count, Render / Count, Gpu / Count, Evaluate / Count, Apply / Count,
				Factory->GetSimTime());
			if (View.Follow > 0)
			{
				// 화면 가운데와 구석을 눌렀을 때 고르는 차도 적어 둔다 (가운데는 따라가는 차나 그 앞의 차, 구석은 없어야 한다)
				APlayerController* Player = World->GetFirstPlayerController();
				const ATwinPawn* Pawn = Player ? Cast<ATwinPawn>(Player->GetPawnOrSpectator()) : nullptr;
				int32 SizeX = 0, SizeY = 0;
				if (Pawn)
				{
					Player->GetViewportSize(SizeX, SizeY);
					const FVector2D Spots[] = {FVector2D(SizeX * 0.5, SizeY * 0.62), FVector2D(SizeX * 0.5, SizeY * 0.05), FVector2D(SizeX * 0.97, SizeY * 0.97)};
					for (const FVector2D& Spot : Spots)
					{
						int64 Picked = 0;
						const bool bHit = Pawn->PickAt(Spot, Picked);
						UE_LOG(LogTitanic, Display, TEXT("누르기 (%.0f, %.0f): %s%s"), Spot.X, Spot.Y,
							bHit ? *Factory->DescribeVehicle(Picked).Left(22) : TEXT("차 없음"), bHit && Picked == Pawn->GetFollowSequence() ? TEXT("  (따라가는 차)") : TEXT(""));
					}
				}
			}
			FScreenshotRequest::RequestScreenshot(
				FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("Screenshots"), TEXT("Tour"), FString(View.Name) + TEXT(".png")), View.bUI, false);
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
		Factory->TimeScale = 1.0f;
		Factory->Verify();
		Factory->CheckYard(900.0, LoadStart >= 0.0 ? Factory->GetSimTime() - LoadStart : 0.0);        // 선적한 동안도 모두 본다
		if (bQuit)
		{
			FPlatformMisc::RequestExit(false);
		}
		return false;
	}
};

// 디지털 보기로 바뀌는 동안과 돌아오는 동안의 화면을 실제 속도로 몇 프레임마다 남긴다.
// 경계선의 잔상과 돌아온 직후의 밝기를 눈으로 확인하는 데 쓴다.
struct FSwitchShots
{
	TWeakObjectPtr<UWorld> World;
	float Elapsed = 0.0f, Since = 0.0f;
	int32 Stage = 0, Frame = 0, Shot = 0;
	bool bOutside = false, bQuit = false;

	void Save(const TCHAR* Name)
	{
		FScreenshotRequest::RequestScreenshot(
			FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("Screenshots"), TEXT("Switch"), FString::Printf(TEXT("%02d_%s.png"), Shot++, Name)), false, false);
	}

	bool Tick(float DeltaTime)
	{
		ATwinFactory* Factory = ATwinFactory::Find(World.Get());
		FTwinDigitalView* Digital = Factory ? Factory->GetDigitalView() : nullptr;
		APlayerController* Player = World.IsValid() ? World->GetFirstPlayerController() : nullptr;
		if (!Digital || !Player)
		{
			return false;
		}
		Elapsed += DeltaTime;
		Since += DeltaTime;
		++Frame;
		switch (Stage)
		{
		case 0:                                             // 자리를 잡고 노출이 가라앉기를 기다린다
		{
			const FVector Eye = bOutside ? TwinData::ToPoint(-60.0, -55.0, 28.0) : TwinData::ToPoint(8.0, 30.0, 9.0);
			const FVector Target = bOutside ? TwinData::ToPoint(110.0, 60.0, 5.0) : TwinData::ToPoint(95.0, 62.0, 0.0);
			if (APawn* Pawn = Player->GetPawnOrSpectator())
			{
				Pawn->SetActorLocation(Eye, false, nullptr, ETeleportType::TeleportPhysics);
			}
			Player->SetControlRotation((Target - Eye).Rotation());
			Digital->Set(false, true);
			Stage = 1;
			Elapsed = 0.0f;
			break;
		}
		case 1:
			if (Elapsed > 10.0f && Frame > 300)
			{
				Save(TEXT("before"));
				Digital->Set(true);
				Stage = 2;
				Frame = 0;
			}
			break;
		case 2:                                             // 켜지는 동안
			if (Frame % 4 == 0)
			{
				Save(TEXT("on"));
			}
			if (Digital->GetProgress() >= 1.0f)
			{
				Stage = 3;
				Elapsed = 0.0f;
			}
			break;
		case 3:                                             // 디지털 보기로 한동안 둔다
			if (Elapsed > 12.0f)
			{
				Save(TEXT("digital"));
				Digital->Set(false);
				Stage = 4;
				Frame = 0;
			}
			break;
		case 4:                                             // 꺼지는 동안
			if (Frame % 4 == 0)
			{
				Save(TEXT("off"));
			}
			if (Digital->GetProgress() <= 0.0f)
			{
				Stage = 5;
				Elapsed = Since = 0.0f;
				Frame = 0;
			}
			break;
		case 5:                                             // 돌아온 뒤 0.5초마다
			if (Frame == 1 || Since >= 0.5f)
			{
				Save(TEXT("after"));
				Since = 0.0f;
			}
			if (Elapsed > 4.0f)
			{
				if (bQuit)
				{
					FPlatformMisc::RequestExit(false);
				}
				return false;
			}
			break;
		default:
			break;
		}
		return true;
	}
};

FAutoConsoleCommandWithWorldAndArgs GCmdSwitch(
	TEXT("Titanic.Switch"), TEXT("디지털 보기로 바뀌는 동안의 화면을 프레임마다 남긴다. 인자: [outside] [quit]"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		TSharedRef<FSwitchShots> Shots = MakeShared<FSwitchShots>();
		Shots->World = World;
		Shots->bOutside = Args.Contains(TEXT("outside"));
		Shots->bQuit = Args.Contains(TEXT("quit"));
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Shots](float DeltaTime) { return Shots->Tick(DeltaTime); }));
	}));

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
