#include "Dashboard/DashModel.h"

#include "Dashboard/DashCanvas.h"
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
	return Code == TEXT("미국") ? 0 : Code == TEXT("유럽") ? 1 : Code == TEXT("중동") ? 2 : INDEX_NONE;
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
	SDashCanvas::RepaintAll();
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
	// 지도 확대: 구역마다 띠, 띠마다 열, 열마다 남쪽부터 칸
	S.ZoneBands.Reset();
	S.ZoneBands.SetNum(S.Zones.Num());
	S.SlotPos.SetNum(SlotZone.Num());
	S.SlotIds.SetNum(SlotZone.Num());
	S.SlotZones = SlotZone;
	for (int32 I = 0; I < SlotZone.Num(); ++I)
	{
		const Twin::FYardSlot& Slot = Log.Slots()[static_cast<size_t>(I)];
		S.SlotPos[I] = V2(Slot.X, Slot.Y);
		S.SlotIds[I] = Dash::Utf8(Slot.Id);
		TArray<FDashBand>& Bands = S.ZoneBands[SlotZone[I]];
		FDashBand* Band = Bands.FindByPredicate([&Slot](const FDashBand& B) { return B.Number == Slot.Band; });
		if (!Band)
		{
			Band = &Bands.AddDefaulted_GetRef();
			Band->Number = Slot.Band;
		}
		FDashColumn* Column = Band->Columns.FindByPredicate([&Slot](const FDashColumn& C) { return C.Number == Slot.Column; });
		if (!Column)
		{
			Column = &Band->Columns.AddDefaulted_GetRef();
			Column->Number = Slot.Column;
		}
		Column->Slots.Add(I);
	}
	for (TArray<FDashBand>& Bands : S.ZoneBands)
	{
		Bands.Sort([](const FDashBand& A, const FDashBand& B) { return A.Number < B.Number; });
		for (FDashBand& Band : Bands)
		{
			Band.Columns.Sort([](const FDashColumn& A, const FDashColumn& B) { return A.Number < B.Number; });
			for (FDashColumn& Column : Band.Columns)
			{
				Column.Slots.Sort([&Log](int32 A, int32 B) { return Log.Slots()[static_cast<size_t>(A)].Row < Log.Slots()[static_cast<size_t>(B)].Row; });
				Band.Rows = FMath::Max(Band.Rows, Column.Slots.Num());
			}
		}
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
			P += (P - Zone.Center).GetSafeNormal() * 3.0f;     // 칸 중심을 감쌌으니 칸의 반쯤 넓힌다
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
	// 지도 배경: 인계 구역, 부두로 가는 길, 해안선
	const Twin::JValue& Yard = Factory.GetLayout()["yard"];
	const auto Line = [](const Twin::JValue& J)
	{
		TArray<FVector2f> Out;
		for (size_t I = 0; I < J.Size(); ++I)
		{
			Out.Add(V2(J[I][size_t{0}].AsNum(), J[I][1].AsNum()));
		}
		return Out;
	};
	const auto Middle = [](const TArray<FVector2f>& Points)
	{
		FVector2f Sum = FVector2f::ZeroVector;
		for (const FVector2f& P : Points)
		{
			Sum += P;
		}
		return Sum / FMath::Max(Points.Num(), 1);
	};
	S.Hubs.Reset();
	const Twin::JValue& Hubs = Yard["flow"]["hubs"];
	for (size_t I = 0; I < Hubs.Size(); ++I)
	{
		S.Hubs.Add(Middle(Line(Hubs[I]["bays"])));
	}
	S.Links.Reset();
	for (const char* Kind : {"links", "ships"})
	{
		const Twin::JValue& Roads = Yard["flow"]["load"][Kind];
		for (size_t I = 0; I < Roads.Size(); ++I)
		{
			S.Links.Add(Line(Roads[I]["line"]));
		}
	}
	S.Coast.Reset();
	const Twin::JValue& Lots = Yard["zones"];
	for (size_t I = 0; I < Lots.Size(); ++I)
	{
		if (Lots[I]["id"].AsStr() == "C")
		{
			FBox2f Lot(ForceInit);
			for (const FVector2f& P : Line(Lots[I]["polygon"]))
			{
				Lot += P;
			}
			S.Coast.Add(FVector2f(Lot.Min.X - 1000.0f, Lot.Min.Y));
			S.Coast.Add(FVector2f(Lot.Max.X, Lot.Min.Y));
		}
	}
	S.Coast.Append(Line(Yard["quay"]["line"]));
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
	S.bDigitalChanging = Factory.IsDigitalChanging();
	S.Place = Pawn ? Pawn->GetLastPlace() : INDEX_NONE;

	// 야적 현황
	S.Slots = SlotZone.Num();
	S.Parked = 0;
	FMemory::Memzero(S.Region);
	for (FDashZone& Zone : S.Zones)
	{
		Zone.Parked = Zone.Incoming = Zone.NextShip = 0;
	}
	const Twin::FSailingPlan& Voyages = Factory.GetSailingPlan();
	const int32 NextPlan = Voyages.Next(Factory.GetSimTime());
	const std::string NextShipId = NextPlan >= 0 ? Voyages.Ships()[static_cast<size_t>(NextPlan)].Ship : std::string();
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
		{
			const Twin::FVehicleRecord& R = Vehicles[static_cast<size_t>(Vehicle)];
			S.Zones[SlotZone[I]].NextShip += !NextShipId.empty() && (R.Ship.empty() ? R.PlanShip : R.Ship) == NextShipId ? 1 : 0;
		}
		FDashLot& Lot = S.Lots[SlotLot[I]];
		++Lot.Parked;
		const int32 Region = RegionIndex(Vehicles[static_cast<size_t>(Vehicle)].Region);
		if (Region != INDEX_NONE)
		{
			++Lot.Region[Region];
			++S.Region[Region];
		}
	}

	for (const Twin::FYardTarget& Target : Factory.GetYardFrame().Targets)
	{
		if (Target.Slot >= 0 && Target.Slot < SlotZone.Num())
		{
			++S.Zones[SlotZone[Target.Slot]].Incoming;
		}
	}

	// 적용한 이벤트
	S.Events.Reset();
	S.Markers.Reset();
	{
		// 이벤트가 끝나도 대응안의 로봇 배분은 측정이 끝날 때까지 남는다. 구역마다 마지막에 정한 대응안의 것이다
		const Twin::FYardFlow& Yard = Factory.GetYardFlow();
		TSet<FString> Later;
		for (int32 I = Applied.Num() - 1; I >= 0; --I)
		{
			FDashEvent& E = S.Events.Add_GetRef(Applied[I]);
			bool bSplit = false;
			for (const FString& Hub : E.Hubs)
			{
				bSplit |= !Later.Contains(Hub) && Yard.IsReady() && Yard.HasPairSplit(Yard.HubIndex(TCHAR_TO_UTF8(*Hub)));
			}
			Later.Append(E.Hubs);
			E.Status = S.T < E.T ? TEXT("예정") : E.End < 0.0 || S.T < E.End ? TEXT("진행 중") : bSplit ? TEXT("대응 적용 중") : TEXT("종료");
		}
	}
	for (const FDashEvent& E : Applied)
	{
		S.Markers.Add({E.T, E.Kind == EDashEvent::DeliveryDelay ? Dash::RegionME() : Dash::Fault()});
	}
	// 사용 불가는 시뮬레이션이 막아 둔 칸으로 본다
	for (FDashZone& Zone : S.Zones)
	{
		Zone.bClosed = false;
		Zone.Closed = 0;
	}
	{
		const Twin::FYardFlow& Yard = Factory.GetYardFlow();
		for (int32 I = 0; Yard.IsReady() && Yard.NumClosed() > 0 && I < SlotZone.Num(); ++I)
		{
			if (Yard.IsClosed(I))
			{
				S.Zones[SlotZone[I]].bClosed = true;
				++S.Zones[SlotZone[I]].Closed;
			}
		}
		// 막힌 칸만 빗금 칠하게 그 칸들을 감싼다 (막힌 칸 수가 바뀔 때만)
		for (int32 Z = 0; Z < S.Zones.Num(); ++Z)
		{
			FDashZone& Zone = S.Zones[Z];
			if (Zone.Closed == Zone.ClosedHullOf)
			{
				continue;
			}
			Zone.ClosedHullOf = Zone.Closed;
			TArray<FVector2f> Points;
			for (int32 I = 0; Zone.Closed > 0 && I < SlotZone.Num() && I < S.SlotPos.Num(); ++I)
			{
				if (SlotZone[I] == Z && Yard.IsClosed(I))
				{
					Points.Add(S.SlotPos[I]);
				}
			}
			Zone.ClosedHull = Hull(Points);
			FVector2f Mid = FVector2f::ZeroVector;
			for (const FVector2f& P : Points)
			{
				Mid += P;
			}
			Mid /= FMath::Max(Points.Num(), 1);
			for (FVector2f& P : Zone.ClosedHull)
			{
				P += (P - Mid).GetSafeNormal() * 3.0f;
			}
		}
	}

	const Twin::FSailingPlan& Sailing = Factory.GetSailingPlan();
	S.TimelineStart = Factory.StartTime;
	S.TimelineEnd = FMath::Max(Sailing.IsEmpty() ? S.TimelineStart + 48.0 * 3600.0 : Sailing.End() + 2.0 * 3600.0, S.T + 600.0);

	// 운반선 적재 대수. 운항 계획의 적재 대수가 없으면 대수만 보인다
	const Twin::FYardFlow& Flow = Factory.GetYardFlow();
	for (FDashShip& Ship : S.Ships)
	{
		const int32 Index = Flow.IsReady() ? Flow.LoadShipIndex(TCHAR_TO_UTF8(*Ship.Id)) : -1;
		Ship.Aboard = Index >= 0 ? Flow.NumAboardShip(Index, S.T) : 0;
		const int32 Plan = Sailing.Find(TCHAR_TO_UTF8(*Ship.Id));
		Ship.Capacity = Plan >= 0 ? Sailing.Ships()[static_cast<size_t>(Plan)].Capacity : 0;
		Ship.Departure = Plan >= 0 ? Sailing.Ships()[static_cast<size_t>(Plan)].Departure : -1.0;
		Ship.Left = 0;
		if (Plan >= 0 && Ship.Departure <= S.T)
		{
			int32 Queued = 0, Loaded = 0;
			double Last = 0.0;
			Factory.ShipProgress(Plan, Queued, Loaded, Last);
			Ship.Left = Queued - Loaded;
		}
	}

	ReadRobots(Factory);
	ReadVehicle(Factory, Pawn);
	ReadMoves(Factory);
	ReadView(Factory);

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

	// 3D 꼬리표: 운반선, 보고 있는 구역, 사용 불가 구역
	S.Tags.Reset();
	for (const FDashShip& Ship : S.Ships)
	{
		FDashTag& Tag = S.Tags.AddDefaulted_GetRef();
		Tag.World = Ship.Pos;
		Tag.Text = Ship.Capacity > 0 ? FString::Printf(TEXT("%s · %s / %s"), *Ship.Id, *Dash::Num(Ship.Aboard), *Dash::Num(Ship.Capacity))
			: FString::Printf(TEXT("%s · %s"), *Ship.Id, *Dash::Num(Ship.Aboard));
	}
	if (S.Zones.IsValidIndex(S.FocusZone) && !S.Zones[S.FocusZone].bClosed)
	{
		const FDashZone& Zone = S.Zones[S.FocusZone];
		FDashTag& Tag = S.Tags.AddDefaulted_GetRef();
		Tag.World = FVector(Zone.Center.X, Zone.Center.Y, Zone.Z + 6.0);
		const bool bMoving = S.Robots.ContainsByPredicate([&S](const FDashRobot& R) { return R.Zone == S.FocusZone && R.Job.StartsWith(TEXT("재배치")); });
		Tag.Text = FString::Printf(TEXT("%s · %d%%%s"), *Zone.Id, FMath::RoundToInt32(100.0 * Zone.Parked / FMath::Max(Zone.Slots, 1)), bMoving ? TEXT(" · 재배치 중") : TEXT(""));
	}
	for (const FDashZone& Zone : S.Zones)
	{
		if (Zone.bClosed)
		{
			FDashTag& Tag = S.Tags.AddDefaulted_GetRef();
			Tag.World = FVector(Zone.Center.X, Zone.Center.Y, Zone.Z + 6.0);
			Tag.Text = Zone.Id + TEXT(" 사용 불가");
			Tag.bAlert = true;
		}
	}
}

