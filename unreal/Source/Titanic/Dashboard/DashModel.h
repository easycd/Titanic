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

// 야적장의 구역 (A1~C6). 모양은 칸 중심을 감싼 볼록 다각형 (공장 좌표, m)
struct FDashZone
{
	FString Id;
	int32 Lot = 0;                                         // 0 A, 1 B, 2 C
	TArray<FVector2f> Hull;
	FVector2f Center = FVector2f::ZeroVector;
	double Z = 0.0;                                        // 가운데 바닥 높이
	int32 Slots = 0, Parked = 0;
	int32 Incoming = 0;                                    // 이 구역 칸으로 오는 중인 차
	int32 NextShip = 0;                                    // 서 있는 차 가운데 다음 출항 배에 실을 차
	bool bClosed = false;                                  // 야적장 사용 불가 칸이 있다
	int32 Closed = 0;                                      // 그 가운데 사용 불가 칸 수
	TArray<FVector2f> ClosedHull;                          // 사용 불가 칸을 감싼 볼록 다각형 (지도에 빗금)
	int32 ClosedHullOf = -1;                               // ClosedHull 을 만든 때의 Closed
};

struct FDashLot
{
	FString Id;
	int32 Slots = 0, Parked = 0, Closed = 0;               // Closed: 사용 불가인 칸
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
	int32 Slot = INDEX_NONE;                               // 지금 일의 대상 칸 (없으면 INDEX_NONE)
	int32 Zone = INDEX_NONE;                               // 그 칸의 구역
	double Since = -1.0;                                   // 고장으로 멈춘 시각. 고장이 아니면 음수
};

struct FDashShip
{
	FString Id;
	int32 Aboard = 0, Capacity = 0;
	double Departure = -1.0;                               // 출항 계획. 없으면 음수
	int32 Left = 0;                                        // 출항 계획이 지났는데 아직 싣지 못한 차
	FVector Pos = FVector::ZeroVector;                     // 공장 좌표 (m)
	TArray<FVector2f> Outline;                             // 지도에 그릴 선체 네 모서리
};

// 차량 이력 한 줄 (이벤트 종류는 vehicle_events.csv 의 이름)
struct FDashHistory
{
	double T = 0.0;
	FString Type, Place;
};

struct FDashVehicle
{
	bool bValid = false;
	FString Vin, Model, Factory, Region, Slot, PrevSlot, Ship, Status;
	int32 Blockers = -1;                                   // 출차할 때 앞을 막는 차
	int32 SlotIndex = INDEX_NONE;
	TArray<FDashHistory> History;                          // 지도 화면에서 고른 차만. 오래된 것부터
};

// 2D 지도 확대: 띠 안의 열. 칸은 남쪽부터 (FYardSlot::Row 차례)
struct FDashColumn
{
	int32 Number = 0;
	TArray<int32> Slots;                                   // 칸 번호 (FVehicleLog::Slots 의 차례)
};

struct FDashBand
{
	int32 Number = 0;
	int32 Rows = 0;                                        // 가장 긴 열의 칸 수
	TArray<FDashColumn> Columns;
};

enum class EDashCell : uint8 { Empty, Parked, Incoming };

struct FDashCell
{
	EDashCell State = EDashCell::Empty;
	FString Vin, Model, Ship;
	int32 Region = INDEX_NONE;
	bool bDelayed = false;                                 // 출고 지연으로 늦게 나온 차에 배정한 칸
	bool bRelocated = false;                               // 재배치로 옮겨 온 차
};

// 적용한 대응안의 재배치 한 줄 (이미 주차한 차와 입고 예정 차)
enum class EDashMove : uint8 { Waiting, Moving, Done, Skipped };

struct FDashMoveRow
{
	FString Vin, From, To;                                 // From 이 비어 있으면 입고 예정 차
	int32 Region = INDEX_NONE;
	EDashMove State = EDashMove::Waiting;
	int32 Vehicle = -1, FromSlot = -1, ToSlot = -1;        // 기록과 칸의 번호
	int32 FromZone = INDEX_NONE, ToZone = INDEX_NONE;
};

// 지도 확대 화면에서 보는 구역. Zone 이 없으면 비어 있다
struct FDashZoneView
{
	int32 Zone = INDEX_NONE;
	int32 FirstColumn = 0, LastColumn = 0;
	int32 Slots = 0, Parked = 0, Incoming = 0, Delayed = 0, Empty = 0;
	int32 Region[DashRegions] = {0, 0, 0};
	TMap<int32, FDashCell> Cells;                          // 빈칸이 아닌 칸만
	TArray<int32> Robots;                                  // 이 구역에서 일하는 AMR (Robots 의 번호)
};

// 3D 화면 위의 꼬리표. World 는 공장 좌표 (m)
struct FDashTag
{
	FVector World = FVector::ZeroVector;
	FString Text;
	bool bAlert = false;                                   // 사용 불가 구역. 빨간색
};

// 발생한 이벤트 (패널의 목록)
enum class EDashEvent : uint8 { ZoneClosed, AmrFault, DeliveryDelay };

