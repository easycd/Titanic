// yardsim (C-11, TTN-25): 한 단계를 Unreal 과 같은 계산 코어로 엔진 없이 끝까지 돌려 실제값을 잰다.
//
//   yardsim <unreal 폴더> <단계 폴더> [--request <M1·M3 요청.json>] [--start <시작 상태.json>]
//
// 단계 폴더는 backend/scorer/tools/to_yardsim.py 가 만든 것이다 (scenario.json, moves.csv, assignment.csv, plan.csv).
// t=0 의 시작 상태(Content/Data/sim/initial_yard.json)부터 base_s 까지 이벤트 없이 돌리고, 거기서 이벤트와 대응안을 적용해
// 먼저 떠나는 배를 다 실을 때까지(출항 6시간 뒤까지) 돌린다. 내보내는 것
//   actual.json   Unreal 이 서버로 보내는 M6 본문과 같은 {level, summary}
// 폴더에 unreal.json(같은 대응안을 Unreal 에서 잰 M6 본문)이 있으면 견줘서 다르면 1 로 끝난다
//   detail.json   건너뛴 재배치의 까닭, 배마다 실은 대수와 끝난 시각 (나머지 배까지 이어서 돌린다)
//
// 야적장 계산은 모두 Core(FYardFlow)가 한다. 여기 있는 것은 Core 를 부르는 차례뿐이고, 아래 두 파일을 그대로 옮겼다.
// 그 파일이 바뀌면 여기도 맞추고 README.md 의 대조를 다시 한다.
//   FSim       unreal/Source/Titanic/TwinFactory.cpp   BeginRecording, PreloadYard, UpdateVehicleLog, RunOps, StartLoadingShip
//   FRun       unreal/Source/Titanic/Dashboard/DashResult.cpp   Begin, Tick, Seek, Measure, ActualJson
#include "TwinOps.h"
#include "TwinPlan.h"
#include "TwinScene.h"
#include "TwinYard.h"

#include <algorithm>
#include <climits>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <deque>
#include <fstream>
#include <functional>
#include <limits>
#include <map>
#include <set>
#include <sstream>
#include <stdexcept>
#include <unordered_map>

using namespace Twin;

namespace
{
const long long Stride = 100000000;                         // SourceStride: 공장마다 순번을 떼어 놓는 간격
const double LoadLeadHours = 8.0, LoadCutoffHours = 2.0;    // TwinFactory.h 의 기본값
const double Overtime = 6.0 * 3600.0;                       // 출항 뒤 이만큼 지나도 다 싣지 못하면 거기서 잰다
const long long NoSeq = LLONG_MIN;

[[noreturn]] void Fail(const std::string& Text)
{
	throw std::runtime_error(Text);
}

std::string ReadFile(const std::string& Path)
{
	std::ifstream In(Path, std::ios::binary);
	if (!In)
	{
		Fail("파일을 열지 못함: " + Path);
	}
	std::stringstream Buf;
	Buf << In.rdbuf();
	std::string Text = Buf.str();
	return Text.compare(0, 3, "\xEF\xBB\xBF") == 0 ? Text.substr(3) : Text;
}

JValue ReadJson(const std::string& Path)
{
	JValue Out;
	std::string Error;
	if (!ParseJson(ReadFile(Path), Out, Error))
	{
		Fail(Path + ": " + Error);
	}
	return Out;
}

double Round(double V)
{
	return std::floor(V + 0.5);                             // FMath::RoundToDouble
}

long long Whole(double V)
{
	return static_cast<long long>(std::floor(V));
}

// ---------------------------------------------------------------- 시뮬레이션 (ATwinFactory 의 시뮬레이션 모드)

struct FOps
{
	int Kind = 0;                                          // 0 사용 불가 끝, 1 배 선적, 2 사용 불가 시작, 3 AMR 고장, 4 출고 지연
	double T = 0.0, Until = -1.0, DelayS = 0.0;
	int Ship = -1, Count = 0;
	std::vector<int> Slots;
};

struct FDelay
{
	long long From = 0, To = 0, Next = 0;
	double DelayS = 0.0;
};

struct FPreset
{
	std::string Vin, Region, Ship;
};

struct FSim
{
	FScene Scene;
	FVehicleLog Log;
	FYardFlow Flow;
	FProductionPlan Plan;
	FSailingPlan Sailing;
	double Now = 0.0;                                      // SimTime
	// 되감기 시험(unreal/Tools/check/core_test/rewind.cpp)이 쓴다. 정하지 않으면 아무 일도 하지 않는다
	std::function<void(double)> BeforeStep;                // 다음 일을 짜기 직전. 그 일의 시각
	std::function<bool()> Pause;                           // true 면 일 하나를 마친 자리에서 멈춘다. Update 를 다시 부르면 이어진다

	std::deque<FYardEvent> Events;
	std::unordered_map<long long, int> VehicleOf;
	std::vector<long long> SeqOfVehicle;
	std::vector<long long> SourceNext, SourceFirst;
	std::vector<FDelay> Delays;
	std::vector<FOps> Ops;
	std::vector<std::set<long long>> ShipCars;
	std::unordered_map<std::string, int> Overrides;
	int OverrideMisses = 0;
	long long PlanBase = 0, SeqIn = 0, SeqOff = 0;
	double SourceStart = 0.0;
	int Preloaded = 0, PreloadSkipped = 0;

	struct FPlanner : IParkingPlanner
	{
		FSim* Owner = nullptr;
		int ChooseSlot(const FParkingRequest& Request, const FYardFlow& Yard) override
		{
			const auto It = Owner->Overrides.find(Request.Vin);
			if (It != Owner->Overrides.end())
			{
				const int Slot = It->second;
				Owner->Overrides.erase(It);
				if (Yard.CanPark(Slot))
				{
					return Slot;
				}
				++Owner->OverrideMisses;
			}
			return -1;
		}
	} Planner;

