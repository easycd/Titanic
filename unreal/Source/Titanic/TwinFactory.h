#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "TwinOps.h"
#include "TwinPlan.h"
#include "TwinScene.h"
#include "TwinVehicleLog.h"
#include "TwinYard.h"
#include "TwinFactory.generated.h"

class ATwinUnit;
class FTwinDigitalView;
class FTwinYardView;
class UStaticMesh;
class UStaticMeshComponent;

// 차량 위에 띄우는 표시 한 개
struct FTwinLabel
{
	FVector World = FVector::ZeroVector;                   // 차 지붕 위 (cm)
	FString Vin, Region;
	float Distance = 0.0f;                                 // 카메라에서 (cm)
};

// 공장을 움직이는 액터. 레벨에 하나 둔다.
// 차량, 캐리어, 로봇, 작업자를 만들고 매 프레임 배치 데이터대로 옮긴다. 건물과 고정 설비는 레벨에 이미 놓여 있다.
UCLASS()
class TITANIC_API ATwinFactory : public AActor
{
	GENERATED_BODY()

public:
	ATwinFactory();

	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	static ATwinFactory* Find(UWorld* World);

	// 공장 데이터를 읽고 차량 기록을 시작했으면 true
	bool IsReady() const { return bReady; }

	UFUNCTION(BlueprintPure, Category = "Twin")
	double GetSimTime() const { return SimTime; }

	UFUNCTION(BlueprintCallable, Category = "Twin")
	void SetSimTime(double Seconds);

	// 처음 시각으로 돌아가 기록과 야적장을 다시 시작한다
	UFUNCTION(BlueprintCallable, Category = "Twin")
	void Restart();

	// 그 시각으로 간다. 지난 시각이면 대응안이 없던 가장 가까운 저장본으로 되돌려서 간다
	UFUNCTION(BlueprintCallable, Category = "Twin")
	void SeekTo(double Seconds);

	// 상태 저장. 한 시간(시뮬레이션)마다 스스로 저장하고, 대시보드는 대응안을 적용하기 직전에도 저장한다. 되감기는 가까운 저장본에서 이어 계산한다.
	// 저장하는 것과 빠뜨리면 안 되는 것은 docs/simulation.md 의 "되감기"
	void SaveState();
	// 대시보드가 저장본에 붙이는 표시 (적용한 대응안 수 등). 0 은 대응안이 없는 기록
	void SetSaveTag(int32 Tag) { SaveTag = Tag; }
	// T 이전이고 Want(표시) 가 참인 가장 늦은 저장본으로 되돌린다. 그 뒤의 저장본은 버린다. 시각은 저장한 시각이 된다. 없으면 false
	bool RestoreState(double T, TFunctionRef<bool(int32)> Want, int32& OutTag);
	// 지금 시각까지의 기록을 실제 시각 Deadline (FPlatformTime::Seconds) 까지만 쌓는다. 다 쌓았으면 true. 일과 일 사이에서만 끊어서 결과는 같다
	bool CatchUp(double Deadline) { return !bReady || UpdateVehicleLog(Deadline); }
	double GetLogTime() const { return LogTime; }           // 기록을 쌓은 시각 (진행 표시)
	// 여러 프레임에 나눠 쌓는 동안 시각과 화면을 세워 둔다. bPaused 는 건드리지 않는다
	void SetHeld(bool bOn) { bHeld = bOn; }
	bool IsHeld() const { return bHeld; }
	// 이 안에서 부른 운영 이벤트는 대시보드가 되감을 때 다시 적용한다. 밖에서 (콘솔로) 부르면 그 뒤로는 저장하지 않아서 되감으면 예전처럼 사라진다
	struct FPlanned
	{
		explicit FPlanned(ATwinFactory& F) : Guard(F.bFromDashboard, true) {}
		TGuardValue<bool> Guard;
	};

	// 다음 배가 출항하는 시각으로 간다. 남은 배가 없으면 false
	UFUNCTION(BlueprintCallable, Category = "Twin")
	bool SkipToNextDeparture();

