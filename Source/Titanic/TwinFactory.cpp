#include "TwinFactory.h"

#include "Components/SceneComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/Engine.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Titanic.h"
#include "TwinData.h"
#include "TwinUnit.h"

namespace
{
bool SameMatrix(const Twin::FMat4& A, const Twin::FMat4& B)
{
	for (int32 I = 0; I < 3; ++I)
	{
		for (int32 J = 0; J < 4; ++J)
		{
			if (FMath::Abs(A.M[I][J] - B.M[I][J]) > 1e-7)
			{
				return false;
			}
		}
	}
	return true;
}

// 한 프레임에 이만큼(m) 넘게 움직이면 순간이동으로 본다 (라인을 한 바퀴 돈 차량이 처음으로 돌아갈 때)
const double JumpDistance = 2.0;

ETwinUnitKind ToUnitKind(Twin::EGroupKind Kind)
{
	switch (Kind)
	{
	case Twin::EGroupKind::Vehicle: return ETwinUnitKind::Vehicle;
	case Twin::EGroupKind::Robot: return ETwinUnitKind::Robot;
	case Twin::EGroupKind::Staged: return ETwinUnitKind::Staged;
	case Twin::EGroupKind::Worker: return ETwinUnitKind::Worker;
	default: return ETwinUnitKind::Carrier;
	}
}

#if WITH_EDITOR
const TCHAR* FolderOf(ETwinUnitKind Kind)
{
	switch (Kind)
	{
	case ETwinUnitKind::Vehicle: return TEXT("Twin/Vehicles");
	case ETwinUnitKind::Robot: return TEXT("Twin/Robots");
	case ETwinUnitKind::Staged: return TEXT("Twin/Parts");
	case ETwinUnitKind::Worker: return TEXT("Twin/Workers");
	default: return TEXT("Twin/Carriers");
	}
}
#endif
}

ATwinFactory::ATwinFactory()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.TickGroup = TG_PrePhysics;
	SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("Root")));
}

ATwinFactory* ATwinFactory::Find(UWorld* World)
{
	if (World)
	{
		for (TActorIterator<ATwinFactory> It(World); It; ++It)
		{
			return *It;
		}
	}
	return nullptr;
}

UStaticMesh* ATwinFactory::FindMesh(const FString& MeshName)
{
	if (const TObjectPtr<UStaticMesh>* Found = Meshes.Find(MeshName))
	{
		return Found->Get();
	}
	UStaticMesh* Mesh = LoadObject<UStaticMesh>(nullptr, *TwinData::MeshObjectPath(MeshName));
	if (!Mesh)
	{
		UE_LOG(LogTitanic, Warning, TEXT("메시가 없습니다: %s (에디터에서 Titanic.Build 를 먼저 실행하세요)"), *MeshName);
	}
	Meshes.Add(MeshName, Mesh);
	return Mesh;
}

void ATwinFactory::BeginPlay()
{
	Super::BeginPlay();

	FString Error;
	if (!TwinData::LoadScene(Scene, Error))
	{
		UE_LOG(LogTitanic, Error, TEXT("공장 데이터를 읽지 못했습니다: %s"), *Error);
		return;
	}
	SimTime = StartTime;
	Scene.Evaluate(SimTime, Frame);
	SpawnUnits();
	bReady = true;
	Apply();
	UE_LOG(LogTitanic, Log, TEXT("공장 준비 완료: 묶음 %d개, 슬롯 %d개"), Units.Num(), Views.Num());
}

void ATwinFactory::SpawnUnits()
{
	const std::vector<Twin::FGroup>& Groups = Scene.Groups();
	const std::vector<Twin::FSlot>& Slots = Scene.Slots();
	Units.SetNum(static_cast<int32>(Groups.size()));
	Roots.Init(Twin::FMat4::Identity(), static_cast<int32>(Groups.size()));
	Views.SetNum(static_cast<int32>(Slots.size()));

	FActorSpawnParameters Params;
	Params.Owner = this;
	Params.ObjectFlags |= RF_Transient;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	for (int32 G = 0; G < Units.Num(); ++G)
	{
		const Twin::FGroup& Group = Groups[static_cast<size_t>(G)];
		if (Group.bStatic)
		{
			continue;
		}
		const FTransform RootTransform = TwinData::ToTransform(Frame.Roots[static_cast<size_t>(G)]);
		ATwinUnit* Unit = GetWorld()->SpawnActor<ATwinUnit>(ATwinUnit::StaticClass(), RootTransform, Params);
		if (!Unit)
		{
			continue;
		}
		Unit->UnitId = UTF8_TO_TCHAR(Group.Name.c_str());
		Unit->Kind = ToUnitKind(Group.Kind);
#if WITH_EDITOR
		Unit->SetActorLabel(Unit->UnitId, false);
		Unit->SetFolderPath(FolderOf(Unit->Kind));
#endif
		Units[G] = Unit;
		Roots[G] = Frame.Roots[static_cast<size_t>(G)];
		for (int32 S = Group.FirstSlot; S < Group.FirstSlot + Group.NumSlots; ++S)
		{
			const Twin::FSlot& Slot = Slots[static_cast<size_t>(S)];
			UStaticMesh* Mesh = FindMesh(UTF8_TO_TCHAR(Scene.MeshName(Slot).c_str()));
			Views[S].Component = Unit->AddPart(UTF8_TO_TCHAR(Slot.Label.c_str()), Mesh);
		}
	}
}

