#include "TwinSky.h"

#include "Camera/PlayerCameraManager.h"
#include "Components/VolumetricCloudComponent.h"
#include "Components/DirectionalLightComponent.h"
#include "Components/ExponentialHeightFogComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/SkyLightComponent.h"
#include "Components/SpotLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Core/TwinJson.h"
#include "Engine/DirectionalLight.h"
#include "Engine/ExponentialHeightFog.h"
#include "Engine/PostProcessVolume.h"
#include "Engine/SkyLight.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Titanic.h"
#include "TwinData.h"
#include "TwinFactory.h"

namespace
{
// 밤의 세기. 화면을 보며 맞추는 값이라 콘솔에서 바로 바꿀 수 있게 둔다 (다음 프레임에 반영된다)
TAutoConsoleVariable<float> CVarStep(TEXT("Titanic.Sky.Step"), 60.0f, TEXT("해의 방향을 바꾸는 간격 (시뮬레이션 초). 바뀔 때마다 그림자를 다시 그린다"));
TAutoConsoleVariable<float> CVarMoon(TEXT("Titanic.Sky.Moon"), 0.07f, TEXT("보름달의 밝기 (낮의 해는 8)"));
TAutoConsoleVariable<float> CVarFloor(TEXT("Titanic.Sky.Floor"), 0.45f, TEXT("달이 없는 밤에 남기는 밝기 (보름달에 대한 비율)"));
TAutoConsoleVariable<float> CVarAmbient(TEXT("Titanic.Sky.Ambient"), 3.0f, TEXT("밤에 하늘빛을 키우는 배율"));
TAutoConsoleVariable<float> CVarTwilight(TEXT("Titanic.Sky.Twilight"), 12.0f, TEXT("해가 진 뒤 노을을 키우는 배율"));
TAutoConsoleVariable<float> CVarFog(TEXT("Titanic.Sky.Fog"), 0.012f, TEXT("밤 안개의 밝기 (낮에 대한 비율)"));
TAutoConsoleVariable<float> CVarExposure(TEXT("Titanic.Sky.Exposure"), -2.5f, TEXT("밤에 자동 노출이 밝힐 수 있는 끝 (EV). 낮을수록 밤이 밝다"));
TAutoConsoleVariable<float> CVarGround(TEXT("Titanic.Sky.Ground"), 0.012f, TEXT("등이 비추는 바닥의 밝기 (1 lux 당)"));
TAutoConsoleVariable<float> CVarRoad(TEXT("Titanic.Sky.Road"), 14.0f, TEXT("가로등이 비추는 길의 밝기 배율"));
TAutoConsoleVariable<float> CVarPool(TEXT("Titanic.Sky.Pool"), 2.5f, TEXT("가로등 아래 밝은 자리의 또렷함. 크면 등 아래만 밝고, 작으면 길 전체가 고르다"));
TAutoConsoleVariable<float> CVarRoadMax(TEXT("Titanic.Sky.RoadMax"), 260.0f, TEXT("가로등 아래가 하얗게 날아가지 않게 누르는 끝 밝기"));
TAutoConsoleVariable<float> CVarLowSun(TEXT("Titanic.Sky.LowSun"), 2.2f, TEXT("해가 낮을 때 하늘빛을 키우는 배율. 산그늘에 든 바닥이 새까매지지 않는다"));
TAutoConsoleVariable<float> CVarCloudShadow(TEXT("Titanic.Sky.CloudShadow"), 0.8f, TEXT("밤 구름이 스스로 드리우는 그늘의 길이 (km). 길면 달 옆의 두꺼운 구름 가운데가 검게 뚫려 보인다"));
TAutoConsoleVariable<float> CVarShadow(TEXT("Titanic.Sky.Shadow"), 0.6f, TEXT("등 아래 물체가 바닥에 닿는 그늘의 진하기 0~1. 0 이면 계산하지 않는다"));
TAutoConsoleVariable<float> CVarLens(TEXT("Titanic.Sky.Lens"), 5.0f, TEXT("켜진 등 렌즈의 밝기"));
TAutoConsoleVariable<float> CVarGlow(TEXT("Titanic.Sky.Glow"), 1.0f, TEXT("등 둘레에 번지는 빛의 세기. 0 이면 그리지 않는다"));
TAutoConsoleVariable<float> CVarStars(TEXT("Titanic.Sky.Stars"), 1.0f, TEXT("별의 밝기"));
TAutoConsoleVariable<float> CVarMoonSize(TEXT("Titanic.Sky.MoonSize"), 3.0f, TEXT("달의 지름 (도). 실제는 0.5도이고, 화면에서 무늬가 보이게 키웠다"));
TAutoConsoleVariable<float> CVarMoonGlow(TEXT("Titanic.Sky.MoonGlow"), 0.5f, TEXT("밤에 보는 달 표면의 밝기"));
TAutoConsoleVariable<float> CVarMoonDay(TEXT("Titanic.Sky.MoonDay"), 5.0f, TEXT("낮달을 밤보다 밝게 그리는 배율. 작으면 낮 하늘에 묻힌다"));
TAutoConsoleVariable<float> CVarSunSize(TEXT("Titanic.Sky.SunSize"), 1.0f, TEXT("해의 지름 (도). 실제는 0.53도"));
TAutoConsoleVariable<float> CVarSunGlow(TEXT("Titanic.Sky.SunGlow"), 400.0f, TEXT("해 원반의 밝기"));
TAutoConsoleVariable<float> CVarDusk(TEXT("Titanic.Sky.Dusk"), 1.1f, TEXT("해가 낮을 때 노출을 낮추는 정도 (EV). 하늘이 하얗게 날아가지 않고 노을 색이 남는다"));
TAutoConsoleVariable<int32> CVarLights(TEXT("Titanic.Sky.Lights"), 0, TEXT("카메라 가까이의 등에 켜는 실제 빛의 수 (그림자 없음). 기본 0. 비교용"));

const double SkyRadius = 3.0e7;                            // 하늘 반지름 300 km. 디지털 보기는 30 km 너머를 지운다
const float SunsetAltitude = -0.833f;                      // 해의 위 가장자리가 지평선에 닿는 고도
const TCHAR* const NightPath = TEXT("/Game/Materials/");

float Smooth(double From, double To, double X)
{
	const double T = FMath::Clamp((X - From) / (To - From), 0.0, 1.0);
	return static_cast<float>(T * T * (3.0 - 2.0 * T));
}

// 공기를 지나며 붉어지고 어두워진 정도. 높이 뜨면 흰색, 지평선에서는 주황색이다 (가장 두꺼운 곳은 눌러서 새까매지지 않게 한다)
FLinearColor Through(double Altitude)
{
	const double High = FMath::Max(Altitude, -0.8);
	double Air = 1.0 / (FMath::Sin(FMath::DegreesToRadians(High)) + 0.15 * FMath::Pow(High + 3.885, -1.253));       // 천정을 1로 본 공기의 두께
	Air = Air / (1.0 + Air / 16.0) - 0.94;
	return FLinearColor(FMath::Exp(-0.10 * Air), FMath::Exp(-0.18 * Air), FMath::Exp(-0.34 * Air));
}

// 먼 곳을 덮는 안개의 색. 해의 고도를 따라 낮의 푸른 회색 -> 금빛 -> 분홍 -> 짙은 파랑 -> 밤
FLinearColor Haze(float High, const FLinearColor& Day, const FLinearColor& Dark)
{
	struct FKey { float Key; FLinearColor Value; };
	const FKey Keys[] = {{12.0f, Day}, {6.0f, FLinearColor(0.33f, 0.29f, 0.25f)}, {2.0f, FLinearColor(0.17f, 0.115f, 0.085f)}, {-1.0f, FLinearColor(0.065f, 0.042f, 0.042f)},
		{-3.0f, FLinearColor(0.030f, 0.032f, 0.052f)}, {-6.0f, FLinearColor(0.010f, 0.014f, 0.026f)}, {-9.0f, Dark}};
	for (int32 I = 0; I < UE_ARRAY_COUNT(Keys); ++I)
	{
		if (High >= Keys[I].Key)
		{
			return I == 0 ? Keys[0].Value : FMath::Lerp(Keys[I].Value, Keys[I - 1].Value, (High - Keys[I].Key) / (Keys[I - 1].Key - Keys[I].Key));
		}
	}
	return Dark;
}

UStaticMesh* LoadMesh(const TCHAR* Name)
{
	UStaticMesh* Mesh = LoadObject<UStaticMesh>(nullptr, *TwinData::MeshObjectPath(Name));
	if (!Mesh)
	{
		UE_LOG(LogTitanic, Warning, TEXT("메시 %s 가 없습니다. Titanic.Build night 를 실행하세요."), Name);
	}
	return Mesh;
}

UMaterialInstanceDynamic* LoadSkin(const TCHAR* Name, UObject* Outer)
{
	UMaterialInterface* Base = LoadObject<UMaterialInterface>(nullptr, *FString::Printf(TEXT("%s%s.%s"), NightPath, Name, Name));
	if (!Base)
	{
		UE_LOG(LogTitanic, Warning, TEXT("재질 %s 가 없습니다. Titanic.Build night 를 실행하세요."), Name);
		return nullptr;
	}
	return UMaterialInstanceDynamic::Create(Base, Outer);
}

// 빛과 그림자, 다른 빛 계산에 끼지 않는 면 (하늘, 렌즈, 번지는 빛)
void OnlyLook(UPrimitiveComponent* Part)
{
	Part->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Part->SetCanEverAffectNavigation(false);
	Part->SetCastShadow(false);
	Part->bAffectDynamicIndirectLighting = false;
	Part->bAffectDistanceFieldLighting = false;
	Part->bVisibleInRayTracing = false;
	Part->bVisibleInReflectionCaptures = false;
	Part->bVisibleInRealTimeSkyCaptures = false;
	Part->bReceivesDecals = false;
}

// Titanic.Sky 12      하늘만 낮 12시로 (시뮬레이션은 그대로)
// Titanic.Sky noon | dusk | midnight | dawn
// Titanic.Sky auto    시뮬레이션 시각을 따른다
FAutoConsoleCommandWithWorldAndArgs GCmdSky(
	TEXT("Titanic.Sky"), TEXT("하늘의 시각만 바꾼다. 인자: 0~24 | noon | dusk | midnight | dawn | auto"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		UTwinSkySubsystem* Sky = World ? World->GetSubsystem<UTwinSkySubsystem>() : nullptr;
		if (!Sky)
		{
			return;
		}
		if (Args.Num() > 0)
		{
			const TPair<const TCHAR*, double> Names[] = {{TEXT("auto"), -1.0}, {TEXT("noon"), 12.5}, {TEXT("dusk"), 18.55}, {TEXT("midnight"), 24.0}, {TEXT("dawn"), 5.85}};
			double Hour = FCString::Atod(*Args[0]);
			bool bKnown = Args[0].IsNumeric();
			for (const TPair<const TCHAR*, double>& Name : Names)
			{
				if (Args[0].Equals(Name.Key, ESearchCase::IgnoreCase))
				{
					Hour = Name.Value;
					bKnown = true;
				}
			}
			if (!bKnown)
			{
				UE_LOG(LogTitanic, Warning, TEXT("Titanic.Sky: 모르는 시각 %s"), *Args[0]);
				return;
			}
			Sky->SetHour(Hour);
		}
		const Twin::FSkyNow& Now = Sky->GetSky();
		UE_LOG(LogTitanic, Display, TEXT("하늘 %s: 해 방위 %.1f 고도 %.1f, 달 방위 %.1f 고도 %.1f 밝은 부분 %.0f%%, 밤 %.2f, 등 %.2f"),
			Sky->GetHour() < 0.0 ? TEXT("자동") : *FString::Printf(TEXT("%.2f시"), Sky->GetHour()),
			Now.Sun.Azimuth(), Now.Sun.Altitude(), Now.Moon.Azimuth(), Now.Moon.Altitude(), Now.MoonLit * 100.0, Sky->GetNight(), Sky->GetLamps());
	}));
}

