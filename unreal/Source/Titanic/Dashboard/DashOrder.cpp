#include "Dashboard/DashOrder.h"

#include "Algo/AnyOf.h"
#include "Dashboard/DashSettings.h"
#include "Dashboard/DashTheme.h"
#include "Dom/JsonObject.h"
#include "HttpModule.h"
#include "Interfaces/IHttpRequest.h"
#include "Interfaces/IHttpResponse.h"
#include "Misc/Guid.h"
#include "Policies/CondensedJsonPrintPolicy.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "Titanic.h"
#include "TwinFactory.h"
#include "TwinOps.h"

namespace
{
using FOrderWriter = TJsonWriter<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>;

const TCHAR* OrderEventType(EDashEvent Kind)
{
	switch (Kind)
	{
	case EDashEvent::ZoneClosed: return TEXT("ZONE_CLOSED");
	case EDashEvent::AmrFault: return TEXT("AMR_FAULT");
	default: return TEXT("DELIVERY_DELAY");
	}
}

FString OrderUtf8(const std::string& Text)
{
	return Dash::Utf8(Text);
}

// 가짜 응답의 어림값에 쓰는 평균 (가정)
constexpr double OrderMoveS = 480.0;                            // 재배치 한 대에 로봇이 쓰는 시간 (출발부터 대기 자리까지, 열을 기다린 시간 포함. 전용 10조가 6시간에 460대를 옮겼다)
constexpr double OrderMoveSpare = 1.15;                         // 전용 조를 정할 때 두는 여유
constexpr double OrderLoadS = 420.0;                            // 선적 한 대에 로봇이 쓰는 시간
constexpr double OrderMoveM = 180.0;                            // 재배치 한 대의 이동 거리

// 생산계획서의 seq. 계획서 밖의 차(실시간 모드)는 일련번호로 대신한다
int64 OrderSeq(const ATwinFactory& Factory, const Twin::FVehicleRecord& R)
{
	const Twin::FVehicleLog& Log = Factory.GetVehicleLog();
	const int32 Index = static_cast<int32>(&R - Log.Vehicles().data());
	const int64 Plan = Factory.GetPlanSeq(Index);
	return Plan != MIN_int64 ? Plan : R.Serial - Log.Rule.FirstSerial;
}

// 공장 출고 계획 시각. 계획서에 plan_off_s 가 없으면 실제로 나온 시각
double OrderPlanOff(const ATwinFactory& Factory, const Twin::FVehicleRecord& R)
{
	const Twin::FVehicleLog& Log = Factory.GetVehicleLog();
	double Off = 0.0;
	return Factory.GetPlanOff(static_cast<int32>(&R - Log.Vehicles().data()), Off) ? Off : R.TLineOff;
}

FString OrderShip(const Twin::FVehicleRecord& R)
{
	return OrderUtf8(R.Ship.empty() ? R.PlanShip : R.Ship);
}

int32 OrderHubPairs(const Twin::FYardFlow& Flow, const FString& Hub)
{
	int32 N = 0;
	for (int32 P = 0; P < Flow.NumPairs(); ++P)
	{
		N += OrderUtf8(Flow.PairHubId(P)) == Hub ? 1 : 0;
	}
	return N;
}
}

// 서버 주소와 경로를 이어 붙인다. 주소 끝의 / 는 하나로 줄인다
static FString OrderEndpoint(FString Base, const FString& Path)
{
	while (Base.EndsWith(TEXT("/")))
	{
		Base.LeftChopInline(1);
	}
	return Base + TEXT("/") + Path;
}

const TCHAR* LevelCode(int32 Level)
{
	static const TCHAR* Codes[] = {TEXT("NONE"), TEXT("SMALL"), TEXT("MEDIUM"), TEXT("LARGE")};
	return Level >= 0 && Level < DashLevels ? Codes[Level] : TEXT("");
}

const TCHAR* LevelName(int32 Level)
{
	static const TCHAR* Names[] = {TEXT("미대응"), TEXT("1단계 · 최소 이동"), TEXT("2단계 · 부분 재배치"), TEXT("3단계 · 전면 재배치")};
	return Level >= 0 && Level < DashLevels ? Names[Level] : TEXT("");
}

const TCHAR* LevelShort(int32 Level)
{
	static const TCHAR* Names[] = {TEXT("미대응"), TEXT("1단계"), TEXT("2단계"), TEXT("3단계")};
	return Level >= 0 && Level < DashLevels ? Names[Level] : TEXT("");
}

int32 LevelOf(const FString& Code)
{
	for (int32 L = 0; L < DashLevels; ++L)
	{
		if (Code == LevelCode(L))
		{
			return L;
		}
	}
	return INDEX_NONE;
}

void FDashEventInput::Flip(TArray<FString>& Ids, const FString& Id)
{
	if (Id.IsEmpty())
	{
		return;
	}
	if (Ids.Remove(Id) == 0)
	{
		Ids.Add(Id);
		Ids.Sort();
	}
}

FString FDashEventInput::Names(const TArray<FString>& Ids)
{
	return Ids.IsEmpty() ? FString(TEXT("-")) : Ids.Num() <= 3 ? FString::Join(Ids, TEXT(" · ")) : FString::Printf(TEXT("%s 외 %d곳"), *Ids[0], Ids.Num() - 1);
}

TArray<int32> FDashClient::ClosedSlots(const ATwinFactory& Factory, const FDashEventInput& Event)
{
	TArray<int32> Out;
	if (Event.Kind != EDashEvent::ZoneClosed)
	{
		return Out;
	}
	// 구역마다 열을 열 번호 차례로 Amount 만큼
	const std::vector<Twin::FYardSlot>& Slots = Factory.GetVehicleLog().Slots();
	TMap<FString, TArray<int32>> Columns;
	for (const Twin::FYardSlot& S : Slots)
	{
		const FString Zone = OrderUtf8(S.Zone);
		if (Event.Zones.Contains(Zone))
		{
			Columns.FindOrAdd(Zone).AddUnique(S.Column);
		}
	}
	TMap<FString, int32> Last;                             // 구역 -> 막는 마지막 열
	for (TPair<FString, TArray<int32>>& Zone : Columns)
	{
		Zone.Value.Sort();
		const int32 Keep = FMath::Clamp(FMath::CeilToInt32(Zone.Value.Num() * FMath::Clamp(Event.Amount, 0.0f, 1.0f) - 1e-3f), 0, Zone.Value.Num());
		if (Keep > 0)
		{
			Last.Add(Zone.Key, Zone.Value[Keep - 1]);
		}
	}
	for (int32 I = 0; I < static_cast<int32>(Slots.size()); ++I)
	{
		const int32* Column = Last.Find(OrderUtf8(Slots[static_cast<size_t>(I)].Zone));
		if (Column && Slots[static_cast<size_t>(I)].Column <= *Column)
		{
			Out.Add(I);
		}
	}
	return Out;
}

