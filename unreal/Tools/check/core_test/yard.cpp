// 야적장 물류 일정을 엔진 없이 돌려 본다. EV 공장은 택트마다, 나머지 공장은 저마다의 간격으로 차를 내보내고 겹침과 지각을 센다.
// 넷째 인자를 주면 EV 공장 차를 그만큼 내보낸 뒤에 선적을 시작한다. 지역은 순번으로 돌려 쓰고, 배에 오른 순서가 지역 순서와 같은지 본다.
// 여섯째 인자: all (기본, 공장 여섯 곳), ev (EV 공장만), spread (여섯 곳의 차를 주차장 A, B, C 에 돌아가며 세운다)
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

// 주차장을 돌아가며 고르는 배치. 로봇이 모든 주차장에 드나드는 동선을 보려고 쓴다
struct FSpread : Twin::IParkingPlanner
{
	std::vector<std::vector<int>> Lots;
	std::vector<size_t> Next;
	size_t Turn = 0;

	void Set(const std::vector<Twin::FYardSlot>& Slots)
	{
		for (size_t I = 0; I < Slots.size(); ++I)
		{
			const size_t L = static_cast<size_t>(Slots[I].Lot[0] - 'A');
			Lots.resize(std::max(Lots.size(), L + 1));
			Lots[L].push_back(static_cast<int>(I));
		}
		Next.assign(Lots.size(), 0);
	}

