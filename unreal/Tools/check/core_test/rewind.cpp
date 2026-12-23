// 되감기 시험: 저장해 둔 상태에서 이어 계산한 결과가 처음부터 계산한 결과와 같은지 엔진 없이 본다.
//
//   rewind <unreal 폴더> <to_yardsim 단계 폴더> [끝 시각(시간), 기본 78] [결과를 쓸 파일]
//
// backend/yardsim 의 FSim(ATwinFactory 의 기록 차례를 옮긴 것)을 그대로 쓴다. 차량 기록 CSV 셋과 로봇 일, 출구 대기, 선적 줄,
// 로봇·차·셔틀의 자리(Evaluate)를 모두 이어 붙인 글이 글자까지 같아야 한다. 하나라도 다르면 1 로 끝난다.
#define main YardsimMain
#include "../../../../backend/yardsim/yardsim.cpp"
#undef main

#include <chrono>
#include <new>

namespace
{
size_t LiveBytes = 0;
}

void* operator new(size_t N)
{
	size_t* P = static_cast<size_t*>(std::malloc(N + 16));
	if (!P)
	{
		throw std::bad_alloc();
	}
	*P = N;
	LiveBytes += N;
	return P + 2;
}

void operator delete(void* P) noexcept
{
	if (P)
	{
		size_t* Q = static_cast<size_t*>(P) - 2;
		LiveBytes -= *Q;
		std::free(Q);
	}
}

void operator delete(void* P, size_t) noexcept { operator delete(P); }

