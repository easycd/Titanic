#include "Dashboard/DashResult.h"

#include "Dashboard/DashCommon.h"
#include "Dashboard/DashSettings.h"
#include "HttpModule.h"
#include "Interfaces/IHttpRequest.h"
#include "Interfaces/IHttpResponse.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Policies/CondensedJsonPrintPolicy.h"
#include "Serialization/JsonWriter.h"
#include "Titanic.h"
#include "TwinFactory.h"
#include "Widgets/Layout/SWrapBox.h"

#define LOCTEXT_NAMESPACE "DashResult"

using namespace DashUi;

// 이름이 다른 파일의 도구와 겹치지 않게 (unity 빌드)
namespace DashResultDetail
{
using FDash = TSharedPtr<STwinDashboard>;
using FResultWriter = TJsonWriter<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>;

constexpr double Overtime = 6.0 * 3600.0;                   // 출항 뒤 이만큼 지나도 다 싣지 못하면 거기서 잰다

FString ResultUtf8(const std::string& Text)
{
	return Dash::Utf8(Text);
}

int32 PairByName(const Twin::FYardFlow& Flow, const FString& Amr)
{
	for (int32 P = 0; P < Flow.NumPairs(); ++P)
	{
		if (Amr == TEXT("AMR-") + ResultUtf8(Flow.PairName(P)))
		{
			return P;
		}
	}
	return INDEX_NONE;
}

// 걸리는 시간. 0 도 "0분" 으로
FString Span(double Seconds)
{
	return FMath::Abs(Seconds) < 30.0 ? FString(TEXT("0분")) : Duration(FMath::Abs(Seconds));
}

FString Signed(double Seconds)
{
	if (FMath::Abs(Seconds) < 30.0)
	{
		return TEXT("동일");
	}
	return (Seconds > 0.0 ? TEXT("+") : TEXT("−")) + Span(Seconds);
}

FString SignedCount(int64 Value, const TCHAR* Unit)
{
	return Value == 0 ? FString(TEXT("동일")) : FString::Printf(TEXT("%s%s%s"), Value > 0 ? TEXT("+") : TEXT("−"), *Num(FMath::Abs(Value)), Unit);
}

// 10 km 부터는 소수점 없이
FString KmText(double Meters)
{
	return Meters < 9950.0 ? FString::Printf(TEXT("%.1f km"), Meters / 1000.0) : Num(FMath::RoundToInt64(Meters / 1000.0)) + TEXT(" km");
}

const FDashShipEta* EtaOf(const FDashSummary& S, const FString& Ship)
{
	return S.Ships.FindByPredicate([&Ship](const FDashShipEta& E) { return E.Ship == Ship; });
}

FString EtaText(const FDashShipEta* E)
{
	if (!E)
	{
		return TEXT("-");
	}
	return FString::Printf(TEXT("%s · %s"), *TimeOfDay(E->ExpectedS), E->bOnTime ? TEXT("정시") : TEXT("지연"));
}

// 배 하나의 선적 시간(base_s 부터). 먼저 떠나는 배는 응답의 load_time_s 다. 모든 배를 센 옛 응답이면 배별 끝난 시각(done_s)을 쓰고,
// 그것도 없으면 정시인 배는 늦어도 언제까지인지만 안다
struct FShipLoad
{
	double Seconds = -1.0;                                   // 음수면 모름
	bool bWithin = false;                                    // Seconds 이내
	bool bLeft = false;                                      // 미선적 차량을 빼고 끝난 시간
};

FShipLoad ShipLoad(const FDashOrder& O, int32 Level, const FString& Ship)
{
	const FDashSummary& S = O.Jobs[Level].Summary;
	const double BaseS = O.BaseS;
	const FDashShipEta* E = EtaOf(S, Ship);
	FShipLoad Out;
	if (S.LoadFirstS >= 0.0 && Ship == O.FirstShip())
	{
		Out.Seconds = S.LoadFirstS;
		Out.bLeft = E && E->NotLoaded > 0;
	}
	else if (E && E->DoneS >= BaseS)
	{
		Out.Seconds = E->DoneS - BaseS;
	}
	else if (E && E->bOnTime)
	{
		Out.bWithin = S.Ships.Num() > 1;
		Out.Seconds = Out.bWithin ? FMath::Min(E->PlannedS - BaseS, S.LoadAllS) : S.LoadAllS;
	}
	else if (E && E->ExpectedS > E->PlannedS)
	{
		Out.Seconds = E->ExpectedS - BaseS;
	}
	return Out;
}

// 잰 배(실제값이 없으면 먼저 떠나는 배). 실제값은 이 배만 재므로 예측값도 이 배끼리 견준다
FString MeasuredShip(const FDashRun& Run)
{
	return !Run.Actual.Ships.IsEmpty() ? Run.Actual.Ships[0].Ship : Run.Order.FirstShip();
}

FString ShipLoadText(const FShipLoad& L)
{
	return L.Seconds < 0.0 ? FString(TEXT("-")) : Span(L.Seconds) + (L.bWithin ? TEXT(" 이내") : TEXT(""));
}

// 결과 표의 한 줄. 지표, 미대응(예측값), 예측값, 실제값, 예측 오차(실제값 − 예측값), 미대응 대비(예측값 − 미대응)
struct FRow
{
	FString Cells[6];
	int32 Tone[6] = {0, 0, 0, 0, 0, 0};                      // 0 보통, 1 정시(좋음), 2 지연(나쁨)
};

// 끝까지 실어서 선적 시간을 잴 수 있었나. 중간에 멈춘 값으로는 단축 시간을 말할 수 없다
bool Measured(const FDashRun& Run)
{
	return Run.bFinished && !Run.bPartial;
}

// 미선적 차량의 실제값. 배가 여럿이면 배마다 나눈 수도 ("877대 (S1 277 · S2 600)")
FString LeftText(const FDashRun& Run)
{
	FString Ships;
	for (const TPair<FString, int32>& L : Run.LeftByShip)
	{
		Ships += FString::Printf(TEXT("%s%s %s"), Ships.IsEmpty() ? TEXT("") : TEXT(" · "), *L.Key, *Num(L.Value));
	}
	return Num(Run.Actual.NotLoaded) + TEXT("대") + (Run.LeftByShip.Num() > 1 && Run.Actual.NotLoaded > 0 ? TEXT(" (") + Ships + TEXT(")") : FString());
}

// 미선적 차량의 예측값. 응답에 배별 수가 있으면 실제값처럼 나눈다
FString LeftText(const FDashSummary& S)
{
	FString Ships;
	for (const FDashShipEta& E : S.Ships)
	{
		if (E.NotLoaded >= 0)
		{
			Ships += FString::Printf(TEXT("%s%s %s"), Ships.IsEmpty() ? TEXT("") : TEXT(" · "), *E.Ship, *Num(E.NotLoaded));
		}
	}
	return S.NotLoaded < 0 ? FString(TEXT("-")) : Num(S.NotLoaded) + TEXT("대") + (S.Ships.Num() > 1 && S.NotLoaded > 0 && !Ships.IsEmpty() ? TEXT(" (") + Ships + TEXT(")") : FString());
}

// 미대응과 적용한 대응안의 예측값을 견준 것. 비교 카드, 최적화 효과와 같은 GainOf 다.
// 미대응은 시뮬레이션으로 돌리지 않아 실제값이 없다. 예측값과 실제값을 견주면 예측 오차가 효과에 섞이므로 실제값은 쓰지 않는다
bool HasGain(const FDashRun& Run)
{
	return Run.Level >= 0 && Run.Level < DashLevels && Run.Order.Jobs[0].bSummary && Run.Order.Jobs[Run.Level].bSummary;
}

FDashGain RunGain(const FDashRun& Run)
{
	return HasGain(Run) ? GainOf(Run.Order, Run.Level) : FDashGain();
}

bool IsCount(const FDashGain& G)
{
	return G.By == FDashGain::EBy::Cars || G.By == FDashGain::EBy::Ships;
}

// 지연인데 몇 시간인지 모르는 배. 미선적 차량이 남으면 예상 출항이 계획 그대로다
bool LateUnknown(const FDashShipEta* E)
{
	return E && !E->bOnTime && E->ExpectedS <= E->PlannedS;
}

TArray<FRow> Rows(const FDashRun& Run)
{
	TArray<FRow> Out;
	const FDashOrder& O = Run.Order;
	const bool bLevel = Run.Level >= 0 && Run.Level < DashLevels;
	const FDashSummary& N = O.Jobs[0].Summary;
	const FDashSummary& P = bLevel ? O.Jobs[Run.Level].Summary : N;
	const FDashSummary& A = Run.Actual;
	const auto Add = [&Out](const FString& Name, const FString& None, const FString& Pred, const FString& Act, const FString& Err, const FString& Versus) -> FRow&
	{
		FRow& R = Out.AddDefaulted_GetRef();
		R.Cells[0] = Name;
		R.Cells[1] = None;
		R.Cells[2] = Pred;
		R.Cells[3] = Act;
		R.Cells[4] = Err;
		R.Cells[5] = Versus;
		return R;
	};
	{
		// 응답에 not_loaded 가 없거나, 다 싣기 전에 멈추고 쟀으면 "-"
		const bool bAct = A.NotLoaded >= 0 && !Run.bPartial;
		FRow& R = Add(TEXT("미선적 차량"), LeftText(N), LeftText(P), bAct ? LeftText(Run) : FString(TEXT("-")),
			bAct && P.NotLoaded >= 0 ? SignedCount(A.NotLoaded - P.NotLoaded, TEXT("대")) : FString(TEXT("-")),
			P.NotLoaded >= 0 && N.NotLoaded >= 0 ? SignedCount(P.NotLoaded - N.NotLoaded, TEXT("대")) : FString(TEXT("-")));
		R.Tone[1] = N.NotLoaded > 0 ? 2 : 0;
		R.Tone[2] = P.NotLoaded > 0 ? 2 : 0;
		R.Tone[3] = bAct && A.NotLoaded > 0 ? 2 : 0;
		const FDashGain G = RunGain(Run);
		R.Tone[5] = G.By != FDashGain::EBy::Cars ? 0 : G.IsWorse() ? 2 : 1;
	}
	{
		// 모든 배로 본다. 실제값은 잰 배만 재므로 배가 여럿이면 없다. 가짜 응답은 먼저 떠나는 배만 안다
		const EDashSpan Range = N.LoadAllS >= 0.0 || P.LoadAllS >= 0.0 ? EDashSpan::All : EDashSpan::First;
		const bool bDone = Measured(Run) && (Range == EDashSpan::First || O.NumShips() <= 1);
		const FString None = TEXT("-");
		const auto At = [&O, Range](const FDashSummary& S) { return LoadS(S, Range) < 0.0 ? FString(TEXT("-")) : Clock(O.BaseS + LoadS(S, Range), false); };
		Add(SpanName(O, Range) + TEXT("선적 완료 시각"), At(N), At(P), bDone ? Clock(Run.LoadStart + A.LoadFirstS, false) : None,
			bDone ? Signed(A.LoadFirstS - LoadS(P, Range)) : None,
			TimeGainText(GainOf(O, Run.Level, Range)));
	}
	const FDashSummary& Names = P.Ships.IsEmpty() ? N : P;
	const FString First = MeasuredShip(Run);
	if (!First.IsEmpty())
	{
		// 위의 선적 완료 시각은 모든 배, 이 줄은 잰 배만이다
		const FShipLoad LN = ShipLoad(O, 0, First), LP = ShipLoad(O, bLevel ? Run.Level : 0, First);
		const bool bDone = Measured(Run);
		const auto Exact = [bDone](const FShipLoad& L) { return bDone && L.Seconds >= 0.0 && !L.bWithin && !L.bLeft; };
		// 끝난 시각이 없는 정시 배는 언제까지인지만 알아서, 대응안이 그러면 "이상" 이고 미대응이 그러면 모른다
		const double Cut = LN.Seconds - LP.Seconds;
		const bool bCut = LN.Seconds >= 0.0 && LP.Seconds >= 0.0 && !LN.bWithin && (!LP.bWithin || Cut >= 30.0);
		Add(First + TEXT(" 선적 시간"), ShipLoadText(LN), ShipLoadText(LP), bDone ? Span(A.LoadFirstS) : FString(TEXT("-")),
			Exact(LP) ? Signed(A.LoadFirstS - LP.Seconds) : FString(TEXT("-")),
			!bCut ? FString(TEXT("-")) : N.LoadFirstS >= 0.0 && P.LoadFirstS >= 0.0 ? TimeGainText(GainOf(O, Run.Level, EDashSpan::First)) : FMath::Abs(Cut) < 30.0 ? FString(TEXT("동일")) : Span(Cut) + (LP.bWithin ? TEXT(" 이상 단축") : Cut > 0.0 ? TEXT(" 단축") : TEXT(" 늘어남")));
	}
	for (const FDashShipEta& Plan : Names.Ships)
	{
		const FDashShipEta* EN = EtaOf(N, Plan.Ship);
		const FDashShipEta* EP = EtaOf(P, Plan.Ship);
		const FDashShipEta* EA = EtaOf(A, Plan.Ship);
		FRow& R = Add(FString::Printf(TEXT("%s 출항 (계획 %s)"), *Plan.Ship, *DayClock(Plan.PlannedS, O.BaseS)), EtaText(EN), EtaText(EP), EtaText(EA),
			EA && EP && !LateUnknown(EP) ? Signed(EA->ExpectedS - EP->ExpectedS) : FString(TEXT("-")),
			!EP || !EN ? FString(TEXT("-")) : EP->bOnTime != EN->bOnTime ? FString(EP->bOnTime ? TEXT("지연 → 정시") : TEXT("정시 → 지연")) : LateUnknown(EN) || LateUnknown(EP) ? FString(TEXT("-"))
				: FMath::Abs(EN->ExpectedS - EP->ExpectedS) < 30.0 ? FString(TEXT("동일")) : Span(EN->ExpectedS - EP->ExpectedS) + (EN->ExpectedS > EP->ExpectedS ? TEXT(" 단축") : TEXT(" 늦어짐")));
		R.Tone[1] = EN ? (EN->bOnTime ? 1 : 2) : 0;
		R.Tone[2] = EP ? (EP->bOnTime ? 1 : 2) : 0;
		R.Tone[3] = EA ? (EA->bOnTime ? 1 : 2) : 0;
		R.Tone[5] = Run.Level > 0 && EP && EN && EP->bOnTime != EN->bOnTime ? (EP->bOnTime ? 1 : 2) : 0;
	}
	Add(TEXT("재배치 차량"), Num(N.Moved) + TEXT("대"), Num(P.Moved) + TEXT("대"), Num(A.Moved) + TEXT("대"), SignedCount(A.Moved - P.Moved, TEXT("대")), SignedCount(P.Moved - N.Moved, TEXT("대")));
	Add(TEXT("건너뛴 작업"), Num(N.Blocked) + TEXT("건"), Num(P.Blocked) + TEXT("건"), Num(A.Blocked) + TEXT("건"), SignedCount(A.Blocked - P.Blocked, TEXT("건")), SignedCount(P.Blocked - N.Blocked, TEXT("건")));
	Add(TEXT("AMR 작업 시간"), Span(N.AmrWorkS), Span(P.AmrWorkS), Span(A.AmrWorkS), Signed(A.AmrWorkS - P.AmrWorkS), Signed(P.AmrWorkS - N.AmrWorkS));
	// 옛 응답의 재이동과 거리는 모든 배라서, 잰 배까지인 실제값과 견주지 않는다
	const bool bSame = P.LoadFirstS >= 0.0 || O.NumShips() <= 1;
	Add(RehandleName(O, P), Num(N.Relocations) + TEXT("회"), Num(P.Relocations) + TEXT("회"), Num(A.Relocations) + TEXT("회"), bSame ? SignedCount(A.Relocations - P.Relocations, TEXT("회")) : FString(TEXT("-")), SignedCount(P.Relocations - N.Relocations, TEXT("회")));
	Add(TEXT("선적 순서 위반"), Num(N.OutOfOrder) + TEXT("대"), Num(P.OutOfOrder) + TEXT("대"), Num(A.OutOfOrder) + TEXT("대"), SignedCount(A.OutOfOrder - P.OutOfOrder, TEXT("대")), SignedCount(P.OutOfOrder - N.OutOfOrder, TEXT("대")));
	// 서버가 null 로 준 값(-1)은 "-", 그 값이 들어간 차이도 "-"
	const auto Km = [](double M) { return M < 0.0 ? FString(TEXT("-")) : KmText(M); };
	const auto SignedKm = [](double X, double Y)
	{
		const double M = X - Y;
		return X < 0.0 || Y < 0.0 ? FString(TEXT("-")) : FMath::Abs(M) < 50.0 ? FString(TEXT("동일")) : (M > 0.0 ? TEXT("+") : TEXT("−")) + KmText(FMath::Abs(M));
	};
	Add(DistanceName(O, P), Km(N.AmrDistanceM), Km(P.AmrDistanceM), Km(A.AmrDistanceM), bSame ? SignedKm(A.AmrDistanceM, P.AmrDistanceM) : FString(TEXT("-")), SignedKm(P.AmrDistanceM, N.AmrDistanceM));
	// 응답에 그 단계의 예측값이 없으면 그 칸과 그것으로 셈한 칸은 "-"
	const bool bNone = O.Jobs[0].bSummary, bPred = bLevel && O.Jobs[Run.Level].bSummary;
	for (FRow& R : Out)
	{
		const bool bShow[6] = {true, bNone, bPred, true, bPred, bNone && bPred && Run.Level > 0};    // 미대응을 적용했으면 견줄 대응안이 없다
		for (int32 C = 1; C < 6; ++C)
		{
			if (!bShow[C])
			{
				R.Cells[C] = TEXT("-");
				R.Tone[C] = 0;
			}
		}
	}
	return Out;
}
}

