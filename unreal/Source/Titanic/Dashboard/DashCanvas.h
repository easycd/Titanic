// 직접 그리는 위젯. 지도, 타임라인, 막대, 3D 꼬리표처럼 상자 위젯으로 만들기 어려운 것을 그린다.
#pragma once

#include "CoreMinimal.h"
#include "Fonts/SlateFontInfo.h"
#include "Rendering/DrawElements.h"
#include "Widgets/SLeafWidget.h"

class FSlateWindowElementList;

// 그리기 도구. 좌표는 위젯 안의 px
struct FDashPainter
{
	const FGeometry& Geometry;
	FSlateWindowElementList& Out;
	int32 Layer = 0;
	FSlateRect Clip;                                       // 화면에 보이는 자리 (절대 좌표)
	ESlateDrawEffect Effect = ESlateDrawEffect::None;      // 쓸 수 없는 위젯이면 흐리게

	// 위젯 안의 가로줄 [Y, Y + Height] 가 보이는가
	bool SeenRow(float Y, float Height) const;
	FVector2f Size() const { return FVector2f(Geometry.GetLocalSize()); }
	void Box(const FVector2f& At, const FVector2f& Extent, const FLinearColor& Color, int32 Up = 0) const;
	void Frame(const FVector2f& At, const FVector2f& Extent, const FLinearColor& Color, float Thickness = 1.0f, int32 Up = 0) const;
	void Lines(const TArray<FVector2f>& Points, const FLinearColor& Color, float Thickness = 1.0f, int32 Up = 0) const;
	void Dashed(const TArray<FVector2f>& Points, const FLinearColor& Color, float Thickness, float On, float Off, int32 Up = 0) const;
	void Poly(const TArray<FVector2f>& Points, const FLinearColor& Color, int32 Up = 0) const;          // 볼록 다각형
	void Hatch(const TArray<FVector2f>& Points, const FLinearColor& Back, const FLinearColor& Stripe, float Gap = 6.0f, float Thickness = 2.5f, int32 Up = 0) const;
	void Circle(const FVector2f& Center, float Radius, const FLinearColor& Color, int32 Up = 0) const;
	void Ring(const FVector2f& Center, float Radius, const FLinearColor& Color, float Thickness = 1.0f, int32 Up = 0) const;
	// 그림자를 넣은 글자. Align 0 왼쪽, 0.5 가운데, 1 오른쪽 (At 의 x 기준)
	FVector2f Text(const FVector2f& At, const FString& Value, const FSlateFontInfo& Font, const FLinearColor& Color, float Align = 0.0f, bool bShadow = true, int32 Up = 1) const;
	void Gradient(const FVector2f& At, const FVector2f& Extent, const TArray<TPair<float, FLinearColor>>& Stops, bool bHorizontal, int32 Up = 0) const;
	static FVector2f Measure(const FString& Value, const FSlateFontInfo& Font);
};

// 화면은 바뀐 위젯만 다시 그린다 (Slate.EnableGlobalInvalidation, TwinHUD.cpp). 글자와 색은 값이 바뀌면 엔진이 알지만
// 여기서 직접 그리는 그림은 알 수 없다. 그래서 스냅숏을 새로 읽을 때와 마우스·키보드를 쓸 때 모든 그림을 다시 그린다.
class SDashCanvas : public SLeafWidget
{
public:
	using FPaint = TFunction<void(const FDashPainter&)>;
	using FClick = TFunction<bool(const FVector2f&)>;     // 위젯 안 위치. 처리했으면 true

	SLATE_BEGIN_ARGS(SDashCanvas) : _Size(FVector2D::ZeroVector) {}
		SLATE_ARGUMENT(FVector2D, Size)                    // 원하는 크기. 0 이면 놓인 칸을 채운다
		SLATE_ARGUMENT(FPaint, OnPaint)
		SLATE_ARGUMENT(FClick, OnClick)
	SLATE_END_ARGS()

	void Construct(const FArguments& Args);

	virtual FVector2D ComputeDesiredSize(float) const override { return Size; }
	virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& Geometry, const FSlateRect& Culling, FSlateWindowElementList& Out, int32 Layer,
		const FWidgetStyle& Style, bool bParentEnabled) const override;
	virtual FReply OnMouseButtonDown(const FGeometry& Geometry, const FPointerEvent& Event) override;

	static void RepaintAll();                              // 떠 있는 그림을 모두 다시 그리게 한다
	static void Beat(double RealTime);                     // 매 프레임 부른다. 입력이 있었거나 오래 안 그렸으면 RepaintAll

private:
	FVector2D Size = FVector2D::ZeroVector;
	FPaint Paint;
	FClick Click;
};
