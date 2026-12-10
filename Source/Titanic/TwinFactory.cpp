#include "TwinFactory.h"

#include "Camera/PlayerCameraManager.h"
#include "Components/SceneComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/Engine.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "PhysicsEngine/BodySetup.h"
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

// 두 자세가 어긋난 정도 (m). 회전 차이는 묶음 크기만큼 떨어진 점이 움직이는 거리로 친다.
double PoseError(const Twin::FMat4& A, const Twin::FMat4& B)
{
	const double Arm = 2.5;
	double Turn = 0.0, Shift = 0.0;
	for (int32 I = 0; I < 3; ++I)
	{
		for (int32 J = 0; J < 3; ++J)
		{
			Turn = FMath::Max(Turn, FMath::Abs(A.M[I][J] - B.M[I][J]));
		}
		Shift += FMath::Square(A.M[I][3] - B.M[I][3]);
	}
	return FMath::Sqrt(Shift) + Turn * Arm;
}

// 카메라에서 1 m 떨어질 때마다 허용하는 위치 오차 (m). 화면에서 1/3 픽셀쯤이다.
// 이보다 덜 움직인 묶음은 그 프레임에 옮기지 않는다. 컴포넌트를 옮기는 비용이 프레임의 대부분이라서다.
const double SkipPerMeter = 0.0004;
const double SkipMax = 0.01;

// GV90 의 유광 외장색 13종. 색 이름은 제네시스 발표를 따르고, 색 값은 이름과 사진을 보고 맞춘 것이다.
// 라인에 들어오는 순서대로 돌아가며 쓴다. 옆 차와 대비되도록 밝은 색과 어두운 색을 번갈아 둔다.
const TCHAR* const CarColors[] = {
	TEXT("C9BDA6"),                                        // 세이셸 베이지
	TEXT("17233B"),                                        // 소노란 네이비
	TEXT("EEEDE8"),                                        // 우유니 화이트
	TEXT("1F3A30"),                                        // 바에나 그린
	TEXT("B8BCC0"),                                        // 세빌 실버
	TEXT("4A1820"),                                        // 벨라 버건디
	TEXT("6F7478"),                                        // 타우포 그레이
	TEXT("1D3F7A"),                                        // 카프리 블루
	TEXT("B08A84"),                                        // 자이푸르 로즈
	TEXT("0D0E10"),                                        // 비크 블랙
	TEXT("3D5A78"),                                        // 코모 블루
	TEXT("55585B"),                                        // 마칼루 그레이
	TEXT("2F4A3C"),                                        // 카디프 그린
};

FVector4 CarColor(int32 Car)
{
	const FLinearColor Color(FColor::FromHex(CarColors[Car % UE_ARRAY_COUNT(CarColors)]));
	return FVector4(Color.R, Color.G, Color.B, 1.0);
}

// 충돌체 꼭짓점을 월드로 옮긴 상자 (cm)
FBox CollisionBox(const UStaticMeshComponent* Component)
{
	FBox Box(ForceInit);
	const UStaticMesh* Mesh = Component->GetStaticMesh();
	const UBodySetup* Body = Mesh ? Mesh->GetBodySetup() : nullptr;
	if (Body)
	{
		const FTransform& Transform = Component->GetComponentTransform();
		for (const FKConvexElem& Elem : Body->AggGeom.ConvexElems)
		{
			for (const FVector& Point : Elem.VertexData)
			{
				Box += Transform.TransformPosition(Point);
			}
		}
	}
	return Box;
}

// 배치 데이터로 계산한 같은 상자
FBox ExpectedBox(const std::vector<Twin::FHull>& Hulls, const Twin::FSlotState& State)
{
	FBox Box(ForceInit);
	const Twin::FMat4& W = State.World;
	for (const Twin::FHull& Hull : Hulls)
	{
		for (const Twin::FVec3& P : Hull.Points)
		{
			const double Z = P.Z * State.ScaleZ;
			Box += TwinData::ToPoint(
				W.M[0][0] * P.X + W.M[0][1] * P.Y + W.M[0][2] * Z + W.M[0][3],
				W.M[1][0] * P.X + W.M[1][1] * P.Y + W.M[1][2] * Z + W.M[1][3],
				W.M[2][0] * P.X + W.M[2][1] * P.Y + W.M[2][2] * Z + W.M[2][3]);
		}
	}
	return Box;
}

const double VerifyTolerance = 0.2;                        // cm

bool SameBox(const FBox& A, const FBox& B)
{
	return A.IsValid && B.IsValid && A.Min.Equals(B.Min, VerifyTolerance) && A.Max.Equals(B.Max, VerifyTolerance);
}

