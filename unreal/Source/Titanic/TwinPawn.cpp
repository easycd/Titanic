#include "TwinPawn.h"

#include "Components/InputComponent.h"
#include "Engine/World.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFramework/FloatingPawnMovement.h"
#include "GameFramework/PlayerController.h"
#include "InputCoreTypes.h"
#include "TwinData.h"
#include "TwinFactory.h"
#include "TwinHUD.h"
#include "TwinUnit.h"
#include "Dashboard/DashModel.h"
#include "Dashboard/TwinDashboard.h"

namespace
{
const float MinSpeed = 2.0f, MaxSpeed = 400.0f, DefaultSpeed = 25.0f, Boost = 3.0f;      // m/s. 공장 안은 느리게, 3.6 km 떨어진 야적장까지는 빠르게

struct FPlaceView
{
	FVector Eye, Target;                                   // 공장 좌표 (m)
	float Speed;                                           // 그곳을 둘러보기 좋은 속도 (m/s)
};

const FPlaceView Places[] = {
	{{8.0, 30.0, 9.0}, {95.0, 62.0, 0.0}, 25.0f},
	{{-24.0, 84.0, 6.0}, {-8.0, 95.5, 1.0}, 12.0f},
	{{3336.0, -168.0, 16.0}, {3366.0, -146.0, 0.0}, 25.0f},
	{{3240.0, -136.0, 55.0}, {3142.0, -309.0, 10.0}, 40.0f},
};
}

const float MinFollow = 400.0f, MaxFollow = 6000.0f;       // 따라갈 때 차와의 거리 (cm)

ATwinPawn::ATwinPawn()
{
	PrimaryActorTick.bCanEverTick = true;
	SetCameraSpeed(DefaultSpeed);
}

void ATwinPawn::Follow(int64 Sequence)
{
	const ATwinFactory* Factory = ATwinFactory::Find(GetWorld());
	FVector Center;
	double Yaw = 0.0;
	if (!Factory || !Factory->VehiclePose(Sequence, Center, Yaw))
	{
		return;
	}
	if (!bFollowing)
	{
		AddTickPrerequisiteActor(const_cast<ATwinFactory*>(Factory));      // 차가 옮겨진 뒤에 따라간다
		FollowDistance = 1100.0f;
	}
	bFollowing = true;
	FollowSequence = Sequence;
	FollowYaw = Yaw;
	if (AController* Player = GetController())
	{
		Player->SetControlRotation(FRotator(-18.0, Yaw, 0.0));              // 차 뒤 위에서 내려다본다
	}
}

void ATwinPawn::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	const APlayerController* Keys = Cast<APlayerController>(GetController());
	const bool bFast = Keys && (Keys->IsInputKeyDown(EKeys::LeftShift) || Keys->IsInputKeyDown(EKeys::RightShift)) && CanLift();
	if (bFast != bBoost)
	{
		bBoost = bFast;
		ApplySpeed();
	}
	const ATwinFactory* Factory = bFollowing ? ATwinFactory::Find(GetWorld()) : nullptr;
	AController* Player = GetController();
	FVector Center;
	double Yaw = 0.0;
	if (!Factory || !Player || Factory->IsHeld() || !Factory->VehiclePose(FollowSequence, Center, Yaw))
	{
		return;                                             // 잠깐 안 보이는 동안 (라인을 나와 운전 작업자를 기다릴 때) 은 제자리에서 기다린다
	}
	// 차가 도는 만큼 시점도 돌려서 늘 같은 쪽에서 본다. 끌어서 바꾼 각도는 그대로 남는다.
	FRotator View = Player->GetControlRotation();
	View.Yaw += FMath::FindDeltaAngleDegrees(FollowYaw, Yaw);
	FollowYaw = Yaw;
	Player->SetControlRotation(View);
	const FVector Focus = Center + FVector(0.0, 0.0, 110.0);                // 지붕 바로 위
	FVector Eye = Focus - View.Vector() * FollowDistance;
	// 벽이나 갑판 천장 뒤로 넘어가지 않게 당긴다
	FHitResult Hit;
	FCollisionQueryParams Params(SCENE_QUERY_STAT(TwinFollow), false, this);
	if (GetWorld()->LineTraceSingleByObjectType(Hit, Focus, Eye, FCollisionObjectQueryParams(ECC_WorldStatic), Params) && !Hit.bStartPenetrating)
	{
		Eye = Focus + (Hit.Location - Focus) * 0.92;
	}
	SetActorLocation(Eye, false, nullptr, ETeleportType::TeleportPhysics);
	if (UPawnMovementComponent* Movement = GetMovementComponent())
	{
		Movement->StopMovementImmediately();
	}
}

