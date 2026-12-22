#include "Dashboard/TwinDashboard.h"

#include "Containers/Ticker.h"
#include "Dashboard/DashCanvas.h"
#include "Dashboard/DashCompare.h"
#include "Dashboard/DashMap.h"
#include "Dashboard/DashModel.h"
#include "Dashboard/DashPanels.h"
#include "Dashboard/DashResult.h"
#include "Dashboard/DashSettings.h"
#include "Dashboard/DashTheme.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Titanic.h"
#include "TwinFactory.h"
#include "TwinHUD.h"
#include "TwinData.h"
#include "TwinPawn.h"
#include "UnrealClient.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SConstraintCanvas.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Text/STextBlock.h"

#include <initializer_list>

#define LOCTEXT_NAMESPACE "TwinDashboard"

using namespace Dash;

namespace
{
enum class EIcon : uint8 { Restart, Play, Pause, End };

TSharedRef<SWidget> Icon(EIcon Kind)
{
	return SNew(SDashCanvas)
		.Size(FVector2D(30.0, 28.0))
		.OnPaint([Kind](const FDashPainter& P)
		{
			const FLinearColor C = Ink();
			const FVector2f M(15.0f, 14.0f);
			switch (Kind)
			{
			case EIcon::Pause:
				P.Box(FVector2f(M.X - 5.0f, M.Y - 6.0f), FVector2f(3.5f, 12.0f), C);
				P.Box(FVector2f(M.X + 1.5f, M.Y - 6.0f), FVector2f(3.5f, 12.0f), C);
				break;
			case EIcon::Play:
				P.Poly({FVector2f(M.X - 4.0f, M.Y - 6.5f), FVector2f(M.X + 6.0f, M.Y), FVector2f(M.X - 4.0f, M.Y + 6.5f)}, C);
				break;
			case EIcon::Restart:
				P.Box(FVector2f(M.X - 6.0f, M.Y - 4.5f), FVector2f(1.5f, 9.0f), C);
				P.Poly({FVector2f(M.X + 0.5f, M.Y - 4.5f), FVector2f(M.X - 4.0f, M.Y), FVector2f(M.X + 0.5f, M.Y + 4.5f)}, C);
				P.Poly({FVector2f(M.X + 5.0f, M.Y - 4.5f), FVector2f(M.X + 0.5f, M.Y), FVector2f(M.X + 5.0f, M.Y + 4.5f)}, C);
				break;
			case EIcon::End:
				P.Poly({FVector2f(M.X - 5.0f, M.Y - 4.5f), FVector2f(M.X - 0.5f, M.Y), FVector2f(M.X - 5.0f, M.Y + 4.5f)}, C);
				P.Poly({FVector2f(M.X - 0.5f, M.Y - 4.5f), FVector2f(M.X + 4.0f, M.Y), FVector2f(M.X - 0.5f, M.Y + 4.5f)}, C);
				P.Box(FVector2f(M.X + 4.5f, M.Y - 4.5f), FVector2f(1.5f, 9.0f), C);
				break;
			}
		});
}

// 시각에 맞춰 고른 눈금 간격 (시간)
double TickHours(double Span)
{
	static const double Steps[] = {1.0, 2.0, 3.0, 4.0, 6.0, 8.0, 12.0, 24.0};
	for (const double Step : Steps)
	{
		if (Span / (Step * 3600.0) <= 9.0)
		{
			return Step;
		}
	}
	return 24.0;
}
}

void STwinDashboard::Construct(const FArguments&, ATwinHUD* InHud)
{
	Hud = InHud;
	Model = MakeShared<FDashModel>();
	Client = MakeShared<FDashClient>();
	Run = MakeShared<FDashRun>();
	SetVisibility(EVisibility::SelfHitTestInvisible);

	const TWeakPtr<STwinDashboard> Weak = SharedThis(this);
	const auto ModeIs = [Weak](std::initializer_list<EDashMode> Modes)
	{
		return TAttribute<EVisibility>::CreateLambda([Weak, List = TArray<EDashMode>(Modes)]()
		{
			const TSharedPtr<STwinDashboard> Self = Weak.Pin();
			return Self.IsValid() && List.Contains(Self->GetMode()) ? EVisibility::SelfHitTestInvisible : EVisibility::Collapsed;
		});
	};

	ChildSlot
	[
		SNew(SOverlay)
		.Visibility(EVisibility::SelfHitTestInvisible)
		+ SOverlay::Slot()[BuildEdges()]
		+ SOverlay::Slot()[BuildPlayPanels()]
		+ SOverlay::Slot()
		[
			SNew(SBox).Visibility(ModeIs({EDashMode::Map}))[DashMap::Build(Weak)]
		]
		+ SOverlay::Slot()
		[
			SNew(SBox).Visibility(ModeIs({EDashMode::Compare}))[DashCompare::Compare(Weak)]
		]
		+ SOverlay::Slot()
		[
			// 입력 창과 결과 요약이 떠 있는 동안 3D 를 어둡게
			SNew(SBorder)
			.BorderImage(WhiteBrush())
			.BorderBackgroundColor(Black(0.45f))
			.Visibility_Lambda([Weak]()
			{
				const TSharedPtr<STwinDashboard> Self = Weak.Pin();
				return Self.IsValid() && (Self->GetMode() == EDashMode::EventInput || Self->GetMode() == EDashMode::Summary) ? EVisibility::HitTestInvisible : EVisibility::Collapsed;
			})
		]
		+ SOverlay::Slot()
		[
			SNew(SBox).Visibility(ModeIs({EDashMode::EventInput}))[DashCompare::EventInput(Weak)]
		]
		+ SOverlay::Slot()
		[
			SNew(SBox).Visibility(ModeIs({EDashMode::Summary}))[DashResult::Build(Weak)]
		]
		+ SOverlay::Slot()
		[
			SNew(SConstraintCanvas)
			.Visibility(EVisibility::SelfHitTestInvisible)
			+ SConstraintCanvas::Slot().Alignment(FVector2D::ZeroVector).Anchors(FAnchors(0.0f, 0.0f, 1.0f, 0.0f)).Offset(FMargin(0.0f, 0.0f, 0.0f, 52.0f))
			[
				BuildTopBar()
			]
			// 상태 막대: 기본 화면에서는 가운데, 다른 화면에서는 가로 전체
			+ SConstraintCanvas::Slot().Alignment(FVector2D::ZeroVector).Anchors(FAnchors(0.0f, 0.0f)).Offset(FMargin(602.0f, 60.0f, 902.0f, 36.0f))
			[
				SNew(SBox).Visibility(ModeIs({EDashMode::Play}))[BuildStatusBar()]
			]
			+ SConstraintCanvas::Slot().Alignment(FVector2D::ZeroVector).Anchors(FAnchors(0.0f, 0.0f, 1.0f, 0.0f)).Offset(FMargin(14.0f, 60.0f, 14.0f, 36.0f))
			[
				SNew(SBox).Visibility(ModeIs({EDashMode::EventInput, EDashMode::Compare, EDashMode::Summary}))[BuildStatusBar()]
			]
		]
	];
}

