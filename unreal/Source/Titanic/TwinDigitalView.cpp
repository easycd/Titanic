#include "TwinDigitalView.h"

#include "Components/StaticMeshComponent.h"
#include "Core/TwinJson.h"
#include "Engine/PostProcessVolume.h"
#include "Engine/StaticMesh.h"
#include "Camera/PlayerCameraManager.h"
#include "Engine/GameViewportClient.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Materials/Material.h"
#include "EngineUtils.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "ProceduralMeshComponent.h"
#include "SceneManagement.h"
#include "SceneView.h"
#include "SceneViewExtension.h"
#include "Titanic.h"
#include "TwinData.h"
#include "TwinSky.h"
#include "TwinUnit.h"
#include "TwinVehicleLog.h"
#include "TwinYard.h"
#include "UObject/UObjectIterator.h"

// 화면을 그릴 때마다 지금 노출을 읽어 둔다
class FExposureReader : public FWorldSceneViewExtension
{
public:
	FExposureReader(const FAutoRegister& Register, UWorld* InWorld) : FWorldSceneViewExtension(Register, InWorld) {}
	virtual void SetupViewFamily(FSceneViewFamily&) override {}
	virtual void BeginRenderViewFamily(FSceneViewFamily&) override {}
	virtual void SetupView(FSceneViewFamily&, FSceneView& View) override
	{
		if (View.bIsGameView && View.State)
		{
			Exposure = View.State->GetLastEyeAdaptationExposure();
		}
	}
	float Exposure = 0.0f;
};