	// 운항 계획 (sim/sailing_plan.csv). 없으면 비어 있다
	const Twin::FSailingPlan& GetSailingPlan() const { return Sailing; }

	UFUNCTION(BlueprintPure, Category = "Twin")
	int32 GetNumWorkers() const { return Scene.NumWorkers(); }

	// 배치 자료의 시각에 곱하는 생산 속도와, 그래서 실제로 차가 한 대씩 나오는 간격 (초)
	double GetRate() const { return Scene.Rate(); }
	double GetTakt() const { return Scene.Takt() / Scene.Rate(); }

	// 직전 프레임에 위치 계산과 컴포넌트 이동에 쓴 시간 (ms)
	double GetEvaluateMs() const { return EvaluateMs; }
	double GetApplyMs() const { return ApplyMs; }

	// 엔진 안의 충돌체 위치가 배치 데이터와 같은지 여러 시각에서 대조한다. 어긋난 개수를 돌려준다.
	// 첫 시각에서는 충돌체 껍질마다 트레이스를 쏴서 물리 충돌체가 실제로 만들어졌는지도 본다.
	// 배치 데이터는 간섭 검사를 통과한 것이므로, 여기서 0 이 나오면 엔진 안에서도 겹치는 물체가 없다.
	UFUNCTION(BlueprintCallable, Category = "Twin")
	int32 Verify();

	// 차량 기록(VIN, 주차 칸, 사건 이력)을 CSV 세 개로 내보낸다. 폴더를 비우면 Saved/VehicleLog.
	UFUNCTION(BlueprintCallable, Category = "Twin|Vehicles")
	bool ExportVehicleLog(const FString& Folder);

	// 주차·선적 시뮬레이션이 결과를 적을 때 부른다. VIN 이나 칸 번호가 없거나, 칸이 차 있으면 false.
	UFUNCTION(BlueprintCallable, Category = "Twin|Vehicles")
	bool ParkVehicle(const FString& Vin, const FString& SlotId);

	UFUNCTION(BlueprintCallable, Category = "Twin|Vehicles")
	bool UnparkVehicle(const FString& Vin);

	UFUNCTION(BlueprintCallable, Category = "Twin|Vehicles")
	bool LoadVehicle(const FString& Vin, const FString& Ship);

	const Twin::FVehicleLog& GetVehicleLog() const { return VehicleLog; }
	const Twin::FYardFlow& GetYardFlow() const { return Flow; }
	const Twin::JValue& GetLayout() const { return Scene.Layout(); }
	const Twin::FYardFrame& GetYardFrame() const { return YardFrame; }    // 칸이 정해졌고 아직 서지 않은 차 (Targets) 등
	// 순번으로 찾은 차량 기록. 없으면 nullptr
	const Twin::FVehicleRecord* GetRecord(int64 Sequence) const { return RecordOf(Sequence); }

	// 시뮬레이션 모드. 켜면 Content/Data/sim/production_plan.csv 를 읽어 그 차례대로 차를 내보내고,
	// 같은 폴더에 parking_assignment.csv 가 있으면 그 배치대로 세운다 (없으면 기본 규칙). 켜고 끌 때 야적장과 기록을 비운다.
	UFUNCTION(BlueprintCallable, Category = "Twin|Simulation")
	bool SetSimulation(bool bOn);

	UFUNCTION(BlueprintPure, Category = "Twin|Simulation")
	bool IsSimulation() const { return bSimMode; }

	// 디지털 보기: 모든 물체를 어두운 바탕 위의 파란 선으로 보여 주고 작업자는 숨긴다.
	// 켜고 끌 때 화면이 왼쪽에서 오른쪽으로 쓸리듯 바뀐다. bInstant 면 바로 바뀐다.
	UFUNCTION(BlueprintCallable, Category = "Twin|View")
	void SetDigitalView(bool bOn, bool bInstant = false);

	UFUNCTION(BlueprintPure, Category = "Twin|View")
	bool IsDigitalView() const;

