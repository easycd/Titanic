// 최적화 전후를 같은 조건으로 재는 명령.
//   Titanic.Bench <이름> [시점 이름의 일부, 여러 개는 + 로] [quit]   시점마다 6초를 두고 10초를 잰다. 결과는 Saved/Bench/<이름>/
//   Titanic.Frames <이름> <장소> <시각> <배속> [장 수] [회전 도/초] [디지털] [quit]   시간을 1/30초로 고정하고 이어지는 화면을 그대로 남긴다. 결과는 Saved/Screenshots/Frames/<이름>/
//   Titanic.AA <이름> [방식 이름의 일부 | @목록 파일] [quit]   안티에일리어싱 방식마다 멈춘 화면, 카메라를 돌리는 화면, 프레임 시간을 남긴다. 결과는 Saved/AA/<이름>/
//   Titanic.Shadow <hall|yard|parked|world> <0|1|auto|static> [반지름 m]   한 묶음(또는 그보다 작은 것만)의 그림자를 끄고 켜거나 그림자 저장 방식을 바꾼다 (비용이 어디서 나오는지 볼 때)
//   Titanic.Cull <묶음> <배수>                    반지름의 몇 배보다 멀면 그리지 않는다 (0 이면 늘 그린다)
//   Titanic.Hide <이름의 일부|묶음> <1|0>         감추거나 다시 보인다
//   Titanic.Geo                                  메시마다 삼각형 수와 놓인 수를 곱해 큰 것부터 적는다
//   Titanic.Shots <목록 파일> [quit]   한 줄에 "이름|기다릴 초|명령|명령". 명령을 실행하고 기다린 뒤 한 장씩 남긴다. 결과는 Saved/Screenshots/Shots/
#include "Components/InstancedStaticMeshComponent.h"
#include "Containers/Ticker.h"
#include "DynamicRHI.h"
#include "Engine/Engine.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "Misc/App.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "ProfilingDebugging/CsvProfiler.h"
#include "RenderTimer.h"
#include "Titanic.h"
#include "TwinDigitalView.h"
#include "TwinFactory.h"
#include "TwinPawn.h"
#include "TwinUnit.h"
#include "UObject/UObjectIterator.h"
#include "UnrealClient.h"

#if !UE_BUILD_SHIPPING

