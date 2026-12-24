#include "Dashboard/DashCompare.h"

#include "Algo/AnyOf.h"
#include "Dashboard/DashCommon.h"
#include "Dashboard/DashOrder.h"
#include "Styling/SlateTypes.h"
#include "Widgets/Input/SSlider.h"
#include "Widgets/Layout/SConstraintCanvas.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/SOverlay.h"
#include "Misc/ScopeExit.h"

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
		return D.IsValid() && D->Snap().bReady && Fn(*D) ? EVisibility::SelfHitTestInvisible : EVisibility::Collapsed;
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
	return SNew(SBox).Padding(FMargin(0.0f, 24.0f, 0.0f, 8.0f))[Text(Value, 12.5f, FSlateColor(Sub()))];
}

FString PeriodText(const FDashEventInput& E, double T)
{
	if (E.DurationS < 0.0)
	{
		return TEXT("종료 시까지");
	}
	return FString::Printf(TEXT("%s · %s까지"), *Dur(E.DurationS), *Clock(T + E.DurationS, false));
}

FString TargetText(const FDashEventInput& E)
{
	switch (E.Kind)
	{
	case EDashEvent::ZoneClosed:
		return FDashEventInput::Names(E.Zones) + (E.Amount >= 1.0f ? FString(TEXT(" 구역 전체")) : FString::Printf(TEXT(" 구역 %d%%"), FMath::RoundToInt32(E.Amount * 100.0f)));
	case EDashEvent::AmrFault:
		return E.Amrs.IsEmpty() ? FString(TEXT("-")) : E.Amrs.Num() == 1 ? E.Amrs[0] : FString::Printf(TEXT("%s 외 %d대"), *E.Amrs[0], E.Amrs.Num() - 1);
	default:
		return FString::Printf(TEXT("%s 공장 %s%d대"), *FDashEventInput::Names(E.Factories), E.Factories.Num() > 1 ? TEXT("각 ") : TEXT(""), E.Count);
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

TArray<int32> ClosedOf(const FDashSnapshot& S, const FDashEventInput& E)
{
	TArray<int32> Out;
	for (const FString& Zone : E.Zones)
	{
		Out.Append(ClosedOf(S, Zone, E.Amount));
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
			P.Box(FVector2f::ZeroVector, P.Size(), White(0.04f));
			if (!D.IsValid() || !D->Snap().bReady || !D->Snap().MapBounds.bIsValid)
			{
				return;
			}
			const FDashSnapshot& S = D->Snap();
			const FDashEventInput& E = D->Draft;
			const bool bZone = E.Kind == EDashEvent::ZoneClosed;
			const TArray<int32> Closing = bZone ? ClosedOf(S, E) : TArray<int32>();
			FYardMapStyle Style;
			for (int32 Z = 0; bZone && Z < S.Zones.Num(); ++Z)
			{
				if (E.Zones.Contains(S.Zones[Z].Id))
				{
					Style.More.Add(Z);
				}
			}
			Style.Closing = &Closing;
			DrawYard(P, S, *View, Style);
			if (E.Kind != EDashEvent::AmrFault)
			{
				return;
			}
			const FSlateFontInfo NameFont = Font(11.0f, true);
			for (const FDashRobot& R : S.Robots)
			{
				const int32 Order = E.Amrs.IndexOfByKey(R.Id);
				const FVector2f At = View->ToScreen(R.Pos);
				P.Circle(At, Order >= 0 ? 4.0f : 2.5f, Order >= 0 ? Fault() : RobotColor(R.State), 7);
				if (Order >= 0)
				{
					P.Ring(At, 8.0f, Fault(), 1.5f, 8);
				}
				if (Order >= 0 && Order < 8)
				{
					// 이름은 고른 차례대로 왼쪽 위에 한 줄씩
					const FVector2f Note(14.0f, 12.0f + Order * 16.0f);
					P.Lines({At, Note + FVector2f(FDashPainter::Measure(R.Id, NameFont).X + 5.0f, 7.0f)}, Hex(0xEF5350, 0.5f), 1.0f, 7);
					P.Text(Note, R.Id, NameFont, Hex(0xFFD0CE), 0.0f, true, 8);
				}
			}
		});
}

// 고른 값의 단추. 너비는 글자에 맞춘다
TSharedRef<SWidget> Choice(const TAttribute<FText>& Name, TFunction<void()> OnClick, const TAttribute<bool>& bOn, float Height = 34.0f, float Px = 13.5f, float Side = 15.0f)
{
	return SNew(SBox).HeightOverride(Height)[Button(Name, MoveTemp(OnClick), bOn, EButton::Normal, Px, FMargin(Side, 0.0f))];
}

TSharedRef<SWidget> KindButtons(const FOwner& Owner)
{
	TSharedRef<SHorizontalBox> Row = SNew(SHorizontalBox);
	for (int32 K = 0; K < 3; ++K)
	{
		const EDashEvent Kind = static_cast<EDashEvent>(K);
		Row->AddSlot().AutoWidth().Padding(0.0f, 0.0f, 6.0f, 0.0f)
			[
				Choice(FText::FromString(KindName(Kind)), Do(Owner, [K](STwinDashboard& D) { D.OpenEventInput(K); }), On(Owner, [Kind](STwinDashboard& D) { return D.Draft.Kind == Kind; }))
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
			Row->AddSlot().FillWidth(1.0f).Padding(0.0f, 0.0f, N < 6 ? 6.0f : 0.0f, 0.0f)
				[
					Choice(FText::FromString(Id), Do(Owner, [Id](STwinDashboard& D) { FDashEventInput::Flip(D.Draft.Zones, Id); }), On(Owner, [Id](STwinDashboard& D) { return D.Draft.Zones.Contains(Id); }), 30.0f, 13.0f, 4.0f)
				];
		}
		Rows->AddSlot().AutoHeight().Padding(0.0f, 0.0f, 0.0f, L < 2 ? 6.0f : 0.0f)[Row];
	}
	return Rows;
}

// 고를 값 몇 개를 단추로
template <typename T>
TSharedRef<SWidget> Choices(const FOwner& Owner, const TArray<TPair<FString, T>>& Items, TFunction<T&(FDashEventInput&)> Field)
{
	TSharedRef<SHorizontalBox> Row = SNew(SHorizontalBox);
	for (const TPair<FString, T>& Item : Items)
	{
		const T Value = Item.Value;
		Row->AddSlot().AutoWidth().Padding(0.0f, 0.0f, 6.0f, 0.0f)
			[
				Choice(FText::FromString(Item.Key), Do(Owner, [Field, Value](STwinDashboard& D) { Field(D.Draft) = Value; }),
					On(Owner, [Field, Value](STwinDashboard& D) { return FMath::IsNearlyEqual(static_cast<double>(Field(D.Draft)), static_cast<double>(Value)); }))
			];
	}
	return Row;
}

// 끌어서 고르는 줄: 3px 선, 지름 15px 손잡이
TSharedRef<SWidget> Slider(const FOwner& Owner, float Min, float Max, float Step, TFunction<float(STwinDashboard&)> Get, TFunction<void(STwinDashboard&, float)> Set)
{
	static const FSliderStyle Bare = []()
	{
		const FSlateNoResource Thumb(FVector2D(15.0, 15.0));
		return FSliderStyle()
			.SetNormalBarImage(FSlateNoResource()).SetHoveredBarImage(FSlateNoResource()).SetDisabledBarImage(FSlateNoResource())
			.SetNormalThumbImage(Thumb).SetHoveredThumbImage(Thumb).SetDisabledThumbImage(Thumb)
			.SetBarThickness(3.0f);
	}();
	const auto Value = [Owner, Get, Min, Max]() { const FDash D = Owner.Pin(); return D.IsValid() ? FMath::Clamp(Get(*D), Min, Max) : Min; };
	return SNew(SBox).HeightOverride(17.0f)
		[
			SNew(SOverlay)
			+ SOverlay::Slot()
			[
				SNew(SDashCanvas).OnPaint([Value, Min, Max](const FDashPainter& P)
				{
					const float Y = P.Size().Y * 0.5f, X = 7.5f + (P.Size().X - 15.0f) * (Value() - Min) / (Max - Min);
					P.Box(FVector2f(0.0f, Y - 1.5f), FVector2f(P.Size().X, 3.0f), White(0.28f));
					P.Box(FVector2f(0.0f, Y - 1.5f), FVector2f(X, 3.0f), Accent(), 1);
					P.Circle(FVector2f(X, Y), 7.5f, FLinearColor::White, 2);
				})
			]
			+ SOverlay::Slot()
			[
				SNew(SSlider)
				.Style(&Bare)
				.IndentHandle(false)
				.IsFocusable(false)
				.MinValue(Min)
				.MaxValue(Max)
				.StepSize(Step)
				.MouseUsesStep(true)
				.Value_Lambda(Value)
				.OnValueChanged_Lambda([Owner, Set](float New)
				{
					if (const FDash D = Owner.Pin())
					{
						Set(*D, New);
					}
				})
			]
		];
}

TSharedRef<SWidget> SliderValue(const FOwner& Owner, TFunction<FString(STwinDashboard&)> Fn, float Width = 180.0f)
{
	return SNew(SBox).WidthOverride(Width).HAlign(HAlign_Right)[Text(Of(Owner, Fn), 17.0f, FSlateColor(Ink()), true)];
}

// AMR 고장: 로봇 단추. 아이디 차례로
TSharedRef<SWidget> RobotButtons(const FOwner& Owner)
{
	constexpr int32 PerRow = 11, MaxRows = 5;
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
			Row->AddSlot().FillWidth(1.0f).Padding(0.0f, 0.0f, X + 1 < PerRow ? 4.0f : 0.0f, 4.0f)
				[
					SNew(SBox).Visibility(When(Owner, [IdAt, I](STwinDashboard& D) { return !IdAt(D, I).IsEmpty(); }))
					[
						Choice(Of(Owner, [IdAt, I](STwinDashboard& D) { return IdAt(D, I).Mid(4); }),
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
							On(Owner, [IdAt, I](STwinDashboard& D) { return D.Draft.Amrs.Contains(IdAt(D, I)); }), 26.0f, 12.0f, 2.0f)
					]
				];
		}
		Rows->AddSlot().AutoHeight()[Row];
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
		Row->AddSlot().FillWidth(1.0f).Padding(0.0f, 0.0f, I + 1 < Max ? 6.0f : 0.0f, 0.0f)
			[
				SNew(SBox).Visibility(When(Owner, [IdAt](STwinDashboard& D) { return !IdAt(D).IsEmpty(); }))
				[
					Choice(Of(Owner, IdAt), Do(Owner, [IdAt](STwinDashboard& D) { FDashEventInput::Flip(D.Draft.Factories, IdAt(D)); }), On(Owner, [IdAt](STwinDashboard& D) { return D.Draft.Factories.Contains(IdAt(D)); }), 30.0f, 13.0f, 4.0f)
				]
			];
	}
	return Row;
}