	// 바뀌는 중이면 true. 그동안은 SetDigitalView 를 받지 않는다
	UFUNCTION(BlueprintPure, Category = "Twin|View")
	bool IsDigitalChanging() const;

	FTwinDigitalView* GetDigitalView() const { return Digital.Get(); }

	// 생산 속도: 차 한 대가 라인을 나오는 간격 (초). 60 에서 240 사이로 맞춘다. 라인 위의 모습은 그대로 두고 빠르기만 바뀐다.
	// 도로와 야적장의 일정은 간격에 맞춰 짠 것이라 바꾸면 새로 시작한다. 60 초보다 짧으면 운전 작업자와 로봇이 모자란다.
	UFUNCTION(BlueprintCallable, Category = "Twin|Simulation")
	void SetProductionTakt(double Seconds);

	// 정해 둔 간격 (240, 180, 120, 90, 75, 60 초) 을 한 칸씩 옮긴다. Step 이 양수면 빠르게.
	UFUNCTION(BlueprintCallable, Category = "Twin|Simulation")
	void StepProductionTakt(int32 Step);

	UFUNCTION(BlueprintPure, Category = "Twin|Simulation")
	FString GetSimulationStatus() const;

	// 선적. 지금 야적장에 서 있는 차를 수출 지역 순서대로 운반선에 싣기 시작한다. 받아들인 대수를 돌려준다.
	// 생산계획서에 배가 적힌 차는 그 배에, 아니면 기본 배에 싣는다. 칸이 거의 다 차면 스스로 시작한다.
	UFUNCTION(BlueprintCallable, Category = "Twin|Simulation")
	int32 StartShipLoading();

	UFUNCTION(BlueprintPure, Category = "Twin|Simulation")
	bool IsShipLoading() const { return Flow.IsLoading(SimTime); }

	// 운반선의 층마다 Keep 자리만 남기고 이미 실려 있는 것으로 채운다. 선적을 시작하기 전에 부른다.
	// 주갑판이 다 차야 다른 층에 싣기 때문에, 위아래 층에 싣는 모습을 바로 보려면 이것으로 채워 둔다.
	UFUNCTION(BlueprintCallable, Category = "Twin|Simulation")
	void FillShipDecks(int32 Keep);

	// 야적장 물류가 서로, 또 고정물과 겹치지 않는지 지금부터 Seconds 초 동안을 훑어 본다. 겹친 횟수를 돌려준다.
	// Back 이 양수면 그만큼 지난 때부터 본다.
	UFUNCTION(BlueprintCallable, Category = "Twin|Simulation")
	int32 CheckYard(double Seconds, double Back = 0.0);

	// 카메라 가까이에 있는 차들의 VIN 과 수출 지역
	void CollectLabels(const FVector& Eye, float Range, int32 MaxCount, TArray<FTwinLabel>& Out) const;

	// 화면에서 누른 차를 찾는다. 시선(언리얼 좌표, cm)이 MaxDistance 안에서 가장 먼저 만나는 VIN 이 있는 차의 순번.
	bool PickVehicle(const FVector& Origin, const FVector& Direction, double MaxDistance, int64& OutSequence) const;

	// 그 차가 지금 있는 곳 (차체 가운데, cm) 과 향한 쪽 (언리얼 요, 도). 라인, 도로, 야적장, 배 어디에 있든 찾는다.
	bool VehiclePose(int64 Sequence, FVector& OutCenter, double& OutYaw) const;

	// VIN 으로 차를 찾는다. Vin 이 비어 있으면 Where 에 있는 아무 차: 1 라인, 2 도로와 야적장을 움직이는 차, 3 세워 둔 차, 0 어디든.
	bool FindVehicle(const FString& Vin, int32 Where, int64& OutSequence) const;

	// 화면에 적을 차량 정보 (VIN, 차종, 색, 수출 지역, 상태, 주차 칸, 배, 시각)
	FString DescribeVehicle(int64 Sequence) const;

