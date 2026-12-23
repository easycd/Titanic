// 대시보드 화면 전체. 위쪽 줄은 늘 있고, 패널과 입력 창은 화면 상태에 따라 바뀐다.
#pragma once

#include "CoreMinimal.h"
#include "Dashboard/DashOrder.h"
#include "Dashboard/DashResult.h"
#include "Widgets/SCompoundWidget.h"

class ATwinFactory;
class ATwinHUD;
class ATwinPawn;
class FDashModel;
class SEditableText;
struct FDashSnapshot;

enum class EDashMode : uint8
{
	Play,                                                  // 기본 재생
	EventInput,                                            // 이벤트 입력
	Compare,                                               // 대응안 비교와 재배치 미리 보기
	Summary,                                               // 결과 요약
	Map,                                                   // 2D 지도 확대
};

// 적용한 대응안 하나. 시각을 되돌릴 때 같은 때에 다시 적용한다
struct FDashApplied
{
	FDashEvent Event;
	FDashOrder Order;
	int32 Level = INDEX_NONE;
	double T0 = 0.0;
	double DoneAt = -1.0;                                  // 측정을 끝낸 시각. 음수면 아직
	TSharedPtr<FDashRun> Began;                            // 적용한 직후의 측정. 저장본에서 이어 계산할 때 쓴다
	TSharedPtr<FDashRun> Done;                             // 다 잰 측정
};

// 되감기와 건너뛰기. 기록을 여러 프레임에 나눠 쌓는다. 가는 길의 시각에 멈춰 할 일을 하고 다음 시각으로 간다
struct FDashWork
{
	enum class EStage : uint8 { Begin, Finish, Look, Last };   // 대응안을 다시 적용, 측정을 끝냄, 다 실었는지 봄, 목표 시각
	bool bActive = false;
	EStage Stage = EStage::Last;
	double From = 0.0, T = 0.0;                            // 이어 계산을 시작한 시각과 목표 시각
	double LookAt = 0.0;
	TArray<FDashApplied> Again;                            // 다시 적용할 대응안
	int32 At = 0;                                          // 그 가운데 다음 것
	int32 Stamp = 0;                                       // 공장 기록 번호. 밖에서 처음으로 돌리면 그만둔다
	double Since = 0.0;                                    // 시작한 실제 시각
	TFunction<void()> Then;                                // 다 쌓은 뒤에 할 일
};