TSharedRef<SWidget> EventFields(const FOwner& Owner)
{
	const auto Is = [Owner](EDashEvent Kind) { return When(Owner, [Kind](STwinDashboard& D) { return D.Draft.Kind == Kind; }); };
	constexpr float LongestS = 12.0f * 3600.0f;
	return SNew(SVerticalBox)
		// 야적장 사용 불가
		+ SVerticalBox::Slot().AutoHeight()
		[
			SNew(SVerticalBox).Visibility(Is(EDashEvent::ZoneClosed))
			+ SVerticalBox::Slot().AutoHeight()[Label(LOCTEXT("Target", "대상"))]
			+ SVerticalBox::Slot().AutoHeight()[ZoneButtons(Owner)]
			+ SVerticalBox::Slot().AutoHeight()[Label(LOCTEXT("Range", "범위"))]
			+ SVerticalBox::Slot().AutoHeight()
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().FillWidth(1.0f).VAlign(VAlign_Center)
				[
					Slider(Owner, 0.05f, 1.0f, 0.05f, [](STwinDashboard& D) { return D.Draft.Amount; }, [](STwinDashboard& D, float V) { D.Draft.Amount = FMath::RoundToFloat(V * 20.0f) / 20.0f; })
				]
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
				[
					SliderValue(Owner, [](STwinDashboard& D)
					{
						return FString::Printf(TEXT("%s %s면"), D.Draft.Amount >= 1.0f ? TEXT("구역 전체") : TEXT("앞쪽 열"), *Num(ClosedOf(D.Snap(), D.Draft).Num()));
					})
				]
			]
		]
		// AMR 고장
		+ SVerticalBox::Slot().AutoHeight()
		[
			SNew(SVerticalBox).Visibility(Is(EDashEvent::AmrFault))
			+ SVerticalBox::Slot().AutoHeight()[Label(LOCTEXT("Target", "대상"))]
			+ SVerticalBox::Slot().AutoHeight()[RobotButtons(Owner)]
		]
		// 출고 지연
		+ SVerticalBox::Slot().AutoHeight()
		[
			SNew(SVerticalBox).Visibility(Is(EDashEvent::DeliveryDelay))
			+ SVerticalBox::Slot().AutoHeight()[Label(LOCTEXT("Target", "대상"))]
			+ SVerticalBox::Slot().AutoHeight()[FactoryButtons(Owner)]
			+ SVerticalBox::Slot().AutoHeight()[Label(LOCTEXT("Count", "지연 대수"))]
			+ SVerticalBox::Slot().AutoHeight()
			[
				Choices<int32>(Owner, {{TEXT("10대"), 10}, {TEXT("20대"), 20}, {TEXT("38대"), 38}, {TEXT("60대"), 60}, {TEXT("100대"), 100}},
					[](FDashEventInput& E) -> int32& { return E.Count; })
			]
			+ SVerticalBox::Slot().AutoHeight()[Label(LOCTEXT("Delay", "지연 시간"))]
			+ SVerticalBox::Slot().AutoHeight()
			[
				Choices<double>(Owner, {{TEXT("30분"), 1800.0}, {TEXT("1시간"), 3600.0}, {TEXT("2시간"), 7200.0}, {TEXT("4시간"), 4.0 * 3600.0}},
					[](FDashEventInput& E) -> double& { return E.DelayS; })
			]
		]
		// 시작: 지금 또는 몇 시간 뒤 (start_s = base_s + 고른 값)
		+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 24.0f, 0.0f, 8.0f)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
			[
				Text(Of(Owner, [](STwinDashboard& D)
				{
					return FString(D.Draft.Kind == EDashEvent::ZoneClosed ? TEXT("폐쇄 시작") : D.Draft.Kind == EDashEvent::AmrFault ? TEXT("고장 시작") : TEXT("지연 시작"));
				}), 12.5f, FSlateColor(Sub()))
			]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(8.0f, 0.0f, 0.0f, 0.0f)
			[
				Text(Of(Owner, [](STwinDashboard& D) { return Clock(D.Snap().T + D.Draft.LeadS, false); }), 13.5f, FSlateColor(Ink()), true)
			]
		]
		+ SVerticalBox::Slot().AutoHeight()
		[
			Choices<double>(Owner, {{TEXT("지금"), 0.0}, {TEXT("1시간 뒤"), 3600.0}, {TEXT("2시간 뒤"), 7200.0}, {TEXT("3시간 뒤"), 3.0 * 3600.0}, {TEXT("6시간 뒤"), 6.0 * 3600.0}, {TEXT("12시간 뒤"), 12.0 * 3600.0}},
				[](FDashEventInput& E) -> double& { return E.LeadS; })
		]
		// 기간 (출고 지연은 지연 시간이 기간이다)
		+ SVerticalBox::Slot().AutoHeight()
		[
			SNew(SVerticalBox).Visibility(When(Owner, [](STwinDashboard& D) { return D.Draft.Kind != EDashEvent::DeliveryDelay; }))
			+ SVerticalBox::Slot().AutoHeight()[Label(LOCTEXT("Period", "기간"))]
			+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 0.0f, 0.0f, 14.0f)
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().FillWidth(1.0f).VAlign(VAlign_Center)
				[
					Slider(Owner, 3600.0f, LongestS, 3600.0f, [](STwinDashboard& D) { return D.Draft.DurationS < 0.0 ? 12.0f * 3600.0f : static_cast<float>(D.Draft.DurationS); },
						[](STwinDashboard& D, float V) { D.Draft.DurationS = FMath::RoundToDouble(V / 3600.0) * 3600.0; })
				]
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[SliderValue(Owner, [](STwinDashboard& D) { return PeriodText(D.Draft, D.Snap().T + D.Draft.LeadS); }, 250.0f)]
			]
			+ SVerticalBox::Slot().AutoHeight()
			[
				Choices<double>(Owner, {{TEXT("1시간"), 3600.0}, {TEXT("3시간"), 3.0 * 3600.0}, {TEXT("6시간"), 6.0 * 3600.0}, {TEXT("12시간"), 12.0 * 3600.0}, {TEXT("종료 시까지"), -1.0}},
					[](FDashEventInput& E) -> double& { return E.DurationS; })
			]
		];
}

