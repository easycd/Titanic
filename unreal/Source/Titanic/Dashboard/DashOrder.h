// 대응안 비교 요청과 결과 (docs/dashboard/api.md). 서버에 M1 을 보내고 M5 를 조회한다.
// 서버에 닿지 않으면 연결 실패로 보인다. bFakeWhenOffline 을 켰으면 그때의 야적장 상태로 가짜 응답을 만든다 (docs/dashboard/backend.md 의 "가짜 응답").
#pragma once

#include "CoreMinimal.h"
#include "Dashboard/DashModel.h"

class ATwinFactory;

// 입력 창에서 만든 이벤트. 구역이나 공장을 여러 개 고르면 api.md 의 events[] 에 하나씩 넣는다 (나머지 값은 모두 같다)
struct FDashEventInput
{
	EDashEvent Kind = EDashEvent::ZoneClosed;
	TArray<FString> Zones = {TEXT("B1")};                  // 야적장 사용 불가 (시작 상태에서 S1 차가 가장 많은 구역)
	float Amount = 1.0f;                                   // 구역마다 막는 열의 비율 0.25, 0.5, 0.75, 1
	TArray<FString> Amrs;                                  // AMR 고장 (AMR-B17)
	TArray<FString> Factories = {TEXT("F2")};              // 출고 지연
	int32 Count = 38;                                      // 공장마다 늦는 대수
	double DelayS = 2.0 * 3600.0;
	double LeadS = 0.0;                                    // 몇 초 뒤부터. start_s = base_s + LeadS
	double StartS = 0.0;
	double DurationS = 6.0 * 3600.0;                       // 음수면 끝까지 (null)

	// 골라 있으면 빼고 없으면 넣는다. 고른 차례와 상관없이 이름 차례로 둔다
	static void Flip(TArray<FString>& Ids, const FString& Id);
	// B1, B1 · B2, B1 외 3곳
	static FString Names(const TArray<FString>& Ids);
};

// 단계: NONE, SMALL, MEDIUM, LARGE 차례
constexpr int32 DashLevels = 4;
const TCHAR* LevelCode(int32 Level);                       // NONE
const TCHAR* LevelName(int32 Level);                       // 2단계 · 부분 재배치
const TCHAR* LevelShort(int32 Level);                      // 2단계
int32 LevelOf(const FString& Code);                        // 모르면 INDEX_NONE

struct FDashShipEta
{
	FString Ship;
	double PlannedS = 0.0, ExpectedS = 0.0;
	double DoneS = -1.0;                                   // 그 배의 차를 모두 실은 시각. 칸이 없거나 null 이면 -1
	int32 NotLoaded = -1;                                  // 그 배의 미선적 차량. 칸이 없거나 null 이면 -1
	bool bOnTime = true;
};

// 요약 숫자 (api.md 의 summary)
struct FDashSummary
{
	int32 Relocations = 0, OutOfOrder = 0, Blocked = 0, Departures = 0, Moved = 0;
	int32 NotLoaded = -1;                                  // 미선적 차량: 끝까지 막힌 칸에 갇혀 배에 싣지 못하는 차. 칸이 없거나 null 이면 -1 (0 과 다르다)
	// 선적 시간(base_s 부터, 초). 모르면 -1. 서버의 load_time_s 는 load_time_all_s 가 있으면 먼저 떠나는 배(잰 배)만, 없으면(옛 응답) 모든 배다.
	// LoadFirstS 가 있으면 Relocations, Departures, AmrDistanceM 도 먼저 떠나는 배의 구간이다. 실제값과 가짜 응답은 늘 그렇다
	double LoadFirstS = -1.0, LoadAllS = -1.0;
	double ExitWaitAvgS = 0.0, ExitWaitMaxS = 0.0, AmrWorkS = 0.0, AmrDistanceM = 0.0;   // 서버가 null 로 준 ExitWait*, AmrDistanceM 은 -1 (값 없음)
	TArray<FDashShipEta> Ships;
};

struct FDashMove
{
	int32 Order = 0;
	FString Vin, From, To;
};

// 로봇 배분 (api.md 의 jobs[].robots). 인계 구역 하나의 조를 주차, 재배치 전용, 나머지 선적으로 나눈다
struct FDashRobots
{
	FString Hub;                                           // B, C
	int32 Park = -1;                                       // 선적하는 동안 주차를 맡는 조 수. 음수면 Unreal 기본 규칙
	int32 Relocate = 0;                                    // 재배치 목록만 맡는 조 수
};

struct FDashAssign
{
	FString Vin;
	int64 Seq = -1;
	FString Slot;
};

// 입력 창의 예상 영향
struct FDashImpact
{
	int32 Slots = 0, Parked = 0, Incoming = 0;             // 사용 불가가 되는 칸, 거기 선 차, 거기로 오는 차
	int32 ShipCars = 0;                                    // 그 가운데 다음 출항 배에 실을 차
	FString Ship;                                          // 다음 출항 배
	double ToDeparture = -1.0;                             // 출항까지 남은 초
	int32 HubRobots = 0, HubLeft = 0;                      // AMR 고장: 그 인계 구역의 AMR 과 남는 AMR
	FString Hub;
	TMap<FString, int32> ParkedOf;                         // 사용 불가: 구역마다 Parked
	int32 FactoryCars = 0;                                 // 출고 지연: 고른 공장에서 아직 라인에 있는 차
	TArray<FString> Factories;                             // 공장 id (출고 지연의 대상)
	TArray<FString> DelayLeft;                             // 고른 공장 가운데 앞선 출고 지연이 남아 있는 곳
};

