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
	for (const int Slot : Order)
	{
		if (CanPark(Slot))
		{
			return Slot;
		}
	}
	return -1;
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
	if (FJob* Job = const_cast<FJob*>(JobOf(Held[static_cast<size_t>(Slot)])))
	{
		Job->bReleased = true;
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

	Job.Pair = 0;
	for (size_t P = 1; P < PairFree.size(); ++P)
	{
		if (PairFree[P] < PairFree[static_cast<size_t>(Job.Pair)])
		{
			Job.Pair = static_cast<int>(P);
		}
	}
	const FVec3& Home = Homes[static_cast<size_t>(Job.Pair)];
	const FVec3& Bay = Bays[static_cast<size_t>(Job.Bay)];

	// 시각 0 에서 시작하는 동선. 곧게 가는 구간과 제자리 회전만 쓴다.
	std::vector<FKey>& K = Job.Keys;
	K.clear();
	FKey Now;
	Now.X = Home.X;
	Now.Y = Home.Y;
	K.push_back(Now);
	const auto Move = [&K, &Now](double X, double Y, double Speed)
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
	};
	const auto Spin = [&K, &Now](double Yaw, double Quarter)
	{
		const double D = std::fabs(WrapDeg(Yaw - Now.Yaw));
		if (D < 1e-6)
		{
			return;
		}
		Now.T += Quarter * D / 90.0;
		Now.Yaw = Yaw;
		K.push_back(Now);
	};
	const auto Hold = [&K, &Now](double Seconds, double Arm, double Lift)
	{
		Now.T += Seconds;
		Now.Arm = Arm;
		Now.Lift = Lift;
		K.push_back(Now);
	};

	Move(ServiceX, Home.Y, RobotEmpty);
	Spin(Bay.Y > Home.Y ? 90.0 : -90.0, TurnEmpty);
	Move(ServiceX, Bay.Y, RobotEmpty);
	Spin(0.0, TurnEmpty);
	Move(Bay.X, Bay.Y, RobotUnder);
	const double TUnder = Now.T;
	Hold(GripTime, 1.0, 0.0);
	const double TLift = Now.T;
	Hold(LiftTime, 1.0, 1.0);

	const bool bUp = AisleY > Bay.Y;
	const double OutX = bUp ? CorridorNorth : CorridorSouth;
	const double LaneY = AisleY - Lane;                    // 통로에서는 동쪽으로 가는 차로가 남쪽이다
	Move(OutX, Bay.Y, RobotSpeed);
	Spin(bUp ? 90.0 : -90.0, TurnTime);
	Move(OutX, LaneY, RobotSpeed);
	Spin(0.0, TurnTime);
	const double NearX = std::max(Slot.X - 6.0, OutX + 0.5);
	Move(NearX, LaneY, RobotSpeed);
	Move(Slot.X, AisleY, RobotSpeed);
	Spin(Slot.Yaw, TurnTime);
	Move(Slot.X, Slot.Y, RobotSlot);
	Hold(LiftTime, 1.0, 0.0);
	const double TDrop = Now.T;
	Hold(GripTime, 0.0, 0.0);

	const bool bDown = AisleY > Home.Y;
	const double BackX = bDown ? CorridorSouth : CorridorNorth;
	Move(Slot.X, AisleY, RobotSlot * 1.5);
	Spin(0.0, TurnEmpty);
	Move(NearX, AisleY + Lane, RobotEmpty);
	Move(BackX, AisleY + Lane, RobotEmpty);
	Spin(bDown ? -90.0 : 90.0, TurnEmpty);
	Move(BackX, Home.Y, RobotEmpty);
	Spin(0.0, TurnEmpty);
	Move(Home.X, Home.Y, RobotEmpty);
	const double Duration = Now.T;

	// 먼저 짠 일정과 겹치지 않는 가장 이른 출발 시각을 찾는다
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
	double Start = std::max(PairFree[static_cast<size_t>(Job.Pair)], Job.TArrive + 4.0 - TUnder);
	Start = std::ceil(Start / Step) * Step;                // 시각을 격자에 맞춰 두면 먼저 짠 일정과 같은 순간끼리 견준다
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
			if (Other.Keys.empty() || Other.TFree < Start || Other.TStart > Start + Duration)
			{
				continue;
			}
			const int I0 = std::max(0, static_cast<int>((Other.TStart - Start) / Step));
			const int I1 = std::min(Samples - 1, static_cast<int>((Other.TFree - Start) / Step) + 1);
			FYardRect Rect;
			for (int I = I0; I <= I1; ++I)
			{
				if (Footprint(Other, Start + I * Step, Rect) && Overlap(Mine[static_cast<size_t>(I)], Rect))
				{
					bClear = false;
					break;
				}
			}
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
	for (FKey& Key : K)
	{
		Key.T += Start;
	}
	Job.TStart = Start;
	Job.TLift = Start + TLift;
	Job.TDrop = Start + TDrop;
	Job.TFree = Start + Duration;
	PairFree[static_cast<size_t>(Job.Pair)] = Job.TFree + 1.0;
	return bClear;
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
	F = F * F * (3.0 - 2.0 * F);                            // 구간마다 부드럽게 출발하고 멈춘다
	Out.T = T;
	Out.X = A.X + (B.X - A.X) * F;
	Out.Y = A.Y + (B.Y - A.Y) * F;
	Out.Yaw = A.Yaw + WrapDeg(B.Yaw - A.Yaw) * F;
	Out.Arm = A.Arm + (B.Arm - A.Arm) * F;
	Out.Lift = A.Lift + (B.Lift - A.Lift) * F;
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
	for (size_t P = 0; P < Homes.size(); ++P)
	{
		FKey Key;
		Key.X = Homes[P].X;
		Key.Y = Homes[P].Y;
		const std::vector<int>& List = PairJobs[P];
		for (size_t I = List.size(); I-- > 0;)
		{
			const FJob& Job = Jobs[static_cast<size_t>(List[I])];
			if (Job.TStart <= T)
			{
				if (T <= Job.TFree)
				{
					PoseOf(Job, T, Key);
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
			R.Z = Ground.Height(R.X, R.Y);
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
	Out.ParkedStamp = Dropped * 4096 + (Releases & 4095) + 1;
}

void FYardFlow::Parked(double T, std::vector<FYardParked>& Out) const
{
	Out.clear();
	for (const FJob& Job : Jobs)
	{
		if (Job.Slot >= 0 && Job.TDrop <= T && !Job.bReleased)
		{
			FYardParked P;
			P.Sequence = Job.Sequence;
			P.Slot = Job.Slot;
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
				const FYardSlot& Slot = (*SlotList)[static_cast<size_t>(P.Slot)];
				FItem Item;
				Item.Rect = {Slot.X, Slot.Y, Slot.Yaw, 2.645, 1.02};
				Item.Kind = 4;
				Item.Id = P.Sequence;
				Fixed.push_back(Item);
			}
		}
		Items.clear();
		for (const FYardCarState& C : Frame.Cars)
		{
			FItem Item;
			Item.Rect = {C.X, C.Y, C.Yaw, 2.645, 1.02};
			Item.Id = Item.Owner = C.Sequence;
			Items.push_back(Item);
		}
		for (size_t R = 0; R < Frame.Robots.size(); ++R)
		{
			FItem Item;
			Item.Rect = {Frame.Robots[R].X, Frame.Robots[R].Y, Frame.Robots[R].Yaw, 0.57, 0.60 + 0.44 * Frame.Robots[R].Arm};
			Item.Kind = 1;
			Item.Id = static_cast<long long>(R);
			const std::vector<int>& List = PairJobs[R / 2];
			for (size_t I = List.size(); I-- > 0;)
			{
				const FJob& Job = Jobs[static_cast<size_t>(List[I])];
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