using namespace DashResultDetail;

void DashResult::Begin(ATwinFactory& Factory, const FDashOrder& Order, int32 Level, FDashRun& Run)
{
	Run = FDashRun();
	Run.bActive = true;
	Run.Level = Level;
	Run.Order = Order;
	Run.T0 = Factory.GetSimTime();
	Run.Stamp = Factory.GetRecordingStamp();
	for (const Twin::FVehicleRecord& Record : Factory.GetVehicleLog().Vehicles())
	{
		Run.Parked0 += Record.State == Twin::EVehicleState::Parked ? 1 : 0;
	}
	const Twin::FYardFlow& Flow = Factory.GetYardFlow();
	const Twin::FVehicleLog& Log = Factory.GetVehicleLog();
	const FDashEventInput& E = Order.Event;

	// 이벤트의 효과. start_s(접수 시각 + 고른 "몇 시간 뒤")부터, 끝나는 시각은 start_s 부터 잰다
	const double Begins = FMath::Max(Run.T0, E.StartS);
	const double Until = E.DurationS < 0.0 ? -1.0 : Begins + E.DurationS;
	Run.EventStart = Begins;
	switch (E.Kind)
	{
	case EDashEvent::ZoneClosed:
		Factory.CloseSlots(FDashClient::ClosedSlots(Factory, E), Begins, Until);
		break;
	case EDashEvent::AmrFault:
	{
		TArray<int32> Pairs;
		for (const FString& Amr : E.Amrs)
		{
			const int32 P = PairByName(Flow, Amr);
			if (P != INDEX_NONE)
			{
				Pairs.Add(P);
			}
		}
		Factory.SetAmrDown(Pairs, Begins, Until);
		break;
	}
	default:
	{
		TArray<FString> Missed;
		for (const FString& Id : E.Factories)
		{
			int32 Source = INDEX_NONE;
			for (int32 I = 0; Flow.IsReady() && I < Flow.NumSources(); ++I)
			{
				Source = ResultUtf8(Flow.Source(I).Id) == Id ? I : Source;
			}
			if (!Factory.DelaySource(Source, E.Count, E.DelayS, Begins))
			{
				Missed.Add(Id);
			}
		}
		if (!Missed.IsEmpty())
		{
			Run.Note = FString::Printf(TEXT("%s 공장의 출고 지연은 적용하지 못했습니다 (EV 공장은 라인과 묶여 있어 늦출 수 없습니다)."), *FDashEventInput::Names(Missed));
		}
		break;
	}
	}

	// 재배치 목록과 칸 배정. 목록을 받을 때 건너뛴 줄도 실제값의 blocked 에 넣는다
	Run.Carried = Flow.NumRelocQueued();
	Run.Skipped0 = Flow.NumRelocSkipped();
	Run.ClosedSkipped0 = Flow.RelocSkipWhy(4);
	if (Level >= 0 && Level < DashLevels)
	{
		const FDashJob& Job = Order.Jobs[Level];
		if (Level > 0 && E.Kind == EDashEvent::ZoneClosed && Begins > Run.T0)
		{
			// 대응안을 적용하면 곧 사용 불가가 될 칸에는 새 차를 세우지 않는다. 미대응은 사용 불가가 시작될 때까지 세운다
			Factory.HoldSlots(FDashClient::ClosedSlots(Factory, E));
		}
		std::vector<Twin::FYardRelocation> List;
		for (const FDashMove& M : Job.Moves)
		{
			int64 Sequence = 0;
			const int From = Log.FindSlot(TCHAR_TO_UTF8(*M.From));
			const int To = Log.FindSlot(TCHAR_TO_UTF8(*M.To));
			if (From < 0 || To < 0 || !Factory.FindVehicle(M.Vin, 0, Sequence))
			{
				++Run.Rejected;
				continue;
			}
			List.push_back({Sequence, From, To});
		}
		if (!List.empty())
		{
			Factory.QueueRelocations(List);
		}
		TMap<FString, int32> Slots;
		for (const FDashAssign& A : Job.Assignments)
		{
			const int Slot = Log.FindSlot(TCHAR_TO_UTF8(*A.Slot));
			if (Slot < 0 || A.Vin.IsEmpty())
			{
				++Run.Rejected;
				continue;
			}
			Slots.Add(A.Vin, Slot);
		}
		Run.Assigned = Factory.AddSlotOverrides(Slots);
		// 로봇 배분. 측정이 끝날 때까지 쓴다 (STwinDashboard::FinishRun 이 기본 규칙으로 돌린다)
		for (const FDashRobots& R : Job.Robots)
		{
			// 앞 이벤트의 재배치가 남아 있으면 그 일을 하던 전용 조를 거두지 않는다
			const int32 HubIndex = Flow.HubIndex(TCHAR_TO_UTF8(*R.Hub));
			const int32 Relocate = Run.Carried > 0 && HubIndex >= 0 ? FMath::Max(R.Relocate, static_cast<int32>(Flow.HubRelocPairs(HubIndex))) : R.Relocate;
			if (!Factory.SetRobotSplit(R.Hub, R.Park, Relocate))
			{
				++Run.Rejected;                                 // 모르는 인계 구역
			}
		}
		Run.Rejected += Slots.Num() - Run.Assigned;          // 이미 공장을 나와 칸이 정해진 차
	}

	for (int32 H = 0; Flow.IsReady() && H < Flow.NumHubs(); ++H)
	{
		Run.Split.Add(ResultUtf8(Flow.HubId(H)), FIntPoint(Flow.HubParkPairs(H), Flow.HubRelocPairs(H)));
	}

	// 지금까지의 수. 실제값은 여기서부터 늘어난 만큼이다 (재배치 목록이 건너뛴 줄은 받을 때 센 것까지 넣는다)
	Run.Rehandles0 = Flow.NumRehandles();
	Run.OutOfOrder0 = Flow.NumOutOfOrder();
	Run.Relocated0 = Flow.NumRelocated();
	Run.Misses0 = Factory.GetOverrideMisses();
	const Twin::FSailingPlan& Sailing = Factory.GetSailingPlan();
	Run.Ship = Sailing.Next(Run.T0);
	// load_time_s 는 base_s(이벤트 입력 창을 연 시각)부터 마지막 대상 차가 실린 시각까지 (api.md)
	Run.LoadStart = Order.BaseS > 0.0 ? Order.BaseS : Run.T0;
	UE_LOG(LogTitanic, Display, TEXT("대응안 측정 시작: %s, 시각 %.0f s, 잴 배 %s, 받지 못한 줄 %d"), LevelCode(Level), Run.T0,
		Run.Ship >= 0 ? UTF8_TO_TCHAR(Sailing.Ships()[static_cast<size_t>(Run.Ship)].Ship.c_str()) : TEXT("-"), Run.Rejected);
}

