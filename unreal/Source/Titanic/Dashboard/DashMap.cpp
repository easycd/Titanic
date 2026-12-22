#include "Dashboard/DashMap.h"

#include "Dashboard/DashCommon.h"
#include "Framework/Application/SlateApplication.h"
#include "Widgets/Input/SEditableText.h"
#include "Widgets/Layout/SConstraintCanvas.h"
#include "Widgets/Layout/SScrollBar.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/SOverlay.h"

#define LOCTEXT_NAMESPACE "DashMap"

using namespace DashUi;

namespace
{
// 칸 격자의 크기 (1920x1080 화면의 px)
constexpr float CellW = 46.0f, CellH = 38.0f, StepX = 49.0f, StepY = 40.0f;
constexpr float GridLeft = 40.0f, BandHead = 36.0f, AisleTop = 6.0f, AisleH = 38.0f, BandGap = 16.0f;

// 구역 하나의 격자 배치. 구역이 바뀔 때만 다시 만든다
struct FGrid
{
	int32 Zone = INDEX_NONE;
	FVector2f Size = FVector2f::ZeroVector;
	TMap<int32, FVector2f> Cells;                          // 칸 번호 → 왼쪽 위
	TMap<int32, int32> SlotBand;                           // 칸 번호 → 띠 차례
	TArray<float> BandTop;
	TMap<FString, FBox2f> Chips;                           // 통로에 그린 AMR 의 자리. 누를 때 쓴다

	void Update(const FDashSnapshot& S, int32 InZone)
	{
		if (InZone == Zone && (Zone == INDEX_NONE || !Cells.IsEmpty()))
		{
			return;
		}
		Zone = InZone;
		Cells.Reset();
		SlotBand.Reset();
		BandTop.Reset();
		Size = FVector2f::ZeroVector;
		if (!S.ZoneBands.IsValidIndex(Zone))
		{
			return;
		}
		float Y = 0.0f;
		const TArray<FDashBand>& Bands = S.ZoneBands[Zone];
		for (int32 B = 0; B < Bands.Num(); ++B)
		{
			const FDashBand& Band = Bands[B];
			BandTop.Add(Y);
			for (int32 C = 0; C < Band.Columns.Num(); ++C)
			{
				const TArray<int32>& Slots = Band.Columns[C].Slots;
				for (int32 K = 0; K < Slots.Num(); ++K)
				{
					// 북쪽(번호가 큰 칸)이 위
					Cells.Add(Slots[K], FVector2f(GridLeft + C * StepX, Y + BandHead + (Band.Rows - 1 - K) * StepY));
					SlotBand.Add(Slots[K], B);
				}
			}
			Size.X = FMath::Max(Size.X, GridLeft + Band.Columns.Num() * StepX + 8.0f);
			Y += BandHead + Band.Rows * StepY + AisleTop + AisleH + BandGap;
		}
		Size.Y = Y;
	}
};

FString Tail(const FString& Vin, bool bSix)
{
	return Vin.Len() >= 6 ? Vin.Right(bSix ? 6 : 4) : Vin;
}

FLinearColor RegionTone(int32 Region)
{
	return Region == 0 ? RegionUS() : Region == 1 ? RegionEU() : Region == 2 ? RegionME() : Idle();
}

const TCHAR* RegionShort(int32 Region)
{
	return Region == 0 ? TEXT("US") : Region == 1 ? TEXT("EU") : Region == 2 ? TEXT("ME") : TEXT("-");
}

FString HourClock(double T)
{
	const int64 S = FMath::Max<int64>(0, FMath::FloorToInt64(T)) % 86400;
	return FString::Printf(TEXT("%02lld:%02lld:%02lld"), S / 3600, S / 60 % 60, S % 60);
}

// 이력의 종류 아래에 적는 말
FString HistoryNote(const FDashSnapshot& S, const FDashHistory& H)
{
	if (H.Type == TEXT("UNPARKED") && S.Moves.ContainsByPredicate([&S, &H](const FDashMoveRow& M) { return M.Vin == S.Vehicle.Vin && M.From == H.Place; })) return TEXT("재배치 시작");
	if (H.Type == TEXT("LINE_OFF") && !S.Vehicle.Factory.IsEmpty()) return S.Vehicle.Factory + TEXT(" 공장 출고");
	if (H.Type == TEXT("LINE_IN")) return TEXT("라인 투입");
	if (H.Type == TEXT("LINE_OFF")) return TEXT("라인 출고");
	if (H.Type == TEXT("TRANSIT_START")) return TEXT("구내 이송 시작");
	if (H.Type == TEXT("HANDOVER")) return TEXT("인계 구역 ") + H.Place + TEXT(" 도착");
	if (H.Type == TEXT("PARKED")) return H.Place + TEXT(" 주차");
	if (H.Type == TEXT("UNPARKED")) return H.Place + TEXT(" 출차");
	if (H.Type == TEXT("LOAD_START")) return H.Place + TEXT(" 선적 시작");
	return H.Place + TEXT(" 선적");
}

// 한 줄: 왼쪽 이름, 오른쪽 값
TSharedRef<SWidget> Pair(const FText& Label, const TAttribute<FText>& Value, float Px = 13.0f)
{
	return SNew(SHorizontalBox)
		+ SHorizontalBox::Slot().FillWidth(1.0f).VAlign(VAlign_Center)[Text(Label, Px, FSlateColor(Sub()))]
		+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[Text(Value, Px, FSlateColor(Ink()), true)];
}

TSharedRef<SWidget> ZonePicker(const FOwner& Owner)
{
	// 구역 단추 6개씩 세 줄 (A, B, C)
	TSharedRef<SVerticalBox> Rows = SNew(SVerticalBox);
	static const TCHAR* Lots[] = {TEXT("A"), TEXT("B"), TEXT("C")};
	for (int32 L = 0; L < 3; ++L)
	{
		TSharedRef<SHorizontalBox> Row = SNew(SHorizontalBox);
		for (int32 N = 1; N <= 6; ++N)
		{
			const FString Id = FString::Printf(TEXT("%s%d"), Lots[L], N);
			const auto ZoneOf = [Id](const FDashSnapshot& S) { return S.Zones.IndexOfByPredicate([&Id](const FDashZone& Z) { return Z.Id == Id; }); };
			Row->AddSlot().FillWidth(1.0f).Padding(N < 6 ? FMargin(0.0f, 0.0f, 4.0f, 0.0f) : FMargin(0.0f))
				[
					Button(
						SNew(SVerticalBox)
						+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center)[Text(FText::FromString(Id), 13.0f, FSlateColor(Ink()), true)]
						+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center)
						[
							Text(Live(Owner, [ZoneOf](const FDashSnapshot& S)
							{
								const int32 Z = ZoneOf(S);
								if (!S.Zones.IsValidIndex(Z))
								{
									return FString(TEXT("-"));
								}
								const FDashZone& Zone = S.Zones[Z];
								return Zone.bClosed ? (Zone.Closed >= Zone.Slots ? FString(TEXT("불가")) : FString(TEXT("일부 불가"))) : FString::Printf(TEXT("%d%%"), FMath::RoundToInt32(100.0 * Zone.Parked / FMath::Max(Zone.Slots, 1)));
							}), 11.5f, TAttribute<FSlateColor>::CreateLambda([Owner, ZoneOf]()
							{
								const FDashSnapshot* S = SnapOf(Owner);
								const int32 Z = S ? ZoneOf(*S) : INDEX_NONE;
								return FSlateColor(S && S->Zones.IsValidIndex(Z) && S->Zones[Z].bClosed ? Late() : Sub());
							}))
						],
						[Owner, ZoneOf]()
						{
							if (const TSharedPtr<STwinDashboard> D = Owner.Pin())
							{
								D->OpenMap(ZoneOf(D->Snap()));
							}
						},
						TAttribute<bool>::CreateLambda([Owner, ZoneOf]()
						{
							const TSharedPtr<STwinDashboard> D = Owner.Pin();
							return D.IsValid() && D->Snap().bReady && D->GetMapZone() == ZoneOf(D->Snap()) && D->GetMapZone() != INDEX_NONE;
						}),
						EButton::Tile, FMargin(2.0f, 5.0f))
				];
		}
		Rows->AddSlot().AutoHeight().Padding(0.0f, 0.0f, 0.0f, 5.0f)[Row];
	}
	return Rows;
}

