#include "Titanic.h"

#include "Misc/Paths.h"

#include "Engine/World.h"
#include "Containers/Ticker.h"
#include "HAL/IConsoleManager.h"
#include "Misc/CoreMisc.h"
#include "Modules/ModuleManager.h"
#include "GameFramework/PlayerController.h"
#include "TwinDigitalView.h"
#include "TwinFactory.h"
#include "TwinPawn.h"

IMPLEMENT_PRIMARY_GAME_MODULE(FDefaultGameModuleImpl, Titanic, "Titanic");

DEFINE_LOG_CATEGORY(LogTitanic);

namespace
{
void WithFactory(UWorld* World, TFunctionRef<void(ATwinFactory&)> Fn)
{
	if (ATwinFactory* Factory = ATwinFactory::Find(World))
	{
		if (Factory->IsHeld())
		{
			UE_LOG(LogTitanic, Warning, TEXT("시각을 옮기는 중이라 받지 않았습니다."));
			return;
		}
		Fn(*Factory);
	}
	else
	{
		UE_LOG(LogTitanic, Warning, TEXT("레벨에 TwinFactory 액터가 없습니다."));
	}
}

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

// 차량 기록을 끝까지 흘려 보고 스스로 점검한다: 시각을 건너뛰어 차들이 야적장에 서게 한 뒤, 주차된 차 몇 대를 배에 싣고 내보낸다.
struct FVehicleLogTest
{
	TWeakObjectPtr<UWorld> World;
	double Advance = 4.0 * 3600.0;
	bool bQuit = false;
	int32 Step = 0;

	bool Tick(float)
	{
		ATwinFactory* Factory = ATwinFactory::Find(World.Get());
		if (!Factory || Factory->GetVehicleLog().Vehicles().empty())
		{
			return World.IsValid();                         // 공장이 준비될 때까지 기다린다
		}
		if (Factory->IsSimulation())
		{
			Factory->SetSimulation(false);                  // 실시간 모드에서 본다
		}
		if (Step++ == 0)
		{
			Factory->SetSimTime(Factory->GetSimTime() + Advance);
			return true;
		}
		if (Step < 4)
		{
			return true;                                    // 건너뛴 시각까지 기록이 따라오게 몇 프레임 둔다
		}
		const Twin::FVehicleLog& Log = Factory->GetVehicleLog();
		TArray<FString> Parked;
		for (const Twin::FVehicleRecord& Record : Log.Vehicles())
		{
			if (Record.State == Twin::EVehicleState::Parked && Parked.Num() < 10)
			{
				Parked.Add(UTF8_TO_TCHAR(Record.Vin.c_str()));
			}
		}
		int32 Loaded = 0;
		for (const FString& Vin : Parked)
		{
			Loaded += Factory->LoadVehicle(Vin, TEXT("S1")) ? 1 : 0;
		}
		int32 Counts[6] = {0, 0, 0, 0, 0, 0};
		for (const Twin::FVehicleRecord& Record : Log.Vehicles())
		{
			++Counts[static_cast<int32>(Record.State)];
		}
		std::string Report;
		const int32 Bad = Log.Check(Report);
		const bool bSaved = Factory->ExportVehicleLog(FString());
		UE_LOG(LogTitanic, Display, TEXT("차량 기록 점검: 차량 %d대 (라인 %d, 완성 %d, 이송 %d, 주차 %d, 선적 %d), 사건 %d건, 선적 시험 %d / %d대, 어긋남 %d건, 내보내기 %s"),
			static_cast<int32>(Log.Vehicles().size()), Counts[0], Counts[1], Counts[2], Counts[3], Counts[5], static_cast<int32>(Log.Events().size()),
			Loaded, Parked.Num(), Bad, bSaved ? TEXT("성공") : TEXT("실패"));
		if (Bad > 0)
		{
			UE_LOG(LogTitanic, Warning, TEXT("%s"), UTF8_TO_TCHAR(Report.c_str()));
		}
		if (bQuit)
		{
			FPlatformMisc::RequestExit(false);
		}
		return false;
	}
};

FAutoConsoleCommandWithWorldAndArgs GCmdVehicles(
	TEXT("Titanic.Vehicles"),
	TEXT("차량 기록. export [폴더] | status | park VIN 칸 | unpark VIN | load VIN 배 | test [초] [quit]"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		const FString Verb = Args.Num() > 0 ? Args[0].ToLower() : TEXT("status");
		if (Verb == TEXT("test"))
		{
			TSharedRef<FVehicleLogTest> Test = MakeShared<FVehicleLogTest>();
			Test->World = World;
			for (int32 I = 1; I < Args.Num(); ++I)
			{
				if (Args[I] == TEXT("quit"))
				{
					Test->bQuit = true;
				}
				else if (FCString::Atod(*Args[I]) > 0.0)
				{
					Test->Advance = FCString::Atod(*Args[I]);
				}
			}
			FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Test](float DeltaTime) { return Test->Tick(DeltaTime); }));
			return;
		}
		WithFactory(World, [&Args, &Verb](ATwinFactory& F)
		{
			bool bOk = true;
			if (Verb == TEXT("export"))
			{
				bOk = F.ExportVehicleLog(Args.Num() > 1 ? Args[1] : FString());
			}
			else if (Verb == TEXT("park") && Args.Num() > 2)
			{
				bOk = F.ParkVehicle(Args[1], Args[2]);
			}
			else if (Verb == TEXT("unpark") && Args.Num() > 1)
			{
				bOk = F.UnparkVehicle(Args[1]);
			}
			else if (Verb == TEXT("load") && Args.Num() > 2)
			{
				bOk = F.LoadVehicle(Args[1], Args[2]);
			}
			const Twin::FVehicleLog& Log = F.GetVehicleLog();
			int32 Parked = 0;
			for (const Twin::FYardSlot& Slot : Log.Slots())
			{
				Parked += Slot.Vehicle >= 0 ? 1 : 0;
			}
			UE_LOG(LogTitanic, Display, TEXT("차량 기록 %s: 차량 %d대, 사건 %d건, 주차 %d / %d칸"), bOk ? TEXT("") : TEXT("(요청 실패)"),
				static_cast<int32>(Log.Vehicles().size()), static_cast<int32>(Log.Events().size()), Parked, static_cast<int32>(Log.Slots().size()));
		});
	}));

