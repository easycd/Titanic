// 운영 화면(대시보드)에 필요한 계산. 운항 계획을 읽는다.
// 엔진 없이도 컴파일된다.
#pragma once

#include "TwinPlan.h"

#include <string>
#include <utility>
#include <vector>

namespace Twin
{
// 선박 한 척의 운항 계획
struct FSailing
{
	std::string Ship;
	double Departure = 0.0;                                // 출항 예정 시각 (초)
	double LoadStart = -1.0;                               // 선적을 시작하는 시각. 음수면 정하지 않았다
	int Capacity = 0;                                      // 적재 대수
};

// 운항 계획 (Content/Data/sim/sailing_plan.csv). 제목: ship, departure_s, load_start_s, capacity
class TWIN_API FSailingPlan
{
public:
	bool Parse(const std::string& Csv, std::string& Error);
	void Clear() { List.clear(); }
	bool IsEmpty() const { return List.empty(); }
	const std::vector<FSailing>& Ships() const { return List; }
	int Find(const std::string& Ship) const;               // 없으면 -1
	int Next(double T) const;                              // T 뒤에 가장 먼저 출항하는 배. 없으면 -1
	double End() const;                                    // 마지막 출항 시각

private:
	std::vector<FSailing> List;                            // 출항 순서
};

// 로봇 조의 배터리. 실제 장비 자료가 없어서 가정한 모형이다 (docs/dashboard/backend.md).
// 일하는 동안 시간당 Drain 만큼 줄고, 대기 자리에서 쉬는 동안 Low 아래로 내려갔으면 High 까지 시간당 Charge 만큼 찬다.
struct FBatteryModel
{
	double Drain = 10.0, Charge = 40.0;                    // %/시간
	double Low = 80.0, High = 95.0;
	double Floor = 5.0;
};

struct FBattery
{
	double Level = 0.0;                                    // %
	bool bCharging = false;
	double ToFull = 0.0;                                   // 충전 중이면 High 까지 남은 초
};

// Busy 는 일한 시간대 [시작, 끝] (시각 순서). T0 에 Seed 로 정한 값 (60~99%) 에서 시작한다
TWIN_API FBattery BatteryAt(const std::vector<std::pair<double, double>>& Busy, double T0, double T, int Seed, const FBatteryModel& Model = FBatteryModel());

// 시각 (초) 을 "D+1 14:32:10" 처럼 쓴다. 날은 86400 초마다 넘어간다
TWIN_API std::string FormatClock(double T, bool bSeconds = true);
// 하루 안 시각 "14:32"
TWIN_API std::string FormatTimeOfDay(double T);
// 걸리는 시간 "5시간 28분", "48분", "0"
TWIN_API std::string FormatDuration(double Seconds);
}
