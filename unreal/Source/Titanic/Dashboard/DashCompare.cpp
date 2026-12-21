#include "Dashboard/DashCompare.h"

#include "Dashboard/DashCommon.h"
#include "Dashboard/DashOrder.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SConstraintCanvas.h"
#include "Widgets/SOverlay.h"

#define LOCTEXT_NAMESPACE "DashCompare"

using namespace DashUi;

// 이름이 다른 파일의 도구와 겹치지 않게 (unity 빌드)
namespace DashCompareDetail
{
using FDash = TSharedPtr<STwinDashboard>;

// 걸리는 시간. 0 도 "0분" 으로
FString Dur(double Seconds)
{
	return FMath::Abs(Seconds) < 30.0 ? FString(TEXT("0분")) : Duration(Seconds);
}

// 한 줄: 왼쪽 이름, 오른쪽 값
TSharedRef<SWidget> Pair(const FText& Label, const TAttribute<FText>& Value, float Px = 13.5f, const TAttribute<FSlateColor>& Color = FSlateColor(Ink()))
{
	return SNew(SHorizontalBox)
		+ SHorizontalBox::Slot().FillWidth(1.0f).VAlign(VAlign_Center)[Text(Label, Px, FSlateColor(Sub()))]
		+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[Text(Value, Px, Color, true)];
}

TAttribute<FText> Of(const FOwner& Owner, TFunction<FString(STwinDashboard&)> Fn)
{
	return TAttribute<FText>::CreateLambda([Owner, Fn]()
	{
		const FDash D = Owner.Pin();
		return D.IsValid() && D->Snap().bReady ? FText::FromString(Fn(*D)) : FText::GetEmpty();
	});
}

TAttribute<EVisibility> When(const FOwner& Owner, TFunction<bool(STwinDashboard&)> Fn)
{
	return TAttribute<EVisibility>::CreateLambda([Owner, Fn]()
	{
		const FDash D = Owner.Pin();
		return D.IsValid() && D->Snap().bReady && Fn(*D) ? EVisibility::Visible : EVisibility::Collapsed;
	});
}

TAttribute<bool> On(const FOwner& Owner, TFunction<bool(STwinDashboard&)> Fn)
{
	return TAttribute<bool>::CreateLambda([Owner, Fn]()
	{
		const FDash D = Owner.Pin();
		return D.IsValid() && Fn(*D);
	});
}

TFunction<void()> Do(const FOwner& Owner, TFunction<void(STwinDashboard&)> Fn)
{
	return [Owner, Fn]()
	{
		if (const FDash D = Owner.Pin())
		{
			Fn(*D);
		}
	};
}

// 입력 창 왼쪽의 소제목
TSharedRef<SWidget> Label(const FText& Value)
{
	return SNew(SBox).Padding(FMargin(0.0f, 14.0f, 0.0f, 7.0f))[Text(Value, 13.0f, FSlateColor(Sub()), true)];
}

FString PeriodText(const FDashEventInput& E, double T)
{
	if (E.DurationS < 0.0)
	{
		return TEXT("종료 시까지");
	}
	return FString::Printf(TEXT("%s · %s까지"), *Dur(E.DurationS), *TimeOfDay(T + E.DurationS));
}

FString TargetText(const FDashEventInput& E)
{
	switch (E.Kind)
	{
	case EDashEvent::ZoneClosed:
		return E.Amount >= 1.0f ? FString::Printf(TEXT("%s 구역 전체"), *E.Zone) : FString::Printf(TEXT("%s 구역 %d%%"), *E.Zone, FMath::RoundToInt32(E.Amount * 100.0f));
	case EDashEvent::AmrFault:
		return E.Amrs.IsEmpty() ? FString(TEXT("-")) : E.Amrs.Num() == 1 ? E.Amrs[0] : FString::Printf(TEXT("%s 외 %d대"), *E.Amrs[0], E.Amrs.Num() - 1);
	default:
		return FString::Printf(TEXT("%s 공장 %d대"), *E.Factory, E.Count);
	}
}

const TCHAR* KindName(EDashEvent Kind)
{
	switch (Kind)
	{
	case EDashEvent::ZoneClosed: return TEXT("야적장 사용 불가");
	case EDashEvent::AmrFault: return TEXT("AMR 고장");
	default: return TEXT("출고 지연");
	}
}

// 구역에서 Amount 만큼 막는 열의 칸 (DashOrder 의 ClosedSlots 와 같은 규칙, 스냅숏으로)
TArray<int32> ClosedOf(const FDashSnapshot& S, const FString& ZoneId, float Amount)
{
	TArray<int32> Out;
	const int32 Z = S.Zones.IndexOfByPredicate([&ZoneId](const FDashZone& Zone) { return Zone.Id == ZoneId; });
	if (!S.ZoneBands.IsValidIndex(Z))
	{
		return Out;
	}
	TArray<int32> Columns;
	for (const FDashBand& Band : S.ZoneBands[Z])
	{
		for (const FDashColumn& Column : Band.Columns)
		{
			Columns.AddUnique(Column.Number);
		}
	}
	Columns.Sort();
	const int32 Keep = FMath::Clamp(FMath::CeilToInt32(Columns.Num() * FMath::Clamp(Amount, 0.0f, 1.0f) - 1e-3f), 0, Columns.Num());
	for (const FDashBand& Band : S.ZoneBands[Z])
	{
		for (const FDashColumn& Column : Band.Columns)
		{
			if (Keep > 0 && Column.Number <= Columns[Keep - 1])
			{
				Out.Append(Column.Slots);
			}
		}
	}
	return Out;
}

// 야적장 그림. 이벤트 대상을 강조한다
TSharedRef<SWidget> TargetMap(const FOwner& Owner)
{
	const TSharedRef<FMapView> View = MakeShared<FMapView>();
	return SNew(SDashCanvas)
		.OnPaint([Owner, View](const FDashPainter& P)
		{
			const FDash D = Owner.Pin();
			P.Box(FVector2f::ZeroVector, P.Size(), Hex(0x0E1722, 0.9f));
			if (!D.IsValid() || !D->Snap().bReady || !D->Snap().MapBounds.bIsValid)
			{
				return;
			}
			const FDashSnapshot& S = D->Snap();
			const FDashEventInput& E = D->Draft;
			View->Fit(S.MapBounds, P.Size(), 10.0f);
			const auto Screen = [&View](const TArray<FVector2f>& Points)
			{
				TArray<FVector2f> Out;
				for (const FVector2f& Q : Points)
				{
					Out.Add(View->ToScreen(Q));
				}
				return Out;
			};
			for (const FDashShip& Ship : S.Ships)
			{
				P.Poly(Screen(Ship.Outline), Hex(0xE8ECF2), 1);
			}
			const FSlateFontInfo ZoneFont = Font(11.0f, true);
			for (const FDashZone& Zone : S.Zones)
			{
				TArray<FVector2f> Hull = Screen(Zone.Hull);
				if (Hull.Num() < 3)
				{
					continue;
				}
				const bool bTarget = E.Kind == EDashEvent::ZoneClosed && Zone.Id == E.Zone;
				P.Poly(Hull, bTarget ? Hex(0x3A2A12) : Zone.bClosed ? Hex(0x3A1F24) : Hex(0x22324A), 1);
				Hull.Add(FVector2f(Hull[0]));
				P.Lines(Hull, bTarget ? Accent() : White(0.25f), bTarget ? 2.0f : 1.0f, 2);
				P.Text(View->ToScreen(Zone.Center) - FVector2f(0.0f, 7.0f), Zone.Id, ZoneFont, bTarget ? Accent() : Sub(), 0.5f, true, 3);
			}
			if (E.Kind == EDashEvent::ZoneClosed)
			{
				// 막는 칸
				for (const int32 Slot : ClosedOf(S, E.Zone, E.Amount))
				{
					if (S.SlotPos.IsValidIndex(Slot))
					{
						P.Box(View->ToScreen(S.SlotPos[Slot]) - FVector2f(1.0f), FVector2f(2.0f), Fault(), 3);
					}
				}
			}
			else if (E.Kind == EDashEvent::AmrFault)
			{
				for (const FDashRobot& R : S.Robots)
				{
					const bool bDown = E.Amrs.Contains(R.Id);
					const FVector2f At = View->ToScreen(R.Pos);
					P.Circle(At, bDown ? 4.0f : 2.5f, bDown ? Fault() : RobotColor(R.State), 3);
					if (bDown)
					{
						// 이름은 고른 차례대로 오른쪽 위에 한 줄씩
						P.Ring(At, 8.0f, Fault(), 1.5f, 4);
						const int32 Order = E.Amrs.IndexOfByKey(R.Id);
						const FVector2f Note(P.Size().X - 150.0f, 10.0f + Order * 16.0f);
						if (Order < 8)
						{
							P.Lines({At, Note + FVector2f(-4.0f, 7.0f)}, Hex(0xEF5350, 0.5f), 1.0f, 3);
							P.Text(Note, R.Id, ZoneFont, Hex(0xFFD0CE), 0.0f, true, 4);
						}
					}
				}
			}
		});
}

TSharedRef<SWidget> KindButtons(const FOwner& Owner)
{
	TSharedRef<SHorizontalBox> Row = SNew(SHorizontalBox);
	for (int32 K = 0; K < 3; ++K)
	{
		const EDashEvent Kind = static_cast<EDashEvent>(K);
		Row->AddSlot().FillWidth(1.0f).Padding(K < 2 ? FMargin(0.0f, 0.0f, 6.0f, 0.0f) : FMargin(0.0f))
			[
				Button(FText::FromString(KindName(Kind)), Do(Owner, [K](STwinDashboard& D) { D.OpenEventInput(K); }),
					On(Owner, [Kind](STwinDashboard& D) { return D.Draft.Kind == Kind; }), EButton::Normal, 14.0f, FMargin(10.0f, 9.0f))
			];
	}
	return Row;
}

TSharedRef<SWidget> ZoneButtons(const FOwner& Owner)
{
	TSharedRef<SVerticalBox> Rows = SNew(SVerticalBox);
	static const TCHAR* Lots[] = {TEXT("A"), TEXT("B"), TEXT("C")};
	for (int32 L = 0; L < 3; ++L)
	{
		TSharedRef<SHorizontalBox> Row = SNew(SHorizontalBox);
		for (int32 N = 1; N <= 6; ++N)
		{
			const FString Id = FString::Printf(TEXT("%s%d"), Lots[L], N);
			Row->AddSlot().FillWidth(1.0f).Padding(N < 6 ? FMargin(0.0f, 0.0f, 4.0f, 0.0f) : FMargin(0.0f))
				[
					Button(FText::FromString(Id), Do(Owner, [Id](STwinDashboard& D) { D.Draft.Zone = Id; }),
						On(Owner, [Id](STwinDashboard& D) { return D.Draft.Zone == Id; }), EButton::Normal, 13.0f, FMargin(4.0f, 6.0f))
				];
		}
		Rows->AddSlot().AutoHeight().Padding(0.0f, 0.0f, 0.0f, 4.0f)[Row];
	}
	return Rows;
}

// 고를 값 몇 개를 단추로
template <typename T>
TSharedRef<SWidget> Choices(const FOwner& Owner, const TArray<TPair<FString, T>>& Items, TFunction<T&(FDashEventInput&)> Field)
{
	TSharedRef<SHorizontalBox> Row = SNew(SHorizontalBox);
	for (int32 I = 0; I < Items.Num(); ++I)
	{
		const T Value = Items[I].Value;
		Row->AddSlot().FillWidth(1.0f).Padding(I + 1 < Items.Num() ? FMargin(0.0f, 0.0f, 4.0f, 0.0f) : FMargin(0.0f))
			[
				Button(FText::FromString(Items[I].Key), Do(Owner, [Field, Value](STwinDashboard& D) { Field(D.Draft) = Value; }),
					On(Owner, [Field, Value](STwinDashboard& D) { return FMath::IsNearlyEqual(static_cast<double>(Field(D.Draft)), static_cast<double>(Value)); }),
					EButton::Normal, 12.5f, FMargin(4.0f, 6.0f))
			];
	}
	return Row;
}

// 시작: 지금 또는 몇 시간 뒤 (start_s = base_s + 고른 값)
FString StartText(double BaseS, double LeadS)
{
	return LeadS <= 0.0 ? FString::Printf(TEXT("%s (지금)"), *TimeOfDay(BaseS)) : FString::Printf(TEXT("%s (%s 뒤)"), *TimeOfDay(BaseS + LeadS), *Dur(LeadS));
}

TSharedRef<SWidget> LeadChoices(const FOwner& Owner)
{
	return Choices<double>(Owner, {{TEXT("지금"), 0.0}, {TEXT("1시간 뒤"), 3600.0}, {TEXT("2시간 뒤"), 7200.0}, {TEXT("3시간 뒤"), 3.0 * 3600.0},
		{TEXT("6시간 뒤"), 6.0 * 3600.0}}, [](FDashEventInput& E) -> double& { return E.LeadS; });
}

TSharedRef<SWidget> PeriodChoices(const FOwner& Owner)
{
	return Choices<double>(Owner, {{TEXT("1시간"), 3600.0}, {TEXT("3시간"), 3.0 * 3600.0}, {TEXT("6시간"), 6.0 * 3600.0}, {TEXT("12시간"), 12.0 * 3600.0},
		{TEXT("종료 시까지"), -1.0}}, [](FDashEventInput& E) -> double& { return E.DurationS; });
}

// AMR 고장: 로봇 단추. 아이디 차례로
TSharedRef<SWidget> RobotButtons(const FOwner& Owner)
{
	constexpr int32 PerRow = 11, MaxRows = 4;
	TSharedRef<SVerticalBox> Rows = SNew(SVerticalBox);
	const auto IdAt = [](STwinDashboard& D, int32 I)
	{
		TArray<FString> Ids;
		for (const FDashRobot& R : D.Snap().Robots)
		{
			Ids.Add(R.Id);
		}
		Ids.Sort();
		return Ids.IsValidIndex(I) ? Ids[I] : FString();
	};
	for (int32 Y = 0; Y < MaxRows; ++Y)
	{
		TSharedRef<SHorizontalBox> Row = SNew(SHorizontalBox);
		for (int32 X = 0; X < PerRow; ++X)
		{
			const int32 I = Y * PerRow + X;
			Row->AddSlot().FillWidth(1.0f).Padding(X + 1 < PerRow ? FMargin(0.0f, 0.0f, 3.0f, 0.0f) : FMargin(0.0f))
				[
					SNew(SBox).Visibility(When(Owner, [IdAt, I](STwinDashboard& D) { return !IdAt(D, I).IsEmpty(); }))
					[
						Button(Of(Owner, [IdAt, I](STwinDashboard& D) { return IdAt(D, I).Mid(4); }),
							Do(Owner, [IdAt, I](STwinDashboard& D)
							{
								const FString Id = IdAt(D, I);
								if (D.Draft.Amrs.Contains(Id))
								{
									D.Draft.Amrs.Remove(Id);
								}
								else if (!Id.IsEmpty())
								{
									D.Draft.Amrs.Add(Id);
								}
							}),
							On(Owner, [IdAt, I](STwinDashboard& D) { return D.Draft.Amrs.Contains(IdAt(D, I)); }), EButton::Normal, 11.5f, FMargin(2.0f, 4.0f))
					]
				];
		}
		Rows->AddSlot().AutoHeight().Padding(0.0f, 0.0f, 0.0f, 3.0f)[Row];
	}
	return Rows;
}

TSharedRef<SWidget> FactoryButtons(const FOwner& Owner)
{
	constexpr int32 Max = 6;
	TSharedRef<SHorizontalBox> Row = SNew(SHorizontalBox);
	for (int32 I = 0; I < Max; ++I)
	{
		const auto IdAt = [I](STwinDashboard& D) { return D.GetImpact().Factories.IsValidIndex(I) ? D.GetImpact().Factories[I] : FString(); };
		Row->AddSlot().FillWidth(1.0f).Padding(I + 1 < Max ? FMargin(0.0f, 0.0f, 4.0f, 0.0f) : FMargin(0.0f))
			[
				SNew(SBox).Visibility(When(Owner, [IdAt](STwinDashboard& D) { return !IdAt(D).IsEmpty(); }))
				[
					Button(Of(Owner, IdAt), Do(Owner, [IdAt](STwinDashboard& D) { D.Draft.Factory = IdAt(D); }),
						On(Owner, [IdAt](STwinDashboard& D) { return D.Draft.Factory == IdAt(D); }), EButton::Normal, 13.0f, FMargin(4.0f, 6.0f))
				]
			];
	}
	return Row;
}

TSharedRef<SWidget> EventFields(const FOwner& Owner)
{
	const auto Is = [Owner](EDashEvent Kind) { return When(Owner, [Kind](STwinDashboard& D) { return D.Draft.Kind == Kind; }); };
	return SNew(SVerticalBox)
		// 야적장 사용 불가
		+ SVerticalBox::Slot().AutoHeight()
		[
			SNew(SVerticalBox).Visibility(Is(EDashEvent::ZoneClosed))
			+ SVerticalBox::Slot().AutoHeight()[Label(LOCTEXT("Target", "대상"))]
			+ SVerticalBox::Slot().AutoHeight()[ZoneButtons(Owner)]
			+ SVerticalBox::Slot().AutoHeight()
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().FillWidth(1.0f)[Label(LOCTEXT("Range", "범위"))]
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Bottom).Padding(0.0f, 0.0f, 0.0f, 7.0f)
				[
					Text(Of(Owner, [](STwinDashboard& D)
					{
						const int32 N = ClosedOf(D.Snap(), D.Draft.Zone, D.Draft.Amount).Num();
						return D.Draft.Amount >= 1.0f ? FString::Printf(TEXT("구역 전체 %s칸"), *Num(N)) : FString::Printf(TEXT("앞쪽 열부터 %s칸"), *Num(N));
					}), 13.0f, FSlateColor(Mark()), true)
				]
			]
			+ SVerticalBox::Slot().AutoHeight()
			[
				Choices<float>(Owner, {{TEXT("25%"), 0.25f}, {TEXT("50%"), 0.5f}, {TEXT("75%"), 0.75f}, {TEXT("구역 전체"), 1.0f}},
					[](FDashEventInput& E) -> float& { return E.Amount; })
			]
		]
		// AMR 고장
		+ SVerticalBox::Slot().AutoHeight()
		[
			SNew(SVerticalBox).Visibility(Is(EDashEvent::AmrFault))
			+ SVerticalBox::Slot().AutoHeight()
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().FillWidth(1.0f)[Label(LOCTEXT("TargetAmr", "대상 AMR"))]
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Bottom).Padding(0.0f, 0.0f, 0.0f, 7.0f)
				[
					Text(Of(Owner, [](STwinDashboard& D) { return FString::Printf(TEXT("%d대 고름"), D.Draft.Amrs.Num()); }), 13.0f, FSlateColor(Mark()), true)
				]
			]
			+ SVerticalBox::Slot().AutoHeight()[RobotButtons(Owner)]
		]
		// 출고 지연
		+ SVerticalBox::Slot().AutoHeight()
		[
			SNew(SVerticalBox).Visibility(Is(EDashEvent::DeliveryDelay))
			+ SVerticalBox::Slot().AutoHeight()[Label(LOCTEXT("TargetFactory", "대상 공장"))]
			+ SVerticalBox::Slot().AutoHeight()[FactoryButtons(Owner)]
			+ SVerticalBox::Slot().AutoHeight()
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().FillWidth(1.0f)[Label(LOCTEXT("Count", "지연 대수"))]
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Bottom).Padding(0.0f, 0.0f, 0.0f, 7.0f)
				[
					Text(Of(Owner, [](STwinDashboard& D) { return FString::Printf(TEXT("%d대"), D.Draft.Count); }), 13.0f, FSlateColor(Mark()), true)
				]
			]
			+ SVerticalBox::Slot().AutoHeight()
			[
				Choices<int32>(Owner, {{TEXT("10대"), 10}, {TEXT("20대"), 20}, {TEXT("38대"), 38}, {TEXT("60대"), 60}, {TEXT("100대"), 100}},
					[](FDashEventInput& E) -> int32& { return E.Count; })
			]
			+ SVerticalBox::Slot().AutoHeight()
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().FillWidth(1.0f)[Label(LOCTEXT("Delay", "지연 시간"))]
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Bottom).Padding(0.0f, 0.0f, 0.0f, 7.0f)
				[
					Text(Of(Owner, [](STwinDashboard& D) { return Dur(D.Draft.DelayS); }), 13.0f, FSlateColor(Mark()), true)
				]
			]
			+ SVerticalBox::Slot().AutoHeight()
			[
				Choices<double>(Owner, {{TEXT("30분"), 1800.0}, {TEXT("1시간"), 3600.0}, {TEXT("2시간"), 7200.0}, {TEXT("4시간"), 4.0 * 3600.0}},
					[](FDashEventInput& E) -> double& { return E.DelayS; })
			]
		]
		// 시작
		+ SVerticalBox::Slot().AutoHeight()
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().FillWidth(1.0f)[Label(LOCTEXT("Start", "시작"))]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Bottom).Padding(0.0f, 0.0f, 0.0f, 7.0f)
			[
				Text(Of(Owner, [](STwinDashboard& D) { return StartText(D.Snap().T, D.Draft.LeadS); }), 13.0f, FSlateColor(Mark()), true)
			]
		]
		+ SVerticalBox::Slot().AutoHeight()[LeadChoices(Owner)]
		// 기간 (출고 지연은 지연 시간이 기간이다)
		+ SVerticalBox::Slot().AutoHeight()
		[
			SNew(SVerticalBox).Visibility(When(Owner, [](STwinDashboard& D) { return D.Draft.Kind != EDashEvent::DeliveryDelay; }))
			+ SVerticalBox::Slot().AutoHeight()
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().FillWidth(1.0f)[Label(LOCTEXT("Period", "기간"))]
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Bottom).Padding(0.0f, 0.0f, 0.0f, 7.0f)
				[
					Text(Of(Owner, [](STwinDashboard& D) { return PeriodText(D.Draft, D.Snap().T + D.Draft.LeadS); }),
						13.0f, FSlateColor(Mark()), true)
				]
			]
			+ SVerticalBox::Slot().AutoHeight()[PeriodChoices(Owner)]
		];
}