TStatId UTwinSkySubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UTwinSkySubsystem, STATGROUP_Tickables);
}

FVector UTwinSkySubsystem::Facing(const Twin::FSkyDir& Dir) const
{
	// 공장 +X 의 방위가 Bearing 이고 언리얼의 yaw 는 위에서 봐서 시계 방향이다. 방위 A 는 yaw A - Bearing 이 된다
	const double C = FMath::Cos(FMath::DegreesToRadians(Bearing)), S = FMath::Sin(FMath::DegreesToRadians(Bearing));
	return FVector(Dir.N * C + Dir.E * S, Dir.E * C - Dir.N * S, Dir.U);
}

void UTwinSkySubsystem::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);
	for (TActorIterator<ATwinFactory> It(&InWorld); It; ++It)
	{
		Factory = *It;
		break;
	}
	for (TActorIterator<ADirectionalLight> It(&InWorld); It && !Sun; ++It)
	{
		Sun = *It;
	}
	for (TActorIterator<ASkyLight> It(&InWorld); It && !Ambient; ++It)
	{
		Ambient = *It;
	}
	for (TActorIterator<AExponentialHeightFog> It(&InWorld); It && !Fog; ++It)
	{
		Fog = *It;
	}
	if (!Factory.IsValid() || !Sun)
	{
		return;                                             // 공장 레벨이 아니다
	}
	const UTwinSkySettings* Settings = GetDefault<UTwinSkySettings>();
	Epoch = Twin::SkyDays(Settings->Year, Settings->Month, Settings->Day, 0.0, Settings->Zone);

	FString Error;
	std::string Text, JsonError;
	Twin::JValue Layout;
	if (TwinData::LoadText(TEXT("layout.json"), Text, Error) && Twin::ParseJson(Text, Layout, JsonError))
	{
		const Twin::JValue& Frame = Layout["yard"]["frame"];
		Latitude = Frame["lat0"].AsNum(Latitude);
		Longitude = Frame["lon0"].AsNum(Longitude);
		Bearing = Frame["az"].AsNum(Bearing);
		const Twin::JValue &ColX = Layout["building"]["col_x"], &ColY = Layout["building"]["col_y"];
		if (ColX.Size() > 1 && ColY.Size() > 1)
		{
			Hall += TwinData::ToPoint(ColX[static_cast<size_t>(0)].AsNum(), ColY[static_cast<size_t>(0)].AsNum(), -1.0);
			Hall += TwinData::ToPoint(ColX[ColX.Size() - 1].AsNum(), ColY[ColY.Size() - 1].AsNum(), 14.0);
		}
	}

	SunPower = Sun->GetLightComponent()->Intensity;
	SunColor = Sun->GetLightComponent()->GetLightColor();
	// 반투명과 물, 안개에 쓰는 방향광은 하나뿐이고 해가 맡는다. 우선순위는 0 이 가장 낮아서(음수는 0 이 된다) 달을 내리지 않고 해를 올린다
	CastChecked<UDirectionalLightComponent>(Sun->GetLightComponent())->SetForwardShadingPriority(1);
	AmbientPower = Ambient ? Ambient->GetLightComponent()->Intensity : 1.0f;
	FogColor = Fog ? Fog->GetComponent()->FogInscatteringLuminance : FLinearColor::Black;

	FActorSpawnParameters Params;
	Params.ObjectFlags |= RF_Transient;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	// 달빛. 그림자가 없는 약한 빛이고, 하늘도 이 빛을 받아 푸르스름해진다
	MoonLight = InWorld.SpawnActor<ADirectionalLight>(ADirectionalLight::StaticClass(), FTransform::Identity, Params);
	if (MoonLight)
	{
		UDirectionalLightComponent* Light = CastChecked<UDirectionalLightComponent>(MoonLight->GetLightComponent());
		Light->SetMobility(EComponentMobility::Movable);
		Light->SetCastShadows(false);
		Light->SetLightColor(FLinearColor(0.62f, 0.76f, 1.0f));
		Light->SetIntensity(0.0f);
		Light->SetAtmosphereSunLight(true);
		Light->SetAtmosphereSunLightIndex(1);
		Light->SetAtmosphereSunDiskColorScale(FLinearColor::Black);          // 달의 모습은 모델이 맡는다
		Light->SetVisibility(false);
	}

	Holder = InWorld.SpawnActor<AActor>(AActor::StaticClass(), FTransform::Identity, Params);
	if (!Holder)
	{
		return;
	}
	USceneComponent* Root = NewObject<USceneComponent>(Holder, TEXT("Root"));
	Holder->SetRootComponent(Root);
	Root->RegisterComponent();
