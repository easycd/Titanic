#include "Dashboard/DashPanels.h"

#include "Dashboard/DashCanvas.h"
#include "Dashboard/DashModel.h"
#include "Dashboard/DashTheme.h"
#include "Dashboard/TwinDashboard.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "DashPanels"

using namespace Dash;
using DashPanels::FOwner;

namespace
{
const FDashSnapshot* SnapOf(const FOwner& Owner)
{
	const TSharedPtr<STwinDashboard> D = Owner.Pin();
	return D.IsValid() && D->Snap().bReady ? &D->Snap() : nullptr;
}

// 스냅숏에서 글을 만드는 속성. 스냅숏이 없으면 빈 글
TAttribute<FText> Live(const FOwner& Owner, TFunction<FString(const FDashSnapshot&)> Fn)
{
	return TAttribute<FText>::CreateLambda([Owner, Fn]()
	{
		const FDashSnapshot* S = SnapOf(Owner);
		return S ? FText::FromString(Fn(*S)) : FText::GetEmpty();
	});
}

TAttribute<EVisibility> ShowIf(const FOwner& Owner, TFunction<bool(const FDashSnapshot&)> Fn)
{
	return TAttribute<EVisibility>::CreateLambda([Owner, Fn]()
	{
		const FDashSnapshot* S = SnapOf(Owner);
		return S && Fn(*S) ? EVisibility::SelfHitTestInvisible : EVisibility::Collapsed;
	});
}

FSlateFontInfo TitleFont(float Px)
{
	FSlateFontInfo F = Font(Px, true);
	F.LetterSpacing = 100;
	return F;
}

// 패널 제목 줄. Number 는 지도·AMR·야적 현황 앞의 작은 번호, bAccent 면 강조색 제목
TSharedRef<SWidget> Header(const FString& Number, const FText& Title, bool bAccent, const TAttribute<FText>& Meta, const TSharedPtr<SWidget>& Right = nullptr)
{
	TSharedRef<SHorizontalBox> Row = SNew(SHorizontalBox);
	if (!Number.IsEmpty())
	{
		Row->AddSlot().AutoWidth().VAlign(VAlign_Center).Padding(0.0f, 0.0f, 6.0f, 0.0f)[Text(Number, 11.0f, Sub(), true)];
	}
	Row->AddSlot().AutoWidth().VAlign(VAlign_Center)
		[
			SNew(STextBlock).Text(Title).Font(bAccent ? TitleFont(15.0f) : Font(14.5f, true)).ColorAndOpacity(bAccent ? Accent() : Ink())
			.ShadowOffset(FVector2D(0.0, 1.0)).ShadowColorAndOpacity(Black(0.9f))
		];
	Row->AddSlot().FillWidth(1.0f);
	Row->AddSlot().AutoWidth().VAlign(VAlign_Center)[Text(Meta, 12.0f, FSlateColor(Sub()))];
	if (Right.IsValid())
	{
		Row->AddSlot().AutoWidth().VAlign(VAlign_Center)[Right.ToSharedRef()];
	}
	return Row;
}

FLinearColor RobotColor(EDashRobot State)
{
	switch (State)
	{
	case EDashRobot::Working: return Working();
	case EDashRobot::Charging: return Charging();
	case EDashRobot::Fault: return Fault();
	default: return Idle();
	}
}

const TCHAR* EventName(EDashEvent Kind)
{
	switch (Kind)
	{
	case EDashEvent::ZoneClosed: return TEXT("야적장 사용 불가");
	case EDashEvent::AmrFault: return TEXT("AMR 이상");
	default: return TEXT("출고 지연");
	}
}

// 2D 지도의 좌표 변환. 북쪽이 위
struct FMapView
{
	FVector2f Origin = FVector2f::ZeroVector;              // 지도 가운데 (공장 좌표)
	FVector2f Center = FVector2f::ZeroVector;              // 위젯 안 가운데
	float Scale = 1.0f;                                    // px/m

	void Fit(const FBox2f& Bounds, const FVector2f& Size, float Margin)
	{
		const FVector2f Extent = Bounds.GetSize();
		Scale = FMath::Min((Size.X - Margin * 2.0f) / FMath::Max(Extent.X, 1.0f), (Size.Y - Margin * 2.0f) / FMath::Max(Extent.Y, 1.0f));
		Origin = Bounds.GetCenter();
		Center = Size * 0.5f;
	}
	FVector2f ToScreen(const FVector2f& P) const { return FVector2f(Center.X + (P.X - Origin.X) * Scale, Center.Y - (P.Y - Origin.Y) * Scale); }
	FVector2f ToWorld(const FVector2f& P) const { return FVector2f(Origin.X + (P.X - Center.X) / Scale, Origin.Y - (P.Y - Center.Y) / Scale); }
};

bool InsideConvex(const TArray<FVector2f>& Poly, const FVector2f& At)
{
	int32 Sign = 0;
	for (int32 I = 0; I < Poly.Num(); ++I)
	{
		const FVector2f& A = Poly[I];
		const FVector2f& B = Poly[(I + 1) % Poly.Num()];
		const float C = (B.X - A.X) * (At.Y - A.Y) - (B.Y - A.Y) * (At.X - A.X);
		const int32 S = C > 0.0f ? 1 : C < 0.0f ? -1 : 0;
		if (S != 0)
		{
			if (Sign != 0 && S != Sign)
			{
				return false;
			}
			Sign = S;
		}
	}
	return Poly.Num() >= 3;
}

// 위젯 줄 사이 가로선과 함께 쓰는 줄 하나
TSharedRef<SWidget> Ruled(const TSharedRef<SWidget>& Content, FMargin Pad)
{
	return SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight()[HRule()]
		+ SVerticalBox::Slot().AutoHeight().Padding(Pad)[Content];
}
}

