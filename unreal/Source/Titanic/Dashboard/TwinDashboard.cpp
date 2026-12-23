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
#include "Framework/Application/SlateApplication.h"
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
#include "Widgets/Input/SEditableText.h"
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
constexpr double WorkBudget = 0.1;                         // 되감는 동안 한 프레임에 기록을 쌓는 실제 시간 (초). 짧으면 부드럽지만 그리는 시간이 더해져 오래 걸린다

enum class EIcon : uint8 { Restart, Play, Pause, End };

TSharedRef<SWidget> Icon(EIcon Kind)
{
	return SNew(SDashCanvas)
		.Size(FVector2D(30.0, 26.0))
		.OnPaint([Kind](const FDashPainter& P)
		{
			const FLinearColor C = Ink();
			const FVector2f M(15.0f, 13.0f);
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
		// 야적장 지도는 대응안 비교 화면에도 있다
		+ SOverlay::Slot().HAlign(HAlign_Left).VAlign(VAlign_Top).Padding(20.0f, 70.0f, 0.0f, 0.0f)
		[
			SNew(SBox)
			.Visibility_Lambda([Weak]()
			{
				const TSharedPtr<STwinDashboard> D = Weak.Pin();
				return D.IsValid() && (D->GetMode() == EDashMode::Compare || (D->GetMode() == EDashMode::Play && !D->ArePanelsHidden())) ? EVisibility::SelfHitTestInvisible : EVisibility::Collapsed;
			})
			[
				DashPanels::Minimap(Weak)
			]
		]
		+ SOverlay::Slot()
		[
			SNew(SBox).Visibility(ModeIs({EDashMode::Map}))[DashMap::Build(Weak)]
		]
		+ SOverlay::Slot()
		[
			SNew(SBox).Visibility(ModeIs({EDashMode::Play, EDashMode::Map}))[DashPanels::AmrCard(Weak)]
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
			.BorderBackgroundColor(Black(0.5f))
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
		]
		+ SOverlay::Slot()[BuildWork()]
	];
}

void STwinDashboard::Tick(const FGeometry& Geometry, const double CurrentTime, const float DeltaTime)
{
	SCompoundWidget::Tick(Geometry, CurrentTime, DeltaTime);
	if (IsBusy())
	{
		// 화면은 다 쌓은 뒤에 한 번만 다시 읽는다
		Client->Tick(FPlatformTime::Seconds());
		if (StepWork(FPlatformTime::Seconds() + WorkBudget))
		{
			EndWork();
		}
		return;
	}
	if (const ATwinHUD* Owner = Hud.Get())
	{
		Model->Refresh(Owner->GetWorld(), CurrentTime);
	}
	Client->Tick(FPlatformTime::Seconds());
	if (bGoOpen && !CanDrive())
	{
		CloseGoTo();                                       // 이벤트 입력이나 비교 화면이 열렸다
	}
	if (GoFocusIn > 0 && --GoFocusIn == 0 && bGoOpen)
	{
		FSlateApplication::Get().SetKeyboardFocus(GoBoxes[1], EFocusCause::SetDirectly);
	}
	if (SettleIn > 0 && --SettleIn == 0)
	{
		SettledAt = FPlatformTime::Seconds();
	}
	if (RevealIn > 0 && --RevealIn == 0 && RevealSlot && MapSlot != INDEX_NONE)
	{
		RevealSlot(MapSlot);
	}
	if (ImpactRead < 0.0 || (Mode == EDashMode::EventInput && CurrentTime - ImpactRead > 0.25))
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

	PlaceAmrCard(Geometry);

	// 적용한 대응안의 측정. 처음으로 돌아가면 (기록 번호가 바뀌면) 측정과 이벤트 목록을 버린다
	if (Run->bActive)
	{
		if (ATwinFactory* F = Factory())
		{
			if (F->GetRecordingStamp() != Run->Stamp)
			{
				ResetRun();
				Applied.Reset();
				Model->ClearEvents();
				if (Mode == EDashMode::Summary)
				{
					SetMode(EDashMode::Play);
				}
			}
			else
			{
				const bool bPlan = Run->Level >= 0 && Run->Level < DashLevels;
				Model->SetReloc(DashResult::NumMoved(*F, *Run), Run->Carried + (bPlan ? Run->Order.Jobs[Run->Level].Moves.Num() + Run->Order.Jobs[Run->Level].Assignments.Num() : 0));
				if (DashResult::Tick(*F, *Run))
				{
					FinishRun(false);
				}
			}
		}
	}
}

void STwinDashboard::ResetRun()
{
	Model->SetReloc(0, 0);
	Model->SetMoves({});
	Run = MakeShared<FDashRun>();                          // 보내는 중인 요청은 옛것을 붙잡고 끝난다
}

void STwinDashboard::FinishRun(bool bPartial)
{
	if (IsBusy())
	{
		return;
	}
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
	if (!Applied.IsEmpty() && Applied.Last().DoneAt < 0.0)
	{
		Applied.Last().DoneAt = F->GetSimTime();
		Applied.Last().Done = Run;
	}
	{
		const ATwinFactory::FPlanned Planned(*F);
		F->ClearRobotSplit();                               // 대응안의 로봇 배분은 측정이 끝날 때까지다
	}
	Tag();
	if (Run->Save == EDashSave::None)
	{
		DashResult::Send(Run.ToSharedRef());
	}
	F->bPaused = true;
	bPausedBefore = true;
	// 되감았다가 다시 끝까지 가면 같은 대응안을 새로 잰다. 새 것만 남긴다
	Results.RemoveAll([this](const TSharedPtr<FDashRun>& R)
	{
		return R == Run || (R->Order.OrderId == Run->Order.OrderId && R->Level == Run->Level && FMath::IsNearlyEqual(R->T0, Run->T0, 0.5));
	});
	Results.Insert(Run, 0);
	Results.SetNum(FMath::Min(Results.Num(), MaxResults));
	Viewed = Run;
	SetMode(EDashMode::Summary);
	UE_LOG(LogTitanic, Display, TEXT("결과 요약: %s, 측정 %.0f ~ %.0f s%s"), LevelCode(Run->Level), Run->T0, Run->TEnd, Run->bPartial ? TEXT(" (중간 측정)") : TEXT(""));
}

bool STwinDashboard::ExportResult(FString* OutPath)
{
	FDashRun& Out = Mode == EDashMode::Summary && Viewed.IsValid() ? *Viewed : *Run;      // 요약 화면에 보이는 결과
	FString Path;
	Out.bExportFailed = !Out.bDone || !DashResult::ExportCsv(Out, Path);
	Out.ExportText = Out.bExportFailed ? FString(TEXT("CSV 저장 실패")) : TEXT("CSV 저장 완료 · Saved/Dashboard/") + FPaths::GetCleanFilename(Path);
	if (Out.bExportFailed)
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
	if (!F || !Run->bActive || IsBusy())
	{
		return;
	}
	const double Base = Run->T0;
	// 적용한 뒤에 나머지 단계의 계산이 끝났을 수 있다
	const FDashOrder Order = Client->Get().OrderId == Run->Order.OrderId && Client->Get().Status != EDashOrder::Idle ? Client->Get() : Run->Order;
	// 이번 이벤트만 사라지고 앞서 적용한 것은 남는다
	Replay(Base, Applied.Num() - 1, [this, Order]()
	{
		ATwinFactory* Now = Factory();
		if (!Now)
		{
			return;
		}
		Now->bPaused = true;
		bWasPaused = false;
		Client->Restore(Order);
		Draft = Order.Event;
		ImpactRead = -1.0;
		PreviewLevel = INDEX_NONE;
		SetMode(EDashMode::Compare);
		UE_LOG(LogTitanic, Display, TEXT("다시 실행: %.0f s 로 돌아가 대응안 비교를 다시 엽니다."), Now->GetSimTime());
	});
}

bool STwinDashboard::CanUndo() const
{
	return Run->bActive && !Run->bDone && !Applied.IsEmpty() && CanDrive() && !Snap().bDigitalChanging;
}

bool STwinDashboard::IsSettling() const
{
	// 쌓인 누름은 되감은 다음 프레임에 들어온다. 그 프레임이 늦을 수 있어 시각은 프레임이 지난 뒤부터 잰다
	return SettleIn > 0 || FPlatformTime::Seconds() - SettledAt < 0.5;
}

void STwinDashboard::UndoApply()
{
	ATwinFactory* F = Factory();
	// 받으면 앞서 적용한 대응안까지 취소된다
	if (!F || !CanUndo() || IsSettling())
	{
		return;
	}
	const double Base = Applied.Last().T0;
	Client->Cancel();                                      // 적용한 주문이면 화면에서만 버리고 서버에는 보내지 않는다 (Keep)
	PreviewLevel = INDEX_NONE;
	Replay(Base, Applied.Num() - 1, [this]()
	{
		if (ATwinFactory* Now = Factory())
		{
			Now->bPaused = true;
			SetMode(EDashMode::Play);
			UE_LOG(LogTitanic, Display, TEXT("적용 취소: %.0f s 로 돌아가 멈췄습니다. 남은 대응안 %d건"), Now->GetSimTime(), Applied.Num());
		}
	});
}

STwinDashboard::~STwinDashboard()
{
	if (IsBusy())
	{
		if (ATwinFactory* F = Factory())
		{
			F->SetHeld(false);
		}
	}
}

void STwinDashboard::Tag()
{
	if (ATwinFactory* F = Factory())
	{
		F->SetSaveTag(Applied.Num() * 2 + (!Applied.IsEmpty() && Applied.Last().DoneAt >= 0.0 ? 1 : 0));
	}
}

void STwinDashboard::Replay(double T, int32 Count, TFunction<void()> Then)
{
	ATwinFactory* F = Factory();
	if (!F || IsBusy())
	{
		return;
	}
	TArray<FDashApplied> Again;
	for (int32 I = 0; I < Count && I < Applied.Num(); ++I)
	{
		if (Applied[I].T0 <= T)
		{
			Again.Add(Applied[I]);
		}
	}
	if (Mode == EDashMode::Summary)
	{
		SetMode(EDashMode::Play);                          // 측정을 비우면 요약도 비므로 먼저 닫는다
	}
	ResetRun();
	Model->ClearEvents();
	Applied.Reset();
	// 남길 대응안만 적용한 저장본을 찾는다. 다 잰 뒤에 저장한 것은 다 잰 시각이 T 앞일 때만 쓴다
	int32 Saved = 0;
	if (!F->RestoreState(T, [&Again, T](int32 Stored)
	{
		const int32 N = Stored / 2;
		return N == 0 || (N <= Again.Num() && ((Stored & 1) == 0 || (Again[N - 1].DoneAt >= 0.0 && Again[N - 1].DoneAt <= T && Again[N - 1].Done.IsValid())));
	}, Saved))
	{
		Saved = 0;
		F->Restart();
	}
	const int32 K = Saved / 2;
	for (int32 I = 0; I < K; ++I)
	{
		Model->AddEvent(Again[I].Event);
		Applied.Add(Again[I]);
	}
	BeginWork(T, MoveTemp(Then));
	Work.Again = MoveTemp(Again);
	Work.At = K;
	if (K > 0)
	{
		FDashApplied& Item = Applied.Last();
		ShowMoves(Item);
		if (Saved & 1)
		{
			Run = Item.Done;
		}
		else
		{
			Run = MakeShared<FDashRun>(*Item.Began);
			if (Item.DoneAt >= 0.0 && Item.DoneAt <= T)
			{
				Run->Stamp = F->GetRecordingStamp();
				Work.Stage = FDashWork::EStage::Finish;     // 적용은 되어 있고 측정만 끝내면 된다
				F->SeekTo(Item.DoneAt);
				return;
			}
			Item.DoneAt = -1.0;
			Item.Done.Reset();
		}
		Run->Stamp = F->GetRecordingStamp();
	}
	NextWork();
}

void STwinDashboard::SeekTo(double T)
{
	ATwinFactory* F = Factory();
	if (!F || IsBusy())
	{
		return;
	}
	if (T < F->GetSimTime())
	{
		Replay(T, Applied.Num());
		return;
	}
	BeginWork(T, nullptr);
	Work.LookAt = DashResult::FirstLook(*F, *Run);
	if (Work.LookAt >= 0.0 && Work.LookAt <= T)
	{
		Work.Stage = FDashWork::EStage::Look;
		F->SeekTo(Work.LookAt);
	}
	else
	{
		NextWork();
	}
}

void STwinDashboard::BeginWork(double T, TFunction<void()> Then)
{
	ATwinFactory* F = Factory();
	Work = FDashWork();
	Work.bActive = true;
	Work.From = F->GetLogTime();
	Work.T = T;
	Work.Stamp = F->GetRecordingStamp();
	Work.Since = FPlatformTime::Seconds();
	Work.Then = MoveTemp(Then);
	F->SetHeld(true);
}

void STwinDashboard::NextWork()
{
	ATwinFactory* F = Factory();
	const bool bMore = Work.Again.IsValidIndex(Work.At);
	Work.Stage = bMore ? FDashWork::EStage::Begin : FDashWork::EStage::Last;
	F->SeekTo(bMore ? Work.Again[Work.At].T0 : Work.T);
}

bool STwinDashboard::StepWork(double Deadline)
{
	ATwinFactory* F = Factory();
	if (!F)
	{
		return true;
	}
	if (F->GetRecordingStamp() != Work.Stamp)
	{
		// 콘솔에서 처음으로 돌렸다. 대응안도 함께 사라진다
		ResetRun();
		Applied.Reset();
		Model->ClearEvents();
		Work.Then = nullptr;
		return true;
	}
	while (F->CatchUp(Deadline))
	{
		switch (Work.Stage)
		{
		case FDashWork::EStage::Begin:
		{
			Start(Work.Again[Work.At]);
			++Work.At;
			FDashApplied& Item = Applied.Last();
			if (Item.DoneAt >= 0.0 && Item.DoneAt <= Work.T)
			{
				Work.Stage = FDashWork::EStage::Finish;
				F->SeekTo(Item.DoneAt);
				break;
			}
			Item.DoneAt = -1.0;
			Item.Done.Reset();
			NextWork();
			break;
		}
		case FDashWork::EStage::Finish:
		{
			FDashApplied& Item = Applied.Last();
			if (Item.Done.IsValid())
			{
				Run = Item.Done;                            // 서버에 보낸 값 그대로
				Run->Stamp = F->GetRecordingStamp();
			}
			else
			{
				DashResult::Measure(*F, *Run);
				Run->bDone = true;
				Run->Save = EDashSave::Saved;
				Item.Done = Run;
			}
			{
				const ATwinFactory::FPlanned Planned(*F);
				F->ClearRobotSplit();
			}
			Tag();
			NextWork();
			break;
		}
		case FDashWork::EStage::Look:
			if (DashResult::Tick(*F, *Run))
			{
				Work.Then = [this]() { FinishRun(false); };
				return true;
			}
			Work.LookAt += DashResult::LookEvery;
			if (Work.LookAt <= Work.T)
			{
				F->SeekTo(Work.LookAt);
			}
			else
			{
				NextWork();
			}
			break;
		default:
			return true;
		}
	}
	return false;
}

void STwinDashboard::EndWork()
{
	const TFunction<void()> Then = MoveTemp(Work.Then);
	const double Took = FPlatformTime::Seconds() - Work.Since;
	const double From = Work.From;
	Work = FDashWork();
	ATwinFactory* F = Factory();
	if (F)
	{
		F->SetHeld(false);
		F->SyncLog();                                      // 바로 이어지는 계산 요청이 옮기기 전의 칸을 읽지 않게
		UE_LOG(LogTitanic, Display, TEXT("시각 이동: %.0f s 에서 이어 계산해 %.0f s 로, %.2f초"), From, F->GetSimTime(), Took);
	}
	if (Then)
	{
		Then();
	}
	SettleIn = 3;
	Refresh();
}

float STwinDashboard::WorkDone() const
{
	const ATwinFactory* F = Factory();
	return F && Work.T > Work.From ? static_cast<float>(FMath::Clamp((F->GetLogTime() - Work.From) / (Work.T - Work.From), 0.0, 1.0)) : 0.0f;
}

bool STwinDashboard::ShowWork() const
{
	return IsBusy() && FPlatformTime::Seconds() - Work.Since > 0.2;       // 바로 끝나는 것은 띄우지 않는다
}

TSharedRef<SWidget> STwinDashboard::BuildWork()
{
	const TWeakPtr<STwinDashboard> Weak = SharedThis(this);
	const auto Done = [Weak]() { const TSharedPtr<STwinDashboard> D = Weak.Pin(); return D.IsValid() ? D->WorkDone() : 0.0f; };
	return SNew(SBorder)
		.BorderImage(WhiteBrush())
		.BorderBackgroundColor(FLinearColor::Transparent)
		.HAlign(HAlign_Center)
		.VAlign(VAlign_Center)
		.OnMouseButtonDown_Lambda([](const FGeometry&, const FPointerEvent&) { return FReply::Handled(); })
		.OnMouseDoubleClick_Lambda([](const FGeometry&, const FPointerEvent&) { return FReply::Handled(); })
		.Visibility_Lambda([Weak]() { const TSharedPtr<STwinDashboard> D = Weak.Pin(); return D.IsValid() && D->IsBusy() ? EVisibility::Visible : EVisibility::Collapsed; })
		[
			SNew(SBox)
			.WidthOverride(320.0f)
			.Visibility_Lambda([Weak]() { const TSharedPtr<STwinDashboard> D = Weak.Pin(); return D.IsValid() && D->ShowWork() ? EVisibility::HitTestInvisible : EVisibility::Hidden; })
			[
				Sheet(
					SNew(SVerticalBox)
					+ SVerticalBox::Slot().AutoHeight()
					[
						SNew(SHorizontalBox)
						+ SHorizontalBox::Slot().FillWidth(1.0f)[Text(LOCTEXT("Work", "계산 중"), 14.0f, FSlateColor(Ink()), true)]
						+ SHorizontalBox::Slot().AutoWidth()
						[
							Text(TAttribute<FText>::CreateLambda([Done]() { return FText::FromString(FString::Printf(TEXT("%d%%"), FMath::FloorToInt32(Done() * 100.0f))); }), 14.0f, FSlateColor(Mark()), true)
						]
					]
					+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 10.0f, 0.0f, 0.0f)
					[
						SNew(SDashCanvas)
						.Size(FVector2D(272.0, 4.0))
						.OnPaint([Done](const FDashPainter& P)
						{
							P.Box(FVector2f::ZeroVector, FVector2f(P.Size().X, 4.0f), White(0.28f));
							P.Box(FVector2f::ZeroVector, FVector2f(P.Size().X * Done(), 4.0f), Accent());
						})
					],
					FMargin(24.0f, 18.0f))
			]
		];
}

