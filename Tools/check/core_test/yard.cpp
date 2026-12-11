// 야적장 물류 일정을 엔진 없이 돌려 본다. 차를 택트마다 한 대씩 내보내고 겹침과 지각을 센다.
// 넷째 인자를 주면 그만큼 세운 뒤에 선적을 시작한다. 지역은 순번으로 돌려 쓰고, 배에 오른 순서가 지역 순서와 같은지 본다.
#include "TwinYard.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>

static int ShipOf(long long Sequence)
{
	return static_cast<int>(Sequence / 3 % 2);
}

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
		std::fprintf(stderr, "usage: yard <repo root> [cars] [takt] [load after] [free spots kept per deck]\n");
		return 2;
	}
	const std::string Root = Argv[1];
	const int Cars = Argc > 2 ? std::atoi(Argv[2]) : 600;
	const double Takt = Argc > 3 ? std::atof(Argv[3]) : 60.0;
	const int LoadAfter = Argc > 4 ? std::atoi(Argv[4]) : 0;
	const int Keep = Argc > 5 ? std::atoi(Argv[5]) : -1;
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
	Flow.Prefill(Keep, 0.0);                               // 층마다 Keep 자리만 남기면 적은 차로 모든 층에 싣는다
	std::vector<Twin::FYardEvent> Events;
	double Wait = 0.0, WaitMax = 0.0, Last = 0.0;
	for (int K = 0; K < Cars; ++K)
	{
		Flow.PumpLoading(K * Takt, Events);
		if (LoadAfter > 0 && K == LoadAfter)
		{
			// 지금 칸에 선 차를 모두 싣는다. 지역은 순번을 3 으로 나눈 나머지, 배는 번갈아
			std::vector<Twin::FYardParked> Parked;
			Flow.Parked(K * Takt, Parked);
			std::vector<Twin::FLoadCar> List;
			for (const Twin::FYardParked& P : Parked)
			{
				List.push_back({P.Sequence, static_cast<int>(P.Sequence % 3), ShipOf(P.Sequence)});
			}
			std::printf("loading %d cars at t=%.0f\n", Flow.StartLoading(List, K * Takt), K * Takt);
		}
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
	double End = Cars * Takt;
	while (LoadAfter > 0 && Flow.NumQueued() > 0 && End < Cars * Takt + 400000.0)
	{
		End += 60.0;                                        // 남은 차를 마저 싣는다
		Flow.PumpLoading(End, Events);
	}
	int Order = 0;
	if (LoadAfter > 0)
	{
		// 배마다, 오른 시각 순서로 지역이 뒤로 가지 않아야 한다
		std::vector<std::pair<double, int>> Aboard;
		for (const Twin::FYardEvent& E : Events)
		{
			if (E.Type == Twin::EYardEvent::Loaded)
			{
				Aboard.push_back({E.T, static_cast<int>(E.Sequence % 3) + 10 * ShipOf(E.Sequence)});
				Last = std::max(Last, E.T);
			}
		}
		std::sort(Aboard.begin(), Aboard.end());
		int Seen[2] = {0, 0};
		for (const std::pair<double, int>& A : Aboard)
		{
			Order += A.second % 10 < Seen[A.second / 10] ? 1 : 0;
			Seen[A.second / 10] = A.second % 10;
		}
		std::printf("loaded %d  left %d  rehandles %d  out of order %d (aboard order breaks %d)  first %.0f s  last %.0f s\n", Flow.NumLoads(), Flow.NumQueued(),
			Flow.NumRehandles(), Flow.NumOutOfOrder(), Order, Aboard.empty() ? 0.0 : Aboard.front().first, Aboard.empty() ? 0.0 : Aboard.back().first);
		Order -= Order <= Flow.NumOutOfOrder() ? Order : 0;
		Order += Flow.NumQueued();
	}
	std::string Report;
	const int Bad = Flow.Check(0.0, Last + 1500.0, 0.5, Report);
	std::printf("cars %d  takt %.0f  late %d  handover-to-parked mean %.0f s max %.0f s  overlaps %d\n%s", Cars, Takt, Flow.NumLate(),
		Wait / Cars, WaitMax, Bad, Report.c_str());
	return Bad || Flow.NumLate() || Order ? 1 : 0;
}