FString FDashClient::RequestJson(const ATwinFactory& Factory, const FDashEventInput& Event)
{
	const Twin::FVehicleLog& Log = Factory.GetVehicleLog();
	const Twin::FYardFlow& Flow = Factory.GetYardFlow();
	const std::vector<Twin::FVehicleRecord>& Vehicles = Log.Vehicles();
	const double T = Factory.GetSimTime();

	FString Body;
	const TSharedRef<FOrderWriter> W = TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&Body);
	W->WriteObjectStart();
	W->WriteValue(TEXT("base_s"), FMath::FloorToInt64(T));
	W->WriteObjectStart(TEXT("yard"));
	W->WriteValue(TEXT("plan_ref"), TEXT("production_plan.csv"));
	{
		// 칸 구조 판: 칸 수와, 칸마다 "slot,x_m,y_m\n"(좌표는 소수 둘째 자리)을 차례로 이은 글의 FNV-1a 64비트 값.
		// 계산 서버는 저장소의 yard_slots.csv 로 같은 값을 셈해 다르면 요청을 거절한다
		uint64 Hash = 0xcbf29ce484222325ull;
		for (const Twin::FYardSlot& Slot : Log.Slots())
		{
			char Line[96];
			const int N = FCStringAnsi::Snprintf(Line, sizeof(Line), "%s,%.2f,%.2f\n", Slot.Id.c_str(), Slot.X, Slot.Y);
			for (int K = 0; K < N; ++K)
			{
				Hash = (Hash ^ static_cast<uint8>(Line[K])) * 0x100000001b3ull;
			}
		}
		W->WriteObjectStart(TEXT("layout"));
		W->WriteValue(TEXT("slots"), static_cast<int32>(Log.Slots().size()));
		W->WriteValue(TEXT("hash"), FString::Printf(TEXT("%016llx"), Hash));
		W->WriteObjectEnd();
	}
	int64 NextSeq = Factory.GetNextPlanSeq(), MaxSeq = -1;
	for (const Twin::FVehicleRecord& R : Vehicles)
	{
		const int64 Seq = OrderSeq(Factory, R);
		MaxSeq = FMath::Max(MaxSeq, Seq);
		if (Factory.GetNextPlanSeq() < 0 && R.State == Twin::EVehicleState::OnLine && (NextSeq < 0 || Seq < NextSeq))
		{
			NextSeq = Seq;
		}
	}
	W->WriteValue(TEXT("next_seq"), NextSeq >= 0 ? NextSeq : MaxSeq + 1);

	// 앞서 적용한 출고 지연으로 아직 나오지 않은 차. 뒤의 차가 먼저 나와 next_seq 앞에 남기도 한다
	W->WriteArrayStart(TEXT("delayed"));
	for (const TPair<int64, double>& Car : Factory.GetDelayedPlan())
	{
		W->WriteObjectStart();
		W->WriteValue(TEXT("seq"), Car.Key);
		W->WriteValue(TEXT("off_s"), FMath::FloorToInt64(Car.Value));
		W->WriteObjectEnd();
	}
	W->WriteArrayEnd();

	// 빈칸이 아닌 칸. 차가 오는 중인 칸은 reserved
	W->WriteArrayStart(TEXT("slots"));
	TSet<int32> Taken;
	for (size_t I = 0; I < Log.Slots().size(); ++I)
	{
		const Twin::FYardSlot& S = Log.Slots()[I];
		if (S.Vehicle >= 0)
		{
			Taken.Add(static_cast<int32>(I));
			W->WriteObjectStart();
			W->WriteValue(TEXT("slot"), OrderUtf8(S.Id));
			W->WriteValue(TEXT("state"), TEXT("occupied"));
			W->WriteValue(TEXT("vin"), OrderUtf8(Vehicles[static_cast<size_t>(S.Vehicle)].Vin));
			W->WriteObjectEnd();
		}
	}
	for (const Twin::FYardTarget& Target : Factory.GetYardFrame().Targets)
	{
		const Twin::FVehicleRecord* R = Factory.GetRecord(Target.Sequence);
		if (R && Target.Slot >= 0 && Target.Slot < static_cast<int>(Log.Slots().size()) && !Taken.Contains(Target.Slot))
		{
			Taken.Add(Target.Slot);
			W->WriteObjectStart();
			W->WriteValue(TEXT("slot"), OrderUtf8(Log.Slots()[static_cast<size_t>(Target.Slot)].Id));
			W->WriteValue(TEXT("state"), TEXT("reserved"));
			W->WriteValue(TEXT("vin"), OrderUtf8(R->Vin));
			W->WriteObjectEnd();
		}
	}
	W->WriteArrayEnd();

	// 공장을 나왔고 아직 실리지 않은 차
	W->WriteArrayStart(TEXT("vehicles"));
	for (const Twin::FVehicleRecord& R : Vehicles)
	{
		if (R.State == Twin::EVehicleState::OnLine || R.State == Twin::EVehicleState::Loaded)
		{
			continue;
		}
		W->WriteObjectStart();
		W->WriteValue(TEXT("vin"), OrderUtf8(R.Vin));
		W->WriteValue(TEXT("seq"), OrderSeq(Factory, R));
		W->WriteValue(TEXT("region"), Dash::RegionCode(OrderUtf8(R.Region)));
		W->WriteValue(TEXT("ship"), OrderShip(R));
		W->WriteValue(TEXT("plan_off_s"), FMath::FloorToInt64(OrderPlanOff(Factory, R)));
		W->WriteValue(TEXT("state"), FString(UTF8_TO_TCHAR(Twin::ToString(R.State))));
		W->WriteObjectEnd();
	}
	W->WriteArrayEnd();

	W->WriteObjectStart(TEXT("robots"));
	TMap<FString, int32> Hubs;
	for (int32 P = 0; Flow.IsReady() && P < Flow.NumPairs(); ++P)
	{
		Hubs.FindOrAdd(OrderUtf8(Flow.PairHubId(P))) += Flow.IsPairDown(P, T) ? 0 : 1;     // 고장 난 조는 뺀다
	}
	for (const TPair<FString, int32>& Hub : Hubs)
	{
		W->WriteValue(Hub.Key, Hub.Value);
	}
	W->WriteObjectEnd();

	// 이미 사용 불가인 칸 (앞서 적용한 이벤트). 열 단위로 막으므로 구역과 이어진 열 범위, 풀리는 시각으로 묶는다
	W->WriteArrayStart(TEXT("closed_slots"));
	{
		struct FRange
		{
			FString Zone;
			int32 C0 = 0, C1 = 0;
			double Until = -1.0;
		};
		TMap<FString, TMap<int32, double>> ByZone;                 // 구역 -> 열 -> 풀리는 시각
		for (size_t I = 0; Flow.IsReady() && Flow.NumClosed() > 0 && I < Log.Slots().size(); ++I)
		{
			if (Flow.IsClosed(static_cast<int>(I)))
			{
				const Twin::FYardSlot& Slot = Log.Slots()[I];
				ByZone.FindOrAdd(OrderUtf8(Slot.Zone)).Add(Slot.Column, Factory.ClosedUntil(static_cast<int32>(I)));
			}
		}
		TArray<FString> Zones;
		ByZone.GetKeys(Zones);
		Zones.Sort();
		for (const FString& Zone : Zones)
		{
			TMap<int32, double>& Cols = ByZone[Zone];
			Cols.KeySort(TLess<int32>());
			TArray<FRange> Ranges;
			for (const TPair<int32, double>& Col : Cols)
			{
				if (Ranges.Num() > 0 && Ranges.Last().C1 + 1 == Col.Key && FMath::IsNearlyEqual(Ranges.Last().Until, Col.Value, 0.5))
				{
					Ranges.Last().C1 = Col.Key;
				}
				else
				{
					Ranges.Add({Zone, Col.Key, Col.Key, Col.Value});
				}
			}
			for (const FRange& R : Ranges)
			{
				W->WriteObjectStart();
				W->WriteValue(TEXT("zone"), R.Zone);
				W->WriteArrayStart(TEXT("columns"));
				W->WriteValue(R.C0);
				W->WriteValue(R.C1);
				W->WriteArrayEnd();
				if (R.Until >= 0.0)
				{
					W->WriteValue(TEXT("until_s"), FMath::FloorToInt64(R.Until));
				}
				else
				{
					W->WriteNull(TEXT("until_s"));
				}
				W->WriteObjectEnd();
			}
		}
	}
	W->WriteArrayEnd();

	W->WriteArrayStart(TEXT("ships"));
	for (const Twin::FSailing& Ship : Factory.GetSailingPlan().Ships())
	{
		const int Index = Flow.IsReady() ? Flow.LoadShipIndex(Ship.Ship) : -1;
		W->WriteObjectStart();
		W->WriteValue(TEXT("ship"), OrderUtf8(Ship.Ship));
		W->WriteValue(TEXT("load_start_s"), FMath::FloorToInt64(Factory.ShipLoadStart(static_cast<int32>(&Ship - Factory.GetSailingPlan().Ships().data()))));
		W->WriteValue(TEXT("departure_s"), FMath::FloorToInt64(Ship.Departure));
		W->WriteValue(TEXT("capacity"), Ship.Capacity);
		W->WriteValue(TEXT("loaded"), Index >= 0 ? Flow.NumAboardShip(Index, T) : 0);
		W->WriteObjectEnd();
	}
	W->WriteArrayEnd();
	W->WriteObjectEnd();

	W->WriteArrayStart(TEXT("events"));
	// 고른 구역이나 공장마다 하나씩. AMR 고장은 하나에 모두 넣는다
	const TArray<FString> Targets = Event.Kind == EDashEvent::ZoneClosed ? Event.Zones : Event.Kind == EDashEvent::DeliveryDelay ? Event.Factories : TArray<FString>{FString()};
	for (const FString& Target : Targets)
	{
		W->WriteObjectStart();
		W->WriteValue(TEXT("type"), OrderEventType(Event.Kind));
		switch (Event.Kind)
		{
		case EDashEvent::ZoneClosed:
			W->WriteValue(TEXT("target"), Target);
			W->WriteValue(TEXT("amount"), Event.Amount);
			break;
		case EDashEvent::AmrFault:
			W->WriteArrayStart(TEXT("targets"));
			for (const FString& Amr : Event.Amrs)
			{
				W->WriteValue(Amr);
			}
			W->WriteArrayEnd();
			break;
		default:
			W->WriteValue(TEXT("target"), Target);
			W->WriteValue(TEXT("count"), Event.Count);
			W->WriteValue(TEXT("delay_s"), FMath::FloorToInt64(Event.DelayS));
			break;
		}
		W->WriteValue(TEXT("start_s"), FMath::FloorToInt64(Event.StartS));
		if (Event.Kind != EDashEvent::DeliveryDelay)
		{
			if (Event.DurationS < 0.0)
			{
				W->WriteNull(TEXT("duration_s"));
			}
			else
			{
				W->WriteValue(TEXT("duration_s"), FMath::FloorToInt64(Event.DurationS));
			}
		}
		W->WriteObjectEnd();
	}
	W->WriteArrayEnd();
	W->WriteObjectEnd();
	W->Close();
	return Body;
}

