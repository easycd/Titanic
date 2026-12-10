// layout.json 과 assets.json 을 읽어 시각 t 의 장면을 계산한다.
// Tools/check/scene.py 와 같은 규칙이고, 엔진 없이 컴파일해서 서로 비교할 수 있다.
#pragma once

#include "TwinJson.h"
#include "TwinMath.h"

#include <string>
#include <vector>

namespace Twin
{
struct FHull
{
	std::vector<FVec3> Points;                             // 파트 기준 좌표 (m)
};

struct FPartDef
{
	std::string Name;
	std::string Mesh;                                      // GLB 파일 이름 (확장자 없음)
	int Parent = -1;
	FMat4 Local = FMat4::Identity();
	bool bRevolute = false;
	FVec3 Axis;
	std::vector<FHull> Hulls;
};

struct FChannel
{
	enum EMode { MoveZ, MoveY, ScaleZ };

	int Part = 0;
	EMode Mode = MoveZ;
	bool bLift = true;                                     // false 면 aux 채널
	double K = 1.0, B = 0.0;
	bool bRelWorld = false, bRelGap = false;
};

struct FAttachDef
{
	int Asset = -1;
	FMat4 Local = FMat4::Identity();
};

struct FNamedOffset
{
	std::string Name;
	FVec3 Offset;
};

struct FJointValue
{
	int Part = 0;
	double Deg = 0.0;
};

struct FPoseDef
{
	std::string Name;
	std::vector<FJointValue> Joints;
};

struct FComponentDef
{
	std::string Name;
	int Asset = -1;
	FMat4 Local = FMat4::Identity();
};

struct TWIN_API FAssetDef
{
	std::string Name;
	std::string Kind;
	std::vector<FPartDef> Parts;                           // 부모가 항상 앞에 오도록 정렬됨
	std::vector<FChannel> Channels;
	std::vector<FAttachDef> Attach;
	std::vector<FNamedOffset> Slots;
	int PayloadPart = 0;
	double PayloadZ = 0.0;
	std::vector<FComponentDef> Components;                 // 차량 구성품
	std::vector<FPoseDef> Poses;                           // 작업자 자세
	double WalkThigh = 0.0, WalkShin = 0.0, WalkUpperArm = 0.0, WalkForearm = 0.0, WalkStride = 1.0;

	int FindPart(const std::string& PartName) const;
	int BodyPart() const;                                  // "body" 파트, 없으면 첫 파트
};

enum class EGroupKind { Vehicle, Carrier, Robot, Staged, Worker, Prop, Site };

// 같이 움직이는 묶음. 언리얼에서는 액터 하나가 된다.
struct FGroup
{
	std::string Name;                                      // 예: vehicle#3, robot:T02-R1
	EGroupKind Kind = EGroupKind::Prop;
	bool bStatic = false;
	int FirstSlot = 0;
	int NumSlots = 0;
};

// 메시 하나가 놓이는 자리. 장면이 바뀌어도 개수와 순서는 그대로다.
struct FSlot
{
	int Group = 0;
	int Asset = 0;
	int Part = 0;
	std::string Label;                                     // 묶음 안에서의 이름
};

struct FSlotState
{
	bool bVisible = false;
	FMat4 World = FMat4::Identity();
	double ScaleZ = 1.0;
};

struct FFrame
{
	std::vector<FSlotState> Slots;
	std::vector<FMat4> Roots;                              // 묶음별 기준 변환
};

struct FExit
{
	std::string Id;
	double X = 0.0, Y = 0.0;
	char Wall = 'W';
};

struct FWorkerPose
{
	double X = 0.0, Y = 0.0, Yaw = 0.0;
	int Pose = -1;                                         // FAssetDef::Poses 인덱스, 없으면 -1
	bool bWalking = false;
	double Stride = 0.0;                                   // 걸은 거리 (m)
	double Step = 0.0;                                     // 차를 따라 옆으로 한 걸음 옮기는 중이면 그 진행도 (0~1), 서 있으면 0
};

// 대피 중인 작업자의 위치를 바깥에서 정해 줄 때 쓴다
struct IWorkerOverride
{
	virtual ~IWorkerOverride() {}
	virtual bool WorkerPose(int Worker, FWorkerPose& Out) const = 0;
};

class TWIN_API FScene
{
public:
	bool Load(const std::string& LayoutText, const std::string& AssetsText, std::string& Error);

