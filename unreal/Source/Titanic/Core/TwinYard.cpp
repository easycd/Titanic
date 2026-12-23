#include "TwinYard.h"

#include "TwinMath.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <limits>
#include <unordered_map>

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

const JValue& At(const JValue& V, size_t I)
{
	return V[I];
}

void InsertSorted(std::vector<double>& Sorted, double T)
{
	Sorted.insert(std::upper_bound(Sorted.begin(), Sorted.end(), T), T);
}

// T 가 Sorted 의 어느 시각과도 Need 초 안으로 붙지 않으려면 얼마나 미뤄야 하는가. 이미 떨어져 있으면 0
double Clearance(const std::vector<double>& Sorted, double T, double Need)
{
	const std::vector<double>::const_iterator It = std::lower_bound(Sorted.begin(), Sorted.end(), T - Need + 1e-6);
	return It != Sorted.end() && *It < T + Need - 1e-6 ? *It + Need - T : 0.0;
}

// 자리를 쓰는 시간대 (시작, 끝) 가 시작 순서로 놓였을 때, T 부터 Need 초를 비워 쓸 수 있는 가장 이른 시각
double FreeFrom(const std::vector<std::pair<double, double>>& Use, double T, double Need)
{
	for (const std::pair<double, double>& U : Use)
	{
		if (T + Need <= U.first)
		{
			break;
		}
		T = std::max(T, U.second);
	}
	return T;
}

// [A, B] 와 겹치는 시간대가 있으면 그 끝. 없으면 음의 무한대
double BlockedUntil(const std::vector<std::pair<double, double>>& Use, double A, double B)
{
	double End = -Never;
	for (const std::pair<double, double>& U : Use)
	{
		if (U.first < B && U.second > A)
		{
			End = std::max(End, U.second);
		}
	}
	return End;
}

const double BayNeed = 20.0;                               // 인계 자리에 서서 로봇에 들릴 때까지 보통 걸리는 시간
const double CrossGap = 7.0;                               // 차로를 건너는 차와 그 차로를 가는 셔틀 사이에 두는 시간
const double RobotGap = 4.0;                               // 완성차 도로를 건너는 로봇과 그 도로를 달리는 차 사이에 두는 시간
const double CrossReach = 8.0;                             // 건너는 곳에서 이만큼 안에 있으면 도로 위로 본다 (m)