void STwinDashboard::Tick(const FGeometry& Geometry, const double CurrentTime, const float DeltaTime)
{
	SCompoundWidget::Tick(Geometry, CurrentTime, DeltaTime);
	if (const ATwinHUD* Owner = Hud.Get())
	{
		Model->Refresh(Owner->GetWorld(), CurrentTime);
	}
	Client->Tick(FPlatformTime::Seconds());
	if (Mode == EDashMode::EventInput && CurrentTime - ImpactRead > 0.25)
	{
		ImpactRead = CurrentTime;
		if (const ATwinFactory* F = Factory())
		{
			Impact = FDashClient::Impact(*F, Draft);
		}
	}
	const FDashOrder& Order = Client->Get();
	if (Mode == EDashMode::Compare && PreviewLevel == INDEX_NONE && Order.Status == EDashOrder::Done)
	{
		PreviewLevel = Order.Recommended != INDEX_NONE ? Order.Recommended : 0;
	}

	// 적용한 대응안의 측정. 처음으로 돌아가면 (기록 번호가 바뀌면) 측정과 이벤트 목록을 버린다
	if (Run->bActive)
	{
		if (ATwinFactory* F = Factory())
		{
			if (F->GetRecordingStamp() != Run->Stamp)
			{
				ResetRun();
				Model->ClearEvents();
				if (Mode == EDashMode::Summary)
				{
					SetMode(EDashMode::Play);
				}
			}
			else if (DashResult::Tick(*F, *Run))
			{
				FinishRun(false);
			}
		}
	}
}

void STwinDashboard::ResetRun()
{
	Run = MakeShared<FDashRun>();                          // 보내는 중인 요청은 옛것을 붙잡고 끝난다
}

void STwinDashboard::FinishRun(bool bPartial)
{
	ATwinFactory* F = Factory();
	if (!F || !Run->bActive)
	{
		UE_LOG(LogTitanic, Warning, TEXT("적용한 대응안이 없어 결과를 잴 수 없습니다."));
		return;
	}
	if (!Run->bDone)
	{
		DashResult::Measure(*F, *Run);
		Run->bDone = true;
		Run->bPartial = bPartial;
	}
	F->ClearRobotSplit();                                   // 대응안의 로봇 배분은 측정이 끝날 때까지다
	if (Run->Save == EDashSave::None)
	{
		DashResult::Send(Run.ToSharedRef());
	}
	F->bPaused = true;
	SetMode(EDashMode::Summary);
	UE_LOG(LogTitanic, Display, TEXT("결과 요약: %s, 측정 %.0f ~ %.0f s%s"), LevelCode(Run->Level), Run->T0, Run->TEnd, Run->bPartial ? TEXT(" (중간 측정)") : TEXT(""));
}

bool STwinDashboard::ExportResult(FString* OutPath)
{
	FString Path;
	if (!Run->bDone || !DashResult::ExportCsv(*Run, Path))
	{
		UE_LOG(LogTitanic, Warning, TEXT("결과 CSV 를 쓰지 못했습니다."));
		return false;
	}
	UE_LOG(LogTitanic, Display, TEXT("결과 CSV 를 저장했습니다: %s"), *Path);
	if (OutPath)
	{
		*OutPath = Path;
	}
	return true;
}

void STwinDashboard::Rerun()
{
	ATwinFactory* F = Factory();
	if (!F || !Run->bActive)
	{
		return;
	}
	const double Base = Run->T0;
	ResetRun();
	Model->ClearEvents();
	F->SeekTo(Base);                                       // 처음부터 다시 쌓아 그 시각으로. 적용했던 이벤트는 사라진다
	F->bPaused = true;
	PreviewLevel = INDEX_NONE;
	SetMode(Client->Get().Status == EDashOrder::Done ? EDashMode::Compare : EDashMode::EventInput);
	UE_LOG(LogTitanic, Display, TEXT("다시 실행: %.0f s 로 돌아가 대응안 비교를 다시 엽니다."), F->GetSimTime());
}

void STwinDashboard::NewScenario()
{
	ResetRun();
	Model->ClearEvents();
	Client->Clear();
	PreviewLevel = INDEX_NONE;
	if (ATwinFactory* F = Factory())
	{
		F->Restart();
		F->bPaused = false;
	}
	SetMode(EDashMode::Play);
}

void STwinDashboard::Refresh()
{
	if (const ATwinHUD* Owner = Hud.Get())
	{
		Model->Refresh(Owner->GetWorld(), FPlatformTime::Seconds(), true);
	}
}

void STwinDashboard::SetMode(EDashMode InMode)
{
	Mode = InMode;
	if (Mode == EDashMode::Map && !Snap().Zones.IsValidIndex(MapZone))
	{
		// 카메라가 보는 구역, 없으면 가장 큰 주차장의 첫 구역
		const FDashSnapshot& S = Snap();
		MapZone = S.Zones.IsValidIndex(S.FocusZone) ? S.FocusZone : S.Zones.IndexOfByPredicate([](const FDashZone& Z) { return Z.Id == TEXT("B1"); });
	}
	SyncView();
}

void STwinDashboard::ToggleMap()
{
	SetMode(Mode == EDashMode::Map ? EDashMode::Play : EDashMode::Map);
}

void STwinDashboard::OpenMap(int32 Zone)
{
	if (Zone != MapZone)
	{
		MapSlot = INDEX_NONE;
	}
	MapZone = Zone;
	SetMode(EDashMode::Map);
}

void STwinDashboard::SelectSlot(int32 Slot)
{
	MapSlot = Slot;
	SyncView();
}

void STwinDashboard::SyncView()
{
	Model->SetView(Mode == EDashMode::Map ? MapZone : INDEX_NONE, MapSlot);
	Refresh();
}

bool STwinDashboard::FindVin(const FString& Tail)
{
	const FString Want = Tail.TrimStartAndEnd().ToUpper();
	if (Want.IsEmpty())
	{
		return false;
	}
	for (const TPair<int32, FDashCell>& Cell : Snap().View.Cells)
	{
		if (Cell.Value.Vin.EndsWith(Want))
		{
			SelectSlot(Cell.Key);
			if (RevealSlot)
			{
				RevealSlot(Cell.Key);
			}
			return true;
		}
	}
	return false;
}

void STwinDashboard::OpenEventInput(int32 Kind)
{
	EventKind = Kind;
	ATwinFactory* F = Factory();
	if (Mode != EDashMode::EventInput && Mode != EDashMode::Compare)
	{
		bWasPaused = F && F->bPaused;
	}
	if (F)
	{
		F->bPaused = true;                                 // 기준 시각에서 멈춘다
	}
	Draft.Kind = static_cast<EDashEvent>(FMath::Clamp(Kind, 0, 2));
	Draft.StartS = (F ? F->GetSimTime() : 0.0) + Draft.LeadS;
	if (Draft.Kind == EDashEvent::AmrFault && Draft.Amrs.IsEmpty() && !Snap().Robots.IsEmpty())
	{
		Draft.Amrs.Add(Snap().Robots[0].Id);
	}
	SetMode(EDashMode::EventInput);
}

