#include "TwinWalk.h"

#include <algorithm>
#include <cmath>
#include <queue>

namespace Twin
{
namespace
{
const double WalkCell = 0.25;
const double WalkMargin = 14.0;                            // 건물 밖으로 격자를 넓히는 폭 (m)
const double BodyRadius = 0.35;                            // 작업자 반지름과 여유
const double BodyZLo = 0.25, BodyZHi = 1.9;                // 이 높이에 걸리는 물체만 장애물로 본다
const double DoorHalf = 0.55;                              // 비상구 문 폭의 절반에서 몸 반지름을 뺀 값
const double DoorOut = 1.8;                                // 문을 나와 일단 향하는 지점 (벽에서 m)
const double AssemblyOut = 9.0;                            // 집결지 중심 (벽에서 m)

struct FPt
{
	double X, Y;
};

double Cross(const FPt& O, const FPt& A, const FPt& B)
{
	return (A.X - O.X) * (B.Y - O.Y) - (A.Y - O.Y) * (B.X - O.X);
}

// 볼록 껍질 (반시계 방향)
void ConvexHull2D(std::vector<FPt>& Pts, std::vector<FPt>& Out)
{
	std::sort(Pts.begin(), Pts.end(), [](const FPt& A, const FPt& B) { return A.X < B.X || (A.X == B.X && A.Y < B.Y); });
	Out.clear();
	for (int Pass = 0; Pass < 2; ++Pass)
	{
		const size_t Base = Out.size();
		for (size_t I = 0; I < Pts.size(); ++I)
		{
			const FPt& P = Pass == 0 ? Pts[I] : Pts[Pts.size() - 1 - I];
			while (Out.size() >= Base + 2 && Cross(Out[Out.size() - 2], Out[Out.size() - 1], P) <= 0.0)
			{
				Out.pop_back();
			}
			Out.push_back(P);
		}
		Out.pop_back();
	}
}

double SegDist2(double PX, double PY, const FPt& A, const FPt& B)
{
	const double DX = B.X - A.X, DY = B.Y - A.Y;
	const double L2 = DX * DX + DY * DY;
	double F = L2 > 0.0 ? ((PX - A.X) * DX + (PY - A.Y) * DY) / L2 : 0.0;
	F = std::min(1.0, std::max(0.0, F));
	const double QX = A.X + DX * F - PX, QY = A.Y + DY * F - PY;
	return QX * QX + QY * QY;
}

// 다각형에서 Radius 안쪽에 중심이 있는 칸을 막는다
void BlockPolygon(FWalkGrid& Grid, const std::vector<FPt>& Poly, double Radius)
{
	if (Poly.empty())
	{
		return;
	}
	double LoX = Poly[0].X, HiX = Poly[0].X, LoY = Poly[0].Y, HiY = Poly[0].Y;
	for (const FPt& P : Poly)
	{
		LoX = std::min(LoX, P.X);
		HiX = std::max(HiX, P.X);
		LoY = std::min(LoY, P.Y);
		HiY = std::max(HiY, P.Y);
	}
	const int IX0 = std::max(0, static_cast<int>(std::floor((LoX - Radius - Grid.X0) / Grid.Cell)));
	const int IX1 = std::min(Grid.NX - 1, static_cast<int>(std::floor((HiX + Radius - Grid.X0) / Grid.Cell)));
	const int IY0 = std::max(0, static_cast<int>(std::floor((LoY - Radius - Grid.Y0) / Grid.Cell)));
	const int IY1 = std::min(Grid.NY - 1, static_cast<int>(std::floor((HiY + Radius - Grid.Y0) / Grid.Cell)));
	const size_t N = Poly.size();
	for (int IY = IY0; IY <= IY1; ++IY)
	{
		for (int IX = IX0; IX <= IX1; ++IX)
		{
			const size_t Cell = static_cast<size_t>(Grid.Index(IX, IY));
			if (Grid.Blocked[Cell])
			{
				continue;
			}
			const double PX = Grid.CenterX(IX), PY = Grid.CenterY(IY);
			bool bInside = N >= 3;
			double Best = 1e18;
			for (size_t K = 0; K < N; ++K)
			{
				const FPt& A = Poly[K];
				const FPt& B = Poly[(K + 1) % N];
				if (N >= 3 && (B.X - A.X) * (PY - A.Y) - (B.Y - A.Y) * (PX - A.X) < 0.0)
				{
					bInside = false;
				}
				Best = std::min(Best, SegDist2(PX, PY, A, B));
			}
			if (bInside || Best <= Radius * Radius)
			{
				Grid.Blocked[Cell] = 1;
			}
		}
	}
}

// 작업자마다 다르지만 실행할 때마다 같은 값 (0..1)
double Jitter(int Index, int Salt)
{
	unsigned H = static_cast<unsigned>(Index) * 2654435761u + static_cast<unsigned>(Salt) * 40503u + 12345u;
	H ^= H >> 13;
	H *= 2246822519u;
	H ^= H >> 16;
	return static_cast<double>(H % 10000u) / 10000.0;
}

struct FNode
{
	float D;
	int Cell;
	bool operator<(const FNode& O) const { return D > O.D; }
};

const int NX8[8] = {1, -1, 0, 0, 1, 1, -1, -1};
const int NY8[8] = {0, 0, 1, -1, 1, -1, 1, -1};
}

bool FWalkGrid::Clear(double AX, double AY, double BX, double BY) const
{
	const double Len = std::hypot(BX - AX, BY - AY);
	const int Steps = std::max(1, static_cast<int>(std::ceil(Len / (Cell * 0.5))));
	for (int I = 0; I <= Steps; ++I)
	{
		const double F = static_cast<double>(I) / Steps;
		const int IX = static_cast<int>(std::floor((AX + (BX - AX) * F - X0) / Cell));
		const int IY = static_cast<int>(std::floor((AY + (BY - AY) * F - Y0) / Cell));
		if (!Inside(IX, IY) || Blocked[static_cast<size_t>(Index(IX, IY))])
		{
			return false;
		}
	}
	return true;
}

void FEvacuation::Plan(const FScene& Scene, const FFrame& Frame, double T)
{
	Routes.clear();
	Stranded = 0;
	Elapsed = 0.0;

	// 1. 격자와 장애물
	Grid.Cell = WalkCell;
	Grid.X0 = -WalkMargin;
	Grid.Y0 = -WalkMargin;
	Grid.NX = static_cast<int>(std::ceil((Scene.SizeX() + 2.0 * WalkMargin) / Grid.Cell));
	Grid.NY = static_cast<int>(std::ceil((Scene.SizeY() + 2.0 * WalkMargin) / Grid.Cell));
	const size_t NumCells = static_cast<size_t>(Grid.NX) * static_cast<size_t>(Grid.NY);
	Grid.Blocked.assign(NumCells, 0);
	Grid.Dist.assign(NumCells, -1.0f);
	for (int IY = 0; IY < Grid.NY; ++IY)
	{
		for (int IX = 0; IX < Grid.NX; ++IX)
		{
			const double X = Grid.CenterX(IX), Y = Grid.CenterY(IY);
			if (X < BodyRadius || Y < BodyRadius || X > Scene.SizeX() - BodyRadius || Y > Scene.SizeY() - BodyRadius)
			{
				Grid.Blocked[static_cast<size_t>(Grid.Index(IX, IY))] = 1;       // 벽과 건물 밖
			}
		}
	}
	std::vector<FPt> Pts, Poly;
	const std::vector<FSlot>& Slots = Scene.Slots();
	for (size_t S = 0; S < Slots.size(); ++S)
	{
		const FSlotState& State = Frame.Slots[S];
		if (!State.bVisible || Scene.Groups()[static_cast<size_t>(Slots[S].Group)].Kind == EGroupKind::Worker)
		{
			continue;
		}
		const FMat4& W = State.World;
		for (const FHull& Hull : Scene.Hulls(Slots[S]))
		{
			Pts.clear();
			double ZLo = 1e18, ZHi = -1e18;
			for (const FVec3& V : Hull.Points)
			{
				const double LZ = V.Z * State.ScaleZ;
				const double Z = W.M[2][0] * V.X + W.M[2][1] * V.Y + W.M[2][2] * LZ + W.M[2][3];
				ZLo = std::min(ZLo, Z);
				ZHi = std::max(ZHi, Z);
				Pts.push_back(FPt{
					W.M[0][0] * V.X + W.M[0][1] * V.Y + W.M[0][2] * LZ + W.M[0][3],
					W.M[1][0] * V.X + W.M[1][1] * V.Y + W.M[1][2] * LZ + W.M[1][3]});
			}
			if (ZHi < BodyZLo || ZLo > BodyZHi || Pts.empty())
			{
				continue;
			}
			ConvexHull2D(Pts, Poly);
			BlockPolygon(Grid, Poly, BodyRadius);
		}
	}

	// 2. 비상구를 뚫고 거기서부터 거리를 퍼뜨린다
	const std::vector<FExit>& Exits = Scene.Exits();
	std::vector<FPt> Outer(Exits.size()), Normal(Exits.size());
	std::vector<int> Source(NumCells, -1);
	std::priority_queue<FNode> Queue;
	for (size_t E = 0; E < Exits.size(); ++E)
	{
		const FExit& Ex = Exits[E];
		FPt N{0.0, 0.0};
		if (Ex.Wall == 'W') { N.X = -1.0; }
		else if (Ex.Wall == 'E') { N.X = 1.0; }
		else if (Ex.Wall == 'S') { N.Y = -1.0; }
		else { N.Y = 1.0; }
		Normal[E] = N;
		Outer[E] = FPt{Ex.X + N.X * DoorOut, Ex.Y + N.Y * DoorOut};
		for (double D = -1.0; D <= DoorOut + 0.5; D += Grid.Cell * 0.5)
		{
			for (double U = -DoorHalf; U <= DoorHalf; U += Grid.Cell * 0.5)
			{
				const int IX = static_cast<int>(std::floor((Ex.X + N.X * D - N.Y * U - Grid.X0) / Grid.Cell));
				const int IY = static_cast<int>(std::floor((Ex.Y + N.Y * D + N.X * U - Grid.Y0) / Grid.Cell));
				if (Grid.Inside(IX, IY))
				{
					Grid.Blocked[static_cast<size_t>(Grid.Index(IX, IY))] = 0;
				}
			}
		}
		const int IX = static_cast<int>(std::floor((Outer[E].X - Grid.X0) / Grid.Cell));
		const int IY = static_cast<int>(std::floor((Outer[E].Y - Grid.Y0) / Grid.Cell));
		if (Grid.Inside(IX, IY))
		{
			const int Cell = Grid.Index(IX, IY);
			Grid.Dist[static_cast<size_t>(Cell)] = 0.0f;
			Source[static_cast<size_t>(Cell)] = static_cast<int>(E);
			Queue.push(FNode{0.0f, Cell});
		}
	}
	const float Diag = static_cast<float>(Grid.Cell * 1.41421356);
	const float Straight = static_cast<float>(Grid.Cell);
	while (!Queue.empty())
	{
		const FNode Node = Queue.top();
		Queue.pop();
		if (Node.D > Grid.Dist[static_cast<size_t>(Node.Cell)])
		{
			continue;
		}
		const int CX = Node.Cell % Grid.NX, CY = Node.Cell / Grid.NX;
		for (int K = 0; K < 8; ++K)
		{
			const int IX = CX + NX8[K], IY = CY + NY8[K];
			if (!Grid.Inside(IX, IY) || Grid.Blocked[static_cast<size_t>(Grid.Index(IX, IY))])
			{
				continue;
			}
			if (K >= 4 && (Grid.Blocked[static_cast<size_t>(Grid.Index(IX, CY))] || Grid.Blocked[static_cast<size_t>(Grid.Index(CX, IY))]))
			{
				continue;                                  // 모서리를 비스듬히 스치지 않는다
			}
			const float D = Node.D + (K >= 4 ? Diag : Straight);
			float& Cur = Grid.Dist[static_cast<size_t>(Grid.Index(IX, IY))];
			if (Cur < 0.0f || D < Cur)
			{
				Cur = D;
				Source[static_cast<size_t>(Grid.Index(IX, IY))] = Source[static_cast<size_t>(Node.Cell)];
				Queue.push(FNode{D, Grid.Index(IX, IY)});
			}
		}
	}

	// 3. 작업자별 경로
	const int NumWorkers = Scene.NumWorkers();
	Routes.resize(static_cast<size_t>(NumWorkers));
	std::vector<FPt> Path, Trimmed;
	for (int I = 0; I < NumWorkers; ++I)
	{
		FRoute& Route = Routes[static_cast<size_t>(I)];
		Route.Start = Scene.LineWorkerPose(I, T);
		Route.Start.bWalking = false;
		Route.Delay = 1.0 + 2.5 * Jitter(I, 1);
		Route.Speed = 1.9 + 0.6 * Jitter(I, 2);
		Route.EndYaw = Route.Start.Yaw;
		const FPt Start{Route.Start.X, Route.Start.Y};

		// 출발점에서 가장 가까운, 비상구까지 길이 있는 칸
		const int SX = static_cast<int>(std::floor((Start.X - Grid.X0) / Grid.Cell));
		const int SY = static_cast<int>(std::floor((Start.Y - Grid.Y0) / Grid.Cell));
		int Best = -1;
		double BestD2 = 1e18;
		for (int R = 0; R <= 40 && (Best < 0 || (R - 1) * Grid.Cell * (R - 1) * Grid.Cell < BestD2); ++R)
		{
			for (int DY = -R; DY <= R; ++DY)
			{
				for (int DX = -R; DX <= R; ++DX)
				{
					if (std::max(std::abs(DX), std::abs(DY)) != R || !Grid.Inside(SX + DX, SY + DY))
					{
						continue;
					}
					const int Cell = Grid.Index(SX + DX, SY + DY);
					if (Grid.Dist[static_cast<size_t>(Cell)] < 0.0f)
					{
						continue;
					}
					const double EX = Grid.CenterX(SX + DX) - Start.X, EY = Grid.CenterY(SY + DY) - Start.Y;
					if (EX * EX + EY * EY < BestD2)
					{
						BestD2 = EX * EX + EY * EY;
						Best = Cell;
					}
				}
			}
		}
		if (Best < 0)
		{
			++Stranded;                                    // 길이 없으면 제자리에 남는다
			continue;
		}
		Route.Snap = std::sqrt(BestD2);
		Route.Exit = Source[static_cast<size_t>(Best)];

		// 거리가 줄어드는 쪽으로 내려간다
		Path.clear();
		Path.push_back(Start);
		int Cell = Best;
		while (true)
		{
			const int CX = Cell % Grid.NX, CY = Cell / Grid.NX;
			Path.push_back(FPt{Grid.CenterX(CX), Grid.CenterY(CY)});
			const float Here = Grid.Dist[static_cast<size_t>(Cell)];
			if (Here <= 0.0f)
			{
				break;
			}
			int Next = -1;
			float NextD = Here;
			for (int K = 0; K < 8; ++K)
			{
				const int IX = CX + NX8[K], IY = CY + NY8[K];
				if (!Grid.Inside(IX, IY))
				{
					continue;
				}
				const float D = Grid.Dist[static_cast<size_t>(Grid.Index(IX, IY))];
				if (D < 0.0f || D >= NextD)
				{
					continue;
				}
				if (K >= 4 && (Grid.Blocked[static_cast<size_t>(Grid.Index(IX, CY))] || Grid.Blocked[static_cast<size_t>(Grid.Index(CX, IY))]))
				{
					continue;
				}
				NextD = D;
				Next = Grid.Index(IX, IY);
			}
			if (Next < 0)
			{
				break;
			}
			Cell = Next;
		}

		// 꺾이는 곳만 남긴다. 첫 구간은 장애물 옆에서 빠져나오는 길이라 그대로 둔다.
		Trimmed.clear();
		Trimmed.push_back(Path[0]);
		size_t At = 1;
		Trimmed.push_back(Path[At]);
		while (At + 1 < Path.size())
		{
			size_t Reach = At + 1;
			for (size_t J = Path.size() - 1; J > At + 1; --J)
			{
				if (Grid.Clear(Path[At].X, Path[At].Y, Path[J].X, Path[J].Y))
				{
					Reach = J;
					break;
				}
			}
			Trimmed.push_back(Path[Reach]);
			At = Reach;
		}

		// 문밖에서는 집결지의 자기 자리로 간다
		if (Route.Exit >= 0)
		{
			const size_t E = static_cast<size_t>(Route.Exit);
			int Order = 0;
			for (int J = 0; J < I; ++J)
			{
				Order += Routes[static_cast<size_t>(J)].Exit == Route.Exit ? 1 : 0;
			}
			const double Ring = 0.9 * std::sqrt(static_cast<double>(Order) + 0.5);
			const double Angle = 2.39996323 * Order;
			const FPt Center{Exits[E].X + Normal[E].X * AssemblyOut, Exits[E].Y + Normal[E].Y * AssemblyOut};
			Trimmed.push_back(FPt{Center.X + Ring * std::cos(Angle), Center.Y + Ring * std::sin(Angle)});
			Route.EndYaw = std::atan2(-Normal[E].Y, -Normal[E].X) * 180.0 / 3.14159265358979323846;
		}

		double Sum = 0.0;
		for (size_t K = 0; K < Trimmed.size(); ++K)
		{
			if (K > 0)
			{
				const double Step = std::hypot(Trimmed[K].X - Trimmed[K - 1].X, Trimmed[K].Y - Trimmed[K - 1].Y);
				if (Step < 1e-6)
				{
					continue;
				}
				Sum += Step;
			}
			Route.Points.push_back(Trimmed[K].X);
			Route.Points.push_back(Trimmed[K].Y);
			Route.Along.push_back(Sum);
		}
	}
}

bool FEvacuation::WorkerPose(int Worker, FWorkerPose& Out) const
{
	if (Worker < 0 || Worker >= static_cast<int>(Routes.size()))
	{
		return false;
	}
	const FRoute& Route = Routes[static_cast<size_t>(Worker)];
	Out = Route.Start;
	const double Walked = (Elapsed - Route.Delay) * Route.Speed;
	if (Walked <= 0.0 || Route.Along.size() < 2)
	{
		return true;                                       // 아직 반응 전이거나 길이 없음
	}
	Out.Pose = -1;
	const size_t Last = Route.Along.size() - 1;
	if (Walked >= Route.Along[Last])
	{
		Out.X = Route.Points[Last * 2];
		Out.Y = Route.Points[Last * 2 + 1];
		Out.Yaw = Route.EndYaw;
		return true;
	}
	size_t K = 1;
	while (K < Last && Route.Along[K] < Walked)
	{
		++K;
	}
	const double F = (Walked - Route.Along[K - 1]) / (Route.Along[K] - Route.Along[K - 1]);
	const double AX = Route.Points[(K - 1) * 2], AY = Route.Points[(K - 1) * 2 + 1];
	const double BX = Route.Points[K * 2], BY = Route.Points[K * 2 + 1];
	Out.X = AX + (BX - AX) * F;
	Out.Y = AY + (BY - AY) * F;
	Out.Yaw = std::atan2(BY - AY, BX - AX) * 180.0 / 3.14159265358979323846;
	Out.bWalking = true;
	Out.Stride = Walked;
	return true;
}

double FEvacuation::LastArrival() const
{
	double Last = 0.0;
	for (const FRoute& Route : Routes)
	{
		if (Route.Exit >= 0)
		{
			Last = std::max(Last, Route.ArrivalTime());
		}
	}
	return Last;
}

int FEvacuation::NumArrived() const
{
	int N = 0;
	for (const FRoute& Route : Routes)
	{
		N += (Route.Exit >= 0 && Elapsed >= Route.ArrivalTime()) ? 1 : 0;
	}
	return N;
}
}
