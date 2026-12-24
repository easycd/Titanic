#include "Dashboard/DashPanels.h"

#include "Dashboard/DashCommon.h"

#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SConstraintCanvas.h"
#include "Widgets/Layout/SWrapBox.h"
#include "Widgets/SOverlay.h"

#define LOCTEXT_NAMESPACE "DashPanels"

using namespace Dash;
using namespace DashUi;

namespace DashUi
{
void DrawYard(const FDashPainter& P, const FDashSnapshot& S, FMapView& View, const FYardMapStyle& Style)
{
	const FVector2f Size = P.Size();
	View.Fit(S.MapBounds, Size, 12.0f);
	const auto Screen = [&View](const TArray<FVector2f>& Points)
	{
		TArray<FVector2f> Out;
		Out.Reserve(Points.Num() + 1);
		for (const FVector2f& Q : Points)
		{
			Out.Add(View.ToScreen(Q));
		}
		return Out;
	};
	const FLinearColor Edge = Hex(0x0E141B);
	// 바다: 해안선에서 그림 아래 끝까지
	const TArray<FVector2f> Coast = Screen(S.Coast);
	for (int32 I = 0; I + 1 < Coast.Num(); ++I)
	{
		const FVector2f& A = Coast[I];
		const FVector2f& B = Coast[I + 1];
		const float X0 = FMath::Max(A.X, 0.0f), X1 = I + 2 < Coast.Num() ? FMath::Min(B.X, Size.X) : Size.X;
		if (X1 - X0 < 0.5f || B.X - A.X < 0.01f)
		{
			continue;
		}
		const auto Y = [&A, &B, &Size](float X) { return FMath::Clamp(A.Y + (B.Y - A.Y) * (X - A.X) / (B.X - A.X), 0.0f, Size.Y); };
		P.Poly({FVector2f(X0, Y(X0)), FVector2f(X1, Y(X1)), FVector2f(X1, Size.Y), FVector2f(X0, Size.Y)}, Hex(0x13263A, 0.55f), 0);
	}
	if (Style.bPaths)
	{
		for (const TArray<FVector2f>& Link : S.Links)
		{
			P.Dashed(Screen(Link), Hex(0x7D5BD6, 0.8f), 2.0f, 5.0f, 3.5f, 1);
		}
	}
	for (const FDashShip& Ship : S.Ships)
	{
		TArray<FVector2f> Hull = Screen(Ship.Outline);
		if (Hull.Num() < 3)
		{
			continue;
		}
		P.Poly(Hull, Hex(0xE8ECF2), 2);
		Hull.Add(FVector2f(Hull[0]));
		P.Lines(Hull, Edge, 1.0f, 3);
	}
	for (int32 Z = 0; Z < S.Zones.Num(); ++Z)
	{
		const FDashZone& Zone = S.Zones[Z];
		TArray<FVector2f> Hull = Screen(Zone.Hull);
		if (Hull.Num() < 3)
		{
			continue;
		}
		const bool bFocus = Z == Style.Focus || Style.More.Contains(Z);
		const float Fill = Zone.Slots > 0 ? static_cast<float>(Zone.Parked) / Zone.Slots : 0.0f;
		if (Zone.bClosed && Zone.Closed >= Zone.Slots)
		{
			P.Hatch(Hull, Hex(0x3A1F24), Fault(), 6.0f, 2.0f, 2);
		}
		else
		{
			P.Poly(Hull, FMath::Lerp(Hex(0x222E40), Hex(0x9FB4D9), Fill), 2);
			if (Zone.bClosed && Zone.ClosedHull.Num() >= 3)
			{
				P.Hatch(Screen(Zone.ClosedHull), Hex(0x3A1F24), Fault(), 6.0f, 2.0f, 2);      // 막힌 열만
			}
		}
		Hull.Add(FVector2f(Hull[0]));
		P.Lines(Hull, bFocus ? Mark() : Edge, bFocus ? 2.5f : 1.2f, bFocus ? 5 : 3);
		if (Style.bNames || bFocus)
		{
			const bool bDark = !Zone.bClosed && Fill > 0.45f;
			P.Text(View.ToScreen(Zone.Center) - FVector2f(0.0f, 7.0f), Zone.Id, Font(9.5f, true), bDark ? Edge : Hex(0xF2F5F9), 0.5f, false, 6);
		}
	}
	if (Style.Closing)
	{
		for (const int32 Slot : *Style.Closing)
		{
			if (S.SlotPos.IsValidIndex(Slot))
			{
				P.Box(View.ToScreen(S.SlotPos[Slot]) - FVector2f(1.0f), FVector2f(2.0f), Fault(), 4);
			}
		}
	}
	if (Style.bPaths)
	{
		for (const FVector2f& Hub : S.Hubs)
		{
			P.Frame(View.ToScreen(Hub) - FVector2f(6.0f), FVector2f(12.0f), Hex(0x3DDC84), 1.5f, 5);
		}
	}
}

namespace
{
constexpr float UnitDrop = 0.22f;                          // 큰 글자와 작은 글자의 밑줄을 맞추는 값 (글자 크기 차이에 곱한다)

TSharedRef<SWidget> Unit(const TAttribute<FText>& Value, float Px, float UnitPx, const TAttribute<FSlateColor>& Color, float Right)
{
	return SNew(SBox).Padding(FMargin(Px * 0.05f, 0.0f, Right, (Px - UnitPx) * UnitDrop))[Text(Value, UnitPx, Color, true)];
}
}

TSharedRef<SWidget> BigTime(TFunction<TOptional<double>()> Seconds, float Px, float UnitPx, const TAttribute<FSlateColor>& Color, TFunction<FString()> Suffix)
{
	const auto Minutes = [Seconds]() -> int64
	{
		const TOptional<double> S = Seconds();
		return S.IsSet() ? FMath::RoundToInt64(FMath::Abs(S.GetValue()) / 60.0) : -1;
	};
	const auto Part = [Minutes](TFunction<FString(int64)> Fn) { return TAttribute<FText>::CreateLambda([Minutes, Fn]() { return FText::FromString(Fn(Minutes())); }); };
	const auto Show = [Minutes](TFunction<bool(int64)> Fn) { return TAttribute<EVisibility>::CreateLambda([Minutes, Fn]() { return Fn(Minutes()) ? EVisibility::SelfHitTestInvisible : EVisibility::Collapsed; }); };
	const auto After = [Suffix]() { return Suffix ? Suffix() : FString(); };
	const auto HasHours = [](int64 M) { return M >= 60; };
	const auto HasMinutes = [](int64 M) { return M >= 0 && (M < 60 || M % 60 != 0); };
	return SNew(SHorizontalBox)
		+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Bottom)
		[
			SNew(SBox).Visibility(Show([](int64 M) { return M < 0; }))[Text(FText::FromString(TEXT("-")), Px, Color, true)]
		]
		+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Bottom)
		[
			SNew(SBox).Visibility(Show(HasHours))[Text(Part([](int64 M) { return Num(M / 60); }), Px, Color, true)]
		]
		+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Bottom)
		[
			SNew(SBox).Visibility(Show(HasHours))[Unit(Part([After](int64 M) { return TEXT("시간") + (M % 60 == 0 ? After() : FString()); }), Px, UnitPx, Color, Px * 0.16f)]
		]
		+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Bottom)
		[
			SNew(SBox).Visibility(Show(HasMinutes))[Text(Part([](int64 M) { return FString::Printf(TEXT("%lld"), M % 60); }), Px, Color, true)]
		]
		+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Bottom)
		[
			SNew(SBox).Visibility(Show(HasMinutes))[Unit(Part([After](int64) { return TEXT("분") + After(); }), Px, UnitPx, Color, 0.0f)]
		];
}