// T 가 시간대 가운데 하나에 Need 초 안으로 붙으면 그 시간대를 벗어나기까지 미룰 시간. 아니면 0
double ClearOf(const std::vector<std::pair<double, double>>& Use, double T, double Need)
{
	double Hold = 0.0;
	for (const std::pair<double, double>& U : Use)
	{
		if (T > U.first - Need && T < U.second + Need)
		{
			Hold = std::max(Hold, U.second + Need - T);
		}
	}
	return Hold;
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
	RoadLane = F["load_lane"].AsNum(1.6);
	Headway = F["headway"].AsNum(10.0);

	// 인계 구역: 자리, 로봇 대기 자리, 통로로 가는 길
	Hubs.clear();
	Bays.clear();
	Homes.clear();
	BayHub.clear();
	PairHub.clear();
	BayEv.clear();
	Crossings.clear();
	const auto AddCrossing = [this](const JValue& P)
	{
		if (P.Size() < 2)
		{
			return -1;
		}
		FCrossing C;
		C.X = At(P, 0).AsNum();
		C.Y = At(P, 1).AsNum();
		Crossings.push_back(C);
		return static_cast<int>(Crossings.size()) - 1;
	};
	const auto AddPoses = [](const JValue& List, std::vector<FVec3>& Out)
	{
		for (size_t I = 0; I < List.Size(); ++I)
		{
			FVec3 V;
			V.X = At(List[I], 0).AsNum();
			V.Y = At(List[I], 1).AsNum();
			V.Z = At(List[I], 2).AsNum();
			Out.push_back(V);
		}
	};
	const JValue& JHubs = F["hubs"];
	for (size_t H = 0; H < JHubs.Size(); ++H)
	{
		const JValue& J = JHubs[H];
		FHub Hub;
		Hub.Id = J["id"].AsStr();
		Hub.ServiceX = J["service_x"].AsNum();
		Hub.CorridorSouth = At(J["corridor"], 0).AsNum();
		Hub.CorridorNorth = At(J["corridor"], 1).AsNum();
		Hub.FirstBay = static_cast<int>(Bays.size());
		AddPoses(J["bays"], Bays);
		Hub.NumBays = static_cast<int>(Bays.size()) - Hub.FirstBay;
		Hub.FirstPair = static_cast<int>(Homes.size());
		AddPoses(J["homes"], Homes);
		Hub.NumPairs = static_cast<int>(Homes.size()) - Hub.FirstPair;
		if (Hub.NumBays < 1 || Hub.NumPairs < 1)
		{
			Error = "인계 구역에 자리나 로봇 대기 자리가 없다: " + Hub.Id;
			return false;
		}
		BayHub.resize(Bays.size(), static_cast<int>(H));
		PairHub.resize(Homes.size(), static_cast<int>(H));
		BayEv.resize(Bays.size(), 0);
		for (size_t I = 0; I < J["ev"].Size(); ++I)
		{
			const int B = J["ev"][I].AsInt(-1);
			if (B >= 0 && B < Hub.NumBays)
			{
				BayEv[static_cast<size_t>(Hub.FirstBay + B)] = 1;
			}
		}
		for (int B = 0; B < Hub.NumBays; ++B)
		{
			Hub.BayY += Bays[static_cast<size_t>(Hub.FirstBay + B)].Y / Hub.NumBays;
		}
		if (J["leave"].Size() >= 2)
		{
			Hub.bLeave = true;
			Hub.Leave[0] = At(J["leave"], 0).AsNum();
			Hub.Leave[1] = At(J["leave"], 1).AsNum();
		}
		Hub.Cross = AddCrossing(J["cross"]);
		Hubs.push_back(Hub);
	}

	// 차가 나오는 공장과 인계 자리마다 달리는 길
	Sources.clear();
	const JValue& JSources = F["sources"];
	for (size_t S = 0; S < JSources.Size(); ++S)
	{
		const JValue& J = JSources[S];
		FSource Src;
		Src.Id = J["id"].AsStr();
		Src.Name = J["name"].AsStr();
		Src.Model = J["model"].AsStr();
		Src.Wmi = J["wmi"].AsStr();
		Src.Vds = J["vds"].AsStr();
		Src.Plant = J["plant"].AsStr();
		Src.Takt = J["takt"].AsNum(0.0);
		Src.Board = J["board"].AsNum(3.0);
		Src.bDrivers = J["drivers"].AsBool(false);
		for (size_t I = 0; I < 3; ++I)
		{
			Src.Door[I] = J["door"][I].AsNum();
		}
		for (const FHub& Hub : Hubs)
		{
			for (int B = 0; B < Hub.NumBays; ++B)
			{
				Src.Drive.push_back(Ground.Path("drive_" + Src.Id + "_" + Hub.Id + std::to_string(B)));
				if (Src.Drive.back().IsEmpty())
				{
					Error = "yard_ground.json 에 인계 자리로 가는 길이 없다: " + Src.Id + " -> " + Hub.Id;
					return false;
				}
			}
		}
		Src.Cross = AddCrossing(J["cross"]);
		Sources.push_back(std::move(Src));
	}
	ShuttlePath = Ground.Path("shuttle");
	if (Hubs.empty() || Sources.empty() || ShuttlePath.IsEmpty())
	{
		Error = "인계 구역, 공장, 셔틀 길 가운데 빠진 것이 있다";
		return false;
	}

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
		CarToMerge = Sources[0].Drive[0].Nearest(X, Y);
	}
	// 같은 차로를 달리는 것끼리는 기준점을 지나는 시각으로 간격을 잰다. 맞은편 차로를 건너는 곳은 셔틀이 지나는 시각과 견준다
	const double RefX = At(F["ref"], 0).AsNum(), RefY = At(F["ref"], 1).AsNum();
	for (FSource& Src : Sources)
	{
		Src.ToRef = TimeToReach(Src.Drive[0].Nearest(RefX, RefY), DriveSpeed, DriveAccel);
		if (Src.Cross >= 0)
		{
			const FCrossing& C = Crossings[static_cast<size_t>(Src.Cross)];
			Src.CrossT = TimeToReach(Src.Drive[0].Nearest(C.X, C.Y), DriveSpeed, DriveAccel);
		}
	}
	ShuttleToRef = TimeToReach(ShuttlePath.Nearest(RefX, RefY) - FactoryStop, ShuttleSpeed, ShuttleAccel);
	for (FCrossing& C : Crossings)
	{
		C.ShuttleT = TimeToReach(ShuttlePath.Nearest(C.X, C.Y), ShuttleSpeed, ShuttleAccel);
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
			for (size_t K = 0; K < JL["back"].Size(); ++K)
			{
				const JValue& P = JL["back"][K];
				Level.Back.push_back({P[static_cast<size_t>(0)].AsNum(), P[static_cast<size_t>(1)].AsNum(), Ship.Z + P[static_cast<size_t>(2)].AsNum()});
			}
			if (Level.Back.size() != Level.Route.size())
			{
				Level.Back = Level.Route;                       // 내려오는 줄이 없는 배: 한 줄을 같이 쓴다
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

	// 주차장. 선적 도로로 건너가는 주차장은 그 도로가 통로 위를 가는 구간을 찾아 둔다
	Lots.clear();
	const JValue& Zones = Yard["zones"];
	const JValue& JRoad = F["road"];
	RoadAisle = JRoad["aisle"].AsNum();
	LoadHub = 0;
	RoadLot = -1;
	for (size_t Z = 0; Z < Zones.Size(); ++Z)
	{
		FLot Lot;
		Lot.Id = Zones[Z]["id"].AsStr();
		Lot.Yaw = Zones[Z]["yaw"].AsNum();
		Lot.C = std::cos(Radians(Lot.Yaw));
		Lot.S = std::sin(Radians(Lot.Yaw));
		Lot.bRoad = Lot.Id == JRoad["lot"].AsStr();
		Lot.LinkIn = Ground.Path("link_" + Lot.Id + "_in");
		Lot.LinkOut = Ground.Path("link_" + Lot.Id + "_out");
		for (size_t H = 0; H < Hubs.size(); ++H)
		{
			if (Hubs[H].Id == Zones[Z]["hub"].AsStr())
			{
				Lot.Hub = static_cast<int>(H);
			}
			if (Hubs[H].Id == JRoad["hub"].AsStr())
			{
				LoadHub = static_cast<int>(H);
			}
		}
		if (!Lot.bRoad && std::fabs(Lot.Yaw) > 0.01)
		{
			Error = "인계 구역 옆 주차장의 띠가 동서 방향이 아니다 (로봇 동선은 그 방향만 다룬다): " + Lot.Id;
			return false;
		}
		Lots.push_back(Lot);
	}
	RoadSide[0] = RoadSide[1] = FRoadSide();
	// 곧은 구간의 끝 S 에서 Dir 쪽으로 모퉁이를 지나 다시 곧아지는 곳
	const auto PastCorner = [](const FRoadPath& Path, double S, double Dir)
	{
		const auto Heading = [&Path](double At)
		{
			double X0 = 0.0, Y0 = 0.0, X1 = 0.0, Y1 = 0.0, Z = 0.0;
			Path.Point(std::max(At - 0.5, 0.0), X0, Y0, Z);
			Path.Point(std::min(At + 0.5, Path.Length()), X1, Y1, Z);
			return std::atan2(Y1 - Y0, X1 - X0) * 180.0 / Pi;
		};
		const double Before = Heading(S - Dir * 3.0);
		for (double At = S + Dir; At > 1.0 && At < Path.Length() - 1.0 && std::fabs(At - S) < 60.0; At += Dir)
		{
			if (std::fabs(WrapDeg(Heading(At) - Before)) > 20.0 && std::fabs(WrapDeg(Heading(At) - Heading(At - Dir))) < 0.5)
			{
				return At;
			}
		}
		return std::min(std::max(S + Dir * 16.0, 0.0), Path.Length());
	};
	for (size_t L = 0; L < Lots.size(); ++L)
	{
		const FLot& Lot = Lots[L];
		if (!Lot.bRoad)
		{
			continue;
		}
		// 길에서 통로의 차로 위에 곧게 놓인 가장 긴 구간
		const auto Straight = [&Lot](const FRoadPath& Path, double LaneV, double& S0, double& S1, double& U0, double& U1)
		{
			double Best = 0.0;
			size_t From = 0;
			bool bOn = false;
			for (size_t I = 0; I <= Path.Num(); ++I)
			{
				double X = 0.0, Y = 0.0, Z = 0.0;
				bool bHere = false;
				if (I < Path.Num())
				{
					Path.Get(I, X, Y, Z);
					bHere = std::fabs(-X * Lot.S + Y * Lot.C - LaneV) < 0.08;
				}
				if (bHere && !bOn)
				{
					From = I;
				}
				if (!bHere && bOn && Path.ArcOf(I - 1) - Path.ArcOf(From) > Best)
				{
					Best = Path.ArcOf(I - 1) - Path.ArcOf(From);
					S0 = Path.ArcOf(From);
					S1 = Path.ArcOf(I - 1);
					Path.Get(From, X, Y, Z);
					U0 = X * Lot.C + Y * Lot.S;
					Path.Get(I - 1, X, Y, Z);
					U1 = X * Lot.C + Y * Lot.S;
				}
				bOn = bHere;
			}
			return Best;
		};
		for (size_t I = 0; I < LoadShips.size(); ++I)
		{
			for (int Side = 0; Side < 2; ++Side)
			{
				const double Dir = Side == 0 ? 1.0 : -1.0;         // 동쪽으로 가는 차로가 통로의 남쪽이다
				FRoadSide Found;
				Found.Ship = static_cast<int>(I);
				if (Straight(LoadShips[I].In, RoadAisle - Dir * RoadLane, Found.InS0, Found.InS1, Found.InU0, Found.InU1) > 20.0
					&& (Found.InU1 - Found.InU0) * Dir > 0.0
					&& Straight(LoadShips[I].Out, RoadAisle + Dir * RoadLane, Found.OutS0, Found.OutS1, Found.OutU0, Found.OutU1) > 20.0)
				{
					Found.InTurn = PastCorner(LoadShips[I].In, Found.InS1, 1.0);
					Found.OutTurn = PastCorner(LoadShips[I].Out, Found.OutS0, -1.0);
					RoadSide[Side] = Found;
					RoadLot = static_cast<int>(L);
				}
			}
		}
	}
	RoadSplit = RoadSide[0].Ship >= 0 && RoadSide[1].Ship >= 0 ? (RoadSide[0].InU0 + RoadSide[1].InU0) / 2
		: RoadSide[0].Ship >= 0 ? -Never : Never;
	// 배에 실을 수 있는 주차장: 선적 도로가 시작되는 인계 구역 옆, 그 도로가 통로 위를 가는 곳, 그 통로까지 건너가는 길이 있는 곳
	bool bEveryShip = RoadLot >= 0;                         // 통로에서 모든 배로 가는 길을 찾았다
	for (size_t I = 0; I < LoadShips.size(); ++I)
	{
		bEveryShip = bEveryShip && (RoadSide[0].Ship == static_cast<int>(I) || RoadSide[1].Ship == static_cast<int>(I));
	}
	bool bAnyLoad = false;
	for (FLot& Lot : Lots)
	{
		const bool bLink = !Lot.LinkIn.IsEmpty() && !Lot.LinkOut.IsEmpty();
		if (bLink && RoadLot >= 0)
		{
			double X = 0.0, Y = 0.0, Z = 0.0;
			Lot.LinkIn.Get(Lot.LinkIn.Num() - 1, X, Y, Z);
			Lot.LinkU = X * Lots[static_cast<size_t>(RoadLot)].C + Y * Lots[static_cast<size_t>(RoadLot)].S;
		}
		Lot.bLoad = !LoadShips.empty() && (Lot.bRoad ? bEveryShip && Lot.Hub == LoadHub : bLink ? bEveryShip : Lot.Hub == LoadHub);
		const JValue& JLinks = JLoad["links"];
		for (size_t I = 0; I < JLinks.Size(); ++I)
		{
			const JValue& JC = JLinks[I]["cross"];
			if (JLinks[I]["lot"].AsStr() != Lot.Id || JC.Size() < 2)
			{
				continue;
			}
			Lot.bCross = true;
			for (size_t K = 0; K < 2; ++K)
			{
				Lot.CrossOut[K] = JC[static_cast<size_t>(0)][K].AsNum();
				Lot.CrossBack[K] = JC[static_cast<size_t>(1)][K].AsNum();
			}
			Lot.ShuttleOutT = TimeToReach(ShuttlePath.Nearest(Lot.CrossBack[0], Lot.CrossBack[1]), ShuttleSpeed, ShuttleAccel);
			Lot.ShuttleBackT = TimeToReach(ShuttlePath.Nearest(Lot.CrossOut[0], Lot.CrossOut[1]) - FactoryStop, ShuttleSpeed, ShuttleAccel);
		}
		bAnyLoad = bAnyLoad || Lot.bLoad;
	}

	// 열마다 칸을 남쪽부터 줄 세우고, 어느 통로에서 들어갈지 정한다
	Columns.clear();
	Access.assign(YardSlots.size(), FAccess());
	std::map<std::string, int> ColumnOf;
	for (size_t I = 0; I < YardSlots.size(); ++I)
	{
		const FYardSlot& Slot = YardSlots[I];
		const std::string Key = Slot.Zone + "/" + std::to_string(Slot.Column);
		const std::map<std::string, int>::iterator Found = ColumnOf.find(Key);
		int C = Found == ColumnOf.end() ? -1 : Found->second;
		if (C < 0)
		{
			C = static_cast<int>(Columns.size());
			ColumnOf[Key] = C;
			Columns.emplace_back();
			Columns.back().Lot = -1;
			for (size_t L = 0; L < Lots.size(); ++L)
			{
				if (Lots[L].Id == Slot.Lot)
				{
					Columns.back().Lot = static_cast<int>(L);
				}
			}
			if (Columns.back().Lot < 0)
			{
				Error = "칸의 주차장을 모른다: " + Slot.Id;
				return false;
			}
		}
		Columns[static_cast<size_t>(C)].Rows.push_back(static_cast<int>(I));
		Access[I].Column = C;
	}
	struct FOrderKey
	{
		double Cost;
		int Depth, Slot;
	};
	std::vector<FOrderKey> Keys;
	LoadSlots = 0;
	for (size_t CI = 0; CI < Columns.size(); ++CI)
	{
		FColumn& Col = Columns[CI];
		const FLot& Lot = Lots[static_cast<size_t>(Col.Lot)];
		const FHub& Hub = Hubs[static_cast<size_t>(Lot.Hub)];
		const auto V = [&YardSlots, &Lot](int Slot) { return -YardSlots[static_cast<size_t>(Slot)].X * Lot.S + YardSlots[static_cast<size_t>(Slot)].Y * Lot.C; };
		std::sort(Col.Rows.begin(), Col.Rows.end(), [&V](int A, int B) { return V(A) < V(B); });
		const FYardSlot& First = YardSlots[static_cast<size_t>(Col.Rows.front())];
		Col.U = First.X * Lot.C + First.Y * Lot.S;
		const JValue& JBands = Zones[static_cast<size_t>(Col.Lot)]["bands"];
		for (size_t B = 0; B < JBands.Size(); ++B)
		{
			const JValue& J = JBands[B];
			if (J["id"].AsInt() != First.Band)
			{
				continue;
			}
			Col.bSouth = !J["south"].IsNull() && std::fabs(V(Col.Rows.front()) - Pitch / 2 - J["v0"].AsNum()) < 0.3;
			Col.bNorth = !J["north"].IsNull() && std::fabs(V(Col.Rows.back()) + Pitch / 2 - J["v1"].AsNum()) < 0.3;
			Col.SouthAisle = J["south"].AsNum();
			Col.NorthAisle = J["north"].AsNum();
		}
		const FRoadSide& Side = RoadSide[Col.U >= RoadSplit ? 0 : 1];
		if (Lot.bRoad && (Side.Ship < 0 || Lot.Hub != LoadHub))
		{
			Col.bSouth = Col.bNorth = false;                    // 건너갈 길이 없다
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
			const double Aisle = A.bFromNorth ? Col.NorthAisle : Col.SouthAisle;
			// 인계 자리에서 그 열 앞까지 로봇이 가는 거리. 가까운 열부터 채운다
			const double Cost = Lot.bRoad ? Side.InS0 + std::fabs(Col.U - Side.InU0) + 60.0 : std::fabs(Aisle - Hub.BayY) + std::fabs(Col.U - Hub.CorridorNorth);
			Keys.push_back({Cost, Depth, Col.Rows[static_cast<size_t>(I)]});
			LoadSlots += Lot.bLoad ? 1 : 0;
		}
	}
	std::sort(Keys.begin(), Keys.end(), [](const FOrderKey& A, const FOrderKey& B)
	{
		if (std::fabs(A.Cost - B.Cost) > 0.01)
		{
			return A.Cost < B.Cost;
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
		Error = "로봇이 닿을 수 있는 칸이 없다";
		return false;
	}
	if (!bAnyLoad)
	{
		LoadShips.clear();                                  // 실을 차를 꺼낼 주차장이 없다
	}
	bReady = true;
	Reset();
	return true;
}

void FYardFlow::Reset()
{
	Jobs.clear();
	QueuedAt.clear();
	Stalls.clear();
	EvJobs.clear();
	JobIndex.clear();
	JobsKept = MovesKept = 0;
	Trips.clear();
	FirstSequence = 0;
	Held.assign(SlotList ? SlotList->size() : 0, Free);
	PairJobs.assign(Homes.size(), std::vector<int>());
	DriverJobs.assign(static_cast<size_t>(std::max(DriverCount, 0)), std::vector<int>());
	ShuttleTrips.assign(static_cast<size_t>(std::max(ShuttleCount, 0)), std::vector<long long>());
	PairFree.assign(Homes.size(), -Never);
	BayUse.assign(Bays.size(), std::vector<std::pair<double, double>>());
	ShuttleReady.assign(static_cast<size_t>(std::max(ShuttleCount, 0)), -Never);
	Passes.clear();
	MergeTimes.clear();
	bEvPass = false;
	LastEvPass = 0.0;
	for (FCrossing& C : Crossings)
	{
		C.Times.clear();
		C.Shuttles.clear();
	}
	for (FLot& Lot : Lots)
	{
		Lot.Pass.clear();
		Lot.Robots.clear();
	}
	for (FHub& Hub : Hubs)
	{
		Hub.Recent.clear();
		Hub.LoadClock = -Never;
		Hub.ParkTime = 0.0;
		Hub.ParkCount = Hub.Queued = Hub.Front = 0;
	}
	DropTimes.clear();
	MaxSpan = 0.0;
	Late = 0;
	std::fill(std::begin(LateBy), std::end(LateBy), 0);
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
		Ship.LastExit = Ship.LastDrop = Ship.RankDrop = Ship.OpenAt = -Never;
		Ship.RouteUse.clear();
		Ship.RouteLead.assign(Hubs.size(), 200.0);
		Ship.RouteSpan = 60.0;
		Ship.Rank = -(1 << 30);
	}
	Voyages = 0;
	Queue.clear();
	LoadNow = LastAboard = -Never;
	Waiting.assign(Columns.size(), 0);
	MoveSpan = 0.0;
	Loads = Rehandles = OutOfOrder = 0;
	Closed.assign(Held.size(), 0);
	NoPark.clear();
	Reserved.assign(Held.size(), 0);
	PairDown.assign(Homes.size(), std::make_pair(Never, -Never));
	SplitPark.assign(Hubs.size(), -1);
	SplitReloc.assign(Hubs.size(), 0);
	RelocQueue.clear();
	RelocNow = RelocProgress = RelocLastDrop = -Never;
	Relocated = RelocSkipped = 0;
	RelocWhy[0] = RelocWhy[1] = RelocWhy[2] = RelocWhy[3] = RelocWhy[4] = 0;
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
	if ((!Closed.empty() && Closed[static_cast<size_t>(Slot)] != 0) || (!Reserved.empty() && Reserved[static_cast<size_t>(Slot)] != 0))
	{
		return false;                                       // 사용 불가이거나 재배치로 잡아 둔 칸
	}
	if (!NoPark.empty() && NoPark[static_cast<size_t>(Slot)] != 0)
	{
		return false;                                       // 곧 사용 불가가 될 칸
	}
	if (!Reserved.empty() && !RelocQueue.empty() && Access[static_cast<size_t>(Slot)].Column >= 0)
	{
		// 재배치로 잡아 둔 칸이 있는 열에는 세우지 않는다. 그 앞을 막으면 재배치 차가 들어가지 못한다
		for (const int Row : Columns[static_cast<size_t>(Access[static_cast<size_t>(Slot)].Column)].Rows)
		{
			if (Reserved[static_cast<size_t>(Row)] != 0)
			{
				return false;
			}
		}
	}
	return Reach(Slot, true) || Reach(Slot, false);
}

int FYardFlow::DefaultSlot(int Source, double TOff) const
{
	// 차가 닿을 무렵에 인계 자리와 로봇이 비는 구역의 칸을 먼저 고른다.
	// 그리고 그때까지 앞차가 다 들어가지 않은 열은 피한다. 먼 공장의 차가 먼저 잡은 열에 가까운 공장의 차가 먼저 닿으면 기다려야 한다
	std::vector<char> Open(Hubs.size(), 1);
	std::vector<double> Arrive(Hubs.size(), Never);
	if (Source >= 0 && Source < NumSources())
	{
		const FSource& Src = Sources[static_cast<size_t>(Source)];
		bool bAny = false;
		for (size_t H = 0; H < Hubs.size(); ++H)
		{
			const FHub& Hub = Hubs[H];
			const double TArrive = TOff + Src.Board + TravelTime(Src.Drive[static_cast<size_t>(Hub.FirstBay)].Length(), DriveSpeed, DriveAccel);
			double BayAt = Never, PairAt = Never;
			for (int B = Hub.FirstBay; B < Hub.FirstBay + Hub.NumBays; ++B)
			{
				if ((BayEv[static_cast<size_t>(B)] != 0) == Src.bDrivers)
				{
					BayAt = std::min(BayAt, FreeFrom(BayUse[static_cast<size_t>(B)], TArrive, BayNeed));
				}
			}
			const int Count = Hub.Queued > 0 ? std::min(Hub.NumPairs, ParkingPairs(static_cast<int>(H))) : Hub.NumPairs - RelocHold(static_cast<int>(H));
			for (int P = Hub.FirstPair; P < Hub.FirstPair + Count; ++P)
			{
				PairAt = std::min(PairAt, PairFree[static_cast<size_t>(P)]);
			}
			Open[H] = BayAt <= TArrive + 10.0 && PairAt <= TArrive + 20.0;
			Arrive[H] = TArrive;
			bAny = bAny || Open[H];
		}
		if (!bAny)
		{
			Open.assign(Hubs.size(), 1);
		}
	}
	int Other = -1, Busy = -1;
	for (const int Slot : Order)
	{
		if (!CanPark(Slot))
		{
			continue;
		}
		const int Column = Access[static_cast<size_t>(Slot)].Column;
		const FColumn& Col = Columns[static_cast<size_t>(Column)];
		const size_t Hub = static_cast<size_t>(Lots[static_cast<size_t>(Col.Lot)].Hub);
		if (!Open[Hub] || ColumnBusy[static_cast<size_t>(Column)] > Arrive[Hub] + 30.0)
		{
			Busy = Busy < 0 ? Slot : Busy;
			continue;
		}
		// 선적하는 동안에는 실을 차가 남은 열 앞을 막지 않는다
		if (Queue.empty() || Waiting[static_cast<size_t>(Column)] == 0)
		{
			return Slot;
		}
		Other = Other < 0 ? Slot : Other;
	}
	return Other >= 0 ? Other : Busy;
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
	const std::map<long long, int>::const_iterator Found = JobIndex.find(Sequence);
	return Found == JobIndex.end() ? nullptr : &Jobs[static_cast<size_t>(Found->second)];
}

int FYardFlow::SourceOf(long long Sequence) const
{
	const FJob* Job = JobOf(Sequence);
	return Job ? Job->Source : -1;
}

int FYardFlow::PairOf(long long Sequence) const
{
	const FJob* Job = JobOf(Sequence);
	return Job && Job->Slot >= 0 ? Job->Pair : -1;
}

std::string FYardFlow::BayName(int Index) const
{
	if (Index < 0 || Index >= NumBays())
	{
		return std::string();
	}
	const FHub& Hub = Hubs[static_cast<size_t>(BayHub[static_cast<size_t>(Index)])];
	return Hub.Id + std::to_string(Index - Hub.FirstBay + 1);
}

bool FYardFlow::CanLoadFrom(int Slot) const
{
	if (Slot < 0 || Slot >= static_cast<int>(Access.size()) || Access[static_cast<size_t>(Slot)].Column < 0)
	{
		return false;
	}
	return Lots[static_cast<size_t>(Columns[static_cast<size_t>(Access[static_cast<size_t>(Slot)].Column)].Lot)].bLoad;
}

int FYardFlow::NumFreeLoadSlots() const
{
	int N = 0;
	for (size_t I = 0; I < Held.size(); ++I)
	{
		N += Held[I] == Free && CanLoadFrom(static_cast<int>(I)) ? 1 : 0;
	}
	return N;
}

void FYardFlow::Forget(double T)
{
	for (; JobsKept < Jobs.size() && Jobs[JobsKept].TFree < T; ++JobsKept)
	{
		Jobs[JobsKept].Prints.Drop();
	}
	for (; MovesKept < Moves.size() && Moves[MovesKept].TFree < T; ++MovesKept)
	{
		Moves[MovesKept].Prints.Drop();
	}
}

// ---------------------------------------------------------------- 일정 짜기

double FYardFlow::CrossTime(const FLot& Lot, const FRoadPath& Path) const
{
	if (!Lot.bCross)
	{
		return -1.0;
	}
	const double S = Path.Nearest(Lot.CrossOut[0], Lot.CrossOut[1]);
	double X = 0.0, Y = 0.0, Z = 0.0;
	Path.Point(S, X, Y, Z);
	return std::hypot(X - Lot.CrossOut[0], Y - Lot.CrossOut[1]) < 3.0 ? TimeToReach(S, DriveSpeed, DriveAccel) : -1.0;
}

// 같은 차로의 앞뒤 차와 간격이 벌어지고, 맞은편 차로를 건널 때 셔틀과 마주치지 않는 가장 이른 출발 시각.
// 선적하러 완성차 도로를 건너는 로봇과도 마주치지 않아야 한다
double FYardFlow::ClearDeparture(const FSource& Src, int Hub, int Bay, double Depart) const
{
	const FCrossing* Entry = Hubs[static_cast<size_t>(Hub)].Cross >= 0 ? &Crossings[static_cast<size_t>(Hubs[static_cast<size_t>(Hub)].Cross)] : nullptr;
	const double EntryT = Entry ? TimeToReach(Src.Drive[static_cast<size_t>(Bay)].Nearest(Entry->X, Entry->Y), DriveSpeed, DriveAccel) : 0.0;
	const double MergeT = TimeToReach(CarToMerge, DriveSpeed, DriveAccel);
	for (int Try = 0; Try < 500; ++Try)
	{
		double Hold = Clearance(Passes, Depart + Src.ToRef, Headway);
		if (Src.bDrivers)
		{
			Hold = std::max(Hold, Clearance(MergeTimes, Depart + MergeT, Headway));
		}
		if (Src.Cross >= 0)
		{
			Hold = std::max(Hold, Clearance(Crossings[static_cast<size_t>(Src.Cross)].Shuttles, Depart + Src.CrossT, CrossGap));
		}
		if (Entry)
		{
			Hold = std::max(Hold, Clearance(Entry->Shuttles, Depart + EntryT, CrossGap));
		}
		for (const FLot& Lot : Lots)                        // 선적하러 건너가는 로봇
		{
			const double CrossT = CrossTime(Lot, Src.Drive[static_cast<size_t>(Bay)]);
			if (CrossT >= 0.0)
			{
				Hold = std::max(Hold, ClearOf(Lot.Robots, Depart + CrossT, RobotGap));
			}
		}
		if (Hold <= 0.0)
		{
			break;
		}
		Depart += Hold;
	}
	return Depart;
}

bool FYardFlow::Dispatch(const FParkingRequest& Request, double TOff, IParkingPlanner* Planner, std::vector<FYardEvent>& Events)
{
	if (!bReady || Request.Source < 0 || Request.Source >= NumSources() || JobIndex.count(Request.Sequence))
	{
		return false;
	}
	const FSource& Src = Sources[static_cast<size_t>(Request.Source)];
	const bool bDriven = Src.bDrivers;
	// 작업자와 셔틀 자리는 순번으로 나눈다. 그래서 작업자가 모는 차는 순번이 하나씩 늘어야 한다
	if (bDriven && !EvJobs.empty() && Request.Sequence != Jobs[static_cast<size_t>(EvJobs.back())].Sequence + 1)
	{
		return false;
	}
	if (bDriven && EvJobs.empty())
	{
		FirstSequence = Request.Sequence;
	}
	Forget(TOff - 600.0);

	FJob Job;
	Job.Sequence = Request.Sequence;
	Job.Source = Request.Source;
	Job.TOff = TOff;

	FParkingRequest Ask = Request;
	Ask.TArrive = TOff + Src.Board + TravelTime(Src.Drive[0].Length(), DriveSpeed, DriveAccel);
	int Slot = Planner ? Planner->ChooseSlot(Ask, *this) : -1;
	if (!CanPark(Slot))
	{
		Slot = DefaultSlot(Request.Source, TOff);
	}
	Job.Slot = Slot;
	const int HubIndex = Slot >= 0 ? Lots[static_cast<size_t>(Columns[static_cast<size_t>(Access[static_cast<size_t>(Slot)].Column)].Lot)].Hub : 0;
	FHub& Hub = Hubs[static_cast<size_t>(HubIndex)];

	// 그 구역의 인계 자리 가운데 가장 일찍 설 수 있는 자리로 간다. 자리가 비는 때에 맞춰, 차로의 앞뒤 차와 간격을 두고 출발한다.
	// 먼 공장의 차가 먼저 잡아 둔 자리라도 그 차가 닿기 전에 비울 수 있으면 가까운 공장의 차가 먼저 쓴다.
	// 로봇이 늦어 다음 차가 닿기 전에 못 비우면 그 차 뒤로 미뤄서 다시 짠다
	if (Slot >= 0)
	{
		Held[static_cast<size_t>(Slot)] = Job.Sequence;
	}
	const double Ready = TOff + Src.Board;
	std::vector<int> Mine;
	std::vector<double> Floor;
	for (int B = Hub.FirstBay; B < Hub.FirstBay + Hub.NumBays; ++B)
	{
		if ((BayEv[static_cast<size_t>(B)] != 0) == bDriven)
		{
			std::vector<std::pair<double, double>>& Use = BayUse[static_cast<size_t>(B)];
			Use.erase(std::remove_if(Use.begin(), Use.end(), [TOff](const std::pair<double, double>& U) { return U.second < TOff; }), Use.end());
			Mine.push_back(B);
			Floor.push_back(Ready + TravelTime(Src.Drive[static_cast<size_t>(B)].Length(), DriveSpeed, DriveAccel));
		}
	}
	if (Mine.empty())
	{
		return false;
	}
	bool bPlaced = false;
	double BayEnd = 0.0;
	for (int Try = 0; Try < 16 && !bPlaced; ++Try)
	{
		size_t Best = 0;
		double BestAt = Never;
		for (size_t I = 0; I < Mine.size(); ++I)
		{
			const double At = FreeFrom(BayUse[static_cast<size_t>(Mine[I])], Floor[I], BayNeed);
			if (At < BestAt)
			{
				Best = I;
				BestAt = At;
			}
		}
		Job.Bay = Mine[Best];
		const double DriveT = TravelTime(Src.Drive[static_cast<size_t>(Job.Bay)].Length(), DriveSpeed, DriveAccel);
		Job.TDepart = ClearDeparture(Src, HubIndex, Job.Bay, BestAt - DriveT);
		Job.TArrive = Job.TDepart + DriveT;
		if (Slot >= 0)
		{
			PlanRobot(Job);
		}
		else
		{
			Job.TLift = Job.TDrop = Job.TStart = Job.TFree = Job.TArrive + 30.0;    // 세울 칸이 없다. 인계 자리에서 치운 것으로 본다
		}
		BayEnd = Job.TLift + GripTime + 6.0;
		const double Blocked = BlockedUntil(BayUse[static_cast<size_t>(Job.Bay)], Job.TArrive, BayEnd);
		bPlaced = Blocked == -Never;
		Floor[Best] = std::max(Blocked, Floor[Best] + 1.0);
	}
	{
		std::vector<std::pair<double, double>>& Use = BayUse[static_cast<size_t>(Job.Bay)];
		const std::pair<double, double> Mark(Job.TArrive, BayEnd);
		Use.insert(std::upper_bound(Use.begin(), Use.end(), Mark), Mark);
	}
	const FRoadPath& Path = Src.Drive[static_cast<size_t>(Job.Bay)];
	if (!bPlaced || Slot < 0 || !Job.bClear)
	{
		++Late, ++LateBy[0];                                // 인계 자리가 겹치거나, 세울 칸이 없거나, 로봇이 비켜 갈 틈을 찾지 못했다
	}
	if (Job.TDepart - Ready > (bDriven ? std::max(TaktSec - Src.Board - 10.0, 0.0) : std::max(Src.Takt, 60.0)))
	{
		++Late, ++LateBy[1];                                // 다음 차가 나올 때까지 출구를 비우지 못했다
	}
	if (Slot >= 0)
	{
		const int Column = Access[static_cast<size_t>(Slot)].Column;
		PairFree[static_cast<size_t>(Job.Pair)] = Job.TFree + 1.0;
		ColumnBusy[static_cast<size_t>(Column)] = std::max(ColumnBusy[static_cast<size_t>(Column)], Job.TExit);
		Hub.ParkTime += Job.TFree - Job.TStart;
		++Hub.ParkCount;
	}
	InsertSorted(Passes, Job.TDepart + Src.ToRef);
	for (FLot& Lot : Lots)
	{
		const double CrossT = CrossTime(Lot, Src.Drive[static_cast<size_t>(Job.Bay)]);
		if (CrossT >= 0.0)
		{
			InsertSorted(Lot.Pass, Job.TDepart + CrossT);
		}
	}
	if (Src.Cross >= 0)
	{
		InsertSorted(Crossings[static_cast<size_t>(Src.Cross)].Times, Job.TDepart + Src.CrossT);
	}
	if (Hub.Cross >= 0)
	{
		FCrossing& Entry = Crossings[static_cast<size_t>(Hub.Cross)];
		InsertSorted(Entry.Times, Job.TDepart + TimeToReach(Path.Nearest(Entry.X, Entry.Y), DriveSpeed, DriveAccel));
	}

	const FVec3& Bay = Bays[static_cast<size_t>(Job.Bay)];
	const size_t Seat = static_cast<size_t>(Mod(Request.Sequence, static_cast<long long>(Seats)));
	if (bDriven)
	{
		Job.Driver = static_cast<int>(Mod(Request.Sequence, static_cast<long long>(DriverCount)));
		Job.Trip = FloorDiv(Request.Sequence, static_cast<long long>(Seats));
		Job.bRide = !Hub.bLeave;
		const size_t Spot = static_cast<size_t>(Job.Driver);
		Job.ToCar.P = {Standby[Spot * 2], Standby[Spot * 2 + 1], Standby[Spot * 2], AisleOut, BoardAt[0], AisleOut, BoardAt[0], BoardAt[1]};
		Job.ToCar.Speed = WalkSpeed;
		Job.ToCar.T0 = TOff + 1.0 - Job.ToCar.Length() / WalkSpeed;
		// 걸어 나오는 길에서 셔틀에서 내려 돌아오는 작업자와 마주치면 조금 일찍 나와 차가 설 자리 옆에서 기다린다
		for (int Try = 0; Try < 12; ++Try)
		{
			bool bMeet = false;
			for (size_t I = EvJobs.size(); I-- > 0 && EvJobs.size() - I <= static_cast<size_t>(8 * Seats) && !bMeet;)
			{
				const FJob& Other = Jobs[static_cast<size_t>(EvJobs[I])];
				const std::map<long long, FTrip>::const_iterator Trip = Trips.find(Other.Trip);
				if (Trip == Trips.end() || !Trip->second.bPlanned)
				{
					continue;
				}
				const FWalk Back = WalkBack(Other, Trip->second);
				FYardDriverState Me, Them;
				for (double T = std::max(Back.T0, Job.ToCar.T0); T <= std::min(Back.End(), TOff + 1.0) && !bMeet; T += 0.25)
				{
					Job.ToCar.At(T, Me);
					Back.At(T, Them);
					bMeet = std::fabs(Me.X - Them.X) < 0.9 && std::fabs(Me.Y - Them.Y) < 0.9;
				}
			}
			if (!bMeet)
			{
				break;
			}
			Job.ToCar.T0 -= 2.0;
		}
		const double AX = Bay.X + Alight[0], AY = Bay.Y + Alight[1];
		if (Job.bRide)
		{
			Job.ToWait.P = {AX, AY, WalkX, AY + 0.5, WalkX, Wait[Seat * 2 + 1], Wait[Seat * 2], Wait[Seat * 2 + 1]};
		}
		else
		{
			Job.ToWait.P = {AX, AY, Hub.Leave[0], Hub.Leave[1]};    // 정류장이 없는 구역에서는 걸어 나가서 같은 셔틀 편으로 돌아온 것으로 친다
		}
		Job.ToWait.Speed = WalkSpeed;
		Job.ToWait.T0 = Job.TArrive + 3.0;
	}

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
	JobIndex[Job.Sequence] = Index;
	if (Slot >= 0)
	{
		PairJobs[static_cast<size_t>(Job.Pair)].push_back(Index);
	}
	if (bDriven)
	{
		const std::vector<int>& Before = DriverJobs[static_cast<size_t>(Job.Driver)];
		if (!Before.empty())
		{
			// 이 작업자가 앞차를 몰고 가서 돌아와 있어야 한다
			const FJob& Prev = Jobs[static_cast<size_t>(Before.back())];
			const std::map<long long, FTrip>::const_iterator Trip = Trips.find(Prev.Trip);
			if (Trip == Trips.end() || !Trip->second.bPlanned || WalkBack(Prev, Trip->second).End() + 5.0 > Job.ToCar.T0)
			{
				++Late, ++LateBy[2];
			}
		}
		DriverJobs[static_cast<size_t>(Job.Driver)].push_back(Index);
		EvJobs.push_back(Index);
	}
	Hub.Recent.push_back(TOff);
	if (Hub.Recent.size() > 24)
	{
		Hub.Recent.erase(Hub.Recent.begin());
	}
	MaxSpan = std::max(MaxSpan, std::max(Job.TFree, Job.TDrop) - Job.TOff + 5.0);
	Jobs.push_back(std::move(Job));
	if (bDriven && Seat + 1 == static_cast<size_t>(Seats))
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
	const FLot& Lot = Lots[static_cast<size_t>(Col.Lot)];
	const FHub& Hub = Hubs[static_cast<size_t>(Lot.Hub)];
	// 그 칸은 방금 이 차 몫으로 잡았으니, 들어가는 쪽은 다른 칸만 보고 정한다
	const bool bNorth = Reach(Job.Slot, A.bFromNorth) ? A.bFromNorth : !A.bFromNorth;
	const double Aisle = bNorth ? Col.NorthAisle : Col.SouthAisle;

	// 그 구역의 조 가운데 가장 먼저 비는 조. 선적하는 동안에는 앞 번호의 조만 주차를 맡는다
	const int Count = Hub.Queued > 0 ? std::min(Hub.NumPairs, ParkingPairs(Lot.Hub)) : Hub.NumPairs - RelocHold(Lot.Hub);
	Job.Pair = Hub.FirstPair;
	for (int P = Hub.FirstPair + 1; P < Hub.FirstPair + Count; ++P)
	{
		if (PairFree[static_cast<size_t>(P)] < PairFree[static_cast<size_t>(Job.Pair)])
		{
			Job.Pair = P;
		}
	}
	const FVec3& Home = Homes[static_cast<size_t>(Job.Pair)];
	const FVec3& Bay = Bays[static_cast<size_t>(Job.Bay)];

	// 시각 0 에서 시작하는 동선. 곧게 가는 구간과 제자리 회전만 쓴다.
	// 인계 자리 줄에 있는 대기 자리에서는 그 옆 길로, 세로 통로 건너편의 대기 자리에서는 세로 통로로 인계 자리 앞까지 간다
	const double ViaX = Home.X > Hub.CorridorNorth ? Hub.CorridorSouth : Hub.ServiceX;
	FTrack R(Job.Keys.Edit(), Home.X, Home.Y);
	R.Move(ViaX, Home.Y, RobotEmpty);
	R.Spin(Bay.Y > Home.Y ? 90.0 : -90.0, TurnEmpty);
	R.Move(ViaX, Bay.Y, RobotEmpty);
	R.Spin(0.0, TurnEmpty);
	R.Move(Bay.X, Bay.Y, RobotUnder);
	const double TUnder = R.Now.T;
	R.Hold(GripTime, 1.0, 0.0);
	const double TLift = R.Now.T;
	R.Hold(LiftTime, 1.0, 1.0);

	double TEnter = 0.0, TDrop = 0.0, TExit = 0.0, TLeave = 0.0;
	if (!Lot.bRoad)
	{
		// 인계 구역 옆 주차장: 세로 통로로 그 띠의 통로까지 가서 동쪽으로 들어간다
		const bool bUp = Aisle > Bay.Y;
		const double OutX = bUp ? Hub.CorridorNorth : Hub.CorridorSouth;
		const double LaneY = Aisle - Lane;                  // 통로에서는 동쪽으로 가는 차로가 남쪽이다
		R.Move(OutX, Bay.Y, RobotSpeed);
		R.Spin(bUp ? 90.0 : -90.0, TurnTime);
		R.Move(OutX, LaneY, RobotSpeed);
		R.Spin(0.0, TurnTime);
		const double NearX = std::max(Slot.X - 6.0, OutX + 0.5);
		R.Move(NearX, LaneY, RobotSpeed);
		R.Move(Slot.X, Aisle, RobotSpeed);
		R.Spin(Slot.Yaw, TurnTime);
		TEnter = R.Now.T;
		R.Move(Slot.X, Slot.Y, RobotSlot);
		R.Hold(LiftTime, 1.0, 0.0);
		TDrop = R.Now.T;
		R.Hold(GripTime, 0.0, 0.0);
		TLeave = R.Now.T;

		const bool bDown = Aisle > Home.Y;
		const double BackX = bDown ? Hub.CorridorSouth : Hub.CorridorNorth;
		R.Move(Slot.X, Aisle, RobotSlot * 1.5);
		TExit = R.Now.T;
		R.Spin(0.0, TurnEmpty);
		R.Move(NearX, Aisle + Lane, RobotEmpty);
		R.Move(BackX, Aisle + Lane, RobotEmpty);
		R.Spin(bDown ? -90.0 : 90.0, TurnEmpty);
		R.Move(BackX, Home.Y, RobotEmpty);
		R.Spin(0.0, TurnEmpty);
	}
	else
	{
		// 건너편 주차장: 선적 도로를 따라가다 통로에서 열 앞까지 가고, 돌아오는 차로로 돌아온다
		const int SideIndex = Col.U >= RoadSplit ? 0 : 1;
		const FRoadSide& Side = RoadSide[SideIndex];
		const FShip& Ship = LoadShips[static_cast<size_t>(Side.Ship)];
		const double Dir = SideIndex == 0 ? 1.0 : -1.0;
		const double Ahead = (Col.U - Side.InU0) * Dir - 6.0;  // 통로에 들어선 곳에서 열 앞 6 m 까지
		double X = 0.0, Y = 0.0, AX = 0.0, AY = 0.0;
		Lot.World(Col.U, Aisle, AX, AY);
		R.Move(Hub.CorridorSouth, Bay.Y, RobotSpeed);
		R.Spin(-90.0, TurnTime);
		R.FollowPart(Ship.In, 0.0, Side.InS0 + std::min(std::max(Ahead, 0.0), Side.InS1 - Side.InS0), RobotSpeed, TurnTime);
		R.Level(false);
		if (Ahead > Side.InS1 - Side.InS0)                   // 배로 꺾이는 곳을 지나 통로를 더 간다
		{
			Lot.World(Col.U - 6.0 * Dir, RoadAisle - Dir * RoadLane, X, Y);
			R.Move(X, Y, RobotSpeed);
		}
		R.Move(AX, AY, RobotSpeed);
		R.Spin(R.Now.Yaw + WrapDeg(Slot.Yaw - R.Now.Yaw), TurnTime);
		TEnter = R.Now.T;
		R.Move(Slot.X, Slot.Y, RobotSlot);
		R.Hold(LiftTime, 1.0, 0.0);
		TDrop = R.Now.T;
		R.Hold(GripTime, 0.0, 0.0);
		TLeave = R.Now.T;

		R.Move(AX, AY, RobotSlot * 1.5);
		TExit = R.Now.T;
		R.Spin(R.Now.Yaw + WrapDeg(Lot.Yaw + (Dir > 0.0 ? 180.0 : 0.0) - R.Now.Yaw), TurnEmpty);
		const double Join = (Side.OutU0 - (Col.U - 6.0 * Dir)) * Dir;      // 돌아오는 차로가 통로에 들어선 곳에서 잰 거리
		if (Join < 0.0)
		{
			Lot.World(Col.U - 6.0 * Dir, RoadAisle + Dir * RoadLane, X, Y);
			R.Move(X, Y, RobotEmpty);
		}
		R.FollowPart(Ship.Out, Side.OutS0 + std::min(std::max(Join, 0.0), Side.OutS1 - Side.OutS0), Ship.Out.Length(), RobotEmpty, TurnEmpty);
		R.Level(false);
		R.Move(Hub.CorridorNorth, Home.Y, RobotEmpty);
		R.Spin(R.Now.Yaw + WrapDeg(0.0 - R.Now.Yaw), TurnEmpty);
	}
	R.Move(Home.X, Home.Y, RobotEmpty);

	// 한 열에는 한 조씩, 일정을 짠 순서대로 들어간다. 그래야 먼저 정한 일이 끝난 모습을 보고 고른 칸이 맞는다.
	// 여기서는 Job 에만 적는다. 로봇과 열을 잡아 두는 일은 이 일정을 쓰기로 한 뒤에 Dispatch 가 한다
	// 인계 자리의 차 밑과 칸 안에서는 길이 빌 때까지 서서 기다릴 수 있다
	const double Cut[2] = {TUnder, TLeave};
	const double MinShift[3] = {std::max(PairFree[static_cast<size_t>(Job.Pair)], Job.TArrive + 4.0 - TUnder), ColumnBusy[static_cast<size_t>(A.Column)] + 1.0 - TEnter, -Never};
	Job.bClear = Settle(Job, Cut, MinShift, TLift, TDrop, R.Now.T);
	Job.TExit = Job.Shift[2] + TExit;
	return Job.bClear;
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

void FYardFlow::FTrack::FollowPart(const FRoadPath& Path, double S0, double S1, double Speed, double Quarter)
{
	double X = 0.0, Y = 0.0, Z = 0.0, X1 = 0.0, Y1 = 0.0, Z1 = 0.0;
	Path.Point(S0, X, Y, Z);
	Path.Point(std::min(S0 + 0.5, Path.Length()), X1, Y1, Z1);
	Move(X, Y, Speed);
	Level(true, Z);
	K.back().Z = Z;
	K.back().bZ = true;
	Spin(std::atan2(Y1 - Y, X1 - X) * 180.0 / Pi, Quarter);
	Now.bEase = false;                                      // 길 위에서는 멈추지 않고 간다
	const auto Step = [this, Speed](double PX, double PY, double PZ)
	{
		const double D = std::hypot(PX - Now.X, PY - Now.Y);
		if (D < 1e-6)
		{
			return;
		}
		Now.Yaw += WrapDeg(std::atan2(PY - Now.Y, PX - Now.X) * 180.0 / Pi - Now.Yaw);
		Now.T += D / Speed;
		Now.X = PX;
		Now.Y = PY;
		Now.Z = PZ;
		K.push_back(Now);
	};
	for (size_t I = 0; I < Path.Num(); ++I)
	{
		if (Path.ArcOf(I) <= S0 + 1e-6)
		{
			continue;
		}
		if (Path.ArcOf(I) >= S1 - 1e-6)
		{
			break;
		}
		Path.Get(I, X, Y, Z);
		Step(X, Y, Z);
	}
	Path.Point(S1, X, Y, Z);
	Step(X, Y, Z);
	Now.bEase = true;
}

void FYardFlow::FTrack::Level(bool bOn, double Z)
{
	Now.bZ = bOn;
	Now.Z = Z;
}

// 동선을 세 구간으로 나눠, 구간마다 먼저 짠 일정과 겹치지 않는 가장 이른 때에 움직이도록 시각을 정한다.
// 구간 사이에는 그 자리에 서서 기다린다. 그래서 구간이 바뀌는 곳은 다른 로봇이 지나지 않는 자리(인계 자리의 차 밑, 칸 안, 갑판의 줄)여야 한다.
// Job.Keys 는 시각 0 에서 시작해 쉬지 않고 가는 동선. Cut 은 둘째와 셋째 구간이 시작하는 시각이고 Keys 의 한 점과 같아야 한다.
// MinShift 는 구간마다 Keys 의 시각에 더할 값의 아래 끝. TLift 와 TDrop 은 둘째 구간에 있어야 한다.
bool FYardFlow::Settle(FJob& Job, const double Cut[2], const double MinShift[3], double TLift, double TDrop, double Duration)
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
	const double Edge[4] = {0.0, Cut[0], Cut[1], Duration};
	bool bClear = true;
	double Shift = -Never;
	for (int Leg = 0; Leg < 3; ++Leg)
	{
		const int I0 = static_cast<int>(std::ceil(Edge[Leg] / Step - 1e-9));
		const int I1 = std::min(Samples - 1, static_cast<int>(std::floor(Edge[Leg + 1] / Step + 1e-9)));
		Shift = std::ceil(std::max(Shift, MinShift[Leg]) / Step) * Step;       // 시각을 격자에 맞춰 두면 먼저 짠 일정과 같은 순간끼리 견준다
		const auto Hits = [&Mine, &Shift, Step, I0, I1](const FJob& Other)
		{
			if (Other.Prints.empty() || Other.TFree < Shift + I0 * Step || Other.TStart > Shift + I1 * Step)
			{
				return false;
			}
			const int Off = static_cast<int>(std::llround((Shift - Other.TStart) / Step));        // 내 I 번째 순간이 상대의 I + Off 번째
			const int A = std::max(I0, -Off), B = std::min(I1, static_cast<int>(Other.Prints.size()) - 1 - Off);
			for (int I = A; I <= B; ++I)
			{
				if (Overlap(Mine[static_cast<size_t>(I)], Other.Prints[static_cast<size_t>(I + Off)]))
				{
					return true;
				}
			}
			return false;
		};
		bool bFree = false;
		for (int Try = 0; Try < 600 && !bFree; ++Try)
		{
			bFree = true;
			for (size_t J = Jobs.size(); J-- > JobsKept && bFree;)
			{
				bFree = !Hits(Jobs[J]);
			}
			for (size_t J = Moves.size(); J-- > MovesKept && bFree;)
			{
				if (MoveEnd[J] < Shift + I0 * Step)             // 이보다 먼저 짠 일은 모두 끝나 있다
				{
					break;
				}
				bFree = !Hits(Moves[J]);
			}
			for (size_t W = 0; W < Job.Cross.size() && bFree; ++W)      // 완성차 도로는 차와 셔틀이 지나지 않는 틈에 건넌다
			{
				const std::pair<double, double>& On = Job.Cross[W];
				if (On.first >= Edge[Leg] - 1e-6 && On.first < Edge[Leg + 1] - 1e-6)
				{
					const std::vector<double>& Pass = Lots[static_cast<size_t>(Job.CrossLot)].Pass;
					const std::vector<double>::const_iterator It = std::lower_bound(Pass.begin(), Pass.end(), Shift + On.first - RobotGap);
					bFree = It == Pass.end() || *It > Shift + On.second + RobotGap;
				}
			}
			if (!bFree)
			{
				Shift += 1.5;
			}
		}
		bClear = bClear && bFree;
		Job.Shift[Leg] = Shift;
	}

	// 구간마다 시각을 옮기고, 기다린 곳에는 서 있는 점을 끼운다
	std::vector<FKey> Keys;
	Keys.reserve(Job.Keys.size() + 2);
	int Leg = 0;
	for (FKey Key : Job.Keys)
	{
		while (Leg < 2 && Key.T > Edge[Leg + 1] + 1e-9)
		{
			++Leg;
			if (Job.Shift[Leg] > Job.Shift[Leg - 1] + 1e-9 && !Keys.empty())
			{
				Keys.push_back(Keys.back());
				Keys.back().T = Edge[Leg] + Job.Shift[Leg];
			}
		}
		Key.T += Job.Shift[Leg];
		Keys.push_back(Key);
	}
	Job.Keys.Edit().swap(Keys);
	Job.TStart = Job.Shift[0];
	Job.TLift = TLift + Job.Shift[1];
	Job.TDrop = TDrop + Job.Shift[1];
	Job.TFree = Duration + Job.Shift[2];
	FillPrints(Job);
	return bClear;
}

void FYardFlow::FillPrints(FJob& Job) const
{
	const double Step = 0.25;                               // Settle 과 같다
	std::vector<FYardRect>& Prints = Job.Prints.Edit();
	Prints.assign(static_cast<size_t>((Job.TFree - Job.TStart) / Step) + 1, FYardRect());
	for (size_t I = 0; I < Prints.size(); ++I)
	{
		Footprint(Job, std::min(Job.TStart + static_cast<double>(I) * Step, Job.TFree), Prints[I]);
	}
}

void FYardFlow::Pack()
{
	for (std::vector<FJob>* List : {&Jobs, &Moves})
	{
		for (size_t I = List == &Jobs ? JobsKept : MovesKept; I < List->size(); ++I)
		{
			(*List)[I].Prints.Drop();
		}
	}
}

void FYardFlow::Unpack()
{
	for (std::vector<FJob>* List : {&Jobs, &Moves})
	{
		for (size_t I = List == &Jobs ? JobsKept : MovesKept; I < List->size(); ++I)
		{
			if (!(*List)[I].Keys.empty())
			{
				FillPrints((*List)[I]);
			}
		}
	}
}

// ---------------------------------------------------------------- 선적

const FYardFlow::FStay* FYardFlow::StayOf(long long Sequence) const
{
	const std::map<long long, int>::const_iterator Found = StayIndex.find(Sequence);
	return Found == StayIndex.end() ? nullptr : &Stays[static_cast<size_t>(Found->second)];
}

// 선적하는 동안, 그 인계 구역으로 들어오는 차를 따라가려면 주차에 몇 조가 필요한가.
// 한 대를 세우는 데 걸린 평균 시간과 차가 들어오는 간격으로 어림한다. 그 구역의 나머지 조가 선적을 맡는다.
int FYardFlow::ParkingPairs(int HubIndex) const
{
	const FHub& Hub = Hubs[static_cast<size_t>(HubIndex)];
	// 대응안이 정했으면 그 수. 전용 조를 빼고도 선적에 한 조는 남긴다
	const int Reloc = SplitReloc.empty() ? 0 : SplitReloc[static_cast<size_t>(HubIndex)];
	const int Most = std::max(1, Hub.NumPairs - 1 - Reloc);
	if (!SplitPark.empty() && SplitPark[static_cast<size_t>(HubIndex)] >= 0)
	{
		return std::min(std::max(1, SplitPark[static_cast<size_t>(HubIndex)]), Most);
	}
	const double Mean = Hub.ParkCount > 0 ? Hub.ParkTime / Hub.ParkCount : 240.0;
	// 이 구역으로 차가 들어오는 간격. 공장이 여럿이라 택트보다 짧다
	const double Every = Hub.Recent.size() >= 4 ? (Hub.Recent.back() - Hub.Recent.front()) / static_cast<double>(Hub.Recent.size() - 1) : TaktSec;
	// 주차할 조를 넉넉히 남긴다. 조가 모자라 보이면 그 구역으로 차를 보내지 않게 되고, 그러면 차가 더 뜸해져 조를 더 줄이게 된다
	const int Floor = std::min(8, Hub.NumPairs / 2);
	return std::min(Most, std::max(std::max(1, Floor), std::min(Hub.NumPairs - 1, static_cast<int>(std::ceil(Mean / std::max(Every, 1.0) * 1.5)))));
}

int FYardFlow::HubIndex(const std::string& Id) const
{
	for (size_t H = 0; H < Hubs.size(); ++H)
	{
		if (Hubs[H].Id == Id)
		{
			return static_cast<int>(H);
		}
	}
	return -1;
}

void FYardFlow::SetPairSplit(int Hub, int Park, int Reloc)
{
	if (Hub < 0 || Hub >= static_cast<int>(Hubs.size()))
	{
		return;
	}
	SplitPark.resize(Hubs.size(), -1);
	SplitReloc.resize(Hubs.size(), 0);
	const int N = Hubs[static_cast<size_t>(Hub)].NumPairs;
	SplitReloc[static_cast<size_t>(Hub)] = std::max(0, std::min(Reloc, N - 2));       // 주차와 선적에 한 조씩은 남긴다
	SplitPark[static_cast<size_t>(Hub)] = Park < 0 ? -1 : std::max(1, std::min(Park, N - 1 - SplitReloc[static_cast<size_t>(Hub)]));
}

void FYardFlow::ClearPairSplit()
{
	SplitPark.assign(Hubs.size(), -1);
	SplitReloc.assign(Hubs.size(), 0);
}

int FYardFlow::RelocHub(const FYardRelocation& R) const
{
	const FStay* Stay = StayOf(R.Sequence);
	int Slot = Stay && Stay->TOut == Never ? Stay->Slot : R.From;
	if (Slot < 0 || Access[static_cast<size_t>(Slot)].Column < 0)
	{
		Slot = R.To;
	}
	return Lots[static_cast<size_t>(Columns[static_cast<size_t>(Access[static_cast<size_t>(Slot)].Column)].Lot)].Hub;
}

int FYardFlow::RelocHold(int Hub) const
{
	const int Reloc = SplitReloc.empty() ? 0 : SplitReloc[static_cast<size_t>(Hub)];
	if (Reloc <= 0)
	{
		return 0;
	}
	for (const FYardRelocation& R : RelocQueue)
	{
		if (RelocHub(R) == Hub)
		{
			return Reloc;
		}
	}
	return 0;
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
	// 줄은 채우는 층 순서대로 적혀 있다. 덜 찬 층 가운데 앞의 OpenLevels 개 층을 같이 채운다.
	// 한 줄에는 로봇이 한 대씩만 들어가므로 한 층(6~12줄)만 열면 로봇이 줄 앞에서 기다린다
	int Best = -1;
	int Open[8] = {};
	int NumOpen = 0;
	for (size_t L = 0; L < S.Lanes.size(); ++L)
	{
		if (S.Filled[L] >= S.Lanes[L].Count)
		{
			continue;
		}
		const int Level = S.Lanes[L].Level;
		if (std::find(Open, Open + NumOpen, Level) == Open + NumOpen)
		{
			if (NumOpen >= std::min(OpenLevels, 8))
			{
				continue;
			}
			Open[NumOpen++] = Level;
		}
		if (Best < 0 || S.LaneBusy[L] < S.LaneBusy[static_cast<size_t>(Best)])
		{
			Best = static_cast<int>(L);
		}
	}
	return Best;
}

double FYardFlow::RouteClear(const std::vector<FShip::FRouteSeg>& Mine, const std::vector<FShip::FRouteSeg>& Theirs, double Shift)
{
	// 로봇은 뱃머리를 본 채 다니므로 앞뒤(U)로 6.1 m, 옆(V)으로 2.6 m 를 차지한다. 두 로봇의 자리가 겹치지 않을 만큼 띄운다
	constexpr double GapU = 6.5, GapV = 2.9, GapZ = 1.0, GapT = 1.0;
	double Need = -Never;
	for (const FShip::FRouteSeg& M : Mine)
	{
		for (const FShip::FRouteSeg& O : Theirs)
		{
			const bool bSpace = M.U0 - GapU < O.U1 && O.U0 < M.U1 + GapU && M.V0 - GapV < O.V1 && O.V0 < M.V1 + GapV && M.Z0 - GapZ < O.Z1 && O.Z0 < M.Z1 + GapZ;
			if (bSpace && M.T0 + Shift - GapT < O.T1 && O.T0 < M.T1 + Shift + GapT)
			{
				Need = std::max(Need, O.T1 + GapT + 0.01 - M.T0);
			}
		}
	}
	return Need;
}

bool FYardFlow::RouteOpen(int Ship, double P, int Hub) const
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
	if (S.Levels[static_cast<size_t>(S.Lanes[static_cast<size_t>(Row)].Level)].Route.empty())
	{
		return true;
	}
	const double At = P + S.RouteLead[static_cast<size_t>(Hub)];
	for (const FShip::FRouteUse& Use : S.RouteUse)
	{
		if (std::fabs(At - Use.In0) < RouteGap)               // 마주 오는 조와는 일정을 짤 때 비킨다
		{
			return false;
		}
	}
	return true;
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

int FYardFlow::StartLoading(const std::vector<FLoadCar>& Cars, double T, std::vector<long long>* Taken)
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
		if (!Stay || Stay->TOut < Never || Stay->TIn > T || bQueued || !CanLoadFrom(Stay->Slot))
		{
			continue;                                       // 선적 도로에 닿는 주차장의 칸에 서 있는 차만 싣는다
		}
		if (Car.Ship < 0 || Car.Ship >= static_cast<int>(LoadShips.size()))
		{
			Car.Ship = DefaultShip;
		}
		Queue.push_back(Car);
		QueuedAt[Car.Sequence] = T;
		if (Taken)
		{
			Taken->push_back(Car.Sequence);
		}
		++Added;
	}
	std::stable_sort(Queue.begin(), Queue.end(), [](const FLoadCar& A, const FLoadCar& B) { return A.Rank < B.Rank; });
	LoadNow = std::max(LoadNow, T);
	CountWaiting();
	return Added;
}

