// 간이 모형(backend/scorer/MODEL.md)의 매개변수를 Unreal 과 같은 계산 코어로 잰다. 코어는 읽기만 하고 고치지 않는다.
// 차를 내보내는 방식은 unreal/Tools/check/core_test/yard.cpp 와 같다 (공장 여섯 곳, 기본 배치 규칙).
//
//   measure_core <unreal 폴더> <내보낼 폴더> [EV 대수=400] [택트=60] [선적 시작 EV 순번=300] [층마다 남길 자리=-1] [선적 시작 때 고장 낼 B 조 수=0] [고장 시간=3]
//
// 지역은 순번을 3 으로 나눈 나머지(0 미국, 1 유럽, 2 중동), 배는 미국이 S1, 나머지가 S2 (make_demo.py 와 같은 짝).
// 넷째 인자를 0 이상으로 주면 갑판을 층마다 그만큼만 남기고 미리 채워, 적은 차로 모든 층에 싣는 시간을 잰다.
//
// 내보내는 것
//   core_cars.csv  차마다 공장, 나온 시각, 인계 자리 도착, 주차, 처음 선 칸, 선적 때 들린 칸, 선적 시작(칸에서 들림), 갑판에 내려진 시각, 배, 갑판 높이
//   화면           공장별 이동 시간, 배·층별 싣는 시간과 간격, 옮겨 세움 횟수
#include "TwinYard.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <map>
#include <sstream>
#include <unordered_map>

static std::string ReadFile(const std::string& Path)
{
	std::ifstream In(Path, std::ios::binary);
	std::stringstream Buf;
	Buf << In.rdbuf();
	return Buf.str();
}

struct FCar
{
	int Source = 0;
	double TOut = 0.0, THandover = -1.0, TParked = -1.0, TLoadStart = -1.0, TLoaded = -1.0, Z = 0.0;
	int Slot = -1, Ship = -1, FirstSlot = -1;                // FirstSlot: 처음 주차한 칸 (옮겨 세우기 전)
};

static double Median(std::vector<double> V)
{
	if (V.empty())
	{
		return 0.0;
	}
	std::sort(V.begin(), V.end());
	return V[V.size() / 2];
}

static double Mean(const std::vector<double>& V)
{
	double S = 0.0;
	for (double X : V)
	{
		S += X;
	}
	return V.empty() ? 0.0 : S / static_cast<double>(V.size());
}