TSharedRef<SWidget> ImpactRows(const FOwner& Owner)
{
	const auto Row = [&Owner](TFunction<FString(STwinDashboard&)> Name, TFunction<FString(STwinDashboard&)> Value, TFunction<bool(STwinDashboard&)> Show)
	{
		return SNew(SBox).Visibility(When(Owner, Show))
			[
				Kv(Text(Of(Owner, Name), 14.0f, FSlateColor(Sub())), Text(Of(Owner, Value), 14.0f, FSlateColor(Ink()), true), 9.0f)
			];
	};
	const auto Zone = [](STwinDashboard& D) { return D.Draft.Kind == EDashEvent::ZoneClosed; };
	const auto Amr = [](STwinDashboard& D) { return D.Draft.Kind == EDashEvent::AmrFault; };
	const auto Delay = [](STwinDashboard& D) { return D.Draft.Kind == EDashEvent::DeliveryDelay; };
	const auto Ship = [](STwinDashboard& D) { return !D.GetImpact().Ship.IsEmpty(); };
	const auto Named = [](const TArray<FString>& Ids, const TCHAR* None) { return Ids.IsEmpty() ? FString(None) : FDashEventInput::Names(Ids); };
	return SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight()[Row([Named](STwinDashboard& D) { return Named(D.Draft.Zones, TEXT("선택한 구역")) + TEXT(" 주차 차량"); }, [](STwinDashboard& D) { return Num(D.GetImpact().Parked) + TEXT("대"); }, Zone)]
		+ SVerticalBox::Slot().AutoHeight()[Row([Named](STwinDashboard& D) { return Named(D.Draft.Zones, TEXT("선택한 구역")) + TEXT(" 입고 예정 차량"); }, [](STwinDashboard& D) { return Num(D.GetImpact().Incoming) + TEXT("대"); }, Zone)]
		+ SVerticalBox::Slot().AutoHeight()[Row([](STwinDashboard& D) { return D.GetImpact().Hub.IsEmpty() ? FString(TEXT("선택한 AMR")) : D.GetImpact().Hub + TEXT(" 구역 AMR"); },
			[](STwinDashboard& D) { return D.GetImpact().Hub.IsEmpty() ? FString(TEXT("없음")) : FString::Printf(TEXT("%d대 → %d대"), D.GetImpact().HubRobots, D.GetImpact().HubLeft); }, Amr)]
		+ SVerticalBox::Slot().AutoHeight()[Row([Named](STwinDashboard& D) { return Named(D.Draft.Factories, TEXT("선택한 공장")) + TEXT(" 지연 차량"); },
			[](STwinDashboard& D)
			{
				const TArray<FString>& Left = D.GetImpact().DelayLeft;
				const int32 N = D.Draft.Factories.Num();
				return N == 0 ? FString(TEXT("없음"))
					: !Left.IsEmpty() ? (N > 1 ? FDashEventInput::Names(Left) + TEXT(" ") : FString()) + TEXT("앞선 지연 진행 중")
					: FString::Printf(TEXT("%s%d대 · %s"), N > 1 ? TEXT("각 ") : TEXT(""), D.Draft.Count, *Dur(D.Draft.DelayS));
			}, Delay)]
		+ SVerticalBox::Slot().AutoHeight()[Row([](STwinDashboard& D) { return D.GetImpact().Ship + TEXT(" 선적 차량"); },
			[](STwinDashboard& D) { return Num(D.GetImpact().ShipCars) + TEXT("대"); }, [Ship, Zone](STwinDashboard& D) { return Ship(D) && Zone(D); })]
		+ SVerticalBox::Slot().AutoHeight()[Row([](STwinDashboard& D) { return D.GetImpact().Ship + TEXT(" 출항까지"); }, [](STwinDashboard& D) { return Dur(D.GetImpact().ToDeparture); }, Ship)];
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

// 미선적 차량. 값이 없으면 -1
int32 NotLoaded(STwinDashboard& D, int32 Level)
{
	return HasSummary(D, Level) ? D.GetOrder().Jobs[Level].Summary.NotLoaded : -1;
}

FString NotLoadedText(STwinDashboard& D, int32 Level)
{
	const int32 N = NotLoaded(D, Level);
	return N < 0 ? FString(TEXT("-")) : Num(N) + TEXT("대");
}

// 단계끼리 미선적 차량 수가 다르다. 덜 싣는 단계가 일찍 끝나므로 단축 시간만으로는 견줄 수 없다
bool LoadsDiffer(STwinDashboard& D)
{
	int32 First = -1;
	for (int32 L = 0; L < DashLevels; ++L)
	{
		const int32 N = NotLoaded(D, L);
		if (N >= 0 && First >= 0 && N != First)
		{
			return true;
		}
		First = First < 0 ? N : First;
	}
	return false;
}

FDashGain CardGain(STwinDashboard& D, int32 Level)
{
	return HasSummary(D, 0) && HasSummary(D, Level) ? GainOf(D.GetOrder().Jobs[0].Summary, D.GetOrder().Jobs[Level].Summary) : FDashGain();
}

// 지연 배 수. 값이 없으면 -1
int32 LateCount(STwinDashboard& D, int32 Level)
{
	return HasSummary(D, Level) ? LateShips(D.GetOrder().Jobs[Level].Summary, D.GetOrder().Jobs[Level].Summary) : -1;
}

// 카드 넷의 큰 글씨. 미선적 차량 수가 다르면 그것, 같고 지연 배 수가 다르면 그것, 모두 같으면 단축 시간 (GainOf 와 같은 차례)
FDashGain::EBy CardBy(STwinDashboard& D)
{
	if (LoadsDiffer(D))
	{
		return FDashGain::EBy::Cars;
	}
	for (int32 L = 1; L < DashLevels; ++L)
	{
		if (CardGain(D, L).By == FDashGain::EBy::Ships)
		{
			return FDashGain::EBy::Ships;
		}
	}
	return FDashGain::EBy::Time;
}

// 미대응과의 선적 시간 차이
FString LoadDiff(STwinDashboard& D, int32 Level)
{
	return Level == 0 || !HasSummary(D, 0) || !HasSummary(D, Level) ? FString(TEXT("-")) : TimeGainText(CardGain(D, Level));
}

// 서버의 failure_reason 을 화면 글로
// 추천 이유는 계산 서버가 쓴 글이다. 화면의 다른 곳과 같은 말로 보이고, 앞의 단계 이름("중간: ")은 카드 제목과 겹쳐 뺀다 (세 줄까지만 들어간다)
FString ReasonText(const FString& Full)
{
	FString Reason = Full;
	for (const TCHAR* Name : {TEXT("무대응: "), TEXT("덜 바꿈: "), TEXT("중간: "), TEXT("많이 바꿈: ")})
	{
		Reason.RemoveFromStart(Name);
	}
	if (Reason.Contains(TEXT("더 싣는 만큼 선적은")))
	{
		// 차를 더 실어 길어진 것이다. 배가 늦는다는 말로 읽히지 않게 (배의 지연은 "척은 늦습니다" 로 따로 있다)
		Reason = Reason.Replace(TEXT("늦게 끝납니다"), TEXT("길어집니다")).Replace(TEXT("늦게 끝나고"), TEXT("길어지고"));
	}
	return Reason.Replace(TEXT("못 싣는 차가"), TEXT("미선적 차량이")).Replace(TEXT("못 싣는 차"), TEXT("미선적 차량"));
}

FString FailureText(const FString& Reason)
{
	return Reason == TEXT("TIMEOUT") ? FString(TEXT("시간 초과"))
		: Reason == TEXT("SCORER_UNREACHABLE") ? FString(TEXT("계산 서버 연결 안 됨"))
		: Reason == TEXT("SCORER_ERROR") ? FString(TEXT("계산 서버 오류"))
		: Reason == TEXT("INTERRUPTED") ? FString(TEXT("계산 중단됨"))
		: Reason;
}

FString SubTitle(STwinDashboard& D, int32 Level)
{
	const FDashEventInput& E = D.GetOrder().Event;
	const bool bZone = E.Kind == EDashEvent::ZoneClosed;
	const FString Zone = FDashEventInput::Names(E.Zones);
	switch (Level)
	{
	case 0: return TEXT("재배치 없음");
	case 1: return (bZone ? Zone + TEXT("의 ") : FString()) + (D.GetImpact().Ship.IsEmpty() ? FString(TEXT("먼저 떠나는 배")) : D.GetImpact().Ship) + TEXT(" 선적 차량");
	case 2: return bZone ? Zone + TEXT(" 주차 차량 + 입고 예정 차량") : FString(TEXT("영향받는 차량 전체"));
	default: return bZone ? Zone + TEXT(" 차량 + 앞을 막는 차량") : FString(TEXT("영향받는 차량 + 앞을 막는 차량"));
	}
}

constexpr float CardPad = 4.0f;                               // 카드 표 줄의 위아래. 추천 이유 세 줄까지 들어간다

TSharedRef<SWidget> ShipRow(const FOwner& Owner, int32 Level, int32 Index)
{
	const auto Eta = [Level, Index](STwinDashboard& D) -> const FDashShipEta*
	{
		return HasSummary(D, Level) && D.GetOrder().Jobs[Level].Summary.Ships.IsValidIndex(Index) ? &D.GetOrder().Jobs[Level].Summary.Ships[Index] : nullptr;
	};
	return SNew(SBox).Visibility(When(Owner, [Eta](STwinDashboard& D) { return Eta(D) != nullptr; }))
		[
			Kv(
				Text(Of(Owner, [Eta](STwinDashboard& D) { const FDashShipEta* E = Eta(D); return E ? FString::Printf(TEXT("%s 출항 %s"), *E->Ship, *DayClock(E->PlannedS, D.GetOrder().BaseS)) : FString(); }),
					13.0f, FSlateColor(Sub())),
				Text(Of(Owner, [Eta](STwinDashboard& D)
				{
					const FDashShipEta* E = Eta(D);
					// 미선적 차량이 남으면 예상 출항은 계획 그대로고 on_time 만 false 다. 지어낸 분을 적지 않는다
					return !E ? FString() : E->bOnTime ? FString(TEXT("정시")) : E->ExpectedS <= E->PlannedS ? FString(TEXT("지연")) : FString::Printf(TEXT("%s 지연"), *Dur(FMath::Max(60.0, E->ExpectedS - E->PlannedS)));
				}), 13.0f, TAttribute<FSlateColor>::CreateLambda([Owner, Eta]()
				{
					const FDash D = Owner.Pin();
					const FDashShipEta* E = D.IsValid() ? Eta(*D) : nullptr;
					return FSlateColor(E && !E->bOnTime ? Late() : OnTime());
				})), CardPad)
		];
}

TSharedRef<SWidget> Card(const FOwner& Owner, int32 Level)
{
	const auto Done = [Level](STwinDashboard& D) { return HasSummary(D, Level); };
	const auto Failed = [Level](STwinDashboard& D) { const FDashJob* J = JobOf(D, Level); return J && J->Status == EDashJob::Failed; };
	const auto Waiting = [Done, Failed](STwinDashboard& D) { return !Done(D) && !Failed(D); };
	const auto Picked = [Level](STwinDashboard& D) { return D.GetOrder().Recommended == Level && D.GetOrder().Status == EDashOrder::Done; };
	const auto Ready = [Done, Picked, Level](STwinDashboard& D) { return Done(D) && (Picked(D) || D.GetPreview() == Level); };      // 단추가 적용인 카드
	const auto IsPicked = [Owner, Picked]() { const FDash D = Owner.Pin(); return D.IsValid() && D->Snap().bReady && Picked(*D); };
	const auto Count = [Level](STwinDashboard& D) { return CardBy(D) == FDashGain::EBy::Cars ? NotLoaded(D, Level) : LateCount(D, Level); };
	const auto Metric = [&Owner](const TAttribute<FText>& Name, TFunction<FString(STwinDashboard&)> Value) { return Kv(Text(Name, 13.0f, FSlateColor(Sub())), Text(Of(Owner, Value), 13.0f), CardPad); };
	const TSharedRef<SWidget> Body =
		SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight()
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[Text(FString(LevelName(Level)), 16.0f, FLinearColor::White, true)]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(10.0f, 0.0f, 0.0f, 0.0f)
			[
				SNew(SBox).Visibility(When(Owner, Picked))[Text(FString(TEXT("추천")), 12.5f, Accent(), true)]
			]
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 2.0f, 0.0f, 0.0f)[Text(Of(Owner, [Level](STwinDashboard& D) { return SubTitle(D, Level); }), 12.5f, FSlateColor(Sub()))]
		// 계산 중
		+ SVerticalBox::Slot().AutoHeight()
		[
			SNew(SBox).Visibility(When(Owner, Waiting)).Padding(FMargin(0.0f, 30.0f))
			[
				Text(Of(Owner, [Level](STwinDashboard& D)
				{
					const FDashJob* J = JobOf(D, Level);
					// 요청이 거절됐으면(400, 409, 다섯 번 받은 429) 서버는 이 단계를 계산하지 않는다. 까닭은 위쪽에 message 로 보인다
					return D.GetOrder().Status == EDashOrder::Failed ? FString(TEXT("요청 실패"))
						: D.GetOrder().Status == EDashOrder::Sending ? FString(TEXT("요청 중")) : J && J->Status == EDashJob::Running ? FString(TEXT("계산 중"))
						: J && J->Status == EDashJob::Cancelled ? FString(TEXT("취소됨")) : FString(TEXT("계산 대기"));
				}), 14.0f, FSlateColor(Sub()))
			]
		]
		// 실패
		+ SVerticalBox::Slot().AutoHeight()
		[
			SNew(SVerticalBox).Visibility(When(Owner, Failed))
			+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 20.0f, 0.0f, 10.0f)
			[
				Text(Of(Owner, [Level](STwinDashboard& D) { const FDashJob* J = JobOf(D, Level); return TEXT("계산 실패 · ") + FailureText(J ? J->Failure : FString()); }),
					14.0f, FSlateColor(Late()), true)
			]
			// 취소된 단계가 있는 요청은 서버가 다시 계산해 주지 않는다 (409)
			+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Left)
			[
				SNew(SBox).Visibility(When(Owner, [](STwinDashboard& D) { return !Algo::AnyOf(D.GetOrder().Jobs, [](const FDashJob& J) { return J.Status == EDashJob::Cancelled; }); }))
				[
					Button(LOCTEXT("Retry", "다시 계산"), Do(Owner, [Level](STwinDashboard& D) { D.Retry(Level); }))
				]
			]
		]
		// 결과
		+ SVerticalBox::Slot().AutoHeight()
		[
			SNew(SVerticalBox).Visibility(When(Owner, Done))
			+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 5.0f, 0.0f, 0.0f)
			[
				SNew(SHorizontalBox).Visibility(When(Owner, [](STwinDashboard& D) { return CardBy(D) != FDashGain::EBy::Time; }))
				+ SHorizontalBox::Slot().AutoWidth()
				[
					BigNumber(Of(Owner, [Count](STwinDashboard& D) { const int32 N = Count(D); return N < 0 ? FString(TEXT("-")) : Num(N); }),
						Of(Owner, [Count](STwinDashboard& D) { return FString(Count(D) < 0 ? TEXT("") : CardBy(D) == FDashGain::EBy::Cars ? TEXT("대") : TEXT("척")); }), 40.0f, 19.0f,
						TAttribute<FSlateColor>::CreateLambda([Owner, IsPicked, Level]()
						{
							const FDash D = Owner.Pin();
							const FDashGain G = D.IsValid() ? CardGain(*D, Level) : FDashGain();
							return FSlateColor(D.IsValid() && G.By == CardBy(*D) && G.IsWorse() ? Late() : IsPicked() ? Accent() : Level == 0 ? Hex(0x8D95A1) : FLinearColor::White);
						}))
				]
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Bottom).Padding(10.0f, 0.0f, 0.0f, 8.0f)
				[
					// 지연 선박이면 선적 시간의 차이도 여기에. 줄을 늘리면 추천 이유가 밀려난다
					Text(Of(Owner, [Level](STwinDashboard& D)
					{
						return CardBy(D) == FDashGain::EBy::Cars ? FString(TEXT("미선적 차량")) : TEXT("지연 선박") + (Level > 0 && HasSummary(D, 0) ? TEXT(" · ") + FirstShipName(D.GetOrder()) + TEXT("선적 ") + LoadDiff(D, Level) : FString());
					}), 13.0f, FSlateColor(Sub()))
				]
			]
			+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 5.0f, 0.0f, 0.0f)
			[
				SNew(SBox).Visibility(When(Owner, [](STwinDashboard& D) { return CardBy(D) == FDashGain::EBy::Time; }))
				[
				BigTime([Owner, Level]() -> TOptional<double>
				{
					const FDash D = Owner.Pin();
					return D.IsValid() && HasSummary(*D, 0) ? TOptional<double>(Saved(*D, Level)) : TOptional<double>();      // 미대응이 없으면 견줄 값이 없다
				}, 40.0f, 19.0f, TAttribute<FSlateColor>::CreateLambda([Owner, Level, IsPicked]()
				{
					const FDash D = Owner.Pin();
					const double S = D.IsValid() ? Saved(*D, Level) : 0.0;
					return FSlateColor(S < -30.0 ? Late() : IsPicked() ? Accent() : Level == 0 ? Hex(0x8D95A1) : FLinearColor::White);
				}), [Owner, Level]() { const FDash D = Owner.Pin(); return FString(D.IsValid() && Saved(*D, Level) < -30.0 ? TEXT(" 늘어남") : TEXT("")); })
				]
			]
			+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 5.0f, 0.0f, 12.0f)
			[
				SNew(SBox).HeightOverride(6.0f)
				[
					SNew(SDashCanvas).OnPaint([Owner, Level](const FDashPainter& P)
					{
						P.Box(FVector2f::ZeroVector, P.Size(), White(0.16f));
						const FDash D = Owner.Pin();
						if (!D.IsValid())
						{
							return;
						}
						// 단축 시간, 미선적 차량 수가 다르면 미대응보다 더 싣는 차, 지연 배 수가 다르면 줄어든 배
						const auto Gain = [&D, By = CardBy(*D)](int32 L)
						{
							return By == FDashGain::EBy::Time ? Saved(*D, L)
								: By == FDashGain::EBy::Ships ? (HasSummary(*D, 0) && HasSummary(*D, L) ? static_cast<double>(LateCount(*D, 0) - LateCount(*D, L)) : 0.0)
								: NotLoaded(*D, 0) < 0 || NotLoaded(*D, L) < 0 ? 0.0 : static_cast<double>(NotLoaded(*D, 0) - NotLoaded(*D, L));
						};
						double Best = 1.0;
						for (int32 L = 1; L < DashLevels; ++L)
						{
							Best = FMath::Max(Best, Gain(L));
						}
						const float F = static_cast<float>(FMath::Clamp(Gain(Level) / Best, 0.0, 1.0));
						P.Box(FVector2f::ZeroVector, FVector2f(P.Size().X * F, P.Size().Y), Accent(), 1);
					})
				]
			]
			+ SVerticalBox::Slot().AutoHeight()[SNew(SBox).Visibility(When(Owner, LoadsDiffer))[Metric(Of(Owner, [](STwinDashboard& D) { return FirstShipName(D.GetOrder()) + TEXT("선적 시간 차이"); }), [Level](STwinDashboard& D) { return LoadDiff(D, Level); })]]
			+ SVerticalBox::Slot().AutoHeight()[SNew(SBox).Visibility(When(Owner, [](STwinDashboard& D) { return !LoadsDiffer(D); }))[Metric(LOCTEXT("NotLoaded", "미선적 차량"), [Level](STwinDashboard& D) { return NotLoadedText(D, Level); })]]
			+ SVerticalBox::Slot().AutoHeight()[Metric(LOCTEXT("Moved", "재배치 차량"), [Level](STwinDashboard& D) { return Num(D.GetOrder().Jobs[Level].Summary.Moved) + TEXT("대"); })]
			+ SVerticalBox::Slot().AutoHeight()[Metric(LOCTEXT("AmrWork", "AMR 작업 시간"), [Level](STwinDashboard& D) { return Dur(D.GetOrder().Jobs[Level].Summary.AmrWorkS); })]
			+ SVerticalBox::Slot().AutoHeight()[ShipRow(Owner, Level, 0)]
			+ SVerticalBox::Slot().AutoHeight()[ShipRow(Owner, Level, 1)]
			+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 4.0f, 0.0f, 0.0f)
			[
				SNew(SBox).MaxDesiredHeight(48.0f).Clipping(EWidgetClipping::ClipToBounds).Visibility(When(Owner, Picked))
				[
					SNew(STextBlock).Text(Of(Owner, [](STwinDashboard& D) { return ReasonText(D.GetOrder().Reason); })).Font(Font(12.5f)).ColorAndOpacity(Sub()).AutoWrapText(true)
				]
			]
		]
		+ SVerticalBox::Slot().FillHeight(1.0f)
		+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 0.0f, 0.0f, 2.0f)
		[
			SNew(SOverlay)
			+ SOverlay::Slot()
			[
				SNew(SBox).HeightOverride(38.0f).Visibility(When(Owner, [Done, Ready, Level](STwinDashboard& D) { return Level > 0 && Done(D) && !Ready(D); }))
				[
					Button(LOCTEXT("Preview", "미리 보기"), Do(Owner, [Level](STwinDashboard& D) { D.Preview(Level); }), false, EButton::Normal, 13.5f, FMargin(0.0f))
				]
			]
			+ SOverlay::Slot()
			[
				SNew(SBox).HeightOverride(38.0f).Visibility(When(Owner, Ready))
				[
					Button(LOCTEXT("Apply", "적용"), Do(Owner, [Level](STwinDashboard& D) { D.Apply(Level); }), false, EButton::Primary, 14.0f, FMargin(0.0f))
				]
			]
		];
	const auto Pick = [Owner, Level]()
	{
		const FDash D = Owner.Pin();
		if (!D.IsValid() || !HasSummary(*D, Level))
		{
			return false;
		}
		D->Preview(Level);
		return true;
	};
	return SNew(SOverlay)
		+ SOverlay::Slot()
		[
			// 바탕을 눌러도 미리 보기가 된다. 추천 카드는 바탕색과 위쪽 선
			SNew(SDashCanvas)
			.OnPaint([Owner, Level, IsPicked](const FDashPainter& P)
			{
				const FDash D = Owner.Pin();
				if (IsPicked())
				{
					P.Box(FVector2f::ZeroVector, P.Size(), Accent(0.09f));
					P.Box(FVector2f::ZeroVector, FVector2f(P.Size().X, 2.0f), Accent(), 1);
				}
				else if (D.IsValid() && D->GetPreview() == Level)
				{
					P.Box(FVector2f::ZeroVector, P.Size(), White(0.05f));
				}
			})
			.OnClick([Pick](const FVector2f&) { return Pick(); })
		]
		+ SOverlay::Slot().Padding(22.0f, 14.0f, 22.0f, 0.0f)
		[
			// 글 위를 눌러도 바탕을 누른 것과 같다
			SNew(SBorder).BorderImage(FCoreStyle::Get().GetBrush("NoBorder")).Padding(0.0f)
			.OnMouseButtonDown_Lambda([Pick](const FGeometry&, const FPointerEvent& Event) { return Event.GetEffectingButton() == EKeys::LeftMouseButton && Pick() ? FReply::Handled() : FReply::Unhandled(); })
			[
				Body
			]
		];
}

