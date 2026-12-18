// 기본 화면의 패널들 (docs/dashboard/screens/1_play.png). 값은 STwinDashboard::Snap() 에서만 읽는다.
#pragma once

#include "CoreMinimal.h"
#include "Widgets/SWidget.h"

class STwinDashboard;

namespace DashPanels
{
using FOwner = TWeakPtr<STwinDashboard>;

TSharedRef<SWidget> Events(const FOwner& Owner);           // 왼쪽 위
TSharedRef<SWidget> Amr(const FOwner& Owner);              // 오른쪽 위
TSharedRef<SWidget> Minimap(const FOwner& Owner);          // 왼쪽 아래
TSharedRef<SWidget> YardStatus(const FOwner& Owner);       // 아래 가운데: 야적 현황과 최적화 효과
TSharedRef<SWidget> Vehicle(const FOwner& Owner);          // 오른쪽 아래
TSharedRef<SWidget> Tags(const FOwner& Owner);             // 3D 화면 위의 꼬리표 (화면 전체)
}