#if WITH_EDITOR
	Holder->SetActorLabel(TEXT("TwinSky"), false);
	if (MoonLight)
	{
		MoonLight->SetActorLabel(TEXT("MoonLight"), false);
	}
#endif
	const auto Body = [this, Root](const TCHAR* Name, const TCHAR* MeshName, UMaterialInstanceDynamic* Skin) -> UStaticMeshComponent*
	{
		UStaticMesh* Mesh = LoadMesh(MeshName);
		if (!Mesh || !Skin)
		{
			return nullptr;
		}
		UStaticMeshComponent* Part = NewObject<UStaticMeshComponent>(Holder, Name);
		OnlyLook(Part);
		Part->SetStaticMesh(Mesh);
		Part->SetMaterial(0, Skin);
		Part->SetupAttachment(Root);
		Part->RegisterComponent();
		Part->SetHiddenInGame(true);
		return Part;
	};
	DomeSkin = LoadSkin(TEXT("M_TwinStars"), this);
	MoonSkin = LoadSkin(TEXT("M_TwinMoon"), this);
	DiscSkin = LoadSkin(TEXT("M_TwinSun"), this);
	Dome = Body(TEXT("Stars"), TEXT("sky__stars"), DomeSkin);
	if (Dome)
	{
		Dome->bVisibleInRealTimeSkyCaptures = true;          // 하늘 재질이 하나도 없으면 엔진이 화면에 경고를 띄운다
		Dome->MarkRenderStateDirty();
	}
	Moon = Body(TEXT("Moon"), TEXT("sky__moon"), MoonSkin);
	Disc = Body(TEXT("Sun"), TEXT("sky__moon"), DiscSkin);
	if (Dome && Disc)
	{
		// 해의 원반은 따로 그린다. 빛의 방향은 그림자 때문에 띄엄띄엄 바꾸지만 원반은 매 프레임 매끄럽게 움직인다
		CastChecked<UDirectionalLightComponent>(Sun->GetLightComponent())->SetAtmosphereSunDiskColorScale(FLinearColor::Black);
	}
	PlaceLamps();

	// 바닥 빛과 밤의 노출. 디지털 보기의 볼륨(순위 100)이 노출을 붙잡으면 그쪽이 이긴다
	Post = InWorld.SpawnActor<APostProcessVolume>(APostProcessVolume::StaticClass(), FTransform::Identity, Params);
	if (Post)
	{
		Post->bUnbound = true;
		Post->Priority = 10.0f;
		if (Ground)
		{
			Post->Settings.WeightedBlendables.Array.Add(FWeightedBlendable(0.0f, Ground));
		}
#if WITH_EDITOR
		Post->SetActorLabel(TEXT("TwinNight"), false);
#endif
	}
	for (TActorIterator<AVolumetricCloud> It(&InWorld); It; ++It)
	{
		Clouds = It->FindComponentByClass<UVolumetricCloudComponent>();
	}
	bReady = true;
	Tick(0.0f);
}