void STwinDashboard::CancelEvent()
{
	if (ATwinFactory* F = Factory())
	{
		F->bPaused = bWasPaused;
	}
	Client->Clear();
	PreviewLevel = INDEX_NONE;
	SetMode(EDashMode::Play);
}

void STwinDashboard::RequestOrder()
{
	const ATwinFactory* F = Factory();
	if (!F)
	{
		return;
	}
	Draft.StartS = F->GetSimTime() + Draft.LeadS;
	PreviewLevel = INDEX_NONE;
	Client->Submit(*F, Draft);
	SetMode(EDashMode::Compare);
}

void STwinDashboard::EditEvent()
{
	OpenEventInput(static_cast<int32>(Draft.Kind));
}

void STwinDashboard::Preview(int32 Level)
{
	PreviewLevel = Level;
}

void STwinDashboard::Retry(int32 Level)
{
	Client->Retry(Level);
}

void STwinDashboard::Apply(int32 Level)
{
	const FDashOrder& Order = Client->Get();
	const FDashEventInput& E = Order.Event;
	FDashEvent Event;
	Event.Kind = E.Kind;
	Event.T = E.StartS;
	Event.End = E.Kind == EDashEvent::DeliveryDelay ? E.StartS + E.DelayS : E.DurationS < 0.0 ? -1.0 : E.StartS + E.DurationS;
	switch (E.Kind)
	{
	case EDashEvent::ZoneClosed:
		Event.Target = E.Amount >= 1.0f ? FString::Printf(TEXT("%s 구역 전체"), *E.Zone) : FString::Printf(TEXT("%s 구역 %d%%"), *E.Zone, FMath::RoundToInt32(E.Amount * 100.0f));
		break;
	case EDashEvent::AmrFault:
		Event.Target = E.Amrs.Num() > 1 ? FString::Printf(TEXT("%s 외 %d대"), *E.Amrs[0], E.Amrs.Num() - 1) : E.Amrs.Num() == 1 ? E.Amrs[0] : FString();
		break;
	default:
		Event.Target = FString::Printf(TEXT("%s %d대 · %s 지연"), *E.Factory, E.Count, *Duration(E.DelayS));
		Event.Count = E.Count;
		break;
	}
	Event.Target += FString::Printf(TEXT(" · %s 적용"), LevelName(Level));
	Model->AddEvent(Event);
	if (ATwinFactory* F = Factory())
	{
		DashResult::Begin(*F, Order, Level, *Run);
	}
	UE_LOG(LogTitanic, Display, TEXT("대응안 적용: %s (%s), 재배치 %d대, 칸 배정 %d대"), LevelName(Level), LevelCode(Level),
		Level >= 0 && Level < DashLevels ? Order.Jobs[Level].Moves.Num() : 0, Level >= 0 && Level < DashLevels ? Order.Jobs[Level].Assignments.Num() : 0);
	if (ATwinFactory* F = Factory())
	{
		F->bPaused = false;
	}
	PreviewLevel = INDEX_NONE;
	SetMode(EDashMode::Play);
}

bool STwinDashboard::SaveRequest(FString& Path, const FString& Name) const
{
	const ATwinFactory* F = Factory();
	if (!F)
	{
		return false;
	}
	FDashEventInput Event = Draft;
	Event.StartS = F->GetSimTime() + Event.LeadS;
	Path = FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("Dashboard"), Name.IsEmpty() ? FString(TEXT("order_request.json")) : FString::Printf(TEXT("order_request_%s.json"), *Name)));
	return FFileHelper::SaveStringToFile(FDashClient::RequestJson(*F, Event), *Path, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
}