TSharedRef<SWidget> Cards(const FOwner& Owner)
{
	TSharedRef<SHorizontalBox> Row = SNew(SHorizontalBox);
	for (int32 L = 0; L < DashLevels; ++L)
	{
		Row->AddSlot().AutoWidth()[VRule()];
		Row->AddSlot().FillWidth(1.0f)[Card(Owner, L)];
	}
	Row->AddSlot().AutoWidth()[VRule()];
	return SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight()[HRule(White(0.3f))]
		+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 12.0f, 0.0f, 8.0f)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[Title(LOCTEXT("CompareTitle", "대응안 비교"), 15.0f)]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(10.0f, 0.0f, 0.0f, 0.0f)[Text(Of(Owner, [](STwinDashboard& D) { return FString(CardBy(D) == FDashGain::EBy::Cars ? TEXT("미선적 차량 · 예측값") : CardBy(D) == FDashGain::EBy::Ships ? TEXT("지연 선박 · 예측값") : *(FirstShipName(D.GetOrder()) + TEXT("선적 단축 시간 · 예측값"))); }), 12.5f, FSlateColor(Sub()))]
			+ SHorizontalBox::Slot().FillWidth(1.0f)
			// 계산이 끝나지 않았거나 서버의 답이 아닐 때만
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
			[
				Text(Of(Owner, [](STwinDashboard& D)
				{
					const FDashOrder& O = D.GetOrder();
					if (!O.Error.IsEmpty())
					{
						return O.Error;
					}
					if (O.IsFinished())
					{
						return O.bFake ? FString(TEXT("서버 연결 안 됨 · 가짜 응답")) : FString();
					}
					int32 Ended = 0;
					for (const FDashJob& Job : O.Jobs)
					{
						Ended += Job.Status == EDashJob::Done || Job.Status == EDashJob::Failed || Job.Status == EDashJob::Cancelled ? 1 : 0;
					}
					return FString::Printf(TEXT("계산 중 %d/%d"), Ended, DashLevels);
				}), 12.5f, TAttribute<FSlateColor>::CreateLambda([Owner]()
				{
					const FDash D = Owner.Pin();
					return FSlateColor(D.IsValid() && (D->GetOrder().bFake || !D->GetOrder().Error.IsEmpty()) ? Late() : Sub());
				}))
			]
		]
		+ SVerticalBox::Slot().FillHeight(1.0f)[Row];
}