namespace
{
const FName WipeName(TEXT("Wipe")), DimName(TEXT("Dim")), ClipEyeName(TEXT("ClipEye")), ClipSideName(TEXT("ClipSide"));
const float Darken = 3.0f;                                 // 면에 남기는 원래 화면의 밝기를 낮추는 단계
const float DarkenNight = 1.0f;                            // 밤에는 원래 화면이 어두우므로 덜 낮춰서 면이 낮과 비슷하게 보인다
const float WipeOff = -0.05f, WipeOn = 1.05f;              // 경계의 밝은 띠가 화면 밖으로 완전히 나가는 값
const float SeenOutside = 0.6f, SeenInside = 1.7f;         // 아직 가 보지 않은 자리의 노출 (재 본 값)
const float SeenNightOutside = 4.0f;                       // 밤의 바깥. Titanic.Sky.Exposure 의 끝(EV -2)과 같다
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

bool FTwinDigitalView::Init(UWorld* InWorld, const Twin::FVehicleLog& Log, const Twin::FYardFlow& Flow, double SlotWidth, double SlotPitch, const FVector2D& Building)
{
	World = InWorld;
	Hall = FBox2D(FVector2D(0.0, -Building.Y * 100.0), FVector2D(Building.X * 100.0, 0.0));
	Reader = FSceneViewExtensions::NewExtension<FExposureReader>(InWorld);
	Seen[0] = SeenOutside;
	Seen[1] = SeenInside;
	FWorldDelegates::OnWorldPostActorTick.Remove(PostTick);
	PostTick = FWorldDelegates::OnWorldPostActorTick.AddRaw(this, &FTwinDigitalView::AfterTick);
	UMaterialInterface* LineBase = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_TwinHoloLine.M_TwinHoloLine"));
	UMaterialInterface* ScreenBase = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_TwinHoloScreen.M_TwinHoloScreen"));
	if (!InWorld || !LineBase || !ScreenBase)
	{
		UE_LOG(LogTitanic, Warning, TEXT("디지털 보기 재질이 없습니다. Titanic.Build meshes 를 다시 실행하세요."));
		return false;
	}
	const TCHAR* ClipNames[] = {TEXT("M_TwinPaintClip"), TEXT("M_TwinClip"), TEXT("M_TwinGlassClip")};
	for (int32 I = 0; I < 3; ++I)
	{
		ClipBase[I].Reset(LoadObject<UMaterialInterface>(nullptr, *FString::Printf(TEXT("/Game/Materials/%s.%s"), ClipNames[I], ClipNames[I])));
		if (!ClipBase[I].IsValid())
		{
			UE_LOG(LogTitanic, Warning, TEXT("%s 가 없어 디지털 보기로 바뀌는 동안 배경이 경계선을 따르지 않습니다. Titanic.Build meshes 를 다시 실행하세요."), ClipNames[I]);
		}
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
	// 디지털 화면은 밝기가 노출과 무관해서, 자동 노출이 이 화면을 재면 끝없이 한쪽으로 흘러가고
	// 돌아왔을 때 화면이 어둡거나 하얗게 나온다. 켜져 있는 동안은 Expose 가 정한 값에 묶어 둔다.
	Post->Settings.bOverride_AutoExposureSpeedUp = true;
	Post->Settings.bOverride_AutoExposureSpeedDown = true;
	Post->Settings.AutoExposureSpeedUp = 1000.0f;
	Post->Settings.AutoExposureSpeedDown = 1000.0f;
	Screen->SetScalarParameterValue(DimName, FMath::Pow(2.0f, -Darken));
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

	// 차를 임시로 세우는 자리와 주차 로봇이 대기하는 자리의 테두리 (x, y, 길이, 폭)
	const Twin::JValue& Boxes = Ground["boxes"];
	for (size_t I = 0; I < Boxes.Size(); ++I)
	{
		const double X = Boxes[I][static_cast<size_t>(0)].AsNum(), Y = Boxes[I][static_cast<size_t>(1)].AsNum();
		const double HalfX = Boxes[I][static_cast<size_t>(2)].AsNum() * 0.5, HalfY = Boxes[I][static_cast<size_t>(3)].AsNum() * 0.5;
		FVector Corner[4];
		const double Sign[4][2] = {{-1, -1}, {1, -1}, {1, 1}, {-1, 1}};
		for (int32 K = 0; K < 4; ++K)
		{
			const double Cx = X + HalfX * Sign[K][0], Cy = Y + HalfY * Sign[K][1];
			Corner[K] = FVector(Cx, Cy, Flow.Height(Cx, Cy) + RoadLift);
		}
		for (int32 K = 0; K < 4; ++K)
		{
			Segment(Corner[K], Corner[(K + 1) % 4]);
		}
	}

	// 주차 칸의 테두리. 이웃 칸과 맞닿은 변은 한 번만 긋는다.
	const double HalfW = SlotWidth * 0.5, HalfL = SlotPitch * 0.5;
	TSet<FIntPoint> Drawn;
	for (const Twin::FYardSlot& Slot : Log.Slots())
	{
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

FTwinDigitalView::~FTwinDigitalView()
{
	FWorldDelegates::OnWorldPostActorTick.Remove(PostTick);
}

// 액터가 틱한 뒤에 카메라가 움직인다. 그 전에 맞춘 경계면은 한 프레임 늦어서, 시점을 돌리며 바꾸면 경계선 옆에 배경이 띠처럼 남거나 빈다.
void FTwinDigitalView::AfterTick(UWorld* Ticked, ELevelTick, float)
{
	if (Ticked == World.Get() && bClipped && Progress < 1.0f)
	{
		Aim(LastWipe);
	}
}

void FTwinDigitalView::Destroy()
{
	FWorldDelegates::OnWorldPostActorTick.Remove(PostTick);
	PostTick.Reset();
	Clip(false);
	ShowWorkers(true);
	Swapped.Reset();
	ClipOf.Reset();
	bGathered = false;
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
	Reader.Reset();
}

void FTwinDigitalView::Set(bool bOn, bool bInstant)
{
	if (!bInstant && IsChanging())
	{
		return;                                             // 다 바뀐 다음에만 되돌린다
	}
	bTarget = bOn;
	bHeld = false;
	if (bInstant)
	{
		Progress = bOn ? 1.0f : 0.0f;
		Apply();
	}
}

void FTwinDigitalView::Hold(float At)
{
	bTarget = bHeld = true;
	Progress = FMath::Clamp(At, 0.001f, 0.999f);
	Apply();
}

void FTwinDigitalView::Tick(float DeltaSeconds)
{
	if (!bGathered)
	{
		Gather();                                           // 시작하고 첫 프레임에 해 둔다. 버튼을 누를 때 멈칫하지 않는다
	}
	Expose();
	const float Goal = bTarget ? 1.0f : 0.0f;
	if (!Screen.IsValid() || bHeld || Progress == Goal)
	{
		return;
	}
	if (bTarget && Progress <= 0.0f && !bClipped)
	{
		Apply();                                            // 재질을 바꾸는 프레임에는 나아가지 않는다. 그 프레임이 길어도 경계선이 건너뛰지 않는다
		Progress = 1e-4f;
		return;
	}
	// 한 프레임이 길어져도 경계선은 화면의 5% 넘게 건너뛰지 않는다
	const float Step = FMath::Min(DeltaSeconds / FMath::Max(Duration, 0.05f), 0.05f);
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
	}
	const bool bShown = Progress > 0.0f || bTarget;
	if (APostProcessVolume* Post = Volume.Get())
	{
		Post->bEnabled = bShown;
		Post->Settings.bOverride_AutoExposureSpeedUp = bShown;
		Post->Settings.bOverride_AutoExposureSpeedDown = bShown;
		Post->Settings.bOverride_AutoExposureMinBrightness = bShown;
		Post->Settings.bOverride_AutoExposureMaxBrightness = bShown;
	}
	if (AActor* Actor = Road.Get())
	{
		Actor->SetActorHiddenInGame(!bShown);
	}
	// 배경과 작업자는 바뀌는 동안 경계선의 오른쪽에서만 그려지고, 다 바뀌면 아예 그리지 않는다
	Clip(bShown);
	LastWipe = Wipe;
	if (bShown)
	{
		Aim(Wipe);
	}
	HideScenery(Progress >= 1.0f);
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
	for (const FSwapped& Item : Swapped)
	{
		UPrimitiveComponent* Component = Item.Component.Get();
		if (Component && !IsWorker(Component->GetOwner()))
		{
			Component->SetVisibility(!bHide);
		}
	}
}

UMaterialInterface* FTwinDigitalView::ClipFor(UMaterialInterface* Original)
{
	if (!Original)
	{
		return nullptr;
	}
	if (const TStrongObjectPtr<UMaterialInstanceDynamic>* Found = ClipOf.Find(Original))
	{
		return Found->Get();
	}
	// 마스터 재질의 이름으로 짝을 찾는다
	const UMaterial* Base = Original->GetMaterial();
	const FString BaseName = Base ? Base->GetName() : FString();
	const int32 Kind = BaseName == TEXT("M_TwinPaint") ? 0 : BaseName == TEXT("M_Twin") ? 1 : BaseName == TEXT("M_TwinGlass") ? 2 : -1;
	UMaterialInterface* Parent = Kind >= 0 ? ClipBase[Kind].Get() : nullptr;
	if (!Parent)
	{
		return nullptr;
	}
	UMaterialInstanceDynamic* Clip = UMaterialInstanceDynamic::Create(Parent, World.Get());
	if (UMaterialInstance* Instance = Cast<UMaterialInstance>(Original))
	{
		Clip->CopyParameterOverrides(Instance);               // 색, 금속성, 거칠기 등
	}
	ClipOf.Add(Original, TStrongObjectPtr<UMaterialInstanceDynamic>(Clip));
	return Clip;
}

void FTwinDigitalView::Clip(bool bOn)
{
	if (bOn == bClipped)
	{
		return;
	}
	bClipped = bOn;
	if (!bOn)
	{
		HideScenery(false);
	}
	Gather();
	for (const FSwapped& Item : Swapped)
	{
		if (UPrimitiveComponent* Component = Item.Component.Get())
		{
			for (int32 I = 0; I < Item.Originals.Num(); ++I)
			{
				if (Item.Clips[I].IsValid())
				{
					Component->SetMaterial(I, bOn ? Item.Clips[I].Get() : Item.Originals[I].Get());
				}
			}
		}
	}
}

void FTwinDigitalView::Gather()
{
	if (bGathered)
	{
		return;
	}
	bGathered = true;
	Swapped.Reset();
	const UWorld* W = World.Get();
	for (TObjectIterator<UStaticMeshComponent> It; It; ++It)
	{
		UStaticMeshComponent* Component = *It;
		if (Component->GetWorld() != W || !Component->IsRegistered() || !(IsWorker(Component->GetOwner()) || IsScenery(*Component)))
		{
			continue;
		}
		FSwapped& Item = Swapped.AddDefaulted_GetRef();
		Item.Component = Component;
		for (int32 I = 0; I < Component->GetNumMaterials(); ++I)
		{
			UMaterialInterface* Original = Component->GetMaterial(I);
			Item.Originals.Emplace(Original);
			Item.Clips.Emplace(ClipFor(Original));
		}
	}
}

void FTwinDigitalView::Expose()
{
	const UWorld* W = World.Get();
	const APlayerController* Player = W ? W->GetFirstPlayerController() : nullptr;
	APostProcessVolume* Post = Volume.Get();
	if (!Player || !Reader.IsValid() || !Post || !Player->PlayerCameraManager)
	{
		return;
	}
	// 켜 둔 채로 낮과 밤이 바뀌면 붙잡아 둔 노출도 그만큼 옮긴다. 건물 안은 천장 조명이라 그대로다
	const UTwinSkySubsystem* Sky = W->GetSubsystem<UTwinSkySubsystem>();
	const float Night = Sky ? FMath::Max(Sky->GetNight(), 0.0f) : 0.0f;
	const bool bInside = Hall.IsInside(FVector2D(Player->PlayerCameraManager->GetCameraLocation()));
	if (Night != SeenNight)
	{
		Seen[0] *= FMath::Pow(SeenNightOutside / SeenOutside, Night - SeenNight);
		SeenNight = Night;
	}
	if (Screen.IsValid())
	{
		Screen->SetScalarParameterValue(DimName, FMath::Pow(2.0f, -FMath::Lerp(Darken, DarkenNight, bInside ? 0.0f : Night)));
	}
	float& Exposure = Seen[bInside ? 1 : 0];
	const float Now = Reader->Exposure;
	if (Progress <= 0.0f && !bTarget)
	{
		if (Now > 0.0f)
		{
			Exposure = Now;
		}
		return;
	}
	// 카메라를 다른 자리로 옮긴 뒤에 끄더라도 그 자리의 밝기로 돌아오도록, 지금 있는 자리의 값을 쓴다
	const float Level = -FMath::Log2(Exposure);                  // 노출 1 이 EV 0
	Post->Settings.AutoExposureMinBrightness = Level;
	Post->Settings.AutoExposureMaxBrightness = Level;
}

void FTwinDigitalView::Aim(float Wipe)
{
	const UWorld* W = World.Get();
	const APlayerController* Player = W ? W->GetFirstPlayerController() : nullptr;
	const APlayerCameraManager* Camera = Player ? Player->PlayerCameraManager : nullptr;
	if (!Camera)
	{
		return;
	}
	// 화면의 세로선 x = Wipe 는 카메라를 지나는 평면이다. 그 오른쪽(아직 안 바뀐 쪽)만 그리게 한다.
	// 화면 비율이 16:9 가 아니면 실제 가로 화각이 카메라의 FOV 와 다르므로 그릴 때 쓰는 투영 행렬에서 구한다
	const ULocalPlayer* Local = Player->GetLocalPlayer();
	FSceneViewProjectionData View;
	if (!Local || !Local->ViewportClient || !Local->GetProjectionData(Local->ViewportClient->Viewport, View) || View.ProjectionMatrix.M[0][0] <= 0.0)
	{
		return;
	}
	const FRotationMatrix Axes(Camera->GetCameraRotation());
	const double Slope = (2.0 * Wipe - 1.0 - View.ProjectionMatrix.M[2][0]) / View.ProjectionMatrix.M[0][0];
	const FVector Side = (Axes.GetScaledAxis(EAxis::Y) - Axes.GetScaledAxis(EAxis::X) * Slope).GetSafeNormal();
	const FVector Eye = Camera->GetCameraLocation();
	for (const TPair<UMaterialInterface*, TStrongObjectPtr<UMaterialInstanceDynamic>>& Pair : ClipOf)
	{
		if (UMaterialInstanceDynamic* Material = Pair.Value.Get())
		{
			Material->SetVectorParameterValue(ClipEyeName, Eye);
			Material->SetVectorParameterValue(ClipSideName, Side);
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