TSharedRef<SWidget> ImpactRows(const FOwner& Owner)
{
	const auto Row = [&Owner](TFunction<FString(STwinDashboard&)> Name, TFunction<FString(STwinDashboard&)> Value, TFunction<bool(STwinDashboard&)> Show, bool bAlert = false)
	{
		return SNew(SBox).Visibility(When(Owner, Show)).Padding(FMargin(0.0f, 5.0f))
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().FillWidth(1.0f).VAlign(VAlign_Center)[Text(Of(Owner, Name), 13.5f, FSlateColor(Sub()))]
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[Text(Of(Owner, Value), 15.0f, FSlateColor(bAlert ? Late() : Ink()), true)]
			];
	};
	const auto Zone = [](STwinDashboard& D) { return D.Draft.Kind == EDashEvent::ZoneClosed; };
	const auto Amr = [](STwinDashboard& D) { return D.Draft.Kind == EDashEvent::AmrFault; };
	const auto Delay = [](STwinDashboard& D) { return D.Draft.Kind == EDashEvent::DeliveryDelay; };
	const auto Ship = [](STwinDashboard& D) { return !D.GetImpact().Ship.IsEmpty(); };
	return SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight()[Row([](STwinDashboard& D) { return D.Draft.Zone + TEXT(" 사용 불가 칸"); },
			[](STwinDashboard& D) { return Num(D.GetImpact().Slots) + TEXT("칸"); }, Zone)]
		+ SVerticalBox::Slot().AutoHeight()[Row([](STwinDashboard& D) { return D.Draft.Zone + TEXT(" 주차 차량"); },
			[](STwinDashboard& D) { return Num(D.GetImpact().Parked) + TEXT("대"); }, Zone)]
		+ SVerticalBox::Slot().AutoHeight()[Row([](STwinDashboard& D) { return D.Draft.Zone + TEXT(" 입고 예정 차량"); },
			[](STwinDashboard& D) { return Num(D.GetImpact().Incoming) + TEXT("대"); }, Zone)]
		+ SVerticalBox::Slot().AutoHeight()[Row([](STwinDashboard& D) { return D.GetImpact().Hub + TEXT(" 구역 AMR"); },
			[](STwinDashboard& D) { return FString::Printf(TEXT("%d대 → %d대"), D.GetImpact().HubRobots, D.GetImpact().HubLeft); }, Amr)]
		+ SVerticalBox::Slot().AutoHeight()[Row([](STwinDashboard& D) { return D.Draft.Factory + TEXT(" 지연 차량"); },
			[](STwinDashboard& D) { return FString::Printf(TEXT("%d대 · %s"), D.Draft.Count, *Dur(D.Draft.DelayS)); }, Delay)]
		+ SVerticalBox::Slot().AutoHeight()[Row([](STwinDashboard& D) { return FString::Printf(TEXT("이 중 %s 선적 차량"), *D.GetImpact().Ship); },
			[](STwinDashboard& D) { return Num(D.GetImpact().ShipCars) + TEXT("대"); }, [Ship, Zone](STwinDashboard& D) { return Ship(D) && Zone(D); })]
		+ SVerticalBox::Slot().AutoHeight()[Row([](STwinDashboard& D) { return FString::Printf(TEXT("%s 출항까지 남은 시간"), *D.GetImpact().Ship); },
			[](STwinDashboard& D) { return Dur(D.GetImpact().ToDeparture); }, Ship, true)];
}

