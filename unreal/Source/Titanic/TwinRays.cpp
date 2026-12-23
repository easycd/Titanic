// 클릭 선택이 쓰는 충돌 검색이 충돌체의 실제 자리와 맞는지 본다.
//   Titanic.Rays [가로 개수=48]   화면을 격자로 나눠 광선을 쏘고, 월드 검색 결과를 부품마다 하나씩 쏜 결과와 견준다
// 월드 검색은 물리 장면의 색인을, 부품 하나의 검색은 그 충돌체의 자리를 바로 쓴다. 충돌체를 늦게 옮겨 색인이 밀리면 여기서 어긋난다.
#include "Components/PrimitiveComponent.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "Titanic.h"
#include "TwinUnit.h"
#include "UObject/UObjectIterator.h"

#if !UE_BUILD_SHIPPING

namespace
{
void CheckRays(const TArray<FString>& Args, UWorld* World)
{
	const APlayerController* Player = World ? World->GetFirstPlayerController() : nullptr;
	int32 Wide = 0, High = 0;
	if (Player)
	{
		Player->GetViewportSize(Wide, High);
	}
	if (Wide <= 0 || High <= 0)
	{
		return;
	}
	UTwinPart::SyncAll();
	TArray<UPrimitiveComponent*> Parts;                    // 움직이는 부품만 하나씩 쏘아 본다
	for (TObjectIterator<UTwinPart> It; It; ++It)
	{
		if (It->GetWorld() == World && It->IsRegistered() && It->IsQueryCollisionEnabled() && It->GetCollisionResponseToChannel(ECC_Visibility) == ECR_Block)
		{
			Parts.Add(*It);
		}
	}
	const int32 Columns = FMath::Clamp(Args.Num() > 0 ? FCString::Atoi(*Args[0]) : 48, 4, 200), Rows = FMath::Max(Columns * High / Wide, 2);
	const FCollisionQueryParams Params(SCENE_QUERY_STAT(TwinRays), false, Player->GetPawnOrSpectator());
	int32 Moving = 0, Bad = 0;
	for (int32 I = 0; I < Columns * Rows; ++I)
	{
		FVector Origin, Direction;
		if (!Player->DeprojectScreenPositionToWorld((I % Columns + 0.5f) * Wide / Columns, (I / Columns + 0.5f) * High / Rows, Origin, Direction))
		{
			continue;
		}
		const FVector End = Origin + Direction * 600000.0;
		FHitResult Hit, One;
		const bool bHit = World->LineTraceSingleByChannel(Hit, Origin, End, ECC_Visibility, Params);
		const double Found = bHit ? Hit.Distance : 600000.0;
		double Nearest = 600000.0;
		const UPrimitiveComponent* Part = nullptr;
		for (UPrimitiveComponent* P : Parts)
		{
			if (FMath::LineBoxIntersection(P->Bounds.GetBox().ExpandBy(50.0), Origin, End, End - Origin) && P->LineTraceComponent(One, Origin, End, Params) && One.Distance < Nearest)
			{
				Nearest = One.Distance;
				Part = P;
			}
		}
		const bool bMoving = bHit && Cast<UTwinPart>(Hit.GetComponent());
		Moving += bMoving ? 1 : 0;
		// 부품이 더 앞에 있는데 못 찾았거나, 부품을 찾았는데 그 자리에 없다
		if (Nearest < Found - 1.0 || (bMoving && Nearest > Found + 1.0))
		{
			if (++Bad <= 10)
			{
				UE_LOG(LogTitanic, Warning, TEXT("[광선] 어긋남: 월드 %.1f cm (%s), 부품 %.1f cm (%s)"), Found, *GetNameSafe(Hit.GetComponent()), Nearest, *GetNameSafe(Part));
			}
		}
	}
	UE_LOG(LogTitanic, Display, TEXT("[광선] %d개, 움직이는 부품 %d개 중 맞은 광선 %d개, 어긋남 %d개"), Columns * Rows, Parts.Num(), Moving, Bad);
}

FAutoConsoleCommandWithWorldAndArgs GCmdRays(TEXT("Titanic.Rays"),
	TEXT("클릭 선택이 쓰는 충돌 검색이 움직이는 부품의 자리와 맞는지 본다. 인자: [가로 광선 수, 기본 48]"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&CheckRays));
}

#endif
