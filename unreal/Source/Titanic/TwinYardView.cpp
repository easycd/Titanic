#include "TwinYardView.h"

#include "Components/HierarchicalInstancedStaticMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "ProceduralMeshComponent.h"
#include "Titanic.h"
#include "TwinData.h"
#include "TwinUnit.h"

#include <algorithm>

namespace
{
// 세운 차를 이 크기의 구역마다 따로 묶는다. 차 한 대가 드나들면 그 묶음의 그림자가 모두 다시 그려져서, 묶음이 야적장 전체에 퍼져 있으면 빨리 감기에서 느리다.
TAutoConsoleVariable<float> CVarParkedCell(TEXT("Titanic.ParkedCell"), 200.0f, TEXT("세운 차를 묶는 구역의 한 변 (m). 0 이면 나누지 않는다. 새로 세우는 차부터 바뀐다"));

TAutoConsoleVariable<float> CVarParkedDetail(TEXT("Titanic.ParkedDetail"), 0.5f, TEXT("세운 차를 자세히 그리는 거리의 배율. 작을수록 가까이서부터 단순한 모양을 쓴다. 새로 만드는 묶음부터 바뀐다"));

bool Same(const Twin::FMat4& A, const Twin::FMat4& B)
{
	for (int32 I = 0; I < 3; ++I)
	{
		for (int32 J = 0; J < 4; ++J)
		{
			if (FMath::Abs(A.M[I][J] - B.M[I][J]) > 1e-6)
			{
				return false;
			}
		}
	}
	return true;
}

// 그 자리에 놓인 인스턴스를 뺀다. 번호는 뺄 때마다 바뀌므로 자리로 찾는다 (묶음 하나에 많아야 백여 대)
void RemoveAt(UHierarchicalInstancedStaticMeshComponent& Component, const TArray<FVector>& Gone)
{
	TArray<int32> Found;
	for (int32 I = Component.GetInstanceCount() - 1; I >= 0; --I)
	{
		FTransform At;
		if (Component.GetInstanceTransform(I, At, true) && Gone.ContainsByPredicate([&At](const FVector& P) { return P.Equals(At.GetLocation(), 1.0); }))
		{
			Found.Add(I);
		}
	}
	if (Found.Num() != Gone.Num())
	{
		UE_LOG(LogTitanic, Warning, TEXT("야적장: 뺄 차 %d대 가운데 %d대만 찾았습니다"), Gone.Num(), Found.Num());
	}
	Component.RemoveInstances(Found, true);
}
}

FTwinYardView::FBody FTwinYardView::Spawn(const FString& Id, int32 Asset, const Twin::FScene& Scene)
{
	FBody Body;
	UWorld* W = World.Get();
	if (!W || Asset < 0)
	{
		return Body;
	}
	FActorSpawnParameters Params;
	Params.Owner = Owner.Get();
	Params.ObjectFlags |= RF_Transient;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	ATwinUnit* Unit = W->SpawnActor<ATwinUnit>(ATwinUnit::StaticClass(), FTransform::Identity, Params);
	if (!Unit)
	{
		return Body;
	}
	const Twin::FAssetDef& Def = Scene.Assets()[static_cast<size_t>(Asset)];
	Unit->UnitId = Id;
	Unit->Kind = Asset == WorkerAsset ? ETwinUnitKind::Worker : (Asset == CarAsset ? ETwinUnitKind::Vehicle : ETwinUnitKind::Carrier);
#if WITH_EDITOR
	Unit->SetActorLabel(Id, false);
	Unit->SetFolderPath(TEXT("Twin/Yard"));
#endif
	for (const Twin::FPartDef& Part : Def.Parts)
	{
		Body.Parts.Add(Unit->AddPart(UTF8_TO_TCHAR(Part.Name.c_str()), MeshOf(UTF8_TO_TCHAR(Part.Mesh.c_str()))));
	}
	Body.Local.Init(Twin::FMat4::Identity(), Body.Parts.Num());
	Body.Unit = Unit;
	return Body;
}