void UTwinSkySubsystem::Deinitialize()
{
	bReady = false;
	Super::Deinitialize();
}

// 새 등과 기존 등의 자리는 Tools/night/lights.py 가 정한다
void UTwinSkySubsystem::PlaceLamps()
{
	std::string Text, JsonError;
	FString Error;
	Twin::JValue Data;
	if (!TwinData::LoadText(TEXT("lights.json"), Text, Error) || !Twin::ParseJson(Text, Data, JsonError))
	{
		UE_LOG(LogTitanic, Warning, TEXT("lights.json 을 읽지 못해 등을 켜지 않습니다. %s"), *Error);
		return;
	}
	Ground = LoadSkin(TEXT("M_TwinNight"), this);
	if (Ground)
	{
		const Twin::JValue& Map = Data["map"];
		Ground->SetVectorParameterValue(TEXT("MapArea"), FLinearColor(
			static_cast<float>(Map["x"].AsNum()), static_cast<float>(Map["y"].AsNum()), static_cast<float>(Map["w"].AsNum(1.0)), static_cast<float>(Map["h"].AsNum(1.0))));
		Ground->SetVectorParameterValue(TEXT("MapRange"), FLinearColor(
			static_cast<float>(Map["lux"].AsNum()), static_cast<float>(Map["z0"].AsNum()), static_cast<float>(Map["z1"].AsNum()), 0.0f));
	}

	struct FKind
	{
		const char* Key;                                    // lights.json 의 묶음
		const TCHAR* Body;                                  // 새로 세우는 기둥. 기존 등은 없다
		const TCHAR* Lens;
		FVector Head;                                       // 자리에서 등까지 (등이 보는 쪽이 +X, m)
		double Down;                                        // 아래로 숙인 각 (도)
		double Glow;                                        // 번지는 빛의 반지름 (m)
		float Power, Reach;                                 // 번지는 세기, 실제 빛을 켤 때 닿는 거리 (m)
		bool bWhite;
	};
	const FKind Kinds[] = {
		{"road", TEXT("surroundings__lamp_road"), TEXT("surroundings__lamp_road_lens"), FVector(2.4, 0.0, 9.9), 80.0, 1.1, 0.35f, 32.0f, false},
		{"mast", TEXT("surroundings__lamp_mast"), TEXT("surroundings__lamp_mast_lens"), FVector(1.6, 0.0, 38.0), 25.0, 9.0, 0.8f, 160.0f, true},
		{"street", nullptr, TEXT("surroundings__lamp_street_lens"), FVector(0.0, 0.0, -0.05), 90.0, 1.0, 0.3f, 28.0f, false},
		{"flood", nullptr, TEXT("surroundings__lamp_flood_lens"), FVector(0.1, 0.0, 0.0), 35.0, 1.3, 0.35f, 40.0f, false},
	};
	const FLinearColor Warm(1.0f, 0.74f, 0.44f), White(0.90f, 0.96f, 1.0f);
	UStaticMesh* GlowMesh = LoadMesh(TEXT("surroundings__lamp_glow"));
	int32 Total = 0;
	for (const FKind& Kind : Kinds)
	{
		const Twin::JValue& Rows = Data[Kind.Key];
		TArray<FTransform> At, GlowAt;
		for (size_t I = 0; I < Rows.Size(); ++I)
		{
			const auto Num = [&Rows, I](size_t K) { return Rows[I][K].AsNum(); };
			const FTransform Spot(FRotator(0.0, -Num(3), 0.0), TwinData::ToPoint(Num(0), Num(1), Num(2)));
			At.Add(Spot);
			FLamp& Lamp = LampSpots.AddDefaulted_GetRef();
			Lamp.Head = Spot.TransformPosition(Kind.Head * 100.0);
			Lamp.Aim = Spot.TransformVectorNoScale(FRotator(-Kind.Down, 0.0, 0.0).Vector());
			Lamp.bWhite = Kind.bWhite;
			Lamp.Reach = Kind.Reach * 100.0f;
			GlowAt.Emplace(Lamp.Aim.Rotation(), Lamp.Head);      // 메시의 +X 가 등이 보는 쪽
		}
		Total += At.Num();
		const auto Group = [this, &Kind](const TCHAR* What, UStaticMesh* Mesh, UMaterialInterface* Skin, const TArray<FTransform>& Where) -> UInstancedStaticMeshComponent*
		{
			if (!Mesh || Where.Num() == 0)
			{
				return nullptr;
			}
			UInstancedStaticMeshComponent* Part = NewObject<UInstancedStaticMeshComponent>(Holder, *FString::Printf(TEXT("%s_%s"), ANSI_TO_TCHAR(Kind.Key), What));
			Part->SetStaticMesh(Mesh);
			if (Skin)
			{
				Part->SetMaterial(0, Skin);
				OnlyLook(Part);
			}
			else
			{
				Part->SetCollisionProfileName(TEXT("BlockAll"));
				Part->SetCanEverAffectNavigation(false);
			}
			Part->SetupAttachment(Holder->GetRootComponent());
			Part->RegisterComponent();
			Part->AddInstances(Where, false, true);
			return Part;
		};
		if (Kind.Body)
		{
			Group(TEXT("Body"), LoadMesh(Kind.Body), nullptr, At);
		}
		if (UMaterialInstanceDynamic* Skin = LoadSkin(TEXT("M_TwinLamp"), this))
		{
			Skin->SetVectorParameterValue(TEXT("Tint"), Kind.bWhite ? White : Warm);
			Group(TEXT("Lens"), LoadMesh(Kind.Lens), Skin, At);
			Lenses.Add(Skin);
		}
		if (UMaterialInstanceDynamic* Skin = LoadSkin(TEXT("M_TwinGlow"), this))
		{
			Skin->SetVectorParameterValue(TEXT("Tint"), (Kind.bWhite ? White : Warm) * Kind.Power);
			Skin->SetScalarParameterValue(TEXT("Size"), static_cast<float>(Kind.Glow * 100.0));
			if (UInstancedStaticMeshComponent* Part = Group(TEXT("Glow"), GlowMesh, Skin, GlowAt))
			{
				Part->SetBoundsScale(20.0f);                   // 셰이더에서 크기를 키운다
				Part->SetHiddenInGame(true);
				Glows.Add(Part);
			}
			Lenses.Add(Skin);
		}
	}
	UE_LOG(LogTitanic, Display, TEXT("밤 조명: 등 %d개"), Total);
}