namespace
{
double Clock()
{
	return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

// ATwinFactory::FSaved 와 같은 것
struct FSaved
{
	double T = 0.0;
	FVehicleLog Log;
	FYardFlow Flow;
	std::deque<FYardEvent> Events;
	std::unordered_map<long long, int> VehicleOf;
	std::vector<long long> SeqOfVehicle, SourceNext, SourceFirst;
	std::vector<FDelay> Delays;
	std::vector<FOps> Ops;
	std::vector<std::set<long long>> ShipCars;
	std::unordered_map<std::string, int> Overrides;
	int OverrideMisses = 0;
	long long PlanBase = 0, SeqIn = 0, SeqOff = 0;
	double SourceStart = 0.0;
};

FSaved Save(const FSim& S, double T)
{
	FSaved V{T, S.Log, S.Flow, S.Events, S.VehicleOf, S.SeqOfVehicle, S.SourceNext, S.SourceFirst, S.Delays, S.Ops, S.ShipCars, S.Overrides,
		S.OverrideMisses, S.PlanBase, S.SeqIn, S.SeqOff, S.SourceStart};
	V.Flow.Pack();
	return V;
}

void Restore(FSim& S, const FSaved& V)
{
	S.Now = V.T;
	S.Log = V.Log;
	S.Flow = V.Flow;                                        // 칸 목록 포인터는 S.Log 안의 것 그대로다
	S.Flow.Unpack();
	S.Events = V.Events;
	S.VehicleOf = V.VehicleOf;
	S.SeqOfVehicle = V.SeqOfVehicle;
	S.SourceNext = V.SourceNext;
	S.SourceFirst = V.SourceFirst;
	S.Delays = V.Delays;
	S.Ops = V.Ops;
	S.ShipCars = V.ShipCars;
	S.Overrides = V.Overrides;
	S.OverrideMisses = V.OverrideMisses;
	S.PlanBase = V.PlanBase;
	S.SeqIn = V.SeqIn;
	S.SeqOff = V.SeqOff;
	S.SourceStart = V.SourceStart;
}

template <typename T> void Put(std::string& Out, const T& V)
{
	Out.append(reinterpret_cast<const char*>(&V), sizeof(V));
}

// 지금 상태에서 밖으로 보이는 모든 것
std::string Print(const FSim& S)
{
	std::string Out = S.Log.VehiclesCsv() + S.Log.EventsCsv() + S.Log.SlotsCsv();
	std::vector<FMoveRow> Moves;
	S.Flow.MoveRows(0.0, 1e12, Moves);
	for (const FMoveRow& M : Moves)
	{
		char Row[256];
		std::snprintf(Row, sizeof(Row), "%lld %d %d %d %.17g %.17g\n", static_cast<long long>(M.Sequence), M.Kind, M.Pair, M.From, M.TStart, M.TFree);
		Out += Row;
	}
	std::vector<FExitWait> Waits;
	S.Flow.ExitWaits(0.0, 1e12, Waits);
	for (const FExitWait& W : Waits)
	{
		Put(Out, W.Sequence);
		Put(Out, W.TOff);
		Put(Out, W.TDepart);
	}
	for (const FLoadStall& L : S.Flow.LoadStalls())
	{
		Put(Out, L.T);
		Put(Out, L.Why);
		Put(Out, L.Queued);
	}
	FYardTotals Totals;
	S.Flow.Totals(0.0, S.Now, Totals);
	char Row[256];
	std::snprintf(Row, sizeof(Row), "%.17g %.17g %.17g %.17g\n%d %d %d %d %d %d %d\n", Totals.ExitWaitAvgS, Totals.ExitWaitMaxS, Totals.RelocWorkS, Totals.RobotDistanceM,
		S.Flow.NumRehandles(), S.Flow.NumOutOfOrder(), S.Flow.NumRelocated(), S.Flow.NumRelocSkipped(), S.Flow.NumRelocQueued(), S.Flow.NumQueued(), S.OverrideMisses);
	Out += Row;
	FYardFrame Frame;
	S.Flow.Evaluate(S.Now, Frame);
	const auto Body = [&Out](const FYardBody& B)
	{
		Put(Out, B.X);
		Put(Out, B.Y);
		Put(Out, B.Z);
		Put(Out, B.Yaw);
		Put(Out, B.bVisible);
	};
	for (const FYardCarState& C : Frame.Cars)
	{
		Put(Out, C.Sequence);
		Body(C);
	}
	for (const FYardRobotState& R : Frame.Robots)
	{
		Body(R);
	}
	for (const FYardBody& B : Frame.Shuttles)
	{
		Body(B);
	}
	for (const FYardDriverState& D : Frame.Drivers)
	{
		Body(D);
	}
	return Out;
}

int Bad = 0;

void Same(const char* Name, const std::string& A, const std::string& B)
{
	size_t At = 0;
	while (At < A.size() && At < B.size() && A[At] == B[At])
	{
		++At;
	}
	const bool bOk = A == B;
	Bad += bOk ? 0 : 1;
	std::printf("  %s %s (%zu바이트%s)\n", bOk ? "같음" : "다름", Name, A.size(), bOk ? "" : (", 다른 곳 " + std::to_string(At)).c_str());
}

int Test(int Argc, char** Argv)
{
	const std::string Unreal = Argv[1], Dir = Argv[2];
	const double End = (Argc > 3 ? std::atof(Argv[3]) : 78.0) * 3600.0;
	FLevel Level;
	Level.Load(Dir);
	std::printf("%s\n", Dir.c_str());

	const double Began = Clock();
	FSim A;                                                 // 처음부터 한 번에
	A.Load(Unreal, "");
	A.Seek(Level.BaseS);
	FRun RunA(A, Level);
	RunA.Begin();
	A.Seek(End);
	const std::string Want = Print(A);
	std::printf("  처음부터 끝까지 %.1f 초\n", Clock() - Began);
	if (Argc > 4)
	{
		WriteFile(Argv[4], Want);                          // 코어를 고치기 전후를 견줄 때
	}

	// 같은 길을 가면서 한 시간마다와 적용 직전에 저장한다
	FSim S;
	S.Load(Unreal, "");
	std::deque<FSaved> Kept;                               // vector 는 늘어날 때 저장본을 모두 다시 복사한다
	std::vector<double> Cost;
	std::vector<size_t> Bytes;
	double Next = 0.0;
	S.BeforeStep = [&](double T)
	{
		if (T >= Next)
		{
			const double Mark = std::floor(T / 3600.0) * 3600.0;
			const size_t Before = LiveBytes;
			const double T0 = Clock();
			Kept.push_back(Save(S, Mark));
			Cost.push_back((Clock() - T0) * 1000.0);
			Bytes.push_back(LiveBytes - Before);
			Next = Mark + 3600.0;
		}
	};
	S.Seek(Level.BaseS);
	const size_t PreApply = Kept.size();
	Kept.push_back(Save(S, S.Now));
	const std::string AtBase = Print(S);
	FRun Run(S, Level);
	Run.Begin();
	S.Seek(End);
	Same("저장하며 끝까지", Want, Print(S));
	S.BeforeStep = nullptr;
	for (size_t I = 0; I < Cost.size(); I += 12)
	{
		std::printf("  저장 %zu시: %.1f ms, %.1f MB\n", I, Cost[I], static_cast<double>(Bytes[I]) / 1048576.0);
	}
	std::printf("  저장 마지막: %.1f ms, %.1f MB\n", Cost.back(), static_cast<double>(Bytes.back()) / 1048576.0);

	// 적용 취소: 적용 직전으로
	Restore(S, Kept[PreApply]);
	Same("적용 취소", AtBase, Print(S));

	// 저장한 곳마다 끝까지 이어 계산. 적용 전의 저장은 적용까지 다시 한다. 매번 앞의 결과로 더럽혀진 상태에서 되돌린다
	const std::vector<double> Hours = {0.0, Level.BaseS / 3600.0, 17.0, 26.0, 36.0};
	for (const double H : Hours)
	{
		size_t Pick = 0;
		for (size_t I = 0; I < Kept.size(); ++I)
		{
			Pick = Kept[I].T <= H * 3600.0 ? I : Pick;
		}
		const double T0 = Clock();
		Restore(S, Kept[Pick]);
		const double Took = (Clock() - T0) * 1000.0;
		if (Pick <= PreApply)
		{
			S.Seek(Level.BaseS);
			FRun Again(S, Level);
			Again.Begin();
		}
		S.Seek(End);
		char Name[96];
		std::snprintf(Name, sizeof(Name), "%.0f s 에서 이어 계산 (되돌리기 %.1f ms)", Kept[Pick].T, Took);
		Same(Name, Want, Print(S));
	}

	// 여러 프레임에 나눠 계산: 일 몇 개마다 멈췄다가 잇는다
	Restore(S, Kept[0]);
	int Count = 0, Frames = 0;
	S.Pause = [&Count]() { return ++Count % 37 == 0; };
	S.Now = Level.BaseS;
	while (!S.Update())
	{
		++Frames;
	}
	FRun Cut(S, Level);
	Cut.Begin();
	S.Now = End;
	while (!S.Update())
	{
		++Frames;
	}
	S.Pause = nullptr;
	Same(("나눠 계산, " + std::to_string(Frames) + "번 멈춤").c_str(), Want, Print(S));

	return Bad ? 1 : 0;
}
}

int main(int Argc, char** Argv)
{
	if (Argc < 3)
	{
		std::fprintf(stderr, "usage: rewind <unreal folder> <level folder> [end hour] [output file]\n");
		return 2;
	}
	try
	{
		return Test(Argc, Argv);
	}
	catch (const std::exception& E)
	{
		std::fprintf(stderr, "rewind: %s\n", E.what());
		return 1;
	}
}