	void Load(const std::string& Unreal, const std::string& StartPath)
	{
		const std::string Data = Unreal + "/Content/Data/";
		std::string Error;
		if (!Scene.Load(ReadFile(Data + "layout.json"), ReadFile(Data + "assets.json"), Error))
		{
			Fail("layout.json: " + Error);
		}
		if (!Sailing.Parse(ReadFile(Data + "sim/sailing_plan.csv"), Error) || !Plan.Parse(ReadFile(Data + "sim/production_plan.csv"), Error))
		{
			Fail(Error);
		}
		if (std::ifstream(Data + "sim/parking_assignment.csv"))
		{
			Fail("Content/Data/sim/parking_assignment.csv 는 아직 쓰지 못함");
		}
		const JValue Ground = ReadJson(Data + "yard_ground.json");
		if (!Log.LoadYard(Scene.Layout()["yard"]) || !Flow.Load(Scene.Layout()["yard"], Ground, Log.Slots(), Takt(), Error))
		{
			Fail("야적장: " + Error);
		}
		if (!Flow.CanLoad())
		{
			Fail("선적 도로가 없는 배치 자료");
		}
		Planner.Owner = this;
		Begin(ReadJson(StartPath.empty() ? Data + "sim/initial_yard.json" : StartPath));
	}

	double Takt() const { return Scene.Takt() / Scene.Rate(); }

	bool CarTimes(long long Sequence, double& In, double& Off) const
	{
		if (!Scene.VehicleTimes(Sequence, In, Off))
		{
			return false;
		}
		In /= Scene.Rate();
		Off /= Scene.Rate();
		return true;
	}

	int VehicleIndex(long long Sequence) const
	{
		const auto It = VehicleOf.find(Sequence);
		return It == VehicleOf.end() ? -1 : It->second;
	}

	// BeginRecording(0). t=0 에서 시작한다
	void Begin(const JValue& Start)
	{
		SourceNext.assign(static_cast<size_t>(Flow.NumSources()), 0);
		SourceFirst = SourceNext;
		Delays.assign(SourceNext.size(), FDelay());
		ShipCars.resize(Sailing.Ships().size());
		for (int I = 0; I < static_cast<int>(Sailing.Ships().size()); ++I)
		{
			if (Sailing.Ships()[static_cast<size_t>(I)].Departure > Now)
			{
				FOps Op;
				Op.Kind = 1;
				Op.Ship = I;
				Op.T = std::max(Now, LoadStart(I));
				AddOps(Op);
			}
		}
		double In = 0.0, Off = 0.0;
		if (!CarTimes(0, In, Off))
		{
			Fail("라인 시각을 알 수 없음");
		}
		long long First = Whole((Now - Off) / Takt());
		while (CarTimes(First, In, Off) && Off > Now)
		{
			--First;
		}
		while (CarTimes(First, In, Off) && Off <= Now)
		{
			++First;
		}
		PlanBase = SeqIn = SeqOff = First;
		SourceStart = CarTimes(First, In, Off) ? Off : Now;
		Preload(Start);
		Update();
	}

	double LoadStart(int Ship) const
	{
		const FSailing& S = Sailing.Ships()[static_cast<size_t>(Ship)];
		return std::max(0.0, S.LoadStart >= 0.0 ? S.LoadStart : S.Departure - LoadLeadHours * 3600.0);
	}

	void AddOps(const FOps& Op)
	{
		size_t At = Ops.size();
		while (At > 0 && Ops[At - 1].T > Op.T)
		{
			--At;
		}
		Ops.insert(Ops.begin() + static_cast<std::ptrdiff_t>(At), Op);
	}

	void Preload(const JValue& Root)
	{
		const JValue& Yard = Root.Has("yard") ? Root["yard"] : Root;
		if (Yard["closed_slots"].Size() > 0)
		{
			Fail("시작 상태의 closed_slots 는 아직 쓰지 못함");
		}
		std::unordered_map<std::string, const JValue*> ByVin;
		for (const JValue& V : Yard["vehicles"].Arr)
		{
			ByVin[V["vin"].AsStr()] = &V;
		}
		struct FCar
		{
			int Slot = -1, Source = 0;
			long long Nth = -1;
			FPreset Preset;
		};
		std::vector<FCar> List;
		std::set<int> Taken;
		for (const JValue& Entry : Yard["slots"].Arr)
		{
			const std::string& State = Entry["state"].AsStr();
			if (!State.empty() && State != "occupied")
			{
				continue;
			}
			FCar Car;
			Car.Slot = Log.FindSlot(Entry["slot"].AsStr());
			Car.Preset.Vin = Entry["vin"].AsStr();
			if (Car.Slot < 0 || Taken.count(Car.Slot) || Car.Preset.Vin.empty())
			{
				++PreloadSkipped;
				continue;
			}
			const auto Found = ByVin.find(Car.Preset.Vin);
			if (Found != ByVin.end())
			{
				const JValue& Info = *Found->second;
				Car.Preset.Region = Info["region"].AsStr();
				Car.Preset.Ship = Info["ship"].AsStr();
				const FPlanRow* Row = Info["seq"].Type == JValue::Number ? Plan.FindSeq(static_cast<long long>(Info["seq"].Num)) : nullptr;
				for (int S = 0; Row && S < Flow.NumSources(); ++S)
				{
					if (Flow.Source(S).Id == Row->Factory)
					{
						Car.Source = S;
						Car.Nth = Row->Nth;
					}
				}
				for (int S = 1; !Row && S < Flow.NumSources(); ++S)
				{
					const FYardSource& Src = Flow.Source(S);
					if (!Src.Wmi.empty() && Car.Preset.Vin.rfind(Src.Wmi + Src.Vds, 0) == 0)
					{
						Car.Source = S;
					}
				}
			}
			Taken.insert(Car.Slot);
			List.push_back(Car);
		}
		const long long NextSeq = Yard["next_seq"].Type == JValue::Number ? static_cast<long long>(Yard["next_seq"].Num) : -1;
		std::vector<long long> Cut(SourceNext.size(), -1);
		for (const FCar& Car : List)
		{
			if (Car.Nth >= 0)
			{
				long long& C = Cut[static_cast<size_t>(Car.Source)];
				C = std::max(C, Car.Nth + 1);
			}
		}
		for (int S = 0; S < Flow.NumSources(); ++S)
		{
			long long& C = Cut[static_cast<size_t>(S)];
			if (C < 0)
			{
				C = 0;
				const std::string& Id = Flow.Source(S).Id;
				while (NextSeq >= 0 && Plan.Row(Id, C) && Plan.Row(Id, C)->Seq < NextSeq)
				{
					++C;
				}
			}
			if (S == 0)
			{
				PlanBase = SeqOff - C;
			}
			else
			{
				SourceFirst[static_cast<size_t>(S)] = SourceNext[static_cast<size_t>(S)] = C;
			}
		}
		long long Extra = 0;
		for (const FCar& Car : List)
		{
			const long long Sequence = Car.Nth < 0 ? 9 * Stride + Extra++ : Car.Source == 0 ? PlanBase + Car.Nth : Car.Source * Stride + Car.Nth;
			if (VehicleIndex(Sequence) >= 0)
			{
				++PreloadSkipped;
				continue;
			}
			const FYardSlot& Place = Log.Slots()[static_cast<size_t>(Car.Slot)];
			const int Vehicle = Produce(Car.Source, Sequence, Car.Nth, Now, Place.X, Place.Y, &Car.Preset);
			if (Vehicle < 0 || !Log.LineOff(Vehicle, Now, Place.X, Place.Y) || !Log.Park(Vehicle, Car.Slot, Now) || !Flow.Preload(Sequence, Car.Slot, Now))
			{
				++PreloadSkipped;
				continue;
			}
			++Preloaded;
		}
	}

