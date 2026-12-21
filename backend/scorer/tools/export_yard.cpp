// 야적장 칸 목록과 칸마다 들어가는 쪽을 Unreal 과 같은 계산 코어(unreal/Source/Titanic/Core)로 뽑는다.
// Unreal 의 `Titanic.Vehicles export` 가 쓰는 yard_access.csv 와 같은 내용을 엔진 없이 만든다.
// 코어는 읽기만 하고 고치지 않는다.
//
//   export_yard <unreal 폴더> <내보낼 폴더>
//
// 내보내는 파일
//   yard_slots.csv   칸마다 slot, lot, zone, band, column, row, x_m, y_m, yaw_deg (빈 야적장의 고정 정보)
//   yard_access.csv  로봇이 닿는 칸마다 slot, aisle_side, aisle_y_m, rows_to_pass, default_order (FYardFlow::AccessCsv 그대로)
#include "TwinYard.h"

#include <cstdio>
#include <fstream>
#include <sstream>

static std::string ReadFile(const std::string& Path)
{
	std::ifstream In(Path, std::ios::binary);
	std::stringstream Buf;
	Buf << In.rdbuf();
	return Buf.str();
}

static bool WriteFile(const std::string& Path, const std::string& Text)
{
	std::ofstream Out(Path, std::ios::binary);
	Out << Text;
	return static_cast<bool>(Out);
}

int main(int Argc, char** Argv)
{
	if (Argc < 3)
	{
		std::fprintf(stderr, "usage: export_yard <unreal folder> <out folder>\n");
		return 2;
	}
	const std::string Root = Argv[1], OutDir = Argv[2];
	Twin::JValue Layout, Ground;
	std::string Error;
	if (!Twin::ParseJson(ReadFile(Root + "/Content/Data/layout.json"), Layout, Error)
		|| !Twin::ParseJson(ReadFile(Root + "/Content/Data/yard_ground.json"), Ground, Error))
	{
		std::fprintf(stderr, "json: %s\n", Error.c_str());
		return 1;
	}
	Twin::FVehicleLog Log;
	if (!Log.LoadYard(Layout["yard"]))
	{
		std::fprintf(stderr, "칸 목록을 만들지 못했다\n");
		return 1;
	}
	Twin::FYardFlow Flow;
	if (!Flow.Load(Layout["yard"], Ground, Log.Slots(), 60.0, Error))
	{
		std::fprintf(stderr, "load: %s\n", Error.c_str());
		return 1;
	}

	std::string Slots = "slot,lot,zone,band,column,row,x_m,y_m,yaw_deg\n";
	char Line[200];
	for (const Twin::FYardSlot& S : Log.Slots())
	{
		std::snprintf(Line, sizeof(Line), "%s,%s,%s,%d,%d,%d,%.2f,%.2f,%.1f\n", S.Id.c_str(), S.Lot.c_str(), S.Zone.c_str(), S.Band, S.Column, S.Row, S.X, S.Y, S.Yaw);
		Slots += Line;
	}
	const std::string Access = Flow.AccessCsv();
	if (!WriteFile(OutDir + "/yard_slots.csv", Slots) || !WriteFile(OutDir + "/yard_access.csv", Access))
	{
		std::fprintf(stderr, "쓰지 못했다: %s\n", OutDir.c_str());
		return 1;
	}
	size_t Usable = 0;
	for (char C : Access)
	{
		Usable += C == '\n' ? 1 : 0;
	}
	std::printf("칸 %zu개, 로봇이 닿는 칸 %zu개 -> %s\n", Log.Slots().size(), Usable - 1, OutDir.c_str());
	return 0;
}