bool DashResult::Tick(const ATwinFactory& Factory, FDashRun& Run)
{
	if (!Run.bActive || Run.bDone || Run.Ship < 0)
	{
		return false;
	}
	const Twin::FSailing& Plan = Factory.GetSailingPlan().Ships()[static_cast<size_t>(Run.Ship)];
	const double T = Factory.GetSimTime();
	int32 Queued = 0, Loaded = 0;
	double Last = 0.0;
	Factory.ShipProgress(Run.Ship, Queued, Loaded, Last);
	const bool bAll = Queued > 0 && Loaded >= Queued;
	if ((T >= Plan.Departure && bAll) || T >= Plan.Departure + Overtime)
	{
		Measure(Factory, Run);
		Run.bDone = true;
		return true;
	}
	return false;
}

double DashResult::Deadline(const ATwinFactory& Factory, const FDashRun& Run)
{
	if (!Run.bActive || Run.bDone || Run.Ship < 0)
	{
		return -1.0;
	}
	const double Departure = Factory.GetSailingPlan().Ships()[static_cast<size_t>(Run.Ship)].Departure;
	return Factory.GetSimTime() >= Departure ? Departure + Overtime : -1.0;
}

double DashResult::FirstLook(const ATwinFactory& Factory, const FDashRun& Run)
{
	if (!Run.bActive || Run.bDone || Run.Ship < 0)
	{
		return -1.0;
	}
	// 잴 배가 떠난 뒤로는 조금씩 가면서 다 실었는지 본다
	return FMath::Max(Factory.GetSailingPlan().Ships()[static_cast<size_t>(Run.Ship)].Departure, Factory.GetSimTime());
}