struct FDashEvent
{
	EDashEvent Kind = EDashEvent::ZoneClosed;
	double T = 0.0;
	double End = -1.0;                                     // 끝나는 시각. 음수면 끝까지
	FString Status, Target;
	int32 Count = 0;                                       // 출고 지연이면 지연된 차량 대수
	TArray<FString> Hubs;                                  // 함께 적용한 대응안이 로봇 배분을 정한 인계 구역
};

struct FDashSnapshot
{
	bool bReady = false;
	double T = 0.0;
	bool bPaused = false;
	float TimeScale = 1.0f;
	bool bDigital = false, bDigitalChanging = false;
	int32 Place = INDEX_NONE;                              // 카메라가 마지막으로 간 곳 (ETwinPlace)

	int32 Slots = 0, Parked = 0;                           // 야적장 칸, 차가 선 칸
	int32 Region[DashRegions] = {0, 0, 0};
	TArray<FDashLot> Lots;
	TArray<FDashZone> Zones;

	// 타임라인
	double TimelineStart = 0.0, TimelineEnd = 1.0;
	TArray<FDashMarker> Markers;

	TArray<FDashRobot> Robots;                             // 이상, 작업 중, 충전 중, 대기 차례
	TArray<FDashShip> Ships;
	TArray<FVector2f> Bays;                                // 인계 자리
	TArray<FVector2f> Hubs;                                // 인계 구역 가운데 (지도)
	TArray<TArray<FVector2f>> Links;                       // 야적장에서 부두로 가는 이송 경로
	TArray<FVector2f> Coast;                               // 해안선. 서쪽부터, 이 선의 남쪽이 바다
	FBox2f MapBounds = FBox2f(ForceInit);

	// 재배치 진행. Total 이 0 이면 진행 중인 재배치가 없다
	int32 RelocDone = 0, RelocTotal = 0;
	TArray<FDashMoveRow> Moves;

	FDashVehicle Vehicle;
	TArray<TArray<FDashBand>> ZoneBands;                   // 구역마다 띠와 열. 한 번만 만든다
	TArray<FVector2f> SlotPos;                             // 칸마다 공장 좌표 (m)
	TArray<FString> SlotIds;
	TArray<int32> SlotZones;                               // 칸마다 Zones 의 번호
	FDashZoneView View;
	TArray<FDashTag> Tags;
	TArray<FDashEvent> Events;

	// 카메라
	FVector2f Camera = FVector2f::ZeroVector;
	int32 FocusZone = INDEX_NONE;                          // 카메라가 보는 구역
};

// 앞서 적용해 지금 기록에 남아 있는 이벤트의 수. 위쪽 줄과 입력 창
inline FString AppliedText(const FDashSnapshot& S) { return FString::Printf(TEXT("적용된 이벤트 %d건"), S.Events.Num()); }

class FDashModel
{
public:
	// 지난번에 읽은 뒤로 Interval 초가 지났거나 bForce 면 다시 읽는다
	void Refresh(UWorld* World, double RealTime, bool bForce = false);
	const FDashSnapshot& Get() const { return Snap; }
	// 지도 확대 화면에서 볼 구역과 고른 칸. Zone 이 INDEX_NONE 이면 구역을 읽지 않는다
	void SetView(int32 Zone, int32 Slot) { ViewZone = Zone; ViewSlot = Slot; }
	// 적용한 이벤트 (이벤트 패널과 타임라인)
	void AddEvent(const FDashEvent& Event) { Applied.Add(Event); }
	void ClearEvents() { Applied.Reset(); }
	void SetReloc(int32 Done, int32 Total) { Snap.RelocDone = Done; Snap.RelocTotal = Total; }

	void SetMoves(TArray<FDashMoveRow>&& Rows) { Snap.Moves = MoveTemp(Rows); }

	static constexpr double Interval = 0.25;

private:
	void Read(const ATwinFactory& Factory, const ATwinPawn* Pawn);
	void BuildMap(const ATwinFactory& Factory);            // 구역 모양처럼 바뀌지 않는 것. 한 번만 만든다
	void ReadRobots(const ATwinFactory& Factory);
	void ReadVehicle(const ATwinFactory& Factory, const ATwinPawn* Pawn);
	void ReadMoves(const ATwinFactory& Factory);
	void ReadView(const ATwinFactory& Factory);

	FDashSnapshot Snap;
	double LastRead = -1.0;
	bool bMap = false;
	TArray<int32> SlotZone;                                // 칸마다 Zones 의 번호
	TArray<int32> SlotLot;
	int32 ViewZone = INDEX_NONE, ViewSlot = INDEX_NONE;
	TArray<FDashEvent> Applied;
	int32 HistoryVehicle = -1;                             // History 를 만든 차와 그때의 이벤트 수
	size_t HistoryEvents = 0;
	TMap<FString, double> FaultSince;                      // 고장 난 AMR 이 멈춘 시각
	double RobotsRead = -1.0;                              // 로봇을 지난번에 읽은 시뮬레이션 시각
};
