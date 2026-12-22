// 시뮬레이션 모드의 입력. 생산계획서(차가 라인을 나오는 차례)와, 바깥에서 계산한 주차 배치 결과를 CSV 로 읽는다.
// 어느 칸이 좋은지 계산하는 일은 여기서 하지 않는다. 계산한 쪽이 준 결과를 IParkingPlanner 로 넘겨 주기만 한다.
// 엔진 없이도 컴파일된다.
#pragma once

#include "TwinYard.h"

#include <string>
#include <unordered_map>
#include <vector>

namespace Twin
{
// 쉼표로 나눈 표. 첫 줄은 제목이고, 큰따옴표로 감싼 칸과 UTF-8 BOM 을 받아 준다.
struct TWIN_API FCsvTable
{
	std::vector<std::string> Header;                       // 소문자로 바꾼 제목
	std::vector<std::vector<std::string>> Rows;

	bool Parse(const std::string& Text);
	int Column(const char* Name) const;                    // 없으면 -1
	const std::string& Cell(size_t Row, int Column) const;
};

struct FPlanRow
{
	long long Seq = 0;                                     // 계획서의 seq. 비어 있으면 줄 순서 (1부터)
	std::string Vin;                                       // 비어 있으면 순번으로 만든다
	std::string Factory;                                   // 만드는 공장 (EV, F1~F5). 비어 있으면 EV
	std::string Model, Color, Region, Ship;
	long long Nth = 0;                                     // 그 공장 안에서 몇 번째 차인가 (0부터)
	double OffS = -1.0;                                    // plan_off_s: 공장을 나올 예정 시각 (초, t=0 부터). 없으면 음수
};

// 생산계획서. 공장 여섯 곳의 차를 한 표에 적고, 같은 공장의 줄 순서가 그 공장을 나오는 차례다.
// 제목: seq, factory, vin, model, color, region, ship, plan_off_s (region 만 꼭 있어야 한다. 값은 미국·유럽·중동 또는 US·EU·ME)
// plan_off_s 가 있으면 EV 를 뺀 공장의 차는 그 시각에 나온다. 같은 공장 안에서 앞 차보다 이르면 앞 차 시각으로 맞춘다
class TWIN_API FProductionPlan
{
public:
	bool Parse(const std::string& Csv, std::string& Error);
	void Clear() { RowList.clear(); ByFactory.clear(); BySeq.clear(); }
	size_t Size() const { return RowList.size(); }
	size_t Size(const std::string& Factory) const;
	const FPlanRow* Row(const std::string& Factory, long long Index) const;      // 그 공장의 Index 번째 차 (0부터)
	int CountRegion(const std::string& Region) const;
	const FPlanRow* FindSeq(long long Seq) const;          // seq 로 찾는다. 없으면 nullptr

private:
	std::vector<FPlanRow> RowList;
	std::unordered_map<std::string, std::vector<int>> ByFactory;
	std::unordered_map<long long, int> BySeq;
};

// 지역 이름을 미국·유럽·중동 가운데 하나로 맞춘다. 모르는 값이면 빈 문자열.
TWIN_API std::string NormalizeRegion(const std::string& Text);
// 순번으로 돌아가며 정하는 기본 지역
TWIN_API const char* DefaultRegion(long long Sequence);

// 바깥에서 계산한 배치 결과. 제목: seq 나 vin, 그리고 slot (slot 은 yard_slots.csv 의 칸 번호, 예: B3-117-5)
// 차는 VIN 으로 먼저 찾고, 없으면 생산계획서의 seq 로 찾는다.
class TWIN_API FSlotAssignment : public IParkingPlanner
{
public:
	bool Parse(const std::string& Csv, const FVehicleLog& Log, std::string& Error);
	void Clear();
	size_t Size() const { return ByVin.size() + BySeq.size(); }
	int NumUsed() const { return Used; }                   // 결과대로 세운 차
	int NumRejected() const { return Rejected; }           // 결과가 있었지만 그 칸에 세울 수 없던 차
	int NumMissing() const { return Missing; }             // 결과에 없던 차

	virtual int ChooseSlot(const FParkingRequest& Request, const FYardFlow& Yard) override;

private:
	std::unordered_map<std::string, int> ByVin;
	std::unordered_map<long long, int> BySeq;
	int Used = 0, Rejected = 0, Missing = 0;
};
}
