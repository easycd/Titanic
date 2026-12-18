// 이벤트 입력 창 (docs/dashboard/screens/2_event_input.png) 과 대응안 비교·재배치 미리 보기 (3_compare_preview.png)
#pragma once

#include "CoreMinimal.h"
#include "Widgets/SWidget.h"

class STwinDashboard;

namespace DashCompare
{
TSharedRef<SWidget> EventInput(const TWeakPtr<STwinDashboard>& Owner);
TSharedRef<SWidget> Compare(const TWeakPtr<STwinDashboard>& Owner);
}