// ---------------------------------------------------------------- 비교 화면

const FDashJob* JobOf(STwinDashboard& D, int32 Level)
{
	return Level >= 0 && Level < DashLevels ? &D.GetOrder().Jobs[Level] : nullptr;
}

bool HasSummary(STwinDashboard& D, int32 Level)
{
	const FDashJob* Job = JobOf(D, Level);
	return Job && Job->Status == EDashJob::Done && Job->bSummary;
}

double Saved(STwinDashboard& D, int32 Level)
{
	return HasSummary(D, 0) && HasSummary(D, Level) ? D.GetOrder().Jobs[0].Summary.LoadTimeS - D.GetOrder().Jobs[Level].Summary.LoadTimeS : 0.0;
}

FString SubTitle(int32 Level)
{
	switch (Level)
	{
	case 0: return TEXT("재배치 없이 지금 계획대로");
	case 1: return TEXT("먼저 떠나는 배의 차량만 옮김");
	case 2: return TEXT("영향받는 차량을 모두 옮김");
	default: return TEXT("앞을 막는 차량까지 미리 옮김");
	}
}

TSharedRef<SWidget> ShipRow(const FOwner& Owner, int32 Level, int32 Index)
{
	const auto Eta = [Level, Index](STwinDashboard& D) -> const FDashShipEta*
	{
		return HasSummary(D, Level) && D.GetOrder().Jobs[Level].Summary.Ships.IsValidIndex(Index) ? &D.GetOrder().Jobs[Level].Summary.Ships[Index] : nullptr;
	};
	return SNew(SBox).Visibility(When(Owner, [Eta](STwinDashboard& D) { return Eta(D) != nullptr; })).Padding(FMargin(0.0f, 2.0f))
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().FillWidth(1.0f).VAlign(VAlign_Center)
			[
				Text(Of(Owner, [Eta](STwinDashboard& D) { const FDashShipEta* E = Eta(D); return E ? FString::Printf(TEXT("%s 출항 %s"), *E->Ship, *TimeOfDay(E->PlannedS)) : FString(); }),
					12.5f, FSlateColor(Sub()))
			]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0.0f, 0.0f, 5.0f, 0.0f)
			[
				Swatch(TAttribute<FSlateColor>::CreateLambda([Owner, Eta]()
				{
					const FDash D = Owner.Pin();
					const FDashShipEta* E = D.IsValid() ? Eta(*D) : nullptr;
					return FSlateColor(E && !E->bOnTime ? Late() : OnTime());
				}), 8.0f, true)
			]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
			[
				Text(Of(Owner, [Eta](STwinDashboard& D)
				{
					const FDashShipEta* E = Eta(D);
					return !E ? FString() : E->bOnTime ? FString(TEXT("정시")) : FString::Printf(TEXT("%s 지연"), *Dur(E->ExpectedS - E->PlannedS));
				}), 12.5f, TAttribute<FSlateColor>::CreateLambda([Owner, Eta]()
				{
					const FDash D = Owner.Pin();
					const FDashShipEta* E = D.IsValid() ? Eta(*D) : nullptr;
					return FSlateColor(E && !E->bOnTime ? Late() : OnTime());
				}), true)
			]
		];
}