TSharedRef<SWidget> BigNumber(const TAttribute<FText>& Value, const TAttribute<FText>& UnitText, float Px, float UnitPx, const TAttribute<FSlateColor>& Color)
{
	return SNew(SHorizontalBox)
		+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Bottom)[Text(Value, Px, Color, true)]
		+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Bottom)[Unit(UnitText, Px, UnitPx, Color, 0.0f)];
}

TSharedRef<SWidget> BigChange(TFunction<FString(bool bNone)> Value, const TAttribute<FText>& UnitText, float Px, float UnitPx, const TAttribute<FSlateColor>& Color)
{
	const auto Part = [Value](bool bNone) { return TAttribute<FText>::CreateLambda([Value, bNone]() { return FText::FromString(Value(bNone)); }); };
	return SNew(SHorizontalBox)
		+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Bottom)[BigNumber(Part(true), UnitText, Px, UnitPx, FSlateColor(Sub()))]
		+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Bottom)[Unit(FText::FromString(TEXT(" → ")), Px, UnitPx, FSlateColor(Sub()), 0.0f)]
		+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Bottom)[BigNumber(Part(false), UnitText, Px, UnitPx, Color)];
}
}

namespace DashPanels
{
TSharedRef<SWidget> Minimap(const FOwner& Owner)
{
	const TSharedRef<FMapView> View = MakeShared<FMapView>();
	const auto Legend = [](const TSharedRef<SWidget>& Mark, const FText& Label)
	{
		return SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0.0f, 0.0f, 5.0f, 0.0f)[Mark]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[Text(Label, 11.5f, FSlateColor(Sub()))];
	};
	const FMargin Gap(0.0f, 0.0f, 16.0f, 0.0f);
	return SNew(SBox).WidthOverride(452.0f)
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 0.0f, 0.0f, 6.0f)
			[
				Header(LOCTEXT("Map", "야적장 지도"), LOCTEXT("Zoom", "확대"), SNew(SBox).Padding(FMargin(7.0f, 0.0f, 0.0f, 0.0f))[KeyCap(TEXT("M"))])
			]
			+ SVerticalBox::Slot().AutoHeight()
			[
				SNew(SBox).HeightOverride(196.0f)
				[
					SNew(SDashCanvas)
					.OnPaint([Owner, View](const FDashPainter& P)
					{
						P.Box(FVector2f::ZeroVector, P.Size(), Hex(0x06080B, 0.55f));
						const TSharedPtr<STwinDashboard> D = Owner.Pin();
						const FDashSnapshot* S = SnapOf(Owner);
						if (!D.IsValid() || !S || !S->MapBounds.bIsValid)
						{
							return;
						}
						FYardMapStyle Style;
						Style.Focus = S->FocusZone;
						DrawYard(P, *S, *View, Style);
						for (const FDashRobot& Robot : S->Robots)
						{
							const bool bPicked = Robot.Id == D->GetAmr();
							if (Robot.State != EDashRobot::Fault && !bPicked)
							{
								continue;
							}
							const FVector2f At = View->ToScreen(Robot.Pos);
							P.Circle(At, 4.0f, Hex(0x0E141B), 7);
							P.Circle(At, 3.0f, RobotColor(Robot.State), 8);
							P.Ring(At, 9.0f, bPicked ? FLinearColor::White : Hex(0xEF5350, 0.6f), bPicked ? 2.0f : 1.6f, 8);
						}
						// 구역 밖에 있으면 카메라 자리에
						const FVector2f Cam = View->ToScreen(S->Camera);
						if (S->FocusZone == INDEX_NONE && Cam.X >= 6.0f && Cam.Y >= 6.0f && Cam.X <= P.Size().X - 6.0f && Cam.Y <= P.Size().Y - 6.0f)
						{
							P.Frame(Cam - FVector2f(5.0f), FVector2f(10.0f), Mark(), 2.0f, 7);
						}
						// 북쪽
						const FVector2f Mid(P.Size().X - 38.0f, 28.0f);
						const auto Turn = [&Mid](float X, float Y)
						{
							const float C = FMath::Cos(-0.81f), N = FMath::Sin(-0.81f);
							return Mid + FVector2f(X * C - Y * N, X * N + Y * C);
						};
						P.Poly({Turn(0.0f, -15.0f), Turn(5.5f, 6.0f), Turn(0.0f, 2.5f)}, Hex(0xCFD6E2), 7);
						P.Poly({Turn(0.0f, -15.0f), Turn(0.0f, 2.5f), Turn(-5.5f, 6.0f)}, Hex(0xCFD6E2), 7);
						P.Text(Turn(0.0f, 14.0f) - FVector2f(0.0f, 6.0f), TEXT("N"), Font(9.5f), Hex(0xCFD6E2), 0.5f, false, 7);
					})
					.OnClick([Owner, View](const FVector2f& At)
					{
						const TSharedPtr<STwinDashboard> D = Owner.Pin();
						if (!D.IsValid() || !D->Snap().bReady)
						{
							return false;
						}
						const FDashRobot* Near = D->GetMode() != EDashMode::Play ? nullptr : D->Snap().Robots.FindByPredicate([&View, &At](const FDashRobot& R)
						{
							return R.State == EDashRobot::Fault && FVector2f::Distance(View->ToScreen(R.Pos), At) < 10.0f;
						});
						if (Near)
						{
							D->SelectAmr(Near->Id);
							return true;
						}
						const FVector2f World = View->ToWorld(At);
						D->OpenMap(D->Snap().Zones.IndexOfByPredicate([&World](const FDashZone& Z) { return InsideConvex(Z.Hull, World); }));
						return true;
					})
				]
			]
			+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 7.0f, 0.0f, 0.0f)
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0.0f, 0.0f, 6.0f, 0.0f)[Text(LOCTEXT("Occ", "점유율 0"), 11.5f, FSlateColor(Sub()))]
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0.0f, 0.0f, 6.0f, 0.0f)
				[
					SNew(SDashCanvas).Size(FVector2D(64.0, 7.0)).OnPaint([](const FDashPainter& P)
					{
						using FStop = TPair<float, FLinearColor>;
						P.Gradient(FVector2f::ZeroVector, P.Size(), {FStop(0.0f, Hex(0x222E40)), FStop(1.0f, Hex(0x9FB4D9))}, true);
					})
				]
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(Gap)[Text(FText::FromString(TEXT("100%")), 11.5f, FSlateColor(Sub()))]
				+ SHorizontalBox::Slot().AutoWidth().Padding(Gap)
				[
					Legend(SNew(SDashCanvas).Size(FVector2D(10.0, 10.0)).OnPaint([](const FDashPainter& P)
					{
						P.Hatch({FVector2f(0.0f, 0.0f), FVector2f(10.0f, 0.0f), FVector2f(10.0f, 10.0f), FVector2f(0.0f, 10.0f)}, Hex(0x3A1F24), Fault(), 4.0f, 2.0f);
					}), LOCTEXT("Closed", "사용 불가"))
				]
				+ SHorizontalBox::Slot().AutoWidth().Padding(Gap)[Legend(Swatch(FSlateColor(Fault()), 8.0f, true), LOCTEXT("LFault", "AMR 이상"))]
				+ SHorizontalBox::Slot().AutoWidth()
				[
					Legend(SNew(SDashCanvas).Size(FVector2D(10.0, 10.0)).OnPaint([](const FDashPainter& P)
					{
						P.Frame(FVector2f::ZeroVector, P.Size(), Mark(), 2.0f);
					}), LOCTEXT("LCamera", "카메라 위치"))
				]
			]
		];
}