	double SourceTime(int Source, long long Nth) const
	{
		const FPlanRow* Row = Plan.Row(Flow.Source(Source).Id, Nth);
		if (Row && Row->OffS >= 0.0)
		{
			return Row->OffS;
		}
		return SourceStart + (0.37 * Source + static_cast<double>(Nth - SourceFirst[static_cast<size_t>(Source)])) * Flow.Source(Source).Takt;
	}

	void NextSourceCar(int Source, long long& Nth, double& T) const
	{
		Nth = SourceNext[static_cast<size_t>(Source)];
		const FDelay& D = Delays[static_cast<size_t>(Source)];
		if (Nth >= D.From && Nth < D.To)
		{
			Nth = D.To;
		}
		// 계획서에 없는 차는 나오지 않는다. 그 차의 어림 시각이 늦은 차보다 앞서면 늦은 차가 끝내 나오지 못한다
		const std::string& Id = Flow.Source(Source).Id;
		T = Plan.Row(Id, Nth) ? SourceTime(Source, Nth) : std::numeric_limits<double>::max();
		if (D.Next < D.To && Plan.Row(Id, D.Next))
		{
			const double Late = SourceTime(Source, D.Next) + D.DelayS;
			if (Late <= T)
			{
				Nth = D.Next;
				T = Late;
			}
		}
	}

	// ProduceCar 에서 화면에만 쓰는 색을 뺀 것
	int Produce(int Source, long long Sequence, long long Nth, double T, double X, double Y, const FPreset* Preset = nullptr)
	{
		const FYardSource& Def = Flow.Source(Source);
		FVinRule Rule;
		if (Source > 0)
		{
			Rule.Wmi = Def.Wmi;
			Rule.Vds = Def.Vds;
			Rule.Plant = Def.Plant.empty() ? Rule.Plant : Def.Plant[0];
		}
		Log.Rule = Rule;
		const long long Serial = Source > 0 ? Nth : Sequence;
		const FPlanRow* Row = Nth >= 0 ? Plan.Row(Def.Id, Nth) : nullptr;
		const std::string Model = Row && !Row->Model.empty() ? Row->Model : !Def.Model.empty() ? Def.Model : std::string("GV90");
		std::string Region = Row ? Row->Region : std::string(DefaultRegion(Source > 0 ? Nth + Source : Sequence));
		std::string Vin = Row ? Row->Vin : std::string(), Ship = Row ? Row->Ship : std::string();
		if (Preset)
		{
			Vin = Preset->Vin.empty() ? Vin : Preset->Vin;
			const std::string Named = NormalizeRegion(Preset->Region);
			Region = Named.empty() ? Region : Named;
			Ship = Preset->Ship.empty() ? Ship : Preset->Ship;
		}
		int Index = Log.Produce(Serial, Model, "", "", T, X, Y, Region, Vin, Ship, Def.Id);
		if (Index < 0 && !Vin.empty())
		{
			Index = Log.Produce(Serial, Model, "", "", T, X, Y, Region, std::string(), Ship, Def.Id);
		}
		for (int Try = 1; Index < 0 && Try <= 4; ++Try)
		{
			Index = Log.Produce(Serial + Try * 200000, Model, "", "", T, X, Y, Region, std::string(), Ship, Def.Id);
		}
		if (Index >= 0)
		{
			VehicleOf[Sequence] = Index;
			SeqOfVehicle.resize(static_cast<size_t>(Index) + 1, NoSeq);
			SeqOfVehicle[static_cast<size_t>(Index)] = Sequence;
		}
		return Index;
	}

	void Dispatch(int Vehicle, long long Sequence, int Source, long long Nth, double TOff)
	{
		if (Vehicle < 0)
		{
			return;
		}
		if (!Flow.IsLoading(TOff) && Flow.NumFreeLoadSlots() < std::max(24, Flow.NumLoadSlots() / 20))
		{
			StartLoadingAll(TOff);
		}
		const FVehicleRecord& R = Log.Vehicles()[static_cast<size_t>(Vehicle)];
		FParkingRequest Request;
		Request.Sequence = Sequence;
		Request.Source = Source;
		Request.Vin = R.Vin;
		Request.Region = R.Region;
		Request.Ship = R.PlanShip;
		if (const FPlanRow* Row = Plan.Row(R.Factory, Nth))
		{
			Request.PlanSeq = Row->Seq;
		}
		std::vector<FYardEvent> Added;
		if (Flow.Dispatch(Request, TOff, Overrides.empty() ? nullptr : &Planner, Added))
		{
			AddEvents(Added);
		}
	}