TSharedRef<SWidget> Card(const FOwner& Owner, int32 Level)
{
	const auto Done = [Level](STwinDashboard& D) { return HasSummary(D, Level); };
	const auto Failed = [Level](STwinDashboard& D) { const FDashJob* J = JobOf(D, Level); return J && J->Status == EDashJob::Failed; };
	const auto Waiting = [Done, Failed](STwinDashboard& D) { return !Done(D) && !Failed(D); };
	const auto Picked = [Level](STwinDashboard& D) { return D.GetOrder().Recommended == Level && D.GetOrder().Status == EDashOrder::Done; };
	const auto Metric = [&Owner](const FText& Name, TFunction<FString(STwinDashboard&)> Value)
	{
		return SNew(SBox).Padding(FMargin(0.0f, 3.0f))[Pair(Name, Of(Owner, Value), 13.0f)];
	};
	const TSharedRef<SWidget> Body =
		SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight()
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[Text(FString(LevelName(Level)), 17.0f, Ink(), true)]
			+ SHorizontalBox::Slot().FillWidth(1.0f)
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
			[
				SNew(SBox).Visibility(When(Owner, Picked))[Box(Text(FString(TEXT("추천")), 12.0f, Hex(0x111111), true), Accent(), Accent(), FMargin(7.0f, 2.0f))]
			]
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 2.0f, 0.0f, 10.0f)[Text(SubTitle(Level), 12.0f, Sub())]
		// 계산 중
		+ SVerticalBox::Slot().AutoHeight()
		[
			SNew(SBox).Visibility(When(Owner, Waiting)).Padding(FMargin(0.0f, 30.0f))
			[
				Text(Of(Owner, [Level](STwinDashboard& D)
				{
					const FDashJob* J = JobOf(D, Level);
					// 요청이 거절됐으면(400, 409, 다섯 번 받은 429) 서버는 이 단계를 계산하지 않는다. 까닭은 위쪽에 message 로 보인다
					return D.GetOrder().Status == EDashOrder::Failed ? FString(TEXT("요청 실패 · 계산하지 않음"))
						: D.GetOrder().Status == EDashOrder::Sending ? FString(TEXT("서버에 요청 중")) : J && J->Status == EDashJob::Running ? FString(TEXT("계산 중")) : FString(TEXT("차례 기다리는 중"));
				}), 14.0f, FSlateColor(Sub()))
			]
		]
		// 실패
		+ SVerticalBox::Slot().AutoHeight()
		[
			SNew(SVerticalBox).Visibility(When(Owner, Failed))
			+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 20.0f, 0.0f, 10.0f)
			[
				Text(Of(Owner, [Level](STwinDashboard& D) { const FDashJob* J = JobOf(D, Level); return FString::Printf(TEXT("계산 실패 · %s"), J ? *J->Failure : TEXT("")); }),
					14.0f, FSlateColor(Late()), true)
			]
			+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Left)
			[
				Button(LOCTEXT("Retry", "다시 계산"), Do(Owner, [Level](STwinDashboard& D) { D.Retry(Level); }))
			]
		]
		// 결과
		+ SVerticalBox::Slot().AutoHeight()
		[
			SNew(SVerticalBox).Visibility(When(Owner, Done))
			+ SVerticalBox::Slot().AutoHeight()[Text(LOCTEXT("Saved", "단축 시간"), 12.0f, FSlateColor(Sub()))]
			+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 0.0f, 0.0f, 6.0f)
			[
				Text(Of(Owner, [Level](STwinDashboard& D)
				{
					if (Level == 0)
					{
						return FString(TEXT("기준"));
					}
					const double S = Saved(D, Level);
					return S >= 0.0 ? Dur(S) : FString::Printf(TEXT("+%s"), *Dur(-S));
				}), 28.0f, TAttribute<FSlateColor>::CreateLambda([Owner, Level]()
				{
					const FDash D = Owner.Pin();
					return FSlateColor(Level == 0 || !D.IsValid() ? Ink() : Saved(*D, Level) >= 0.0 ? Mark() : Late());
				}), true)
			]
			+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 0.0f, 0.0f, 8.0f)
			[
				SNew(SBox).HeightOverride(5.0f)
				[
					SNew(SDashCanvas).OnPaint([Owner, Level](const FDashPainter& P)
					{
						P.Box(FVector2f::ZeroVector, P.Size(), White(0.12f));
						const FDash D = Owner.Pin();
						if (!D.IsValid())
						{
							return;
						}
						double Best = 1.0;
						for (int32 L = 1; L < DashLevels; ++L)
						{
							Best = FMath::Max(Best, Saved(*D, L));
						}
						const float F = static_cast<float>(FMath::Clamp(Saved(*D, Level) / Best, 0.0, 1.0));
						P.Box(FVector2f::ZeroVector, FVector2f(P.Size().X * F, P.Size().Y), Accent(), 1);
					})
				]
			]
			+ SVerticalBox::Slot().AutoHeight()[Metric(LOCTEXT("Moved", "재배치 차량"), [Level](STwinDashboard& D) { return Num(D.GetOrder().Jobs[Level].Summary.Moved) + TEXT("대"); })]
			+ SVerticalBox::Slot().AutoHeight()[Metric(LOCTEXT("AmrWork", "AMR 작업 시간"), [Level](STwinDashboard& D) { return Dur(D.GetOrder().Jobs[Level].Summary.AmrWorkS); })]
			+ SVerticalBox::Slot().AutoHeight()[Metric(LOCTEXT("Robots", "로봇 배분"), [Level](STwinDashboard& D)
			{
				// 인계 구역마다 주차 조와 재배치 전용 조. 나머지는 선적. 대응안이 정하지 않았으면 기본
				FString Out;
				for (const FDashRobots& R : D.GetOrder().Jobs[Level].Robots)
				{
					if (R.Park < 0 && R.Relocate <= 0)
					{
						continue;
					}
					Out += (Out.IsEmpty() ? TEXT("") : TEXT(", ")) + R.Hub;
					Out += R.Park >= 0 ? FString::Printf(TEXT(" 주차 %d"), R.Park) : FString();
					Out += R.Relocate > 0 ? FString::Printf(TEXT(" 전용 %d"), R.Relocate) : FString();
				}
				return Out.IsEmpty() ? FString(TEXT("기본")) : Out;
			})]
			+ SVerticalBox::Slot().AutoHeight()[Metric(LOCTEXT("LoadTime", "선적 소요"), [Level](STwinDashboard& D) { return Dur(D.GetOrder().Jobs[Level].Summary.LoadTimeS); })]
			+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 4.0f, 0.0f, 0.0f)[ShipRow(Owner, Level, 0)]
			+ SVerticalBox::Slot().AutoHeight()[ShipRow(Owner, Level, 1)]
			+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 6.0f, 0.0f, 0.0f)
			[
				SNew(SBox).Visibility(When(Owner, Picked)).HeightOverride(36.0f)
				[
					SNew(STextBlock).Text(Of(Owner, [](STwinDashboard& D) { return D.GetOrder().Reason; })).Font(Font(12.0f)).ColorAndOpacity(Mark()).AutoWrapText(true)
				]
			]
		]
		+ SVerticalBox::Slot().FillHeight(1.0f)
		+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 10.0f, 0.0f, 0.0f)
		[
			SNew(SHorizontalBox).Visibility(When(Owner, Done))
			+ SHorizontalBox::Slot().FillWidth(1.0f).Padding(0.0f, 0.0f, 6.0f, 0.0f)
			[
				Button(LOCTEXT("Preview", "미리 보기"), Do(Owner, [Level](STwinDashboard& D) { D.Preview(Level); }), On(Owner, [Level](STwinDashboard& D) { return D.GetPreview() == Level; }),
					EButton::Normal, 13.0f, FMargin(6.0f, 7.0f))
			]
			+ SHorizontalBox::Slot().FillWidth(1.2f)
			[
				Button(LOCTEXT("Apply", "이 대응안 적용"), Do(Owner, [Level](STwinDashboard& D) { D.Apply(Level); }), false, EButton::Primary, 13.0f, FMargin(6.0f, 7.0f))
			]
		];
	// 고른 카드는 강조색 테두리
	return SNew(SBorder)
		.BorderImage(WhiteBrush())
		.Padding(FMargin(1.0f))
		.BorderBackgroundColor(TAttribute<FSlateColor>::CreateLambda([Owner, Level]()
		{
			const FDash D = Owner.Pin();
			return FSlateColor(D.IsValid() && D->GetPreview() == Level ? Accent() : White(0.16f));
		}))
		[
			SNew(SBorder).BorderImage(WhiteBrush()).BorderBackgroundColor(Hex(0x0B1016, 0.96f)).Padding(FMargin(14.0f, 12.0f))[Body]
		];
}