FAutoConsoleCommandWithWorldAndArgs GCmdDigital(
	TEXT("Titanic.Digital"), TEXT("디지털 보기 (파란 선). on | off | hold 0.5 (바뀌는 도중에 멈춤), 인자가 없으면 바꾼다."),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		const FString Verb = Args.Num() > 0 ? Args[0].ToLower() : FString();
		WithFactory(World, [&Verb, &Args](ATwinFactory& F)
		{
			if (Verb == TEXT("hold"))
			{
				if (FTwinDigitalView* View = F.GetDigitalView())
				{
					View->Hold(Args.Num() > 1 ? FCString::Atof(*Args[1]) : 0.5f);
				}
				return;
			}
			F.SetDigitalView(Verb == TEXT("on") || Verb == TEXT("1") ? true : Verb == TEXT("off") || Verb == TEXT("0") ? false : !F.IsDigitalView());
		});
	}));

FAutoConsoleCommandWithWorldAndArgs GCmdLoad(
	TEXT("Titanic.Load"), TEXT("야적장에 세워 둔 차를 수출 지역 순서대로 운반선에 싣기 시작한다."),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		WithFactory(World, [](ATwinFactory& F)
		{
			F.StartShipLoading();
		});
	}));

FAutoConsoleCommandWithWorldAndArgs GCmdTakt(
	TEXT("Titanic.Takt"), TEXT("생산 속도. 인자: 차 한 대가 나오는 간격 (초, 60~240). 인자가 없으면 지금 값을 보여 준다."),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		const double Seconds = Args.Num() > 0 ? FCString::Atod(*Args[0]) : 0.0;
		WithFactory(World, [Seconds](ATwinFactory& F)
		{
			if (Seconds > 0.0)
			{
				F.SetProductionTakt(Seconds);
			}
			else
			{
				UE_LOG(LogTitanic, Display, TEXT("생산 속도: %.0f 초에 한 대 (시간당 %.0f대)"), F.GetTakt(), 3600.0 / F.GetTakt());
			}
		});
	}));