namespace DashPanels
{
TSharedRef<SWidget> Events(const FOwner& Owner)
{
	const auto CountBox = [&Owner](TFunction<int32(const FDashSnapshot&)> Count, const FText& Label, const FLinearColor& Tone, const FLinearColor& LabelColor)
	{
		return Box(
			SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center)
			[
				Text(Live(Owner, [Count](const FDashSnapshot& S) { return Num(Count(S)); }), 19.0f, FSlateColor(Ink()), true)
			]
			+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center)[Text(Label, 11.5f, FSlateColor(LabelColor))],
			FLinearColor(Tone.R, Tone.G, Tone.B, 0.16f), FLinearColor(Tone.R, Tone.G, Tone.B, 0.45f), FMargin(6.0f));
	};
	TSharedRef<SVerticalBox> List = SNew(SVerticalBox);
	for (int32 I = 0; I < 6; ++I)
	{
		const auto Item = [I](const FDashSnapshot& S) { return S.Events.IsValidIndex(I) ? &S.Events[I] : nullptr; };
		List->AddSlot().AutoHeight()
			[
				SNew(SBox).Visibility(ShowIf(Owner, [I](const FDashSnapshot& S) { return S.Events.IsValidIndex(I); }))
				[
					Ruled(
						SNew(SHorizontalBox)
						+ SHorizontalBox::Slot().AutoWidth().Padding(0.0f, 0.0f, 9.0f, 0.0f)
						[
							SNew(SBox).WidthOverride(4.0f)
							[
								SNew(SDashCanvas).OnPaint([Owner, Item](const FDashPainter& P)
								{
									const FDashSnapshot* S = SnapOf(Owner);
									const FDashEvent* E = S ? Item(*S) : nullptr;
									P.Box(FVector2f::ZeroVector, P.Size(), E && E->Kind == EDashEvent::DeliveryDelay ? RegionME() : Fault());
								})
							]
						]
						+ SHorizontalBox::Slot().FillWidth(1.0f)
						[
							SNew(SVerticalBox)
							+ SVerticalBox::Slot().AutoHeight()
							[
								SNew(SHorizontalBox)
								+ SHorizontalBox::Slot().FillWidth(1.0f)
								[
									Text(Live(Owner, [Item](const FDashSnapshot& S) { const FDashEvent* E = Item(S); return E ? FString(EventName(E->Kind)) : FString(); }), 13.5f, FSlateColor(Ink()), true)
								]
								+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
								[
									Text(Live(Owner, [Item](const FDashSnapshot& S) { const FDashEvent* E = Item(S); return E ? TimeOfDay(E->T) + TEXT(" · ") + E->Status : FString(); }), 12.0f, FSlateColor(Sub()))
								]
							]
							+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 2.0f, 0.0f, 0.0f)
							[
								Text(Live(Owner, [Item](const FDashSnapshot& S) { const FDashEvent* E = Item(S); return E ? E->Target : FString(); }), 12.5f, FSlateColor(Hex(0xC3CCD8)))
							]
						],
						FMargin(0.0f, 8.0f))
				]
			];
	}
	const FMargin Gap(0.0f, 0.0f, 5.0f, 0.0f);
	const auto Add = [&Owner](const FText& Label, int32 Kind)
	{
		return Button(Label, [Owner, Kind]()
		{
			if (const TSharedPtr<STwinDashboard> D = Owner.Pin())
			{
				D->OpenEventInput(Kind);
			}
		}, false, EButton::Normal, 12.0f, FMargin(0.0f, 6.0f));
	};
	return SNew(SBox).WidthOverride(340.0f)
		[
			Panel(
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 8.0f, 0.0f, 8.0f)
				[
					Header(FString(), LOCTEXT("Events", "이벤트"), true, Live(Owner, [](const FDashSnapshot& S) { return FString::Printf(TEXT("발생 %d건"), S.Events.Num()); }))
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 0.0f, 0.0f, 8.0f)
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().FillWidth(1.0f).Padding(0.0f, 0.0f, 6.0f, 0.0f)
					[
						CountBox([](const FDashSnapshot& S) { return S.Events.FilterByPredicate([](const FDashEvent& E) { return E.Kind == EDashEvent::ZoneClosed; }).Num(); },
							LOCTEXT("ZoneClosed", "야적장 사용 불가"), Fault(), Hex(0xFFB3B1))
					]
					+ SHorizontalBox::Slot().FillWidth(1.0f).Padding(0.0f, 0.0f, 6.0f, 0.0f)
					[
						CountBox([](const FDashSnapshot& S) { return S.RobotCount[static_cast<int32>(EDashRobot::Fault)]; }, LOCTEXT("AmrFault", "AMR 이상"), Fault(), Hex(0xFFB3B1))
					]
					+ SHorizontalBox::Slot().FillWidth(1.0f)
					[
						CountBox([](const FDashSnapshot& S)
						{
							int32 N = 0;
							for (const FDashEvent& E : S.Events)
							{
								N += E.Kind == EDashEvent::DeliveryDelay ? E.Count : 0;
							}
							return N;
						}, LOCTEXT("Delayed", "지연 차량"), RegionME(), Hex(0xF3C08E))
					]
				]
				+ SVerticalBox::Slot().AutoHeight()[List]
				// 재배치 진행률
				+ SVerticalBox::Slot().AutoHeight()
				[
					SNew(SBox).Visibility(ShowIf(Owner, [](const FDashSnapshot& S) { return S.RelocTotal > 0; }))
					[
						Ruled(
							SNew(SVerticalBox)
							+ SVerticalBox::Slot().AutoHeight()
							[
								SNew(SHorizontalBox)
								+ SHorizontalBox::Slot().FillWidth(1.0f)[Text(LOCTEXT("Reloc", "재배치"), 13.0f, FSlateColor(Ink()), true)]
								+ SHorizontalBox::Slot().AutoWidth()
								[
									Text(Live(Owner, [](const FDashSnapshot& S) { return S.RelocReceived >= 0.0 ? TimeOfDay(S.RelocReceived) + TEXT(" 결과 수신") : FString(); }), 12.0f, FSlateColor(Sub()))
								]
							]
							+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 7.0f, 0.0f, 5.0f)
							[
								SNew(SHorizontalBox)
								+ SHorizontalBox::Slot().FillWidth(1.0f)[Text(LOCTEXT("Progress", "진행률"), 13.0f, FSlateColor(Hex(0xC3CCD8)))]
								+ SHorizontalBox::Slot().AutoWidth()
								[
									Text(Live(Owner, [](const FDashSnapshot& S) { return FString::Printf(TEXT("%s / %s대"), *Num(S.RelocDone), *Num(S.RelocTotal)); }), 13.0f, FSlateColor(Ink()), true)
								]
							]
							+ SVerticalBox::Slot().AutoHeight()
							[
								SNew(SBox).HeightOverride(7.0f)
								[
									SNew(SDashCanvas).OnPaint([Owner](const FDashPainter& P)
									{
										const FDashSnapshot* S = SnapOf(Owner);
										P.Box(FVector2f::ZeroVector, P.Size(), White(0.12f));
										if (S && S->RelocTotal > 0)
										{
											P.Box(FVector2f::ZeroVector, FVector2f(P.Size().X * S->RelocDone / S->RelocTotal, P.Size().Y), Accent(), 1);
										}
									})
								]
							],
							FMargin(0.0f, 10.0f, 0.0f, 0.0f))
					]
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 12.0f, 0.0f, 8.0f)
				[
					Ruled(
						SNew(SVerticalBox)
						+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 0.0f, 0.0f, 7.0f)[Text(LOCTEXT("AddEvent", "이벤트 추가"), 13.0f, FSlateColor(Ink()), true)]
						+ SVerticalBox::Slot().AutoHeight()
						[
							SNew(SHorizontalBox)
							+ SHorizontalBox::Slot().FillWidth(1.0f).Padding(Gap)[Add(LOCTEXT("AddZone", "＋ 구역 폐쇄"), static_cast<int32>(EDashEvent::ZoneClosed))]
							+ SHorizontalBox::Slot().FillWidth(1.0f).Padding(Gap)[Add(LOCTEXT("AddAmr", "＋ AMR 고장"), static_cast<int32>(EDashEvent::AmrFault))]
							+ SHorizontalBox::Slot().FillWidth(1.0f)[Add(LOCTEXT("AddDelay", "＋ 출고 지연"), static_cast<int32>(EDashEvent::DeliveryDelay))]
						],
						FMargin(0.0f, 10.0f, 0.0f, 0.0f))
				])
		];
}

