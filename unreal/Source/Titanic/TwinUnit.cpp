#include "TwinUnit.h"

#include "Components/SceneComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "HAL/IConsoleManager.h"

namespace
{
// 충돌체의 자리는 차를 누를 때와 점검할 때만 쓰고, 그때는 SyncAll 로 모두 맞춘다. 재생하는 동안 계속 옮기면 옮기는 시간에
// 물리가 그것을 받아 정리하는 시간까지 프레임마다 4~5 ms 가 든다. 물리 계산을 드물게 하면 모인 만큼 한 프레임이 길어져 끊긴다.
TAutoConsoleVariable<int32> CVarBodyEvery(TEXT("Titanic.BodyEvery"), 0, TEXT("움직이는 부품의 충돌체를 몇 프레임에 나눠 맞출지. 0 이면 쓸 때만 맞추고, 1 이면 바로 옮긴다"));

TArray<TWeakObjectPtr<UTwinPart>> GStale;                  // 충돌체가 밀린 부품. 먼저 밀린 것이 앞
}

void UTwinPart::OnUpdateTransform(EUpdateTransformFlags UpdateTransformFlags, ETeleportType Teleport)
{
	const bool bHold = CVarBodyEvery.GetValueOnGameThread() != 1;
	Super::OnUpdateTransform(bHold ? UpdateTransformFlags | EUpdateTransformFlags::SkipPhysicsUpdate : UpdateTransformFlags, Teleport);
	if (bHold && !bStale)
	{
		bStale = true;
		GStale.Add(this);
	}
}

void UTwinPart::Sync()
{
	bStale = false;
	if (IsRegistered())
	{
		Super::OnUpdateTransform(EUpdateTransformFlags::None, ETeleportType::TeleportPhysics);
	}
}

void UTwinPart::SyncAll()
{
	for (const TWeakObjectPtr<UTwinPart>& Part : GStale)
	{
		if (UTwinPart* P = Part.Get())
		{
			P->Sync();
		}
	}
	GStale.Reset();
}

void UTwinPart::SyncSome()
{
	const int32 Every = CVarBodyEvery.GetValueOnGameThread();
	if (Every <= 0)
	{
		return;
	}
	const int32 Num = FMath::DivideAndRoundUp(GStale.Num(), Every);
	for (int32 I = 0; I < Num; ++I)
	{
		if (UTwinPart* P = GStale[I].Get())
		{
			P->Sync();
		}
	}
	GStale.RemoveAt(0, Num, EAllowShrinking::No);
}

ATwinUnit::ATwinUnit()
{
	PrimaryActorTick.bCanEverTick = false;
	Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	Root->SetMobility(EComponentMobility::Movable);
	SetRootComponent(Root);
}

UStaticMeshComponent* ATwinUnit::AddPart(const FString& PartName, UStaticMesh* Mesh)
{
	const FName Name = MakeUniqueObjectName(this, UTwinPart::StaticClass(), FName(*PartName));
	UStaticMeshComponent* Part = NewObject<UTwinPart>(this, Name);
	Part->SetMobility(EComponentMobility::Movable);
	Part->SetStaticMesh(Mesh);
	Part->SetCollisionProfileName(TEXT("BlockAllDynamic"));
	Part->SetGenerateOverlapEvents(false);
	Part->SetCanEverAffectNavigation(false);
	Part->SetupAttachment(Root);
	Part->RegisterComponent();
	AddInstanceComponent(Part);
	Parts.Add(Part);
	return Part;
}