TSharedRef<SWidget> Cards(const FOwner& Owner)
{
	TSharedRef<SHorizontalBox> Row = SNew(SHorizontalBox);
	for (int32 L = 0; L < DashLevels; ++L)
	{
		Row->AddSlot().FillWidth(1.0f).Padding(L + 1 < DashLevels ? FMargin(0.0f, 0.0f, 10.0f, 0.0f) : FMargin(0.0f))[Card(Owner, L)];
	}
	return Sheet(
		SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 0.0f, 0.0f, 10.0f)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[SNew(STextBlock).Text(LOCTEXT("CompareTitle", "대응안 비교")).Font(TitleFont(16.0f)).ColorAndOpacity(Accent())]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(10.0f, 0.0f, 0.0f, 0.0f)[Text(LOCTEXT("Predicted", "예측값"), 12.5f, FSlateColor(Sub()))]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(10.0f, 0.0f, 0.0f, 0.0f)
			[
				SNew(SBox).Visibility(When(Owner, [](STwinDashboard& D) { return D.GetOrder().bFake; }))
				[
					Box(Text(FString(TEXT("가짜 응답")), 12.0f, Hex(0xFFD0CE), true), Hex(0x3C1214, 0.9f), Fault(), FMargin(7.0f, 2.0f))
				]
			]
			+ SHorizontalBox::Slot().FillWidth(1.0f)
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
			[
				Text(Of(Owner, [](STwinDashboard& D)
				{
					const FDashOrder& O = D.GetOrder();
					if (!O.Error.IsEmpty())
					{
						return O.Error;
					}
					int32 Ended = 0;
					for (const FDashJob& Job : O.Jobs)
					{
						Ended += Job.Status == EDashJob::Done || Job.Status == EDashJob::Failed ? 1 : 0;
					}
					return O.IsFinished() ? FString::Printf(TEXT("계산 완료 %d/%d · %.1f초"), Ended, DashLevels, O.ElapsedS)
						: FString::Printf(TEXT("계산 중 %d/%d"), Ended, DashLevels);
				}), 12.5f, FSlateColor(Sub()))
			]
		]
		+ SVerticalBox::Slot().AutoHeight()[SNew(SBox).HeightOverride(334.0f)[Row]],
		FMargin(16.0f, 12.0f));
}