// 지금 실을 차례. 사용 불가 칸에 갇힌 차는 꺼낼 수 없으므로 건너뛴다. 그 차를 기다리면 뒤의 차례와 다음 배까지 모두 멈춘다
int FYardFlow::LoadingRank() const
{
	for (const FLoadCar& Car : Queue)                       // 차례 순서로 놓여 있다
	{
		if (!IsClosed(StayOf(Car.Sequence)->Slot))
		{
			return Car.Rank;
		}
	}
	return Queue.front().Rank;
}

void FYardFlow::CountWaiting()
{
	Waiting.assign(Columns.size(), 0);
	for (FHub& Hub : Hubs)
	{
		Hub.Queued = Hub.Front = 0;
	}
	const int Rank = Queue.empty() ? 0 : LoadingRank();
	for (const FLoadCar& Car : Queue)
	{
		const int Column = Access[static_cast<size_t>(StayOf(Car.Sequence)->Slot)].Column;
		FHub& Hub = Hubs[static_cast<size_t>(Lots[static_cast<size_t>(Columns[static_cast<size_t>(Column)].Lot)].Hub)];
		++Waiting[static_cast<size_t>(Column)];
		++Hub.Queued;
		Hub.Front += Car.Rank == Rank ? 1 : 0;
	}
}

