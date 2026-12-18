// 대시보드의 색, 글꼴, 버튼 같은 공통 모양 (docs/dashboard/README.md 의 테마). 크기는 1920x1080 화면의 px 그대로 쓴다.
#pragma once

#include "CoreMinimal.h"
#include "Fonts/SlateFontInfo.h"
#include "Misc/Attribute.h"
#include "Styling/SlateBrush.h"
#include "Widgets/SWidget.h"

#include <string>

class STextBlock;

namespace Dash
{
inline FLinearColor Hex(uint32 RGB, float Alpha = 1.0f)
{
	FLinearColor Color(FColor(static_cast<uint8>(RGB >> 16), static_cast<uint8>(RGB >> 8), static_cast<uint8>(RGB)));
	Color.A = Alpha;
	return Color;
}

inline FLinearColor White(float Alpha) { return FLinearColor(1.0f, 1.0f, 1.0f, Alpha); }
inline FLinearColor Black(float Alpha) { return FLinearColor(0.0f, 0.0f, 0.0f, Alpha); }

inline FLinearColor Accent(float Alpha = 1.0f) { return Hex(0xFFB300, Alpha); }
inline FLinearColor Ink() { return Hex(0xE6EBF2); }               // 글자
inline FLinearColor Sub() { return Hex(0xB9C0CA); }               // 보조 글자
inline FLinearColor Mark() { return Hex(0xFFD54A); }              // 선택, 강조한 숫자
inline FLinearColor RegionUS() { return Hex(0x4F8EF7); }
inline FLinearColor RegionEU() { return Hex(0x22A77A); }
inline FLinearColor RegionME() { return Hex(0xDB7A26); }
inline FLinearColor Working() { return Hex(0x9B7BF0); }
inline FLinearColor Idle() { return Hex(0x8A94A6); }
inline FLinearColor Charging() { return Hex(0xE5C04A); }
inline FLinearColor Fault() { return Hex(0xEF5350); }
inline FLinearColor OnTime() { return Hex(0x7FD6A4); }
inline FLinearColor Late() { return Hex(0xFF8A87); }
inline FLinearColor Rule() { return White(0.18f); }               // 줄 사이 선
inline FLinearColor SheetFill() { return Hex(0x06080B, 0.88f); }

// 글자 크기는 화면 px 로 받는다. Slate 글꼴 크기는 96 DPI 의 pt 라서 0.75 를 곱한다
FSlateFontInfo Font(float Px, bool bBold = false);

// 수출 지역. 기록에는 미국·유럽·중동으로 적혀 있다
FLinearColor RegionColor(const FString& Region);
FString RegionCode(const FString& Region);                         // 명세의 지역 값: 미국, 유럽, 중동 (US, EU, ME 도 받는다)
FString RegionName(const FString& Region);                         // 미국, 유럽, 중동

FString Num(int64 Value);                                          // 8,642
FString Utf8(const std::string& Text);
FString Clock(double T, bool bSeconds = true);                     // D+1 14:32:10
FString TimeOfDay(double T);                                       // 14:32
FString Duration(double Seconds);                                  // 5시간 28분

enum class EButton : uint8
{
	Normal,                                                        // 흰 테두리
	Primary,                                                       // 강조색 바탕에 검은 글자
	Ghost,                                                         // 테두리 없음
};

// 그림자를 넣은 글자
TSharedRef<STextBlock> Text(const TAttribute<FText>& Value, float Px, const TAttribute<FSlateColor>& Color = FSlateColor(Ink()), bool bBold = false);
TSharedRef<STextBlock> Text(const FString& Value, float Px, const FLinearColor& Color = Ink(), bool bBold = false);

// 테두리 1px, 모서리 2px 버튼. bOn 이면 강조색 테두리와 강조색 25% 바탕
TSharedRef<SWidget> Button(const TAttribute<FText>& Label, TFunction<void()> OnClick, const TAttribute<bool>& bOn = false, EButton Kind = EButton::Normal,
	float Px = 13.0f, FMargin Pad = FMargin(14.0f, 7.0f));
// 글자 대신 위젯을 얹는 버튼
TSharedRef<SWidget> Button(const TSharedRef<SWidget>& Content, TFunction<void()> OnClick, const TAttribute<bool>& bOn = false, EButton Kind = EButton::Normal,
	FMargin Pad = FMargin(14.0f, 7.0f), EHorizontalAlignment Align = HAlign_Center);

// 배경 없이 왼쪽에 강조색 세로선 3px 을 그은 패널
TSharedRef<SWidget> Panel(const TSharedRef<SWidget>& Content, FMargin Pad = FMargin(14.0f, 4.0f, 14.0f, 4.0f));
// 어두운 바탕에 위쪽 강조색 선 3px. 입력 창, 비교 카드 묶음, 결과 요약
TSharedRef<SWidget> Sheet(const TSharedRef<SWidget>& Content, FMargin Pad);
// 가로 줄
TSharedRef<SWidget> HRule(const FLinearColor& Color = Rule(), float Thickness = 1.0f);
// 색 사각형 (범례, 지역 표시)
TSharedRef<SWidget> Swatch(const TAttribute<FSlateColor>& Color, float Size = 10.0f, bool bRound = false);

// 바탕색과 테두리가 있는 상자 (모서리 2px)
TSharedRef<SWidget> Box(const TSharedRef<SWidget>& Content, const FLinearColor& Fill, const FLinearColor& Line, FMargin Pad);
// 단축키 표시 [Tab]
TSharedRef<SWidget> KeyCap(const FString& Key);

const FSlateBrush* WhiteBrush();
}
