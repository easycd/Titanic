// 야적장 물류의 움직임. 라인을 나온 차를 작업자가 야적장 입구의 인계 자리까지 몰고 가면 주차 로봇 한 조가 정해진 칸에 세우고,
// 작업자는 셔틀을 타고 공장으로 돌아온다. 차가 라인을 나올 때 그 차의 일정을 한 번에 짜 두고, 그 뒤로는 시각만 넣어 위치를 얻는다.
// 선적할 때는 로봇이 칸에서 꺼낸 차를 든 채 선적 도로와 선미 램프로 운반선 주갑판에 올라, 줄 맨 안쪽부터 세우고 빈 채로 돌아온다.
// 수출 지역 순서대로 싣고, 앞을 막은 차는 다른 칸으로 옮겨 세운다.
// 어느 칸에 세울지는 밖에서 정해 줄 수 있다 (IParkingPlanner). 정해 주지 않으면 가까운 열부터 안쪽 칸부터 채운다.
// 엔진 없이도 컴파일된다.
#pragma once

#include "TwinJson.h"
#include "TwinMath.h"
#include "TwinVehicleLog.h"

#include <map>
#include <string>
#include <utility>
#include <vector>

namespace Twin
{
// 높이가 붙은 길. 거리로 위치를 찾는다.
class TWIN_API FRoadPath
{
public:
	void Set(const JValue& Points);                        // [[x, y, z], ...]
	bool IsEmpty() const { return P.size() < 8; }
	double Length() const { return P.empty() ? 0.0 : P[P.size() - 1]; }
	void At(double S, double& X, double& Y, double& Z, double& Yaw) const;
	double Nearest(double X, double Y) const;              // 가장 가까운 곳까지의 거리 (길을 따라 잰 것)
	size_t Num() const { return P.size() / 4; }
	void Get(size_t I, double& X, double& Y, double& Z) const { X = P[I * 4]; Y = P[I * 4 + 1]; Z = P[I * 4 + 2]; }

private:
	void Point(double S, double& X, double& Y, double& Z) const;

	std::vector<double> P;                                 // x, y, z, 누적 거리 반복
};

// 차와 사람이 다니는 바닥의 높이 (Tools/modeling/a_site.py 가 만든 yard_ground.json)
class TWIN_API FYardGround
{
public:
	bool Load(const JValue& Root);
	double Height(double X, double Y) const;
	const FRoadPath& Path(const std::string& Name) const;

private:
	struct FGrid
	{
		double X0 = 0.0, Y0 = 0.0, Step = 1.0;
		int NX = 0, NY = 0;
		std::vector<float> Z;
	};