FAutoConsoleCommandWithWorldAndArgs GCmdSim(
	TEXT("Titanic.Sim"), TEXT("시뮬레이션 모드. on | off | status. 켜면 Content/Data/sim 의 생산계획서와 배치 결과를 읽는다."),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		const FString Verb = Args.Num() > 0 ? Args[0].ToLower() : TEXT("status");
		WithFactory(World, [&Verb](ATwinFactory& F)
		{
			if (Verb == TEXT("on") || Verb == TEXT("1"))
			{
				F.SetSimulation(true);
			}
			else if (Verb == TEXT("off") || Verb == TEXT("0"))
			{
				F.SetSimulation(false);
			}
			else
			{
				UE_LOG(LogTitanic, Display, TEXT("%s"), *F.GetSimulationStatus());
			}
		});
	}));

FAutoConsoleCommandWithWorldAndArgs GCmdYard(
	TEXT("Titanic.Yard"), TEXT("야적장 물류가 서로, 또 고정물과 겹치지 않는지 본다. 인자: [앞으로 볼 초, 기본 900] [지난 때부터 볼 초]"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		const double Seconds = Args.Num() > 0 && FCString::Atod(*Args[0]) > 0.0 ? FCString::Atod(*Args[0]) : 900.0;
		const double Back = Args.Num() > 1 ? FCString::Atod(*Args[1]) : 0.0;
		WithFactory(World, [Seconds, Back](ATwinFactory& F) { F.CheckYard(Seconds, Back); });
	}));

FAutoConsoleCommandWithWorldAndArgs GCmdRobots(
	TEXT("Titanic.Robots"), TEXT("로봇 배분. <인계 구역 B|C> <주차 조 수, 음수면 기본 규칙> [재배치 전용 조 수=0] | off"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		WithFactory(World, [&Args](ATwinFactory& F)
		{
			if (Args.Num() >= 2)
			{
				F.SetRobotSplit(Args[0].ToUpper(), FCString::Atoi(*Args[1]), Args.Num() > 2 ? FCString::Atoi(*Args[2]) : 0);
			}
			else
			{
				F.ClearRobotSplit();
				UE_LOG(LogTitanic, Display, TEXT("로봇 배분을 기본 규칙으로 돌렸습니다."));
			}
		});
	}));

FAutoConsoleCommandWithWorldAndArgs GCmdShips(
	TEXT("Titanic.Ships"), TEXT("운항 계획의 배마다 선적 시작·출항 시각과 선적 줄에 넣은 대수, 실린 대수, 마지막으로 실린 시각을 알린다"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		WithFactory(World, [](ATwinFactory& F)
		{
			const std::vector<Twin::FSailing>& Ships = F.GetSailingPlan().Ships();
			for (int32 I = 0; I < static_cast<int32>(Ships.size()); ++I)
			{
				int32 Queued = 0, Loaded = 0;
				double Last = -1.0;
				F.ShipProgress(I, Queued, Loaded, Last);
				UE_LOG(LogTitanic, Display, TEXT("배 %s: 선적 시작 %.0f s, 출항 %.0f s, 적재 %d대, 줄에 넣음 %d대, 실림 %d대, 마지막 %.0f s (지금 %.0f s)"),
					UTF8_TO_TCHAR(Ships[static_cast<size_t>(I)].Ship.c_str()), F.ShipLoadStart(I), Ships[static_cast<size_t>(I)].Departure,
					Ships[static_cast<size_t>(I)].Capacity, Queued, Loaded, Last, F.GetSimTime());
			}
			const Twin::FYardFlow& Flow = F.GetYardFlow();
			if (Flow.IsReady())
			{
				UE_LOG(LogTitanic, Display, TEXT("갑판 자리 %d (모든 배·층), 갑판을 비운 횟수 %d, 선적 일정 %d대, 옮겨 세움 %d회, 선적 줄 %d대"),
					Flow.NumDeckSlots(), Flow.NumVoyages(), Flow.NumLoads(), Flow.NumRehandles(), Flow.NumQueued());
			}
		});
	}));

