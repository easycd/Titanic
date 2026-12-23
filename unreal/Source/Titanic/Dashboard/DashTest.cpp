// 대시보드 점검용 명령. 마우스와 키보드를 쓰지 않고 Slate 에 같은 이벤트를 보내 단추와 입력이 이어져 있는지 본다.
//   Titanic.DashTest press <단추 글> [n]   그 글의 (n 번째) 단추를 찾아 가운데를 누른다
//   Titanic.DashTest click X Y | drag X1 Y1 X2 Y2 | wheel X Y 칸 | key M | type 글자   좌표는 화면 px
//   Titanic.DashTest state | buttons | audit   지금 상태 | 가려진 단추 찾기 | 잘리거나 겹친 글 찾기
#include "Dashboard/TwinDashboard.h"

#include "Dashboard/DashModel.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "Input/Events.h"
#include "Input/HittestGrid.h"
#include "Layout/WidgetPath.h"
#include "Titanic.h"
#include "TwinFactory.h"
#include "TwinHUD.h"
#include "TwinPawn.h"
#include "Widgets/SViewport.h"
#include "Widgets/SWindow.h"
#include "Widgets/Text/STextBlock.h"

#if !UE_BUILD_SHIPPING

namespace DashTestDetail
{
struct FFound
{
	TSharedPtr<SWidget> Widget;
	FString Text;
	FSlateRect Rect;                                       // 화면 px
	bool bEnabled = true;
	bool bScroll = false;                                  // 스크롤 안에 있다
};

STwinDashboard* DashOf(UWorld* World)
{
	const APlayerController* Player = World ? World->GetFirstPlayerController() : nullptr;
	ATwinHUD* Hud = Player ? Cast<ATwinHUD>(Player->GetHUD()) : nullptr;
	return Hud ? Hud->GetDashboard() : nullptr;
}

TSharedPtr<SViewport> ViewportWidget()
{
	return GEngine && GEngine->GameViewport ? GEngine->GameViewport->GetGameViewportWidget() : nullptr;
}

FVector2f Origin()
{
	const TSharedPtr<SViewport> View = ViewportWidget();
	return View.IsValid() ? FVector2f(View->GetTickSpaceGeometry().GetAbsolutePosition()) : FVector2f::ZeroVector;
}

FString TextIn(const TSharedRef<SWidget>& Widget)
{
	if (!Widget->GetVisibility().IsVisible())
	{
		return FString();
	}
	FString Out;
	if (Widget->GetType() == TEXT("STextBlock"))
	{
		Out = StaticCastSharedRef<STextBlock>(Widget)->GetText().ToString();
	}
	FChildren* Children = Widget->GetChildren();
	for (int32 I = 0; I < Children->Num(); ++I)
	{
		const FString Part = TextIn(Children->GetChildAt(I));
		Out += (Out.IsEmpty() || Part.IsEmpty() ? TEXT("") : TEXT(" ")) + Part;
	}
	return Out;
}

void Collect(const TSharedRef<SWidget>& Widget, FName Type, bool bEnabled, bool bScroll, TArray<FFound>& Out)
{
	if (!Widget->GetVisibility().IsVisible())
	{
		return;
	}
	bEnabled &= Widget->IsEnabled();
	if (Widget->GetType() == Type)
	{
		const FGeometry& G = Widget->GetTickSpaceGeometry();
		const FVector2f A = FVector2f(G.GetAbsolutePosition()) - Origin(), B = A + FVector2f(G.GetAbsoluteSize());
		Out.Add({Widget, TextIn(Widget), FSlateRect(A.X, A.Y, B.X, B.Y), bEnabled, bScroll});
	}
	bScroll |= Widget->GetType() == TEXT("SScrollBox");
	FChildren* Children = Widget->GetChildren();
	for (int32 I = 0; I < Children->Num(); ++I)
	{
		Collect(Children->GetChildAt(I), Type, bEnabled, bScroll, Out);
	}
}

FWidgetPath PathAt(const FVector2f& Px)
{
	const TSharedPtr<SViewport> View = ViewportWidget();
	const TSharedPtr<SWindow> Window = View.IsValid() ? FSlateApplication::Get().FindWidgetWindow(View.ToSharedRef()) : nullptr;
	if (!Window.IsValid())
	{
		return FWidgetPath();
	}
	TArray<FWidgetAndPointer> Hits = Window->GetHittestGrid().GetBubblePath(FVector2D(Origin() + Px), 0.0f, false);
	return FWidgetPath(TArrayView<FWidgetAndPointer>(Hits));
}

FPointerEvent Pointer(const FVector2f& At, const FVector2f& Last, bool bDown, const FKey& Effect, float Wheel = 0.0f)
{
	TSet<FKey> Buttons;
	if (bDown)
	{
		Buttons.Add(EKeys::LeftMouseButton);
	}
	return FPointerEvent(FSlateApplication::Get().GetUserIndexForMouse(), FSlateApplication::CursorPointerIndex, FVector2D(Origin() + At), FVector2D(Origin() + Last), Buttons, Effect, Wheel, FModifierKeysState());
}

// 눌렀다 뗀다. 3D 화면이 받을 자리면 커서를 붙잡지 않게 카메라 쪽 함수를 바로 부른다
FString Press(UWorld* World, const FVector2f& From, const FVector2f& To)
{
	FSlateApplication& App = FSlateApplication::Get();
	const FWidgetPath Path = PathAt(From);
	if (!Path.IsValid())
	{
		return TEXT("닿은 위젯 없음");
	}
	const FString Leaf = Path.GetLastWidget()->GetTypeAsString();
	App.RoutePointerMoveEvent(Path, Pointer(From, From, false, FKey()), false);
	if (Leaf == TEXT("SViewport") || Leaf == TEXT("SGameLayerManager"))
	{
		const APlayerController* Player = World->GetFirstPlayerController();
		ATwinPawn* Pawn = Player ? Cast<ATwinPawn>(Player->GetPawnOrSpectator()) : nullptr;
		const STwinDashboard* D = DashOf(World);
		if (Pawn && D && D->GetMode() == EDashMode::Play)
		{
			Pawn->ClickAt(FVector2D(From));
		}
		return TEXT("3D 화면");
	}
	App.RoutePointerDownEvent(Path, Pointer(From, From, true, EKeys::LeftMouseButton));
	if (!From.Equals(To))
	{
		for (int32 I = 1; I <= 8; ++I)
		{
			const FVector2f Last = FMath::Lerp(From, To, (I - 1) / 8.0f), At = FMath::Lerp(From, To, I / 8.0f);
			App.RoutePointerMoveEvent(PathAt(At), Pointer(At, Last, true, FKey()), false);
		}
	}
	App.RoutePointerUpEvent(PathAt(To), Pointer(To, To, false, EKeys::LeftMouseButton));
	return Leaf;
}

void LogState(UWorld* World)
{
	const STwinDashboard* D = DashOf(World);
	const ATwinFactory* F = ATwinFactory::Find(World);
	if (!D || !F)
	{
		return;
	}
	static const TCHAR* Modes[] = {TEXT("재생"), TEXT("이벤트 입력"), TEXT("비교"), TEXT("요약"), TEXT("지도")};
	const FDashSnapshot& S = D->Snap();
	const FDashRun& R = D->GetRun();
	const TSharedPtr<SWidget> Focus = FSlateApplication::Get().GetUserFocusedWidget(0);
	const APlayerController* Player = World->GetFirstPlayerController();
	const ATwinPawn* Pawn = Player ? Cast<ATwinPawn>(Player->GetPawnOrSpectator()) : nullptr;
	const FVector Eye = Pawn ? Pawn->GetActorLocation() / 100.0 : FVector::ZeroVector;
	UE_LOG(LogTitanic, Display, TEXT("[상태] 화면=%s 시각=%.0f 멈춤=%d 배속=%g 패널숨김=%d 디지털=%d 자리=%d 카메라=(%.0f,%.0f,%.0f) 이벤트=%d 적용=%d 끝=%d 단계=%d 미리보기=%d 요청=%d 구역=%d 칸=%d 차=%s AMR=%s 대상=%d/%s/%.2f/%d대/%s/%d/%.0f/시작%.0f/기간%.0f 꼬리6=%d 지역=%d%d%d 재배치표시=%d 표시=%d 모두=%d 찾기=%s 재배치=%d/%d 포커스=%s 내보내기=%s"),
		Modes[static_cast<int32>(D->GetMode())], F->GetSimTime(), F->bPaused, F->TimeScale, D->ArePanelsHidden(), F->IsDigitalView(), S.Place, Eye.X, Eye.Y, Eye.Z,
		S.Events.Num(), R.bActive, R.bDone, R.Level, D->GetPreview(), static_cast<int32>(D->GetOrder().Status), D->GetMapZone(), D->GetMapSlot(), S.Vehicle.bValid ? *S.Vehicle.Vin.Right(6) : TEXT("-"), *D->GetAmr(),
		static_cast<int32>(D->Draft.Kind), *FString::Join(D->Draft.Zones, TEXT("+")), D->Draft.Amount, D->Draft.Amrs.Num(), *FString::Join(D->Draft.Factories, TEXT("+")), D->Draft.Count, D->Draft.DelayS, D->Draft.LeadS, D->Draft.DurationS,
		D->bTail6, D->bRegionOn[0], D->bRegionOn[1], D->bRegionOn[2], D->bShowRelocated, D->MapLabel, D->bAllMoves, *D->FindText, S.RelocDone, S.RelocTotal,
		Focus.IsValid() ? *Focus->GetTypeAsString() : TEXT("-"), *R.ExportText);
}

void Run(const TArray<FString>& Args, UWorld* World)
{
	STwinDashboard* D = DashOf(World);
	const FString Verb = Args.Num() > 0 ? Args[0].ToLower() : FString();
	const auto At = [&Args](int32 I) { return FVector2f(Args.IsValidIndex(I) ? FCString::Atof(*Args[I]) : 0.0f, Args.IsValidIndex(I + 1) ? FCString::Atof(*Args[I + 1]) : 0.0f); };
	if (!D || !ViewportWidget().IsValid())
	{
		return;
	}
	const TSharedRef<SWidget> Root = StaticCastSharedRef<SWidget>(D->AsShared());
	FSlateApplication& App = FSlateApplication::Get();
	if (!App.IsActive())
	{
		App.OnApplicationActivationChanged(true);           // 창이 뒤에 있으면 Slate 가 누르기를 받지 않는다. 창을 앞으로 가져오지는 않는다
	}
	if (Verb == TEXT("press"))
	{
		int32 Nth = 1;
		TArray<FString> Words(Args.GetData() + 1, Args.Num() - 1);
		if (Words.Num() > 1 && Words.Last().StartsWith(TEXT("#")))
		{
			Nth = FCString::Atoi(*Words.Pop().Mid(1));
		}
		const FString Want = FString::Join(Words, TEXT(" "));
		TArray<FFound> Buttons;
		Collect(Root, TEXT("SButton"), true, false, Buttons);
		Buttons.RemoveAll([&Want](const FFound& B) { return B.Text != Want; });
		if (!Buttons.IsValidIndex(Nth - 1))
		{
			UE_LOG(LogTitanic, Warning, TEXT("[점검] 단추 없음: %s"), *Want);
			return;
		}
		const FFound& B = Buttons[Nth - 1];
		const FVector2f Mid((B.Rect.Left + B.Rect.Right) * 0.5f, (B.Rect.Top + B.Rect.Bottom) * 0.5f);
		const bool bHit = PathAt(Mid).ContainsWidget(B.Widget.Get());
		const FString Leaf = Press(World, Mid, Mid);
		UE_LOG(LogTitanic, Display, TEXT("[점검] 누름: %s (%.0f, %.0f)%s%s 받은 위젯 %s"), *Want, Mid.X, Mid.Y, B.bEnabled ? TEXT("") : TEXT(" 쓸 수 없음"), bHit || !B.bEnabled ? TEXT("") : TEXT(" 가려짐!"), *Leaf);
	}
	else if (Verb == TEXT("click"))
	{
		UE_LOG(LogTitanic, Display, TEXT("[점검] 누름 (%.0f, %.0f): %s"), At(1).X, At(1).Y, *Press(World, At(1), At(1)));
	}
	else if (Verb == TEXT("drag"))
	{
		UE_LOG(LogTitanic, Display, TEXT("[점검] 끌기: %s"), *Press(World, At(1), At(3)));
	}
	else if (Verb == TEXT("wheel"))
	{
		const FWidgetPath Path = PathAt(At(1));
		App.RouteMouseWheelOrGestureEvent(Path, Pointer(At(1), At(1), false, EKeys::MouseWheelAxis, Args.Num() > 3 ? FCString::Atof(*Args[3]) : -1.0f));
	}
	else if (Verb == TEXT("key") && Args.Num() > 1)
	{
		const FKey Key(*Args[1]);
		const FKeyEvent Event(Key, FModifierKeysState(), 0, false, 0, 0);
		// key C down, key C up 이면 누른 채 두거나 떼기만 한다
		const FString How = Args.Num() > 2 ? Args[2].ToLower() : FString();
		const bool bDown = How == TEXT("up") ? App.ProcessKeyUpEvent(Event) : App.ProcessKeyDownEvent(Event);
		if (How.IsEmpty())
		{
			App.ProcessKeyUpEvent(Event);
		}
		UE_LOG(LogTitanic, Display, TEXT("[점검] 키 %s: %s"), *Args[1], bDown ? TEXT("받음") : TEXT("받는 곳 없음"));
	}
	else if (Verb == TEXT("type") && Args.Num() > 1)
	{
		for (const TCHAR C : Args[1])
		{
			App.ProcessKeyCharEvent(FCharacterEvent(C, FModifierKeysState(), 0, false));
		}
	}
	else if (Verb == TEXT("turn") && Args.Num() > 1)
	{
		// 시점을 옆으로 돌린다 (도)
		if (APlayerController* Player = World->GetFirstPlayerController())
		{
			Player->SetControlRotation(Player->GetControlRotation() + FRotator(0.0, FCString::Atod(*Args[1]), 0.0));
		}
	}
	else if (Verb == TEXT("camera"))
	{
		const APlayerController* Player = World->GetFirstPlayerController();
		const ATwinPawn* Pawn = Player ? Cast<ATwinPawn>(Player->GetPawnOrSpectator()) : nullptr;
		if (Pawn)
		{
			const FVector P = Pawn->GetActorLocation() * 0.01;
			UE_LOG(LogTitanic, Display, TEXT("[점검] 카메라 (%.2f, %.2f, %.2f) m, 지금 %.1f m/s, 맞춘 속도 %.1f m/s"), P.X, P.Y, P.Z, Pawn->GetVelocity().Size() * 0.01, Pawn->GetCameraSpeed());
		}
	}
	else if (Verb == TEXT("focus"))
	{
		App.SetAllUserFocusToGameViewport();
	}
	else if (Verb == TEXT("state"))
	{
		D->Refresh();
		LogState(World);
	}
	else if (Verb == TEXT("buttons"))
	{
		TArray<FFound> Buttons;
		Collect(Root, TEXT("SButton"), true, false, Buttons);
		int32 Bad = 0;
		for (const FFound& B : Buttons)
		{
			const FVector2f Mid((B.Rect.Left + B.Rect.Right) * 0.5f, (B.Rect.Top + B.Rect.Bottom) * 0.5f);
			if (B.bEnabled && !PathAt(Mid).ContainsWidget(B.Widget.Get()))
			{
				++Bad;
				UE_LOG(LogTitanic, Warning, TEXT("[점검] 누를 수 없는 단추: %s (%.0f, %.0f)"), *B.Text, Mid.X, Mid.Y);
			}
		}
		UE_LOG(LogTitanic, Display, TEXT("[점검] 단추 %d개, 누를 수 없는 것 %d개"), Buttons.Num(), Bad);
	}
	else if (Verb == TEXT("audit"))
	{
		TArray<FFound> Texts;
		Collect(Root, TEXT("STextBlock"), true, false, Texts);
		Texts.RemoveAll([](const FFound& F) { return F.Text.TrimStartAndEnd().IsEmpty() || F.bScroll; });
		const FVector2f Size(ViewportWidget()->GetTickSpaceGeometry().GetAbsoluteSize());
		int32 Bad = 0;
		for (int32 I = 0; I < Texts.Num(); ++I)
		{
			const FFound& A = Texts[I];
			const FGeometry& G = A.Widget->GetTickSpaceGeometry();
			if (A.Rect.Left < -1.0f || A.Rect.Top < -1.0f || A.Rect.Right > Size.X + 1.0f || A.Rect.Bottom > Size.Y + 1.0f)
			{
				++Bad;
				UE_LOG(LogTitanic, Warning, TEXT("[점검] 화면 밖: %s (%.0f, %.0f ~ %.0f, %.0f)"), *A.Text, A.Rect.Left, A.Rect.Top, A.Rect.Right, A.Rect.Bottom);
			}
			if (A.Widget->GetDesiredSize().X > G.GetLocalSize().X + 1.0 || A.Widget->GetDesiredSize().Y > G.GetLocalSize().Y + 1.0)
			{
				++Bad;
				UE_LOG(LogTitanic, Warning, TEXT("[점검] 잘림: %s (%.0f, %.0f) 필요 %.0f x %.0f, 자리 %.0f x %.0f"), *A.Text, A.Rect.Left, A.Rect.Top, A.Widget->GetDesiredSize().X, A.Widget->GetDesiredSize().Y, G.GetLocalSize().X, G.GetLocalSize().Y);
			}
			for (int32 K = I + 1; K < Texts.Num(); ++K)
			{
				const FSlateRect& B = Texts[K].Rect;
				const float X = FMath::Min(A.Rect.Right, B.Right) - FMath::Max(A.Rect.Left, B.Left), Y = FMath::Min(A.Rect.Bottom, B.Bottom) - FMath::Max(A.Rect.Top, B.Top);
				if (X > 2.0f && Y > 4.0f)
				{
					++Bad;
					UE_LOG(LogTitanic, Warning, TEXT("[점검] 겹침: %s / %s (%.0f, %.0f)"), *A.Text, *Texts[K].Text, FMath::Max(A.Rect.Left, B.Left), FMath::Max(A.Rect.Top, B.Top));
				}
			}
		}
		UE_LOG(LogTitanic, Display, TEXT("[점검] 글 %d개, 잘리거나 겹친 것 %d개"), Texts.Num(), Bad);
	}
}

FAutoConsoleCommandWithWorldAndArgs GCmdDashTest(TEXT("Titanic.DashTest"),
	TEXT("대시보드 점검. press <단추 글> [#n] | click X Y | drag X1 Y1 X2 Y2 | wheel X Y 칸 | key 이름 | type 글자 | turn 도 | focus | state | buttons | audit"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&Run));
}

#endif
