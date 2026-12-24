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
#include "Dashboard/DashCanvas.h"
#include "Dashboard/TwinDashboard.h"
#include "HAL/IConsoleManager.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SLeafWidget.h"
#include "Widgets/SViewport.h"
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

// stat fps 같은 엔진 글씨와 콘솔을 그리는 위젯은 내용이 바뀌어도 다시 그려 달라고 하지 않는다. 늘 다시 그리게 둔다
void KeepDebugCanvas(const TSharedRef<SWidget>& Widget)
{
	if (Widget->GetType() == TEXT("SDebugCanvas"))
	{
		Widget->ForceVolatile(true);
		return;
	}
	FChildren* Children = Widget->GetAllChildren();
	for (int32 I = 0; I < Children->Num(); ++I)
	{
		KeepDebugCanvas(Children->GetChildAt(I));
	}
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
		ForceVolatile(true);                               // 차를 따라 매 프레임 움직인다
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
		const STwinDashboard* Panels = Owner->GetDashboard();
		if (Panels && Panels->GetMode() != EDashMode::Play)
		{
			return Layer;                                  // 비교, 입력, 요약, 지도 화면의 글과 겹친다
		}
		const FVector2f View(Geometry.GetLocalSize());
		const bool bPanels = Panels && !Panels->ArePanelsHidden();
		TArray<FSlateRect> Placed;
		for (const FTwinDrawnLabel& Label : Owner->GetDrawnLabels())       // 가까운 것부터. 겹치는 먼 것은 그리지 않는다
		{
			const FVector2f VinSize(Measure->Measure(Label.Vin, Font));
			const FVector2f RegionSize(Measure->Measure(Label.Region, Font));
			const FVector2f Size(Bar + Pad + VinSize.X + Space + RegionSize.X + Pad, FMath::Max(VinSize.Y, RegionSize.Y) + Pad);
			const FVector2f At(FMath::RoundToFloat(Label.Screen.X * ToLocal - Size.X * 0.5f), FMath::RoundToFloat(Label.Screen.Y * ToLocal - Size.Y));
			const FSlateRect Rect(At.X - 2.0f, At.Y - 2.0f, At.X + Size.X + 2.0f, At.Y + Size.Y + 2.0f);
			if (Rect.Top < 54.0f || (bPanels && (Rect.Left < 480.0f || Rect.Right > View.X - 428.0f || Rect.Bottom > View.Y - 222.0f))
				|| Placed.ContainsByPredicate([&Rect](const FSlateRect& Other) { return FSlateRect::DoRectanglesIntersect(Rect, Other); }))
			{
				continue;
			}
			Placed.Add(Rect);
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
		// 바뀐 위젯만 다시 그린다. 에디터 창까지 바뀌지 않게 게임으로 띄웠을 때만 켠다
		if (!GIsEditor)
		{
			if (IConsoleVariable* Global = IConsoleManager::Get().FindConsoleVariable(TEXT("Slate.EnableGlobalInvalidation")))
			{
				Global->Set(1, ECVF_SetByCode);
			}
			if (const TSharedPtr<SViewport> View = GEngine->GameViewport->GetGameViewportWidget())
			{
				KeepDebugCanvas(View.ToSharedRef());
			}
		}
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
	if (Dashboard.IsValid())
	{
		// 구역 이름표와 재배치 선은 땅에 붙어 있다. 키를 누른 채 움직이면 입력이 새로 들어오지 않으므로 카메라를 따로 본다
		FVector At = SeenFrom;
		FRotator Toward = SeenToward;
		if (const APlayerController* Viewer = GetOwningPlayerController())
		{
			Viewer->GetPlayerViewPoint(At, Toward);
		}
		if (!At.Equals(SeenFrom, 0.1) || !Toward.Equals(SeenToward, 0.001))
		{
			SeenFrom = At;
			SeenToward = Toward;
			SDashCanvas::RepaintAll();
		}
		SDashCanvas::Beat(FPlatformTime::Seconds());
	}
	Drawn.Reset();
	const ATwinFactory* Factory = ATwinFactory::Find(GetWorld());
	const APlayerController* Player = GetOwningPlayerController();
	if (!Factory || !Player || !Canvas || Factory->IsHeld())
	{
		return;
	}
	FVector Eye;
	FRotator Rotation;
	Player->GetPlayerViewPoint(Eye, Rotation);
	Factory->CollectLabels(Eye, LabelRange * 100.0f, MaxLabels, Labels);
	// 화면 위치만 구해 둔다. 글자는 화면 버튼과 같은 글꼴로 STwinLabels 가 그린다 (한글이 나오는 글꼴이 그쪽에 있다).
	for (int32 I = 0; I < Labels.Num(); ++I)               // 가까운 것부터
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