TSharedRef<SWidget> Events(const FOwner& Owner)
{
	TSharedRef<SVerticalBox> List = SNew(SVerticalBox);
	for (int32 I = 0; I < 6; ++I)
	{
		const auto Item = [I](const FDashSnapshot& S) { return S.Events.IsValidIndex(I) ? &S.Events[I] : nullptr; };
		List->AddSlot().AutoHeight()
			[
				SNew(SBox).Visibility(ShowIf(Owner, [I](const FDashSnapshot& S) { return S.Events.IsValidIndex(I); }))
				[
					Ruled(
						SNew(SVerticalBox)
						+ SVerticalBox::Slot().AutoHeight()
						[
							SNew(SHorizontalBox)
							+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0.0f, 0.0f, 7.0f, 0.0f)
							[
								Swatch(TAttribute<FSlateColor>::CreateLambda([Owner, Item]()
								{
									const FDashSnapshot* S = SnapOf(Owner);
									const FDashEvent* E = S ? Item(*S) : nullptr;
									return FSlateColor(E && E->Kind == EDashEvent::DeliveryDelay ? RegionME() : Fault());
								}), 8.0f, true)
							]
							+ SHorizontalBox::Slot().FillWidth(1.0f).VAlign(VAlign_Center)
							[
								Text(Live(Owner, [Item](const FDashSnapshot& S) { const FDashEvent* E = Item(S); return E ? FString(EventName(E->Kind)) : FString(); }), 14.0f, FSlateColor(Ink()), true)
							]
							+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
							[
								Text(Live(Owner, [Item](const FDashSnapshot& S) { const FDashEvent* E = Item(S); return E ? TimeOfDay(E->T) + TEXT(" · ") + E->Status : FString(); }), 12.0f, FSlateColor(Sub()))
							]
						]
						+ SVerticalBox::Slot().AutoHeight().Padding(15.0f, 2.0f, 0.0f, 0.0f)
						[
							Text(Live(Owner, [Item](const FDashSnapshot& S) { const FDashEvent* E = Item(S); return E ? E->Target : FString(); }), 12.5f, FSlateColor(Sub()))
						],
						FMargin(0.0f, 9.0f))
				]
			];
	}
	const auto Add = [&Owner](const FText& Label, EDashEvent Kind)
	{
		const TSharedRef<SWidget> Made = Button(Label, [Owner, Kind]()
		{
			if (const TSharedPtr<STwinDashboard> D = Owner.Pin())
			{
				D->OpenEventInput(static_cast<int32>(Kind));
			}
		}, false, EButton::Normal, 12.5f, FMargin(0.0f));
		// 배가 모두 떠난 뒤에는 잴 선적이 없다
		Made->SetEnabled(TAttribute<bool>::CreateLambda([Owner]()
		{
			const TSharedPtr<STwinDashboard> D = Owner.Pin();
			return D.IsValid() && D->Snap().Ships.ContainsByPredicate([&D](const FDashShip& Ship) { return Ship.Departure > D->Snap().T; });
		}));
		return SNew(SBox).HeightOverride(30.0f)[Made];
	};
	return SNew(SBox).WidthOverride(452.0f)
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 0.0f, 0.0f, 8.0f)
			[
				Header(LOCTEXT("Events", "이벤트"), Live(Owner, [](const FDashSnapshot& S) { return FString::Printf(TEXT("%d건"), S.Events.Num()); }))
			]
			+ SVerticalBox::Slot().AutoHeight()[List]
			// 재배치 진행
			+ SVerticalBox::Slot().AutoHeight()
			[
				SNew(SBox).Visibility(ShowIf(Owner, [](const FDashSnapshot& S) { return S.RelocTotal > 0; }))
				[
					Ruled(
						SNew(SVerticalBox)
						+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 0.0f, 0.0f, 7.0f)
						[
							SNew(SHorizontalBox)
							+ SHorizontalBox::Slot().FillWidth(1.0f)[Text(LOCTEXT("Reloc", "재배치 진행"), 13.0f)]
							+ SHorizontalBox::Slot().AutoWidth()[Text(Live(Owner, [](const FDashSnapshot& S) { return Num(S.RelocDone); }), 13.0f, FSlateColor(Ink()), true)]
							+ SHorizontalBox::Slot().AutoWidth()[Text(Live(Owner, [](const FDashSnapshot& S) { return FString::Printf(TEXT(" / %s대"), *Num(S.RelocTotal)); }), 13.0f, FSlateColor(Sub()))]
						]
						+ SVerticalBox::Slot().AutoHeight()
						[
							SNew(SBox).HeightOverride(5.0f)
							[
								SNew(SDashCanvas).OnPaint([Owner](const FDashPainter& P)
								{
									const FDashSnapshot* S = SnapOf(Owner);
									P.Box(FVector2f::ZeroVector, P.Size(), White(0.2f));
									if (S && S->RelocTotal > 0)
									{
										P.Box(FVector2f::ZeroVector, FVector2f(P.Size().X * FMath::Min(1.0f, static_cast<float>(S->RelocDone) / S->RelocTotal), P.Size().Y), Accent(), 1);
									}
								})
							]
						],
						FMargin(0.0f, 10.0f, 0.0f, 0.0f))
				]
			]
			+ SVerticalBox::Slot().AutoHeight()
			[
				SNew(SBox).Visibility(ShowIf(Owner, [](const FDashSnapshot& S) { return S.RelocTotal <= 0; }))[HRule()]
			]
			+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 16.0f, 0.0f, 0.0f)
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0.0f, 0.0f, 10.0f, 0.0f)[Text(LOCTEXT("AddEvent", "이벤트 추가"), 12.0f, FSlateColor(Sub()))]
				+ SHorizontalBox::Slot().FillWidth(1.0f).Padding(0.0f, 0.0f, 6.0f, 0.0f)[Add(LOCTEXT("AddZone", "구역 폐쇄"), EDashEvent::ZoneClosed)]
				+ SHorizontalBox::Slot().FillWidth(1.0f).Padding(0.0f, 0.0f, 6.0f, 0.0f)[Add(LOCTEXT("AddAmr", "AMR 고장"), EDashEvent::AmrFault)]
				+ SHorizontalBox::Slot().FillWidth(1.0f)[Add(LOCTEXT("AddDelay", "출고 지연"), EDashEvent::DeliveryDelay)]
			]
		];
}