	void AddEvents(const std::vector<FYardEvent>& Added)
	{
		for (const FYardEvent& Event : Added)
		{
			size_t At = Events.size();
			while (At > 0 && Events[At - 1].T > Event.T)
			{
				--At;
			}
			Events.insert(Events.begin() + static_cast<std::ptrdiff_t>(At), Event);
		}
	}

	// 배에 실을 수 있는 칸이 거의 다 차면 세워 둔 차를 모두 싣기 시작한다 (StartLoadingAt)
	void StartLoadingAll(double T)
	{
		std::vector<FLoadCar> List;
		for (size_t V = 0; V < Log.Vehicles().size(); ++V)
		{
			const FVehicleRecord& R = Log.Vehicles()[V];
			if (R.State == EVehicleState::Parked)
			{
				List.push_back({SeqOfVehicle[V], Flow.LoadRank(R.Region), R.PlanShip.empty() ? -1 : Flow.LoadShipIndex(R.PlanShip)});
			}
		}
		Flow.StartLoading(List, T);
	}

	void StartLoadingShip(int Ship, double T)
	{
		const FSailing& ShipPlan = Sailing.Ships()[static_cast<size_t>(Ship)];
		const int Next = Sailing.Next(T);
		std::set<long long>& Mine = ShipCars[static_cast<size_t>(Ship)];
		std::vector<FLoadCar> List;
		for (size_t V = 0; V < Log.Vehicles().size() && static_cast<int>(Mine.size() + List.size()) < ShipPlan.Capacity; ++V)
		{
			const FVehicleRecord& R = Log.Vehicles()[V];
			const bool bMine = R.PlanShip.empty() ? Next == Ship : R.PlanShip == ShipPlan.Ship;
			if (bMine && R.State == EVehicleState::Parked && Flow.CanLoadFrom(R.Slot) && !Mine.count(SeqOfVehicle[V]))
			{
				List.push_back({SeqOfVehicle[V], Flow.LoadRank(R.Region), Flow.LoadShipIndex(ShipPlan.Ship)});
			}
		}
		if (List.empty())
		{
			return;
		}
		std::vector<long long> Taken;
		Flow.StartLoading(List, T, &Taken);
		Mine.insert(Taken.begin(), Taken.end());
	}

	bool RunOps(double T)
	{
		if (Ops.empty() || Ops[0].T > T)
		{
			return false;
		}
		const FOps Op = Ops[0];
		Ops.erase(Ops.begin());
		if (Op.Kind == 0)
		{
			Flow.SetClosed(Op.Slots, false);
		}
		else if (Op.Kind == 1)
		{
			StartLoadingShip(Op.Ship, Op.T);
			FOps Again = Op;
			Again.T = Op.T + 1800.0;
			if (Again.T <= Sailing.Ships()[static_cast<size_t>(Op.Ship)].Departure - LoadCutoffHours * 3600.0)
			{
				AddOps(Again);
			}
		}
		else
		{
			Apply(Op, Op.T);
		}
		return true;
	}

	// CloseSlots, SetAmrDown, DelaySource. 시작 시각이 At 뒤면 예약한다
	bool Apply(const FOps& Op, double At)
	{
		if (Op.T > At)
		{
			AddOps(Op);
			return true;
		}
		if (Op.Kind == 2)
		{
			Flow.SetClosed(Op.Slots, true);
			if (Op.Until >= 0.0)
			{
				FOps End;
				End.T = Op.Until;
				End.Slots = Op.Slots;
				AddOps(End);
			}
			return true;
		}
		if (Op.Kind == 3)
		{
			const double End = Op.Until >= 0.0 ? Op.Until : At + 30.0 * 86400.0;
			for (const int Pair : Op.Slots)
			{
				if (Pair < 0 || Pair >= Flow.NumPairs() || Flow.IsPairDown(Pair, At))
				{
					continue;
				}
				int Up = 0;                                 // 그 인계 구역에 일할 조가 하나는 남아야 한다
				for (int P = 0; P < Flow.NumPairs(); ++P)
				{
					Up += P != Pair && Flow.PairHubId(P) == Flow.PairHubId(Pair) && !Flow.IsPairDown(P, At) ? 1 : 0;
				}
				if (Up > 0)
				{
					Flow.SetPairDown(Pair, At, End);
				}
			}
			return true;
		}
		FDelay& D = Delays[static_cast<size_t>(Op.Ship)];
		if (D.Next < D.To)
		{
			return false;                                   // 앞선 지연이 아직 다 나오지 않았다
		}
		D.From = D.Next = SourceNext[static_cast<size_t>(Op.Ship)];
		// 계획서에 남은 차까지만. 넘게 잡으면 지연이 끝나지 않아 그 공장을 다시 늦출 수 없다
		D.To = D.From + std::clamp<long long>(static_cast<long long>(Plan.Size(Flow.Source(Op.Ship).Id)) - D.From, 0, Op.Count);
		D.DelayS = Op.DelayS;
		return true;
	}

	void Seek(double T)
	{
		Now = std::max(Now, T);
		Update();
	}