	const std::vector<FAssetDef>& Assets() const { return AssetDefs; }
	const std::vector<FGroup>& Groups() const { return GroupDefs; }
	const std::vector<FSlot>& Slots() const { return SlotDefs; }
	const std::vector<FExit>& Exits() const { return ExitDefs; }
	const JValue& Layout() const { return LayoutJson; }
	const std::string& MeshName(const FSlot& Slot) const { return AssetDefs[Slot.Asset].Parts[Slot.Part].Mesh; }
	const std::vector<FHull>& Hulls(const FSlot& Slot) const { return AssetDefs[Slot.Asset].Parts[Slot.Part].Hulls; }

	int AssetIndex(const std::string& AssetName) const { return FindAsset(AssetName); }

	// 배치 자료의 시각은 택트 120 초 기준이다. 실제 가동은 그보다 Rate 배 빠르게 돌린다 (엔진 쪽에서 시각에 곱한다).
	double Takt() const { return TaktSec; }
	double Rate() const { return RateScale; }
	void SetRate(double Value) { RateScale = Value > 0.01 ? Value : 0.01; }
	double SizeX() const { return BuildingX; }
	double SizeY() const { return BuildingY; }
	int NumWorkers() const { return static_cast<int>(Workers.size()); }
	int WorkerGroup(int Worker) const { return Workers[Worker].Group; }

	// 차량은 택트마다 한 대씩 라인에 들어온다. 순번 n 인 차가 들어오고 나가는 시각과 그 자리.
	// 묶음(유닛) 하나가 라인을 돌고 나면 다음 순번의 차가 되어 다시 들어온다.
	int VehicleCount() const { return Vehicle.Count; }
	bool VehicleTimes(long long Sequence, double& LineIn, double& LineOff) const;
	void VehicleEnds(double In[2], double Off[2]) const;       // 들어오는 곳과 나가는 곳 (x, y)
	long long VehicleSequence(int Unit, double T) const;       // 그 묶음이 지금 몇 번째 차인가
	int VehicleGroup(int Unit) const { return Vehicle.FirstGroup + Unit; }
	bool VehicleOnLine(int Unit, double T) const;              // 라인 위에 있는가 (나간 뒤 다음 투입까지는 false)

	// bStatics 가 false 면 고정물 슬롯은 건드리지 않는다
	void Evaluate(double T, FFrame& Out, bool bStatics = true, const IWorkerOverride* Override = nullptr) const;
	FWorkerPose LineWorkerPose(int Worker, double T) const;

	// 작업자 한 명의 파트별 변환. Clock 은 작업 동작을 굴리는 시각, Seed 는 사람마다 박자를 다르게 하는 값이다.
	// 라인 밖의 작업자(운전 작업자)도 이 함수로 그린다.
	int WorkerAssetIndex() const { return WorkerAsset; }
	int StandPose() const { return IdlePose; }
	void WorkerParts(const FWorkerPose& P, double Z, double Clock, int Seed, std::vector<FMat4>& Out) const;

	bool bAnimateWalk = true;

private:
	struct FTrackPayload
	{
		int Slot = 0;
		int BasePart = 0;
		FMat4 Local = FMat4::Identity();
		double TOn = 0.0, TOff = 0.0;
	};

	struct FTrack
	{
		std::string Id;
		int Asset = -1;
		int Count = 0;
		double Period = 0.0, TStart = 0.0;
		std::vector<double> Keys;                          // [t, x, y, z, yaw, lift, aux] 반복
		std::vector<FTrackPayload> Payload;
		int FirstGroup = 0;
		int SlotsPerUnit = 0;
	};