namespace TwinBenchDetail
{
struct FScenario
{
	const TCHAR* Name;
	const TCHAR* Place;
	double Time;                                           // 시뮬레이션 시각 (초)
	float TimeScale;
	bool bDigital = false;
	bool bFollow = false;                                  // 움직이는 차를 따라간다
	FVector Eye = FVector::ZeroVector, Target = FVector::ZeroVector;   // Place 가 at 일 때 보는 자리 (공장 좌표 m)
};

const double Early = 3600.0, Busy = 90000.0;               // 야적장이 비어 갈 때와 차가 많이 쌓였을 때

const FScenario Scenarios[] = {
	{TEXT("factory_x1"), TEXT("factory"), Early, 1.0f},
	{TEXT("factory_x60"), TEXT("factory"), Early, 60.0f},
	{TEXT("factory_digital"), TEXT("factory"), Early, 1.0f, true},
	{TEXT("door_x1"), TEXT("door"), Early, 1.0f},
	{TEXT("yard_x1"), TEXT("yard"), Early, 1.0f},
	{TEXT("yard_x60"), TEXT("yard"), Early, 60.0f},
	{TEXT("follow_x1"), TEXT("yard"), Early, 1.0f, false, true},
	{TEXT("yard_busy_x1"), TEXT("yard"), Busy, 1.0f},
	{TEXT("yard_busy_x16"), TEXT("yard"), Busy, 16.0f},
	{TEXT("yard_busy_x60"), TEXT("yard"), Busy, 60.0f},
	{TEXT("yard_busy_digital"), TEXT("yard"), Busy, 1.0f, true},
	{TEXT("pier_busy_x1"), TEXT("pier"), Busy, 1.0f},
	{TEXT("pier_busy_x60"), TEXT("pier"), Busy, 60.0f},
	// 공장 바깥. 화면 버튼 없이 찍는다. Titanic.Bench <이름> ext_ 로 이것만 돌린다
	{TEXT("ext_ev_air"), TEXT("at"), Early, 1.0f, false, false, {330.0, -330.0, 140.0}, {470.0, 120.0, 0.0}},
	{TEXT("ext_ev_front"), TEXT("at"), Early, 1.0f, false, false, {395.0, -62.0, 4.0}, {520.0, 0.0, 9.0}},
	{TEXT("ext_ev_wall"), TEXT("at"), Early, 1.0f, false, false, {300.0, -22.0, 2.0}, {345.0, 0.0, 5.0}},
	{TEXT("ext_ev_corner"), TEXT("at"), Early, 1.0f, false, false, {640.0, -70.0, 14.0}, {560.0, 60.0, 6.0}},
	{TEXT("ext_ev_east"), TEXT("at"), Early, 1.0f, false, false, {655.0, -55.0, 6.0}, {740.0, 30.0, 10.0}},
	{TEXT("ext_main_air"), TEXT("at"), Early, 1.0f, false, false, {1500.0, -420.0, 170.0}, {1900.0, 150.0, 0.0}},
	{TEXT("ext_f1_gate"), TEXT("at"), Early, 1.0f, false, false, {1592.0, 222.0, 5.0}, {1625.0, 330.0, 9.0}},
	{TEXT("ext_f3_street"), TEXT("at"), Early, 1.0f, false, false, {1600.0, -95.0, 5.0}, {1720.0, -30.0, 8.0}},
	{TEXT("ext_f4_street"), TEXT("at"), Early, 1.0f, false, false, {2120.0, -150.0, 9.0}, {2200.0, -20.0, 8.0}},
	{TEXT("ext_f5_air"), TEXT("at"), Early, 1.0f, false, false, {2400.0, -260.0, 70.0}, {2580.0, 80.0, 0.0}},
	{TEXT("ext_north"), TEXT("at"), Early, 1.0f, false, false, {1250.0, 900.0, 130.0}, {1450.0, 480.0, 0.0}},
	{TEXT("ext_road"), TEXT("at"), Early, 1.0f, false, false, {1880.0, -98.0, 2.2}, {2060.0, -100.0, 1.5}},
	{TEXT("ext_yard_edge"), TEXT("at"), Early, 1.0f, false, false, {2330.0, -190.0, 22.0}, {2500.0, -60.0, 5.0}},
	// 가까이에서 살펴보는 자리. 이름을 줄 때만 돈다: Titanic.Bench <이름> look_
	{TEXT("look_ev_west"), TEXT("at"), Early, 1.0f, false, false, {-62.0, 300.0, 16.0}, {0.0, 200.0, 4.0}},
	{TEXT("look_ev_pipe"), TEXT("at"), Early, 1.0f, false, false, {650.0, 110.0, 3.0}, {645.0, 240.0, 7.0}},
	{TEXT("look_ev_yard"), TEXT("at"), Early, 1.0f, false, false, {610.0, -20.0, 16.0}, {620.0, 120.0, 2.0}},
	{TEXT("look_ev_roof"), TEXT("at"), Early, 1.0f, false, false, {160.0, -60.0, 45.0}, {420.0, 110.0, 15.0}},
	{TEXT("look_f1_west"), TEXT("at"), Early, 1.0f, false, false, {985.0, 240.0, 6.0}, {1120.0, 330.0, 8.0}},
	{TEXT("look_f1_roof"), TEXT("at"), Early, 1.0f, false, false, {1330.0, 520.0, 48.0}, {1600.0, 560.0, 18.0}},
	{TEXT("look_f2_wall"), TEXT("at"), Early, 1.0f, false, false, {1615.0, 240.0, 4.0}, {1720.0, 262.0, 8.0}},
	{TEXT("look_f2_roof"), TEXT("at"), Early, 1.0f, false, false, {1900.0, 200.0, 60.0}, {1780.0, 420.0, 15.0}},
	{TEXT("look_f3_wall"), TEXT("at"), Early, 1.0f, false, false, {1640.0, -62.0, 3.0}, {1760.0, -38.0, 7.0}},
	{TEXT("look_f3_exit"), TEXT("at"), Early, 1.0f, false, false, {1662.0, -62.0, 3.0}, {1684.0, -36.0, 3.0}},
	{TEXT("look_f4_wall"), TEXT("at"), Early, 1.0f, false, false, {2125.0, -60.0, 4.0}, {2230.0, -20.0, 8.0}},
	{TEXT("look_f4_roof"), TEXT("at"), Early, 1.0f, false, false, {2300.0, -60.0, 55.0}, {2240.0, 250.0, 15.0}},
	{TEXT("look_f5_wall"), TEXT("at"), Early, 1.0f, false, false, {2470.0, -85.0, 4.0}, {2540.0, -50.0, 8.0}},
	{TEXT("look_f5_east"), TEXT("at"), Early, 1.0f, false, false, {2625.0, -40.0, 8.0}, {2590.0, 200.0, 8.0}},
	{TEXT("look_yard"), TEXT("at"), Early, 1.0f, false, false, {3372.0, -212.0, 16.0}, {3520.0, -120.0, 0.0}},
	{TEXT("look_back"), TEXT("at"), Early, 1.0f, false, false, {2010.0, 640.0, 60.0}, {1850.0, 300.0, 5.0}},
	{TEXT("look_street"), TEXT("at"), Early, 1.0f, false, false, {1535.0, 30.0, 4.0}, {1560.0, 200.0, 6.0}},
};

ATwinPawn* PawnOf(UWorld* World)
{
	const APlayerController* Player = World ? World->GetFirstPlayerController() : nullptr;
	return Player ? Cast<ATwinPawn>(Player->GetPawnOrSpectator()) : nullptr;
}

bool Setup(UWorld* World, const FString& Place, double Time, float TimeScale, bool bDigital)
{
	ATwinFactory* Factory = ATwinFactory::Find(World);
	ATwinPawn* Pawn = PawnOf(World);
	if (!Factory || !Pawn || Factory->GetVehicleLog().Vehicles().empty())
	{
		return false;                                       // 공장이 준비될 때까지 기다린다
	}
	Factory->bPaused = false;
	Factory->TimeScale = TimeScale;
	if (Factory->GetSimTime() < Time)
	{
		Factory->SetSimTime(Time);
	}
	Pawn->GoToPlace(Place == TEXT("door") ? ETwinPlace::LineOff : Place == TEXT("yard") ? ETwinPlace::Yard
		: Place == TEXT("pier") ? ETwinPlace::Pier : ETwinPlace::Factory);
	if (FTwinDigitalView* Digital = Factory->GetDigitalView())
	{
		Digital->Set(bDigital, true);
	}
	return true;
}

struct FBench
{
	TWeakObjectPtr<UWorld> World;
	FString Label, Filter;
	bool bQuit = false, bStarted = false, bMeasuring = false, bWarm = false;
	int32 Index = 0;
	float Elapsed = 0.0f;
	double Evaluate = 0.0, Apply = 0.0, MaxTick = 0.0;
	TArray<float> Times;
	double Game = 0.0, Render = 0.0, Rhi = 0.0, Gpu = 0.0, Draws = 0.0, Prims = 0.0;
	FString Table = TEXT("scenario,sim_s,parked,fps,low1_fps,ms,max_ms,game_ms,render_ms,rhi_ms,gpu_ms,evaluate_ms,apply_ms,draws,prims\n");

