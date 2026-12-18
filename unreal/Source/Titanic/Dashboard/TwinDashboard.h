// 대시보드 화면 전체. 위쪽 줄과 상태 막대는 늘 있고, 패널과 입력 창은 화면 상태에 따라 바뀐다.
#pragma once

#include "CoreMinimal.h"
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

	ATwinFactory* Factory() const;
	ATwinPawn* Pawn() const;
	const FDashSnapshot& Snap() const;
	void Refresh();                                        // 바로 다시 읽는다

	// 공장 좌표 (m) 의 점을 이 위젯 안의 위치로. 카메라 뒤면 false
	bool Project(const FVector& World, const FGeometry& Geometry, FVector2f& Out) const;
	// 카메라를 공장 좌표 (m) 의 그 자리로
	void LookAt(const FVector2f& At, double Z);

	// 이벤트 입력 창을 연다. Kind 는 EDashEvent 번호
	void OpenEventInput(int32 Kind);
	// 지도 확대 화면을 그 구역으로 연다
	void OpenMap(int32 Zone);
	int32 GetMapZone() const { return MapZone; }

	bool bAmrExpanded = false;                             // AMR 목록을 모두 보인다

private:
	TSharedRef<SWidget> BuildTopBar();
	TSharedRef<SWidget> BuildStatusBar();
	TSharedRef<SWidget> BuildTimeline();
	TSharedRef<SWidget> BuildEdges();
	TSharedRef<SWidget> BuildPlayPanels();

	TWeakObjectPtr<ATwinHUD> Hud;
	TSharedPtr<FDashModel> Model;
	EDashMode Mode = EDashMode::Play;
	bool bHidden = false;
	int32 MapZone = INDEX_NONE;
	int32 EventKind = 0;
};