TSharedRef<SWidget> EventSummary(const FOwner& Owner)
{
	const auto Row = [&Owner](const FText& Name, TFunction<FString(STwinDashboard&)> Value)
	{
		return Ruled(Pair(Name, Of(Owner, Value), 13.5f), FMargin(0.0f, 6.0f));
	};
	return Panel(
		SNew(SBox).WidthOverride(380.0f)
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 0.0f, 0.0f, 8.0f)
			[
				Header(FString(), LOCTEXT("InputEvent", "입력 이벤트"), true, Of(Owner, [](STwinDashboard& D)
				{
					const FDashOrder& O = D.GetOrder();
					return FString::Printf(TEXT("%s 접수 · #%s"), *TimeOfDay(O.BaseS), *O.OrderId.Left(8).ToUpper());
				}))
			]
			+ SVerticalBox::Slot().AutoHeight()[Row(LOCTEXT("Kind", "종류"), [](STwinDashboard& D) { return FString(KindName(D.GetOrder().Event.Kind)); })]
			+ SVerticalBox::Slot().AutoHeight()[Row(LOCTEXT("Target2", "대상"), [](STwinDashboard& D) { return TargetText(D.GetOrder().Event); })]
			+ SVerticalBox::Slot().AutoHeight()[Row(LOCTEXT("Start2", "시작"), [](STwinDashboard& D)
			{
				const FDashOrder& O = D.GetOrder();
				return StartText(O.BaseS, O.Event.StartS - O.BaseS);
			})]
			+ SVerticalBox::Slot().AutoHeight()[Row(LOCTEXT("Period2", "기간"), [](STwinDashboard& D)
			{
				const FDashEventInput& E = D.GetOrder().Event;
				return E.Kind == EDashEvent::DeliveryDelay ? Dur(E.DelayS) + TEXT(" 지연") : PeriodText(E, E.StartS);
			})]
			+ SVerticalBox::Slot().AutoHeight()[Row(LOCTEXT("Elapsed", "계산 시간"), [](STwinDashboard& D)
			{
				const FDashOrder& O = D.GetOrder();
				return O.IsFinished() ? FString::Printf(TEXT("%.1f초"), O.ElapsedS) : FString(TEXT("계산 중"));
			})]
			+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 10.0f, 0.0f, 0.0f).HAlign(HAlign_Left)
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().AutoWidth().Padding(0.0f, 0.0f, 6.0f, 0.0f)[Button(LOCTEXT("EditEvent", "이벤트 수정"), Do(Owner, [](STwinDashboard& D) { D.EditEvent(); }))]
				+ SHorizontalBox::Slot().AutoWidth()[Button(LOCTEXT("CancelCompare", "취소 후 계속 재생"), Do(Owner, [](STwinDashboard& D) { D.CancelEvent(); }), false, EButton::Ghost)]
			]
		]);
}

const FDashJob* PreviewJob(STwinDashboard& D)
{
	return HasSummary(D, D.GetPreview()) ? &D.GetOrder().Jobs[D.GetPreview()] : nullptr;
}

