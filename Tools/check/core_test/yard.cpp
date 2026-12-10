// 야적장 물류 일정을 엔진 없이 돌려 본다. 차를 택트마다 한 대씩 내보내고 겹침과 지각을 센다.
#include "TwinYard.h"

#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>

static std::string ReadFile(const std::string& Path)
{
	std::ifstream In(Path, std::ios::binary);
	std::stringstream Buf;
	Buf << In.rdbuf();
	return Buf.str();
}

int main(int Argc, char** Argv)
{
	if (Argc < 2)
	{
		std::fprintf(stderr, "usage: yard <repo root> [cars] [takt]\n");
		return 2;
	}
	const std::string Root = Argv[1];
	const int Cars = Argc > 2 ? std::atoi(Argv[2]) : 600;
	const double Takt = Argc > 3 ? std::atof(Argv[3]) : 60.0;
	Twin::JValue Layout, Ground;
	std::string Error;
	if (!Twin::ParseJson(ReadFile(Root + "/Content/Data/layout.json"), Layout, Error)
		|| !Twin::ParseJson(ReadFile(Root + "/Content/Data/yard_ground.json"), Ground, Error))
	{
		std::fprintf(stderr, "json: %s\n", Error.c_str());
		return 1;
	}
	Twin::FVehicleLog Log;
	Log.LoadYard(Layout["yard"]);
	Twin::FYardFlow Flow;
	if (!Flow.Load(Layout["yard"], Ground, Log.Slots(), Takt, Error))
	{
		std::fprintf(stderr, "load: %s\n", Error.c_str());
		return 1;
	}
	std::vector<Twin::FYardEvent> Events;
	double Wait = 0.0, WaitMax = 0.0, Last = 0.0;
	for (int K = 0; K < Cars; ++K)
	{
		Twin::FParkingRequest Request;
		Request.Sequence = K;
		const size_t From = Events.size();
		if (!Flow.Dispatch(Request, K * Takt, nullptr, Events))
		{
			std::fprintf(stderr, "dispatch %d failed\n", K);
			return 1;
		}
		double Arrive = 0.0;
		for (size_t E = From; E < Events.size(); ++E)
		{
			if (Events[E].Type == Twin::EYardEvent::Handover)
			{
				Arrive = Events[E].T;
			}
			if (Events[E].Type == Twin::EYardEvent::Parked)
			{
				Wait += Events[E].T - Arrive;
				WaitMax = std::max(WaitMax, Events[E].T - Arrive);
				Last = std::max(Last, Events[E].T);
			}
		}
	}
	std::string Report;
	const int Bad = Flow.Check(0.0, Last + 1500.0, 0.5, Report);
	std::printf("cars %d  takt %.0f  late %d  handover-to-parked mean %.0f s max %.0f s  overlaps %d\n%s", Cars, Takt, Flow.NumLate(),
		Wait / Cars, WaitMax, Bad, Report.c_str());
	return Bad || Flow.NumLate() ? 1 : 0;
}
