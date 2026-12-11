#include "TwinDigitalView.h"

#include "Components/StaticMeshComponent.h"
#include "Core/TwinJson.h"
#include "Engine/PostProcessVolume.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "ProceduralMeshComponent.h"
#include "Titanic.h"
#include "TwinData.h"
#include "TwinUnit.h"
#include "TwinVehicleLog.h"
#include "TwinYard.h"
#include "UObject/UObjectIterator.h"

namespace
{
const FName WipeName(TEXT("Wipe")), GainName(TEXT("Gain"));
const float Darken = 3.0f;                                 // 바탕을 가라앉히는 노출 단계
const float WipeOff = -0.05f, WipeOn = 1.05f;              // 경계의 밝은 띠가 화면 밖으로 완전히 나가는 값
const double RoadLine = 0.3, RoadLift = 0.10;              // 도로 선의 폭과 노면에서 띄우는 높이 (m)

bool IsWorker(const AActor* Actor)
{
	const ATwinUnit* Unit = Cast<ATwinUnit>(Actor);
	return Unit && Unit->Kind == ETwinUnitKind::Worker;
}

// 공장 밖의 배경: 지형, 물, 시가지, 나무, 다른 도로, 다른 공장의 차와 야적장 바닥. 안벽과 운반선(port)만 남긴다.
bool IsScenery(const UStaticMeshComponent& Component)
{
	const UStaticMesh* Mesh = Component.GetStaticMesh();
	const FString Name = Mesh ? Mesh->GetName() : FString();
	return Name.Contains(TEXT("surroundings__")) && !Name.EndsWith(TEXT("__port"));
}
}

bool FTwinDigitalView::Init(UWorld* InWorld, const Twin::FVehicleLog& Log, const Twin::FYardFlow& Flow, double SlotWidth, double SlotPitch)
{
	World = InWorld;
	UMaterialInterface* LineBase = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_TwinHoloLine.M_TwinHoloLine"));
	UMaterialInterface* ScreenBase = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_TwinHoloScreen.M_TwinHoloScreen"));
	if (!InWorld || !LineBase || !ScreenBase)
	{
		UE_LOG(LogTitanic, Warning, TEXT("디지털 보기 재질이 없습니다. Titanic.Build meshes 를 다시 실행하세요."));
		return false;
	}
	Line.Reset(UMaterialInstanceDynamic::Create(LineBase, InWorld));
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
	Post->Settings.BloomIntensity = 0.5f;
	// 바탕은 노출을 낮춰 가라앉힌다 (Apply). 선은 노출과 무관한 밝기로 그려져서 그대로 남는다.
	Post->Settings.bOverride_AutoExposureBias = true;
#if WITH_EDITOR
	Post->SetActorLabel(TEXT("TwinDigitalView"), false);
#endif
	Volume = Post;
	BuildLines(Log, Flow, SlotWidth, SlotPitch);
	Apply();
	return true;
}

