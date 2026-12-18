#include "Dashboard/DashModel.h"

#include "Dashboard/DashTheme.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "TwinFactory.h"
#include "TwinOps.h"
#include "TwinPawn.h"

#include <algorithm>

namespace
{
int32 RegionIndex(const std::string& Region)
{
	const FString Code = Dash::RegionCode(Dash::Utf8(Region));
	return Code == TEXT("US") ? 0 : Code == TEXT("EU") ? 1 : Code == TEXT("ME") ? 2 : INDEX_NONE;
}

// 볼록 껍질 (반시계)
TArray<FVector2f> Hull(TArray<FVector2f> P)
{
	P.Sort([](const FVector2f& A, const FVector2f& B) { return A.X < B.X || (A.X == B.X && A.Y < B.Y); });
	if (P.Num() < 3)
	{
		return P;
	}
	const auto Cross = [](const FVector2f& O, const FVector2f& A, const FVector2f& B) { return (A.X - O.X) * (B.Y - O.Y) - (A.Y - O.Y) * (B.X - O.X); };
	TArray<FVector2f> H;
	H.SetNum(P.Num() * 2);
	int32 K = 0;
	for (int32 I = 0; I < P.Num(); ++I)
	{
		while (K >= 2 && Cross(H[K - 2], H[K - 1], P[I]) <= 0.0f)
		{
			--K;
		}
		H[K++] = P[I];
	}
	for (int32 I = P.Num() - 2, Low = K + 1; I >= 0; --I)
	{
		while (K >= Low && Cross(H[K - 2], H[K - 1], P[I]) <= 0.0f)
		{
			--K;
		}
		H[K++] = P[I];
	}
	H.SetNum(K - 1);
	return H;
}

FVector2f V2(double X, double Y)
{
	return FVector2f(static_cast<float>(X), static_cast<float>(Y));
}

bool Inside(const TArray<FVector2f>& Poly, const FVector2f& At)
{
	if (Poly.Num() < 3)
	{
		return false;
	}
	for (int32 I = 0; I < Poly.Num(); ++I)
	{
		const FVector2f& A = Poly[I];
		const FVector2f& B = Poly[(I + 1) % Poly.Num()];
		if ((B.X - A.X) * (At.Y - A.Y) - (B.Y - A.Y) * (At.X - A.X) < 0.0f)
		{
			return false;
		}
	}
	return true;
}

// 칸 번호 B3-117-5 에서 열 B3-117
FString ColumnOf(const std::string& SlotId)
{
	const FString Id = Dash::Utf8(SlotId);
	int32 Cut = INDEX_NONE;
	return Id.FindLastChar(TEXT('-'), Cut) ? Id.Left(Cut) : Id;
}
}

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