void FDashModel::ReadRobots(const ATwinFactory& Factory)
{
	FDashSnapshot& S = Snap;
	const Twin::FYardFlow& Flow = Factory.GetYardFlow();
	const Twin::FVehicleLog& Log = Factory.GetVehicleLog();
	S.Robots.Reset();
	if (!Flow.IsReady())
	{
		return;
	}
	const auto SlotId = [&Log](int Slot) { return Slot >= 0 && Slot < static_cast<int>(Log.Slots().size()) ? Log.Slots()[static_cast<size_t>(Slot)].Id : std::string(); };
	const double LastT = RobotsRead;
	RobotsRead = S.T;
	std::vector<std::pair<double, double>> Spans;
	for (int32 P = 0; P < Flow.NumPairs(); ++P)
	{
		FDashRobot& R = S.Robots.AddDefaulted_GetRef();
		R.Id = TEXT("AMR-") + Dash::Utf8(Flow.PairName(P));
		R.Hub = Dash::Utf8(Flow.PairHubId(P));
		Twin::FPairWork Work;
		Flow.PairWork(P, S.T, Work);
		R.Pos = V2(Work.X, Work.Y);
		if (Work.Kind != Twin::EPairWork::Idle)
		{
			const int Target = Work.Phase == 0 && Work.From >= 0 ? Work.From : Work.Slot;
			R.Slot = Target >= 0 && Target < SlotZone.Num() ? Target : INDEX_NONE;
			R.Zone = R.Slot != INDEX_NONE ? SlotZone[R.Slot] : INDEX_NONE;
		}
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
				R.Place = Work.Kind == Twin::EPairWork::Load ? FString(TEXT("선적 도로")) : Target >= 0 ? ColumnOf(SlotId(Target)) : R.Hub + TEXT(" 대기소");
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
		if (Flow.IsPairDown(P, S.T) && Work.Kind == Twin::EPairWork::Idle)
		{
			R.State = EDashRobot::Fault;                    // 맡은 일을 마친 뒤로 고장
			R.Place = R.Hub + TEXT(" 대기소");
			R.Job = TEXT("고장");
			if (!FaultSince.Contains(R.Id))
			{
				// 고장이 시작된 때나, 그 뒤 하던 일을 마친 때
				double Begin = S.T;
				for (const FDashEvent& E : Applied)
				{
					Begin = E.Kind == EDashEvent::AmrFault && E.T <= S.T ? E.T : Begin;
				}
				FaultSince.Add(R.Id, LastT >= 0.0 && LastT <= S.T ? FMath::Max(Begin, LastT) : Begin);
			}
			R.Since = FaultSince[R.Id];
		}
		else
		{
			FaultSince.Remove(R.Id);
		}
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
	TArray<FDashHistory> History = MoveTemp(V.History);
	V = FDashVehicle();
	const Twin::FVehicleLog& Log = Factory.GetVehicleLog();
	// 지도 확대 화면에서 고른 칸이 있으면 그 칸의 차, 없으면 카메라가 따라가는 차
	int32 Index = -1;
	if (ViewZone != INDEX_NONE && ViewSlot >= 0 && ViewSlot < static_cast<int32>(Log.Slots().size()))
	{
		Index = Log.Slots()[static_cast<size_t>(ViewSlot)].Vehicle;
		if (Index < 0)
		{
			// 오는 중인 차
			for (const Twin::FYardTarget& Target : Factory.GetYardFrame().Targets)
			{
				if (Target.Slot == ViewSlot)
				{
					const Twin::FVehicleRecord* Coming = Factory.GetRecord(Target.Sequence);
					Index = Coming ? static_cast<int32>(Coming - Log.Vehicles().data()) : -1;
					break;
				}
			}
		}
	}
	const bool bPicked = ViewZone != INDEX_NONE && ViewSlot >= 0;        // 빈칸을 골랐으면 따라가던 차를 대신 보이지 않는다
	const Twin::FVehicleRecord* Record = Index >= 0 ? &Log.Vehicles()[static_cast<size_t>(Index)]
		: !bPicked && Pawn && Pawn->IsFollowing() ? Factory.GetRecord(Pawn->GetFollowSequence()) : nullptr;
	if (!Record)
	{
		HistoryVehicle = -1;
		return;
	}
	V.bValid = true;
	V.Vin = Dash::Utf8(Record->Vin);
	V.Model = Dash::Utf8(Record->Model);
	V.Factory = Dash::Utf8(Record->Factory);
	// 이력은 지도에서 고른 차만. 이벤트가 늘었을 때만 다시 찾는다
	if (Index >= 0)
	{
		const std::vector<Twin::FVehicleEvent>& Events = Log.Events();
		if (Index != HistoryVehicle || Events.size() != HistoryEvents)
		{
			History.Reset();
			for (const Twin::FVehicleEvent& E : Events)
			{
				if (E.Vehicle == Index)
				{
					History.Add({E.T, Dash::Utf8(Twin::ToString(E.Type)), Dash::Utf8(E.Place)});
				}
			}
			HistoryVehicle = Index;
			HistoryEvents = Events.size();
		}
		V.History = MoveTemp(History);
	}
	else
	{
		HistoryVehicle = -1;
	}
	V.Region = Dash::Utf8(Record->Region);
	const int Slot = Record->Slot >= 0 ? Record->Slot : Record->LastSlot;
	V.Slot = Slot >= 0 ? Dash::Utf8(Log.Slots()[static_cast<size_t>(Slot)].Id) : FString(TEXT("-"));
	V.SlotIndex = Record->Slot >= 0 ? Record->Slot : ViewZone != INDEX_NONE ? ViewSlot : INDEX_NONE;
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
	// 재배치로 옮겨 온 차
	const FDashMoveRow* Move = Snap.Moves.FindByPredicate([&V](const FDashMoveRow& M) { return M.State == EDashMove::Done && !M.From.IsEmpty() && M.Vin == V.Vin && M.To == V.Slot; });
	if (Move)
	{
		V.PrevSlot = Move->From;
		if (Record->State == Twin::EVehicleState::Parked)
		{
			V.Status = TEXT("재배치 완료 ") + Dash::TimeOfDay(Record->TParked);
		}
	}
}

void FDashModel::ReadMoves(const ATwinFactory& Factory)
{
	const Twin::FVehicleLog& Log = Factory.GetVehicleLog();
	for (FDashMoveRow& M : Snap.Moves)
	{
		if (M.Vehicle < 0)
		{
			M.Vehicle = Log.FindVehicle(TCHAR_TO_UTF8(*M.Vin));
			M.FromSlot = M.From.IsEmpty() ? -1 : Log.FindSlot(TCHAR_TO_UTF8(*M.From));
			M.ToSlot = Log.FindSlot(TCHAR_TO_UTF8(*M.To));
			M.FromZone = SlotZone.IsValidIndex(M.FromSlot) ? SlotZone[M.FromSlot] : INDEX_NONE;
			M.ToZone = SlotZone.IsValidIndex(M.ToSlot) ? SlotZone[M.ToSlot] : INDEX_NONE;
			if (M.Vehicle >= 0)
			{
				M.Region = RegionIndex(Log.Vehicles()[static_cast<size_t>(M.Vehicle)].Region);
			}
		}
		if (M.Vehicle < 0 || M.State == EDashMove::Done)
		{
			continue;
		}
		const Twin::FVehicleRecord& R = Log.Vehicles()[static_cast<size_t>(M.Vehicle)];
		if (M.ToSlot >= 0 && (R.Slot == M.ToSlot || (R.Slot < 0 && R.LastSlot == M.ToSlot)))
		{
			M.State = EDashMove::Done;
		}
		else if (R.Slot >= 0)
		{
			M.State = R.Slot == M.FromSlot ? EDashMove::Waiting : EDashMove::Skipped;
		}
		else if (R.State == Twin::EVehicleState::InTransit)
		{
			M.State = EDashMove::Moving;
		}
		else
		{
			M.State = R.State == Twin::EVehicleState::Loading || R.State == Twin::EVehicleState::Loaded ? EDashMove::Skipped : EDashMove::Waiting;
		}
	}
}

void FDashModel::ReadView(const ATwinFactory& Factory)
{
	FDashSnapshot& S = Snap;
	FDashZoneView& View = S.View;
	View = FDashZoneView();
	if (!S.Zones.IsValidIndex(ViewZone))
	{
		return;
	}
	View.Zone = ViewZone;
	const Twin::FVehicleLog& Log = Factory.GetVehicleLog();
	const std::vector<Twin::FVehicleRecord>& Vehicles = Log.Vehicles();
	const auto Fill = [&View](FDashCell& Cell, const Twin::FVehicleRecord& R)
	{
		Cell.Vin = Dash::Utf8(R.Vin);
		Cell.Model = Dash::Utf8(R.Model);
		Cell.Ship = Dash::Utf8(R.Ship.empty() ? R.PlanShip : R.Ship);
		Cell.Region = RegionIndex(R.Region);
		if (Cell.Region != INDEX_NONE)
		{
			++View.Region[Cell.Region];
		}
	};
	bool bFirst = true;
	for (const FDashBand& Band : S.ZoneBands[ViewZone])
	{
		for (const FDashColumn& Column : Band.Columns)
		{
			View.FirstColumn = bFirst ? Column.Number : FMath::Min(View.FirstColumn, Column.Number);
			View.LastColumn = bFirst ? Column.Number : FMath::Max(View.LastColumn, Column.Number);
			bFirst = false;
			for (const int32 Slot : Column.Slots)
			{
				++View.Slots;
				const int Vehicle = Log.Slots()[static_cast<size_t>(Slot)].Vehicle;
				if (Vehicle >= 0)
				{
					FDashCell& Cell = View.Cells.Add(Slot);
					Cell.State = EDashCell::Parked;
					Fill(Cell, Vehicles[static_cast<size_t>(Vehicle)]);
					++View.Parked;
				}
			}
		}
	}
	for (const FDashMoveRow& M : S.Moves)
	{
		FDashCell* Cell = M.State == EDashMove::Done ? View.Cells.Find(M.ToSlot) : nullptr;
		if (Cell && Log.Slots()[static_cast<size_t>(M.ToSlot)].Vehicle == M.Vehicle)
		{
			Cell->bRelocated = true;
		}
	}
	for (const Twin::FYardTarget& Target : Factory.GetYardFrame().Targets)
	{
		if (Target.Slot < 0 || Target.Slot >= SlotZone.Num() || SlotZone[Target.Slot] != ViewZone || View.Cells.Contains(Target.Slot))
		{
			continue;
		}
		const Twin::FVehicleRecord* Record = Factory.GetRecord(Target.Sequence);
		FDashCell& Cell = View.Cells.Add(Target.Slot);
		Cell.State = EDashCell::Incoming;
		if (Record)
		{
			Fill(Cell, *Record);
		}
		Cell.bDelayed = Factory.IsDelayed(Target.Sequence);
		View.Delayed += Cell.bDelayed ? 1 : 0;
		++View.Incoming;
	}
	View.Empty = View.Slots - View.Parked - View.Incoming;
	for (int32 I = 0; I < S.Robots.Num(); ++I)
	{
		if (S.Robots[I].Zone == ViewZone)
		{
			View.Robots.Add(I);
		}
	}
}