void FDashClient::FakeOrder(const ATwinFactory& Factory, const FDashEventInput& Event, FDashOrder& Out)
{
	const Twin::FVehicleLog& Log = Factory.GetVehicleLog();
	const Twin::FYardFlow& Flow = Factory.GetYardFlow();
	const Twin::FSailingPlan& Sailing = Factory.GetSailingPlan();
	const std::vector<Twin::FYardSlot>& Slots = Log.Slots();
	const std::vector<Twin::FVehicleRecord>& Vehicles = Log.Vehicles();
	const double T = Factory.GetSimTime();

	Out.bFake = true;
	Out.OrderId = TEXT("fake-") + FGuid::NewGuid().ToString(EGuidFormats::DigitsWithHyphensLower).Left(8);
	Out.BaseS = T;
	Out.Event = Event;

	// 먼저 떠나는 배
	const int32 First = Sailing.Next(T);
	const FString FirstShip = First >= 0 ? OrderUtf8(Sailing.Ships()[static_cast<size_t>(First)].Ship) : FString();
	const auto Departure = [&Sailing](const FString& Ship)
	{
		const int I = Sailing.Find(TCHAR_TO_UTF8(*Ship));
		return I >= 0 ? Sailing.Ships()[static_cast<size_t>(I)].Departure : -1.0;
	};
	const auto Rank = [&](const Twin::FVehicleRecord& R)
	{
		const FString Ship = OrderShip(R);
		const double D = Ship.IsEmpty() ? 1e12 : Departure(Ship);
		return D * 10.0 + (Flow.IsReady() ? Flow.LoadRank(R.Region) : 0);
	};

	// 사용 불가 칸의 차와 오는 중인 차
	const TArray<int32> Closed = ClosedSlots(Factory, Event);
	const TSet<int32> ClosedSet(Closed);
	TArray<int32> Parked;                                  // 칸 번호
	TArray<TPair<int32, const Twin::FVehicleRecord*>> Incoming;
	for (const int32 Slot : Closed)
	{
		if (Slots[static_cast<size_t>(Slot)].Vehicle >= 0)
		{
			Parked.Add(Slot);
		}
	}
	for (const Twin::FYardTarget& Target : Factory.GetYardFrame().Targets)
	{
		if (ClosedSet.Contains(Target.Slot))
		{
			if (const Twin::FVehicleRecord* R = Factory.GetRecord(Target.Sequence))
			{
				Incoming.Add({Target.Slot, R});
			}
		}
	}
	const auto RecordAt = [&](int32 Slot) -> const Twin::FVehicleRecord& { return Vehicles[static_cast<size_t>(Slots[static_cast<size_t>(Slot)].Vehicle)]; };
	Parked.Sort([&](int32 A, int32 B) { return Rank(RecordAt(A)) < Rank(RecordAt(B)); });

	// 단계마다 옮길 칸
	TArray<int32> Pick[DashLevels];
	const FString FirstRegion = Flow.IsReady() && !Flow.LoadOrder().empty() ? OrderUtf8(Flow.LoadOrder().front()) : FString();
	for (const int32 Slot : Parked)
	{
		const Twin::FVehicleRecord& R = RecordAt(Slot);
		const FString Ship = OrderShip(R);
		// 배가 정해진 차는 먼저 떠나는 배의 차, 정해지지 않았으면 먼저 싣는 지역의 차
		if (Ship.IsEmpty() ? OrderUtf8(R.Region) == FirstRegion : Ship == FirstShip)
		{
			Pick[1].Add(Slot);
		}
	}
	Pick[2] = Parked;
	Pick[3] = Parked;
	if (!Closed.IsEmpty())
	{
		// 같은 주차장 다른 구역에서 앞이 막힌 먼저 실을 차를 선적 차례대로 (2단계 대수까지)
		TSet<FString> Lots;
		for (const int32 Slot : Closed)
		{
			Lots.Add(OrderUtf8(Slots[static_cast<size_t>(Slot)].Lot));
		}
		TArray<int32> Extra;
		for (int32 I = 0; I < static_cast<int32>(Slots.size()); ++I)
		{
			const Twin::FYardSlot& S = Slots[static_cast<size_t>(I)];
			if (S.Vehicle >= 0 && Lots.Contains(OrderUtf8(S.Lot)) && !ClosedSet.Contains(I) && Flow.IsReady() && Flow.Blockers(I) > 0)
			{
				const Twin::FVehicleRecord& R = Vehicles[static_cast<size_t>(S.Vehicle)];
				if (OrderShip(R) == FirstShip || (OrderShip(R).IsEmpty() && OrderUtf8(R.Region) == FirstRegion))
				{
					Extra.Add(I);
				}
			}
		}
		Extra.Sort([&](int32 A, int32 B) { return Rank(RecordAt(A)) < Rank(RecordAt(B)); });
		Extra.SetNum(FMath::Min(Extra.Num(), Pick[2].Num()));
		Pick[3].Append(Extra);
	}

	// 옮겨 갈 칸: 같은 주차장에서 기본 채움 차례로, 막히지 않은 빈칸
	const auto Destinations = [&](const std::string& Lot, int32 Need, TSet<int32>& Used)
	{
		TArray<int32> To;
		if (!Flow.IsReady())
		{
			return To;
		}
		// 열마다 기본 채움 차례(안쪽부터)로 모은 뒤 열을 돌아가며 한 칸씩 준다. 잇따른 재배치가 같은 열에 몰리면 앞 로봇이 나올 때까지 기다린다
		TArray<TArray<int32>> ByColumn;
		TMap<FString, int32> ColumnOf;
		int32 Found = 0;
		for (const int Slot : Flow.FillOrder())
		{
			if (Found >= Need * 4)
			{
				break;
			}
			const Twin::FYardSlot& S = Slots[static_cast<size_t>(Slot)];
			if (S.Lot == Lot && !ClosedSet.Contains(Slot) && !Used.Contains(Slot) && S.Vehicle < 0 && Flow.CanPark(Slot))
			{
				const FString Key = FString::Printf(TEXT("%s-%d"), *OrderUtf8(S.Zone), S.Column);
				int32* Index = ColumnOf.Find(Key);
				if (!Index)
				{
					Index = &ColumnOf.Add(Key, ByColumn.AddDefaulted());
				}
				ByColumn[*Index].Add(Slot);
				++Found;
			}
		}
		for (int32 Round = 0; To.Num() < Need; ++Round)
		{
			bool bAny = false;
			for (int32 C = 0; C < ByColumn.Num() && To.Num() < Need; ++C)
			{
				if (ByColumn[C].IsValidIndex(Round))
				{
					Used.Add(ByColumn[C][Round]);
					To.Add(ByColumn[C][Round]);
					bAny = true;
				}
			}
			if (!bAny)
			{
				break;
			}
		}
		return To;
	};
	// 옮길 칸을 옮길 차례로 늘어놓는다. 앞을 막은 차를 덜 막힌 쪽 통로부터 먼저 넣고, Budget 대를 넘는 차는 뺀다 (앞이 막힌 차는 꺼낼 수 없다)
	const auto Ordered = [&](const TArray<int32>& Targets, int32 Budget, TSet<int32>& In)
	{
		TArray<int32> List;
		for (const int32 Slot : Targets)
		{
			if (In.Contains(Slot) || !Flow.IsReady())
			{
				continue;
			}
			TArray<int32> Best;
			bool bFound = false;
			for (int32 Side = 0; Side < 2; ++Side)
			{
				std::vector<int> Front;
				if (!Flow.FrontSlots(Slot, Side == 0, Front))
				{
					continue;
				}
				TArray<int32> Need;
				for (const int F : Front)
				{
					if (Slots[static_cast<size_t>(F)].Vehicle >= 0 && !In.Contains(F))
					{
						Need.Add(F);
					}
				}
				if (!bFound || Need.Num() < Best.Num())
				{
					Best = MoveTemp(Need);
					bFound = true;
				}
			}
			if (!bFound || List.Num() + Best.Num() + 1 > Budget)
			{
				continue;
			}
			for (const int32 F : Best)
			{
				In.Add(F);
				List.Add(F);
			}
			In.Add(Slot);
			List.Add(Slot);
		}
		return List;
	};

	// 어림값
	const auto HubOf = [&Slots](int32 Slot) { return Slots[static_cast<size_t>(Slot)].Lot == "C" ? FString(TEXT("C")) : FString(TEXT("B")); };
	TArray<FString> Hubs;                                  // 막힌 칸의 차를 옮길 인계 구역
	for (const int32 Slot : Closed)
	{
		Hubs.AddUnique(HubOf(Slot));
	}
	if (Hubs.IsEmpty())
	{
		Hubs.Add(TEXT("B"));
	}
	int32 Pairs = MAX_int32;                               // 여러 곳이면 조가 적은 쪽으로 어림한다
	for (const FString& Hub : Hubs)
	{
		Pairs = FMath::Min(Pairs, FMath::Max(1, Flow.IsReady() ? OrderHubPairs(Flow, Hub) : 1));
	}
	// 막힌 칸의 차는 사용 불가가 시작되면(start_s) 꺼내지 못한다. 그 전에 옮길 수 있는 만큼만 넣는다 (먼저 실을 차부터)
	// 재배치 전용 조: 사용 불가가 시작되기 전에 다 옮길 만큼(여유 15%), 선적 조(주차 조를 뺀 조)의 3분의 2까지
	TMap<FString, int32> Dedicated[DashLevels];            // 인계 구역마다
	int32 Stuck[DashLevels] = {};                          // 막힌 칸에 남는 다음 배의 차
	if (Event.Kind == EDashEvent::ZoneClosed)
	{
		const double Lead = FMath::Max(0.0, Event.StartS - T);
		const TArray<int32> NextShip = Pick[1];
		const TArray<int32> Others = Pick[3].Num() > Parked.Num() ? TArray<int32>(Pick[3].GetData() + Parked.Num(), Pick[3].Num() - Parked.Num()) : TArray<int32>();
		for (int32 L = 1; L < DashLevels; ++L)
		{
			TSet<int32> In;
			Pick[L].Reset();
			for (const FString& Hub : Hubs)
			{
				const int32 HubIndex = Flow.IsReady() ? Flow.HubIndex(TCHAR_TO_UTF8(*Hub)) : -1;
				const int32 MostDedicated = HubIndex >= 0 ? FMath::Max(2, (Flow.HubPairs(HubIndex) - Flow.HubParkPairs(HubIndex)) * 2 / 3) : 2;
				const TArray<int32> Mine = (L == 1 ? NextShip : Parked).FilterByPredicate([&](int32 Slot) { return HubOf(Slot) == Hub; });
				TSet<int32> All;
				const int32 Want = Ordered(Mine, MAX_int32, All).Num();         // 막은 차까지 넣은 대수
				const int32 Crew = Lead > 0.0 && Want > 0 ? FMath::Clamp(FMath::CeilToInt32(Want * OrderMoveS * OrderMoveSpare / Lead), 2, MostDedicated) : 0;
				const int32 Budget = FMath::FloorToInt32(Lead * Crew / OrderMoveS);
				Dedicated[L].Add(Hub, Crew);
				Pick[L].Append(Ordered(Mine, Budget, In));
				UE_LOG(LogTitanic, Display, TEXT("가짜 응답 %s %s: 사용 불가 %.0f분 전, 옮길 차 %d대(앞을 막은 차 포함) 가운데 전용 %d조로 그 전에 옮길 수 있는 %d대까지"),
					LevelCode(L), *Hub, Lead / 60.0, Want, Crew, FMath::Min(Want, Budget));
			}
			for (const int32 Slot : NextShip)
			{
				Stuck[L] += In.Contains(Slot) ? 0 : 1;
			}
			if (L == 3 && !Others.IsEmpty())
			{
				// 다른 구역의 차는 시간 제한이 없다. 전용 조가 없으면 두 조를 둔다
				Pick[L].Append(Ordered(Others, MAX_int32, In));
				for (const int32 Slot : Others)
				{
					int32& Crew = Dedicated[L].FindOrAdd(HubOf(Slot));
					Crew = FMath::Max(Crew, 2);
				}
			}
			UE_LOG(LogTitanic, Display, TEXT("가짜 응답 %s: 막힌 칸에 남는 다음 배의 차 %d대"), LevelCode(L), Stuck[L]);
		}
		Stuck[0] = NextShip.Num();
	}
	const int32 FirstIndex = Flow.IsReady() && !FirstShip.IsEmpty() ? Flow.LoadShipIndex(TCHAR_TO_UTF8(*FirstShip)) : -1;
	const int32 Capacity = First >= 0 ? Sailing.Ships()[static_cast<size_t>(First)].Capacity : 0;
	const int32 Aboard = FirstIndex >= 0 ? Flow.NumAboardShip(FirstIndex, T) : 0;
	double BaseLoad = FMath::Max(3600.0, FMath::Max(0, Capacity - Aboard) * OrderLoadS / Pairs);
	double Extra = 0.0;                                    // 이벤트 때문에 늘어나는 선적 시간 (미대응)
	const int32 Affected = Parked.Num() + Incoming.Num();
	if (Event.Kind == EDashEvent::ZoneClosed)
	{
		Extra = Affected * OrderMoveS / Pairs;
	}
	else if (Event.Kind == EDashEvent::AmrFault)
	{
		const int32 Down = FMath::Min(Event.Amrs.Num(), Pairs - 1);
		Extra = BaseLoad * Pairs / FMath::Max(1, Pairs - Down) - BaseLoad;
	}
	else
	{
		Extra = FMath::Min(Event.DelayS, Event.Count * Event.Factories.Num() * OrderLoadS / Pairs);
	}

	// 로봇이 지금까지 움직인 빠르기 (지난 4시간). 이벤트와 상관없이 주차·선적으로 움직일 거리를 어림한다
	double MetersPerS = 0.0;
	if (Flow.IsReady() && T > Factory.StartTime)
	{
		const double From = FMath::Max(Factory.StartTime, T - 4.0 * 3600.0);
		Twin::FYardTotals Recent;
		Flow.Totals(From, T, Recent);
		MetersPerS = Recent.RobotDistanceM / FMath::Max(600.0, T - From);
	}
	const double FirstDeparture = First >= 0 ? Sailing.Ships()[static_cast<size_t>(First)].Departure : T;

	int32 Order = 0;
	TSet<int32> Used;
	for (int32 L = 0; L < DashLevels; ++L)
	{
		FDashJob& Job = Out.Jobs[L];
		Job.JobId = FString::Printf(TEXT("%s-%d"), *Out.OrderId, L);
		Job.Level = L;
		Job.Status = EDashJob::Done;
		Job.bSummary = true;
		if (L > 0 && Event.Kind == EDashEvent::ZoneClosed)
		{
			Used.Reset();
			Order = 0;
			// 옮겨 갈 칸은 그 차가 선 주차장에서 고른다
			TMap<FString, int32> Need;
			TMap<FString, TArray<int32>> To;
			const auto LotOf = [&Slots](int32 Slot) { return OrderUtf8(Slots[static_cast<size_t>(Slot)].Lot); };
			for (const int32 Slot : Pick[L])
			{
				++Need.FindOrAdd(LotOf(Slot));
			}
			for (int32 I = 0; L >= 2 && I < Incoming.Num(); ++I)
			{
				++Need.FindOrAdd(LotOf(Incoming[I].Key));
			}
			for (const TPair<FString, int32>& Lot : Need)
			{
				To.Add(Lot.Key, Destinations(TCHAR_TO_UTF8(*Lot.Key), Lot.Value, Used));
			}
			TMap<FString, int32> Next;
			const auto Take = [&](int32 From)
			{
				const FString Lot = LotOf(From);
				int32& N = Next.FindOrAdd(Lot);
				return To[Lot].IsValidIndex(N) ? To[Lot][N++] : static_cast<int32>(INDEX_NONE);
			};
			for (const int32 Slot : Pick[L])
			{
				const int32 Goal = Take(Slot);
				if (Goal == INDEX_NONE)
				{
					continue;                               // 그 주차장에 남은 칸이 없다. 뒤의 차도 받지 못한다
				}
				FDashMove& Move = Job.Moves.AddDefaulted_GetRef();
				Move.Order = ++Order;
				Move.Vin = OrderUtf8(RecordAt(Slot).Vin);
				Move.From = OrderUtf8(Slots[static_cast<size_t>(Slot)].Id);
				Move.To = OrderUtf8(Slots[static_cast<size_t>(Goal)].Id);
			}
			for (int32 I = 0; L >= 2 && I < Incoming.Num(); ++I)
			{
				const int32 Goal = Take(Incoming[I].Key);
				if (Goal == INDEX_NONE)
				{
					continue;
				}
				FDashAssign& Assign = Job.Assignments.AddDefaulted_GetRef();
				Assign.Vin = OrderUtf8(Incoming[I].Value->Vin);
				Assign.Seq = OrderSeq(Factory, *Incoming[I].Value);
				Assign.Slot = OrderUtf8(Slots[static_cast<size_t>(Goal)].Id);
			}
		}
		for (const TPair<FString, int32>& Crew : Dedicated[L])
		{
			if (Crew.Value <= 0 || Job.Moves.IsEmpty())
			{
				continue;
			}
			FDashRobots& R = Job.Robots.AddDefaulted_GetRef();
			R.Hub = Crew.Key;
			R.Relocate = Crew.Value;
			// 전용 조만큼 선적 조가 줄므로 주차 조를 두 조 줄여 메운다 (전용 15조만 두면 S1 이 47분 늦고, 주차를 15조에서 13조로 줄이면 정시였다)
			const int32 HubIndex = Flow.HubIndex(TCHAR_TO_UTF8(*Crew.Key));
			if (HubIndex >= 0 && Flow.HubParkPairs(HubIndex) > 4)
			{
				R.Park = Flow.HubParkPairs(HubIndex) - 2;
			}
		}
		if (L > 0 && Event.Kind != EDashEvent::ZoneClosed && Flow.IsReady())
		{
			// AMR 고장과 출고 지연은 차를 옮기지 않고 주차 조를 줄여 선적 조를 늘린다.
			// 고장: 그 인계 구역에서 고장 난 조 수 × 단계만큼, 지연: 단계 + 1 조만큼. 기본 주차 조의 절반 아래로는 줄이지 않는다
			for (int32 H = 0; H < Flow.NumHubs(); ++H)
			{
				const FString Id = OrderUtf8(Flow.HubId(H));
				int32 Cut = L + 1;
				if (Event.Kind == EDashEvent::AmrFault)
				{
					Cut = 0;
					for (const FString& Amr : Event.Amrs)
					{
						Cut += Amr.StartsWith(TEXT("AMR-") + Id) ? L : 0;
					}
				}
				const int32 Default = Flow.HubParkPairs(H);
				const int32 Park = FMath::Max(FMath::Max(1, Default / 2), Default - Cut);
				if (Park < Default)
				{
					FDashRobots& R = Job.Robots.AddDefaulted_GetRef();
					R.Hub = Id;
					R.Park = Park;
				}
			}
		}
		FDashSummary& S = Job.Summary;
		S.Moved = Job.Moves.Num() + Job.Assignments.Num();
		const double Cover = Affected > 0 ? FMath::Min(1.0, static_cast<double>(S.Moved) / Affected) : 0.0;
		const double Bonus = L == 3 ? (Pick[3].Num() - Pick[2].Num()) * 0.4 * OrderMoveS / Pairs : 0.0;     // 앞이 막힌 차를 미리 옮겨 줄어드는 시간
		// 전용 조가 옮기면 선적 조의 시간을 쓰지 않는다
		// 주차 조를 줄여 선적 조를 늘리면 늘어난 시간의 대부분을 되찾는다 (고장 58분 지연이 정시로, 지연 31분 지연이 정시로 줄었다)
		const double Relief = Event.Kind != EDashEvent::ZoneClosed && !Job.Robots.IsEmpty() ? 0.2 : 1.0;
		S.LoadFirstS = FMath::RoundToDouble(BaseLoad + Extra * Relief * (1.0 - Cover) - Bonus + (Job.Robots.IsEmpty() ? S.Moved * OrderMoveS / Pairs * 0.15 : 0.0));
		// 재이동과 순서 위반은 지금부터 늘어날 수 (실제값도 적용한 때부터 잰다)
		S.Relocations = FMath::Max(0, FMath::RoundToInt32(Affected * (1.0 - Cover) * 0.8) - (L == 3 ? (Pick[3].Num() - Pick[2].Num()) / 2 : 0));
		S.OutOfOrder = FMath::RoundToInt32(Affected * (1.0 - Cover) * 0.02);
		S.Blocked = 0;
		S.Departures = 1;
		S.AmrWorkS = S.Moved * OrderMoveS;
		// 모든 로봇이 base_s 부터 그 배를 다 실을 때까지 움직인 거리 (실제값과 같은 뜻)
		S.AmrDistanceM = FMath::RoundToDouble(MetersPerS * (FMath::Max(FirstDeparture, T + S.LoadFirstS) - T) + S.Moved * OrderMoveM + S.Relocations * 120.0);
		for (int32 I = 0; I < static_cast<int32>(Sailing.Ships().size()); ++I)
		{
			const Twin::FSailing& Plan = Sailing.Ships()[static_cast<size_t>(I)];
			if (Plan.Departure <= T)
			{
				continue;
			}
			FDashShipEta& Eta = S.Ships.AddDefaulted_GetRef();
			Eta.Ship = OrderUtf8(Plan.Ship);
			Eta.PlannedS = Plan.Departure;
			// 끝까지(또는 출항 뒤까지) 막힌 칸에 그 배의 차가 남으면 다 싣지 못한다. Unreal 은 출항 6시간 뒤까지 기다렸다가 잰다
			const bool bStuck = I == First && Event.Kind == EDashEvent::ZoneClosed && Stuck[L] > 0 && (Event.DurationS < 0.0 || Event.StartS + Event.DurationS > Plan.Departure);
			const double Late = I != First ? 0.0 : bStuck ? 6.0 * 3600.0 : FMath::Max(0.0, T + S.LoadFirstS - Plan.Departure);
			Eta.ExpectedS = Plan.Departure + FMath::RoundToDouble(Late);
			Eta.bOnTime = Late <= 0.0;
		}
	}
	// 추천: 두 배 모두 정시인 단계 가운데 재배치 차량이 가장 적은 것. 없으면 선적 시간이 가장 짧은 것
	int32 Best = INDEX_NONE;
	for (int32 L = 0; L < DashLevels; ++L)
	{
		bool bOnTime = true;
		for (const FDashShipEta& Eta : Out.Jobs[L].Summary.Ships)
		{
			bOnTime &= Eta.bOnTime;
		}
		if (bOnTime && (Best == INDEX_NONE || Out.Jobs[L].Summary.Moved < Out.Jobs[Best].Summary.Moved))
		{
			Best = L;
		}
	}
	if (Best != INDEX_NONE)
	{
		Out.Reason = Best == 0 ? TEXT("재배치하지 않아도 두 선박 모두 정시 출항이 가능합니다.") : TEXT("두 선박 모두 정시 출항이 가능한 대응안 중 재배치 차량이 가장 적습니다.");
	}
	else
	{
		Best = 0;
		for (int32 L = 1; L < DashLevels; ++L)
		{
			Best = Out.Jobs[L].Summary.LoadFirstS < Out.Jobs[Best].Summary.LoadFirstS ? L : Best;
		}
		Out.Reason = TEXT("정시 출항이 가능한 대응안이 없어 선적 소요 시간이 가장 짧은 대응안을 권합니다.");
	}
	Out.Recommended = Best;
	Out.Status = EDashOrder::Done;
}