	FString Folder() const { return FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("Bench"), Label)); }

	// 이름의 일부를 + 로 여러 개 적을 수 있다
	bool Wanted(const FString& Name) const
	{
		TArray<FString> Parts;
		Filter.ParseIntoArray(Parts, TEXT("+"));
		return Parts.IsEmpty() ? !Name.StartsWith(TEXT("look_")) : Parts.ContainsByPredicate([&Name](const FString& Part) { return Name.Contains(Part); });
	}

	bool Next()
	{
		while (Index < UE_ARRAY_COUNT(Scenarios) && !Wanted(Scenarios[Index].Name))
		{
			++Index;
		}
		if (Index < UE_ARRAY_COUNT(Scenarios))
		{
			return true;
		}
		FFileHelper::SaveStringToFile(Table, *FPaths::Combine(Folder(), TEXT("bench.csv")));
		UE_LOG(LogTitanic, Display, TEXT("[벤치] 끝: %s"), *Folder());
		if (bQuit)
		{
			FPlatformMisc::RequestExit(false);
		}
		return false;
	}

	bool Tick(float DeltaTime)
	{
		ATwinFactory* Factory = ATwinFactory::Find(World.Get());
		if (!World.IsValid())
		{
			return false;
		}
		if (!bStarted)
		{
			if (!Next())
			{
				return false;
			}
			const FScenario& S = Scenarios[Index];
			if (!Setup(World.Get(), S.Place, S.Time, S.TimeScale, S.bDigital))
			{
				return true;
			}
			if (!FCString::Strcmp(S.Place, TEXT("at")))
			{
				PawnOf(World.Get())->LookFrom(S.Eye.X, S.Eye.Y, S.Eye.Z, S.Target.X, S.Target.Y, S.Target.Z);
			}
			if (!bWarm)
			{
				for (const TCHAR* Name : {TEXT("r.ScreenPercentage.Default.Desktop.Mode"), TEXT("r.ScreenPercentage.Default"), TEXT("r.TSR.ThinGeometryDetection"), TEXT("r.VolumetricCloud.ViewRaySampleMaxCount"), TEXT("r.Lumen.ScreenProbeGather.DownsampleFactor"), TEXT("sg.GlobalIlluminationQuality")})
				{
					const IConsoleVariable* Var = IConsoleManager::Get().FindConsoleVariable(Name);
					UE_LOG(LogTitanic, Display, TEXT("[벤치] %s = %s"), Name, Var ? *Var->GetString() : TEXT("없음"));
				}
			}
			bStarted = true;
			bMeasuring = false;
			Elapsed = 0.0f;
			return true;
		}
		const FScenario& S = Scenarios[Index];
		Elapsed += bMeasuring ? DeltaTime : FMath::Min(DeltaTime, 0.1f);   // 시각을 건너뛰는 긴 프레임이 기다린 시간으로 세어져 멈칫이 측정에 섞이지 않게 한다
		if (!bMeasuring)
		{
			int64 Sequence = 0;
			ATwinPawn* Pawn = PawnOf(World.Get());
			if (S.bFollow && Pawn && !Pawn->IsFollowing() && Elapsed > 1.0f && Factory->FindVehicle(FString(), 2, Sequence))
			{
				Pawn->Follow(Sequence);
			}
			// 실행한 직후에는 셰이더와 텍스처가 올라오느라 느리므로 첫 시점은 더 기다린다
			if (Elapsed > (bWarm ? 6.0f : 40.0f))
			{
				bMeasuring = bWarm = true;
				Elapsed = 0.0f;
				Times.Reset();
				Game = Render = Rhi = Gpu = Draws = Prims = Evaluate = Apply = MaxTick = 0.0;
				FCsvProfiler::Get()->BeginCapture(-1, Folder(), FString(S.Name) + TEXT(".csv"));
			}
			return true;
		}
		Times.Add(DeltaTime);
		Game += FPlatformTime::ToMilliseconds(GGameThreadTime);
		Render += FPlatformTime::ToMilliseconds(GRenderThreadTime);
		Rhi += FPlatformTime::ToMilliseconds(GRHIThreadTime);
		Gpu += FPlatformTime::ToMilliseconds(RHIGetGPUFrameCycles());
		Draws += GNumDrawCallsRHI[0];
		Prims += GNumPrimitivesDrawnRHI[0];
		Evaluate += Factory->GetEvaluateMs();
		Apply += Factory->GetApplyMs();
		if (Elapsed < 10.0f)
		{
			return true;
		}
		FCsvProfiler::Get()->EndCapture();
		Times.Sort();
		const int32 N = Times.Num(), Slow = FMath::Max(1, N / 100);
		double Tail = 0.0;
		for (int32 I = N - Slow; I < N; ++I)
		{
			Tail += Times[I];
		}
		int32 Parked = 0;
		for (const Twin::FYardSlot& Slot : Factory->GetVehicleLog().Slots())
		{
			Parked += Slot.Vehicle >= 0 ? 1 : 0;
		}
		const FString Row = FString::Printf(TEXT("%s,%.0f,%d,%.1f,%.1f,%.2f,%.1f,%.2f,%.2f,%.2f,%.2f,%.2f,%.2f,%.0f,%.0f"), S.Name, Factory->GetSimTime(), Parked,
			N / Elapsed, Slow / Tail, Elapsed * 1000.0f / N, Times.Last() * 1000.0f, Game / N, Render / N, Rhi / N, Gpu / N, Evaluate / N, Apply / N, Draws / N, Prims / N);
		Table += Row + TEXT("\n");
		UE_LOG(LogTitanic, Display, TEXT("[벤치] %s"), *Row);
		FScreenshotRequest::RequestScreenshot(FPaths::Combine(Folder(), FString(S.Name) + TEXT(".png")), FCString::Strcmp(S.Place, TEXT("at")) != 0, false);
		++Index;
		bStarted = false;
		return true;
	}
};