TSharedRef<SWidget> EventSummary(const FOwner& Owner)
{
	const auto Row = [&Owner](const FText& Name, TFunction<FString(STwinDashboard&)> Value) { return Kv(Text(Name, 13.0f, FSlateColor(Sub())), Text(Of(Owner, Value), 13.0f)); };
	return SNew(SBox).WidthOverride(452.0f)
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 0.0f, 0.0f, 8.0f)
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().FillWidth(1.0f).VAlign(VAlign_Center)[Title(LOCTEXT("InputEvent", "입력 이벤트"))]
				+ SHorizontalBox::Slot().AutoWidth().Padding(0.0f, 0.0f, 6.0f, 0.0f)[Choice(LOCTEXT("CancelCompare", "취소"), Do(Owner, [](STwinDashboard& D) { D.CancelEvent(); }), false, 26.0f, 12.0f, 11.0f)]
				+ SHorizontalBox::Slot().AutoWidth()[Choice(LOCTEXT("EditEvent", "수정"), Do(Owner, [](STwinDashboard& D) { D.EditEvent(); }), false, 26.0f, 12.0f, 11.0f)]
			]
			+ SVerticalBox::Slot().AutoHeight()[Row(LOCTEXT("Kind", "종류"), [](STwinDashboard& D) { return FString(KindName(D.GetOrder().Event.Kind)); })]
			+ SVerticalBox::Slot().AutoHeight()[Row(LOCTEXT("Target2", "대상"), [](STwinDashboard& D)
			{
				const FDashEventInput& E = D.GetOrder().Event;
				return E.Kind == EDashEvent::ZoneClosed ? FString::Printf(TEXT("%s %s면"), *TargetText(E), *Num(ClosedOf(D.Snap(), E).Num())) : TargetText(E);
			})]
			+ SVerticalBox::Slot().AutoHeight()
			[
				SNew(SBox).Visibility(When(Owner, [](STwinDashboard& D) { return D.GetOrder().Event.StartS > D.GetOrder().BaseS; }))
				[
					Row(LOCTEXT("Start2", "시작"), [](STwinDashboard& D)
					{
						const FDashOrder& O = D.GetOrder();
						return FString::Printf(TEXT("%s · %s 뒤"), *Clock(O.Event.StartS, false), *Dur(O.Event.StartS - O.BaseS));
					})
				]
			]
			+ SVerticalBox::Slot().AutoHeight()[Row(LOCTEXT("Period2", "기간"), [](STwinDashboard& D)
			{
				const FDashEventInput& E = D.GetOrder().Event;
				return E.Kind == EDashEvent::DeliveryDelay ? Dur(E.DelayS) + TEXT(" 지연") : PeriodText(E, E.StartS);
			})]
		];
}

