#include "TwinVehicleLog.h"

#include <cmath>
#include <cstdio>

namespace Twin
{
namespace
{
const double LogPi = 3.14159265358979323846;
const double EarthRadius = 6378137.0;

// VIN 글자의 값. 쓸 수 없는 글자(I, O, Q 등)는 -1
int VinValue(char C)
{
	if (C >= '0' && C <= '9')
	{
		return C - '0';
	}
	static const char* Letters = "ABCDEFGHJKLMNPRSTUVWXYZ";
	static const int Values[] = {1, 2, 3, 4, 5, 6, 7, 8, 1, 2, 3, 4, 5, 7, 9, 2, 3, 4, 5, 6, 7, 8, 9};
	for (int I = 0; Letters[I]; ++I)
	{
		if (Letters[I] == C)
		{
			return Values[I];
		}
	}
	return -1;
}

char VinCheckDigit(const std::string& Vin)
{
	static const int Weights[17] = {8, 7, 6, 5, 4, 3, 2, 10, 0, 9, 8, 7, 6, 5, 4, 3, 2};
	int Sum = 0;
	for (int I = 0; I < 17; ++I)
	{
		Sum += VinValue(Vin[static_cast<size_t>(I)]) * Weights[I];
	}
	const int Rest = Sum % 11;
	return Rest == 10 ? 'X' : static_cast<char>('0' + Rest);
}

std::string Num(double Value, int Digits)
{
	char Buffer[64];
	std::snprintf(Buffer, sizeof(Buffer), "%.*f", Digits, Value);
	return Buffer;
}

// 쉼표나 따옴표가 든 값은 따옴표로 감싼다
std::string Cell(const std::string& Text)
{
	if (Text.find_first_of(",\"\n") == std::string::npos)
	{
		return Text;
	}
	std::string Out = "\"";
	for (char C : Text)
	{
		Out += C;
		if (C == '"')
		{
			Out += '"';
		}
	}
	return Out + "\"";
}
}

const char* ToString(EVehicleState State)
{
	switch (State)
	{
	case EVehicleState::OnLine: return "ON_LINE";
	case EVehicleState::Finished: return "FINISHED";
	case EVehicleState::InTransit: return "IN_TRANSIT";
	case EVehicleState::Parked: return "PARKED";
	case EVehicleState::Loading: return "LOADING";
	default: return "LOADED";
	}
}

const char* ToString(EVehicleEvent Event)
{
	switch (Event)
	{
	case EVehicleEvent::LineIn: return "LINE_IN";
	case EVehicleEvent::LineOff: return "LINE_OFF";
	case EVehicleEvent::TransitStart: return "TRANSIT_START";
	case EVehicleEvent::Handover: return "HANDOVER";
	case EVehicleEvent::Parked: return "PARKED";
	case EVehicleEvent::Unparked: return "UNPARKED";
	case EVehicleEvent::LoadStart: return "LOAD_START";
	default: return "LOADED";
	}
}

std::string MakeVin(const FVinRule& Rule, long long Serial)
{
	char Tail[16];
	std::snprintf(Tail, sizeof(Tail), "%06lld", ((Serial % 1000000) + 1000000) % 1000000);
	std::string Vin = (Rule.Wmi + "XXX").substr(0, 3) + (Rule.Vds + "XXXXX").substr(0, 5) + "0";
	Vin += Rule.Year;
	Vin += Rule.Plant;
	Vin += Tail;
	Vin[8] = VinCheckDigit(Vin);
	return Vin;
}

bool IsValidVin(const std::string& Vin)
{
	if (Vin.size() != 17)
	{
		return false;
	}
	for (char C : Vin)
	{
		if (VinValue(C) < 0)
		{
			return false;
		}
	}
	return Vin[8] == VinCheckDigit(Vin);
}

bool FVehicleLog::LoadYard(const JValue& Yard)
{
	SlotList.clear();
	BySlotId.clear();
	if (!Yard.IsObject())
	{
		return false;
	}
	Lat0 = Yard["frame"]["lat0"].AsNum();
	Lon0 = Yard["frame"]["lon0"].AsNum();
	Azimuth = Yard["frame"]["az"].AsNum();
	RouteMeters = Yard["route_length"].AsNum();
	const double Pitch = Yard["slot"]["pitch"].AsNum(5.6);
	const JValue& Zones = Yard["zones"];
	for (size_t Z = 0; Z < Zones.Size(); ++Z)
	{
		const JValue& Zone = Zones[Z];
		const double Yaw = Zone["yaw"].AsNum() + 90.0;      // 차는 띠를 가로질러 선다
		const double Dx = std::cos(Yaw * LogPi / 180.0) * Pitch, Dy = std::sin(Yaw * LogPi / 180.0) * Pitch;
		const JValue& Bands = Zone["bands"];
		for (size_t B = 0; B < Bands.Size(); ++B)
		{
			const JValue& Band = Bands[B];
			const JValue& Cols = Band["cols"];
			for (size_t C = 0; C < Cols.Size(); ++C)
			{
				const int Count = Cols[C][static_cast<size_t>(2)].AsInt();
				for (int K = 0; K < Count; ++K)
				{
					FYardSlot Slot;
					Slot.Lot = Zone["id"].AsStr();
					Slot.Zone = Slot.Lot + std::to_string(Cols[C][static_cast<size_t>(3)].AsInt());
					Slot.Band = Band["id"].AsInt();
					Slot.Column = Cols[C][static_cast<size_t>(4)].AsInt();
					Slot.Row = K + 1;
					char Id[48];
					std::snprintf(Id, sizeof(Id), "%s-%03d-%d", Slot.Zone.c_str(), Slot.Column, Slot.Row);
					Slot.Id = Id;
					Slot.X = Cols[C][static_cast<size_t>(0)].AsNum() + Dx * K;
					Slot.Y = Cols[C][static_cast<size_t>(1)].AsNum() + Dy * K;
					Slot.Yaw = Yaw;
					BySlotId[Slot.Id] = static_cast<int>(SlotList.size());
					SlotList.push_back(Slot);
				}
			}
		}
	}
	return !SlotList.empty();
}

void FVehicleLog::Add(double T, int Vehicle, EVehicleEvent Type, const std::string& Place)
{
	FVehicleEvent Event;
	Event.Seq = static_cast<int>(EventList.size()) + 1;
	Event.T = T;
	Event.Vehicle = Vehicle;
	Event.Type = Type;
	Event.Place = Place;
	EventList.push_back(Event);
}

void FVehicleLog::Add(double T, int Vehicle, EVehicleEvent Type, const std::string& Place, double X, double Y, double Yaw)
{
	Add(T, Vehicle, Type, Place);
	FVehicleEvent& Event = EventList.back();
	Event.X = X;
	Event.Y = Y;
	Event.Yaw = Yaw;
	Event.bHasPos = true;
}

int FVehicleLog::Produce(long long Sequence, const std::string& Model, const std::string& ColorName, const std::string& ColorHex, double T, double X, double Y,
	const std::string& Region, const std::string& Vin, const std::string& PlanShip, const std::string& Factory)
{
	FVehicleRecord Record;
	Record.Factory = Factory;
	Record.Serial = Rule.FirstSerial + Sequence;
	Record.Vin = Vin.empty() ? MakeVin(Rule, Record.Serial) : Vin;
	if (ByVin.count(Record.Vin))
	{
		return -1;
	}
	Record.Region = Region;
	Record.PlanShip = PlanShip;
	Record.Model = Model;
	Record.ColorName = ColorName;
	Record.ColorHex = ColorHex;
	Record.TLineIn = T;
	const int Index = static_cast<int>(VehicleList.size());
	ByVin[Record.Vin] = Index;
	VehicleList.push_back(Record);
	Add(T, Index, EVehicleEvent::LineIn, "LINE", X, Y, 0.0);
	return Index;
}

bool FVehicleLog::LineOff(int Vehicle, double T, double X, double Y)
{
	if (Vehicle < 0 || Vehicle >= static_cast<int>(VehicleList.size()) || VehicleList[static_cast<size_t>(Vehicle)].bLineOff)
	{
		return false;
	}
	FVehicleRecord& Record = VehicleList[static_cast<size_t>(Vehicle)];
	Record.bLineOff = true;
	Record.TLineOff = T;
	Record.State = EVehicleState::Finished;
	Add(T, Vehicle, EVehicleEvent::LineOff, "LINE", X, Y, 0.0);
	return true;
}

bool FVehicleLog::Handover(int Vehicle, const std::string& Bay, double T, double X, double Y)
{
	if (Vehicle < 0 || Vehicle >= static_cast<int>(VehicleList.size()) || VehicleList[static_cast<size_t>(Vehicle)].State != EVehicleState::InTransit)
	{
		return false;
	}
	Add(T, Vehicle, EVehicleEvent::Handover, Bay, X, Y, 0.0);
	return true;
}

void FVehicleLog::Clear()
{
	VehicleList.clear();
	EventList.clear();
	ByVin.clear();
	for (FYardSlot& Slot : SlotList)
	{
		Slot.Vehicle = -1;
	}
}

bool FVehicleLog::StartTransit(int Vehicle, double T)
{
	if (Vehicle < 0 || Vehicle >= static_cast<int>(VehicleList.size()) || VehicleList[static_cast<size_t>(Vehicle)].State != EVehicleState::Finished)
	{
		return false;
	}
	VehicleList[static_cast<size_t>(Vehicle)].State = EVehicleState::InTransit;
	Add(T, Vehicle, EVehicleEvent::TransitStart, "ROUTE");
	return true;
}

bool FVehicleLog::Park(int Vehicle, int Slot, double T)
{
	if (Vehicle < 0 || Vehicle >= static_cast<int>(VehicleList.size()) || Slot < 0 || Slot >= static_cast<int>(SlotList.size()))
	{
		return false;
	}
	FVehicleRecord& Record = VehicleList[static_cast<size_t>(Vehicle)];
	FYardSlot& Place = SlotList[static_cast<size_t>(Slot)];
	if (Place.Vehicle >= 0 || Record.Slot >= 0 || !Record.bLineOff || Record.bLoaded)
	{
		return false;
	}
	Place.Vehicle = Vehicle;
	Record.Slot = Record.LastSlot = Slot;
	Record.bParked = true;
	Record.TParked = T;
	Record.State = EVehicleState::Parked;
	Add(T, Vehicle, EVehicleEvent::Parked, Place.Id, Place.X, Place.Y, Place.Yaw);
	return true;
}

bool FVehicleLog::Unpark(int Vehicle, double T)
{
	if (Vehicle < 0 || Vehicle >= static_cast<int>(VehicleList.size()) || VehicleList[static_cast<size_t>(Vehicle)].Slot < 0)
	{
		return false;
	}
	FVehicleRecord& Record = VehicleList[static_cast<size_t>(Vehicle)];
	FYardSlot& Place = SlotList[static_cast<size_t>(Record.Slot)];
	Place.Vehicle = -1;
	Record.Slot = -1;
	Record.State = EVehicleState::InTransit;
	Add(T, Vehicle, EVehicleEvent::Unparked, Place.Id, Place.X, Place.Y, Place.Yaw);
	return true;
}

bool FVehicleLog::StartLoading(int Vehicle, const std::string& Ship, double T)
{
	if (Vehicle < 0 || Vehicle >= static_cast<int>(VehicleList.size()))
	{
		return false;
	}
	FVehicleRecord& Record = VehicleList[static_cast<size_t>(Vehicle)];
	if (!Record.bLineOff || Record.bLoaded || Record.State == EVehicleState::Loading)
	{
		return false;
	}
	if (Record.Slot >= 0)
	{
		Unpark(Vehicle, T);                                // 칸을 비우고 나간다
	}
	Record.State = EVehicleState::Loading;
	Record.Ship = Ship;
	Add(T, Vehicle, EVehicleEvent::LoadStart, Ship);
	return true;
}

bool FVehicleLog::Load(int Vehicle, const std::string& Ship, double T)
{
	if (Vehicle < 0 || Vehicle >= static_cast<int>(VehicleList.size()))
	{
		return false;
	}
	FVehicleRecord& Record = VehicleList[static_cast<size_t>(Vehicle)];
	if (Record.bLoaded || (Record.State != EVehicleState::Loading && !StartLoading(Vehicle, Ship, T)))
	{
		return false;
	}
	Record.bLoaded = true;
	Record.TLoaded = T;
	Record.Ship = Ship;
	Record.State = EVehicleState::Loaded;
	Add(T, Vehicle, EVehicleEvent::Loaded, Ship);
	return true;
}

int FVehicleLog::FindVehicle(const std::string& Vin) const
{
	const auto Found = ByVin.find(Vin);
	return Found == ByVin.end() ? -1 : Found->second;
}

int FVehicleLog::FindSlot(const std::string& Id) const
{
	const auto Found = BySlotId.find(Id);
	return Found == BySlotId.end() ? -1 : Found->second;
}

int FVehicleLog::NextFreeSlot(int From) const
{
	for (int I = From < 0 ? 0 : From; I < static_cast<int>(SlotList.size()); ++I)
	{
		if (SlotList[static_cast<size_t>(I)].Vehicle < 0)
		{
			return I;
		}
	}
	return -1;
}

void FVehicleLog::LatLon(double X, double Y, double& Lat, double& Lon) const
{
	// +X 가 방위각 Azimuth, +Y 가 그 왼쪽인 공장 좌표를 위경도로 (Tools/geo/build.py 와 같은 식)
	const double A = Azimuth * LogPi / 180.0;
	const double East = X * std::sin(A) - Y * std::cos(A), North = X * std::cos(A) + Y * std::sin(A);
	Lat = Lat0 + North / EarthRadius * 180.0 / LogPi;
	Lon = Lon0 + East / (EarthRadius * std::cos(Lat0 * LogPi / 180.0)) * 180.0 / LogPi;
}

std::string FVehicleLog::VehiclesCsv() const
{
	std::string Out = "vin,factory,serial,model,color,color_hex,region,plan_ship,state,line_in_s,line_off_s,parked_s,loaded_s,slot,slot_x_m,slot_y_m,slot_yaw_deg,slot_lat,slot_lon,ship\n";
	for (const FVehicleRecord& V : VehicleList)
	{
		Out += V.Vin + "," + Cell(V.Factory) + "," + std::to_string(V.Serial) + "," + Cell(V.Model) + "," + Cell(V.ColorName) + "," + V.ColorHex + "," + Cell(V.Region) + "," + Cell(V.PlanShip) + ","
			+ ToString(V.State) + ",";
		Out += Num(V.TLineIn, 1) + "," + (V.bLineOff ? Num(V.TLineOff, 1) : "") + "," + (V.bParked ? Num(V.TParked, 1) : "") + ","
			+ (V.bLoaded ? Num(V.TLoaded, 1) : "") + ",";
		if (V.LastSlot >= 0)
		{
			const FYardSlot& S = SlotList[static_cast<size_t>(V.LastSlot)];
			double Lat = 0.0, Lon = 0.0;
			LatLon(S.X, S.Y, Lat, Lon);
			Out += S.Id + "," + Num(S.X, 2) + "," + Num(S.Y, 2) + "," + Num(S.Yaw, 1) + "," + Num(Lat, 7) + "," + Num(Lon, 7) + ",";
		}
		else
		{
			Out += ",,,,,,";
		}
		Out += Cell(V.Ship) + "\n";
	}
	return Out;
}

std::string FVehicleLog::EventsCsv() const
{
	std::string Out = "seq,time_s,vin,event,place,x_m,y_m,yaw_deg\n";
	for (const FVehicleEvent& E : EventList)
	{
		Out += std::to_string(E.Seq) + "," + Num(E.T, 1) + "," + VehicleList[static_cast<size_t>(E.Vehicle)].Vin + "," + ToString(E.Type) + ","
			+ Cell(E.Place) + "," + (E.bHasPos ? Num(E.X, 2) + "," + Num(E.Y, 2) + "," + Num(E.Yaw, 1) : std::string(",,")) + "\n";
	}
	return Out;
}

std::string FVehicleLog::SlotsCsv(const std::vector<int>* Reserved) const
{
	std::string Out = "slot,lot,zone,column,row,x_m,y_m,yaw_deg,lat,lon,state,vin\n";
	for (size_t I = 0; I < SlotList.size(); ++I)
	{
		const FYardSlot& S = SlotList[I];
		double Lat = 0.0, Lon = 0.0;
		LatLon(S.X, S.Y, Lat, Lon);
		const int Coming = Reserved && I < Reserved->size() ? (*Reserved)[I] : -1;
		const int Who = S.Vehicle >= 0 ? S.Vehicle : Coming;
		Out += S.Id + "," + S.Lot + "," + S.Zone + "," + std::to_string(S.Column) + "," + std::to_string(S.Row) + ","
			+ Num(S.X, 2) + "," + Num(S.Y, 2) + "," + Num(S.Yaw, 1) + "," + Num(Lat, 7) + "," + Num(Lon, 7) + ","
			+ (S.Vehicle >= 0 ? "occupied" : Coming >= 0 ? "reserved" : "empty") + ","
			+ (Who >= 0 && Who < static_cast<int>(VehicleList.size()) ? VehicleList[static_cast<size_t>(Who)].Vin : "") + "\n";
	}
	return Out;
}

int FVehicleLog::Check(std::string& Report) const
{
	int Bad = 0;
	auto Fail = [&](const std::string& Text)
	{
		++Bad;
		if (Bad <= 10)
		{
			Report += Text + "\n";
		}
	};
	if (ByVin.size() != VehicleList.size())
	{
		Fail("VIN 이 겹친다");
	}
	for (size_t I = 0; I < VehicleList.size(); ++I)
	{
		const FVehicleRecord& V = VehicleList[I];
		if (!IsValidVin(V.Vin))
		{
			Fail(V.Vin + ": VIN 형식이나 검증 숫자가 틀리다");
		}
		if (V.Slot >= 0 && SlotList[static_cast<size_t>(V.Slot)].Vehicle != static_cast<int>(I))
		{
			Fail(V.Vin + ": 서 있다는 칸이 이 차를 가리키지 않는다");
		}
		if ((V.State == EVehicleState::Parked) != (V.Slot >= 0))
		{
			Fail(V.Vin + ": 상태와 칸이 맞지 않는다");
		}
		if ((V.bLineOff && V.TLineOff < V.TLineIn) || (V.bParked && V.TParked < V.TLineOff) || (V.bLoaded && V.TLoaded < V.TLineOff))
		{
			Fail(V.Vin + ": 사건 시각의 순서가 뒤집혔다");
		}
	}
	for (const FYardSlot& S : SlotList)
	{
		if (S.Vehicle >= 0 && (VehicleList[static_cast<size_t>(S.Vehicle)].Slot < 0 || SlotList[static_cast<size_t>(VehicleList[static_cast<size_t>(S.Vehicle)].Slot)].Id != S.Id))
		{
			Fail(S.Id + ": 칸에 적힌 차가 다른 곳에 있다");
		}
	}
	return Bad;
}
}