	// UpdateVehicleLog: 가장 이른 일부터 적으면서, 그 시각까지의 운영 일·선적·재배치를 먼저 짠다
	bool Update()
	{
		const double Never = std::numeric_limits<double>::max();
		double InAt[2], OffAt[2];
		Scene.VehicleEnds(InAt, OffAt);
		for (;;)
		{
			double TIn = 0.0, TOff = 0.0, Unused = 0.0;
			CarTimes(SeqIn, TIn, Unused);
			const bool bPlanned = Plan.Row(Flow.Source(0).Id, SeqIn - PlanBase) != nullptr;
			const bool bOff = SeqOff < SeqIn && CarTimes(SeqOff, Unused, TOff) && TOff <= Now;
			const bool bIn = bPlanned && TIn <= Now;
			int Src = -1;
			long long SrcNth = 0;
			double TSrc = Never;
			for (int S = 1; S < Flow.NumSources(); ++S)
			{
				long long Nth = 0;
				double T = 0.0;
				NextSourceCar(S, Nth, T);
				if (T <= Now && T < TSrc && Plan.Row(Flow.Source(S).Id, Nth))
				{
					Src = S;
					SrcNth = Nth;
					TSrc = T;
				}
			}
			const bool bYard = !Events.empty() && Events.front().T <= Now;
			const double TYard = bYard ? Events.front().T : Never;
			const double TNext = std::min({Now, TYard, TSrc, bOff ? TOff : Now, bIn ? TIn : Now});
			if (Pause && Pause())
			{
				return false;
			}
			if (BeforeStep)
			{
				BeforeStep(TNext);
			}
			if (RunOps(TNext) || Pump(TNext, true) || Pump(TNext, false))
			{
				continue;
			}
			if (bYard && TYard <= TSrc && (!bOff || TYard <= TOff) && (!bIn || TYard <= TIn))
			{
				Record(Events.front());
				Events.pop_front();
			}
			else if (Src >= 0 && (!bOff || TSrc <= TOff) && (!bIn || TSrc <= TIn))
			{
				FDelay& D = Delays[static_cast<size_t>(Src)];
				if (D.Next < D.To && SrcNth == D.Next)
				{
					++D.Next;
				}
				else
				{
					SourceNext[static_cast<size_t>(Src)] = SrcNth + 1;
				}
				const long long Sequence = Src * Stride + SrcNth;
				const FYardSource& Def = Flow.Source(Src);
				const int Vehicle = Produce(Src, Sequence, SrcNth, TSrc, Def.Door[0], Def.Door[1]);
				Log.LineOff(Vehicle, TSrc, Def.Door[0], Def.Door[1]);
				Dispatch(Vehicle, Sequence, Src, SrcNth, TSrc);
			}
			else if (bOff && (!bIn || TOff <= TIn))
			{
				const int Vehicle = VehicleIndex(SeqOff);
				Log.LineOff(Vehicle, TOff, OffAt[0], OffAt[1]);
				Dispatch(Vehicle, SeqOff, 0, SeqOff - PlanBase, TOff);
				++SeqOff;
			}
			else if (bIn)
			{
				Produce(0, SeqIn, SeqIn - PlanBase, TIn, InAt[0], InAt[1]);
				++SeqIn;
			}
			else
			{
				break;
			}
		}
		return true;
	}

	bool Pump(double T, bool bLoading)
	{
		if ((bLoading ? Flow.NumQueued() : Flow.NumRelocQueued()) == 0)
		{
			return false;
		}
		std::vector<FYardEvent> Added;
		if (bLoading)
		{
			Flow.PumpLoading(T, Added);
		}
		else
		{
			Flow.PumpRelocations(T, Added);
		}
		AddEvents(Added);
		return !Added.empty();
	}

	void Record(const FYardEvent& E)
	{
		const int V = VehicleIndex(E.Sequence);
		switch (E.Type)
		{
		case EYardEvent::TransitStart: Log.StartTransit(V, E.T); break;
		case EYardEvent::Handover: Log.Handover(V, "BAY-" + Flow.BayName(E.Bay), E.T, Flow.Bay(E.Bay).X, Flow.Bay(E.Bay).Y); break;
		case EYardEvent::Parked: Log.Park(V, E.Slot, E.T); break;
		case EYardEvent::Unparked: Log.Unpark(V, E.T); break;
		case EYardEvent::LoadStart: Log.StartLoading(V, Flow.LoadShipId(E.Ship), E.T); break;
		case EYardEvent::Loaded: Log.Load(V, Flow.LoadShipId(E.Ship), E.T); break;
		}
	}

	void ShipProgress(int Ship, int& Queued, int& Loaded, double& Last) const
	{
		Queued = Loaded = 0;
		Last = -1.0;
		for (const long long Sequence : ShipCars[static_cast<size_t>(Ship)])
		{
			++Queued;
			const int V = VehicleIndex(Sequence);
			if (V >= 0 && Log.Vehicles()[static_cast<size_t>(V)].bLoaded)
			{
				++Loaded;
				Last = std::max(Last, Log.Vehicles()[static_cast<size_t>(V)].TLoaded);
			}
		}
	}
};

// ---------------------------------------------------------------- 단계 폴더

struct FRobots
{
	std::string Hub;
	int Park = -1, Reloc = 0;
};

struct FLevel
{
	std::string Code;
	double BaseS = 0.0;
	JValue Scenario;
	FCsvTable Moves, Assign, Plan;

	void Load(const std::string& Dir)
	{
		Scenario = ReadJson(Dir + "/scenario.json");
		Code = Scenario["level"].AsStr();
		BaseS = Scenario["base_s"].AsNum(-1.0);
		if (BaseS < 0.0 || (Code != "NONE" && Code != "SMALL" && Code != "MEDIUM" && Code != "LARGE"))
		{
			Fail(Dir + "/scenario.json: base_s 나 level 이 틀림");
		}
		Moves.Parse(ReadFile(Dir + "/moves.csv"));
		Assign.Parse(ReadFile(Dir + "/assignment.csv"));
		Need(Moves, "vin", "moves.csv");
		Need(Moves, "from_slot", "moves.csv");
		Need(Moves, "to_slot", "moves.csv");
		Need(Assign, "vin", "assignment.csv");
		Need(Assign, "slot", "assignment.csv");
		if (std::ifstream(Dir + "/plan.csv"))
		{
			Plan.Parse(ReadFile(Dir + "/plan.csv"));
			Need(Plan, "seq", "plan.csv");
			Need(Plan, "vin", "plan.csv");
		}
	}

