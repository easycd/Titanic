// 야적장 물류의 움직임. 공장 여섯 곳에서 나온 차가 구내 도로로 인계 구역의 자리까지 오면 주차 로봇 한 조가 정해진 칸에 세운다.
// EV 공장의 차는 작업자가 몰고 가서 셔틀을 타고 돌아오고, 나머지 공장은 출구에서 차만 나온다.
// 차가 공장을 나올 때 그 차의 일정을 한 번에 짜 두고, 그 뒤로는 시각만 넣어 위치를 얻는다.
// 같은 차로를 달리는 차끼리는 출발 시각을 늦춰 간격을 두고, 로봇끼리는 먼저 짠 일정과 겹치지 않을 때까지 출발을 미룬다.
// 선적할 때는 로봇이 칸에서 꺼낸 차를 든 채 선적 도로와 선미 램프로 운반선 주갑판에 올라, 줄 맨 안쪽부터 세우고 빈 채로 돌아온다.
// 수출 지역 순서대로 싣고, 앞을 막은 차는 다른 칸으로 옮겨 세운다.
// 어느 칸에 세울지는 밖에서 정해 줄 수 있다 (IParkingPlanner). 정해 주지 않으면 가까운 열부터 안쪽 칸부터 채운다.
// 엔진 없이도 컴파일된다.
#pragma once

#include "TwinJson.h"
#include "TwinMath.h"
#include "TwinVehicleLog.h"