TSharedRef<SWidget> MoveList(const FOwner& Owner)
{
	constexpr int32 Rows = 12;
	const auto Line = [](STwinDashboard& D, int32 I) -> FString
	{
		const FDashJob* Job = PreviewJob(D);
		if (!Job)
		{
			return FString();
		}
		if (Job->Moves.IsValidIndex(I))
		{
			const FDashMove& M = Job->Moves[I];
			return FString::Printf(TEXT("%s|%s → %s"), *M.Vin.Right(4), *M.From, *M.To);
		}
		const int32 A = I - Job->Moves.Num();
		if (Job->Assignments.IsValidIndex(A))
		{
			const FDashAssign& M = Job->Assignments[A];
			return FString::Printf(TEXT("%s|입고 → %s"), *M.Vin.Right(4), *M.Slot);
		}
		return FString();
	};
	TSharedRef<SVerticalBox> List = SNew(SVerticalBox);
	for (int32 I = 0; I < Rows; ++I)
	{
		List->AddSlot().AutoHeight()
			[
				SNew(SBox).Visibility(When(Owner, [Line, I](STwinDashboard& D) { return !Line(D, I).IsEmpty(); })).Padding(FMargin(0.0f, 3.0f))
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0.0f, 0.0f, 8.0f, 0.0f)
					[
						SNew(SBox).WidthOverride(40.0f)[Text(Of(Owner, [Line, I](STwinDashboard& D) { FString L, R; Line(D, I).Split(TEXT("|"), &L, &R); return L; }), 13.0f, FSlateColor(Mark()), true)]
					]
					+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0.0f, 0.0f, 8.0f, 0.0f)
					[
						Swatch(TAttribute<FSlateColor>::CreateLambda([Owner, I]()
						{
							const FDash D = Owner.Pin();
							const FDashJob* Job = D.IsValid() ? PreviewJob(*D) : nullptr;
							return FSlateColor(Job && I >= Job->Moves.Num() ? Accent(0.45f) : Accent());
						}), 8.0f)
					]
					+ SHorizontalBox::Slot().FillWidth(1.0f).VAlign(VAlign_Center)
					[
						Text(Of(Owner, [Line, I](STwinDashboard& D) { FString L, R; Line(D, I).Split(TEXT("|"), &L, &R); return R; }), 13.0f, FSlateColor(Ink()))
					]
				]
			];
	}
	return Panel(
		SNew(SBox).WidthOverride(380.0f)
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 0.0f, 0.0f, 6.0f)
			[
				Header(FString(), LOCTEXT("PreviewTitle", "재배치 미리 보기"), true, Of(Owner, [](STwinDashboard& D)
				{
					const FDashJob* Job = PreviewJob(D);
					return Job ? FString::Printf(TEXT("%s · %s대"), LevelName(Job->Level), *Num(Job->Moves.Num() + Job->Assignments.Num())) : FString(TEXT("결과 기다리는 중"));
				}))
			]
			+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 0.0f, 0.0f, 6.0f)
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0.0f, 0.0f, 5.0f, 0.0f)[Swatch(FSlateColor(Accent()), 8.0f)]
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0.0f, 0.0f, 14.0f, 0.0f)[Text(LOCTEXT("LegendParked", "주차 차량 (실선)"), 12.0f, FSlateColor(Sub()))]
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0.0f, 0.0f, 5.0f, 0.0f)[Swatch(FSlateColor(Accent(0.45f)), 8.0f)]
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[Text(LOCTEXT("LegendIncoming", "입고 예정 차량 (점선)"), 12.0f, FSlateColor(Sub()))]
			]
			+ SVerticalBox::Slot().AutoHeight()[HRule()]
			+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 4.0f)[List]
			+ SVerticalBox::Slot().AutoHeight()
			[
				Text(Of(Owner, [](STwinDashboard& D)
				{
					const FDashJob* Job = PreviewJob(D);
					const int32 More = Job ? Job->Moves.Num() + Job->Assignments.Num() - Rows : 0;
					return Job && Job->Moves.IsEmpty() && Job->Assignments.IsEmpty() ? FString(TEXT("재배치 없음")) : More > 0 ? FString::Printf(TEXT("%s대 더 보기"), *Num(More)) : FString();
				}), 12.5f, FSlateColor(Sub()))
			]
		]);
}

// 칸 이름 → 번호
struct FSlotIndex
{
	int32 Count = -1;
	TMap<FString, int32> Map;

	int32 Find(const FDashSnapshot& S, const FString& Id)
	{
		if (Count != S.SlotIds.Num())
		{
			Count = S.SlotIds.Num();
			Map.Reset();
			for (int32 I = 0; I < S.SlotIds.Num(); ++I)
			{
				Map.Add(S.SlotIds[I], I);
			}
		}
		const int32* Found = Map.Find(Id);
		return Found ? *Found : INDEX_NONE;
	}
};

// Placed 에 앞서 그린 꼬리표의 자리를 모은다. 겹치면 줄기를 늘려 위로 올린다
void DrawTag(const FDashPainter& P, const FVector2f& At, const FString& Value, bool bAlert, TArray<FBox2f>& Placed)
{
	const FSlateFontInfo TagFont = Font(13.5f, true);
	const FLinearColor Line = bAlert ? Fault() : Accent();
	const FVector2f Extent = FDashPainter::Measure(Value, TagFont);
	float Stem = 30.0f;
	const FVector2f BoxSize(Extent.X + 10.0f, Extent.Y + 6.0f);
	FVector2f BoxAt;
	for (int32 Try = 0; Try < 12; ++Try)
	{
		BoxAt = FVector2f(FMath::RoundToFloat(At.X - BoxSize.X * 0.5f), FMath::RoundToFloat(At.Y - Stem - 2.0f - BoxSize.Y));
		const FBox2f Mine(BoxAt - FVector2f(4.0f), BoxAt + BoxSize + FVector2f(4.0f, 6.0f));
		if (!Placed.ContainsByPredicate([&Mine](const FBox2f& Other) { return Other.Intersect(Mine); }))
		{
			break;
		}
		Stem += BoxSize.Y + 8.0f;
	}
	Placed.Add(FBox2f(BoxAt, BoxAt + BoxSize + FVector2f(0.0f, 2.0f)));
	P.Box(BoxAt, BoxSize, bAlert ? FLinearColor(FColor(60, 18, 20, 230)) : Black(0.65f), 3);
	P.Text(BoxAt + FVector2f(5.0f, 3.0f), Value, TagFont, bAlert ? Hex(0xFFD0CE) : Ink(), 0.0f, true, 4);
	P.Box(FVector2f(BoxAt.X, BoxAt.Y + BoxSize.Y), FVector2f(BoxSize.X, 2.0f), Line, 4);
	P.Box(FVector2f(FMath::RoundToFloat(At.X) - 1.0f, At.Y - Stem), FVector2f(2.0f, Stem), Line, 4);
}