// 껍질마다 그 중심을 지나는 수직선을 쏴서 실제 물리 충돌체에 맞는지 본다. 안 맞은 껍질 수를 돌려준다.
int32 MissedHulls(UStaticMeshComponent* Component, const std::vector<Twin::FHull>& Hulls, const Twin::FSlotState& State, int32& Traced)
{
	int32 Missed = 0;
	const Twin::FMat4& W = State.World;
	for (const Twin::FHull& Hull : Hulls)
	{
		if (Hull.Points.empty())
		{
			continue;
		}
		FBox Box(ForceInit);
		FVector Center = FVector::ZeroVector;
		for (const Twin::FVec3& P : Hull.Points)
		{
			const double Z = P.Z * State.ScaleZ;
			const FVector Point = TwinData::ToPoint(
				W.M[0][0] * P.X + W.M[0][1] * P.Y + W.M[0][2] * Z + W.M[0][3],
				W.M[1][0] * P.X + W.M[1][1] * P.Y + W.M[1][2] * Z + W.M[1][3],
				W.M[2][0] * P.X + W.M[2][1] * P.Y + W.M[2][2] * Z + W.M[2][3]);
			Box += Point;
			Center += Point;
		}
		Center /= static_cast<double>(Hull.Points.size());
		FHitResult Hit;
		++Traced;
		const FVector Start(Center.X, Center.Y, Box.Max.Z + 10.0), End(Center.X, Center.Y, Box.Min.Z - 10.0);
		if (!Component->LineTraceComponent(Hit, Start, End, FCollisionQueryParams()))
		{
			++Missed;
		}
	}
	return Missed;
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

	Cars.Reset();
	TMap<FString, int32> CarParts;                         // 차량을 이루는 메시 이름과 차량 묶음 안에서의 순번
	for (int32 G = 0; G < Units.Num(); ++G)
	{
		const Twin::FGroup& Group = Groups[static_cast<size_t>(G)];
		if (Group.Kind != Twin::EGroupKind::Vehicle)
		{
			continue;
		}
		if (Cars.IsEmpty())
		{
			for (int32 K = 0; K < Group.NumSlots; ++K)
			{
				const FString MeshName = UTF8_TO_TCHAR(Scene.MeshName(Slots[static_cast<size_t>(Group.FirstSlot + K)]).c_str());
				if (!CarParts.Contains(MeshName))
				{
					CarParts.Add(MeshName, K);
				}
			}
		}
		Cars.Add(G);
	}

	for (int32 G = 0; G < Units.Num(); ++G)
	{
		const Twin::FGroup& Group = Groups[static_cast<size_t>(G)];
		if (Group.bStatic)
		{
			continue;
		}
		const int32 Car = Cars.IndexOfByKey(G);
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
			const FString MeshName = UTF8_TO_TCHAR(Scene.MeshName(Slot).c_str());
			UStaticMeshComponent* Part = Unit->AddPart(UTF8_TO_TCHAR(Slot.Label.c_str()), FindMesh(MeshName));
			Views[S].Component = Part;
			if (Car != INDEX_NONE)
			{
				Part->SetCustomPrimitiveDataVector4(0, CarColor(Car));
			}
			else if (const int32* Same = CarParts.Find(MeshName))
			{
				Views[S].CarPart = *Same;
			}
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
	const double T0 = FPlatformTime::Seconds();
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
	const double T1 = FPlatformTime::Seconds();
	Apply(false);
	EvaluateMs = (T1 - T0) * 1000.0;
	ApplyMs = (FPlatformTime::Seconds() - T1) * 1000.0;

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

void ATwinFactory::Apply(bool bExact)
{
	const std::vector<Twin::FGroup>& Groups = Scene.Groups();
	FVector Eye = FVector::ZeroVector;
	if (!bExact)
	{
		const APlayerController* Player = GetWorld() ? GetWorld()->GetFirstPlayerController() : nullptr;
		if (Player && Player->PlayerCameraManager)
		{
			Eye = Player->PlayerCameraManager->GetCameraLocation();
		}
		else
		{
			bExact = true;
		}
	}
	for (int32 G = 0; G < Units.Num(); ++G)
	{
		ATwinUnit* Unit = Units[G];
		if (!Unit)
		{
			continue;
		}
		const Twin::FGroup& Group = Groups[static_cast<size_t>(G)];
		const Twin::FMat4& Root = Frame.Roots[static_cast<size_t>(G)];
		// 루트와 파트를 한 번에 옮긴다. 묶지 않으면 루트가 움직일 때 한 번, 파트를 놓을 때 또 한 번 갱신된다.
		FScopedMovementUpdate Batch(Unit->GetRootComponent());
		ETeleportType Teleport = ETeleportType::None;
		const double Slack = bExact ? 0.0
			: FMath::Min(SkipMax, FVector::Dist(Eye, Unit->GetActorLocation()) * 0.01 * SkipPerMeter);
		if (Slack > 0.0 ? PoseError(Root, Roots[G]) > Slack : !SameMatrix(Root, Roots[G]))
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
		const Twin::FMat4 Inverse = Twin::RigidInverse(Roots[G]);   // 액터가 실제로 놓인 자세 기준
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
				View.bPainted = false;
			}
			if (!State.bVisible)
			{
				continue;
			}
			if (View.CarPart != INDEX_NONE && !View.bPainted)
			{
				PaintLikeCar(S);
				View.bPainted = true;
			}
			const Twin::FMat4 Local = Inverse * State.World;
			if (!View.bPlaced || State.ScaleZ != View.ScaleZ
				|| (Slack > 0.0 ? PoseError(Local, View.Local) > Slack : !SameMatrix(Local, View.Local)))
			{
				Component->SetRelativeTransform(TwinData::ToTransform(Local, State.ScaleZ), false, nullptr, Teleport);
				View.Local = Local;
				View.ScaleZ = State.ScaleZ;
				View.bPlaced = true;
			}
		}
	}
}