	static void Need(const FCsvTable& Table, const char* Name, const char* File)
	{
		if (Table.Column(Name) < 0)
		{
			Fail(std::string(File) + " 에 " + Name + " 열이 없음");
		}
	}
};

// FDashClient::ClosedSlots: 구역의 열을 열 번호 차례로 Amount 만큼
std::vector<int> ClosedSlots(const FVehicleLog& Log, const std::string& Zone, double Amount)
{
	std::set<int> Columns;
	for (const FYardSlot& S : Log.Slots())
	{
		if (S.Zone == Zone)
		{
			Columns.insert(S.Column);
		}
	}
	const int Num = static_cast<int>(Columns.size());
	const int Keep = std::clamp(static_cast<int>(std::ceil(Num * std::clamp(Amount, 0.0, 1.0) - 1e-3)), 0, Num);
	std::vector<int> Out;
	if (Keep > 0)
	{
		const int Last = *std::next(Columns.begin(), Keep - 1);
		for (size_t I = 0; I < Log.Slots().size(); ++I)
		{
			if (Log.Slots()[I].Zone == Zone && Log.Slots()[I].Column <= Last)
			{
				Out.push_back(static_cast<int>(I));
			}
		}
	}
	return Out;
}

// ---------------------------------------------------------------- 적용과 측정 (DashResult)

struct FRun
{
	FSim& Sim;
	const FLevel& Level;
	double T0 = 0.0, TEnd = 0.0;
	int Ship = -1, Rejected = 0, Assigned = 0;
	int Rehandles0 = 0, OutOfOrder0 = 0, Relocated0 = 0, Skipped0 = 0, Misses0 = 0;
	bool bFinished = false;
	std::string Actual;                                    // actual.json 본문

	FRun(FSim& InSim, const FLevel& InLevel) : Sim(InSim), Level(InLevel) {}

	void Begin()
	{
		FYardFlow& Flow = Sim.Flow;
		T0 = Sim.Now;
		for (const JValue& Shut : Level.Scenario["closed"].Arr)
		{
			if (Shut["start_s"].IsNull())
			{
				Fail("base_s 에 이미 막힌 칸이 있는 요청은 쓰지 못함 (앞선 이벤트를 알 수 없다)");
			}
		}
		std::vector<int> Hold;
		size_t Zones = 0;
		for (const JValue& E : Level.Scenario["events"].Arr)
		{
			const std::string& Type = E["type"].AsStr();
			FOps Op;
			Op.T = std::max(T0, E["start_s"].AsNum(T0));
			Op.Until = E["duration_s"].Type == JValue::Number ? Op.T + E["duration_s"].Num : -1.0;
			if (Type == "ZONE_CLOSED")
			{
				Op.Kind = 2;
				Op.Slots = ClosedSlots(Sim.Log, E["target"].AsStr(), E["amount"].AsNum(1.0));
				CheckClosed(Op.Slots, Zones++);
				if (Op.Slots.empty())
				{
					Fail("ZONE_CLOSED: 모르는 구역 " + E["target"].AsStr());
				}
				if (Op.T > T0)
				{
					Hold.insert(Hold.end(), Op.Slots.begin(), Op.Slots.end());
				}
			}
			else if (Type == "AMR_FAULT")
			{
				Op.Kind = 3;
				for (const JValue& Target : E["targets"].Arr)
				{
					int Found = -1;
					for (int P = 0; P < Flow.NumPairs(); ++P)
					{
						Found = Target.AsStr() == "AMR-" + Flow.PairName(P) ? P : Found;
					}
					if (Found < 0)
					{
						Fail("AMR_FAULT: 모르는 조 " + Target.AsStr());
					}
					Op.Slots.push_back(Found);
				}
			}
			else if (Type == "DELIVERY_DELAY")
			{
				Op.Kind = 4;
				Op.Count = E["count"].AsInt();
				Op.DelayS = E["delay_s"].AsNum();
				for (int S = 1; S < Flow.NumSources(); ++S)
				{
					Op.Ship = Flow.Source(S).Id == E["target"].AsStr() ? S : Op.Ship;
				}
				if (Op.Ship < 0 || Op.Count <= 0 || Op.DelayS <= 0.0)
				{
					Fail("DELIVERY_DELAY: 늦출 수 없는 공장이거나 값이 틀림 " + E["target"].AsStr());
				}
			}
			else
			{
				Fail("모르는 이벤트 " + Type);
			}
			if (!Sim.Apply(Op, T0))
			{
				Fail("같은 공장의 출고 지연이 겹침");
			}
		}

		Skipped0 = Flow.NumRelocSkipped();
		if (Level.Code != "NONE" && !Hold.empty())
		{
			Flow.SetNoPark(Hold, true);                    // 곧 사용 불가가 될 칸에는 새 차를 세우지 않는다
		}
		std::vector<FYardRelocation> List;
		const FCsvTable& M = Level.Moves;
		for (size_t R = 0; R < M.Rows.size(); ++R)
		{
			const int From = Sim.Log.FindSlot(M.Cell(R, M.Column("from_slot"))), To = Sim.Log.FindSlot(M.Cell(R, M.Column("to_slot")));
			const int V = Sim.Log.FindVehicle(M.Cell(R, M.Column("vin")));
			if (From < 0 || To < 0 || V < 0)
			{
				++Rejected;
				continue;
			}
			List.push_back({Sim.SeqOfVehicle[static_cast<size_t>(V)], From, To});
		}
		if (!List.empty())
		{
			Flow.QueueRelocations(List, Sim.Now);
		}
		std::map<std::string, int> Slots;
		const FCsvTable& A = Level.Assign;
		for (size_t R = 0; R < A.Rows.size(); ++R)
		{
			const std::string& Vin = A.Cell(R, A.Column("vin"));
			const int Slot = Sim.Log.FindSlot(A.Cell(R, A.Column("slot")));
			if (Slot < 0 || Vin.empty())
			{
				++Rejected;
				continue;
			}
			Slots[Vin] = Slot;
		}
		for (const std::pair<const std::string, int>& It : Slots)
		{
			const int V = Sim.Log.FindVehicle(It.first);
			if (V >= 0 && Sim.Log.Vehicles()[static_cast<size_t>(V)].State != EVehicleState::OnLine)
			{
				++Rejected;                                 // 이미 공장을 나와 칸이 정해진 차
				continue;
			}
			Sim.Overrides[It.first] = It.second;
			++Assigned;
		}
		for (const std::pair<std::string, JValue>& R : Level.Scenario["robots"].Obj)
		{
			const int Hub = Flow.HubIndex(R.first);
			if (Hub < 0)
			{
				++Rejected;
				continue;
			}
			Flow.SetPairSplit(Hub, static_cast<int>(Round(R.second["park"].AsNum(-1.0))), std::max(0, R.second["relocate"].AsInt()));
		}
		Rehandles0 = Flow.NumRehandles();
		OutOfOrder0 = Flow.NumOutOfOrder();
		Relocated0 = Flow.NumRelocated();
		Misses0 = Sim.OverrideMisses;
		Ship = Sim.Sailing.Next(T0);
		if (Ship < 0)
		{
			Fail("base_s 뒤에 떠나는 배가 없음");
		}
	}