FString ZoneName(const FDashSnapshot& S)
{
	return S.Zones.IsValidIndex(S.View.Zone) ? S.Zones[S.View.Zone].Id : FString();
}

TSharedRef<SWidget> LeftColumn(const FOwner& Owner)
{
	const TSharedRef<FMapView> View = MakeShared<FMapView>();
	const auto Row = [&Owner](const FText& Label, TFunction<int32(const FDashSnapshot&)> Value)
	{
		return SNew(SBox).Padding(FMargin(0.0f, 4.0f))
			[
				Pair(Label, Live(Owner, [Value](const FDashSnapshot& S) { return Num(Value(S)); }))
			];
	};
	return Sheet(
		SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 0.0f, 0.0f, 10.0f)
		[
			Header(LOCTEXT("PickZone", "구역 선택"), Live(Owner, [](const FDashSnapshot& S) { return FString::Printf(TEXT("%d구역"), S.Zones.Num()); }))
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 0.0f, 0.0f, 12.0f)
		[
			// 야적장 전체 그림. 고른 구역을 강조색 테두리로
			SNew(SBox).HeightOverride(200.0f)
			[
				SNew(SDashCanvas)
				.OnPaint([Owner, View](const FDashPainter& P)
				{
					const FDashSnapshot* S = SnapOf(Owner);
					P.Box(FVector2f::ZeroVector, P.Size(), Hex(0x0F151D));
					if (S && S->MapBounds.bIsValid)
					{
						FYardMapStyle Style;
						Style.Focus = S->View.Zone;
						Style.bPaths = Style.bNames = false;
						DrawYard(P, *S, *View, Style);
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
					const int32 Zone = D->Snap().Zones.IndexOfByPredicate([&World](const FDashZone& Z) { return InsideConvex(Z.Hull, World); });
					if (Zone != INDEX_NONE)
					{
						D->OpenMap(Zone);
					}
					return true;
				})
			]
		]
		+ SVerticalBox::Slot().AutoHeight()[ZonePicker(Owner)]
		+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 10.0f)[HRule()]
		+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 0.0f, 0.0f, 8.0f)
		[
			Header(Live(Owner, [](const FDashSnapshot& S) { return ZoneName(S) + TEXT(" 요약"); }),
				Live(Owner, [](const FDashSnapshot& S) { return S.View.Zone != INDEX_NONE ? FString::Printf(TEXT("열 %d~%d"), S.View.FirstColumn, S.View.LastColumn) : FString(); }))
		]
		+ SVerticalBox::Slot().AutoHeight()[Row(LOCTEXT("SumSlots", "주차면"), [](const FDashSnapshot& S) { return S.View.Slots; })]
		+ SVerticalBox::Slot().AutoHeight()[Row(LOCTEXT("SumParked", "주차 차량"), [](const FDashSnapshot& S) { return S.View.Parked; })]
		+ SVerticalBox::Slot().AutoHeight()[Row(LOCTEXT("SumIncoming", "입고 예정"), [](const FDashSnapshot& S) { return S.View.Incoming - S.View.Delayed; })]
		+ SVerticalBox::Slot().AutoHeight()[Row(LOCTEXT("SumDelayed", "지연 차량 배정"), [](const FDashSnapshot& S) { return S.View.Delayed; })]
		+ SVerticalBox::Slot().AutoHeight()[Row(LOCTEXT("SumEmpty", "빈칸"), [](const FDashSnapshot& S) { return S.View.Empty; })]
		+ SVerticalBox::Slot().AutoHeight()[Row(LOCTEXT("SumReloc", "재배치 입고"), [](const FDashSnapshot& S)
		{
			int32 Count = 0;
			for (const FDashMoveRow& M : S.Moves)
			{
				Count += M.ToZone == S.View.Zone && M.ToZone != INDEX_NONE && M.State != EDashMove::Skipped ? 1 : 0;
			}
			return Count;
		})]
		+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 10.0f, 0.0f, 6.0f)
		[
			// 수출국 구성 막대
			SNew(SDashCanvas).Size(FVector2D(10.0, 10.0)).OnPaint([Owner](const FDashPainter& P)
			{
				const FDashSnapshot* S = SnapOf(Owner);
				P.Box(FVector2f::ZeroVector, P.Size(), White(0.12f));
				const int32 Total = S ? S->View.Region[0] + S->View.Region[1] + S->View.Region[2] : 0;
				float X = 0.0f;
				for (int32 R = 0; R < 3 && Total > 0; ++R)
				{
					const float W = P.Size().X * S->View.Region[R] / Total;
					P.Box(FVector2f(X, 0.0f), FVector2f(W, P.Size().Y), RegionTone(R), 1);
					X += W;
				}
			})
		]
		+ SVerticalBox::Slot().AutoHeight()
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0.0f, 0.0f, 5.0f, 0.0f)[Swatch(FSlateColor(RegionUS()), 10.0f)]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0.0f, 0.0f, 12.0f, 0.0f)
			[
				Text(Live(Owner, [](const FDashSnapshot& S) { return FString::Printf(TEXT("미국 %s"), *Num(S.View.Region[0])); }), 12.0f)
			]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0.0f, 0.0f, 5.0f, 0.0f)[Swatch(FSlateColor(RegionEU()), 10.0f)]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0.0f, 0.0f, 12.0f, 0.0f)
			[
				Text(Live(Owner, [](const FDashSnapshot& S) { return FString::Printf(TEXT("유럽 %s"), *Num(S.View.Region[1])); }), 12.0f)
			]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0.0f, 0.0f, 5.0f, 0.0f)[Swatch(FSlateColor(RegionME()), 10.0f)]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
			[
				Text(Live(Owner, [](const FDashSnapshot& S) { return FString::Printf(TEXT("중동 %s"), *Num(S.View.Region[2])); }), 12.0f)
			]
		]
		+ SVerticalBox::Slot().FillHeight(1.0f),
		FMargin(16.0f, 4.0f, 16.0f, 12.0f));
}

