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

struct FDashSnapshot
{
	bool bReady = false;
	double T = 0.0;
	bool bPaused = false;
	float TimeScale = 1.0f;
	bool bDigital = false;
	int32 Place = INDEX_NONE;                              // 카메라가 마지막으로 간 곳 (ETwinPlace)

	int32 Slots = 0, Parked = 0;                           // 야적장 주차면, 차가 선 면

	// 다음 출항
	FString NextShip;
	double NextDeparture = -1.0;

	// 타임라인
	double TimelineStart = 0.0, TimelineEnd = 1.0;
	TArray<FDashMarker> Markers;
};

class FDashModel
{
public:
	// 지난번에 읽은 뒤로 Interval 초가 지났거나 bForce 면 다시 읽는다
	void Refresh(UWorld* World, double RealTime, bool bForce = false);
	const FDashSnapshot& Get() const { return Snap; }

	static constexpr double Interval = 0.25;

private:
	void Read(const ATwinFactory& Factory, const ATwinPawn* Pawn);

	FDashSnapshot Snap;
	double LastRead = -1.0;
};
