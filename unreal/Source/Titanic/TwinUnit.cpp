#include "TwinUnit.h"

#include "Components/SceneComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "HAL/IConsoleManager.h"

namespace
{
TAutoConsoleVariable<int32> CVarBodyEvery(TEXT("Titanic.BodyEvery"), 8, TEXT("움직이는 부품의 충돌체를 몇 프레임에 나눠 맞출지. 1 이면 바로 옮긴다"));

TArray<TWeakObjectPtr<UTwinPart>> GStale;                  // 충돌체가 밀린 부품. 먼저 밀린 것이 앞
}

void UTwinPart::OnUpdateTransform(EUpdateTransformFlags UpdateTransformFlags, ETeleportType Teleport)
{
	const bool bHold = CVarBodyEvery.GetValueOnGameThread() > 1;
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
	const int32 Num = FMath::DivideAndRoundUp(GStale.Num(), FMath::Max(CVarBodyEvery.GetValueOnGameThread(), 1));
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