	// 운영 이벤트 (대시보드에서 적용한 대응안). From 시각부터 적용하고(지금보다 이르면 지금), 처음으로 돌아가면(Restart) 모두 사라진다
	void CloseSlots(const TArray<int32>& Slots, double From, double Until);  // 사용 불가 칸. 새로 세우지도 꺼내지도 못한다. Until 이 음수면 끝까지
	void SetAmrDown(const TArray<int32>& Pairs, double From, double Until); // 고장 난 로봇 조. 인계 구역마다 한 조는 남긴다
	bool DelaySource(int32 Source, int32 Count, double DelayS, double From); // From 뒤 그 공장에서 나오는 첫 Count 대가 DelayS 초 늦게 나온다. EV 공장(0)은 안 된다
	bool HasSourceDelay(int32 Source) const;               // 그 공장에 아직 끝나지 않았거나 예약한 출고 지연이 있다
	bool IsDelayed(int64 Sequence) const;                  // 출고 지연으로 늦게 나온 차
	int32 QueueRelocations(const std::vector<Twin::FYardRelocation>& List);
	// 로봇 배분 (대응안). 그 인계 구역(B, C)에서 선적하는 동안 주차를 맡는 조 수(음수면 기본 규칙)와 재배치 전용 조 수. 모르는 구역이면 false
	bool SetRobotSplit(const FString& Hub, int32 Park, int32 Reloc);
	void HoldSlots(const TArray<int32>& Slots);            // 곧 사용 불가가 될 칸에 새 차를 세우지 않는다 (대응안을 적용했을 때)
	void ClearRobotSplit();                                // 기본 규칙으로 (측정이 끝났을 때)
	// 아직 공장을 나오지 않은 차가 설 칸 (VIN → 칸 번호). 받아들인 수를 돌려준다
	int32 AddSlotOverrides(const TMap<FString, int32>& ByVin);
	int32 GetOverrideMisses() const { return OverrideMisses; }      // 정해 준 칸에 세울 수 없어 기본 규칙으로 넘긴 차
	int32 GetOverridesPending() const { return Overrides.Num(); }   // 아직 공장을 나오지 않아 쓰지 않은 칸 배정
	// 시각을 옮긴 뒤 다음 프레임을 기다리지 않고 기록과 YardFrame 을 맞춘다. 안 맞추면 옮긴 직후의 요청에 오는 차의 칸이 빠진다
	void SyncLog()
	{
		if (bReady)
		{
			UpdateVehicleLog();
			if (Flow.IsReady())
			{
				Flow.Evaluate(SimTime, YardFrame);
			}
		}
	}
	int32 GetRecordingStamp() const { return RecordingStamp; }      // 기록을 새로 시작할 때마다 바뀐다
	// 운항 계획대로 선적: 배마다 출항 LoadLeadHours 시간 전부터 그 배에 실을 차를 싣는다.
	// Ship 은 운항 계획의 번호. 선적 줄에 넣은 대수, 그 가운데 실린 대수, 마지막으로 실린 시각
	void ShipProgress(int32 Ship, int32& Queued, int32& Loaded, double& LastLoaded) const;
	// 그 배의 선적을 시작하는 시각. 운항 계획의 load_start_s, 없으면 출항 LoadLeadHours 시간 전
	double ShipLoadStart(int32 Ship) const;

