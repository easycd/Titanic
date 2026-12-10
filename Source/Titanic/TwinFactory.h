#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "TwinVehicleLog.h"
#include "TwinWalk.h"
#include "TwinFactory.generated.h"

class ATwinUnit;
class UStaticMesh;
class UStaticMeshComponent;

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

	// 라인을 그 자리에 세우고 작업자를 가까운 비상구로 보낸다
	UFUNCTION(BlueprintCallable, Category = "Twin")
	void StartEvacuation();

	// 작업자를 제자리로 돌려보내고 라인을 다시 돌린다
	UFUNCTION(BlueprintCallable, Category = "Twin")
	void EndEvacuation();

	UFUNCTION(BlueprintPure, Category = "Twin")
	bool IsEvacuating() const { return Evacuation.IsActive(); }

	UFUNCTION(BlueprintPure, Category = "Twin")
	double GetSimTime() const { return SimTime; }

	UFUNCTION(BlueprintCallable, Category = "Twin")
	void SetSimTime(double Seconds);

	UFUNCTION(BlueprintPure, Category = "Twin")
	int32 GetNumWorkers() const { return Scene.NumWorkers(); }

	// 직전 프레임에 위치 계산과 컴포넌트 이동에 쓴 시간 (ms)
	double GetEvaluateMs() const { return EvaluateMs; }
	double GetApplyMs() const { return ApplyMs; }

	// 집결지에 도착한 작업자 수
	UFUNCTION(BlueprintPure, Category = "Twin")
	int32 GetNumEvacuated() const { return Evacuation.NumArrived(); }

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

	// 라인을 나온 차를 이송 시간 뒤에 빈 칸에 차례로 세운다.
	// 주차 전략을 붙이기 전까지 기록이 끝까지 흐르는지 확인하는 임시 방식이라 기본은 꺼 둔다.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Twin|Vehicles")
	bool bAutoPark = false;

	// 임시 자동 주차에서 구내 도로를 달리는 속도 (km/h)
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Twin|Vehicles", meta = (ClampMin = "1.0"))
	float TransitSpeedKmh = 30.0f;

	// 시작 시각 (초). 라인은 택트 주기로 반복되므로 0 부터 정상 가동 상태다.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Twin")
	double StartTime = 0.0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Twin", meta = (ClampMin = "0.0", ClampMax = "120.0"))
	float TimeScale = 1.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Twin")
	bool bPaused = false;

	// 화면 왼쪽 위에 시각과 상태를 적는다
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Twin")
	bool bShowStatus = true;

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
	void UpdateVehicleLog();                               // 지금 시각까지 라인에 들어오고 나간 차를 기록한다

	UPROPERTY(Transient)
	TArray<TObjectPtr<ATwinUnit>> Units;                   // 묶음 번호 순서, 고정물 자리는 비어 있다

	UPROPERTY(Transient)
	TMap<FString, TObjectPtr<UStaticMesh>> Meshes;

	Twin::FScene Scene;
	Twin::FFrame Frame;
	Twin::FEvacuation Evacuation;
	Twin::FVehicleLog VehicleLog;
	int64 SeqBase = 0, SeqIn = 0, SeqOff = 0;              // 기록의 첫 차 순번, 다음에 들어올 순번, 다음에 나갈 순번
	TArray<TPair<double, int32>> Arriving;                 // 임시 자동 주차: 야적장 도착 시각과 차량 번호
	int32 ArrivingHead = 0;
	bool bYardFull = false;
	TArray<FSlotView> Views;                               // 슬롯 번호 순서
	TArray<Twin::FMat4> Roots;
	TArray<int32> Cars;                                    // 차량 묶음 번호
	double SimTime = 0.0;
	double EvacuationTime = 0.0;
	double EvaluateMs = 0.0, ApplyMs = 0.0;
	bool bReady = false;
};