// 켜고 끄는 작은 단추
TSharedRef<SWidget> Toggle(const TSharedRef<SWidget>& Content, TFunction<void()> OnClick, const TAttribute<bool>& bOn)
{
	return Button(Content, MoveTemp(OnClick), bOn, EButton::Normal, FMargin(10.0f, 5.0f));
}

TSharedRef<SWidget> Grid(const FOwner& Owner, const TSharedRef<FGrid>& Layout, const TSharedRef<SScrollBar>& Bar, TSharedPtr<SScrollBox>& OutAcross, TSharedPtr<SScrollBox>& OutDown)
{
	TSharedPtr<SScrollBox> Across, Down;
	const TSharedRef<SWidget> Canvas =
		SNew(SBox)
		.WidthOverride_Lambda([Owner, Layout]() { const FDashSnapshot* S = SnapOf(Owner); if (S) { Layout->Update(*S, S->View.Zone); } return FOptionalSize(FMath::Max(Layout->Size.X, 10.0f)); })
		.HeightOverride_Lambda([Owner, Layout]() { const FDashSnapshot* S = SnapOf(Owner); if (S) { Layout->Update(*S, S->View.Zone); } return FOptionalSize(FMath::Max(Layout->Size.Y, 10.0f)); })
		[
			SNew(SDashCanvas)
			.OnPaint([Owner, Layout](const FDashPainter& P)
			{
				const TSharedPtr<STwinDashboard> D = Owner.Pin();
				const FDashSnapshot* S = SnapOf(Owner);
				if (!D.IsValid() || !S || !S->ZoneBands.IsValidIndex(S->View.Zone))
				{
					return;
				}
				Layout->Update(*S, S->View.Zone);
				const TArray<FDashBand>& Bands = S->ZoneBands[S->View.Zone];
				const FSlateFontInfo Head = Font(11.0f), Big = Font(13.5f, true), Small = Font(10.5f), Chip = Font(11.0f, true);
				for (int32 B = 0; B < Bands.Num() && B < Layout->BandTop.Num(); ++B)
				{
					const FDashBand& Band = Bands[B];
					const float Top = Layout->BandTop[B];
					P.Text(FVector2f(0.0f, Top), FString::Printf(TEXT("띠 %d"), Band.Number), Font(12.0f), Sub(), 0.0f, true, 2);
					for (int32 C = 0; C < Band.Columns.Num(); ++C)
					{
						P.Text(FVector2f(GridLeft + C * StepX + CellW * 0.5f, Top + 18.0f), FString::FromInt(Band.Columns[C].Number), Head, Hex(0x8A96A8), 0.5f, true, 2);
					}
					// 띠 아래 통로
					const float AisleY = Top + BandHead + Band.Rows * StepY + AisleTop, Wide = Band.Columns.Num() * StepX - (StepX - CellW);
					P.Box(FVector2f(GridLeft, AisleY), FVector2f(Wide, AisleH), Hex(0x0F151D), 1);
					P.Dashed({FVector2f(GridLeft, AisleY + AisleH * 0.5f), FVector2f(GridLeft + Wide, AisleY + AisleH * 0.5f)}, Hex(0x2C3644), 1.0f, 10.0f, 8.0f, 2);
					const FVector2f Name = FDashPainter::Measure(TEXT("통로"), Head);
					P.Box(FVector2f(GridLeft + 4.0f, AisleY + 8.0f), FVector2f(Name.X + 8.0f, AisleH - 16.0f), Hex(0x0F151D), 3);
					P.Text(FVector2f(GridLeft + 8.0f, AisleY + (AisleH - Name.Y) * 0.5f), TEXT("통로"), Head, Hex(0x8A96A8), 0.0f, false, 4);
				}
				// 칸
				for (const TPair<int32, FVector2f>& Item : Layout->Cells)
				{
					const FVector2f At = Item.Value;
					const FVector2f Extent(CellW, CellH);
					const FDashCell* Cell = S->View.Cells.Find(Item.Key);
					if (!Cell)
					{
						P.Box(At, Extent, White(0.03f), 1);
						P.Frame(At, Extent, Hex(0x263241), 1.0f, 2);
						continue;
					}
					if (Cell->State == EDashCell::Incoming)
					{
						const FVector2f A = At + FVector2f(0.5f, 0.5f), Bt = At + Extent - FVector2f(0.5f, 0.5f);
						P.Dashed({A, FVector2f(Bt.X, A.Y), Bt, FVector2f(A.X, Bt.Y), A}, Cell->bDelayed ? RegionME() : Hex(0x3DDC84), 1.0f, 3.0f, 3.0f, 2);
						P.Text(At + FVector2f(CellW * 0.5f, 12.0f), Cell->bDelayed ? TEXT("지연") : TEXT("예약"), Font(11.0f), Cell->bDelayed ? RegionME() : Hex(0x7FD6A4), 0.5f, false, 3);
						continue;
					}
					const bool bShown = Cell->Region == INDEX_NONE || D->bRegionOn[Cell->Region];
					const float Alpha = bShown ? 1.0f : 0.22f;
					P.Box(At, Extent, Hex(0x1B2430, Alpha), 1);
					FLinearColor Bar = RegionTone(Cell->Region);
					Bar.A = Alpha;
					P.Box(At, FVector2f(4.0f, CellH), Bar, 2);
					FLinearColor Main = Ink(), Second = Sub();
					Main.A = Second.A = Alpha;
					P.Text(At + FVector2f(8.0f, 3.0f), Tail(Cell->Vin, D->bTail6), D->bTail6 ? Font(11.5f, true) : Big, Main, 0.0f, false, 3);
					const FString Label = D->MapLabel == 1 ? Cell->Model : D->MapLabel == 2 ? Cell->Ship : FString(RegionShort(Cell->Region));
					P.Text(At + FVector2f(8.0f, 21.0f), Label, Small, Second, 0.0f, false, 3);
					if (Cell->bRelocated && D->bShowRelocated)
					{
						const FVector2f Dot = At + FVector2f(37.0f, 27.0f);
						const FSlateFontInfo Letter = Font(8.0f, true);
						P.Circle(Dot, 6.0f, Mark().CopyWithNewOpacity(Alpha), 4);
						P.Text(Dot - FVector2f(0.0f, FDashPainter::Measure(TEXT("R"), Letter).Y * 0.5f), TEXT("R"), Letter, Hex(0x1A1A1A, Alpha), 0.5f, false, 5);
					}
				}
				// 이 구역에서 일하는 AMR: 대상 칸의 열 아래 통로에. 겹치면 오른쪽으로 민다
				struct FChip { int32 Robot; int32 Band; float X; };
				TArray<FChip> Chips;
				for (const int32 R : S->View.Robots)
				{
					const FVector2f* At = Layout->Cells.Find(S->Robots[R].Slot);
					const int32* Band = Layout->SlotBand.Find(S->Robots[R].Slot);
					if (At && Band && Bands.IsValidIndex(*Band))
					{
						Chips.Add({R, *Band, At->X});
					}
				}
				Chips.Sort([](const FChip& A, const FChip& B) { return A.Band != B.Band ? A.Band < B.Band : A.X < B.X; });
				Layout->Chips.Reset();
				const FString Prefix = S->Zones[S->View.Zone].Id + TEXT("-");
				TArray<float> Edge;
				Edge.Init(0.0f, Bands.Num());
				for (const FChip& Item : Chips)
				{
					const FDashRobot& Robot = S->Robots[Item.Robot];
					const float AisleY = Layout->BandTop[Item.Band] + BandHead + Bands[Item.Band].Rows * StepY + AisleTop;
					const bool bFault = Robot.State == EDashRobot::Fault;
					FString Label = Robot.Id, Goal;
					if (bFault)
					{
						Label += TEXT(" 정지");
					}
					else if (Robot.Job.Split(TEXT("→ "), nullptr, &Goal))
					{
						Goal.RemoveFromStart(Prefix);
						Label += TEXT(" → ") + Goal;
					}
					const FVector2f Words = FDashPainter::Measure(Label, Chip);
					// 이름표 '통로' 를 덮지 않게
					const FVector2f Chip0(FMath::Max3(Item.X, Edge[Item.Band], GridLeft + 46.0f), AisleY + 10.0f);
					const FVector2f Size(32.0f + Words.X, 18.0f);
					Edge[Item.Band] = Chip0.X + Size.X + 14.0f;
					P.Box(Chip0 - FVector2f(3.0f, 2.0f), Size + FVector2f(8.0f, 4.0f), Hex(0x0F151D), 5);
					P.Box(Chip0, FVector2f(28.0f, 18.0f), RobotColor(Robot.State), 6);
					P.Text(Chip0 + FVector2f(32.0f, (18.0f - Words.Y) * 0.5f), Label, Chip, bFault ? Hex(0xFFB3B1) : Hex(0xD5CCF9), 0.0f, false, 6);
					if (D->GetAmr() == Robot.Id)
					{
						P.Frame(Chip0 - FVector2f(3.0f, 3.0f), FVector2f(34.0f, 24.0f), FLinearColor::White, 2.0f, 7);
					}
					Layout->Chips.Add(Robot.Id, FBox2f(Chip0, Chip0 + Size));
				}
				// 고른 칸
				if (const FVector2f* At = Layout->Cells.Find(D->GetMapSlot()))
				{
					P.Frame(*At - FVector2f(1.0f, 1.0f), FVector2f(CellW + 2.0f, CellH + 2.0f), Mark(), 2.0f, 6);
				}
			})
			.OnClick([Owner, Layout](const FVector2f& At)
			{
				const TSharedPtr<STwinDashboard> D = Owner.Pin();
				if (!D.IsValid())
				{
					return false;
				}
				for (const TPair<FString, FBox2f>& Item : Layout->Chips)
				{
					if (Item.Value.ExpandBy(4.0f).IsInside(At))
					{
						D->SelectAmr(Item.Key);
						return true;
					}
				}
				for (const TPair<int32, FVector2f>& Item : Layout->Cells)
				{
					if (At.X >= Item.Value.X && At.Y >= Item.Value.Y && At.X <= Item.Value.X + CellW && At.Y <= Item.Value.Y + CellH)
					{
						D->SelectSlot(Item.Key);
						return true;
					}
				}
				return false;
			})
		];

	const TSharedRef<SWidget> Result =
		SAssignNew(Down, SScrollBox)
		.Orientation(Orient_Vertical)
		.ScrollBarThickness(FVector2D(6.0, 6.0))
		+ SScrollBox::Slot()
		[
			SAssignNew(Across, SScrollBox)
			.Orientation(Orient_Horizontal)
			.ExternalScrollbar(Bar)
			+ SScrollBox::Slot()[Canvas]
		];
	OutAcross = Across;
	OutDown = Down;
	if (const TSharedPtr<STwinDashboard> D = Owner.Pin())
	{
		const TWeakPtr<SScrollBox> WeakAcross = Across, WeakDown = Down;
		D->RevealSlot = [Owner, Layout, WeakAcross, WeakDown](int32 Slot)
		{
			if (const FDashSnapshot* S = SnapOf(Owner))
			{
				Layout->Update(*S, S->View.Zone);
			}
			const FVector2f* At = Layout->Cells.Find(Slot);
			const TSharedPtr<SScrollBox> H = WeakAcross.Pin(), V = WeakDown.Pin();
			if (At && H.IsValid() && V.IsValid())
			{
				H->SetScrollOffset(FMath::Max(0.0f, At->X - 300.0f));
				V->SetScrollOffset(FMath::Max(0.0f, At->Y - 200.0f));
			}
		};
	}
	return Result;
}