struct FFrames
{
	TWeakObjectPtr<UWorld> World;
	FString Name, Place = TEXT("yard");
	double Time = Early;
	float TimeScale = 60.0f, Turn = 0.0f;
	int32 Count = 60, Frame = -90;                         // 앞의 90장은 화면이 가라앉게 버린다
	bool bDigital = false, bQuit = false, bStarted = false;

	bool Tick(float)
	{
		if (!World.IsValid())
		{
			return false;
		}
		if (!bStarted)
		{
			bStarted = Setup(World.Get(), Place, Time, TimeScale, bDigital);
			FApp::SetUseFixedTimeStep(bStarted);
			FApp::SetFixedDeltaTime(1.0 / 30.0);
			return true;
		}
		if (APlayerController* Player = Turn != 0.0f ? World->GetFirstPlayerController() : nullptr)
		{
			Player->SetControlRotation(Player->GetControlRotation() + FRotator(0.0, Turn / 30.0, 0.0));
		}
		if (++Frame < 0)
		{
			return true;
		}
		if (Frame < Count)
		{
			FScreenshotRequest::RequestScreenshot(FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("Screenshots"), TEXT("Frames"), Name, FString::Printf(TEXT("%03d.png"), Frame)), false, false);
			return true;
		}
		FApp::SetUseFixedTimeStep(false);
		UE_LOG(LogTitanic, Display, TEXT("[이어 찍기] 끝: %s"), *Name);
		if (bQuit)
		{
			FPlatformMisc::RequestExit(false);
		}
		return false;
	}
};

// 오래 돌리면서 메모리와 프레임 시간이 늘어나는지 30초마다 적는다. 배속과 시각은 건드리지 않는다
struct FSoak
{
	TWeakObjectPtr<UWorld> World;
	FString Name;
	float Minutes = 20.0f, Total = 0.0f, Elapsed = 0.0f;
	int32 Frames = 0, Over50 = 0;                          // Over50: 50 ms 를 넘긴 프레임
	double Game = 0.0, Gpu = 0.0, Evaluate = 0.0, Apply = 0.0, Longest = 0.0;
	bool bQuit = false;
	FString Table = TEXT("real_s,sim_s,scale,fps,longest_ms,game_ms,gpu_ms,evaluate_ms,apply_ms,physical_mb,virtual_mb,objects,vehicles,parked,over50\n");

	bool Tick(float DeltaTime)
	{
		ATwinFactory* Factory = ATwinFactory::Find(World.Get());
		if (!Factory)
		{
			return World.IsValid();
		}
		Total += DeltaTime;
		Elapsed += DeltaTime;
		++Frames;
		Game += FPlatformTime::ToMilliseconds(GGameThreadTime);
		Gpu += FPlatformTime::ToMilliseconds(RHIGetGPUFrameCycles());
		Evaluate += Factory->GetEvaluateMs();
		Apply += Factory->GetApplyMs();
		Longest = FMath::Max(Longest, DeltaTime * 1000.0);
		Over50 += DeltaTime > 0.05f ? 1 : 0;
		UE_CLOG(DeltaTime > 0.045f, LogTitanic, Display, TEXT("[오래] 긴 프레임 %.0f ms (%.0f초)"), DeltaTime * 1000.0f, Total);
		if (Elapsed < 30.0f)
		{
			return true;
		}
		int32 Parked = 0;
		for (const Twin::FYardSlot& Slot : Factory->GetVehicleLog().Slots())
		{
			Parked += Slot.Vehicle >= 0 ? 1 : 0;
		}
		const FPlatformMemoryStats Memory = FPlatformMemory::GetStats();
		const FString Row = FString::Printf(TEXT("%.0f,%.0f,%.0f,%.1f,%.0f,%.2f,%.2f,%.2f,%.2f,%.0f,%.0f,%d,%d,%d,%d"), Total, Factory->GetSimTime(), Factory->TimeScale, Frames / Elapsed, Longest,
			Game / Frames, Gpu / Frames, Evaluate / Frames, Apply / Frames, Memory.UsedPhysical / 1048576.0, Memory.UsedVirtual / 1048576.0,
			GUObjectArray.GetObjectArrayNumMinusAvailable(), static_cast<int32>(Factory->GetVehicleLog().Vehicles().size()), Parked, Over50);
		Table += Row + TEXT("\n");
		UE_LOG(LogTitanic, Display, TEXT("[오래] %s"), *Row);
		FFileHelper::SaveStringToFile(Table, *FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("Bench"), Name + TEXT(".csv")));
		Elapsed = 0.0f;
		Frames = Over50 = 0;
		Game = Gpu = Evaluate = Apply = Longest = 0.0;
		if (Total < Minutes * 60.0f)
		{
			return true;
		}
		if (bQuit)
		{
			FPlatformMisc::RequestExit(false);
		}
		return false;
	}
};