int32 DashResult::NumMoved(const ATwinFactory& Factory, const FDashRun& Run)
{
	const int32 Misses = Factory.GetOverrideMisses() - Run.Misses0;
	return (Factory.GetYardFlow().NumRelocated() - Run.Relocated0) + FMath::Max(0, Run.Assigned - Misses - Factory.GetOverridesPending());
}

void DashResult::Measure(const ATwinFactory& Factory, FDashRun& Run)
{
	const Twin::FYardFlow& Flow = Factory.GetYardFlow();
	const Twin::FSailingPlan& Sailing = Factory.GetSailingPlan();
	const double T = Factory.GetSimTime();
	Run.TEnd = T;
	FDashSummary& S = Run.Actual;
	S = FDashSummary();
	Twin::FYardTotals Totals;
	Flow.Totals(Run.T0, T, Totals);
	S.Relocations = Flow.NumRehandles() - Run.Rehandles0;
	S.OutOfOrder = Flow.NumOutOfOrder() - Run.OutOfOrder0;
	const int32 Misses = Factory.GetOverrideMisses() - Run.Misses0;
	S.Blocked = Run.Rejected + (Flow.NumRelocSkipped() - Run.Skipped0) + Misses;
	Run.ClosedSkipped = Flow.RelocSkipWhy(4) - Run.ClosedSkipped0;   // 막히기 전에 옮기지 못해 건너뛴 재배치 (blocked 에 들어 있다)
	if (Run.ClosedSkipped > 0)
	{
		const FString Line = Run.Order.Event.Kind == EDashEvent::ZoneClosed
			? FString::Printf(TEXT("사용 불가가 시작된 %s 전에 옮기지 못한 재배치 %d대는 건너뛰었습니다 (건너뛴 작업에 넣음)."), *TimeOfDay(Run.EventStart), Run.ClosedSkipped)
			: FString::Printf(TEXT("앞선 사용 불가 전에 옮기지 못한 재배치 %d대는 건너뛰었습니다 (건너뛴 작업에 넣음)."), Run.ClosedSkipped);
		Run.Note = Run.Note.IsEmpty() ? Line : Run.Note + TEXT("\n") + Line;
		UE_LOG(LogTitanic, Display, TEXT("%s"), *Line);
	}
	S.Moved = NumMoved(Factory, Run);
	// 미선적 차량. 잰 배는 측정이 끝날 때까지 실리지 않은 차, 뒤의 배는 아직 싣는 중이라 끝까지 막힌 칸에 갇힌 차만 센다 (응답의 not_loaded 와 같은 뜻)
	S.NotLoaded = 0;
	Run.LeftByShip.Reset();
	for (int32 I = FMath::Max(0, Run.Ship); Run.Ship >= 0 && I < static_cast<int32>(Sailing.Ships().size()); ++I)
	{
		const std::string& Name = Sailing.Ships()[static_cast<size_t>(I)].Ship;
		int32 Left = 0;
		if (I == Run.Ship)
		{
			int32 Queued = 0, Loaded = 0;
			double Last = 0.0;
			Factory.ShipProgress(I, Queued, Loaded, Last);
			Left = Queued - Loaded;
		}
		else
		{
			for (const Twin::FVehicleRecord& R : Factory.GetVehicleLog().Vehicles())
			{
				Left += R.PlanShip == Name && R.State == Twin::EVehicleState::Parked && Flow.IsClosed(R.Slot) && Factory.ClosedUntil(R.Slot) < 0.0 ? 1 : 0;
			}
		}
		S.NotLoaded += Left;
		Run.LeftByShip.Emplace(ResultUtf8(Name), Left);
	}
	S.ExitWaitAvgS = FMath::RoundToDouble(Totals.ExitWaitAvgS);
	S.ExitWaitMaxS = FMath::RoundToDouble(Totals.ExitWaitMaxS);
	S.AmrWorkS = FMath::RoundToDouble(Totals.RelocWorkS);
	S.AmrDistanceM = FMath::RoundToDouble(Totals.RobotDistanceM);
	Run.bFinished = false;
	if (Run.Ship >= 0)
	{
		const Twin::FSailing& Plan = Sailing.Ships()[static_cast<size_t>(Run.Ship)];
		int32 Queued = 0, Loaded = 0;
		double Last = 0.0;
		Factory.ShipProgress(Run.Ship, Queued, Loaded, Last);
		Run.bFinished = Queued > 0 && Loaded >= Queued;
		const double End = Run.bFinished ? Last : T;
		S.LoadFirstS = FMath::RoundToDouble(FMath::Max(0.0, End - Run.LoadStart));
		S.Departures = Run.bFinished ? 1 : 0;
		// 잰 배만 적는다. 다 싣지 못했으면 지금까지를 출항 예상으로 본다
		if (Run.bFinished || T > Plan.Departure)
		{
			FDashShipEta& Eta = S.Ships.AddDefaulted_GetRef();
			Eta.Ship = ResultUtf8(Plan.Ship);
			Eta.PlannedS = Plan.Departure;
			Eta.ExpectedS = FMath::RoundToDouble(FMath::Max(Plan.Departure, End));
			Eta.bOnTime = Run.bFinished && Last <= Plan.Departure;
		}
	}
	UE_LOG(LogTitanic, Display, TEXT("실제값: %s"), *ActualJson(Run));
	UE_LOG(LogTitanic, Display, TEXT("미선적 차량: %s"), *LeftText(Run));
}

