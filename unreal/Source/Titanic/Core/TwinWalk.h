// 작업자 대피 경로. 바닥을 격자로 나눠 비상구까지의 거리를 구하고 작업자마다 길을 뽑는다.
#pragma once

#include "TwinScene.h"

#include <string>
#include <vector>

namespace Twin
{
struct TWIN_API FWalkGrid
{
	double X0 = 0.0, Y0 = 0.0, Cell = 0.25;
	int NX = 0, NY = 0;
	std::vector<unsigned char> Blocked;
	std::vector<float> Dist;                               // 비상구까지 걷는 거리 (m), 못 가면 음수

	int Index(int IX, int IY) const { return IY * NX + IX; }
	bool Inside(int IX, int IY) const { return IX >= 0 && IY >= 0 && IX < NX && IY < NY; }
	double CenterX(int IX) const { return X0 + (IX + 0.5) * Cell; }
	double CenterY(int IY) const { return Y0 + (IY + 0.5) * Cell; }
	bool Clear(double AX, double AY, double BX, double BY) const;     // 두 점 사이가 뚫려 있는지
};

struct FRoute
{
	std::vector<double> Points;                            // x, y 반복
	std::vector<double> Along;                             // 점까지의 누적 거리
	double Delay = 0.0;                                    // 경보를 듣고 움직이기까지 걸리는 시간 (s)
	double Speed = 2.0;                                    // m/s
	double EndYaw = 0.0;
	double Snap = 0.0;                                     // 출발점에서 걸을 수 있는 칸까지의 거리 (m)
	int Exit = -1;
	FWorkerPose Start;

	double Length() const { return Along.empty() ? 0.0 : Along.back(); }
	double ArrivalTime() const { return Delay + Length() / Speed; }
};

class TWIN_API FEvacuation : public IWorkerOverride
{
public:
	// Frame 은 경보가 울린 순간의 장면, T 는 그 시각. 설비는 그 자리에 멈춘다고 본다.
	void Plan(const FScene& Scene, const FFrame& Frame, double T);
	void SetElapsed(double Seconds) { Elapsed = Seconds; }

	bool WorkerPose(int Worker, FWorkerPose& Out) const override;

	bool IsActive() const { return !Routes.empty(); }
	void Clear() { Routes.clear(); }
	const std::vector<FRoute>& GetRoutes() const { return Routes; }
	const FWalkGrid& GetGrid() const { return Grid; }
	int NumStranded() const { return Stranded; }           // 비상구까지 길이 없는 작업자 수
	double LastArrival() const;
	int NumArrived() const;

private:
	FWalkGrid Grid;
	std::vector<FRoute> Routes;
	double Elapsed = 0.0;
	int Stranded = 0;
};
}