TSharedRef<SWidget> CenterColumn(const FOwner& Owner)
{
	const auto WithDash = [Owner](TFunction<void(STwinDashboard&)> Fn)
	{
		return [Owner, Fn]()
		{
			if (const TSharedPtr<STwinDashboard> D = Owner.Pin())
			{
				Fn(*D);
			}
		};
	};
	const auto Is = [Owner](TFunction<bool(const STwinDashboard&)> Fn)
	{
		return TAttribute<bool>::CreateLambda([Owner, Fn]()
		{
			const TSharedPtr<STwinDashboard> D = Owner.Pin();
			return D.IsValid() && Fn(*D);
		});
	};
	const auto RegionToggle = [&](int32 R, const FText& Label)
	{
		return Toggle(
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0.0f, 0.0f, 6.0f, 0.0f)
			[
				Swatch(TAttribute<FSlateColor>::CreateLambda([Owner, R]()
				{
					const TSharedPtr<STwinDashboard> D = Owner.Pin();
					return FSlateColor(RegionTone(R).CopyWithNewOpacity(!D.IsValid() || D->bRegionOn[R] ? 1.0f : 0.25f));
				}), 10.0f)
			]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
			[
				Text(Label, 12.5f, TAttribute<FSlateColor>::CreateLambda([Owner, R]()
				{
					const TSharedPtr<STwinDashboard> D = Owner.Pin();
					return FSlateColor(!D.IsValid() || D->bRegionOn[R] ? Ink() : White(0.35f));
				}))
			],
			WithDash([R](STwinDashboard& D) { D.bRegionOn[R] = !D.bRegionOn[R]; }), false);
	};
	const auto LabelToggle = [&](int32 Mode, const FText& Label)
	{
		return Toggle(Text(Label, 12.5f), WithDash([Mode](STwinDashboard& D) { D.MapLabel = D.MapLabel == Mode ? 0 : Mode; }), Is([Mode](const STwinDashboard& D) { return D.MapLabel == Mode; }));
	};
	const auto Legend = [](const TSharedRef<SWidget>& Mark, const FText& Label)
	{
		return SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0.0f, 0.0f, 5.0f, 0.0f)[Mark]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0.0f, 0.0f, 14.0f, 0.0f)[Text(Label, 12.0f)];
	};
	const auto Outline = [](const FLinearColor& Color, bool bDashed)
	{
		return SNew(SDashCanvas).Size(FVector2D(11.0, 11.0)).OnPaint([Color, bDashed](const FDashPainter& P)
		{
			const FVector2f S = P.Size() - FVector2f(0.5f, 0.5f), A(0.5f, 0.5f);
			if (bDashed)
			{
				P.Dashed({A, FVector2f(S.X, A.Y), S, FVector2f(A.X, S.Y), A}, Color, 1.0f, 2.0f, 2.0f);
			}
			else
			{
				P.Frame(FVector2f::ZeroVector, P.Size(), Color, 1.0f);
			}
		});
	};
	const TSharedRef<FGrid> Layout = MakeShared<FGrid>();
	const TSharedRef<SScrollBar> Bar = SNew(SScrollBar).Orientation(Orient_Horizontal).AlwaysShowScrollbar(true).AlwaysShowScrollbarTrack(true).Thickness(FVector2D(8.0, 8.0));
	TSharedPtr<SScrollBox> Across, Down;
	const TSharedRef<SWidget> Cells = Grid(Owner, Layout, Bar, Across, Down);
	const TWeakPtr<SScrollBox> WeakAcross = Across, WeakDown = Down;
	return Sheet(
		SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 0.0f, 0.0f, 12.0f)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
			[
				Title(Live(Owner, [](const FDashSnapshot& S) { return ZoneName(S) + TEXT(" 구역 주차면"); }))
			]
			+ SHorizontalBox::Slot().FillWidth(1.0f)
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0.0f, 0.0f, 10.0f, 0.0f)
			[
				Text(TAttribute<FText>::CreateLambda([Owner]() { const TSharedPtr<STwinDashboard> D = Owner.Pin(); return D.IsValid() ? FText::FromString(D->FindText) : FText::GetEmpty(); }), 12.5f,
					TAttribute<FSlateColor>::CreateLambda([Owner]() { const TSharedPtr<STwinDashboard> D = Owner.Pin(); return FSlateColor(D.IsValid() && D->bFindFailed ? Late() : Sub()); }))
			]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0.0f, 0.0f, 8.0f, 0.0f)
			[
				Box(
					SNew(SBox).WidthOverride(200.0f)
					[
						SNew(SEditableText)
						.HintText(LOCTEXT("SearchHint", "VIN 뒷번호 검색"))
						.ClearKeyboardFocusOnCommit(false)                 // Enter 를 다시 누르면 다음 차
						.OnKeyDownHandler_Lambda([](const FGeometry&, const FKeyEvent& Event)
						{
							if (Event.GetKey() != EKeys::Escape)
							{
								return FReply::Unhandled();
							}
							FSlateApplication::Get().SetAllUserFocusToGameViewport();      // 단축키를 다시 쓸 수 있게
							return FReply::Handled();
						})
						.Font(Font(13.0f))
						.ColorAndOpacity_Lambda([Owner]() { const TSharedPtr<STwinDashboard> D = Owner.Pin(); return FSlateColor(D.IsValid() && D->bFindFailed ? Late() : Ink()); })
						.OnTextChanged_Lambda([Owner](const FText&)
						{
							if (const TSharedPtr<STwinDashboard> D = Owner.Pin())
							{
								D->bFindFailed = false;
								D->FindText.Reset();
							}
						})
						.OnTextCommitted_Lambda([Owner](const FText& Value, ETextCommit::Type How)
						{
							const TSharedPtr<STwinDashboard> D = Owner.Pin();
							if (D.IsValid() && How == ETextCommit::OnEnter)
							{
								D->FindVin(Value.ToString());
							}
						})
					],
					White(0.06f), White(0.4f), FMargin(10.0f, 6.0f))
			]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
			[
				Toggle(Text(LOCTEXT("Tail6", "뒷 6자리"), 12.5f), WithDash([](STwinDashboard& D) { D.bTail6 = !D.bTail6; }), Is([](const STwinDashboard& D) { return D.bTail6; }))
			]
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 0.0f, 0.0f, 12.0f)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0.0f, 0.0f, 8.0f, 0.0f)[Text(LOCTEXT("Export", "수출국"), 12.5f, FSlateColor(Sub()))]
			+ SHorizontalBox::Slot().AutoWidth().Padding(0.0f, 0.0f, 6.0f, 0.0f)[RegionToggle(0, LOCTEXT("US", "미국"))]
			+ SHorizontalBox::Slot().AutoWidth().Padding(0.0f, 0.0f, 6.0f, 0.0f)[RegionToggle(1, LOCTEXT("EU", "유럽"))]
			+ SHorizontalBox::Slot().AutoWidth().Padding(0.0f, 0.0f, 20.0f, 0.0f)[RegionToggle(2, LOCTEXT("ME", "중동"))]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0.0f, 0.0f, 8.0f, 0.0f)[Text(LOCTEXT("Show", "표시"), 12.5f, FSlateColor(Sub()))]
			+ SHorizontalBox::Slot().AutoWidth().Padding(0.0f, 0.0f, 6.0f, 0.0f)
			[
				Toggle(Text(LOCTEXT("Reloc", "재배치 차량"), 12.5f), WithDash([](STwinDashboard& D) { D.bShowRelocated = !D.bShowRelocated; }), Is([](const STwinDashboard& D) { return D.bShowRelocated; }))
			]
			+ SHorizontalBox::Slot().AutoWidth().Padding(0.0f, 0.0f, 6.0f, 0.0f)[LabelToggle(1, LOCTEXT("Model", "차종"))]
			+ SHorizontalBox::Slot().AutoWidth()[LabelToggle(2, LOCTEXT("ShipOrder", "선적 순서"))]
			+ SHorizontalBox::Slot().FillWidth(1.0f)
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
			[
				// 지금 보이는 열. 칸이 보이는 첫 띠에서 센다
				Text(Live(Owner, [Layout, WeakAcross, WeakDown](const FDashSnapshot& S)
				{
					const TSharedPtr<SScrollBox> Box = WeakAcross.Pin(), Vertical = WeakDown.Pin();
					if (!Box.IsValid() || !Vertical.IsValid() || !S.ZoneBands.IsValidIndex(S.View.Zone) || S.ZoneBands[S.View.Zone].IsEmpty())
					{
						return FString();
					}
					const TArray<FDashBand>& Bands = S.ZoneBands[S.View.Zone];
					int32 Top = 0;
					while (Top + 1 < Bands.Num() && Layout->BandTop.IsValidIndex(Top) && Layout->BandTop[Top] + BandHead + Bands[Top].Rows * StepY <= Vertical->GetScrollOffset())
					{
						++Top;
					}
					const TArray<FDashColumn>& Columns = Bands[Top].Columns;
					if (Columns.IsEmpty())
					{
						return FString();
					}
					const float Left = Box->GetScrollOffset(), Right = Left + Box->GetCachedGeometry().GetLocalSize().X;
					const int32 First = FMath::Clamp(FMath::CeilToInt32((Left - GridLeft) / StepX), 0, Columns.Num() - 1);
					const int32 Last = FMath::Clamp(FMath::FloorToInt32((Right - GridLeft - CellW) / StepX), First, Columns.Num() - 1);
					return FString::Printf(TEXT("열 %d~%d"), Columns[First].Number, Columns[Last].Number);
				}), 12.0f, FSlateColor(Sub()))
			]
		]
		+ SVerticalBox::Slot().FillHeight(1.0f)[Cells]
		+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 8.0f, 0.0f, 0.0f)[Bar]
		+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 10.0f, 0.0f, 0.0f)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth()[Legend(Swatch(FSlateColor(RegionUS()), 10.0f), LOCTEXT("LUS", "미국"))]
			+ SHorizontalBox::Slot().AutoWidth()[Legend(Swatch(FSlateColor(RegionEU()), 10.0f), LOCTEXT("LEU", "유럽"))]
			+ SHorizontalBox::Slot().AutoWidth()[Legend(Swatch(FSlateColor(RegionME()), 10.0f), LOCTEXT("LME", "중동"))]
			+ SHorizontalBox::Slot().AutoWidth()[Legend(Outline(Hex(0x3DDC84), true), LOCTEXT("LIncoming", "입고 예정"))]
			+ SHorizontalBox::Slot().AutoWidth()[Legend(Outline(RegionME(), true), LOCTEXT("LDelayed", "지연 차량 배정"))]
			+ SHorizontalBox::Slot().AutoWidth()[Legend(Outline(White(0.3f), false), LOCTEXT("LEmpty", "빈칸"))]
			+ SHorizontalBox::Slot().AutoWidth()[Legend(Swatch(FSlateColor(Mark()), 10.0f, true), LOCTEXT("LReloc", "R 재배치 차량"))]
		],
		FMargin(16.0f, 4.0f, 16.0f, 12.0f));
}