TSharedRef<SWidget> YardStatus(const FOwner& Owner)
{
	TSharedRef<SVerticalBox> LotRows = SNew(SVerticalBox);
	for (int32 L = 0; L < 3; ++L)
	{
		const auto Lot = [L](const FDashSnapshot& S) { return S.Lots.IsValidIndex(L) ? &S.Lots[L] : nullptr; };
		LotRows->AddSlot().AutoHeight().Padding(0.0f, 0.0f, 0.0f, 8.0f)
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
				[
					SNew(SBox).WidthOverride(22.0f)[Text(Live(Owner, [Lot](const FDashSnapshot& S) { const FDashLot* X = Lot(S); return X ? X->Id : FString(); }), 13.0f, FSlateColor(Ink()), true)]
				]
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
				[
					SNew(SDashCanvas).Size(FVector2D(230.0, 8.0)).OnPaint([Owner, Lot](const FDashPainter& P)
					{
						const FDashSnapshot* S = SnapOf(Owner);
						const FDashLot* X = S ? Lot(*S) : nullptr;
						P.Box(FVector2f::ZeroVector, P.Size(), White(0.16f));
						if (!X || X->Slots <= 0)
						{
							return;
						}
						const FLinearColor Tones[DashRegions] = {RegionUS(), RegionEU(), RegionME()};
						float Left = 0.0f;
						for (int32 R = 0; R < DashRegions; ++R)
						{
							const float W = P.Size().X * X->Region[R] / X->Slots;
							if (W > 0.0f)
							{
								P.Box(FVector2f(Left, 0.0f), FVector2f(FMath::Max(W - 2.0f, 1.0f), P.Size().Y), Tones[R], 1);
								Left += W;
							}
						}
						if (X->Closed > 0)
						{
							const float W = FMath::Min(P.Size().X * X->Closed / X->Slots, P.Size().X - Left);
							P.Hatch({FVector2f(Left, 0.0f), FVector2f(Left + W, 0.0f), FVector2f(Left + W, P.Size().Y), FVector2f(Left, P.Size().Y)}, Hex(0x3A1F24), Fault(), 6.0f, 2.0f, 1);
						}
					})
				]
				+ SHorizontalBox::Slot().FillWidth(1.0f)
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
				[
					Text(Live(Owner, [Lot](const FDashSnapshot& S) { const FDashLot* X = Lot(S); return X ? Num(X->Parked) : FString(); }), 13.0f, FSlateColor(Ink()), true)
				]
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
				[
					Text(Live(Owner, [Lot](const FDashSnapshot& S) { const FDashLot* X = Lot(S); return X ? TEXT(" / ") + Num(X->Slots) : FString(); }), 13.0f, FSlateColor(Sub()))
				]
			];
	}
	const auto RegionLegend = [&Owner](int32 R, const TCHAR* Name, const FLinearColor& Tone)
	{
		const FString Label = Name;
		return SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0.0f, 0.0f, 5.0f, 0.0f)[Swatch(FSlateColor(Tone), 10.0f)]
			+ SHorizontalBox::Slot().AutoWidth().Padding(0.0f, 0.0f, 16.0f, 0.0f)
			[
				Text(Live(Owner, [R, Label](const FDashSnapshot& S) { return Label + TEXT(" ") + Num(S.Region[R]); }), 12.0f, FSlateColor(Sub()))
			];
	};
	TSharedRef<SVerticalBox> Sailings = SNew(SVerticalBox);
	for (int32 I = 0; I < 3; ++I)
	{
		const auto Ship = [I](const FDashSnapshot& S) { return S.Ships.IsValidIndex(I) ? &S.Ships[I] : nullptr; };
		Sailings->AddSlot().AutoHeight()
			[
				SNew(SBox).Visibility(ShowIf(Owner, [Ship](const FDashSnapshot& S) { return Ship(S) != nullptr; }))
				[
					Kv(
						SNew(SHorizontalBox)
						+ SHorizontalBox::Slot().AutoWidth().Padding(0.0f, 0.0f, 10.0f, 0.0f)[Text(Live(Owner, [Ship](const FDashSnapshot& S) { const FDashShip* X = Ship(S); return X ? X->Id : FString(); }), 13.0f, FSlateColor(Ink()), true)]
						+ SHorizontalBox::Slot().AutoWidth()
						[
							Text(Live(Owner, [Ship](const FDashSnapshot& S)
							{
								const FDashShip* X = Ship(S);
								return !X ? FString() : X->Capacity > 0 ? FString::Printf(TEXT("%s / %s대"), *Num(X->Aboard), *Num(X->Capacity)) : Num(X->Aboard) + TEXT("대");
							}), 13.0f, FSlateColor(Sub()))
						],
						Text(Live(Owner, [Ship](const FDashSnapshot& S)
						{
							const FDashShip* X = Ship(S);
							if (!X || X->Departure < 0.0)
							{
								return FString(TEXT("-"));
							}
							if (X->Departure <= S.T)
							{
								return X->Left > 0 ? FString::Printf(TEXT("%s 지연 · %s대 남음"), *Duration(FMath::Max(60.0, S.T - X->Departure)), *Num(X->Left)) : FString(TEXT("출항 완료"));
							}
							// 가장 먼저 떠날 배는 남은 시간, 나머지는 출항 시각
							const bool bNext = !S.Ships.ContainsByPredicate([&S, X](const FDashShip& O) { return O.Departure > S.T && O.Departure < X->Departure; });
							return bNext ? Duration(X->Departure - S.T) + TEXT(" 전") : Clock(X->Departure, false);
						}), 13.0f))
				]
			];
	}
	return SNew(SBox).WidthOverride(400.0f)
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight()
			[
				Header(LOCTEXT("Yard", "야적 현황"), Live(Owner, [](const FDashSnapshot& S) { return Num(S.Slots) + TEXT("면"); }))
			]
			+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 0.0f, 0.0f, 6.0f)
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Bottom)
				[
					BigNumber(Live(Owner, [](const FDashSnapshot& S) { return Num(S.Parked); }), LOCTEXT("Cars", "대"), 34.0f, 17.0f, FSlateColor(FLinearColor::White))
				]
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Bottom).Padding(10.0f, 0.0f, 0.0f, 17.0f * 0.22f)
				[
					Text(Live(Owner, [](const FDashSnapshot& S) { return FString::Printf(TEXT("%d%%"), S.Slots > 0 ? FMath::RoundToInt32(100.0 * S.Parked / S.Slots) : 0); }), 17.0f, FSlateColor(Ink()), true)
				]
			]
			+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 0.0f, 0.0f, 14.0f)
			[
				SNew(SBox).HeightOverride(5.0f)
				[
					SNew(SDashCanvas).OnPaint([Owner](const FDashPainter& P)
					{
						const FDashSnapshot* S = SnapOf(Owner);
						P.Box(FVector2f::ZeroVector, P.Size(), White(0.2f));
						if (S && S->Slots > 0)
						{
							P.Box(FVector2f::ZeroVector, FVector2f(P.Size().X * S->Parked / S->Slots, P.Size().Y), Ink(), 1);
						}
					})
				]
			]
			+ SVerticalBox::Slot().AutoHeight()[LotRows]
			+ SVerticalBox::Slot().AutoHeight().Padding(22.0f, 2.0f, 0.0f, 18.0f)
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().AutoWidth()[RegionLegend(0, TEXT("미국"), RegionUS())]
				+ SHorizontalBox::Slot().AutoWidth()[RegionLegend(1, TEXT("유럽"), RegionEU())]
				+ SHorizontalBox::Slot().AutoWidth()[RegionLegend(2, TEXT("중동"), RegionME())]
			]
			+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 0.0f, 0.0f, 6.0f)[Title(LOCTEXT("Sailing", "출항"))]
			+ SVerticalBox::Slot().AutoHeight()[Sailings]
		];
}