void FYardFlow::PumpLoading(double T, std::vector<FYardEvent>& Events)
{
	const double Lead = 20.0;                               // 로봇이 비기 이만큼 전에 다음 일을 정한다
	while (bReady && !Queue.empty())
	{
		// 지금 차례인 지역의 차가 있는 인계 구역 가운데 로봇이 가장 먼저 비는 곳부터 정한다
		int Best = -1;
		double P = Never;
		for (size_t H = 0; H < Hubs.size(); ++H)
		{
			const FHub& Hub = Hubs[H];
			if (Hub.Front == 0)
			{
				continue;
			}
			const double At = std::max(std::max(Hub.LoadClock, LoadNow), *std::min_element(PairFree.begin() + Hub.FirstPair + ParkingPairs(static_cast<int>(H)), PairFree.begin() + Hub.FirstPair + Hub.NumPairs - RelocHold(static_cast<int>(H))) - Lead);
			if (At < P)
			{
				P = At;
				Best = static_cast<int>(H);
			}
		}
		if (Best < 0 || P > T)
		{
			break;
		}
		LoadNow = P;
		// 생산이 끝나 Dispatch 가 없는 동안에도 비운다. 재배치는 선적보다 앞선 때의 일을 나중에 정할 수 있어 그때까지는 둔다
		Forget((RelocQueue.empty() ? P : std::min(P, RelocNow)) - 600.0);
		const bool bPlanned = PlanNext(Best, P, Events);
		if (!bPlanned)
		{
			const FHub& Hub = Hubs[static_cast<size_t>(Best)];
			FLoadStall Stall;
			Stall.T = P;
			Stall.Hub = Best;
			Stall.Why = StallWhy;
			Stall.Queued = Hub.Queued;
			for (int I = Hub.FirstPair + ParkingPairs(Best); I < Hub.FirstPair + Hub.NumPairs - RelocHold(Best); ++I)
			{
				Stall.FreePairs += PairFree[static_cast<size_t>(I)] <= P + Lead ? 1 : 0;
			}
			Stalls.push_back(Stall);
		}
		Hubs[static_cast<size_t>(Best)].LoadClock = bPlanned ? P : P + 15.0;     // 지금 움직일 수 있는 차가 없으면 조금 뒤에 다시 본다
	}
}

