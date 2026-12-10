#include "TwinDigitalView.h"

#include "Components/StaticMeshComponent.h"
#include "Engine/PostProcessVolume.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "Titanic.h"
#include "TwinUnit.h"
#include "UObject/UObjectIterator.h"

namespace
{
const FName WipeName(TEXT("Wipe"));
const float WipeOff = -0.05f, WipeOn = 1.05f;              // 경계의 밝은 띠가 화면 밖으로 완전히 나가는 값

bool IsWorker(const AActor* Actor)
{
	const ATwinUnit* Unit = Cast<ATwinUnit>(Actor);
	return Unit && Unit->Kind == ETwinUnitKind::Worker;
}
}

bool FTwinDigitalView::Init(UWorld* InWorld)
{
	World = InWorld;
	UMaterialInterface* WireBase = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_TwinHoloWire.M_TwinHoloWire"));
	UMaterialInterface* ScreenBase = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_TwinHoloScreen.M_TwinHoloScreen"));
	if (!InWorld || !WireBase || !ScreenBase)
	{
		UE_LOG(LogTitanic, Warning, TEXT("디지털 보기 재질이 없습니다. Titanic.Build meshes 를 다시 실행하세요."));
		return false;
	}
	Wire.Reset(UMaterialInstanceDynamic::Create(WireBase, InWorld));
	Screen.Reset(UMaterialInstanceDynamic::Create(ScreenBase, InWorld));
	FActorSpawnParameters Params;
	Params.ObjectFlags |= RF_Transient;
	APostProcessVolume* Post = InWorld->SpawnActor<APostProcessVolume>(APostProcessVolume::StaticClass(), FTransform::Identity, Params);
	if (!Post)
	{
		return false;
	}
	Post->bUnbound = true;
	Post->Priority = 100.0f;
	Post->bEnabled = false;
	Post->Settings.WeightedBlendables.Array.Add(FWeightedBlendable(1.0f, Screen.Get()));
	// 선이 은은하게 번지도록
	Post->Settings.bOverride_BloomIntensity = true;
	Post->Settings.BloomIntensity = 0.9f;
#if WITH_EDITOR
	Post->SetActorLabel(TEXT("TwinDigitalView"), false);
#endif
	Volume = Post;
	Apply();
	return true;
}

void FTwinDigitalView::Destroy()
{
	Uncover();
	ShowWorkers(true);
	if (APostProcessVolume* Post = Volume.Get())
	{
		Post->Destroy();
	}
	Wire.Reset();
	Screen.Reset();
}

void FTwinDigitalView::Set(bool bOn, bool bInstant)
{
	bTarget = bOn;
	if (bInstant)
	{
		Progress = bOn ? 1.0f : 0.0f;
		if (bOn)
		{
			Cover();
		}
		Apply();
	}
}

void FTwinDigitalView::Tick(float DeltaSeconds)
{
	if (!Wire.IsValid())
	{
		return;
	}
	const float Goal = bTarget ? 1.0f : 0.0f;
	if (Progress != Goal)
	{
		if (Progress <= 0.0f)
		{
			Cover();                                        // 쓸기 시작하기 전에 선을 다 깔아 둔다
		}
		const float Step = DeltaSeconds / FMath::Max(Duration, 0.05f);
		Progress = bTarget ? FMath::Min(Progress + Step, 1.0f) : FMath::Max(Progress - Step, 0.0f);
		Apply();
	}
	if (Progress > 0.0f)
	{
		// 도중에 생긴 메시 (야적장에 새로 선 차 등)
		SinceCover += DeltaSeconds;
		if (SinceCover > 0.5f)
		{
			Cover();
		}
	}
}

void FTwinDigitalView::Apply()
{
	const float Eased = Progress * Progress * (3.0f - 2.0f * Progress);
	const float Wipe = FMath::Lerp(WipeOff, WipeOn, Eased);
	if (Wire.IsValid())
	{
		Wire->SetScalarParameterValue(WipeName, Wipe);
	}
	if (Screen.IsValid())
	{
		Screen->SetScalarParameterValue(WipeName, Wipe);
	}
	if (APostProcessVolume* Post = Volume.Get())
	{
		Post->bEnabled = Progress > 0.0f;
	}
	// 작업자는 선으로 그리지 않는다. 화면이 다 바뀐 뒤에 숨기고, 돌아올 때는 먼저 꺼낸다.
	ShowWorkers(Progress < 1.0f);
	if (Progress <= 0.0f)
	{
		Uncover();
	}
}

void FTwinDigitalView::Cover()
{
	SinceCover = 0.0f;
	const UWorld* W = World.Get();
	if (!W || !Wire.IsValid())
	{
		return;
	}
	for (TObjectIterator<UStaticMeshComponent> It; It; ++It)
	{
		UStaticMeshComponent* Component = *It;
		if (Component->GetWorld() != W || !Component->IsRegistered() || Component->GetOverlayMaterial() == Wire.Get() || IsWorker(Component->GetOwner()))
		{
			continue;
		}
		Component->SetOverlayMaterial(Wire.Get());
		Covered.Add(Component);
	}
}

void FTwinDigitalView::Uncover()
{
	for (const TWeakObjectPtr<UMeshComponent>& Item : Covered)
	{
		UMeshComponent* Component = Item.Get();
		if (Component && Component->GetOverlayMaterial() == Wire.Get())
		{
			Component->SetOverlayMaterial(nullptr);
		}
	}
	Covered.Reset();
}

void FTwinDigitalView::ShowWorkers(bool bShow)
{
	UWorld* W = World.Get();
	if (!W || bShow != bWorkersHidden)
	{
		return;                                             // 이미 그 상태다
	}
	for (TActorIterator<ATwinUnit> It(W); It; ++It)
	{
		if (It->Kind == ETwinUnitKind::Worker)
		{
			It->SetActorHiddenInGame(!bShow);
		}
	}
	bWorkersHidden = !bShow;
}