namespace
{
// 적용한 대응안의 예측값. 아직 없으면 nullptr
const FDashSummary* Predicted(const FOwner& Owner, bool bNone)
{
	const TSharedPtr<STwinDashboard> D = Owner.Pin();
	if (!D.IsValid() || !D->GetRun().bActive)
	{
		return nullptr;
	}
	const FDashRun& Run = D->GetRun();
	const int32 Level = bNone ? 0 : Run.Level;
	return Level >= 0 && Level < DashLevels && Run.Order.Jobs[0].bSummary && Run.Order.Jobs[Level].bSummary ? &Run.Order.Jobs[Level].Summary : nullptr;
}

// 미대응과 견준 것. 적용한 대응안이 없으면 빈 값
FDashGain PredictedGain(const FOwner& Owner)
{
	const TSharedPtr<STwinDashboard> D = Owner.Pin();
	return D.IsValid() && Predicted(Owner, false) ? GainOf(D->GetRun().Order, D->GetRun().Level) : FDashGain();
}

TAttribute<FText> ReadText(TFunction<FString()> Fn)
{
	return TAttribute<FText>::CreateLambda([Fn]() { return FText::FromString(Fn()); });
}

// 최적화 효과의 한 칸: 값, 증감률, 미대응과 대응안 막대. 값이 음수면 없는 값
TSharedRef<SWidget> EffectMetric(const FOwner& Owner, const TAttribute<FText>& Name, const TCHAR* UnitName, TFunction<double(const FDashSummary&)> Value, float Right = 28.0f)
{
	const FString Suffix = UnitName;
	const auto Get = [Owner, Value](bool bNone) { const FDashSummary* S = Predicted(Owner, bNone); return S ? Value(*S) : -1.0; };
	const auto Digits = [](double V) { return V < 0.0 ? FString(TEXT("-")) : Num(FMath::RoundToInt64(V)); };
	const auto WithUnit = [Digits, Suffix](double V) { return V < 0.0 ? FString(TEXT("-")) : Digits(V) + (Suffix == TEXT("km") ? FString(TEXT(" km")) : Suffix); };
	// 차를 더 실어 늘었거나 덜 실어 줄어든 값은 좋다 나쁘다로 칠하지 않는다
	const auto bByLoad = [Owner](double More)
	{
		const FDashGain G = PredictedGain(Owner);
		return G.By == FDashGain::EBy::Cars && (More > 0.0) == (G.Plan < G.None);
	};
	const auto Bar = [&](const FText& Label, bool bNone)
	{
		return SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[SNew(SBox).WidthOverride(52.0f)[Text(Label, 12.5f, FSlateColor(bNone ? Sub() : Ink()))]]
			+ SHorizontalBox::Slot().FillWidth(1.0f).VAlign(VAlign_Center)
			[
				SNew(SBox).HeightOverride(10.0f)
				[
					SNew(SDashCanvas).OnPaint([Get, bNone](const FDashPainter& P)
					{
						const double V = Get(bNone), Most = FMath::Max3(Get(true), Get(false), 1e-6);
						if (V >= 0.0)
						{
							P.Box(FVector2f::ZeroVector, FVector2f(FMath::Max(2.0f, P.Size().X * static_cast<float>(V / Most)), P.Size().Y), bNone ? White(0.38f) : Accent());
						}
					})
				]
			]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
			[
				SNew(SBox).WidthOverride(62.0f).HAlign(HAlign_Right)[Text(ReadText([Get, WithUnit, bNone]() { return WithUnit(Get(bNone)); }), 12.5f, FSlateColor(bNone ? Sub() : Ink()), !bNone)]
			];
	};
	return SNew(SHorizontalBox)
		+ SHorizontalBox::Slot().AutoWidth()[VRule()]
		+ SHorizontalBox::Slot().FillWidth(1.0f).Padding(28.0f, 0.0f, Right, 0.0f)
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight()[Text(Name, 13.5f, FSlateColor(Sub()))]
			+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 0.0f, 0.0f, 10.0f)
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Bottom)
				[
					BigNumber(ReadText([Get, Digits]() { return Digits(Get(false)); }), ReadText([Get, Suffix]() { return Get(false) < 0.0 ? FString() : Suffix; }), 40.0f, 18.0f, FSlateColor(FLinearColor::White))
				]
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Bottom).Padding(12.0f, 0.0f, 0.0f, 21.0f * 0.22f)
				[
					Text(ReadText([Get]()
					{
						const double N = Get(true), V = Get(false);
						if (N <= 0.0 || V < 0.0)
						{
							return FString();
						}
						const int32 Percent = FMath::RoundToInt32(100.0 * (V - N) / N);
						return FString::Printf(TEXT("%s%d%%"), Percent > 0 ? TEXT("+") : Percent < 0 ? TEXT("−") : TEXT(""), FMath::Abs(Percent));
					}), 19.0f, TAttribute<FSlateColor>::CreateLambda([Get, bByLoad]() { const double N = Get(true), More = N > 0.0 ? (Get(false) - N) / N : 0.0; return FSlateColor(FMath::Abs(More) < 0.005 || bByLoad(More) ? Sub() : More > 0.0 ? Late() : OnTime()); }), true)
				]
			]
			+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 0.0f, 0.0f, 6.0f)[Bar(LOCTEXT("None", "미대응"), true)]
			+ SVerticalBox::Slot().AutoHeight()[Bar(LOCTEXT("Plan", "대응안"), false)]
		];
}

// 배 한 척의 예측: S1 정시 미대응 2시간 10분 지연
TSharedRef<SWidget> EffectShip(const FOwner& Owner, int32 Index)
{
	const auto Eta = [Owner, Index](bool bNone) -> const FDashShipEta*
	{
		const FDashSummary* S = Predicted(Owner, false);
		const FDashShipEta* E = S && S->Ships.IsValidIndex(Index) ? &S->Ships[Index] : nullptr;
		if (!bNone || !E)
		{
			return E;
		}
		const FDashSummary* N = Predicted(Owner, true);
		return N ? N->Ships.FindByPredicate([E](const FDashShipEta& O) { return O.Ship == E->Ship; }) : nullptr;
	};
	const auto State = [](const FDashShipEta* E) { return !E ? FString() : E->bOnTime ? FString(TEXT("정시")) : E->ExpectedS <= E->PlannedS ? FString(TEXT("지연")) : Duration(FMath::Max(60.0, E->ExpectedS - E->PlannedS)) + TEXT(" 지연"); };
	// 칸 너비를 넘으면 미대응 글이 통째로 다음 줄로 내려간다
	return SNew(SHorizontalBox)
		.Visibility_Lambda([Eta]() { return Eta(false) ? EVisibility::SelfHitTestInvisible : EVisibility::Collapsed; })
		+ SHorizontalBox::Slot().AutoWidth().Padding(0.0f, 0.0f, 5.0f, 0.0f)[Text(ReadText([Eta]() { const FDashShipEta* E = Eta(false); return E ? E->Ship : FString(); }), 13.0f, FSlateColor(Ink()), true)]
		+ SHorizontalBox::Slot().FillWidth(1.0f)
		[
			SNew(SWrapBox).UseAllottedSize(true)
			+ SWrapBox::Slot().Padding(0.0f, 0.0f, 8.0f, 0.0f)
			[
				Text(ReadText([Eta, State]() { return State(Eta(false)); }), 13.0f, TAttribute<FSlateColor>::CreateLambda([Eta]() { const FDashShipEta* E = Eta(false); return FSlateColor(E && !E->bOnTime ? Late() : OnTime()); }))
			]
			+ SWrapBox::Slot()
			[
				Text(ReadText([Eta, State]() { const FDashShipEta* N = Eta(true); return N && !N->bOnTime ? TEXT("미대응 ") + State(N) : FString(); }), 13.0f, FSlateColor(Sub()))
			]
		];
}
}