	std::vector<FGrid> Grids;
	std::vector<std::pair<std::string, FRoadPath>> Paths;
	FRoadPath None;
};

struct FYardBody
{
	double X = 0.0, Y = 0.0, Z = 0.0, Yaw = 0.0;
	double Pitch = 0.0;                                    // 앞이 들린 각도 (도). 비탈과 선미 램프에서
	bool bVisible = false;
};

enum class EYardCarPhase { AtDoor, Driving, InBay, Carried };

struct FYardCarState : FYardBody
{
	long long Sequence = 0;
	EYardCarPhase Phase = EYardCarPhase::AtDoor;
};

struct FYardRobotState : FYardBody
{
	double Arm = 0.0;                                      // 0 = 집게 접힘, 1 = 타이어를 집음
};

struct FYardDriverState : FYardBody
{
	bool bWalking = false;
	double Stride = 0.0;                                   // 걸은 거리 (m)
};

// 세워 둔 차. 야적장 칸에 섰으면 Slot, 운반선 갑판에 섰으면 Ship 이 0 이상이다.
struct FYardParked
{
	long long Sequence = 0;
	int Slot = -1, Ship = -1;
	double X = 0.0, Y = 0.0, Z = 0.0, Yaw = 0.0;
};

struct FYardFrame
{
	std::vector<FYardCarState> Cars;                       // 움직이는 차만. 칸에 선 차는 Parked 로 따로 받는다
	std::vector<FYardRobotState> Robots;                   // 한 조에 두 대씩 (앞 축, 뒤 축)
	std::vector<FYardBody> Shuttles;
	std::vector<FYardDriverState> Drivers;
	int ParkedStamp = 0;                                   // 칸에 선 차가 달라지면 바뀐다
};

enum class EYardEvent { TransitStart, Handover, Parked, Unparked, LoadStart, Loaded };

struct FYardEvent
{
	double T = 0.0;
	EYardEvent Type = EYardEvent::TransitStart;
	long long Sequence = 0;
	int Slot = -1;
	int Bay = -1;
	int Ship = -1;                                         // 선적할 때 싣는 배 (LoadShipId 의 번호)
};

// 선적할 차. Rank 가 작은 차부터 싣는다 (수출 지역의 차례).
struct FLoadCar
{
	long long Sequence = 0;
	int Rank = 0;
	int Ship = -1;                                         // 음수면 기본 배
};

struct FParkingRequest
{
	long long Sequence = 0;
	std::string Vin, Region, Ship;
	long long PlanSeq = -1;                                // 생산계획서의 seq. 계획서 밖의 차면 -1
	double TArrive = 0.0;                                  // 인계 자리에 닿는 시각
};

// 바닥에 놓인 직사각형. 겹침을 볼 때 쓴다.
struct FYardRect
{
	double X = 0.0, Y = 0.0, Yaw = 0.0, HalfL = 0.0, HalfW = 0.0;
	double Z = -1e9;                                       // 바닥 높이. 배 안에서 층이 다르면 겹친 것이 아니다. 기본값은 높이를 보지 않는다
};

class FYardFlow;

// 세울 칸을 정하는 쪽. 주차 최적화 로직은 이 인터페이스로 끼운다.
struct IParkingPlanner
{
	virtual ~IParkingPlanner() {}
	// 칸 번호를 돌려준다. 음수면 기본 규칙에 맡긴다. 세울 수 없는 칸을 돌려줘도 기본 규칙으로 넘어간다.
	virtual int ChooseSlot(const FParkingRequest& Request, const FYardFlow& Yard) = 0;
};

class TWIN_API FYardFlow
{
public:
	// Yard 는 layout.json 의 yard, Ground 는 yard_ground.json. Takt 는 차가 라인을 나오는 간격 (초).
	bool Load(const JValue& Yard, const JValue& Ground, const std::vector<FYardSlot>& YardSlots, double Takt, std::string& Error);
	bool IsReady() const { return bReady; }
	void SetTakt(double Takt) { TaktSec = Takt; }           // Reset 과 함께 쓴다. 이미 짠 일정은 바뀌지 않는다
	void Reset();                                          // 일정과 주차 상태를 모두 비운다

	// 라인을 나온 차 한 대의 일정을 짠다. 순번 순서대로 불러야 한다. 그 차에게 일어날 일을 Events 에 덧붙인다.
	bool Dispatch(const FParkingRequest& Request, double TOff, IParkingPlanner* Planner, std::vector<FYardEvent>& Events);

	int DefaultSlot() const;                               // 기본 규칙으로 고른 다음 칸. 없으면 -1
	bool CanPark(int Slot) const;                          // 비어 있고 통로에서 막히지 않은 칸인가
	long long Holder(int Slot) const;                      // 그 칸에 서 있거나 설 차의 순번. 없으면 -1 보다 작은 값
	void Release(int Slot);                                // 선적으로 칸을 비울 때

	// 선적. 지금 칸에 서 있는 차들을 Rank 순서로 싣기 시작한다. 받아들인 대수를 돌려준다.
	int StartLoading(const std::vector<FLoadCar>& Cars, double T);
	// T 까지 정할 수 있는 선적 작업을 정한다. 시각 순서대로 불러야 한다.
	void PumpLoading(double T, std::vector<FYardEvent>& Events);
	bool CanLoad() const { return bReady && !LoadShips.empty(); }
	bool IsLoading(double T) const { return !Queue.empty() || T < LastAboard; }
	int NumLoadShips() const { return static_cast<int>(LoadShips.size()); }
	const std::string& LoadShipId(int Index) const { return LoadShips[static_cast<size_t>(Index)].Id; }
	int LoadShipIndex(const std::string& Id) const;        // 없으면 -1
	int DefaultLoadShip() const { return DefaultShip; }
	int LoadRank(const std::string& Region) const;         // 먼저 싣는 지역일수록 작다
	const std::vector<std::string>& LoadOrder() const { return RegionOrder; }
	int NumQueued() const { return static_cast<int>(Queue.size()); }
	int NumAboard(double T) const;                         // T 까지 배에 세운 대수
	int NumDeckSlots() const;                              // 운반선 갑판의 자리 수 (모든 배, 모든 층)
	// 배마다 층마다 Keep 자리만 남기고 이미 실려 있는 것으로 채운다 (음수면 끈다). 위아래 층에 싣는 모습을 바로 볼 때 쓴다
	void Prefill(int Keep, double T);
	int NumVoyages() const { return Voyages; }             // 갑판이 다 차서 배를 비운 횟수
	int NumLoads() const { return Loads; }                 // 선적 일정을 짠 대수
	int NumRehandles() const { return Rehandles; }         // 앞을 막아 다른 칸으로 옮겨 세운 횟수
	int NumOutOfOrder() const { return OutOfOrder; }       // 옮길 칸이 없어 차례를 어기고 실은 대수
	int NumFreeSlots() const;                              // 비어 있는 EV 공장용 칸