void FTwinDigitalView::BuildLines(const Twin::FVehicleLog& Log, const Twin::FYardFlow& Flow, double SlotWidth, double SlotPitch)
{
	TArray<FVector> Vertices;
	TArray<int32> Triangles;
	// 공장 좌표 (m) 의 두 점을 잇는 띠
	const auto Segment = [&Vertices, &Triangles](const FVector& A, const FVector& B)
	{
		const FVector Along = B - A;
		const double Length = FMath::Sqrt(Along.X * Along.X + Along.Y * Along.Y);
		if (Length < 1e-3)
		{
			return;
		}
		const FVector Side(-Along.Y / Length * RoadLine * 0.5, Along.X / Length * RoadLine * 0.5, 0.0);
		const int32 Base = Vertices.Num();
		for (const FVector& P : {A - Side, A + Side, B + Side, B - Side})
		{
			Vertices.Add(TwinData::ToPoint(P.X, P.Y, P.Z));
		}
		Triangles.Append({Base, Base + 1, Base + 2, Base, Base + 2, Base + 3});
	};

	// 완성차 도로의 가장자리와 중앙선
	std::string Text, Error;
	Twin::JValue Ground;
	FString ReadError;
	if (TwinData::LoadText(TEXT("yard_ground.json"), Text, ReadError) && Twin::ParseJson(Text, Ground, Error) && Ground.Has("lines"))
	{
		const Twin::JValue& Lines = Ground["lines"];
		for (size_t L = 0; L < Lines.Size(); ++L)
		{
			const Twin::JValue& Points = Lines[L]["p"];
			const bool bDash = Lines[L]["dash"].AsNum() > 0.5;
			const auto At = [&Points](size_t I)
			{
				return FVector(Points[I][static_cast<size_t>(0)].AsNum(), Points[I][static_cast<size_t>(1)].AsNum(), Points[I][static_cast<size_t>(2)].AsNum() + RoadLift);
			};
			for (size_t I = 0; I + 1 < Points.Size(); ++I)
			{
				const FVector A = At(I);
				Segment(A, bDash ? (A + At(I + 1)) * 0.5 : At(I + 1));     // 중앙선은 마디의 앞쪽 절반만 그려 점선으로 만든다
			}
		}
	}
	else
	{
		UE_LOG(LogTitanic, Warning, TEXT("yard_ground.json 에 도로 선이 없어 디지털 보기에 도로를 그리지 않습니다."));
	}

	// EV 공장에 배정된 주차 칸의 테두리. 이웃 칸과 맞닿은 변은 한 번만 긋는다.
	const double HalfW = SlotWidth * 0.5, HalfL = SlotPitch * 0.5;
	TSet<FIntPoint> Drawn;
	for (const Twin::FYardSlot& Slot : Log.Slots())
	{
		if (!Slot.bSim)
		{
			continue;
		}
		const double C = FMath::Cos(FMath::DegreesToRadians(Slot.Yaw)), S = FMath::Sin(FMath::DegreesToRadians(Slot.Yaw));
		FVector Corner[4];
		const double Sign[4][2] = {{-1, -1}, {1, -1}, {1, 1}, {-1, 1}};
		for (int32 I = 0; I < 4; ++I)
		{
			const double X = Slot.X + C * HalfL * Sign[I][0] - S * HalfW * Sign[I][1];
			const double Y = Slot.Y + S * HalfL * Sign[I][0] + C * HalfW * Sign[I][1];
			Corner[I] = FVector(X, Y, Flow.Height(X, Y) + RoadLift);
		}
		for (int32 I = 0; I < 4; ++I)
		{
			const FVector& A = Corner[I];
			const FVector& B = Corner[(I + 1) % 4];
			bool bSeen = false;
			Drawn.Add(FIntPoint(FMath::RoundToInt32((A.X + B.X) * 2.5), FMath::RoundToInt32((A.Y + B.Y) * 2.5)), &bSeen);
			if (!bSeen)
			{
				Segment(A, B);
			}
		}
	}

	UWorld* W = World.Get();
	if (!W || Vertices.Num() == 0)
	{
		return;
	}
	FActorSpawnParameters Params;
	Params.ObjectFlags |= RF_Transient;
	AActor* Actor = W->SpawnActor<AActor>(AActor::StaticClass(), FTransform::Identity, Params);
	if (!Actor)
	{
		return;
	}
	UProceduralMeshComponent* Mesh = NewObject<UProceduralMeshComponent>(Actor, TEXT("DigitalLines"));
	Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);            // 선은 물체가 아니다
	Mesh->SetCastShadow(false);
	Actor->SetRootComponent(Mesh);
	Mesh->RegisterComponent();
	Mesh->CreateMeshSection(0, Vertices, Triangles, TArray<FVector>(), TArray<FVector2D>(), TArray<FColor>(), TArray<FProcMeshTangent>(), false);
	Mesh->SetMaterial(0, Line.Get());
	Actor->SetActorHiddenInGame(true);