void ATwinFactory::PaintLikeCar(int32 Slot)
{
	// 로봇이나 캐리어가 든 도어, 범퍼 같은 부품은 그것을 받을 차의 색이어야 한다.
	// 그 부품이 아직 안 달린 차량 중 가장 가까운 차가 받을 차다. 보이기 시작할 때 한 번 정한다.
	const std::vector<Twin::FGroup>& Groups = Scene.Groups();
	const Twin::FMat4& World = Frame.Slots[static_cast<size_t>(Slot)].World;
	int32 Best = INDEX_NONE;
	double BestScore = TNumericLimits<double>::Max();
	for (int32 Car = 0; Car < Cars.Num(); ++Car)
	{
		const int32 G = Cars[Car];
		const Twin::FMat4& Root = Frame.Roots[static_cast<size_t>(G)];
		double Score = FMath::Square(Root.M[0][3] - World.M[0][3]) + FMath::Square(Root.M[1][3] - World.M[1][3])
			+ FMath::Square(Root.M[2][3] - World.M[2][3]);
		const int32 Same = Groups[static_cast<size_t>(G)].FirstSlot + Views[Slot].CarPart;
		if (Frame.Slots[static_cast<size_t>(Same)].bVisible)
		{
			Score += 1e9;                                   // 이미 달린 차는 다른 후보가 없을 때만
		}
		if (Score < BestScore)
		{
			BestScore = Score;
			Best = Car;
		}
	}
	UStaticMeshComponent* Component = Views[Slot].Component.Get();
	if (Component && Best != INDEX_NONE)
	{
		Component->SetCustomPrimitiveDataVector4(0, CarColor(Best));
	}
}