void ATwinFactory::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (!bReady)
	{
		return;
	}
	const double Step = bPaused ? 0.0 : static_cast<double>(DeltaSeconds) * TimeScale;
	if (Evacuation.IsActive())
	{
		EvacuationTime += Step;
		Evacuation.SetElapsed(EvacuationTime);
		Scene.Evaluate(SimTime, Frame, false, &Evacuation);
	}
	else
	{
		SimTime += Step;
		Scene.Evaluate(SimTime, Frame, false);
	}
	Apply();

	if (bShowStatus && GEngine)
	{
		const int32 Cycle = FMath::FloorToInt32(SimTime / Scene.Takt());
		FString Text = FString::Printf(TEXT("시각 %.1f s  (택트 %d, %.1f / %.0f s)  배속 x%.1f%s"),
			SimTime, Cycle, SimTime - Cycle * Scene.Takt(), Scene.Takt(), TimeScale, bPaused ? TEXT("  [일시정지]") : TEXT(""));
		if (Evacuation.IsActive())
		{
			Text += FString::Printf(TEXT("\n대피 중 %.1f s  집결 %d / %d명"), EvacuationTime, Evacuation.NumArrived(), Scene.NumWorkers());
		}
		GEngine->AddOnScreenDebugMessage(static_cast<uint64>(GetUniqueID()), 0.0f, FColor::White, Text);
	}
}

void ATwinFactory::Apply()
{
	const std::vector<Twin::FGroup>& Groups = Scene.Groups();
	for (int32 G = 0; G < Units.Num(); ++G)
	{
		ATwinUnit* Unit = Units[G];
		if (!Unit)
		{
			continue;
		}
		const Twin::FGroup& Group = Groups[static_cast<size_t>(G)];
		const Twin::FMat4& Root = Frame.Roots[static_cast<size_t>(G)];
		ETeleportType Teleport = ETeleportType::None;
		if (!SameMatrix(Root, Roots[G]))
		{
			const double DX = Root.M[0][3] - Roots[G].M[0][3];
			const double DY = Root.M[1][3] - Roots[G].M[1][3];
			const double DZ = Root.M[2][3] - Roots[G].M[2][3];
			if (DX * DX + DY * DY + DZ * DZ > JumpDistance * JumpDistance)
			{
				Teleport = ETeleportType::TeleportPhysics;
			}
			Unit->SetActorTransform(TwinData::ToTransform(Root), false, nullptr, Teleport);
			Roots[G] = Root;
		}
		const Twin::FMat4 Inverse = Twin::RigidInverse(Root);
		for (int32 S = Group.FirstSlot; S < Group.FirstSlot + Group.NumSlots; ++S)
		{
			FSlotView& View = Views[S];
			UStaticMeshComponent* Component = View.Component.Get();
			if (!Component)
			{
				continue;
			}
			const Twin::FSlotState& State = Frame.Slots[static_cast<size_t>(S)];
			if (State.bVisible != View.bVisible)
			{
				View.bVisible = State.bVisible;
				Component->SetVisibility(State.bVisible);
				Component->SetCollisionEnabled(State.bVisible ? ECollisionEnabled::QueryAndPhysics : ECollisionEnabled::NoCollision);
			}
			if (!State.bVisible)
			{
				continue;
			}
			const Twin::FMat4 Local = Inverse * State.World;
			if (!View.bPlaced || State.ScaleZ != View.ScaleZ || !SameMatrix(Local, View.Local))
			{
				Component->SetRelativeTransform(TwinData::ToTransform(Local, State.ScaleZ), false, nullptr, Teleport);
				View.Local = Local;
				View.ScaleZ = State.ScaleZ;
				View.bPlaced = true;
			}
		}
	}
}

void ATwinFactory::SetSimTime(double Seconds)
{
	SimTime = Seconds;
	if (Evacuation.IsActive())
	{
		EndEvacuation();
	}
}

void ATwinFactory::StartEvacuation()
{
	if (!bReady || Evacuation.IsActive())
	{
		return;
	}
	Scene.Evaluate(SimTime, Frame, true);
	Evacuation.Plan(Scene, Frame, SimTime);
	EvacuationTime = 0.0;
	UE_LOG(LogTitanic, Log, TEXT("대피 시작: 시각 %.1f s, 길 없는 작업자 %d명, 전원 도착 예상 %.1f s"),
		SimTime, Evacuation.NumStranded(), Evacuation.LastArrival());
}

void ATwinFactory::EndEvacuation()
{
	Evacuation.Clear();
	EvacuationTime = 0.0;
}