TSharedRef<SWidget> Amr(const FOwner& Owner)
{
	const auto StatBox = [&Owner](EDashRobot State, const FText& Label)
	{
		return Box(
			SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight()
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0.0f, 0.0f, 5.0f, 0.0f)[Swatch(FSlateColor(RobotColor(State)), 9.0f, true)]
				+ SHorizontalBox::Slot().AutoWidth()[Text(Label, 11.5f, FSlateColor(Sub()))]
			]
			+ SVerticalBox::Slot().AutoHeight()
			[
				Text(Live(Owner, [State](const FDashSnapshot& S) { return Num(S.RobotCount[static_cast<int32>(State)]); }), 20.0f, FSlateColor(Ink()), true)
			],
			White(0.05f), White(0.10f), FMargin(8.0f, 6.0f));
	};
	const float IdW = 88.0f, PlaceW = 76.0f, BatteryW = 74.0f;
	const auto Head = [](const FText& Label) { return Text(Label, 11.5f, FSlateColor(Sub())); };
	TSharedRef<SScrollBox> Rows = SNew(SScrollBox).ScrollBarThickness(FVector2D(4.0, 4.0));
	for (int32 I = 0; I < 64; ++I)
	{
		const auto Item = [I](const FDashSnapshot& S) { return S.Robots.IsValidIndex(I) ? &S.Robots[I] : nullptr; };
		Rows->AddSlot()
			[
				SNew(SBox).Visibility_Lambda([Owner, I]()
				{
					const TSharedPtr<STwinDashboard> D = Owner.Pin();
					return D.IsValid() && D->Snap().Robots.IsValidIndex(I) && (D->bAmrExpanded || I < 8) ? EVisibility::Visible : EVisibility::Collapsed;
				})
				[
					Button(
						Ruled(
							SNew(SHorizontalBox)
							+ SHorizontalBox::Slot().AutoWidth()
							[
								SNew(SBox).WidthOverride(IdW)
								[
									SNew(SHorizontalBox)
									+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0.0f, 0.0f, 5.0f, 0.0f)
									[
										Swatch(TAttribute<FSlateColor>::CreateLambda([Owner, Item]()
										{
											const FDashSnapshot* S = SnapOf(Owner);
											const FDashRobot* R = S ? Item(*S) : nullptr;
											return FSlateColor(R ? RobotColor(R->State) : Idle());
										}), 9.0f, true)
									]
									+ SHorizontalBox::Slot().AutoWidth()[Text(Live(Owner, [Item](const FDashSnapshot& S) { const FDashRobot* R = Item(S); return R ? R->Id : FString(); }), 12.5f, FSlateColor(Ink()), true)]
								]
							]
							+ SHorizontalBox::Slot().AutoWidth()
							[
								SNew(SBox).WidthOverride(PlaceW)
								[
									Text(Live(Owner, [Item](const FDashSnapshot& S) { const FDashRobot* R = Item(S); return R ? R->Place : FString(); }), 12.5f, FSlateColor(Sub()))
								]
							]
							+ SHorizontalBox::Slot().FillWidth(1.0f).Padding(0.0f, 0.0f, 8.0f, 0.0f)
							[
								SNew(SBox).Clipping(EWidgetClipping::ClipToBounds)       // 긴 작업 글자가 배터리 칸을 덮지 않게
								[
									Text(Live(Owner, [Item](const FDashSnapshot& S) { const FDashRobot* R = Item(S); return R ? R->Job : FString(); }), 12.5f, FSlateColor(Ink()))
								]
							]
							+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
							[
								SNew(SBox).WidthOverride(BatteryW)
								[
									SNew(SHorizontalBox)
									+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
									[
										SNew(SDashCanvas).Size(FVector2D(40.0, 7.0)).OnPaint([Owner, Item](const FDashPainter& P)
										{
											const FDashSnapshot* S = SnapOf(Owner);
											const FDashRobot* R = S ? Item(*S) : nullptr;
											P.Box(FVector2f::ZeroVector, P.Size(), White(0.12f));
											if (R)
											{
												const FLinearColor Tone = R->State == EDashRobot::Charging ? Charging() : R->Battery < 20.0f ? Fault() : Hex(0x7FC8A0);
												P.Box(FVector2f::ZeroVector, FVector2f(P.Size().X * R->Battery / 100.0f, P.Size().Y), Tone, 1);
											}
										})
									]
									+ SHorizontalBox::Slot().FillWidth(1.0f).HAlign(HAlign_Right)
									[
										Text(Live(Owner, [Item](const FDashSnapshot& S) { const FDashRobot* R = Item(S); return R ? FString::Printf(TEXT("%d%%"), FMath::RoundToInt32(R->Battery)) : FString(); }), 12.5f, FSlateColor(Ink()))
									]
								]
							],
							FMargin(4.0f, 6.0f)),
						[Owner, Item]()
						{
							const TSharedPtr<STwinDashboard> D = Owner.Pin();
							const FDashRobot* R = D.IsValid() && D->Snap().bReady ? Item(D->Snap()) : nullptr;
							if (R)
							{
								D->LookAt(R->Pos, R->Z);
							}
						},
						false, EButton::Ghost, FMargin(0.0f), HAlign_Fill)
				]
			];
	}
	return SNew(SBox).WidthOverride(400.0f)
		[
			Panel(
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 8.0f, 0.0f, 8.0f)
				[
					Header(TEXT("2"), LOCTEXT("Amr", "AMR 상태"), true, Live(Owner, [](const FDashSnapshot& S)
					{
						return FString::Printf(TEXT("총 %d대 · %s"), S.Robots.Num(), *FString::Join(S.HubCounts, TEXT(" · ")));
					}))
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 0.0f, 0.0f, 10.0f)
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().FillWidth(1.0f).Padding(0.0f, 0.0f, 5.0f, 0.0f)[StatBox(EDashRobot::Working, LOCTEXT("Working", "작업 중"))]
					+ SHorizontalBox::Slot().FillWidth(1.0f).Padding(0.0f, 0.0f, 5.0f, 0.0f)[StatBox(EDashRobot::Idle, LOCTEXT("Idle", "대기"))]
					+ SHorizontalBox::Slot().FillWidth(1.0f).Padding(0.0f, 0.0f, 5.0f, 0.0f)[StatBox(EDashRobot::Charging, LOCTEXT("Charging", "충전 중"))]
					+ SHorizontalBox::Slot().FillWidth(1.0f)[StatBox(EDashRobot::Fault, LOCTEXT("Fault", "이상"))]
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(4.0f, 0.0f, 4.0f, 6.0f)
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().AutoWidth()[SNew(SBox).WidthOverride(IdW)[Head(LOCTEXT("Id", "ID"))]]
					+ SHorizontalBox::Slot().AutoWidth()[SNew(SBox).WidthOverride(PlaceW)[Head(LOCTEXT("Place", "위치"))]]
					+ SHorizontalBox::Slot().FillWidth(1.0f)[Head(LOCTEXT("Job", "작업"))]
					+ SHorizontalBox::Slot().AutoWidth()[SNew(SBox).WidthOverride(BatteryW)[Head(LOCTEXT("Battery", "배터리"))]]
				]
				+ SVerticalBox::Slot().AutoHeight()
				[
					SNew(SBox).MaxDesiredHeight(560.0f)[Rows]
				]
				+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center).Padding(0.0f, 6.0f, 0.0f, 8.0f)
				[
					SNew(SBox).Visibility(ShowIf(Owner, [](const FDashSnapshot& S) { return S.Robots.Num() > 8; }))
					[
						Button(Live(Owner, [Owner](const FDashSnapshot& S)
						{
							const TSharedPtr<STwinDashboard> D = Owner.Pin();
							return D.IsValid() && D->bAmrExpanded ? FString(TEXT("접기")) : FString::Printf(TEXT("%d대 더 보기"), S.Robots.Num() - 8);
						}), [Owner]()
						{
							if (const TSharedPtr<STwinDashboard> D = Owner.Pin())
							{
								D->bAmrExpanded = !D->bAmrExpanded;
							}
						}, false, EButton::Ghost, 12.0f, FMargin(8.0f, 2.0f))
					]
				])
		];
}

