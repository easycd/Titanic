#include "Dashboard/DashCanvas.h"

#include "Dashboard/DashTheme.h"
#include "Fonts/FontMeasure.h"
#include "Framework/Application/SlateApplication.h"
#include "Rendering/DrawElements.h"
#include "Rendering/SlateRenderer.h"

namespace
{
FPaintGeometry At(const FGeometry& Geometry, const FVector2f& Pos, const FVector2f& Size)
{
	return Geometry.ToPaintGeometry(Size, FSlateLayoutTransform(Pos));
}

// 볼록 다각형을 선 하나로 자른다. 들어간 구간이 없으면 false
bool ClipLine(const TArray<FVector2f>& Poly, FVector2f& A, FVector2f& B)
{
	float T0 = 0.0f, T1 = 1.0f;
	const FVector2f D = B - A;
	float Area = 0.0f;
	for (int32 I = 0; I < Poly.Num(); ++I)
	{
		const FVector2f& P = Poly[I];
		const FVector2f& Q = Poly[(I + 1) % Poly.Num()];
		Area += P.X * Q.Y - Q.X * P.Y;
	}
	const float Side = Area >= 0.0f ? 1.0f : -1.0f;
	for (int32 I = 0; I < Poly.Num(); ++I)
	{
		const FVector2f& P = Poly[I];
		const FVector2f E = Poly[(I + 1) % Poly.Num()] - P;
		const FVector2f N(-E.Y * Side, E.X * Side);      // 안쪽을 향한 법선
		const float Num = FVector2f::DotProduct(N, A - P), Den = FVector2f::DotProduct(N, D);
		if (FMath::Abs(Den) < 1e-6f)
		{
			if (Num < 0.0f)
			{
				return false;
			}
			continue;
		}
		const float T = -Num / Den;
		if (Den > 0.0f)
		{
			T0 = FMath::Max(T0, T);
		}
		else
		{
			T1 = FMath::Min(T1, T);
		}
		if (T0 > T1)
		{
			return false;
		}
	}
	const FVector2f Start = A + D * T0, End = A + D * T1;
	A = Start;
	B = End;
	return true;
}
}

void FDashPainter::Box(const FVector2f& Pos, const FVector2f& Extent, const FLinearColor& Color, int32 Up) const
{
	FSlateDrawElement::MakeBox(Out, Layer + Up, At(Geometry, Pos, Extent), Dash::WhiteBrush(), Effect, Color);
}

void FDashPainter::Frame(const FVector2f& Pos, const FVector2f& Extent, const FLinearColor& Color, float Thickness, int32 Up) const
{
	Box(Pos, FVector2f(Extent.X, Thickness), Color, Up);
	Box(FVector2f(Pos.X, Pos.Y + Extent.Y - Thickness), FVector2f(Extent.X, Thickness), Color, Up);
	Box(Pos, FVector2f(Thickness, Extent.Y), Color, Up);
	Box(FVector2f(Pos.X + Extent.X - Thickness, Pos.Y), FVector2f(Thickness, Extent.Y), Color, Up);
}

void FDashPainter::Lines(const TArray<FVector2f>& Points, const FLinearColor& Color, float Thickness, int32 Up) const
{
	if (Points.Num() >= 2)
	{
		FSlateDrawElement::MakeLines(Out, Layer + Up, Geometry.ToPaintGeometry(), Points, Effect, Color, true, Thickness);
	}
}

void FDashPainter::Dashed(const TArray<FVector2f>& Points, const FLinearColor& Color, float Thickness, float On, float Off, int32 Up) const
{
	float Phase = 0.0f;
	for (int32 I = 0; I + 1 < Points.Num(); ++I)
	{
		const FVector2f A = Points[I], B = Points[I + 1];
		const float Length = FVector2f::Distance(A, B);
		if (Length < 1e-3f)
		{
			continue;
		}
		const FVector2f Dir = (B - A) / Length;
		float S = 0.0f;
		while (S < Length)
		{
			const float Period = On + Off;
			const float In = FMath::Fmod(Phase, Period);
			if (In < On)
			{
				const float Step = FMath::Min(On - In, Length - S);
				Lines({A + Dir * S, A + Dir * (S + Step)}, Color, Thickness, Up);
				S += Step;
				Phase += Step;
			}
			else
			{
				const float Step = FMath::Min(Period - In, Length - S);
				S += Step;
				Phase += Step;
			}
		}
	}
}