double STwinDashboard::NextStop() const
{
	const ATwinFactory* F = Factory();
	if (!F)
	{
		return -1.0;
	}
	const double T = F->GetSimTime();
	const double End = DashResult::Deadline(*F, *Run);
	if (End > T)
	{
		return End;                                         // 잴 배의 출항이 지났는데 아직 다 싣지 못했다. 다 싣는 때에 멈춘다 (Seek)
	}
	const int32 Next = F->GetSailingPlan().Next(T);
	return Next >= 0 ? F->GetSailingPlan().Ships()[static_cast<size_t>(Next)].Departure : -1.0;
}

bool STwinDashboard::CanDrive() const
{
	const EDashMode M = Mode == EDashMode::Map ? BeforeMap : Mode;
	return !IsBusy() && (M == EDashMode::Play || M == EDashMode::Summary);
}

bool STwinDashboard::BeginDrive()
{
	if (!CanDrive())
	{
		return false;
	}
	if (Mode == EDashMode::Summary)
	{
		SetMode(EDashMode::Play);
	}
	return true;
}

void STwinDashboard::TogglePanels()
{
	if (Mode == EDashMode::Play && !IsBusy())
	{
		bHidden = !bHidden;
	}
}

void STwinDashboard::ShowSummary()
{
	if (!CanDrive() || Mode == EDashMode::Summary || (!Run->bDone && Results.IsEmpty()))
	{
		return;
	}
	if (ATwinFactory* F = Factory())
	{
		bPausedBefore = F->bPaused;
		F->bPaused = true;
	}
	Viewed = Run->bDone ? Run : Results[0];
	SetMode(EDashMode::Summary);
}