// 3D 위의 재배치 경로와 꼬리표
TSharedRef<SWidget> Arcs(const FOwner& Owner)
{
	const TSharedRef<FSlotIndex> Index = MakeShared<FSlotIndex>();
	return SNew(SDashCanvas)
		.OnPaint([Owner, Index](const FDashPainter& P)
		{
			const FDash D = Owner.Pin();
			if (!D.IsValid() || !D->Snap().bReady)
			{
				return;
			}
			const FDashSnapshot& S = D->Snap();
			const FDashOrder& O = D->GetOrder();
			const auto Height = [&S](int32 Slot) { return S.SlotZones.IsValidIndex(Slot) && S.Zones.IsValidIndex(S.SlotZones[Slot]) ? S.Zones[S.SlotZones[Slot]].Z : 0.0; };
			const auto Ground = [&](int32 Slot, double Up) { return FVector(S.SlotPos[Slot].X, S.SlotPos[Slot].Y, Height(Slot) + Up); };

			// 사용 불가 칸의 가운데에 꼬리표
			TArray<FBox2f> Placed;
			const FDashJob* Job = PreviewJob(*D);
			if (O.Event.Kind == EDashEvent::ZoneClosed)
			{
				const TArray<int32> Closed = ClosedOf(S, O.Event.Zone, O.Event.Amount);
				FVector2f Sum = FVector2f::ZeroVector;
				for (const int32 Slot : Closed)
				{
					Sum += S.SlotPos[Slot];
				}
				FVector2f At;
				if (!Closed.IsEmpty() && D->Project(FVector(Sum.X / Closed.Num(), Sum.Y / Closed.Num(), Height(Closed[0]) + 6.0), P.Geometry, At))
				{
					const int32 Moving = Job ? Job->Moves.Num() + Job->Assignments.Num() : 0;
					DrawTag(P, At, FString::Printf(TEXT("%s 사용 불가 · 이동 대상 %s대"), *TargetText(O.Event), *Num(Moving)), true, Placed);
				}
			}
			if (!Job)
			{
				return;
			}
			// 경로: 주차 차량은 실선, 입고 예정은 점선. 너무 많으면 고르게 덜어 낸다
			const int32 Total = Job->Moves.Num() + Job->Assignments.Num();
			const int32 Step = FMath::Max(1, Total / 60);
			TMap<int32, int32> ToZone;                     // 가는 구역 → 대수
			TMap<int32, FVector2f> ZoneSum;
			for (int32 I = 0; I < Total; ++I)
			{
				const bool bMove = I < Job->Moves.Num();
				const int32 From = bMove ? Index->Find(S, Job->Moves[I].From) : INDEX_NONE;
				const int32 To = Index->Find(S, bMove ? Job->Moves[I].To : Job->Assignments[I - Job->Moves.Num()].Slot);
				if (!S.SlotPos.IsValidIndex(To))
				{
					continue;
				}
				++ToZone.FindOrAdd(S.SlotZones[To]);
				ZoneSum.FindOrAdd(S.SlotZones[To]) += S.SlotPos[To];
				if (I % Step != 0 || (bMove && !S.SlotPos.IsValidIndex(From)))
				{
					continue;
				}
				TArray<FVector2f> Line;
				if (bMove)
				{
					const FVector A = Ground(From, 1.5), B = Ground(To, 1.5);
					const double Lift = FMath::Clamp(FVector::Dist2D(A, B) * 0.12, 3.0, 14.0);
					for (int32 K = 0; K <= 16; ++K)
					{
						const double U = K / 16.0;
						FVector2f At;
						if (D->Project(FMath::Lerp(A, B, U) + FVector(0.0, 0.0, Lift * 4.0 * U * (1.0 - U)), P.Geometry, At))
						{
							Line.Add(At);
						}
					}
					P.Lines(Line, Accent(0.8f), 1.5f, 1);
				}
				else
				{
					// 입고 예정: 그 칸에 위에서 내려오는 점선
					FVector2f Top, Bottom;
					if (D->Project(Ground(To, 14.0), P.Geometry, Top) && D->Project(Ground(To, 1.0), P.Geometry, Bottom))
					{
						P.Dashed({Top, Bottom}, Accent(0.9f), 1.5f, 5.0f, 4.0f, 1);
					}
				}
				FVector2f End;
				if (D->Project(Ground(To, 1.5), P.Geometry, End))
				{
					P.Circle(End, 3.0f, Accent(), 2);
				}
			}
			for (const TPair<int32, int32>& Zone : ToZone)
			{
				FVector2f At;
				const FVector2f Mid = ZoneSum[Zone.Key] / static_cast<float>(Zone.Value);
				if (S.Zones.IsValidIndex(Zone.Key) && D->Project(FVector(Mid.X, Mid.Y, S.Zones[Zone.Key].Z + 4.0), P.Geometry, At))
				{
					DrawTag(P, At, FString::Printf(TEXT("%s 구역으로 %s대"), *S.Zones[Zone.Key].Id, *Num(Zone.Value)), false, Placed);
				}
			}
		});
}
TSharedRef<SWidget> BuildEventInput(const FOwner& Owner)
{
	return SNew(SBox)
		.HAlign(HAlign_Center)
		.VAlign(VAlign_Center)
		[
			SNew(SBox).WidthOverride(1180.0f)
			[
				Sheet(
					SNew(SVerticalBox)
					+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 0.0f, 0.0f, 6.0f)
					[
						SNew(SHorizontalBox)
						+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[SNew(STextBlock).Text(LOCTEXT("EventTitle", "이벤트 입력")).Font(TitleFont(20.0f)).ColorAndOpacity(Accent())]
						+ SHorizontalBox::Slot().FillWidth(1.0f)
						+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
						[
							Text(Live(Owner, [](const FDashSnapshot& S) { return FString::Printf(TEXT("기준 시각 %s · 재생 멈춤"), *Clock(S.T)); }), 13.5f, FSlateColor(Sub()))
						]
					]
					+ SVerticalBox::Slot().AutoHeight()[HRule()]
					+ SVerticalBox::Slot().AutoHeight()
					[
						SNew(SHorizontalBox)
						// 왼쪽: 종류와 값
						+ SHorizontalBox::Slot().FillWidth(1.0f).Padding(0.0f, 0.0f, 22.0f, 0.0f)
						[
							SNew(SVerticalBox)
							+ SVerticalBox::Slot().AutoHeight()[Label(LOCTEXT("Kind3", "종류"))]
							+ SVerticalBox::Slot().AutoHeight()[KindButtons(Owner)]
							+ SVerticalBox::Slot().AutoHeight()[EventFields(Owner)]
						]
						// 오른쪽: 대상 위치와 예상 영향
						+ SHorizontalBox::Slot().AutoWidth()
						[
							SNew(SBox).WidthOverride(460.0f)
							[
								SNew(SVerticalBox)
								+ SVerticalBox::Slot().AutoHeight()[Label(LOCTEXT("Where", "대상 위치"))]
								+ SVerticalBox::Slot().AutoHeight()[SNew(SBox).HeightOverride(250.0f)[TargetMap(Owner)]]
								+ SVerticalBox::Slot().AutoHeight()[Label(LOCTEXT("Impact", "예상 영향"))]
								+ SVerticalBox::Slot().AutoHeight()[HRule()]
								+ SVerticalBox::Slot().AutoHeight()[ImpactRows(Owner)]
							]
						]
					]
					+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 18.0f, 0.0f, 0.0f)[HRule()]
					+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 12.0f, 0.0f, 0.0f)
					[
						SNew(SHorizontalBox)
						+ SHorizontalBox::Slot().FillWidth(1.0f).VAlign(VAlign_Center)
						[
							Text(LOCTEXT("EventHint", "요청하면 무대응·덜 바꿈·중간·많이 바꿈 네 대응안을 서버가 계산합니다. 서버에 연결되지 않으면 가짜 응답으로 채우고, 서버 오류는 그대로 보입니다."), 12.5f, FSlateColor(Sub()))
						]
						+ SHorizontalBox::Slot().AutoWidth().Padding(0.0f, 0.0f, 8.0f, 0.0f)
						[
							Button(LOCTEXT("Cancel", "취소 후 계속 재생"), Do(Owner, [](STwinDashboard& D) { D.CancelEvent(); }), false, EButton::Normal, 14.0f, FMargin(16.0f, 9.0f))
						]
						+ SHorizontalBox::Slot().AutoWidth()
						[
							Button(LOCTEXT("Request", "대응안 계산 요청"), Do(Owner, [](STwinDashboard& D) { D.RequestOrder(); }),
								false, EButton::Primary, 14.0f, FMargin(18.0f, 9.0f))
						]
					],
					FMargin(24.0f, 16.0f, 24.0f, 18.0f))
			]
		];
}

TSharedRef<SWidget> BuildCompare(const FOwner& Owner)
{
#define DASH_CORNER(AX, AY, X, Y) SConstraintCanvas::Slot().Anchors(FAnchors(AX, AY)).Alignment(FVector2D(AX, AY)).Offset(FMargin(X, Y, 0.0f, 0.0f)).AutoSize(true)
	return SNew(SOverlay)
		+ SOverlay::Slot()[Arcs(Owner)]
		+ SOverlay::Slot()
		[
			SNew(SConstraintCanvas)
			.Visibility(EVisibility::SelfHitTestInvisible)
			+ DASH_CORNER(0.0f, 0.0f, 14.0f, 110.0f)[EventSummary(Owner)]
			+ DASH_CORNER(1.0f, 0.0f, -14.0f, 110.0f)[MoveList(Owner)]
			+ SConstraintCanvas::Slot().Alignment(FVector2D::ZeroVector).Anchors(FAnchors(0.0f, 1.0f, 1.0f, 1.0f)).Offset(FMargin(14.0f, -440.0f, 14.0f, 400.0f))[Cards(Owner)]
		];
#undef DASH_CORNER
}
}

namespace DashCompare
{
TSharedRef<SWidget> EventInput(const TWeakPtr<STwinDashboard>& Owner)
{
	return DashCompareDetail::BuildEventInput(Owner);
}

TSharedRef<SWidget> Compare(const TWeakPtr<STwinDashboard>& Owner)
{
	return DashCompareDetail::BuildCompare(Owner);
}
}

#undef LOCTEXT_NAMESPACE