FString FDashOrder::FirstShip() const
{
	for (const FDashJob& Job : Jobs)
	{
		const FDashShipEta* First = nullptr;
		for (const FDashShipEta& E : Job.Summary.Ships)
		{
			First = E.PlannedS > BaseS && (!First || E.PlannedS < First->PlannedS) ? &E : First;
		}
		if (First || !Job.Summary.Ships.IsEmpty())
		{
			return First ? First->Ship : Job.Summary.Ships[0].Ship;
		}
	}
	return FString();
}

int32 FDashOrder::NumShips() const
{
	int32 N = 0;
	for (const FDashJob& Job : Jobs)
	{
		N = FMath::Max(N, Job.Summary.Ships.Num());
	}
	return N;
}

bool FDashClient::CanSend(const ATwinFactory* Factory)
{
	return Factory && Factory->IsSimulation();
}

void FDashClient::DropOrder() const
{
	// 가짜 응답은 서버에 없고, 적용한 주문은 실제값을 보낼 때까지 쓴다
	const bool bLeft = Algo::AnyOf(Order.Jobs, [](const FDashJob& J) { return J.Status != EDashJob::Done && J.Status != EDashJob::Cancelled; });
	if (!Order.bFake && !bKeep && !Order.OrderId.IsEmpty() && bLeft)
	{
		SendCancel(Order.OrderId);
	}
}