bool STwinDashboard::SaveWork(FString& Path, const FString& Name) const
{
	const ATwinFactory* F = Factory();
	if (!F || !Run->bActive || !F->GetYardFlow().IsReady())
	{
		return false;
	}
	const Twin::FYardFlow& Flow = F->GetYardFlow();
	const double T0 = Run->T0, T1 = Run->bDone ? Run->TEnd : F->GetSimTime();
	const TCHAR* Level = LevelCode(Run->Level);
	// 조마다. role_at_apply 는 대응안을 적용한 때의 몫이다 (주차 조는 앞 번호부터, 전용 조는 끝 번호부터). 기본 규칙의 주차 조 수는 그 뒤로 바뀔 수 있다
	FString Pairs = TEXT("level,amr,hub,role_at_apply,down_s,park_s,load_s,rehandle_s,relocate_s,idle_s,park_n,load_n,rehandle_n,relocate_n\n");
	TMap<FString, int32> Index;
	for (int32 P = 0; P < Flow.NumPairs(); ++P)
	{
		const FString Hub = UTF8_TO_TCHAR(Flow.PairHubId(P).c_str());
		const int32 InHub = Index.FindOrAdd(Hub)++;
		const int H = Flow.HubIndex(Flow.PairHubId(P));
		const FIntPoint Split = Run->Split.Contains(Hub) ? Run->Split[Hub] : FIntPoint(Flow.HubParkPairs(H), Flow.HubRelocPairs(H));
		const TCHAR* Role = InHub < Split.X ? TEXT("park") : InHub >= Flow.HubPairs(H) - Split.Y ? TEXT("relocate") : TEXT("load");
		Twin::FPairUse U;
		Flow.PairUse(P, T0, T1, U);
		const double Idle = FMath::Max(0.0, T1 - T0 - U.DownS - U.WorkS[0] - U.WorkS[1] - U.WorkS[2] - U.WorkS[3]);
		Pairs += FString::Printf(TEXT("%s,AMR-%s,%s,%s,%.0f,%.0f,%.0f,%.0f,%.0f,%.0f,%d,%d,%d,%d\n"), Level, UTF8_TO_TCHAR(Flow.PairName(P).c_str()), *Hub, Role,
			U.DownS, U.WorkS[0], U.WorkS[1], U.WorkS[2], U.WorkS[3], Idle, U.Jobs[0], U.Jobs[1], U.Jobs[2], U.Jobs[3]);
	}
	// 차마다
	std::vector<Twin::FExitWait> Waits;
	Flow.ExitWaits(T0, T1, Waits);
	FString Exits = TEXT("level,vin,factory,off_s,depart_s,wait_s,amr,slot\n");
	for (const Twin::FExitWait& W : Waits)
	{
		const Twin::FVehicleRecord* R = F->GetRecord(W.Sequence);
		Exits += FString::Printf(TEXT("%s,%s,%s,%.0f,%.0f,%.0f,%s,%s\n"), Level, R ? UTF8_TO_TCHAR(R->Vin.c_str()) : TEXT(""), UTF8_TO_TCHAR(Flow.Source(W.Source).Id.c_str()), W.TOff, W.TDepart, W.WaitS,
			W.Pair >= 0 ? *(TEXT("AMR-") + FString(UTF8_TO_TCHAR(Flow.PairName(W.Pair).c_str()))) : TEXT(""),
			W.Slot >= 0 ? UTF8_TO_TCHAR(F->GetVehicleLog().Slots()[static_cast<size_t>(W.Slot)].Id.c_str()) : TEXT(""));
	}
	// 실은 차마다
	std::vector<Twin::FLoadRow> Rows;
	Flow.LoadRows(T0, T1, Rows);
	FString Loads = TEXT("level,vin,factory,region,plan_ship,ship,parked_s,queued_s,amr_start_s,lift_s,loaded_s,amr,from_slot\n");
	for (const Twin::FLoadRow& L : Rows)
	{
		const Twin::FVehicleRecord* R = F->GetRecord(L.Sequence);
		Loads += FString::Printf(TEXT("%s,%s,%s,%s,%s,%d,%.0f,%.0f,%.0f,%.0f,%.0f,AMR-%s,%s\n"), Level, R ? UTF8_TO_TCHAR(R->Vin.c_str()) : TEXT(""), R ? UTF8_TO_TCHAR(R->Factory.c_str()) : TEXT(""),
			R ? UTF8_TO_TCHAR(R->Region.c_str()) : TEXT(""), R ? UTF8_TO_TCHAR(R->PlanShip.c_str()) : TEXT(""), L.Ship, R ? R->TParked : -1.0, L.TQueued, L.TStart, L.TLift, L.TDrop,
			UTF8_TO_TCHAR(Flow.PairName(L.Pair).c_str()), L.From >= 0 ? UTF8_TO_TCHAR(F->GetVehicleLog().Slots()[static_cast<size_t>(L.From)].Id.c_str()) : TEXT(""));
	}
	// 칸에서 꺼내는 일마다
	std::vector<Twin::FMoveRow> MoveList;
	Flow.MoveRows(T0, T1, MoveList);
	FString MoveCsv = TEXT("level,kind,amr,vin,from_slot,prev_free_s,plan_s,ready_s,start_s,lift_s,drop_s,free_s\n");
	for (const Twin::FMoveRow& M : MoveList)
	{
		const Twin::FVehicleRecord* R = F->GetRecord(M.Sequence);
		MoveCsv += FString::Printf(TEXT("%s,%s,AMR-%s,%s,%s,%.0f,%.0f,%.0f,%.0f,%.0f,%.0f,%.0f\n"), Level, M.Kind == 1 ? TEXT("load") : M.Kind == 2 ? TEXT("rehandle") : TEXT("relocate"),
			UTF8_TO_TCHAR(Flow.PairName(M.Pair).c_str()), R ? UTF8_TO_TCHAR(R->Vin.c_str()) : TEXT(""), M.From >= 0 ? UTF8_TO_TCHAR(F->GetVehicleLog().Slots()[static_cast<size_t>(M.From)].Id.c_str()) : TEXT(""),
			M.TPrevFree, M.TPlan, M.TFirst, M.TStart, M.TLift, M.TDrop, M.TFree);
	}
	FFileHelper::SaveStringToFile(MoveCsv, *FPaths::Combine(FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("Dashboard"))), FString::Printf(TEXT("move_%s.csv"), *Name)), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
	// 선적 조가 비었는데 일을 정하지 못한 때 (15초마다 한 줄)
	FString Stalls = TEXT("level,t_s,hub,why,free_load_pairs,queued\n");
	const TCHAR* Why[4] = {TEXT("route_gap"), TEXT("car_moving"), TEXT("blocker_arriving"), TEXT("closed")};
	int32 NumStalls = 0;
	for (const Twin::FLoadStall& S : Flow.LoadStalls())
	{
		if (S.T >= T0 && S.T <= T1)
		{
			Stalls += FString::Printf(TEXT("%s,%.0f,%s,%s,%d,%d\n"), Level, S.T, UTF8_TO_TCHAR(Flow.HubId(S.Hub).c_str()), Why[FMath::Clamp(S.Why, 0, 3)], S.FreePairs, S.Queued);
			++NumStalls;
		}
	}
	const FString Dir = FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("Dashboard")));
	FFileHelper::SaveStringToFile(Loads, *FPaths::Combine(Dir, FString::Printf(TEXT("load_%s.csv"), *Name)), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
	FFileHelper::SaveStringToFile(Stalls, *FPaths::Combine(Dir, FString::Printf(TEXT("load_stall_%s.csv"), *Name)), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
	UE_LOG(LogTitanic, Display, TEXT("실은 차 %d대와 선적이 멈춘 때 %d번을 썼습니다"), static_cast<int32>(Rows.size()), NumStalls);
	Path = FPaths::Combine(Dir, FString::Printf(TEXT("pair_work_%s.csv"), *Name));
	const bool bPairs = FFileHelper::SaveStringToFile(Pairs, *Path, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
	const bool bExits = FFileHelper::SaveStringToFile(Exits, *FPaths::Combine(Dir, FString::Printf(TEXT("exit_wait_%s.csv"), *Name)), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
	UE_LOG(LogTitanic, Display, TEXT("조별 작업 시간과 출구 대기를 썼습니다 (%s, %.0f ~ %.0f s, 조 %d, 차 %d대)"), Level, T0, T1, Flow.NumPairs(), static_cast<int32>(Waits.size()));
	return bPairs && bExits;
}

bool STwinDashboard::Project(const FVector& World, const FGeometry& Geometry, FVector2f& Out) const
{
	const ATwinHUD* Owner = Hud.Get();
	const APlayerController* Player = Owner ? Owner->GetOwningPlayerController() : nullptr;
	FVector2D Screen;
	if (!Player || !Player->ProjectWorldLocationToScreen(TwinData::ToPoint(World.X, World.Y, World.Z), Screen, false))
	{
		return false;
	}
	const float ToLocal = Geometry.Scale > 0.0f ? 1.0f / Geometry.Scale : 1.0f;      // 화면 픽셀을 위젯 단위로
	Out = FVector2f(Screen) * ToLocal;
	return true;
}

void STwinDashboard::LookAt(const FVector2f& At, double Z)
{
	if (ATwinPawn* P = Pawn())
	{
		P->LookAtGround(At.X, At.Y, Z, 40.0);
	}
}

TSharedRef<SWidget> STwinDashboard::BuildPlayPanels()
{
	const TWeakPtr<STwinDashboard> Weak = SharedThis(this);
#define DASH_CORNER(AX, AY, X, Y) SConstraintCanvas::Slot().Anchors(FAnchors(AX, AY)).Alignment(FVector2D(AX, AY)).Offset(FMargin(X, Y, 0.0f, 0.0f)).AutoSize(true)
	return SNew(SOverlay)
		.Visibility_Lambda([Weak]()
		{
			const TSharedPtr<STwinDashboard> D = Weak.Pin();
			return D.IsValid() && D->GetMode() == EDashMode::Play && !D->ArePanelsHidden() ? EVisibility::SelfHitTestInvisible : EVisibility::Collapsed;
		})
		+ SOverlay::Slot()[DashPanels::Tags(Weak)]
		+ SOverlay::Slot()
		[
			SNew(SConstraintCanvas)
			.Visibility(EVisibility::SelfHitTestInvisible)
			+ DASH_CORNER(0.0f, 0.0f, 14.0f, 66.0f)[DashPanels::Events(Weak)]
			+ DASH_CORNER(1.0f, 0.0f, -14.0f, 66.0f)[DashPanels::Amr(Weak)]
			+ DASH_CORNER(0.0f, 1.0f, 14.0f, -14.0f)[DashPanels::Minimap(Weak)]
			+ DASH_CORNER(0.0f, 1.0f, 602.0f, -14.0f)[DashPanels::YardStatus(Weak)]
			+ DASH_CORNER(1.0f, 1.0f, -14.0f, -14.0f)[DashPanels::Vehicle(Weak)]
		];
#undef DASH_CORNER
}

ATwinFactory* STwinDashboard::Factory() const
{
	const ATwinHUD* Owner = Hud.Get();
	return Owner ? ATwinFactory::Find(Owner->GetWorld()) : nullptr;
}

ATwinPawn* STwinDashboard::Pawn() const
{
	const ATwinHUD* Owner = Hud.Get();
	const APlayerController* Player = Owner ? Owner->GetOwningPlayerController() : nullptr;
	return Player ? Cast<ATwinPawn>(Player->GetPawnOrSpectator()) : nullptr;
}

const FDashSnapshot& STwinDashboard::Snap() const
{
	return Model->Get();
}

TSharedRef<SWidget> STwinDashboard::BuildEdges()
{
	// 화면 가장자리를 어둡게 해서 배경 없는 글자가 읽히게 한다
	return SNew(SDashCanvas)
		.OnPaint([](const FDashPainter& P)
		{
			const FVector2f Size = P.Size();
			using FStop = TPair<float, FLinearColor>;
			P.Gradient(FVector2f::ZeroVector, Size, {FStop(0.0f, Black(0.72f)), FStop(0.32f, Black(0.0f)), FStop(0.72f, Black(0.0f)), FStop(1.0f, Black(0.72f))}, true);
			P.Gradient(FVector2f::ZeroVector, Size, {FStop(0.0f, Black(0.6f)), FStop(0.14f, Black(0.0f)), FStop(0.74f, Black(0.0f)), FStop(1.0f, Black(0.78f))}, false, 1);
		});
}

TSharedRef<SWidget> STwinDashboard::BuildTopBar()
{
	const TWeakPtr<STwinDashboard> Weak = SharedThis(this);
	const auto Self = [Weak]() { return Weak.Pin(); };
	const auto WithFactory = [Self](TFunction<void(ATwinFactory&)> Fn)
	{
		return [Self, Fn]()
		{
			const TSharedPtr<STwinDashboard> D = Self();
			if (ATwinFactory* F = D.IsValid() ? D->Factory() : nullptr)
			{
				Fn(*F);
				D->Refresh();
			}
		};
	};
	const auto Speed = [Self, WithFactory](float Value)
	{
		return Button(FText::FromString(FString::Printf(TEXT("%g×"), Value)), WithFactory([Value](ATwinFactory& F) { F.TimeScale = Value; }),
			TAttribute<bool>::CreateLambda([Self, Value]()
			{
				const TSharedPtr<STwinDashboard> D = Self();
				return D.IsValid() && D->Snap().bReady && FMath::IsNearlyEqual(D->Snap().TimeScale, Value, 0.01f);
			}), EButton::Normal, 12.0f, FMargin(9.0f, 6.0f));
	};
	const auto Place = [Self](ETwinPlace Where, const FText& Label)
	{
		return Button(Label, [Self, Where]()
		{
			const TSharedPtr<STwinDashboard> D = Self();
			if (ATwinPawn* P = D.IsValid() ? D->Pawn() : nullptr)
			{
				P->GoToPlace(Where);
				D->Refresh();
			}
		}, TAttribute<bool>::CreateLambda([Self, Where]()
		{
			const TSharedPtr<STwinDashboard> D = Self();
			return D.IsValid() && D->Snap().Place == static_cast<int32>(Where);
		}), EButton::Normal, 12.0f, FMargin(9.0f, 4.0f));
	};
	const FMargin Gap(0.0f, 0.0f, 16.0f, 0.0f);

	return SNew(SBorder)
		.BorderImage(WhiteBrush())
		.BorderBackgroundColor(FLinearColor::Transparent)
		.Padding(0.0f)
		.Visibility(EVisibility::SelfHitTestInvisible)
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot().FillHeight(1.0f).Padding(FMargin(20.0f, 0.0f))
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(Gap)
				[
					SNew(STextBlock)
					.Text(LOCTEXT("Title", "야적장 주차 최적화 시뮬레이션"))
					.Font([]() { FSlateFontInfo F = Font(15.5f, true); F.LetterSpacing = 100; return F; }())
					.ColorAndOpacity(Accent())
					.ShadowOffset(FVector2D(0.0, 1.0))
					.ShadowColorAndOpacity(Black(0.9f))
				]
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(Gap)
				[
					Button(
						TSharedRef<SWidget>(SNew(SHorizontalBox)
						+ SHorizontalBox::Slot().AutoWidth()[Text(LOCTEXT("Scenario", "시나리오 "), 12.5f, FSlateColor(Hex(0xCBD3DF)))]
						+ SHorizontalBox::Slot().AutoWidth()
						[
							Text(GetDefault<UTwinDashboardSettings>()->ScenarioId + TEXT(" ") + GetDefault<UTwinDashboardSettings>()->ScenarioName, 12.5f, FLinearColor::White, true)
						]),
						nullptr, false, EButton::Normal, FMargin(12.0f, 6.0f))
				]
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(Gap)
				[
					SNew(SBox).MinDesiredWidth(134.0f)
					[
						Text(TAttribute<FText>::CreateLambda([Self]()
						{
							const TSharedPtr<STwinDashboard> D = Self();
							return FText::FromString(D.IsValid() && D->Snap().bReady ? Clock(D->Snap().T) : FString());
						}), 19.0f, FSlateColor(Ink()), true)
					]
				]
				// 입력 창이 떠 있으면 일시정지, 결과 요약이면 종료
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(Gap)
				[
					SNew(SBox)
					.Visibility_Lambda([Self]()
					{
						const TSharedPtr<STwinDashboard> D = Self();
						return D.IsValid() && D->GetMode() != EDashMode::Play && D->GetMode() != EDashMode::Map ? EVisibility::Visible : EVisibility::Collapsed;
					})
					[
						Button(TAttribute<FText>::CreateLambda([Self]()
						{
							const TSharedPtr<STwinDashboard> D = Self();
							return D.IsValid() && D->GetMode() == EDashMode::Summary ? LOCTEXT("Finished", "종료") : LOCTEXT("Paused", "일시정지");
						}), nullptr, true, EButton::Normal, 12.5f, FMargin(10.0f, 4.0f))
					]
				]
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(Gap)
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().AutoWidth().Padding(0.0f, 0.0f, 4.0f, 0.0f)
					[
						Button(Icon(EIcon::Restart), WithFactory([](ATwinFactory& F) { F.Restart(); }), false, EButton::Normal, FMargin(1.0f))
					]
					+ SHorizontalBox::Slot().AutoWidth().Padding(0.0f, 0.0f, 4.0f, 0.0f)
					[
						SNew(SOverlay)
						+ SOverlay::Slot()
						[
							SNew(SBox).Visibility_Lambda([Self]() { const TSharedPtr<STwinDashboard> D = Self(); return D.IsValid() && D->Snap().bPaused ? EVisibility::Visible : EVisibility::Collapsed; })
							[
								Button(Icon(EIcon::Play), WithFactory([](ATwinFactory& F) { F.bPaused = false; }), true, EButton::Normal, FMargin(1.0f))
							]
						]
						+ SOverlay::Slot()
						[
							SNew(SBox).Visibility_Lambda([Self]() { const TSharedPtr<STwinDashboard> D = Self(); return D.IsValid() && !D->Snap().bPaused ? EVisibility::Visible : EVisibility::Collapsed; })
							[
								Button(Icon(EIcon::Pause), WithFactory([](ATwinFactory& F) { F.bPaused = true; }), true, EButton::Normal, FMargin(1.0f))
							]
						]
					]
					+ SHorizontalBox::Slot().AutoWidth()
					[
						Button(Icon(EIcon::End), WithFactory([](ATwinFactory& F) { F.SkipToNextDeparture(); }), false, EButton::Normal, FMargin(1.0f))
					]
				]
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(Gap)
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().AutoWidth().Padding(0.0f, 0.0f, 4.0f, 0.0f)[Speed(1.0f)]
					+ SHorizontalBox::Slot().AutoWidth().Padding(0.0f, 0.0f, 4.0f, 0.0f)[Speed(4.0f)]
					+ SHorizontalBox::Slot().AutoWidth().Padding(0.0f, 0.0f, 4.0f, 0.0f)[Speed(16.0f)]
					+ SHorizontalBox::Slot().AutoWidth()[Speed(60.0f)]
				]
				+ SHorizontalBox::Slot().FillWidth(1.0f).VAlign(VAlign_Top).Padding(FMargin(0.0f, 11.0f, 16.0f, 0.0f))
				[
					BuildTimeline()
				]
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0.0f, 0.0f, 6.0f, 0.0f)
				[
					Text(LOCTEXT("Camera", "카메라"), 12.0f, FSlateColor(Sub()))
				]
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0.0f, 0.0f, 4.0f, 0.0f)[Place(ETwinPlace::Factory, LOCTEXT("GoFactory", "공장 내부"))]
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0.0f, 0.0f, 4.0f, 0.0f)[Place(ETwinPlace::LineOff, LOCTEXT("GoDoor", "완성차 출구"))]
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0.0f, 0.0f, 4.0f, 0.0f)[Place(ETwinPlace::Yard, LOCTEXT("GoYard", "야적장"))]
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(Gap)[Place(ETwinPlace::Pier, LOCTEXT("GoPier", "선적부두"))]
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(Gap)
				[
					Button(LOCTEXT("Digital", "디지털 보기"), WithFactory([](ATwinFactory& F) { F.SetDigitalView(!F.IsDigitalView()); }),
						TAttribute<bool>::CreateLambda([Self]() { const TSharedPtr<STwinDashboard> D = Self(); return D.IsValid() && D->Snap().bDigital; }),
						EButton::Normal, 12.0f, FMargin(9.0f, 4.0f))
				]
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
				[
					Button(
						TSharedRef<SWidget>(SNew(SHorizontalBox)
						+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0.0f, 0.0f, 6.0f, 0.0f)
						[
							Text(TAttribute<FText>::CreateLambda([Self]()
							{
								const TSharedPtr<STwinDashboard> D = Self();
								return D.IsValid() && D->GetMode() == EDashMode::Map ? LOCTEXT("CloseMap", "지도 닫기") : LOCTEXT("HidePanels", "패널 숨기기");
							}), 12.0f)
						]
						+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
						[
							SNew(SOverlay)
							+ SOverlay::Slot()[SNew(SBox).Visibility_Lambda([Self]() { const TSharedPtr<STwinDashboard> D = Self(); return D.IsValid() && D->GetMode() == EDashMode::Map ? EVisibility::Collapsed : EVisibility::Visible; })[KeyCap(TEXT("Tab"))]]
							+ SOverlay::Slot()[SNew(SBox).Visibility_Lambda([Self]() { const TSharedPtr<STwinDashboard> D = Self(); return D.IsValid() && D->GetMode() == EDashMode::Map ? EVisibility::Visible : EVisibility::Collapsed; })[KeyCap(TEXT("M"))]]
						]),
						[Self]()
						{
							if (const TSharedPtr<STwinDashboard> D = Self())
							{
								if (D->GetMode() == EDashMode::Map)
								{
									D->SetMode(EDashMode::Play);
								}
								else
								{
									D->TogglePanels();
								}
							}
						},
						TAttribute<bool>::CreateLambda([Self]() { const TSharedPtr<STwinDashboard> D = Self(); return D.IsValid() && D->ArePanelsHidden(); }),
						EButton::Normal, FMargin(9.0f, 4.0f))
				]
			]
			+ SVerticalBox::Slot().AutoHeight()[HRule(White(0.25f))]
		];
}