FString DashResult::ActualJson(const FDashRun& Run)
{
	const FDashSummary& S = Run.Actual;
	FString Body;
	const TSharedRef<FResultWriter> W = TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&Body);
	W->WriteObjectStart();
	W->WriteValue(TEXT("level"), LevelCode(Run.Level));
	W->WriteObjectStart(TEXT("summary"));
	W->WriteValue(TEXT("relocations"), S.Relocations);
	W->WriteValue(TEXT("out_of_order"), S.OutOfOrder);
	W->WriteValue(TEXT("blocked"), S.Blocked);
	W->WriteValue(TEXT("load_time_s"), FMath::FloorToInt64(FMath::Max(0.0, S.LoadFirstS)));
	W->WriteValue(TEXT("exit_wait_avg_s"), FMath::FloorToInt64(S.ExitWaitAvgS));
	W->WriteValue(TEXT("exit_wait_max_s"), FMath::FloorToInt64(S.ExitWaitMaxS));
	W->WriteValue(TEXT("departures"), S.Departures);
	W->WriteValue(TEXT("moved"), S.Moved);
	W->WriteValue(TEXT("amr_work_s"), FMath::FloorToInt64(S.AmrWorkS));
	W->WriteValue(TEXT("amr_distance_m"), FMath::FloorToInt64(S.AmrDistanceM));
	W->WriteArrayStart(TEXT("ships"));
	for (const FDashShipEta& E : S.Ships)
	{
		W->WriteObjectStart();
		W->WriteValue(TEXT("ship"), E.Ship);
		W->WriteValue(TEXT("planned_s"), FMath::FloorToInt64(E.PlannedS));
		W->WriteValue(TEXT("expected_s"), FMath::FloorToInt64(E.ExpectedS));
		W->WriteValue(TEXT("on_time"), E.bOnTime);
		W->WriteObjectEnd();
	}
	W->WriteArrayEnd();
	W->WriteObjectEnd();
	W->WriteObjectEnd();
	W->Close();
	return Body;
}

void DashResult::Send(const TSharedRef<FDashRun>& Run)
{
	if (Run->Order.bFake)
	{
		Run->Save = EDashSave::Fake;
		Run->SaveText = TEXT("가짜 응답이라 서버에 보내지 않음");
		return;
	}
	if (Run->bPartial)
	{
		Run->Save = EDashSave::Partial;
		Run->SaveText = TEXT("끝까지 돌리지 않아 서버에 보내지 않음");
		return;
	}
	FString Base = UTwinDashboardSettings::Server();
	while (Base.EndsWith(TEXT("/")))
	{
		Base.LeftChopInline(1);
	}
	const TSharedRef<IHttpRequest, ESPMode::ThreadSafe> Request = FHttpModule::Get().CreateRequest();
	Request->SetURL(FString::Printf(TEXT("%s/api/orders/%s/actual"), *Base, *Run->Order.OrderId));
	Request->SetVerb(TEXT("POST"));
	Request->SetHeader(TEXT("Content-Type"), TEXT("application/json; charset=utf-8"));
	Request->SetContentAsString(ActualJson(*Run));
	Request->SetTimeout(10.0f);
	Run->Save = EDashSave::Sending;
	Run->SaveText = TEXT("서버에 보내는 중");
	const TWeakPtr<FDashRun> Weak = Run;
	Request->OnProcessRequestComplete().BindLambda([Weak](FHttpRequestPtr, FHttpResponsePtr Response, bool bOk)
	{
		const TSharedPtr<FDashRun> Self = Weak.Pin();
		if (!Self.IsValid())
		{
			return;
		}
		const int32 Code = bOk && Response.IsValid() ? Response->GetResponseCode() : 0;
		if (Code == 200 || Code == 409)
		{
			Self->Save = EDashSave::Saved;
			Self->SaveText = FString::Printf(TEXT("서버 저장 완료 · #%s · %s"), *Self->Order.OrderId.Left(8), *FDateTime::Now().ToString(TEXT("%H:%M:%S")));
		}
		else
		{
			Self->Save = EDashSave::Failed;
			Self->SaveText = Code == 0 ? FString(TEXT("서버 저장 실패 · 서버 응답 없음")) : FString::Printf(TEXT("서버 저장 실패 (응답 %d)"), Code);
		}
	});
	Request->ProcessRequest();
}