void FDashClient::SendCancel(const FString& OrderId)
{
	const FString Base = UTwinDashboardSettings::Server();
	if (Base.IsEmpty() || OrderId.IsEmpty())
	{
		return;
	}
	const TSharedRef<IHttpRequest, ESPMode::ThreadSafe> Request = FHttpModule::Get().CreateRequest();
	Request->SetURL(OrderEndpoint(Base, FString::Printf(TEXT("api/orders/%s/cancel"), *OrderId)));
	Request->SetVerb(TEXT("POST"));
	Request->SetTimeout(ReplyLimit);
	Request->OnProcessRequestComplete().BindLambda([OrderId](FHttpRequestPtr, FHttpResponsePtr Response, bool bOk)
	{
		const int32 Code = bOk && Response.IsValid() ? Response->GetResponseCode() : 0;
		if (Code == 200)
		{
			UE_LOG(LogTitanic, Display, TEXT("서버의 계산을 취소했습니다: %s"), *OrderId);
		}
		else
		{
			UE_LOG(LogTitanic, Warning, TEXT("서버의 계산을 취소하지 못했습니다 (응답 %d): %s"), Code, *OrderId);
		}
	});
	Request->ProcessRequest();
}

void FDashClient::Submit(const ATwinFactory& Factory, const FDashEventInput& Event)
{
	DropOrder();                                           // `수정` 뒤에 다시 요청했다. 앞 주문은 더 보지 않는다
	bKeep = false;
	if (!CanSend(&Factory))
	{
		Order = FDashOrder();
		Order.Event = Event;
		Order.Status = EDashOrder::Failed;
		Order.Error = NoSend();
		IdempotencyKey.Reset();                             // 앞선 요청의 응답은 버린다
		bWaiting = false;
		UE_LOG(LogTitanic, Warning, TEXT("계산 요청을 보내지 않았습니다: %s"), NoSend());
		return;
	}
	Order = FDashOrder();
	Order.Status = EDashOrder::Sending;
	Order.Event = Event;
	Order.BaseS = Factory.GetSimTime();
	Order.SentReal = FPlatformTime::Seconds();
	for (int32 L = 0; L < DashLevels; ++L)
	{
		Order.Jobs[L].Level = L;
	}
	FactoryRef = &Factory;
	IdempotencyKey = FGuid::NewGuid().ToString(EGuidFormats::DigitsWithHyphensLower);
	SentBody = RequestJson(Factory, Event);
	bWaiting = false;                                      // 앞선 요청의 응답은 버린다 (키가 다르다)
	Start();
}