void STwinDashboard::CloseSummary()
{
	if (Mode != EDashMode::Summary)
	{
		return;
	}
	if (ATwinFactory* F = Factory())
	{
		F->bPaused = bPausedBefore;
	}
	SetMode(EDashMode::Play);
}

void STwinDashboard::ViewResult(int32 Index)
{
	if (Mode == EDashMode::Summary && Results.IsValidIndex(Index))
	{
		Viewed = Results[Index];
	}
}

void STwinDashboard::NewScenario()
{
	if (IsBusy())
	{
		return;
	}
	ResetRun();
	Applied.Reset();
	Model->ClearEvents();
	Client->Clear();
	Draft = FDashEventInput();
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
	const ATwinHUD* Owner = IsBusy() ? nullptr : Hud.Get(); // 되감는 중에는 다 쌓은 뒤에 읽는다
	if (Owner)
	{
		Model->Refresh(Owner->GetWorld(), FPlatformTime::Seconds(), true);
	}
}

void STwinDashboard::SetMode(EDashMode InMode)
{
	if (InMode == EDashMode::Map && Mode != EDashMode::Map)
	{
		if (Mode != EDashMode::Play && Mode != EDashMode::Compare)
		{
			return;                                        // 입력 창과 결과 요약 위에는 지도를 열지 않는다
		}
		BeforeMap = Mode == EDashMode::Compare ? EDashMode::Compare : EDashMode::Play;
	}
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
	if (IsBusy())
	{
		return;
	}
	const FDashVehicle& Car = Snap().Vehicle;
	if (Mode != EDashMode::Map && Car.bValid && Snap().SlotZones.IsValidIndex(Car.SlotIndex) && Snap().Zones.IsValidIndex(Snap().SlotZones[Car.SlotIndex]))
	{
		// 따라가던 차가 선 구역을 열고 그 칸을 고른다
		MapSlot = Car.SlotIndex;
		MapZone = Snap().SlotZones[MapSlot];
		RevealIn = 3;
	}
	SetMode(Mode == EDashMode::Map ? BeforeMap : EDashMode::Map);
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
	bFindFailed = false;
	FindText.Reset();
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
	bFindFailed = false;
	if (Want.IsEmpty())
	{
		return false;
	}
	TArray<int32> Slots;                                   // 끝자리가 같은 차가 여럿일 수 있다 (공장마다 일련번호를 따로 센다)
	if (const ATwinFactory* F = Factory())
	{
		for (const Twin::FVehicleRecord& Record : F->GetVehicleLog().Vehicles())
		{
			if (Record.State == Twin::EVehicleState::Parked && Snap().SlotZones.IsValidIndex(Record.Slot) && Snap().Zones.IsValidIndex(Snap().SlotZones[Record.Slot]) && Utf8(Record.Vin).EndsWith(Want))
			{
				Slots.Add(Record.Slot);
			}
		}
	}
	bFindFailed = Slots.IsEmpty();
	FindText = bFindFailed ? FString(TEXT("없음")) : FString();
	if (bFindFailed)
	{
		return false;
	}
	Slots.Sort();
	int32 At = Slots.IndexOfByKey(MapSlot);
	if (At != INDEX_NONE)
	{
		At = (At + 1) % Slots.Num();
	}
	else
	{
		At = FMath::Max(0, Slots.IndexOfByPredicate([this](int32 S) { return Snap().SlotZones[S] == MapZone; }));
	}
	const int32 Slot = Slots[At];
	if (Snap().SlotZones[Slot] != MapZone)
	{
		OpenMap(Snap().SlotZones[Slot]);
	}
	SelectSlot(Slot);
	FindText = FString::Printf(TEXT("%d/%d"), At + 1, Slots.Num());
	RevealIn = 3;                                          // 격자의 크기가 바뀐 뒤에
	return true;
}