void FDashModel::BuildMap(const ATwinFactory& Factory)
{
	bMap = true;
	FDashSnapshot& S = Snap;
	const Twin::FVehicleLog& Log = Factory.GetVehicleLog();
	const Twin::FYardFlow& Flow = Factory.GetYardFlow();
	S.Zones.Reset();
	S.Lots.Reset();
	SlotZone.Init(INDEX_NONE, static_cast<int32>(Log.Slots().size()));
	SlotLot.Init(INDEX_NONE, static_cast<int32>(Log.Slots().size()));
	TMap<FString, int32> ZoneIndex;
	TArray<TArray<FVector2f>> Points;
	for (int32 I = 0; I < SlotZone.Num(); ++I)
	{
		const Twin::FYardSlot& Slot = Log.Slots()[static_cast<size_t>(I)];
		const FString LotId = Dash::Utf8(Slot.Lot);
		int32 Lot = S.Lots.IndexOfByPredicate([&LotId](const FDashLot& L) { return L.Id == LotId; });
		if (Lot == INDEX_NONE)
		{
			Lot = S.Lots.AddDefaulted();
			S.Lots[Lot].Id = LotId;
		}
		const FString ZoneId = Dash::Utf8(Slot.Zone);
		int32* Found = ZoneIndex.Find(ZoneId);
		if (!Found)
		{
			Found = &ZoneIndex.Add(ZoneId, S.Zones.AddDefaulted());
			S.Zones[*Found].Id = ZoneId;
			S.Zones[*Found].Lot = Lot;
			Points.AddDefaulted();
		}
		SlotZone[I] = *Found;
		SlotLot[I] = Lot;
		++S.Zones[*Found].Slots;
		++S.Lots[Lot].Slots;
		Points[*Found].Add(V2(Slot.X, Slot.Y));
	}
	S.MapBounds = FBox2f(ForceInit);
	for (int32 Z = 0; Z < S.Zones.Num(); ++Z)
	{
		FDashZone& Zone = S.Zones[Z];
		FVector2f Sum = FVector2f::ZeroVector;
		for (const FVector2f& P : Points[Z])
		{
			Sum += P;
		}
		Zone.Center = Sum / FMath::Max(Points[Z].Num(), 1);
		Zone.Hull = Hull(Points[Z]);
		for (FVector2f& P : Zone.Hull)
		{
			P += (P - Zone.Center).GetSafeNormal() * 3.0f;     // 주차면 중심을 감쌌으니 면의 반쯤 넓힌다
			S.MapBounds += P;
		}
		Zone.Z = Flow.IsReady() ? Flow.Height(Zone.Center.X, Zone.Center.Y) : 0.0;
	}
	// 운반선: layout.json 의 yard.ships
	S.Ships.Reset();
	const Twin::JValue& Ships = Factory.GetLayout()["yard"]["ships"];
	for (size_t I = 0; I < Ships.Size(); ++I)
	{
		const Twin::JValue& J = Ships[I];
		FDashShip& Ship = S.Ships.AddDefaulted_GetRef();
		Ship.Id = Dash::Utf8(J["id"].AsStr());
		const double X = J["x"].AsNum(), Y = J["y"].AsNum(), Yaw = FMath::DegreesToRadians(J["yaw"].AsNum());
		const double L = J["length"].AsNum(200.0) * 0.5, W = J["beam"].AsNum(32.0) * 0.5;
		const FVector2f F = V2(FMath::Cos(Yaw), FMath::Sin(Yaw)), Side(-F.Y, F.X);
		const FVector2f C = V2(X, Y);
		const float L2 = static_cast<float>(L), W2 = static_cast<float>(W);
		Ship.Outline = {C + F * L2 + Side * W2, C - F * L2 + Side * W2, C - F * L2 - Side * W2, C + F * L2 - Side * W2};
		Ship.Pos = FVector(X, Y, J["top"].AsNum(28.0));
		for (const FVector2f& P : Ship.Outline)
		{
			S.MapBounds += P;
		}
	}
	S.Bays.Reset();
	for (int32 B = 0; Flow.IsReady() && B < Flow.NumBays(); ++B)
	{
		S.Bays.Add(V2(Flow.Bay(B).X, Flow.Bay(B).Y));
		S.MapBounds += S.Bays.Last();
	}
}

