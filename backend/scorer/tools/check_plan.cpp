// 생산계획서를 Unreal 과 같은 파서(unreal/Source/Titanic/Core/TwinPlan.cpp 의 FProductionPlan)로 읽어 본다.
// 열을 더한 계획서(plan_off_s)를 Unreal 시뮬레이션 모드가 그대로 받는지 엔진 없이 확인한다.
//
//   check_plan <production_plan.csv>
#include "TwinPlan.h"

#include <cstdio>
#include <fstream>
#include <sstream>

int main(int Argc, char** Argv)
{
	if (Argc < 2)
	{
		std::fprintf(stderr, "usage: check_plan <production_plan.csv>\n");
		return 2;
	}
	std::ifstream In(Argv[1], std::ios::binary);
	std::stringstream Buf;
	Buf << In.rdbuf();
	Twin::FProductionPlan Plan;
	std::string Error;
	if (!Plan.Parse(Buf.str(), Error))
	{
		std::fprintf(stderr, "읽지 못했다: %s\n", Error.c_str());
		return 1;
	}
	std::printf("%zu대를 읽었다.", Plan.Size());
	for (const char* F : {"EV", "F1", "F2", "F3", "F4", "F5"})
	{
		std::printf(" %s %zu", F, Plan.Size(F));
	}
	std::printf(" / 미국 %d 유럽 %d 중동 %d\n", Plan.CountRegion("미국"), Plan.CountRegion("유럽"), Plan.CountRegion("중동"));
	const Twin::FPlanRow* First = Plan.Row("EV", 0);
	if (First)
	{
		std::printf("EV 첫 차: seq %lld, vin %s, ship %s\n", First->Seq, First->Vin.c_str(), First->Ship.c_str());
	}
	return 0;
}