TSharedRef<SWidget> STwinDashboard::BuildTimeline()
{
	const TWeakPtr<STwinDashboard> Weak = SharedThis(this);
	const TSharedRef<float> Width = MakeShared<float>(1.0f);           // 지난번에 그린 너비. 누른 자리를 시각으로 바꿀 때 쓴다
	return SNew(SDashCanvas)
		.Size(FVector2D(200.0, 30.0))
		.OnPaint([Weak, Width](const FDashPainter& P)
		{
			const TSharedPtr<STwinDashboard> D = Weak.Pin();
			if (!D.IsValid() || !D->Snap().bReady)
			{
				return;
			}
			const FDashSnapshot& S = D->Snap();
			const float W = P.Size().X;
			*Width = FMath::Max(W, 1.0f);
			const double Span = FMath::Max(S.TimelineEnd - S.TimelineStart, 1.0);
			const auto X = [&](double T) { return static_cast<float>(FMath::Clamp((T - S.TimelineStart) / Span, 0.0, 1.0)) * W; };
			P.Box(FVector2f(0.0f, 13.0f), FVector2f(W, 4.0f), White(0.22f));
			P.Box(FVector2f(0.0f, 13.0f), FVector2f(X(S.T), 4.0f), Accent());
			for (const FDashMarker& M : S.Markers)
			{
				P.Box(FVector2f(X(M.T) - 1.5f, 6.0f), FVector2f(3.0f, 18.0f), M.Color, 1);
			}
			const double Step = TickHours(Span) * 3600.0;
			const FSlateFontInfo Small = Font(10.0f);
			for (double T = FMath::CeilToDouble(S.TimelineStart / Step) * Step; T <= S.TimelineEnd + 1.0; T += Step)
			{
				P.Text(FVector2f(X(T), 24.0f), TimeOfDay(T), Small, Hex(0x8F9AAB), 0.5f);
			}
			const FVector2f Knob(X(S.T), 14.0f);
			P.Circle(Knob, 7.0f, RegionUS(), 2);
			P.Circle(Knob, 4.0f, FLinearColor::White, 3);
		})
		.OnClick([Weak, Width](const FVector2f& At)
		{
			const TSharedPtr<STwinDashboard> D = Weak.Pin();
			ATwinFactory* F = D.IsValid() ? D->Factory() : nullptr;
			if (!F || !D->Snap().bReady || At.Y > 24.0f)
			{
				return false;
			}
			const FDashSnapshot& S = D->Snap();
			F->SeekTo(FMath::Lerp(S.TimelineStart, S.TimelineEnd, FMath::Clamp(static_cast<double>(At.X / *Width), 0.0, 1.0)));
			D->Refresh();
			return true;
		});
}