struct FAntiAliasing
{
	const TCHAR* Name;
	const TCHAR* Commands;
};

// 앞의 방식이 바꾼 값이 남지 않도록 모두 같은 변수를 적는다
#define TWIN_AA(Method, Percent, Thin, History) TEXT("r.AntiAliasingMethod " #Method "|r.ScreenPercentage " #Percent "|r.TSR.ThinGeometryDetection " #Thin "|r.TSR.History.ScreenPercentage " #History)
const FAntiAliasing AntiAliasings[] = {
	{TEXT("ref"), TWIN_AA(4, 200, 0, 200)},                // 견줄 기준: 가로세로 두 배로 그려 줄인 화면
	{TEXT("tsr73"), TWIN_AA(4, 0, 0, 200)},
	{TEXT("tsr73_thin"), TWIN_AA(4, 0, 1, 200)},
	{TEXT("tsr85_thin"), TWIN_AA(4, 85, 1, 200)},
	{TEXT("tsr100"), TWIN_AA(4, 100, 0, 200)},
	{TEXT("tsr100_thin"), TWIN_AA(4, 100, 1, 200)},
	{TEXT("tsr100_thin_h100"), TWIN_AA(4, 100, 1, 100)},
	{TEXT("taa73"), TWIN_AA(2, 0, 0, 200)},
	{TEXT("taa100"), TWIN_AA(2, 100, 0, 200)},
	{TEXT("fxaa100"), TWIN_AA(1, 100, 0, 200)},
	{TEXT("smaa100"), TWIN_AA(5, 100, 0, 200)},
	{TEXT("none100"), TWIN_AA(0, 100, 0, 200)},
};
#undef TWIN_AA

struct FAntiAliasingTest
{
	TWeakObjectPtr<UWorld> World;
	FString Label, Filter;
	TArray<FString> Sites = {TEXT("yard"), TEXT("pier"), TEXT("factory")};   // 목록 파일의 "sites|이름+이름" 으로 바꾼다. 벤치의 바깥 장면 이름도 쓴다
	TArray<TPair<FString, FString>> Methods;               // 이름, 콘솔 명령(| 로 나눈다)
	bool bQuit = false;
	int32 Place = 0, Index = -1, Stage = 0, Pan = 0;
	float Elapsed = 0.0f;
	double Gpu = 0.0;
	int32 Frames = 0;
	FRotator Start = FRotator::ZeroRotator;
	FString Table = TEXT("place,method,fps,ms,gpu_ms\n");