	struct FSpan
	{
		double A = 0.0, B = 0.0;
	};

	struct FRobotPayload
	{
		int Asset = -1;
		FMat4 Grip = FMat4::Identity();
		FMat4 Stage = FMat4::Identity();
		bool bStage = false;
		double TOn = 0.0, TOff = 0.0, StageFrom = 0.0;
		int HeldSlot = 0;
		int StagedSlot = -1;
	};

	struct FRobot
	{
		std::string Id;
		int Asset = -1;
		double X = 0.0, Y = 0.0, Z = 0.0, Yaw = 0.0, TIn = 0.0;
		bool bGantry = false;
		bool bTrack = false;
		double TrDir = 0.0, TrLength = 0.0, TrTIn = 0.0, TrStart = 0.0, TrTrack = 1.0, TrReturn = 1.0, TrPeriod = 1.0;
		double Period = 1.0;
		std::vector<double> Keys;                          // [tau, q1..q6] 반복
		std::vector<double> ExtraZ;
		std::vector<FRobotPayload> Payload;
		int Joint[6] = {0, 0, 0, 0, 0, 0};
		int Group = 0;
		int StagedGroup = -1;
	};

	struct FWorker
	{
		std::string Id;
		double X = 0.0, Y = 0.0, Yaw = 0.0;
		int Pose = -1;
		bool bWalk = false;
		double Dir = 0.0, Speed = 0.0, TIn = 0.0, TStart = 0.0, TWork = 0.0, Period = 1.0;
		int Group = 0;
	};

	int FindAsset(const std::string& AssetName) const;
	bool LoadAssets(const JValue& Root, std::string& Error);
	int AddGroup(const std::string& GroupName, EGroupKind Kind, bool bStatic);
	void AddSlot(int Asset, int Part, const std::string& Label);
	void AddAssetSlots(int Asset, const std::string& Prefix);
	void CloseGroup();

	void EvalTracks(double T, FFrame& Out) const;
	void EvalVehicles(double T, FFrame& Out) const;
	void EvalRobots(double T, FFrame& Out) const;
	void EvalWorkers(double T, FFrame& Out, const IWorkerOverride* Override) const;

	JValue LayoutJson;
	std::vector<FAssetDef> AssetDefs;
	std::vector<FGroup> GroupDefs;
	std::vector<FSlot> SlotDefs;
	std::vector<FExit> ExitDefs;
	std::vector<FSlotState> StaticStates;                  // 고정물 슬롯의 상태 (전체 슬롯과 같은 길이)
	std::vector<FMat4> StaticRoots;

	std::vector<FTrack> Tracks;
	FTrack Vehicle;
	std::vector<std::vector<FSpan>> VehicleBom;            // 구성품별 장착 구간
	std::vector<FRobot> Robots;
	std::vector<FWorker> Workers;
	int WorkerAsset = -1;
	int WorkPose = -1, IdlePose = -1;
	int Motion[6] = {-1, -1, -1, -1, -1, -1};              // 작업 동작에 쓰는 관절: 몸통, 머리, 위팔 좌우, 아래팔 좌우
	double RateScale = 1.0;
	int Gait[8] = {-1, -1, -1, -1, -1, -1, -1, -1};      // 허벅지, 정강이, 위팔, 아래팔 (좌, 우)

	double TaktSec = 120.0;
	double BuildingX = 0.0, BuildingY = 0.0;
};

// 파이썬의 % 와 같은 양수 나머지
TWIN_API double PosMod(double A, double B);
// 키 사이를 선형 보간한다. Stride 는 키 하나의 길이, Out 은 Stride - 1 개
TWIN_API void SampleKeys(const std::vector<double>& Keys, int Stride, double T, double* Out);
// 관절값을 넣어 파트별 변환을 구한다. Move, Joints 는 파트 수만큼이거나 nullptr
TWIN_API void PartWorlds(const FAssetDef& Asset, const FMat4& Root, const FVec3* Move, const double* Joints,
	std::vector<FMat4>& Out);
}