	// 폴더가 적은 사용 불가 칸(계산 서버의 규칙)과 Unreal 의 규칙이 같은지
	void CheckClosed(const std::vector<int>& Slots, size_t Index) const
	{
		const JValue& Shut = Level.Scenario["closed"][Index]["slots"];
		std::set<std::string> Mine, Theirs;
		for (const int S : Slots)
		{
			Mine.insert(Sim.Log.Slots()[static_cast<size_t>(S)].Id);
		}
		for (const JValue& S : Shut.Arr)
		{
			Theirs.insert(S.AsStr());
		}
		if (Mine != Theirs)
		{
			Fail("사용 불가 칸이 scenario.json 과 다름 (Unreal " + std::to_string(Mine.size()) + "칸, 폴더 " + std::to_string(Theirs.size()) + "칸)");
		}
	}

	// 잰 배를 다 실었고 출항 시각이 지났거나 출항 6시간 뒤까지. Unreal 이 시각을 건너뛸 때처럼 300초씩 간다
	void Finish()
	{
		const FSailing& S = Sim.Sailing.Ships()[static_cast<size_t>(Ship)];
		for (double At = S.Departure;; At += 300.0)
		{
			Sim.Seek(At);
			int Queued = 0, Loaded = 0;
			double Last = 0.0;
			Sim.ShipProgress(Ship, Queued, Loaded, Last);
			if ((Queued > 0 && Loaded >= Queued) || Sim.Now >= S.Departure + Overtime)
			{
				break;
			}
		}
		Measure(S);
	}

	void Measure(const FSailing& S)
	{
		const FYardFlow& Flow = Sim.Flow;
		TEnd = Sim.Now;
		FYardTotals Totals;
		Flow.Totals(T0, TEnd, Totals);
		const int Misses = Sim.OverrideMisses - Misses0;
		const int Moved = (Flow.NumRelocated() - Relocated0) + std::max(0, Assigned - Misses - static_cast<int>(Sim.Overrides.size()));
		int Queued = 0, Loaded = 0;
		double Last = 0.0;
		Sim.ShipProgress(Ship, Queued, Loaded, Last);
		bFinished = Queued > 0 && Loaded >= Queued;
		const double End = bFinished ? Last : TEnd;
		std::ostringstream W;
		W << "{\"level\":\"" << Level.Code << "\",\"summary\":{\"relocations\":" << Flow.NumRehandles() - Rehandles0
			<< ",\"out_of_order\":" << Flow.NumOutOfOrder() - OutOfOrder0
			<< ",\"blocked\":" << Rejected + (Flow.NumRelocSkipped() - Skipped0) + Misses
			<< ",\"load_time_s\":" << Whole(Round(std::max(0.0, End - T0)))
			<< ",\"exit_wait_avg_s\":" << Whole(Round(Totals.ExitWaitAvgS))
			<< ",\"exit_wait_max_s\":" << Whole(Round(Totals.ExitWaitMaxS))
			<< ",\"departures\":" << (bFinished ? 1 : 0)
			<< ",\"moved\":" << Moved
			<< ",\"amr_work_s\":" << Whole(Round(Totals.RelocWorkS))
			<< ",\"amr_distance_m\":" << Whole(Round(Totals.RobotDistanceM)) << ",\"ships\":[";
		if (bFinished || TEnd > S.Departure)
		{
			W << "{\"ship\":\"" << S.Ship << "\",\"planned_s\":" << Whole(S.Departure) << ",\"expected_s\":" << Whole(Round(std::max(S.Departure, End)))
				<< ",\"on_time\":" << (bFinished && Last <= S.Departure ? "true" : "false") << "}";
		}
		W << "]}}";
		Actual = W.str();
	}

