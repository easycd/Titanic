#include "TwinJson.h"

#include <cstdlib>

namespace Twin
{
namespace
{
const JValue GNull;

struct FReader
{
	const char* Cur;
	const char* End;
	std::string Error;

	void SkipSpace()
	{
		while (Cur < End && (*Cur == ' ' || *Cur == '\n' || *Cur == '\r' || *Cur == '\t'))
		{
			++Cur;
		}
	}

	bool Fail(const char* Message)
	{
		if (Error.empty())
		{
			Error = Message;
		}
		return false;
	}

	bool Literal(const char* Word)
	{
		const char* P = Cur;
		for (const char* W = Word; *W; ++W, ++P)
		{
			if (P >= End || *P != *W)
			{
				return false;
			}
		}
		Cur = P;
		return true;
	}

	static void AppendUtf8(std::string& S, unsigned Code)
	{
		if (Code < 0x80)
		{
			S.push_back(static_cast<char>(Code));
		}
		else if (Code < 0x800)
		{
			S.push_back(static_cast<char>(0xC0 | (Code >> 6)));
			S.push_back(static_cast<char>(0x80 | (Code & 0x3F)));
		}
		else if (Code < 0x10000)
		{
			S.push_back(static_cast<char>(0xE0 | (Code >> 12)));
			S.push_back(static_cast<char>(0x80 | ((Code >> 6) & 0x3F)));
			S.push_back(static_cast<char>(0x80 | (Code & 0x3F)));
		}
		else
		{
			S.push_back(static_cast<char>(0xF0 | (Code >> 18)));
			S.push_back(static_cast<char>(0x80 | ((Code >> 12) & 0x3F)));
			S.push_back(static_cast<char>(0x80 | ((Code >> 6) & 0x3F)));
			S.push_back(static_cast<char>(0x80 | (Code & 0x3F)));
		}
	}

	bool Hex4(unsigned& Code)
	{
		Code = 0;
		for (int I = 0; I < 4; ++I)
		{
			if (Cur >= End)
			{
				return false;
			}
			const char C = *Cur++;
			Code <<= 4;
			if (C >= '0' && C <= '9') { Code |= static_cast<unsigned>(C - '0'); }
			else if (C >= 'a' && C <= 'f') { Code |= static_cast<unsigned>(C - 'a' + 10); }
			else if (C >= 'A' && C <= 'F') { Code |= static_cast<unsigned>(C - 'A' + 10); }
			else { return false; }
		}
		return true;
	}

	bool ReadString(std::string& S)
	{
		++Cur;                                             // 여는 따옴표
		while (Cur < End)
		{
			const char C = *Cur++;
			if (C == '"')
			{
				return true;
			}
			if (C != '\\')
			{
				S.push_back(C);
				continue;
			}
			if (Cur >= End)
			{
				break;
			}
			const char E = *Cur++;
			switch (E)
			{
			case 'n': S.push_back('\n'); break;
			case 't': S.push_back('\t'); break;
			case 'r': S.push_back('\r'); break;
			case 'b': S.push_back('\b'); break;
			case 'f': S.push_back('\f'); break;
			case 'u':
			{
				unsigned Code = 0;
				if (!Hex4(Code))
				{
					return Fail("bad \\u escape");
				}
				if (Code >= 0xD800 && Code < 0xDC00 && Cur + 1 < End && Cur[0] == '\\' && Cur[1] == 'u')
				{
					Cur += 2;
					unsigned Low = 0;
					if (!Hex4(Low))
					{
						return Fail("bad surrogate");
					}
					Code = 0x10000 + ((Code - 0xD800) << 10) + (Low - 0xDC00);
				}
				AppendUtf8(S, Code);
				break;
			}
			default: S.push_back(E); break;                // \" \\ \/
			}
		}
		return Fail("unterminated string");
	}

	bool ReadValue(JValue& V)
	{
		SkipSpace();
		if (Cur >= End)
		{
			return Fail("unexpected end");
		}
		const char C = *Cur;
		if (C == '{')
		{
			++Cur;
			V.Type = JValue::Object;
			SkipSpace();
			if (Cur < End && *Cur == '}')
			{
				++Cur;
				return true;
			}
			while (true)
			{
				SkipSpace();
				if (Cur >= End || *Cur != '"')
				{
					return Fail("object key expected");
				}
				V.Obj.emplace_back();
				if (!ReadString(V.Obj.back().first))
				{
					return false;
				}
				SkipSpace();
				if (Cur >= End || *Cur != ':')
				{
					return Fail("':' expected");
				}
				++Cur;
				if (!ReadValue(V.Obj.back().second))
				{
					return false;
				}
				SkipSpace();
				if (Cur < End && *Cur == ',')
				{
					++Cur;
					continue;
				}
				if (Cur < End && *Cur == '}')
				{
					++Cur;
					return true;
				}
				return Fail("',' or '}' expected");
			}
		}
		if (C == '[')
		{
			++Cur;
			V.Type = JValue::Array;
			SkipSpace();
			if (Cur < End && *Cur == ']')
			{
				++Cur;
				return true;
			}
			while (true)
			{
				V.Arr.emplace_back();
				if (!ReadValue(V.Arr.back()))
				{
					return false;
				}
				SkipSpace();
				if (Cur < End && *Cur == ',')
				{
					++Cur;
					continue;
				}
				if (Cur < End && *Cur == ']')
				{
					++Cur;
					return true;
				}
				return Fail("',' or ']' expected");
			}
		}
		if (C == '"')
		{
			V.Type = JValue::String;
			return ReadString(V.Str);
		}
		if (Literal("true"))
		{
			V.Type = JValue::Bool;
			V.Flag = true;
			return true;
		}
		if (Literal("false"))
		{
			V.Type = JValue::Bool;
			return true;
		}
		if (Literal("null"))
		{
			return true;
		}
		char* Stop = nullptr;
		const double D = std::strtod(Cur, &Stop);
		if (Stop == Cur)
		{
			return Fail("value expected");
		}
		Cur = Stop;
		V.Type = JValue::Number;
		V.Num = D;
		return true;
	}
};
}

const JValue& JValue::operator[](const char* Key) const
{
	if (Type == Object)
	{
		for (const std::pair<std::string, JValue>& KV : Obj)
		{
			if (KV.first == Key)
			{
				return KV.second;
			}
		}
	}
	return GNull;
}

const JValue& JValue::operator[](size_t Index) const
{
	return (Type == Array && Index < Arr.size()) ? Arr[Index] : GNull;
}

bool ParseJson(const std::string& Text, JValue& Out, std::string& Error)
{
	FReader R{Text.data(), Text.data() + Text.size(), std::string()};
	Out = JValue();
	if (!R.ReadValue(Out))
	{
		Error = R.Error + " at byte " + std::to_string(R.Cur - Text.data());
		return false;
	}
	return true;
}
}