	// 시작 상태 파일 (docs/dashboard/api.md 의 yard 모양: slots, vehicles). 기록을 새로 시작할 때마다 그 칸에 차를 세워 두고 시작한다.
	// 비어 있으면 DefaultGame.ini 의 [/Script/Titanic.TwinDashboardSettings] StartState 를 쓴다. "off" 면 쓰지 않는다
	void SetStartState(const FString& Path);
	FString GetStartStatePath() const;                     // 지금 쓰는 파일의 전체 경로. 없으면 빈 문자열
	int32 GetPreloaded() const { return Preloaded; }        // 시작 상태로 세워 둔 차
	// 그 기록 번호의 차가 생산계획서의 몇 번째 줄인지 (seq) 와 그 줄. 모르면 MIN_int64, nullptr (시작 상태 파일의 차는 파일의 seq)
	int64 GetPlanSeq(int32 Vehicle) const { return PlanSeqOfVehicle.IsValidIndex(Vehicle) ? PlanSeqOfVehicle[Vehicle] : MIN_int64; }
	const Twin::FPlanRow* GetPlanRow(int32 Vehicle) const;
	// 공장 출고 계획 시각 (계획서의 plan_off_s, 시작 상태 파일의 plan_off_s). 모르면 false
	bool GetPlanOff(int32 Vehicle, double& Out) const;
	// 사용 불가인 칸이 풀리는 시각. 끝까지 막혀 있거나 막히지 않았으면 음수
	double ClosedUntil(int32 Slot) const;
	// 아직 공장을 나오지 않은 첫 차의 계획서 seq. 계획서가 없으면 -1
	int64 GetNextPlanSeq() const;
	// 출고 지연으로 늦춰졌고 아직 공장에서 나오지 않은 차. 계획서의 seq 와 늦춰진 출고 시각, seq 순서. 예약한 지연도 넣는다
	TArray<TPair<int64, double>> GetDelayedPlan() const;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Twin|Simulation", meta = (ClampMin = "0.0"))
	double LoadLeadHours = 8.0;

	// 선적 마감: 출항 이 시간 전까지 야적장에 선 그 배의 차를 싣는다
	double LoadCutoffHours = 2.0;

	// 실시간 모드로 시작할 때 이미 야적장으로 나가 있던 것으로 치는 차의 수
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Twin|Vehicles", meta = (ClampMin = "0"))
	int32 WarmStartCars = 150;

	// 차량 위에 VIN 과 수출 지역을 띄운다
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Twin|Vehicles")
	bool bShowLabels = true;

	// 시작 시각 (초). 라인은 택트 주기로 반복되므로 0 부터 정상 가동 상태다.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Twin")
	double StartTime = 0.0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Twin", meta = (ClampMin = "0.0", ClampMax = "120.0"))
	float TimeScale = 1.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Twin")
	bool bPaused = false;

	// 화면 왼쪽 위에 시각과 상태를 적는다
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Twin")
	bool bShowStatus = false;

private:
	struct FSlotView
	{
		TWeakObjectPtr<UStaticMeshComponent> Component;
		Twin::FMat4 Local = Twin::FMat4::Identity();
		double ScaleZ = 1.0;
		bool bVisible = true;
		bool bPlaced = false;
		int32 CarPart = INDEX_NONE;                        // 차량 밖에 있는 차체 부품이면, 차량 묶음 안에서 같은 부품의 순번
		bool bPainted = false;
	};