void UTwinSkySubsystem::SetHour(double Hour)
{
	Override = Hour;
	bForce = true;
	Tick(0.0f);
}

void UTwinSkySubsystem::Tick(float DeltaSeconds)
{
	const ATwinFactory* Plant = Factory.Get();
	if (!bReady || !Plant)
	{
		return;
	}
	// 되감는 동안에는 화면이 멈춰 있다. 하늘도 그때까지 기다린다
	if (Override >= 0.0 || !Plant->IsHeld() || Shown < -1.0e17)
	{
		Update(Override >= 0.0 ? Override * 3600.0 : Plant->GetSimTime());
	}
	// 하늘은 카메라를 따라다닌다
	const APlayerController* Player = GetWorld()->GetFirstPlayerController();
	const APlayerCameraManager* Camera = Player ? Player->PlayerCameraManager.Get() : nullptr;
	if (Camera)
	{
		const FVector Eye = Camera->GetCameraLocation();
		if (Dome)
		{
			Dome->SetWorldLocation(Eye);
		}
		if (Moon)
		{
			Moon->SetWorldLocation(Eye + Facing(Sky.Moon) * SkyRadius * 0.9);
		}
		if (Disc)
		{
			Disc->SetWorldLocation(Eye + Facing(Sky.Sun) * SkyRadius * 0.95);
		}
		if (Post)
		{
			const float High = static_cast<float>(Sky.Sun.Altitude());
			Post->Settings.bOverride_AutoExposureBias = true;
			Post->Settings.AutoExposureBias = Hall.IsValid && Hall.IsInsideOrOn(Eye) ? 0.0f : -CVarDusk.GetValueOnGameThread() * Smooth(10.0, 4.0, High) * Smooth(-5.0, -1.0, High);
		}
	}
	NearLights(DeltaSeconds);
}

