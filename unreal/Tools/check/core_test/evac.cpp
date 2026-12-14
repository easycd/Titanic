// 여러 시각에 대피 경로를 세워 보고, 길이 없는 작업자와 장애물을 지나는 경로를 찾는다.
#include "TwinWalk.h"

#include <cmath>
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
	if (Argc < 3)
	{
		std::fprintf(stderr, "usage: evac <repo root> <t> [t ...] [--dump file]\n");
		return 2;
	}
	const std::string Root = Argv[1];
	Twin::FScene Scene;
	std::string Error;
	if (!Scene.Load(ReadFile(Root + "/Content/Data/layout.json"), ReadFile(Root + "/Content/Data/assets.json"), Error))
	{
		std::fprintf(stderr, "load failed: %s\n", Error.c_str());
		return 1;
	}
	int Bad = 0;
	Twin::FFrame Frame;
	Twin::FEvacuation Evac;
	for (int A = 2; A < Argc; ++A)
	{
		if (std::string(Argv[A]) == "--dump" && A + 1 < Argc)
		{
			// 마지막으로 세운 계획의 격자와 경로를 그림용으로 남긴다
			std::ofstream Out(Argv[++A]);
			const Twin::FWalkGrid& G = Evac.GetGrid();
			Out << G.NX << " " << G.NY << " " << G.X0 << " " << G.Y0 << " " << G.Cell << "\n";
			for (int IY = 0; IY < G.NY; ++IY)
			{
				for (int IX = 0; IX < G.NX; ++IX)
				{
					const size_t C = static_cast<size_t>(G.Index(IX, IY));
					Out << (G.Blocked[C] ? '#' : (G.Dist[C] < 0.0f ? '?' : '.'));
				}
				Out << "\n";
			}
			for (const Twin::FRoute& R : Evac.GetRoutes())
			{
				Out << "R";
				for (const double V : R.Points)
				{
					Out << " " << V;
				}
				Out << "\n";
			}
			continue;
		}
		const double T = std::atof(Argv[A]);
		Scene.Evaluate(T, Frame);
		Evac.Plan(Scene, Frame, T);
		const Twin::FWalkGrid& G = Evac.GetGrid();
		double MaxSnap = 0.0, MaxLen = 0.0;
		int Crossing = 0;
		for (size_t W = 0; W < Evac.GetRoutes().size(); ++W)
		{
			const Twin::FRoute& R = Evac.GetRoutes()[W];
			if (R.Exit < 0)
			{
				std::printf("  t=%.1f 작업자 %zu: 비상구까지 길 없음\n", T, W);
				continue;
			}
			MaxSnap = std::max(MaxSnap, R.Snap);
			MaxLen = std::max(MaxLen, R.Length());
			if (R.Snap > 1.5)
			{
				std::printf("  t=%.1f 작업자 %zu: 걸을 수 있는 칸까지 %.2f m\n", T, W, R.Snap);
				++Bad;
			}
			// 첫 구간(빠져나오는 길)과 마지막 구간(문밖) 사이는 막힌 칸을 지나면 안 된다
			const size_t N = R.Along.size();
			for (size_t K = 2; K + 1 < N; ++K)
			{
				if (!G.Clear(R.Points[(K - 1) * 2], R.Points[(K - 1) * 2 + 1], R.Points[K * 2], R.Points[K * 2 + 1]))
				{
					++Crossing;
				}
			}
		}
		Bad += Evac.NumStranded() + Crossing;
		std::printf("t=%.1f: 작업자 %zu명, 길 없음 %d, 막힌 칸 통과 %d, 최대 이탈 %.2f m, 최장 경로 %.1f m, 전원 도착 %.1f s\n",
			T, Evac.GetRoutes().size(), Evac.NumStranded(), Crossing, MaxSnap, MaxLen, Evac.LastArrival());
	}
	std::printf(Bad == 0 ? "대피 경로 문제 없음\n" : "문제 %d건\n", Bad);
	return Bad == 0 ? 0 : 1;
}
