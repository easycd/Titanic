#include "Dashboard/DashTheme.h"

#include "Brushes/SlateColorBrush.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "Styling/CoreStyle.h"
#include "TwinOps.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Text/STextBlock.h"

namespace Dash
{
namespace
{
FSlateRoundedBoxBrush MakeBrush(const FLinearColor& Fill, const FLinearColor& Outline, float Width, float Radius = 2.0f)
{
	FSlateRoundedBoxBrush Brush(Fill, Radius);
	Brush.OutlineSettings = FSlateBrushOutlineSettings(FVector4(Radius, Radius, Radius, Radius), FSlateColor(Outline), Width);
	return Brush;
}

const FSlateBrush* ButtonBrush(EButton Kind, bool bOn, bool bHover)
{
	static const FSlateRoundedBoxBrush Normal = MakeBrush(FLinearColor::Transparent, White(0.4f), 1.0f);
	static const FSlateRoundedBoxBrush NormalHover = MakeBrush(White(0.10f), White(0.6f), 1.0f);
	static const FSlateRoundedBoxBrush On = MakeBrush(Accent(0.25f), Accent(), 1.0f);
	static const FSlateRoundedBoxBrush Primary = MakeBrush(Accent(), Accent(), 1.0f);
	static const FSlateRoundedBoxBrush PrimaryHover = MakeBrush(Hex(0xFFC433), Hex(0xFFC433), 1.0f);
	static const FSlateRoundedBoxBrush GhostHover = MakeBrush(White(0.08f), FLinearColor::Transparent, 0.0f);
	static const FSlateRoundedBoxBrush Tile = MakeBrush(Hex(0x151D27), Hex(0x222C38), 1.0f);
	static const FSlateRoundedBoxBrush TileOn = MakeBrush(Accent(0.25f), Mark(), 1.0f);
	static const FSlateColorBrush None(FLinearColor::Transparent);
	switch (Kind)
	{
	case EButton::Primary: return bHover ? &PrimaryHover : &Primary;
	case EButton::Ghost: return bOn ? static_cast<const FSlateBrush*>(&On) : bHover ? static_cast<const FSlateBrush*>(&GhostHover) : &None;
	case EButton::Tile: return bOn ? &TileOn : bHover ? &NormalHover : &Tile;
	default: return bOn ? &On : bHover ? &NormalHover : &Normal;
	}
}

const FButtonStyle& BareButton()
{
	static const FButtonStyle Style = []()
	{
		FButtonStyle S;
		const FSlateColorBrush None(FLinearColor::Transparent);
		S.SetNormal(None).SetHovered(None).SetPressed(None).SetDisabled(None);
		S.SetNormalPadding(FMargin(0.0f)).SetPressedPadding(FMargin(0.0f));
		return S;
	}();
	return Style;
}
}

FSlateFontInfo Font(float Px, bool bBold)
{
	return FCoreStyle::GetDefaultFontStyle(bBold ? "Bold" : "Regular", Px * 0.75f);
}

FLinearColor RegionColor(const FString& Region)
{
	const FString Code = RegionCode(Region);
	return Code == TEXT("미국") ? RegionUS() : Code == TEXT("유럽") ? RegionEU() : Code == TEXT("중동") ? RegionME() : Idle();
}

FString RegionCode(const FString& Region)
{
	if (Region == TEXT("미국") || Region == TEXT("US"))
	{
		return TEXT("미국");
	}
	if (Region == TEXT("유럽") || Region == TEXT("EU"))
	{
		return TEXT("유럽");
	}
	if (Region == TEXT("중동") || Region == TEXT("ME"))
	{
		return TEXT("중동");
	}
	return TEXT("-");
}

FString RegionName(const FString& Region)
{
	return RegionCode(Region);
}

FString Num(int64 Value)
{
	FString Digits = FString::Printf(TEXT("%lld"), Value < 0 ? -Value : Value);
	for (int32 I = Digits.Len() - 3; I > 0; I -= 3)
	{
		Digits.InsertAt(I, TEXT(','));
	}
	return Value < 0 ? TEXT("-") + Digits : Digits;
}

FString Utf8(const std::string& Text)
{
	return FString(UTF8_TO_TCHAR(Text.c_str()));
}

FString Clock(double T, bool bSeconds)
{
	return Utf8(Twin::FormatClock(T, bSeconds));
}

FString TimeOfDay(double T)
{
	return Utf8(Twin::FormatTimeOfDay(T));
}

FString Duration(double Seconds)
{
	return FMath::Abs(Seconds) < 30.0 ? FString(TEXT("0분")) : Utf8(Twin::FormatDuration(Seconds));
}

TSharedRef<STextBlock> Text(const TAttribute<FText>& Value, float Px, const TAttribute<FSlateColor>& Color, bool bBold)
{
	return SNew(STextBlock)
		.Text(Value)
		.Font(Font(Px, bBold))
		.ColorAndOpacity(Color)
		.ShadowOffset(FVector2D(0.0, 1.0))
		.ShadowColorAndOpacity(Black(0.9f));
}

TSharedRef<STextBlock> Text(const FString& Value, float Px, const FLinearColor& Color, bool bBold)
{
	return Text(TAttribute<FText>(FText::FromString(Value)), Px, TAttribute<FSlateColor>(FSlateColor(Color)), bBold);
}

TSharedRef<SWidget> Button(const TSharedRef<SWidget>& Content, TFunction<void()> OnClick, const TAttribute<bool>& bOn, EButton Kind, FMargin Pad, EHorizontalAlignment Align)
{
	TSharedPtr<SButton> Self;
	TSharedRef<SButton> Widget = SAssignNew(Self, SButton)
		.ButtonStyle(&BareButton())
		.IsFocusable(false)                                  // 누른 뒤에도 키보드가 카메라에 남는다
		.ContentPadding(FMargin(0.0f))
		.OnClicked_Lambda([OnClick]()
		{
			if (OnClick)
			{
				OnClick();
			}
			return FReply::Handled();
		});
	const TWeakPtr<SButton> Weak = Self;
	Widget->SetContent(
		SNew(SBorder)
		.Padding(Pad)
		.HAlign(Align)
		.VAlign(VAlign_Center)
		.BorderImage_Lambda([Weak, bOn, Kind]()
		{
			const TSharedPtr<SButton> Pinned = Weak.Pin();
			return ButtonBrush(Kind, bOn.Get(), Pinned.IsValid() && Pinned->IsHovered());
		})
		[
			Content
		]);
	return Widget;
}

TSharedRef<SWidget> Button(const TAttribute<FText>& Label, TFunction<void()> OnClick, const TAttribute<bool>& bOn, EButton Kind, float Px, FMargin Pad)
{
	TSharedRef<STextBlock> Caption = Kind == EButton::Primary
		? SNew(STextBlock).Text(Label).Font(Font(Px, true)).ColorAndOpacity(Hex(0x111111))
		: Text(Label, Px, TAttribute<FSlateColor>::CreateLambda([bOn]() { return FSlateColor(bOn.Get() ? FLinearColor::White : Ink()); }), false);
	if (Kind != EButton::Primary)
	{
		TAttribute<FSlateFontInfo> FontOf = TAttribute<FSlateFontInfo>::CreateLambda([bOn, Px]() { return Font(Px, bOn.Get()); });
		Caption->SetFont(FontOf);
	}
	return Button(Caption, MoveTemp(OnClick), bOn, Kind, Pad);
}

TSharedRef<SWidget> Panel(const TSharedRef<SWidget>& Content, FMargin Pad)
{
	return SNew(SBox).Padding(Pad)[Content];
}

TSharedRef<SWidget> Sheet(const TSharedRef<SWidget>& Content, FMargin Pad)
{
	return SNew(SBorder)
		.BorderImage(WhiteBrush())
		.BorderBackgroundColor(SheetFill())
		.Padding(Pad)
		.OnMouseButtonDown_Lambda([](const FGeometry&, const FPointerEvent&) { return FReply::Handled(); })      // 뒤의 3D 까지 누르지 않게
		[
			Content
		];
}

TSharedRef<SWidget> HRule(const FLinearColor& Color, float Thickness)
{
	return SNew(SBox).HeightOverride(Thickness)
		[
			SNew(SImage).Image(WhiteBrush()).ColorAndOpacity(Color)
		];
}

TSharedRef<SWidget> Swatch(const TAttribute<FSlateColor>& Color, float Size, bool bRound)
{
	// 모서리 반지름이 크기의 반을 넘으면 아무것도 그리지 않으므로 크기마다 붓을 만든다
	const TSharedRef<FSlateRoundedBoxBrush> Brush = MakeShared<FSlateRoundedBoxBrush>(FLinearColor::White, bRound ? Size * 0.5f : 2.0f, FVector2f(Size, Size));
	return SNew(SBox).WidthOverride(Size).HeightOverride(Size).HAlign(HAlign_Fill).VAlign(VAlign_Fill)
		[
			SNew(SImage).Image_Lambda([Brush]() { return &Brush.Get(); }).ColorAndOpacity(Color)
		];
}

TSharedRef<SWidget> Box(const TSharedRef<SWidget>& Content, const FLinearColor& Fill, const FLinearColor& Line, FMargin Pad)
{
	const TSharedRef<FSlateRoundedBoxBrush> Brush = MakeShared<FSlateRoundedBoxBrush>(MakeBrush(Fill, Line, 1.0f));
	return SNew(SBorder)
		.BorderImage_Lambda([Brush]() { return &Brush.Get(); })
		.Padding(Pad)
		[
			Content
		];
}

TSharedRef<SWidget> KeyCap(const FString& Key)
{
	static const FSlateRoundedBoxBrush Brush = MakeBrush(FLinearColor::Transparent, White(0.35f), 1.0f, 3.0f);
	return SNew(SBorder).BorderImage(&Brush).Padding(FMargin(5.0f, 0.0f, 5.0f, 1.0f))
		[
			SNew(STextBlock).Text(FText::FromString(Key)).Font(Font(10.5f, true)).ColorAndOpacity(Hex(0xCBD3DF))
		];
}

const FSlateBrush* WhiteBrush()
{
	return FCoreStyle::Get().GetBrush("WhiteBrush");
}
}