class STwinDashboard : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(STwinDashboard) {}
	SLATE_END_ARGS()

	virtual ~STwinDashboard() override;
	void Construct(const FArguments& Args, ATwinHUD* InHud);
	virtual void Tick(const FGeometry& Geometry, const double CurrentTime, const float DeltaTime) override;

	EDashMode GetMode() const { return Mode; }
	void SetMode(EDashMode InMode);
	bool ArePanelsHidden() const { return bHidden; }
	void SetPanelsHidden(bool bOn) { bHidden = bOn; }
	void TogglePanels();                                   // 기본 화면에서만
	void ToggleMap();
	void CloseMap() { SetMode(BeforeMap); }                // 지도를 열기 전 화면으로

	ATwinFactory* Factory() const;
	ATwinPawn* Pawn() const;
	const FDashSnapshot& Snap() const;
	void Refresh();                                        // 바로 다시 읽는다

	// 재생과 시각을 바꿀 수 있는 화면인가. 이벤트 입력과 비교는 기준 시각에 멈춰 있어야 한다
	bool CanDrive() const;
	bool BeginDrive();                                     // 바꿀 수 있으면 true. 결과 요약은 닫는다
	void SeekTo(double T);                                 // 뒤로 가면 그때까지 적용한 대응안은 남는다. 여러 프레임에 걸쳐 간다 (IsBusy)
	bool IsBusy() const { return Work.bActive; }           // 되감거나 건너뛰는 중. 그동안 단추와 단축키를 받지 않는다
	float WorkDone() const;                                // 그 진행 (0~1)
	bool ShowWork() const;                                 // 진행 표시를 띄울 만큼 걸리고 있다
	double NextStop() const;                               // 끝으로 단추가 갈 시각: 다음 출항. 재던 배가 출항 시각을 넘겼으면 측정이 끝나는 때. 없으면 음수

	// 공장 좌표 (m) 의 점을 이 위젯 안의 위치로. 카메라 뒤면 false
	bool Project(const FVector& World, const FGeometry& Geometry, FVector2f& Out) const;
	// 카메라를 공장 좌표 (m) 의 그 자리로
	void LookAt(const FVector2f& At, double Z);

	// 이벤트 입력 창을 연다. Kind 는 EDashEvent 번호. 재생을 멈춘다
	void OpenEventInput(int32 Kind);
	void CancelEvent();                                    // 이벤트 입력, 계산 대기, 대응안 비교를 그만두고 재생을 잇는다
	bool CanRequest() const;                               // 입력한 이벤트를 보낼 수 있다
	bool CanSend() const;                                  // 시뮬레이션 모드라 계산할 수 있다
	void RequestOrder();                                   // 입력한 이벤트로 대응안 계산을 요청한다
	void EditEvent();                                      // 비교 화면에서 입력 창으로 돌아간다
	void Preview(int32 Level);                             // 그 단계의 재배치를 3D 와 목록에 보인다
	void Apply(int32 Level);                               // 그 단계를 적용하고 이어서 재생한다
	void Retry(int32 Level);
	const FDashOrder& GetOrder() const { return Client->Get(); }
	int32 GetPreview() const { return PreviewLevel; }
	// 지금 상태의 요청 본문을 Saved/Dashboard/order_request.json 에 (Name 이 있으면 order_request_<Name>.json)
	bool SaveRequest(FString& Path, const FString& Name = FString()) const;
	// 재는 중인(또는 다 잰) 대응안의 시간대에서 조마다 쓴 시간과 차마다 출구에서 기다린 시간을 Saved/Dashboard 에 CSV 둘로 쓴다
	bool SaveWork(FString& Path, const FString& Name) const;

	// 적용한 대응안의 측정과 결과 요약
	const FDashRun& GetRun() const { return *Run; }
	void FinishRun(bool bPartial);                         // 지금까지로 재고 결과 요약을 연다
	bool ExportResult(FString* OutPath = nullptr);         // 실제값 CSV 를 Saved/Dashboard 에
	void ShowSummary();                                    // 다 잰 결과 요약을 다시 연다. 지금 재는 것이 없거나 아직이면 가장 최근 결과
	void CloseSummary();                                   // 요약을 닫고 열기 전의 재생 상태로
	// 프로그램을 켠 뒤로 다 잰 결과. 최근 것부터. 되감거나 새 시나리오를 시작해도 남는다
	static constexpr int32 MaxResults = 8;
	const TArray<TSharedPtr<FDashRun>>& GetResults() const { return Results; }
	void ViewResult(int32 Index);                          // 요약 화면에 그 결과를 보인다
	const FDashRun& GetViewed() const { return Mode == EDashMode::Summary && Viewed.IsValid() ? *Viewed : *Run; }   // 요약 화면이 보이는 결과
	bool IsViewingRun() const { return &GetViewed() == Run.Get(); }        // 지금 기록에 적용되어 있는 결과인가. 지난 결과는 다시 실행할 수 없다
	bool CanUndo() const;                                  // 적용한 대응안을 재는 중이라 취소할 수 있다
	void UndoApply();                                      // 마지막으로 적용한 대응안이 없던 상태로, 적용한 시각에 멈춘다. 앞서 적용한 것은 남는다
	bool IsSettling() const;                               // 적용 취소로 되감은 직후. 멈춘 동안 쌓인 누름을 받지 않는다
	void Rerun();                                          // 이벤트를 넣은 시각으로 돌아가 대응안 비교 화면을 다시 연다
	void NewScenario();                                    // 처음부터 다시 재생한다

	FDashEventInput Draft;                                 // 입력 창의 값
	const FDashImpact& GetImpact() const { return Impact; }
	// 지도 확대 화면을 그 구역으로 연다
	void OpenMap(int32 Zone);
	int32 GetMapZone() const { return MapZone; }
	// 지도 확대 화면에서 칸 하나를 고른다 (INDEX_NONE 이면 고르지 않음)
	void SelectSlot(int32 Slot);
	int32 GetMapSlot() const { return MapSlot; }
	// 야적장에서 VIN 끝자리가 Tail 인 차를 찾아 고르고 격자를 그 칸으로 옮긴다. 보고 있는 구역부터 찾고, 같은 값으로 다시 찾으면 다음 차
	bool FindVin(const FString& Tail);
	bool bFindFailed = false;                              // 지난번 검색에서 찾지 못했다
	FString FindText;                                      // 찾은 차 가운데 몇 번째인지: 2/7
	bool bAllMoves = false;                                // 비교 화면의 재배치 차량을 모두 편다

	FString RegionOf(const FString& Vin) const;            // 그 차의 수출 지역. 모르면 빈 글

	// 누른 AMR 의 카드. 빈 이름이면 닫는다
	void SelectAmr(const FString& Id);
	const FString& GetAmr() const { return Amr; }
	const struct FDashRobot* AmrRobot() const;             // 고른 AMR. 없으면 nullptr
	FBox2f AmrCardBox() const;
	void LookAtAmr();                                      // 카메라를 고른 AMR 로

	// 지도 확대 화면의 표시 설정
	bool bTail6 = false;                                   // VIN 뒤 6자리 (아니면 4자리)
	bool bRegionOn[3] = {true, true, true};                // 수출국 거르기. 미국, 유럽, 중동
	bool bShowRelocated = true;                            // 재배치 차량 표시
	int32 MapLabel = 0;                                    // 칸 아랫줄: 0 수출국, 1 차종, 2 선적 배
	TFunction<void(int32)> RevealSlot;                     // 격자를 그 칸이 보이게 옮긴다 (지도 화면이 정한다)

