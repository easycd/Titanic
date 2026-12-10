#include "TwinPawn.h"

#include "Components/InputComponent.h"
#include "GameFramework/FloatingPawnMovement.h"
#include "GameFramework/PlayerController.h"
#include "InputCoreTypes.h"
#include "TwinData.h"
#include "TwinFactory.h"

namespace
{
const float MinSpeed = 2.0f, MaxSpeed = 400.0f, DefaultSpeed = 25.0f;      // m/s. 공장 안은 느리게, 3.6 km 떨어진 야적장까지는 빠르게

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

ATwinPawn::ATwinPawn()
{
	SetCameraSpeed(DefaultSpeed);
}

void ATwinPawn::SetupPlayerInputComponent(UInputComponent* PlayerInputComponent)
{
	Super::SetupPlayerInputComponent(PlayerInputComponent);
	PlayerInputComponent->BindKey(EKeys::E, IE_Pressed, this, &ATwinPawn::ToggleEvacuation);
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
}

void ATwinPawn::SetCameraSpeed(float MetersPerSecond)
{
	if (UFloatingPawnMovement* Movement = Cast<UFloatingPawnMovement>(GetMovementComponent()))
	{
		// 가속과 감속도 같이 키워야 빠른 속도에서 굼뜨지 않다
		const float Speed = FMath::Clamp(MetersPerSecond, MinSpeed, MaxSpeed) * 100.0f;
		Movement->MaxSpeed = Speed;
		Movement->Acceleration = Speed * 3.2f;
		Movement->Deceleration = Speed * 4.8f;
	}
}

float ATwinPawn::GetCameraSpeed() const
{
	const UFloatingPawnMovement* Movement = Cast<UFloatingPawnMovement>(GetMovementComponent());
	return Movement ? Movement->MaxSpeed * 0.01f : 0.0f;
}

void ATwinPawn::GoToPlace(ETwinPlace Place)
{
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

void ATwinPawn::SpeedUp()
{
	SetCameraSpeed(GetCameraSpeed() * 1.25f);
}

void ATwinPawn::SpeedDown()
{
	SetCameraSpeed(GetCameraSpeed() / 1.25f);
}

void ATwinPawn::ToggleEvacuation()
{
	if (ATwinFactory* Factory = ATwinFactory::Find(GetWorld()))
	{
		if (Factory->IsEvacuating())
		{
			Factory->EndEvacuation();
		}
		else
		{
			Factory->StartEvacuation();
		}
	}
}

void ATwinPawn::ToggleDigital()
{
	if (ATwinFactory* Factory = ATwinFactory::Find(GetWorld()))
	{
		Factory->SetDigitalView(!Factory->IsDigitalView());
	}
}

void ATwinPawn::TogglePause()
{
	if (ATwinFactory* Factory = ATwinFactory::Find(GetWorld()))
	{
		Factory->bPaused = !Factory->bPaused;
	}
}

void ATwinPawn::Faster()
{
	if (ATwinFactory* Factory = ATwinFactory::Find(GetWorld()))
	{
		Factory->TimeScale = FMath::Min(Factory->TimeScale * 2.0f, 64.0f);
	}
}

void ATwinPawn::Slower()
{
	if (ATwinFactory* Factory = ATwinFactory::Find(GetWorld()))
	{
		Factory->TimeScale = FMath::Max(Factory->TimeScale * 0.5f, 0.25f);
	}
}