void STwinDashboard::OpenEventInput(int32 Kind)
{
	if (IsBusy())
	{
		return;
	}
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
	const EDashEvent Now = static_cast<EDashEvent>(FMath::Clamp(Kind, 0, 2));
	if (Draft.Kind != Now || (Mode != EDashMode::EventInput && Mode != EDashMode::Compare))
	{
		// 앞 이벤트에서 고른 시작과 기간이 모르는 사이에 따라오지 않게 처음 값으로. 비교 화면의 수정은 넣은 값 그대로다
		const FDashEventInput First;
		Draft.LeadS = First.LeadS;
		Draft.DurationS = First.DurationS;
		Draft.DelayS = First.DelayS;
	}
	Draft.Kind = Now;
	Draft.StartS = (F ? F->GetSimTime() : 0.0) + Draft.LeadS;
	ImpactRead = -1.0;
	SetMode(EDashMode::EventInput);
}

void STwinDashboard::CancelEvent()
{
	const EDashMode M = Mode == EDashMode::Map ? BeforeMap : Mode;
	if (M != EDashMode::EventInput && M != EDashMode::Compare)
	{
		return;                                            // 이미 닫았다
	}
	if (ATwinFactory* F = Factory())
	{
		F->bPaused = bWasPaused;
	}
	Client->Cancel();
	PreviewLevel = INDEX_NONE;
	SetMode(EDashMode::Play);
}

bool STwinDashboard::CanSend() const
{
	return FDashClient::CanSend(Factory());
}

bool STwinDashboard::CanRequest() const
{
	if (!CanSend())
	{
		return false;
	}
	switch (Draft.Kind)
	{
	case EDashEvent::ZoneClosed: return !Draft.Zones.IsEmpty() && Impact.Slots > 0;
	case EDashEvent::AmrFault: return !Draft.Amrs.IsEmpty();
	default:
		return !Draft.Factories.IsEmpty() && Impact.DelayLeft.IsEmpty() && Draft.Count > 0
			&& !Draft.Factories.ContainsByPredicate([this](const FString& Id) { return !Impact.Factories.Contains(Id); });
	}
}

void STwinDashboard::RequestOrder()
{
	const ATwinFactory* F = Factory();
	if (!F)
	{
		return;
	}
	Impact = FDashClient::Impact(*F, Draft);
	if (!CanRequest())
	{
		UE_LOG(LogTitanic, Warning, TEXT("계산 요청을 보내지 않았습니다: %s"), CanSend() ? TEXT("대상을 확인하세요") : FDashClient::NoSend());
		return;
	}
	bAllMoves = false;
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
	if (Level < 0 || Level >= DashLevels || Order.Jobs[Level].Status != EDashJob::Done || !Order.Jobs[Level].bSummary)
	{
		UE_LOG(LogTitanic, Warning, TEXT("계산이 끝난 대응안이 아니라 적용하지 않았습니다."));
		return;
	}
	Client->Keep();
	FDashApplied Item;
	Item.Order = Order;
	Item.Level = Level;
	FDashEvent& Event = Item.Event;
	for (const FDashRobots& R : Order.Jobs[Level].Robots)
	{
		Event.Hubs.AddUnique(R.Hub);
	}
	Event.Kind = E.Kind;
	Event.T = E.StartS;
	Event.End = E.Kind == EDashEvent::DeliveryDelay ? E.StartS + E.DelayS : E.DurationS < 0.0 ? -1.0 : E.StartS + E.DurationS;
	switch (E.Kind)
	{
	case EDashEvent::ZoneClosed:
		Event.Target = FString::Printf(TEXT("%s 구역 %s면"), *FDashEventInput::Names(E.Zones), *Num(Factory() ? FDashClient::ClosedSlots(*Factory(), E).Num() : 0));
		break;
	case EDashEvent::AmrFault:
		Event.Target = E.Amrs.Num() > 1 ? FString::Printf(TEXT("%s 외 %d대"), *E.Amrs[0], E.Amrs.Num() - 1) : E.Amrs.Num() == 1 ? E.Amrs[0] : FString();
		break;
	default:
		Event.Target = FString::Printf(TEXT("%s %s%d대 · %s"), *FDashEventInput::Names(E.Factories), E.Factories.Num() > 1 ? TEXT("각 ") : TEXT(""), E.Count, *Duration(E.DelayS));
		Event.Count = E.Count * E.Factories.Num();
		break;
	}
	if (ATwinFactory* F = Factory())
	{
		F->SyncLog();
		Item.T0 = F->GetSimTime();
		Start(Item);
		F->bPaused = false;
	}
	UE_LOG(LogTitanic, Display, TEXT("대응안 적용: %s (%s), 재배치 %d대, 칸 배정 %d대"), LevelName(Level), LevelCode(Level), Order.Jobs[Level].Moves.Num(), Order.Jobs[Level].Assignments.Num());
	PreviewLevel = INDEX_NONE;
	SetMode(EDashMode::Play);
}

void STwinDashboard::Start(FDashApplied Item)
{
	ATwinFactory* F = Factory();
	if (!F)
	{
		return;
	}
	F->SaveState();                                        // 적용 취소와 다시 실행은 여기로 돌아온다
	Model->AddEvent(Item.Event);
	Run = MakeShared<FDashRun>();                          // 앞선 측정의 요청이 아직 보내는 중일 수 있다
	{
		const ATwinFactory::FPlanned Planned(*F);
		DashResult::Begin(*F, Item.Order, Item.Level, *Run);
	}
	Item.Began = MakeShared<FDashRun>(*Run);
	ShowMoves(Item);
	Applied.Add(MoveTemp(Item));
	Tag();
}

