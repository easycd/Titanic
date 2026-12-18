#include "TwinHUD.h"

#include "Engine/Canvas.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Fonts/FontMeasure.h"
#include "Framework/Application/SlateApplication.h"
#include "Rendering/DrawElements.h"
#include "Rendering/SlateRenderer.h"
#include "Styling/CoreStyle.h"
#include "TwinPawn.h"
#include "Dashboard/TwinDashboard.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SLeafWidget.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "TwinHUD"

namespace
{
FLinearColor HudRegionColor(const FString& Region)
{
	if (Region == TEXT("미국"))
	{
		return FLinearColor(FColor(59, 130, 246));
	}
	if (Region == TEXT("유럽"))
	{
		return FLinearColor(FColor(34, 197, 94));
	}
	if (Region == TEXT("중동"))
	{
		return FLinearColor(FColor(245, 158, 11));
	}
	return FLinearColor(FColor(160, 160, 160));
}

ATwinPawn* PawnOf(const AHUD* Hud)
{
	const APlayerController* Player = Hud ? Hud->GetOwningPlayerController() : nullptr;
	return Player ? Cast<ATwinPawn>(Player->GetPawnOrSpectator()) : nullptr;
}
}

// 차량 위의 표시를 그리는 위젯. 누를 수 없고 화면 전체를 덮는다.
class STwinLabels : public SLeafWidget
{
public:
	SLATE_BEGIN_ARGS(STwinLabels) {}
	SLATE_END_ARGS()

	void Construct(const FArguments&, ATwinHUD* InHud)
	{
		Hud = InHud;
		SetVisibility(EVisibility::HitTestInvisible);
	}

	virtual FVector2D ComputeDesiredSize(float) const override { return FVector2D::ZeroVector; }

	virtual int32 OnPaint(const FPaintArgs&, const FGeometry& Geometry, const FSlateRect&, FSlateWindowElementList& Out, int32 Layer,
		const FWidgetStyle&, bool) const override
	{
		const ATwinHUD* Owner = Hud.Get();
		if (!Owner || Owner->GetDrawnLabels().IsEmpty())
		{
			return Layer;
		}
		const FSlateFontInfo Font = FCoreStyle::GetDefaultFontStyle("Bold", 9);
		const FSlateBrush* White = FCoreStyle::Get().GetBrush("WhiteBrush");
		const TSharedRef<FSlateFontMeasure> Measure = FSlateApplication::Get().GetRenderer()->GetFontMeasureService();
		const float ToLocal = Geometry.Scale > 0.0f ? 1.0f / Geometry.Scale : 1.0f;      // 화면 픽셀을 위젯 단위로
		const float Pad = 4.0f, Bar = 4.0f, Space = 8.0f;
		const auto Box = [&](const FVector2f& At, const FVector2f& Size) { return Geometry.ToPaintGeometry(Size, FSlateLayoutTransform(At)); };
		for (const FTwinDrawnLabel& Label : Owner->GetDrawnLabels())
		{
			const FVector2f VinSize(Measure->Measure(Label.Vin, Font));
			const FVector2f RegionSize(Measure->Measure(Label.Region, Font));
			const FVector2f Size(Bar + Pad + VinSize.X + Space + RegionSize.X + Pad, FMath::Max(VinSize.Y, RegionSize.Y) + Pad);
			const FVector2f At(FMath::RoundToFloat(Label.Screen.X * ToLocal - Size.X * 0.5f), FMath::RoundToFloat(Label.Screen.Y * ToLocal - Size.Y));
			const FLinearColor Tint = HudRegionColor(Label.Region);
			const float A = Label.Alpha;
			FSlateDrawElement::MakeBox(Out, Layer, Box(At, Size), White, ESlateDrawEffect::None, FLinearColor(0.02f, 0.03f, 0.05f, 0.8f * A));
			FSlateDrawElement::MakeBox(Out, Layer + 1, Box(At, FVector2f(Bar, Size.Y)), White, ESlateDrawEffect::None, FLinearColor(Tint.R, Tint.G, Tint.B, A));
			FSlateDrawElement::MakeText(Out, Layer + 1, Box(At + FVector2f(Bar + Pad, Pad * 0.5f), VinSize), Label.Vin, Font, ESlateDrawEffect::None,
				FLinearColor(1.0f, 1.0f, 1.0f, A));
			FSlateDrawElement::MakeText(Out, Layer + 1, Box(At + FVector2f(Bar + Pad + VinSize.X + Space, Pad * 0.5f), RegionSize), Label.Region, Font,
				ESlateDrawEffect::None, FLinearColor(FMath::Lerp(Tint.R, 1.0f, 0.35f), FMath::Lerp(Tint.G, 1.0f, 0.35f), FMath::Lerp(Tint.B, 1.0f, 0.35f), A));
		}
		return Layer + 1;
	}

private:
	TWeakObjectPtr<ATwinHUD> Hud;
};

