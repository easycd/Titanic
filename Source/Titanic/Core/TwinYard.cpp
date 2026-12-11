#include "TwinYard.h"

#include "TwinMath.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <limits>

namespace Twin
{
namespace
{
const double Pi = 3.14159265358979323846;
const double Never = std::numeric_limits<double>::infinity();

double Mod(double A, double B)
{
	const double R = std::fmod(A, B);
	return R < 0.0 ? R + B : R;
}

long long Mod(long long A, long long B)
{
	const long long R = A % B;
	return R < 0 ? R + B : R;
}

long long FloorDiv(long long A, long long B)
{
	return (A - Mod(A, B)) / B;
}

double WrapDeg(double A)
{
	A = std::fmod(A + 180.0, 360.0);
	return (A < 0.0 ? A + 360.0 : A) - 180.0;
}

// 멈춘 채 출발해 Dist 를 가서 멈춘다. 걸리는 시간.
double TravelTime(double Dist, double V, double A)
{
	if (Dist <= 0.0)
	{
		return 0.0;
	}
	return Dist >= V * V / A ? Dist / V + V / A : 2.0 * std::sqrt(Dist / A);
}

// 같은 운동에서 T 초 뒤까지 간 거리
double Travelled(double T, double Dist, double V, double A)
{
	if (T <= 0.0 || Dist <= 0.0)
	{
		return 0.0;
	}
	const double Total = TravelTime(Dist, V, A);
	if (T >= Total)
	{
		return Dist;
	}
	const double Ta = Dist >= V * V / A ? V / A : std::sqrt(Dist / A);
	if (T < Ta)
	{
		return 0.5 * A * T * T;
	}
	if (T < Total - Ta)
	{
		return 0.5 * A * Ta * Ta + A * Ta * (T - Ta);
	}
	const double R = Total - T;
	return Dist - 0.5 * A * R * R;
}

// 같은 운동에서 D 만큼 가는 데 걸리는 시간 (감속 구간에 들기 전까지만 맞다)
double TimeToReach(double D, double V, double A)
{
	const double Da = 0.5 * V * V / A;
	return D <= Da ? std::sqrt(2.0 * std::max(D, 0.0) / A) : V / A + (D - Da) / V;
}

bool Overlap(const FYardRect& A, const FYardRect& B)
{
	if (A.Z > -1e8 && B.Z > -1e8 && std::fabs(A.Z - B.Z) > 1.8)
	{
		return false;                                       // 다른 층
	}
	const double DX = B.X - A.X, DY = B.Y - A.Y;
	const double RA = A.HalfL + A.HalfW, RB = B.HalfL + B.HalfW;
	if (DX * DX + DY * DY > (RA + RB) * (RA + RB))
	{
		return false;
	}
	const double Axes[4][2] = {
		{std::cos(Radians(A.Yaw)), std::sin(Radians(A.Yaw))}, {-std::sin(Radians(A.Yaw)), std::cos(Radians(A.Yaw))},
		{std::cos(Radians(B.Yaw)), std::sin(Radians(B.Yaw))}, {-std::sin(Radians(B.Yaw)), std::cos(Radians(B.Yaw))}};
	for (int I = 0; I < 4; ++I)
	{
		const double* N = Axes[I];
		const double Reach = A.HalfL * std::fabs(N[0] * Axes[0][0] + N[1] * Axes[0][1]) + A.HalfW * std::fabs(N[0] * Axes[1][0] + N[1] * Axes[1][1])
			+ B.HalfL * std::fabs(N[0] * Axes[2][0] + N[1] * Axes[2][1]) + B.HalfW * std::fabs(N[0] * Axes[3][0] + N[1] * Axes[3][1]);
		if (std::fabs(DX * N[0] + DY * N[1]) > Reach)
		{
			return false;
		}
	}
	return true;
}

void ReadPairs(const JValue& List, std::vector<double>& Out)
{
	Out.clear();
	for (size_t I = 0; I < List.Size(); ++I)
	{
		Out.push_back(List[I][static_cast<size_t>(0)].AsNum());
		Out.push_back(List[I][static_cast<size_t>(1)].AsNum());
	}
}
}

// ---------------------------------------------------------------- 길과 바닥

void FRoadPath::Set(const JValue& Points)
{
	P.clear();
	double S = 0.0;
	for (size_t I = 0; I < Points.Size(); ++I)
	{
		const double X = Points[I][static_cast<size_t>(0)].AsNum(), Y = Points[I][static_cast<size_t>(1)].AsNum();
		if (I > 0)
		{
			S += std::hypot(X - P[P.size() - 4], Y - P[P.size() - 3]);
		}
		P.push_back(X);
		P.push_back(Y);
		P.push_back(Points[I][static_cast<size_t>(2)].AsNum());
		P.push_back(S);
	}
}

void FRoadPath::Point(double S, double& X, double& Y, double& Z) const
{
	const size_t N = P.size() / 4;
	S = std::min(std::max(S, 0.0), Length());
	size_t Lo = 0, Hi = N - 1;
	while (Hi - Lo > 1)
	{
		const size_t Mid = (Lo + Hi) / 2;
		(P[Mid * 4 + 3] <= S ? Lo : Hi) = Mid;
	}
	const double* A = &P[Lo * 4];
	const double* B = &P[Hi * 4];
	const double F = B[3] > A[3] ? (S - A[3]) / (B[3] - A[3]) : 0.0;
	X = A[0] + (B[0] - A[0]) * F;
	Y = A[1] + (B[1] - A[1]) * F;
	Z = A[2] + (B[2] - A[2]) * F;
}

void FRoadPath::At(double S, double& X, double& Y, double& Z, double& Yaw) const
{
	Yaw = 0.0;
	if (IsEmpty())
	{
		X = Y = Z = 0.0;
		return;
	}
	Point(S, X, Y, Z);
	// 방향은 앞뒤 2 m 를 잇는 선으로 잡는다. 꺾인 점에서 차가 한 번에 돌지 않는다.
	double X0, Y0, Z0, X1, Y1, Z1;
	Point(S - 2.0, X0, Y0, Z0);
	Point(S + 2.0, X1, Y1, Z1);
	Yaw = std::atan2(Y1 - Y0, X1 - X0) * 180.0 / Pi;
}

double FRoadPath::Nearest(double X, double Y) const
{
	double Best = Never, At = 0.0;
	for (size_t I = 0; I + 1 < P.size() / 4; ++I)
	{
		const double* A = &P[I * 4];
		const double* B = &P[I * 4 + 4];
		const double DX = B[0] - A[0], DY = B[1] - A[1];
		const double L2 = std::max(DX * DX + DY * DY, 1e-12);
		const double F = std::min(std::max(((X - A[0]) * DX + (Y - A[1]) * DY) / L2, 0.0), 1.0);
		const double D = std::hypot(A[0] + DX * F - X, A[1] + DY * F - Y);
		if (D < Best)
		{
			Best = D;
			At = A[3] + (B[3] - A[3]) * F;
		}
	}
	return At;
}

bool FYardGround::Load(const JValue& Root)
{
	Grids.clear();
	Paths.clear();
	for (const std::pair<std::string, JValue>& Pair : Root["paths"].Obj)
	{
		Paths.emplace_back(Pair.first, FRoadPath());
		Paths.back().second.Set(Pair.second);
	}
	const JValue& JGrids = Root["grids"];
	for (size_t I = 0; I < JGrids.Size(); ++I)
	{
		const JValue& J = JGrids[I];
		FGrid G;
		G.X0 = J["x0"].AsNum();
		G.Y0 = J["y0"].AsNum();
		G.Step = J["step"].AsNum(1.0);
		G.NX = J["nx"].AsInt();
		G.NY = J["ny"].AsInt();
		const JValue& Z = J["z"];
		if (G.NX < 2 || G.NY < 2 || Z.Size() != static_cast<size_t>(G.NX) * static_cast<size_t>(G.NY))
		{
			return false;
		}
		G.Z.reserve(Z.Size());
		for (size_t K = 0; K < Z.Size(); ++K)
		{
			G.Z.push_back(static_cast<float>(Z[K].AsNum()));
		}
		Grids.push_back(std::move(G));
	}
	return !Paths.empty() && !Grids.empty();
}

double FYardGround::Height(double X, double Y) const
{
	for (const FGrid& G : Grids)
	{
		const double U = (X - G.X0) / G.Step, V = (Y - G.Y0) / G.Step;
		if (U < 0.0 || V < 0.0 || U > G.NX - 1 || V > G.NY - 1)
		{
			continue;
		}
		const int I = std::min(static_cast<int>(U), G.NX - 2), J = std::min(static_cast<int>(V), G.NY - 2);
		const double FU = U - I, FV = V - J;
		const float* Row0 = &G.Z[static_cast<size_t>(J) * G.NX + I];
		const float* Row1 = Row0 + G.NX;
		return (Row0[0] * (1.0 - FU) + Row0[1] * FU) * (1.0 - FV) + (Row1[0] * (1.0 - FU) + Row1[1] * FU) * FV;
	}
	return 0.0;
}

const FRoadPath& FYardGround::Path(const std::string& Name) const
{
	for (const std::pair<std::string, FRoadPath>& Pair : Paths)
	{
		if (Pair.first == Name)
		{
			return Pair.second;
		}
	}
	return None;
}

// ---------------------------------------------------------------- 걷기

double FYardFlow::FWalk::Length() const
{
	double L = 0.0;
	for (size_t I = 2; I + 1 < P.size(); I += 2)
	{
		L += std::hypot(P[I] - P[I - 2], P[I + 1] - P[I - 1]);
	}
	return L;
}

void FYardFlow::FWalk::At(double T, FYardDriverState& Out) const
{
	const double Total = Length();
	const double D = std::min(std::max((T - T0) * Speed, 0.0), Total);
	Out.bVisible = true;
	Out.bWalking = D > 0.0 && D < Total;
	Out.Stride = D;
	double Run = 0.0;
	for (size_t I = 2; I + 1 < P.size(); I += 2)
	{
		const double L = std::hypot(P[I] - P[I - 2], P[I + 1] - P[I - 1]);
		if (D <= Run + L || I + 3 >= P.size())
		{
			const double F = L > 1e-9 ? std::min((D - Run) / L, 1.0) : 0.0;
			Out.X = P[I - 2] + (P[I] - P[I - 2]) * F;
			Out.Y = P[I - 1] + (P[I + 1] - P[I - 1]) * F;
			Out.Yaw = std::atan2(P[I + 1] - P[I - 1], P[I] - P[I - 2]) * 180.0 / Pi;
			return;
		}
		Run += L;
	}
}

// ---------------------------------------------------------------- 준비

bool FYardFlow::Load(const JValue& Yard, const JValue& GroundJson, const std::vector<FYardSlot>& YardSlots, double Takt, std::string& Error)
{
	bReady = false;
	SlotList = &YardSlots;
	TaktSec = Takt;
	const JValue& F = Yard["flow"];
	if (!F.IsObject())
	{
		Error = "layout.json 의 yard 에 flow 가 없다";
		return false;
	}
	if (!Ground.Load(GroundJson))
	{
		Error = "yard_ground.json 을 읽지 못했다";
		return false;
	}
	Pitch = Yard["slot"]["pitch"].AsNum(5.6);
	Lane = F["lane"].AsNum(1.75);
	for (int I = 0; I < 3; ++I)
	{
		Door[I] = F["door"][static_cast<size_t>(I)].AsNum();
	}
	const auto ReadPoses = [](const JValue& List, std::vector<FVec3>& Out)
	{
		Out.clear();
		for (size_t I = 0; I < List.Size(); ++I)
		{
			FVec3 V;
			V.X = List[I][static_cast<size_t>(0)].AsNum();
			V.Y = List[I][static_cast<size_t>(1)].AsNum();
			V.Z = List[I][static_cast<size_t>(2)].AsNum();
			Out.push_back(V);
		}
	};
	ReadPoses(F["bays"], Bays);
	ReadPoses(F["homes"], Homes);
	Drive.clear();
	for (size_t I = 0; I < Bays.size(); ++I)
	{
		Drive.push_back(Ground.Path("drive" + std::to_string(I)));
		if (Drive.back().IsEmpty())
		{
			Error = "yard_ground.json 에 인계 자리로 가는 길이 없다";
			return false;
		}
	}
	ShuttlePath = Ground.Path("shuttle");
	if (Bays.empty() || Homes.empty() || ShuttlePath.IsEmpty())
	{
		Error = "인계 자리, 로봇 대기 자리, 셔틀 길 가운데 빠진 것이 있다";
		return false;
	}
	ServiceX = F["service_x"].AsNum();
	CorridorSouth = F["corridor"][static_cast<size_t>(0)].AsNum();
	CorridorNorth = F["corridor"][static_cast<size_t>(1)].AsNum();

	const JValue& D = F["drive_rule"];
	DriveSpeed = D["speed"].AsNum(8.33);
	DriveAccel = D["accel"].AsNum(1.2);
	BoardTime = D["board"].AsNum(6.0);
	const JValue& R = F["robot"];
	AxleHalf = R["axle"].AsNum(1.6225);
	RobotSpeed = R["speed"].AsNum(2.5);
	RobotEmpty = R["speed_empty"].AsNum(3.0);
	RobotSlot = R["speed_slot"].AsNum(1.2);
	RobotUnder = R["speed_under"].AsNum(1.0);
	TurnTime = R["turn"].AsNum(5.0);
	TurnEmpty = R["turn_empty"].AsNum(3.0);
	GripTime = R["grip"].AsNum(3.0);
	LiftTime = R["lift"].AsNum(2.0);
	LiftHeight = R["lift_height"].AsNum(0.06);
	for (int I = 0; I < 2; ++I)
	{
		ClearLoaded[I] = R["clear_loaded"][static_cast<size_t>(I)].AsNum(ClearLoaded[I]);
		ClearEmpty[I] = R["clear_empty"][static_cast<size_t>(I)].AsNum(ClearEmpty[I]);
	}

	const JValue& S = F["shuttle"];
	ShuttleCount = S["count"].AsInt(3);
	Seats = std::max(S["seats"].AsInt(6), 1);
	ShuttleSpeed = S["speed"].AsNum(8.33);
	ShuttleAccel = S["accel"].AsNum(1.0);
	ShuttleDwell = S["dwell"].AsNum(12.0);
	FactoryStop = S["factory_stop"].AsNum();
	MergeAt = S["merge"].AsNum(FactoryStop);
	YardSide[0] = S["yard_side"][static_cast<size_t>(0)].AsNum(1.0);
	YardSide[1] = S["yard_side"][static_cast<size_t>(1)].AsNum(0.0);
	{
		double X, Y, Z, Yaw;
		ShuttlePath.At(MergeAt, X, Y, Z, Yaw);
		CarToMerge = Drive[0].Nearest(X, Y);
	}

	const JValue& W = F["drivers"];
	DriverCount = W["count"].AsInt(24);
	WalkSpeed = W["walk"].AsNum(1.4);
	WalkX = W["walk_x"].AsNum();
	for (int I = 0; I < 2; ++I)
	{
		Alight[I] = W["alight"][static_cast<size_t>(I)].AsNum();
		BoardAt[I] = W["board"][static_cast<size_t>(I)].AsNum();
		Ride[I] = W["ride"][static_cast<size_t>(I)].AsNum();
	}
	ReadPairs(W["standby"], Standby);
	ReadPairs(W["wait"], Wait);
	ReadPairs(W["home_walk"], HomeWalk);
	AisleOut = W["aisle"][static_cast<size_t>(0)].AsNum();
	AisleIn = W["aisle"][static_cast<size_t>(1)].AsNum();
	if (Standby.size() < static_cast<size_t>(DriverCount) * 2 || Wait.size() < static_cast<size_t>(Seats) * 2 || HomeWalk.size() < 2 || DriverCount < 1 || ShuttleCount < 1)
	{
		Error = "운전 작업자와 셔틀 자리가 모자란다";
		return false;
	}

	// 열마다 칸을 남쪽부터 줄 세우고, 어느 통로에서 들어갈지 정한다
	Columns.clear();
	Access.assign(YardSlots.size(), FAccess());
	std::map<std::string, int> ColumnOf;
	for (size_t I = 0; I < YardSlots.size(); ++I)
	{
		const FYardSlot& Slot = YardSlots[I];
		if (!Slot.bSim)
		{
			continue;
		}
		if (std::fabs(WrapDeg(Slot.Yaw - 90.0)) > 1.0)
		{
			Error = "EV 공장용 칸이 남북 방향이 아니다 (로봇 동선은 그 방향만 다룬다)";
			return false;
		}
		const std::string Key = Slot.Zone + "/" + std::to_string(Slot.Band) + "/" + std::to_string(Slot.Column);
		const std::map<std::string, int>::iterator Found = ColumnOf.find(Key);
		int C = Found == ColumnOf.end() ? -1 : Found->second;
		if (C < 0)
		{
			C = static_cast<int>(Columns.size());
			ColumnOf[Key] = C;
			Columns.emplace_back();
		}
		Columns[static_cast<size_t>(C)].Rows.push_back(static_cast<int>(I));
		Access[I].Column = C;
	}
	const JValue& JBands = F["bands"];
	const double BayY = Bays[Bays.size() / 2].Y;
	struct FOrderKey
	{
		double X, Aisle;
		int Depth, Slot;
	};
	std::vector<FOrderKey> Keys;
	for (FColumn& Col : Columns)
	{
		std::sort(Col.Rows.begin(), Col.Rows.end(), [&YardSlots](int A, int B) { return YardSlots[static_cast<size_t>(A)].Y < YardSlots[static_cast<size_t>(B)].Y; });
		const FYardSlot& First = YardSlots[static_cast<size_t>(Col.Rows.front())];
		const FYardSlot& Last = YardSlots[static_cast<size_t>(Col.Rows.back())];
		for (size_t B = 0; B < JBands.Size(); ++B)
		{
			const JValue& J = JBands[B];
			if (J["zone"].AsStr() != First.Zone || J["band"].AsInt() != First.Band)
			{
				continue;
			}
			Col.bSouth = !J["south"].IsNull() && std::fabs(First.Y - Pitch / 2 - J["y0"].AsNum()) < 0.3;
			Col.bNorth = !J["north"].IsNull() && std::fabs(Last.Y + Pitch / 2 - J["y1"].AsNum()) < 0.3;
			Col.SouthAisle = J["south"].AsNum();
			Col.NorthAisle = J["north"].AsNum();
		}
		const int N = static_cast<int>(Col.Rows.size());
		for (int I = 0; I < N; ++I)
		{
			FAccess& A = Access[static_cast<size_t>(Col.Rows[static_cast<size_t>(I)])];
			A.Index = I;
			if (!Col.bSouth && !Col.bNorth)
			{
				A.Column = -1;                              // 통로가 닿지 않는 열은 쓰지 않는다
				continue;
			}
			A.bFromNorth = Col.bNorth && (!Col.bSouth || I >= N / 2);
			// 안쪽 칸부터 채워야 뒤차가 앞차에 막히지 않는다
			const int Depth = A.bFromNorth ? I - (Col.bSouth ? N / 2 : 0) : (Col.bNorth ? N / 2 : N) - 1 - I;
			Keys.push_back({First.X, std::fabs((A.bFromNorth ? Col.NorthAisle : Col.SouthAisle) - BayY), Depth, Col.Rows[static_cast<size_t>(I)]});
		}
	}
	std::sort(Keys.begin(), Keys.end(), [](const FOrderKey& A, const FOrderKey& B)
	{
		if (std::fabs(A.X - B.X) > 0.01)
		{
			return A.X < B.X;
		}
		if (std::fabs(A.Aisle - B.Aisle) > 0.01)
		{
			return A.Aisle < B.Aisle;
		}
		return A.Depth != B.Depth ? A.Depth < B.Depth : A.Slot < B.Slot;
	});
	Order.clear();
	for (const FOrderKey& K : Keys)
	{
		Order.push_back(K.Slot);
	}
	if (Order.empty())
	{
		Error = "로봇이 닿을 수 있는 EV 공장용 칸이 없다";
		return false;
	}

	// 선적: 배마다 로봇이 가고 오는 길과 주갑판의 줄. 없으면 선적 기능만 꺼진다
	LoadShips.clear();
	RegionOrder.clear();
	DefaultShip = 0;
	const JValue& JLoad = F["load"];
	for (size_t I = 0; I < JLoad["order"].Size(); ++I)
	{
		RegionOrder.push_back(JLoad["order"][I].AsStr());
	}
	for (size_t I = 0; I < JLoad["ships"].Size(); ++I)
	{
		const JValue& JS = JLoad["ships"][I];
		const JValue& JD = JS["deck"];
		FShip Ship;
		Ship.Id = JS["id"].AsStr();
		Ship.In = Ground.Path("load_" + Ship.Id + "_in");
		Ship.Out = Ground.Path("load_" + Ship.Id + "_out");
		if (Ship.In.IsEmpty() || Ship.Out.IsEmpty() || JD["levels"].Size() == 0)
		{
			continue;
		}
		double EndX = 0.0, EndY = 0.0;
		Ship.In.Get(Ship.In.Num() - 1, EndX, EndY, Ship.Z);
		Ship.X = JD["at"][static_cast<size_t>(0)].AsNum();
		Ship.Y = JD["at"][static_cast<size_t>(1)].AsNum();
		Ship.Yaw = JD["yaw"].AsNum();
		for (size_t K = 0; K < 2; ++K)
		{
			Ship.Fwd[K] = JD["fwd"][K].AsNum();
			Ship.Side[K] = JD["side"][K].AsNum();
		}
		Ship.Pitch = JD["pitch"].AsNum(Pitch);
		for (size_t L = 0; L < JD["levels"].Size(); ++L)
		{
			const JValue& JL = JD["levels"][L];
			FDeckLevel Level;
			Level.Deck = static_cast<int>(JL["deck"].AsNum());
			Level.Z = Ship.Z + JL["z"].AsNum();
			for (size_t K = 0; K < JL["route"].Size(); ++K)
			{
				const JValue& P = JL["route"][K];
				Level.Route.push_back({P[static_cast<size_t>(0)].AsNum(), P[static_cast<size_t>(1)].AsNum(), Ship.Z + P[static_cast<size_t>(2)].AsNum()});
			}
			for (size_t K = 0; K < JL["lanes"].Size(); ++K)
			{
				const JValue& P = JL["lanes"][K];
				FDeckLane Row;
				Row.Level = static_cast<int>(L);
				Row.V = P[static_cast<size_t>(0)].AsNum();
				Row.U0 = P[static_cast<size_t>(1)].AsNum();
				Row.Dir = P[static_cast<size_t>(2)].AsNum() < 0.0 ? -1 : 1;
				Row.First = P[static_cast<size_t>(3)].AsNum();
				Row.Count = static_cast<int>(P[static_cast<size_t>(4)].AsNum());
				Ship.Lanes.push_back(Row);
			}
			Ship.Levels.push_back(std::move(Level));
		}
		DefaultShip = Ship.Id == JLoad["ship"].AsStr() ? static_cast<int>(LoadShips.size()) : DefaultShip;
		LoadShips.push_back(std::move(Ship));
	}
	bReady = true;
	Reset();
	return true;
}

void FYardFlow::Reset()
{
	Jobs.clear();
	Trips.clear();
	FirstSequence = 0;
	Held.assign(SlotList ? SlotList->size() : 0, Free);
	PairJobs.assign(Homes.size(), std::vector<int>());
	DriverJobs.assign(static_cast<size_t>(std::max(DriverCount, 0)), std::vector<int>());
	ShuttleTrips.assign(static_cast<size_t>(std::max(ShuttleCount, 0)), std::vector<long long>());
	PairFree.assign(Homes.size(), -Never);
	BayFree.assign(Bays.size(), -Never);
	ShuttleReady.assign(static_cast<size_t>(std::max(ShuttleCount, 0)), -Never);
	DropTimes.clear();
	MaxSpan = 0.0;
	Late = 0;
	Releases = 0;
	Moves.clear();
	MoveEnd.clear();
	Stays.clear();
	StayIndex.clear();
	ColumnBusy.assign(Columns.size(), -Never);
	LiftTimes.clear();
	AboardTimes.clear();
	Aboard.clear();
	for (FShip& Ship : LoadShips)
	{
		Ship.Filled.assign(Ship.Lanes.size(), 0);
		Ship.LaneBusy.assign(Ship.Lanes.size(), -Never);
		Ship.LastExit = Ship.LastDrop = Ship.RankDrop = Ship.OpenAt = Ship.RouteBusy = -Never;
		Ship.Rank = -(1 << 30);
	}
	Voyages = 0;
	Queue.clear();
	LoadClock = LastAboard = -Never;
	Waiting.assign(Columns.size(), 0);
	MoveSpan = ParkTime = 0.0;
	Loads = Rehandles = OutOfOrder = ParkCount = 0;
	if (DeckKeep >= 0)
	{
		Prefill(DeckKeep, 0.0);
	}
}

// ---------------------------------------------------------------- 칸 고르기

bool FYardFlow::Reach(int Slot, bool bFromNorth) const
{
	const FAccess& A = Access[static_cast<size_t>(Slot)];
	if (A.Column < 0)
	{
		return false;
	}
	const FColumn& Col = Columns[static_cast<size_t>(A.Column)];
	if (bFromNorth ? !Col.bNorth : !Col.bSouth)
	{
		return false;
	}
	const int N = static_cast<int>(Col.Rows.size());
	for (int I = bFromNorth ? A.Index + 1 : 0; I < (bFromNorth ? N : A.Index); ++I)
	{
		if (Held[static_cast<size_t>(Col.Rows[static_cast<size_t>(I)])] != Free)
		{
			return false;
		}
	}
	return true;
}

bool FYardFlow::CanPark(int Slot) const
{
	if (!bReady || Slot < 0 || Slot >= static_cast<int>(Held.size()) || Held[static_cast<size_t>(Slot)] != Free)
	{
		return false;
	}
	return Reach(Slot, true) || Reach(Slot, false);
}

int FYardFlow::DefaultSlot() const
{
	int Other = -1;
	for (const int Slot : Order)
	{
		if (CanPark(Slot))
		{
			// 선적하는 동안에는 실을 차가 남은 열 앞을 막지 않는다
			if (Queue.empty() || Waiting[static_cast<size_t>(Access[static_cast<size_t>(Slot)].Column)] == 0)
			{
				return Slot;
			}
			Other = Other < 0 ? Slot : Other;
		}
	}
	return Other;
}

long long FYardFlow::Holder(int Slot) const
{
	return Slot >= 0 && Slot < static_cast<int>(Held.size()) ? Held[static_cast<size_t>(Slot)] : Free;
}

void FYardFlow::Release(int Slot)
{
	if (Slot < 0 || Slot >= static_cast<int>(Held.size()) || Held[static_cast<size_t>(Slot)] == Free)
	{
		return;
	}
	const std::map<long long, int>::const_iterator Stay = StayIndex.find(Held[static_cast<size_t>(Slot)]);
	if (Stay != StayIndex.end() && Stays[static_cast<size_t>(Stay->second)].Slot == Slot)
	{
		Stays[static_cast<size_t>(Stay->second)].TOut = -Never;    // 처음부터 없던 것으로 친다
	}
	Held[static_cast<size_t>(Slot)] = Free;
	++Releases;
}

const FYardFlow::FJob* FYardFlow::JobOf(long long Sequence) const
{
	const long long I = Sequence - FirstSequence;
	return I >= 0 && I < static_cast<long long>(Jobs.size()) ? &Jobs[static_cast<size_t>(I)] : nullptr;
}

// ---------------------------------------------------------------- 일정 짜기

bool FYardFlow::Dispatch(const FParkingRequest& Request, double TOff, IParkingPlanner* Planner, std::vector<FYardEvent>& Events)
{
	if (!bReady || (!Jobs.empty() && Request.Sequence != Jobs.back().Sequence + 1))
	{
		return false;
	}
	if (Jobs.empty())
	{
		FirstSequence = Request.Sequence;
	}
	FJob Job;
	Job.Sequence = Request.Sequence;
	Job.Bay = static_cast<int>(Mod(Request.Sequence, static_cast<long long>(Bays.size())));
	Job.Driver = static_cast<int>(Mod(Request.Sequence, static_cast<long long>(DriverCount)));
	Job.Trip = FloorDiv(Request.Sequence, static_cast<long long>(Seats));
	Job.TOff = TOff;
	Job.TDepart = TOff + BoardTime;
	Job.TArrive = Job.TDepart + TravelTime(Drive[static_cast<size_t>(Job.Bay)].Length(), DriveSpeed, DriveAccel);
	if (Job.TArrive < BayFree[static_cast<size_t>(Job.Bay)])
	{
		++Late;                                             // 앞차가 아직 인계 자리에 있다
	}

	FParkingRequest Ask = Request;
	Ask.TArrive = Job.TArrive;
	int Slot = Planner ? Planner->ChooseSlot(Ask, *this) : -1;
	if (!CanPark(Slot))
	{
		Slot = DefaultSlot();
	}
	Job.Slot = Slot;

	const FVec3& Bay = Bays[static_cast<size_t>(Job.Bay)];
	const size_t Spot = static_cast<size_t>(Job.Driver);
	Job.ToCar.P = {Standby[Spot * 2], Standby[Spot * 2 + 1], Standby[Spot * 2], AisleOut, BoardAt[0], AisleOut, BoardAt[0], BoardAt[1]};
	Job.ToCar.Speed = WalkSpeed;
	Job.ToCar.T0 = TOff + 1.0 - Job.ToCar.Length() / WalkSpeed;
	const size_t Seat = static_cast<size_t>(Mod(Request.Sequence, static_cast<long long>(Seats)));
	const double AX = Bay.X + Alight[0], AY = Bay.Y + Alight[1];
	Job.ToWait.P = {AX, AY, WalkX, AY + 0.5, WalkX, Wait[Seat * 2 + 1], Wait[Seat * 2], Wait[Seat * 2 + 1]};
	Job.ToWait.Speed = WalkSpeed;
	Job.ToWait.T0 = Job.TArrive + 3.0;

	if (Slot >= 0)
	{
		Held[static_cast<size_t>(Slot)] = Job.Sequence;
		PlanRobot(Job);
	}
	else
	{
		++Late;                                             // 세울 칸이 없다. 인계 자리에서 치운 것으로 본다
		Job.TLift = Job.TDrop = Job.TStart = Job.TFree = Job.TArrive + 30.0;
	}
	BayFree[static_cast<size_t>(Job.Bay)] = Job.TLift + GripTime + 6.0;

	FYardEvent E;
	E.Sequence = Job.Sequence;
	E.Bay = Job.Bay;
	E.Slot = Slot;
	E.T = Job.TDepart;
	E.Type = EYardEvent::TransitStart;
	Events.push_back(E);
	E.T = Job.TArrive;
	E.Type = EYardEvent::Handover;
	Events.push_back(E);
	if (Slot >= 0)
	{
		E.T = Job.TDrop;
		E.Type = EYardEvent::Parked;
		Events.push_back(E);
		DropTimes.insert(std::upper_bound(DropTimes.begin(), DropTimes.end(), Job.TDrop), Job.TDrop);
		StayIndex[Job.Sequence] = static_cast<int>(Stays.size());
		Stays.push_back({Job.Sequence, Slot, Job.TDrop, Never});
	}

	const int Index = static_cast<int>(Jobs.size());
	if (Slot >= 0)
	{
		PairJobs[static_cast<size_t>(Job.Pair)].push_back(Index);
	}
	const std::vector<int>& Mine = DriverJobs[static_cast<size_t>(Job.Driver)];
	if (!Mine.empty())
	{
		// 이 작업자가 앞차를 몰고 가서 돌아와 있어야 한다
		const FJob& Prev = Jobs[static_cast<size_t>(Mine.back())];
		const std::map<long long, FTrip>::const_iterator Trip = Trips.find(Prev.Trip);
		if (Trip == Trips.end() || !Trip->second.bPlanned || WalkBack(Prev, Trip->second).End() + 5.0 > Job.ToCar.T0)
		{
			++Late;
		}
	}
	DriverJobs[static_cast<size_t>(Job.Driver)].push_back(Index);
	MaxSpan = std::max(MaxSpan, std::max(Job.TFree, Job.TDrop) - Job.TOff + 5.0);
	Jobs.push_back(std::move(Job));
	if (Seat + 1 == static_cast<size_t>(Seats))
	{
		PlanTrip(Jobs.back().Trip);
	}
	return true;
}

bool FYardFlow::PlanRobot(FJob& Job)
{
	const FYardSlot& Slot = (*SlotList)[static_cast<size_t>(Job.Slot)];
	const FAccess& A = Access[static_cast<size_t>(Job.Slot)];
	const FColumn& Col = Columns[static_cast<size_t>(A.Column)];
	// 그 칸은 방금 이 차 몫으로 잡았으니, 들어가는 쪽은 다른 칸만 보고 정한다
	const bool bNorth = Reach(Job.Slot, A.bFromNorth) ? A.bFromNorth : !A.bFromNorth;
	const double AisleY = bNorth ? Col.NorthAisle : Col.SouthAisle;

	// 선적하는 동안에는 앞 번호의 조만 주차를 맡는다
	Job.Pair = 0;
	for (size_t P = 1; P < (Queue.empty() ? PairFree.size() : static_cast<size_t>(ParkingPairs())); ++P)
	{
		if (PairFree[P] < PairFree[static_cast<size_t>(Job.Pair)])
		{
			Job.Pair = static_cast<int>(P);
		}
	}
	const FVec3& Home = Homes[static_cast<size_t>(Job.Pair)];
	const FVec3& Bay = Bays[static_cast<size_t>(Job.Bay)];

	// 시각 0 에서 시작하는 동선. 곧게 가는 구간과 제자리 회전만 쓴다.
	FTrack R(Job.Keys, Home.X, Home.Y);
	R.Move(ServiceX, Home.Y, RobotEmpty);
	R.Spin(Bay.Y > Home.Y ? 90.0 : -90.0, TurnEmpty);
	R.Move(ServiceX, Bay.Y, RobotEmpty);
	R.Spin(0.0, TurnEmpty);
	R.Move(Bay.X, Bay.Y, RobotUnder);
	const double TUnder = R.Now.T;
	R.Hold(GripTime, 1.0, 0.0);
	const double TLift = R.Now.T;
	R.Hold(LiftTime, 1.0, 1.0);

	const bool bUp = AisleY > Bay.Y;
	const double OutX = bUp ? CorridorNorth : CorridorSouth;
	const double LaneY = AisleY - Lane;                    // 통로에서는 동쪽으로 가는 차로가 남쪽이다
	R.Move(OutX, Bay.Y, RobotSpeed);
	R.Spin(bUp ? 90.0 : -90.0, TurnTime);
	R.Move(OutX, LaneY, RobotSpeed);
	R.Spin(0.0, TurnTime);
	const double NearX = std::max(Slot.X - 6.0, OutX + 0.5);
	R.Move(NearX, LaneY, RobotSpeed);
	R.Move(Slot.X, AisleY, RobotSpeed);
	R.Spin(Slot.Yaw, TurnTime);
	const double TEnter = R.Now.T;
	R.Move(Slot.X, Slot.Y, RobotSlot);
	R.Hold(LiftTime, 1.0, 0.0);
	const double TDrop = R.Now.T;
	R.Hold(GripTime, 0.0, 0.0);

	const bool bDown = AisleY > Home.Y;
	const double BackX = bDown ? CorridorSouth : CorridorNorth;
	R.Move(Slot.X, AisleY, RobotSlot * 1.5);
	const double TExit = R.Now.T;
	R.Spin(0.0, TurnEmpty);
	R.Move(NearX, AisleY + Lane, RobotEmpty);
	R.Move(BackX, AisleY + Lane, RobotEmpty);
	R.Spin(bDown ? -90.0 : 90.0, TurnEmpty);
	R.Move(BackX, Home.Y, RobotEmpty);
	R.Spin(0.0, TurnEmpty);
	R.Move(Home.X, Home.Y, RobotEmpty);

	// 한 열에는 한 조씩, 일정을 짠 순서대로 들어간다. 그래야 먼저 정한 일이 끝난 모습을 보고 고른 칸이 맞는다
	double& Busy = ColumnBusy[static_cast<size_t>(A.Column)];
	const double Earliest = std::max(std::max(PairFree[static_cast<size_t>(Job.Pair)], Job.TArrive + 4.0 - TUnder), Busy + 1.0 - TEnter);
	const bool bClear = Settle(Job, Earliest, TLift, TDrop, R.Now.T);
	PairFree[static_cast<size_t>(Job.Pair)] = Job.TFree + 1.0;
	Busy = std::max(Busy, Job.TStart + TExit);
	ParkTime += Job.TFree - Job.TStart;
	++ParkCount;
	return bClear;
}

FYardFlow::FTrack::FTrack(std::vector<FKey>& Keys, double X, double Y) : K(Keys)
{
	K.clear();
	Now.X = X;
	Now.Y = Y;
	K.push_back(Now);
}

void FYardFlow::FTrack::Move(double X, double Y, double Speed)
{
	const double D = std::hypot(X - Now.X, Y - Now.Y);
	if (D < 1e-6)
	{
		return;
	}
	Now.T += D / Speed;
	Now.X = X;
	Now.Y = Y;
	K.push_back(Now);
}

void FYardFlow::FTrack::MoveTo(double X, double Y, double Z, double Speed)
{
	const double D = std::hypot(X - Now.X, Y - Now.Y);
	if (D < 1e-6)
	{
		return;
	}
	Now.T += D / Speed;
	Now.X = X;
	Now.Y = Y;
	Now.Z = Z;
	Now.bZ = true;
	K.push_back(Now);
}

void FYardFlow::FTrack::Spin(double Yaw, double Quarter)
{
	const double D = std::fabs(WrapDeg(Yaw - Now.Yaw));
	if (D < 1e-6)
	{
		return;
	}
	Now.T += Quarter * D / 90.0;
	Now.Yaw = Yaw;
	K.push_back(Now);
}

void FYardFlow::FTrack::Hold(double Seconds, double Arm, double Lift)
{
	Now.T += Seconds;
	Now.Arm = Arm;
	Now.Lift = Lift;
	K.push_back(Now);
}

void FYardFlow::FTrack::Follow(const FRoadPath& Path, double Speed, double Quarter)
{
	double X = 0.0, Y = 0.0, Z = 0.0, X1 = 0.0, Y1 = 0.0, Z1 = 0.0;
	Path.Get(0, X, Y, Z);
	Path.Get(1, X1, Y1, Z1);
	Move(X, Y, Speed);
	Level(true, Z);
	K.back().Z = Z;
	K.back().bZ = true;
	Spin(std::atan2(Y1 - Y, X1 - X) * 180.0 / Pi, Quarter);
	Now.bEase = false;                                      // 길 위에서는 멈추지 않고 간다
	for (size_t I = 1; I < Path.Num(); ++I)
	{
		Path.Get(I, X, Y, Z);
		const double D = std::hypot(X - Now.X, Y - Now.Y);
		if (D < 1e-6)
		{
			continue;
		}
		Now.Yaw += WrapDeg(std::atan2(Y - Now.Y, X - Now.X) * 180.0 / Pi - Now.Yaw);
		Now.T += D / Speed;
		Now.X = X;
		Now.Y = Y;
		Now.Z = Z;
		K.push_back(Now);
	}
	Now.bEase = true;
}

void FYardFlow::FTrack::Level(bool bOn, double Z)
{
	Now.bZ = bOn;
	Now.Z = Z;
}

// 먼저 짠 일정과 겹치지 않는 가장 이른 출발 시각을 찾아 일정을 그 시각으로 옮긴다. Job.Keys 는 시각 0 에서 시작해야 한다.
bool FYardFlow::Settle(FJob& Job, double Earliest, double TLift, double TDrop, double Duration)
{
	const double Step = 0.25;
	const int Samples = static_cast<int>(Duration / Step) + 1;
	std::vector<FYardRect> Mine(static_cast<size_t>(Samples));
	Job.TStart = 0.0;
	Job.TLift = TLift;
	Job.TDrop = TDrop;
	Job.TFree = Duration;
	for (int I = 0; I < Samples; ++I)
	{
		Footprint(Job, I * Step, Mine[static_cast<size_t>(I)]);
	}
	double Start = std::ceil(Earliest / Step) * Step;      // 시각을 격자에 맞춰 두면 먼저 짠 일정과 같은 순간끼리 견준다
	const auto Hits = [this, &Mine, &Start, Step, Samples, Duration](const FJob& Other)
	{
		if (Other.Keys.empty() || Other.TFree < Start || Other.TStart > Start + Duration)
		{
			return false;
		}
		const int I0 = std::max(0, static_cast<int>((Other.TStart - Start) / Step));
		const int I1 = std::min(Samples - 1, static_cast<int>((Other.TFree - Start) / Step) + 1);
		FYardRect Rect;
		for (int I = I0; I <= I1; ++I)
		{
			if (Footprint(Other, Start + I * Step, Rect) && Overlap(Mine[static_cast<size_t>(I)], Rect))
			{
				return true;
			}
		}
		return false;
	};
	bool bClear = false;
	for (int Try = 0; Try < 600 && !bClear; ++Try)
	{
		bClear = true;
		for (size_t J = Jobs.size(); J-- > 0 && bClear;)
		{
			const FJob& Other = Jobs[J];
			if (Other.TOff < Start - 2.0 * MaxSpan - 600.0)
			{
				break;
			}
			bClear = !Hits(Other);
		}
		for (size_t J = Moves.size(); J-- > 0 && bClear;)
		{
			const FJob& Other = Moves[J];
			if (MoveEnd[J] < Start)                           // 이보다 먼저 짠 일은 모두 끝나 있다
			{
				break;
			}
			bClear = !Hits(Other);
		}
		if (!bClear)
		{
			Start += 1.5;
		}
	}
	if (!bClear)
	{
		++Late;
	}
	for (FKey& Key : Job.Keys)
	{
		Key.T += Start;
	}
	Job.TStart = Start;
	Job.TLift = Start + TLift;
	Job.TDrop = Start + TDrop;
	Job.TFree = Start + Duration;
	return bClear;
}

// ---------------------------------------------------------------- 선적

const FYardFlow::FStay* FYardFlow::StayOf(long long Sequence) const
{
	const std::map<long long, int>::const_iterator Found = StayIndex.find(Sequence);
	return Found == StayIndex.end() ? nullptr : &Stays[static_cast<size_t>(Found->second)];
}

// 생산을 따라가려면 주차에 몇 조가 필요한가. 한 대를 세우는 데 걸린 평균 시간과 택트로 어림한다. 나머지 조가 선적을 맡는다.
int FYardFlow::ParkingPairs() const
{
	const int N = static_cast<int>(Homes.size());
	const double Mean = ParkCount > 0 ? ParkTime / ParkCount : 240.0;
	return std::max(1, std::min(N - 1, static_cast<int>(std::ceil(Mean / std::max(TaktSec, 1.0) * 1.5))));
}

int FYardFlow::LoadShipIndex(const std::string& Id) const
{
	for (size_t I = 0; I < LoadShips.size(); ++I)
	{
		if (LoadShips[I].Id == Id)
		{
			return static_cast<int>(I);
		}
	}
	return -1;
}

int FYardFlow::LoadRank(const std::string& Region) const
{
	const std::vector<std::string>::const_iterator Found = std::find(RegionOrder.begin(), RegionOrder.end(), Region);
	return static_cast<int>(Found - RegionOrder.begin());  // 모르는 지역은 맨 뒤
}

int FYardFlow::NumDeckSlots() const
{
	int N = 0;
	for (const FShip& Ship : LoadShips)
	{
		for (const FDeckLane& Row : Ship.Lanes)
		{
			N += Row.Count;
		}
	}
	return N;
}

int FYardFlow::PickLane(int Ship) const
{
	const FShip& S = LoadShips[static_cast<size_t>(Ship)];
	int Best = -1;
	for (size_t L = 0; L < S.Lanes.size(); ++L)                            // 줄은 채우는 층 순서대로 적혀 있다
	{
		if (S.Filled[L] >= S.Lanes[L].Count || (Best >= 0 && S.Lanes[L].Level != S.Lanes[static_cast<size_t>(Best)].Level))
		{
			continue;
		}
		if (Best < 0 || S.LaneBusy[L] < S.LaneBusy[static_cast<size_t>(Best)])
		{
			Best = static_cast<int>(L);
		}
	}
	return Best;
}

bool FYardFlow::RouteOpen(int Ship, double P) const
{
	Ship = Ship >= 0 && Ship < static_cast<int>(LoadShips.size()) ? Ship : DefaultShip;
	int Row = PickLane(Ship);
	for (int I = 0; I < static_cast<int>(LoadShips.size()) && Row < 0; ++I)
	{
		Ship = I;
		Row = PickLane(I);
	}
	if (Row < 0)
	{
		return true;                                        // 모두 찼다. 배를 비우고 주갑판부터 싣는다
	}
	const FShip& S = LoadShips[static_cast<size_t>(Ship)];
	return S.Levels[static_cast<size_t>(S.Lanes[static_cast<size_t>(Row)].Level)].Route.empty() || S.RouteBusy <= P + S.RouteLead;
}

void FYardFlow::DeckSpot(const FShip& Ship, int Row, int Index, double& X, double& Y, double& Z) const
{
	const FDeckLane& At = Ship.Lanes[static_cast<size_t>(Row)];
	const double U = At.U0 + (Index < 0 ? 0.0 : At.Dir * (At.First + Index * Ship.Pitch));      // 음수면 그 줄 앞의 통로
	X = Ship.X + Ship.Side[0] * At.V + Ship.Fwd[0] * U;
	Y = Ship.Y + Ship.Side[1] * At.V + Ship.Fwd[1] * U;
	Z = Ship.Levels[static_cast<size_t>(At.Level)].Z;
}

void FYardFlow::Prefill(int Keep, double T)
{
	if (Keep < 0 || !Aboard.empty())
	{
		DeckKeep = Keep < 0 ? -1 : DeckKeep;              // 이미 실은 차가 있으면 그대로 둔다
		return;
	}
	DeckKeep = Keep;
	long long Next = -1000000;
	for (size_t I = 0; I < LoadShips.size(); ++I)
	{
		FShip& S = LoadShips[I];
		for (size_t V = 0; V < S.Levels.size(); ++V)
		{
			int Total = 0;
			for (const FDeckLane& Row : S.Lanes)
			{
				Total += Row.Level == static_cast<int>(V) ? Row.Count : 0;
			}
			int Left = std::max(0, Total - Keep);
			for (size_t L = 0; L < S.Lanes.size() && Left > 0; ++L)
			{
				if (S.Lanes[L].Level != static_cast<int>(V))
				{
					continue;
				}
				while (S.Filled[L] < S.Lanes[L].Count && Left > 0)
				{
					Aboard.push_back({Next--, static_cast<int>(I), static_cast<int>(L), S.Lanes[L].Count - 1 - S.Filled[L], -Never, Never});
					++S.Filled[L];
					--Left;
				}
			}
		}
	}
	LiftTimes.insert(std::upper_bound(LiftTimes.begin(), LiftTimes.end(), T), T);       // 세워 둔 차의 모습이 바뀌었다고 알린다
}

// 실제로는 다 찬 배가 떠나고 다음 배가 들어온다. 여기서는 마지막 로봇이 나온 뒤에 갑판을 비우는 것으로 친다
void FYardFlow::Sail(int Ship)
{
	FShip& S = LoadShips[static_cast<size_t>(Ship)];
	const double TClear = std::max(S.LastExit, S.LastDrop) + 30.0;
	for (FDeckStay& Stay : Aboard)
	{
		if (Stay.Ship == Ship && Stay.TOut == Never)
		{
			Stay.TOut = TClear;
		}
	}
	S.Filled.assign(S.Lanes.size(), 0);
	S.LaneBusy.assign(S.Lanes.size(), TClear);
	S.OpenAt = TClear;
	LiftTimes.insert(std::upper_bound(LiftTimes.begin(), LiftTimes.end(), TClear), TClear);
	++Voyages;
}

int FYardFlow::NumAboard(double T) const
{
	return static_cast<int>(std::upper_bound(AboardTimes.begin(), AboardTimes.end(), T) - AboardTimes.begin());
}

int FYardFlow::NumFreeSlots() const
{
	int N = 0;
	for (size_t I = 0; I < Held.size(); ++I)
	{
		N += Access[I].Column >= 0 && Held[I] == Free ? 1 : 0;
	}
	return N;
}

int FYardFlow::StartLoading(const std::vector<FLoadCar>& Cars, double T)
{
	if (!CanLoad())
	{
		return 0;
	}
	int Added = 0;
	for (FLoadCar Car : Cars)
	{
		const FStay* Stay = StayOf(Car.Sequence);
		const bool bQueued = std::any_of(Queue.begin(), Queue.end(), [&Car](const FLoadCar& Q) { return Q.Sequence == Car.Sequence; });
		if (!Stay || Stay->TOut < Never || Stay->TIn > T || bQueued)
		{
			continue;                                       // 칸에 서 있는 차만 싣는다
		}
		if (Car.Ship < 0 || Car.Ship >= static_cast<int>(LoadShips.size()))
		{
			Car.Ship = DefaultShip;
		}
		Queue.push_back(Car);
		++Added;
	}
	std::stable_sort(Queue.begin(), Queue.end(), [](const FLoadCar& A, const FLoadCar& B) { return A.Rank < B.Rank; });
	LoadClock = std::max(LoadClock, T);
	CountWaiting();
	return Added;
}

void FYardFlow::CountWaiting()
{
	Waiting.assign(Columns.size(), 0);
	for (const FLoadCar& Car : Queue)
	{
		++Waiting[static_cast<size_t>(Access[static_cast<size_t>(StayOf(Car.Sequence)->Slot)].Column)];
	}
}

void FYardFlow::PumpLoading(double T, std::vector<FYardEvent>& Events)
{
	const double Lead = 20.0;                               // 로봇이 비기 이만큼 전에 다음 일을 정한다
	while (bReady && !Queue.empty())
	{
		const double P = std::max(LoadClock, *std::min_element(PairFree.begin() + ParkingPairs(), PairFree.end()) - Lead);
		if (P > T)
		{
			break;
		}
		LoadClock = PlanNext(P, Events) ? P : P + 15.0;     // 지금 움직일 수 있는 차가 없으면 조금 뒤에 다시 본다
	}
}

// 지금 차례인 지역의 차 가운데 통로에서 바로 꺼낼 수 있는 차를 싣는다. 없으면 가장 덜 막힌 차의 앞을 막은 차를 다른 칸으로 옮긴다.
bool FYardFlow::PlanNext(double P, std::vector<FYardEvent>& Events)
{
	Queue.erase(std::remove_if(Queue.begin(), Queue.end(), [this](const FLoadCar& Car)
	{
		const FStay* Stay = StayOf(Car.Sequence);
		return !Stay || Stay->TOut < Never;                 // 다른 길로 칸을 떠난 차
	}), Queue.end());
	CountWaiting();
	if (Queue.empty())
	{
		return true;
	}
	const int Rank = Queue.front().Rank;
	int Best = -1, Stuck = -1, StuckCount = 1 << 30, Outer = -1;
	bool bBestNorth = false, bStuckNorth = false;
	double BestReady = Never, BestX = Never;
	for (size_t Q = 0; Q < Queue.size() && Queue[Q].Rank == Rank; ++Q)
	{
		const FStay& Stay = *StayOf(Queue[Q].Sequence);
		if (Stay.TIn > P)
		{
			continue;                                       // 옮겨 세우는 중이다
		}
		const FAccess& A = Access[static_cast<size_t>(Stay.Slot)];
		const FColumn& Col = Columns[static_cast<size_t>(A.Column)];
		const int N = static_cast<int>(Col.Rows.size());
		for (int Side = 0; Side < 2; ++Side)
		{
			const bool bNorth = Side == 0 ? A.bFromNorth : !A.bFromNorth;
			if (bNorth ? !Col.bNorth : !Col.bSouth)
			{
				continue;
			}
			int Count = 0, First = -1;                      // First: 통로에서 가장 가까운 막는 칸
			for (int I = bNorth ? N - 1 : 0; I != A.Index; I += bNorth ? -1 : 1)
			{
				const int Row = Col.Rows[static_cast<size_t>(I)];
				if (Held[static_cast<size_t>(Row)] != Free)
				{
					++Count;
					First = First < 0 ? Row : First;
				}
			}
			const double X = (*SlotList)[static_cast<size_t>(Stay.Slot)].X;
			if (Count == 0)
			{
				const double Ready = std::max(P, ColumnBusy[static_cast<size_t>(A.Column)]);
				if (Ready < BestReady - 1e-6 || (Ready < BestReady + 1e-6 && X < BestX))
				{
					Best = static_cast<int>(Q);
					bBestNorth = bNorth;
					BestReady = Ready;
					BestX = X;
				}
			}
			else if (Count < StuckCount)
			{
				const FStay* Front = StayOf(Held[static_cast<size_t>(First)]);
				if (Front && Front->Slot == First && Front->TIn <= P)      // 아직 오는 중인 차는 옮길 수 없다
				{
					Stuck = static_cast<int>(Q);
					StuckCount = Count;
					Outer = First;
					bStuckNorth = bNorth;
				}
			}
		}
	}
	if (Best >= 0)
	{
		if (!RouteOpen(Queue[static_cast<size_t>(Best)].Ship, P))
		{
			return false;                                   // 일찍 꺼내 두면 그 열과 로봇이 오래 묶인다
		}
		const FLoadCar Car = Queue[static_cast<size_t>(Best)];
		Queue.erase(Queue.begin() + Best);
		PlanMove(1, Car.Sequence, StayOf(Car.Sequence)->Slot, bBestNorth, -1, Car.Ship, Car.Rank, P, Events);
		CountWaiting();
		return true;
	}
	if (Stuck < 0)
	{
		return false;
	}
	const long long Who = Held[static_cast<size_t>(Outer)];
	const int Column = Access[static_cast<size_t>(Outer)].Column;
	int To = -1;
	for (int Pass = 0; Pass < 2 && To < 0; ++Pass)          // 실을 차가 남은 열은 되도록 피한다
	{
		for (const int Slot : Order)
		{
			const int C = Access[static_cast<size_t>(Slot)].Column;
			if (C != Column && (Pass == 1 || Waiting[static_cast<size_t>(C)] == 0) && CanPark(Slot))
			{
				To = Slot;
				break;
			}
		}
	}
	if (To >= 0)
	{
		PlanMove(2, Who, Outer, bStuckNorth, To, -1, Rank, P, Events);
		CountWaiting();
		return true;
	}
	// 옮길 칸이 없다. 막고 있는 차를 차례를 어기고 싣는다
	int Ship = DefaultShip;
	const std::vector<FLoadCar>::iterator Found = std::find_if(Queue.begin(), Queue.end(), [Who](const FLoadCar& Car) { return Car.Sequence == Who; });
	if (Found != Queue.end())
	{
		Ship = Found->Ship;
		Queue.erase(Found);
	}
	++OutOfOrder;
	PlanMove(1, Who, Outer, bStuckNorth, -1, Ship, Rank, P, Events);
	CountWaiting();
	return true;
}

void FYardFlow::PlanMove(int Kind, long long Sequence, int From, bool bNorthFrom, int To, int Ship, int Rank, double P, std::vector<FYardEvent>& Events)
{
	FJob Job;
	Job.Kind = Kind;
	Job.Sequence = Sequence;
	Job.From = From;
	Job.Slot = To;
	Job.Ship = Ship;
	Job.TOff = P;
	Job.Pair = ParkingPairs();
	for (size_t I = static_cast<size_t>(Job.Pair) + 1; I < PairFree.size(); ++I)
	{
		if (PairFree[I] < PairFree[static_cast<size_t>(Job.Pair)])
		{
			Job.Pair = static_cast<int>(I);
		}
	}
	const FVec3& Home = Homes[static_cast<size_t>(Job.Pair)];
	const FYardSlot& A = (*SlotList)[static_cast<size_t>(From)];
	const int ColumnA = Access[static_cast<size_t>(From)].Column;
	const double AisleA = bNorthFrom ? Columns[static_cast<size_t>(ColumnA)].NorthAisle : Columns[static_cast<size_t>(ColumnA)].SouthAisle;

	// 빈 채로 칸까지 가서 차를 든다
	FTrack R(Job.Keys, Home.X, Home.Y);
	const bool bUp = AisleA > Home.Y;
	const double OutX = bUp ? CorridorNorth : CorridorSouth;
	R.Move(OutX, Home.Y, RobotEmpty);
	R.Spin(bUp ? 90.0 : -90.0, TurnEmpty);
	R.Move(OutX, AisleA - Lane, RobotEmpty);
	R.Spin(0.0, TurnEmpty);
	R.Move(std::max(A.X - 6.0, OutX + 0.5), AisleA - Lane, RobotEmpty);
	R.Move(A.X, AisleA, RobotEmpty);
	R.Spin(A.Yaw, TurnEmpty);
	const double TEnterA = R.Now.T;
	R.Move(A.X, A.Y + (bNorthFrom ? 0.8 : -0.8) * Pitch, RobotEmpty);
	R.Move(A.X, A.Y, RobotUnder);
	R.Hold(GripTime, 1.0, 0.0);
	const double TLift = R.Now.T;
	R.Hold(LiftTime, 1.0, 1.0);
	R.Move(A.X, AisleA, RobotSlot);
	R.Spin(0.0, TurnTime);
	const double TLeaveA = R.Now.T;

	double Earliest = std::max(std::max(PairFree[static_cast<size_t>(Job.Pair)], P), ColumnBusy[static_cast<size_t>(ColumnA)] + 1.0 - TEnterA);
	double TDrop = 0.0, TExitB = 0.0, AisleB = AisleA;
	int ColumnB = -1, DeckLane = -1, DeckIndex = -1;
	double TLand = 0.0, TRouteOut = -1.0, TRouteLead = 0.0;
	if (Kind == 1)
	{
		// 자리가 남은 배를 고른다. 모두 찼으면 그 배를 비운다
		if (PickLane(Ship) < 0)
		{
			int Other = -1;
			for (int I = 0; I < static_cast<int>(LoadShips.size()) && Other < 0; ++I)
			{
				Other = PickLane(I) >= 0 ? I : -1;
			}
			if (Other < 0)
			{
				Sail(Ship);
			}
			else
			{
				Ship = Other;
			}
			Job.Ship = Ship;
		}
		FShip& S = LoadShips[static_cast<size_t>(Ship)];
		DeckLane = PickLane(Ship);
		DeckIndex = S.Lanes[static_cast<size_t>(DeckLane)].Count - 1 - S.Filled[static_cast<size_t>(DeckLane)];
		const FDeckLevel& Level = S.Levels[static_cast<size_t>(S.Lanes[static_cast<size_t>(DeckLane)].Level)];
		double AisleX = 0.0, AisleY = 0.0, SpotX = 0.0, SpotY = 0.0, DeckZ = 0.0, OutX0 = 0.0, OutY0 = 0.0, OutZ0 = 0.0;
		DeckSpot(S, DeckLane, -1, AisleX, AisleY, DeckZ);
		DeckSpot(S, DeckLane, DeckIndex, SpotX, SpotY, DeckZ);
		S.Out.Get(0, OutX0, OutY0, OutZ0);
		const auto Local = [&S](const FVec3& P, double& X, double& Y)
		{
			X = S.X + S.Fwd[0] * P.X + S.Side[0] * P.Y;
			Y = S.Y + S.Fwd[1] * P.X + S.Side[1] * P.Y;
		};

		// 차를 든 채 선적 도로와 선미 램프로 주갑판의 가로 통로까지 간다
		R.Move(std::max(A.X - 6.0, CorridorSouth + 0.5), AisleA + Lane, RobotSpeed);
		R.Move(CorridorSouth, AisleA + Lane, RobotSpeed);
		R.Spin(-90.0, TurnTime);
		const double TRoad = R.Now.T;
		R.Follow(S.In, RobotSpeed, TurnTime);
		R.Level(true, S.Z);
		R.Spin(R.Now.Yaw + WrapDeg(S.Yaw - R.Now.Yaw), TurnTime);
		// 다른 층은 뱃전의 경사로로 간다. 뱃머리를 본 채 앞뒤와 옆으로만 움직인다
		const double TRouteIn = R.Now.T;
		TRouteLead = TRouteIn;
		double WX = 0.0, WY = 0.0;
		for (const FVec3& Point : Level.Route)
		{
			Local(Point, WX, WY);
			R.MoveTo(WX, WY, Point.Z, RobotSpeed);
		}
		R.MoveTo(AisleX, AisleY, DeckZ, RobotSpeed);        // 가로 통로를 옆으로 간다
		const double TEnter = R.Now.T;
		R.Move(SpotX, SpotY, RobotSlot);
		R.Hold(LiftTime, 1.0, 0.0);
		TDrop = R.Now.T;
		R.Hold(GripTime, 0.0, 0.0);
		R.Move(AisleX, AisleY, RobotSlot * 1.5);
		TExitB = R.Now.T;
		for (size_t I = Level.Route.size(); I-- > 0;)
		{
			Local(Level.Route[I], WX, WY);
			R.MoveTo(WX, WY, Level.Route[I].Z, RobotEmpty);
		}
		if (!Level.Route.empty())
		{
			R.MoveTo(S.X, S.Y, S.Z, RobotEmpty);
			Earliest = std::max(Earliest, S.RouteBusy + 1.0 - TRouteIn);
		}
		TRouteOut = Level.Route.empty() ? -1.0 : R.Now.T;
		R.Move(OutX0, OutY0, RobotEmpty);
		R.Follow(S.Out, RobotEmpty, TurnEmpty);
		TLand = R.Now.T;
		R.Level(false);
		R.Move(CorridorNorth, Home.Y, RobotEmpty);
		Earliest = std::max(Earliest, S.OpenAt - TRoad);
		Earliest = std::max(Earliest, S.LaneBusy[static_cast<size_t>(DeckLane)] + 1.0 - TEnter);
		if (Rank > S.Rank)                                  // 앞 지역의 차를 모두 세운 뒤에 세운다
		{
			S.RankDrop = S.LastDrop;
			S.Rank = Rank;
		}
		Earliest = std::max(Earliest, S.RankDrop + 0.5 - TDrop);
			}
	else
	{
		// 다른 칸으로 옮겨 세운다
		const FYardSlot& B = (*SlotList)[static_cast<size_t>(To)];
		const FAccess& AccessB = Access[static_cast<size_t>(To)];
		const FColumn& ColB = Columns[static_cast<size_t>(AccessB.Column)];
		ColumnB = AccessB.Column;
		const bool bNorthTo = Reach(To, AccessB.bFromNorth) ? AccessB.bFromNorth : !AccessB.bFromNorth;
		AisleB = bNorthTo ? ColB.NorthAisle : ColB.SouthAisle;
		if (std::fabs(AisleB - AisleA) < 0.01)
		{
			const double Dir = B.X > A.X ? 1.0 : -1.0;
			if (std::fabs(B.X - A.X) > 12.0)
			{
				R.Move(A.X + Dir * 6.0, AisleA - Dir * Lane, RobotSpeed);
				R.Move(B.X - Dir * 6.0, AisleA - Dir * Lane, RobotSpeed);
			}
		}
		else
		{
			const bool bNorthward = AisleB > AisleA;
			const double X = bNorthward ? CorridorNorth : CorridorSouth;
			R.Move(std::max(A.X - 6.0, X + 0.5), AisleA + Lane, RobotSpeed);
			R.Move(X, AisleA + Lane, RobotSpeed);
			R.Spin(bNorthward ? 90.0 : -90.0, TurnTime);
			R.Move(X, AisleB - Lane, RobotSpeed);
			R.Spin(0.0, TurnTime);
			R.Move(std::max(B.X - 6.0, X + 0.5), AisleB - Lane, RobotSpeed);
		}
		R.Move(B.X, AisleB, RobotSpeed);
		R.Spin(B.Yaw, TurnTime);
		Earliest = std::max(Earliest, ColumnBusy[static_cast<size_t>(ColumnB)] + 1.0 - R.Now.T);
		R.Move(B.X, B.Y, RobotSlot);
		R.Hold(LiftTime, 1.0, 0.0);
		TDrop = R.Now.T;
		R.Hold(GripTime, 0.0, 0.0);
		const bool bDown = AisleB > Home.Y;
		const double BackX = bDown ? CorridorSouth : CorridorNorth;
		R.Move(B.X, AisleB, RobotSlot * 1.5);
		TExitB = R.Now.T;
		R.Spin(0.0, TurnEmpty);
		R.Move(std::max(B.X - 6.0, BackX + 0.5), AisleB + Lane, RobotEmpty);
		R.Move(BackX, AisleB + Lane, RobotEmpty);
		R.Spin(bDown ? -90.0 : 90.0, TurnEmpty);
		R.Move(BackX, Home.Y, RobotEmpty);
	}
	R.Spin(R.Now.Yaw + WrapDeg(0.0 - R.Now.Yaw), TurnEmpty);
	R.Move(Home.X, Home.Y, RobotEmpty);
	Settle(Job, Earliest, TLift, TDrop, R.Now.T);
	PairFree[static_cast<size_t>(Job.Pair)] = Job.TFree + 1.0;

	// 칸을 비운다. 차가 들릴 때까지는 그 자리에 서 있다
	Held[static_cast<size_t>(From)] = Free;
	ColumnBusy[static_cast<size_t>(ColumnA)] = std::max(ColumnBusy[static_cast<size_t>(ColumnA)], Job.TStart + TLeaveA);
	Stays[static_cast<size_t>(StayIndex[Sequence])].TOut = Job.TLift;
	LiftTimes.insert(std::upper_bound(LiftTimes.begin(), LiftTimes.end(), Job.TLift), Job.TLift);
	FYardEvent E;
	E.Sequence = Sequence;
	E.Slot = From;
	E.Ship = Ship;
	E.T = Job.TLift;
	if (Kind == 1)
	{
		FShip& S = LoadShips[static_cast<size_t>(Ship)];
		S.LaneBusy[static_cast<size_t>(DeckLane)] = Job.TStart + TExitB;
		++S.Filled[static_cast<size_t>(DeckLane)];
		S.LastExit = std::max(S.LastExit, Job.TStart + TLand);
		if (TRouteOut >= 0.0)
		{
			S.RouteLead = std::min(S.RouteLead, TRouteLead);
			S.RouteBusy = std::max(S.RouteBusy, Job.TStart + TRouteOut);
		}
		S.LastDrop = std::max(S.LastDrop, Job.TDrop);
		Aboard.push_back({Sequence, Ship, DeckLane, DeckIndex, Job.TDrop, Never});
		DropTimes.insert(std::upper_bound(DropTimes.begin(), DropTimes.end(), Job.TDrop), Job.TDrop);
		AboardTimes.insert(std::upper_bound(AboardTimes.begin(), AboardTimes.end(), Job.TDrop), Job.TDrop);
		LastAboard = std::max(LastAboard, Job.TDrop);
		E.Ship = Ship;
		++Loads;
		E.Type = EYardEvent::LoadStart;
		Events.push_back(E);
		E.T = Job.TDrop;
		E.Type = EYardEvent::Loaded;
		Events.push_back(E);
	}
	else
	{
		Held[static_cast<size_t>(To)] = Sequence;
		StayIndex[Sequence] = static_cast<int>(Stays.size());
		Stays.push_back({Sequence, To, Job.TDrop, Never});
		DropTimes.insert(std::upper_bound(DropTimes.begin(), DropTimes.end(), Job.TDrop), Job.TDrop);
		ColumnBusy[static_cast<size_t>(ColumnB)] = std::max(ColumnBusy[static_cast<size_t>(ColumnB)], Job.TStart + TExitB);
		++Rehandles;
		E.Type = EYardEvent::Unparked;
		Events.push_back(E);
		E.T = Job.TDrop;
		E.Slot = To;
		E.Type = EYardEvent::Parked;
		Events.push_back(E);
	}
	MoveSpan = std::max(MoveSpan, Job.TFree - Job.TStart + 5.0);
	MaxSpan = std::max(MaxSpan, MoveSpan);
	PairJobs[static_cast<size_t>(Job.Pair)].push_back(-1 - static_cast<int>(Moves.size()));
	MoveEnd.push_back(std::max(MoveEnd.empty() ? -Never : MoveEnd.back(), Job.TFree));
	Moves.push_back(std::move(Job));
}

void FYardFlow::MoveCarAt(const FJob& Move, double T, FYardCarState& Out) const
{
	FKey Key;
	PoseOf(Move, T, Key);
	Out.Sequence = Move.Sequence;
	Out.bVisible = true;
	Out.X = Key.X;
	Out.Y = Key.Y;
	Out.Yaw = Key.Yaw;
	double Z = 0.0, Rise = 0.0;
	if (Slope(Move, T, Key, Z, Rise))
	{
		Out.Z = Z + Key.Lift * LiftHeight;
		Out.Pitch = std::atan(Rise) * 180.0 / Pi;
	}
	else
	{
		Out.Z = Ground.Height(Out.X, Out.Y) + Key.Lift * LiftHeight;
	}
	Out.Phase = EYardCarPhase::Carried;
}

// 길을 따라 정한 높이로 가는 중이면 그 높이와, 앞뒤 축 사이의 기울기 (앞이 높으면 양수)
bool FYardFlow::Slope(const FJob& Job, double T, const FKey& Key, double& Z, double& Rise) const
{
	if (!Key.bZ)
	{
		return false;
	}
	Z = Key.Z;
	Rise = 0.0;
	// 앞뒤 축이 선 자리의 높이로 정한다. 옆으로 가거나 도는 중이면 평평한 곳이다
	FKey A, B;
	PoseOf(Job, T - 0.05, A);
	PoseOf(Job, T + 0.05, B);
	const double C = std::cos(Radians(Key.Yaw)), S = std::sin(Radians(Key.Yaw));
	const double DX = B.X - A.X, DY = B.Y - A.Y, D = std::hypot(DX, DY);
	const double Along = D > 1e-6 ? (DX * C + DY * S) / D : 0.0;
	if (std::fabs(Along) > 0.7)
	{
		const double Dir = Along > 0.0 ? 1.0 : -1.0;        // 뒷걸음이면 동선의 앞쪽이 뒤 축이다
		const double Front = HeightAlong(Job, T, Dir * AxleHalf), Rear = HeightAlong(Job, T, -Dir * AxleHalf);
		Z = (Front + Rear) / 2;
		Rise = (Front - Rear) / (2.0 * AxleHalf);
	}
	return true;
}

double FYardFlow::HeightAlong(const FJob& Job, double T, double Offset) const
{
	const std::vector<FKey>& K = Job.Keys;
	const auto ZOf = [this](const FKey& Key) { return Key.bZ ? Key.Z : Ground.Height(Key.X, Key.Y); };
	FKey Here;
	PoseOf(Job, T, Here);
	size_t Hi = static_cast<size_t>(std::upper_bound(K.begin(), K.end(), T, [](double V, const FKey& Key) { return V < Key.T; }) - K.begin());
	double X = Here.X, Y = Here.Y, Z = ZOf(Here), Left = std::fabs(Offset);
	if (Offset >= 0.0)
	{
		for (size_t I = Hi; I < K.size(); ++I)
		{
			const double D = std::hypot(K[I].X - X, K[I].Y - Y), ZI = ZOf(K[I]);
			if (D >= Left)
			{
				return D > 1e-9 ? Z + (ZI - Z) * Left / D : ZI;
			}
			Left -= D;
			X = K[I].X;
			Y = K[I].Y;
			Z = ZI;
		}
		return Z;
	}
	for (size_t I = Hi; I-- > 0;)
	{
		const double D = std::hypot(K[I].X - X, K[I].Y - Y), ZI = ZOf(K[I]);
		if (D >= Left)
		{
			return D > 1e-9 ? Z + (ZI - Z) * Left / D : ZI;
		}
		Left -= D;
		X = K[I].X;
		Y = K[I].Y;
		Z = ZI;
	}
	return Z;
}

void FYardFlow::PlanTrip(long long Index)
{
	FTrip& Trip = Trips[Index];
	Trip.Shuttle = static_cast<int>(Mod(Index, static_cast<long long>(ShuttleCount)));
	double Board = -Never;
	for (long long S = Index * Seats; S < (Index + 1) * Seats; ++S)
	{
		if (const FJob* Job = JobOf(S))
		{
			Board = std::max(Board, Job->ToWait.End() + 2.0);
		}
	}
	double& Ready = ShuttleReady[static_cast<size_t>(Trip.Shuttle)];
	if (Ready > Board)
	{
		++Late;                                             // 셔틀이 아직 돌아오지 않았다
		Board = Ready;
	}
	// 정류장에는 한 대만 선다. 다른 셔틀이 돌아와 비켜 줄 때까지는 차고에서 나오지 않는다.
	double Show = Board - 90.0;
	for (size_t Other = 0; Other < ShuttleReady.size(); ++Other)
	{
		const double Back = ShuttleReady[Other] - 3.0;      // 그 셔틀이 정류장에 닿는 시각
		if (static_cast<int>(Other) != Trip.Shuttle && Back + 22.0 > Show && Back - 20.0 < Board + 0.8 * Seats + 5.0)
		{
			Show = Back + 22.0;
		}
	}
	Show = std::max(Show, Ready);
	Board = std::max(Board, Show + 5.0);
	Trip.TReady = Ready;
	Trip.TShow = Show;
	Trip.TBoard = Board;
	Trip.TDepart = Board + 0.8 * Seats + 5.0;
	Trip.TFactory = Trip.TDepart + TravelTime(FactoryStop, ShuttleSpeed, ShuttleAccel);
	Trip.TAlight = Trip.TFactory + 3.0;
	// 회차를 마치고 나가는 차로에 들 때 완성차 사이의 빈틈 가운데로 맞춘다
	double Leave = Trip.TFactory + ShuttleDwell;
	const double Pass = Leave + TimeToReach(MergeAt - FactoryStop, ShuttleSpeed, ShuttleAccel);
	const double CarPass = Jobs.back().TDepart + TimeToReach(CarToMerge, DriveSpeed, DriveAccel);
	const double Phase = Mod(Pass - CarPass, TaktSec);
	if (std::fabs(Phase - 0.5 * TaktSec) > 0.15 * TaktSec)
	{
		Leave += Mod(0.5 * TaktSec - Phase, TaktSec);
	}
	Trip.TLeave = Leave;
	Trip.TYard = Leave + TravelTime(ShuttlePath.Length() - FactoryStop, ShuttleSpeed, ShuttleAccel);
	Ready = Trip.TYard + 3.0;
	Trip.bPlanned = true;
	ShuttleTrips[static_cast<size_t>(Trip.Shuttle)].push_back(Index);
	MaxSpan = std::max(MaxSpan, Trip.TYard - Jobs.back().TOff + TaktSec * Seats);
}

FYardFlow::FWalk FYardFlow::WalkBack(const FJob& Job, const FTrip& Trip) const
{
	const size_t Spot = static_cast<size_t>(Job.Driver);
	FWalk Back;
	Back.P = HomeWalk;
	Back.P.push_back(Standby[Spot * 2]);
	Back.P.push_back(AisleIn);
	Back.P.push_back(Standby[Spot * 2]);
	Back.P.push_back(Standby[Spot * 2 + 1]);
	Back.Speed = WalkSpeed;
	Back.T0 = Trip.TAlight + 1.5 * static_cast<double>(Mod(Job.Sequence, static_cast<long long>(Seats)));
	return Back;
}

// 셔틀에 타는 차례. 정류장에 가까운 줄이 먼저 탄다.
double FYardFlow::BoardDelay(long long Sequence) const
{
	const long long Seat = Mod(Sequence, static_cast<long long>(Seats));
	return 0.8 * static_cast<double>(Mod(Seat + Seats / 2, static_cast<long long>(Seats)));
}

// ---------------------------------------------------------------- 시각에서 위치로

void FYardFlow::PoseOf(const FJob& Job, double T, FKey& Out) const
{
	const std::vector<FKey>& K = Job.Keys;
	if (T <= K.front().T)
	{
		Out = K.front();
		return;
	}
	if (T >= K.back().T)
	{
		Out = K.back();
		return;
	}
	size_t Lo = 0, Hi = K.size() - 1;
	while (Hi - Lo > 1)
	{
		const size_t Mid = (Lo + Hi) / 2;
		(K[Mid].T <= T ? Lo : Hi) = Mid;
	}
	const FKey& A = K[Lo];
	const FKey& B = K[Hi];
	double F = B.T > A.T ? (T - A.T) / (B.T - A.T) : 0.0;
	if (B.bEase)
	{
		F = F * F * (3.0 - 2.0 * F);                        // 구간마다 부드럽게 출발하고 멈춘다
	}
	Out.T = T;
	Out.X = A.X + (B.X - A.X) * F;
	Out.Y = A.Y + (B.Y - A.Y) * F;
	Out.Yaw = A.Yaw + WrapDeg(B.Yaw - A.Yaw) * F;
	Out.Arm = A.Arm + (B.Arm - A.Arm) * F;
	Out.Lift = A.Lift + (B.Lift - A.Lift) * F;
	Out.bZ = A.bZ || B.bZ;
	if (Out.bZ)
	{
		const double ZA = A.bZ ? A.Z : Ground.Height(A.X, A.Y), ZB = B.bZ ? B.Z : Ground.Height(B.X, B.Y);
		Out.Z = ZA + (ZB - ZA) * F;
	}
}

bool FYardFlow::Footprint(const FJob& Job, double T, FYardRect& Out) const
{
	if (Job.Keys.empty() || T < Job.TStart || T > Job.TFree)
	{
		return false;
	}
	FKey Key;
	PoseOf(Job, T, Key);
	const bool bLoaded = T >= Job.TLift && T <= Job.TDrop;
	Out.X = Key.X;
	Out.Y = Key.Y;
	Out.Yaw = Key.Yaw;
	Out.HalfL = (bLoaded ? ClearLoaded[0] : ClearEmpty[0]) / 2;
	Out.HalfW = (bLoaded ? ClearLoaded[1] : ClearEmpty[1]) / 2;
	Out.Z = Key.bZ ? Key.Z : Ground.Height(Key.X, Key.Y);
	return true;
}

void FYardFlow::CarAt(const FJob& Job, double T, FYardCarState& Out) const
{
	Out.Sequence = Job.Sequence;
	Out.bVisible = true;
	if (T < Job.TArrive)
	{
		const FRoadPath& Path = Drive[static_cast<size_t>(Job.Bay)];
		Path.At(Travelled(T - Job.TDepart, Path.Length(), DriveSpeed, DriveAccel), Out.X, Out.Y, Out.Z, Out.Yaw);
		Out.Phase = T < Job.TDepart ? EYardCarPhase::AtDoor : EYardCarPhase::Driving;
		if (T < Job.TDepart)
		{
			Out.Yaw = Door[2];
		}
		return;
	}
	const FVec3& Bay = Bays[static_cast<size_t>(Job.Bay)];
	if (T < Job.TLift || Job.Keys.empty())
	{
		Out.X = Bay.X;
		Out.Y = Bay.Y;
		Out.Yaw = Bay.Z;
		Out.Z = Ground.Height(Out.X, Out.Y);
		Out.Phase = EYardCarPhase::InBay;
		return;
	}
	FKey Key;
	PoseOf(Job, T, Key);
	Out.X = Key.X;
	Out.Y = Key.Y;
	Out.Yaw = Bay.Z + Key.Yaw;
	Out.Z = Ground.Height(Out.X, Out.Y) + Key.Lift * LiftHeight;
	Out.Phase = EYardCarPhase::Carried;
}

double FYardFlow::ShuttleS(const FTrip& Trip, double T) const
{
	if (T < Trip.TDepart)
	{
		return 0.0;
	}
	if (T < Trip.TFactory)
	{
		return Travelled(T - Trip.TDepart, FactoryStop, ShuttleSpeed, ShuttleAccel);
	}
	if (T < Trip.TLeave)
	{
		return FactoryStop;
	}
	const double Rest = ShuttlePath.Length() - FactoryStop;
	return FactoryStop + Travelled(T - Trip.TLeave, Rest, ShuttleSpeed, ShuttleAccel);
}

void FYardFlow::ShuttleAt(int Shuttle, double T, FYardBody& Out) const
{
	Out.bVisible = false;
	const std::vector<long long>& List = ShuttleTrips[static_cast<size_t>(Shuttle)];
	const FTrip* Use = nullptr;
	for (size_t I = List.size(); I-- > 0;)
	{
		const FTrip& Trip = Trips.find(List[I])->second;
		if (Trip.TShow <= T || I == 0)
		{
			Use = &Trip;
			break;
		}
	}
	// 운행과 운행 사이에는 정류장을 비워 둔다 (차고에 있는 것으로 본다)
	if (!Use || T < Use->TShow || T > Use->TYard + 20.0)
	{
		return;
	}
	double S = ShuttleS(*Use, T);
	if (S >= ShuttlePath.Length() - 1e-6)
	{
		S = 0.0;                                            // 닫힌 길이라 끝이 곧 정류장이다
	}
	ShuttlePath.At(S, Out.X, Out.Y, Out.Z, Out.Yaw);
	if (S < 2.0)
	{
		double X, Y, Z;
		ShuttlePath.At(2.0, X, Y, Z, Out.Yaw);
	}
	Out.bVisible = true;
}

void FYardFlow::DriverAt(int Driver, double T, FYardDriverState& Out) const
{
	Out = FYardDriverState();
	const std::vector<int>& List = DriverJobs[static_cast<size_t>(Driver)];
	const FJob* Job = nullptr;
	for (size_t I = List.size(); I-- > 0;)
	{
		if (Jobs[static_cast<size_t>(List[I])].ToCar.T0 <= T)
		{
			Job = &Jobs[static_cast<size_t>(List[I])];
			break;
		}
	}
	if (!Job)
	{
		return;
	}
	const auto Stand = [&Out](double X, double Y, double Yaw)
	{
		Out.X = X;
		Out.Y = Y;
		Out.Yaw = Yaw;
		Out.bVisible = true;
	};
	const size_t Seat = static_cast<size_t>(Mod(Job->Sequence, static_cast<long long>(Seats)));
	const size_t Spot = static_cast<size_t>(Job->Driver);
	if (T < Job->TOff + 1.0)
	{
		Job->ToCar.At(T, Out);
	}
	else if (T < Job->TOff + 2.5)
	{
		Stand(BoardAt[0], BoardAt[1], 90.0);
	}
	else if (T < Job->TArrive + 3.0)
	{
		return;                                             // 차 안
	}
	else if (T < Job->ToWait.End())
	{
		Job->ToWait.At(T, Out);
	}
	else
	{
		const std::map<long long, FTrip>::const_iterator Found = Trips.find(Job->Trip);
		const double WX = Wait[Seat * 2], WY = Wait[Seat * 2 + 1];
		const double Stagger = BoardDelay(Job->Sequence);
		if (Found == Trips.end() || !Found->second.bPlanned || T < Found->second.TBoard + Stagger)
		{
			Stand(WX, WY, std::atan2(-YardSide[1], -YardSide[0]) * 180.0 / Pi);
		}
		else
		{
			const FTrip& Trip = Found->second;
			FWalk In;
			In.P = {WX, WY, Ride[0], Ride[1]};
			In.Speed = WalkSpeed;
			In.T0 = Trip.TBoard + Stagger;
			if (T < In.End())
			{
				In.At(T, Out);
			}
			else if (T < Trip.TAlight + 1.5 * static_cast<double>(Seat))
			{
				return;                                     // 셔틀 안
			}
			else
			{
				const FWalk Back = WalkBack(*Job, Trip);
				if (T < Back.End())
				{
					Back.At(T, Out);
				}
				else
				{
					Stand(Standby[Spot * 2], Standby[Spot * 2 + 1], 90.0);
				}
			}
		}
	}
	Out.Z = Ground.Height(Out.X, Out.Y);
}

void FYardFlow::Evaluate(double T, FYardFrame& Out) const
{
	Out.Cars.clear();
	Out.Robots.assign(Homes.size() * 2, FYardRobotState());
	Out.Shuttles.assign(static_cast<size_t>(std::max(ShuttleCount, 0)), FYardBody());
	Out.Drivers.assign(static_cast<size_t>(std::max(DriverCount, 0)), FYardDriverState());
	Out.ParkedStamp = 0;
	if (!bReady)
	{
		return;
	}
	for (size_t I = Jobs.size(); I-- > 0;)
	{
		const FJob& Job = Jobs[I];
		if (Job.TOff > T)
		{
			continue;
		}
		if (Job.TOff < T - MaxSpan)
		{
			break;
		}
		if (T < Job.TDrop)
		{
			Out.Cars.emplace_back();
			CarAt(Job, T, Out.Cars.back());
		}
	}
	for (size_t I = Moves.size(); I-- > 0;)                  // 칸에서 꺼낸 차: 옮겨 세우는 차와 배로 가는 차
	{
		const FJob& Move = Moves[I];
		if (MoveEnd[I] < T)
		{
			break;
		}
		if (T >= Move.TLift && T < Move.TDrop)
		{
			Out.Cars.emplace_back();
			MoveCarAt(Move, T, Out.Cars.back());
		}
	}
	for (size_t P = 0; P < Homes.size(); ++P)
	{
		FKey Key;
		Key.X = Homes[P].X;
		Key.Y = Homes[P].Y;
		const std::vector<int>& List = PairJobs[P];
		double Z = 0.0, Rise = 0.0;
		bool bZ = false;
		for (size_t I = List.size(); I-- > 0;)
		{
			const FJob& Job = Work(List[I]);
			if (Job.TStart <= T)
			{
				if (T <= Job.TFree)
				{
					PoseOf(Job, T, Key);
					bZ = Slope(Job, T, Key, Z, Rise);
				}
				break;
			}
		}
		const double C = std::cos(Radians(Key.Yaw)), S = std::sin(Radians(Key.Yaw));
		for (int Side = 0; Side < 2; ++Side)
		{
			FYardRobotState& R = Out.Robots[P * 2 + static_cast<size_t>(Side)];
			const double Off = Side == 0 ? AxleHalf : -AxleHalf;
			R.X = Key.X + C * Off;
			R.Y = Key.Y + S * Off;
			R.Z = bZ ? Z + Rise * Off : Ground.Height(R.X, R.Y);
			R.Pitch = bZ ? std::atan(Rise) * 180.0 / Pi : 0.0;
			R.Yaw = Key.Yaw;
			R.Arm = Key.Arm;
			R.bVisible = true;
		}
	}
	for (int S = 0; S < ShuttleCount; ++S)
	{
		ShuttleAt(S, T, Out.Shuttles[static_cast<size_t>(S)]);
	}
	for (int D = 0; D < DriverCount; ++D)
	{
		DriverAt(D, T, Out.Drivers[static_cast<size_t>(D)]);
	}
	const int Dropped = static_cast<int>(std::upper_bound(DropTimes.begin(), DropTimes.end(), T) - DropTimes.begin());
	const int Lifted = static_cast<int>(std::upper_bound(LiftTimes.begin(), LiftTimes.end(), T) - LiftTimes.begin());
	Out.ParkedStamp = ((Dropped + Lifted) & 0x7FFFF) * 4096 + (Releases & 4095) + 1;
}

void FYardFlow::Parked(double T, std::vector<FYardParked>& Out) const
{
	Out.clear();
	for (const FStay& Stay : Stays)
	{
		if (Stay.TIn <= T && T < Stay.TOut)
		{
			const FYardSlot& Slot = (*SlotList)[static_cast<size_t>(Stay.Slot)];
			FYardParked P;
			P.Sequence = Stay.Sequence;
			P.Slot = Stay.Slot;
			P.X = Slot.X;
			P.Y = Slot.Y;
			P.Z = Ground.Height(Slot.X, Slot.Y);
			P.Yaw = Slot.Yaw;
			Out.push_back(P);
		}
	}
	for (const FDeckStay& Stay : Aboard)
	{
		if (Stay.TIn <= T && T < Stay.TOut)
		{
			const FShip& Ship = LoadShips[static_cast<size_t>(Stay.Ship)];
			FYardParked P;
			P.Sequence = Stay.Sequence;
			P.Ship = Stay.Ship;
			DeckSpot(Ship, Stay.Lane, Stay.Index, P.X, P.Y, P.Z);
			P.Yaw = Ship.Yaw;
			Out.push_back(P);
		}
	}
}

std::string FYardFlow::AccessCsv() const
{
	std::string Out = "slot,aisle_side,aisle_y_m,rows_to_pass,default_order\n";
	char Line[160];
	for (size_t I = 0; I < Order.size(); ++I)
	{
		const int Slot = Order[I];
		const FAccess& A = Access[static_cast<size_t>(Slot)];
		const FColumn& Col = Columns[static_cast<size_t>(A.Column)];
		const int Pass = A.bFromNorth ? static_cast<int>(Col.Rows.size()) - 1 - A.Index : A.Index;
		std::snprintf(Line, sizeof(Line), "%s,%s,%.2f,%d,%d\n", (*SlotList)[static_cast<size_t>(Slot)].Id.c_str(), A.bFromNorth ? "N" : "S",
			A.bFromNorth ? Col.NorthAisle : Col.SouthAisle, Pass, static_cast<int>(I));
		Out += Line;
	}
	return Out;
}

// ---------------------------------------------------------------- 검사

int FYardFlow::Check(double T0, double T1, double Step, std::string& Report) const
{
	struct FItem
	{
		FYardRect Rect;
		int Kind = 0;                                      // 0 차, 1 로봇, 2 셔틀, 3 작업자, 4 세워 둔 차
		long long Id = 0, Owner = Free;                    // Owner: 같이 움직이는 차의 순번
	};
	static const char* Names[] = {"차", "로봇", "셔틀", "작업자", "주차된 차"};
	int Bad = 0, Lines = 0;
	FYardFrame Frame;
	std::vector<FYardParked> Still;
	std::vector<FItem> Items, Fixed;
	int Stamp = -1;
	for (double T = T0; T <= T1; T += Step)
	{
		Evaluate(T, Frame);
		if (Frame.ParkedStamp != Stamp)
		{
			Stamp = Frame.ParkedStamp;
			Parked(T, Still);
			Fixed.clear();
			for (const FYardParked& P : Still)
			{
				FItem Item;
				Item.Rect = {P.X, P.Y, P.Yaw, 2.645, 1.02, P.Z};
				Item.Kind = 4;
				Item.Id = P.Sequence;
				Fixed.push_back(Item);
			}
		}
		Items.clear();
		for (const FYardCarState& C : Frame.Cars)
		{
			FItem Item;
			Item.Rect = {C.X, C.Y, C.Yaw, 2.645, 1.02, C.Z};
			Item.Id = Item.Owner = C.Sequence;
			Items.push_back(Item);
		}
		for (size_t R = 0; R < Frame.Robots.size(); ++R)
		{
			FItem Item;
			Item.Rect = {Frame.Robots[R].X, Frame.Robots[R].Y, Frame.Robots[R].Yaw, 0.57, 0.60 + 0.44 * Frame.Robots[R].Arm, Frame.Robots[R].Z};
			Item.Kind = 1;
			Item.Id = static_cast<long long>(R);
			const std::vector<int>& List = PairJobs[R / 2];
			for (size_t I = List.size(); I-- > 0;)
			{
				const FJob& Job = Work(List[I]);
				if (Job.TStart <= T)
				{
					Item.Owner = T <= Job.TFree ? Job.Sequence : Free;
					break;
				}
			}
			Items.push_back(Item);
		}
		for (size_t S = 0; S < Frame.Shuttles.size(); ++S)
		{
			if (Frame.Shuttles[S].bVisible)
			{
				FItem Item;
				Item.Rect = {Frame.Shuttles[S].X, Frame.Shuttles[S].Y, Frame.Shuttles[S].Yaw, 2.36, 0.94};
				Item.Kind = 2;
				Item.Id = static_cast<long long>(S);
				Items.push_back(Item);
			}
		}
		for (size_t D = 0; D < Frame.Drivers.size(); ++D)
		{
			if (Frame.Drivers[D].bVisible)
			{
				FItem Item;
				Item.Rect = {Frame.Drivers[D].X, Frame.Drivers[D].Y, 0.0, 0.25, 0.25};
				Item.Kind = 3;
				Item.Id = static_cast<long long>(D);
				Items.push_back(Item);
			}
		}
		const auto Hit = [&](const FItem& A, const FItem& B)
		{
			++Bad;
			if (Lines < 20)
			{
				char Line[240];
				std::snprintf(Line, sizeof(Line), "t=%.1f  %s %lld (%.1f, %.1f) x %s %lld (%.1f, %.1f)\n", T, Names[A.Kind], A.Id, A.Rect.X, A.Rect.Y,
					Names[B.Kind], B.Id, B.Rect.X, B.Rect.Y);
				Report += Line;
				++Lines;
			}
		};
		for (size_t I = 0; I < Items.size(); ++I)
		{
			const FItem& A = Items[I];
			for (size_t J = I + 1; J < Items.size(); ++J)
			{
				const FItem& B = Items[J];
				const bool bSame = A.Owner != Free && A.Owner == B.Owner;      // 차와 그 차를 든 로봇, 같은 조의 두 로봇
				const bool bPair = A.Kind == 1 && B.Kind == 1 && A.Id / 2 == B.Id / 2;
				if (!bSame && !bPair && Overlap(A.Rect, B.Rect))
				{
					Hit(A, B);
				}
			}
			for (const FItem& B : Fixed)
			{
				if (A.Owner != B.Id && Overlap(A.Rect, B.Rect))               // 방금 내려놓은 차 밑의 로봇은 겹친 것이 아니다
				{
					Hit(A, B);
				}
			}
		}
	}
	return Bad;
}
}
