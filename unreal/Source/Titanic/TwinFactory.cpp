#include "TwinFactory.h"

#include "Algo/BinarySearch.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/SceneComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Dashboard/DashSettings.h"
#include "Engine/Engine.h"
#include "Engine/OverlapResult.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "PhysicsEngine/BodySetup.h"
#include "Titanic.h"
#include "TwinData.h"
#include "TwinDigitalView.h"
#include "TwinUnit.h"
#include "TwinYardView.h"

#include <unordered_map>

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

// 화면 밖이거나 멀리 있는 묶음은 여러 프레임에 한 번씩 나눠 옮긴다 (공장 묶음 약 500개, 부품 약 4천 개).
TAutoConsoleVariable<int32> CVarFarEvery(TEXT("Titanic.FarEvery"), 8, TEXT("화면 밖의 공장 묶음을 몇 프레임에 한 번 옮길지. 1 이면 늘 옮긴다"));
const double NearAlways = 3000.0;                          // 이 거리 안은 그림자와 반사에 보일 수 있어 늘 옮긴다 (cm)
const double FarAlways = 50000.0;                          // 이보다 멀면 화면 안이라도 나눠 옮긴다 (cm)
const double UnitRadius = 800.0;                           // 묶음 하나가 차지하는 반지름 (cm)

// GV90 의 유광 외장색 13종. 색 이름은 제네시스 발표를 따르고, 색 값은 이름과 사진을 보고 맞춘 것이다.
// 라인에 들어오는 순서대로 돌아가며 쓴다. 옆 차와 대비되도록 밝은 색과 어두운 색을 번갈아 둔다.
struct FCarColor
{
	const TCHAR* Hex;
	const TCHAR* Name;
};

const FCarColor CarColors[] = {
	{TEXT("C9BDA6"), TEXT("세이셸 베이지")},
	{TEXT("17233B"), TEXT("소노란 네이비")},
	{TEXT("EEEDE8"), TEXT("우유니 화이트")},
	{TEXT("1F3A30"), TEXT("바에나 그린")},
	{TEXT("B8BCC0"), TEXT("세빌 실버")},
	{TEXT("4A1820"), TEXT("벨라 버건디")},
	{TEXT("6F7478"), TEXT("타우포 그레이")},
	{TEXT("1D3F7A"), TEXT("카프리 블루")},
	{TEXT("B08A84"), TEXT("자이푸르 로즈")},
	{TEXT("0D0E10"), TEXT("비크 블랙")},
	{TEXT("3D5A78"), TEXT("코모 블루")},
	{TEXT("55585B"), TEXT("마칼루 그레이")},
	{TEXT("2F4A3C"), TEXT("카디프 그린")},
};

const double SaveEvery = 3600.0;                           // 상태를 저장하는 간격 (시뮬레이션 초)
const int32 MaxSaves = 24;                                 // 저장본 하나가 7~16 MB
// 나머지 공장에서 나온 차의 순번은 공장 번호에 이 값을 곱한 데서 센다 (EV 공장은 라인 순번 그대로)
const int64 SourceStride = 100000000;

// 따로 정해 주지 않은 차의 색. 라인의 차량 묶음 수로 나눈 나머지를 써서 한 묶음이 늘 같은 색 차례를 돈다.
int32 DefaultColor(int64 Sequence, int32 Count)
{
	const int64 Unit = Count > 0 ? ((Sequence % Count) + Count) % Count : 0;
	return static_cast<int32>(Unit % UE_ARRAY_COUNT(CarColors));
}

// 생산계획서의 색 칸. 색 이름이나 색 값(RRGGBB)으로 찾는다.
int32 FindColor(const FString& Text)
{
	const FString Key = Text.TrimStartAndEnd().Replace(TEXT("#"), TEXT(""));
	for (int32 I = 0; I < UE_ARRAY_COUNT(CarColors); ++I)
	{
		if (Key.Equals(CarColors[I].Name, ESearchCase::IgnoreCase) || Key.Equals(CarColors[I].Hex, ESearchCase::IgnoreCase))
		{
			return I;
		}
	}
	return INDEX_NONE;
}

bool IsHexColor(const FString& Text)
{
	const FString Key = Text.TrimStartAndEnd().Replace(TEXT("#"), TEXT(""));
	if (Key.Len() != 6)
	{
		return false;
	}
	for (const TCHAR C : Key)
	{
		if (!FChar::IsHexDigit(C))
		{
			return false;
		}
	}
	return true;
}

FVector4 ToPaint(const FLinearColor& Color)
{
	return FVector4(Color.R, Color.G, Color.B, 1.0);
}

const TCHAR* SimFolder = TEXT("sim");
const double LabelHeight = 2.25;                           // 차 원점에서 표시까지 (m)
const FVector PickHalf(270.0, 105.0, 90.0);                // 누를 때 차로 치는 상자의 반 크기 (cm). 원점은 바닥 가운데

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
const double WrapDistance = 20.0;                          // 60배속으로도 한 프레임에 못 가는 거리 (m)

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
	Scene.Evaluate(LineTime(), Frame);
	SpawnUnits();
	bReady = true;
	Apply();
	LoadSailingPlan();                                     // 차량 기록을 시작할 때 운항 계획대로 선적 일정을 짠다
	StartVehicleLog();
	Digital = MakeShared<FTwinDigitalView>();
	const Twin::JValue& SlotSize = Scene.Layout()["yard"]["slot"];
	if (!Digital->Init(GetWorld(), VehicleLog, Flow, SlotSize["width"].AsNum(), SlotSize["pitch"].AsNum(), FVector2D(Scene.SizeX(), Scene.SizeY())))
	{
		Digital.Reset();
	}
	if (GetDefault<UTwinDashboardSettings>()->bSimulation)
	{
		SetSimulation(true);
	}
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
	CarSeq.Reset();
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
			Part->SetCastShadow(false);                    // 지붕 밑이라 햇빛 그림자가 거의 안 보이는데, 움직이는 부품 수천 개를 매 프레임 다시 그린다
			Views[S].Component = Part;
			if (Car == INDEX_NONE)
			{
				if (const int32* Same = CarParts.Find(MeshName))
				{
					Views[S].CarPart = *Same;
				}
			}
		}
	}
	CarSeq.Init(MIN_int64, Cars.Num());
}

void ATwinFactory::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (!bReady)
	{
		return;
	}
	if (Digital.IsValid())
	{
		Digital->Tick(DeltaSeconds);                        // 일시정지 중에도 바뀐다
	}
	if (bHeld)
	{
		return;                                             // 되감는 중. 다 쌓은 뒤에 한 번만 그린다
	}
	const double Step = bPaused ? 0.0 : static_cast<double>(DeltaSeconds) * TimeScale;
	const double T0 = FPlatformTime::Seconds();
	SimTime += Step;
	Scene.Evaluate(LineTime(), Frame, false);
	UpdateVehicleLog();
	RefreshCarColors();
	UpdateYard();
	const double T1 = FPlatformTime::Seconds();
	Apply(false);
	EvaluateMs = (T1 - T0) * 1000.0;
	ApplyMs = (FPlatformTime::Seconds() - T1) * 1000.0;

	if (bShowStatus && GEngine)
	{
		const double Takt = GetTakt();
		const int32 Cycle = FMath::FloorToInt32(SimTime / Takt);
		FString Text = FString::Printf(TEXT("시각 %.1f s  (택트 %d, %.1f / %.0f s)  배속 x%.1f%s"),
			SimTime, Cycle, SimTime - Cycle * Takt, Takt, TimeScale, bPaused ? TEXT("  [일시정지]") : TEXT(""));
		Text += FString::Printf(TEXT("\n차량 기록 %d대  |  %s"), static_cast<int32>(VehicleLog.Vehicles().size()), *GetSimulationStatus());
		GEngine->AddOnScreenDebugMessage(static_cast<uint64>(GetUniqueID()), 0.0f, FColor::White, Text);
	}
}

void ATwinFactory::Apply(bool bExact)
{
	const std::vector<Twin::FGroup>& Groups = Scene.Groups();
	FVector Eye = FVector::ZeroVector, Look = FVector::ForwardVector;
	double Cone = 0.0;                                     // 화면 모서리까지 담는 원뿔의 반각
	const int32 Every = FMath::Max(CVarFarEvery.GetValueOnGameThread(), 1);
	++ApplyCount;
	if (!bExact)
	{
		const APlayerController* Player = GetWorld() ? GetWorld()->GetFirstPlayerController() : nullptr;
		if (Player && Player->PlayerCameraManager)
		{
			Eye = Player->PlayerCameraManager->GetCameraLocation();
			Look = Player->PlayerCameraManager->GetCameraRotation().Vector();
			Cone = FMath::DegreesToRadians(Player->PlayerCameraManager->GetFOVAngle() * 0.5 * 1.15 + 5.0);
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
		if (!bExact && Every > 1 && (ApplyCount + static_cast<uint32>(G)) % static_cast<uint32>(Every) != 0)
		{
			// 이번 프레임에 새로 화면에 들어온 것은 여기서 걸리지 않으므로 바로 제자리로 간다
			const FVector To = TwinData::ToPoint(Root.M[0][3], Root.M[1][3], Root.M[2][3]) - Eye;
			const double Away = To.Size();
			if (Away > NearAlways && (Away > FarAlways
				|| FMath::Acos(FMath::Clamp(FVector::DotProduct(To, Look) / Away, -1.0, 1.0)) > Cone + FMath::Asin(FMath::Min(UnitRadius / Away, 1.0))))
			{
				continue;
			}
		}
		// 루트와 파트를 한 번에 옮긴다. 묶지 않으면 루트가 움직일 때 한 번, 파트를 놓을 때 또 한 번 갱신된다.
		FScopedMovementUpdate Batch(Unit->GetRootComponent());
		ETeleportType Teleport = ETeleportType::None;
		bool bWrapped = false;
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
				bWrapped = DX * DX + DY * DY + DZ * DZ > WrapDistance * WrapDistance;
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
			if (bWrapped)
			{
				Component->ResetSceneVelocity();            // 라인 끝에서 처음으로 돌아간 차가 화면을 가로지르는 줄로 번지지 않게
			}
		}
	}
	if (bExact)
	{
		UTwinPart::SyncAll();
	}
	else
	{
		UTwinPart::SyncSome();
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
		Component->SetCustomPrimitiveDataVector4(0, ToPaint(ColorOf(CarSeq[Best])));
	}
}

void ATwinFactory::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (bReady && !VehicleLog.Vehicles().empty())
	{
		ExportVehicleLog(FString());
	}
	if (Digital.IsValid())
	{
		Digital->Destroy();
		Digital.Reset();
	}
	if (YardView.IsValid())
	{
		YardView->Destroy();
		YardView.Reset();
	}
	Super::EndPlay(EndPlayReason);
}

bool ATwinFactory::CarTimes(int64 Sequence, double& In, double& Off) const
{
	if (!Scene.VehicleTimes(Sequence, In, Off))
	{
		return false;
	}
	In /= Scene.Rate();
	Off /= Scene.Rate();
	return true;
}

const Twin::FVehicleRecord* ATwinFactory::RecordOf(int64 Sequence) const
{
	const int32 Index = VehicleIndex(Sequence);
	return Index >= 0 ? &VehicleLog.Vehicles()[static_cast<size_t>(Index)] : nullptr;
}

int32 ATwinFactory::VehicleIndex(int64 Sequence) const
{
	const int32* Found = VehicleOf.Find(Sequence);
	return Found ? *Found : INDEX_NONE;
}

double ATwinFactory::SourceTime(int32 Source, int64 Nth) const
{
	// 시뮬레이션 모드에서 계획서에 plan_off_s 가 있으면 그 시각에 나온다
	if (bSimMode && Flow.IsReady())
	{
		if (const Twin::FPlanRow* Row = Plan.Row(Flow.Source(Source).Id, Nth))
		{
			if (Row->OffS >= 0.0)
			{
				return Row->OffS;
			}
		}
	}
	// 공장마다 조금씩 엇갈려 나오게 한다. 시작 상태로 이미 나온 차는 세지 않는다
	const int64 First = SourceFirst.IsValidIndex(Source) ? SourceFirst[Source] : 0;
	return SourceStart + (0.37 * Source + static_cast<double>(Nth - First)) * Flow.Source(Source).Takt;
}

int32 ATwinFactory::KindOf(int64 Sequence) const
{
	if (!YardView.IsValid())
	{
		return 0;
	}
	if (const int32* Found = KindCache.Find(Sequence))
	{
		return *Found;
	}
	int32 Kind = 0;
	if (const Twin::FVehicleRecord* Record = RecordOf(Sequence))
	{
		Kind = YardView->KindOfModel(UTF8_TO_TCHAR(Record->Model.c_str()));
		KindCache.Add(Sequence, Kind);
	}
	else if (Flow.IsReady())
	{
		const int32 Source = Flow.SourceOf(Sequence);
		Kind = Source >= 0 && Source < Flow.NumSources() ? YardView->KindOfModel(UTF8_TO_TCHAR(Flow.Source(Source).Model.c_str())) : 0;
	}
	return Kind;
}