void STwinDashboard::ShowMoves(const FDashApplied& Item)
{
	const FDashJob& Job = Item.Order.Jobs[Item.Level];
	TArray<FDashMoveRow> Rows;
	for (const FDashMove& Move : Job.Moves)
	{
		FDashMoveRow& Row = Rows.AddDefaulted_GetRef();
		Row.Vin = Move.Vin;
		Row.From = Move.From;
		Row.To = Move.To;
	}
	for (const FDashAssign& Assign : Job.Assignments)
	{
		FDashMoveRow& Row = Rows.AddDefaulted_GetRef();
		Row.Vin = Assign.Vin;
		Row.To = Assign.Slot;
	}
	Model->SetMoves(MoveTemp(Rows));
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

FString STwinDashboard::RegionOf(const FString& Vin) const
{
	const ATwinFactory* F = Factory();
	const int32 Vehicle = F ? F->GetVehicleLog().FindVehicle(TCHAR_TO_UTF8(*Vin)) : -1;
	return Vehicle >= 0 ? Dash::Utf8(F->GetVehicleLog().Vehicles()[static_cast<size_t>(Vehicle)].Region) : FString();
}

const FDashRobot* STwinDashboard::AmrRobot() const
{
	return Amr.IsEmpty() ? nullptr : Snap().Robots.FindByPredicate([this](const FDashRobot& R) { return R.Id == Amr; });
}

FBox2f STwinDashboard::AmrCardBox() const
{
	const FDashRobot* R = AmrRobot();
	return FBox2f(AmrCardAt, AmrCardAt + FVector2f(330.0f, R && R->Since >= 0.0 ? 222.0f : 191.0f));      // 정지 시각 줄이 있으면 더 길다
}

void STwinDashboard::SelectAmr(const FString& Id)
{
	Amr = Id;
	bPlaceAmrCard = true;
}

void STwinDashboard::LookAtAmr()
{
	if (const FDashRobot* R = AmrRobot())
	{
		const FVector2f At = R->Pos;                       // 화면을 바꾸면 스냅숏을 다시 읽는다
		const double Z = R->Z;
		if (Mode == EDashMode::Map)
		{
			CloseMap();
		}
		LookAt(At, Z);
		bPlaceAmrCard = true;
	}
}

void STwinDashboard::PlaceAmrCard(const FGeometry& Geometry)
{
	const FDashRobot* R = AmrRobot();
	if (!R || Mode != EDashMode::Play)
	{
		return;
	}
	const float W = AmrCardBox().GetSize().X, H = AmrCardBox().GetSize().Y;
	const FVector2f Size(Geometry.GetLocalSize());
	FVector2f At;
	const bool bSeen = Project(FVector(R->Pos.X, R->Pos.Y, R->Z), Geometry, At) && At.X > 0.0f && At.Y > 0.0f && At.X < Size.X && At.Y < Size.Y;
	const FBox2f Card(AmrCardAt - FVector2f(24.0f), AmrCardAt + FVector2f(W + 24.0f, H + 24.0f));
	if (!bPlaceAmrCard && (!bSeen || !Card.IsInside(At)))
	{
		return;                                                // 버튼을 누르기 쉽게 AMR 이 카드에 가릴 때만 옮긴다
	}
	bPlaceAmrCard = false;
	AmrCardAt = FVector2f(500.0f, 206.0f);
	if (bSeen)
	{
		const float Left = 492.0f, Right = FMath::Max(Left, Size.X - 440.0f - W);     // 왼쪽과 오른쪽 패널 사이
		AmrCardAt.X = FMath::Clamp(At.X - 306.0f, Left, Right);
		AmrCardAt.Y = At.Y - 118.0f - H;
		if (AmrCardAt.Y < 70.0f)
		{
			// 위에 자리가 없으면 옆에
			AmrCardAt.Y = FMath::Clamp(At.Y - H * 0.5f, 70.0f, FMath::Max(70.0f, Size.Y - 236.0f - H));
			AmrCardAt.X = At.X + 80.0f <= Right ? FMath::Max(Left, At.X + 80.0f) : FMath::Clamp(At.X - 80.0f - W, Left, Right);
		}
		AmrCardAt.Y = FMath::Min(AmrCardAt.Y, FMath::Max(70.0f, Size.Y - 236.0f - H));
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
			+ DASH_CORNER(0.0f, 0.0f, 20.0f, 350.0f)[DashPanels::Events(Weak)]
			+ DASH_CORNER(1.0f, 0.0f, -20.0f, 70.0f)[DashPanels::YardStatus(Weak)]
			+ DASH_CORNER(0.0f, 1.0f, 20.0f, -18.0f)[DashPanels::Effect(Weak)]
			+ DASH_CORNER(1.0f, 1.0f, -20.0f, -18.0f)[DashPanels::Vehicle(Weak)]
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
	const TWeakPtr<STwinDashboard> Weak = SharedThis(this);
	return SNew(SDashCanvas)
		.OnPaint([Weak](const FDashPainter& P)
		{
			const FVector2f Size = P.Size();
			const TSharedPtr<STwinDashboard> D = Weak.Pin();
			if (D.IsValid() && !D->bHidden)
			{
				// 아래쪽 패널 자리. 비교 화면은 글이 많아 더 높고 짙다
				const bool bCompare = D->Mode == EDashMode::Compare;
				const float H = bCompare ? 470.0f : 270.0f;
				P.Gradient(FVector2f(0.0f, Size.Y - H), FVector2f(Size.X, H), {TPair<float, FLinearColor>(0.0f, Black(0.0f)), TPair<float, FLinearColor>(0.18f, Black(bCompare ? 0.62f : 0.4f)), TPair<float, FLinearColor>(1.0f, Black(bCompare ? 0.7f : 0.45f))}, false, 1);
			}
			using FStop = TPair<float, FLinearColor>;
			P.Gradient(FVector2f::ZeroVector, Size, {FStop(0.0f, Black(0.84f)), FStop(0.36f, Black(0.0f)), FStop(0.74f, Black(0.0f)), FStop(1.0f, Black(0.72f))}, true);
			P.Gradient(FVector2f::ZeroVector, Size, {FStop(0.0f, Black(0.62f)), FStop(0.13f, Black(0.0f)), FStop(0.66f, Black(0.0f)), FStop(1.0f, Black(0.86f))}, false, 1);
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
	// 재생과 시각을 바꾸는 단추. 이벤트 입력과 비교 화면에서는 쓸 수 없다
	const auto Drive = [Self, WithFactory](EIcon Kind, TFunction<void(ATwinFactory&)> Fn, bool bOn = false)
	{
		const TSharedRef<SWidget> Made = Button(Icon(Kind), WithFactory([Self, Fn](ATwinFactory& F)
		{
			const TSharedPtr<STwinDashboard> D = Self();
			if (D.IsValid() && D->BeginDrive())
			{
				Fn(F);
			}
		}), bOn, EButton::Normal, FMargin(1.0f));
		Made->SetEnabled(TAttribute<bool>::CreateLambda([Self, Kind]()
		{
			const TSharedPtr<STwinDashboard> D = Self();
			const ATwinFactory* F = D.IsValid() ? D->Factory() : nullptr;
			return F && D->CanDrive() && (Kind != EIcon::End || D->NextStop() >= 0.0);
		}));
		return Made;
	};
	const auto Speed = [Self, WithFactory](float Value)
	{
		return Button(FText::FromString(FString::Printf(TEXT("%g×"), Value)), WithFactory([Value](ATwinFactory& F) { F.TimeScale = Value; }),
			TAttribute<bool>::CreateLambda([Self, Value]()
			{
				const TSharedPtr<STwinDashboard> D = Self();
				return D.IsValid() && D->Snap().bReady && FMath::IsNearlyEqual(D->Snap().TimeScale, Value, 0.01f);
			}), EButton::Normal, 12.5f, FMargin(11.0f, 0.0f));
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
		}), EButton::Normal, 12.5f, FMargin(11.0f, 0.0f));
	};
	const FMargin Gap(0.0f, 0.0f, 18.0f, 0.0f);
	const FString Scenario = GetDefault<UTwinDashboardSettings>()->ScenarioId + TEXT(" ") + GetDefault<UTwinDashboardSettings>()->ScenarioName;
	const auto HasEvents = [Self](bool bAny)
	{
		return TAttribute<EVisibility>::CreateLambda([Self, bAny]()
		{
			const TSharedPtr<STwinDashboard> D = Self();
			return (D.IsValid() && D->Snap().bReady && !D->Snap().Events.IsEmpty()) == bAny ? EVisibility::SelfHitTestInvisible : EVisibility::Collapsed;
		});
	};

	return SNew(SBorder)
		.BorderImage(WhiteBrush())
		.BorderBackgroundColor(FLinearColor::Transparent)
		.Padding(0.0f)
		.OnMouseButtonDown_Lambda([](const FGeometry&, const FPointerEvent&) { return FReply::Handled(); })
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot().FillHeight(1.0f).Padding(FMargin(20.0f, 0.0f))
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(Gap)
				[
					SNew(SVerticalBox)
					+ SVerticalBox::Slot().AutoHeight()
					[
						Text(LOCTEXT("Title", "야적장 주차 최적화 시뮬레이션"), 15.5f, FSlateColor(FLinearColor::White), true)
					]
					+ SVerticalBox::Slot().AutoHeight()
					[
						// 적용한 이벤트가 있으면 시나리오 이름을 제목 아래로 내리고 그 자리에 단추를 둔다. 1680 에서도 타임라인이 좁아지지 않게
						SNew(SHorizontalBox)
						.Visibility(HasEvents(true))
						+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0.0f, 0.0f, 10.0f, 0.0f)[Text(Scenario, 12.0f, Sub())]
						+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
						[
							Text(TAttribute<FText>::CreateLambda([Self]()
							{
								const TSharedPtr<STwinDashboard> D = Self();
								return FText::FromString(D.IsValid() ? AppliedText(D->Snap()) : FString());
							}), 12.0f, FSlateColor(Mark()), true)
						]
					]
				]
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(Gap)
				[
					SNew(SBox).Visibility(HasEvents(false))[Text(Scenario, 12.5f, Sub())]
				]
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(Gap)
				[
					SNew(SBox).HeightOverride(28.0f)
					.Visibility(HasEvents(true))
					.IsEnabled_Lambda([Self]() { const TSharedPtr<STwinDashboard> D = Self(); return D.IsValid() && D->CanDrive(); })
					[Button(LOCTEXT("TopNew", "새 시나리오"), [Self]()
						{
							const TSharedPtr<STwinDashboard> D = Self();
							if (D.IsValid() && D->CanDrive() && !D->IsSettling())
							{
								if (D->GetMode() == EDashMode::Map)
								{
									D->CloseMap();
								}
								D->NewScenario();
							}
						}, false, EButton::Normal, 12.5f, FMargin(11.0f, 0.0f))]
				]
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(Gap)
				[
					BuildClock()
				]
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(Gap)
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().AutoWidth().Padding(0.0f, 0.0f, 4.0f, 0.0f)
					[
						Drive(EIcon::Restart, [](ATwinFactory& F) { F.Restart(); })
					]
					+ SHorizontalBox::Slot().AutoWidth().Padding(0.0f, 0.0f, 4.0f, 0.0f)
					[
						SNew(SOverlay)
						+ SOverlay::Slot()
						[
							SNew(SBox).Visibility_Lambda([Self]() { const TSharedPtr<STwinDashboard> D = Self(); return D.IsValid() && D->Snap().bPaused ? EVisibility::Visible : EVisibility::Collapsed; })
							[
								Drive(EIcon::Play, [](ATwinFactory& F) { F.bPaused = false; }, true)
							]
						]
						+ SOverlay::Slot()
						[
							SNew(SBox).Visibility_Lambda([Self]() { const TSharedPtr<STwinDashboard> D = Self(); return D.IsValid() && !D->Snap().bPaused ? EVisibility::Visible : EVisibility::Collapsed; })
							[
								Drive(EIcon::Pause, [](ATwinFactory& F) { F.bPaused = true; })
							]
						]
					]
					+ SHorizontalBox::Slot().AutoWidth()
					[
						Drive(EIcon::End, [Self](ATwinFactory& F)
						{
							const TSharedPtr<STwinDashboard> D = Self();
							const double Stop = D.IsValid() ? D->NextStop() : -1.0;
							if (Stop >= 0.0)
							{
								D->SeekTo(Stop);
							}
						})
					]
				]
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(Gap)
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().AutoWidth().Padding(0.0f, 0.0f, 4.0f, 0.0f)[SNew(SBox).HeightOverride(28.0f)[Speed(1.0f)]]
					+ SHorizontalBox::Slot().AutoWidth().Padding(0.0f, 0.0f, 4.0f, 0.0f)[SNew(SBox).HeightOverride(28.0f)[Speed(4.0f)]]
					+ SHorizontalBox::Slot().AutoWidth().Padding(0.0f, 0.0f, 4.0f, 0.0f)[SNew(SBox).HeightOverride(28.0f)[Speed(16.0f)]]
					+ SHorizontalBox::Slot().AutoWidth()[SNew(SBox).HeightOverride(28.0f)[Speed(60.0f)]]
				]
				+ SHorizontalBox::Slot().FillWidth(1.0f).VAlign(VAlign_Top).Padding(FMargin(0.0f, 12.0f, 18.0f, 0.0f))
				[
					BuildTimeline()
				]
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0.0f, 0.0f, 6.0f, 0.0f)
				[
					Text(LOCTEXT("Camera", "카메라"), 12.0f, FSlateColor(Sub()))
				]
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0.0f, 0.0f, 4.0f, 0.0f)[SNew(SBox).HeightOverride(28.0f)[Place(ETwinPlace::Factory, LOCTEXT("GoFactory", "공장 내부"))]]
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0.0f, 0.0f, 4.0f, 0.0f)[SNew(SBox).HeightOverride(28.0f)[Place(ETwinPlace::LineOff, LOCTEXT("GoDoor", "완성차 출구"))]]
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0.0f, 0.0f, 4.0f, 0.0f)[SNew(SBox).HeightOverride(28.0f)[Place(ETwinPlace::Yard, LOCTEXT("GoYard", "야적장"))]]
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(Gap)[SNew(SBox).HeightOverride(28.0f)[Place(ETwinPlace::Pier, LOCTEXT("GoPier", "선적부두"))]]
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0.0f, 0.0f, 6.0f, 0.0f)
				[
					// 다 잰 결과가 생기면 나온다. 패널을 숨겨도 열 수 있다
					SNew(SBox).HeightOverride(28.0f)
					.Visibility_Lambda([Self]() { const TSharedPtr<STwinDashboard> D = Self(); return D.IsValid() && !D->GetResults().IsEmpty() ? EVisibility::SelfHitTestInvisible : EVisibility::Collapsed; })
					.IsEnabled_Lambda([Self]() { const TSharedPtr<STwinDashboard> D = Self(); return D.IsValid() && D->CanDrive(); })
					[Button(LOCTEXT("TopSummary", "결과 요약"), [Self]()
						{
							const TSharedPtr<STwinDashboard> D = Self();
							if (!D.IsValid() || D->IsSettling())
							{
								return;
							}
							if (D->GetMode() == EDashMode::Summary)
							{
								D->CloseSummary();
							}
							else
							{
								D->ShowSummary();
							}
						},
						TAttribute<bool>::CreateLambda([Self]() { const TSharedPtr<STwinDashboard> D = Self(); return D.IsValid() && D->GetMode() == EDashMode::Summary; }),
						EButton::Normal, 12.5f, FMargin(11.0f, 0.0f))]
				]
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(Gap)
				[
					SNew(SBox).HeightOverride(28.0f)
					.IsEnabled_Lambda([Self]() { const TSharedPtr<STwinDashboard> D = Self(); return D.IsValid() && !D->Snap().bDigitalChanging; })
					[Button(LOCTEXT("Digital", "디지털 전환"), WithFactory([](ATwinFactory& F) { F.SetDigitalView(!F.IsDigitalView()); }),
						TAttribute<bool>::CreateLambda([Self]() { const TSharedPtr<STwinDashboard> D = Self(); return D.IsValid() && D->Snap().bDigital; }),
						EButton::Normal, 12.5f, FMargin(11.0f, 0.0f))]
				]
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
				[
					SNew(SBox).HeightOverride(28.0f)
					.IsEnabled_Lambda([Self]() { const TSharedPtr<STwinDashboard> D = Self(); return D.IsValid() && (D->GetMode() == EDashMode::Play || D->GetMode() == EDashMode::Map); })
					[Button(
						TSharedRef<SWidget>(SNew(SHorizontalBox)
						+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0.0f, 0.0f, 6.0f, 0.0f)
						[
							Text(TAttribute<FText>::CreateLambda([Self]()
							{
								const TSharedPtr<STwinDashboard> D = Self();
								return D.IsValid() && D->GetMode() == EDashMode::Map ? LOCTEXT("CloseMap", "지도 닫기") : LOCTEXT("HidePanels", "패널 숨기기");
							}), 12.5f)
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
									D->CloseMap();
								}
								else
								{
									D->TogglePanels();
								}
							}
						},
						TAttribute<bool>::CreateLambda([Self]() { const TSharedPtr<STwinDashboard> D = Self(); return D.IsValid() && D->ArePanelsHidden(); }),
						EButton::Normal, FMargin(11.0f, 0.0f))]
				]
			]
			+ SVerticalBox::Slot().AutoHeight()[HRule(White(0.22f))]
		];
}