private:
	TSharedRef<SWidget> BuildTopBar();
	TSharedRef<SWidget> BuildTimeline();
	TSharedRef<SWidget> BuildClock();                      // 시각. 이동 단추를 누르면 그 자리가 일·시·분 칸으로 바뀐다
	void OpenGoTo();
	void CloseGoTo();
	void GoToTyped();                                      // 칸에 적은 시각으로. 타임라인을 누른 것과 같다
	TSharedRef<SWidget> BuildEdges();
	TSharedRef<SWidget> BuildPlayPanels();
	void SyncView();                                       // 지도 화면의 구역과 칸을 모형에 알린다

	TWeakObjectPtr<ATwinHUD> Hud;
	TSharedPtr<FDashModel> Model;
	EDashMode Mode = EDashMode::Play;
	EDashMode BeforeMap = EDashMode::Play;
	bool bHidden = false;
	int32 MapZone = INDEX_NONE;
	int32 MapSlot = INDEX_NONE;
	TSharedPtr<FDashClient> Client;
	FDashImpact Impact;
	double ImpactRead = -1.0;
	int32 PreviewLevel = INDEX_NONE;
	bool bWasPaused = false;                               // 입력 창을 열기 전에 멈춰 있었나
	int32 EventKind = 0;
	TSharedPtr<FDashRun> Run;
	TArray<TSharedPtr<FDashRun>> Results;
	TSharedPtr<FDashRun> Viewed;
	bool bPausedBefore = true;                             // 요약을 열기 전에 멈춰 있었나
	void ResetRun();
	TArray<FDashApplied> Applied;                          // 지금 기록에 적용한 대응안. 시각 순서
	void Start(FDashApplied Item);                         // 지금 시각에 적용하고 Applied 에 넣는다. 그 직전 상태를 저장한다
	void ShowMoves(const FDashApplied& Item);
	void Tag();                                            // 공장의 저장본에 붙일 표시: 적용한 수 × 2 + 마지막 것을 다 쟀으면 1
	TSharedPtr<SEditableText> GoBoxes[3];                  // 일, 시, 분
	bool bGoOpen = false;
	int32 GoFocusIn = 0;                                   // 칸이 보인 다음 프레임에 시 칸으로 포커스를 옮긴다
	int32 SettleIn = 0;                                    // 적용 취소 뒤 화면이 다시 돌 때까지 남은 프레임
	double SettledAt = -1.0;                               // 그 프레임들이 지난 실제 시각
	// 가까운 저장본에서 이어 계산해 T 로. T 까지의 앞 Count 개만 남긴다. 다 가면 Then
	void Replay(double T, int32 Count, TFunction<void()> Then = nullptr);
	FDashWork Work;
	void BeginWork(double T, TFunction<void()> Then);
	void NextWork();                                       // 다음에 멈출 시각으로
	bool StepWork(double Deadline);                        // 실제 시각 Deadline 까지 한다. 다 했으면 true
	void EndWork();
	TSharedRef<SWidget> BuildWork();
	int32 RevealIn = 0;                                    // 이만큼 프레임 뒤에 고른 칸이 보이게 격자를 옮긴다
	FString Amr;
	FVector2f AmrCardAt = FVector2f(500.0f, 206.0f);       // 카드의 왼쪽 위
	bool bPlaceAmrCard = false;                            // 다음 프레임에 카드 자리를 다시 정한다
	void PlaceAmrCard(const FGeometry& Geometry);
};