const FDashJob* PreviewJob(STwinDashboard& D)
{
	return HasSummary(D, D.GetPreview()) ? &D.GetOrder().Jobs[D.GetPreview()] : nullptr;
}

TSharedRef<SWidget> MoveList(const FOwner& Owner)
{
	constexpr int32 Rows = 5;
	const auto VinAt = [](STwinDashboard& D, int32 I)
	{
		const FDashJob* Job = PreviewJob(D);
		const int32 A = Job ? I - Job->Moves.Num() : 0;
		return !Job ? FString() : Job->Moves.IsValidIndex(I) ? Job->Moves[I].Vin : Job->Assignments.IsValidIndex(A) ? Job->Assignments[A].Vin : FString();
	};
	const auto WayAt = [](STwinDashboard& D, int32 I)
	{
		const FDashJob* Job = PreviewJob(D);
		const int32 A = Job ? I - Job->Moves.Num() : 0;
		return !Job ? FString() : Job->Moves.IsValidIndex(I) ? Job->Moves[I].From + TEXT(" → ") + Job->Moves[I].To
			: Job->Assignments.IsValidIndex(A) ? TEXT("입고 → ") + Job->Assignments[A].Slot : FString();
	};
	const auto CountOf = [](STwinDashboard& D)
	{
		const FDashJob* Job = PreviewJob(D);
		return Job ? Job->Moves.Num() + Job->Assignments.Num() : 0;
	};
	// 모두 폈을 때의 목록. 보이는 줄만 그린다
	constexpr float RowH = 32.0f;
	const TSharedRef<SWidget> All =
		SNew(SBox)
		.HeightOverride_Lambda([Owner, CountOf]() { const FDash D = Owner.Pin(); return FOptionalSize(D.IsValid() ? RowH * CountOf(*D) : 0.0f); })
		[
			SNew(SDashCanvas).OnPaint([Owner, VinAt, WayAt, CountOf](const FDashPainter& P)
			{
				const FDash D = Owner.Pin();
				const int32 Total = D.IsValid() && D->Snap().bReady ? CountOf(*D) : 0;
				const FSlateFontInfo Bold = Font(13.0f, true), Plain = Font(13.0f);
				for (int32 I = 0; I < Total; ++I)
				{
					const float Y = I * RowH;
					if (!P.SeenRow(Y, RowH))
					{
						continue;
					}
					const FString Vin = VinAt(*D, I), Region = D->RegionOf(Vin);
					P.Box(FVector2f(0.0f, Y), FVector2f(P.Size().X, 1.0f), Rule());
					P.Text(FVector2f(0.0f, Y + 7.0f), Vin.Right(4), Bold, Ink(), 0.0f, true, 1);
					P.Box(FVector2f(54.0f, Y + 11.0f), FVector2f(10.0f, 10.0f), Region.IsEmpty() ? Idle() : RegionColor(Region), 1);
					P.Text(FVector2f(79.0f, Y + 7.0f), WayAt(*D, I), Plain, Ink(), 0.0f, true, 1);
				}
			})
		];
	TSharedRef<SVerticalBox> List = SNew(SVerticalBox);
	for (int32 I = 0; I < Rows; ++I)
	{
		List->AddSlot().AutoHeight()
			[
				SNew(SBox).Visibility(When(Owner, [VinAt, I](STwinDashboard& D) { return !VinAt(D, I).IsEmpty(); }))
				[
					Ruled(
						SNew(SHorizontalBox)
						+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
						[
							SNew(SBox).WidthOverride(54.0f)[Text(Of(Owner, [VinAt, I](STwinDashboard& D) { return VinAt(D, I).Right(4); }), 13.0f, FSlateColor(Ink()), true)]
						]
						+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0.0f, 0.0f, 15.0f, 0.0f)
						[
							Swatch(TAttribute<FSlateColor>::CreateLambda([Owner, VinAt, I]()
							{
								const FDash D = Owner.Pin();
								const FString Region = D.IsValid() ? D->RegionOf(VinAt(*D, I)) : FString();
								return FSlateColor(Region.IsEmpty() ? Idle() : RegionColor(Region));
							}), 10.0f)
						]
						+ SHorizontalBox::Slot().FillWidth(1.0f).VAlign(VAlign_Center)[Text(Of(Owner, [WayAt, I](STwinDashboard& D) { return WayAt(D, I); }), 13.0f)],
						FMargin(0.0f, 7.0f))
				]
			];
	}
	const auto Legend = [](bool bDashed, const FText& Name)
	{
		return SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0.0f, 0.0f, 7.0f, 0.0f)
			[
				SNew(SDashCanvas).Size(FVector2D(22.0, 2.0)).OnPaint([bDashed](const FDashPainter& P)
				{
					for (float X = 0.0f; X < P.Size().X; X += bDashed ? 8.0f : P.Size().X)
					{
						P.Box(FVector2f(X, 0.0f), FVector2f(bDashed ? 6.0f : P.Size().X, 2.0f), Accent());
					}
				})
			]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0.0f, 0.0f, 18.0f, 0.0f)[Text(Name, 12.0f, FSlateColor(Sub()))];
	};
	return SNew(SBox).WidthOverride(400.0f)
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 0.0f, 0.0f, 8.0f)
			[
				Header(LOCTEXT("MoveTitle", "재배치 차량"), Of(Owner, [](STwinDashboard& D)
				{
					const FDashJob* Job = PreviewJob(D);
					return Job ? FString::Printf(TEXT("%s · %s대"), LevelShort(Job->Level), *Num(Job->Moves.Num() + Job->Assignments.Num())) : FString();
				}))
			]
			+ SVerticalBox::Slot().AutoHeight()
			[
				SNew(SBox).Visibility(When(Owner, [](STwinDashboard& D) { return !D.bAllMoves; }))[List]
			]
			+ SVerticalBox::Slot().AutoHeight()
			[
				SNew(SBox).MaxDesiredHeight(380.0f).Visibility(When(Owner, [](STwinDashboard& D) { return D.bAllMoves; }))
				[
					SNew(SScrollBox).ScrollBarThickness(FVector2D(4.0, 4.0)) + SScrollBox::Slot()[All]
				]
			]
			+ SVerticalBox::Slot().AutoHeight()[HRule()]
			+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 8.0f, 0.0f, 0.0f).HAlign(HAlign_Left)
			[
				SNew(SBox).Visibility(When(Owner, [CountOf](STwinDashboard& D) { return CountOf(D) > Rows; }))
				[
					Choice(Of(Owner, [CountOf](STwinDashboard& D) { return D.bAllMoves ? FString(TEXT("접기")) : FString::Printf(TEXT("%s대 더 보기"), *Num(CountOf(D) - Rows)); }),
						Do(Owner, [](STwinDashboard& D) { D.bAllMoves = !D.bAllMoves; }), false, 26.0f, 12.0f, 11.0f)
				]
			]
			+ SVerticalBox::Slot().AutoHeight()
			[
				SNew(SBox).Visibility(When(Owner, [CountOf](STwinDashboard& D) { return PreviewJob(D) && CountOf(D) == 0; }))
				[
					Text(LOCTEXT("NoMoves", "재배치 없음"), 12.0f, FSlateColor(Sub()))
				]
			]
			+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 12.0f, 0.0f, 0.0f)
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().AutoWidth()[Legend(false, LOCTEXT("LegendParked", "주차 차량"))]
				+ SHorizontalBox::Slot().AutoWidth()[Legend(true, LOCTEXT("LegendIncoming", "입고 예정 차량"))]
			]
		];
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