// 지금 차례인 지역의 차 가운데 그 인계 구역의 로봇이 통로에서 바로 꺼낼 수 있는 차를 싣는다.
// 없으면 가장 덜 막힌 차의 앞을 막은 차를 같은 주차장의 다른 칸으로 옮긴다.
bool FYardFlow::PlanNext(int HubIndex, double P, std::vector<FYardEvent>& Events)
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
	const int Rank = LoadingRank();
	int Best = -1, Stuck = -1, StuckCount = 1 << 30, Outer = -1;
	int Moving = 0, Shut = 0, Blocked = 0;                 // 일을 정하지 못했을 때 까닭을 적으려고 센다
	bool bBestNorth = false, bStuckNorth = false;
	double BestReady = Never, BestX = Never;
	for (size_t Q = 0; Q < Queue.size() && Queue[Q].Rank <= Rank; ++Q)
	{
		if (Queue[Q].Rank != Rank)
		{
			continue;                                       // 앞 차례인데 사용 불가 칸에 갇힌 차
		}
		const FStay& Stay = *StayOf(Queue[Q].Sequence);
		const FAccess& A = Access[static_cast<size_t>(Stay.Slot)];
		const FColumn& Col = Columns[static_cast<size_t>(A.Column)];
		if (Lots[static_cast<size_t>(Col.Lot)].Hub != HubIndex)
		{
			continue;
		}
		if (Stay.TIn > P || IsClosed(Stay.Slot))
		{
			Moving += Stay.TIn > P ? 1 : 0;
			Shut += Stay.TIn > P ? 0 : 1;
			continue;                                       // 옮겨 세우는 중이거나 사용 불가 칸에 있다
		}
		++Blocked;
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
		if (!RouteOpen(Queue[static_cast<size_t>(Best)].Ship, P, HubIndex))
		{
			StallWhy = 0;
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
		StallWhy = Blocked > 0 ? 2 : Moving > 0 ? 1 : 3;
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
			if (C >= 0 && C != Column && Columns[static_cast<size_t>(C)].Lot == Columns[static_cast<size_t>(Column)].Lot && (Pass == 1 || Waiting[static_cast<size_t>(C)] == 0) && CanPark(Slot))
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

// 부두 통로의 U 에서 차를 든 채 그 배의 가로 통로 앞까지 간다. Lead 는 통로 가운데에서 차로로 비스듬히 나가는 거리 (이미 차로 위면 0)
void FYardFlow::RoadToShip(FTrack& R, double U, double Lead, int Ship) const
{
	const FLot& Lot = Lots[static_cast<size_t>(RoadLot)];
	const int SideIndex = RoadSide[0].Ship == Ship ? 0 : 1;
	const FRoadSide& Side = RoadSide[SideIndex];
	const FRoadPath& In = LoadShips[static_cast<size_t>(Ship)].In;
	const double Dir = SideIndex == 0 ? 1.0 : -1.0;
	const double Along = (U - Side.InU0) * Dir + Lead;
	double X = 0.0, Y = 0.0;
	if (Along <= Side.InS1 - Side.InS0)
	{
		// 배로 가는 차로를 그대로 탄다
		R.Spin(R.Now.Yaw + WrapDeg(Lot.Yaw + (Dir > 0.0 ? 0.0 : 180.0) - R.Now.Yaw), TurnTime);
		Lot.World(U + Lead * Dir, RoadAisle - Dir * RoadLane, X, Y);
		R.Move(X, Y, RobotSpeed);
		R.FollowPart(In, Side.InS0 + std::max(Along, 0.0), In.Length(), RobotSpeed, TurnTime);
		return;
	}
	// 배로 꺾이는 곳을 지나쳐 있다. 맞은편 차로로 가서 램프로 가는 곧은 길에 바로 든다
	double QX = 0.0, QY = 0.0, PX = 0.0, PY = 0.0, Z = 0.0;
	In.Point(Side.InTurn, QX, QY, Z);
	In.Point(Side.InTurn + 1.0, PX, PY, Z);
	const double QU = QX * Lot.C + QY * Lot.S, QV = -QX * Lot.S + QY * Lot.C;
	const double DU = (PX - QX) * Lot.C + (PY - QY) * Lot.S, DV = -(PX - QX) * Lot.S + (PY - QY) * Lot.C;
	const double Across = RoadAisle + Dir * RoadLane;
	const double Turn = QU + (Across - QV) / DV * DU;       // 그 곧은 길을 거꾸로 늘여 맞은편 차로와 만나는 곳
	R.Spin(R.Now.Yaw + WrapDeg(Lot.Yaw + (Dir > 0.0 ? 180.0 : 0.0) - R.Now.Yaw), TurnTime);
	if ((U - Lead * Dir - Turn) * Dir > 0.0)
	{
		Lot.World(U - Lead * Dir, Across, X, Y);
		R.Move(X, Y, RobotSpeed);
	}
	Lot.World(Turn, Across, X, Y);
	R.Move(X, Y, RobotSpeed);
	R.Spin(R.Now.Yaw + WrapDeg(std::atan2(PY - QY, PX - QX) * 180.0 / Pi - R.Now.Yaw), TurnTime);
	R.FollowPart(In, Side.InTurn, In.Length(), RobotSpeed, TurnTime);
}

// 그 배의 가로 통로에서 빈 채로 나와 부두 통로의 U 까지 간다 (그쪽으로 가는 차로 위에 선다). 돌아오는 길을 벗어난 시각을 돌려준다
double FYardFlow::ShipToRoad(FTrack& R, int Ship, double U) const
{
	const FLot& Lot = Lots[static_cast<size_t>(RoadLot)];
	const int SideIndex = RoadSide[0].Ship == Ship ? 0 : 1;
	const FRoadSide& Side = RoadSide[SideIndex];
	const FRoadPath& Out = LoadShips[static_cast<size_t>(Ship)].Out;
	const double Dir = SideIndex == 0 ? 1.0 : -1.0;
	double X = 0.0, Y = 0.0;
	if ((U - Side.OutU0) * Dir < 0.0)
	{
		// 돌아오는 차로가 가는 쪽이다
		R.FollowPart(Out, 0.0, Side.OutS0 + std::min((Side.OutU0 - U) * Dir, Side.OutS1 - Side.OutS0), RobotEmpty, TurnEmpty);
		const double TOff = R.Now.T;
		R.Level(false);
		Lot.World(U, RoadAisle + Dir * RoadLane, X, Y);
		R.Move(X, Y, RobotEmpty);
		return TOff;
	}
	// 반대쪽이다. 통로로 꺾지 않고 곧게 나가 건너편 차로에서 돈다
	double QX = 0.0, QY = 0.0, PX = 0.0, PY = 0.0, Z = 0.0;
	Out.Point(Side.OutTurn - 1.0, PX, PY, Z);
	Out.Point(Side.OutTurn, QX, QY, Z);
	const double QU = QX * Lot.C + QY * Lot.S, QV = -QX * Lot.S + QY * Lot.C;
	const double DU = (QX - PX) * Lot.C + (QY - PY) * Lot.S, DV = -(QX - PX) * Lot.S + (QY - PY) * Lot.C;
	const double Across = RoadAisle - Dir * RoadLane;
	const double Turn = QU + (RoadAisle - QV) / DV * DU;     // 통로 가운데에서 돈다. 건너편 차로까지 가서 돌면 앞 축이 그쪽 칸에 닿는다
	R.FollowPart(Out, 0.0, Side.OutTurn, RobotEmpty, TurnEmpty);
	const double TOff = R.Now.T;
	R.Level(false);
	Lot.World(Turn, RoadAisle, X, Y);
	R.Move(X, Y, RobotEmpty);
	R.Spin(R.Now.Yaw + WrapDeg(Lot.Yaw + (Dir > 0.0 ? 0.0 : 180.0) - R.Now.Yaw), TurnEmpty);
	if ((U - Turn) * Dir > 6.0)
	{
		Lot.World(Turn + 6.0 * Dir, Across, X, Y);
		R.Move(X, Y, RobotEmpty);
	}
	Lot.World(U, Across, X, Y);
	R.Move(X, Y, RobotEmpty);
	return TOff;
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
	const FYardSlot& A = (*SlotList)[static_cast<size_t>(From)];
	const int ColumnA = Access[static_cast<size_t>(From)].Column;
	const FColumn& ColA = Columns[static_cast<size_t>(ColumnA)];
	const FLot& Lot = Lots[static_cast<size_t>(ColA.Lot)];
	const int HubIndex = Lot.Hub;
	const FHub& Hub = Hubs[static_cast<size_t>(HubIndex)];
	const double CorridorSouth = Hub.CorridorSouth, CorridorNorth = Hub.CorridorNorth;
	// 선적과 옮겨 세움은 주차 조와 재배치 전용 조를 뺀 조가, 재배치는 전용 조가 있으면 그 조만(끝 번호부터), 없으면 선적 조가 맡는다
	const int Dedicated = SplitReloc.empty() ? 0 : SplitReloc[static_cast<size_t>(HubIndex)];
	const int LastPair = Hub.FirstPair + Hub.NumPairs - (Kind == 3 ? 0 : RelocHold(HubIndex));
	Job.Pair = Kind == 3 && Dedicated > 0 ? Hub.FirstPair + Hub.NumPairs - Dedicated : Hub.FirstPair + ParkingPairs(HubIndex);
	for (int I = Job.Pair + 1; I < LastPair; ++I)
	{
		if (PairFree[static_cast<size_t>(I)] < PairFree[static_cast<size_t>(Job.Pair)])
		{
			Job.Pair = I;
		}
	}
	const FVec3& Home = Homes[static_cast<size_t>(Job.Pair)];
	const double AisleA = bNorthFrom ? ColA.NorthAisle : ColA.SouthAisle;
	double X = 0.0, Y = 0.0, AX = 0.0, AY = 0.0;
	Lot.World(ColA.U, AisleA, AX, AY);                      // 그 열 앞의 통로 가운데
	const double Toward = 0.8 * Pitch / std::max(std::hypot(AX - A.X, AY - A.Y), 1e-6);

	// 건너편 주차장의 열에서 빈 채로 대기 자리까지 돌아온다 (선적 도로의 돌아오는 차로)
	const auto RoadHome = [this, &Lot, &Hub, &Home](FTrack& R, const FColumn& Col)
	{
		const int SideIndex = Col.U >= RoadSplit ? 0 : 1;
		const FRoadSide& Side = RoadSide[SideIndex];
		const FRoadPath& Out = LoadShips[static_cast<size_t>(Side.Ship)].Out;
		const double Dir = SideIndex == 0 ? 1.0 : -1.0;
		double X = 0.0, Y = 0.0;
		R.Spin(R.Now.Yaw + WrapDeg(Lot.Yaw + (Dir > 0.0 ? 180.0 : 0.0) - R.Now.Yaw), TurnEmpty);
		const double Join = (Side.OutU0 - (Col.U - 6.0 * Dir)) * Dir;
		if (Join < 0.0)
		{
			Lot.World(Col.U - 6.0 * Dir, RoadAisle + Dir * RoadLane, X, Y);
			R.Move(X, Y, RobotEmpty);
		}
		R.FollowPart(Out, Side.OutS0 + std::min(std::max(Join, 0.0), Side.OutS1 - Side.OutS0), Out.Length(), RobotEmpty, TurnEmpty);
		R.Level(false);
		R.Move(Hub.CorridorNorth, Home.Y, RobotEmpty);
	};

	// 빈 채로 칸까지 가서 차를 든다
	FTrack R(Job.Keys.Edit(), Home.X, Home.Y);
	if (!Lot.bRoad)
	{
		const bool bUp = AisleA > Home.Y;
		const double OutX = bUp ? CorridorNorth : CorridorSouth;
		R.Move(OutX, Home.Y, RobotEmpty);
		R.Spin(bUp ? 90.0 : -90.0, TurnEmpty);
		R.Move(OutX, AisleA - Lane, RobotEmpty);
		R.Spin(0.0, TurnEmpty);
		R.Move(std::max(A.X - 6.0, OutX + 0.5), AisleA - Lane, RobotEmpty);
	}
	else
	{
		// 선적 도로를 따라가다 통로에서 열 앞까지 간다
		const int SideIndex = ColA.U >= RoadSplit ? 0 : 1;
		const FRoadSide& Side = RoadSide[SideIndex];
		const double Dir = SideIndex == 0 ? 1.0 : -1.0;
		const double Ahead = (ColA.U - Side.InU0) * Dir - 6.0;
		R.Move(CorridorSouth, Home.Y, RobotEmpty);
		R.Spin(-90.0, TurnEmpty);
		R.FollowPart(LoadShips[static_cast<size_t>(Side.Ship)].In, 0.0, Side.InS0 + std::min(std::max(Ahead, 0.0), Side.InS1 - Side.InS0), RobotEmpty, TurnEmpty);
		R.Level(false);
		if (Ahead > Side.InS1 - Side.InS0)
		{
			Lot.World(ColA.U - 6.0 * Dir, RoadAisle - Dir * RoadLane, X, Y);
			R.Move(X, Y, RobotEmpty);
		}
	}
	R.Move(AX, AY, RobotEmpty);
	R.Spin(R.Now.Yaw + WrapDeg(A.Yaw - R.Now.Yaw), TurnEmpty);
	const double TEnterA = R.Now.T;
	R.Move(A.X + (AX - A.X) * Toward, A.Y + (AY - A.Y) * Toward, RobotEmpty);
	R.Move(A.X, A.Y, RobotUnder);
	R.Hold(GripTime, 1.0, 0.0);
	const double TLift = R.Now.T;
	R.Hold(LiftTime, 1.0, 1.0);
	R.Move(AX, AY, RobotSlot);
	if (!Lot.bRoad)
	{
		R.Spin(0.0, TurnTime);
	}
	const double TLeaveA = R.Now.T + (Lot.bRoad ? 2.0 * TurnTime : 0.0);      // 건너편 주차장에서는 갈 쪽으로 도는 시간까지 넉넉히 잡는다

	// 차를 집은 칸 안과 내려놓은 자리에서는 길이 빌 때까지 서서 기다릴 수 있다. First 는 칸까지 가는 구간, Earliest 는 차를 들고 가는 구간의 아래 끝
	const double First = std::max(std::max(PairFree[static_cast<size_t>(Job.Pair)], P), ColumnBusy[static_cast<size_t>(ColumnA)] + 1.0 - TEnterA);
	Job.TPrevFree = PairFree[static_cast<size_t>(Job.Pair)];
	Job.TFirst = First;
	double Earliest = -Never;
	double TDrop = 0.0, TExitB = 0.0, AisleB = AisleA;
	int ColumnB = -1, DeckLane = -1, DeckIndex = -1;
	double TLand = 0.0, TRouteIn = 0.0, TRouteTop = 0.0, TBackIn = 0.0, TRouteOut = -1.0;
	std::vector<FShip::FRouteSeg> UpSegs, DownSegs;        // 배 안 길에서 지난 토막 (이 일의 시각)
	if (Kind == 1)
	{
		// 그 배의 갑판이 찼으면 그 배의 갑판만 비운다. 다른 배에 실으면 배마다 실린 대수가 어긋난다
		// (갑판 자리는 화면에 그리는 만큼이고, 배가 실을 수 있는 대수는 운항 계획의 capacity 다)
		if (PickLane(Ship) < 0)
		{
			Sail(Ship);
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

		// 차를 든 채 선미 램프로 주갑판의 가로 통로까지 간다
		double TRoad = 0.0;
		const bool bLink = !Lot.bRoad && !Lot.LinkIn.IsEmpty();
		if (Lot.bRoad)
		{
			// 부두 안벽 야적장: 통로에서 바로 그 배로 가는 차로를 탄다
			TRoad = R.Now.T;
			RoadToShip(R, ColA.U, 6.0, Ship);
		}
		else if (bLink)
		{
			// 건너가는 길이 있는 주차장: 통로 동쪽 끝에서 그 길로 부두 통로까지 가서 배로 간다
			double StartX = 0.0, StartY = 0.0, StartZ = 0.0;
			Lot.LinkIn.Get(0, StartX, StartY, StartZ);
			if (A.X + 6.0 < StartX)
			{
				R.Move(A.X + 6.0, AisleA - Lane, RobotSpeed);
			}
			R.FollowPart(Lot.LinkIn, Lot.LinkIn.Nearest(A.X + 6.0, AisleA - Lane), Lot.LinkIn.Length(), RobotSpeed, TurnTime);
			R.Level(false);
			TRoad = R.Now.T;
			RoadToShip(R, Lot.LinkU, 0.0, Ship);
		}
		else
		{
			// 선적 도로가 시작되는 인계 구역 옆 주차장: 세로 통로를 남쪽으로 내려가 선적 도로를 탄다
			R.Move(std::max(A.X - 6.0, CorridorSouth + 0.5), AisleA + Lane, RobotSpeed);
			R.Move(CorridorSouth, AisleA + Lane, RobotSpeed);
			R.Spin(-90.0, TurnTime);
			TRoad = R.Now.T;
			R.Follow(S.In, RobotSpeed, TurnTime);
		}
		R.Level(true, S.Z);
		R.Spin(R.Now.Yaw + WrapDeg(S.Yaw - R.Now.Yaw), TurnTime);
		// 다른 층은 뱃전의 경사로로 간다. 뱃머리를 본 채 앞뒤와 옆으로만 움직인다
		TRouteIn = R.Now.T;
		double WX = 0.0, WY = 0.0;
		// 지난 토막을 배 좌표로 적는다. 마주 오는 조와 겹치는지 볼 때 쓴다
		const FDeckLane& DeckRow = S.Lanes[static_cast<size_t>(DeckLane)];
		FVec3 Prev{0.0, 0.0, S.Z};
		const auto Walk = [&](std::vector<FShip::FRouteSeg>& Out, const FVec3& To, double Speed)
		{
			const double T0 = R.Now.T;
			Local(To, WX, WY);
			R.MoveTo(WX, WY, To.Z, Speed);
			if (!Level.Route.empty())
			{
				Out.push_back({std::min(Prev.X, To.X), std::max(Prev.X, To.X), std::min(Prev.Y, To.Y), std::max(Prev.Y, To.Y), std::min(Prev.Z, To.Z), std::max(Prev.Z, To.Z), T0, R.Now.T});
			}
			Prev = To;
		};
		for (const FVec3& Point : Level.Route)
		{
			Walk(UpSegs, Point, RobotSpeed);
		}
		TRouteTop = R.Now.T;
		Walk(UpSegs, FVec3{DeckRow.U0, DeckRow.V, DeckZ}, RobotSpeed);   // 가로 통로를 옆으로 간다
		const double TEnter = R.Now.T;
		R.Move(SpotX, SpotY, RobotSlot);
		R.Hold(LiftTime, 1.0, 0.0);
		TDrop = R.Now.T;
		R.Hold(GripTime, 0.0, 0.0);
		R.Move(AisleX, AisleY, RobotSlot * 1.5);
		TExitB = R.Now.T;
		TBackIn = R.Now.T;
		Prev = FVec3{DeckRow.U0, DeckRow.V, DeckZ};
		for (size_t I = Level.Back.size(); I-- > 0;)
		{
			Walk(DownSegs, Level.Back[I], RobotEmpty);
		}
		if (!Level.Route.empty())
		{
			Walk(DownSegs, FVec3{0.0, 0.0, S.Z}, RobotEmpty);
		}
		TRouteOut = Level.Route.empty() ? -1.0 : R.Now.T;
		R.Move(OutX0, OutY0, RobotEmpty);
		if (bLink)
		{
			// 부두 통로 서쪽 끝에서 건너가는 길로 돌아가 통로를 서쪽으로 간다
			TLand = ShipToRoad(R, Ship, Lot.LinkU);
			R.FollowPart(Lot.LinkOut, 0.0, Lot.LinkOut.Length(), RobotEmpty, TurnEmpty);
			R.Level(false);
			const bool bDown = AisleA > Home.Y;
			const double BackX = bDown ? CorridorSouth : CorridorNorth;
			R.Move(R.Now.X - 6.0, AisleA + Lane, RobotEmpty);
			R.Move(BackX, AisleA + Lane, RobotEmpty);
			R.Spin(R.Now.Yaw + WrapDeg((bDown ? -90.0 : 90.0) - R.Now.Yaw), TurnEmpty);
			R.Move(BackX, Home.Y, RobotEmpty);
		}
		else
		{
			R.Follow(S.Out, RobotEmpty, TurnEmpty);
			TLand = R.Now.T;
			R.Level(false);
			R.Move(CorridorNorth, Home.Y, RobotEmpty);
		}
		Earliest = std::max(Earliest, S.OpenAt - TRoad);
		Earliest = std::max(Earliest, S.LaneBusy[static_cast<size_t>(DeckLane)] + 1.0 - TEnter);
		if (Rank > S.Rank)                                  // 앞 지역의 차를 모두 세운 뒤에 세운다
		{
			S.RankDrop = S.LastDrop;
			S.Rank = Rank;
		}
		Earliest = std::max(Earliest, S.RankDrop + 0.5 - TDrop);
		if (TRouteOut >= 0.0)
		{
			// 경사로 길: 오르는 줄과 내려오는 줄이 따로다. 같은 빠르기로 같은 길을 가므로 들어선 시각(오를 때)과
			// 나온 시각(내려올 때)을 앞 조와 RouteGap 초 띄우면 갈라지거나 합쳐지는 곳까지 그 간격이 유지된다
			Earliest = std::max(Earliest, First);
			for (bool bMoved = true; bMoved;)
			{
				bMoved = false;
				for (const FShip::FRouteUse& Use : S.RouteUse)
				{
					const double In0 = TRouteIn + Earliest, In1 = TRouteTop + Earliest, Out0 = TBackIn + Earliest, Out1 = TRouteOut + Earliest;
					double Need = Earliest;
					if (std::fabs(In0 - Use.In0) < RouteGap)                         // 앞 조와 줄지어 오른다
					{
						Need = std::max(Need, Use.In0 + RouteGap + 0.01 - TRouteIn);
					}
					if (std::fabs(Out1 - Use.Out1) < RouteGap)                       // 앞 조와 줄지어 내려온다
					{
						Need = std::max(Need, Use.Out1 + RouteGap + 0.01 - TRouteOut);
					}
					// 마주 오는 조: 경사로와 곧은 길은 줄이 달라 비켜 가고, 돌아가는 길과 옆으로 건너는 곳에서 겹치면 그 조가 지난 뒤에 간다
					if (In0 < Use.Out1 + 1.0 && Use.Out0 < In1 + 1.0)
					{
						Need = std::max(Need, RouteClear(UpSegs, Use.Down, Earliest));
					}
					if (Out0 < Use.In1 + 1.0 && Use.In0 < Out1 + 1.0)
					{
						Need = std::max(Need, RouteClear(DownSegs, Use.Up, Earliest));
					}
					if (Need > Earliest)
					{
						Earliest = Need;
						bMoved = true;
					}
				}
			}
		}
	}
	else
	{
		// 같은 주차장의 다른 칸으로 옮겨 세운다
		const FYardSlot& B = (*SlotList)[static_cast<size_t>(To)];
		const FAccess& AccessB = Access[static_cast<size_t>(To)];
		const FColumn& ColB = Columns[static_cast<size_t>(AccessB.Column)];
		ColumnB = AccessB.Column;
		const bool bNorthTo = Reach(To, AccessB.bFromNorth) ? AccessB.bFromNorth : !AccessB.bFromNorth;
		AisleB = bNorthTo ? ColB.NorthAisle : ColB.SouthAisle;
		double BX = 0.0, BY = 0.0;
		Lot.World(ColB.U, AisleB, BX, BY);
		if (Lot.bRoad)
		{
			// 통로가 하나다. 가는 쪽의 차로로 옮긴다
			const double Dir = ColB.U > ColA.U ? 1.0 : -1.0;
			R.Spin(R.Now.Yaw + WrapDeg(Lot.Yaw + (Dir > 0.0 ? 0.0 : 180.0) - R.Now.Yaw), TurnTime);
			if (std::fabs(ColB.U - ColA.U) > 12.0)
			{
				Lot.World(ColA.U + Dir * 6.0, AisleA - Dir * RoadLane, X, Y);
				R.Move(X, Y, RobotSpeed);
				Lot.World(ColB.U - Dir * 6.0, AisleA - Dir * RoadLane, X, Y);
				R.Move(X, Y, RobotSpeed);
			}
		}
		else if (std::fabs(AisleB - AisleA) < 0.01)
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
			const double ViaX = bNorthward ? CorridorNorth : CorridorSouth;
			R.Move(std::max(A.X - 6.0, ViaX + 0.5), AisleA + Lane, RobotSpeed);
			R.Move(ViaX, AisleA + Lane, RobotSpeed);
			R.Spin(bNorthward ? 90.0 : -90.0, TurnTime);
			R.Move(ViaX, AisleB - Lane, RobotSpeed);
			R.Spin(0.0, TurnTime);
			R.Move(std::max(B.X - 6.0, ViaX + 0.5), AisleB - Lane, RobotSpeed);
		}
		R.Move(BX, BY, RobotSpeed);
		R.Spin(R.Now.Yaw + WrapDeg(B.Yaw - R.Now.Yaw), TurnTime);
		Earliest = std::max(Earliest, ColumnBusy[static_cast<size_t>(ColumnB)] + 1.0 - R.Now.T);
		R.Move(B.X, B.Y, RobotSlot);
		R.Hold(LiftTime, 1.0, 0.0);
		TDrop = R.Now.T;
		R.Hold(GripTime, 0.0, 0.0);
		R.Move(BX, BY, RobotSlot * 1.5);
		TExitB = R.Now.T;
		if (Lot.bRoad)
		{
			RoadHome(R, ColB);
		}
		else
		{
			const bool bDown = AisleB > Home.Y;
			const double BackX = bDown ? CorridorSouth : CorridorNorth;
			R.Spin(0.0, TurnEmpty);
			R.Move(std::max(B.X - 6.0, BackX + 0.5), AisleB + Lane, RobotEmpty);
			R.Move(BackX, AisleB + Lane, RobotEmpty);
			R.Spin(bDown ? -90.0 : 90.0, TurnEmpty);
			R.Move(BackX, Home.Y, RobotEmpty);
		}
	}
	R.Spin(R.Now.Yaw + WrapDeg(0.0 - R.Now.Yaw), TurnEmpty);
	R.Move(Home.X, Home.Y, RobotEmpty);
	const double Cut[2] = {TLift, TDrop + GripTime};
	const double MinShift[3] = {First, Earliest, -Never};
	if (Lot.bCross && Kind == 1)
	{
		// 완성차 도로 위에 있는 동안을 찾아 둔다
		const double CX = (Lot.CrossOut[0] + Lot.CrossBack[0]) / 2, CY = (Lot.CrossOut[1] + Lot.CrossBack[1]) / 2;
		Job.CrossLot = ColA.Lot;
		bool bOn = false;
		for (size_t I = 0; I + 1 < Job.Keys.size(); ++I)
		{
			const FKey& K0 = Job.Keys[I];
			const FKey& K1 = Job.Keys[I + 1];
			const double Span = std::hypot(K1.X - K0.X, K1.Y - K0.Y);
			if (std::min(std::hypot(K0.X - CX, K0.Y - CY), std::hypot(K1.X - CX, K1.Y - CY)) > CrossReach + Span)
			{
				continue;
			}
			const int N = std::max(1, static_cast<int>(std::ceil((K1.T - K0.T) / 0.25)));
			for (int S = 0; S <= N; ++S)
			{
				const double F = static_cast<double>(S) / N, T = K0.T + (K1.T - K0.T) * F;
				const bool bHere = std::hypot(K0.X + (K1.X - K0.X) * F - CX, K0.Y + (K1.Y - K0.Y) * F - CY) < CrossReach;
				if (bHere && !bOn)
				{
					Job.Cross.push_back({T, T});
				}
				if (bHere)
				{
					Job.Cross.back().second = T;
				}
				bOn = bHere;
			}
		}
	}
	if (!Settle(Job, Cut, MinShift, TLift, TDrop, R.Now.T))
	{
		++Late, ++LateBy[3];
	}
	if (!Job.Cross.empty())
	{
		std::vector<std::pair<double, double>>& Robots = Lots[static_cast<size_t>(ColA.Lot)].Robots;
		if (Robots.size() > 256)                            // 오래된 것은 지운다
		{
			Robots.erase(Robots.begin(), Robots.begin() + 128);
		}
		for (const std::pair<double, double>& On : Job.Cross)
		{
			const double Shift = Job.Shift[On.first >= Cut[1] - 1e-6 ? 2 : On.first >= Cut[0] - 1e-6 ? 1 : 0];
			Robots.push_back({Shift + On.first, Shift + On.second});
		}
	}
	PairFree[static_cast<size_t>(Job.Pair)] = Job.TFree + 1.0;

	// 칸을 비운다. 차가 들릴 때까지는 그 자리에 서 있다
	Held[static_cast<size_t>(From)] = Free;
	ColumnBusy[static_cast<size_t>(ColumnA)] = std::max(ColumnBusy[static_cast<size_t>(ColumnA)], Job.Shift[1] + TLeaveA);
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
		S.LaneBusy[static_cast<size_t>(DeckLane)] = Job.Shift[2] + TExitB;
		++S.Filled[static_cast<size_t>(DeckLane)];
		S.LastExit = std::max(S.LastExit, Job.Shift[2] + TLand);
		if (TRouteOut >= 0.0)
		{
			S.RouteLead[static_cast<size_t>(HubIndex)] = std::min(S.RouteLead[static_cast<size_t>(HubIndex)], TRouteIn);
			S.RouteSpan = std::max(S.RouteSpan, Job.Shift[2] + TRouteOut - Job.Shift[1] - TRouteIn);
			if (S.RouteUse.size() > 256)                     // 오래된 것은 지운다
			{
				S.RouteUse.erase(S.RouteUse.begin(), S.RouteUse.begin() + 128);
			}
			FShip::FRouteUse Use{Job.Shift[1] + TRouteIn, Job.Shift[1] + TRouteTop, Job.Shift[2] + TBackIn, Job.Shift[2] + TRouteOut, UpSegs, DownSegs};
			for (FShip::FRouteSeg& Seg : Use.Up)
			{
				Seg.T0 += Job.Shift[1];
				Seg.T1 += Job.Shift[1];
			}
			for (FShip::FRouteSeg& Seg : Use.Down)
			{
				Seg.T0 += Job.Shift[2];
				Seg.T1 += Job.Shift[2];
			}
			S.RouteUse.push_back(std::move(Use));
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
		ColumnBusy[static_cast<size_t>(ColumnB)] = std::max(ColumnBusy[static_cast<size_t>(ColumnB)], Job.Shift[2] + TExitB);
		if (Kind == 3)
		{
			++Relocated;                                    // 재배치 목록의 일은 옮겨 세움으로 세지 않는다
			RelocLastDrop = std::max(RelocLastDrop, Job.TDrop);
		}
		else
		{
			++Rehandles;
		}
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
		++Late, ++LateBy[4];                                // 셔틀이 아직 돌아오지 않았다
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
	// 공장으로 가는 차로를 건너는 차(공장 출구, 인계 구역 들머리)와 마주치지 않는 때에 떠난다
	const double Boarding = 0.8 * Seats + 5.0;
	for (int Try = 0; Try < 200; ++Try)
	{
		double Hold = 0.0;
		for (const FCrossing& C : Crossings)
		{
			Hold = std::max(Hold, Clearance(C.Times, Board + Boarding + C.ShuttleT, CrossGap));
		}
		for (const FLot& Lot : Lots)
		{
			Hold = std::max(Hold, Lot.bCross ? ClearOf(Lot.Robots, Board + Boarding + Lot.ShuttleOutT, RobotGap) : 0.0);
		}
		if (Hold <= 0.0)
		{
			break;
		}
		Board += Hold;
	}
	Trip.TReady = Ready;
	Trip.TShow = Show;
	Trip.TBoard = Board;
	Trip.TDepart = Board + Boarding;
	for (FCrossing& C : Crossings)
	{
		InsertSorted(C.Shuttles, Trip.TDepart + C.ShuttleT);
	}
	Trip.TFactory = Trip.TDepart + TravelTime(FactoryStop, ShuttleSpeed, ShuttleAccel);
	Trip.TAlight = Trip.TFactory + 3.0;
	// 회차를 마치고 나가는 차로에 들 때 완성차 사이의 빈틈 가운데로 맞춘다
	const FJob& Last = Jobs[static_cast<size_t>(EvJobs.back())];
	double Leave = Trip.TFactory + ShuttleDwell;
	const double ToMerge = TimeToReach(MergeAt - FactoryStop, ShuttleSpeed, ShuttleAccel);
	const double CarPass = Last.TOff + Sources[0].Board + TimeToReach(CarToMerge, DriveSpeed, DriveAccel);
	const double Phase = Mod(Leave + ToMerge - CarPass, TaktSec);
	if (std::fabs(Phase - 0.5 * TaktSec) > 0.15 * TaktSec)
	{
		Leave += Mod(0.5 * TaktSec - Phase, TaktSec);
	}
	// 다른 공장의 차가 이미 잡아 둔 틈이면 한 대씩 뒤로 미룬다
	const auto RobotAhead = [this](double At)
	{
		for (const FLot& Lot : Lots)
		{
			if (Lot.bCross && ClearOf(Lot.Robots, At + Lot.ShuttleBackT, RobotGap) > 0.0)
			{
				return true;
			}
		}
		return false;
	};
	for (int Try = 0; Try < 30 && (Clearance(Passes, Leave + ShuttleToRef, Headway) > 0.0 || RobotAhead(Leave)); ++Try)
	{
		Leave += TaktSec;
	}
	for (FLot& Lot : Lots)
	{
		if (Lot.bCross)
		{
			InsertSorted(Lot.Pass, Trip.TDepart + Lot.ShuttleOutT);
			InsertSorted(Lot.Pass, Leave + Lot.ShuttleBackT);
		}
	}
	InsertSorted(Passes, Leave + ShuttleToRef);
	InsertSorted(MergeTimes, Leave + ToMerge);
	Trip.TLeave = Leave;
	Trip.TYard = Leave + TravelTime(ShuttlePath.Length() - FactoryStop, ShuttleSpeed, ShuttleAccel);
	Ready = Trip.TYard + 3.0;
	Trip.bPlanned = true;
	ShuttleTrips[static_cast<size_t>(Trip.Shuttle)].push_back(Index);
	MaxSpan = std::max(MaxSpan, Trip.TYard - Last.TOff + TaktSec * Seats);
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
	const FSource& Src = Sources[static_cast<size_t>(Job.Source)];
	Out.Sequence = Job.Sequence;
	Out.bVisible = true;
	if (T < Job.TArrive)
	{
		if (!Src.bDrivers && T < Job.TDepart - 3.0)
		{
			Out.bVisible = false;                           // 아직 공장 안에 있다
			return;
		}
		const FRoadPath& Path = Src.Drive[static_cast<size_t>(Job.Bay)];
		Path.At(Travelled(T - Job.TDepart, Path.Length(), DriveSpeed, DriveAccel), Out.X, Out.Y, Out.Z, Out.Yaw);
		Out.Phase = T < Job.TDepart ? EYardCarPhase::AtDoor : EYardCarPhase::Driving;
		if (T < Job.TDepart)
		{
			Out.Yaw = Src.Door[2];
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
	Out.Z = (Key.bZ ? Key.Z : Ground.Height(Out.X, Out.Y)) + Key.Lift * LiftHeight;
	Out.Phase = EYardCarPhase::Carried;
}

void FYardFlow::TargetOf(const FJob& Job, double T, FYardTarget& Out) const
{
	Out.Sequence = Job.Sequence;
	Out.Slot = Job.Slot;
	Out.bCarried = !Job.Keys.empty() && T >= Job.TLift;
	Out.Path.clear();
	if (!Out.bCarried)
	{
		return;
	}
	const auto Add = [this, &Out](const FKey& Key)
	{
		const size_t N = Out.Path.size();
		if (N >= 3 && std::hypot(Out.Path[N - 3] - Key.X, Out.Path[N - 2] - Key.Y) < 0.05)
		{
			return;
		}
		Out.Path.push_back(Key.X);
		Out.Path.push_back(Key.Y);
		Out.Path.push_back(Key.bZ ? Key.Z : Ground.Height(Key.X, Key.Y));
	};
	FKey Here;
	PoseOf(Job, T, Here);
	Add(Here);
	for (const FKey& Key : Job.Keys)
	{
		if (Key.T > T && Key.T <= Job.TDrop + 1e-6)
		{
			Add(Key);
		}
	}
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
	else if (!Job->bRide)
	{
		// 걸어 나간 작업자는 같은 셔틀 편이 공장에 닿을 때 다시 나타난다
		const std::map<long long, FTrip>::const_iterator Found = Trips.find(Job->Trip);
		if (Found == Trips.end() || !Found->second.bPlanned || T < Found->second.TAlight + 1.5 * static_cast<double>(Seat))
		{
			return;
		}
		const FWalk Back = WalkBack(*Job, Found->second);
		if (T < Back.End())
		{
			Back.At(T, Out);
		}
		else
		{
			Stand(Standby[Spot * 2], Standby[Spot * 2 + 1], 90.0);
		}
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
	Out.Targets.clear();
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
			if (!Out.Cars.back().bVisible)
			{
				Out.Cars.pop_back();
			}
			if (Job.Slot >= 0)
			{
				Out.Targets.emplace_back();
				TargetOf(Job, T, Out.Targets.back());
			}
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
		if (Move.Kind >= 2 && T >= Move.TStart && T < Move.TDrop)
		{
			Out.Targets.emplace_back();
			TargetOf(Move, T, Out.Targets.back());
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
	const double Cell = 10.0;                              // 세워 둔 차는 칸으로 나눠 두고 가까운 것만 견준다
	const auto CellOf = [Cell](double X, double Y)
	{
		return static_cast<long long>(std::floor(X / Cell)) * 1000003LL + static_cast<long long>(std::floor(Y / Cell));
	};
	int Bad = 0, Lines = 0;
	FYardFrame Frame;
	std::vector<FYardParked> Still;
	std::vector<FItem> Items, Fixed;
	std::unordered_map<long long, std::vector<int>> Grid;
	int Stamp = -1;
	for (double T = T0; T <= T1; T += Step)
	{
		Evaluate(T, Frame);
		if (Frame.ParkedStamp != Stamp)
		{
			Stamp = Frame.ParkedStamp;
			Parked(T, Still);
			Fixed.clear();
			Grid.clear();
			for (const FYardParked& P : Still)
			{
				FItem Item;
				Item.Rect = {P.X, P.Y, P.Yaw, 2.645, 1.02, P.Z};
				Item.Kind = 4;
				Item.Id = P.Sequence;
				Grid[CellOf(P.X, P.Y)].push_back(static_cast<int>(Fixed.size()));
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
			if (Grid.empty())
			{
				continue;
			}
			for (int DX = -1; DX <= 1; ++DX)
			{
				for (int DY = -1; DY <= 1; ++DY)
				{
					const std::unordered_map<long long, std::vector<int>>::const_iterator Found = Grid.find(CellOf(A.Rect.X + DX * Cell, A.Rect.Y + DY * Cell));
					if (Found == Grid.end())
					{
						continue;
					}
					for (const int F : Found->second)
					{
						const FItem& B = Fixed[static_cast<size_t>(F)];
						if (A.Owner != B.Id && Overlap(A.Rect, B.Rect))       // 방금 내려놓은 차 밑의 로봇은 겹친 것이 아니다
						{
							Hit(A, B);
						}
					}
				}
			}
		}
	}
	return Bad;
}

std::string FYardFlow::PairName(int Pair) const
{
	if (Pair < 0 || Pair >= NumPairs())
	{
		return std::string();
	}
	const FHub& Hub = Hubs[static_cast<size_t>(PairHub[static_cast<size_t>(Pair)])];
	char Name[16];
	std::snprintf(Name, sizeof(Name), "%s%02d", Hub.Id.c_str(), Pair - Hub.FirstPair + 1);
	return Name;
}

void FYardFlow::PairWork(int Pair, double T, FPairWork& Out) const
{
	Out = FPairWork();
	if (!bReady || Pair < 0 || Pair >= NumPairs())
	{
		return;
	}
	Out.X = Homes[static_cast<size_t>(Pair)].X;
	Out.Y = Homes[static_cast<size_t>(Pair)].Y;
	const std::vector<int>& List = PairJobs[static_cast<size_t>(Pair)];
	for (size_t I = List.size(); I-- > 0;)
	{
		const FJob& Job = Work(List[I]);
		if (Job.TStart > T)
		{
			continue;
		}
		if (T > Job.TFree)
		{
			break;                                          // 마지막 일을 마치고 대기 자리에 있다
		}
		FKey Key;
		PoseOf(Job, T, Key);
		Out.X = Key.X;
		Out.Y = Key.Y;
		Out.Kind = Job.Kind == 1 ? EPairWork::Load : Job.Kind == 2 ? EPairWork::Rehandle : Job.Kind == 3 ? EPairWork::Relocate : EPairWork::Park;
		Out.Phase = T < Job.TLift ? 0 : T < Job.TDrop ? 1 : 2;
		Out.Sequence = Job.Sequence;
		Out.Slot = Job.Kind == 1 ? -1 : Job.Slot;
		Out.From = Job.Kind == 0 ? -1 : Job.From;
		Out.Ship = Job.Kind == 1 ? Job.Ship : -1;
		Out.TStart = Job.TStart;
		Out.TFree = Job.TFree;
		return;
	}
}

void FYardFlow::PairSpans(int Pair, double T, std::vector<std::pair<double, double>>& Out) const
{
	Out.clear();
	if (!bReady || Pair < 0 || Pair >= NumPairs())
	{
		return;
	}
	for (const int Ref : PairJobs[static_cast<size_t>(Pair)])
	{
		const FJob& Job = Work(Ref);
		if (Job.TStart > T)
		{
			break;
		}
		Out.emplace_back(Job.TStart, Job.TFree);
	}
}

int FYardFlow::Blockers(int Slot) const
{
	if (Slot < 0 || Slot >= static_cast<int>(Access.size()) || Access[static_cast<size_t>(Slot)].Column < 0)
	{
		return -1;
	}
	const FAccess& A = Access[static_cast<size_t>(Slot)];
	const std::vector<int>& Rows = Columns[static_cast<size_t>(A.Column)].Rows;
	int N = 0;
	for (size_t I = 0; I < Rows.size(); ++I)
	{
		const FAccess& Other = Access[static_cast<size_t>(Rows[I])];
		const bool bFront = A.bFromNorth ? static_cast<int>(I) > A.Index : static_cast<int>(I) < A.Index;
		N += bFront && Other.bFromNorth == A.bFromNorth && Held[static_cast<size_t>(Rows[I])] != Free ? 1 : 0;
	}
	return N;
}

bool FYardFlow::FrontSlots(int Slot, bool bFromNorth, std::vector<int>& Out) const
{
	Out.clear();
	if (Slot < 0 || Slot >= static_cast<int>(Access.size()) || Access[static_cast<size_t>(Slot)].Column < 0)
	{
		return false;
	}
	const FAccess& A = Access[static_cast<size_t>(Slot)];
	const FColumn& Col = Columns[static_cast<size_t>(A.Column)];
	if (bFromNorth ? !Col.bNorth : !Col.bSouth)
	{
		return false;
	}
	const int N = static_cast<int>(Col.Rows.size());
	for (int I = bFromNorth ? N - 1 : 0; I != A.Index; I += bFromNorth ? -1 : 1)
	{
		Out.push_back(Col.Rows[static_cast<size_t>(I)]);
	}
	return true;
}

void FYardFlow::ShipSpot(int Ship, double& X, double& Y, double& Z) const
{
	const FShip& S = LoadShips[static_cast<size_t>(Ship)];
	X = S.X;
	Y = S.Y;
	Z = S.Z;
}

int FYardFlow::NumAboardShip(int Ship, double T) const
{
	int N = 0;
	for (const FDeckStay& Stay : Aboard)
	{
		N += Stay.Ship == Ship && Stay.TIn <= T ? 1 : 0;           // 갑판을 비운 뒤에도 그 배에 실린 차로 센다
	}
	return N;
}

// ---------------------------------------------------------------- 운영 이벤트

void FYardFlow::SetClosed(const std::vector<int>& SlotIds, bool bClosed)
{
	Closed.resize(Held.size(), 0);
	for (const int Slot : SlotIds)
	{
		if (Slot >= 0 && Slot < static_cast<int>(Closed.size()))
		{
			Closed[static_cast<size_t>(Slot)] = bClosed ? 1 : 0;
			if (bClosed && Slot < static_cast<int>(NoPark.size()))
			{
				NoPark[static_cast<size_t>(Slot)] = 0;
			}
		}
	}
	if (!Queue.empty())
	{
		CountWaiting();                                     // 지금 실을 차례가 바뀔 수 있다
	}
}

void FYardFlow::SetNoPark(const std::vector<int>& SlotIds, bool bOn)
{
	NoPark.resize(Held.size(), 0);
	for (const int Slot : SlotIds)
	{
		if (Slot >= 0 && Slot < static_cast<int>(NoPark.size()))
		{
			NoPark[static_cast<size_t>(Slot)] = bOn ? 1 : 0;
		}
	}
}

int FYardFlow::NumClosed() const
{
	return static_cast<int>(std::count(Closed.begin(), Closed.end(), 1));
}

void FYardFlow::SetPairDown(int Pair, double TFrom, double TUntil)
{
	if (Pair < 0 || Pair >= NumPairs())
	{
		return;
	}
	PairDown.resize(Homes.size(), std::make_pair(Never, -Never));
	PairDown[static_cast<size_t>(Pair)] = {TFrom, TUntil};
	// 맡은 일은 마친다. 그 뒤로 고장이 끝날 때까지 빈 조로 보이지 않게 한다
	PairFree[static_cast<size_t>(Pair)] = std::max(PairFree[static_cast<size_t>(Pair)], TUntil);
}

bool FYardFlow::IsPairDown(int Pair, double T) const
{
	if (Pair < 0 || Pair >= static_cast<int>(PairDown.size()))
	{
		return false;
	}
	const std::pair<double, double>& Down = PairDown[static_cast<size_t>(Pair)];
	return T >= Down.first && T < Down.second;
}

int FYardFlow::QueueRelocations(const std::vector<FYardRelocation>& List, double T)
{
	Reserved.resize(Held.size(), 0);
	int Added = 0;
	for (const FYardRelocation& R : List)
	{
		const int N = static_cast<int>(Held.size());
		const bool bSlots = R.From >= 0 && R.From < N && R.To >= 0 && R.To < N && R.From != R.To;
		const bool bAccess = bSlots && Access[static_cast<size_t>(R.From)].Column >= 0 && Access[static_cast<size_t>(R.To)].Column >= 0;
		const bool bLot = bAccess && Columns[static_cast<size_t>(Access[static_cast<size_t>(R.From)].Column)].Lot == Columns[static_cast<size_t>(Access[static_cast<size_t>(R.To)].Column)].Lot;
		if (!bLot || Held[static_cast<size_t>(R.To)] != Free || Reserved[static_cast<size_t>(R.To)] != 0 || IsClosed(R.To))
		{
			++RelocSkipped;                                 // 다른 주차장이거나, 옮길 칸이 비어 있지 않거나 사용 불가다
			continue;
		}
		Reserved[static_cast<size_t>(R.To)] = 1;
		RelocQueue.push_back(R);
		++Added;
	}
	RelocNow = std::max(RelocNow, T);
	RelocProgress = std::max(RelocProgress, T);
	return Added;
}

// 그 칸에 차를 세우면, 지금은 닿을 수 있는 같은 열의 잡아 둔 칸에 닿을 수 없게 되는가
bool FYardFlow::CutsReserved(int Slot)
{
	const auto Reachable = [this](int Row) { return Reach(Row, true) || Reach(Row, false); };
	for (const int Row : Columns[static_cast<size_t>(Access[static_cast<size_t>(Slot)].Column)].Rows)
	{
		if (Row == Slot || Reserved[static_cast<size_t>(Row)] == 0 || !Reachable(Row))
		{
			continue;
		}
		const long long Was = Held[static_cast<size_t>(Slot)];
		Held[static_cast<size_t>(Slot)] = 0;                // 잠깐 세워 본다 (Free 가 아니면 된다)
		const bool bCuts = !Reachable(Row);
		Held[static_cast<size_t>(Slot)] = Was;
		if (bCuts)
		{
			return true;
		}
	}
	return false;
}

void FYardFlow::PumpRelocations(double T, std::vector<FYardEvent>& Events)
{
	const double Lead = 20.0;                               // 로봇이 비기 이만큼 전에 다음 일을 정한다
	const double GiveUp = 3600.0;                           // 이만큼 아무것도 옮기지 못하면 남은 줄을 건너뛴다
	const double ColumnSoon = 90.0;                         // 로봇이 열에 닿을 무렵까지 비는 열은 빈 열로 본다
	while (bReady && !RelocQueue.empty())
	{
		// 맨 앞 줄의 인계 구역에서 선적·재배치를 맡는 조가 가장 먼저 비는 때
		const FYardRelocation& Front = RelocQueue.front();
		const int FrontSlot = StayOf(Front.Sequence) ? StayOf(Front.Sequence)->Slot : Front.From;
		const int HubIndex = Lots[static_cast<size_t>(Columns[static_cast<size_t>(Access[static_cast<size_t>(FrontSlot >= 0 ? FrontSlot : Front.From)].Column)].Lot)].Hub;
		const FHub& Hub = Hubs[static_cast<size_t>(HubIndex)];
		const int Dedicated = SplitReloc.empty() ? 0 : SplitReloc[static_cast<size_t>(HubIndex)];
		const double Ready = *std::min_element(PairFree.begin() + Hub.FirstPair + (Dedicated > 0 ? Hub.NumPairs - Dedicated : ParkingPairs(HubIndex)), PairFree.begin() + Hub.FirstPair + Hub.NumPairs);
		const double P = std::max(RelocNow, Ready - Lead);
		if (P > T)
		{
			break;
		}
		// 목록 차례대로 보되, 앞이 막혔거나 아직 오는 중인 차는 뒤로 미룬다
		// 같은 열의 차를 잇따라 맡기면 앞 로봇이 열을 비울 때까지 로봇이 서서 기다린다. 열이 비어 있는 줄을 먼저 맡기고, 없으면 목록에서 가장 앞선 줄을 맡긴다
		// 옮겨 세우면 같은 열의 더 안쪽에 잡아 둔 칸으로 갈 길이 막히는 줄은 안쪽부터 채우도록 미룬다. 그런 줄만 남아 한참 멈추면 그때 맡긴다
		int Pick = -1, Later = -1, Cut = -1;
		bool bPickNorth = false, bLaterNorth = false, bCutNorth = false;
		for (size_t I = 0; I < RelocQueue.size() && Pick < 0; ++I)
		{
			FYardRelocation& R = RelocQueue[I];
			const FStay* Stay = StayOf(R.Sequence);
			if (!Stay || Stay->TOut < Never)
			{
				continue;                                   // 아래에서 지운다 (실렸거나 다른 일로 칸을 떠났다)
			}
			if (Stay->TIn > P)
			{
				continue;
			}
			R.From = Stay->Slot;
			const FAccess& A = Access[static_cast<size_t>(R.From)];
			if (A.Column < 0 || Columns[static_cast<size_t>(A.Column)].Lot != Columns[static_cast<size_t>(Access[static_cast<size_t>(R.To)].Column)].Lot)
			{
				continue;
			}
			const bool bOut = Reach(R.From, A.bFromNorth) ? true : Reach(R.From, !A.bFromNorth);
			const bool bIn = Reach(R.To, true) || Reach(R.To, false);
			if (bOut && bIn && Held[static_cast<size_t>(R.To)] == Free && !IsClosed(R.From) && !IsClosed(R.To))
			{
				const bool bNorth = Reach(R.From, A.bFromNorth) ? A.bFromNorth : !A.bFromNorth;
				if (CutsReserved(R.To))
				{
					bCutNorth = Cut < 0 ? bNorth : bCutNorth;
					Cut = Cut < 0 ? static_cast<int>(I) : Cut;
					continue;
				}
				const double Busy = std::max(ColumnBusy[static_cast<size_t>(A.Column)], ColumnBusy[static_cast<size_t>(Access[static_cast<size_t>(R.To)].Column)]);
				if (Busy <= P + ColumnSoon)
				{
					Pick = static_cast<int>(I);
					bPickNorth = bNorth;
				}
				else if (Later < 0)
				{
					Later = static_cast<int>(I);
					bLaterNorth = bNorth;
				}
			}
		}
		if (Pick < 0 && Later >= 0)
		{
			Pick = Later;
			bPickNorth = bLaterNorth;
		}
		if (Pick < 0 && P - RelocProgress > GiveUp / 2)
		{
			Pick = Cut;
			bPickNorth = bCutNorth;
		}
		// 더 옮길 수 없는 줄을 지운다
		const size_t Before = RelocQueue.size();
		for (size_t I = RelocQueue.size(); I-- > 0;)
		{
			const FYardRelocation& R = RelocQueue[I];
			const FStay* Stay = StayOf(R.Sequence);
			const bool bGone = !Stay || Stay->TOut < Never;
			const bool bTaken = Held[static_cast<size_t>(R.To)] != Free;
			bool bOtherLot = false, bClosed = false;
			if (!bGone)
			{
				const int Column = Access[static_cast<size_t>(Stay->Slot)].Column;
				bOtherLot = Column < 0 || Columns[static_cast<size_t>(Column)].Lot != Columns[static_cast<size_t>(Access[static_cast<size_t>(R.To)].Column)].Lot;
				// 사용 불가가 시작되면 그 칸의 차는 꺼내지 못하고, 그 칸으로 옮겨 세우지도 못한다
				bClosed = IsClosed(Stay->Slot) || IsClosed(R.To);
			}
			if (static_cast<int>(I) != Pick && (bGone || bTaken || bOtherLot || bClosed))
			{
				Reserved[static_cast<size_t>(R.To)] = 0;
				RelocQueue.erase(RelocQueue.begin() + static_cast<long>(I));
				Pick -= Pick > static_cast<int>(I) ? 1 : 0;
				++RelocSkipped;
				++RelocWhy[bGone ? 0 : bTaken ? 1 : bOtherLot ? 2 : 4];
			}
		}
		if (Pick < 0)
		{
			if (RelocQueue.size() != Before)
			{
				continue;
			}
			if (P - RelocProgress > GiveUp)
			{
				for (const FYardRelocation& R : RelocQueue)
				{
					Reserved[static_cast<size_t>(R.To)] = 0;
				}
				RelocSkipped += static_cast<int>(RelocQueue.size());
				RelocWhy[3] += static_cast<int>(RelocQueue.size());
				RelocQueue.clear();
				break;
			}
			RelocNow = P + 15.0;                            // 조금 뒤에 다시 본다
			continue;
		}
		const FYardRelocation R = RelocQueue[static_cast<size_t>(Pick)];
		RelocQueue.erase(RelocQueue.begin() + Pick);
		Reserved[static_cast<size_t>(R.To)] = 0;
		RelocNow = P;
		RelocProgress = P;
		PlanMove(3, R.Sequence, R.From, bPickNorth, R.To, -1, 0, P, Events);
		if (!Queue.empty())
		{
			CountWaiting();
		}
	}
}

void FYardFlow::Totals(double T0, double T1, FYardTotals& Out) const
{
	Out = FYardTotals();
	const auto Add = [&](const FJob& Job)
	{
		if (Job.TStart < T0 || Job.TStart > T1)
		{
			return;
		}
		Out.RobotWorkS += std::min(Job.TFree, T1) - Job.TStart;
		for (size_t I = 1; I < Job.Keys.size(); ++I)
		{
			const FKey& A = Job.Keys[I - 1];
			const FKey& B = Job.Keys[I];
			Out.RobotDistanceM += std::hypot(B.X - A.X, B.Y - A.Y);      // 그 일의 동선 전체
		}
		if (Job.Kind == 3)
		{
			Out.RelocWorkS += Job.TFree - Job.TStart;
		}
	};
	double WaitSum = 0.0;
	for (const FJob& Job : Jobs)
	{
		if (Job.Slot >= 0)
		{
			Add(Job);
		}
		if (Job.TOff >= T0 && Job.TOff <= T1)
		{
			const double ExitWait = std::max(0.0, Job.TDepart - (Job.TOff + Sources[static_cast<size_t>(Job.Source)].Board));
			WaitSum += ExitWait;
			Out.ExitWaitMaxS = std::max(Out.ExitWaitMaxS, ExitWait);
			++Out.Exits;
		}
	}
	for (const FJob& Move : Moves)
	{
		Add(Move);
	}
	Out.ExitWaitAvgS = Out.Exits > 0 ? WaitSum / Out.Exits : 0.0;
}

void FYardFlow::PairUse(int Pair, double T0, double T1, FPairUse& Out) const
{
	Out = FPairUse();
	if (!bReady || Pair < 0 || Pair >= NumPairs())
	{
		return;
	}
	for (const int Ref : PairJobs[static_cast<size_t>(Pair)])
	{
		const FJob& Job = Work(Ref);
		const int Kind = Ref >= 0 ? 0 : std::min(3, std::max(1, Job.Kind));
		Out.WorkS[Kind] += std::max(0.0, std::min(Job.TFree, T1) - std::max(Job.TStart, T0));
		Out.Jobs[Kind] += Job.TStart >= T0 && Job.TStart <= T1 ? 1 : 0;
	}
	if (static_cast<size_t>(Pair) < PairDown.size())
	{
		const std::pair<double, double>& Down = PairDown[static_cast<size_t>(Pair)];
		Out.DownS = std::max(0.0, std::min(Down.second, T1) - std::max(Down.first, T0));
	}
}

void FYardFlow::LoadRows(double T0, double T1, std::vector<FLoadRow>& Out) const
{
	Out.clear();
	for (const FJob& Job : Moves)
	{
		if (Job.Kind == 1 && Job.TDrop >= T0 && Job.TDrop <= T1)
		{
			FLoadRow Row;
			Row.Sequence = Job.Sequence;
			Row.Ship = Job.Ship;
			Row.Pair = Job.Pair;
			Row.From = Job.From;
			const std::unordered_map<long long, double>::const_iterator Found = QueuedAt.find(Job.Sequence);
			Row.TQueued = Found == QueuedAt.end() ? -1.0 : Found->second;
			Row.TStart = Job.TStart;
			Row.TLift = Job.TLift;
			Row.TDrop = Job.TDrop;
			Out.push_back(Row);
		}
	}
}

void FYardFlow::MoveRows(double T0, double T1, std::vector<FMoveRow>& Out) const
{
	Out.clear();
	for (const FJob& Job : Moves)
	{
		if (Job.TStart >= T0 && Job.TStart <= T1)
		{
			FMoveRow Row;
			Row.Kind = Job.Kind;
			Row.Pair = Job.Pair;
			Row.From = Job.From;
			Row.Sequence = Job.Sequence;
			Row.TPrevFree = Job.TPrevFree;
			Row.TPlan = Job.TOff;
			Row.TFirst = Job.TFirst;
			Row.TStart = Job.TStart;
			Row.TLift = Job.TLift;
			Row.TDrop = Job.TDrop;
			Row.TFree = Job.TFree;
			Out.push_back(Row);
		}
	}
}

void FYardFlow::ExitWaits(double T0, double T1, std::vector<FExitWait>& Out) const
{
	Out.clear();
	for (const FJob& Job : Jobs)
	{
		if (Job.TOff >= T0 && Job.TOff <= T1)
		{
			FExitWait W;
			W.Sequence = Job.Sequence;
			W.Source = Job.Source;
			W.Pair = Job.Slot >= 0 ? Job.Pair : -1;
			W.Slot = Job.Slot;
			W.TOff = Job.TOff;
			W.TDepart = Job.TDepart;
			W.WaitS = std::max(0.0, Job.TDepart - (Job.TOff + Sources[static_cast<size_t>(Job.Source)].Board));
			Out.push_back(W);
		}
	}
}

bool FYardFlow::Preload(long long Sequence, int Slot, double T)
{
	if (!bReady || Slot < 0 || Slot >= static_cast<int>(Held.size()) || Held[static_cast<size_t>(Slot)] != Free || StayIndex.count(Sequence))
	{
		return false;
	}
	Held[static_cast<size_t>(Slot)] = Sequence;
	StayIndex[Sequence] = static_cast<int>(Stays.size());
	Stays.push_back({Sequence, Slot, T, Never});
	DropTimes.insert(std::upper_bound(DropTimes.begin(), DropTimes.end(), T), T);
	return true;
}
}