#if WITH_EDITOR
	Actor->SetActorLabel(TEXT("TwinDigitalLines"), false);
#endif
	Road = Actor;
}

void FTwinDigitalView::Destroy()
{
	Mask(false);
	ShowWorkers(true);
	if (APostProcessVolume* Post = Volume.Get())
	{
		Post->Destroy();
	}
	if (AActor* Actor = Road.Get())
	{
		Actor->Destroy();
	}
	Line.Reset();
	Screen.Reset();
}

void FTwinDigitalView::Set(bool bOn, bool bInstant)
{
	bTarget = bOn;
	if (bInstant)
	{
		Progress = bOn ? 1.0f : 0.0f;
		Apply();
	}
}

void FTwinDigitalView::Tick(float DeltaSeconds)
{
	const float Goal = bTarget ? 1.0f : 0.0f;
	if (!Screen.IsValid() || Progress == Goal)
	{
		return;
	}
	const float Step = DeltaSeconds / FMath::Max(Duration, 0.05f);
	Progress = bTarget ? FMath::Min(Progress + Step, 1.0f) : FMath::Max(Progress - Step, 0.0f);
	Apply();
}

void FTwinDigitalView::Apply()
{
	const float Eased = Progress * Progress * (3.0f - 2.0f * Progress);
	const float Wipe = FMath::Lerp(WipeOff, WipeOn, Eased);
	if (Line.IsValid())
	{
		Line->SetScalarParameterValue(WipeName, Wipe);
	}
	if (Screen.IsValid())
	{
		Screen->SetScalarParameterValue(WipeName, Wipe);
		Screen->SetScalarParameterValue(GainName, FMath::Pow(2.0f, Darken * Eased));
	}
	const bool bShown = Progress > 0.0f;
	if (APostProcessVolume* Post = Volume.Get())
	{
		Post->bEnabled = bShown;
		Post->Settings.AutoExposureBias = -Darken * Eased;     // 쓸려 가는 동안 서서히 낮추고, 안 바뀐 쪽은 재질이 되돌린다
	}
	if (AActor* Actor = Road.Get())
	{
		Actor->SetActorHiddenInGame(!bShown);
	}
	Mask(bShown);
	HideScenery(Progress >= 1.0f);                         // 쓸려 가는 동안에는 후처리가 가리고, 다 바뀌면 아예 그리지 않는다
	// 작업자는 화면이 다 바뀐 뒤에 숨기고, 돌아올 때는 먼저 꺼낸다.
	ShowWorkers(Progress < 1.0f);
}

void FTwinDigitalView::HideScenery(bool bHide)
{
	if (bHide == bSceneryHidden)
	{
		return;
	}
	bSceneryHidden = bHide;
	for (const TWeakObjectPtr<UPrimitiveComponent>& Item : Masked)
	{
		UPrimitiveComponent* Component = Item.Get();
		if (Component && !IsWorker(Component->GetOwner()))
		{
			Component->SetVisibility(!bHide);
		}
	}
}

void FTwinDigitalView::Mask(bool bOn)
{
	if (bOn == bMasked)
	{
		return;
	}
	bMasked = bOn;
	if (!bOn)
	{
		HideScenery(false);
		for (const TWeakObjectPtr<UPrimitiveComponent>& Item : Masked)
		{
			if (UPrimitiveComponent* Component = Item.Get())
			{
				Component->SetRenderCustomDepth(false);
			}
		}
		Masked.Reset();
		return;
	}
	const UWorld* W = World.Get();
	for (TObjectIterator<UStaticMeshComponent> It; It; ++It)
	{
		UStaticMeshComponent* Component = *It;
		if (Component->GetWorld() == W && Component->IsRegistered() && !Component->bRenderCustomDepth
			&& (IsWorker(Component->GetOwner()) || IsScenery(*Component)))
		{
			Component->SetRenderCustomDepth(true);
			Masked.Add(Component);
		}
	}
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