TSharedRef<SWidget> STwinDashboard::BuildClock()
{
	const TWeakPtr<STwinDashboard> Weak = SharedThis(this);
	const auto Shown = [Weak](bool bOpen)
	{
		return TAttribute<EVisibility>::CreateLambda([Weak, bOpen]()
		{
			const TSharedPtr<STwinDashboard> D = Weak.Pin();
			return D.IsValid() && D->bGoOpen == bOpen ? EVisibility::SelfHitTestInvisible : EVisibility::Collapsed;
		});
	};
	const auto Number = [this, Weak](int32 I)
	{
		return Box(
			SNew(SBox).WidthOverride(22.0f)
			[
				SAssignNew(GoBoxes[I], SEditableText)
				.Font(Font(14.0f))
				.ColorAndOpacity(FSlateColor(Ink()))
				.Justification(ETextJustify::Center)
				.SelectAllTextWhenFocused(true)
				.ClearKeyboardFocusOnCommit(false)
				.OnIsTypedCharValid_Lambda([](const TCHAR C) { return C >= TEXT('0') && C <= TEXT('9'); })
				.OnTextChanged_Lambda([Weak, I](const FText& Value)
				{
					// 붙여 넣은 글에서도 숫자 두 자리만 남긴다
					FString Digits;
					for (const TCHAR C : Value.ToString())
					{
						if (C >= TEXT('0') && C <= TEXT('9') && Digits.Len() < 2)
						{
							Digits.AppendChar(C);
						}
					}
					const TSharedPtr<STwinDashboard> D = Weak.Pin();
					if (D.IsValid() && D->GoBoxes[I].IsValid() && Digits != Value.ToString())
					{
						D->GoBoxes[I]->SetText(FText::FromString(Digits));
					}
				})
				.OnTextCommitted_Lambda([Weak](const FText&, ETextCommit::Type How)
				{
					const TSharedPtr<STwinDashboard> D = Weak.Pin();
					if (D.IsValid() && How == ETextCommit::OnEnter)
					{
						D->GoToTyped();
					}
				})
				.OnKeyDownHandler_Lambda([Weak, I](const FGeometry&, const FKeyEvent& Event)
				{
					const TSharedPtr<STwinDashboard> D = Weak.Pin();
					const FKey Key = Event.GetKey();
					if (D.IsValid() && Key == EKeys::Escape)
					{
						D->CloseGoTo();
						return FReply::Handled();
					}
					if (D.IsValid() && Key == EKeys::Tab)
					{
						const int32 Next = (I + (Event.IsShiftDown() ? 2 : 1)) % 3;
						return FReply::Handled().SetUserFocus(D->GoBoxes[Next].ToSharedRef(), EFocusCause::Navigation);
					}
					const bool bEdit = Key == EKeys::Enter || Key == EKeys::BackSpace || Key == EKeys::Delete || Key == EKeys::Left || Key == EKeys::Right
						|| Key == EKeys::Home || Key == EKeys::End || Event.IsControlDown() || Event.IsCommandDown();
					// 글자는 OnKeyChar 로 따로 들어온다. 여기서 받아 두어야 1~4, P 같은 단축키로 넘어가지 않는다
					return bEdit ? FReply::Unhandled() : FReply::Handled();
				})
			],
			White(0.06f), White(0.4f), FMargin(4.0f, 4.0f));
	};
	return SNew(SHorizontalBox)
		+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0.0f, 0.0f, 8.0f, 0.0f)
		[
			SNew(SBox).MinDesiredWidth(134.0f)
			[
				SNew(SOverlay)
				+ SOverlay::Slot().VAlign(VAlign_Center)
				[
					SNew(SBox).Visibility(Shown(false))
					[
						Text(TAttribute<FText>::CreateLambda([Weak]()
						{
							const TSharedPtr<STwinDashboard> D = Weak.Pin();
							return FText::FromString(D.IsValid() && D->Snap().bReady ? Clock(D->Snap().T) : FString());
						}), 19.0f, FSlateColor(Ink()), true)
					]
				]
				+ SOverlay::Slot().HAlign(HAlign_Left).VAlign(VAlign_Center)
				[
					SNew(SBox).Visibility(Shown(true))
					[
						SNew(SHorizontalBox)
						+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0.0f, 0.0f, 3.0f, 0.0f)[Text(FString(TEXT("D+")), 14.0f)]
						+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0.0f, 0.0f, 6.0f, 0.0f)[Number(0)]
						+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[Number(1)]
						+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(3.0f, 0.0f)[Text(FString(TEXT(":")), 14.0f)]
						+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[Number(2)]
					]
				]
			]
		]
		+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
		[
			SNew(SBox).HeightOverride(28.0f)
			.Visibility_Lambda([Weak]()
			{
				const TSharedPtr<STwinDashboard> D = Weak.Pin();
				const ATwinFactory* F = D.IsValid() ? D->Factory() : nullptr;
				return F && F->IsSimulation() ? EVisibility::SelfHitTestInvisible : EVisibility::Collapsed;      // 실시간 모드에는 없다
			})
			.IsEnabled_Lambda([Weak]() { const TSharedPtr<STwinDashboard> D = Weak.Pin(); return D.IsValid() && D->Snap().bReady && D->CanDrive(); })
			[
				Button(LOCTEXT("GoTo", "이동"), [Weak]()
				{
					if (const TSharedPtr<STwinDashboard> D = Weak.Pin())
					{
						if (D->bGoOpen)
						{
							D->GoToTyped();
						}
						else
						{
							D->OpenGoTo();
						}
					}
				}, TAttribute<bool>::CreateLambda([Weak]() { const TSharedPtr<STwinDashboard> D = Weak.Pin(); return D.IsValid() && D->bGoOpen; }),
				EButton::Normal, 12.5f, FMargin(11.0f, 0.0f))
			]
		];
}