void UTwinSkySubsystem::Update(double Time)
{
	const double Step = FMath::Max(static_cast<double>(CVarStep.GetValueOnGameThread()), 0.1);
	const double Jump = FMath::Abs(Time - Shown);
	const bool bJumped = bForce || Jump > 900.0;               // 60배속에서도 한 프레임은 몇 초다
	bForce = false;
	Shown = Time;
	Sky = Twin::SkyAt(Epoch + Time / 86400.0, Latitude, Longitude);
	const float High = static_cast<float>(Sky.Sun.Altitude());
	Night = Smooth(-0.5, -8.0, High);
	Lamps = Smooth(9.0, 5.5, High);                             // 산 뒤로 해가 숨으면 바닥이 먼저 어두워진다. 그때까지 켜 둔다

	// 해. 방향이 바뀌면 그림자를 모두 다시 그리므로 정해진 간격으로만 돌린다. 시각을 나눈 몫이라 되감아도 같은 자리로 온다
	UDirectionalLightComponent* SunLight = CastChecked<UDirectionalLightComponent>(Sun->GetLightComponent());
	const double Snapped = FMath::FloorToDouble(Time / Step) * Step;
	if (Snapped != SunTime)
	{
		SunTime = Snapped;
		Sun->SetActorRotation((-Facing(Twin::SkyAt(Epoch + Snapped / 86400.0, Latitude, Longitude).Sun)).Rotation());
	}
	// 지평선 아래로 내려간 해는 하늘만 물들인다. 노출이 따라 올라가는 것보다 노을이 빨리 어두워져서 조금 키운다
	SunLight->SetIntensity(SunPower * FMath::Lerp(1.0f, CVarTwilight.GetValueOnGameThread(), Smooth(-1.0, -7.0, High)) * Smooth(-13.0, -9.0, High));
	// 공기를 길게 지난 햇빛은 너무 붉다. 지평선에서는 주황과 분홍으로, 해가 4~8도 내려간 뒤에는 짙은 파랑으로 맞춘다
	SunLight->SetLightColor(FMath::Lerp(FMath::Lerp(SunColor, FLinearColor(0.50f, 0.80f, 1.0f), Smooth(3.0, 0.0, High)), FLinearColor(0.28f, 0.60f, 1.0f), Smooth(-1.0, -4.0, High)));
	const bool bSun = High > -13.0f;                           // 밤에는 꺼서 그림자 비용도 없앤다
	if (SunLight->IsVisible() != bSun)
	{
		SunLight->SetVisibility(bSun);
	}

	// 달빛. 달이 낮거나 없어도 조금 남겨 화면이 새까매지지 않게 한다. 그때는 방향의 고도만 25도로 받친다
	const double MoonHigh = Sky.Moon.Altitude();
	if (MoonLight)
	{
		const float Full = static_cast<float>(FMath::Pow(Sky.MoonLit, 1.5)) * Smooth(-1.0, 12.0, MoonHigh);
		const float Power = CVarMoon.GetValueOnGameThread() * FMath::Lerp(CVarFloor.GetValueOnGameThread(), 1.0f, Full) * Smooth(-5.0, -9.0, High);     // 노을이 밝은 동안은 켜지 않는다
		ULightComponent* Light = MoonLight->GetLightComponent();
		if (Light->IsVisible() != (Power > 0.0f))
		{
			Light->SetVisibility(Power > 0.0f);
		}
		if (Power > 0.0f)
		{
			FRotator Up = Facing(Sky.Moon).Rotation();
			Up.Pitch = FMath::Max(Up.Pitch, 25.0);
			const FRotator To = (-Up.Vector()).Rotation();
			if (!MoonLight->GetActorRotation().Equals(To, 0.05))
			{
				MoonLight->SetActorRotation(To);
			}
			Light->SetIntensity(Power);
		}
	}
	// 밤 구름은 어두워서 계산을 줄여도 똑같이 보인다. 달빛이 구름을 비추는 비용(약 1 ms)이 이것으로 상쇄된다
	const bool bDark = High < -5.0f;
	if (Clouds && bDark != bDarkClouds)
	{
		bDarkClouds = bDark;
		Clouds->SetViewSampleCountScale(Clouds->ViewSampleCountScale * (bDark ? 0.5f : 2.0f));
		Clouds->SetShadowViewSampleCountScale(Clouds->ShadowViewSampleCountScale * (bDark ? 0.3f : 1.0f / 0.3f));
		CloudReach = bDark ? Clouds->ShadowTracingDistance : CloudReach;
	}
	if (Clouds)
	{
		const float Reach = bDark ? CVarCloudShadow.GetValueOnGameThread() : CloudReach;
		if (Reach > 0.0f && Clouds->ShadowTracingDistance != Reach)
		{
			Clouds->SetShadowTracingDistance(Reach);
		}
	}
	if (Ambient)
	{
		Ambient->GetLightComponent()->SetIntensity(AmbientPower * FMath::Lerp(FMath::Lerp(1.0f, CVarLowSun.GetValueOnGameThread(), Smooth(12.0, 5.0, High)), CVarAmbient.GetValueOnGameThread(), Night));
	}
	if (Fog)
	{
		Fog->GetComponent()->SetFogInscatteringColor(Haze(High, FogColor, FogColor * CVarFog.GetValueOnGameThread()));
	}

	// 하늘 공(별), 달, 해. 낮에도 하늘은 이 공이 그린다. 별 메시의 축은 적도 좌표라 하늘의 축에 맞춰 돌리면 제자리에 뜬다
	const FVector SunDir = Facing(Sky.Sun), MoonDir = Facing(Sky.Moon);
	const float MoonSize = FMath::Clamp(CVarMoonSize.GetValueOnGameThread(), 0.2f, 10.0f), SunSize = FMath::Clamp(CVarSunSize.GetValueOnGameThread(), 0.2f, 10.0f);
	const float MoonOn = MoonHigh > -MoonSize ? 1.0f : 0.0f, SunOn = High > -SunSize ? 1.0f : 0.0f;
	const float Halo = static_cast<float>(Sky.MoonLit) * Smooth(-5.0, -9.0, High) * Smooth(-1.0, 6.0, MoonHigh) * MoonOn;
	if (Dome)
	{
		Dome->SetHiddenInGame(false);
		// 메시로 들여올 때 Y 가 뒤집힌다
		Dome->SetWorldRotation(FMatrix(Facing(Sky.AxisX), -Facing(Sky.AxisY), Facing(Sky.AxisZ), FVector::ZeroVector).ToQuat());
		Dome->SetWorldScale3D(FVector(SkyRadius / 100.0));
		DomeSkin->SetScalarParameterValue(TEXT("Stars"), CVarStars.GetValueOnGameThread() * Smooth(-4.0, -12.0, High) * (1.0f - 0.35f * static_cast<float>(Sky.MoonLit) * MoonOn));
		DomeSkin->SetVectorParameterValue(TEXT("MoonDir"), FLinearColor(FVector3f(MoonDir)));
		DomeSkin->SetScalarParameterValue(TEXT("MoonEdge"), Moon ? FMath::DegreesToRadians(MoonSize * 0.5f) * MoonOn : 0.0f);
		DomeSkin->SetScalarParameterValue(TEXT("Halo"), Halo);
		DomeSkin->SetScalarParameterValue(TEXT("Dusk"), Smooth(3.0, -1.0, High) * Smooth(-12.0, -8.0, High));
		DomeSkin->SetVectorParameterValue(TEXT("SunDir"), FLinearColor(FVector3f(SunDir)));
		DomeSkin->SetScalarParameterValue(TEXT("SunEdge"), Disc ? FMath::DegreesToRadians(SunSize * 0.5f) * SunOn : 0.0f);
	}
	if (Moon)
	{
		Moon->SetHiddenInGame(MoonOn == 0.0f);
		if (MoonOn > 0.0f)
		{
			// 달의 앞면(메시의 +X)은 늘 이쪽을 보고, 북쪽은 하늘의 북극을 향한다. 그래서 뜰 때와 질 때 기울기가 다르다
			const FMatrix Axes = FRotationMatrix::MakeFromXZ(-MoonDir, Facing(Sky.AxisZ));
			Moon->SetWorldRotation(Axes.ToQuat());
			Moon->SetWorldScale3D(FVector(SkyRadius * 0.9 * FMath::Tan(FMath::DegreesToRadians(MoonSize * 0.5)) / 100.0));
			MoonSkin->SetVectorParameterValue(TEXT("AxisX"), FLinearColor(FVector3f(Axes.GetUnitAxis(EAxis::X))));
			MoonSkin->SetVectorParameterValue(TEXT("AxisY"), FLinearColor(FVector3f(Axes.GetUnitAxis(EAxis::Y))));
			MoonSkin->SetVectorParameterValue(TEXT("AxisZ"), FLinearColor(FVector3f(Axes.GetUnitAxis(EAxis::Z))));
			MoonSkin->SetVectorParameterValue(TEXT("SunDir"), FLinearColor(FVector3f(SunDir)));
			MoonSkin->SetVectorParameterValue(TEXT("Tint"), Through(MoonHigh));
			MoonSkin->SetScalarParameterValue(TEXT("Glow"), CVarMoonGlow.GetValueOnGameThread() * FMath::Lerp(1.0f, CVarMoonDay.GetValueOnGameThread(), Smooth(-7.0, 2.0, High)));
			MoonSkin->SetScalarParameterValue(TEXT("Halo"), Halo);
		}
	}
	if (Disc)
	{
		Disc->SetHiddenInGame(SunOn == 0.0f);
		if (SunOn > 0.0f)
		{
			Disc->SetWorldScale3D(FVector(SkyRadius * 0.95 * FMath::Tan(FMath::DegreesToRadians(SunSize * 0.5)) / 100.0));
			DiscSkin->SetVectorParameterValue(TEXT("SunDir"), FLinearColor(FVector3f(SunDir)));
			DiscSkin->SetVectorParameterValue(TEXT("Tint"), Through(High));
			DiscSkin->SetScalarParameterValue(TEXT("Glow"), CVarSunGlow.GetValueOnGameThread());
		}
	}

	// 등
	const float LensPower = CVarLens.GetValueOnGameThread() * Lamps, GlowPower = CVarGlow.GetValueOnGameThread() * Lamps;
	for (UMaterialInstanceDynamic* Skin : Lenses)
	{
		Skin->SetScalarParameterValue(TEXT("On"), LensPower);
		Skin->SetScalarParameterValue(TEXT("Glow"), GlowPower);
	}
	for (UInstancedStaticMeshComponent* Part : Glows)
	{
		Part->SetHiddenInGame(GlowPower <= 0.0f);
	}
	if (Post)
	{
		if (Ground)
		{
			Ground->SetScalarParameterValue(TEXT("Power"), CVarGround.GetValueOnGameThread() * Lamps);
			Ground->SetVectorParameterValue(TEXT("Road"), FLinearColor(CVarRoad.GetValueOnGameThread(), CVarPool.GetValueOnGameThread(), FMath::Max(CVarRoadMax.GetValueOnGameThread(), 1.0f), 0.0f));
			Ground->SetScalarParameterValue(TEXT("Shadow"), CVarShadow.GetValueOnGameThread());
			Post->Settings.WeightedBlendables.Array[0].Weight = Lamps > 0.0f && CVarGround.GetValueOnGameThread() > 0.0f ? 1.0f : 0.0f;       // 낮에는 이 단계 자체를 건너뛴다
		}
		// 어두울 때 자동 노출이 끝없이 밝히지 않게 막는다. 실내는 이 값보다 밝아서 영향이 없다
		Post->Settings.bOverride_AutoExposureMinBrightness = Night > 0.0f;
		Post->Settings.AutoExposureMinBrightness = FMath::Lerp(-5.0f, CVarExposure.GetValueOnGameThread(), Smooth(-0.5, -6.0, High));
	}

	// 시각을 건너뛰면 노출도 바로 맞춘다. 서서히 따라오면 몇 초 동안 새까맣거나 하얗다
	if (bJumped)
	{
		const APlayerController* Player = GetWorld()->GetFirstPlayerController();
		if (Player && Player->PlayerCameraManager)
		{
			Player->PlayerCameraManager->SetGameCameraCutThisFrame();
		}
	}
}