TSharedRef<SWidget> STwinDashboard::BuildStatusBar()
{
	const TWeakPtr<STwinDashboard> Weak = SharedThis(this);
	const auto Snapshot = [Weak]() -> const FDashSnapshot*
	{
		const TSharedPtr<STwinDashboard> D = Weak.Pin();
		return D.IsValid() && D->Snap().bReady ? &D->Snap() : nullptr;
	};
	return SNew(SVerticalBox)
		.Visibility(EVisibility::SelfHitTestInvisible)
		+ SVerticalBox::Slot().FillHeight(1.0f).Padding(FMargin(4.0f, 0.0f))
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0.0f, 0.0f, 8.0f, 0.0f)[Text(LOCTEXT("Now", "현재 시각"), 13.0f, FSlateColor(Sub()))]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0.0f, 0.0f, 26.0f, 0.0f)
			[
				Text(TAttribute<FText>::CreateLambda([Snapshot]() { const FDashSnapshot* S = Snapshot(); return FText::FromString(S ? Clock(S->T, false) : FString()); }), 16.0f, FSlateColor(Ink()), true)
			]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0.0f, 0.0f, 8.0f, 0.0f)[Text(LOCTEXT("Occupancy", "야적장 점유율"), 13.0f, FSlateColor(Sub()))]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0.0f, 0.0f, 8.0f, 0.0f)
			[
				SNew(SDashCanvas)
				.Size(FVector2D(170.0, 8.0))
				.OnPaint([Snapshot](const FDashPainter& P)
				{
					const FDashSnapshot* S = Snapshot();
					P.Box(FVector2f::ZeroVector, P.Size(), White(0.22f));
					if (S && S->Slots > 0)
					{
						P.Box(FVector2f::ZeroVector, FVector2f(P.Size().X * S->Parked / S->Slots, P.Size().Y), Accent(), 1);
					}
				})
			]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0.0f, 0.0f, 8.0f, 0.0f)
			[
				Text(TAttribute<FText>::CreateLambda([Snapshot]()
				{
					const FDashSnapshot* S = Snapshot();
					return FText::FromString(S && S->Slots > 0 ? FString::Printf(TEXT("%d%%"), FMath::RoundToInt32(100.0 * S->Parked / S->Slots)) : FString());
				}), 16.0f, FSlateColor(Ink()), true)
			]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
			[
				Text(TAttribute<FText>::CreateLambda([Snapshot]()
				{
					const FDashSnapshot* S = Snapshot();
					return FText::FromString(S ? Num(S->Parked) + TEXT(" / ") + Num(S->Slots) : FString());
				}), 13.0f, FSlateColor(Sub()))
			]
			+ SHorizontalBox::Slot().FillWidth(1.0f)
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0.0f, 0.0f, 8.0f, 0.0f)[Text(LOCTEXT("NextSail", "다음 출항"), 13.0f, FSlateColor(Sub()))]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
			[
				Text(TAttribute<FText>::CreateLambda([Snapshot]()
				{
					const FDashSnapshot* S = Snapshot();
					if (!S || S->NextDeparture < 0.0)
					{
						return FText::FromString(TEXT("-"));
					}
					return FText::FromString(FString::Printf(TEXT("%s 출항 %s 전"), *S->NextShip, *Duration(S->NextDeparture - S->T)));
				}), 16.0f, FSlateColor(Ink()), true)
			]
		]
		+ SVerticalBox::Slot().AutoHeight()[HRule(White(0.25f))];
}