bool FTwinYardView::Init(UWorld* InWorld, AActor* InOwner, const Twin::FScene& Scene, const Twin::FYardFlow& Flow, const Twin::JValue& Models,
	TFunctionRef<UStaticMesh*(const FString&)> FindMesh)
{
	World = InWorld;
	Owner = InOwner;
	MeshOf = [FindMesh](const FString& Name) { return FindMesh(Name); };
	CarAsset = Scene.AssetIndex("gv90_yard");
	RobotAsset = Scene.AssetIndex("parking_robot");
	ShuttleAsset = Scene.AssetIndex("shuttle");
	WorkerAsset = Scene.WorkerAssetIndex();
	if (CarAsset < 0 || RobotAsset < 0 || ShuttleAsset < 0 || WorkerAsset < 0)
	{
		UE_LOG(LogTitanic, Warning, TEXT("야적장 물류에 쓰는 모델(gv90_yard, parking_robot, shuttle, worker) 가운데 없는 것이 있습니다."));
		MeshOf = nullptr;
		return false;
	}
	for (int32 I = 0; I < Flow.NumPairs() * 2; ++I)
	{
		Robots.Add(Spawn(FString::Printf(TEXT("yard_robot:%02d%s"), I / 2 + 1, I % 2 == 0 ? TEXT("F") : TEXT("R")), RobotAsset, Scene));
		Robots.Last().HalfSize = FVector(57.0, 60.0, 7.0);
	}
	for (int32 I = 0; I < Flow.NumShuttles(); ++I)
	{
		Shuttles.Add(Spawn(FString::Printf(TEXT("shuttle:%d"), I + 1), ShuttleAsset, Scene));
		Shuttles.Last().HalfSize = FVector(236.0, 94.0, 100.0);
	}
	for (int32 I = 0; I < Flow.NumDrivers(); ++I)
	{
		Drivers.Add(Spawn(FString::Printf(TEXT("driver:%02d"), I + 1), WorkerAsset, Scene));
		Drivers.Last().HalfSize = FVector(25.0, 25.0, 90.0);
	}
	// 칸에 선 차를 담는 액터
	FActorSpawnParameters Params;
	Params.Owner = InOwner;
	Params.ObjectFlags |= RF_Transient;
	if (ATwinUnit* Holder = InWorld->SpawnActor<ATwinUnit>(ATwinUnit::StaticClass(), FTransform::Identity, Params))
	{
		Holder->UnitId = TEXT("yard_parked");
		Holder->Kind = ETwinUnitKind::Vehicle;
#if WITH_EDITOR
		Holder->SetActorLabel(Holder->UnitId, false);
		Holder->SetFolderPath(TEXT("Twin/Yard"));
#endif
		ParkedActor = Holder;
	}
	MeshOf = nullptr;                                      // 받은 함수는 이 호출 동안만 쓸 수 있다
	// 차는 필요할 때 늘린다. 메시는 미리 찾아 둔다.
	CarMesh = FindMesh(UTF8_TO_TCHAR(Scene.Assets()[static_cast<size_t>(CarAsset)].Parts[0].Mesh.c_str()));
	if (!CarMesh.IsValid())
	{
		return false;
	}
	// 차종별 모델. 0 번은 GV90 이고, 모델이 없는 차종은 0 번으로 그린다
	Kinds.Reset();
	KindByModel.Reset();
	FCarKind Base;
	Base.Model = TEXT("GV90");
	Base.Mesh = CarMesh;
	Base.HalfSize = FVector(264.5, 102.0, 90.0);
	Base.AxleHalf = Flow.Axle();
	Kinds.Add(Base);
	KindByModel.Add(Base.Model, 0);
	for (const Twin::JValue& J : Models["models"].Arr)
	{
		const FString Model = UTF8_TO_TCHAR(J["model"].AsStr().c_str());
		const int32 Asset = Scene.AssetIndex(J["asset"].AsStr());
		if (Model.IsEmpty() || Asset == CarAsset)
		{
			continue;
		}
		UStaticMesh* Mesh = Asset >= 0 ? FindMesh(UTF8_TO_TCHAR(Scene.Assets()[static_cast<size_t>(Asset)].Parts[0].Mesh.c_str())) : nullptr;
		if (!Mesh)
		{
			UE_LOG(LogTitanic, Warning, TEXT("%s 의 모델(%s)이 없어 GV90 모양으로 그립니다."), *Model, UTF8_TO_TCHAR(J["asset"].AsStr().c_str()));
			continue;
		}
		FCarKind Kind;
		Kind.Model = Model;
		Kind.Mesh = Mesh;
		Kind.HalfSize = FVector(J["size"][static_cast<size_t>(0)].AsNum(5.0) * 50.0, J["size"][static_cast<size_t>(1)].AsNum(2.0) * 50.0,
			J["size"][static_cast<size_t>(2)].AsNum(1.8) * 50.0);
		Kind.AxleHalf = J["wheelbase"].AsNum(Flow.Axle() * 2.0) / 2.0;
		KindByModel.Add(Model, Kinds.Add(Kind));
	}
	// 갈 칸의 표시: 반투명한 빨간 차, 초록 차와 유도선
	UMaterialInterface* Glass = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_TwinGlass.M_TwinGlass"));
	AActor* Holder = Glass ? InWorld->SpawnActor<AActor>(AActor::StaticClass(), FTransform::Identity, Params) : nullptr;
	if (!Holder)
	{
		UE_LOG(LogTitanic, Warning, TEXT("반투명 재질(M_TwinGlass)이 없어 주차 칸 표시를 그리지 않습니다."));
		return true;
	}
#if WITH_EDITOR
	Holder->SetActorLabel(TEXT("yard_marks"), false);
	Holder->SetFolderPath(TEXT("Twin/Yard"));
#endif
	USceneComponent* Root = NewObject<USceneComponent>(Holder, TEXT("Root"), RF_Transient);
	Holder->SetRootComponent(Root);
	Root->RegisterComponent();
	const FLinearColor MarkColor[2] = {FLinearColor(0.95f, 0.04f, 0.03f), FLinearColor(0.03f, 0.85f, 0.18f)};
	for (int32 I = 0; I < 2; ++I)
	{
		UMaterialInstanceDynamic* Material = UMaterialInstanceDynamic::Create(Glass, Holder);
		Material->SetVectorParameterValue(TEXT("BaseColor"), MarkColor[I]);
		Material->SetScalarParameterValue(TEXT("Emissive"), 1.2f);
		Material->SetScalarParameterValue(TEXT("Opacity"), 0.42f);
		MarkMaterial[I].Reset(Material);
		UHierarchicalInstancedStaticMeshComponent* Component = NewObject<UHierarchicalInstancedStaticMeshComponent>(Holder, NAME_None, RF_Transient);
		Component->SetStaticMesh(CarMesh.Get());
		Component->SetMobility(EComponentMobility::Movable);
		Component->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Component->SetCastShadow(false);
		for (int32 M = 0; M < Component->GetNumMaterials(); ++M)
		{
			Component->SetMaterial(M, Material);
		}
		Component->SetupAttachment(Root);
		Component->RegisterComponent();
		Holder->AddInstanceComponent(Component);
		Marks[I] = Component;
	}
	UProceduralMeshComponent* Line = NewObject<UProceduralMeshComponent>(Holder, TEXT("Guide"), RF_Transient);
	Line->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Line->SetCastShadow(false);
	Line->SetupAttachment(Root);
	Line->RegisterComponent();
	Holder->AddInstanceComponent(Line);
	Line->SetMaterial(0, MarkMaterial[1].Get());
	Guide = Line;
	MarkActor = Holder;
	return true;
}

