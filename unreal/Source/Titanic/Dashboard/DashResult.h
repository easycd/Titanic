// 고른 대응안을 시뮬레이션에 적용하고 이어서 돌리며 실제값을 잰다. 다 재면 서버에 보내고(M6, docs/dashboard/api.md)
// 결과 요약 화면을 보인다 (docs/dashboard/screens/5_summary.png).
#pragma once

#include "CoreMinimal.h"
#include "Dashboard/DashOrder.h"
#include "Widgets/SWidget.h"

class ATwinFactory;
class STwinDashboard;

enum class EDashSave : uint8 { None, Fake, Partial, Sending, Saved, Failed };

struct FDashRun
{
	bool bActive = false;                                  // 적용한 대응안을 재는 중이거나 다 쟀다
	bool bDone = false;                                    // 다 쟀다
	bool bPartial = false;                                 // 끝까지 돌리기 전에 멈추고 쟀다 (Titanic.Dashboard finish)
	int32 Level = INDEX_NONE;
	FDashOrder Order;                                      // 적용한 응답. 미대응과 예측값 열
	double T0 = 0.0, TEnd = 0.0;
	int32 Carried = 0;                                     // 앞 이벤트의 재배치 가운데 적용할 때 남아 있던 줄
	int32 Parked0 = 0;                                     // 적용할 때 야적장에 서 있던 차
	int32 Stamp = 0;                                       // 공장 기록 번호. 처음으로 돌아가면 바뀌고 측정을 버린다
	int32 Ship = INDEX_NONE;                               // 잰 배 (운항 계획 번호). T0 뒤 첫 출항
	double LoadStart = 0.0;                                // 그 배의 선적을 시작한 시각
	int32 Rehandles0 = 0, OutOfOrder0 = 0, Relocated0 = 0, Skipped0 = 0, Misses0 = 0;
	int32 ClosedSkipped0 = 0, ClosedSkipped = 0;            // 막힌 칸이라 꺼내지 못해 건너뛴 재배치 줄
	TMap<FString, FIntPoint> Split;                        // 적용한 때 인계 구역마다 주차 조 수(X)와 재배치 전용 조 수(Y). 기본 규칙의 주차 조 수는 그 뒤로 바뀔 수 있다
	double EventStart = 0.0;                               // 이벤트가 시작한 시각 (start_s)
	int32 Rejected = 0;                                    // 적용할 때 받지 못한 줄 (모르는 VIN·칸, 이미 공장을 나온 차의 칸 배정)
	int32 Assigned = 0;                                    // 받아들인 칸 배정
	bool bFinished = false;                                // 그 배에 실을 차를 다 실었다
	FString Note;                                          // 적용하지 못한 이벤트 등
	FDashSummary Actual;
	TArray<TPair<FString, int32>> LeftByShip;               // Actual.NotLoaded 를 배마다 나눈 것. 운항 계획 순서
	EDashSave Save = EDashSave::None;
	FString SaveText;
	FString ExportText;                                    // CSV 를 저장한 자리
	bool bExportFailed = false;
};

namespace DashResult
{
// 고른 단계를 시뮬레이션에 적용하고 측정을 시작한다 (이벤트의 효과, 재배치 목록, 칸 배정)
void Begin(ATwinFactory& Factory, const FDashOrder& Order, int32 Level, FDashRun& Run);
// 측정. 잰 배의 출항 시각이 지났고 그 배에 실을 차를 다 실었거나, 출항 6시간 뒤가 지나면 끝낸다. 끝난 순간 true
bool Tick(const ATwinFactory& Factory, FDashRun& Run);
// 앞으로 건너뛸 때 다 실었는지 처음 볼 시각. 그 뒤로 LookEvery 초마다 본다. 재는 중이 아니면 음수
double FirstLook(const ATwinFactory& Factory, const FDashRun& Run);
constexpr double LookEvery = 300.0;
double Deadline(const ATwinFactory& Factory, const FDashRun& Run);   // 재던 배의 출항이 지났으면 늦어도 측정을 끝내는 시각, 아니면 음수
int32 NumMoved(const ATwinFactory& Factory, const FDashRun& Run);      // 적용한 뒤로 옮긴 차와 칸 배정대로 온 차
void Measure(const ATwinFactory& Factory, FDashRun& Run);  // 지금까지로 실제값을 채운다
// 실제값을 서버에 보낸다 (가짜 응답이었거나 끝까지 돌리지 않았으면 보내지 않는다)
void Send(const TSharedRef<FDashRun>& Run);
FString ActualJson(const FDashRun& Run);
bool ExportCsv(const FDashRun& Run, FString& Path);        // Saved/Dashboard/result_<order>.csv

TSharedRef<SWidget> Build(const TWeakPtr<STwinDashboard>& Owner);
}