TSharedRef<SWidget> Minimap(const FOwner& Owner)
{
	const TSharedRef<FMapView> View = MakeShared<FMapView>();
	const auto Legend = [](const TSharedRef<SWidget>& Mark, const FText& Label)
	{
		return SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0.0f, 0.0f, 5.0f, 0.0f)[Mark]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[Text(Label, 11.5f, FSlateColor(Ink()))];
	};
	const FMargin Gap(0.0f, 0.0f, 11.0f, 0.0f);
	return SNew(SBox).WidthOverride(574.0f).HeightOverride(356.0f)
		[
			Panel(
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 6.0f, 0.0f, 2.0f)
				[
					Header(TEXT("1"), LOCTEXT("Map", "야적장 2D 지도"), false, LOCTEXT("Zoom", "확대"),
						SNew(SBox).Padding(FMargin(6.0f, 0.0f, 0.0f, 0.0f))[KeyCap(TEXT("M"))])
				]
				+ SVerticalBox::Slot().FillHeight(1.0f)
				[
					SNew(SDashCanvas)
					.OnPaint([Owner, View](const FDashPainter& P)
					{
						const FDashSnapshot* S = SnapOf(Owner);
						if (!S || !S->MapBounds.bIsValid)
						{
							return;
						}
						View->Fit(S->MapBounds, P.Size(), 6.0f);
						const auto Screen = [&View](const TArray<FVector2f>& Points)
						{
							TArray<FVector2f> Out;
							Out.Reserve(Points.Num() + 1);
							for (const FVector2f& Q : Points)
							{
								Out.Add(View->ToScreen(Q));
							}
							return Out;
						};
						const FLinearColor Edge = Hex(0x0E141B);
						for (const FDashShip& Ship : S->Ships)
						{
							TArray<FVector2f> Hull = Screen(Ship.Outline);
							P.Poly(Hull, Hex(0xE8ECF2));
							Hull.Add(FVector2f(Hull[0]));
							P.Lines(Hull, Edge, 1.5f, 1);
						}
						for (int32 Z = 0; Z < S->Zones.Num(); ++Z)
						{
							const FDashZone& Zone = S->Zones[Z];
							TArray<FVector2f> Hull = Screen(Zone.Hull);
							if (Hull.Num() < 3)
							{
								continue;
							}
							const float Fill = Zone.Slots > 0 ? static_cast<float>(Zone.Parked) / Zone.Slots : 0.0f;
							const FLinearColor Tone = FLinearColor::LerpUsingHSV(Hex(0x222E40), Hex(0x9FB4D9), Fill);
							if (Zone.bClosed)
							{
								P.Hatch(Hull, Hex(0x3A1F24), Fault(), 6.0f, 2.5f);
							}
							else
							{
								P.Poly(Hull, Tone);
							}
							Hull.Add(FVector2f(Hull[0]));
							P.Lines(Hull, Z == S->FocusZone ? Mark() : Edge, Z == S->FocusZone ? 3.0f : 1.5f, Z == S->FocusZone ? 3 : 2);
							const bool bDark = !Zone.bClosed && Fill > 0.45f;
							P.Text(View->ToScreen(Zone.Center) - FVector2f(0.0f, 7.0f), Zone.Id, Font(10.5f, true), bDark ? Edge : Hex(0xF2F5F9), 0.5f, false, 3);
						}
						for (const FVector2f& Bay : S->Bays)
						{
							const FVector2f At = View->ToScreen(Bay);
							P.Frame(At - FVector2f(2.0f, 2.0f), FVector2f(4.0f, 4.0f), Hex(0x3DDC84), 1.0f, 2);
						}
						for (const FDashRobot& Robot : S->Robots)
						{
							const FVector2f At = View->ToScreen(Robot.Pos);
							P.Circle(At, 4.5f, Edge, 3);
							P.Circle(At, 3.5f, RobotColor(Robot.State), 4);
						}
						const FVector2f Cam = View->ToScreen(S->Camera);
						if (Cam.X >= 0.0f && Cam.Y >= 0.0f && Cam.X <= P.Size().X && Cam.Y <= P.Size().Y)
						{
							P.Frame(Cam - FVector2f(6.0f, 6.0f), FVector2f(12.0f, 12.0f), Mark(), 2.0f, 4);
						}
					})
					.OnClick([Owner, View](const FVector2f& At)
					{
						const TSharedPtr<STwinDashboard> D = Owner.Pin();
						if (!D.IsValid() || !D->Snap().bReady)
						{
							return false;
						}
						const FVector2f World = View->ToWorld(At);
						D->OpenMap(D->Snap().Zones.IndexOfByPredicate([&World](const FDashZone& Z) { return InsideConvex(Z.Hull, World); }));
						return true;
					})
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 4.0f, 0.0f, 6.0f)
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0.0f, 0.0f, 5.0f, 0.0f)[Text(LOCTEXT("Occ", "점유율"), 11.5f, FSlateColor(Sub()))]
					+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0.0f, 0.0f, 5.0f, 0.0f)[Text(FString(TEXT("0")), 11.5f)]
					+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0.0f, 0.0f, 5.0f, 0.0f)
					[
						SNew(SDashCanvas).Size(FVector2D(64.0, 8.0)).OnPaint([](const FDashPainter& P)
						{
							using FStop = TPair<float, FLinearColor>;
							P.Gradient(FVector2f::ZeroVector, P.Size(), {FStop(0.0f, Hex(0x222E40)), FStop(1.0f, Hex(0x9FB4D9))}, true);
						})
					]
					+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(Gap)[Text(FString(TEXT("100%")), 11.5f)]
					+ SHorizontalBox::Slot().AutoWidth().Padding(Gap)
					[
						Legend(SNew(SDashCanvas).Size(FVector2D(10.0, 10.0)).OnPaint([](const FDashPainter& P)
						{
							P.Hatch({FVector2f(0.0f, 0.0f), FVector2f(10.0f, 0.0f), FVector2f(10.0f, 10.0f), FVector2f(0.0f, 10.0f)}, Hex(0x3A1F24), Fault(), 4.0f, 2.0f);
						}), LOCTEXT("Closed", "사용 불가"))
					]
					+ SHorizontalBox::Slot().AutoWidth().Padding(Gap)[Legend(Swatch(FSlateColor(Working()), 9.0f, true), LOCTEXT("LWorking", "작업 중"))]
					+ SHorizontalBox::Slot().AutoWidth().Padding(Gap)[Legend(Swatch(FSlateColor(Idle()), 9.0f, true), LOCTEXT("LIdle", "대기"))]
					+ SHorizontalBox::Slot().AutoWidth().Padding(Gap)[Legend(Swatch(FSlateColor(Charging()), 9.0f, true), LOCTEXT("LCharging", "충전"))]
					+ SHorizontalBox::Slot().AutoWidth().Padding(Gap)[Legend(Swatch(FSlateColor(Fault()), 9.0f, true), LOCTEXT("LFault", "이상"))]
					+ SHorizontalBox::Slot().AutoWidth()
					[
						Legend(SNew(SDashCanvas).Size(FVector2D(10.0, 10.0)).OnPaint([](const FDashPainter& P)
						{
							P.Frame(FVector2f::ZeroVector, P.Size(), Mark(), 2.0f);
						}), LOCTEXT("LCamera", "카메라 위치"))
					]
				],
				FMargin(12.0f, 4.0f))
		];
}

