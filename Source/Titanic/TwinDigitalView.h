#pragma once

#include "CoreMinimal.h"
#include "UObject/StrongObjectPtr.h"

class APostProcessVolume;
class UMaterialInstanceDynamic;
class UMeshComponent;
class UWorld;

// 디지털 보기: 모든 물체를 어두운 바탕 위의 파란 선으로 보여 준다. 작업자는 숨긴다.
// 켜고 끌 때 화면 왼쪽에서 오른쪽으로 (끌 때는 반대로) 쓸고 지나가며 바뀐다.
// 원래 재질은 건드리지 않는다: 메시마다 선 재질을 덧그리고, 원래 화면은 후처리가 가라앉힌다.
class FTwinDigitalView
{
public:
	bool Init(UWorld* World);
	void Destroy();

	void Set(bool bOn, bool bInstant = false);
	bool IsOn() const { return bTarget; }
	float GetProgress() const { return Progress; }

	// 실제 시간으로 부른다 (일시정지나 배속과 무관하게 바뀐다)
	void Tick(float DeltaSeconds);

	// 바뀌는 데 걸리는 시간 (초)
	float Duration = 1.6f;

private:
	void Apply();
	void Cover();                                          // 아직 선이 없는 메시에 선 재질을 덧씌운다
	void Uncover();
	void ShowWorkers(bool bShow);

	TWeakObjectPtr<UWorld> World;
	TStrongObjectPtr<UMaterialInstanceDynamic> Wire, Screen;
	TWeakObjectPtr<APostProcessVolume> Volume;
	TArray<TWeakObjectPtr<UMeshComponent>> Covered;
	bool bTarget = false, bWorkersHidden = false;
	float Progress = 0.0f, SinceCover = 0.0f;
};