void ATwinFactory::LoadCarModels()
{
	ModelColors.Reset();
	CarModels = Twin::JValue();
	std::string Text, Error;
	FString ReadError;
	if (!TwinData::LoadText(TEXT("car_models.json"), Text, ReadError) || !Twin::ParseJson(Text, CarModels, Error))
	{
		UE_LOG(LogTitanic, Warning, TEXT("차종 자료(car_models.json)를 읽지 못했습니다. 모든 차를 GV90 으로 그립니다: %s%s"), *ReadError, UTF8_TO_TCHAR(Error.c_str()));
		return;
	}
	for (const Twin::JValue& J : CarModels["models"].Arr)
	{
		TArray<FModelColor> Colors;
		for (const Twin::JValue& JC : J["colors"].Arr)
		{
			Colors.Add({FString(UTF8_TO_TCHAR(JC["hex"].AsStr().c_str())).ToUpper(), UTF8_TO_TCHAR(JC["name"].AsStr().c_str())});
		}
		if (Colors.Num() > 0)
		{
			ModelColors.Add(UTF8_TO_TCHAR(J["model"].AsStr().c_str()), MoveTemp(Colors));
		}
	}
}

FLinearColor ATwinFactory::ColorOf(int64 Sequence) const
{
	if (const Twin::FVehicleRecord* Record = RecordOf(Sequence))
	{
		return FLinearColor(FColor::FromHex(UTF8_TO_TCHAR(Record->ColorHex.c_str())));
	}
	return FLinearColor(FColor::FromHex(CarColors[DefaultColor(Sequence, Scene.VehicleCount())].Hex));
}

void ATwinFactory::StartVehicleLog()
{
	if (!VehicleLog.LoadYard(Scene.Layout()["yard"]))
	{
		UE_LOG(LogTitanic, Warning, TEXT("layout.json 에 야적장 정보가 없습니다. 주차 칸 없이 차량만 기록합니다."));
	}
	// 야적장 물류: 길과 바닥 높이를 읽고, 그릴 액터를 만든다
	std::string GroundText, Error;
	Twin::JValue Ground;
	FString ReadError;
	if (!TwinData::LoadText(TEXT("yard_ground.json"), GroundText, ReadError) || !Twin::ParseJson(GroundText, Ground, Error)
		|| !Flow.Load(Scene.Layout()["yard"], Ground, VehicleLog.Slots(), GetTakt(), Error))
	{
		UE_LOG(LogTitanic, Warning, TEXT("야적장 물류를 준비하지 못했습니다: %s%s"), *ReadError, UTF8_TO_TCHAR(Error.c_str()));
	}
	else
	{
		LoadCarModels();
		YardView = MakeShared<FTwinYardView>();
		if (!YardView->Init(GetWorld(), this, Scene, Flow, CarModels, [this](const FString& Name) { return FindMesh(Name); }))
		{
			YardView.Reset();
		}
	}
	BeginRecording(WarmStartCars);
	UE_LOG(LogTitanic, Log, TEXT("차량 기록 시작: 차량 %d대, 야적장 %d칸, 공장 %d곳, 주차 로봇 %d조, 인계 자리 %d곳, 셔틀 %d대, 운전 작업자 %d명"),
		static_cast<int32>(VehicleLog.Vehicles().size()), static_cast<int32>(VehicleLog.Slots().size()), Flow.NumSources(),
		Flow.NumPairs(), Flow.NumBays(), Flow.NumShuttles(), Flow.NumDrivers());
}

void ATwinFactory::BeginRecording(int32 Warm)
{
	Saves.Reset();
	SaveTag = 0;
	NextSave = TNumericLimits<double>::Max();               // 시작 상태를 다 쌓은 뒤에 저장한다
	VehicleLog.Clear();
	KindCache.Reset();
	if (YardView.IsValid())
	{
		YardView->ForgetParked();
	}
	Flow.Reset();
	YardEvents.Reset();
	YardHead = 0;
	ShipTurn = 0;
	VehicleOf.Reset();
	SeqOfVehicle.Reset();
	PlanSeqOfVehicle.Reset();
	SourceNext.Init(0, FMath::Max(Flow.NumSources(), 1));
	SourceFirst.Init(0, FMath::Max(Flow.NumSources(), 1));
	// 운영 이벤트는 기록과 함께 사라진다 (Flow.Reset 이 야적장 쪽을 비웠다)
	Ops.Reset();
	SourceDelays.Init(FSourceDelay(), FMath::Max(Flow.NumSources(), 1));
	Overrides.Reset();
	OverrideMisses = 0;
	++RecordingStamp;
	ShipCars.Init(TSet<int64>(), static_cast<int32>(Sailing.Ships().size()));
	ScheduleShips();
	// 지금 라인 위에 있는 차 가운데 가장 먼저 나갈 차를 찾는다
	double In = 0.0, Off = 0.0;
	if (!CarTimes(0, In, Off))
	{
		return;
	}
	int64 First = FMath::FloorToInt64((SimTime - Off) / GetTakt());
	while (CarTimes(First, In, Off) && Off > SimTime)
	{
		--First;
	}
	while (CarTimes(First, In, Off) && Off <= SimTime)
	{
		++First;
	}
	// 실시간 모드는 가동 중인 공장을 보여 준다. 이미 나간 차 몇 대를 거슬러 올라가 적어서 도로와 야적장이 비어 있지 않게 한다.
	PlanBase = First;
	SeqBase = SeqIn = SeqOff = First - FMath::Max(Warm, 0);
	// 나머지 공장은 EV 공장의 첫 차가 나가는 때부터 차를 낸다
	SourceStart = CarTimes(SeqBase, In, Off) ? Off : SimTime;
	PreloadYard();
	UpdateVehicleLog();
	bDirty = false;                                         // 시작 상태의 사용 불가 칸까지가 처음이다
	SaveState();
	CarSeq.Init(MIN_int64, Cars.Num());
	for (FSlotView& View : Views)
	{
		View.bPainted = false;
	}
	RefreshCarColors();
	UpdateYard();
}

bool ATwinFactory::UpdateVehicleLog(double Deadline)
{
	const int32 Count = Scene.VehicleCount();
	if (!bReady || Count <= 0)
	{
		return true;
	}
	double InAt[2], OffAt[2];
	Scene.VehicleEnds(InAt, OffAt);
	for (int32 Step = 0;; ++Step)
	{
		if (Deadline > 0.0 && Step > 0 && FPlatformTime::Seconds() >= Deadline)
		{
			return false;                                   // 같은 SimTime 으로 다시 부르면 여기서 그대로 이어진다
		}
		// 들어오는 차, 나가는 차, 다른 공장에서 나온 차, 야적장에서 일어난 일 가운데 가장 이른 것부터 적어서 이력이 시각 순서가 되게 한다
		double TIn = 0.0, TOff = 0.0, Unused = 0.0;
		if (!CarTimes(SeqIn, TIn, Unused))
		{
			return true;
		}
		// 시뮬레이션 모드에서는 EV 공장도 계획서에 남은 줄이 있을 때만 차를 낸다 (계획서의 마지막 차 뒤로는 생산을 멈춘다)
		const bool bPlanned = !bSimMode || !Flow.IsReady() || Plan.Row(Flow.Source(0).Id, SeqIn - PlanBase) != nullptr;
		const bool bOff = SeqOff < SeqIn && CarTimes(SeqOff, Unused, TOff) && TOff <= SimTime;
		const bool bIn = bPlanned && TIn <= SimTime;
		// 나머지 공장 가운데 가장 먼저 차가 나올 곳. 시뮬레이션 모드에서는 계획서에 그 공장의 차가 남아 있을 때만 나온다
		int32 Src = INDEX_NONE;
		int64 SrcNth = 0;
		double TSrc = TNumericLimits<double>::Max();
		for (int32 S = 1; Flow.IsReady() && S < Flow.NumSources() && S < SourceNext.Num(); ++S)
		{
			int64 Nth = 0;
			double T = 0.0;
			if (NextSourceCar(S, Nth, T) && T <= SimTime && T < TSrc && (!bSimMode || Plan.Row(Flow.Source(S).Id, Nth)))
			{
				Src = S;
				SrcNth = Nth;
				TSrc = T;
			}
		}
		const bool bYard = YardHead < YardEvents.Num() && YardEvents[YardHead].T <= SimTime;
		const double TYard = bYard ? YardEvents[YardHead].T : TNumericLimits<double>::Max();
		// 다음에 적을 일의 시각까지 운영 일과 선적·재배치 일정을 먼저 짠다. 그 사이에 일어날 일이 생기면 다시 고른다
		const double TNext = FMath::Min(FMath::Min3(SimTime, TYard, TSrc), FMath::Min(bOff ? TOff : SimTime, bIn ? TIn : SimTime));
		LogTime = TNext;
		if (TNext >= NextSave)
		{
			// 저장하려고 멈추는 시각을 새로 만들면 선적 일정이 달라진다. 정각을 넘기는 첫 일의 앞에서 저장한다
			const double Mark = FMath::FloorToDouble(TNext / SaveEvery) * SaveEvery;
			KeepState(Mark);
			NextSave = Mark + SaveEvery;
		}
		if (RunOps(TNext) || PumpLoading(TNext) || PumpRelocations(TNext))
		{
			continue;
		}
		if (bYard && TYard <= TSrc && (!bOff || TYard <= TOff) && (!bIn || TYard <= TIn))
		{
			const Twin::FYardEvent& Event = YardEvents[YardHead];
			const int32 Vehicle = VehicleIndex(Event.Sequence);
			if (Event.Type == Twin::EYardEvent::TransitStart)
			{
				VehicleLog.StartTransit(Vehicle, Event.T);
			}
			else if (Event.Type == Twin::EYardEvent::Handover)
			{
				const Twin::FVec3& Bay = Flow.Bay(Event.Bay);
				VehicleLog.Handover(Vehicle, "BAY-" + Flow.BayName(Event.Bay), Event.T, Bay.X, Bay.Y);
			}
			else if (Event.Type == Twin::EYardEvent::Parked)
			{
				VehicleLog.Park(Vehicle, Event.Slot, Event.T);
			}
			else if (Event.Type == Twin::EYardEvent::Unparked)
			{
				VehicleLog.Unpark(Vehicle, Event.T);        // 앞을 막아 다른 칸으로 옮겨 세운다
			}
			else if (Event.Type == Twin::EYardEvent::LoadStart)
			{
				VehicleLog.StartLoading(Vehicle, Flow.LoadShipId(Event.Ship), Event.T);
			}
			else
			{
				VehicleLog.Load(Vehicle, Flow.LoadShipId(Event.Ship), Event.T);
			}
			if (++YardHead > 512)
			{
				YardEvents.RemoveAt(0, YardHead);
				YardHead = 0;
			}
		}
		else if (Src != INDEX_NONE && (!bOff || TSrc <= TOff) && (!bIn || TSrc <= TIn))
		{
			// 나머지 공장의 차는 출구에 나타나는 때를 생산과 출고로 함께 적는다
			const int64 Nth = SrcNth;
			FSourceDelay& Delay = SourceDelays[Src];
			if (Delay.Next < Delay.To && Nth == Delay.Next)
			{
				++Delay.Next;                                   // 늦게 나온 차
			}
			else
			{
				SourceNext[Src] = Nth + 1;
			}
			const int64 Sequence = static_cast<int64>(Src) * SourceStride + Nth;
			const Twin::FYardSource& Source = Flow.Source(Src);
			const int32 Vehicle = ProduceCar(Src, Sequence, Nth, TSrc, Source.Door[0], Source.Door[1]);
			VehicleLog.LineOff(Vehicle, TSrc, Source.Door[0], Source.Door[1]);
			DispatchToYard(Vehicle, Sequence, Src, Nth, TSrc);
		}
		else if (bOff && (!bIn || TOff <= TIn))
		{
			const int32 Vehicle = VehicleIndex(SeqOff);
			VehicleLog.LineOff(Vehicle, TOff, OffAt[0], OffAt[1]);
			DispatchToYard(Vehicle, SeqOff, 0, SeqOff - PlanBase, TOff);
			++SeqOff;
		}
		else if (bIn)
		{
			ProduceCar(0, SeqIn, SeqIn - PlanBase, TIn, InAt[0], InAt[1]);
			++SeqIn;
		}
		else
		{
			return true;
		}
	}
}