TSharedRef<SWidget> YardStatus(const FOwner& Owner)
{
	TSharedRef<SVerticalBox> LotRows = SNew(SVerticalBox);
	for (int32 L = 0; L < 3; ++L)
	{
		const auto Lot = [L](const FDashSnapshot& S) { return S.Lots.IsValidIndex(L) ? &S.Lots[L] : nullptr; };
		LotRows->AddSlot().AutoHeight().Padding(0.0f, 6.0f, 0.0f, 0.0f)
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0.0f, 0.0f, 8.0f, 0.0f)
				[
					SNew(SBox).WidthOverride(14.0f)[Text(Live(Owner, [Lot](const FDashSnapshot& S) { const FDashLot* X = Lot(S); return X ? X->Id : FString(); }), 12.5f, FSlateColor(Ink()), true)]
				]
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0.0f, 0.0f, 8.0f, 0.0f)
				[
					SNew(SDashCanvas).Size(FVector2D(190.0, 11.0)).OnPaint([Owner, Lot](const FDashPainter& P)
					{
						const FDashSnapshot* S = SnapOf(Owner);
						const FDashLot* X = S ? Lot(*S) : nullptr;
						P.Box(FVector2f::ZeroVector, P.Size(), White(0.10f));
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
								P.Box(FVector2f(Left, 0.0f), FVector2f(W, P.Size().Y), Tones[R], 1);
								Left += W + 2.0f;
							}
						}
						if (X->Closed > 0)
						{
							const float W = P.Size().X * X->Closed / X->Slots;
							P.Hatch({FVector2f(Left, 0.0f), FVector2f(Left + W, 0.0f), FVector2f(Left + W, P.Size().Y), FVector2f(Left, P.Size().Y)}, Hex(0x3A1F24), Fault(), 5.0f, 2.0f, 1);
						}
					})
				]
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
				[
					Text(Live(Owner, [Lot](const FDashSnapshot& S) { const FDashLot* X = Lot(S); return X ? Num(X->Parked) : FString(); }), 12.5f, FSlateColor(Ink()), true)
				]
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
				[
					Text(Live(Owner, [Lot](const FDashSnapshot& S) { const FDashLot* X = Lot(S); return X ? TEXT(" / ") + Num(X->Slots) : FString(); }), 12.5f, FSlateColor(Sub()))
				]
			];
	}
	const auto RegionLegend = [&Owner](int32 R, const FText& Name, const FLinearColor& Tone)
	{
		return SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0.0f, 0.0f, 5.0f, 0.0f)[Swatch(FSlateColor(Tone), 10.0f)]
			+ SHorizontalBox::Slot().AutoWidth()
			[
				Text(Live(Owner, [R, Name](const FDashSnapshot& S) { return Name.ToString() + TEXT(" ") + Num(S.Region[R]); }), 12.0f, FSlateColor(Ink()))
			];
	};
	const auto Metric = [&Owner](const FText& Label, TFunction<FString(const FDashSnapshot&)> Value)
	{
		return SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight()[Text(Label, 11.5f, FSlateColor(Sub()))]
			+ SVerticalBox::Slot().AutoHeight()[Text(Live(Owner, Value), 19.0f, FSlateColor(Ink()), true)];
	};
	return SNew(SBox).WidthOverride(902.0f).HeightOverride(150.0f)
		[
			Panel(
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().AutoWidth().Padding(0.0f, 6.0f, 16.0f, 0.0f)
				[
					SNew(SBox).WidthOverride(410.0f)
					[
						SNew(SVerticalBox)
						+ SVerticalBox::Slot().AutoHeight()
						[
							SNew(SHorizontalBox)
							+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Bottom).Padding(0.0f, 0.0f, 6.0f, 3.0f)[Text(FString(TEXT("3")), 11.0f, Sub(), true)]
							+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Bottom).Padding(0.0f, 0.0f, 14.0f, 2.0f)[Text(LOCTEXT("Yard", "야적 현황"), 14.5f, FSlateColor(Ink()), true)]
							+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Bottom).Padding(0.0f, 0.0f, 8.0f, 0.0f)
							[
								Text(Live(Owner, [](const FDashSnapshot& S) { return Num(S.Parked) + TEXT("대"); }), 22.0f, FSlateColor(Ink()), true)
							]
							+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Bottom).Padding(0.0f, 0.0f, 0.0f, 3.0f)
							[
								Text(Live(Owner, [](const FDashSnapshot& S)
								{
									return FString::Printf(TEXT("/ %s칸 · %d%%"), *Num(S.Slots), S.Slots > 0 ? FMath::RoundToInt32(100.0 * S.Parked / S.Slots) : 0);
								}), 12.5f, FSlateColor(Sub()))
							]
						]
						+ SVerticalBox::Slot().AutoHeight()[LotRows]
						+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 6.0f, 0.0f, 0.0f)
						[
							SNew(SHorizontalBox)
							+ SHorizontalBox::Slot().AutoWidth().Padding(0.0f, 0.0f, 12.0f, 0.0f)[RegionLegend(0, LOCTEXT("US", "미국"), RegionUS())]
							+ SHorizontalBox::Slot().AutoWidth().Padding(0.0f, 0.0f, 12.0f, 0.0f)[RegionLegend(1, LOCTEXT("EU", "유럽"), RegionEU())]
							+ SHorizontalBox::Slot().AutoWidth()[RegionLegend(2, LOCTEXT("ME", "중동"), RegionME())]
						]
					]
				]
				+ SHorizontalBox::Slot().AutoWidth()
				[
					SNew(SBox).WidthOverride(1.0f)[SNew(SDashCanvas).OnPaint([](const FDashPainter& P) { P.Box(FVector2f::ZeroVector, P.Size(), White(0.12f)); })]
				]
				+ SHorizontalBox::Slot().FillWidth(1.0f).Padding(16.0f, 6.0f, 0.0f, 0.0f)
				[
					SNew(SVerticalBox)
					+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 0.0f, 0.0f, 12.0f)
					[
						SNew(SHorizontalBox)
						+ SHorizontalBox::Slot().FillWidth(1.0f)[Text(LOCTEXT("Effect", "최적화 효과"), 14.5f, FSlateColor(Ink()), true)]
						+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[Text(LOCTEXT("ThisRun", "이번 실행 · 실제값"), 12.0f, FSlateColor(Sub()))]
					]
					+ SVerticalBox::Slot().AutoHeight()
					[
						SNew(SHorizontalBox)
						+ SHorizontalBox::Slot().FillWidth(1.0f)[Metric(LOCTEXT("Rehandles", "옮겨 세움"), [](const FDashSnapshot& S) { return Num(S.Rehandles) + TEXT("회"); })]
						+ SHorizontalBox::Slot().FillWidth(1.0f)[Metric(LOCTEXT("LoadTime", "선적 소요 시간"), [](const FDashSnapshot&) { return FString(TEXT("-")); })]
						+ SHorizontalBox::Slot().FillWidth(1.0f)[Metric(LOCTEXT("OutOfOrder", "선적 순서 위반"), [](const FDashSnapshot& S) { return Num(S.OutOfOrder) + TEXT("대"); })]
						+ SHorizontalBox::Slot().FillWidth(1.0f)[Metric(LOCTEXT("Distance", "AMR 이동 거리"), [](const FDashSnapshot&) { return FString(TEXT("-")); })]
					]
				],
				FMargin(14.0f, 4.0f))
		];
}