TSharedRef<SWidget> Effect(const FOwner& Owner)
{
	const auto Cut = [Owner]() -> TOptional<double>
	{
		return Predicted(Owner, false) ? TOptional<double>(PredictedGain(Owner).Cut) : TOptional<double>();
	};
	const auto Gain = [Owner]() { return PredictedGain(Owner); };
	const auto IsCount = [Gain]() { const FDashGain G = Gain(); return G.By == FDashGain::EBy::Cars || G.By == FDashGain::EBy::Ships; };
	const TAttribute<FSlateColor> Tone = TAttribute<FSlateColor>::CreateLambda([Gain]() { return FSlateColor(Gain().IsWorse() ? Late() : Accent()); });
	const TAttribute<EVisibility> OnCount = TAttribute<EVisibility>::CreateLambda([IsCount]() { return IsCount() ? EVisibility::SelfHitTestInvisible : EVisibility::Collapsed; });
	const auto Done = [Owner](bool bNone)
	{
		const FDashSummary* S = Predicted(Owner, bNone);
		const TSharedPtr<STwinDashboard> D = Owner.Pin();
		return S && D.IsValid() ? Clock(D->GetRun().Order.BaseS + LoadS(*S, PredictedGain(Owner).Span), false) : FString(TEXT("-"));
	};
	// 구간이 붙은 이름. 적용한 대응안이 없으면 구간 없이
	const auto Named = [Owner](TFunction<FString(const FDashOrder&, const FDashSummary&)> Name, const TCHAR* Plain)
	{
		return ReadText([Owner, Name, Plain]()
		{
			const TSharedPtr<STwinDashboard> D = Owner.Pin();
			const FDashSummary* S = Predicted(Owner, false);
			return D.IsValid() && S ? Name(D->GetRun().Order, *S) : FString(Plain);
		});
	};
	// 배마다 한 줄. 없는 배의 줄은 접힌다
	const TSharedRef<SVerticalBox> Ships = SNew(SVerticalBox);
	for (int32 I = 0; I < 4; ++I)
	{
		Ships->AddSlot().AutoHeight()[EffectShip(Owner, I)];
	}
	// 줄이 늘면 띠가 위로 커진다 (아래에 붙어 있다)
	return SNew(SBox).MinDesiredHeight(200.0f)
		.WidthOverride_Lambda([Owner]()
		{
			// 오른쪽 아래의 선택한 차량 (너비 400) 과 겹치지 않게
			const TSharedPtr<STwinDashboard> D = Owner.Pin();
			const float W = D.IsValid() ? static_cast<float>(D->GetTickSpaceGeometry().GetLocalSize().X) : 0.0f;
			return FOptionalSize(W > 1.0f ? FMath::Clamp(W - 480.0f, 960.0f, 1440.0f) : 1440.0f);
		})
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight()[HRule(White(0.3f))]
			+ SVerticalBox::Slot().FillHeight(1.0f).Padding(0.0f, 14.0f, 0.0f, 0.0f)
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().AutoWidth()
				[
					SNew(SBox).WidthOverride(400.0f)
					[
						SNew(SVerticalBox)
						+ SVerticalBox::Slot().AutoHeight()
						[
							SNew(SHorizontalBox)
							+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Bottom).Padding(0.0f, 0.0f, 10.0f, 0.0f)[Title(LOCTEXT("Effect", "최적화 효과"), 15.0f)]
							+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Bottom)
							[
								Text(ReadText([Owner]()
								{
									const TSharedPtr<STwinDashboard> D = Owner.Pin();
									if (!D.IsValid() || !Predicted(Owner, false))
									{
										return FString(TEXT("미대응 대비 예측값"));
									}
									const int32 Level = D->GetRun().Level;
									return FString(Level > 0 ? TEXT("대응안 ") : TEXT("")) + LevelShort(Level) + TEXT(" · 미대응 대비 예측값");
								}), 12.5f, FSlateColor(Sub()))
							]
							+ SHorizontalBox::Slot().FillWidth(1.0f)
							+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Bottom).Padding(0.0f, 0.0f, 14.0f, 0.0f)
							[
								// 재는 동안에는 적용 취소, 다 재면 같은 자리에 결과 요약
								SNew(SBox).HeightOverride(24.0f)
								.Visibility_Lambda([Owner]() { const TSharedPtr<STwinDashboard> D = Owner.Pin(); return D.IsValid() && D->GetRun().bActive && !D->GetRun().bDone ? EVisibility::SelfHitTestInvisible : EVisibility::Collapsed; })
								.IsEnabled_Lambda([Owner]() { const TSharedPtr<STwinDashboard> D = Owner.Pin(); return D.IsValid() && D->CanUndo(); })
								[
									Button(LOCTEXT("UndoApply", "적용 취소"), [Owner]()
									{
										if (const TSharedPtr<STwinDashboard> D = Owner.Pin())
										{
											D->UndoApply();
										}
									}, false, EButton::Normal, 12.0f, FMargin(8.0f, 0.0f))
								]
							]
							+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Bottom).Padding(0.0f, 0.0f, 14.0f, 0.0f)
							[
								// 결과 요약을 닫고 이어서 재생한 뒤에 다시 연다
								SNew(SBox).HeightOverride(24.0f)
								.Visibility_Lambda([Owner]() { const TSharedPtr<STwinDashboard> D = Owner.Pin(); return D.IsValid() && D->GetRun().bDone ? EVisibility::SelfHitTestInvisible : EVisibility::Collapsed; })
								[
									Button(LOCTEXT("OpenSummary", "결과 요약"), [Owner]()
									{
										// 적용 취소와 같은 자리라, 두 번 누른 것이 여기로 들어올 수 있다
										const TSharedPtr<STwinDashboard> D = Owner.Pin();
										if (D.IsValid() && !D->IsSettling())
										{
											D->ShowSummary();
										}
									}, false, EButton::Normal, 12.0f, FMargin(8.0f, 0.0f))
								]
							]
						]
						+ SVerticalBox::Slot().AutoHeight()
						[
							SNew(SBox).Visibility_Lambda([IsCount]() { return IsCount() ? EVisibility::Collapsed : EVisibility::SelfHitTestInvisible; })
							[
								BigTime(Cut, 62.0f, 26.0f, Tone, [Gain]() { const FDashGain G = Gain(); return FString(G.By != FDashGain::EBy::Time ? TEXT("") : G.IsWorse() ? TEXT(" 늘어남") : TEXT(" 단축")); })
							]
						]
						+ SVerticalBox::Slot().AutoHeight()
						[
							// 미선적 차량이나 지연 배 수가 달라졌으면 그것을 크게, 선적 시간은 아래에 작게
							SNew(SVerticalBox).Visibility(OnCount)
							+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 6.0f, 0.0f, 0.0f)
							[
								Text(ReadText([Gain]() { return FString(Gain().By == FDashGain::EBy::Cars ? TEXT("미선적 차량") : TEXT("지연 선박")); }), 13.5f, FSlateColor(Ink()))
							]
							+ SVerticalBox::Slot().AutoHeight()
							[
								BigChange([Gain](bool bNone) { const FDashGain G = Gain(); return Num(bNone ? G.None : G.Plan); },
									ReadText([Gain]() { return FString(Gain().By == FDashGain::EBy::Cars ? TEXT("대") : TEXT("척")); }), 46.0f, 21.0f, Tone)
							]
							+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 0.0f, 0.0f, 3.0f)
							[
								Text(ReadText([Gain]() { return TimeGainText(Gain()); }), 13.5f, FSlateColor(Sub()))
							]
						]
						+ SVerticalBox::Slot().AutoHeight()
						[
							SNew(SHorizontalBox)
							+ SHorizontalBox::Slot().AutoWidth()[Text(Named([](const FDashOrder& O, const FDashSummary&) { return SpanName(O, SpanOf(O)) + TEXT("선적 완료 "); }, TEXT("선적 완료 ")), 14.0f)]
							+ SHorizontalBox::Slot().AutoWidth()[Text(ReadText([Done]() { return Done(true); }), 14.0f, FSlateColor(Sub()))]
							+ SHorizontalBox::Slot().AutoWidth()[Text(FText::FromString(TEXT(" → ")), 14.0f)]
							+ SHorizontalBox::Slot().AutoWidth()[Text(ReadText([Done]() { return Done(false); }), 14.0f, FSlateColor(Ink()), true)]
						]
						+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 6.0f, 20.0f, 0.0f)[Ships]
					]
				]
				+ SHorizontalBox::Slot().FillWidth(356.0f)[EffectMetric(Owner, Named(RehandleName, TEXT("재이동 횟수")), TEXT("회"), [](const FDashSummary& S) { return static_cast<double>(S.Relocations); })]
				+ SHorizontalBox::Slot().FillWidth(356.0f)[EffectMetric(Owner, LOCTEXT("OutOfOrder", "선적 순서 위반"), TEXT("대"), [](const FDashSummary& S) { return static_cast<double>(S.OutOfOrder); })]
				+ SHorizontalBox::Slot().FillWidth(328.0f)[EffectMetric(Owner, Named(DistanceName, TEXT("AMR 이동 거리")), TEXT("km"), [](const FDashSummary& S) { return S.AmrDistanceM < 0.0 ? -1.0 : S.AmrDistanceM / 1000.0; }, 0.0f)]
			]
		];
}