	void Evaluate(double T, FYardFrame& Out) const;
	void Parked(double T, std::vector<FYardParked>& Out) const;

	// 움직이는 것끼리, 그리고 움직이는 것과 세워 둔 차가 겹치는 순간의 수. [T0, T1] 을 Step 간격으로 본다.
	int Check(double T0, double T1, double Step, std::string& Report) const;

	// 칸마다 어느 통로에서 들어가고 앞에 몇 칸을 지나야 하는지. 바깥에서 배치를 계산할 때 쓴다.
	std::string AccessCsv() const;

	const std::vector<FYardSlot>& Slots() const { return *SlotList; }
	int NumPairs() const { return static_cast<int>(Homes.size()); }
	int NumShuttles() const { return ShuttleCount; }
	int NumDrivers() const { return DriverCount; }
	int NumJobs() const { return static_cast<int>(Jobs.size()); }
	int NumLate() const { return Late; }                   // 일정이 밀려 무리가 생긴 횟수 (인계 자리 겹침, 작업자·셔틀 지각)
	double Axle() const { return AxleHalf; }
	double Height(double X, double Y) const { return Ground.Height(X, Y); }
	const FVec3& Bay(int Index) const { return Bays[static_cast<size_t>(Index)]; }
	double MaxJobSpan() const { return MaxSpan; }
	double DoorX() const { return Door[0]; }
	double DoorY() const { return Door[1]; }
	static const long long Free = -(1LL << 62);

private:
	struct FKey
	{
		double T = 0.0, X = 0.0, Y = 0.0, Yaw = 0.0, Arm = 0.0, Lift = 0.0;
		double Z = 0.0;                                    // bZ 일 때만 쓴다. 아니면 그 자리의 바닥 높이
		bool bZ = false, bEase = true;                     // bEase: 이 점까지 부드럽게 출발하고 멈춘다
	};

	struct FWalk
	{
		std::vector<double> P;                             // x, y 반복
		double T0 = 0.0, Speed = 1.4;
		double Length() const;
		double End() const { return T0 + Length() / Speed; }
		void At(double T, FYardDriverState& Out) const;
	};

	struct FJob
	{
		long long Sequence = 0;
		int Bay = 0, Slot = -1, Pair = 0, Driver = 0;
		long long Trip = 0;
		double TOff = 0.0, TDepart = 0.0, TArrive = 0.0;
		double TStart = 0.0, TLift = 0.0, TDrop = 0.0, TFree = 0.0;
		std::vector<FKey> Keys;                            // 로봇 조의 중심. 시각은 TStart 부터
		FWalk ToCar, ToWait;
		// 칸에서 꺼내는 일 (Moves). Kind 1 은 배에 싣고, 2 는 Slot 으로 옮겨 세운다
		int Kind = 0, From = -1, Ship = 0;
	};

	// 로봇 조의 동선을 시각 0 부터 이어 적는다. 곧게 가는 구간과 제자리 회전만 쓴다.
	struct FTrack
	{
		std::vector<FKey>& K;
		FKey Now;
		FTrack(std::vector<FKey>& Keys, double X, double Y);
		void Move(double X, double Y, double Speed);
		void MoveTo(double X, double Y, double Z, double Speed);            // 정한 높이로 가는 중에 높이를 바꾸며 간다 (경사로)
		void Spin(double Yaw, double Quarter);             // Quarter: 90도 도는 시간
		void Hold(double Seconds, double Arm, double Lift);
		void Follow(const FRoadPath& Path, double Speed, double Quarter);     // 높이가 붙은 길을 따라간다
		void Level(bool bOn, double Z = 0.0);              // 이 뒤로는 정한 높이에서 움직인다 (배 안). 끄면 바닥 높이
	};

	// 차가 칸에 서 있는 동안
	struct FStay
	{
		long long Sequence = 0;
		int Slot = -1;
		double TIn = 0.0, TOut = 0.0;
	};

