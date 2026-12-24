// 대시보드 패널들이 함께 쓰는 작은 도구. DashPanels.cpp 와 DashMap.cpp 에서만 포함한다.
#pragma once

#include "Dashboard/DashCanvas.h"
#include "Dashboard/DashModel.h"
#include "Dashboard/DashTheme.h"
#include "Dashboard/TwinDashboard.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

namespace DashUi
{
using namespace Dash;
using FOwner = TWeakPtr<STwinDashboard>;

inline const FDashSnapshot* SnapOf(const FOwner& Owner)
{
	const TSharedPtr<STwinDashboard> D = Owner.Pin();
	return D.IsValid() && D->Snap().bReady ? &D->Snap() : nullptr;
}

// 스냅숏에서 글을 만드는 속성. 스냅숏이 없으면 빈 글
inline TAttribute<FText> Live(const FOwner& Owner, TFunction<FString(const FDashSnapshot&)> Fn)
{
	return TAttribute<FText>::CreateLambda([Owner, Fn]()
	{
		const FDashSnapshot* S = SnapOf(Owner);
		return S ? FText::FromString(Fn(*S)) : FText::GetEmpty();
	});
}

inline TAttribute<EVisibility> ShowIf(const FOwner& Owner, TFunction<bool(const FDashSnapshot&)> Fn)
{
	return TAttribute<EVisibility>::CreateLambda([Owner, Fn]()
	{
		const FDashSnapshot* S = SnapOf(Owner);
		return S && Fn(*S) ? EVisibility::SelfHitTestInvisible : EVisibility::Collapsed;
	});
}

// 패널 제목
inline TSharedRef<SWidget> Title(const TAttribute<FText>& Value, float Px = 14.0f)
{
	return Text(Value, Px, FSlateColor(FLinearColor::White), true);
}

// 패널 제목 줄. 왼쪽 제목, 오른쪽 덧붙임 글과 위젯
inline TSharedRef<SWidget> Header(const TAttribute<FText>& Name, const TAttribute<FText>& Meta, const TSharedPtr<SWidget>& Right = nullptr)
{
	TSharedRef<SHorizontalBox> Row = SNew(SHorizontalBox)
		+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[Title(Name)]
		+ SHorizontalBox::Slot().FillWidth(1.0f)
		+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[Text(Meta, 12.0f, FSlateColor(Sub()))];
	if (Right.IsValid())
	{
		Row->AddSlot().AutoWidth().VAlign(VAlign_Center)[Right.ToSharedRef()];
	}
	return Row;
}

inline FLinearColor RobotColor(EDashRobot State)
{
	switch (State)
	{
	case EDashRobot::Working: return Working();
	case EDashRobot::Charging: return Charging();
	case EDashRobot::Fault: return Fault();
	default: return Idle();
	}
}

inline const TCHAR* EventName(EDashEvent Kind)
{
	switch (Kind)
	{
	case EDashEvent::ZoneClosed: return TEXT("야적장 사용 불가");
	case EDashEvent::AmrFault: return TEXT("AMR 고장");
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

inline bool InsideConvex(const TArray<FVector2f>& Poly, const FVector2f& At)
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

// 야적장 그림: 바다, 배, 구역, 이송 경로, 인계 구역
struct FYardMapStyle
{
	int32 Focus = INDEX_NONE;                              // 노란 테두리를 두를 구역
	TArray<int32> More;                                    // 테두리를 두를 구역이 더 있으면
	const TArray<int32>* Closing = nullptr;                // 사용 불가로 고른 칸
	bool bPaths = true;                                    // 이송 경로와 인계 구역
	bool bNames = true;                                    // 구역 이름. 아니면 Focus 만
};
void DrawYard(const FDashPainter& P, const FDashSnapshot& S, FMapView& View, const FYardMapStyle& Style);

// 큰 숫자와 작은 단위로 쓰는 시간: 2시간 24분. 값이 없으면 -
TSharedRef<SWidget> BigTime(TFunction<TOptional<double>()> Seconds, float Px, float UnitPx, const TAttribute<FSlateColor>& Color, TFunction<FString()> Suffix = nullptr);
// 큰 숫자 하나와 단위
TSharedRef<SWidget> BigNumber(const TAttribute<FText>& Value, const TAttribute<FText>& Unit, float Px, float UnitPx, const TAttribute<FSlateColor>& Color);

enum class EDashSpan : uint8 { All, First };               // 선적 시간을 세는 구간: 모든 배, 먼저 떠나는 배(잰 배)

// 미대응과 견줘 무엇이 달라졌나. 미선적 차량, 지연 배 수, 선적 시간 차례로 본다. 차를 더 실으면 선적이 늦게 끝나므로 시간부터 보면 좋아진 것이 나빠 보인다.
// 비교 카드, 최적화 효과, 결과 요약이 함께 쓴다
struct FDashGain
{
	enum class EBy : uint8 { Same, Cars, Ships, Time };
	EBy By = EBy::Same;
	int32 None = 0, Plan = 0;                              // Cars, Ships 의 미대응과 대응안 값
	EDashSpan Span = EDashSpan::All;                       // Cut, More 의 구간
	double Cut = 0.0;                                      // 줄어든 선적 시간 (초). 음수면 길어졌다
	int32 More = 0;                                        // 그 구간에서 미대응보다 더 싣는 차. 모르면 0

	bool IsWorse() const { return By == EBy::Time ? Cut < 0.0 : Plan > None; }
};

// 두 요약에 다 있는 배 가운데 지연인 배 수
inline int32 LateShips(const FDashSummary& S, const FDashSummary& Other)
{
	int32 N = 0;
	for (const FDashShipEta& E : S.Ships)
	{
		N += !E.bOnTime && Other.Ships.ContainsByPredicate([&E](const FDashShipEta& O) { return O.Ship == E.Ship; }) ? 1 : 0;
	}
	return N;
}

inline double LoadS(const FDashSummary& S, EDashSpan Span)
{
	return Span == EDashSpan::First ? S.LoadFirstS : S.LoadAllS;
}

// 네 단계의 선적 시간을 견줄 구간. 계산 서버의 추천처럼 모든 배로 본다. 모든 배의 끝이 단계마다 같으면(뒤의 배가 끝을 정한다) 먼저 떠나는 배로 본다.
// 한 응답 안에서는 비교 카드, 최적화 효과, 결과 요약이 같은 구간을 쓴다
inline EDashSpan SpanOf(const FDashOrder& O)
{
	const auto Has = [&O](EDashSpan Span)
	{
		for (const FDashJob& Job : O.Jobs)
		{
			if (Job.bSummary && LoadS(Job.Summary, Span) < 0.0)
			{
				return false;
			}
		}
		return true;
	};
	const auto Differs = [&O](EDashSpan Span)
	{
		for (int32 L = 1; O.Jobs[0].bSummary && L < DashLevels; ++L)
		{
			if (O.Jobs[L].bSummary && FMath::Abs(LoadS(O.Jobs[0].Summary, Span) - LoadS(O.Jobs[L].Summary, Span)) >= 30.0)
			{
				return true;
			}
		}
		return false;
	};
	return !Has(EDashSpan::First) ? EDashSpan::All : !Has(EDashSpan::All) ? EDashSpan::First
		: Differs(EDashSpan::All) || !Differs(EDashSpan::First) ? EDashSpan::All : EDashSpan::First;
}

// 화면 글 앞에 붙는 구간: "전체 ", "S1 "
inline FString SpanName(const FDashOrder& O, EDashSpan Span)
{
	const FString Name = Span == EDashSpan::All && O.NumShips() > 1 ? FString(TEXT("전체")) : O.FirstShip();
	return Name.IsEmpty() ? Name : Name + TEXT(" ");
}

// 재이동 횟수와 AMR 이동 거리는 응답에 따라 먼저 떠나는 배의 구간이다 (FDashSummary)
inline FString RehandleName(const FDashOrder& O, const FDashSummary& S)
{
	return (S.LoadFirstS >= 0.0 ? SpanName(O, EDashSpan::First) : FString()) + TEXT("재이동 횟수");
}

inline FString DistanceName(const FDashOrder& O, const FDashSummary& S)
{
	const FString Ship = S.LoadFirstS >= 0.0 ? O.FirstShip() : FString();
	return Ship.IsEmpty() ? FString(TEXT("AMR 이동 거리")) : TEXT("AMR 이동 거리 · ") + Ship + TEXT(" 출항까지");
}

inline FDashGain GainOf(const FDashOrder& O, int32 Level, EDashSpan Span)
{
	FDashGain G;
	G.Span = Span;
	if (Level < 0 || Level >= DashLevels || !O.Jobs[0].bSummary || !O.Jobs[Level].bSummary)
	{
		return G;
	}
	const FDashSummary& None = O.Jobs[0].Summary;
	const FDashSummary& Plan = O.Jobs[Level].Summary;
	const double A = LoadS(None, Span), B = LoadS(Plan, Span);
	G.Cut = A >= 0.0 && B >= 0.0 ? A - B : 0.0;
	const auto Left = [&O, Span](const FDashSummary& S)
	{
		const FString Ship = O.FirstShip();
		const FDashShipEta* E = S.Ships.FindByPredicate([&Ship](const FDashShipEta& X) { return X.Ship == Ship; });
		return Span == EDashSpan::All ? S.NotLoaded : E ? E->NotLoaded : -1;
	};
	G.More = Left(None) >= 0 && Left(Plan) >= 0 ? Left(None) - Left(Plan) : 0;
	const int32 LateNone = LateShips(None, Plan), LatePlan = LateShips(Plan, None);
	if (None.NotLoaded >= 0 && Plan.NotLoaded >= 0 && None.NotLoaded != Plan.NotLoaded)
	{
		G.By = FDashGain::EBy::Cars;
		G.None = None.NotLoaded;
		G.Plan = Plan.NotLoaded;
	}
	else if (LateNone != LatePlan)
	{
		G.By = FDashGain::EBy::Ships;
		G.None = LateNone;
		G.Plan = LatePlan;
	}
	else if (FMath::Abs(G.Cut) >= 30.0)
	{
		G.By = FDashGain::EBy::Time;
	}
	return G;
}

inline FDashGain GainOf(const FDashOrder& O, int32 Level)
{
	return GainOf(O, Level, SpanOf(O));
}

// 선적 시간의 차이. 싣는 차 수가 다르면 그 때문이라는 것을 함께 적는다
inline FString TimeGainText(const FDashGain& G)
{
	if (FMath::Abs(G.Cut) < 30.0)
	{
		return TEXT("동일");
	}
	const FString Time = Duration(FMath::Abs(G.Cut));
	return G.Cut > 0.0 ? (G.More < 0 ? TEXT("덜 싣는 만큼 ") + Time + TEXT(" 짧아짐") : Time + TEXT(" 단축"))
		: G.More > 0 ? TEXT("더 싣는 만큼 ") + Time + TEXT(" 길어짐") : Time + TEXT(" 늘어남");
}

// 큰 글씨 818대 → 21대
TSharedRef<SWidget> BigChange(TFunction<FString(bool bNone)> Value, const TAttribute<FText>& Unit, float Px, float UnitPx, const TAttribute<FSlateColor>& Color);

// Base 와 같은 날이면 20:00, 다른 날이면 D+2 06:00
inline FString DayClock(double T, double Base)
{
	const FString Full = Clock(T, false);
	return Full.Left(Full.Find(TEXT(" "))) == Clock(Base, false).Left(Clock(Base, false).Find(TEXT(" "))) ? TimeOfDay(T) : Full;
}

// 세로선
inline TSharedRef<SWidget> VRule(const FLinearColor& Color = Rule())
{
	return SNew(SBox).WidthOverride(1.0f)[SNew(SDashCanvas).OnPaint([Color](const FDashPainter& P) { P.Box(FVector2f::ZeroVector, P.Size(), Color); })];
}

// 위젯 줄 사이 가로선과 함께 쓰는 줄 하나
inline TSharedRef<SWidget> Ruled(const TSharedRef<SWidget>& Content, FMargin Pad)
{
	return SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight()[HRule()]
		+ SVerticalBox::Slot().AutoHeight().Padding(Pad)[Content];
}

// 가로선 아래 왼쪽 이름, 오른쪽 값
inline TSharedRef<SWidget> Kv(const TSharedRef<SWidget>& Left, const TSharedRef<SWidget>& Right, float Pad = 7.0f)
{
	return Ruled(
		SNew(SHorizontalBox)
		+ SHorizontalBox::Slot().FillWidth(1.0f).VAlign(VAlign_Center)[Left]
		+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[Right],
		FMargin(0.0f, Pad));
}
}