bool DashResult::ExportCsv(const FDashRun& Run, FString& Path)
{
	FString Csv = TEXT("지표,미대응,예측값,실제값,예측 오차,미대응 대비 예측값\n");
	for (const FRow& R : Rows(Run))
	{
		for (int32 I = 0; I < 6; ++I)
		{
			Csv += (I > 0 ? TEXT(",") : TEXT("")) + FString(TEXT("\"")) + R.Cells[I].Replace(TEXT("\""), TEXT("\"\"")) + TEXT("\"");
		}
		Csv += TEXT("\n");
	}
	Csv += FString::Printf(TEXT("\n# order_id,%s\n# level,%s\n# 측정,%.0f,%.0f\n# actual,\"%s\"\n"), *Run.Order.OrderId, LevelCode(Run.Level), Run.T0, Run.TEnd,
		*ActualJson(Run).Replace(TEXT("\""), TEXT("\"\"")));
	Path = FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("Dashboard"), FString::Printf(TEXT("result_%s.csv"), *Run.Order.OrderId.Left(13))));
	// 적용한 단계의 재배치 목록은 api.md 의 moves 모양(order, vin, from_slot, to_slot)으로 옆 파일에
	FString Moves = TEXT("order,vin,from_slot,to_slot\n");
	if (Run.Level >= 0 && Run.Level < DashLevels)
	{
		for (const FDashMove& M : Run.Order.Jobs[Run.Level].Moves)
		{
			Moves += FString::Printf(TEXT("%d,%s,%s,%s\n"), M.Order, *M.Vin, *M.From, *M.To);
		}
	}
	const FString MovesPath = FPaths::Combine(FPaths::GetPath(Path), FString::Printf(TEXT("moves_%s.csv"), *Run.Order.OrderId.Left(13)));
	return FFileHelper::SaveStringToFile(Csv, *Path, FFileHelper::EEncodingOptions::ForceUTF8)
		&& FFileHelper::SaveStringToFile(Moves, *MovesPath, FFileHelper::EEncodingOptions::ForceUTF8);
}

// ---------------------------------------------------------------- 화면

namespace DashResultDetail
{
TAttribute<FText> RunText(const FOwner& Owner, TFunction<FString(const FDashRun&)> Fn)
{
	return TAttribute<FText>::CreateLambda([Owner, Fn]()
	{
		const FDash D = Owner.Pin();
		return D.IsValid() && D->GetViewed().bActive ? FText::FromString(Fn(D->GetViewed())) : FText::GetEmpty();
	});
}

TFunction<void()> RunDo(const FOwner& Owner, TFunction<void(STwinDashboard&)> Fn)
{
	return [Owner, Fn]()
	{
		if (const FDash D = Owner.Pin())
		{
			Fn(*D);
		}
	};
}

const FDashSummary* LevelSummary(const FDashRun& Run, int32 Level)
{
	return Level >= 0 && Level < DashLevels && Run.Order.Jobs[Level].bSummary ? &Run.Order.Jobs[Level].Summary : nullptr;
}

// 적용한 대응안의 예측에서 잰 배
const FDashShipEta* PredictedShip(const FDashRun& Run)
{
	const FDashSummary* P = LevelSummary(Run, Run.Level);
	return P ? EtaOf(*P, MeasuredShip(Run)) : nullptr;
}

FString OnTimeText(const FDashShipEta* E)
{
	return !E ? FString(TEXT("-")) : E->bOnTime ? FString(TEXT("정시")) : E->ExpectedS <= E->PlannedS ? FString(TEXT("지연")) : Span(FMath::Max(60.0, E->ExpectedS - E->PlannedS)) + TEXT(" 지연");
}

// 단축 시간 옆의 값 하나: 이름, 34px 값, 미대응이나 전체와 견준 글
TSharedRef<SWidget> Figure(const FOwner& Owner, TFunction<FString(const FDashRun&)> Name, const TSharedRef<SWidget>& Value, TFunction<FString(const FDashRun&)> Note)
{
	return SNew(SHorizontalBox)
		+ SHorizontalBox::Slot().AutoWidth()[VRule()]
		+ SHorizontalBox::Slot().AutoWidth().Padding(36.0f, 0.0f, 56.0f, 0.0f)
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight()[Text(RunText(Owner, Name), 13.0f, FSlateColor(Sub()))]
			+ SVerticalBox::Slot().AutoHeight()[Value]
			+ SVerticalBox::Slot().AutoHeight()[Text(RunText(Owner, Note), 13.0f, FSlateColor(Sub()))]
		];
}

TSharedRef<SWidget> Table(const FOwner& Owner)
{
	static const float Widths[6] = {270.0f, 220.0f, 220.0f, 250.0f, 160.0f, 0.0f};
	static const TCHAR* Heads[6] = {TEXT("지표"), TEXT("미대응"), TEXT("예측값"), TEXT("실제값"), TEXT("예측 오차"), TEXT("미대응 대비 예측값")};
	constexpr int32 MaxRows = 12;
	TSharedRef<SVerticalBox> List = SNew(SVerticalBox);
	const auto Line = [&Owner](int32 Row, bool bHead) -> TSharedRef<SWidget>
	{
		TSharedRef<SHorizontalBox> H = SNew(SHorizontalBox);
		for (int32 C = 0; C < 6; ++C)
		{
			const TAttribute<FText> Value = bHead ? TAttribute<FText>(FText::FromString(Heads[C])) : RunText(Owner, [Row, C](const FDashRun& Run)
			{
				const TArray<FRow> All = Rows(Run);
				return All.IsValidIndex(Row) ? All[Row].Cells[C] : FString();
			});
			const TAttribute<FSlateColor> Color = bHead ? TAttribute<FSlateColor>(FSlateColor(Sub())) : TAttribute<FSlateColor>::CreateLambda([Owner, Row, C]()
			{
				const FDash D = Owner.Pin();
				if (!D.IsValid())
				{
					return FSlateColor(Ink());
				}
				const TArray<FRow> All = Rows(D->GetViewed());
				const int32 Tone = All.IsValidIndex(Row) ? All[Row].Tone[C] : 0;
				return FSlateColor(Tone == 1 ? OnTime() : Tone == 2 ? Late() : C == 3 ? FLinearColor::White : C == 1 || C == 4 ? Sub() : Ink());
			});
			TSharedRef<SWidget> Cell = Text(Value, bHead ? 12.5f : C == 3 ? 15.5f : 14.5f, Color, !bHead && C == 3);
			if (Widths[C] > 0.0f)
			{
				H->AddSlot().AutoWidth().VAlign(VAlign_Center)[SNew(SBox).WidthOverride(Widths[C])[Cell]];
			}
			else
			{
				H->AddSlot().FillWidth(1.0f).VAlign(VAlign_Center)[Cell];
			}
		}
		return H;
	};
	List->AddSlot().AutoHeight().Padding(0.0f, 0.0f, 0.0f, 10.0f)[Line(0, true)];
	for (int32 Row = 0; Row < MaxRows; ++Row)
	{
		List->AddSlot().AutoHeight()
			[
				SNew(SBox)
				.Visibility(TAttribute<EVisibility>::CreateLambda([Owner, Row]()
				{
					const FDash D = Owner.Pin();
					return D.IsValid() && D->GetViewed().bActive && Rows(D->GetViewed()).IsValidIndex(Row) ? EVisibility::Visible : EVisibility::Collapsed;
				}))
				[Ruled(Line(Row, false), FMargin(0.0f, 11.0f))]
			];
	}
	return List;
}