	// 갑판의 줄. 가로 통로의 (U0, V) 에서 Dir 쪽으로 뻗고 맨 안쪽부터 채운다. U 는 뱃머리 쪽, V 는 안벽 쪽 (기준점에서 잰 m)
	struct FDeckLane
	{
		int Level = 0, Dir = 1, Count = 0;
		double U0 = 0.0, V = 0.0, First = 8.0;
	};

	// 한 층. Route 는 주갑판 가로 통로의 기준점에서 이 층의 가로 통로까지 (U, V, 높이)
	struct FDeckLevel
	{
		int Deck = 0;
		double Z = 0.0;
		std::vector<FVec3> Route;
	};

	// 운반선. 주갑판부터 채우고 위층, 아래층 차례로 간다
	struct FShip
	{
		std::string Id;
		FRoadPath In, Out;                                 // 야적장에서 가로 통로까지 가는 차로와 돌아오는 차로
		double X = 0.0, Y = 0.0, Z = 0.0, Yaw = 0.0;       // 가로 통로의 기준점과 갑판 높이, 뱃머리 방향
		double Fwd[2] = {1.0, 0.0}, Side[2] = {0.0, 1.0};
		std::vector<FDeckLevel> Levels;                    // 채우는 순서대로
		std::vector<FDeckLane> Lanes;
		double Pitch = 5.6;
		double RouteLead = 200.0;                          // 일을 시작해서 주갑판 가로 통로에 닿기까지 (가장 짧았던 것)
		double RouteBusy = 0.0;                            // 다른 층에 간 로봇이 주갑판으로 돌아오는 시각. 경사로에는 한 조만 다닌다
		std::vector<int> Filled;                           // 줄마다 세운 대수
		std::vector<double> LaneBusy;                      // 줄마다 로봇이 통로로 나오는 시각
		double LastExit = 0.0, LastDrop = 0.0, RankDrop = 0.0, OpenAt = 0.0;
		int Rank = 0;
	};

	// 차가 갑판에 서 있는 동안
	struct FDeckStay
	{
		long long Sequence = 0;
		int Ship = 0, Lane = 0, Index = 0;
		double TIn = 0.0, TOut = 0.0;
	};

	struct FTrip
	{
		int Shuttle = 0;
		bool bPlanned = false;
		double TReady = 0.0, TBoard = 0.0, TDepart = 0.0, TFactory = 0.0, TLeave = 0.0, TYard = 0.0;
		double TAlight = 0.0, TShow = 0.0;                   // TShow: 차고에서 나와 정류장에 서는 시각
	};

	struct FColumn
	{
		std::vector<int> Rows;                             // 남쪽(안쪽 방향의 반대)부터 칸 번호
		double SouthAisle = 0.0, NorthAisle = 0.0;
		bool bSouth = false, bNorth = false;
	};

	struct FAccess
	{
		int Column = -1, Index = 0;
		bool bFromNorth = false;
	};

	const FJob* JobOf(long long Sequence) const;
	const FJob& Work(int Ref) const { return Ref >= 0 ? Jobs[static_cast<size_t>(Ref)] : Moves[static_cast<size_t>(-1 - Ref)]; }
	const FStay* StayOf(long long Sequence) const;
	bool Reach(int Slot, bool bFromNorth) const;
	bool PlanRobot(FJob& Job);
	bool Settle(FJob& Job, double Earliest, double TLift, double TDrop, double Duration);
	int ParkingPairs() const;
	bool PlanNext(double P, std::vector<FYardEvent>& Events);
	void PlanMove(int Kind, long long Sequence, int From, bool bNorthFrom, int To, int Ship, int Rank, double P, std::vector<FYardEvent>& Events);
	void CountWaiting();
	void MoveCarAt(const FJob& Move, double T, FYardCarState& Out) const;
	bool RouteOpen(int Ship, double P) const;              // 지금 출발하면 경사로가 비어 있을 때 닿는가
	int PickLane(int Ship) const;                          // 자리가 남은 줄. 없으면 -1
	void Sail(int Ship);                                   // 갑판이 다 찬 배를 떠나보낸 것으로 치고 비운다
	void DeckSpot(const FShip& Ship, int Row, int Index, double& X, double& Y, double& Z) const;
	double HeightAlong(const FJob& Job, double T, double Offset) const;   // 동선을 따라 Offset 만큼 앞(뒤)의 바닥 높이
	bool Slope(const FJob& Job, double T, const FKey& Key, double& Z, double& Rise) const;   // 정한 높이로 가는 중이면 그 높이와 기울기
	void PlanTrip(long long Trip);
	FWalk WalkBack(const FJob& Job, const FTrip& Trip) const;
	double BoardDelay(long long Sequence) const;
	void PoseOf(const FJob& Job, double T, FKey& Out) const;
	bool Footprint(const FJob& Job, double T, FYardRect& Out) const;
	void DriverAt(int Driver, double T, FYardDriverState& Out) const;
	void ShuttleAt(int Shuttle, double T, FYardBody& Out) const;
	void CarAt(const FJob& Job, double T, FYardCarState& Out) const;
	double ShuttleS(const FTrip& Trip, double T) const;