int main(int Argc, char** Argv)
{
	if (Argc < 3)
	{
		std::fprintf(stderr, "usage: measure_core <unreal folder> <out folder> [ev cars] [takt] [load after] [free spots kept per deck] [B pairs down]\n");
		return 2;
	}
	const std::string Root = Argv[1], OutDir = Argv[2];
	const int Cars = Argc > 3 ? std::atoi(Argv[3]) : 400;
	const double Takt = Argc > 4 ? std::atof(Argv[4]) : 60.0;
	const int LoadAfter = Argc > 5 ? std::atoi(Argv[5]) : 300;
	const int Keep = Argc > 6 ? std::atoi(Argv[6]) : -1;
	const int DownB = Argc > 7 ? std::atoi(Argv[7]) : 0;    // 선적을 시작할 때 고장 낼 B 조 수 (AMR_FAULT 처럼 조 수에 따른 선적 시간을 잼)
	const double DownFor = (Argc > 8 ? std::atof(Argv[8]) : 3.0) * 3600.0;   // 고장 기간 (시간)
	const bool bDownFromEnd = Argc > 9 && std::atoi(Argv[9]) != 0;           // 1 이면 B 조를 끝 번호(B40)부터 고장 낸다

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
	Flow.Prefill(Keep, 0.0);
	// 공장마다 차가 나오는 시각. yard.cpp 와 같이 나머지 공장은 서로 엇갈리게 시작한다
	struct FOut
	{
		double T;
		int Source;
		long long Sequence;
	};
	std::vector<FOut> Outs;
	for (int S = 0; S < Flow.NumSources(); ++S)
	{
		const double Every = S == 0 ? Takt : Flow.Source(S).Takt;
		for (long long N = 0; (S == 0 ? 0.0 : 0.37 * S * Every) + N * Every < Cars * Takt; ++N)
		{
			Outs.push_back({(S == 0 ? 0.0 : 0.37 * S * Every) + N * Every, S, S * 100000000LL + N});
		}
	}
	std::stable_sort(Outs.begin(), Outs.end(), [](const FOut& A, const FOut& B) { return A.T < B.T; });

	std::unordered_map<long long, FCar> Info;
	std::vector<Twin::FYardEvent> Events;
	double TLoad = -1.0;
	for (const FOut& Out : Outs)
	{
		Flow.PumpLoading(Out.T, Events);
		if (LoadAfter > 0 && Out.Source == 0 && Out.Sequence == LoadAfter)
		{
			std::vector<Twin::FYardParked> Parked;
			Flow.Parked(Out.T, Parked);
			std::vector<Twin::FLoadCar> List;
			const int S1 = Flow.LoadShipIndex("S1"), S2 = Flow.LoadShipIndex("S2");      // 코어의 배 번호는 이름 순서가 아니다
			for (const Twin::FYardParked& P : Parked)
			{
				const int Rank = static_cast<int>(P.Sequence % 3);
				List.push_back({P.Sequence, Rank, Rank == 0 ? S1 : S2});
			}
			std::printf("선적 시작 t=%.0f s, 칸에 선 차 %d대 가운데 %d대를 싣는다\n", Out.T, static_cast<int>(List.size()), Flow.StartLoading(List, Out.T));
			TLoad = Out.T;
			// 고장은 그때 건다. SetPairDown 은 그 조가 고장이 끝날 때까지 새 일을 못 받게 하므로, 미리 걸면 주차가 멈춘다
			int Downed = 0;
			for (int K = 0; K < Flow.NumPairs() && Downed < DownB; ++K)
			{
				const int P = bDownFromEnd ? Flow.NumPairs() - 1 - K : K;
				if (Flow.PairHubId(P) == "B")
				{
					Flow.SetPairDown(P, Out.T, Out.T + DownFor);
					++Downed;
				}
			}
			if (DownB > 0)
			{
				std::printf("B 조 %d개를 %.0f s 부터 %.1f 시간 고장 냄\n", Downed, Out.T, DownFor / 3600.0);
			}
		}
		Twin::FParkingRequest Request;
		Request.Sequence = Out.Sequence;
		Request.Source = Out.Source;
		if (!Flow.Dispatch(Request, Out.T, nullptr, Events))
		{
			std::fprintf(stderr, "dispatch %lld failed\n", Out.Sequence);
			return 1;
		}
		FCar& Car = Info[Out.Sequence];
		Car.Source = Out.Source;
		Car.TOut = Out.T;
	}
	double End = Cars * Takt;
	while (LoadAfter > 0 && Flow.NumQueued() > 0 && End < Cars * Takt + 4000000.0)
	{
		End += 60.0;
		Flow.PumpLoading(End, Events);
	}

	// 사건으로 차마다 시각을 채운다. 옮겨 세운 차는 처음 주차와 마지막 선적만 남긴다
	double Last = 0.0;
	for (const Twin::FYardEvent& E : Events)
	{
		auto It = Info.find(E.Sequence);
		if (It == Info.end())
		{
			continue;
		}
		FCar& Car = It->second;
		switch (E.Type)
		{
		case Twin::EYardEvent::Handover: Car.THandover = Car.THandover < 0 ? E.T : Car.THandover; break;
		case Twin::EYardEvent::Parked:
			if (Car.TParked < 0)
			{
				Car.TParked = E.T;
				Car.Slot = E.Slot;
				Car.FirstSlot = E.Slot;
			}
			break;
		case Twin::EYardEvent::LoadStart: Car.TLoadStart = E.T; Car.Slot = E.Slot >= 0 ? E.Slot : Car.Slot; break;
		case Twin::EYardEvent::Loaded: Car.TLoaded = E.T; Car.Ship = E.Ship; Last = std::max(Last, E.T); break;
		default: break;
		}
	}
	// 갑판 높이: 내려진 직후의 자리를 본다
	std::vector<Twin::FYardParked> Now;
	for (auto& KV : Info)
	{
		FCar& Car = KV.second;
		if (Car.TLoaded < 0)
		{
			continue;
		}
		Flow.Parked(Car.TLoaded + 1.0, Now);
		for (const Twin::FYardParked& P : Now)
		{
			if (P.Sequence == KV.first && P.Slot < 0)
			{
				Car.Z = P.Z;
				break;
			}
		}
	}

	// core_cars.csv
	std::string Csv = "seq,factory,t_out,t_handover,t_parked,lot,slot_parked,slot,t_load_start,t_loaded,ship,deck_z\n";
	std::vector<long long> Seqs;
	for (const auto& KV : Info)
	{
		Seqs.push_back(KV.first);
	}
	std::sort(Seqs.begin(), Seqs.end(), [&Info](long long A, long long B) { return Info[A].TOut < Info[B].TOut; });
	char Line[320];
	for (long long S : Seqs)
	{
		const FCar& C = Info[S];
		const char* Lot = C.Slot >= 0 ? Log.Slots()[static_cast<size_t>(C.Slot)].Lot.c_str() : "";
		const char* Id = C.Slot >= 0 ? Log.Slots()[static_cast<size_t>(C.Slot)].Id.c_str() : "";
		const char* First = C.FirstSlot >= 0 ? Log.Slots()[static_cast<size_t>(C.FirstSlot)].Id.c_str() : "";
		std::snprintf(Line, sizeof(Line), "%lld,%s,%.1f,%.1f,%.1f,%s,%s,%s,%.1f,%.1f,%s,%.2f\n", S, Flow.Source(C.Source).Id.c_str(), C.TOut, C.THandover, C.TParked, Lot, First, Id,
			C.TLoadStart, C.TLoaded, C.Ship >= 0 ? Flow.LoadShipId(C.Ship).c_str() : "", C.Z);
		Csv += Line;
	}
	std::ofstream(OutDir + "/core_cars.csv", std::ios::binary) << Csv;

	// 공장별 이동 시간 (공장을 나와서 인계 자리까지, 칸에 설 때까지)
	std::printf("\n[공장에서 칸까지] 공장 대수 | 인계까지 평균 최대 | 주차까지 평균 최대 (초)\n");
	for (int S = 0; S < Flow.NumSources(); ++S)
	{
		std::vector<double> H, P;
		for (const auto& KV : Info)
		{
			if (KV.second.Source == S && KV.second.TParked >= 0)
			{
				H.push_back(KV.second.THandover - KV.second.TOut);
				P.push_back(KV.second.TParked - KV.second.TOut);
			}
		}
		std::printf("  %s %4zu | %6.0f %6.0f | %6.0f %6.0f\n", Flow.Source(S).Id.c_str(), P.size(), Mean(H), H.empty() ? 0.0 : *std::max_element(H.begin(), H.end()),
			Mean(P), P.empty() ? 0.0 : *std::max_element(P.begin(), P.end()));
	}

	if (TLoad >= 0)
	{
		// 배·층마다: 칸에서 들려 갑판에 내려지기까지, 같은 배·층에 잇달아 내려진 간격
		std::map<std::pair<int, long long>, std::vector<double>> Cycle, Gap;
		std::map<int, std::vector<double>> PerShip;
		for (const auto& KV : Info)
		{
			const FCar& C = KV.second;
			if (C.TLoaded >= 0 && C.TLoadStart >= 0)
			{
				const std::pair<int, long long> Key(C.Ship, std::llround(C.Z * 10.0));
				Cycle[Key].push_back(C.TLoaded - C.TLoadStart);
				Gap[Key].push_back(C.TLoaded);
				PerShip[C.Ship].push_back(C.TLoaded);
			}
		}
		std::printf("\n[선적] 배 갑판높이(m) 대수 | 들려서 내려지기까지 평균 중앙 (초) | 같은 배·층 간격 중앙 (초)\n");
		for (auto& KV : Cycle)
		{
			std::vector<double>& T = Gap[KV.first];
			std::sort(T.begin(), T.end());
			std::vector<double> D;
			for (size_t I = 1; I < T.size(); ++I)
			{
				D.push_back(T[I] - T[I - 1]);
			}
			std::printf("  %s %6.1f %4zu | %6.0f %6.0f | %6.0f\n", Flow.LoadShipId(KV.first.first).c_str(), KV.first.second / 10.0, KV.second.size(), Mean(KV.second), Median(KV.second), Median(D));
		}
		for (auto& KV : PerShip)
		{
			std::sort(KV.second.begin(), KV.second.end());
			std::printf("  %s 합계 %zu대, 첫 차 %.0f s, 마지막 %.0f s, 대당 %.0f s\n", Flow.LoadShipId(KV.first).c_str(), KV.second.size(), KV.second.front(), KV.second.back(),
				KV.second.size() > 1 ? (KV.second.back() - KV.second.front()) / static_cast<double>(KV.second.size() - 1) : 0.0);
		}
		std::printf("  선적 시작 %.0f s, 마지막 %.0f s (%.1f 시간), 실은 차 %d, 남은 차 %d, 옮겨 세움 %d, 차례 어김 %d, 배 비움 %d\n", TLoad, Last, (Last - TLoad) / 3600.0,
			Flow.NumLoads(), Flow.NumQueued(), Flow.NumRehandles(), Flow.NumOutOfOrder(), Flow.NumVoyages());
	}
	std::printf("-> %s/core_cars.csv\n", OutDir.c_str());
	return 0;
}