void FDashPainter::Poly(const TArray<FVector2f>& Points, const FLinearColor& Color, int32 Up) const
{
	if (Points.Num() < 3)
	{
		return;
	}
	const FSlateResourceHandle Handle = FSlateApplication::Get().GetRenderer()->GetResourceHandle(*Dash::WhiteBrush());
	const FSlateRenderTransform& Transform = Geometry.GetAccumulatedRenderTransform();
	const FColor Tint = Color.ToFColor(true);
	TArray<FSlateVertex> Verts;
	TArray<SlateIndex> Indexes;
	Verts.Reserve(Points.Num());
	for (const FVector2f& P : Points)
	{
		Verts.Add(FSlateVertex::Make<ESlateVertexRounding::Disabled>(Transform, P, FVector2f(0.5f, 0.5f), Tint));
	}
	for (int32 I = 1; I + 1 < Points.Num(); ++I)
	{
		Indexes.Add(0);
		Indexes.Add(static_cast<SlateIndex>(I));
		Indexes.Add(static_cast<SlateIndex>(I + 1));
	}
	FSlateDrawElement::MakeCustomVerts(Out, Layer + Up, Handle, Verts, Indexes, nullptr, 0, 0, Effect);
}

void FDashPainter::Hatch(const TArray<FVector2f>& Points, const FLinearColor& Back, const FLinearColor& Stripe, float Gap, float Thickness, int32 Up) const
{
	Poly(Points, Back, Up);
	if (Points.Num() < 3)
	{
		return;
	}
	FBox2f Bounds(ForceInit);
	for (const FVector2f& P : Points)
	{
		Bounds += P;
	}
	// 45도 빗금. x + y = C 인 선을 Gap 간격으로 긋는다
	const float C0 = Bounds.Min.X + Bounds.Min.Y, C1 = Bounds.Max.X + Bounds.Max.Y;
	for (float C = C0 + Gap * 0.5f; C < C1; C += Gap)
	{
		FVector2f A(C - Bounds.Max.Y - 1.0f, Bounds.Max.Y + 1.0f), B(C - Bounds.Min.Y + 1.0f, Bounds.Min.Y - 1.0f);
		if (ClipLine(Points, A, B))
		{
			Lines({A, B}, Stripe, Thickness, Up + 1);
		}
	}
}

void FDashPainter::Circle(const FVector2f& Center, float Radius, const FLinearColor& Color, int32 Up) const
{
	TArray<FVector2f> Points;
	const int32 N = FMath::Clamp(FMath::RoundToInt32(Radius * 2.0f), 10, 40);
	for (int32 I = 0; I < N; ++I)
	{
		const float A = 2.0f * PI * I / N;
		Points.Add(Center + FVector2f(FMath::Cos(A), FMath::Sin(A)) * Radius);
	}
	Poly(Points, Color, Up);
}

void FDashPainter::Ring(const FVector2f& Center, float Radius, const FLinearColor& Color, float Thickness, int32 Up) const
{
	TArray<FVector2f> Points;
	const int32 N = FMath::Clamp(FMath::RoundToInt32(Radius * 2.0f), 12, 48);
	for (int32 I = 0; I <= N; ++I)
	{
		const float A = 2.0f * PI * I / N;
		Points.Add(Center + FVector2f(FMath::Cos(A), FMath::Sin(A)) * Radius);
	}
	Lines(Points, Color, Thickness, Up);
}

FVector2f FDashPainter::Measure(const FString& Value, const FSlateFontInfo& Font)
{
	return FVector2f(FSlateApplication::Get().GetRenderer()->GetFontMeasureService()->Measure(Value, Font));
}