void FDashModel::Read(const ATwinFactory& Factory, const ATwinPawn* Pawn)
{
	FDashSnapshot& S = Snap;
	const Twin::FVehicleLog& Log = Factory.GetVehicleLog();
	if (!bMap || SlotZone.Num() != static_cast<int32>(Log.Slots().size()))
	{
		BuildMap(Factory);
	}
	S.bReady = true;
	S.T = Factory.GetSimTime();
	S.bPaused = Factory.bPaused;
	S.TimeScale = Factory.TimeScale;
	S.bDigital = Factory.IsDigitalView();
	S.Place = Pawn ? Pawn->GetLastPlace() : INDEX_NONE;

	// 야적 현황
	S.Slots = SlotZone.Num();
	S.Parked = 0;
	FMemory::Memzero(S.Region);
	for (FDashZone& Zone : S.Zones)
	{
		Zone.Parked = 0;
	}
	for (FDashLot& Lot : S.Lots)
	{
		Lot.Parked = 0;
		FMemory::Memzero(Lot.Region);
	}
	const std::vector<Twin::FVehicleRecord>& Vehicles = Log.Vehicles();
	for (int32 I = 0; I < SlotZone.Num(); ++I)
	{
		const int32 Vehicle = Log.Slots()[static_cast<size_t>(I)].Vehicle;
		if (Vehicle < 0)
		{
			continue;
		}
		++S.Parked;
		++S.Zones[SlotZone[I]].Parked;
		FDashLot& Lot = S.Lots[SlotLot[I]];
		++Lot.Parked;
		const int32 Region = RegionIndex(Vehicles[static_cast<size_t>(Vehicle)].Region);
		if (Region != INDEX_NONE)
		{
			++Lot.Region[Region];
			++S.Region[Region];
		}
	}

	// 다음 출항
	const Twin::FSailingPlan& Sailing = Factory.GetSailingPlan();
	const int32 Next = Sailing.Next(S.T);
	S.NextShip = Next >= 0 ? Dash::Utf8(Sailing.Ships()[static_cast<size_t>(Next)].Ship) : FString();
	S.NextDeparture = Next >= 0 ? Sailing.Ships()[static_cast<size_t>(Next)].Departure : -1.0;

	S.TimelineStart = Factory.StartTime;
	S.TimelineEnd = FMath::Max(Sailing.IsEmpty() ? S.TimelineStart + 48.0 * 3600.0 : Sailing.End() + 2.0 * 3600.0, S.T + 600.0);
	S.Markers.Reset();

	// 운반선 적재 대수. 운항 계획의 적재 대수가 없으면 대수만 보인다
	const Twin::FYardFlow& Flow = Factory.GetYardFlow();
	for (FDashShip& Ship : S.Ships)
	{
		const int32 Index = Flow.IsReady() ? Flow.LoadShipIndex(TCHAR_TO_UTF8(*Ship.Id)) : -1;
		Ship.Aboard = Index >= 0 ? Flow.NumAboardShip(Index, S.T) : 0;
		const int32 Plan = Sailing.Find(TCHAR_TO_UTF8(*Ship.Id));
		Ship.Capacity = Plan >= 0 ? Sailing.Ships()[static_cast<size_t>(Plan)].Capacity : 0;
	}

	S.Rehandles = Flow.NumRehandles();
	S.OutOfOrder = Flow.NumOutOfOrder();

	ReadRobots(Factory);
	ReadVehicle(Factory, Pawn);

	// 카메라 위치와 보고 있는 구역 (시선이 바닥에 닿는 곳)
	S.FocusZone = INDEX_NONE;
	if (Pawn)
	{
		const FVector Eye = Pawn->GetActorLocation() / 100.0;
		S.Camera = V2(Eye.X, -Eye.Y);
		const FVector Dir = Pawn->GetControlRotation().Vector();
		const double Ground = S.Zones.IsEmpty() ? 0.0 : S.Zones[0].Z;
		if (Dir.Z < -0.05)
		{
			const double Along = (Eye.Z - Ground) / -Dir.Z;
			const FVector2f Hit = V2(Eye.X + Dir.X * Along, -(Eye.Y + Dir.Y * Along));
			S.FocusZone = S.Zones.IndexOfByPredicate([&Hit](const FDashZone& Z) { return Inside(Z.Hull, Hit); });
		}
	}

	// 3D 꼬리표: 운반선, 보고 있는 구역, 이상 AMR
	S.Tags.Reset();
	for (const FDashShip& Ship : S.Ships)
	{
		FDashTag& Tag = S.Tags.AddDefaulted_GetRef();
		Tag.World = Ship.Pos;
		Tag.Text = Ship.Capacity > 0 ? FString::Printf(TEXT("%s · %s / %s"), *Ship.Id, *Dash::Num(Ship.Aboard), *Dash::Num(Ship.Capacity))
			: FString::Printf(TEXT("%s · %s"), *Ship.Id, *Dash::Num(Ship.Aboard));
	}
	if (S.Zones.IsValidIndex(S.FocusZone))
	{
		const FDashZone& Zone = S.Zones[S.FocusZone];
		FDashTag& Tag = S.Tags.AddDefaulted_GetRef();
		Tag.World = FVector(Zone.Center.X, Zone.Center.Y, Zone.Z + 6.0);
		Tag.Text = FString::Printf(TEXT("%s · %d%%"), *Zone.Id, FMath::RoundToInt32(100.0 * Zone.Parked / FMath::Max(Zone.Slots, 1)));
		Tag.Style = EDashTag::Mark;
	}
	for (const FDashRobot& Robot : S.Robots)
	{
		if (Robot.State == EDashRobot::Fault)
		{
			FDashTag& Tag = S.Tags.AddDefaulted_GetRef();
			Tag.World = FVector(Robot.Pos.X, Robot.Pos.Y, Robot.Z + 3.0);
			Tag.Text = FString::Printf(TEXT("%s %s · 배터리 %d%%"), *Robot.Id, *Robot.Job, FMath::RoundToInt32(Robot.Battery));
			Tag.Style = EDashTag::Alert;
		}
	}
}