// 칸 여럿이 퍼진 모양을 타원으로: 가운데와 두 축 (m)
struct FSpread
{
	int32 Num = 0, Zone = INDEX_NONE;
	FVector2f Sum = FVector2f::ZeroVector;
	float XX = 0.0f, YY = 0.0f, XY = 0.0f;                 // 첫 칸을 원점으로 잰 제곱의 합
	FVector2f Origin = FVector2f::ZeroVector;

	void Add(const FVector2f& At)
	{
		Origin = Num == 0 ? At : Origin;
		const FVector2f D = At - Origin;
		++Num;
		Sum += D;
		XX += D.X * D.X;
		YY += D.Y * D.Y;
		XY += D.X * D.Y;
	}
	FVector2f Mid() const { return Origin + Sum / FMath::Max(Num, 1); }
	void Axes(FVector2f& Long, FVector2f& Short) const
	{
		const float N = FMath::Max(Num, 1);
		const FVector2f M = Sum / N;
		const float A = XX / N - M.X * M.X, B = YY / N - M.Y * M.Y, C = XY / N - M.X * M.Y;
		const float Turn = 0.5f * FMath::Atan2(2.0f * C, A - B), Half = 0.5f * (A + B), Rest = FMath::Sqrt(FMath::Square(0.5f * (A - B)) + C * C);
		const FVector2f Dir(FMath::Cos(Turn), FMath::Sin(Turn));
		Long = Dir * (1.7f * FMath::Sqrt(FMath::Max(Half + Rest, 0.0f)) + 4.0f);
		Short = FVector2f(-Dir.Y, Dir.X) * (1.7f * FMath::Sqrt(FMath::Max(Half - Rest, 0.0f)) + 4.0f);
	}
};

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
			// 화면 밖이나 아래의 구역(C1)이면 선과 화살표가 비교 카드 글 위로 내려온다. 카드 묶음의 위에서 자른다
			P.Out.PushClip(FSlateClippingZone(P.Geometry.MakeChild(FVector2f(P.Size().X, FMath::Max(P.Size().Y - 408.0f, 0.0f)), FSlateLayoutTransform())));
			ON_SCOPE_EXIT { P.Out.PopClip(); };
			const FDashSnapshot& S = D->Snap();
			const FDashOrder& O = D->GetOrder();
			const auto Height = [&S](int32 Zone) { return S.Zones.IsValidIndex(Zone) ? static_cast<double>(S.Zones[Zone].Z) : 0.0; };
			const auto Oval = [&](const FSpread& Of, const FLinearColor& Color, float Fill, bool bDashed)
			{
				FVector2f Long, Short;
				Of.Axes(Long, Short);
				TArray<FVector2f> Line;
				for (int32 K = 0; K < 40; ++K)
				{
					const float U = UE_TWO_PI * K / 40.0f;
					const FVector2f Q = Of.Mid() + Long * FMath::Cos(U) + Short * FMath::Sin(U);
					FVector2f At;
					if (!D->Project(FVector(Q.X, Q.Y, Height(Of.Zone) + 0.3), P.Geometry, At))
					{
						return;                                    // 카메라 뒤로 넘어가면 그리지 않는다
					}
					Line.Add(At);
				}
				P.Poly(Line, Color.CopyWithNewOpacity(Fill), 0);
				Line.Add(FVector2f(Line[0]));
				if (bDashed)
				{
					P.Dashed(Line, Color, 2.0f, 5.0f, 4.0f, 1);
				}
				else
				{
					P.Lines(Line, Color, 2.0f, 1);
				}
			};
			TArray<FBox2f> Placed;                         // 앞서 그린 꼬리표의 자리
			const auto Tag = [&](const FSpread& Of, const FString& Value, bool bAlert)
			{
				FVector2f At;
				if (!D->Project(FVector(Of.Mid().X, Of.Mid().Y, Height(Of.Zone) + 3.0), P.Geometry, At))
				{
					return;
				}
				// 옆 패널과 아래 묶음의 글자를 가리지 않게
				if (At.Y > P.Size().Y - 420.0f || At.Y < 90.0f || (At.X < 540.0f && At.Y < 540.0f) || (At.X > P.Size().X - 480.0f && At.Y < 380.0f))
				{
					return;
				}
				const FSlateFontInfo TagFont = Font(13.5f, true);
				const FLinearColor Line = bAlert ? Fault() : Accent();
				const FVector2f Extent = FDashPainter::Measure(Value, TagFont);
				// 겹치면 줄기를 늘려 위로 올린다
				float Stem = 26.0f;
				FVector2f BoxAt;
				for (int32 Try = 0; Try < 8; ++Try, Stem += Extent.Y + 14.0f)
				{
					BoxAt = FVector2f(FMath::RoundToFloat(At.X - Extent.X * 0.5f - 4.0f), FMath::RoundToFloat(At.Y - Stem - 6.0f - Extent.Y));
					const FBox2f Mine(BoxAt - FVector2f(6.0f), BoxAt + Extent + FVector2f(14.0f, 10.0f));
					if (!Placed.ContainsByPredicate([&Mine](const FBox2f& Other) { return Other.Intersect(Mine); }))
					{
						break;
					}
				}
				Placed.Add(FBox2f(BoxAt, BoxAt + Extent + FVector2f(8.0f, 6.0f)));
				P.Text(BoxAt + FVector2f(4.0f, 2.0f), Value, TagFont, bAlert ? Hex(0xFFD0CE) : Ink(), 0.0f, true, 6);
				P.Box(BoxAt + FVector2f(0.0f, Extent.Y + 4.0f), FVector2f(Extent.X + 8.0f, 2.0f), Line, 6);
				P.Box(FVector2f(FMath::RoundToFloat(At.X) - 1.0f, BoxAt.Y + Extent.Y + 6.0f), FVector2f(2.0f, At.Y - BoxAt.Y - Extent.Y - 6.0f), Line, 6);
			};

			FSpread AllClosed;                                 // 고른 구역 전체. 새 칸을 받은 차의 화살표가 여기서 나간다
			for (int32 Z = 0; O.Event.Kind == EDashEvent::ZoneClosed && Z < O.Event.Zones.Num(); ++Z)
			{
				const FString& Id = O.Event.Zones[Z];
				FSpread Closed;
				for (const int32 Slot : ClosedOf(S, Id, O.Event.Amount))
				{
					Closed.Add(S.SlotPos[Slot]);
					Closed.Zone = S.SlotZones[Slot];
					AllClosed.Add(S.SlotPos[Slot]);
					AllClosed.Zone = Closed.Zone;
				}
				if (Closed.Num > 0)
				{
					Oval(Closed, Fault(), 0.22f, true);
					const int32 Cars = O.Event.Amount >= 1.0f && S.Zones.IsValidIndex(Closed.Zone) ? S.Zones[Closed.Zone].Parked : D->GetImpact().ParkedOf.FindRef(Id);
					Tag(Closed, FString::Printf(TEXT("%s 사용 불가 · %s대"), *Id, *Num(Cars)), true);
				}
			}
			const FDashJob* Job = PreviewJob(*D);
			if (!Job)
			{
				return;
			}
			// 가는 구역마다 하나로 모은다. 주차 차량은 실선, 입고 예정은 점선
			TMap<int32, FSpread> To[2], From;
			TMap<int32, FSpread> Goal;
			for (int32 I = 0; I < Job->Moves.Num() + Job->Assignments.Num(); ++I)
			{
				const bool bMove = I < Job->Moves.Num();
				const int32 End = Index->Find(S, bMove ? Job->Moves[I].To : Job->Assignments[I - Job->Moves.Num()].Slot);
				const int32 Begin = bMove ? Index->Find(S, Job->Moves[I].From) : INDEX_NONE;
				if (!S.SlotPos.IsValidIndex(End))
				{
					continue;
				}
				const int32 Zone = S.SlotZones[End];
				for (FSpread* Each : {&To[bMove ? 0 : 1].FindOrAdd(Zone), &Goal.FindOrAdd(Zone)})
				{
					Each->Add(S.SlotPos[End]);
					Each->Zone = Zone;
				}
				if (S.SlotPos.IsValidIndex(Begin))
				{
					FSpread& Out = From.FindOrAdd(Zone);
					Out.Add(S.SlotPos[Begin]);
					Out.Zone = S.SlotZones[Begin];
				}
			}
			const auto Arc = [&](const FVector& A, const FVector& B, double Lift, bool bDashed)
			{
				TArray<FVector2f> Line;
				for (int32 K = 0; K <= 28; ++K)
				{
					const double U = K / 28.0;
					FVector2f At;
					if (!D->Project(FMath::Lerp(A, B, U) + FVector(0.0, 0.0, Lift * 4.0 * U * (1.0 - U)), P.Geometry, At))
					{
						return;
					}
					Line.Add(At);
				}
				const FVector2f Tip = Line.Last();
				const FVector2f Dir = (Tip - Line[Line.Num() - 4]).GetSafeNormal();
				const FVector2f Side(-Dir.Y, Dir.X);
				if (bDashed)
				{
					P.Dashed(Line, Accent(), 3.0f, 8.0f, 6.0f, 3);
				}
				else
				{
					P.Lines(Line, Accent(), 3.0f, 3);
				}
				P.Poly({Tip + Dir * 6.0f, Tip - Dir * 12.0f + Side * 9.0f, Tip - Dir * 12.0f - Side * 9.0f}, Accent(), 4);
			};
			for (int32 K = 0; K < 2; ++K)
			{
				for (const TPair<int32, FSpread>& Each : To[K])
				{
					const FSpread* Start = K == 0 ? From.Find(Each.Key) : nullptr;
					const FVector2f Hub = S.Hubs.IsEmpty() ? Each.Value.Mid() : S.Hubs[0];
					const FSpread& Source = Start ? *Start : AllClosed;
					const FVector2f A = Source.Num > 0 ? Source.Mid() : Hub, B = Each.Value.Mid();
					const double Away = FVector2f::Distance(A, B);
					if (Away > 1.0)
					{
						Arc(FVector(A.X, A.Y, Height(Source.Zone) + 1.5), FVector(B.X, B.Y, Height(Each.Key) + 1.5), FMath::Clamp(Away * (K == 0 ? 0.18 : 0.26), 6.0, 60.0), K == 1);
					}
				}
			}
			for (const TPair<int32, FSpread>& Each : Goal)
			{
				Oval(Each.Value, Accent(), 0.16f, false);
				Tag(Each.Value, FString::Printf(TEXT("%s %s대"), S.Zones.IsValidIndex(Each.Key) ? *S.Zones[Each.Key].Id : TEXT(""), *Num(Each.Value.Num)), false);
			}
		});
}