// 바닥 빛만으로 어색할 때 견주어 볼 실제 빛. 카메라에서 가까운 등 몇 개에 그림자 없는 빛을 옮겨 단다
void UTwinSkySubsystem::NearLights(float DeltaSeconds)
{
	const int32 Want = Lamps > 0.0f ? FMath::Clamp(CVarLights.GetValueOnGameThread(), 0, 32) : 0;
	while (Near.Num() > Want)
	{
		if (USpotLightComponent* Light = Near.Pop())
		{
			Light->DestroyComponent();
		}
	}
	const APlayerController* Player = GetWorld()->GetFirstPlayerController();
	NearWait -= DeltaSeconds;
	if (Want == 0 || !Holder || !Player || !Player->PlayerCameraManager || (NearWait > 0.0f && Near.Num() == Want))
	{
		return;
	}
	NearWait = 0.5f;
	while (Near.Num() < Want)
	{
		USpotLightComponent* Light = NewObject<USpotLightComponent>(Holder);
		Light->SetMobility(EComponentMobility::Movable);
		Light->SetupAttachment(Holder->GetRootComponent());
		Light->SetCastShadows(false);
		Light->SetIntensityUnits(ELightUnits::Candelas);
		Light->SetInnerConeAngle(30.0f);
		Light->SetOuterConeAngle(72.0f);
		Light->RegisterComponent();
		Near.Add(Light);
	}
	const FVector Eye = Player->PlayerCameraManager->GetCameraLocation();
	TArray<int32> Order;
	for (int32 I = 0; I < LampSpots.Num(); ++I)
	{
		Order.Add(I);
	}
	Order.Sort([this, &Eye](int32 A, int32 B) { return FVector::DistSquared(LampSpots[A].Head, Eye) < FVector::DistSquared(LampSpots[B].Head, Eye); });
	for (int32 I = 0; I < Near.Num(); ++I)
	{
		if (!Order.IsValidIndex(I))
		{
			break;
		}
		const FLamp& Lamp = LampSpots[Order[I]];
		Near[I]->SetWorldLocationAndRotation(Lamp.Head + Lamp.Aim * 30.0, Lamp.Aim.Rotation());
		Near[I]->SetAttenuationRadius(Lamp.Reach);
		Near[I]->SetLightColor(Lamp.bWhite ? FLinearColor(0.90f, 0.96f, 1.0f) : FLinearColor(1.0f, 0.74f, 0.44f));
		Near[I]->SetIntensity((Lamp.bWhite ? 60000.0f : 2000.0f) * CVarGround.GetValueOnGameThread() * Lamps);
	}
}