void FTwinYardView::Destroy()
{
	const auto Kill = [](TArray<FBody>& List)
	{
		for (FBody& Body : List)
		{
			if (ATwinUnit* Unit = Body.Unit.Get())
			{
				Unit->Destroy();
			}
		}
		List.Reset();
	};
	Kill(Cars);
	Kill(Robots);
	Kill(Shuttles);
	Kill(Drivers);
	if (AActor* Holder = ParkedActor.Get())
	{
		Holder->Destroy();
	}
	if (AActor* Holder = MarkActor.Get())
	{
		Holder->Destroy();
	}
	for (int32 I = 0; I < 2; ++I)
	{
		MarkMaterial[I].Reset();
		MarkSlots[I].Reset();
	}
	bGuide = false;
	ParkedByColor.Reset();
	ParkedCars.Reset();
	ParkedStamp = -1;
}

void FTwinYardView::Place(FBody& Body, const Twin::FMat4& Root, const Twin::FMat4* Worlds, int32 Num, bool bVisible)
{
	ATwinUnit* Unit = Body.Unit.Get();
	if (!Unit)
	{
		return;
	}
	if (bVisible != Body.bVisible || !Body.bPlaced)
	{
		for (const TWeakObjectPtr<UStaticMeshComponent>& Part : Body.Parts)
		{
			if (UStaticMeshComponent* Component = Part.Get())
			{
				Component->SetVisibility(bVisible);
				Component->SetCollisionEnabled(bVisible ? ECollisionEnabled::QueryAndPhysics : ECollisionEnabled::NoCollision);
			}
		}
		Body.bVisible = bVisible;
	}
	if (!bVisible)
	{
		Body.bPlaced = true;
		return;
	}
	FScopedMovementUpdate Batch(Unit->GetRootComponent());
	if (!Body.bPlaced || !Same(Root, Body.Root))
	{
		const double DX = Root.M[0][3] - Body.Root.M[0][3], DY = Root.M[1][3] - Body.Root.M[1][3];
		const ETeleportType Teleport = !Body.bPlaced || DX * DX + DY * DY > 4.0 ? ETeleportType::TeleportPhysics : ETeleportType::None;
		Unit->SetActorTransform(TwinData::ToTransform(Root), false, nullptr, Teleport);
		Body.Root = Root;
		if (Body.bJumped)
		{
			for (const TWeakObjectPtr<UStaticMeshComponent>& Part : Body.Parts)
			{
				if (UStaticMeshComponent* Component = Part.Get())
				{
					Component->ResetSceneVelocity();
				}
			}
			Body.bJumped = false;
		}
	}
	const Twin::FMat4 Inverse = Twin::RigidInverse(Root);
	for (int32 I = 0; I < Body.Parts.Num(); ++I)
	{
		const Twin::FMat4 Local = Worlds && I < Num ? Inverse * Worlds[I] : Twin::FMat4::Identity();
		if (!Body.bPlaced || !Same(Local, Body.Local[I]))
		{
			if (UStaticMeshComponent* Component = Body.Parts[I].Get())
			{
				Component->SetRelativeTransform(TwinData::ToTransform(Local));
			}
			Body.Local[I] = Local;
		}
	}
	Body.bPlaced = true;
}