	const std::vector<FYardSlot>* SlotList = nullptr;
	FYardGround Ground;
	bool bReady = false;
	double TaktSec = 60.0;
	double Door[3] = {0.0, 0.0, 180.0};
	std::vector<FRoadPath> Drive;                          // 인계 자리마다
	std::vector<FVec3> Bays, Homes;                        // x, y, yaw(Z 자리)
	double ServiceX = 0.0, CorridorSouth = 0.0, CorridorNorth = 0.0;
	double DriveSpeed = 8.0, DriveAccel = 1.2, BoardTime = 6.0;
	double AxleHalf = 1.6, RobotSpeed = 2.5, RobotEmpty = 3.0, RobotSlot = 1.2, RobotUnder = 1.0;
	double TurnTime = 5.0, TurnEmpty = 3.0, GripTime = 3.0, LiftTime = 2.0, LiftHeight = 0.06;
	double ClearLoaded[2] = {5.6, 2.3}, ClearEmpty[2] = {4.6, 1.5};
	double Lane = 1.75, Pitch = 5.6;

	FRoadPath ShuttlePath;
	int ShuttleCount = 0, Seats = 6;
	double ShuttleSpeed = 8.0, ShuttleAccel = 1.0, ShuttleDwell = 12.0, FactoryStop = 0.0, MergeAt = 0.0, CarToMerge = 0.0;
	double YardSide[2] = {1.0, 0.0};

	int DriverCount = 0;
	double WalkSpeed = 1.4, WalkX = 0.0, Alight[2] = {0.6, 1.5}, BoardAt[2] = {0.0, 0.0}, Ride[2] = {0.0, 0.0};
	std::vector<double> Standby, Wait, HomeWalk;           // x, y 반복
	double AisleOut = 0.0, AisleIn = 0.0;                  // 대기 자리 사이 통로에서 나가는 줄과 들어오는 줄의 y

	std::vector<FColumn> Columns;
	std::vector<FAccess> Access;                           // 칸 번호 순서 (EV 공장용이 아니면 Column = -1)
	std::vector<int> Order;                                // 기본 규칙으로 채우는 차례
	std::vector<long long> Held;                           // 칸마다 서 있거나 설 차의 순번

	std::vector<FJob> Jobs;                                // 순번 순서
	long long FirstSequence = 0;
	std::map<long long, FTrip> Trips;
	std::vector<std::vector<int>> PairJobs, DriverJobs;    // 조마다, 작업자마다 맡은 일 (Jobs 의 번호, 시각 순서)
	std::vector<std::vector<long long>> ShuttleTrips;
	std::vector<double> PairFree, BayFree, ShuttleReady;
	std::vector<double> DropTimes;                         // 오름차순
	double MaxSpan = 0.0;
	int Late = 0, Releases = 0;

	// 선적
	std::vector<FShip> LoadShips;
	std::vector<FDeckStay> Aboard;
	std::vector<double> MoveEnd;                           // Moves 의 그 자리까지 가장 늦게 끝나는 시각
	int DeckKeep = -1;
	std::vector<std::string> RegionOrder;
	int DefaultShip = 0, Voyages = 0;
	std::vector<FJob> Moves;                               // 칸에서 꺼내는 일. 짠 순서
	std::vector<FStay> Stays;
	std::map<long long, int> StayIndex;                    // 차마다 마지막 Stays 번호
	std::vector<double> ColumnBusy;                        // 열마다 먼저 정한 일을 마치고 로봇이 통로로 나오는 시각
	std::vector<double> LiftTimes, AboardTimes;            // 오름차순
	std::vector<int> Waiting;                              // 열마다 실을 차가 몇 대 남았나
	std::vector<FLoadCar> Queue;                           // 실을 차. Rank 순
	double LoadClock = 0.0, LastAboard = 0.0, MoveSpan = 0.0, ParkTime = 0.0;
	int Loads = 0, Rehandles = 0, OutOfOrder = 0, ParkCount = 0;
};
}