void ATwinPawn::PressMouse()
{
	const APlayerController* Player = Cast<APlayerController>(GetController());
	float X = 0.0f, Y = 0.0f;
	bPressValid = Player && Player->GetMousePosition(X, Y);
	PressAt = FVector2D(X, Y);
	PressTime = GetWorld()->GetRealTimeSeconds();
	PressView = GetControlRotation();
}

void ATwinPawn::ReleaseMouse()
{
	// 끌지 않고 짧게 눌렀다 뗀 것만 누른 것으로 친다
	const APlayerController* Player = Cast<APlayerController>(GetController());
	const FRotator Turned = (GetControlRotation() - PressView).GetNormalized();
	const bool bPressed = bPressValid;
	bPressValid = false;
	const STwinDashboard* Panels = Dashboard();
	if (!bPressed || !Player || (Panels && Panels->GetMode() != EDashMode::Play) || GetWorld()->GetRealTimeSeconds() - PressTime > 0.35 || FMath::Abs(Turned.Yaw) + FMath::Abs(Turned.Pitch) > 1.0)
	{
		return;
	}
	ClickAt(PressAt);
}

void ATwinPawn::ClickAt(const FVector2D& Screen)
{
	const FString Amr = PickAmrAt(Screen);
	if (STwinDashboard* Panels = Dashboard())
	{
		Panels->SelectAmr(Amr);
	}
	int64 Sequence = 0;
	if (!Amr.IsEmpty())
	{
		return;
	}
	if (PickAt(Screen, Sequence))
	{
		Follow(Sequence);
	}
	else
	{
		StopFollowing();
	}
}

bool ATwinPawn::PickAt(const FVector2D& Screen, int64& OutSequence) const
{
	const APlayerController* Player = Cast<APlayerController>(GetController());
	const ATwinFactory* Factory = ATwinFactory::Find(GetWorld());
	FVector Origin, Direction;
	if (!Player || !Factory || !Player->DeprojectScreenPositionToWorld(Screen.X, Screen.Y, Origin, Direction))
	{
		return false;
	}
	double Reach = 600000.0;
	FHitResult Hit;
	FCollisionQueryParams Params(SCENE_QUERY_STAT(TwinPick), false, this);
	UTwinPart::SyncAll();
	if (GetWorld()->LineTraceSingleByChannel(Hit, Origin, Origin + Direction * Reach, ECC_Visibility, Params))
	{
		Reach = Hit.Distance + 150.0;
	}
	return Factory->PickVehicle(Origin, Direction, Reach, OutSequence);
}

