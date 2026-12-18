// 2D 지도 확대 화면 (docs/dashboard/screens/5_map_detail.png). 왼쪽 구역 선택과 요약, 가운데 칸 격자, 오른쪽 선택한 차량과 구역 AMR.
#pragma once

#include "CoreMinimal.h"
#include "Widgets/SWidget.h"

class STwinDashboard;

namespace DashMap
{
TSharedRef<SWidget> Build(const TWeakPtr<STwinDashboard>& Owner);
}
