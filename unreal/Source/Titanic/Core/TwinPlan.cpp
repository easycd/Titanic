#include "TwinPlan.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>

namespace Twin
{
namespace
{
std::string Trim(const std::string& Text)
{
	size_t A = 0, B = Text.size();
	while (A < B && (Text[A] == ' ' || Text[A] == '\t' || Text[A] == '\r'))
	{
		++A;
	}
	while (B > A && (Text[B - 1] == ' ' || Text[B - 1] == '\t' || Text[B - 1] == '\r'))
	{
		--B;
	}
	return Text.substr(A, B - A);
}

std::string Lower(std::string Text)
{
	for (char& C : Text)
	{
		C = static_cast<char>(std::tolower(static_cast<unsigned char>(C)));
	}
	return Text;
}

const std::string Empty;
const char* const Regions[3] = {"미국", "유럽", "중동"};
}

bool FCsvTable::Parse(const std::string& Text)
{
	Header.clear();
	Rows.clear();
	std::vector<std::string> Line;
	std::string Cell;
	bool bQuoted = false, bAny = false;
	const auto EndLine = [&]()
	{
		Line.push_back(Trim(Cell));
		Cell.clear();
		if (bAny)
		{
			if (Header.empty())
			{
				for (std::string& Name : Line)
				{
					Name = Lower(Name);
				}
				Header = Line;
			}
			else
			{
				Rows.push_back(Line);
			}
		}
		Line.clear();
		bAny = false;
	};
	size_t I = Text.compare(0, 3, "\xEF\xBB\xBF") == 0 ? 3 : 0;
	for (; I < Text.size(); ++I)
	{
		const char C = Text[I];
		if (bQuoted)
		{
			if (C == '"' && I + 1 < Text.size() && Text[I + 1] == '"')
			{
				Cell += '"';
				++I;
			}
			else if (C == '"')
			{
				bQuoted = false;
			}
			else
			{
				Cell += C;
			}
		}
		else if (C == '"')
		{
			bQuoted = true;
			bAny = true;
		}
		else if (C == ',')
		{
			Line.push_back(Trim(Cell));
			Cell.clear();
			bAny = true;
		}
		else if (C == '\n')
		{
			EndLine();
		}
		else
		{
			Cell += C;
			bAny = bAny || (C != '\r' && C != ' ' && C != '\t');
		}
	}
	EndLine();
	return !Header.empty();
}

int FCsvTable::Column(const char* Name) const
{
	for (size_t I = 0; I < Header.size(); ++I)
	{
		if (Header[I] == Name)
		{
			return static_cast<int>(I);
		}
	}
	return -1;
}

const std::string& FCsvTable::Cell(size_t Row, int Column) const
{
	return Column >= 0 && Row < Rows.size() && static_cast<size_t>(Column) < Rows[Row].size() ? Rows[Row][static_cast<size_t>(Column)] : Empty;
}

std::string NormalizeRegion(const std::string& Text)
{
	const std::string Key = Lower(Trim(Text));
	if (Key == "미국" || Key == "us" || Key == "usa" || Key == "북미" || Key == "na")
	{
		return Regions[0];
	}
	if (Key == "유럽" || Key == "eu" || Key == "europe")
	{
		return Regions[1];
	}
	if (Key == "중동" || Key == "me" || Key == "middle east" || Key == "mea")
	{
		return Regions[2];
	}
	return std::string();
}

const char* DefaultRegion(long long Sequence)
{
	return Regions[((Sequence % 3) + 3) % 3];
}

bool FProductionPlan::Parse(const std::string& Csv, std::string& Error)
{
	Clear();
	FCsvTable Table;
	if (!Table.Parse(Csv))
	{
		Error = "생산계획서가 비어 있다";
		return false;
	}
	const int CRegion = Table.Column("region");
	if (CRegion < 0)
	{
		Error = "생산계획서에 region 열이 없다";
		return false;
	}
	const int CVin = Table.Column("vin"), CModel = Table.Column("model"), CColor = Table.Column("color"), CShip = Table.Column("ship");
	const int CSeq = Table.Column("seq"), CFactory = Table.Column("factory"), COff = Table.Column("plan_off_s");
	std::vector<std::pair<long long, FPlanRow>> Sorted;
	for (size_t R = 0; R < Table.Rows.size(); ++R)
	{
		FPlanRow Row;
		Row.Vin = Table.Cell(R, CVin);
		Row.Factory = Table.Cell(R, CFactory).empty() ? "EV" : Table.Cell(R, CFactory);
		Row.Model = Table.Cell(R, CModel);
		Row.Color = Table.Cell(R, CColor);
		Row.Ship = Table.Cell(R, CShip);
		Row.Region = NormalizeRegion(Table.Cell(R, CRegion));
		if (Row.Region.empty())
		{
			Error = "생산계획서 " + std::to_string(R + 2) + "번째 줄: 모르는 수출 지역 '" + Table.Cell(R, CRegion) + "'";
			RowList.clear();
			return false;
		}
		if (!Row.Vin.empty() && !IsValidVin(Row.Vin))
		{
			Error = "생산계획서 " + std::to_string(R + 2) + "번째 줄: VIN 이 규격에 맞지 않는다 '" + Row.Vin + "'";
			return false;
		}
		const std::string& Off = Table.Cell(R, COff);
		Row.OffS = Off.empty() ? -1.0 : std::atof(Off.c_str());
		const std::string& Seq = Table.Cell(R, CSeq);
		Row.Seq = Seq.empty() ? static_cast<long long>(R) + 1 : std::atoll(Seq.c_str());
		Sorted.emplace_back(Row.Seq, std::move(Row));
	}
	std::stable_sort(Sorted.begin(), Sorted.end(), [](const std::pair<long long, FPlanRow>& A, const std::pair<long long, FPlanRow>& B) { return A.first < B.first; });
	for (std::pair<long long, FPlanRow>& Pair : Sorted)
	{
		std::vector<int>& Mine = ByFactory[Pair.second.Factory];
		Pair.second.Nth = static_cast<long long>(Mine.size());
		Mine.push_back(static_cast<int>(RowList.size()));
		BySeq.emplace(Pair.second.Seq, static_cast<int>(RowList.size()));
		RowList.push_back(std::move(Pair.second));
	}
	if (RowList.empty())
	{
		Error = "생산계획서에 차량이 없다";
		return false;
	}
	// 같은 공장의 차는 줄 순서대로 나오므로 나오는 시각이 거꾸로 가지 않게 한다
	for (std::pair<const std::string, std::vector<int>>& Factory : ByFactory)
	{
		double Last = -1.0;
		for (const int Index : Factory.second)
		{
			FPlanRow& Row = RowList[static_cast<size_t>(Index)];
			if (Row.OffS >= 0.0)
			{
				Row.OffS = std::max(Row.OffS, Last);
				Last = Row.OffS;
			}
		}
	}
	return true;
}

const FPlanRow* FProductionPlan::FindSeq(long long Seq) const
{
	const std::unordered_map<long long, int>::const_iterator It = BySeq.find(Seq);
	return It == BySeq.end() ? nullptr : &RowList[static_cast<size_t>(It->second)];
}

size_t FProductionPlan::Size(const std::string& Factory) const
{
	const std::unordered_map<std::string, std::vector<int>>::const_iterator It = ByFactory.find(Factory);
	return It == ByFactory.end() ? 0 : It->second.size();
}

const FPlanRow* FProductionPlan::Row(const std::string& Factory, long long Index) const
{
	const std::unordered_map<std::string, std::vector<int>>::const_iterator It = ByFactory.find(Factory);
	return It != ByFactory.end() && Index >= 0 && Index < static_cast<long long>(It->second.size()) ? &RowList[static_cast<size_t>(It->second[static_cast<size_t>(Index)])] : nullptr;
}

int FProductionPlan::CountRegion(const std::string& Region) const
{
	int N = 0;
	for (const FPlanRow& Row : RowList)
	{
		N += Row.Region == Region ? 1 : 0;
	}
	return N;
}

bool FSlotAssignment::Parse(const std::string& Csv, const FVehicleLog& Log, std::string& Error)
{
	Clear();
	FCsvTable Table;
	if (!Table.Parse(Csv) || (Table.Column("vin") < 0 && Table.Column("seq") < 0) || Table.Column("slot") < 0)
	{
		Error = "배치 결과에 slot 열과, seq 나 vin 열이 있어야 한다";
		return false;
	}
	const int CVin = Table.Column("vin"), CSeq = Table.Column("seq"), CSlot = Table.Column("slot");
	std::vector<char> Taken(Log.Slots().size(), 0);
	for (size_t R = 0; R < Table.Rows.size(); ++R)
	{
		const std::string& Vin = Table.Cell(R, CVin);
		const int Slot = Log.FindSlot(Table.Cell(R, CSlot));
		const std::string Where = "배치 결과 " + std::to_string(R + 2) + "번째 줄: ";
		if (Slot < 0)
		{
			Error = Where + "없는 칸이다 '" + Table.Cell(R, CSlot) + "'";
		}
		else if (Taken[static_cast<size_t>(Slot)])
		{
			Error = Where + "같은 칸을 두 번 썼다 '" + Table.Cell(R, CSlot) + "'";
		}
		else if (!Vin.empty() && !ByVin.count(Vin))
		{
			Taken[static_cast<size_t>(Slot)] = 1;
			ByVin[Vin] = Slot;
			continue;
		}
		else if (Vin.empty() && !Table.Cell(R, CSeq).empty() && !BySeq.count(std::atoll(Table.Cell(R, CSeq).c_str())))
		{
			Taken[static_cast<size_t>(Slot)] = 1;
			BySeq[std::atoll(Table.Cell(R, CSeq).c_str())] = Slot;
			continue;
		}
		else
		{
			Error = Where + "차를 가리키는 seq 나 vin 이 비었거나 두 번 나온다";
		}
		Clear();
		return false;
	}
	return Size() > 0;
}

void FSlotAssignment::Clear()
{
	ByVin.clear();
	BySeq.clear();
	Used = Rejected = Missing = 0;
}

int FSlotAssignment::ChooseSlot(const FParkingRequest& Request, const FYardFlow& Yard)
{
	int Slot = -1;
	const std::unordered_map<std::string, int>::const_iterator Found = ByVin.find(Request.Vin);
	if (Found != ByVin.end())
	{
		Slot = Found->second;
	}
	else
	{
		const std::unordered_map<long long, int>::const_iterator Same = BySeq.find(Request.PlanSeq);
		if (Request.PlanSeq < 0 || Same == BySeq.end())
		{
			++Missing;
			return -1;
		}
		Slot = Same->second;
	}
	if (!Yard.CanPark(Slot))
	{
		++Rejected;                                         // 앞 칸에 막혔거나 이미 찼다. 기본 규칙으로 넘어간다
		return -1;
	}
	++Used;
	return Slot;
}
}