FString ATwinPawn::PickAmrAt(const FVector2D& Screen) const
{
	const APlayerController* Player = Cast<APlayerController>(GetController());
	const STwinDashboard* Panels = Dashboard();
	FVector Origin, Direction;
	if (!Player || !Panels || Panels->GetMode() != EDashMode::Play || !Player->DeprojectScreenPositionToWorld(Screen.X, Screen.Y, Origin, Direction))
	{
		return FString();
	}
	double Reach = 600000.0;
	FHitResult Hit;
	FCollisionQueryParams Params(SCENE_QUERY_STAT(TwinPickAmr), false, this);
	UTwinPart::SyncAll();
	if (GetWorld()->LineTraceSingleByChannel(Hit, Origin, Origin + Direction * Reach, ECC_Visibility, Params))
	{
		Reach = Hit.Distance + 300.0;
	}
	int64 Sequence = 0;
	const bool bCar = PickAt(Screen, Sequence);
	FString Best;
	double Nearest = 1.0;
	for (const FDashRobot& R : Panels->Snap().Robots)
	{
		const FVector At = TwinData::ToPoint(R.Pos.X, R.Pos.Y, R.Z);
		const double Along = FVector::DotProduct(At - Origin, Direction);
		if (Along <= 0.0 || Along > Reach + 300.0)
		{
			continue;                                       // 카메라 뒤이거나 다른 물체에 가렸다
		}
		// 바닥에서 2.6 m 안, 또는 화면에서 12 px 안. 차를 싣고 있으면 차를 먼저 고른다
		const double Drop = FMath::Abs(Direction.Z) > 1e-3 ? (At.Z - Origin.Z) / Direction.Z : -1.0;
		const double Ground = Drop > 0.0 ? FVector::Dist2D(Origin + Direction * Drop, At) / 260.0 : 2.0;
		FVector2D Spot;
		const double Pixels = Player->ProjectWorldLocationToScreen(At, Spot, false) ? FVector2D::Distance(Spot, Screen) / 12.0 : 2.0;
		const double Away = R.State == EDashRobot::Fault ? FMath::Min(Ground, Pixels) : bCar ? 2.0 : FMath::Min(Ground, Pixels);
		if (Away < Nearest)
		{
			Nearest = Away;
			Best = R.Id;
		}
	}
	return Best;
}

STwinDashboard* ATwinPawn::Dashboard() const
{
	const APlayerController* Player = Cast<APlayerController>(GetController());
	const ATwinHUD* Hud = Player ? Cast<ATwinHUD>(Player->GetHUD()) : nullptr;
	return Hud ? Hud->GetDashboard() : nullptr;
}

void ATwinPawn::CloseAmrCard()
{
	if (STwinDashboard* Panels = Dashboard())
	{
		Panels->SelectAmr(FString());
	}
}

void ATwinPawn::SetupPlayerInputComponent(UInputComponent* PlayerInputComponent)
{
	Super::SetupPlayerInputComponent(PlayerInputComponent);
	// 시점을 끄는 데도 쓰는 버튼이라 입력을 가로채지 않는다
	PlayerInputComponent->BindKey(EKeys::LeftMouseButton, IE_Pressed, this, &ATwinPawn::PressMouse).bConsumeInput = false;
	PlayerInputComponent->BindKey(EKeys::LeftMouseButton, IE_Released, this, &ATwinPawn::ReleaseMouse).bConsumeInput = false;
	PlayerInputComponent->BindKey(EKeys::G, IE_Pressed, this, &ATwinPawn::ToggleDigital);
	PlayerInputComponent->BindKey(EKeys::P, IE_Pressed, this, &ATwinPawn::TogglePause);
	PlayerInputComponent->BindKey(EKeys::Equals, IE_Pressed, this, &ATwinPawn::Faster);
	PlayerInputComponent->BindKey(EKeys::Hyphen, IE_Pressed, this, &ATwinPawn::Slower);
	PlayerInputComponent->BindKey(EKeys::MouseScrollUp, IE_Pressed, this, &ATwinPawn::SpeedUp);
	PlayerInputComponent->BindKey(EKeys::MouseScrollDown, IE_Pressed, this, &ATwinPawn::SpeedDown);
	PlayerInputComponent->BindKey(EKeys::RightBracket, IE_Pressed, this, &ATwinPawn::SpeedUp);
	PlayerInputComponent->BindKey(EKeys::LeftBracket, IE_Pressed, this, &ATwinPawn::SpeedDown);
	PlayerInputComponent->BindKey(EKeys::One, IE_Pressed, this, &ATwinPawn::GoFactory);
	PlayerInputComponent->BindKey(EKeys::Two, IE_Pressed, this, &ATwinPawn::GoLineOff);
	PlayerInputComponent->BindKey(EKeys::Three, IE_Pressed, this, &ATwinPawn::GoYard);
	PlayerInputComponent->BindKey(EKeys::Four, IE_Pressed, this, &ATwinPawn::GoPier);
	PlayerInputComponent->BindKey(EKeys::Tab, IE_Pressed, this, &ATwinPawn::TogglePanels);
	PlayerInputComponent->BindKey(EKeys::M, IE_Pressed, this, &ATwinPawn::ToggleMap);
	PlayerInputComponent->BindKey(EKeys::Escape, IE_Pressed, this, &ATwinPawn::CloseAmrCard);
}