	FString Folder() const { return FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("AA"), Label)); }

	void Shot(const FString& Kind) const
	{
		FScreenshotRequest::RequestScreenshot(FPaths::Combine(Folder(), FString::Printf(TEXT("%s_%s_%s.png"), *Sites[Place], *Methods[Index].Key, *Kind)), false, false);
	}

	bool Tick(float DeltaTime)
	{
		ATwinFactory* Factory = ATwinFactory::Find(World.Get());
		APlayerController* Player = World.IsValid() ? World->GetFirstPlayerController() : nullptr;
		if (!World.IsValid())
		{
			return false;
		}
		Elapsed += DeltaTime;
		if (Stage == 0)                                     // 장소로 가서 화면이 가라앉으면 시간을 멈춘다
		{
			if (Index < 0 && Setup(World.Get(), Sites[Place], Busy, Filter.Contains(TEXT("live")) ? 16.0f : 1.0f, false))
			{
				for (const FScenario& S : Scenarios)
				{
					if (Sites[Place] == S.Name && !FCString::Strcmp(S.Place, TEXT("at")))
					{
						PawnOf(World.Get())->LookFrom(S.Eye.X, S.Eye.Y, S.Eye.Z, S.Target.X, S.Target.Y, S.Target.Z);
					}
				}
				Index = 0;
				Elapsed = 0.0f;
			}
			if (Index < 0 || Elapsed < 8.0f)
			{
				return true;
			}
			Factory->bPaused = !Filter.Contains(TEXT("live"));   // 목록 이름에 live 가 있으면 멈추지 않고 16배속으로 잰다 (움직이는 차의 그림자 비용이 드러난다)
			Start = Player->GetControlRotation();
			Stage = 1;
		}
		if (Stage == 1)
		{
			if (Index >= Methods.Num())
			{
				Index = -1;
				Stage = 0;
				if (++Place < Sites.Num())
				{
					return true;
				}
				FFileHelper::SaveStringToFile(Table, *FPaths::Combine(Folder(), TEXT("aa.csv")));
				UE_LOG(LogTitanic, Display, TEXT("[AA] 끝: %s"), *Folder());
				if (bQuit)
				{
					FPlatformMisc::RequestExit(false);
				}
				return false;
			}
			TArray<FString> Commands;
			Methods[Index].Value.ParseIntoArray(Commands, TEXT("|"));
			for (const FString& Command : Commands)
			{
				GEngine->Exec(World.Get(), *Command);
			}
			Player->SetControlRotation(Start);
			Stage = 2;
			Elapsed = 0.0f;
			return true;
		}
		if (Stage == 2)                                     // 3초 뒤부터 4초를 잰다
		{
			if (Elapsed < 3.0f)
			{
				Gpu = 0.0;
				Frames = 0;
				return true;
			}
			++Frames;
			Gpu += FPlatformTime::ToMilliseconds(RHIGetGPUFrameCycles());
			if (Elapsed < 7.0f)
			{
				return true;
			}
			const float Span = Elapsed - 3.0f;
			const FString Row = FString::Printf(TEXT("%s,%s,%.1f,%.2f,%.2f"), *Sites[Place], *Methods[Index].Key, Frames / Span, Span * 1000.0f / Frames, Gpu / Frames);
			Table += Row + TEXT("\n");
			UE_LOG(LogTitanic, Display, TEXT("[AA] %s"), *Row);
			Shot(TEXT("still"));
			Pan = 0;
			Stage = 3;
			FApp::SetUseFixedTimeStep(true);
			FApp::SetFixedDeltaTime(1.0 / 60.0);
			return true;
		}
		// 1초에 8도씩 돌리며 이어지는 여섯 장을 남긴다
		if (++Pan <= 40)
		{
			Player->SetControlRotation(Start + FRotator(0.0, Pan * 8.0 / 60.0, 0.0));
			if (Pan > 34)
			{
				Shot(FString::Printf(TEXT("pan%d"), Pan - 34));
			}
			return true;
		}
		FApp::SetUseFixedTimeStep(false);
		++Index;
		Stage = 1;
		return true;
	}
};

struct FShots
{
	TWeakObjectPtr<UWorld> World;
	TArray<FString> Lines;
	bool bQuit = false, bTaken = false;
	int32 Index = -1, Frames = 0, Hold = 0;
	float Elapsed = 0.0f, Wait = 0.0f, Span = 0.0f;
	double Gpu = 0.0;
	FString Name;

	bool Tick(float DeltaTime)
	{
		const ATwinFactory* Factory = ATwinFactory::Find(World.Get());
		if (!World.IsValid())
		{
			return false;
		}
		if (!Factory || !PawnOf(World.Get()) || Factory->GetVehicleLog().Vehicles().empty())
		{
			return true;                                    // 공장이 준비될 때까지 기다린다
		}
		Elapsed += DeltaTime;
		if (Index >= 0 && Elapsed > Wait * 0.6f)
		{
			++Frames;
			Span += DeltaTime;
			Gpu += FPlatformTime::ToMilliseconds(RHIGetGPUFrameCycles());
		}
		if (Elapsed < Wait || (Hold > 0 && --Hold > 0))
		{
			return true;
		}
		if (Index >= 0 && Hold == 0 && !bTaken)
		{
			bTaken = true;
			Hold = 4;                                       // 사진이 찍히기 전에 다음 명령을 실행하지 않는다
			UE_LOG(LogTitanic, Display, TEXT("[Shots] %s fps %.1f gpu %.2f ms"), *Name, Frames / FMath::Max(Span, 0.001f), Gpu / FMath::Max(Frames, 1));
			FScreenshotRequest::RequestScreenshot(FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("Screenshots/Shots") / (Name + TEXT(".png"))), false, false);
			return true;
		}
		bTaken = false;
		Elapsed = Span = 0.0f;
		Gpu = 0.0;
		Frames = 0;
		if (++Index >= Lines.Num())
		{
			if (bQuit)                                      // 마지막 사진이 저장된 뒤에 끝낸다
			{
				FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([](float) { FPlatformMisc::RequestExit(false); return false; }), 2.0f);
			}
			return false;
		}
		TArray<FString> Parts;
		Lines[Index].ParseIntoArray(Parts, TEXT("|"));
		Name = Parts.Num() > 0 ? Parts[0] : TEXT("end");
		Wait = Parts.Num() > 1 ? FCString::Atof(*Parts[1]) : 1.0f;
		for (int32 I = 2; I < Parts.Num(); ++I)
		{
			GEngine->Exec(World.Get(), *Parts[I]);
		}
		return true;
	}
};

