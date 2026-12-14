// 생산된 차량의 기록. 차량마다 차대번호(VIN)와 지금 상태, 야적장 주차 칸을 갖고, 일어난 일을 시각 순서로 쌓는다.
// 누가 어떤 규칙으로 주차하고 싣는지는 여기서 정하지 않는다. 정해진 결과를 받아 적고 CSV 로 내보내기만 한다.
// 엔진 없이도 컴파일된다.
#pragma once

#include "TwinJson.h"

#include <string>
#include <unordered_map>
#include <vector>

namespace Twin
{
enum class EVehicleState { OnLine, Finished, InTransit, Parked, Loading, Loaded };
enum class EVehicleEvent { LineIn, LineOff, TransitStart, Handover, Parked, Unparked, LoadStart, Loaded };

TWIN_API const char* ToString(EVehicleState State);
TWIN_API const char* ToString(EVehicleEvent Event);

// VIN 17자리 구성. 실제 GV90 의 VIN 체계는 공개되지 않아 자리 구성만 규격을 따르고 값은 가상이다.
struct FVinRule
{
	std::string Wmi = "KMT";                               // 1~3: 제조사
	std::string Vds = "GV9EA";                             // 4~8: 차종과 사양 (가상)
	char Year = 'T';                                       // 10: 연식 (T = 2026)
	char Plant = 'U';                                      // 11: 공장 (울산)
	int FirstSerial = 1000;                                // 12~17: 순번 0 인 차의 일련번호
};

// 9번째 자리 검증 숫자까지 채운 VIN
TWIN_API std::string MakeVin(const FVinRule& Rule, long long Serial);
TWIN_API bool IsValidVin(const std::string& Vin);

struct FVehicleRecord
{
	std::string Vin;
	long long Serial = 0;
	std::string Factory;                                   // 만든 공장 (layout.json 의 flow.sources 의 id)
	std::string Model;
	std::string ColorName, ColorHex;
	std::string Region;                                    // 수출 지역: 미국, 유럽, 중동
	std::string PlanShip;                                  // 생산계획서가 정한 배. 없으면 빈 문자열
	EVehicleState State = EVehicleState::OnLine;
	double TLineIn = 0.0, TLineOff = 0.0, TParked = 0.0, TLoaded = 0.0;      // 시뮬레이션 시각 (초). 아래 표시가 켜진 것만 뜻이 있다
	bool bLineOff = false, bParked = false, bLoaded = false;
	int Slot = -1;                                         // 지금 서 있는 칸. 없으면 -1
	int LastSlot = -1;                                     // 마지막으로 섰던 칸 (선적 뒤에도 남는다)
	std::string Ship;
};

struct FVehicleEvent
{
	int Seq = 0;
	double T = 0.0;
	int Vehicle = -1;
	EVehicleEvent Type = EVehicleEvent::LineIn;
	std::string Place;                                     // 칸 번호, 배 이름, 라인 위치
	double X = 0.0, Y = 0.0, Yaw = 0.0;                    // 공장 좌표 (m, 도)
	bool bHasPos = false;
};

struct FYardSlot
{
	std::string Id;                                        // 구역-열-칸. 예: B3-117-5
	std::string Lot, Zone;                                 // 주차장(A, B, C)과 그 안의 구역(B3)
	int Band = 0, Column = 0, Row = 0;                     // 띠, 구역 안의 열 번호, 남쪽부터 센 칸
	double X = 0.0, Y = 0.0, Yaw = 0.0;
	int Vehicle = -1;
};

class TWIN_API FVehicleLog
{
public:
	FVinRule Rule;

	// layout.json 의 yard 를 읽어 칸 목록을 만든다 (Tools/layout/yard.py 의 slots 와 같은 규칙)
	bool LoadYard(const JValue& Yard);

	// 차량이 라인에 들어올 때. 순번은 라인에 들어온 차례이고, 돌려주는 값은 차량 번호다.
	// Vin 을 비우면 순번으로 만든다. 생산계획서에 VIN 이 있으면 그것을 쓴다 (이미 있는 VIN 이면 -1).
	int Produce(long long Sequence, const std::string& Model, const std::string& ColorName, const std::string& ColorHex, double T, double X, double Y,
		const std::string& Region = std::string(), const std::string& Vin = std::string(), const std::string& PlanShip = std::string(),
		const std::string& Factory = "EV");
	bool LineOff(int Vehicle, double T, double X, double Y);
	bool StartTransit(int Vehicle, double T);
	bool Handover(int Vehicle, const std::string& Bay, double T, double X, double Y);   // 야적장 입구에서 주차 로봇에게 넘김
	void Clear();                                          // 차량과 이력을 지우고 칸을 모두 비운다. 칸 목록은 남는다
	bool Park(int Vehicle, int Slot, double T);            // 칸이 차 있거나 차가 이미 서 있으면 false
	bool Unpark(int Vehicle, double T);
	bool StartLoading(int Vehicle, const std::string& Ship, double T);
	bool Load(int Vehicle, const std::string& Ship, double T);

	int FindVehicle(const std::string& Vin) const;
	int FindSlot(const std::string& Id) const;
	int NextFreeSlot(int From = 0) const;                  // From 부터 찾은 첫 빈칸. 없으면 -1

	const std::vector<FVehicleRecord>& Vehicles() const { return VehicleList; }
	const std::vector<FVehicleEvent>& Events() const { return EventList; }
	const std::vector<FYardSlot>& Slots() const { return SlotList; }
	double RouteLength() const { return RouteMeters; }
	void LatLon(double X, double Y, double& Lat, double& Lon) const;

	// 엑셀에서 바로 열리는 CSV (쉼표 구분, 첫 줄 제목)
	std::string VehiclesCsv() const;
	std::string EventsCsv() const;
	// Reserved 는 칸마다 그 칸에 서러 오는 중인 차량 번호 (없으면 음수). 주면 state 에 reserved 가 나온다
	std::string SlotsCsv(const std::vector<int>* Reserved = nullptr) const;

	// 기록끼리 어긋난 곳의 수. VIN 중복, 검증 숫자, 칸과 차량이 서로 가리키는지를 본다.
	int Check(std::string& Report) const;

private:
	void Add(double T, int Vehicle, EVehicleEvent Type, const std::string& Place);
	void Add(double T, int Vehicle, EVehicleEvent Type, const std::string& Place, double X, double Y, double Yaw);

	std::vector<FVehicleRecord> VehicleList;
	std::vector<FVehicleEvent> EventList;
	std::vector<FYardSlot> SlotList;
	std::unordered_map<std::string, int> ByVin, BySlotId;
	double RouteMeters = 0.0;
	double Lat0 = 0.0, Lon0 = 0.0, Azimuth = 0.0;
};
}
