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
struct FDashSnapshot;

enum class EDashMode : uint8
{
	Play,                                                  // 기본 재생
	EventInput,                                            // 이벤트 입력
	Compare,                                               // 대응안 비교와 재배치 미리 보기
	Summary,                                               // 결과 요약
	Map,                                                   // 2D 지도 확대
};

class STwinDashboard : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(STwinDashboard) {}
	SLATE_END_ARGS()

	void Construct(const FArguments& Args, ATwinHUD* InHud);
	virtual void Tick(const FGeometry& Geometry, const double CurrentTime, const float DeltaTime) override;

	EDashMode GetMode() const { return Mode; }
	void SetMode(EDashMode InMode);
	bool ArePanelsHidden() const { return bHidden; }
	void SetPanelsHidden(bool bOn) { bHidden = bOn; }
	void TogglePanels() { bHidden = !bHidden; }
	void ToggleMap();
	void CloseMap() { SetMode(BeforeMap); }                // 지도를 열기 전 화면으로

	ATwinFactory* Factory() const;
	ATwinPawn* Pawn() const;
	const FDashSnapshot& Snap() const;
	void Refresh();                                        // 바로 다시 읽는다

	// 공장 좌표 (m) 의 점을 이 위젯 안의 위치로. 카메라 뒤면 false
	bool Project(const FVector& World, const FGeometry& Geometry, FVector2f& Out) const;
	// 카메라를 공장 좌표 (m) 의 그 자리로
	void LookAt(const FVector2f& At, double Z);

	// 이벤트 입력 창을 연다. Kind 는 EDashEvent 번호. 재생을 멈춘다
	void OpenEventInput(int32 Kind);
	void CancelEvent();                                    // 아무것도 보내지 않고 재생을 잇는다
	void RequestOrder();                                   // 입력한 이벤트로 대응안 계산을 요청한다
	void EditEvent();                                      // 비교 화면에서 입력 창으로 돌아간다
	void Preview(int32 Level);                             // 그 단계의 재배치를 3D 와 목록에 보인다
	void Apply(int32 Level);                               // 그 단계를 적용하고 이어서 재생한다
	void Retry(int32 Level);
	const FDashOrder& GetOrder() const { return Client->Get(); }
	int32 GetPreview() const { return PreviewLevel; }
	// 지금 상태의 요청 본문을 Saved/Dashboard/order_request.json 에 (Name 이 있으면 order_request_<Name>.json)
	bool SaveRequest(FString& Path, const FString& Name = FString()) const;

	// 적용한 대응안의 측정과 결과 요약
	const FDashRun& GetRun() const { return *Run; }
	void FinishRun(bool bPartial);                         // 지금까지로 재고 결과 요약을 연다
	bool ExportResult(FString* OutPath = nullptr);         // 실제값 CSV 를 Saved/Dashboard 에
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
	// 지금 구역에서 VIN 끝자리가 Tail 인 차를 찾아 고르고 격자를 그 칸으로 옮긴다
	bool FindVin(const FString& Tail);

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
	void ResetRun();
	FString Amr;
	FVector2f AmrCardAt = FVector2f(500.0f, 206.0f);       // 카드의 왼쪽 위
	bool bPlaceAmrCard = false;                            // 다음 프레임에 카드 자리를 다시 정한다
	void PlaceAmrCard(const FGeometry& Geometry);
};
