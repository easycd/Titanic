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

inline FSlateFontInfo TitleFont(float Px)
{
	FSlateFontInfo F = Font(Px, true);
	F.LetterSpacing = 100;
	return F;
}

// 패널 제목 줄. Number 는 지도·AMR·야적 현황 앞의 작은 번호, bAccent 면 강조색 제목
inline TSharedRef<SWidget> Header(const FString& Number, const FText& Title, bool bAccent, const TAttribute<FText>& Meta, const TSharedPtr<SWidget>& Right = nullptr)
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

// 위젯 줄 사이 가로선과 함께 쓰는 줄 하나
inline TSharedRef<SWidget> Ruled(const TSharedRef<SWidget>& Content, FMargin Pad)
{
	return SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight()[HRule()]
		+ SVerticalBox::Slot().AutoHeight().Padding(Pad)[Content];
}
}