TSharedRef<SWidget> RequestButton(const FOwner& Owner)
{
	const TSharedRef<SWidget> Made = Button(LOCTEXT("Request", "계산 요청"), Do(Owner, [](STwinDashboard& D) { D.RequestOrder(); }), false, EButton::Primary, 14.0f, FMargin(24.0f, 0.0f));
	Made->SetEnabled(On(Owner, [](STwinDashboard& D) { return D.CanRequest(); }));
	return Made;
}

TSharedRef<SWidget> BuildEventInput(const FOwner& Owner)
{
	return SNew(SBox)
		.HAlign(HAlign_Center)
		.VAlign(VAlign_Top)
		.Padding(FMargin(0.0f, 150.0f, 0.0f, 0.0f))
		[
			SNew(SBox).WidthOverride(1260.0f)
			[
				Sheet(
					SNew(SVerticalBox)
					+ SVerticalBox::Slot().AutoHeight()
					[
						SNew(SHorizontalBox)
						+ SHorizontalBox::Slot().FillWidth(1.0f).VAlign(VAlign_Center)[Title(LOCTEXT("EventTitle", "이벤트 입력"), 21.0f)]
						+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0.0f, 0.0f, 28.0f, 0.0f)
						[
							SNew(SHorizontalBox)
							.Visibility(When(Owner, [](STwinDashboard& D) { return !D.Snap().Events.IsEmpty(); }))
							+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0.0f, 0.0f, 10.0f, 0.0f)
							[
								Text(Live(Owner, [](const FDashSnapshot& S) { return AppliedText(S); }), 13.0f, FSlateColor(Mark()), true)
							]
							+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
							[
								Choice(LOCTEXT("InputNew", "새 시나리오"), Do(Owner, [](STwinDashboard& D) { D.NewScenario(); }), false, 28.0f, 12.5f, 11.0f)
							]
						]
						+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[Text(LOCTEXT("BaseTime", "기준 시각 "), 13.0f, FSlateColor(Sub()))]
						+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[Text(Live(Owner, [](const FDashSnapshot& S) { return Clock(S.T); }), 13.0f, FSlateColor(Ink()), true)]
					]
					+ SVerticalBox::Slot().AutoHeight()
					[
						SNew(SHorizontalBox)
						// 왼쪽: 종류와 값
						+ SHorizontalBox::Slot().FillWidth(1.0f).Padding(0.0f, 0.0f, 48.0f, 0.0f)
						[
							SNew(SVerticalBox)
							+ SVerticalBox::Slot().AutoHeight()[Label(LOCTEXT("Kind3", "종류"))]
							+ SVerticalBox::Slot().AutoHeight()[KindButtons(Owner)]
							+ SVerticalBox::Slot().AutoHeight()[EventFields(Owner)]
						]
						// 오른쪽: 대상 위치와 예상 영향
						+ SHorizontalBox::Slot().AutoWidth()
						[
							SNew(SBox).WidthOverride(500.0f)
							[
								SNew(SVerticalBox)
								+ SVerticalBox::Slot().AutoHeight()[Label(LOCTEXT("Where", "대상 위치"))]
								+ SVerticalBox::Slot().AutoHeight()[SNew(SBox).HeightOverride(256.0f)[TargetMap(Owner)]]
								+ SVerticalBox::Slot().AutoHeight()[Label(LOCTEXT("Impact", "예상 영향"))]
								+ SVerticalBox::Slot().AutoHeight()[ImpactRows(Owner)]
							]
						]
					]
					+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 34.0f, 0.0f, 0.0f)
					[
						SNew(SHorizontalBox)
						+ SHorizontalBox::Slot().FillWidth(1.0f)
						+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0.0f, 0.0f, 20.0f, 0.0f)
						[
							SNew(SBox).Visibility(When(Owner, [](STwinDashboard& D) { return !D.CanSend(); }))
							[
								Text(FText::FromString(FDashClient::NoSend()), 13.5f, FSlateColor(Late()))
							]
						]
						+ SHorizontalBox::Slot().AutoWidth().Padding(0.0f, 0.0f, 10.0f, 0.0f)
						[
							Choice(LOCTEXT("Cancel", "취소"), Do(Owner, [](STwinDashboard& D) { D.CancelEvent(); }), false, 38.0f, 13.5f, 18.0f)
						]
						+ SHorizontalBox::Slot().AutoWidth()
						[
							SNew(SBox).HeightOverride(38.0f)
							[
								RequestButton(Owner)
							]
						]
					],
					FMargin(36.0f, 28.0f, 36.0f, 32.0f))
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
			// 재배치 선이 글 위를 지나가지 않게 글 자리를 덮는다
			SNew(SDashCanvas).Visibility(EVisibility::HitTestInvisible).OnPaint([Owner](const FDashPainter& P)
			{
				using FStop = TPair<float, FLinearColor>;
				const FDash D = Owner.Pin();
				const float W = P.Size().X, H = P.Size().Y, List = D.IsValid() && D->bAllMoves ? 480.0f : 260.0f;
				P.Box(FVector2f::ZeroVector, FVector2f(W, 52.0f), Black(0.72f));
				// 아래 끝은 열 줄로 나눠 옅어진다
				for (int32 I = 0; I <= 10; ++I)
				{
					const float A = 1.0f - I / 11.0f, Tall = 6.0f;
					P.Gradient(FVector2f(W - 490.0f, I ? 52.0f + List + (I - 1) * Tall : 52.0f), FVector2f(490.0f, I ? Tall : List), {FStop(0.0f, Black(0.0f)), FStop(0.12f, Black(0.72f * A)), FStop(1.0f, Black(0.78f * A))}, true);
					P.Gradient(FVector2f(0.0f, I ? 480.0f + (I - 1) * Tall : 330.0f), FVector2f(540.0f, I ? Tall : 150.0f), {FStop(0.0f, Black(0.6f * A)), FStop(0.85f, Black(0.5f * A)), FStop(1.0f, Black(0.0f))}, true);
				}
				P.Gradient(FVector2f(0.0f, H - 420.0f), FVector2f(W, 420.0f), {FStop(0.0f, Black(0.0f)), FStop(0.04f, Black(0.55f)), FStop(1.0f, Black(0.55f))}, false);
			})
		]
		+ SOverlay::Slot()
		[
			SNew(SConstraintCanvas)
			.Visibility(EVisibility::SelfHitTestInvisible)
			+ DASH_CORNER(0.0f, 0.0f, 20.0f, 350.0f)[EventSummary(Owner)]
			+ DASH_CORNER(1.0f, 0.0f, -20.0f, 70.0f)[MoveList(Owner)]
			+ SConstraintCanvas::Slot().Alignment(FVector2D::ZeroVector).Anchors(FAnchors(0.0f, 1.0f, 1.0f, 1.0f)).Offset(FMargin(20.0f, -408.0f, 20.0f, 392.0f))[Cards(Owner)]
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