void ATwinPawn::SetCameraSpeed(float MetersPerSecond)
{
	BaseSpeed = FMath::Clamp(MetersPerSecond, MinSpeed, MaxSpeed);
	ApplySpeed();
}

void ATwinPawn::ApplySpeed()
{
	if (UFloatingPawnMovement* Movement = Cast<UFloatingPawnMovement>(GetMovementComponent()))
	{
		// 가속과 감속도 같이 키워야 빠른 속도에서 굼뜨지 않다
		const float Speed = BaseSpeed * (bBoost ? Boost : 1.0f) * 100.0f;
		Movement->MaxSpeed = Speed;
		Movement->Acceleration = Speed * 3.2f;
		Movement->Deceleration = Speed * 4.8f;
	}
}

float ATwinPawn::GetCameraSpeed() const
{
	return BaseSpeed;
}

void ATwinPawn::GoToPlace(ETwinPlace Place)
{
	StopFollowing();
	if (STwinDashboard* Panels = Dashboard(); Panels && Panels->GetMode() == EDashMode::Map)
	{
		Panels->CloseMap();                                // 옮긴 곳이 보이게
	}
	LastPlace = static_cast<int32>(Place);
	const FPlaceView& View = Places[FMath::Clamp(static_cast<int32>(Place), 0, static_cast<int32>(UE_ARRAY_COUNT(Places)) - 1)];
	const FVector Eye = TwinData::ToPoint(View.Eye.X, View.Eye.Y, View.Eye.Z);
	const FVector Target = TwinData::ToPoint(View.Target.X, View.Target.Y, View.Target.Z);
	SetActorLocation(Eye, false, nullptr, ETeleportType::TeleportPhysics);
	if (UPawnMovementComponent* Movement = GetMovementComponent())
	{
		Movement->StopMovementImmediately();
	}
	if (AController* Player = GetController())
	{
		Player->SetControlRotation((Target - Eye).Rotation());
	}
	SetCameraSpeed(View.Speed);
}

void ATwinPawn::LookAtGround(double X, double Y, double Z, double Distance)
{
	LookFrom(X, Y - Distance * 0.75, Z + Distance * 0.65, X, Y, Z);
}

void ATwinPawn::LookFrom(double EyeX, double EyeY, double EyeZ, double X, double Y, double Z)
{
	StopFollowing();
	const FVector Target = TwinData::ToPoint(X, Y, Z);
	const FVector Eye = TwinData::ToPoint(EyeX, EyeY, EyeZ);
	SetActorLocation(Eye, false, nullptr, ETeleportType::TeleportPhysics);
	if (UPawnMovementComponent* Movement = GetMovementComponent())
	{
		Movement->StopMovementImmediately();
	}
	if (AController* Player = GetController())
	{
		Player->SetControlRotation((Target - Eye).Rotation());
	}
}

bool ATwinPawn::CanLift() const
{
	return CanMove() && !IsTyping() && !IsWorking();
}

bool ATwinPawn::IsWorking() const
{
	const ATwinFactory* Factory = ATwinFactory::Find(GetWorld());
	return Factory && Factory->IsHeld();
}