// 고른 칸. 고르지 않았으면 따라가는 차가 선 칸
int32 PickedSlot(const FOwner& Owner)
{
	const TSharedPtr<STwinDashboard> D = Owner.Pin();
	const FDashSnapshot* S = SnapOf(Owner);
	const int32 Slot = !S ? INDEX_NONE : D->GetMapSlot() != INDEX_NONE ? D->GetMapSlot() : S->Vehicle.bValid ? S->Vehicle.SlotIndex : INDEX_NONE;
	return S && S->SlotPos.IsValidIndex(Slot) && S->SlotZones.IsValidIndex(Slot) && S->Zones.IsValidIndex(S->SlotZones[Slot]) ? Slot : INDEX_NONE;
}

// 카메라를 고른 칸으로
TSharedRef<SWidget> ShowIn3D(const FOwner& Owner)
{
	const TSharedRef<SWidget> Made = Button(LOCTEXT("Show3D", "이동"), [Owner]()
	{
		const TSharedPtr<STwinDashboard> D = Owner.Pin();
		const int32 Slot = PickedSlot(Owner);
		if (D.IsValid() && Slot != INDEX_NONE)
		{
			const FDashSnapshot& S = D->Snap();
			const FVector2f At = S.SlotPos[Slot];           // 지도를 닫으면 스냅숏을 다시 읽는다
			const double Z = S.Zones[S.SlotZones[Slot]].Z;
			D->CloseMap();
			D->LookAt(At, Z);
		}
	}, false, EButton::Normal, 12.0f, FMargin(10.0f, 4.0f));
	Made->SetEnabled(TAttribute<bool>::CreateLambda([Owner]() { return PickedSlot(Owner) != INDEX_NONE; }));
	return Made;
}