// 지난 결과. 둘 이상일 때만. 이벤트, 대응 단계, 적용 시각
TSharedRef<SWidget> PastResults(const FOwner& Owner)
{
	const TSharedRef<SWrapBox> List = SNew(SWrapBox).UseAllottedSize(true).InnerSlotPadding(FVector2D(8.0, 8.0));
	for (int32 I = 0; I < STwinDashboard::MaxResults; ++I)
	{
		const auto At = [Owner, I]() -> const FDashRun*
		{
			const FDash D = Owner.Pin();
			return D.IsValid() && D->GetResults().IsValidIndex(I) ? D->GetResults()[I].Get() : nullptr;
		};
		List->AddSlot()
		[
			SNew(SBox)
			.HeightOverride(30.0f)
			.Visibility_Lambda([At]() { return At() ? EVisibility::SelfHitTestInvisible : EVisibility::Collapsed; })
			[
				Button(TAttribute<FText>::CreateLambda([At]()
				{
					const FDashRun* Run = At();
					return Run ? FText::FromString(FString::Printf(TEXT("%s · %s · %s"), EventName(Run->Order.Event.Kind), *FString(LevelName(Run->Level)).Replace(TEXT(" · "), TEXT(" ")), *Clock(Run->T0, false))) : FText::GetEmpty();
				}), RunDo(Owner, [I](STwinDashboard& D) { D.ViewResult(I); }),
				TAttribute<bool>::CreateLambda([Owner, At]() { const FDash D = Owner.Pin(); return D.IsValid() && At() == &D->GetViewed(); }), EButton::Normal, 12.5f, FMargin(12.0f, 0.0f))
			]
		];
	}
	return SNew(SBox)
		.Padding(FMargin(0.0f, 14.0f, 0.0f, 0.0f))
		.Visibility_Lambda([Owner]() { const FDash D = Owner.Pin(); return D.IsValid() && D->GetResults().Num() > 1 ? EVisibility::SelfHitTestInvisible : EVisibility::Collapsed; })
		[List];
}
}