int32 FTwinYardView::KindOfModel(const FString& Model) const
{
	const int32* Found = KindByModel.Find(Model);
	return Found ? *Found : 0;
}

void FTwinYardView::Update(const Twin::FScene& Scene, const Twin::FYardFlow& Flow, const Twin::FYardFrame& Frame, double Clock, FColorOf ColorOf,
	FKindOf KindOf)
{
	UWorld* W = World.Get();
	if (!W || !CarMesh.IsValid())
	{
		return;
	}
	// 이송 중인 차. 같은 순번은 같은 액터를 계속 쓴다.
	TArray<bool> Used;
	Used.Init(false, Cars.Num());
	TArray<int32> Assigned;
	Assigned.Init(INDEX_NONE, static_cast<int32>(Frame.Cars.size()));
	for (int32 C = 0; C < Assigned.Num(); ++C)
	{
		for (int32 B = 0; B < Cars.Num(); ++B)
		{
			if (!Used[B] && Cars[B].Sequence == Frame.Cars[static_cast<size_t>(C)].Sequence)
			{
				Assigned[C] = B;
				Used[B] = true;
				break;
			}
		}
	}
	for (int32 C = 0; C < Assigned.Num(); ++C)
	{
		const Twin::FYardCarState& Car = Frame.Cars[static_cast<size_t>(C)];
		int32 B = Assigned[C];
		if (B == INDEX_NONE)
		{
			B = Used.Find(false);
			if (B == INDEX_NONE)
			{
				FBody Body;
				FActorSpawnParameters Params;
				Params.Owner = Owner.Get();
				Params.ObjectFlags |= RF_Transient;
				Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
				if (ATwinUnit* Unit = W->SpawnActor<ATwinUnit>(ATwinUnit::StaticClass(), FTransform::Identity, Params))
				{
					Unit->UnitId = FString::Printf(TEXT("yard_car:%02d"), Cars.Num() + 1);
					Unit->Kind = ETwinUnitKind::Vehicle;
#if WITH_EDITOR
					Unit->SetActorLabel(Unit->UnitId, false);
					Unit->SetFolderPath(TEXT("Twin/Yard"));
#endif
					Body.Parts.Add(Unit->AddPart(TEXT("body"), CarMesh.Get()));
					Body.Local.Init(Twin::FMat4::Identity(), 1);
					Body.Unit = Unit;
					Body.HalfSize = Kinds[0].HalfSize;
				}
				B = Cars.Add(Body);
				Used.Add(false);
			}
			Used[B] = true;
			Cars[B].Sequence = Car.Sequence;
			Cars[B].bJumped = true;
			if (UStaticMeshComponent* Component = Cars[B].Parts.Num() ? Cars[B].Parts[0].Get() : nullptr)
			{
				const int32 Kind = FMath::Clamp(KindOf(Car.Sequence), 0, Kinds.Num() - 1);
				if (Kind != Cars[B].Kind && Kinds[Kind].Mesh.IsValid())
				{
					Component->SetStaticMesh(Kinds[Kind].Mesh.Get());
					Cars[B].Kind = Kind;
					Cars[B].HalfSize = Kinds[Kind].HalfSize;
				}
				const FLinearColor Color = ColorOf(Car.Sequence);
				Component->SetCustomPrimitiveDataVector4(0, FVector4(Color.R, Color.G, Color.B, 1.0));
			}
		}
		// 비탈과 선미 램프에서는 앞이 들린다
		const Twin::FMat4 Root = Twin::Pose(Car.X, Car.Y, Car.Z, Car.Yaw);
		Place(Cars[B], Car.Pitch != 0.0 ? Root * Twin::Rotation(1, -Car.Pitch) : Root, nullptr, 0, Car.bVisible);
	}
	MovingCars = Assigned.Num();
	for (int32 B = 0; B < Cars.Num(); ++B)
	{
		if (!Used[B])
		{
			Cars[B].Sequence = MIN_int64;
			Place(Cars[B], Cars[B].Root, nullptr, 0, false);
		}
	}

	// 주차 로봇. 집게는 aux 채널 값만큼 옆으로 나온다.
	const Twin::FAssetDef& RobotDef = Scene.Assets()[static_cast<size_t>(RobotAsset)];
	std::vector<Twin::FVec3> Move(RobotDef.Parts.size());
	std::vector<Twin::FMat4> Worlds;
	for (int32 R = 0; R < Robots.Num() && R < static_cast<int32>(Frame.Robots.size()); ++R)
	{
		const Twin::FYardRobotState& State = Frame.Robots[static_cast<size_t>(R)];
		for (Twin::FVec3& V : Move)
		{
			V = Twin::FVec3();
		}
		for (const Twin::FChannel& Channel : RobotDef.Channels)
		{
			if (!Channel.bLift && Channel.Mode == Twin::FChannel::MoveY)
			{
				Move[static_cast<size_t>(Channel.Part)].Y = Channel.K * State.Arm + Channel.B;
			}
		}
		// 로봇은 GV90 의 축 자리에 맞춰 움직인다. 축 사이가 더 짧은 차를 들 때는 그 차의 바퀴 밑으로 당겨 그린다
		double X = State.X, Y = State.Y;
		for (const FBody& Car : Cars)
		{
			if (Car.Kind == 0 || !Car.bVisible || Car.Sequence == MIN_int64 || !State.bVisible)
			{
				continue;
			}
			const double CarYaw = FMath::Atan2(Car.Root.M[1][0], Car.Root.M[0][0]);
			const double C = FMath::Cos(CarYaw), S = FMath::Sin(CarYaw);
			const double DX = State.X - Car.Root.M[0][3], DY = State.Y - Car.Root.M[1][3];
			const double Along = DX * C + DY * S, Side = -DX * S + DY * C;
			const double Off = FMath::Abs(FMath::Abs(Along) - Kinds[0].AxleHalf);
			if (FMath::Abs(Side) < 0.15 && Off < 0.6)
			{
				const double Shift = (Kinds[Car.Kind].AxleHalf - Kinds[0].AxleHalf) * (1.0 - Off / 0.6) * (Along < 0.0 ? -1.0 : 1.0);
				X += C * Shift;
				Y += S * Shift;
				break;
			}
		}
		Twin::FMat4 Root = Twin::Pose(X, Y, State.Z, State.Yaw);
		if (State.Pitch != 0.0)
		{
			Root = Root * Twin::Rotation(1, -State.Pitch);
		}
		Twin::PartWorlds(RobotDef, Root, Move.data(), nullptr, Worlds);
		Place(Robots[R], Root, Worlds.data(), static_cast<int32>(Worlds.size()), State.bVisible);
	}

	for (int32 S = 0; S < Shuttles.Num() && S < static_cast<int32>(Frame.Shuttles.size()); ++S)
	{
		const Twin::FYardBody& State = Frame.Shuttles[static_cast<size_t>(S)];
		Place(Shuttles[S], Twin::Pose(State.X, State.Y, State.Z, State.Yaw), nullptr, 0, State.bVisible);
	}

	for (int32 D = 0; D < Drivers.Num() && D < static_cast<int32>(Frame.Drivers.size()); ++D)
	{
		const Twin::FYardDriverState& State = Frame.Drivers[static_cast<size_t>(D)];
		if (!State.bVisible)
		{
			Place(Drivers[D], Drivers[D].Root, nullptr, 0, false);
			continue;
		}
		Twin::FWorkerPose Pose;
		Pose.X = State.X;
		Pose.Y = State.Y;
		Pose.Yaw = State.Yaw;
		Pose.Pose = Scene.StandPose();
		Pose.bWalking = State.bWalking;
		Pose.Stride = State.Stride;
		Scene.WorkerParts(Pose, State.Z, Clock, 100 + D, Worlds);
		Place(Drivers[D], Twin::Pose(State.X, State.Y, State.Z, State.Yaw), Worlds.data(), static_cast<int32>(Worlds.size()), true);
	}

	// 한 프레임에 한 번만 바꾼다. 처음으로 되돌리면 같은 프레임에 두 번 불리는데, 수천 대를 두 번 빼고 넣으면 엔진이 거리장을 고치다
	// 위치가 NaN 인 행렬을 만나 오류(ensure)를 적느라 약 8초 멈춘다. 남은 것은 다음 프레임에 바꾼다
	if (Frame.ParkedStamp != ParkedStamp && ParkedFrame != GFrameCounter)
	{
		ParkedFrame = GFrameCounter;
		ParkedStamp = Frame.ParkedStamp;
		RebuildParked(Flow, Clock, ColorOf, KindOf);
	}
	UpdateMarks(Flow, Frame);
}