TSharedRef<SWidget> Vehicle(const FOwner& Owner)
{
	const auto Value = [&Owner](TFunction<FString(const FDashVehicle&)> Fn, const FLinearColor& Color = Ink())
	{
		return Text(Live(Owner, [Fn](const FDashSnapshot& S) { return S.Vehicle.bValid ? Fn(S.Vehicle) : FString(); }), 13.0f, FSlateColor(Color));
	};
	const auto Name = [](const FText& Label) { return Text(Label, 13.0f, FSlateColor(Sub())); };
	return SNew(SBox)
		.WidthOverride(400.0f)
		.Visibility_Lambda([Owner]()
		{
			const TSharedPtr<STwinDashboard> D = Owner.Pin();
			return D.IsValid() && D->Snap().bReady && D->Snap().Vehicle.bValid && !D->AmrRobot() ? EVisibility::SelfHitTestInvisible : EVisibility::Collapsed;
		})
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 0.0f, 0.0f, 6.0f)
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().FillWidth(1.0f).VAlign(VAlign_Center)[Title(LOCTEXT("Vehicle", "선택한 차량"))]
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[Value([](const FDashVehicle& V) { return V.Vin.LeftChop(6); })]
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
				[
					Text(Live(Owner, [](const FDashSnapshot& S) { return S.Vehicle.Vin.Right(6); }), 13.0f, FSlateColor(FLinearColor::White), true)
				]
			]
			+ SVerticalBox::Slot().AutoHeight()
			[
				Kv(Name(LOCTEXT("Model", "차종 · 수출 지역")),
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().AutoWidth()[Value([](const FDashVehicle& V) { return V.Model + TEXT(" · "); })]
					+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(2.0f, 0.0f, 5.0f, 0.0f)
					[
						Swatch(TAttribute<FSlateColor>::CreateLambda([Owner]()
						{
							const FDashSnapshot* S = SnapOf(Owner);
							return FSlateColor(S ? RegionColor(S->Vehicle.Region) : Idle());
						}), 10.0f)
					]
					+ SHorizontalBox::Slot().AutoWidth()[Value([](const FDashVehicle& V) { return FString(RegionName(V.Region)); })])
			]
			+ SVerticalBox::Slot().AutoHeight()
			[
				Kv(Name(LOCTEXT("Slot", "주차 위치")),
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().AutoWidth()[Value([](const FDashVehicle& V) { return V.Slot; })]
					+ SHorizontalBox::Slot().AutoWidth()[Value([](const FDashVehicle& V) { return V.PrevSlot.IsEmpty() ? FString() : FString::Printf(TEXT(" (이전 %s)"), *V.PrevSlot); }, Sub())])
			]
			+ SVerticalBox::Slot().AutoHeight()
			[
				Kv(Name(LOCTEXT("Ship", "선적")), Value([](const FDashVehicle& V)
				{
					const FString Ship = V.Ship.IsEmpty() ? FString(TEXT("-")) : V.Ship;
					return V.Blockers >= 0 ? FString::Printf(TEXT("%s · 출차 시 앞 차량 %d대"), *Ship, V.Blockers) : Ship;
				}))
			]
			+ SVerticalBox::Slot().AutoHeight()[Kv(Name(LOCTEXT("State", "상태")), Value([](const FDashVehicle& V) { return V.Status; }))]
		];
}