int32 ATwinFactory::ProduceCar(int32 Source, int64 Sequence, int64 Nth, double T, double X, double Y, const FPreset* Preset)
{
	const Twin::FYardSource* Def = Flow.IsReady() && Source < Flow.NumSources() ? &Flow.Source(Source) : nullptr;
	const std::string Factory = Def ? Def->Id : std::string("EV");
	// 공장마다 VIN 의 제조사, 차종 자리가 다르고 일련번호도 따로 센다
	Twin::FVinRule Rule;
	if (Source > 0 && Def)
	{
		Rule.Wmi = Def->Wmi;
		Rule.Vds = Def->Vds;
		Rule.Plant = Def->Plant.empty() ? Rule.Plant : Def->Plant[0];
	}
	VehicleLog.Rule = Rule;
	const int64 Serial = Source > 0 ? Nth : Sequence;
	// 실시간 모드는 순번으로 색과 지역을 돌려 쓰고, 시뮬레이션 모드는 생산계획서에서 그 공장의 줄을 따른다
	const Twin::FPlanRow* Row = bSimMode && Nth >= 0 ? Plan.Row(Factory, Nth) : nullptr;
	const int32 Default = Source > 0 ? static_cast<int32>((Nth * 7 + Source) % UE_ARRAY_COUNT(CarColors)) : DefaultColor(Sequence, Scene.VehicleCount());
	std::string Model = Def && !Def->Model.empty() ? Def->Model : std::string("GV90");
	std::string Region = Twin::DefaultRegion(Source > 0 ? Nth + Source : Sequence), Vin, Ship;
	std::string ColorName = TCHAR_TO_UTF8(CarColors[Default].Name), ColorHex = TCHAR_TO_UTF8(CarColors[Default].Hex);
	if (Row && !Row->Model.empty())
	{
		Model = Row->Model;
	}
	// 대표 색이 정해진 차종은 그 색들을 돌려 쓴다
	const TArray<FModelColor>* Own = ModelColors.Find(UTF8_TO_TCHAR(Model.c_str()));
	if (Own)
	{
		const FModelColor& Pick = (*Own)[static_cast<int32>(((Nth + Source) % Own->Num() + Own->Num()) % Own->Num())];
		ColorName = TCHAR_TO_UTF8(*Pick.Name);
		ColorHex = TCHAR_TO_UTF8(*Pick.Hex);
	}
	if (Row)
	{
		Region = Row->Region;
		Vin = Row->Vin;
		Ship = Row->Ship;
		const FString Wanted = UTF8_TO_TCHAR(Row->Color.c_str());
		const FModelColor* Named = Own ? Own->FindByPredicate([&Wanted](const FModelColor& C) { return Wanted.TrimStartAndEnd().Equals(C.Name, ESearchCase::IgnoreCase); }) : nullptr;
		const int32 Found = Named ? INDEX_NONE : FindColor(Wanted);
		if (Named)
		{
			ColorName = TCHAR_TO_UTF8(*Named->Name);
			ColorHex = TCHAR_TO_UTF8(*Named->Hex);
		}
		else if (Found != INDEX_NONE)
		{
			ColorName = TCHAR_TO_UTF8(CarColors[Found].Name);
			ColorHex = TCHAR_TO_UTF8(CarColors[Found].Hex);
		}
		else if (IsHexColor(Wanted))
		{
			ColorName = Row->Color;
			ColorHex = TCHAR_TO_UTF8(*Wanted.TrimStartAndEnd().Replace(TEXT("#"), TEXT("")).ToUpper());
		}
	}
	if (Preset)
	{
		// 시작 상태 파일에 적힌 값이 먼저다
		Vin = Preset->Vin.empty() ? Vin : Preset->Vin;
		const std::string Named = Twin::NormalizeRegion(Preset->Region);
		Region = Named.empty() ? Region : Named;
		Ship = Preset->Ship.empty() ? Ship : Preset->Ship;
	}
	int32 Index = VehicleLog.Produce(Serial, Model, ColorName, ColorHex, T, X, Y, Region, Vin, Ship, Factory);
	if (Index < 0 && !Vin.empty())
	{
		// 계획서의 VIN 이 이미 쓰였다. 순번으로 만든 VIN 으로 적는다.
		UE_LOG(LogTitanic, Warning, TEXT("생산계획서의 VIN %s 가 이미 쓰였습니다. 순번으로 만든 VIN 을 씁니다."), UTF8_TO_TCHAR(Vin.c_str()));
		Index = VehicleLog.Produce(Serial, Model, ColorName, ColorHex, T, X, Y, Region, std::string(), Ship, Factory);
	}
	// 순번으로 만든 VIN 이 시작 상태로 세운 차의 VIN 과 겹치면 일련번호를 건너뛴다
	for (int32 Try = 1; Index < 0 && Try <= 4; ++Try)
	{
		Index = VehicleLog.Produce(Serial + Try * 200000, Model, ColorName, ColorHex, T, X, Y, Region, std::string(), Ship, Factory);
	}
	if (Index >= 0)
	{
		VehicleOf.Add(Sequence, Index);
		SeqOfVehicle.SetNum(Index + 1);
		SeqOfVehicle[Index] = Sequence;
		PlanSeqOfVehicle.SetNum(Index + 1);
		PlanSeqOfVehicle[Index] = Row ? Row->Seq : MIN_int64;
	}
	return Index;
}

void ATwinFactory::DispatchToYard(int32 Vehicle, int64 Sequence, int32 Source, int64 Nth, double TOff)
{
	if (!Flow.IsReady() || Vehicle < 0 || Vehicle >= static_cast<int32>(VehicleLog.Vehicles().size()))
	{
		return;
	}
	if (Flow.CanLoad())
	{
		// 배에 실을 수 있는 주차장의 칸이 거의 다 차면 선적을 시작한다
		if (!Flow.IsLoading(TOff) && Flow.NumFreeLoadSlots() < FMath::Max(24, Flow.NumLoadSlots() / 20))
		{
			StartLoadingAt(TOff);
		}
	}
	else if (Flow.DefaultSlot() < 0)
	{
		ShipOut(TOff);
	}
	const Twin::FVehicleRecord& Record = VehicleLog.Vehicles()[static_cast<size_t>(Vehicle)];
	Twin::FParkingRequest Request;
	Request.Sequence = Sequence;
	Request.Source = Source;
	Request.Vin = Record.Vin;
	Request.Region = Record.Region;
	Request.Ship = Record.PlanShip;
	if (const Twin::FPlanRow* Row = bSimMode ? Plan.Row(Record.Factory, Nth) : nullptr)
	{
		Request.PlanSeq = Row->Seq;
	}
	std::vector<Twin::FYardEvent> Added;
	Twin::IParkingPlanner* Planner = bSimMode && Assignment.Size() > 0 ? &Assignment : nullptr;
	if (Overrides.Num() > 0)
	{
		OverridePlanner.Owner = this;
		OverridePlanner.Inner = Planner;
		Planner = &OverridePlanner;
	}
	if (!Flow.Dispatch(Request, TOff, Planner, Added))
	{
		return;
	}
	AddYardEvents(Added);
}

void ATwinFactory::AddYardEvents(const std::vector<Twin::FYardEvent>& Added)
{
	for (const Twin::FYardEvent& Event : Added)
	{
		int32 At = YardEvents.Num();
		while (At > YardHead && YardEvents[At - 1].T > Event.T)
		{
			--At;
		}
		YardEvents.Insert(Event, At);
	}
}

bool ATwinFactory::PumpLoading(double T)
{
	if (Flow.NumQueued() == 0)
	{
		return false;
	}
	std::vector<Twin::FYardEvent> Added;
	Flow.PumpLoading(T, Added);
	AddYardEvents(Added);
	return !Added.empty();
}

int32 ATwinFactory::StartShipLoading()
{
	if (!bReady || !Flow.CanLoad())
	{
		UE_LOG(LogTitanic, Warning, TEXT("선적을 시작할 수 없습니다. 플레이 중이 아니거나 배치 자료에 선적 도로가 없습니다."));
		return 0;
	}
	UpdateVehicleLog();
	Touch();
	return StartLoadingAt(SimTime);
}

int32 ATwinFactory::StartLoadingAt(double T)
{
	std::vector<Twin::FLoadCar> List;
	const std::vector<Twin::FVehicleRecord>& Records = VehicleLog.Vehicles();
	for (size_t V = 0; V < Records.size(); ++V)
	{
		const Twin::FVehicleRecord& Record = Records[V];
		if (Record.State == Twin::EVehicleState::Parked)
		{
			Twin::FLoadCar Car;
			Car.Sequence = SeqOfVehicle.IsValidIndex(static_cast<int32>(V)) ? SeqOfVehicle[static_cast<int32>(V)] : MIN_int64;
			Car.Rank = Flow.LoadRank(Record.Region);
			Car.Ship = Record.PlanShip.empty() ? -1 : Flow.LoadShipIndex(Record.PlanShip);
			List.push_back(Car);
		}
	}
	const int32 Added = Flow.StartLoading(List, T);
	FString Order;
	for (const std::string& Region : Flow.LoadOrder())
	{
		Order += (Order.IsEmpty() ? TEXT("") : TEXT(", ")) + FString(UTF8_TO_TCHAR(Region.c_str()));
	}
	UE_LOG(LogTitanic, Display, TEXT("선적 시작 (시각 %.0f s): 세워 둔 차 %d대를 지역 순서 [%s] 로 싣습니다. 남은 대기 %d대."), T, Added, *Order, Flow.NumQueued());
	return Added;
}

void ATwinFactory::ShipOut(double T)
{
	const FString Ship = FString::Printf(TEXT("S%d"), 1 + ShipTurn % 2);
	int32 Shipped = 0;
	for (int32 V = 0; V < static_cast<int32>(VehicleLog.Vehicles().size()); ++V)
	{
		const Twin::FVehicleRecord& Record = VehicleLog.Vehicles()[static_cast<size_t>(V)];
		if (Record.State != Twin::EVehicleState::Parked)
		{
			continue;
		}
		const int32 Slot = Record.Slot;
		if (VehicleLog.Load(V, TCHAR_TO_UTF8(*Ship), T))
		{
			Flow.Release(Slot);
			++Shipped;
		}
	}
	++ShipTurn;
	UE_LOG(LogTitanic, Display, TEXT("야적장이 다 찼습니다. 세워 둔 %d대를 %s 에 실은 것으로 적고 칸을 비웠습니다 (선적 도로가 없는 자료)."), Shipped, *Ship);
}

void ATwinFactory::RefreshCarColors()
{
	const std::vector<Twin::FGroup>& Groups = Scene.Groups();
	const double T = LineTime();
	for (int32 Car = 0; Car < Cars.Num() && Car < CarSeq.Num(); ++Car)
	{
		const int64 Sequence = Scene.VehicleSequence(Car, T);
		if (Sequence == CarSeq[Car])
		{
			continue;
		}
		CarSeq[Car] = Sequence;
		const FVector4 Paint = ToPaint(ColorOf(Sequence));
		const Twin::FGroup& Group = Groups[static_cast<size_t>(Cars[Car])];
		for (int32 S = Group.FirstSlot; S < Group.FirstSlot + Group.NumSlots; ++S)
		{
			if (UStaticMeshComponent* Component = Views[S].Component.Get())
			{
				Component->SetCustomPrimitiveDataVector4(0, Paint);
			}
		}
	}
}

void ATwinFactory::UpdateYard()
{
	if (!Flow.IsReady() || !YardView.IsValid())
	{
		return;
	}
	Flow.Evaluate(SimTime, YardFrame);
	YardView->Update(Scene, Flow, YardFrame, SimTime, [this](int64 Sequence) { return ColorOf(Sequence); }, [this](int64 Sequence) { return KindOf(Sequence); });
}

bool ATwinFactory::ExportVehicleLog(const FString& Folder)
{
	const FString Dir = Folder.IsEmpty() ? FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("VehicleLog")) : Folder;
	const auto Save = [&Dir](const TCHAR* Name, const std::string& Text)
	{
		return FFileHelper::SaveStringToFile(FString(UTF8_TO_TCHAR(Text.c_str())), *FPaths::Combine(Dir, Name), FFileHelper::EEncodingOptions::ForceUTF8);
	};
	// 지금 시각까지의 일을 모두 적고 나서 내보낸다 (시각을 막 옮긴 뒤에도 맞게)
	if (bReady)
	{
		UpdateVehicleLog();
		UpdateYard();
	}
	// 지금 차가 오고 있는 칸은 reserved 로 적는다
	std::vector<int> Reserved(VehicleLog.Slots().size(), -1);
	for (const Twin::FYardTarget& Target : YardFrame.Targets)
	{
		if (Target.Slot >= 0 && Target.Slot < static_cast<int>(Reserved.size()))
		{
			Reserved[static_cast<size_t>(Target.Slot)] = VehicleIndex(Target.Sequence);
		}
	}
	const bool bSaved = Save(TEXT("vehicles.csv"), VehicleLog.VehiclesCsv()) && Save(TEXT("vehicle_events.csv"), VehicleLog.EventsCsv())
		&& Save(TEXT("yard_slots.csv"), VehicleLog.SlotsCsv(&Reserved)) && (!Flow.IsReady() || Save(TEXT("yard_access.csv"), Flow.AccessCsv()));
	UE_LOG(LogTitanic, Display, TEXT("차량 기록 내보내기 %s: 차량 %d대, 사건 %d건, 칸 %d개 -> %s"), bSaved ? TEXT("완료") : TEXT("실패"),
		static_cast<int32>(VehicleLog.Vehicles().size()), static_cast<int32>(VehicleLog.Events().size()), static_cast<int32>(VehicleLog.Slots().size()), *Dir);
	return bSaved;
}