void FTwinYardView::UpdateMarks(const Twin::FYardFlow& Flow, const Twin::FYardFrame& Frame)
{
	if (!MarkActor.IsValid())
	{
		return;
	}
	const std::vector<Twin::FYardSlot>& Slots = Flow.Slots();
	TArray<int32> Wanted[2];
	for (const Twin::FYardTarget& Target : Frame.Targets)
	{
		if (Target.Slot >= 0 && Target.Slot < static_cast<int>(Slots.size()))
		{
			Wanted[Target.bCarried ? 1 : 0].Add(Target.Slot);
		}
	}
	for (int32 I = 0; I < 2; ++I)
	{
		UHierarchicalInstancedStaticMeshComponent* Component = Marks[I].Get();
		if (!Component)
		{
			continue;
		}
		for (TMap<int32, FVector>::TIterator It(MarkSlots[I]); It; ++It)
		{
			if (!Wanted[I].Contains(It.Key()))
			{
				RemoveAt(*Component, TArray<FVector>{It.Value()});
				It.RemoveCurrent();
			}
		}
		for (int32 Slot : Wanted[I])
		{
			if (!MarkSlots[I].Contains(Slot))
			{
				const Twin::FYardSlot& S = Slots[static_cast<size_t>(Slot)];
				const FTransform At = TwinData::ToTransform(Twin::Pose(S.X, S.Y, Flow.Height(S.X, S.Y), S.Yaw));
				Component->AddInstance(At, true);
				MarkSlots[I].Add(Slot, At.GetLocation());
			}
		}
	}

	// 유도선: 로봇이 든 차에서 갈 칸까지 남은 길을 바닥 위의 띠로 긋는다
	UProceduralMeshComponent* Line = Guide.Get();
	if (!Line)
	{
		return;
	}
	const double Half = 0.22, Lift = 0.07;
	TArray<FVector> Vertices;
	TArray<int32> Triangles;
	for (const Twin::FYardTarget& Target : Frame.Targets)
	{
		const std::vector<double>& P = Target.Path;
		for (size_t K = 0; Target.bCarried && K + 5 < P.size(); K += 3)
		{
			const double DX = P[K + 3] - P[K], DY = P[K + 4] - P[K + 1];
			const double Length = FMath::Sqrt(DX * DX + DY * DY);
			if (Length < 0.05)
			{
				continue;
			}
			const double NX = -DY / Length * Half, NY = DX / Length * Half;
			const int32 Base = Vertices.Num();
			Vertices.Add(TwinData::ToPoint(P[K] - NX, P[K + 1] - NY, P[K + 2] + Lift));
			Vertices.Add(TwinData::ToPoint(P[K] + NX, P[K + 1] + NY, P[K + 2] + Lift));
			Vertices.Add(TwinData::ToPoint(P[K + 3] + NX, P[K + 4] + NY, P[K + 5] + Lift));
			Vertices.Add(TwinData::ToPoint(P[K + 3] - NX, P[K + 4] - NY, P[K + 5] + Lift));
			Triangles.Append({Base, Base + 1, Base + 2, Base, Base + 2, Base + 3});
		}
	}
	if (Vertices.Num() > 0)
	{
		Line->CreateMeshSection(0, Vertices, Triangles, TArray<FVector>(), TArray<FVector2D>(), TArray<FColor>(), TArray<FProcMeshTangent>(), false);
		Line->SetMaterial(0, MarkMaterial[1].Get());
		bGuide = true;
	}
	else if (bGuide)
	{
		Line->ClearAllMeshSections();
		bGuide = false;
	}
}