TSharedRef<SWidget> AmrCard(const FOwner& Owner)
{
	const auto Robot = [Owner]() -> const FDashRobot*
	{
		const TSharedPtr<STwinDashboard> D = Owner.Pin();
		return D.IsValid() && D->Snap().bReady ? D->AmrRobot() : nullptr;
	};
	const auto Of = [Robot](TFunction<FString(const FDashRobot&)> Fn) { return ReadText([Robot, Fn]() { const FDashRobot* R = Robot(); return R ? Fn(*R) : FString(); }); };
	const auto Row = [Of](const FText& Label, TFunction<FString(const FDashRobot&)> Fn) { return Kv(Text(Label, 13.0f, FSlateColor(Sub())), Text(Of(Fn), 13.0f)); };
	const auto Do = [Owner](TFunction<void(STwinDashboard&)> Fn)
	{
		return [Owner, Fn]()
		{
			if (const TSharedPtr<STwinDashboard> D = Owner.Pin())
			{
				Fn(*D);
			}
		};
	};
	const TSharedRef<SWidget> CloseLabel =
		SNew(SHorizontalBox)
		+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0.0f, 0.0f, 7.0f, 0.0f)[Text(LOCTEXT("CloseAmr", "닫기"), 12.5f)]
		+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[KeyCap(TEXT("Esc"))];
	const TSharedRef<SWidget> Card =
		SNew(SBorder)
		.BorderImage(WhiteBrush())
		.BorderBackgroundColor(Hex(0x06080B, 0.86f))
		.OnMouseButtonDown_Lambda([](const FGeometry&, const FPointerEvent&) { return FReply::Handled(); })
		.Padding(FMargin(18.0f, 16.0f, 18.0f, 14.0f))
		[
			SNew(SBox).WidthOverride(294.0f)
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight()
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().FillWidth(1.0f).VAlign(VAlign_Center)[Text(Of([](const FDashRobot& R) { return R.Id; }), 18.0f, FSlateColor(FLinearColor::White), true)]
					+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0.0f, 0.0f, 7.0f, 0.0f)
					[
						Swatch(TAttribute<FSlateColor>::CreateLambda([Robot]() { const FDashRobot* R = Robot(); return FSlateColor(R ? RobotColor(R->State) : Idle()); }), 8.0f, true)
					]
					+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
					[
						Text(Of([](const FDashRobot& R)
						{
							switch (R.State)
							{
							case EDashRobot::Working: return FString(TEXT("작업 중"));
							case EDashRobot::Charging: return FString(TEXT("충전 중"));
							case EDashRobot::Fault: return R.Battery < 20.0f ? FString(TEXT("이상 · 배터리 부족")) : FString(TEXT("이상 · 고장"));
							default: return FString(TEXT("대기"));
							}
						}), 13.0f, TAttribute<FSlateColor>::CreateLambda([Robot]() { const FDashRobot* R = Robot(); return FSlateColor(R && R->State == EDashRobot::Fault ? Late() : Ink()); }), true)
					]
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 10.0f, 0.0f, 8.0f)
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[Text(LOCTEXT("Battery", "배터리"), 13.0f, FSlateColor(Sub()))]
					+ SHorizontalBox::Slot().FillWidth(1.0f).VAlign(VAlign_Center).Padding(12.0f, 0.0f)
					[
						SNew(SBox).HeightOverride(8.0f)
						[
							SNew(SDashCanvas).OnPaint([Robot](const FDashPainter& P)
							{
								P.Box(FVector2f::ZeroVector, P.Size(), White(0.2f));
								if (const FDashRobot* R = Robot())
								{
									const FLinearColor Tone = R->Battery < 20.0f ? Fault() : R->State == EDashRobot::Charging ? Charging() : Hex(0x7FC8A0);
									P.Box(FVector2f::ZeroVector, FVector2f(P.Size().X * R->Battery / 100.0f, P.Size().Y), Tone, 1);
								}
							})
						]
					]
					+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[Text(Of([](const FDashRobot& R) { return FString::Printf(TEXT("%d%%"), FMath::RoundToInt32(R.Battery)); }), 15.0f, FSlateColor(Ink()), true)]
				]
				+ SVerticalBox::Slot().AutoHeight()[Row(LOCTEXT("Place", "위치"), [](const FDashRobot& R) { return R.Place; })]
				+ SVerticalBox::Slot().AutoHeight()[Row(LOCTEXT("Job", "작업"), [](const FDashRobot& R) { return R.State == EDashRobot::Fault ? FString(TEXT("중단")) : R.Job; })]
				+ SVerticalBox::Slot().AutoHeight()
				[
					SNew(SBox).Visibility_Lambda([Robot]() { const FDashRobot* R = Robot(); return R && R->Since >= 0.0 ? EVisibility::SelfHitTestInvisible : EVisibility::Collapsed; })
					[
						Row(LOCTEXT("Since", "정지 시각"), [](const FDashRobot& R) { return TimeOfDay(R.Since); })
					]
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 10.0f, 0.0f, 0.0f)
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().FillWidth(1.0f).Padding(0.0f, 0.0f, 6.0f, 0.0f)
					[
						SNew(SBox).HeightOverride(30.0f)[Button(LOCTEXT("GoAmr", "카메라 이동"), Do([](STwinDashboard& D) { D.LookAtAmr(); }), true, EButton::Normal, 12.5f, FMargin(0.0f))]
					]
					+ SHorizontalBox::Slot().FillWidth(1.0f)
					[
						SNew(SBox).HeightOverride(30.0f)[Button(CloseLabel, Do([](STwinDashboard& D) { D.SelectAmr(FString()); }), false, EButton::Normal, FMargin(0.0f))]
					]
				]
			]
		];
	const auto InMap = [Owner]() { const TSharedPtr<STwinDashboard> D = Owner.Pin(); return D.IsValid() && D->GetMode() == EDashMode::Map; };
	return SNew(SOverlay)
		.Visibility_Lambda([Robot]() { return Robot() ? EVisibility::SelfHitTestInvisible : EVisibility::Collapsed; })
		// 3D 의 AMR 에 고리를 두르고 카드까지 선을 긋는다
		+ SOverlay::Slot()
		[
			SNew(SDashCanvas).OnPaint([Owner, Robot, InMap](const FDashPainter& P)
			{
				const TSharedPtr<STwinDashboard> D = Owner.Pin();
				const FDashRobot* R = Robot();
				FVector2f At;
				if (!R || InMap() || !D->Project(FVector(R->Pos.X, R->Pos.Y, R->Z + 0.2), P.Geometry, At))
				{
					return;
				}
				P.Ring(At, 13.0f, FLinearColor::White, 2.0f, 1);
				P.Circle(At, 5.0f, RobotColor(R->State), 1);
				if (At.X < 0.0f || At.Y < 0.0f || At.X > P.Size().X || At.Y > P.Size().Y)
				{
					return;
				}
				const FBox2f Rect = D->AmrCardBox();
				const FVector2f To = Rect.GetClosestPointTo(At);
				const float Length = FVector2f::Distance(At, To);
				if (Length > 14.0f)
				{
					P.Lines({At + (To - At) * (13.0f / Length), To}, FLinearColor::White, 1.5f, 1);
				}
			})
		]
		+ SOverlay::Slot()
		[
			SNew(SConstraintCanvas)
			.Visibility(EVisibility::SelfHitTestInvisible)
			+ SConstraintCanvas::Slot()
			.Alignment(FVector2D::ZeroVector)
			.AutoSize(true)
			.Anchors(TAttribute<FAnchors>::CreateLambda([InMap]() { return InMap() ? FAnchors(1.0f, 1.0f) : FAnchors(0.0f, 0.0f); }))
			.Offset(TAttribute<FMargin>::CreateLambda([Owner, InMap]()
			{
				const TSharedPtr<STwinDashboard> D = Owner.Pin();
				const FVector2f At = D.IsValid() ? D->AmrCardBox().Min : FVector2f::ZeroVector;
				return InMap() ? FMargin(-736.0f, -300.0f, 0.0f, 0.0f) : FMargin(At.X, At.Y, 0.0f, 0.0f);      // 지도 확대에서는 격자의 오른쪽 아래
			}))
			[
				Card
			]
		];
}

TSharedRef<SWidget> Tags(const FOwner& Owner)
{
	return SNew(SDashCanvas)
		.OnPaint([Owner](const FDashPainter& P)
		{
			const TSharedPtr<STwinDashboard> D = Owner.Pin();
			if (!D.IsValid() || !D->Snap().bReady)
			{
				return;
			}
			const FDashSnapshot& S = D->Snap();
			// 고장 난 AMR 은 빨간 점
			for (const FDashRobot& Robot : S.Robots)
			{
				FVector2f At;
				if (Robot.State == EDashRobot::Fault && Robot.Id != D->GetAmr() && D->Project(FVector(Robot.Pos.X, Robot.Pos.Y, Robot.Z + 0.2), P.Geometry, At))
				{
					P.Circle(At, 6.5f, FLinearColor::White, 0);
					P.Circle(At, 5.0f, Fault(), 1);
				}
			}
			const FSlateFontInfo TagFont = Font(13.5f, true);
			TArray<FSlateRect> Placed;
			for (const FDashTag& Tag : S.Tags)
			{
				FVector2f At;
				if (!D->Project(Tag.World, P.Geometry, At) || At.X < 0.0f || At.Y < 0.0f || At.X > P.Size().X || At.Y > P.Size().Y)
				{
					continue;
				}
				// 옆 패널 글자와 겹치는 꼬리표는 그리지 않는다
				if (!D->ArePanelsHidden() && ((At.X > P.Size().X - 480.0f && At.Y < 390.0f) || (At.X < 530.0f && At.Y < 680.0f) || At.Y > P.Size().Y - 190.0f))
				{
					continue;
				}
				const FLinearColor Line = Tag.bAlert ? Fault() : Accent();
				const FVector2f Extent = FDashPainter::Measure(Tag.Text, TagFont);
				const float Stem = 26.0f;
				const FVector2f BoxSize(Extent.X + 8.0f, Extent.Y + 4.0f);
				const FVector2f BoxAt(FMath::RoundToFloat(At.X - BoxSize.X * 0.5f), FMath::RoundToFloat(At.Y - Stem - 2.0f - BoxSize.Y));
				// 멀리서 보면 배 두 척이 한자리에 겹친다. 먼저 그린 것만 남긴다
				const FSlateRect Rect(BoxAt.X - 4.0f, BoxAt.Y - 2.0f, BoxAt.X + BoxSize.X + 4.0f, BoxAt.Y + BoxSize.Y + 4.0f);
				if (Placed.ContainsByPredicate([&Rect](const FSlateRect& Other) { return FSlateRect::DoRectanglesIntersect(Rect, Other); }))
				{
					continue;
				}
				Placed.Add(Rect);
				P.Text(BoxAt + FVector2f(4.0f, 2.0f), Tag.Text, TagFont, Tag.bAlert ? Hex(0xFFD0CE) : Ink(), 0.0f, true, 2);
				P.Box(FVector2f(BoxAt.X, BoxAt.Y + BoxSize.Y), FVector2f(BoxSize.X, 2.0f), Line, 2);
				P.Box(FVector2f(FMath::RoundToFloat(At.X) - 1.0f, At.Y - Stem), FVector2f(2.0f, Stem), Line, 2);
			}
		});
}
}

#undef LOCTEXT_NAMESPACE