FAutoConsoleCommandWithWorldAndArgs GCmdStartState(
	TEXT("Titanic.StartState"), TEXT("시작 상태 파일 (api.md 의 yard 모양 JSON) 을 정하고 처음부터 다시 시작한다. 인자: 경로 (상대 경로는 Content/Data 기준, Saved/ 로 시작하면 Saved 기준) | off. 인자가 없으면 지금 파일을 알린다"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		WithFactory(World, [&Args](ATwinFactory& F)
		{
			if (Args.Num() > 0)
			{
				FString Path = FString::Join(Args, TEXT(" "));
				if (Path.StartsWith(TEXT("Saved/")))
				{
					Path = FPaths::Combine(FPaths::ProjectSavedDir(), Path.Mid(6));
				}
				F.SetStartState(Path);
				F.Restart();
			}
			UE_LOG(LogTitanic, Display, TEXT("시작 상태: %s (세워 둔 차 %d대)"), F.GetStartStatePath().IsEmpty() ? TEXT("없음") : *F.GetStartStatePath(), F.GetPreloaded());
		});
	}));

FAutoConsoleCommandWithWorldAndArgs GCmdDeck(
	TEXT("Titanic.Deck"), TEXT("운반선의 층마다 그 수의 자리만 남기고 이미 실려 있는 것으로 채운다. 선적 전에 쓴다. 인자: 남길 자리 수 (기본 2)"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		const int32 Keep = Args.Num() > 0 ? FCString::Atoi(*Args[0]) : 2;
		WithFactory(World, [Keep](ATwinFactory& F) { F.FillShipDecks(Keep); });
	}));

FAutoConsoleCommandWithWorldAndArgs GCmdFollow(
	TEXT("Titanic.Follow"), TEXT("그 VIN 의 차를 따라간다 (화면에서 차를 누른 것과 같다). VIN 을 비우면 그만둔다."),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		APlayerController* Player = World ? World->GetFirstPlayerController() : nullptr;
		ATwinPawn* Pawn = Player ? Cast<ATwinPawn>(Player->GetPawnOrSpectator()) : nullptr;
		const ATwinFactory* Factory = ATwinFactory::Find(World);
		int64 Sequence = 0;
		if (!Pawn || !Factory)
		{
			return;
		}
		if (Args.IsEmpty())
		{
			Pawn->StopFollowing();
		}
		else if (Factory->FindVehicle(Args[0], 0, Sequence))
		{
			Pawn->Follow(Sequence);
		}
		else
		{
			UE_LOG(LogTitanic, Warning, TEXT("VIN %s 인 차가 없습니다."), *Args[0]);
		}
	}));

FAutoConsoleCommandWithWorldAndArgs GCmdCamera(
	TEXT("Titanic.Camera"), TEXT("카메라. factory | door | yard | pier 로 이동, at <x y z 보는점x y z> 로 아무 자리(공장 좌표 m), speed <m/s> 로 속도."),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		APlayerController* Player = World ? World->GetFirstPlayerController() : nullptr;
		ATwinPawn* Pawn = Player ? Cast<ATwinPawn>(Player->GetPawnOrSpectator()) : nullptr;
		if (!Pawn || Args.IsEmpty())
		{
			return;
		}
		const FString Verb = Args[0].ToLower();
		if (Verb == TEXT("speed") && Args.Num() > 1)
		{
			Pawn->SetCameraSpeed(FCString::Atof(*Args[1]));
		}
		else if (Verb == TEXT("at") && Args.Num() > 6)
		{
			Pawn->LookFrom(FCString::Atod(*Args[1]), FCString::Atod(*Args[2]), FCString::Atod(*Args[3]),
				FCString::Atod(*Args[4]), FCString::Atod(*Args[5]), FCString::Atod(*Args[6]));
		}
		else
		{
			Pawn->GoToPlace(Verb == TEXT("door") ? ETwinPlace::LineOff : Verb == TEXT("yard") ? ETwinPlace::Yard
				: Verb == TEXT("pier") ? ETwinPlace::Pier : ETwinPlace::Factory);
		}
	}));

FAutoConsoleCommandWithWorldAndArgs GCmdPause(
	TEXT("Titanic.Pause"), TEXT("시뮬레이션을 멈추거나 다시 돌린다."),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>&, UWorld* World)
	{
		WithFactory(World, [](ATwinFactory& F) { F.bPaused = !F.bPaused; });
	}));
}