ATwinPlayerController::ATwinPlayerController()
{
	bShowMouseCursor = true;
	bEnableClickEvents = false;
	bEnableMouseOverEvents = false;
}

void ATwinPlayerController::BeginPlay()
{
	Super::BeginPlay();
	FInputModeGameAndUI Mode;
	Mode.SetHideCursorDuringCapture(true);
	Mode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
	SetInputMode(Mode);
}

void ATwinHUD::BeginPlay()
{
	Super::BeginPlay();
	if (GEngine && GEngine->GameViewport && FSlateApplication::IsInitialized())
	{
		Dashboard = SNew(STwinDashboard, this);
		GEngine->GameViewport->AddViewportWidgetContent(Dashboard.ToSharedRef(), 10);
		LabelLayer = SNew(STwinLabels, this);
		GEngine->GameViewport->AddViewportWidgetContent(LabelLayer.ToSharedRef(), 5);
	}
}

void ATwinHUD::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (Dashboard.IsValid() && GEngine && GEngine->GameViewport)
	{
		GEngine->GameViewport->RemoveViewportWidgetContent(Dashboard.ToSharedRef());
	}
	if (LabelLayer.IsValid() && GEngine && GEngine->GameViewport)
	{
		GEngine->GameViewport->RemoveViewportWidgetContent(LabelLayer.ToSharedRef());
	}
	LabelLayer.Reset();
	Dashboard.Reset();
	Super::EndPlay(EndPlayReason);
}

void ATwinHUD::DrawHUD()
{
	Super::DrawHUD();
	Drawn.Reset();
	const ATwinFactory* Factory = ATwinFactory::Find(GetWorld());
	const APlayerController* Player = GetOwningPlayerController();
	if (!Factory || !Player || !Canvas)
	{
		return;
	}
	FVector Eye;
	FRotator Rotation;
	Player->GetPlayerViewPoint(Eye, Rotation);
	Factory->CollectLabels(Eye, LabelRange * 100.0f, MaxLabels, Labels);
	// 화면 위치만 구해 둔다. 글자는 화면 버튼과 같은 글꼴로 STwinLabels 가 그린다 (한글이 나오는 글꼴이 그쪽에 있다).
	for (int32 I = Labels.Num() - 1; I >= 0; --I)            // 먼 것부터 넣어서 가까운 표시가 위에 온다
	{
		const FVector Screen = Canvas->Project(Labels[I].World);
		if (Screen.Z <= 0.0 || Screen.X < -200.0 || Screen.Y < -50.0 || Screen.X > Canvas->SizeX + 200.0 || Screen.Y > Canvas->SizeY + 50.0)
		{
			continue;
		}
		FTwinDrawnLabel& Item = Drawn.AddDefaulted_GetRef();
		Item.Screen = FVector2D(Screen.X, Screen.Y);
		Item.Vin = Labels[I].Vin;
		Item.Region = Labels[I].Region;
		Item.Alpha = FMath::Clamp(2.0f - 2.0f * Labels[I].Distance / (LabelRange * 100.0f), 0.0f, 1.0f);     // 먼 절반은 서서히 옅어진다
	}
}

#undef LOCTEXT_NAMESPACE