	// 측정이 끝난 뒤 (로봇 배분은 기본 규칙으로 돌아간다) 나머지 배까지 돌려 배마다 적는다
	std::string Detail()
	{
		FYardFlow& Flow = Sim.Flow;
		std::ostringstream W;
		W << "{\n \"level\": \"" << Level.Code << "\", \"base_s\": " << Whole(T0) << ", \"measured_until_s\": " << Whole(TEnd)
			<< ", \"finished\": " << (bFinished ? "true" : "false") << ",\n \"moves\": " << Level.Moves.Rows.size() << ", \"relocated\": " << Flow.NumRelocated() - Relocated0
			<< ", \"skipped\": {\"left_slot\": " << Flow.RelocSkipWhy(0) << ", \"target_taken\": " << Flow.RelocSkipWhy(1) << ", \"other_lot\": " << Flow.RelocSkipWhy(2)
			<< ", \"stuck\": " << Flow.RelocSkipWhy(3) << ", \"closed\": " << Flow.RelocSkipWhy(4) << "}, \"rejected\": " << Rejected
			<< ", \"last_relocation_s\": " << (Flow.NumRelocated() > Relocated0 ? std::to_string(Whole(Flow.LastRelocDrop())) : std::string("null")) << ",\n \"ships\": [";
		Flow.ClearPairSplit();
		Flow.ClearNoPark();
		for (int I = Ship; I < static_cast<int>(Sim.Sailing.Ships().size()); ++I)
		{
			const FSailing& S = Sim.Sailing.Ships()[static_cast<size_t>(I)];
			int Queued = 0, Loaded = 0, Shut = 0;
			double Last = 0.0;
			if (I > Ship)
			{
				Sim.Seek(S.Departure + Overtime);
			}
			Sim.ShipProgress(I, Queued, Loaded, Last);
			for (const long long Sequence : Sim.ShipCars[static_cast<size_t>(I)])
			{
				const FVehicleRecord& R = Sim.Log.Vehicles()[static_cast<size_t>(Sim.VehicleIndex(Sequence))];
				Shut += !R.bLoaded && Flow.IsClosed(R.Slot) ? 1 : 0;
			}
			W << (I > Ship ? ",\n  " : "\n  ") << "{\"ship\": \"" << S.Ship << "\", \"departure_s\": " << Whole(S.Departure) << ", \"cars\": " << Queued << ", \"loaded\": " << Loaded
				<< ", \"left_in_closed\": " << Shut << ", \"last_loaded_s\": " << (Last < 0.0 ? std::string("null") : std::to_string(Whole(Round(Last)))) << "}";
		}
		W << "\n ]\n}";
		return W.str();
	}
};

// 요청에 적힌 야적장이 여기서 base_s 까지 돌린 야적장과 같은지. 다르면 대응안이 다른 야적장에 맞춘 것이라 돌리지 않는다
void CheckRequest(const FSim& Sim, const JValue& Request, double BaseS)
{
	if (Request["base_s"].AsNum(-1.0) != BaseS)
	{
		Fail("요청의 base_s 가 scenario.json 과 다름");
	}
	std::map<std::string, std::string> Theirs;
	for (const JValue& S : Request["yard"]["slots"].Arr)
	{
		if (S["state"].AsStr() != "reserved")
		{
			Theirs[S["slot"].AsStr()] = S["vin"].AsStr();
		}
	}
	int Same = 0, Mine = 0;
	for (const FYardSlot& S : Sim.Log.Slots())
	{
		if (S.Vehicle >= 0)
		{
			++Mine;
			const auto It = Theirs.find(S.Id);
			Same += It != Theirs.end() && It->second == Sim.Log.Vehicles()[static_cast<size_t>(S.Vehicle)].Vin ? 1 : 0;
		}
	}
	if (Same != Mine || Mine != static_cast<int>(Theirs.size()))
	{
		Fail("야적장이 요청과 다름: 세워 둔 차 " + std::to_string(Mine) + "대, 요청 " + std::to_string(Theirs.size()) + "대, 같은 칸 같은 차 " + std::to_string(Same) + "대");
	}
	std::printf("  야적장이 요청과 같음: %d대\n", Mine);
}

// plan.csv 는 출고 지연을 넣은 계획서라 시각이 다를 수 있다. 차와 차례는 Unreal 의 계획서와 같아야 한다
void CheckPlan(const FSim& Sim, const FCsvTable& Plan)
{
	for (size_t R = 0; R < Plan.Rows.size(); ++R)
	{
		const FPlanRow* Row = Sim.Plan.FindSeq(std::atoll(Plan.Cell(R, Plan.Column("seq")).c_str()));
		if (!Row || Row->Vin != Plan.Cell(R, Plan.Column("vin")))
		{
			Fail("plan.csv " + std::to_string(R + 2) + "번째 줄이 Unreal 의 생산계획서와 다름");
		}
	}
}

void WriteFile(const std::string& Path, const std::string& Text)
{
	std::ofstream Out(Path, std::ios::binary);
	Out << Text << "\n";
	if (!Out)
	{
		Fail("쓰지 못함: " + Path);
	}
}
}

int main(int Argc, char** Argv)
{
	if (Argc < 3)
	{
		std::fprintf(stderr, "usage: yardsim <unreal folder> <level folder> [--request request.json] [--start start state.json]\n");
		return 2;
	}
	const std::string Unreal = Argv[1], Dir = Argv[2];
	std::string Request, Start;
	for (int I = 3; I + 1 < Argc; I += 2)
	{
		(std::strcmp(Argv[I], "--request") == 0 ? Request : Start) = Argv[I + 1];
	}
	try
	{
		FLevel Level;
		Level.Load(Dir);
		FSim Sim;
		Sim.Load(Unreal, Start);
		std::printf("%s: 시작 상태 %d대 (건너뜀 %d), base_s %.0f\n", Level.Code.c_str(), Sim.Preloaded, Sim.PreloadSkipped, Level.BaseS);
		CheckPlan(Sim, Level.Plan);
		Sim.Seek(Level.BaseS);
		if (!Request.empty())
		{
			CheckRequest(Sim, ReadJson(Request), Level.BaseS);
		}
		FRun Run(Sim, Level);
		Run.Begin();
		Run.Finish();
		WriteFile(Dir + "/actual.json", Run.Actual);
		std::printf("  %s\n", Run.Actual.c_str());
		if (std::ifstream(Dir + "/unreal.json"))
		{
			std::string Told = ReadFile(Dir + "/unreal.json");
			Told.erase(Told.find_last_not_of("\r\n \t") + 1);
			if (Told != Run.Actual)
			{
				Fail("Unreal 이 잰 값(unreal.json)과 다름\n  " + Told);
			}
			std::printf("  Unreal 이 잰 값과 같음\n");
		}
		const std::string Detail = Run.Detail();
		WriteFile(Dir + "/detail.json", Detail);
		std::printf("%s\n", Detail.c_str());
		std::string Report;
		if (const int Bad = Sim.Log.Check(Report))
		{
			Fail("차량 기록이 " + std::to_string(Bad) + "곳 어긋남\n" + Report);
		}
	}
	catch (const std::exception& E)
	{
		std::fprintf(stderr, "yardsim: %s\n", E.what());
		return 1;
	}
	return 0;
}