bool ATwinPawn::IsTyping() const
{
	const TSharedPtr<SWidget> Focus = FSlateApplication::IsInitialized() ? FSlateApplication::Get().GetKeyboardFocusedWidget() : nullptr;
	return Focus.IsValid() && Focus->GetTypeAsString().Contains(TEXT("EditableText"));
}

void ATwinPawn::MoveForward(float Val)
{
	if (Val != 0.0f && !IsTyping() && !IsWorking())
	{
		Super::MoveForward(Val);
	}
}

void ATwinPawn::MoveRight(float Val)
{
	if (Val != 0.0f && !IsTyping() && !IsWorking())
	{
		Super::MoveRight(Val);
	}
}

void ATwinPawn::MoveUp_World(float Val)
{
	if (Val != 0.0f && CanLift())
	{
		Super::MoveUp_World(Val);
	}
}

bool ATwinPawn::CanMove() const
{
	const STwinDashboard* Panels = Dashboard();
	return !Panels || Panels->GetMode() == EDashMode::Play || Panels->GetMode() == EDashMode::Compare;
}

void ATwinPawn::SpeedUp()
{
	if (!CanMove())
	{
		return;
	}
	if (bFollowing)
	{
		FollowDistance = FMath::Max(FollowDistance / 1.2f, MinFollow);      // 따라가는 동안 휠은 거리를 바꾼다
		return;
	}
	SetCameraSpeed(GetCameraSpeed() * 1.25f);
}

void ATwinPawn::SpeedDown()
{
	if (!CanMove())
	{
		return;
	}
	if (bFollowing)
	{
		FollowDistance = FMath::Min(FollowDistance * 1.2f, MaxFollow);
		return;
	}
	SetCameraSpeed(GetCameraSpeed() / 1.25f);
}

void ATwinPawn::ToggleDigital()
{
	if (ATwinFactory* Factory = ATwinFactory::Find(GetWorld()); Factory && !Factory->IsHeld())
	{
		Factory->SetDigitalView(!Factory->IsDigitalView());
	}
}

void ATwinPawn::TogglePanels()
{
	if (STwinDashboard* Panels = Dashboard())
	{
		if (Panels->GetMode() == EDashMode::Map)
		{
			Panels->CloseMap();                            // 지도 화면에서는 Tab 도 지도를 닫는다
		}
		else
		{
			Panels->TogglePanels();
		}
	}
}

void ATwinPawn::ToggleMap()
{
	if (STwinDashboard* Panels = Dashboard())
	{
		Panels->ToggleMap();
	}
}

void ATwinPawn::TogglePause()
{
	ATwinFactory* Factory = ATwinFactory::Find(GetWorld());
	STwinDashboard* Panels = Dashboard();
	if (Factory && (!Panels || Panels->BeginDrive()))
	{
		Factory->bPaused = !Factory->bPaused;
	}
}

namespace
{
const float TimeScales[] = {0.25f, 0.5f, 1.0f, 2.0f, 4.0f, 8.0f, 16.0f, 30.0f, 60.0f};      // 화면의 단추 1, 4, 16, 60 과 맞춘다
}

void ATwinPawn::Faster()
{
	if (ATwinFactory* Factory = ATwinFactory::Find(GetWorld()); Factory && !Factory->IsHeld())
	{
		for (const float Scale : TimeScales)
		{
			if (Scale > Factory->TimeScale * 1.01f)
			{
				Factory->TimeScale = Scale;
				break;
			}
		}
	}
}

void ATwinPawn::Slower()
{
	if (ATwinFactory* Factory = ATwinFactory::Find(GetWorld()); Factory && !Factory->IsHeld())
	{
		for (int32 I = UE_ARRAY_COUNT(TimeScales) - 1; I >= 0; --I)
		{
			if (TimeScales[I] < Factory->TimeScale * 0.99f)
			{
				Factory->TimeScale = TimeScales[I];
				break;
			}
		}
	}
}