void FTwinYardView::RebuildParked(const Twin::FYardFlow& Flow, double T, FColorOf ColorOf, FKindOf KindOf)
{
	AActor* Holder = ParkedActor.Get();
	if (!Holder)
	{
		return;
	}
	std::vector<Twin::FYardParked> List;
	Flow.Parked(T, List);
	++ParkedPass;
	TMap<uint64, TArray<FVector>> Gone;                     // 묶음 -> 뺄 자리
	TMap<uint64, TArray<TPair<int64, int32>>> Come;
	for (const Twin::FYardParked& P : List)
	{
		const TPair<int64, int32> Key(P.Sequence, P.Ship < 0 ? P.Slot : -1 - P.Ship);
		const FVector4 Spot(P.X, P.Y, P.Z, P.Yaw);
		FParkedCar* Car = ParkedCars.Find(Key);
		if (Car && !bRepaint && Car->Spot.Equals(Spot, 1e-4))
		{
			Car->Pass = ParkedPass;
			continue;
		}
		if (Car)
		{
			Gone.FindOrAdd(Car->Group).Add(TwinData::ToPoint(Car->Spot.X, Car->Spot.Y, Car->Spot.Z));
		}
		else
		{
			Car = &ParkedCars.Add(Key);
		}
		const uint64 Kind = static_cast<uint64>(FMath::Clamp(KindOf(P.Sequence), 0, Kinds.Num() - 1));
		const double Cell = CVarParkedCell.GetValueOnGameThread();
		const uint64 Area = Cell <= 0.0 ? 0 : (static_cast<uint64>(FMath::FloorToInt64(P.X / Cell) & 0xFFF) << 52) | (static_cast<uint64>(FMath::FloorToInt64(P.Y / Cell) & 0xFFF) << 40);
		Car->Group = Area | (Kind << 32) | ColorOf(P.Sequence).ToFColor(true).ToPackedRGBA();
		Car->Spot = Spot;
		Car->Pass = ParkedPass;
		Come.FindOrAdd(Car->Group).Add(Key);
	}
	bRepaint = false;
	for (TMap<TPair<int64, int32>, FParkedCar>::TIterator It(ParkedCars); It; ++It)
	{
		if (It.Value().Pass != ParkedPass)
		{
			const FVector4& Spot = It.Value().Spot;
			Gone.FindOrAdd(It.Value().Group).Add(TwinData::ToPoint(Spot.X, Spot.Y, Spot.Z));
			It.RemoveCurrent();
		}
	}
	for (const TPair<uint64, TArray<FVector>>& Pair : Gone)
	{
		if (UHierarchicalInstancedStaticMeshComponent* Component = ParkedByColor.FindRef(Pair.Key).Get())
		{
			RemoveAt(*Component, Pair.Value);
		}
	}
	for (const TPair<uint64, TArray<TPair<int64, int32>>>& Pair : Come)
	{
		UHierarchicalInstancedStaticMeshComponent* Component = ParkedByColor.FindRef(Pair.Key).Get();
		if (!Component)
		{
			Component = NewObject<UHierarchicalInstancedStaticMeshComponent>(Holder, NAME_None, RF_Transient);
			const FCarKind& Kind = Kinds[static_cast<int32>((Pair.Key >> 32) & 0xFF)];
			Component->SetStaticMesh(Kind.Mesh.IsValid() ? Kind.Mesh.Get() : CarMesh.Get());
			Component->SetMobility(EComponentMobility::Movable);
			Component->SetupAttachment(Holder->GetRootComponent());
			// 세운 차는 제자리에 있다. 한 번 그린 그림자를 두고 쓴다 (차를 넣고 빼면 그 자리만 다시 그린다)
			Component->ShadowCacheInvalidationBehavior = EShadowCacheInvalidationBehavior::Static;
			Component->InstanceLODDistanceScale = CVarParkedDetail.GetValueOnGameThread();
			Component->RegisterComponent();
			Holder->AddInstanceComponent(Component);
			const uint32 Packed = static_cast<uint32>(Pair.Key & 0xFFFFFFFFu);
			const FLinearColor Color = FLinearColor(FColor(Packed >> 24, (Packed >> 16) & 255, (Packed >> 8) & 255, 255));
			Component->SetCustomPrimitiveDataVector4(0, FVector4(Color.R, Color.G, Color.B, 1.0));
			ParkedByColor.Add(Pair.Key, Component);
		}
		TArray<FTransform> Spots;
		for (const TPair<int64, int32>& Key : Pair.Value)
		{
			const FVector4& Spot = ParkedCars[Key].Spot;
			Spots.Add(TwinData::ToTransform(Twin::Pose(Spot.X, Spot.Y, Spot.Z, Spot.W)));
		}
		Component->AddInstances(Spots, false, true, false);
	}
	ParkedCount = static_cast<int32>(std::count_if(List.begin(), List.end(), [](const Twin::FYardParked& P) { return P.Ship < 0; }));       // 배에 세운 차는 뺀다
}

void FTwinYardView::Bodies(TArray<const FBody*>& Out) const
{
	for (const TArray<FBody>* List : {&Cars, &Robots, &Shuttles, &Drivers})
	{
		for (const FBody& Body : *List)
		{
			if (Body.bVisible && Body.bPlaced && Body.Unit.IsValid())
			{
				Out.Add(&Body);
			}
		}
	}
}