void FDashClient::Start()
{
	Busy = 0;
	NextSend = 0.0;
	if (UTwinDashboardSettings::Server().IsEmpty())
	{
		Offline();
		return;
	}
	Send();
}

void FDashClient::Send()
{
	const FString Base = UTwinDashboardSettings::Server();
	const TSharedRef<IHttpRequest, ESPMode::ThreadSafe> Request = FHttpModule::Get().CreateRequest();
	Request->SetURL(OrderEndpoint(Base, TEXT("api/orders")));
	Request->SetVerb(TEXT("POST"));
	Request->SetHeader(TEXT("Content-Type"), TEXT("application/json; charset=utf-8"));
	Request->SetHeader(TEXT("Idempotency-Key"), IdempotencyKey);
	Request->SetContentAsString(SentBody);
	Request->SetTimeout(ReplyLimit);
	const TWeakPtr<FDashClient> Weak = AsShared();
	Request->OnProcessRequestComplete().BindLambda([Weak, Key = IdempotencyKey](FHttpRequestPtr, FHttpResponsePtr Response, bool bOk)
	{
		const TSharedPtr<FDashClient> Self = Weak.Pin();
		const int32 Code = Response.IsValid() ? Response->GetResponseCode() : 0;
		if (!Self.IsValid() || Self->IdempotencyKey != Key || Self->Order.Status != EDashOrder::Sending)
		{
			// 주문 번호가 오기 전에 그만뒀다. 이제 온 번호로 취소한다
			TSharedPtr<FJsonObject> Late;
			FString OrderId;
			if (Self.IsValid() && bOk && (Code == 200 || Code == 202)
				&& FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Response->GetContentAsString()), Late) && Late.IsValid()
				&& Late->TryGetStringField(TEXT("order_id"), OrderId) && OrderId != Self->Order.OrderId)
			{
				SendCancel(OrderId);
			}
			return;
		}
		Self->bWaiting = false;
		if (!bOk || Code == 0)
		{
			// 서버에 연결되지 않았다(응답 없음). 가짜 응답은 이때만 쓸 수 있다
			Self->Offline();
			return;
		}
		if (Code == 429 && Self->Busy + 1 < BusyTries)
		{
			// QUEUE_FULL: 서버의 계산 줄이 찼다. 잠시 뒤 같은 키로 다시 보낸다
			++Self->Busy;
			const FString After = Response->GetHeader(TEXT("Retry-After"));
			const double Wait = After.IsNumeric() ? FMath::Clamp(FCString::Atod(*After), 1.0, 30.0) : BusyWait;
			Self->NextSend = FPlatformTime::Seconds() + Wait;
			Self->Order.Error = FString::Printf(TEXT("서버가 바쁩니다. 잠시 후 다시 보냅니다 (%d/%d)"), Self->Busy, BusyTries - 1);
			UE_LOG(LogTitanic, Display, TEXT("429 QUEUE_FULL: %.0f초 뒤 다시 보냅니다 (%d/%d)"), Wait, Self->Busy, BusyTries - 1);
			return;
		}
		if (Code != 200 && Code != 202)
		{
			// 400, 404, 409, 429, 500 이상: 가짜 응답으로 바꾸지 않고 오류로 보인다. 본문에 message 가 있으면 그것을 보인다
			TSharedPtr<FJsonObject> Error;
			FString Message;
			if (FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Response->GetContentAsString()), Error) && Error.IsValid())
			{
				Error->TryGetStringField(TEXT("message"), Message);
			}
			Self->Order.Status = EDashOrder::Failed;
			Self->Order.Error = Code >= 500
				? FString::Printf(TEXT("서버 오류 (%d)%s%s"), Code, Message.IsEmpty() ? TEXT("") : TEXT(": "), *Message)
				: !Message.IsEmpty() ? Message : FString::Printf(TEXT("요청이 거절되었습니다 (%d)"), Code);
			UE_LOG(LogTitanic, Warning, TEXT("대응안 요청 실패 (응답 %d): %s"), Code, *Self->Order.Error);
			return;
		}
		Self->Order.Status = EDashOrder::Running;
		Self->Order.Error.Reset();
		Self->Parse(Response->GetContentAsString());
		Self->NextPoll = FPlatformTime::Seconds() + PollInterval;
	});
	bWaiting = true;
	Request->ProcessRequest();
}

void FDashClient::Offline()
{
	if (GetDefault<UTwinDashboardSettings>()->bFakeWhenOffline)
	{
		UE_LOG(LogTitanic, Display, TEXT("서버에 닿지 않아 가짜 응답을 씁니다"));
		UseFake();
		return;
	}
	// 카드마다 실패와 `다시 계산` 을 보인다
	for (FDashJob& Job : Order.Jobs)
	{
		Job.Status = EDashJob::Failed;
		Job.Failure = TEXT("서버 연결 안 됨");
	}
	Order.Status = EDashOrder::Failed;
	Order.Error = TEXT("서버에 연결할 수 없습니다");
	UE_LOG(LogTitanic, Warning, TEXT("서버에 연결할 수 없습니다: %s"), *UTwinDashboardSettings::Server());
}

void FDashClient::UseFake()
{
	const ATwinFactory* Factory = FactoryRef.Get();
	if (!Factory)
	{
		Order.Status = EDashOrder::Failed;
		Order.Error = TEXT("시뮬레이션이 없습니다");
		return;
	}
	const double Sent = Order.SentReal;
	const FDashEventInput Event = Order.Event;
	Order = FDashOrder();
	FakeOrder(*Factory, Event, Order);
	Order.SentReal = Sent;
	Order.ElapsedS = FPlatformTime::Seconds() - Sent;
}

void FDashClient::Tick(double RealTime)
{
	if (Order.Status == EDashOrder::Sending && !bWaiting && NextSend > 0.0 && RealTime >= NextSend)
	{
		NextSend = 0.0;
		Send();
		return;
	}
	if (Order.Status != EDashOrder::Running)
	{
		return;
	}
	if (RealTime - Order.SentReal > TimeLimit)
	{
		// 제한 시간: 끝나지 않은 단계를 실패로
		for (FDashJob& Job : Order.Jobs)
		{
			if (Job.Status == EDashJob::Queued || Job.Status == EDashJob::Running)
			{
				Job.Status = EDashJob::Failed;
				Job.Failure = TEXT("TIMEOUT");
			}
		}
		Order.Error.RemoveFromEnd(TEXT(". 다시 묻는 중"));
		Order.Status = EDashOrder::Done;
		Order.ElapsedS = RealTime - Order.SentReal;
		return;
	}
	if (!bWaiting && RealTime >= NextPoll)
	{
		Poll();
	}
}