FAutoConsoleCommandWithWorldAndArgs GCmdShots(
	TEXT("Titanic.Shots"), TEXT("목록 파일의 명령을 차례로 실행하며 화면을 남긴다. 인자: <파일> [quit]"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		TSharedRef<FShots> Shots = MakeShared<FShots>();
		Shots->World = World;
		Shots->bQuit = Args.Contains(TEXT("quit"));
		if (Args.IsEmpty() || !FFileHelper::LoadFileToStringArray(Shots->Lines, *Args[0]))
		{
			UE_LOG(LogTitanic, Warning, TEXT("Titanic.Shots: 목록 파일을 읽지 못했습니다"));
			return;
		}
		Shots->Lines.RemoveAll([](const FString& Line) { return !Line.Contains(TEXT("|")); });
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Shots](float DeltaTime) { return Shots->Tick(DeltaTime); }));
	}));

// 그림자 비용을 나눠 보는 묶음: hall 공장 안에서 움직이는 것, yard 밖에서 움직이는 것, parked 세워 둔 차, world 나머지(건물, 땅, 나무)
FString ShadowGroup(const UStaticMeshComponent& Part)
{
	const ATwinUnit* Unit = Cast<ATwinUnit>(Part.GetOwner());
	if (Part.IsA<UInstancedStaticMeshComponent>())
	{
		return Unit ? TEXT("parked") : TEXT("world");
	}
	if (!Unit)
	{
		return TEXT("world");
	}
	const FVector At = Part.Bounds.Origin / 100.0;
	return At.X > -5.0 && At.X < 185.0 && FMath::Abs(At.Y) < 113.0 ? TEXT("hall") : TEXT("yard");
}

FAutoConsoleCommandWithWorldAndArgs GCmdShadow(
	TEXT("Titanic.Shadow"), TEXT("한 묶음의 그림자를 바꾼다. 인자: <hall|yard|parked|world> <0|1|auto|static>"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		int32 Count = 0;
		for (TObjectIterator<UStaticMeshComponent> It; It && Args.Num() > 1; ++It)
		{
			if (It->GetWorld() != World || !It->IsRegistered() || ShadowGroup(**It) != Args[0] || (Args.Num() > 2 && It->Bounds.SphereRadius > FCString::Atof(*Args[2]) * 100.0f))
			{
				continue;
			}
			if (Args[1] == TEXT("static") || Args[1] == TEXT("auto"))
			{
				It->ShadowCacheInvalidationBehavior = Args[1] == TEXT("static") ? EShadowCacheInvalidationBehavior::Static : EShadowCacheInvalidationBehavior::Auto;
				It->MarkRenderStateDirty();
			}
			else
			{
				It->SetCastShadow(Args[1] != TEXT("0"));
			}
			++Count;
		}
		UE_LOG(LogTitanic, Display, TEXT("[그림자] %s: %d개"), *FString::Join(Args, TEXT(" ")), Count);
	}));

FAutoConsoleCommandWithWorldAndArgs GCmdCull(
	TEXT("Titanic.Cull"), TEXT("한 묶음을 반지름의 몇 배보다 멀면 그리지 않는다. 인자: <hall|yard|parked|world> <배수, 0 이면 늘 그린다>"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		int32 Count = 0;
		for (TObjectIterator<UStaticMeshComponent> It; It && Args.Num() > 1; ++It)
		{
			if (It->GetWorld() == World && It->IsRegistered() && ShadowGroup(**It) == Args[0])
			{
				It->SetCullDistance(It->Bounds.SphereRadius * FCString::Atof(*Args[1]));
				++Count;
			}
		}
		UE_LOG(LogTitanic, Display, TEXT("[거리] %s: %d개"), *FString::Join(Args, TEXT(" ")), Count);
	}));

FAutoConsoleCommandWithWorldAndArgs GCmdHide(
	TEXT("Titanic.Hide"), TEXT("메시 이름에 이 글자가 든 것을 감춘다. 인자: <이름의 일부> <1 감춤|0 보임>"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		int32 Count = 0;
		for (TObjectIterator<UStaticMeshComponent> It; It && Args.Num() > 1; ++It)
		{
			if (It->GetWorld() == World && It->IsRegistered() && It->GetStaticMesh() && (It->GetStaticMesh()->GetName().Contains(Args[0]) || ShadowGroup(**It) == Args[0]))
			{
				It->SetHiddenInGame(Args[1] == TEXT("1"));
				++Count;
			}
		}
		UE_LOG(LogTitanic, Display, TEXT("[감춤] %s: %d개"), *FString::Join(Args, TEXT(" ")), Count);
	}));

FAutoConsoleCommandWithWorldAndArgs GCmdGeo(
	TEXT("Titanic.Geo"), TEXT("메시마다 삼각형 수 x 놓인 수를 큰 것부터 적는다"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>&, UWorld* World)
	{
		struct FRow { int64 Triangles = 0; int64 Placed = 0; float Radius = 0.0f; FString Lods; };
		TMap<FString, FRow> Rows;
		for (TObjectIterator<UStaticMeshComponent> It; It; ++It)
		{
			const UStaticMesh* Mesh = It->GetWorld() == World && It->IsRegistered() ? It->GetStaticMesh() : nullptr;
			if (Mesh)
			{
				const UInstancedStaticMeshComponent* Many = Cast<UInstancedStaticMeshComponent>(*It);
				FRow& Row = Rows.FindOrAdd(ShadowGroup(**It) + TEXT(",") + Mesh->GetName());
				Row.Triangles = Mesh->GetNumTriangles(0);
				Row.Placed += Many ? Many->GetInstanceCount() : 1;
				Row.Radius = Mesh->GetBounds().SphereRadius / 100.0f;
				Row.Lods.Reset();
				for (int32 Lod = 1; Lod < Mesh->GetNumLODs(); ++Lod)
				{
					Row.Lods += FString::Printf(TEXT("/%d"), Mesh->GetNumTriangles(Lod));
				}
			}
		}
		Rows.ValueSort([](const FRow& A, const FRow& B) { return A.Triangles * A.Placed > B.Triangles * B.Placed; });
		int32 Left = 60;
		for (const TPair<FString, FRow>& Row : Rows)
		{
			if (Left-- > 0)
			{
				UE_LOG(LogTitanic, Display, TEXT("[메시] %s,%lld,%lld,%lld,%.1f,%s"), *Row.Key, Row.Value.Triangles, Row.Value.Placed, Row.Value.Triangles * Row.Value.Placed, Row.Value.Radius, *Row.Value.Lods);
			}
		}
	}));