TSharedRef<SWidget> Vehicle(const FOwner& Owner)
{
	const auto Row = [](const FText& Label, const TSharedRef<SWidget>& Value)
	{
		return Ruled(
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().FillWidth(1.0f)[Text(Label, 12.5f, FSlateColor(Sub()))]
			+ SHorizontalBox::Slot().AutoWidth()[Value],
			FMargin(0.0f, 5.0f));
	};
	const auto Value = [&Owner](TFunction<FString(const FDashVehicle&)> Fn)
	{
		return Text(Live(Owner, [Fn](const FDashSnapshot& S) { return S.Vehicle.bValid ? Fn(S.Vehicle) : FString(TEXT("-")); }), 12.5f, FSlateColor(Ink()));
	};
	return SNew(SBox).WidthOverride(400.0f)
		[
			Panel(
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 8.0f, 0.0f, 6.0f)
				[
					Header(FString(), LOCTEXT("Vehicle", "선택한 차량"), true, FText::GetEmpty())
				]
				+ SVerticalBox::Slot().AutoHeight()
				[
					Row(LOCTEXT("Vin", "VIN"),
						SNew(SHorizontalBox)
						+ SHorizontalBox::Slot().AutoWidth()[Value([](const FDashVehicle& V) { return V.Vin.LeftChop(6); })]
						+ SHorizontalBox::Slot().AutoWidth()
						[
							Text(Live(Owner, [](const FDashSnapshot& S) { return S.Vehicle.bValid ? S.Vehicle.Vin.Right(6) : FString(); }), 12.5f, FSlateColor(Mark()), true)
						])
				]
				+ SVerticalBox::Slot().AutoHeight()
				[
					Row(LOCTEXT("Model", "차종 · 수출국"),
						SNew(SHorizontalBox)
						+ SHorizontalBox::Slot().AutoWidth()[Value([](const FDashVehicle& V) { return V.Model + TEXT(" · "); })]
						+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0.0f, 0.0f, 5.0f, 0.0f)
						[
							SNew(SBox).Visibility(ShowIf(Owner, [](const FDashSnapshot& S) { return S.Vehicle.bValid; }))
							[
								Swatch(TAttribute<FSlateColor>::CreateLambda([Owner]()
								{
									const FDashSnapshot* S = SnapOf(Owner);
									return FSlateColor(S ? RegionColor(S->Vehicle.Region) : Idle());
								}), 10.0f)
							]
						]
						+ SHorizontalBox::Slot().AutoWidth()
						[
							Text(Live(Owner, [](const FDashSnapshot& S) { return S.Vehicle.bValid ? RegionName(S.Vehicle.Region) : FString(); }), 12.5f, FSlateColor(Ink()))
						])
				]
				+ SVerticalBox::Slot().AutoHeight()
				[
					Row(LOCTEXT("Slot", "주차 위치"),
						SNew(SHorizontalBox)
						+ SHorizontalBox::Slot().AutoWidth()[Value([](const FDashVehicle& V) { return V.Slot; })]
						+ SHorizontalBox::Slot().AutoWidth()
						[
							Text(Live(Owner, [](const FDashSnapshot& S) { return S.Vehicle.bValid && !S.Vehicle.PrevSlot.IsEmpty() ? FString::Printf(TEXT(" (이전 %s)"), *S.Vehicle.PrevSlot) : FString(); }),
								12.5f, FSlateColor(Sub()))
						])
				]
				+ SVerticalBox::Slot().AutoHeight()
				[
					Row(LOCTEXT("Ship", "선적"), Value([](const FDashVehicle& V)
					{
						const FString Ship = V.Ship.IsEmpty() ? FString(TEXT("-")) : V.Ship;
						return V.Blockers >= 0 ? FString::Printf(TEXT("%s · 출차 시 앞 차량 %d대"), *Ship, V.Blockers) : Ship;
					}))
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 0.0f, 0.0f, 6.0f)
				[
					Row(LOCTEXT("State", "상태"), Value([](const FDashVehicle& V) { return V.Status; }))
				],
				FMargin(14.0f, 4.0f))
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
			const FSlateFontInfo TagFont = Font(13.5f, true);
			for (const FDashTag& Tag : D->Snap().Tags)
			{
				FVector2f At;
				if (!D->Project(Tag.World, P.Geometry, At) || At.X < 0.0f || At.Y < 0.0f || At.X > P.Size().X || At.Y > P.Size().Y)
				{
					continue;
				}
				const FLinearColor Line = Tag.Style == EDashTag::Alert ? Fault() : Tag.Style == EDashTag::Mark ? Mark() : Accent();
				const FVector2f Extent = FDashPainter::Measure(Tag.Text, TagFont);
				const float Stem = 26.0f;
				const FVector2f BoxSize(Extent.X + 8.0f, Extent.Y + 4.0f);
				const FVector2f BoxAt(FMath::RoundToFloat(At.X - BoxSize.X * 0.5f), FMath::RoundToFloat(At.Y - Stem - 2.0f - BoxSize.Y));
				if (Tag.Style == EDashTag::Alert)
				{
					P.Box(BoxAt, BoxSize, FLinearColor(FColor(60, 18, 20, 230)));
				}
				P.Text(BoxAt + FVector2f(4.0f, 2.0f), Tag.Text, TagFont, Tag.Style == EDashTag::Alert ? Hex(0xFFD0CE) : Ink(), 0.0f, true, 1);
				P.Box(FVector2f(BoxAt.X, BoxAt.Y + BoxSize.Y), FVector2f(BoxSize.X, 2.0f), Line, 1);
				P.Box(FVector2f(FMath::RoundToFloat(At.X) - 1.0f, At.Y - Stem), FVector2f(2.0f, Stem), Line, 1);
			}
		});
}
}

#undef LOCTEXT_NAMESPACE