void FDashClient::Poll()
{
	const FString Base = UTwinDashboardSettings::Server();
	const TSharedRef<IHttpRequest, ESPMode::ThreadSafe> Request = FHttpModule::Get().CreateRequest();
	Request->SetURL(OrderEndpoint(Base, TEXT("api/orders/") + Order.OrderId));
	Request->SetVerb(TEXT("GET"));
	Request->SetTimeout(ReplyLimit);
	const TWeakPtr<FDashClient> Weak = AsShared();
	Request->OnProcessRequestComplete().BindLambda([Weak, Key = IdempotencyKey](FHttpRequestPtr, FHttpResponsePtr Response, bool bOk)
	{
		const TSharedPtr<FDashClient> Self = Weak.Pin();
		if (!Self.IsValid() || Self->IdempotencyKey != Key)
		{
			return;
		}
		Self->bWaiting = false;
		Self->NextPoll = FPlatformTime::Seconds() + PollInterval;
		const int32 Code = bOk && Response.IsValid() ? Response->GetResponseCode() : 0;
		if (Code == 200 && Self->Order.Status == EDashOrder::Running)
		{
			Self->Order.Error.Reset();
			Self->Parse(Response->GetContentAsString());
		}
		else if (Self->Order.Status == EDashOrder::Running)
		{
			// 가짜 응답으로 바꾸지 않고 다음 물음을 기다린다
			Self->Order.Error = Code == 0 ? FString(TEXT("서버 응답 없음. 다시 묻는 중")) : FString::Printf(TEXT("서버 오류 (%d). 다시 묻는 중"), Code);
			UE_LOG(LogTitanic, Warning, TEXT("대응안 상태를 묻다 실패 (응답 %d)"), Code);
		}
	});
	bWaiting = true;
	Request->ProcessRequest();
}

void FDashClient::Parse(const FString& Body)
{
	TSharedPtr<FJsonObject> Root;
	if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Body), Root) || !Root.IsValid())
	{
		return;
	}
	Root->TryGetStringField(TEXT("order_id"), Order.OrderId);
	const auto Number = [](const TSharedPtr<FJsonObject>& O, const TCHAR* Name) { double V = 0.0; O->TryGetNumberField(Name, V); return V; };
	const auto Maybe = [](const TSharedPtr<FJsonObject>& O, const TCHAR* Name) { double V = 0.0; return O->TryGetNumberField(Name, V) ? V : -1.0; };   // null 이나 없으면 -1
	const TArray<TSharedPtr<FJsonValue>>* Jobs = nullptr;
	if (Root->TryGetArrayField(TEXT("jobs"), Jobs))
	{
		for (const TSharedPtr<FJsonValue>& Value : *Jobs)
		{
			const TSharedPtr<FJsonObject> J = Value->AsObject();
			const int32 L = J.IsValid() ? LevelOf(J->GetStringField(TEXT("level"))) : INDEX_NONE;
			if (L == INDEX_NONE)
			{
				continue;
			}
			FDashJob& Job = Order.Jobs[L];
			Job.Level = L;
			J->TryGetStringField(TEXT("job_id"), Job.JobId);
			FString Status;
			J->TryGetStringField(TEXT("status"), Status);
			Job.Status = Status == TEXT("DONE") ? EDashJob::Done : Status == TEXT("FAILED") ? EDashJob::Failed : Status == TEXT("RUNNING") ? EDashJob::Running
				: Status == TEXT("CANCELLED") ? EDashJob::Cancelled : EDashJob::Queued;
			J->TryGetStringField(TEXT("failure_reason"), Job.Failure);
			const TSharedPtr<FJsonObject>* Summary = nullptr;
			if (J->TryGetObjectField(TEXT("summary"), Summary))
			{
				const TSharedPtr<FJsonObject>& S = *Summary;
				FDashSummary& Out = Job.Summary;
				Job.bSummary = true;
				Out.Relocations = static_cast<int32>(Number(S, TEXT("relocations")));
				Out.OutOfOrder = static_cast<int32>(Number(S, TEXT("out_of_order")));
				Out.Blocked = static_cast<int32>(Number(S, TEXT("blocked")));
				Out.NotLoaded = FMath::RoundToInt32(Maybe(S, TEXT("not_loaded")));
				Out.LoadAllS = Maybe(S, TEXT("load_time_all_s"));
				(Out.LoadAllS >= 0.0 ? Out.LoadFirstS : Out.LoadAllS) = Number(S, TEXT("load_time_s"));
				Out.ExitWaitAvgS = Maybe(S, TEXT("exit_wait_avg_s"));
				Out.ExitWaitMaxS = Maybe(S, TEXT("exit_wait_max_s"));
				Out.Departures = static_cast<int32>(Number(S, TEXT("departures")));
				Out.Moved = static_cast<int32>(Number(S, TEXT("moved")));
				Out.AmrWorkS = Number(S, TEXT("amr_work_s"));
				Out.AmrDistanceM = Maybe(S, TEXT("amr_distance_m"));
				Out.Ships.Reset();
				const TArray<TSharedPtr<FJsonValue>>* Ships = nullptr;
				if (S->TryGetArrayField(TEXT("ships"), Ships))
				{
					for (const TSharedPtr<FJsonValue>& ShipValue : *Ships)
					{
						const TSharedPtr<FJsonObject> Ship = ShipValue->AsObject();
						FDashShipEta& Eta = Out.Ships.AddDefaulted_GetRef();
						Ship->TryGetStringField(TEXT("ship"), Eta.Ship);
						Eta.PlannedS = Number(Ship, TEXT("planned_s"));
						Eta.ExpectedS = Number(Ship, TEXT("expected_s"));
						Eta.DoneS = Maybe(Ship, TEXT("done_s"));
						Eta.NotLoaded = FMath::RoundToInt32(Maybe(Ship, TEXT("not_loaded")));
						Ship->TryGetBoolField(TEXT("on_time"), Eta.bOnTime);
					}
				}
			}
			const TArray<TSharedPtr<FJsonValue>>* Moves = nullptr;
			if (J->TryGetArrayField(TEXT("moves"), Moves))
			{
				Job.Moves.Reset();
				for (const TSharedPtr<FJsonValue>& MoveValue : *Moves)
				{
					const TSharedPtr<FJsonObject> M = MoveValue->AsObject();
					FDashMove& Move = Job.Moves.AddDefaulted_GetRef();
					Move.Order = static_cast<int32>(Number(M, TEXT("order")));
					M->TryGetStringField(TEXT("vin"), Move.Vin);
					M->TryGetStringField(TEXT("from_slot"), Move.From);
					M->TryGetStringField(TEXT("to_slot"), Move.To);
				}
				Job.Moves.Sort([](const FDashMove& A, const FDashMove& B) { return A.Order < B.Order; });
			}
			const TArray<TSharedPtr<FJsonValue>>* Assigns = nullptr;
			if (J->TryGetArrayField(TEXT("assignments"), Assigns))
			{
				Job.Assignments.Reset();
				for (const TSharedPtr<FJsonValue>& AssignValue : *Assigns)
				{
					const TSharedPtr<FJsonObject> A = AssignValue->AsObject();
					FDashAssign& Assign = Job.Assignments.AddDefaulted_GetRef();
					A->TryGetStringField(TEXT("vin"), Assign.Vin);
					double Seq = -1.0;
					A->TryGetNumberField(TEXT("seq"), Seq);
					Assign.Seq = static_cast<int64>(Seq);
					A->TryGetStringField(TEXT("slot"), Assign.Slot);
				}
			}
			// 로봇 배분 (선택): {"B": {"park": 8, "relocate": 4}, ...}
			const TSharedPtr<FJsonObject>* Robots = nullptr;
			if (J->TryGetObjectField(TEXT("robots"), Robots) && Robots->IsValid())
			{
				Job.Robots.Reset();
				for (const TPair<FString, TSharedPtr<FJsonValue>>& It : (*Robots)->Values)
				{
					const TSharedPtr<FJsonObject>* Hub = nullptr;
					if (It.Value.IsValid() && It.Value->TryGetObject(Hub) && Hub->IsValid())
					{
						FDashRobots& R = Job.Robots.AddDefaulted_GetRef();
						R.Hub = It.Key;
						R.Park = FMath::RoundToInt32(Maybe(*Hub, TEXT("park")));
						R.Relocate = FMath::Max(0, static_cast<int32>(Number(*Hub, TEXT("relocate"))));
					}
				}
			}
		}
	}
	const TSharedPtr<FJsonObject>* Rec = nullptr;
	if (Root->TryGetObjectField(TEXT("recommendation"), Rec) && Rec->IsValid())
	{
		Order.Recommended = LevelOf((*Rec)->GetStringField(TEXT("level")));
		(*Rec)->TryGetStringField(TEXT("reason"), Order.Reason);
	}
	FString Status;
	Root->TryGetStringField(TEXT("status"), Status);
	bool bAllEnded = true;
	for (const FDashJob& Job : Order.Jobs)
	{
		bAllEnded &= Job.Status == EDashJob::Done || Job.Status == EDashJob::Failed || Job.Status == EDashJob::Cancelled;
	}
	if (Status == TEXT("CANCELLED"))
	{
		// 취소된 요청은 더 바뀌지 않는다. 다시 묻지 않는다
		Order.Status = EDashOrder::Done;
		Order.Error = TEXT("취소된 요청입니다. 새로 요청해 주세요.");
		Order.ElapsedS = FPlatformTime::Seconds() - Order.SentReal;
	}
	else if (Status == TEXT("DONE") || (bAllEnded && Order.Recommended != INDEX_NONE))
	{
		Order.Status = EDashOrder::Done;
		Order.ElapsedS = FPlatformTime::Seconds() - Order.SentReal;
	}
}

