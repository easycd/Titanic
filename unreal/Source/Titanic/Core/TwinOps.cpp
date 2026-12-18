#include "TwinOps.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace Twin
{
bool FSailingPlan::Parse(const std::string& Csv, std::string& Error)
{
	List.clear();
	FCsvTable Table;
	if (!Table.Parse(Csv))
	{
		Error = "운항 계획을 읽지 못했습니다";
		return false;
	}
	const int Ship = Table.Column("ship"), Departure = Table.Column("departure_s"), Load = Table.Column("load_start_s"), Capacity = Table.Column("capacity");
	if (Ship < 0 || Departure < 0)
	{
		Error = "운항 계획에 ship, departure_s 열이 없습니다";
		return false;
	}
	for (size_t R = 0; R < Table.Rows.size(); ++R)
	{
		FSailing S;
		S.Ship = Table.Cell(R, Ship);
		if (S.Ship.empty())
		{
			continue;
		}
		S.Departure = std::atof(Table.Cell(R, Departure).c_str());
		S.LoadStart = Load >= 0 && !Table.Cell(R, Load).empty() ? std::atof(Table.Cell(R, Load).c_str()) : -1.0;
		S.Capacity = Capacity >= 0 ? std::atoi(Table.Cell(R, Capacity).c_str()) : 0;
		List.push_back(S);
	}
	std::stable_sort(List.begin(), List.end(), [](const FSailing& A, const FSailing& B) { return A.Departure < B.Departure; });
	return true;
}

int FSailingPlan::Find(const std::string& Ship) const
{
	for (size_t I = 0; I < List.size(); ++I)
	{
		if (List[I].Ship == Ship)
		{
			return static_cast<int>(I);
		}
	}
	return -1;
}

int FSailingPlan::Next(double T) const
{
	for (size_t I = 0; I < List.size(); ++I)
	{
		if (List[I].Departure > T)
		{
			return static_cast<int>(I);
		}
	}
	return -1;
}

double FSailingPlan::End() const
{
	return List.empty() ? 0.0 : List.back().Departure;
}

std::string FormatClock(double T, bool bSeconds)
{
	const long long Total = static_cast<long long>(std::floor(std::max(T, 0.0)));
	const long long Day = Total / 86400, In = Total % 86400;
	char Text[48];
	if (bSeconds)
	{
		std::snprintf(Text, sizeof(Text), "D+%lld %02lld:%02lld:%02lld", Day, In / 3600, In / 60 % 60, In % 60);
	}
	else
	{
		std::snprintf(Text, sizeof(Text), "D+%lld %02lld:%02lld", Day, In / 3600, In / 60 % 60);
	}
	return Text;
}

std::string FormatTimeOfDay(double T)
{
	const long long In = static_cast<long long>(std::floor(std::max(T, 0.0))) % 86400;
	char Text[16];
	std::snprintf(Text, sizeof(Text), "%02lld:%02lld", In / 3600, In / 60 % 60);
	return Text;
}

std::string FormatDuration(double Seconds)
{
	const long long Minutes = static_cast<long long>(std::llround(std::fabs(Seconds) / 60.0));
	if (Minutes == 0)
	{
		return "0";
	}
	char Text[48];
	if (Minutes < 60)
	{
		std::snprintf(Text, sizeof(Text), "%lld분", Minutes);
	}
	else if (Minutes % 60 == 0)
	{
		std::snprintf(Text, sizeof(Text), "%lld시간", Minutes / 60);
	}
	else
	{
		std::snprintf(Text, sizeof(Text), "%lld시간 %lld분", Minutes / 60, Minutes % 60);
	}
	return Text;
}

FBattery BatteryAt(const std::vector<std::pair<double, double>>& Busy, double T0, double T, int Seed, const FBatteryModel& Model)
{
	FBattery B;
	B.Level = 60.0 + static_cast<double>((static_cast<unsigned>(Seed) * 37u) % 40u);
	double Now = T0;
	const auto Rest = [&](double Until)
	{
		const double Span = Until - Now;
		if (Span <= 0.0)
		{
			return;
		}
		if (!B.bCharging && B.Level < Model.Low)
		{
			B.bCharging = true;
		}
		if (B.bCharging)
		{
			const double Need = (Model.High - B.Level) / Model.Charge * 3600.0;
			if (Span >= Need)
			{
				B.Level = Model.High;
				B.bCharging = false;
			}
			else
			{
				B.Level += Span / 3600.0 * Model.Charge;
			}
		}
		Now = Until;
	};
	const auto Work = [&](double Until)
	{
		const double Span = Until - Now;
		if (Span > 0.0)
		{
			B.Level = std::max(B.Level - Span / 3600.0 * Model.Drain, Model.Floor);
			B.bCharging = false;                            // 일을 받으면 충전을 멈추고 나간다
			Now = Until;
		}
	};
	for (const std::pair<double, double>& Span : Busy)
	{
		if (Span.first >= T)
		{
			break;
		}
		Rest(std::max(Span.first, T0));
		Work(std::min(Span.second, T));
	}
	Rest(T);
	if (B.bCharging)
	{
		B.ToFull = (Model.High - B.Level) / Model.Charge * 3600.0;
	}
	return B;
}
}