bool ATwinFactory::ParkVehicle(const FString& Vin, const FString& SlotId)
{
	Touch();
	return VehicleLog.Park(VehicleLog.FindVehicle(TCHAR_TO_UTF8(*Vin)), VehicleLog.FindSlot(TCHAR_TO_UTF8(*SlotId)), SimTime);
}

bool ATwinFactory::UnparkVehicle(const FString& Vin)
{
	Touch();
	return VehicleLog.Unpark(VehicleLog.FindVehicle(TCHAR_TO_UTF8(*Vin)), SimTime);
}

bool ATwinFactory::LoadVehicle(const FString& Vin, const FString& Ship)
{
	Touch();
	const int32 Vehicle = VehicleLog.FindVehicle(TCHAR_TO_UTF8(*Vin));
	const int32 Slot = Vehicle >= 0 ? VehicleLog.Vehicles()[static_cast<size_t>(Vehicle)].Slot : -1;
	if (!VehicleLog.Load(Vehicle, TCHAR_TO_UTF8(*Ship), SimTime))
	{
		return false;
	}
	Flow.Release(Slot);                                     // 칸을 비워야 다음 차가 들어갈 수 있다
	return true;
}

void ATwinFactory::SetSimTime(double Seconds)
{
	bDirty |= Seconds < SimTime;                            // 기록은 그대로 두고 시각만 뒤로 갔다 (점검용)
	SimTime = Seconds;
	for (FSlotView& View : Views)
	{
		View.bPainted = false;                              // 시각을 건너뛰면 받을 차가 달라진다
	}
}

void ATwinFactory::Restart()
{
	if (!bReady)
	{
		return;
	}
	SetSimTime(StartTime);
	BeginRecording(bSimMode ? 0 : WarmStartCars);
}

void ATwinFactory::SeekTo(double Seconds)
{
	if (!bReady)
	{
		return;
	}
	Seconds = FMath::Max(Seconds, StartTime);
	int32 Tag = 0;
	if (Seconds < SimTime && !RestoreState(Seconds, [](int32 Saved) { return Saved == 0; }, Tag))
	{
		Restart();                                          // 기록은 앞으로만 쌓인다
	}
	SetSimTime(Seconds);
}

// 기록을 이어 쌓는 데 필요한 모든 것. ATwinFactory 나 Core 에 기록 중에 바뀌는 값을 더하면 여기에도 더한다.
// Plan, Assignment 의 칸, Sailing, Scene, bSimMode 는 기록 중에 바뀌지 않는다 (바꾸면 BeginRecording 이 저장본을 버린다)
struct ATwinFactory::FSaved
{
	double T = 0.0;
	int32 Tag = 0;
	bool bPin = false;                                     // 솎지 않는다 (시작 상태, 적용 직전)
	Twin::FVehicleLog Log;
	Twin::FYardFlow Flow;
	TMap<int64, int32> VehicleOf;
	TArray<int64> SeqOfVehicle, PlanSeqOfVehicle, SourceFirst, SourceNext;
	TMap<int32, double> PresetOff;
	int64 SeqBase = 0, SeqIn = 0, SeqOff = 0, PlanBase = 0;
	double SourceStart = 0.0;
	int32 Preloaded = 0, ShipTurn = 0, YardHead = 0, OverrideMisses = 0;
	TArray<Twin::FYardEvent> YardEvents;
	TArray<FOps> Ops;
	TArray<FSourceDelay> SourceDelays;
	TMap<FString, int32> Overrides;
	TArray<TSet<int64>> ShipCars;
};

void ATwinFactory::KeepState(double T)
{
	if (bDirty)
	{
		return;
	}
	const double Began = FPlatformTime::Seconds();
	const TSharedPtr<FSaved> S = MakeShared<FSaved>();
	S->T = T;
	S->Tag = SaveTag;
	S->Log = VehicleLog;
	S->Flow = Flow;
	S->Flow.Pack();
	S->VehicleOf = VehicleOf;
	S->SeqOfVehicle = SeqOfVehicle;
	S->PlanSeqOfVehicle = PlanSeqOfVehicle;
	S->SourceFirst = SourceFirst;
	S->SourceNext = SourceNext;
	S->PresetOff = PresetOff;
	S->SeqBase = SeqBase;
	S->SeqIn = SeqIn;
	S->SeqOff = SeqOff;
	S->PlanBase = PlanBase;
	S->SourceStart = SourceStart;
	S->Preloaded = Preloaded;
	S->ShipTurn = ShipTurn;
	S->YardHead = YardHead;
	S->OverrideMisses = OverrideMisses;
	S->YardEvents = YardEvents;
	S->Ops = Ops;
	S->SourceDelays = SourceDelays;
	S->Overrides = Overrides;
	S->ShipCars = ShipCars;
	Saves.Add(S);
	// 많아지면 없애도 빈 사이가 가장 짧은 것부터 솎는다. 최근 세 개는 남긴다
	while (Saves.Num() > MaxSaves)
	{
		int32 Drop = INDEX_NONE;
		double Least = TNumericLimits<double>::Max();
		for (int32 I = 1; I < Saves.Num() - 3; ++I)
		{
			const double Gap = Saves[I + 1]->T - Saves[I - 1]->T;
			if (!Saves[I]->bPin && Gap < Least)
			{
				Least = Gap;
				Drop = I;
			}
		}
		if (Drop == INDEX_NONE)
		{
			break;
		}
		Saves.RemoveAt(Drop);
	}
	UE_LOG(LogTitanic, Verbose, TEXT("상태 저장: %.0f s, %.1f ms, %d개, 메모리 %.0f MB"), T, (FPlatformTime::Seconds() - Began) * 1000.0, Saves.Num(), FPlatformMemory::GetStats().UsedPhysical / 1048576.0);
}

void ATwinFactory::SaveState()
{
	if (!bReady || bDirty)
	{
		return;
	}
	if (Saves.IsEmpty() || Saves.Last()->T != SimTime || Saves.Last()->Tag != SaveTag)
	{
		KeepState(SimTime);
	}
	Saves.Last()->bPin = true;
	NextSave = (FMath::FloorToDouble(SimTime / SaveEvery) + 1.0) * SaveEvery;
}

bool ATwinFactory::RestoreState(double T, TFunctionRef<bool(int32)> Want, int32& OutTag)
{
	int32 At = Saves.Num() - 1;
	while (At >= 0 && (Saves[At]->T > T || !Want(Saves[At]->Tag)))
	{
		--At;
	}
	if (!bReady || At < 0)
	{
		return false;
	}
	Saves.SetNum(At + 1);
	const FSaved& S = *Saves[At];
	SimTime = LogTime = S.T;
	SaveTag = OutTag = S.Tag;
	NextSave = (FMath::FloorToDouble(SimTime / SaveEvery) + 1.0) * SaveEvery;
	bDirty = false;
	VehicleLog = S.Log;                                     // Flow 가 가리키는 칸 목록은 VehicleLog 안의 같은 물체다
	Flow = S.Flow;
	Flow.Unpack();
	VehicleOf = S.VehicleOf;
	SeqOfVehicle = S.SeqOfVehicle;
	PlanSeqOfVehicle = S.PlanSeqOfVehicle;
	SourceFirst = S.SourceFirst;
	SourceNext = S.SourceNext;
	PresetOff = S.PresetOff;
	SeqBase = S.SeqBase;
	SeqIn = S.SeqIn;
	SeqOff = S.SeqOff;
	PlanBase = S.PlanBase;
	SourceStart = S.SourceStart;
	Preloaded = S.Preloaded;
	ShipTurn = S.ShipTurn;
	YardHead = S.YardHead;
	OverrideMisses = S.OverrideMisses;
	YardEvents = S.YardEvents;
	Ops = S.Ops;
	SourceDelays = S.SourceDelays;
	Overrides = S.Overrides;
	ShipCars = S.ShipCars;
	++RecordingStamp;
	// 화면 쪽이 외워 둔 것. 다음 Tick 이 다시 채운다
	KindCache.Reset();
	if (YardView.IsValid())
	{
		YardView->ForgetParked();
	}
	CarSeq.Init(MIN_int64, Cars.Num());
	for (FSlotView& View : Views)
	{
		View.bPainted = false;
	}
	return true;
}

bool ATwinFactory::SkipToNextDeparture()
{
	const int32 Next = Sailing.Next(SimTime);
	if (!bReady || Next < 0)
	{
		return false;
	}
	SeekTo(Sailing.Ships()[static_cast<size_t>(Next)].Departure);
	return true;
}

void ATwinFactory::LoadSailingPlan()
{
	Sailing.Clear();
	std::string Text, Error;
	FString ReadError;
	if (!TwinData::LoadText(FString(SimFolder) / TEXT("sailing_plan.csv"), Text, ReadError) || !Sailing.Parse(Text, Error))
	{
		UE_LOG(LogTitanic, Warning, TEXT("운항 계획(sailing_plan.csv)을 읽지 못했습니다: %s%s"), *ReadError, UTF8_TO_TCHAR(Error.c_str()));
	}
}

// ---------------------------------------------------------------- 운영 이벤트

void ATwinFactory::AddOps(const FOps& Op)
{
	int32 At = Ops.Num();
	while (At > 0 && Ops[At - 1].T > Op.T)
	{
		--At;
	}
	Ops.Insert(Op, At);
}

bool ATwinFactory::RunOps(double T)
{
	if (Ops.IsEmpty() || Ops[0].T > T)
	{
		return false;
	}
	const FOps Op = Ops[0];
	Ops.RemoveAt(0);
	// 예약한 일은 그 일의 시각에 적용한다. 시각을 건너뛰는 중이면 SimTime 은 이미 건너뛴 끝이다
	TGuardValue<double> Guard(OpsNow, Op.T);
	if (Op.Kind == 0)
	{
		Flow.SetClosed(std::vector<int>(Op.Slots.GetData(), Op.Slots.GetData() + Op.Slots.Num()), false);
		UE_LOG(LogTitanic, Display, TEXT("사용 불가가 끝났습니다 (시각 %.0f s, %d칸)"), Op.T, Op.Slots.Num());
	}
	else if (Op.Kind == 2)
	{
		CloseSlots(Op.Slots, Op.T, Op.Until);
	}
	else if (Op.Kind == 3)
	{
		SetAmrDown(Op.Slots, Op.T, Op.Until);
	}
	else if (Op.Kind == 4)
	{
		DelaySource(Op.Ship, Op.Count, Op.DelayS, Op.T);
	}
	else if (Op.Kind == 1 && Op.Ship >= 0 && Op.Ship < static_cast<int32>(Sailing.Ships().size()))
	{
		StartLoadingShip(Op.Ship, Op.T);
		// 선적 마감(출항 LoadCutoffHours 시간 전)까지 새로 세운 그 배의 차를 30분마다 더 넣는다. 마감 뒤에 세운 차는 이번 항차에 싣지 않는다
		const double Next = Op.T + 1800.0;
		if (Next <= Sailing.Ships()[static_cast<size_t>(Op.Ship)].Departure - LoadCutoffHours * 3600.0)
		{
			FOps Again = Op;
			Again.T = Next;
			AddOps(Again);
		}
	}
	return true;
}

void ATwinFactory::ScheduleShips()
{
	if (!Flow.IsReady() || !Flow.CanLoad())
	{
		return;
	}
	const std::vector<Twin::FSailing>& Ships = Sailing.Ships();
	for (int32 I = 0; I < static_cast<int32>(Ships.size()); ++I)
	{
		const double Departure = Ships[static_cast<size_t>(I)].Departure;
		if (Departure <= SimTime)
		{
			continue;
		}
		FOps Op;
		Op.Kind = 1;
		Op.Ship = I;
		Op.T = FMath::Max(SimTime, ShipLoadStart(I));
		AddOps(Op);
	}
}