	void SpawnUnits();
	void Apply(bool bExact = true);                        // bExact 가 아니면 화면에서 안 보일 만큼의 이동은 건너뛴다
	int32 VerifyFrame(double Time, bool bStatics, int32& Checked, int32& Traced);
	UStaticMesh* FindMesh(const FString& MeshName);
	void PaintLikeCar(int32 Slot);                         // 이 부품을 받을 차량의 색으로 칠한다
	void StartVehicleLog();
	void BeginRecording(int32 Warm);                       // 기록과 야적장을 비우고 지금 라인 위의 차부터 다시 적는다
	bool UpdateVehicleLog(double Deadline = 0.0);          // 지금 시각까지 라인에 들어오고 나간 차, 야적장에서 일어난 일을 기록한다. Deadline 이 있으면 그 실제 시각에 끊고 false
	void DispatchToYard(int32 Vehicle, int64 Sequence, int32 Source, int64 Nth, double TOff);
	// 차 한 대를 기록에 올린다. Nth 는 그 공장에서 몇 번째 차인지 (0부터). 기록 번호를 돌려준다
	struct FPreset
	{
		std::string Vin, Region, Ship;
		int64 Seq = MIN_int64;                             // 파일에 적힌 seq (계획서에 없어도 그대로 둔다)
		TOptional<double> OffS;                            // 파일에 적힌 plan_off_s (0 보다 이를 수 있다)
	};
	int32 ProduceCar(int32 Source, int64 Sequence, int64 Nth, double T, double X, double Y, const FPreset* Preset = nullptr);
	void PreloadYard();                                    // 시작 상태 파일의 차를 칸에 세운다 (BeginRecording 이 부른다)
	double SourceTime(int32 Source, int64 Nth) const;      // 나머지 공장의 Nth 번째 차가 출구에 나오는 시각
	int32 VehicleIndex(int64 Sequence) const;              // 순번으로 기록 번호를 찾는다. 없으면 -1
	void ShipOut(double T);                                // 선적 도로가 없는 자료일 때만: 칸이 다 차면 세워 둔 차를 배에 실은 것으로 치고 비운다
	int32 StartLoadingAt(double T);
	bool PumpLoading(double T);                            // T 까지의 선적 일정을 짠다. 새로 생긴 일이 있으면 true
	void AddYardEvents(const std::vector<Twin::FYardEvent>& Added);
	void UpdateYard();
	void RefreshCarColors();                               // 라인을 새로 도는 차량 묶음을 그 차의 색으로 칠한다
	double LineTime() const { return SimTime * Scene.Rate(); }
	bool CarTimes(int64 Sequence, double& In, double& Off) const;      // 실제 시각 (초)
	const Twin::FVehicleRecord* RecordOf(int64 Sequence) const;
	// VIN 이 있는 차를 모두 돈다 (공장 좌표 m, 도). Visit 가 false 를 돌려주면 멈춘다.
	void EachVehicle(TFunctionRef<bool(int64, double, double, double, double)> Visit) const;
	FLinearColor ColorOf(int64 Sequence) const;
	int32 KindOf(int64 Sequence) const;                    // 야적장에서 그릴 차종 번호 (FTwinYardView::KindOfModel)
	void LoadCarModels();                                  // car_models.json: 차종별 모델과 대표 색
	void LoadSailingPlan();                                // sim/sailing_plan.csv

	UPROPERTY(Transient)
	TArray<TObjectPtr<ATwinUnit>> Units;                   // 묶음 번호 순서, 고정물 자리는 비어 있다

	UPROPERTY(Transient)
	TMap<FString, TObjectPtr<UStaticMesh>> Meshes;

	Twin::FScene Scene;
	Twin::FFrame Frame;
	Twin::FVehicleLog VehicleLog;
	int64 SeqBase = 0, SeqIn = 0, SeqOff = 0;              // EV 공장: 기록의 첫 차 순번, 다음에 들어올 순번, 다음에 나갈 순번
	TMap<int64, int32> VehicleOf;                          // 순번으로 찾는 기록 번호
	TArray<int64> SeqOfVehicle;                            // 기록 번호 순서의 순번
	TArray<int64> PlanSeqOfVehicle;                        // 기록 번호 순서의 계획서 seq (MIN_int64 면 모름)
	TArray<int64> SourceFirst;                             // 공장마다 시작 상태 뒤로 처음 나올 차 (계획서의 그 공장 안 번호)
	FString StartStateOverride;
	TMap<int32, double> PresetOff;                         // 시작 상태로 세운 차의 plan_off_s
	int32 Preloaded = 0;
	TArray<int64> SourceNext;                              // 공장마다 다음에 나올 차 (0 번 EV 공장 자리는 쓰지 않는다)
	double SourceStart = 0.0;                              // 나머지 공장이 차를 내기 시작한 시각
	Twin::FYardFlow Flow;
	Twin::FYardFrame YardFrame;
	Twin::FProductionPlan Plan;
	Twin::FSlotAssignment Assignment;
	TSharedPtr<FTwinYardView> YardView;
	Twin::JValue CarModels;
	struct FModelColor
	{
		FString Hex, Name;
	};
	TMap<FString, TArray<FModelColor>> ModelColors;        // 차종 이름으로 찾는 대표 색. 없는 차종은 GV90 의 색을 돌려 쓴다
	mutable TMap<int64, int32> KindCache;                  // 순번으로 찾아 둔 차종 번호
	TSharedPtr<FTwinDigitalView> Digital;
	TArray<Twin::FYardEvent> YardEvents;                   // 시각 순서. YardHead 앞은 이미 기록했다
	int32 YardHead = 0;
	TArray<int64> CarSeq;                                  // 차량 묶음마다 지금 몇 번째 차인지
	int64 PlanBase = 0;                                    // 생산계획서 첫 줄에 해당하는 순번
	int32 ShipTurn = 0;
	bool bSimMode = false;
	TArray<FSlotView> Views;                               // 슬롯 번호 순서
	TArray<Twin::FMat4> Roots;
	TArray<int32> Cars;                                    // 차량 묶음 번호
	double SimTime = 0.0;
	double EvaluateMs = 0.0, ApplyMs = 0.0;
	uint32 ApplyCount = 0;
	bool bReady = false;
	Twin::FSailingPlan Sailing;

