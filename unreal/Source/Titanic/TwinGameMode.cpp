#include "TwinGameMode.h"

#include "TwinHUD.h"
#include "TwinPawn.h"

ATwinGameMode::ATwinGameMode()
{
	DefaultPawnClass = ATwinPawn::StaticClass();
	PlayerControllerClass = ATwinPlayerController::StaticClass();
	HUDClass = ATwinHUD::StaticClass();
}