#include <map>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace Twin
{
// 다 짠 뒤로는 바꾸지 않는 목록. 상태를 저장해도 (FYardFlow 를 복사해도) 내용은 함께 쓴다. 함께 쓰는 중에 고치면 그때 따로 만든다
template <typename T>
class TSharedList
{
public:
	operator const std::vector<T>&() const { return Get(); }
	const std::vector<T>& Get() const { static const std::vector<T> None; return List ? *List : None; }
	std::vector<T>& Edit()
	{
		if (!List || List.use_count() > 1)
		{
			List = List ? std::make_shared<std::vector<T>>(*List) : std::make_shared<std::vector<T>>();
		}
		return *List;
	}
	void Drop() { List.reset(); }
	bool empty() const { return !List || List->empty(); }
	size_t size() const { return List ? List->size() : 0; }
	const T& operator[](size_t I) const { return (*List)[I]; }
	typename std::vector<T>::const_iterator begin() const { return Get().begin(); }
	typename std::vector<T>::const_iterator end() const { return Get().end(); }

private:
	std::shared_ptr<std::vector<T>> List;
};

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
	double ArcOf(size_t I) const { return P[I * 4 + 3]; }  // 그 점까지 길을 따라 잰 거리
	void Point(double S, double& X, double& Y, double& Z) const;           // 길을 따라 S 만큼 간 곳

private:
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

// 차가 가서 설 칸. 로봇이 차를 들기 전에는 자리만 잡아 둔 것이고, 든 뒤에는 Path 가 거기까지 남은 길이다.
struct FYardTarget
{
	long long Sequence = 0;
	int Slot = -1;
	bool bCarried = false;
	std::vector<double> Path;                              // x, y, z 반복
};

struct FYardFrame
{
	std::vector<FYardCarState> Cars;                       // 움직이는 차만. 칸에 선 차는 Parked 로 따로 받는다
	std::vector<FYardTarget> Targets;                      // 칸이 정해졌고 아직 서지 않은 차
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
	long long Sequence = 0;                                // 차마다 다른 번호. EV 공장 차는 라인 순번이고 하나씩 늘어야 한다
	int Source = 0;                                        // 나온 공장 (FYardFlow::Source 의 번호). 0 이 EV 공장
	std::string Vin, Region, Ship;
	long long PlanSeq = -1;                                // 생산계획서의 seq. 계획서 밖의 차면 -1
	double TArrive = 0.0;                                  // 인계 자리에 닿는 시각
};

// 차가 나오는 공장. layout.json 의 flow.sources 그대로다.
struct FYardSource
{
	std::string Id, Name, Model, Wmi, Vds, Plant;
	double Takt = 0.0;                                     // 차가 나오는 간격 (초). EV 공장은 라인이 정한다
	double Door[3] = {0.0, 0.0, 0.0};                      // 출구에서 차가 서는 자리와 방향
	double Board = 3.0;                                    // 출구에 서서 출발하기까지
	bool bDrivers = false;                                 // 작업자가 몰고 간다
};

// 바닥에 놓인 직사각형. 겹침을 볼 때 쓴다.
struct FYardRect
{
	double X = 0.0, Y = 0.0, Yaw = 0.0, HalfL = 0.0, HalfW = 0.0;
	double Z = -1e9;                                       // 바닥 높이. 배 안에서 층이 다르면 겹친 것이 아니다. 기본값은 높이를 보지 않는다
};

// 로봇 조 하나가 어느 시각에 하는 일. 운영 화면이 쓴다
enum class EPairWork { Idle, Park, Load, Rehandle, Relocate };

struct FPairWork
{
	EPairWork Kind = EPairWork::Idle;
	int Phase = 0;                                         // 0 차로 가는 중, 1 차를 든 채 가는 중, 2 차를 놓고 돌아오는 중
	long long Sequence = 0;
	int Slot = -1;                                         // 차를 놓을 칸. 배로 가면 -1
	int From = -1;                                         // 차를 꺼낸 칸. 인계 자리에서 받았으면 -1
	int Ship = -1;
	double X = 0.0, Y = 0.0;                               // 조의 중심
	double TStart = 0.0, TFree = 0.0;                      // 이 일을 시작한 때와 대기 자리로 돌아와 끝나는 때
};

// 재배치 목록의 한 줄. 서 있는 차를 같은 주차장의 다른 칸으로 옮긴다
struct FYardRelocation
{
	long long Sequence = 0;
	int From = -1, To = -1;
};

// 한 시간대에 로봇과 출구가 한 일의 합. 실제값을 잴 때 쓴다
struct FYardTotals
{
	double RobotWorkS = 0.0;                               // 로봇 조가 일한 시간의 합 (그 시간대에 시작한 일)
	double RobotDistanceM = 0.0;                           // 그 일들에서 로봇 조가 움직인 거리의 합
	double RelocWorkS = 0.0;                               // 그 가운데 재배치 목록의 일
	double ExitWaitAvgS = 0.0, ExitWaitMaxS = 0.0;         // 공장 출구에 나와 출발하기까지 기다린 시간
	int Exits = 0;                                         // 그 시간대에 출구에 나온 차
};

// 한 시간대에 로봇 조 하나가 일 종류마다 쓴 시간과 건수. 0 주차, 1 선적, 2 옮겨 세움, 3 재배치 목록
struct FPairUse
{
	double WorkS[4] = {0.0, 0.0, 0.0, 0.0};                // 그 시간대와 겹친 만큼 (대기 자리를 나서서 돌아올 때까지)
	int Jobs[4] = {0, 0, 0, 0};                            // 그 시간대에 시작한 일
	double DownS = 0.0;                                    // 그 시간대에 고장으로 선 시간
};

// 공장 출구에 나온 차 한 대가 출발하기까지 기다린 시간
struct FExitWait
{
	long long Sequence = 0;
	int Source = 0, Pair = -1, Slot = -1;                  // 공장, 그 차를 세운 조와 칸
	double TOff = 0.0, TDepart = 0.0, WaitS = 0.0;         // 출구에 나온 때, 출발한 때, 기다린 시간 (타는 시간을 뺀 값)
};

// 배에 실은 차 한 대
struct FLoadRow
{
	long long Sequence = 0;
	int Ship = -1, Rank = 0, Pair = -1, From = -1;         // 배, 선적 차례(지역), 실은 조, 꺼낸 칸
	double TQueued = -1.0;                                 // 선적 줄에 들어간 때. 줄 밖에서 실렸으면(막고 있어 차례를 어기고 실음) 음수
	double TStart = 0.0, TLift = 0.0, TDrop = 0.0;         // 조가 대기 자리를 나선 때, 차를 든 때, 갑판에 놓은 때
};

// 칸에서 꺼내는 일 하나 (선적, 옮겨 세움, 재배치 목록). 조가 일 사이에 쉰 시간을 까닭별로 가르는 데 쓴다
struct FMoveRow
{
	int Kind = 1, Pair = -1, From = -1;
	long long Sequence = 0;
	double TPrevFree = 0.0;                                // 앞일을 마치고 비는 때
	double TPlan = 0.0;                                    // 이 일을 정한 때
	double TFirst = 0.0;                                   // 조가 비고, 일이 정해지고, 꺼낼 열이 비어 나설 수 있는 가장 이른 때
	double TStart = 0.0, TLift = 0.0, TDrop = 0.0, TFree = 0.0;   // 실제로 나선 때(다른 조의 길을 비켜 더 늦을 수 있다), 든 때, 놓은 때, 돌아온 때
};

// 선적 조가 비었는데 다음 선적 일을 정하지 못한 때. 15초 뒤에 다시 본다
struct FLoadStall
{
	double T = 0.0;
	int Hub = 0;
	int Why = 0;                                           // 0 배로 가는 길에 앞 조와 간격이 모자람, 1 차례인 차가 옮겨지는 중, 2 차례인 차의 앞을 막은 차가 아직 오는 중, 3 차례인 차가 사용 불가 칸에 있음
	int FreePairs = 0;                                     // 그때 일이 없던 선적 조 수
	int Queued = 0;                                        // 그 인계 구역의 선적 줄에 있던 차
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
	// Yard 는 layout.json 의 yard, Ground 는 yard_ground.json. Takt 는 EV 공장 차가 라인을 나오는 간격 (초).
	bool Load(const JValue& Yard, const JValue& Ground, const std::vector<FYardSlot>& YardSlots, double Takt, std::string& Error);
	bool IsReady() const { return bReady; }
	void SetTakt(double Takt) { TaktSec = Takt; }           // Reset 과 함께 쓴다. 이미 짠 일정은 바뀌지 않는다
	// 상태 저장. 저장한 것은 이 물체의 복사본이고, 되돌릴 때는 그대로 대입한다. 칸 목록은 가리키기만 하므로 FVehicleLog 도 같은 물체에 함께 되돌린다.
	// Pack 은 복사본에서 다시 셈할 수 있는 큰 것(로봇이 차지하는 자리)을 비우고, Unpack 은 되돌린 뒤에 다시 채운다. 채우기 전에는 일정을 짜면 안 된다
	void Pack();
	void Unpack();
	void Reset();                                          // 일정과 주차 상태를 모두 비운다

	// 공장을 나온 차 한 대의 일정을 짠다. TOff 가 늘어나는 순서로 불러야 한다. 그 차에게 일어날 일을 Events 에 덧붙인다.
	// 차로와 인계 자리가 비는 때까지 출발이 미뤄질 수 있다 (Events 의 TransitStart 가 실제 출발 시각).
	bool Dispatch(const FParkingRequest& Request, double TOff, IParkingPlanner* Planner, std::vector<FYardEvent>& Events);

	// 기본 규칙으로 고른 다음 칸. 없으면 -1. 공장과 시각을 주면 그 차가 닿을 때 인계 자리와 로봇이 비는 구역을 먼저 본다
	int DefaultSlot(int Source = -1, double TOff = 0.0) const;
	bool CanPark(int Slot) const;                          // 비어 있고 통로에서 막히지 않은 칸인가
	long long Holder(int Slot) const;                      // 그 칸에 서 있거나 설 차의 순번. 없으면 -1 보다 작은 값
	void Release(int Slot);                                // 선적으로 칸을 비울 때
	// 시작 상태: 그 차가 T 부터 그 칸에 서 있던 것으로 친다 (로봇 일 없이). 칸이 비어 있지 않으면 false
	bool Preload(long long Sequence, int Slot, double T);

	// 선적. 지금 칸에 서 있는 차들을 Rank 순서로 싣기 시작한다. 받아들인 대수를 돌려준다.
	int StartLoading(const std::vector<FLoadCar>& Cars, double T, std::vector<long long>* Taken = nullptr);   // Taken: 줄에 들어간 차. 옮겨 세우는 중인 차는 들어가지 않는다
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
	int NumFreeSlots() const;                              // 비어 있고 로봇이 닿는 칸
	int NumLoadSlots() const { return LoadSlots; }         // 선적할 수 있는 주차장의 칸 수 (배까지 가는 길이 있는 주차장)
	int NumFreeLoadSlots() const;                          // 그 가운데 빈칸
	bool CanLoadFrom(int Slot) const;                      // 그 칸의 차를 배에 실을 수 있는가

	void Evaluate(double T, FYardFrame& Out) const;
	void Parked(double T, std::vector<FYardParked>& Out) const;

	// 움직이는 것끼리, 그리고 움직이는 것과 세워 둔 차가 겹치는 순간의 수. [T0, T1] 을 Step 간격으로 본다.
	int Check(double T0, double T1, double Step, std::string& Report) const;

	// 칸마다 어느 통로에서 들어가고 앞에 몇 칸을 지나야 하는지. 바깥에서 배치를 계산할 때 쓴다.
	std::string AccessCsv() const;
	const std::vector<int>& FillOrder() const { return Order; }   // 기본 규칙으로 채우는 칸 차례

	const std::vector<FYardSlot>& Slots() const { return *SlotList; }
	int NumPairs() const { return static_cast<int>(Homes.size()); }
	std::string PairName(int Pair) const;                  // 인계 구역 이름과 그 구역 안의 번호 두 자리 (B01)
	const std::string& PairHubId(int Pair) const { return Hubs[static_cast<size_t>(PairHub[static_cast<size_t>(Pair)])].Id; }
	void PairWork(int Pair, double T, FPairWork& Out) const;
	// T 까지 그 조가 일한 시간대 [시작, 끝] 를 시각 순서로. 끝이 T 를 넘은 것도 넣는다
	void PairSpans(int Pair, double T, std::vector<std::pair<double, double>>& Out) const;
	// 그 칸의 차를 꺼낼 때 통로 쪽에서 앞을 막는 차의 수. 로봇이 닿지 않는 칸이면 -1
	int Blockers(int Slot) const;
	// 그 칸의 차를 북쪽(남쪽) 통로로 꺼낼 때 지나는 칸을 통로 쪽부터 적는다. 그쪽에 통로가 없거나 로봇이 닿지 않는 칸이면 false
	bool FrontSlots(int Slot, bool bFromNorth, std::vector<int>& Out) const;
	// 운반선의 가로 통로 기준점과 그 배에 T 에 서 있는 대수
	void ShipSpot(int Ship, double& X, double& Y, double& Z) const;
	int NumAboardShip(int Ship, double T) const;
	int NumBays() const { return static_cast<int>(Bays.size()); }
	std::string BayName(int Index) const;                  // 인계 구역 이름과 그 안의 번호 (B1)
	int NumSources() const { return static_cast<int>(Sources.size()); }
	const FYardSource& Source(int Index) const { return Sources[static_cast<size_t>(Index)]; }
	int SourceOf(long long Sequence) const;                // 그 차가 나온 공장. 모르면 -1
	int PairOf(long long Sequence) const;                  // 그 차를 칸에 세운(세울) 로봇 조. 모르면 -1
	int NumShuttles() const { return ShuttleCount; }
	int NumDrivers() const { return DriverCount; }
	int NumJobs() const { return static_cast<int>(Jobs.size()); }
	int NumLate() const { return Late; }                   // 일정이 밀려 무리가 생긴 횟수 (인계 자리 겹침, 작업자·셔틀 지각)
	int NumLate(int Why) const { return Why >= 0 && Why < 5 ? LateBy[Why] : 0; }   // 0 주차 일정, 1 출구, 2 작업자, 3 선적·재배치 이동, 4 셔틀
	double Axle() const { return AxleHalf; }
	double Height(double X, double Y) const { return Ground.Height(X, Y); }
	const FVec3& Bay(int Index) const { return Bays[static_cast<size_t>(Index)]; }
	double MaxJobSpan() const { return MaxSpan; }
	double DoorX() const { return Sources[0].Door[0]; }
	double DoorY() const { return Sources[0].Door[1]; }

	// 운영 이벤트. 아무것도 정하지 않으면 지금까지와 똑같이 움직인다
	// 사용 불가 칸: 새로 세우지 않고(옮겨 세울 칸으로도 고르지 않는다), 선적할 때 그 칸의 차를 꺼내지 않는다. 재배치 목록은 그 칸에서 차를 꺼낼 수 있다
	void SetClosed(const std::vector<int>& SlotIds, bool bClosed);
	bool IsClosed(int Slot) const { return Slot >= 0 && Slot < static_cast<int>(Closed.size()) && Closed[static_cast<size_t>(Slot)] != 0; }
	int NumClosed() const;
	// 곧 사용 불가가 될 칸. 꺼내 옮길 수는 있지만 새로 세우지 않는다. 사용 불가가 시작되면(SetClosed) 풀린다
	void SetNoPark(const std::vector<int>& SlotIds, bool bOn);
	void ClearNoPark() { NoPark.clear(); }
	// 고장: 그 조는 맡은 일을 마친 뒤 TUntil 까지 새 일을 받지 않는다
	void SetPairDown(int Pair, double TFrom, double TUntil);
	bool IsPairDown(int Pair, double T) const;
	// 재배치 목록을 받는다. 목록 차례대로, 그 차의 앞이 비고 옮길 칸에 닿을 수 있을 때 로봇 조에 준다.
	// 옮길 칸은 그때까지 다른 차가 쓰지 못하게 잡아 둔다. 같은 주차장이 아니거나 옮길 칸이 비어 있지 않은 줄은 건너뛴다. 받아들인 줄 수를 돌려준다
	int QueueRelocations(const std::vector<FYardRelocation>& List, double T);
	void PumpRelocations(double T, std::vector<FYardEvent>& Events);     // T 까지 정할 수 있는 재배치를 정한다. 시각 순서대로 불러야 한다
	int NumRelocQueued() const { return static_cast<int>(RelocQueue.size()); }
	int NumRelocated() const { return Relocated; }         // 재배치 목록으로 옮긴 대수
	int NumRelocSkipped() const { return RelocSkipped; }   // 건너뛴 줄
	// 건너뛴 까닭별 수: 0 차가 칸을 떠남, 1 옮길 칸을 다른 차가 씀, 2 다른 주차장, 3 오래 옮기지 못함
	int RelocSkipWhy(int Why) const { return Why >= 0 && Why < 5 ? RelocWhy[Why] : 0; }   // 0 떠남, 1 칸 참, 2 다른 주차장, 3 오래 막힘, 4 사용 불가
	double LastRelocDrop() const { return RelocLastDrop; } // 재배치로 마지막 차를 내려놓는 시각
	void Totals(double T0, double T1, FYardTotals& Out) const;
	void PairUse(int Pair, double T0, double T1, FPairUse& Out) const;
	void LoadRows(double T0, double T1, std::vector<FLoadRow>& Out) const;       // 그 시간대에 갑판에 놓은 차
	const std::vector<FLoadStall>& LoadStalls() const { return Stalls; }
	void MoveRows(double T0, double T1, std::vector<FMoveRow>& Out) const;       // 그 시간대에 나선 일
	void ExitWaits(double T0, double T1, std::vector<FExitWait>& Out) const;      // 그 시간대에 출구에 나온 차 (Totals 의 출구 대기와 같은 차)
	// 로봇 배분 (대응안이 정한다). 그 인계 구역에서 선적하는 동안 주차를 맡는 조 수 Park 와 재배치 전용 조 수 Reloc.
	// Park 가 음수면 기본 규칙(들어오는 간격으로 어림)이다. 전용 조는 그 구역의 끝 번호부터이고, 그 구역의 재배치 목록이 남아 있는 동안
	// 재배치만 한다(주차·선적 일을 받지 않는다). 목록이 끝나면 선적 조로 돌아간다. 주차와 선적에 한 조씩은 남도록 줄여서 받는다
	void SetPairSplit(int Hub, int Park, int Reloc);
	void ClearPairSplit();                                 // 모든 구역을 기본 규칙으로
	int NumHubs() const { return static_cast<int>(Hubs.size()); }
	const std::string& HubId(int Hub) const { return Hubs[static_cast<size_t>(Hub)].Id; }
	int HubIndex(const std::string& Id) const;             // 없으면 -1
	int HubPairs(int Hub) const { return Hubs[static_cast<size_t>(Hub)].NumPairs; }
	int HubParkPairs(int Hub) const { return ParkingPairs(Hub); }           // 선적하는 동안 주차를 맡는 조 수
	int HubRelocPairs(int Hub) const { return SplitReloc.empty() ? 0 : SplitReloc[static_cast<size_t>(Hub)]; }   // 재배치 전용 조 수
	// 대응안이 정한 배분이 아직 남아 있다 (기본 규칙이 아니다)
	bool HasPairSplit(int Hub) const
	{
		const size_t H = static_cast<size_t>(Hub);
		return Hub >= 0 && ((H < SplitPark.size() && SplitPark[H] >= 0) || (H < SplitReloc.size() && SplitReloc[H] > 0));
	}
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
		int Source = 0, Bay = 0, Slot = -1, Pair = 0;
		int Driver = -1;                                   // 몰고 가는 작업자. 없으면 -1
		bool bRide = false;                                // 그 작업자가 야적장 정류장에서 셔틀을 탄다. 아니면 인계 구역에서 걸어 나간다
		long long Trip = 0;
		double TOff = 0.0, TDepart = 0.0, TArrive = 0.0;
		double TStart = 0.0, TLift = 0.0, TDrop = 0.0, TFree = 0.0;
		double TExit = 0.0;                                // 칸에 차를 놓고 통로로 나온 시각
		double Shift[3] = {0.0, 0.0, 0.0};                 // 구간마다 쉬지 않고 가는 동선의 시각에 더한 값 (Settle)
		bool bClear = true;                                // 먼저 짠 일정을 모두 비켜 갔다
		TSharedList<FKey> Keys;                            // 로봇 조의 중심. 시각은 TStart 부터
		TSharedList<FYardRect> Prints;                     // TStart 부터 0.25초마다 차지하는 자리. 끝난 지 오래면 비운다
		FWalk ToCar, ToWait;
		// 칸에서 꺼내는 일 (Moves). Kind 1 은 배에 싣고, 2 는 Slot 으로 옮겨 세운다
		int Kind = 0, From = -1, Ship = 0;
		double TPrevFree = 0.0, TFirst = 0.0;               // 이 일을 받기 전에 그 조가 비는 때, 열이 비어 나설 수 있는 가장 이른 때 (TOff 는 일을 정한 때)
		std::vector<std::pair<double, double>> Cross;      // 완성차 도로 위에 있는 동안 (Keys 의 시각). CrossLot 주차장의 건너가는 길
		int CrossLot = -1;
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
		void Follow(const FRoadPath& Path, double Speed, double Quarter) { FollowPart(Path, 0.0, Path.Length(), Speed, Quarter); }
		void FollowPart(const FRoadPath& Path, double S0, double S1, double Speed, double Quarter);   // 높이가 붙은 길의 S0 에서 S1 까지 따라간다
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
		std::vector<FVec3> Route;                          // 오르는 길 (경사로의 오르는 줄)
		std::vector<FVec3> Back;                           // 내려오는 길 (내려오는 줄). 거꾸로 간다. 없으면 Route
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
		std::vector<double> RouteLead;                     // 인계 구역마다, 일을 시작해서 주갑판 가로 통로에 닿기까지 (가장 짧았던 것)
		// 배 안 길의 한 토막 (배 좌표: U 뱃머리 쪽, V 옆, Z 높이)과 지나간 시간대
		struct FRouteSeg
		{
			double U0 = 0.0, U1 = 0.0, V0 = 0.0, V1 = 0.0, Z0 = 0.0, Z1 = 0.0, T0 = 0.0, T1 = 0.0;
		};
		struct FRouteUse
		{
			double In0 = 0.0, In1 = 0.0, Out0 = 0.0, Out1 = 0.0;   // 경사로 길을 오른 시간대와 내려온 시간대
			std::vector<FRouteSeg> Up, Down;                // 오를 때와 내려올 때 지난 토막
		};
		// 다른 층에 간 로봇이 경사로 길을 쓴 시간대. 경사로는 오르는 줄과 내려오는 줄이 따로라 마주 오는 조와는
		// 돌아가는 길과 옆으로 건너는 곳에서만 비켜 가고, 같은 쪽으로 가는 조는 RouteGap 초씩 띄워 줄지어 다닌다
		std::vector<FRouteUse> RouteUse;
		double RouteSpan = 60.0;                           // 그 길을 쓴 가장 긴 시간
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

	// 열. U 와 통로 자리는 주차장의 띠 방향으로 돌린 좌표다 (U 는 띠를 따라, V 는 가로질러)
	struct FColumn
	{
		std::vector<int> Rows;                             // 남쪽(안쪽 방향의 반대)부터 칸 번호
		int Lot = 0;
		double U = 0.0, SouthAisle = 0.0, NorthAisle = 0.0;
		bool bSouth = false, bNorth = false;
	};

	// 인계 구역. 자리와 로봇 조는 모든 구역을 이어 붙인 번호를 쓴다
	struct FHub
	{
		std::string Id;
		int FirstBay = 0, NumBays = 0, FirstPair = 0, NumPairs = 0;
		double ServiceX = 0.0, CorridorSouth = 0.0, CorridorNorth = 0.0, BayY = 0.0;
		bool bLeave = false;                               // 작업자가 셔틀을 타지 않고 걸어 나가는 구역
		double Leave[2] = {0.0, 0.0};
		int Cross = -1;                                    // 들어오며 맞은편 차로를 건너는 곳
		std::vector<double> Recent;                        // 최근에 이 구역으로 보낸 차의 TOff
		double LoadClock = 0.0, ParkTime = 0.0;            // 선적 일을 다음에 정할 시각, 주차 한 대에 걸린 시간의 합
		int ParkCount = 0, Queued = 0, Front = 0;          // 이 구역 주차장에서 실을 차의 수와, 그 가운데 지금 차례인 지역의 차
	};

	// 주차장. bRoad 면 로봇이 선적 도로로 건너가서 통로 하나로 드나든다.
	// LinkIn 이 있으면 그 길로 bRoad 주차장의 통로 끝(LinkU)까지 건너가서 배로 간다
	struct FLot
	{
		std::string Id;
		int Hub = 0;
		bool bRoad = false, bLoad = false;                 // bLoad: 이 주차장의 차를 배에 실을 수 있다
		FRoadPath LinkIn, LinkOut;
		double LinkU = 0.0;
		// 그 길이 완성차 도로를 건너는 곳 (나가는 차로와 돌아오는 차로 위의 점). 서로 지나는 시각을 피한다
		bool bCross = false;
		double CrossOut[2] = {0.0, 0.0}, CrossBack[2] = {0.0, 0.0};
		double ShuttleOutT = 0.0, ShuttleBackT = 0.0;      // 셔틀이 야적장 정류장을 떠나서, 공장 정류장을 떠나서 여기를 지나기까지
		std::vector<double> Pass;                          // 차와 셔틀이 지나는 시각. 오름차순
		std::vector<std::pair<double, double>> Robots;     // 로봇이 건너는 시간대
		double Yaw = 0.0, C = 1.0, S = 0.0;
		void World(double U, double V, double& X, double& Y) const { X = U * C - V * S; Y = U * S + V * C; }
	};

	// 선적 도로가 통로 위를 가는 구간. 그 방향으로 가는 열은 이 길로 드나든다
	struct FRoadSide
	{
		int Ship = -1;
		double InS0 = 0.0, InS1 = 0.0, InU0 = 0.0, InU1 = 0.0, OutS0 = 0.0, OutS1 = 0.0, OutU0 = 0.0, OutU1 = 0.0;
		double InTurn = 0.0, OutTurn = 0.0;                // 통로를 벗어나 배 쪽으로 곧게 가기 시작하는 곳과, 배에서 나와 통로로 꺾기 직전
	};

	// 달리는 차가 맞은편 차로를 건너는 곳. 그 차로로는 셔틀이 공장으로 돌아간다
	struct FCrossing
	{
		double X = 0.0, Y = 0.0;
		double ShuttleT = 0.0;                             // 셔틀이 정류장을 떠나 여기를 지나기까지
		std::vector<double> Times, Shuttles;               // 차가 건너는 시각과 셔틀이 지나는 시각. 오름차순
	};

	struct FSource : FYardSource
	{
		std::vector<FRoadPath> Drive;                      // 인계 자리마다
		double ToRef = 0.0;                                // 출발해서 기준점을 지나기까지
		int Cross = -1;
		double CrossT = 0.0;                               // 출발해서 그곳을 건너기까지
	};

	struct FAccess
	{
		int Column = -1, Index = 0;
		bool bFromNorth = false;
	};

	const FJob* JobOf(long long Sequence) const;
	double ClearDeparture(const FSource& Src, int Hub, int Bay, double Depart) const;
	double CrossTime(const FLot& Lot, const FRoadPath& Path) const;      // 그 길로 달리는 차가 출발해서 건너는 곳을 지나기까지. 지나지 않으면 음수
	void FillPrints(FJob& Job) const;
	void Forget(double T);                                 // 오래전에 끝난 일의 Prints 를 비운다
	void TargetOf(const FJob& Job, double T, FYardTarget& Out) const;
	const FJob& Work(int Ref) const { return Ref >= 0 ? Jobs[static_cast<size_t>(Ref)] : Moves[static_cast<size_t>(-1 - Ref)]; }
	const FStay* StayOf(long long Sequence) const;
	bool Reach(int Slot, bool bFromNorth) const;
	bool PlanRobot(FJob& Job);
	bool Settle(FJob& Job, const double Cut[2], const double MinShift[3], double TLift, double TDrop, double Duration);
	int ParkingPairs(int Hub) const;
	int RelocHold(int Hub) const;                          // 지금 재배치만 맡고 있는 조 수 (전용 조가 있고 그 구역의 목록이 남았을 때)
	int RelocHub(const FYardRelocation& R) const;          // 그 줄을 맡는 인계 구역
	// Mine(이 일의 시각에 Shift 를 더함)이 Theirs 와 같은 때 같은 자리에 있으면, 비키려면 Shift 를 얼마로 늦춰야 하는지. 겹치지 않으면 -Never
	static double RouteClear(const std::vector<FShip::FRouteSeg>& Mine, const std::vector<FShip::FRouteSeg>& Theirs, double Shift);
	bool PlanNext(int Hub, double P, std::vector<FYardEvent>& Events);
	void RoadToShip(FTrack& R, double U, double Lead, int Ship) const;
	double ShipToRoad(FTrack& R, int Ship, double U) const;
	void PlanMove(int Kind, long long Sequence, int From, bool bNorthFrom, int To, int Ship, int Rank, double P, std::vector<FYardEvent>& Events);
	void CountWaiting();
	int LoadingRank() const;
	bool CutsReserved(int Slot);
	void MoveCarAt(const FJob& Move, double T, FYardCarState& Out) const;
	bool RouteOpen(int Ship, double P, int Hub) const;     // 지금 출발하면 경사로가 비어 있을 때 닿는가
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
	std::vector<FSource> Sources;
	std::vector<FHub> Hubs;
	std::vector<FLot> Lots;
	std::vector<FCrossing> Crossings;
	std::vector<FVec3> Bays, Homes;                        // x, y, yaw(Z 자리). 모든 인계 구역을 이어 붙였다
	std::vector<int> BayHub, PairHub;
	std::vector<char> BayEv;                               // EV 공장 차가 서는 자리
	FRoadSide RoadSide[2];                                 // 0 동쪽으로, 1 서쪽으로 가는 길
	double RoadAisle = 0.0, RoadLane = 1.6, RoadSplit = 0.0;
	int LoadHub = 0, RoadLot = -1, LoadSlots = 0;          // 선적 도로가 시작되는 인계 구역과, 그 도로가 통로 위를 가는 주차장
	double Headway = 10.0, ShuttleToRef = 0.0;
	std::vector<double> Passes;                            // 차와 셔틀이 기준점을 지나는 시각. 오름차순
	std::vector<double> MergeTimes;                        // 셔틀이 공장 앞에서 나가는 차로에 드는 시각
	double LastEvPass = 0.0;
	bool bEvPass = false;
	double DriveSpeed = 8.0, DriveAccel = 1.2, BoardTime = 6.0;
	int OpenLevels = 3;                                    // 배에서 같이 채우는 층 수
	double RouteGap = 8.0;                                 // 경사로 길에서 같은 쪽으로 줄지어 가는 조 사이의 초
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
	std::vector<FAccess> Access;                           // 칸 번호 순서 (로봇이 닿지 못하면 Column = -1)
	std::vector<int> Order;                                // 기본 규칙으로 채우는 차례
	std::vector<long long> Held;                           // 칸마다 서 있거나 설 차의 순번

	std::vector<FJob> Jobs;                                // 일정을 짠 순서 (TOff 순서)
	std::vector<int> EvJobs;                               // EV 공장 차의 Jobs 번호. 순번 순서
	std::map<long long, int> JobIndex;
	long long FirstSequence = 0;
	size_t JobsKept = 0, MovesKept = 0;                    // 이 앞의 일은 Prints 를 비웠다
	std::map<long long, FTrip> Trips;
	std::vector<std::vector<int>> PairJobs, DriverJobs;    // 조마다, 작업자마다 맡은 일 (Jobs 의 번호, 시각 순서)
	std::vector<std::vector<long long>> ShuttleTrips;
	std::vector<double> PairFree, ShuttleReady;
	std::vector<std::vector<std::pair<double, double>>> BayUse;     // 인계 자리마다 차가 서 있는 시간대. 시작 순서
	std::vector<double> DropTimes;                         // 오름차순
	double MaxSpan = 0.0;
	int Late = 0, Releases = 0;
	int LateBy[5] = {};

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
	std::unordered_map<long long, double> QueuedAt;        // 차마다 선적 줄에 들어간 때
	std::vector<FLoadStall> Stalls;
	int StallWhy = 0;                                      // PlanNext 가 일을 정하지 못한 까닭
	std::vector<FLoadCar> Queue;                           // 실을 차. Rank 순
	double LoadNow = 0.0, LastAboard = 0.0, MoveSpan = 0.0;  // LoadNow: 마지막으로 선적 일을 정한 시각. 그보다 앞선 때의 일은 정하지 않는다
	int Loads = 0, Rehandles = 0, OutOfOrder = 0;

	// 운영 이벤트
	std::vector<char> NoPark;                              // 칸마다 곧 사용 불가 (새로 세우지 않음)
	std::vector<char> Closed, Reserved;                    // 칸마다 사용 불가, 재배치로 잡아 둔 칸
	std::vector<std::pair<double, double>> PairDown;       // 조마다 고장 난 시간대
	std::vector<FYardRelocation> RelocQueue;
	double RelocNow = 0.0, RelocProgress = 0.0, RelocLastDrop = 0.0;
	int Relocated = 0, RelocSkipped = 0;
	int RelocWhy[5] = {0, 0, 0, 0, 0};
	std::vector<int> SplitPark, SplitReloc;                // 구역마다 대응안이 정한 주차 조 수(음수면 기본 규칙)와 재배치 전용 조 수
};
}