void ATwinFactory::SetSimTime(double Seconds)
{
	SimTime = Seconds;
	for (FSlotView& View : Views)
	{
		View.bPainted = false;                              // 시각을 건너뛰면 받을 차가 달라진다
	}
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

int32 ATwinFactory::VerifyFrame(double Time, bool bStatics, int32& Checked, int32& Traced)
{
	const std::vector<Twin::FGroup>& Groups = Scene.Groups();
	const std::vector<Twin::FSlot>& Slots = Scene.Slots();
	int32 Bad = 0;
	const auto Report = [&Bad, Time](const FString& What)
	{
		if (++Bad <= 30)
		{
			UE_LOG(LogTitanic, Warning, TEXT("검증 t=%.1f: %s"), Time, *What);
		}
	};

	for (int32 G = 0; G < Units.Num(); ++G)
	{
		const Twin::FGroup& Group = Groups[static_cast<size_t>(G)];
		if (Group.bStatic)
		{
			continue;
		}
		const FString GroupName = UTF8_TO_TCHAR(Group.Name.c_str());
		for (int32 S = Group.FirstSlot; S < Group.FirstSlot + Group.NumSlots; ++S)
		{
			UStaticMeshComponent* Component = Views[S].Component.Get();
			const Twin::FSlotState& State = Frame.Slots[static_cast<size_t>(S)];
			const FString Label = GroupName + TEXT(" / ") + UTF8_TO_TCHAR(Slots[static_cast<size_t>(S)].Label.c_str());
			++Checked;
			if (!Component || !Component->GetStaticMesh())
			{
				Report(Label + TEXT(": 컴포넌트나 메시가 없음"));
				continue;
			}
			const bool bCollides = Component->GetCollisionEnabled() != ECollisionEnabled::NoCollision;
			if (Component->IsVisible() != State.bVisible || bCollides != State.bVisible)
			{
				Report(Label + TEXT(": 보임/충돌 상태가 데이터와 다름"));
			}
			else if (State.bVisible && !SameBox(CollisionBox(Component), ExpectedBox(Scene.Hulls(Slots[static_cast<size_t>(S)]), State)))
			{
				Report(Label + TEXT(": 충돌체 위치가 데이터와 다름"));
			}
			else if (bStatics && State.bVisible && MissedHulls(Component, Scene.Hulls(Slots[static_cast<size_t>(S)]), State, Traced) > 0)
			{
				Report(Label + TEXT(": 트레이스에 안 잡히는 충돌체가 있음"));
			}
		}
	}
	if (!bStatics)
	{
		return Bad;
	}

	// 고정물은 레벨에 놓인 스태틱 메시 액터와 짝을 맞춘다
	TMultiMap<FName, UStaticMeshComponent*> Placed;
	for (TActorIterator<AStaticMeshActor> It(GetWorld()); It; ++It)
	{
		UStaticMeshComponent* Component = It->GetStaticMeshComponent();
		if (Component && Component->GetStaticMesh())
		{
			Placed.Add(Component->GetStaticMesh()->GetFName(), Component);
		}
	}
	TArray<UStaticMeshComponent*> Candidates;
	for (size_t G = 0; G < Groups.size(); ++G)
	{
		const Twin::FGroup& Group = Groups[G];
		if (!Group.bStatic)
		{
			continue;
		}
		for (int32 S = Group.FirstSlot; S < Group.FirstSlot + Group.NumSlots; ++S)
		{
			const Twin::FSlot& Slot = Slots[static_cast<size_t>(S)];
			const FName MeshName(*(TEXT("SM_") + FString(UTF8_TO_TCHAR(Scene.MeshName(Slot).c_str()))));
			const FBox Expected = ExpectedBox(Scene.Hulls(Slot), Frame.Slots[static_cast<size_t>(S)]);
			Candidates.Reset();
			Placed.MultiFind(MeshName, Candidates);
			UStaticMeshComponent* Match = nullptr;
			for (UStaticMeshComponent* Candidate : Candidates)
			{
				if (SameBox(CollisionBox(Candidate), Expected))
				{
					Match = Candidate;
					break;
				}
			}
			++Checked;
			if (Match)
			{
				Placed.RemoveSingle(MeshName, Match);
				if (MissedHulls(Match, Scene.Hulls(Slot), Frame.Slots[static_cast<size_t>(S)], Traced) > 0)
				{
					Report(FString(UTF8_TO_TCHAR(Group.Name.c_str())) + TEXT(": 트레이스에 안 잡히는 충돌체가 있음"));
				}
			}
			else
			{
				Report(FString(UTF8_TO_TCHAR(Group.Name.c_str())) + TEXT(": 레벨에 없거나 위치가 다름 (Titanic.Build level 을 다시 실행)"));
			}
		}
	}
	return Bad;
}

int32 ATwinFactory::Verify()
{
	if (!bReady)
	{
		UE_LOG(LogTitanic, Error, TEXT("검증: 공장 데이터가 준비되지 않았습니다 (플레이 중에 실행하세요)"));
		return -1;
	}
	const double Saved = SimTime;
	const bool bWasEvacuating = Evacuation.IsActive();
	Evacuation.Clear();

	int32 Bad = 0, Checked = 0, Traced = 0;
	const double Takt = Scene.Takt();
	const double Times[] = {0.0, Takt * 0.13, Takt * 0.37, Takt * 0.5, Takt * 0.71, Takt * 0.93, Takt * 7.25, Saved};
	bool bStatics = true;
	for (const double Time : Times)
	{
		SimTime = Time;
		Scene.Evaluate(SimTime, Frame, false);
		Apply();
		Bad += VerifyFrame(Time, bStatics, Checked, Traced);
		bStatics = false;
	}

	SimTime = Saved;
	Scene.Evaluate(SimTime, Frame, false);
	for (FSlotView& View : Views)
	{
		View.bPainted = false;
	}
	Apply();
	if (bWasEvacuating)
	{
		StartEvacuation();
	}
	UE_LOG(LogTitanic, Display, TEXT("검증 완료: 위치 %d건, 충돌체 트레이스 %d건 확인, 어긋남 %d건"), Checked, Traced, Bad);
	if (GEngine)
	{
		GEngine->AddOnScreenDebugMessage(INDEX_NONE, 8.0f, Bad == 0 ? FColor::Green : FColor::Red,
			FString::Printf(TEXT("검증: %d건 확인, 어긋남 %d건"), Checked, Bad));
	}
	return Bad;
}
