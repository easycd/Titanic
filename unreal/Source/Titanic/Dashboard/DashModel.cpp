#include "Dashboard/DashModel.h"

#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "TwinFactory.h"
#include "TwinOps.h"
#include "TwinPawn.h"

void FDashModel::Refresh(UWorld* World, double RealTime, bool bForce)
{
	if (!bForce && LastRead >= 0.0 && RealTime - LastRead < Interval && RealTime >= LastRead)
	{
		return;
	}
	LastRead = RealTime;
	const ATwinFactory* Factory = ATwinFactory::Find(World);
	if (!Factory || !Factory->IsReady())
	{
		Snap.bReady = false;
		return;
	}
	const APlayerController* Player = World->GetFirstPlayerController();
	Read(*Factory, Player ? Cast<ATwinPawn>(Player->GetPawnOrSpectator()) : nullptr);
}

void FDashModel::Read(const ATwinFactory& Factory, const ATwinPawn* Pawn)
{
	FDashSnapshot& S = Snap;
	S.bReady = true;
	S.T = Factory.GetSimTime();
	S.bPaused = Factory.bPaused;
	S.TimeScale = Factory.TimeScale;
	S.bDigital = Factory.IsDigitalView();
	S.Place = Pawn ? Pawn->GetLastPlace() : INDEX_NONE;

	const Twin::FVehicleLog& Log = Factory.GetVehicleLog();
	S.Slots = static_cast<int32>(Log.Slots().size());
	S.Parked = 0;
	for (const Twin::FYardSlot& Slot : Log.Slots())
	{
		S.Parked += Slot.Vehicle >= 0 ? 1 : 0;
	}

	const Twin::FSailingPlan& Sailing = Factory.GetSailingPlan();
	const int32 Next = Sailing.Next(S.T);
	S.NextShip = Next >= 0 ? FString(UTF8_TO_TCHAR(Sailing.Ships()[static_cast<size_t>(Next)].Ship.c_str())) : FString();
	S.NextDeparture = Next >= 0 ? Sailing.Ships()[static_cast<size_t>(Next)].Departure : -1.0;

	S.TimelineStart = Factory.StartTime;
	S.TimelineEnd = FMath::Max(Sailing.IsEmpty() ? S.TimelineStart + 48.0 * 3600.0 : Sailing.End() + 2.0 * 3600.0, S.T + 600.0);
	S.Markers.Reset();
}