void FDashModel::ReadRobots(const ATwinFactory& Factory)
{
	FDashSnapshot& S = Snap;
	const Twin::FYardFlow& Flow = Factory.GetYardFlow();
	const Twin::FVehicleLog& Log = Factory.GetVehicleLog();
	S.Robots.Reset();
	FMemory::Memzero(S.RobotCount);
	S.HubCounts.Reset();
	if (!Flow.IsReady())
	{
		return;
	}
	const auto SlotId = [&Log](int Slot) { return Slot >= 0 && Slot < static_cast<int>(Log.Slots().size()) ? Log.Slots()[static_cast<size_t>(Slot)].Id : std::string(); };
	TMap<FString, int32> PerHub;
	std::vector<std::pair<double, double>> Spans;
	for (int32 P = 0; P < Flow.NumPairs(); ++P)
	{
		FDashRobot& R = S.Robots.AddDefaulted_GetRef();
		R.Id = TEXT("AMR-") + Dash::Utf8(Flow.PairName(P));
		R.Hub = Dash::Utf8(Flow.PairHubId(P));
		++PerHub.FindOrAdd(R.Hub);
		Twin::FPairWork Work;
		Flow.PairWork(P, S.T, Work);
		R.Pos = V2(Work.X, Work.Y);
		R.Z = Flow.Height(Work.X, Work.Y);
		Flow.PairSpans(P, S.T, Spans);
		const Twin::FBattery Battery = Twin::BatteryAt(Spans, Factory.StartTime, S.T, P);
		R.Battery = static_cast<float>(Battery.Level);
		if (Work.Kind == Twin::EPairWork::Idle)
		{
			R.State = Battery.bCharging ? EDashRobot::Charging : EDashRobot::Idle;
			R.Place = R.Hub + (Battery.bCharging ? TEXT(" 충전소") : TEXT(" 대기소"));
			R.Job = Battery.bCharging ? FString::Printf(TEXT("충전 중 · %s 남음"), *Dash::Duration(Battery.ToFull)) : FString(TEXT("대기"));
		}
		else
		{
			R.State = EDashRobot::Working;
			const int Target = Work.Slot >= 0 ? Work.Slot : Work.From;
			if (Work.Phase == 2)
			{
				R.Place = Target >= 0 ? ColumnOf(SlotId(Target)) : R.Hub + TEXT(" 대기소");
				R.Job = TEXT("복귀");
			}
			else if (Work.Kind == Twin::EPairWork::Load)
			{
				R.Place = Work.Phase == 0 && Work.From >= 0 ? ColumnOf(SlotId(Work.From)) : FString(TEXT("선적 도로"));
				R.Job = TEXT("선적 → ") + (Work.Ship >= 0 ? Dash::Utf8(Flow.LoadShipId(Work.Ship)) : FString());
			}
			else
			{
				const TCHAR* Verb = Work.Kind == Twin::EPairWork::Park ? TEXT("이송") : Work.Kind == Twin::EPairWork::Rehandle ? TEXT("재이동") : TEXT("재배치");
				R.Place = Work.Phase == 0 && Work.Kind == Twin::EPairWork::Park ? R.Hub + TEXT(" 인계 구역")
					: ColumnOf(SlotId(Work.Phase == 0 && Work.From >= 0 ? Work.From : Work.Slot));
				R.Job = FString::Printf(TEXT("%s → %s"), Verb, *Dash::Utf8(SlotId(Work.Slot)));
			}
		}
		++S.RobotCount[static_cast<int32>(R.State)];
	}
	for (const TPair<FString, int32>& Hub : PerHub)
	{
		S.HubCounts.Add(FString::Printf(TEXT("%s 구역 %d"), *Hub.Key, Hub.Value));
	}
	// 이상, 작업 중, 충전 중, 대기 차례. 같으면 번호 차례
	static const int32 Rank[] = {1, 3, 2, 0};
	S.Robots.StableSort([](const FDashRobot& A, const FDashRobot& B)
	{
		const int32 RA = Rank[static_cast<int32>(A.State)], RB = Rank[static_cast<int32>(B.State)];
		return RA != RB ? RA < RB : A.Id < B.Id;
	});
}

void FDashModel::ReadVehicle(const ATwinFactory& Factory, const ATwinPawn* Pawn)
{
	FDashVehicle& V = Snap.Vehicle;
	V = FDashVehicle();
	const Twin::FVehicleRecord* Record = Pawn && Pawn->IsFollowing() ? Factory.GetRecord(Pawn->GetFollowSequence()) : nullptr;
	if (!Record)
	{
		return;
	}
	const Twin::FVehicleLog& Log = Factory.GetVehicleLog();
	V.bValid = true;
	V.Vin = Dash::Utf8(Record->Vin);
	V.Model = Dash::Utf8(Record->Model);
	V.Region = Dash::Utf8(Record->Region);
	const int Slot = Record->Slot >= 0 ? Record->Slot : Record->LastSlot;
	V.Slot = Slot >= 0 ? Dash::Utf8(Log.Slots()[static_cast<size_t>(Slot)].Id) : FString(TEXT("-"));
	V.Ship = Dash::Utf8(Record->Ship.empty() ? Record->PlanShip : Record->Ship);
	V.Blockers = Record->Slot >= 0 && Factory.GetYardFlow().IsReady() ? Factory.GetYardFlow().Blockers(Record->Slot) : -1;
	switch (Record->State)
	{
	case Twin::EVehicleState::OnLine: V.Status = TEXT("생산 중"); break;
	case Twin::EVehicleState::Finished: V.Status = TEXT("출고 대기"); break;
	case Twin::EVehicleState::InTransit: V.Status = TEXT("이송 중"); break;
	case Twin::EVehicleState::Parked: V.Status = TEXT("주차 완료 ") + Dash::TimeOfDay(Record->TParked); break;
	case Twin::EVehicleState::Loading: V.Status = TEXT("선적 중"); break;
	case Twin::EVehicleState::Loaded: V.Status = TEXT("선적 완료 ") + Dash::TimeOfDay(Record->TLoaded); break;
	}
}