void FDashClient::Retry(int32 Level)
{
	if (Level < 0 || Level >= DashLevels || Order.Jobs[Level].Status != EDashJob::Failed)
	{
		return;
	}
	if (!CanSend(FactoryRef.Get()))
	{
		Order.Error = NoSend();
		UE_LOG(LogTitanic, Warning, TEXT("계산 요청을 보내지 않았습니다: %s"), NoSend());
		return;
	}
	if (Order.bFake)
	{
		// 가짜 응답은 처음부터 다시 만든다
		if (const ATwinFactory* Factory = FactoryRef.Get())
		{
			FDashOrder Fresh;
			FakeOrder(*Factory, Order.Event, Fresh);
			Order.Jobs[Level] = Fresh.Jobs[Level];
		}
		return;
	}
	if (Order.OrderId.IsEmpty())
	{
		// 서버에 닿지 않아 접수되지 않았다. 같은 본문과 키로 다시 보낸다 (응답만 잃었으면 서버는 앞의 주문을 돌려준다)
		for (FDashJob& Each : Order.Jobs)
		{
			Each.Status = EDashJob::Queued;
			Each.Failure.Reset();
		}
		Order.Error.Reset();
		Order.Status = EDashOrder::Sending;
		Order.SentReal = FPlatformTime::Seconds();
		Start();
		return;
	}
	FDashJob& Job = Order.Jobs[Level];
	Job.Status = EDashJob::Queued;
	Job.Failure.Reset();
	Order.Error.Reset();
	Order.Status = EDashOrder::Running;
	Order.SentReal = FPlatformTime::Seconds();
	const FString Base = UTwinDashboardSettings::Server();
	const TSharedRef<IHttpRequest, ESPMode::ThreadSafe> Request = FHttpModule::Get().CreateRequest();
	Request->SetURL(OrderEndpoint(Base, FString::Printf(TEXT("api/orders/%s/jobs/%s/attempts"), *Order.OrderId, *Job.JobId)));
	Request->SetVerb(TEXT("POST"));
	Request->SetTimeout(ReplyLimit);
	const TWeakPtr<FDashClient> Weak = AsShared();
	Request->OnProcessRequestComplete().BindLambda([Weak, Key = IdempotencyKey, Level](FHttpRequestPtr, FHttpResponsePtr Response, bool bOk)
	{
		const TSharedPtr<FDashClient> Self = Weak.Pin();
		const int32 Code = bOk && Response.IsValid() ? Response->GetResponseCode() : 0;
		// 409: 화면에서만 제한 시간이 지났고 서버는 아직 계산 중이거나 끝냈다. 상태를 다시 물어 받는다
		if (Self.IsValid() && Self->IdempotencyKey == Key && Code != 409 && (Code == 0 || Code >= 400))
		{
			Self->Order.Jobs[Level].Status = EDashJob::Failed;
			Self->Order.Jobs[Level].Failure = Code == 0 ? FString(TEXT("서버 연결 안 됨")) : FString::Printf(TEXT("응답 %d"), Code);
			const bool bLeft = Algo::AnyOf(Self->Order.Jobs, [](const FDashJob& J) { return J.Status == EDashJob::Queued || J.Status == EDashJob::Running; });
			Self->Order.Status = bLeft ? EDashOrder::Running : EDashOrder::Done;
		}
	});
	Request->ProcessRequest();
	NextPoll = FPlatformTime::Seconds() + PollInterval;
}

FDashImpact FDashClient::Impact(const ATwinFactory& Factory, const FDashEventInput& Event)
{
	FDashImpact Out;
	const Twin::FVehicleLog& Log = Factory.GetVehicleLog();
	const Twin::FYardFlow& Flow = Factory.GetYardFlow();
	const Twin::FSailingPlan& Sailing = Factory.GetSailingPlan();
	const double T = Factory.GetSimTime();
	const int Next = Sailing.Next(T);
	const std::string ShipId = Next >= 0 ? Sailing.Ships()[static_cast<size_t>(Next)].Ship : std::string();
	if (Next >= 0)
	{
		Out.Ship = OrderUtf8(ShipId);
		Out.ToDeparture = Sailing.Ships()[static_cast<size_t>(Next)].Departure - T;
	}
	for (int32 I = 1; Flow.IsReady() && I < Flow.NumSources(); ++I)     // EV 공장(0)은 라인과 묶여 있어 늦출 수 없다
	{
		const FString Id = OrderUtf8(Flow.Source(I).Id);
		if (Factory.HasSourceDelay(I) && Event.Factories.Contains(Id))
		{
			Out.DelayLeft.Add(Id);
		}
		Out.Factories.Add(Id);
	}
	const auto OnShip = [&ShipId](const Twin::FVehicleRecord& R) { return !ShipId.empty() && (R.Ship.empty() ? R.PlanShip : R.Ship) == ShipId; };
	switch (Event.Kind)
	{
	case EDashEvent::ZoneClosed:
	{
		const TArray<int32> Closed = ClosedSlots(Factory, Event);
		const TSet<int32> Set(Closed);
		Out.Slots = Closed.Num();
		for (const int32 Slot : Closed)
		{
			const int64 V = Log.Slots()[static_cast<size_t>(Slot)].Vehicle;
			if (V >= 0)
			{
				++Out.Parked;
				++Out.ParkedOf.FindOrAdd(OrderUtf8(Log.Slots()[static_cast<size_t>(Slot)].Zone));
				Out.ShipCars += OnShip(Log.Vehicles()[static_cast<size_t>(V)]) ? 1 : 0;
			}
		}
		for (const Twin::FYardTarget& Target : Factory.GetYardFrame().Targets)
		{
			if (Set.Contains(Target.Slot))
			{
				++Out.Incoming;
				const Twin::FVehicleRecord* R = Factory.GetRecord(Target.Sequence);
				Out.ShipCars += R && OnShip(*R) ? 1 : 0;
			}
		}
		break;
	}
	case EDashEvent::AmrFault:
	{
		// 고른 AMR 의 인계 구역 (AMR-B17 → B). 여러 구역이면 모두 더한다
		for (int32 H = 0; Flow.IsReady() && H < Flow.NumHubs(); ++H)
		{
			const FString Id = OrderUtf8(Flow.HubId(H));
			int32 Down = 0;
			for (const FString& Amr : Event.Amrs)
			{
				Down += Amr.StartsWith(TEXT("AMR-") + Id) ? 1 : 0;
			}
			if (Down > 0)
			{
				const int32 Pairs = OrderHubPairs(Flow, Id);
				Out.Hub += (Out.Hub.IsEmpty() ? TEXT("") : TEXT(" · ")) + Id;
				Out.HubRobots += Pairs;
				Out.HubLeft += FMath::Max(1, Pairs - Down);          // 인계 구역마다 하나는 남긴다
			}
		}
		break;
	}
	default:
	{
		for (const Twin::FVehicleRecord& R : Log.Vehicles())
		{
			if (R.State == Twin::EVehicleState::OnLine && Event.Factories.Contains(OrderUtf8(R.Factory)))
			{
				++Out.FactoryCars;
				Out.ShipCars += OnShip(R) ? 1 : 0;
			}
		}
		break;
	}
	}
	return Out;
}
