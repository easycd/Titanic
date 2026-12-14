#include "TwinGameMode.h"

#include "TwinPawn.h"

ATwinGameMode::ATwinGameMode()
{
	DefaultPawnClass = ATwinPawn::StaticClass();
}