TSharedRef<SWidget> DashResult::Build(const TWeakPtr<STwinDashboard>& Owner)
{
	const auto Meta = [](const FDashRun& Run)
	{
		const FDashEventInput& E = Run.Order.Event;
		FString Target;
		switch (E.Kind)
		{
		case EDashEvent::ZoneClosed:
			Target = FDashEventInput::Names(E.Zones) + (E.Amount >= 1.0f ? FString() : FString::Printf(TEXT(" %d%%"), FMath::RoundToInt32(E.Amount * 100.0f))) + TEXT(" 사용 불가") + (E.DurationS < 0.0 ? FString() : TEXT(" ") + Span(E.DurationS));
			break;
		case EDashEvent::AmrFault:
			Target = E.Amrs.IsEmpty() ? FString(TEXT("AMR 고장")) : FString::Printf(TEXT("%s%s 고장"), *E.Amrs[0], E.Amrs.Num() > 1 ? *FString::Printf(TEXT(" 외 %d대"), E.Amrs.Num() - 1) : TEXT(""));
			break;
		default:
			Target = FString::Printf(TEXT("%s %s%d대 %s 지연"), *FDashEventInput::Names(E.Factories), E.Factories.Num() > 1 ? TEXT("각 ") : TEXT(""), E.Count, *Span(E.DelayS));
			break;
		}
		const FString Partial = Run.bPartial ? TEXT("중간 측정 · ") : Run.bFinished ? TEXT("") : TEXT("선적 미완료 · ");
		return FString::Printf(TEXT("%s%s · %s · "), *Partial, *GetDefault<UTwinDashboardSettings>()->ScenarioId, *Target);
	};
	const auto Cut = [Owner]() -> TOptional<double>
	{
		const FDash D = Owner.Pin();
		return D.IsValid() && D->GetViewed().bActive && HasGain(D->GetViewed()) ? TOptional<double>(RunGain(D->GetViewed()).Cut) : TOptional<double>();
	};
	// 미선적 차량 수나 지연 배 수가 미대응과 다르면 단축 시간 대신 그것을 크게
	const auto Gain = [Owner]() { const FDash D = Owner.Pin(); return D.IsValid() && D->GetViewed().bActive ? RunGain(D->GetViewed()) : FDashGain(); };
	const auto OnCount = [Gain](bool bCount) { return TAttribute<EVisibility>::CreateLambda([Gain, bCount]() { return IsCount(Gain()) == bCount ? EVisibility::SelfHitTestInvisible : EVisibility::Collapsed; }); };
	const auto Count = [Owner](TFunction<int64(const FDashSummary&)> Fn, const TCHAR* Unit)
	{
		return BigNumber(RunText(Owner, [Fn](const FDashRun& Run) { const FDashSummary* P = LevelSummary(Run, Run.Level); return P ? Num(Fn(*P)) : FString(TEXT("-")); }),
			RunText(Owner, [Unit](const FDashRun& Run) { return FString(LevelSummary(Run, Run.Level) ? Unit : TEXT("")); }), 34.0f, 19.0f, FSlateColor(FLinearColor::White));
	};
	const auto Tall = [](const TSharedRef<SWidget>& Button) { return SNew(SBox).HeightOverride(38.0f)[Button]; };
	return SNew(SBox)
		.HAlign(HAlign_Center)
		.VAlign(VAlign_Top)
		.Padding(FMargin(0.0f, 130.0f, 0.0f, 0.0f))
		[
			SNew(SBox).WidthOverride(1420.0f)
			[
				Sheet(
					SNew(SVerticalBox)
					+ SVerticalBox::Slot().AutoHeight()
					[
						SNew(SHorizontalBox)
						+ SHorizontalBox::Slot().FillWidth(1.0f).VAlign(VAlign_Center)[Title(LOCTEXT("Title", "결과 요약"), 21.0f)]
						+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[Text(RunText(Owner, Meta), 13.0f, FSlateColor(Sub()))]
						+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
						[
							Text(RunText(Owner, [](const FDashRun& Run) { return FString(LevelName(Run.Level)).Replace(TEXT(" · "), TEXT(" ")); }), 13.0f, FSlateColor(Ink()), true)
						]
					]
					+ SVerticalBox::Slot().AutoHeight()[PastResults(Owner)]
					+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 20.0f, 0.0f, 32.0f)
					[
						SNew(SHorizontalBox)
						+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Bottom).Padding(0.0f, 0.0f, 56.0f, 0.0f)
						[
							SNew(SVerticalBox)
							+ SVerticalBox::Slot().AutoHeight()[Text(RunText(Owner, [](const FDashRun& Run)
							{
								const FDashGain G = RunGain(Run);
								return FString(G.By == FDashGain::EBy::Cars ? TEXT("미선적 차량") : G.By == FDashGain::EBy::Ships ? TEXT("지연 선박") : *(SpanName(Run.Order, G.Span) + TEXT("선적 시간"))) + TEXT(" · 미대응 대비 예측값");
							}), 13.0f, FSlateColor(Sub()))]
							+ SVerticalBox::Slot().AutoHeight()
							[
								SNew(SBox).Visibility(OnCount(false))
								[
									BigTime(Cut, 72.0f, 30.0f, TAttribute<FSlateColor>::CreateLambda([Gain]() { return FSlateColor(Gain().IsWorse() ? Late() : Accent()); }),
										[Gain]() { const FDashGain G = Gain(); return FString(G.By != FDashGain::EBy::Time ? TEXT("") : G.IsWorse() ? TEXT(" 늘어남") : TEXT(" 단축")); })
								]
							]
							+ SVerticalBox::Slot().AutoHeight()
							[
								SNew(SBox).Visibility(OnCount(true))
								[
									BigChange([Gain](bool bNone) { const FDashGain G = Gain(); return Num(bNone ? G.None : G.Plan); },
										RunText(Owner, [](const FDashRun& Run) { return FString(RunGain(Run).By == FDashGain::EBy::Cars ? TEXT("대") : TEXT("척")); }), 52.0f, 24.0f,
										TAttribute<FSlateColor>::CreateLambda([Gain]() { return FSlateColor(Gain().IsWorse() ? Late() : Accent()); }))
								]
							]
							+ SVerticalBox::Slot().AutoHeight()
							[
								// 차 수나 배 수가 크게 보일 때 선적 시간은 아래에 작게
								Text(RunText(Owner, [](const FDashRun& Run)
								{
									const FDashGain G = RunGain(Run);
									return IsCount(G) ? SpanName(Run.Order, G.Span) + TEXT("선적 시간 ") + TimeGainText(G) : FString();
								}), 13.0f, FSlateColor(Sub()))
							]
						]
						+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Bottom)
						[
							Figure(Owner, [](const FDashRun& Run) { const FString Ship = MeasuredShip(Run); return (Ship.IsEmpty() ? Ship : Ship + TEXT(" ")) + TEXT("출항 · 예측값"); },
								Text(RunText(Owner, [](const FDashRun& Run) { return OnTimeText(PredictedShip(Run)); }), 34.0f,
									TAttribute<FSlateColor>::CreateLambda([Owner]()
									{
										const FDash D = Owner.Pin();
										const FDashShipEta* E = D.IsValid() ? PredictedShip(D->GetViewed()) : nullptr;
										return FSlateColor(!E ? FLinearColor::White : E->bOnTime ? OnTime() : Late());
									}), true),
								[](const FDashRun& Run)
								{
									const FDashSummary* N = LevelSummary(Run, 0);
									const FDashShipEta* E = N ? EtaOf(*N, MeasuredShip(Run)) : nullptr;
									return E ? TEXT("미대응 ") + OnTimeText(E) : FString();
								})
						]
						+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Bottom)
						[
							Figure(Owner, [](const FDashRun&) { return FString(TEXT("재배치 차량 · 예측값")); }, Count([](const FDashSummary& S) { return S.Moved; }, TEXT("대")),
								[](const FDashRun& Run)
								{
									const FDashSummary* P = LevelSummary(Run, Run.Level);
									return P && Run.Parked0 > 0 ? FString::Printf(TEXT("%s대 중 %.1f%%"), *Num(Run.Parked0), 100.0 * P->Moved / Run.Parked0) : FString();
								})
						]
						+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Bottom)
						[
							Figure(Owner, [](const FDashRun& Run) { const FDashSummary* P = LevelSummary(Run, Run.Level); return (P ? RehandleName(Run.Order, *P) : FString(TEXT("재이동 횟수"))) + TEXT(" · 예측값"); }, Count([](const FDashSummary& S) { return S.Relocations; }, TEXT("회")),
								[](const FDashRun& Run) { const FDashSummary* N = LevelSummary(Run, 0); return N ? FString::Printf(TEXT("미대응 %s회"), *Num(N->Relocations)) : FString(); })
						]
					]
					+ SVerticalBox::Slot().AutoHeight()[Table(Owner)]
					+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 4.0f, 0.0f, 0.0f)[HRule()]
					+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 22.0f, 0.0f, 0.0f)
					[
						SNew(SHorizontalBox)
						+ SHorizontalBox::Slot().FillWidth(1.0f).VAlign(VAlign_Center)
						[
							SNew(SVerticalBox)
							+ SVerticalBox::Slot().AutoHeight()
							[
								Text(RunText(Owner, [](const FDashRun& Run) { return Run.SaveText; }), 12.5f,
									TAttribute<FSlateColor>::CreateLambda([Owner]()
									{
										const FDash D = Owner.Pin();
										return FSlateColor(D.IsValid() && D->GetViewed().Save == EDashSave::Failed ? Late() : Sub());
									}))
							]
							+ SVerticalBox::Slot().AutoHeight()
							[
								SNew(SBox)
								.Visibility_Lambda([Owner]() { const FDash D = Owner.Pin(); return D.IsValid() && !D->GetViewed().ExportText.IsEmpty() ? EVisibility::Visible : EVisibility::Collapsed; })
								[
									Text(RunText(Owner, [](const FDashRun& Run) { return Run.ExportText; }), 12.5f,
										TAttribute<FSlateColor>::CreateLambda([Owner]() { const FDash D = Owner.Pin(); return FSlateColor(D.IsValid() && D->GetViewed().bExportFailed ? Late() : Sub()); }))
								]
							]
							+ SVerticalBox::Slot().AutoHeight()
							[
								SNew(SBox)
								.Visibility_Lambda([Owner]() { const FDash D = Owner.Pin(); return D.IsValid() && !D->GetViewed().Note.IsEmpty() ? EVisibility::Visible : EVisibility::Collapsed; })
								[
									Text(RunText(Owner, [](const FDashRun& Run) { return Run.Note; }), 12.5f, FSlateColor(Late()))
								]
							]
						]
						+ SHorizontalBox::Slot().AutoWidth().Padding(0.0f, 0.0f, 10.0f, 0.0f)
						[
							Tall(Button(LOCTEXT("Csv", "CSV 내보내기"), RunDo(Owner, [](STwinDashboard& D) { D.ExportResult(); }), false, EButton::Normal, 13.5f, FMargin(18.0f, 0.0f)))
						]
						+ SHorizontalBox::Slot().AutoWidth()
						[
							// 지난 결과의 대응안은 지금 기록에 없어서 되돌아갈 곳이 없다
							SNew(SBox)
							.Padding(FMargin(0.0f, 0.0f, 10.0f, 0.0f))
							.Visibility_Lambda([Owner]() { const FDash D = Owner.Pin(); return D.IsValid() && D->IsViewingRun() ? EVisibility::SelfHitTestInvisible : EVisibility::Collapsed; })
							[
								Tall(Button(LOCTEXT("Rerun", "다시 실행"), RunDo(Owner, [](STwinDashboard& D) { if (D.IsViewingRun()) { D.Rerun(); } }), false, EButton::Normal, 13.5f, FMargin(18.0f, 0.0f)))
							]
						]
						+ SHorizontalBox::Slot().AutoWidth().Padding(0.0f, 0.0f, 10.0f, 0.0f)
						[
							Tall(Button(LOCTEXT("Close", "닫기"), RunDo(Owner, [](STwinDashboard& D) { D.CloseSummary(); }), false, EButton::Normal, 13.5f, FMargin(18.0f, 0.0f)))
						]
						+ SHorizontalBox::Slot().AutoWidth()
						[
							Tall(Button(LOCTEXT("New", "새 시나리오"), RunDo(Owner, [](STwinDashboard& D) { D.NewScenario(); }), false, EButton::Primary, 14.0f, FMargin(24.0f, 0.0f)))
						]
					],
					FMargin(40.0f, 28.0f, 40.0f, 32.0f))
			]
		];
}

#undef LOCTEXT_NAMESPACE
