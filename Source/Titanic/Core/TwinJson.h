// JSON 읽기. 엔진 없이도 컴파일되도록 표준 라이브러리만 쓴다.
#pragma once

#include <string>
#include <utility>
#include <vector>

// 언리얼 모듈로 빌드할 때는 Titanic.Build.cs 가 DLL 내보내기 매크로로 바꿔 준다
#ifndef TWIN_API
#define TWIN_API
#endif

namespace Twin
{
struct TWIN_API JValue
{
	enum EType { Null, Bool, Number, String, Array, Object };

	EType Type = Null;
	bool Flag = false;
	double Num = 0.0;
	std::string Str;
	std::vector<JValue> Arr;
	std::vector<std::pair<std::string, JValue>> Obj;

	bool IsNull() const { return Type == Null; }
	bool IsArray() const { return Type == Array; }
	bool IsObject() const { return Type == Object; }
	size_t Size() const { return Type == Array ? Arr.size() : Obj.size(); }

	// 없는 키나 범위 밖 인덱스는 Null 값을 돌려준다
	const JValue& operator[](const char* Key) const;
	const JValue& operator[](size_t Index) const;
	bool Has(const char* Key) const { return !(*this)[Key].IsNull(); }

	double AsNum(double Fallback = 0.0) const { return Type == Number ? Num : Fallback; }
	int AsInt(int Fallback = 0) const { return Type == Number ? static_cast<int>(Num) : Fallback; }
	bool AsBool(bool Fallback = false) const { return Type == Bool ? Flag : Fallback; }
	const std::string& AsStr() const { return Str; }
};

// 실패하면 false 를 돌려주고 Error 에 위치를 적는다
TWIN_API bool ParseJson(const std::string& Text, JValue& Out, std::string& Error);
}
