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
	std::string Model, Color, Region, Ship;
};

// 생산계획서. 줄 순서가 라인을 나오는 차례다.
// 제목: seq, vin, model, color, region, ship (region 만 꼭 있어야 한다. 값은 미국·유럽·중동 또는 US·EU·ME)
class TWIN_API FProductionPlan
{
public:
	bool Parse(const std::string& Csv, std::string& Error);
	void Clear() { RowList.clear(); }
	size_t Size() const { return RowList.size(); }
	const FPlanRow* Row(long long Index) const;
	int CountRegion(const std::string& Region) const;

private:
	std::vector<FPlanRow> RowList;
};

// 지역 이름을 미국·유럽·중동 가운데 하나로 맞춘다. 모르는 값이면 빈 문자열.
TWIN_API std::string NormalizeRegion(const std::string& Text);
// 순번으로 돌아가며 정하는 기본 지역
TWIN_API const char* DefaultRegion(long long Sequence);

// 바깥에서 계산한 배치 결과. 제목: seq 나 vin, 그리고 slot (slot 은 yard_slots.csv 의 칸 번호, 예: B02-017-3)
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
