#include "TwinUnit.h"

#include "Components/SceneComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"

ATwinUnit::ATwinUnit()
{
	PrimaryActorTick.bCanEverTick = false;
	Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	Root->SetMobility(EComponentMobility::Movable);
	SetRootComponent(Root);
}

UStaticMeshComponent* ATwinUnit::AddPart(const FString& PartName, UStaticMesh* Mesh)
{
	const FName Name = MakeUniqueObjectName(this, UStaticMeshComponent::StaticClass(), FName(*PartName));
	UStaticMeshComponent* Part = NewObject<UStaticMeshComponent>(this, Name);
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