namespace
{
STwinDashboard* DashboardOf(UWorld* World)
{
	const APlayerController* Player = World ? World->GetFirstPlayerController() : nullptr;
	ATwinHUD* Hud = Player ? Cast<ATwinHUD>(Player->GetHUD()) : nullptr;
	return Hud ? Hud->GetDashboard() : nullptr;
}

// 콘솔 명령을 차례로 돌린다. 화면을 직접 누르지 않고 확인하려고 쓴다.
// 예: Titanic.Dashboard run Titanic.Camera yard; wait 3; shot play; quit
struct FDashScript
{
	TWeakObjectPtr<UWorld> World;
	TArray<FString> Steps;
	int32 Next = 0;
	double WaitUntil = 0.0;

	bool Tick(float)
	{
		UWorld* W = World.Get();
		if (!W)
		{
			return false;
		}
		const ATwinFactory* Factory = ATwinFactory::Find(W);
		if (!Factory || !Factory->IsReady() || !DashboardOf(W))
		{
			return true;                                    // 공장과 화면이 준비될 때까지 기다린다
		}
		const double Now = FPlatformTime::Seconds();
		while (Next < Steps.Num() && Now >= WaitUntil)
		{
			const FString Step = Steps[Next++].TrimStartAndEnd();
			if (Step.StartsWith(TEXT("wait ")))
			{
				WaitUntil = Now + FCString::Atod(*Step.Mid(5));
				break;
			}
			if (Step.StartsWith(TEXT("shot ")))
			{
				const FString Path = FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("Screenshots"), TEXT("Dashboard"), Step.Mid(5).TrimStartAndEnd() + TEXT(".png"));
				FScreenshotRequest::RequestScreenshot(Path, true, false);
				UE_LOG(LogTitanic, Display, TEXT("대시보드 화면 저장: %s"), *Path);
				WaitUntil = Now + 1.0;                      // 저장될 때까지 다음 명령을 미룬다
				break;
			}
			if (Step == TEXT("quit"))
			{
				FPlatformMisc::RequestExit(false);
				return false;
			}
			if (!Step.IsEmpty() && GEngine)
			{
				GEngine->Exec(W, *Step);
			}
		}
		return Next < Steps.Num() || Now < WaitUntil;
	}
};