TSharedRef<SWidget> RightColumn(const FOwner& Owner)
{
	const auto Field = [&Owner](const FText& Label, TFunction<FString(const FDashVehicle&)> Value)
	{
		return Ruled(Pair(Label, Live(Owner, [Value](const FDashSnapshot& S) { return S.Vehicle.bValid ? Value(S.Vehicle) : FString(TEXT("-")); }), 13.0f), FMargin(0.0f, 6.0f));
	};
	TSharedRef<SVerticalBox> History = SNew(SVerticalBox);
	constexpr int32 HistoryRows = 5;
	for (int32 I = 0; I < HistoryRows; ++I)
	{
		// 최근 다섯 개를 오래된 것부터
		const auto Item = [I](const FDashSnapshot& S) -> const FDashHistory*
		{
			const TArray<FDashHistory>& H = S.Vehicle.History;
			const int32 Index = H.Num() - FMath::Min(H.Num(), HistoryRows) + I;
			return S.Vehicle.bValid && H.IsValidIndex(Index) && Index >= H.Num() - HistoryRows ? &H[Index] : nullptr;
		};
		History->AddSlot().AutoHeight().Padding(0.0f, 0.0f, 0.0f, 8.0f)
			[
				SNew(SBox).Visibility(ShowIf(Owner, [Item](const FDashSnapshot& S) { return Item(S) != nullptr; }))
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().AutoWidth().Padding(0.0f, 0.0f, 10.0f, 0.0f)
					[
						SNew(SDashCanvas).Size(FVector2D(9.0, 9.0)).OnPaint([Owner, Item](const FDashPainter& P)
						{
							const FDashSnapshot* S = SnapOf(Owner);
							const bool bLast = S && !S->Vehicle.History.IsEmpty() && Item(*S) == &S->Vehicle.History.Last();
							P.Circle(FVector2f(4.5f, 8.5f), 4.5f, bLast ? Mark() : Accent(), 1);
							if (!bLast)
							{
								P.Box(FVector2f(4.0f, 17.0f), FVector2f(1.0f, FMath::Max(0.0f, P.Size().Y - 13.0f)), White(0.2f));
							}
						})
					]
					+ SHorizontalBox::Slot().FillWidth(1.0f)
					[
						SNew(SVerticalBox)
						+ SVerticalBox::Slot().AutoHeight()[Text(Live(Owner, [Item](const FDashSnapshot& S) { const FDashHistory* H = Item(S); return H ? H->Type : FString(); }), 12.5f, FSlateColor(Ink()), true)]
						+ SVerticalBox::Slot().AutoHeight()[Text(Live(Owner, [Item](const FDashSnapshot& S) { const FDashHistory* H = Item(S); return H ? HistoryNote(S, *H) : FString(); }), 12.0f, FSlateColor(Sub()))]
					]
					+ SHorizontalBox::Slot().AutoWidth()[Text(Live(Owner, [Item](const FDashSnapshot& S) { const FDashHistory* H = Item(S); return H ? HourClock(H->T) : FString(); }), 12.0f, FSlateColor(Sub()))]
				]
			];
	}
	// 이 구역에서 나가거나 이 구역으로 오는 줄
	const auto Mine = [](const FDashSnapshot& S, const FDashMoveRow& M) { return S.View.Zone != INDEX_NONE && (M.ToZone == S.View.Zone || M.FromZone == S.View.Zone); };
	const auto CountOf = [Mine](const FDashSnapshot& S, TFunction<bool(EDashMove)> Want)
	{
		int32 N = 0;
		for (const FDashMoveRow& M : S.Moves)
		{
			N += Mine(S, M) && Want(M.State) ? 1 : 0;
		}
		return N;
	};
	constexpr float RowH = 30.0f;
	const TSharedRef<SWidget> MoveRows =
		SNew(SBox)
		.HeightOverride_Lambda([Owner, CountOf]() { const FDashSnapshot* S = SnapOf(Owner); return FOptionalSize(S ? RowH * CountOf(*S, [](EDashMove) { return true; }) : 0.0f); })
		[
			SNew(SDashCanvas).OnPaint([Owner, Mine](const FDashPainter& P)
			{
				const FDashSnapshot* S = SnapOf(Owner);
				if (!S)
				{
					return;
				}
				const FSlateFontInfo Bold = Font(12.5f, true), Plain = Font(12.5f);
				float Y = 0.0f;
				for (const FDashMoveRow& M : S->Moves)
				{
					if (!Mine(*S, M))
					{
						continue;
					}
					const TCHAR* State = M.State == EDashMove::Done ? TEXT("완료") : M.State == EDashMove::Moving ? TEXT("이동 중") : M.State == EDashMove::Skipped ? TEXT("건너뜀") : TEXT("대기");
					if (!P.SeenRow(Y, RowH))
					{
						Y += RowH;
						continue;
					}
					P.Box(FVector2f(0.0f, Y), FVector2f(P.Size().X, 1.0f), Rule(), 1);
					P.Text(FVector2f(0.0f, Y + 7.0f), M.Vin.Right(4), Bold, Ink(), 0.0f, false, 2);
					P.Box(FVector2f(52.0f, Y + 11.0f), FVector2f(10.0f, 10.0f), RegionTone(M.Region), 2);
					P.Text(FVector2f(75.0f, Y + 7.0f), (M.From.IsEmpty() ? FString(TEXT("입고")) : M.From) + TEXT(" → ") + M.To, Plain, Hex(0xB8C2D0), 0.0f, false, 2);
					P.Text(FVector2f(P.Size().X - 10.0f, Y + 7.0f), State, Plain, M.State == EDashMove::Moving ? Ink() : Sub(), 1.0f, false, 2);
					Y += RowH;
				}
			})
		];
	return SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight()
		[
			Sheet(
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 0.0f, 0.0f, 8.0f)
				[
					Header(LOCTEXT("Picked", "선택한 차량"), FText::GetEmpty(),
						ShowIn3D(Owner))
				]
				+ SVerticalBox::Slot().AutoHeight()
				[
					Ruled(
						SNew(SHorizontalBox)
						+ SHorizontalBox::Slot().FillWidth(1.0f).VAlign(VAlign_Center)[Text(LOCTEXT("Vin", "VIN"), 13.0f, FSlateColor(Sub()))]
						+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
						[
							Text(Live(Owner, [](const FDashSnapshot& S) { return S.Vehicle.bValid ? S.Vehicle.Vin.LeftChop(6) : FString(TEXT("-")); }), 13.0f, FSlateColor(Ink()), true)
						]
						+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
						[
							Text(Live(Owner, [](const FDashSnapshot& S) { return S.Vehicle.bValid ? S.Vehicle.Vin.Right(6) : FString(); }), 13.0f, FSlateColor(Mark()), true)
						],
						FMargin(0.0f, 6.0f))
				]
				+ SVerticalBox::Slot().AutoHeight()[Field(LOCTEXT("ModelOf", "차종"), [](const FDashVehicle& V) { return V.Factory.IsEmpty() ? V.Model : V.Model + TEXT(" · ") + V.Factory + TEXT(" 공장"); })]
				+ SVerticalBox::Slot().AutoHeight()
				[
					Ruled(
						SNew(SHorizontalBox)
						+ SHorizontalBox::Slot().FillWidth(1.0f).VAlign(VAlign_Center)[Text(LOCTEXT("Country", "수출국"), 13.0f, FSlateColor(Sub()))]
						+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0.0f, 0.0f, 6.0f, 0.0f)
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
						+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
						[
							Text(Live(Owner, [](const FDashSnapshot& S) { return S.Vehicle.bValid ? RegionName(S.Vehicle.Region) : FString(TEXT("-")); }), 13.0f, FSlateColor(Ink()), true)
						],
						FMargin(0.0f, 6.0f))
				]
				+ SVerticalBox::Slot().AutoHeight()[Field(LOCTEXT("ShipOf", "선적 배"), [](const FDashVehicle& V) { return V.Ship.IsEmpty() ? FString(TEXT("-")) : V.Ship; })]
				+ SVerticalBox::Slot().AutoHeight()[Field(LOCTEXT("SlotOf", "주차 위치"), [](const FDashVehicle& V) { return V.Slot; })]
				+ SVerticalBox::Slot().AutoHeight()[Field(LOCTEXT("Blockers", "출차 시 앞 차량"), [](const FDashVehicle& V) { return V.Blockers >= 0 ? FString::Printf(TEXT("%d대"), V.Blockers) : FString(TEXT("-")); })]
				+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 10.0f, 0.0f, 8.0f)
				[
					Title(LOCTEXT("History", "이력"))
				]
				+ SVerticalBox::Slot().AutoHeight()[History],
				FMargin(16.0f, 4.0f, 16.0f, 12.0f))
		]
		+ SVerticalBox::Slot().FillHeight(1.0f).Padding(0.0f, 12.0f, 0.0f, 0.0f)
		[
			Sheet(
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 0.0f, 0.0f, 10.0f)
				[
					Header(LOCTEXT("RelocList", "재배치 목록"), Live(Owner, [CountOf](const FDashSnapshot& S)
					{
						const int32 Skipped = CountOf(S, [](EDashMove M) { return M == EDashMove::Skipped; });
						return FString::Printf(TEXT("완료 %s · 남음 %s"), *Num(CountOf(S, [](EDashMove M) { return M == EDashMove::Done; })),
							*Num(CountOf(S, [](EDashMove M) { return M == EDashMove::Waiting || M == EDashMove::Moving; }))) + (Skipped > 0 ? FString::Printf(TEXT(" · 건너뜀 %s"), *Num(Skipped)) : FString());
					}))
				]
				+ SVerticalBox::Slot().AutoHeight()
				[
					SNew(SBox).Visibility(ShowIf(Owner, [CountOf](const FDashSnapshot& S) { return CountOf(S, [](EDashMove) { return true; }) == 0; }))
					[
						Ruled(Text(LOCTEXT("NoReloc", "재배치 없음"), 12.5f, FSlateColor(Sub())), FMargin(0.0f, 8.0f))
					]
				]
				+ SVerticalBox::Slot().FillHeight(1.0f)
				[
					SNew(SScrollBox).ScrollBarThickness(FVector2D(4.0, 4.0)) + SScrollBox::Slot()[MoveRows]
				],
				FMargin(16.0f, 4.0f, 16.0f, 12.0f))
		];
}
}

namespace DashMap
{
TSharedRef<SWidget> Build(const TWeakPtr<STwinDashboard>& Owner)
{
	return SNew(SConstraintCanvas)
		.Visibility(EVisibility::SelfHitTestInvisible)
		+ SConstraintCanvas::Slot().Anchors(FAnchors(0.0f, 0.0f, 0.0f, 1.0f)).Alignment(FVector2D::ZeroVector).Offset(FMargin(14.0f, 66.0f, 330.0f, 14.0f))
		[
			LeftColumn(Owner)
		]
		+ SConstraintCanvas::Slot().Anchors(FAnchors(0.0f, 0.0f, 1.0f, 1.0f)).Alignment(FVector2D::ZeroVector).Offset(FMargin(356.0f, 66.0f, 386.0f, 14.0f))
		[
			CenterColumn(Owner)
		]
		+ SConstraintCanvas::Slot().Anchors(FAnchors(1.0f, 0.0f, 1.0f, 1.0f)).Alignment(FVector2D::ZeroVector).Offset(FMargin(-374.0f, 66.0f, 360.0f, 14.0f))
		[
			RightColumn(Owner)
		];
}
}

#undef LOCTEXT_NAMESPACE