int32 ATwinFactory::StartLoadingShip(int32 Ship, double T)
{
	const Twin::FSailing& ShipPlan = Sailing.Ships()[static_cast<size_t>(Ship)];
	const int32 Next = Sailing.Next(T);
	TSet<int64>& Mine = ShipCars[Ship];
	std::vector<Twin::FLoadCar> List;
	const std::vector<Twin::FVehicleRecord>& Records = VehicleLog.Vehicles();
	for (size_t V = 0; V < Records.size() && Mine.Num() + static_cast<int32>(List.size()) < ShipPlan.Capacity; ++V)
	{
		const Twin::FVehicleRecord& Record = Records[V];
		// 그 배로 정해진 차. 배가 정해지지 않은 차는 다음에 떠나는 배에 싣는다
		const bool bMine = Record.PlanShip.empty() ? Next == Ship : Record.PlanShip == ShipPlan.Ship;
		const int64 Sequence = SeqOfVehicle.IsValidIndex(static_cast<int32>(V)) ? SeqOfVehicle[static_cast<int32>(V)] : MIN_int64;
		if (!bMine || Record.State != Twin::EVehicleState::Parked || !Flow.CanLoadFrom(Record.Slot) || Mine.Contains(Sequence))
		{
			continue;
		}
		Twin::FLoadCar Car;
		Car.Sequence = Sequence;
		Car.Rank = Flow.LoadRank(Record.Region);
		Car.Ship = Flow.LoadShipIndex(ShipPlan.Ship);
		List.push_back(Car);
	}
	if (List.empty())
	{
		return 0;
	}
	std::vector<long long> Taken;
	const int32 Added = Flow.StartLoading(List, T, &Taken);
	for (const long long Sequence : Taken)
	{
		Mine.Add(Sequence);                                 // 옮겨 세우는 중이라 줄에 못 들어간 차는 다음 차례에 다시 넣는다
	}
	UE_LOG(LogTitanic, Display, TEXT("운항 계획 선적 %s (시각 %.0f s, 출항 %.0f s): %d대를 선적 줄에 넣었습니다 (이 배 %d대)."),
		UTF8_TO_TCHAR(ShipPlan.Ship.c_str()), T, ShipPlan.Departure, Added, Mine.Num());
	return Added;
}

// ---------------------------------------------------------------- 시작 상태

void ATwinFactory::SetStartState(const FString& Path)
{
	Saves.Reset();                                          // 되감으면 새 시작 상태로 처음부터 쌓는다
	StartStateOverride = Path.TrimStartAndEnd();
}

FString ATwinFactory::GetStartStatePath() const
{
	FString Path = StartStateOverride.IsEmpty() ? GetDefault<UTwinDashboardSettings>()->StartState : StartStateOverride;
	Path.TrimStartAndEndInline();
	if (Path.IsEmpty() || Path.Equals(TEXT("off"), ESearchCase::IgnoreCase))
	{
		return FString();
	}
	// 상대 경로는 Content/Data 기준
	return FPaths::ConvertRelativePathToFull(FPaths::IsRelative(Path) ? FPaths::Combine(FPaths::ProjectContentDir(), TEXT("Data"), Path) : Path);
}

const Twin::FPlanRow* ATwinFactory::GetPlanRow(int32 Vehicle) const
{
	const int64 Seq = GetPlanSeq(Vehicle);
	return bSimMode && Seq >= 0 ? Plan.FindSeq(Seq) : nullptr;
}

bool ATwinFactory::GetPlanOff(int32 Vehicle, double& Out) const
{
	if (const double* Off = PresetOff.Find(Vehicle))
	{
		Out = *Off;
		return true;
	}
	const Twin::FPlanRow* Row = GetPlanRow(Vehicle);
	if (Row && Row->OffS >= 0.0)
	{
		Out = Row->OffS;
		return true;
	}
	return false;
}

int64 ATwinFactory::GetNextPlanSeq() const
{
	if (!bSimMode || Plan.Size() == 0 || !Flow.IsReady())
	{
		return -1;
	}
	// EV 공장은 라인에서 다음에 나갈 차, 나머지는 공장마다 다음에 나올 차
	int64 Best = -1;
	const auto Take = [&Best](const Twin::FPlanRow* Row)
	{
		if (Row && (Best < 0 || Row->Seq < Best))
		{
			Best = Row->Seq;
		}
	};
	Take(Plan.Row(Flow.Source(0).Id, SeqOff - PlanBase));
	for (int32 S = 1; S < Flow.NumSources() && S < SourceNext.Num(); ++S)
	{
		Take(Plan.Row(Flow.Source(S).Id, SourceNext[S]));
	}
	return Best;
}

TArray<TPair<int64, double>> ATwinFactory::GetDelayedPlan() const
{
	TArray<TPair<int64, double>> Out;
	if (!bSimMode || Plan.Size() == 0 || !Flow.IsReady())
	{
		return Out;
	}
	const auto Take = [this, &Out](int32 Source, int64 Nth, double DelayS)
	{
		const Twin::FPlanRow* Row = Plan.Row(Flow.Source(Source).Id, Nth);
		if (Row)
		{
			Out.Emplace(Row->Seq, SourceTime(Source, Nth) + DelayS);
		}
		return Row != nullptr;
	};
	for (int32 S = 1; S < Flow.NumSources() && SourceDelays.IsValidIndex(S) && SourceNext.IsValidIndex(S); ++S)
	{
		const FSourceDelay& Delay = SourceDelays[S];
		if (Delay.Next < Delay.To)
		{
			for (int64 Nth = Delay.Next; Nth < Delay.To; ++Nth)
			{
				Take(S, Nth, Delay.DelayS);
			}
			continue;                                       // 앞선 지연이 남은 공장은 새 지연을 받지 않는다 (DelaySource)
		}
		// 시작 시각을 기다리는 지연은 가장 이른 것 하나만. 그 시각부터 나올 앞 Count 대
		const FOps* Op = Ops.FindByPredicate([S](const FOps& O) { return O.Kind == 4 && O.Ship == S; });
		if (Op)
		{
			int64 Nth = FMath::Max(SourceNext[S], Delay.To);
			while (Plan.Row(Flow.Source(S).Id, Nth) && SourceTime(S, Nth) < Op->T)
			{
				++Nth;
			}
			for (int32 K = 0; K < Op->Count && Take(S, Nth, Op->DelayS); ++K)
			{
				++Nth;
			}
		}
	}
	Out.Sort([](const TPair<int64, double>& A, const TPair<int64, double>& B) { return A.Key < B.Key; });
	return Out;
}

void ATwinFactory::PreloadYard()
{
	Preloaded = 0;
	PresetOff.Reset();
	const FString Path = GetStartStatePath();
	// DefaultGame.ini 의 시작 상태는 시뮬레이션 모드에서만 쓴다. 콘솔로 정한 파일은 실시간 모드에서도 쓴다
	if (Path.IsEmpty() || !Flow.IsReady() || (!bSimMode && StartStateOverride.IsEmpty()))
	{
		return;
	}
	TArray<uint8> Bytes;
	if (!FFileHelper::LoadFileToArray(Bytes, *Path))
	{
		UE_LOG(LogTitanic, Warning, TEXT("시작 상태 파일이 없어 빈 야적장으로 시작합니다: %s"), *Path);
		return;
	}
	std::string Text(reinterpret_cast<const char*>(Bytes.GetData()), static_cast<size_t>(Bytes.Num()));
	Twin::JValue Root;
	std::string Error;
	if (!Twin::ParseJson(Text, Root, Error))
	{
		UE_LOG(LogTitanic, Warning, TEXT("시작 상태 파일을 읽지 못했습니다 (%s): %s"), *Path, UTF8_TO_TCHAR(Error.c_str()));
		return;
	}
	// 요청 본문 전체(yard 가 안에 있음)도, yard 만 적은 파일도 받는다
	const Twin::JValue& Yard = Root.Has("yard") ? Root["yard"] : Root;
	const Twin::JValue& SlotList = Yard["slots"];
	const Twin::JValue& VehicleList = Yard["vehicles"];
	std::unordered_map<std::string, const Twin::JValue*> ByVin;
	for (size_t I = 0; I < VehicleList.Size(); ++I)
	{
		ByVin[VehicleList[I]["vin"].AsStr()] = &VehicleList[I];
	}

	// 1. 세울 차와 그 차의 계획서 줄
	struct FCar
	{
		int32 Slot = -1;
		int32 Source = 0;
		int64 Nth = -1;
		FPreset Preset;
	};
	TArray<FCar> List;
	int32 Skipped = 0, NotOccupied = 0;
	TSet<int32> Taken;
	for (size_t I = 0; I < SlotList.Size(); ++I)
	{
		const Twin::JValue& Entry = SlotList[I];
		const std::string& State = Entry["state"].AsStr();
		if (!State.empty() && State != "occupied")
		{
			++NotOccupied;                                  // 오는 중인 칸 (reserved) 은 세우지 않는다
			continue;
		}
		FCar Car;
		Car.Slot = VehicleLog.FindSlot(Entry["slot"].AsStr());
		Car.Preset.Vin = Entry["vin"].AsStr();
		if (Car.Slot < 0 || Taken.Contains(Car.Slot) || Car.Preset.Vin.empty())
		{
			++Skipped;
			continue;
		}
		const std::unordered_map<std::string, const Twin::JValue*>::const_iterator Found = ByVin.find(Car.Preset.Vin);
		const Twin::JValue* Info = Found == ByVin.end() ? nullptr : Found->second;
		if (Info)
		{
			Car.Preset.Region = (*Info)["region"].AsStr();
			Car.Preset.Ship = (*Info)["ship"].AsStr();
			Car.Preset.Seq = (*Info)["seq"].Type == Twin::JValue::Number ? static_cast<int64>((*Info)["seq"].Num) : MIN_int64;
			if ((*Info)["plan_off_s"].Type == Twin::JValue::Number)
			{
				Car.Preset.OffS = (*Info)["plan_off_s"].Num;
			}
			const Twin::FPlanRow* Row = bSimMode && (*Info)["seq"].Type == Twin::JValue::Number ? Plan.FindSeq(static_cast<long long>((*Info)["seq"].Num)) : nullptr;
			for (int32 S = 0; Row && S < Flow.NumSources(); ++S)
			{
				if (Flow.Source(S).Id == Row->Factory)
				{
					Car.Source = S;
					Car.Nth = Row->Nth;
				}
			}
			// 계획서 밖의 차는 VIN 앞 여덟 자리(제조사와 차종)로 만든 공장을 찾는다
			for (int32 S = 1; !Row && S < Flow.NumSources(); ++S)
			{
				const Twin::FYardSource& Src = Flow.Source(S);
				if (!Src.Wmi.empty() && Car.Preset.Vin.rfind(Src.Wmi + Src.Vds, 0) == 0)
				{
					Car.Source = S;
				}
			}
		}
		Taken.Add(Car.Slot);
		List.Add(Car);
	}

	// 2. 공장마다 계획서의 어디부터 이어서 낼지: 시작 상태에 세운 그 공장의 마지막 차 다음. 세운 차가 없으면 next_seq 앞의 줄은 나온 것으로 친다
	const int64 NextSeq = Yard["next_seq"].Type == Twin::JValue::Number ? static_cast<int64>(Yard["next_seq"].Num) : -1;
	if (bSimMode && Plan.Size() > 0)
	{
		TArray<int64> Cut;
		Cut.Init(-1, Flow.NumSources());
		for (const FCar& Car : List)
		{
			if (Car.Nth >= 0)
			{
				Cut[Car.Source] = FMath::Max(Cut[Car.Source], Car.Nth + 1);
			}
		}
		for (int32 S = 0; S < Flow.NumSources(); ++S)
		{
			if (Cut[S] < 0)
			{
				int64 N = 0;
				while (NextSeq >= 0 && Plan.Row(Flow.Source(S).Id, N) && Plan.Row(Flow.Source(S).Id, N)->Seq < NextSeq)
				{
					++N;
				}
				Cut[S] = N;
			}
			if (S == 0)
			{
				PlanBase = SeqOff - Cut[S];                    // EV 공장: 라인을 다음에 나갈 차가 계획서의 그 줄
			}
			else if (SourceFirst.IsValidIndex(S))
			{
				SourceFirst[S] = SourceNext[S] = Cut[S];
			}
		}
	}

	// 3. 세운다. 계획서 밖의 차는 따로 번호를 준다
	const double T = SimTime;
	int64 Extra = 0;
	for (const FCar& Car : List)
	{
		const int64 Sequence = Car.Nth < 0 ? 9 * SourceStride + Extra++ : Car.Source == 0 ? PlanBase + Car.Nth : static_cast<int64>(Car.Source) * SourceStride + Car.Nth;
		if (VehicleIndex(Sequence) != INDEX_NONE)
		{
			++Skipped;
			continue;
		}
		const Twin::FYardSlot& Place = VehicleLog.Slots()[static_cast<size_t>(Car.Slot)];
		const int32 Vehicle = ProduceCar(Car.Source, Sequence, Car.Nth, T, Place.X, Place.Y, &Car.Preset);
		if (Vehicle < 0 || !VehicleLog.LineOff(Vehicle, T, Place.X, Place.Y) || !VehicleLog.Park(Vehicle, Car.Slot, T) || !Flow.Preload(Sequence, Car.Slot, T))
		{
			++Skipped;
			continue;
		}
		if (PlanSeqOfVehicle.IsValidIndex(Vehicle) && PlanSeqOfVehicle[Vehicle] == MIN_int64 && Car.Preset.Seq != MIN_int64)
		{
			PlanSeqOfVehicle[Vehicle] = Car.Preset.Seq;          // 계획서 밖의 차도 파일의 seq 를 그대로 쓴다
		}
		if (Car.Preset.OffS.IsSet())
		{
			PresetOff.Add(Vehicle, Car.Preset.OffS.GetValue());
		}
		++Preloaded;
	}
	// 3. 이미 사용 불가인 칸: {zone, columns:[처음 열, 끝 열], until_s} (until_s 가 null 이면 끝까지)
	const Twin::JValue& ClosedList = Yard["closed_slots"];
	const double BaseS = Root["base_s"].AsNum(SimTime);
	int32 NumClosed = 0;
	for (size_t I = 0; I < ClosedList.Size(); ++I)
	{
		const Twin::JValue& Entry = ClosedList[I];
		const std::string Zone = Entry["zone"].AsStr();
		const int32 C0 = static_cast<int32>(Entry["columns"][static_cast<size_t>(0)].AsNum(-1.0));
		const int32 C1 = static_cast<int32>(Entry["columns"][static_cast<size_t>(1)].AsNum(C0));
		TArray<int32> Slots;
		for (int32 S = 0; S < static_cast<int32>(VehicleLog.Slots().size()); ++S)
		{
			const Twin::FYardSlot& Slot = VehicleLog.Slots()[static_cast<size_t>(S)];
			if (Slot.Zone == Zone && Slot.Column >= C0 && Slot.Column <= C1)
			{
				Slots.Add(S);
			}
		}
		if (Slots.IsEmpty())
		{
			continue;
		}
		const double Until = Entry["until_s"].Type == Twin::JValue::Number ? SimTime + Entry["until_s"].Num - BaseS : -1.0;
		if (Until >= 0.0 && Until <= SimTime)
		{
			continue;
		}
		Flow.SetClosed(std::vector<int>(Slots.GetData(), Slots.GetData() + Slots.Num()), true);
		if (Until >= 0.0)
		{
			FOps Op;
			Op.Kind = 0;
			Op.T = Until;
			Op.Slots = Slots;
			AddOps(Op);
		}
		NumClosed += Slots.Num();
	}
	UE_LOG(LogTitanic, Display, TEXT("시작 상태 %s: %d대를 세워 두고 시작합니다 (건너뜀 %d, 오는 중이라 뺀 칸 %d, 사용 불가 %d칸, next_seq %lld)."),
		*FPaths::GetCleanFilename(Path), Preloaded, Skipped, NotOccupied, NumClosed, NextSeq);
}

