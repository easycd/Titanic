#pragma once

#include "CoreMinimal.h"
#include "Engine/EngineBaseTypes.h"
#include "UObject/StrongObjectPtr.h"

class AActor;
class APostProcessVolume;
class UMaterialInstanceDynamic;
class UMaterialInterface;
class UPrimitiveComponent;
class UWorld;
namespace Twin
{
class FVehicleLog;
class FYardFlow;
}

// 디지털 보기: 물체를 어두운 바탕 위의 파란 선으로 보여 준다. 작업자는 숨긴다.
// 켜고 끌 때 화면 왼쪽에서 오른쪽으로 (끌 때는 반대로) 쓸고 지나가며 바뀐다.
// 선은 후처리가 화면의 깊이와 면 방향이 꺾이는 곳에만 긋는다 (윤곽과 모서리). 원래 재질은 건드리지 않는다.
// 공장 밖은 배경(지형, 물, 시가지, 나무, 다른 도로와 차)을 모두 지우고 정사각형 격자 바닥을 깐다.
// 그 위에 공장, 완성차 도로(가장자리와 중앙선), EV 공장에 배정된 주차 칸과 차량, 운반선만 남긴다.
// 배경과 작업자도 경계선이 지나가는 자리에서 사라지고 나타난다 (바뀌는 동안만 경계면에서 잘리는 재질을 입힌다).
class FTwinDigitalView
{
public:
	~FTwinDigitalView();

	// 칸의 폭과 길이는 m (layout.json 의 yard.slot)
	bool Init(UWorld* World, const Twin::FVehicleLog& Log, const Twin::FYardFlow& Flow, double SlotWidth, double SlotPitch);
	void Destroy();

	void Set(bool bOn, bool bInstant = false);
	bool IsOn() const { return bTarget; }
	float GetProgress() const { return Progress; }

	// 실제 시간으로 부른다 (일시정지나 배속과 무관하게 바뀐다)
	void Tick(float DeltaSeconds);

	// 바뀌는 데 걸리는 시간 (초)
	static constexpr float DefaultDuration = 1.07f;
	float Duration = DefaultDuration;

private:
	void Apply();
	void BuildLines(const Twin::FVehicleLog& Log, const Twin::FYardFlow& Flow, double SlotWidth, double SlotPitch);     // 완성차 도로와 배정된 주차 칸의 선
	void Gather();                                         // 배경과 작업자의 컴포넌트, 원래 재질과 잘리는 재질을 한 번 모아 둔다
	void Clip(bool bOn);                                   // 배경과 작업자의 재질을 경계선에서 잘리는 판으로 바꾼다
	void Aim(float Wipe);                                  // 그 재질에 지금의 경계면을 알린다
	void AfterTick(UWorld* Ticked, ELevelTick Type, float DeltaSeconds);  // 카메라가 움직인 뒤에 경계면을 다시 맞춘다
	UMaterialInterface* ClipFor(UMaterialInterface* Original);
	void HideScenery(bool bHide);
	void ShowWorkers(bool bShow);

	TWeakObjectPtr<UWorld> World;
	TStrongObjectPtr<UMaterialInstanceDynamic> Line, Screen;
	TWeakObjectPtr<APostProcessVolume> Volume;
	TWeakObjectPtr<AActor> Road;
	struct FSwapped
	{
		TWeakObjectPtr<UPrimitiveComponent> Component;
		TArray<TStrongObjectPtr<UMaterialInterface>> Originals, Clips;      // Clips 가 비어 있는 칸은 바꾸지 않는다
	};
	TArray<FSwapped> Swapped;
	TStrongObjectPtr<UMaterialInterface> ClipBase[3];      // 합친 도장면, 단색, 유리
	TMap<UMaterialInterface*, TStrongObjectPtr<UMaterialInstanceDynamic>> ClipOf;
	bool bTarget = false, bWorkersHidden = false, bClipped = false, bSceneryHidden = false, bGathered = false;
	float Progress = 0.0f, LastWipe = 0.0f;
	FDelegateHandle PostTick;
};