void STwinDashboard::OpenGoTo()
{
	if (!CanDrive() || !Snap().bReady)
	{
		return;
	}
	const int64 Now = FMath::FloorToInt64(FMath::Max(Snap().T, 0.0));
	const int64 Parts[3] = {Now / 86400, Now / 3600 % 24, Now / 60 % 60};
	for (int32 I = 0; I < 3; ++I)
	{
		GoBoxes[I]->SetText(FText::FromString(I == 0 ? FString::Printf(TEXT("%lld"), Parts[I]) : FString::Printf(TEXT("%02lld"), Parts[I])));
	}
	bGoOpen = true;
	GoFocusIn = 2;
}

void STwinDashboard::CloseGoTo()
{
	bGoOpen = false;
	GoFocusIn = 0;
	for (const TSharedPtr<SEditableText>& Each : GoBoxes)
	{
		if (Each.IsValid() && Each->HasKeyboardFocus())
		{
			FSlateApplication::Get().SetAllUserFocusToGameViewport();      // 단축키를 다시 쓸 수 있게
			break;
		}
	}
}

void STwinDashboard::GoToTyped()
{
	int32 Parts[3] = {0, 0, 0};
	bool bAny = false;
	for (int32 I = 0; I < 3; ++I)
	{
		const FString Value = GoBoxes[I]->GetText().ToString();
		bAny |= !Value.IsEmpty();
		Parts[I] = FCString::Atoi(*Value);                 // 빈 칸은 0
	}
	if (!bAny || !BeginDrive())
	{
		return;
	}
	CloseGoTo();
	const FDashSnapshot& S = Snap();
	const double T = Parts[0] * 86400.0 + FMath::Min(Parts[1], 23) * 3600.0 + FMath::Min(Parts[2], 59) * 60.0;
	SeekTo(FMath::Clamp(T, S.TimelineStart, S.TimelineEnd));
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
			P.Box(FVector2f(0.0f, 10.0f), FVector2f(W, 3.0f), White(0.28f));
			P.Box(FVector2f(0.0f, 10.0f), FVector2f(X(S.T), 3.0f), Accent());
			for (const FDashMarker& M : S.Markers)
			{
				P.Box(FVector2f(X(M.T) - 1.0f, 3.0f), FVector2f(2.0f, 16.0f), M.Color, 1);
			}
			const double Step = TickHours(Span) * 3600.0;
			const FSlateFontInfo Small = Font(10.0f);
			for (double T = FMath::CeilToDouble(S.TimelineStart / Step) * Step; T <= S.TimelineEnd + 1.0; T += Step)
			{
				P.Text(FVector2f(X(T), 20.0f), TimeOfDay(T), Small, Hex(0x9AA3AF), 0.5f);
			}
			P.Circle(FVector2f(X(S.T), 11.5f), 6.5f, FLinearColor::White, 2);
		})
		.OnClick([Weak, Width](const FVector2f& At)
		{
			const TSharedPtr<STwinDashboard> D = Weak.Pin();
			if (!D.IsValid() || !D->Snap().bReady || At.Y > 22.0f || !D->BeginDrive())
			{
				return false;
			}
			const FDashSnapshot& S = D->Snap();
			D->SeekTo(FMath::Lerp(S.TimelineStart, S.TimelineEnd, FMath::Clamp(static_cast<double>(At.X / *Width), 0.0, 1.0)));
			return true;
		});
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
		if (!Factory || !Factory->IsReady() || !DashboardOf(W) || DashboardOf(W)->IsBusy())
		{
			return true;                                    // 공장과 화면이 준비될 때까지, 되감는 중이면 다 갈 때까지 기다린다
		}
		const double Now = FPlatformTime::Seconds();
		while (Next < Steps.Num() && Now >= WaitUntil && !DashboardOf(W)->IsBusy())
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
	TEXT("대시보드. show | hide | toggle | map | find | event | request | preview | apply | cancel | undo | dump | finish | summary [번호] | close | seek <초> | export | rerun | new | play | amr | fake on/off | run <명령; wait 초; shot 이름; quit>"),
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
			if (Joined.StartsWith(TEXT("@")))
			{
				// run @이름: Saved/Dashboard/이름 에 한 줄에 하나씩 적은 명령
				FFileHelper::LoadFileToStringArray(Script->Steps, *FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("Dashboard"), Joined.Mid(1).TrimStartAndEnd()));
			}
			else
			{
				Joined.ParseIntoArray(Script->Steps, TEXT(";"), true);
			}
			FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Script](float Delta) { return Script->Tick(Delta); }));
			return;
		}
		if (Verb == TEXT("fake"))
		{
			// fake on | off: 서버에 닿지 않을 때 가짜 응답을 쓸지. 이번 실행에만 쓰고 저장하지 않는다
			bool& bFake = GetMutableDefault<UTwinDashboardSettings>()->bFakeWhenOffline;
			if (Args.Num() > 1)
			{
				bFake = Args[1].ToLower() == TEXT("on");
			}
			UE_LOG(LogTitanic, Display, TEXT("서버에 닿지 않을 때: %s"), bFake ? TEXT("가짜 응답") : TEXT("연결 실패로 표시"));
			return;
		}
		STwinDashboard* Dashboard = DashboardOf(World);
		if (!Dashboard)
		{
			UE_LOG(LogTitanic, Warning, TEXT("대시보드가 없습니다 (게임 실행 중에 쓰세요)."));
			return;
		}
		if (Dashboard->IsBusy())
		{
			UE_LOG(LogTitanic, Warning, TEXT("시각을 옮기는 중이라 받지 않았습니다: %s"), *Verb);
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
			// event zone A4 [비율] [시간] | event amr AMR-B17 [AMR-B18 ...] | event delay F2 [대수] [지연 시간]. 구역과 공장은 B1,B2 처럼 여러 개. 시작은 lead <시간 뒤>
			const FString Kind = Args.Num() > 1 ? Args[1].ToLower() : FString(TEXT("zone"));
			FDashEventInput& D = Dashboard->Draft;
			const auto Ids = [&Args](TArray<FString>& Out)
			{
				if (Args.Num() > 2)
				{
					TArray<FString> Parts;
					Args[2].ToUpper().ParseIntoArray(Parts, TEXT(","), true);
					Out.Reset();
					for (const FString& Id : Parts)
					{
						Out.AddUnique(Id);
					}
					Out.Sort();
				}
			};
			if (Kind == TEXT("amr"))
			{
				Dashboard->OpenEventInput(static_cast<int32>(EDashEvent::AmrFault));
				D.Amrs.Reset();
				for (int32 I = 2; I < Args.Num(); ++I)
				{
					D.Amrs.Add(Args[I].ToUpper());
				}
			}
			else if (Kind == TEXT("delay"))
			{
				Dashboard->OpenEventInput(static_cast<int32>(EDashEvent::DeliveryDelay));
				Ids(D.Factories);
				D.Count = Args.Num() > 3 ? FCString::Atoi(*Args[3]) : D.Count;
				D.DelayS = Args.Num() > 4 ? FCString::Atof(*Args[4]) * 3600.0 : D.DelayS;
			}
			else
			{
				Dashboard->OpenEventInput(static_cast<int32>(EDashEvent::ZoneClosed));
				Ids(D.Zones);
				D.Amount = Args.Num() > 3 ? FCString::Atof(*Args[3]) : D.Amount;
				D.DurationS = Args.Num() > 4 ? FCString::Atof(*Args[4]) * 3600.0 : D.DurationS;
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
		else if (Verb == TEXT("undo"))
		{
			Dashboard->UndoApply();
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
			// summary 2 면 지난 결과 가운데 최근부터 두 번째
			Dashboard->ShowSummary();
			if (Args.Num() > 1)
			{
				Dashboard->ViewResult(FCString::Atoi(*Args[1]) - 1);
			}
		}
		else if (Verb == TEXT("seek") && Args.Num() > 1)
		{
			// 타임라인을 누른 것과 같다
			if (Dashboard->BeginDrive())
			{
				Dashboard->SeekTo(FCString::Atod(*Args[1]));
			}
		}
		else if (Verb == TEXT("close"))
		{
			Dashboard->CloseSummary();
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
		else if (Verb == TEXT("amr"))
		{
			// amr AMR-B17 이면 그 AMR 의 카드, 이름이 없으면 닫는다. amr go 는 카메라 이동
			if (Args.Num() > 1 && Args[1].ToLower() == TEXT("go"))
			{
				Dashboard->LookAtAmr();
			}
			else
			{
				Dashboard->SelectAmr(Args.Num() > 1 ? Args[1].ToUpper() : FString());
			}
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