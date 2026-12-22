// 기본 화면의 패널들 (docs/dashboard/screens/1_play.png). 값은 STwinDashboard::Snap() 과 GetRun() 에서만 읽는다.
#pragma once

#include "CoreMinimal.h"
#include "Widgets/SWidget.h"

class STwinDashboard;

namespace DashPanels
{
using FOwner = TWeakPtr<STwinDashboard>;

TSharedRef<SWidget> Minimap(const FOwner& Owner);          // 왼쪽 위 (대응안 비교 화면에도)
TSharedRef<SWidget> Events(const FOwner& Owner);           // 지도 아래
TSharedRef<SWidget> YardStatus(const FOwner& Owner);       // 오른쪽 위: 야적 현황과 출항
TSharedRef<SWidget> Effect(const FOwner& Owner);           // 아래 띠: 최적화 효과
TSharedRef<SWidget> Vehicle(const FOwner& Owner);          // 오른쪽 아래. 차를 골랐을 때만
TSharedRef<SWidget> AmrCard(const FOwner& Owner);          // 누른 AMR 의 카드 (화면 전체)
TSharedRef<SWidget> Tags(const FOwner& Owner);             // 3D 화면 위의 꼬리표 (화면 전체)
}
