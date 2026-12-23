// 낮과 밤. 하늘과 등은 지금 시뮬레이션 시각만으로 정해진다 (쌓이는 값이 없어서 되감기와 건너뛰기에도 맞는다).
// 레벨에 있는 해, 하늘빛, 안개를 찾아 움직이고, 달과 별과 등은 시작할 때 만든다. docs/day-night.md
#pragma once

#include "CoreMinimal.h"
#include "Core/TwinAstro.h"
#include "Subsystems/WorldSubsystem.h"
#include "TwinSky.generated.h"

class UVolumetricCloudComponent;
class ADirectionalLight;
class AExponentialHeightFog;
class APostProcessVolume;
class ASkyLight;
class ATwinFactory;
class UInstancedStaticMeshComponent;
class UMaterialInstanceDynamic;
class USpotLightComponent;
class UStaticMesh;
class UStaticMeshComponent;

// Config/DefaultGame.ini 의 [/Script/Titanic.TwinSkySettings] 에서 바꾼다
UCLASS(config = Game, defaultconfig)
class TITANIC_API UTwinSkySettings : public UObject
{
	GENERATED_BODY()

public:
	// 시뮬레이션의 D+0 이 되는 날. 생산계획서에 달력 날짜가 없어서 정한 값이다 (해가 9월 하순이고 보름 무렵이라 밤에 달이 뜬다)
	UPROPERTY(config, EditAnywhere, Category = "Date")
	int32 Year = 2026;
	UPROPERTY(config, EditAnywhere, Category = "Date")
	int32 Month = 9;
	UPROPERTY(config, EditAnywhere, Category = "Date")
	int32 Day = 24;
	// 시각의 시간대 (한국 +9)
	UPROPERTY(config, EditAnywhere, Category = "Date")
	float Zone = 9.0f;
};

UCLASS()
class TITANIC_API UTwinSkySubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual bool DoesSupportWorldType(const EWorldType::Type Type) const override { return Type == EWorldType::Game || Type == EWorldType::PIE; }
	virtual void OnWorldBeginPlay(UWorld& World) override;
	virtual void Deinitialize() override;
	virtual void Tick(float DeltaSeconds) override;
	virtual TStatId GetStatId() const override;

	// 하늘만 이 시각(D+0 의 시, 0~24. 24 를 넘으면 다음 날)에 멈춰 둔다. 음수면 시뮬레이션 시각을 따른다. 시뮬레이션은 바뀌지 않는다
	void SetHour(double Hour);
	double GetHour() const { return Override; }

	float GetNight() const { return Night; }              // 0 낮 ~ 1 밤
	float GetLamps() const { return Lamps; }              // 등이 켜진 정도 0~1
	const Twin::FSkyNow& GetSky() const { return Sky; }

private:
	void Update(double Time);                              // 이 시각의 하늘로 맞춘다
	void PlaceLamps();
	void NearLights(float DeltaSeconds);                   // 카메라 가까이의 실제 빛 (기본은 0개)
	FVector Facing(const Twin::FSkyDir& Dir) const;         // 언리얼 방향으로

	UPROPERTY(Transient)
	TObjectPtr<ADirectionalLight> Sun;
	UPROPERTY(Transient)
	TObjectPtr<ADirectionalLight> MoonLight;
	UPROPERTY(Transient)
	TObjectPtr<ASkyLight> Ambient;
	UPROPERTY(Transient)
	TObjectPtr<AExponentialHeightFog> Fog;
	UPROPERTY(Transient)
	TObjectPtr<UVolumetricCloudComponent> Clouds;
	UPROPERTY(Transient)
	TObjectPtr<APostProcessVolume> Post;
	UPROPERTY(Transient)
	TObjectPtr<AActor> Holder;                             // 달, 별, 등
	UPROPERTY(Transient)
	TObjectPtr<UStaticMeshComponent> Dome;
	UPROPERTY(Transient)
	TObjectPtr<UStaticMeshComponent> Moon;
	UPROPERTY(Transient)
	TObjectPtr<UStaticMeshComponent> Disc;                 // 해의 원반
	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> DomeSkin;
	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> MoonSkin;
	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> DiscSkin;
	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> Ground;           // 바닥 빛 (후처리)
	UPROPERTY(Transient)
	TArray<TObjectPtr<UMaterialInstanceDynamic>> Lenses;   // 렌즈와 번지는 빛
	UPROPERTY(Transient)
	TArray<TObjectPtr<UInstancedStaticMeshComponent>> Glows;
	UPROPERTY(Transient)
	TArray<TObjectPtr<USpotLightComponent>> Near;

	struct FLamp
	{
		FVector Head;                                       // 언리얼 좌표 (cm)
		FVector Aim;
		bool bWhite = false;
		float Reach = 0.0f;                                 // cm
	};
	TArray<FLamp> LampSpots;

	TWeakObjectPtr<ATwinFactory> Factory;
	Twin::FSkyNow Sky;
	double Override = -1.0, Shown = -1.0e18, SunTime = -1.0e18, Longitude = 129.3680021, Latitude = 35.5469246, Bearing = 136.4056;
	double Epoch = 0.0;                                    // D+0 0시 (2000년부터의 날수)
	float SunPower = 8.0f, AmbientPower = 1.0f, Night = -1.0f, Lamps = -1.0f, NearWait = 0.0f, Boost = 0.0f;
	FLinearColor FogColor = FLinearColor::Black, SunColor = FLinearColor::White;
	FBox Hall = FBox(ForceInit);                           // 공장 안 (언리얼 좌표). 실내에서는 해질녘의 노출을 건드리지 않는다
	bool bReady = false, bForce = false, bDarkClouds = false;
	float CloudReach = 0.0f;                                // 낮 구름의 그늘 길이
};