double ATwinFactory::ClosedUntil(int32 Slot) const
{
	for (const FOps& Op : Ops)
	{
		if (Op.Kind == 0 && Op.Slots.Contains(Slot))
		{
			return Op.T;
		}
	}
	return -1.0;
}

double ATwinFactory::ShipLoadStart(int32 Ship) const
{
	if (Ship < 0 || Ship >= static_cast<int32>(Sailing.Ships().size()))
	{
		return -1.0;
	}
	const Twin::FSailing& S = Sailing.Ships()[static_cast<size_t>(Ship)];
	return FMath::Max(StartTime, S.LoadStart >= 0.0 ? S.LoadStart : S.Departure - LoadLeadHours * 3600.0);
}

void ATwinFactory::ShipProgress(int32 Ship, int32& Queued, int32& Loaded, double& LastLoaded) const
{
	Queued = Loaded = 0;
	LastLoaded = -1.0;
	if (!ShipCars.IsValidIndex(Ship))
	{
		return;
	}
	for (const int64 Sequence : ShipCars[Ship])
	{
		++Queued;
		const Twin::FVehicleRecord* R = RecordOf(Sequence);
		if (R && R->bLoaded)
		{
			++Loaded;
			LastLoaded = FMath::Max(LastLoaded, R->TLoaded);
		}
	}
}

bool ATwinFactory::PumpRelocations(double T)
{
	if (Flow.NumRelocQueued() == 0)
	{
		return false;
	}
	std::vector<Twin::FYardEvent> Added;
	Flow.PumpRelocations(T, Added);
	AddYardEvents(Added);
	if (Flow.NumRelocQueued() == 0)
	{
		UE_LOG(LogTitanic, Display, TEXT("재배치 목록을 마쳤습니다 (시각 %.0f s): 옮김 %d대, 건너뜀 %d줄 (칸을 떠남 %d, 옮길 칸이 참 %d, 다른 주차장 %d, 오래 막힘 %d, 사용 불가 %d)"),
			T, Flow.NumRelocated(), Flow.NumRelocSkipped(), Flow.RelocSkipWhy(0), Flow.RelocSkipWhy(1), Flow.RelocSkipWhy(2), Flow.RelocSkipWhy(3), Flow.RelocSkipWhy(4));
	}
	return !Added.empty();
}

bool ATwinFactory::NextSourceCar(int32 Source, int64& OutNth, double& OutT) const
{
	if (!SourceNext.IsValidIndex(Source))
	{
		return false;
	}
	OutNth = SourceNext[Source];
	const FSourceDelay* Delay = SourceDelays.IsValidIndex(Source) ? &SourceDelays[Source] : nullptr;
	if (Delay && OutNth >= Delay->From && OutNth < Delay->To)
	{
		OutNth = Delay->To;                                 // 늦게 나올 차는 건너뛰고 다음 차가 제때 나온다
	}
	// 계획서에 없는 차는 나오지 않는다. 그 차의 어림 시각이 늦은 차보다 앞서면 늦은 차가 끝내 나오지 못한다
	const auto Planned = [this, Source](int64 Nth) { return !bSimMode || Plan.Row(Flow.Source(Source).Id, Nth) != nullptr; };
	OutT = Planned(OutNth) ? SourceTime(Source, OutNth) : TNumericLimits<double>::Max();
	if (Delay && Delay->Next < Delay->To && Planned(Delay->Next))
	{
		const double Late = SourceTime(Source, Delay->Next) + Delay->DelayS;
		if (Late <= OutT)
		{
			OutNth = Delay->Next;
			OutT = Late;
		}
	}
	return true;
}

void ATwinFactory::CloseSlots(const TArray<int32>& Slots, double From, double Until)
{
	if (!bReady || Slots.IsEmpty())
	{
		return;
	}
	const double Now = OpsTime();
	if (From > Now)
	{
		Touch();
		FOps Op;                                            // 시작 시각에 막는다. 그 전에는 꺼내 옮길 수 있다
		Op.Kind = 2;
		Op.T = From;
		Op.Slots = Slots;
		Op.Until = Until;
		AddOps(Op);
		UE_LOG(LogTitanic, Display, TEXT("사용 불가 예정: %d칸 (시각 %.0f s 부터)"), Slots.Num(), From);
		return;
	}
	SyncForOps();
	Touch();
	Flow.SetClosed(std::vector<int>(Slots.GetData(), Slots.GetData() + Slots.Num()), true);
	if (Until >= 0.0)
	{
		FOps Op;
		Op.Kind = 0;
		Op.T = Until;
		Op.Slots = Slots;
		AddOps(Op);
	}
	UE_LOG(LogTitanic, Display, TEXT("사용 불가: %d칸 (시각 %.0f s 부터 %s)"), Slots.Num(), Now, Until >= 0.0 ? *FString::Printf(TEXT("%.0f s 까지"), Until) : TEXT("끝까지"));
}

void ATwinFactory::SetAmrDown(const TArray<int32>& Pairs, double From, double Until)
{
	if (!bReady || !Flow.IsReady())
	{
		return;
	}
	const double Now = OpsTime();
	if (From > Now)
	{
		Touch();
		FOps Op;
		Op.Kind = 3;
		Op.T = From;
		Op.Slots = Pairs;
		Op.Until = Until;
		AddOps(Op);
		UE_LOG(LogTitanic, Display, TEXT("AMR 고장 예정: %d조 (시각 %.0f s 부터)"), Pairs.Num(), From);
		return;
	}
	SyncForOps();
	Touch();
	const double End = Until >= 0.0 ? Until : Now + 30.0 * 86400.0;
	int32 Done = 0;
	for (const int32 Pair : Pairs)
	{
		if (Pair < 0 || Pair >= Flow.NumPairs() || Flow.IsPairDown(Pair, Now))
		{
			continue;
		}
		// 그 인계 구역에 일할 조가 하나는 남아야 한다
		int32 Up = 0;
		for (int32 P = 0; P < Flow.NumPairs(); ++P)
		{
			Up += P != Pair && Flow.PairHubId(P) == Flow.PairHubId(Pair) && !Flow.IsPairDown(P, Now) ? 1 : 0;
		}
		if (Up == 0)
		{
			continue;
		}
		Flow.SetPairDown(Pair, Now, End);
		++Done;
	}
	UE_LOG(LogTitanic, Display, TEXT("AMR 고장: %d조 (시각 %.0f s 부터 %.0f s 까지)"), Done, Now, End);
}

bool ATwinFactory::DelaySource(int32 Source, int32 Count, double DelayS, double From)
{
	if (!bReady || Source <= 0 || Source >= Flow.NumSources() || !SourceDelays.IsValidIndex(Source) || Count <= 0 || DelayS <= 0.0)
	{
		return false;                                       // EV 공장은 라인 모습과 묶여 있어 늦출 수 없다
	}
	if (From > OpsTime())
	{
		Touch();
		FOps Op;                                            // 시작 시각 뒤에 나오는 첫 Count 대
		Op.Kind = 4;
		Op.T = From;
		Op.Ship = Source;
		Op.Count = Count;
		Op.DelayS = DelayS;
		AddOps(Op);
		UE_LOG(LogTitanic, Display, TEXT("출고 지연 예정: %s 의 %d대 (시각 %.0f s 부터)"), UTF8_TO_TCHAR(Flow.Source(Source).Id.c_str()), Count, From);
		return true;
	}
	SyncForOps();
	Touch();
	FSourceDelay& Delay = SourceDelays[Source];
	if (Delay.Next < Delay.To)
	{
		return false;                                       // 앞선 지연이 아직 다 나오지 않았다
	}
	Delay.From = Delay.Next = SourceNext[Source];
	// 계획서에 남은 차까지만. 넘게 잡으면 지연이 끝나지 않아 그 공장을 다시 늦출 수 없다
	Delay.To = Delay.From + (bSimMode ? FMath::Clamp<int64>(static_cast<int64>(Plan.Size(Flow.Source(Source).Id)) - Delay.From, 0, Count) : Count);
	Delay.DelayS = DelayS;
	UE_LOG(LogTitanic, Display, TEXT("출고 지연: %s 의 다음 %d대가 %.0f 초 늦게 나옵니다."), UTF8_TO_TCHAR(Flow.Source(Source).Id.c_str()), static_cast<int32>(Delay.To - Delay.From), DelayS);
	return true;
}

bool ATwinFactory::HasSourceDelay(int32 Source) const
{
	return (SourceDelays.IsValidIndex(Source) && SourceDelays[Source].Next < SourceDelays[Source].To)
		|| Ops.ContainsByPredicate([Source](const FOps& Op) { return Op.Kind == 4 && Op.Ship == Source; });
}

bool ATwinFactory::IsDelayed(int64 Sequence) const
{
	const int32 Source = Sequence > 0 ? static_cast<int32>(Sequence / SourceStride) : 0;
	const int64 Nth = Sequence % SourceStride;
	return Source > 0 && SourceDelays.IsValidIndex(Source) && Nth >= SourceDelays[Source].From && Nth < SourceDelays[Source].To;
}

int32 ATwinFactory::QueueRelocations(const std::vector<Twin::FYardRelocation>& List)
{
	if (!bReady || !Flow.IsReady())
	{
		return 0;
	}
	UpdateVehicleLog();
	Touch();
	const int32 Added = Flow.QueueRelocations(List, SimTime);
	UE_LOG(LogTitanic, Display, TEXT("재배치 목록: %d줄 가운데 %d줄을 받았습니다."), static_cast<int32>(List.size()), Added);
	return Added;
}