	// 운영 이벤트
	struct FOps
	{
		double T = 0.0;
		int32 Kind = 0;                                    // 0 사용 불가를 푼다, 1 운항 계획의 배를 싣는다, 2 사용 불가, 3 AMR 고장, 4 출고 지연
		int32 Ship = INDEX_NONE;                           // 4 는 공장 번호
		TArray<int32> Slots;                               // 3 은 로봇 조
		double Until = -1.0;                               // 2, 3 이 끝나는 시각
		int32 Count = 0;                                   // 4
		double DelayS = 0.0;                               // 4
	};
	struct FSourceDelay
	{
		int64 From = 0, To = 0, Next = 0;                  // 늦게 나오는 차의 Nth 범위와 그 가운데 다음에 나올 차
		double DelayS = 0.0;
	};
	// 정해 준 칸이 있으면 그 칸, 없으면 원래 배치 (FSlotAssignment)
	struct FOverridePlanner : Twin::IParkingPlanner
	{
		ATwinFactory* Owner = nullptr;
		Twin::IParkingPlanner* Inner = nullptr;
		virtual int ChooseSlot(const Twin::FParkingRequest& Request, const Twin::FYardFlow& Yard) override;
	};
	void AddOps(const FOps& Op);
	// 운영 일을 적용하는 시각. 예약한 일을 돌리는 중(RunOps)이면 그 일의 시각, 아니면 지금
	double OpsTime() const { return OpsNow >= 0.0 ? OpsNow : SimTime; }
	void SyncForOps() { if (OpsNow < 0.0) { UpdateVehicleLog(); } }   // 바로 적용할 때만 기록을 지금까지 맞춘다. 예약한 일은 기록을 쌓는 중에 돈다
	double OpsNow = -1.0;
	bool RunOps(double T);                                 // T 까지 할 운영 일. 한 일이 있으면 true
	bool PumpRelocations(double T);
	void ScheduleShips();
	int32 StartLoadingShip(int32 Ship, double T);
	bool NextSourceCar(int32 Source, int64& OutNth, double& OutT) const;
	TArray<FOps> Ops;                                      // 시각 순서
	TArray<FSourceDelay> SourceDelays;                     // 공장마다
	TMap<FString, int32> Overrides;
	FOverridePlanner OverridePlanner;
	int32 OverrideMisses = 0, RecordingStamp = 0;
	TArray<TSet<int64>> ShipCars;                          // 운항 계획의 배마다 선적 줄에 넣은 차

	// 상태 저장
	struct FSaved;
	TArray<TSharedPtr<FSaved>> Saves;                      // 시각 순서
	void KeepState(double T);                              // 지금 상태를 T 의 저장본으로
	void Touch() { bDirty |= OpsNow < 0.0 && !bFromDashboard; }  // 되감을 때 다시 하지 않을 일을 했다
	int32 SaveTag = 0;
	double NextSave = 0.0, LogTime = 0.0;
	bool bDirty = false, bFromDashboard = false, bHeld = false;
};