enum class EDashJob : uint8 { Queued, Running, Done, Failed, Cancelled };

struct FDashJob
{
	FString JobId;
	int32 Level = 0;
	EDashJob Status = EDashJob::Queued;
	FString Failure;                                       // TIMEOUT 등
	bool bSummary = false;
	FDashSummary Summary;
	TArray<FDashMove> Moves;
	TArray<FDashAssign> Assignments;
	TArray<FDashRobots> Robots;                            // 비어 있으면 기본 규칙
};

enum class EDashOrder : uint8 { Idle, Sending, Running, Done, Failed };

struct FDashOrder
{
	EDashOrder Status = EDashOrder::Idle;
	FString OrderId;
	double BaseS = 0.0;
	FDashEventInput Event;
	FDashJob Jobs[DashLevels];
	int32 Recommended = INDEX_NONE;
	FString Reason;
	bool bFake = false;                                    // 서버에 닿지 않아 Unreal 이 만든 응답
	FString Error;                                         // 접수 실패 등 화면에 보일 말
	double SentReal = 0.0, ElapsedS = 0.0;                 // 요청을 보낸 실제 시각, 결과까지 걸린 시간

	bool IsFinished() const { return Status == EDashOrder::Done || Status == EDashOrder::Failed; }
	FString FirstShip() const;                             // 먼저 떠나는 배 (잰 배). 응답에 배가 없으면 빈 글
	int32 NumShips() const;
};

class FDashClient : public TSharedFromThis<FDashClient>
{
public:
	// 요청 본문 (M1). Titanic.Dashboard dump 도 이것을 쓴다
	static FString RequestJson(const ATwinFactory& Factory, const FDashEventInput& Event);
	// 서버 없이 만든 결과 (M5 와 같은 모양)
	static void FakeOrder(const ATwinFactory& Factory, const FDashEventInput& Event, FDashOrder& Out);
	// 이벤트가 사용 불가로 만드는 칸
	static TArray<int32> ClosedSlots(const ATwinFactory& Factory, const FDashEventInput& Event);
	static FDashImpact Impact(const ATwinFactory& Factory, const FDashEventInput& Event);

	// 실시간 모드의 차에는 생산계획서의 seq 와 배가 없어 계산할 수 없다
	static bool CanSend(const ATwinFactory* Factory);
	static const TCHAR* NoSend() { return TEXT("시뮬레이션 모드에서만 계산 가능"); }

	// 요청을 보낸다. 서버 주소는 UTwinDashboardSettings::Server()
	void Submit(const ATwinFactory& Factory, const FDashEventInput& Event);
	void Tick(double RealTime);                            // 결과 조회와 제한 시간
	void Retry(int32 Level);                               // 실패한 단계를 다시 계산 (attempts). 접수되지 않은 요청이면 통째로 다시 보낸다
	// 사람이 그만뒀다. 서버에 남은 계산을 취소하고, 늦게 온 응답은 버린다 (IdempotencyKey 가 달라진다).
	// 아직 주문 번호를 받지 못했으면 번호가 오는 때에 취소한다 (Send)
	void Cancel() { DropOrder(); Clear(); }
	void Clear() { Order = FDashOrder(); IdempotencyKey.Reset(); bWaiting = false; bKeep = false; }
	void Keep() { bKeep = true; }                          // 이 주문의 대응안을 적용했다. 이제 서버에서 취소하지 않는다
	void Restore(const FDashOrder& In) { Order = In; bWaiting = false; bKeep = true; }      // 다시 실행: 적용했던 응답을 되돌려 놓는다
	const FDashOrder& Get() const { return Order; }

	static constexpr double PollInterval = 1.0, TimeLimit = 30.0;
	// 응답을 기다리는 시간. 서버는 DB 가 끊기면 5초를 기다렸다가 500 을 보내므로 그보다 길게 둔다
	static constexpr float ReplyLimit = 10.0f;
	// 429 QUEUE_FULL: 이만큼 기다렸다가(Retry-After 가 있으면 그 초) 같은 Idempotency-Key 로 다시 보낸다. BusyTries 번 넘게 차 있으면 그만둔다
	static constexpr double BusyWait = 5.0;
	static constexpr int32 BusyTries = 6;

private:
	void Poll();
	void Parse(const FString& Body);
	void UseFake();
	void Offline();                                        // 서버에 닿지 않았다. 설정에 따라 연결 실패나 가짜 응답
	void Start();                                          // SentBody 를 처음부터 보낸다
	void Send();
	void DropOrder() const;                                // 지금 주문을 버린다. 서버에 남은 계산이 있으면 취소를 보낸다
	static void SendCancel(const FString& OrderId);        // 실패해도 화면은 막지 않고 로그만 남긴다

	FDashOrder Order;
	FString IdempotencyKey;
	double NextPoll = 0.0;
	bool bWaiting = false;                                 // 응답을 기다리는 요청이 있다
	bool bKeep = false;                                    // 적용한 주문이라 서버에서 취소하지 않는다
	FString SentBody;                                      // 보낸 요청 본문 (429 뒤에 다시 보낸다)
	int32 Busy = 0;                                        // 429 를 받은 횟수
	double NextSend = 0.0;
	TWeakObjectPtr<const ATwinFactory> FactoryRef;
};