bool ATwinFactory::SetRobotSplit(const FString& Hub, int32 Park, int32 Reloc)
{
	const int H = bReady && Flow.IsReady() ? Flow.HubIndex(TCHAR_TO_UTF8(*Hub)) : -1;
	if (H < 0)
	{
		return false;
	}
	SyncForOps();
	Touch();
	Flow.SetPairSplit(H, Park, Reloc);
	UE_LOG(LogTitanic, Display, TEXT("로봇 배분 %s: %d조 가운데 주차 %d조%s, 재배치 전용 %d조, 나머지 선적 (시각 %.0f s)"), *Hub, Flow.HubPairs(H), Flow.HubParkPairs(H),
		Park < 0 ? TEXT("(기본 규칙)") : TEXT(""), Flow.HubRelocPairs(H), OpsTime());
	return true;
}

void ATwinFactory::HoldSlots(const TArray<int32>& Slots)
{
	if (bReady && Flow.IsReady() && !Slots.IsEmpty())
	{
		SyncForOps();
		Touch();
		Flow.SetNoPark(std::vector<int>(Slots.GetData(), Slots.GetData() + Slots.Num()), true);
		UE_LOG(LogTitanic, Display, TEXT("사용 불가 예정 %d칸에는 지금부터 새 차를 세우지 않습니다 (시각 %.0f s)"), Slots.Num(), OpsTime());
	}
}

void ATwinFactory::ClearRobotSplit()
{
	if (bReady && Flow.IsReady())
	{
		SyncForOps();
		Touch();
		Flow.ClearPairSplit();
		Flow.ClearNoPark();
	}
}

int32 ATwinFactory::AddSlotOverrides(const TMap<FString, int32>& ByVin)
{
	Touch();
	int32 Added = 0;
	for (const TPair<FString, int32>& It : ByVin)
	{
		const int32 Vehicle = VehicleLog.FindVehicle(TCHAR_TO_UTF8(*It.Key));
		if (Vehicle >= 0 && VehicleLog.Vehicles()[static_cast<size_t>(Vehicle)].State != Twin::EVehicleState::OnLine)
		{
			continue;                                       // 이미 공장을 나와 칸이 정해진 차
		}
		Overrides.Add(It.Key, It.Value);
		++Added;
	}
	return Added;
}

int ATwinFactory::FOverridePlanner::ChooseSlot(const Twin::FParkingRequest& Request, const Twin::FYardFlow& Yard)
{
	if (Owner)
	{
		int32 Slot = INDEX_NONE;
		if (Owner->Overrides.RemoveAndCopyValue(UTF8_TO_TCHAR(Request.Vin.c_str()), Slot))
		{
			if (Yard.CanPark(Slot))
			{
				return Slot;
			}
			++Owner->OverrideMisses;
		}
	}
	return Inner ? Inner->ChooseSlot(Request, Yard) : -1;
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
	int32 Bad = 0, Checked = 0, Traced = 0;
	const double Takt = Scene.Takt();
	// 배치 자료의 시각으로 본다 (생산 속도를 곱하기 전)
	const double Times[] = {0.0, Takt * 0.13, Takt * 0.37, Takt * 0.5, Takt * 0.71, Takt * 0.93, Takt * 7.25, LineTime()};
	bool bStatics = true;
	for (const double Time : Times)
	{
		Scene.Evaluate(Time, Frame, false);
		Apply();
		Bad += VerifyFrame(Time, bStatics, Checked, Traced);
		bStatics = false;
	}

	Scene.Evaluate(LineTime(), Frame, false);
	for (FSlotView& View : Views)
	{
		View.bPainted = false;
	}
	Apply();
	UE_LOG(LogTitanic, Display, TEXT("검증 완료: 위치 %d건, 충돌체 트레이스 %d건 확인, 어긋남 %d건"), Checked, Traced, Bad);
	if (GEngine)
	{
		GEngine->AddOnScreenDebugMessage(INDEX_NONE, 8.0f, Bad == 0 ? FColor::Green : FColor::Red,
			FString::Printf(TEXT("검증: %d건 확인, 어긋남 %d건"), Checked, Bad));
	}
	return Bad;
}

bool ATwinFactory::SetSimulation(bool bOn)
{
	if (!bReady)
	{
		return false;
	}
	Plan.Clear();
	Assignment.Clear();
	if (bOn)
	{
		std::string Text, Error;
		FString ReadError;
		const FString PlanFile = FString(SimFolder) / TEXT("production_plan.csv");
		if (!TwinData::LoadText(PlanFile, Text, ReadError) || !Plan.Parse(Text, Error))
		{
			UE_LOG(LogTitanic, Error, TEXT("시뮬레이션을 켜지 못했습니다. 생산계획서: %s%s"), *ReadError, UTF8_TO_TCHAR(Error.c_str()));
			bOn = false;
		}
		else if (TwinData::LoadText(FString(SimFolder) / TEXT("parking_assignment.csv"), Text, ReadError))
		{
			if (!Assignment.Parse(Text, VehicleLog, Error))
			{
				UE_LOG(LogTitanic, Warning, TEXT("배치 결과를 쓰지 못해 기본 규칙으로 세웁니다: %s"), UTF8_TO_TCHAR(Error.c_str()));
			}
		}
	}
	const bool bChanged = bOn != bSimMode;
	bSimMode = bOn;
	// 시뮬레이션은 빈 야적장에서 시작한다. 계획서의 첫 줄이 지금 라인에서 가장 먼저 나갈 차다.
	BeginRecording(bSimMode ? 0 : WarmStartCars);
	UE_LOG(LogTitanic, Display, TEXT("%s"), *GetSimulationStatus());
	return bChanged || bOn;
}

void ATwinFactory::SetDigitalView(bool bOn, bool bInstant)
{
	if (Digital.IsValid())
	{
		Digital->Set(bOn, bInstant);
	}
}

bool ATwinFactory::IsDigitalView() const
{
	return Digital.IsValid() && Digital->IsOn();
}

bool ATwinFactory::IsDigitalChanging() const
{
	return Digital.IsValid() && Digital->IsChanging();
}

void ATwinFactory::SetProductionTakt(double Seconds)
{
	if (!bReady)
	{
		return;
	}
	const double Takt = FMath::Clamp(Seconds, 60.0, 240.0);
	if (FMath::IsNearlyEqual(Takt, GetTakt(), 1e-6))
	{
		return;
	}
	// 라인 위의 모습이 튀지 않게 배치 자료 기준 시각은 그대로 두고, 그 시각이 흐르는 빠르기만 바꾼다
	const double Line = LineTime();
	Scene.SetRate(Scene.Takt() / Takt);
	SimTime = Line / Scene.Rate();
	Flow.SetTakt(Takt);
	BeginRecording(bSimMode ? 0 : WarmStartCars);
	UE_LOG(LogTitanic, Display, TEXT("생산 속도: %.0f 초에 한 대 (시간당 %.0f대)"), Takt, 3600.0 / Takt);
}

void ATwinFactory::StepProductionTakt(int32 Step)
{
	static const double Choices[] = {240.0, 180.0, 120.0, 90.0, 75.0, 60.0};
	const int32 Count = UE_ARRAY_COUNT(Choices);
	int32 Near = 0;
	for (int32 I = 1; I < Count; ++I)
	{
		if (FMath::Abs(Choices[I] - GetTakt()) < FMath::Abs(Choices[Near] - GetTakt()))
		{
			Near = I;
		}
	}
	SetProductionTakt(Choices[FMath::Clamp(Near + Step, 0, Count - 1)]);
}

FString ATwinFactory::GetSimulationStatus() const
{
	const int32 Parked = YardView.IsValid() ? YardView->NumParked() : 0;
	const int32 Moving = YardView.IsValid() ? YardView->NumMoving() : 0;
	FString Loading;
	if (Flow.NumLoads() > 0 || Flow.NumQueued() > 0)
	{
		Loading = FString::Printf(TEXT("\n선적%s: 배에 세운 차 %d대 (두 척 자리 %d), 남은 차 %d대, 옮겨 세움 %d회"), Flow.IsLoading(SimTime) ? TEXT(" 중") : TEXT(" 끝"),
			Flow.NumAboard(SimTime), Flow.NumDeckSlots(), Flow.NumQueued() + Flow.NumLoads() - Flow.NumAboard(SimTime), Flow.NumRehandles());
		if (Flow.NumVoyages() > 0)
		{
			Loading += FString::Printf(TEXT(", 출항 %d회"), Flow.NumVoyages());
		}
		if (Flow.NumOutOfOrder() > 0)
		{
			Loading += FString::Printf(TEXT(", 차례 어김 %d대"), Flow.NumOutOfOrder());
		}
	}
	if (!bSimMode)
	{
		return FString::Printf(TEXT("실시간: 이송 중 %d대, 야적장 주차 %d / %d칸"), Moving, Parked, static_cast<int32>(VehicleLog.Slots().size())) + Loading;
	}
	int64 Sent = FMath::Clamp<int64>(SeqOff - PlanBase, 0, static_cast<int64>(Plan.Size("EV")));
	for (int32 S = 1; S < SourceNext.Num(); ++S)
	{
		Sent += SourceNext[S];
	}
	const int32 Out = static_cast<int32>(Sent);
	FString Text = FString::Printf(TEXT("시뮬레이션: 계획 %d대 중 출고 %d대, 이송 중 %d대, 주차 %d대"), static_cast<int32>(Plan.Size()), Out, Moving, Parked);
	if (Assignment.Size() > 0)
	{
		Text += FString::Printf(TEXT(", 배치 결과 %d건 (적용 %d, 막힘 %d, 없음 %d)"), static_cast<int32>(Assignment.Size()),
			Assignment.NumUsed(), Assignment.NumRejected(), Assignment.NumMissing());
	}
	else
	{
		Text += TEXT(", 배치 결과 없음 (기본 규칙)");
	}
	return Text + Loading;
}

void ATwinFactory::CollectLabels(const FVector& Eye, float Range, int32 MaxCount, TArray<FTwinLabel>& Out) const
{
	Out.Reset();
	if (!bReady || !bShowLabels)
	{
		return;
	}
	const auto Add = [this, &Eye, Range, &Out](int64 Sequence, double X, double Y, double Z)
	{
		const FVector At = TwinData::ToPoint(X, Y, Z + LabelHeight);
		const float Distance = static_cast<float>(FVector::Dist(Eye, At));
		const Twin::FVehicleRecord* Record = Distance <= Range ? RecordOf(Sequence) : nullptr;
		if (Record)
		{
			FTwinLabel& Label = Out.AddDefaulted_GetRef();
			Label.World = At;
			Label.Vin = UTF8_TO_TCHAR(Record->Vin.c_str());
			Label.Region = UTF8_TO_TCHAR(Record->Region.c_str());
			Label.Distance = Distance;
		}
	};
	const double T = LineTime();
	for (int32 Car = 0; Car < Cars.Num() && Car < CarSeq.Num(); ++Car)
	{
		if (Scene.VehicleOnLine(Car, T))
		{
			const Twin::FMat4& Root = Frame.Roots[static_cast<size_t>(Cars[Car])];
			Add(CarSeq[Car], Root.M[0][3], Root.M[1][3], Root.M[2][3]);
		}
	}
	for (const Twin::FYardCarState& Car : YardFrame.Cars)
	{
		if (Car.bVisible)
		{
			Add(Car.Sequence, Car.X, Car.Y, Car.Z);
		}
	}
	// 칸에 선 차는 많아서 가까운 것만 본다
	const FVector Near = FVector(Eye.X * 0.01, -Eye.Y * 0.01, 0.0);
	const double Reach = Range * 0.01;
	if (Flow.IsReady())
	{
		std::vector<Twin::FYardParked> Parked;
		Flow.Parked(SimTime, Parked);
		for (const Twin::FYardParked& P : Parked)
		{
			if (FMath::Abs(P.X - Near.X) < Reach && FMath::Abs(P.Y - Near.Y) < Reach && RecordOf(P.Sequence))
			{
				Add(P.Sequence, P.X, P.Y, P.Z);
			}
		}
	}
	Out.Sort([](const FTwinLabel& A, const FTwinLabel& B) { return A.Distance < B.Distance; });
	if (Out.Num() > MaxCount)
	{
		Out.SetNum(MaxCount);
	}
}