FAutoConsoleCommandWithWorldAndArgs GCmdDashboard(
	TEXT("Titanic.Dashboard"),
	TEXT("대시보드. show | hide | toggle | map | find | event | request | preview | apply | cancel | dump | finish | summary | export | rerun | new | play | run <명령; wait 초; shot 이름; quit>"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		const FString Verb = Args.Num() > 0 ? Args[0].ToLower() : FString();
		if (Verb == TEXT("run"))
		{
			TSharedRef<FDashScript> Script = MakeShared<FDashScript>();
			Script->World = World;
			FString Joined;
			for (int32 I = 1; I < Args.Num(); ++I)
			{
				Joined += (I > 1 ? TEXT(" ") : TEXT("")) + Args[I];
			}
			Joined.ParseIntoArray(Script->Steps, TEXT(";"), true);
			FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Script](float Delta) { return Script->Tick(Delta); }));
			return;
		}
		STwinDashboard* Dashboard = DashboardOf(World);
		if (!Dashboard)
		{
			UE_LOG(LogTitanic, Warning, TEXT("대시보드가 없습니다 (게임 실행 중에 쓰세요)."));
			return;
		}
		if (Verb == TEXT("show"))
		{
			Dashboard->SetPanelsHidden(false);
		}
		else if (Verb == TEXT("hide"))
		{
			Dashboard->SetPanelsHidden(true);
		}
		else if (Verb == TEXT("toggle"))
		{
			Dashboard->TogglePanels();
		}
		else if (Verb == TEXT("map"))
		{
			// map [구역] [VIN 끝자리]
			const FDashSnapshot& S = Dashboard->Snap();
			const int32 Zone = Args.Num() > 1 ? S.Zones.IndexOfByPredicate([&Args](const FDashZone& Z) { return Z.Id == Args[1].ToUpper(); }) : INDEX_NONE;
			if (Zone != INDEX_NONE)
			{
				Dashboard->OpenMap(Zone);
			}
			else
			{
				Dashboard->SetMode(EDashMode::Map);
			}
			if (Args.Num() > 2)
			{
				Dashboard->FindVin(Args[2]);
			}
		}
		else if (Verb == TEXT("find") && Args.Num() > 1)
		{
			Dashboard->FindVin(Args[1]);
		}
		else if (Verb == TEXT("event"))
		{
			// event zone A4 [비율] [시간] | event amr AMR-B17 [AMR-B18 ...] | event delay F2 [대수] [지연 시간]. 시작은 lead <시간 뒤>
			const FString Kind = Args.Num() > 1 ? Args[1].ToLower() : FString(TEXT("zone"));
			FDashEventInput& D = Dashboard->Draft;
			if (Kind == TEXT("amr"))
			{
				D.Amrs.Reset();
				for (int32 I = 2; I < Args.Num(); ++I)
				{
					D.Amrs.Add(Args[I].ToUpper());
				}
				Dashboard->OpenEventInput(static_cast<int32>(EDashEvent::AmrFault));
			}
			else if (Kind == TEXT("delay"))
			{
				D.Factory = Args.Num() > 2 ? Args[2].ToUpper() : D.Factory;
				D.Count = Args.Num() > 3 ? FCString::Atoi(*Args[3]) : D.Count;
				D.DelayS = Args.Num() > 4 ? FCString::Atof(*Args[4]) * 3600.0 : D.DelayS;
				Dashboard->OpenEventInput(static_cast<int32>(EDashEvent::DeliveryDelay));
			}
			else
			{
				D.Zone = Args.Num() > 2 ? Args[2].ToUpper() : D.Zone;
				D.Amount = Args.Num() > 3 ? FCString::Atof(*Args[3]) : D.Amount;
				D.DurationS = Args.Num() > 4 ? FCString::Atof(*Args[4]) * 3600.0 : D.DurationS;
				Dashboard->OpenEventInput(static_cast<int32>(EDashEvent::ZoneClosed));
			}
		}
		else if (Verb == TEXT("lead"))
		{
			// lead 2: 이벤트가 2시간 뒤부터 (0 이면 지금)
			Dashboard->Draft.LeadS = FMath::Max(0.0, Args.Num() > 1 ? FCString::Atof(*Args[1]) * 3600.0 : 0.0);
			Dashboard->Draft.StartS = (Dashboard->Factory() ? Dashboard->Factory()->GetSimTime() : 0.0) + Dashboard->Draft.LeadS;
		}
		else if (Verb == TEXT("request"))
		{
			Dashboard->RequestOrder();
		}
		else if (Verb == TEXT("preview") && Args.Num() > 1)
		{
			Dashboard->Preview(LevelOf(Args[1].ToUpper()));
		}
		else if (Verb == TEXT("apply"))
		{
			Dashboard->Apply(Args.Num() > 1 ? LevelOf(Args[1].ToUpper()) : Dashboard->GetPreview());
		}
		else if (Verb == TEXT("cancel"))
		{
			Dashboard->CancelEvent();
		}
		else if (Verb == TEXT("dump"))
		{
			FString Path;
			if (Dashboard->SaveRequest(Path, Args.Num() > 1 ? Args[1] : FString()))
			{
				UE_LOG(LogTitanic, Display, TEXT("요청 본문을 저장했습니다: %s"), *Path);
			}
		}
		else if (Verb == TEXT("work"))
		{
			// work <이름>: 조별 작업 시간(pair_work_<이름>.csv)과 차량별 출구 대기(exit_wait_<이름>.csv). finish 앞에서 부른다 (로봇 배분의 몫을 적으려면)
			FString Path;
			if (Dashboard->SaveWork(Path, Args.Num() > 1 ? Args[1] : FString(TEXT("run"))))
			{
				UE_LOG(LogTitanic, Display, TEXT("저장했습니다: %s"), *Path);
			}
		}
		else if (Verb == TEXT("finish"))
		{
			// 끝까지 돌리지 않고 지금까지로 잰다 (서버에는 보내지 않는다)
			Dashboard->FinishRun(true);
		}
		else if (Verb == TEXT("summary"))
		{
			if (Dashboard->GetRun().bDone)
			{
				Dashboard->SetMode(EDashMode::Summary);
			}
		}
		else if (Verb == TEXT("export"))
		{
			Dashboard->ExportResult();
		}
		else if (Verb == TEXT("rerun"))
		{
			Dashboard->Rerun();
		}
		else if (Verb == TEXT("new"))
		{
			Dashboard->NewScenario();
		}
		else if (Verb == TEXT("play"))
		{
			Dashboard->SetMode(EDashMode::Play);
		}
		Dashboard->Refresh();
	}));

FAutoConsoleCommandWithWorldAndArgs GCmdLabels(
	TEXT("Titanic.Labels"),
	TEXT("차량 위의 VIN·수출 지역 표시. on | off, 인자가 없으면 바꾼다."),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		if (ATwinFactory* Factory = ATwinFactory::Find(World))
		{
			Factory->bShowLabels = Args.Num() > 0 ? Args[0].ToLower() != TEXT("off") : !Factory->bShowLabels;
		}
	}));
}

#undef LOCTEXT_NAMESPACE