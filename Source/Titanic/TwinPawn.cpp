#include "TwinPawn.h"

#include "Components/InputComponent.h"
#include "GameFramework/FloatingPawnMovement.h"
#include "InputCoreTypes.h"
#include "TwinFactory.h"

ATwinPawn::ATwinPawn()
{
	if (UFloatingPawnMovement* Movement = Cast<UFloatingPawnMovement>(GetMovementComponent()))
	{
		Movement->MaxSpeed = 2500.0f;                      // 180 m 건물을 오가기에 기본값은 느리다
		Movement->Acceleration = 8000.0f;
		Movement->Deceleration = 12000.0f;
	}
}

void ATwinPawn::SetupPlayerInputComponent(UInputComponent* PlayerInputComponent)
{
	Super::SetupPlayerInputComponent(PlayerInputComponent);
	PlayerInputComponent->BindKey(EKeys::E, IE_Pressed, this, &ATwinPawn::ToggleEvacuation);
	PlayerInputComponent->BindKey(EKeys::P, IE_Pressed, this, &ATwinPawn::TogglePause);
	PlayerInputComponent->BindKey(EKeys::Equals, IE_Pressed, this, &ATwinPawn::Faster);
	PlayerInputComponent->BindKey(EKeys::Hyphen, IE_Pressed, this, &ATwinPawn::Slower);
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