void ATwinFactory::EachVehicle(TFunctionRef<bool(int64, double, double, double, double)> Visit) const
{
	if (!bReady)
	{
		return;
	}
	const double T = LineTime();
	for (int32 Car = 0; Car < Cars.Num() && Car < CarSeq.Num(); ++Car)
	{
		if (Scene.VehicleOnLine(Car, T) && RecordOf(CarSeq[Car]))
		{
			const Twin::FMat4& Root = Frame.Roots[static_cast<size_t>(Cars[Car])];
			if (!Visit(CarSeq[Car], Root.M[0][3], Root.M[1][3], Root.M[2][3], FMath::RadiansToDegrees(FMath::Atan2(Root.M[1][0], Root.M[0][0]))))
			{
				return;
			}
		}
	}
	for (const Twin::FYardCarState& Car : YardFrame.Cars)
	{
		if (Car.bVisible && RecordOf(Car.Sequence) && !Visit(Car.Sequence, Car.X, Car.Y, Car.Z, Car.Yaw))
		{
			return;
		}
	}
	if (Flow.IsReady())
	{
		std::vector<Twin::FYardParked> Parked;
		Flow.Parked(SimTime, Parked);
		for (const Twin::FYardParked& P : Parked)
		{
			if (RecordOf(P.Sequence) && !Visit(P.Sequence, P.X, P.Y, P.Z, P.Yaw))
			{
				return;
			}
		}
	}
}

bool ATwinFactory::PickVehicle(const FVector& Origin, const FVector& Direction, double MaxDistance, int64& OutSequence) const
{
	double Best = MaxDistance;
	bool bFound = false;
	EachVehicle([&](int64 Sequence, double X, double Y, double Z, double Yaw)
	{
		// 차체를 감싸는 상자와 시선이 만나는지 차의 좌표에서 본다
		const FVector Center = TwinData::ToPoint(X, Y, Z + PickHalf.Z * 0.01);
		if (FVector::DistSquared(Center, Origin) > FMath::Square(Best + 400.0))
		{
			return true;
		}
		const FRotator Facing(0.0, -Yaw, 0.0);
		const FVector O = Facing.UnrotateVector(Origin - Center), D = Facing.UnrotateVector(Direction);
		double Near = 0.0, Far = Best;
		for (int32 Axis = 0; Axis < 3; ++Axis)
		{
			if (FMath::Abs(D[Axis]) < 1e-9)
			{
				if (FMath::Abs(O[Axis]) > PickHalf[Axis])
				{
					return true;
				}
				continue;
			}
			double A = (-PickHalf[Axis] - O[Axis]) / D[Axis], B = (PickHalf[Axis] - O[Axis]) / D[Axis];
			if (A > B)
			{
				Swap(A, B);
			}
			Near = FMath::Max(Near, A);
			Far = FMath::Min(Far, B);
			if (Near > Far)
			{
				return true;
			}
		}
		Best = Near;
		OutSequence = Sequence;
		bFound = true;
		return true;
	});
	return bFound;
}

bool ATwinFactory::VehiclePose(int64 Sequence, FVector& OutCenter, double& OutYaw) const
{
	bool bFound = false;
	EachVehicle([&](int64 Other, double X, double Y, double Z, double Yaw)
	{
		if (Other != Sequence)
		{
			return true;
		}
		OutCenter = TwinData::ToPoint(X, Y, Z + PickHalf.Z * 0.01);
		OutYaw = -Yaw;
		bFound = true;
		return false;
	});
	return bFound;
}

bool ATwinFactory::FindVehicle(const FString& Vin, int32 Where, int64& OutSequence) const
{
	if (!Vin.IsEmpty())
	{
		const int32 Index = VehicleLog.FindVehicle(TCHAR_TO_UTF8(*Vin));
		OutSequence = SeqOfVehicle.IsValidIndex(Index) ? SeqOfVehicle[Index] : MIN_int64;
		return SeqOfVehicle.IsValidIndex(Index);
	}
	bool bFound = false;
	EachVehicle([&](int64 Sequence, double, double, double, double)
	{
		const Twin::EVehicleState State = RecordOf(Sequence)->State;
		const int32 At = State == Twin::EVehicleState::OnLine ? 1 : (State == Twin::EVehicleState::Parked || State == Twin::EVehicleState::Loaded ? 3 : 2);
		if (Where == 0 || Where == At)
		{
			OutSequence = Sequence;
			bFound = true;
		}
		return !bFound;
	});
	return bFound;
}

FString ATwinFactory::DescribeVehicle(int64 Sequence) const
{
	const Twin::FVehicleRecord* Record = RecordOf(Sequence);
	if (!Record)
	{
		return FString();
	}
	const auto Clock = [](double Seconds)
	{
		const int32 Total = FMath::Max(FMath::FloorToInt32(Seconds), 0);
		return FString::Printf(TEXT("%d:%02d:%02d"), Total / 3600, Total / 60 % 60, Total % 60);
	};
	const auto SlotId = [this](int Slot)
	{
		return Slot >= 0 && Slot < static_cast<int>(VehicleLog.Slots().size()) ? FString(UTF8_TO_TCHAR(VehicleLog.Slots()[static_cast<size_t>(Slot)].Id.c_str())) : FString();
	};
	const TCHAR* State = TEXT("선적 완료");
	switch (Record->State)
	{
	case Twin::EVehicleState::OnLine: State = TEXT("조립 라인"); break;
	case Twin::EVehicleState::Finished: State = TEXT("완성 (출구 대기)"); break;
	case Twin::EVehicleState::InTransit: State = TEXT("야적장으로 이송 중"); break;
	case Twin::EVehicleState::Parked: State = TEXT("야적장 주차"); break;
	case Twin::EVehicleState::Loading: State = TEXT("선적 중"); break;
	default: break;
	}
	FString Text = FString::Printf(TEXT("VIN  %s\n차종  %s\n색  %s\n수출 지역  %s\n상태  %s"),
		UTF8_TO_TCHAR(Record->Vin.c_str()), UTF8_TO_TCHAR(Record->Model.c_str()), UTF8_TO_TCHAR(Record->ColorName.c_str()),
		Record->Region.empty() ? TEXT("-") : UTF8_TO_TCHAR(Record->Region.c_str()), State);
	if (Record->Slot >= 0)
	{
		Text += FString::Printf(TEXT("\n주차 칸  %s"), *SlotId(Record->Slot));
	}
	else if (Record->LastSlot >= 0)
	{
		Text += FString::Printf(TEXT("\n섰던 칸  %s"), *SlotId(Record->LastSlot));
	}
	if (!Record->Ship.empty())
	{
		Text += FString::Printf(TEXT("\n운반선  %s"), UTF8_TO_TCHAR(Record->Ship.c_str()));
	}
	else if (!Record->PlanShip.empty())
	{
		Text += FString::Printf(TEXT("\n실을 배  %s"), UTF8_TO_TCHAR(Record->PlanShip.c_str()));
	}
	Text += FString::Printf(TEXT("\n라인 투입  %s"), *Clock(Record->TLineIn));
	if (Record->bLineOff)
	{
		Text += FString::Printf(TEXT("\n완성  %s"), *Clock(Record->TLineOff));
	}
	if (Record->bParked)
	{
		Text += FString::Printf(TEXT("\n주차  %s"), *Clock(Record->TParked));
	}
	if (Record->bLoaded)
	{
		Text += FString::Printf(TEXT("\n선적  %s"), *Clock(Record->TLoaded));
	}
	return Text;
}

void ATwinFactory::FillShipDecks(int32 Keep)
{
	if (!bReady || !Flow.CanLoad())
	{
		return;
	}
	if (Flow.NumLoads() > 0 || Flow.NumAboard(SimTime) > 0)
	{
		UE_LOG(LogTitanic, Warning, TEXT("이미 선적을 시작했습니다. 갑판은 선적 전에만 채울 수 있습니다."));
		return;
	}
	Touch();
	Flow.Prefill(Keep, SimTime);
	UpdateYard();
	UE_LOG(LogTitanic, Display, TEXT("운반선 갑판: 층마다 %d자리를 남기고 채웠습니다 (자리 %d)"), Keep, Flow.NumDeckSlots());
}

int32 ATwinFactory::CheckYard(double Seconds, double Back)
{
	if (!bReady || !Flow.IsReady() || !YardView.IsValid())
	{
		UE_LOG(LogTitanic, Error, TEXT("야적장 점검: 야적장 물류가 준비되지 않았습니다 (플레이 중에 실행하세요)"));
		return -1;
	}
	// 1. 움직이는 것끼리, 움직이는 것과 세워 둔 차 (계산 코드가 본다)
	const double T0 = SimTime - FMath::Max(Flow.MaxJobSpan(), Back), T1 = SimTime + FMath::Max(Seconds, 1.0);
	std::string Report;
	const int32 Moving = Flow.Check(T0, T1, 0.5, Report);
	if (Moving > 0)
	{
		UE_LOG(LogTitanic, Warning, TEXT("%s"), UTF8_TO_TCHAR(Report.c_str()));
	}

	// 2. 움직이는 것과 레벨의 고정물 (엔진의 충돌체로 본다). 바닥에 닿은 것을 겹침으로 세지 않도록 상자를 바닥에서 띄운다.
	const double Lift = 25.0, Shrink = 3.0;
	FCollisionObjectQueryParams Objects;
	Objects.AddObjectTypesToQuery(ECC_WorldStatic);
	Objects.AddObjectTypesToQuery(ECC_WorldDynamic);
	FCollisionQueryParams Params(SCENE_QUERY_STAT(TwinYardCheck), false);
	TArray<const FTwinYardView::FBody*> Bodies;
	TArray<FOverlapResult> Hits;
	TSet<FString> Seen;
	int32 Static = 0, Samples = 0, Queries = 0;
	for (double T = T0; T <= T1; T += 1.0)
	{
		Flow.Evaluate(T, YardFrame);
		YardView->Update(Scene, Flow, YardFrame, T, [this](int64 Sequence) { return ColorOf(Sequence); }, [this](int64 Sequence) { return KindOf(Sequence); });
		UTwinPart::SyncAll();
		Bodies.Reset();
		YardView->Bodies(Bodies);
		++Samples;
		for (const FTwinYardView::FBody* Body : Bodies)
		{
			const ATwinUnit* Unit = Body->Unit.Get();
			const double Top = FMath::Max(Body->HalfSize.Z * 2.0, Lift + 30.0);
			const FVector Half(Body->HalfSize.X - Shrink, Body->HalfSize.Y - Shrink, (Top - Lift) * 0.5);
			const FTransform At = Unit->GetActorTransform();
			const FVector Center = At.TransformPosition(FVector(0.0, 0.0, (Top + Lift) * 0.5));
			Hits.Reset();
			++Queries;
			GetWorld()->OverlapMultiByObjectType(Hits, Center, At.GetRotation(), Objects, FCollisionShape::MakeBox(Half), Params);
			for (const FOverlapResult& Hit : Hits)
			{
				const AActor* Other = Hit.GetActor();
				if (!Other || Other->IsA<ATwinUnit>() || Other->IsA<APawn>())
				{
					continue;                               // 움직이는 것끼리는 1 에서 봤다
				}
				// 땅, 물, 도로는 그 위를 달리는 바닥이다. 비탈에서는 볼록 껍질이 노면보다 솟아 상자에 닿는다.
				const UStaticMeshComponent* Mesh = Cast<UStaticMeshComponent>(Hit.GetComponent());
				const FString MeshName = Mesh && Mesh->GetStaticMesh() ? Mesh->GetStaticMesh()->GetName() : FString();
				if (MeshName.EndsWith(TEXT("__land")) || MeshName.EndsWith(TEXT("__water")) || MeshName.EndsWith(TEXT("__roads")))
				{
					continue;
				}
				++Static;
				// 같은 물체라도 떨어진 곳이면 따로 알린다 (주변 모델은 한 메시가 부지 전체에 걸쳐 있다)
				const FVector Where = Unit->GetActorLocation();
				const FString Key = FString::Printf(TEXT("%s x %s %d %d"), *Unit->UnitId.Left(Unit->UnitId.Find(TEXT(":"))), *MeshName,
					FMath::FloorToInt32(Where.X / 5000.0), FMath::FloorToInt32(Where.Y / 5000.0));
				if (!Seen.Contains(Key) && Seen.Num() < 30)
				{
					Seen.Add(Key);
					const FVector P = Unit->GetActorLocation();
					UE_LOG(LogTitanic, Warning, TEXT("야적장 점검 t=%.0f: %s 가 %s 와 겹침 (%.1f, %.1f, %.1f)"), T, *Unit->UnitId, *MeshName,
						P.X * 0.01, -P.Y * 0.01, P.Z * 0.01);
				}
			}
		}
	}
	UpdateYard();
	UE_LOG(LogTitanic, Display, TEXT("야적장 점검: %.0f s 구간, 차 %d대의 일정, 움직이는 것끼리 겹침 %d건, 고정물과 겹침 %d건 (%d시각, 상자 %d개), 일정 무리 %d건 (주차 %d, 출구 %d, 작업자 %d, 선적·재배치 %d, 셔틀 %d)"),
		T1 - T0, Flow.NumJobs(), Moving, Static, Samples, Queries, Flow.NumLate(), Flow.NumLate(0), Flow.NumLate(1), Flow.NumLate(2), Flow.NumLate(3), Flow.NumLate(4));
	return Moving + Static + Flow.NumLate();
}
