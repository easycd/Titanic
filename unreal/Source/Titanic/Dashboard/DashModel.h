// 대시보드가 보여 줄 값. 공장과 야적장 상태에서 1초에 네 번 읽어 두고, 위젯은 여기서만 읽는다.
#pragma once

#include "CoreMinimal.h"

class ATwinFactory;
class ATwinPawn;
class UWorld;

// 타임라인 위의 표시 (이벤트가 생긴 때)
struct FDashMarker
{
	double T = 0.0;
	FLinearColor Color = FLinearColor::White;
};

// 수출 지역 번호. 미국, 유럽, 중동 차례
constexpr int32 DashRegions = 3;

// 야적장의 구역 (A1~C6). 모양은 주차면 중심을 감싼 볼록 다각형 (공장 좌표, m)
struct FDashZone
{
	FString Id;
	int32 Lot = 0;                                         // 0 A, 1 B, 2 C
	TArray<FVector2f> Hull;
	FVector2f Center = FVector2f::ZeroVector;
	double Z = 0.0;                                        // 가운데 바닥 높이
	int32 Slots = 0, Parked = 0;
	bool bClosed = false;                                  // 야적장 사용 불가
};

struct FDashLot
{
	FString Id;
	int32 Slots = 0, Parked = 0, Closed = 0;               // Closed: 사용 불가인 면
	int32 Region[DashRegions] = {0, 0, 0};
};

enum class EDashRobot : uint8 { Working, Idle, Charging, Fault };

struct FDashRobot
{
	FString Id;                                            // AMR-B01
	FString Hub;
	EDashRobot State = EDashRobot::Idle;
	FString Place, Job;
	float Battery = 0.0f;                                  // %
	FVector2f Pos = FVector2f::ZeroVector;                 // 공장 좌표 (m)
	double Z = 0.0;
};

struct FDashShip
{
	FString Id;
	int32 Aboard = 0, Capacity = 0;
	FVector Pos = FVector::ZeroVector;                     // 공장 좌표 (m)
	TArray<FVector2f> Outline;                             // 지도에 그릴 선체 네 모서리
};

struct FDashVehicle
{
	bool bValid = false;
	FString Vin, Model, Region, Slot, PrevSlot, Ship, Status;
	int32 Blockers = -1;                                   // 출차할 때 앞을 막는 차
};

// 3D 화면 위의 꼬리표. World 는 공장 좌표 (m)
enum class EDashTag : uint8 { Normal, Mark, Alert };

struct FDashTag
{
	FVector World = FVector::ZeroVector;
	FString Text;
	EDashTag Style = EDashTag::Normal;
};

// 발생한 이벤트 (패널의 목록)
enum class EDashEvent : uint8 { ZoneClosed, AmrFault, DeliveryDelay };

struct FDashEvent
{
	EDashEvent Kind = EDashEvent::ZoneClosed;
	double T = 0.0;
	FString Status, Target;
	int32 Count = 0;                                       // 출고 지연이면 지연된 차량 대수
};

struct FDashSnapshot
{
	bool bReady = false;
	double T = 0.0;
	bool bPaused = false;
	float TimeScale = 1.0f;
	bool bDigital = false;
	int32 Place = INDEX_NONE;                              // 카메라가 마지막으로 간 곳 (ETwinPlace)

	int32 Slots = 0, Parked = 0;                           // 야적장 주차면, 차가 선 면
	int32 Region[DashRegions] = {0, 0, 0};
	TArray<FDashLot> Lots;
	TArray<FDashZone> Zones;

	// 다음 출항
	FString NextShip;
	double NextDeparture = -1.0;

	// 타임라인
	double TimelineStart = 0.0, TimelineEnd = 1.0;
	TArray<FDashMarker> Markers;

	TArray<FDashRobot> Robots;                             // 이상, 작업 중, 충전 중, 대기 차례
	int32 RobotCount[4] = {0, 0, 0, 0};                    // EDashRobot 차례
	TArray<FString> HubCounts;                             // "B 구역 28"
	TArray<FDashShip> Ships;
	TArray<FVector2f> Bays;                                // 인계 자리
	FBox2f MapBounds = FBox2f(ForceInit);

	// 최적화 효과 (이번 실행)
	int32 Rehandles = 0, OutOfOrder = 0;

	// 재배치 진행. Total 이 0 이면 진행 중인 재배치가 없다
	int32 RelocDone = 0, RelocTotal = 0;
	double RelocReceived = -1.0;                           // 서버 결과를 받은 시각

	FDashVehicle Vehicle;
	TArray<FDashTag> Tags;
	TArray<FDashEvent> Events;

	// 카메라
	FVector2f Camera = FVector2f::ZeroVector;
	int32 FocusZone = INDEX_NONE;                          // 카메라가 보는 구역
};

class FDashModel
{
public:
	// 지난번에 읽은 뒤로 Interval 초가 지났거나 bForce 면 다시 읽는다
	void Refresh(UWorld* World, double RealTime, bool bForce = false);
	const FDashSnapshot& Get() const { return Snap; }

	static constexpr double Interval = 0.25;

private:
	void Read(const ATwinFactory& Factory, const ATwinPawn* Pawn);
	void BuildMap(const ATwinFactory& Factory);            // 구역 모양처럼 바뀌지 않는 것. 한 번만 만든다
	void ReadRobots(const ATwinFactory& Factory);
	void ReadVehicle(const ATwinFactory& Factory, const ATwinPawn* Pawn);

	FDashSnapshot Snap;
	double LastRead = -1.0;
	bool bMap = false;
	TArray<int32> SlotZone;                                // 주차면마다 Zones 의 번호
	TArray<int32> SlotLot;
};