	virtual int ChooseSlot(const Twin::FParkingRequest&, const Twin::FYardFlow& Yard) override
	{
		// 로봇 조가 적은 구역 C 와, 건너가는 길이 먼 주차장 A 에는 여섯 대에 한 대씩만 보낸다
		static const size_t Pattern[6] = {0, 1, 1, 2, 1, 1};
		const size_t L = std::min(Pattern[Turn++ % 6], Lots.size() - 1);
		for (size_t N = 0; N < Lots[L].size(); ++N)
		{
			const size_t At = (Next[L] + N * 37) % Lots[L].size();      // 열을 건너뛰며 고루 쓴다
			if (Yard.CanPark(Lots[L][At]))
			{
				Next[L] = At + 37;
				return Lots[L][At];
			}
		}
		return -1;
	}
};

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
		std::fprintf(stderr, "usage: yard <repo root> [cars] [takt] [load after] [free spots kept per deck] [all|ev|spread]\n");
		return 2;
	}
	const std::string Root = Argv[1];
	const int Cars = Argc > 2 ? std::atoi(Argv[2]) : 600;
	const double Takt = Argc > 3 ? std::atof(Argv[3]) : 60.0;
	const int LoadAfter = Argc > 4 ? std::atoi(Argv[4]) : 0;
	const int Keep = Argc > 5 ? std::atoi(Argv[5]) : -1;
	const std::string Mode = Argc > 6 ? Argv[6] : "all";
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
	FSpread Spread;
	Spread.Set(Log.Slots());

	// 공장마다 차가 나오는 시각. 나머지 공장은 서로 엇갈리게 시작한다
	struct FOut
	{
		double T;
		int Source;
		long long Sequence;
	};
	std::vector<FOut> Outs;
	for (int S = 0; S < (Mode == "ev" ? 1 : Flow.NumSources()); ++S)
	{
		const double Every = S == 0 ? Takt : Flow.Source(S).Takt;
		for (long long N = 0; (S == 0 ? 0.0 : 0.37 * S * Every) + N * Every < Cars * Takt; ++N)
		{
			Outs.push_back({(S == 0 ? 0.0 : 0.37 * S * Every) + N * Every, S, S * 100000000LL + N});
		}
	}
	std::stable_sort(Outs.begin(), Outs.end(), [](const FOut& A, const FOut& B) { return A.T < B.T; });

	std::vector<Twin::FYardEvent> Events;
	std::vector<int> PerSource(static_cast<size_t>(Flow.NumSources()), 0);
	double Wait = 0.0, WaitMax = 0.0, Last = 0.0, Held = 0.0, HeldMax = 0.0;
	int Parks = 0;
	for (const FOut& Out : Outs)
	{
		Flow.PumpLoading(Out.T, Events);
		if (LoadAfter > 0 && Out.Source == 0 && Out.Sequence == LoadAfter)
		{
			// 지금 칸에 선 차를 모두 싣는다. 지역은 순번을 3 으로 나눈 나머지, 배는 번갈아
			std::vector<Twin::FYardParked> Parked;
			Flow.Parked(Out.T, Parked);
			std::vector<Twin::FLoadCar> List;
			for (const Twin::FYardParked& P : Parked)
			{
				List.push_back({P.Sequence, static_cast<int>(P.Sequence % 3), ShipOf(P.Sequence)});
			}
			std::printf("loading %d of %d parked cars at t=%.0f\n", Flow.StartLoading(List, Out.T), static_cast<int>(List.size()), Out.T);
		}
		Twin::FParkingRequest Request;
		Request.Sequence = Out.Sequence;
		Request.Source = Out.Source;
		const size_t From = Events.size();
		if (!Flow.Dispatch(Request, Out.T, Mode == "spread" ? &Spread : nullptr, Events))
		{
			std::fprintf(stderr, "dispatch %lld failed\n", Out.Sequence);
			return 1;
		}
		++PerSource[static_cast<size_t>(Out.Source)];
		double Arrive = 0.0;
		for (size_t E = From; E < Events.size(); ++E)
		{
			if (Events[E].Type == Twin::EYardEvent::TransitStart)
			{
				const double Delay = Events[E].T - Out.T - Flow.Source(Out.Source).Board;
				Held += Delay;
				HeldMax = std::max(HeldMax, Delay);
			}
			if (Events[E].Type == Twin::EYardEvent::Handover)
			{
				Arrive = Events[E].T;
			}
			if (Events[E].Type == Twin::EYardEvent::Parked)
			{
				Wait += Events[E].T - Arrive;
				WaitMax = std::max(WaitMax, Events[E].T - Arrive);
				Last = std::max(Last, Events[E].T);
				++Parks;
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
		int FromLot[3] = {0, 0, 0};                         // 주차장마다 실은 대수와 마지막으로 꺼낸 시각
		double LastLot[3] = {0.0, 0.0, 0.0};
		for (const Twin::FYardEvent& E : Events)
		{
			if (E.Type == Twin::EYardEvent::LoadStart && E.Slot >= 0)
			{
				const int L = Log.Slots()[static_cast<size_t>(E.Slot)].Lot[0] - 'A';
				++FromLot[L];
				LastLot[L] = std::max(LastLot[L], E.T);
			}
		}
		std::printf("loaded from A %d (last %.0f s) B %d (last %.0f s) C %d (last %.0f s)\n", FromLot[0], LastLot[0], FromLot[1], LastLot[1], FromLot[2], LastLot[2]);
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
	std::vector<Twin::FYardParked> Final;
	Flow.Parked(Last + 1500.0, Final);
	int PerLot[3] = {0, 0, 0};
	for (const Twin::FYardParked& P : Final)
	{
		PerLot[P.Slot >= 0 ? Log.Slots()[static_cast<size_t>(P.Slot)].Lot[0] - 'A' : 0] += P.Slot >= 0 ? 1 : 0;
	}
	std::printf("sources");
	for (size_t S = 0; S < PerSource.size(); ++S)
	{
		std::printf(" %s %d", Flow.Source(static_cast<int>(S)).Id.c_str(), PerSource[S]);
	}
	std::printf("  parked A %d B %d C %d  pairs %d  bays %d\n", PerLot[0], PerLot[1], PerLot[2], Flow.NumPairs(), Flow.NumBays());
	std::printf("cars %d  takt %.0f  late %d  held at door mean %.1f s max %.0f s  handover-to-parked mean %.0f s max %.0f s  overlaps %d\n%s",
		static_cast<int>(Outs.size()), Takt, Flow.NumLate(), Held / std::max<size_t>(Outs.size(), 1), HeldMax, Wait / std::max(Parks, 1), WaitMax, Bad, Report.c_str());
	return Bad || Flow.NumLate() || Order ? 1 : 0;
}