FVector2f FDashPainter::Text(const FVector2f& Pos, const FString& Value, const FSlateFontInfo& Font, const FLinearColor& Color, float Align, bool bShadow, int32 Up) const
{
	const FVector2f Extent = Measure(Value, Font);
	const FVector2f Left(FMath::RoundToFloat(Pos.X - Extent.X * Align), FMath::RoundToFloat(Pos.Y));
	if (bShadow)
	{
		FSlateDrawElement::MakeText(Out, Layer + Up, At(Geometry, Left + FVector2f(0.0f, 1.0f), Extent), Value, Font, Effect,
			Dash::Black(0.9f * Color.A));
	}
	FSlateDrawElement::MakeText(Out, Layer + Up + 1, At(Geometry, Left, Extent), Value, Font, Effect, Color);
	return Extent;
}

void FDashPainter::Gradient(const FVector2f& Pos, const FVector2f& Extent, const TArray<TPair<float, FLinearColor>>& Stops, bool bHorizontal, int32 Up) const
{
	TArray<FSlateGradientStop> List;
	for (const TPair<float, FLinearColor>& Stop : Stops)
	{
		List.Add(FSlateGradientStop(bHorizontal ? FVector2f(Stop.Key * Extent.X, 0.0f) : FVector2f(0.0f, Stop.Key * Extent.Y), Stop.Value));
	}
	// 가로로 바뀌는 그라데이션은 세로 줄무늬라서 Orient_Vertical 이다
	FSlateDrawElement::MakeGradient(Out, Layer + Up, At(Geometry, Pos, Extent), List, bHorizontal ? Orient_Vertical : Orient_Horizontal, Effect);
}

namespace
{
TArray<TWeakPtr<SDashCanvas>> GCanvases;
double GPainted = -1.0;                                    // 마지막으로 모두 다시 그린 때 (실제 시각)
double GTouched = -1.0;                                    // 그때까지의 마지막 입력
const double MaxStill = 0.25;                              // 이만큼 지나면 입력이 없어도 다시 그린다 (초)
}

void SDashCanvas::RepaintAll()
{
	GPainted = FPlatformTime::Seconds();
	for (int32 I = GCanvases.Num() - 1; I >= 0; --I)
	{
		if (const TSharedPtr<SDashCanvas> Canvas = GCanvases[I].Pin())
		{
			Canvas->Invalidate(EInvalidateWidgetReason::Paint);
		}
		else
		{
			GCanvases.RemoveAtSwap(I, EAllowShrinking::No);
		}
	}
}

void SDashCanvas::Beat(double RealTime)
{
	const double Touched = FSlateApplication::Get().GetLastUserInteractionTime();
	if (Touched != GTouched || RealTime - GPainted >= MaxStill)
	{
		GTouched = Touched;
		RepaintAll();
	}
}

void SDashCanvas::Construct(const FArguments& Args)
{
	GCanvases.Add(SharedThis(this));
	Size = Args._Size;
	Paint = Args._OnPaint;
	Click = Args._OnClick;
	if (!Click)
	{
		SetVisibility(EVisibility::HitTestInvisible);
	}
}

bool FDashPainter::SeenRow(float Y, float Height) const
{
	return Geometry.LocalToAbsolute(FVector2f(0.0f, Y + Height)).Y >= Clip.Top && Geometry.LocalToAbsolute(FVector2f(0.0f, Y)).Y <= Clip.Bottom;
}

int32 SDashCanvas::OnPaint(const FPaintArgs&, const FGeometry& Geometry, const FSlateRect& Culling, FSlateWindowElementList& Out, int32 Layer, const FWidgetStyle&, bool bParentEnabled) const
{
	if (Paint)
	{
		Paint(FDashPainter{Geometry, Out, Layer, Culling, ShouldBeEnabled(bParentEnabled) ? ESlateDrawEffect::None : ESlateDrawEffect::DisabledEffect});
	}
	return Layer + 10;                                     // 그림이 쓰는 층의 끝
}

FReply SDashCanvas::OnMouseButtonDown(const FGeometry& Geometry, const FPointerEvent& Event)
{
	if (Click && Event.GetEffectingButton() == EKeys::LeftMouseButton && Click(FVector2f(Geometry.AbsoluteToLocal(Event.GetScreenSpacePosition()))))
	{
		return FReply::Handled();
	}
	return FReply::Unhandled();
}