FAutoConsoleCommandWithWorldAndArgs GCmdAntiAliasing(
	TEXT("Titanic.AA"), TEXT("안티에일리어싱 방식을 견준다. 인자: <이름> [방식 이름의 일부] [quit]"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		TSharedRef<FAntiAliasingTest> Test = MakeShared<FAntiAliasingTest>();
		Test->World = World;
		Test->bQuit = Args.Contains(TEXT("quit"));
		Test->Label = Args.Num() > 0 ? Args[0] : FString(TEXT("aa"));
		Test->Filter = Args.Num() > 1 && Args[1] != TEXT("quit") ? Args[1] : FString();
		TArray<FString> Lines;
		if (Test->Filter.StartsWith(TEXT("@")) && FFileHelper::LoadFileToStringArray(Lines, *Test->Filter.RightChop(1)))
		{
			// 한 줄에 하나씩 "이름|명령|명령". 첫 줄의 명령은 모든 줄 앞에 붙여 앞의 값을 되돌린다
			FString Reset;
			for (const FString& Line : Lines)
			{
				FString Name, Commands;
				if (Line.Split(TEXT("|"), &Name, &Commands))
				{
					if (Name == TEXT("sites"))
					{
						Commands.ParseIntoArray(Test->Sites, TEXT("+"));
						continue;
					}
					Reset = Reset.IsEmpty() ? Commands : Reset;
					Test->Methods.Emplace(Name, Reset + TEXT("|") + Commands);
				}
			}
		}
		else
		{
			for (const FAntiAliasing& Method : AntiAliasings)
			{
				if (FString(Method.Name).Contains(Test->Filter) || Test->Filter.IsEmpty())
				{
					Test->Methods.Emplace(Method.Name, Method.Commands);
				}
			}
		}
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Test](float DeltaTime) { return Test->Tick(DeltaTime); }));
	}));

FAutoConsoleCommandWithWorldAndArgs GCmdSoak(
	TEXT("Titanic.Soak"), TEXT("오래 돌리면서 메모리와 프레임 시간을 30초마다 적는다. Titanic.Soak <이름> <분> [quit]"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		TSharedRef<FSoak> Soak = MakeShared<FSoak>();
		Soak->World = World;
		Soak->Name = Args.Num() > 0 ? Args[0] : TEXT("soak");
		Soak->Minutes = Args.Num() > 1 ? FCString::Atof(*Args[1]) : 20.0f;
		Soak->bQuit = Args.Contains(TEXT("quit"));
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Soak](float Delta) { return Soak->Tick(Delta); }));
	}));

FAutoConsoleCommandWithWorldAndArgs GCmdBench(
	TEXT("Titanic.Bench"), TEXT("정해 둔 조건에서 프레임 시간을 잰다. 인자: <이름> [시점 이름의 일부] [quit]"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		TSharedRef<FBench> Bench = MakeShared<FBench>();
		Bench->World = World;
		Bench->bQuit = Args.Contains(TEXT("quit"));
		Bench->Label = Args.Num() > 0 ? Args[0] : FString(TEXT("bench"));
		Bench->Filter = Args.Num() > 1 && Args[1] != TEXT("quit") ? Args[1] : FString();
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Bench](float DeltaTime) { return Bench->Tick(DeltaTime); }));
	}));

FAutoConsoleCommandWithWorldAndArgs GCmdFrames(
	TEXT("Titanic.Frames"), TEXT("이어지는 화면을 남긴다. 인자: <이름> <장소> <시각> <배속> [장 수] [회전 도/초] [디지털 0|1] [quit]"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		if (Args.Num() < 4)
		{
			return;
		}
		TSharedRef<FFrames> Shots = MakeShared<FFrames>();
		Shots->World = World;
		Shots->Name = Args[0];
		Shots->Place = Args[1];
		Shots->Time = FCString::Atod(*Args[2]);
		Shots->TimeScale = FCString::Atof(*Args[3]);
		Shots->Count = Args.Num() > 4 && FCString::Atoi(*Args[4]) > 0 ? FCString::Atoi(*Args[4]) : 60;
		Shots->Turn = Args.Num() > 5 ? FCString::Atof(*Args[5]) : 0.0f;
		Shots->bDigital = Args.Num() > 6 && Args[6] == TEXT("1");
		Shots->bQuit = Args.Contains(TEXT("quit"));
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Shots](float DeltaTime) { return Shots->Tick(DeltaTime); }));
	}));
}

#endif
