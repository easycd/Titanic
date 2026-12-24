#include "TwinBuilder.h"

#include "AssetRegistry/AssetRegistryModule.h"
#include "Components/DirectionalLightComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/ExponentialHeightFogComponent.h"
#include "Components/SkyAtmosphereComponent.h"
#include "Components/SkyLightComponent.h"
#include "Components/SpotLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/VolumetricCloudComponent.h"
#include "Editor.h"
#include "Engine/DirectionalLight.h"
#include "Engine/ExponentialHeightFog.h"
#include "Engine/PostProcessVolume.h"
#include "Engine/SkyLight.h"
#include "Engine/SpotLight.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Factories/MaterialFactoryNew.h"
#include "Factories/MaterialInstanceConstantFactoryNew.h"
#include "Factories/TextureFactory.h"
#include "FileHelpers.h"
#include "GameFramework/PlayerStart.h"
#include "HAL/FileManager.h"
#include "MaterialEditingLibrary.h"
#include "Materials/Material.h"
#include "Materials/MaterialExpressionAppendVector.h"
#include "Materials/MaterialExpressionCameraPositionWS.h"
#include "Materials/MaterialExpressionComponentMask.h"
#include "Materials/MaterialExpressionCustom.h"
#include "Materials/MaterialExpressionEyeAdaptation.h"
#include "Materials/MaterialExpressionLinearInterpolate.h"
#include "Materials/MaterialExpressionMultiply.h"
#include "Materials/MaterialExpressionOneMinus.h"
#include "Materials/MaterialExpressionScalarParameter.h"
#include "Materials/MaterialExpressionSceneTexture.h"
#include "Materials/MaterialExpressionScreenPosition.h"
#include "Materials/MaterialExpressionTextureCoordinate.h"
#include "Materials/MaterialExpressionTextureObject.h"
#include "Materials/MaterialExpressionTime.h"
#include "Materials/MaterialExpressionVectorParameter.h"
#include "Materials/MaterialExpressionVertexColor.h"
#include "Materials/MaterialExpressionVertexNormalWS.h"
#include "Materials/MaterialExpressionWorldPosition.h"
#include "Materials/MaterialInstanceConstant.h"
#include "MeshDescription.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Misc/ScopedSlowTask.h"
#include "PhysicsEngine/BodySetup.h"
#include "StaticMeshAttributes.h"
#include "Titanic.h"
#include "TwinData.h"
#include "TwinDetailShader.h"
#include "TwinFactory.h"
#include "TwinGlb.h"
#include "UObject/Package.h"

#define LOCTEXT_NAMESPACE "TwinBuilder"

namespace
{
const TCHAR* MapPackage = TEXT("/Game/Maps/Factory");
const FName GeneratedTag(TEXT("TwinGenerated"));         // 다시 만들 때 이 태그가 붙은 액터만 지운다

template <typename T>
T* LoadExisting(const FString& PackageName, const FString& AssetName)
{
	if (!FPackageName::DoesPackageExist(PackageName))
	{
		return nullptr;
	}
	return LoadObject<T>(nullptr, *(PackageName + TEXT(".") + AssetName));
}

template <typename T>
T* Tagged(T* Actor, const FString& Label, const TCHAR* Folder)
{
	if (Actor)
	{
		Actor->Tags.AddUnique(GeneratedTag);
		Actor->SetActorLabel(Label, false);
		Actor->SetFolderPath(Folder);
	}
	return Actor;
}
}

bool FTwinBuilder::Run(bool bMeshes, bool bLevel, const FString& Only)
{
	FString Error;
	if (!TwinData::LoadScene(Scene, Error))
	{
		UE_LOG(LogTitanic, Error, TEXT("공장 데이터를 읽지 못했습니다: %s"), *Error);
		return false;
	}
	bool bOk = true;
	if (bMeshes)
	{
		bOk = ImportMeshes(Only) && bOk;
		DigitalMaterials();
		UEditorLoadingAndSavingUtils::SavePackages(Touched, false);
	}
	if (bLevel)
	{
		bOk = BuildLevel() && bOk;
	}
	UE_LOG(LogTitanic, Display, TEXT("Titanic.Build %s"), bOk ? TEXT("완료") : TEXT("실패 (위 로그 참고)"));
	return bOk;
}

// ---------------------------------------------------------------- 재질

// 야적장에 세워 둔 차는 인스턴스로 그린다. 그 쓰임새 표시가 없는 재질은 게임에서 기본 재질로 바뀌어 버린다.
static bool AllowInstances(UMaterial* Mat)
{
	if (!Mat || Mat->GetUsageByFlag(MATUSAGE_InstancedStaticMeshes))
	{
		return false;
	}
	Mat->CheckMaterialUsage(MATUSAGE_InstancedStaticMeshes);   // 에디터에서는 표시를 켜고 다시 컴파일한다
	Mat->PostEditChange();
	return true;
}

// 경계면의 한쪽만 남기는 값 (1 또는 0). 경계면은 카메라(ClipEye)를 지나고 ClipSide 를 법선으로 하는 평면이다.
// 화면 좌표가 아니라 월드 좌표로 자르므로 그림자도 함께 잘린다. ClipSide 가 0 이면 다 그린다.
static UMaterialExpression* ClipSide(UMaterial* Mat)
{
	const auto Vector = [Mat](const TCHAR* ParamName, int32 Y)
	{
		UMaterialExpressionVectorParameter* Node = CastChecked<UMaterialExpressionVectorParameter>(
			UMaterialEditingLibrary::CreateMaterialExpression(Mat, UMaterialExpressionVectorParameter::StaticClass(), -900, Y));
		Node->ParameterName = ParamName;
		Node->DefaultValue = FLinearColor(0.0f, 0.0f, 0.0f, 0.0f);
		return Node;
	};
	UMaterialExpressionCustom* Custom = CastChecked<UMaterialExpressionCustom>(
		UMaterialEditingLibrary::CreateMaterialExpression(Mat, UMaterialExpressionCustom::StaticClass(), -500, 2200));
	Custom->Description = TEXT("TwinClip");
	Custom->Code = TEXT("return step(0.0, dot(WP - Eye, Side));");
	Custom->OutputType = CMOT_Float1;
	Custom->Inputs.Reset();
	UMaterialExpression* Sources[] = {
		UMaterialEditingLibrary::CreateMaterialExpression(Mat, UMaterialExpressionWorldPosition::StaticClass(), -900, 2100),
		Vector(TEXT("ClipEye"), 2200), Vector(TEXT("ClipSide"), 2400)};
	const TCHAR* Names[] = {TEXT("WP"), TEXT("Eye"), TEXT("Side")};
	for (int32 I = 0; I < UE_ARRAY_COUNT(Names); ++I)
	{
		FCustomInput& Input = Custom->Inputs.AddDefaulted_GetRef();
		Input.InputName = Names[I];
		Input.Input.Connect(0, Sources[I]);
	}
	return Custom;
}

UMaterial* FTwinBuilder::MasterMaterial(bool bTranslucent, bool bClip)
{
	const FString Name = FString(bTranslucent ? TEXT("M_TwinGlass") : TEXT("M_Twin")) + (bClip ? TEXT("Clip") : TEXT(""));
	const FString PackageName = TEXT("/Game/Materials/") + Name;
	if (UMaterial* Existing = LoadExisting<UMaterial>(PackageName, Name))
	{
		if (AllowInstances(Existing))
		{
			Existing->MarkPackageDirty();
			Touched.AddUnique(Existing->GetPackage());
		}
		return Existing;                                   // 손으로 고친 재질은 그대로 둔다
	}

	UPackage* Package = CreatePackage(*PackageName);
	UMaterialFactoryNew* Factory = NewObject<UMaterialFactoryNew>();
	UMaterial* Mat = CastChecked<UMaterial>(Factory->FactoryCreateNew(
		UMaterial::StaticClass(), Package, *Name, RF_Public | RF_Standalone, nullptr, GWarn));

	const auto Scalar = [Mat](const TCHAR* ParamName, float Default, int32 Y)
	{
		UMaterialExpressionScalarParameter* Node = CastChecked<UMaterialExpressionScalarParameter>(
			UMaterialEditingLibrary::CreateMaterialExpression(Mat, UMaterialExpressionScalarParameter::StaticClass(), -500, Y));
		Node->ParameterName = ParamName;
		Node->DefaultValue = Default;
		return Node;
	};

	UMaterialExpressionVectorParameter* Color = CastChecked<UMaterialExpressionVectorParameter>(
		UMaterialEditingLibrary::CreateMaterialExpression(Mat, UMaterialExpressionVectorParameter::StaticClass(), -500, 0));
	Color->ParameterName = TEXT("BaseColor");
	Color->DefaultValue = FLinearColor(0.5f, 0.5f, 0.5f, 1.0f);
	UMaterialEditingLibrary::ConnectMaterialProperty(Color, FString(), MP_BaseColor);
	UMaterialEditingLibrary::ConnectMaterialProperty(Scalar(TEXT("Metallic"), 0.0f, 250), FString(), MP_Metallic);
	UMaterialEditingLibrary::ConnectMaterialProperty(Scalar(TEXT("Roughness"), 0.5f, 350), FString(), MP_Roughness);

	UMaterialExpressionMultiply* Glow = CastChecked<UMaterialExpressionMultiply>(
		UMaterialEditingLibrary::CreateMaterialExpression(Mat, UMaterialExpressionMultiply::StaticClass(), -250, 500));
	UMaterialEditingLibrary::ConnectMaterialExpressions(Color, FString(), Glow, TEXT("A"));
	UMaterialEditingLibrary::ConnectMaterialExpressions(Scalar(TEXT("Emissive"), 0.0f, 550), FString(), Glow, TEXT("B"));
	UMaterialEditingLibrary::ConnectMaterialProperty(Glow, FString(), MP_EmissiveColor);

	if (bTranslucent)
	{
		Mat->BlendMode = BLEND_Translucent;
		Mat->TwoSided = true;
		Mat->TranslucencyLightingMode = TLM_Surface;
		UMaterialExpression* Opacity = Scalar(TEXT("Opacity"), 0.3f, 700);
		if (bClip)
		{
			UMaterialExpressionMultiply* Cut = CastChecked<UMaterialExpressionMultiply>(
				UMaterialEditingLibrary::CreateMaterialExpression(Mat, UMaterialExpressionMultiply::StaticClass(), -250, 700));
			UMaterialEditingLibrary::ConnectMaterialExpressions(Opacity, FString(), Cut, TEXT("A"));
			UMaterialEditingLibrary::ConnectMaterialExpressions(ClipSide(Mat), FString(), Cut, TEXT("B"));
			Opacity = Cut;
		}
		UMaterialEditingLibrary::ConnectMaterialProperty(Opacity, FString(), MP_Opacity);
	}
	else if (bClip)
	{
		Mat->BlendMode = BLEND_Masked;
		UMaterialEditingLibrary::ConnectMaterialProperty(ClipSide(Mat), FString(), MP_OpacityMask);
	}
	Mat->CheckMaterialUsage(MATUSAGE_InstancedStaticMeshes);   // 에디터에서는 표시를 켜고 다시 컴파일한다
	UMaterialEditingLibrary::RecompileMaterial(Mat);

	FAssetRegistryModule::AssetCreated(Mat);
	Package->MarkPackageDirty();
	Touched.AddUnique(Package);
	return Mat;
}

// 불투명 면은 메시마다 한 구역으로 합치고 색을 UV 에 싣는다. 구역 수가 그리기 호출 수라서 프레임에 바로 영향을 준다.
//   UV1 = (R, G), UV2 = (B, 금속성), UV3 = (거칠기, 발광 세기), UV4 = (표면 무늬 번호, 0)
// 표면 무늬(풀밭, 물결, 창, 차선 등)는 TwinDetailShader.h 의 코드가 계산으로 그린다.
// 도로와 보도의 색을 담은 텍스처. SourceArt/Road/RoadAtlas.png 를 /Game/Art/Road/T_RoadAtlas 로 한 번 들여온다 (출처는 docs/road-model.md)
UTexture2D* FTwinBuilder::RoadAtlas()
{
	const FString Name = TEXT("T_RoadAtlas");
	const FString PackageName = TEXT("/Game/Art/Road/") + Name;
	if (UTexture2D* Existing = LoadExisting<UTexture2D>(PackageName, Name))
	{
		return Existing;
	}
	const FString File = FPaths::ProjectDir() / TEXT("SourceArt/Road/RoadAtlas.png");
	UTextureFactory* Factory = NewObject<UTextureFactory>();
	Factory->AddToRoot();
	Factory->SuppressImportOverwriteDialog();
	bool bCancelled = false;
	UTexture2D* Texture = Cast<UTexture2D>(Factory->ImportObject(
		UTexture2D::StaticClass(), CreatePackage(*PackageName), *Name, RF_Public | RF_Standalone, File, nullptr, bCancelled));
	Factory->RemoveFromRoot();
	if (!Texture)
	{
		UE_LOG(LogTemp, Error, TEXT("도로 텍스처를 들여오지 못함: %s"), *File);
		return nullptr;
	}
	Texture->SRGB = true;
	Texture->VirtualTextureStreaming = false;
	Texture->LODGroup = TEXTUREGROUP_World;
	Texture->PostEditChange();
	FAssetRegistryModule::AssetCreated(Texture);
	Texture->MarkPackageDirty();
	Touched.AddUnique(Texture->GetPackage());
	return Texture;
}

UMaterial* FTwinBuilder::PaintMaterial(bool bClip)
{
	const FString Name = bClip ? TEXT("M_TwinPaintClip") : TEXT("M_TwinPaint");
	const FString PackageName = TEXT("/Game/Materials/") + Name;
	UMaterial* Mat = LoadExisting<UMaterial>(PackageName, Name);
	if (Mat)
	{
		for (const UMaterialExpression* Expression : Mat->GetExpressions())
		{
			const UMaterialExpressionCustom* Custom = Cast<UMaterialExpressionCustom>(Expression);
			if (Custom && Custom->Code.StartsWith(TwinDetailVersion))
			{
				if (AllowInstances(Mat))
				{
					Mat->MarkPackageDirty();
					Touched.AddUnique(Mat->GetPackage());
				}
				return Mat;
			}
		}
		UMaterialEditingLibrary::DeleteAllMaterialExpressions(Mat);   // 예전 그래프
	}
	else
	{
		UMaterialFactoryNew* Factory = NewObject<UMaterialFactoryNew>();
		Mat = CastChecked<UMaterial>(Factory->FactoryCreateNew(
			UMaterial::StaticClass(), CreatePackage(*PackageName), *Name, RF_Public | RF_Standalone, nullptr, GWarn));
		FAssetRegistryModule::AssetCreated(Mat);
	}
	UPackage* Package = Mat->GetOutermost();

	const auto Channel = [Mat](int32 Coordinate, bool bFirst, int32 Y)
	{
		UMaterialExpressionTextureCoordinate* UV = CastChecked<UMaterialExpressionTextureCoordinate>(
			UMaterialEditingLibrary::CreateMaterialExpression(Mat, UMaterialExpressionTextureCoordinate::StaticClass(), -900, Y));
		UV->CoordinateIndex = Coordinate;
		UMaterialExpressionComponentMask* Mask = CastChecked<UMaterialExpressionComponentMask>(
			UMaterialEditingLibrary::CreateMaterialExpression(Mat, UMaterialExpressionComponentMask::StaticClass(), -700, Y));
		Mask->R = bFirst;
		Mask->G = !bFirst;
		Mask->B = false;
		Mask->A = false;
		UMaterialEditingLibrary::ConnectMaterialExpressions(UV, FString(), Mask, FString());
		return Mask;
	};

	UMaterialExpressionTextureCoordinate* RG = CastChecked<UMaterialExpressionTextureCoordinate>(
		UMaterialEditingLibrary::CreateMaterialExpression(Mat, UMaterialExpressionTextureCoordinate::StaticClass(), -900, 0));
	RG->CoordinateIndex = 1;
	UMaterialExpressionAppendVector* Color = CastChecked<UMaterialExpressionAppendVector>(
		UMaterialEditingLibrary::CreateMaterialExpression(Mat, UMaterialExpressionAppendVector::StaticClass(), -500, 0));
	UMaterialEditingLibrary::ConnectMaterialExpressions(RG, FString(), Color, TEXT("A"));
	UMaterialEditingLibrary::ConnectMaterialExpressions(Channel(2, true, 150), FString(), Color, TEXT("B"));

	// 차체 도장면은 정점 색 R 이 0 이다. 컴포넌트가 커스텀 프리미티브 데이터로 색을 주면 그 색으로 바뀐다.
	// 0~2 번이 색, 3 번이 1 이면 적용. 주지 않으면 0 이라 메시에 담긴 색 그대로다.
	UMaterialExpressionVertexColor* Vertex = CastChecked<UMaterialExpressionVertexColor>(
		UMaterialEditingLibrary::CreateMaterialExpression(Mat, UMaterialExpressionVertexColor::StaticClass(), -900, 800));
	UMaterialExpressionComponentMask* VertexR = CastChecked<UMaterialExpressionComponentMask>(
		UMaterialEditingLibrary::CreateMaterialExpression(Mat, UMaterialExpressionComponentMask::StaticClass(), -700, 800));
	VertexR->R = true;
	VertexR->G = false;
	VertexR->B = false;
	VertexR->A = false;
	UMaterialEditingLibrary::ConnectMaterialExpressions(Vertex, FString(), VertexR, FString());
	UMaterialExpressionOneMinus* Painted = CastChecked<UMaterialExpressionOneMinus>(
		UMaterialEditingLibrary::CreateMaterialExpression(Mat, UMaterialExpressionOneMinus::StaticClass(), -550, 800));
	UMaterialEditingLibrary::ConnectMaterialExpressions(VertexR, FString(), Painted, FString());
	UMaterialExpressionVectorParameter* CarPaint = CastChecked<UMaterialExpressionVectorParameter>(
		UMaterialEditingLibrary::CreateMaterialExpression(Mat, UMaterialExpressionVectorParameter::StaticClass(), -900, 1000));
	CarPaint->ParameterName = TEXT("CarPaint");
	CarPaint->DefaultValue = FLinearColor(0.0f, 0.0f, 0.0f, 0.0f);
	CarPaint->bUseCustomPrimitiveData = true;
	CarPaint->PrimitiveDataIndex = 0;
	UMaterialExpressionScalarParameter* CarPaintOn = CastChecked<UMaterialExpressionScalarParameter>(
		UMaterialEditingLibrary::CreateMaterialExpression(Mat, UMaterialExpressionScalarParameter::StaticClass(), -900, 1200));
	CarPaintOn->ParameterName = TEXT("CarPaintOn");
	CarPaintOn->DefaultValue = 0.0f;
	CarPaintOn->bUseCustomPrimitiveData = true;
	CarPaintOn->PrimitiveDataIndex = 3;
	UMaterialExpressionMultiply* Amount = CastChecked<UMaterialExpressionMultiply>(
		UMaterialEditingLibrary::CreateMaterialExpression(Mat, UMaterialExpressionMultiply::StaticClass(), -400, 900));
	UMaterialEditingLibrary::ConnectMaterialExpressions(Painted, FString(), Amount, TEXT("A"));
	UMaterialEditingLibrary::ConnectMaterialExpressions(CarPaintOn, FString(), Amount, TEXT("B"));
	UMaterialExpressionLinearInterpolate* Base = CastChecked<UMaterialExpressionLinearInterpolate>(
		UMaterialEditingLibrary::CreateMaterialExpression(Mat, UMaterialExpressionLinearInterpolate::StaticClass(), -250, 0));
	UMaterialEditingLibrary::ConnectMaterialExpressions(Color, FString(), Base, TEXT("A"));
	UMaterialEditingLibrary::ConnectMaterialExpressions(CarPaint, FString(), Base, TEXT("B"));
	UMaterialEditingLibrary::ConnectMaterialExpressions(Amount, FString(), Base, TEXT("Alpha"));

	UMaterialExpressionMultiply* Glow = CastChecked<UMaterialExpressionMultiply>(
		UMaterialEditingLibrary::CreateMaterialExpression(Mat, UMaterialExpressionMultiply::StaticClass(), -250, 600));
	UMaterialEditingLibrary::ConnectMaterialExpressions(Color, FString(), Glow, TEXT("A"));
	UMaterialEditingLibrary::ConnectMaterialExpressions(Channel(3, false, 600), FString(), Glow, TEXT("B"));

	// 표면 무늬: UV4 에 담긴 번호에 따라 색, 거칠기, 법선을 바꾼다. 번호가 0 이면 그대로 통과한다.
	UMaterialExpression* Kind = Channel(4, true, 1400);
	UMaterialExpressionTextureCoordinate* UV0 = CastChecked<UMaterialExpressionTextureCoordinate>(
		UMaterialEditingLibrary::CreateMaterialExpression(Mat, UMaterialExpressionTextureCoordinate::StaticClass(), -550, 1600));
	UV0->CoordinateIndex = 0;
	UMaterialExpression* WorldPos = UMaterialEditingLibrary::CreateMaterialExpression(Mat, UMaterialExpressionWorldPosition::StaticClass(), -550, 1700);
	UMaterialExpression* VertexNormal = UMaterialEditingLibrary::CreateMaterialExpression(Mat, UMaterialExpressionVertexNormalWS::StaticClass(), -550, 1800);
	UMaterialExpression* Time = UMaterialEditingLibrary::CreateMaterialExpression(Mat, UMaterialExpressionTime::StaticClass(), -550, 1900);

	UMaterialExpressionCustom* Detail = CastChecked<UMaterialExpressionCustom>(
		UMaterialEditingLibrary::CreateMaterialExpression(Mat, UMaterialExpressionCustom::StaticClass(), 0, 800));
	Detail->Description = TEXT("TwinDetail");
	Detail->Code = FString(TwinDetailVersion) + TEXT("\n") + TwinDetailCode;
	Detail->OutputType = CMOT_Float3;
	Detail->Inputs.Reset();
	UMaterialExpressionTextureObject* Atlas = CastChecked<UMaterialExpressionTextureObject>(
		UMaterialEditingLibrary::CreateMaterialExpression(Mat, UMaterialExpressionTextureObject::StaticClass(), -550, 2000));
	Atlas->Texture = RoadAtlas();
	Atlas->SamplerType = SAMPLERTYPE_Color;
	UMaterialExpression* Sources[] = {Base, Channel(2, false, 300), Channel(3, true, 450), Glow, Kind, WorldPos, UV0, VertexNormal, Time, Atlas};
	const TCHAR* Names[] = {TEXT("Base"), TEXT("Metal"), TEXT("Rough"), TEXT("Glow"), TEXT("Kind"), TEXT("WP"), TEXT("UV"), TEXT("VN"), TEXT("T"), TEXT("Atlas")};
	for (int32 I = 0; I < UE_ARRAY_COUNT(Names); ++I)
	{
		FCustomInput& Input = Detail->Inputs.AddDefaulted_GetRef();
		Input.InputName = Names[I];
		Input.Input.Connect(0, Sources[I]);
	}
	const TPair<const TCHAR*, ECustomMaterialOutputType> Outputs[] = {
		{TEXT("OutRough"), CMOT_Float1}, {TEXT("OutMetal"), CMOT_Float1}, {TEXT("OutGlow"), CMOT_Float3}, {TEXT("OutNormal"), CMOT_Float3}};
	for (const TPair<const TCHAR*, ECustomMaterialOutputType>& Pair : Outputs)
	{
		FCustomOutput& Output = Detail->AdditionalOutputs.AddDefaulted_GetRef();
		Output.OutputName = Pair.Key;
		Output.OutputType = Pair.Value;
	}
	Detail->RebuildOutputs();
	Mat->bTangentSpaceNormal = false;                      // 법선은 월드 기준으로 내보낸다
	UMaterialEditingLibrary::ConnectMaterialProperty(Detail, FString(), MP_BaseColor);
	UMaterialEditingLibrary::ConnectMaterialProperty(Detail, TEXT("OutMetal"), MP_Metallic);
	UMaterialEditingLibrary::ConnectMaterialProperty(Detail, TEXT("OutRough"), MP_Roughness);
	UMaterialEditingLibrary::ConnectMaterialProperty(Detail, TEXT("OutGlow"), MP_EmissiveColor);
	UMaterialEditingLibrary::ConnectMaterialProperty(Detail, TEXT("OutNormal"), MP_Normal);
	if (bClip)
	{
		Mat->BlendMode = BLEND_Masked;
		UMaterialEditingLibrary::ConnectMaterialProperty(ClipSide(Mat), FString(), MP_OpacityMask);
	}
	UMaterialEditingLibrary::RecompileMaterial(Mat);

	Package->MarkPackageDirty();
	Touched.AddUnique(Package);
	return Mat;
}

// 디지털 보기에 쓰는 재질 두 개.
//   M_TwinHoloScreen: 원래 화면을 어두운 남색으로 가라앉히고 물체의 윤곽과 모서리에 파란 선을 긋는 후처리
//   M_TwinHoloLine: 완성차 도로의 가장자리와 중앙선. 후처리 뒤에 그려져서 남는다.
//   M_TwinClip, M_TwinGlassClip, M_TwinPaintClip: 바뀌는 동안 배경과 작업자에게 입혀 경계선의 한쪽만 그린다.
// 둘 다 Wipe (0~1) 보다 왼쪽 화면에만 나타나서, 값을 올리면 왼쪽에서 오른쪽으로 바뀌어 간다.
static const TCHAR* TwinHoloVersion = TEXT("// TwinHolo 9");

void FTwinBuilder::DigitalMaterials()
{
	// 바뀌는 동안 배경과 작업자에게 입히는 재질. 경계선이 지나간 쪽에서만 사라진다.
	MasterMaterial(false, true);
	MasterMaterial(true, true);
	PaintMaterial(true);

	const auto Begin = [this](const TCHAR* Name) -> UMaterial*
	{
		const FString PackageName = FString(TEXT("/Game/Materials/")) + Name;
		UMaterial* Mat = LoadExisting<UMaterial>(PackageName, Name);
		if (Mat)
		{
			for (const UMaterialExpression* Expression : Mat->GetExpressions())
			{
				const UMaterialExpressionCustom* Custom = Cast<UMaterialExpressionCustom>(Expression);
				if (Custom && Custom->Code.StartsWith(TwinHoloVersion))
				{
					return nullptr;                             // 이미 지금 판이다
				}
			}
			UMaterialEditingLibrary::DeleteAllMaterialExpressions(Mat);
		}
		else
		{
			UMaterialFactoryNew* Factory = NewObject<UMaterialFactoryNew>();
			Mat = CastChecked<UMaterial>(Factory->FactoryCreateNew(
				UMaterial::StaticClass(), CreatePackage(*PackageName), Name, RF_Public | RF_Standalone, nullptr, GWarn));
			FAssetRegistryModule::AssetCreated(Mat);
		}
		return Mat;
	};
	// 입력 이름과 연결할 노드. 화면 재질은 깊이, 면 방향, 커스텀 깊이도 읽는다.
	const auto Finish = [this](UMaterial* Mat, const TCHAR* Body, std::initializer_list<TPair<const TCHAR*, ESceneTextureId>> Textures)
	{
		TArray<TPair<const TCHAR*, UMaterialExpression*>> Sources;
		Sources.Emplace(TEXT("UV"), UMaterialEditingLibrary::CreateMaterialExpression(Mat, UMaterialExpressionScreenPosition::StaticClass(), -600, 0));
		UMaterialExpressionScalarParameter* Wipe = CastChecked<UMaterialExpressionScalarParameter>(
			UMaterialEditingLibrary::CreateMaterialExpression(Mat, UMaterialExpressionScalarParameter::StaticClass(), -600, 150));
		Wipe->ParameterName = TEXT("Wipe");
		Wipe->DefaultValue = 1.1f;
		Sources.Emplace(TEXT("Wipe"), Wipe);
		// 면에 옅게 남기는 원래 화면의 밝기에 곱하는 값
		UMaterialExpressionScalarParameter* Dim = CastChecked<UMaterialExpressionScalarParameter>(
			UMaterialEditingLibrary::CreateMaterialExpression(Mat, UMaterialExpressionScalarParameter::StaticClass(), -600, 225));
		Dim->ParameterName = TEXT("Dim");
		Dim->DefaultValue = 0.125f;
		Sources.Emplace(TEXT("Dim"), Dim);
		Sources.Emplace(TEXT("Exposure"), UMaterialEditingLibrary::CreateMaterialExpression(Mat, UMaterialExpressionEyeAdaptation::StaticClass(), -600, 300));
		Sources.Emplace(TEXT("Pos"), UMaterialEditingLibrary::CreateMaterialExpression(Mat, UMaterialExpressionWorldPosition::StaticClass(), -600, 375));
		Sources.Emplace(TEXT("Cam"), UMaterialEditingLibrary::CreateMaterialExpression(Mat, UMaterialExpressionCameraPositionWS::StaticClass(), -600, 410));
		int32 Y = 450;
		for (const TPair<const TCHAR*, ESceneTextureId>& Texture : Textures)
		{
			UMaterialExpressionSceneTexture* Input = CastChecked<UMaterialExpressionSceneTexture>(
				UMaterialEditingLibrary::CreateMaterialExpression(Mat, UMaterialExpressionSceneTexture::StaticClass(), -600, Y));
			Input->SceneTextureId = Texture.Value;
			Sources.Emplace(Texture.Key, Input);
			Y += 150;
		}
		UMaterialExpressionCustom* Custom = CastChecked<UMaterialExpressionCustom>(
			UMaterialEditingLibrary::CreateMaterialExpression(Mat, UMaterialExpressionCustom::StaticClass(), -250, 100));
		Custom->Description = TEXT("TwinHolo");
		Custom->Code = FString(TwinHoloVersion) + TEXT("\n") + Body;
		Custom->OutputType = CMOT_Float3;
		Custom->Inputs.Reset();
		for (const TPair<const TCHAR*, UMaterialExpression*>& Source : Sources)
		{
			FCustomInput& Input = Custom->Inputs.AddDefaulted_GetRef();
			Input.InputName = Source.Key;
			Input.Input.Connect(0, Source.Value);
		}
		UMaterialEditingLibrary::ConnectMaterialProperty(Custom, FString(), MP_EmissiveColor);
		UMaterialEditingLibrary::RecompileMaterial(Mat);
		Mat->MarkPackageDirty();
		Touched.AddUnique(Mat->GetOutermost());
	};

	// 완성차 도로의 가장자리와 중앙선을 그리는 재질
	if (UMaterial* Line = Begin(TEXT("M_TwinHoloLine")))
	{
		Line->BlendMode = BLEND_Additive;
		Line->SetShadingModel(MSM_Unlit);
		Line->TwoSided = true;
		Line->TranslucencyPass = MTP_AfterDOF;                // 후처리로 가라앉힌 화면 위에 그려진다
		Finish(Line,
			TEXT("float On = saturate((Wipe - UV.x) * 400.0);\n")
			TEXT("return float3(0.10, 0.52, 1.0) * (0.55 * On / max(Exposure, 1e-5));"), {});
	}
	if (UMaterial* Screen = Begin(TEXT("M_TwinHoloScreen")))
	{
		Screen->MaterialDomain = MD_PostProcess;
		Screen->BlendableLocation = BL_SceneColorBeforeDOF;
		Finish(Screen,
			// 경계는 화면 폭의 3% 에 걸쳐 섞는다. 한 프레임에 그만큼씩 움직이므로, 날카롭게 자르면 눈에는 경계가 두 줄로 보인다
			TEXT("float On = smoothstep(-0.015, 0.015, Wipe - UV.x);\n")
			TEXT("float Inv = 1.0 / max(Exposure, 1e-5);\n")
			// 배경을 지워 화면이 어두워지면 자동 노출이 남은 물체를 밝히므로, 면의 밝기에 상한을 둔다
			TEXT("float Lum = min(dot(Scene.rgb, float3(0.30, 0.59, 0.11)) * Dim, 0.3 * Inv);\n")
			// 어두운 남색 바탕에 원래 화면의 밝기를 옅게 남겨서 면의 굴곡이 읽힌다.
			// 노출은 건드리지 않는다. 바뀌지 않은 쪽과 돌아온 화면이 처음부터 제 밝기로 나온다
			TEXT("float3 Holo = float3(0.004, 0.011, 0.028) * Inv + Lum * float3(0.08, 0.30, 0.72);\n")
			// 선: 삼각형마다 긋지 않고 윤곽(깊이가 끊기는 곳)과 모서리(면 방향이 꺾이는 곳)에만 긋는다
			TEXT("float2 C = GetDefaultSceneTextureUV(Parameters, PPI_SceneDepth);\n")
			TEXT("float2 Px = GetSceneTextureBufferSize(PPI_SceneDepth).zw;\n")
			TEXT("float D0 = max(Depth.r, 1.0);\n")
			TEXT("float W0 = 1.0 / D0;\n")
			TEXT("float3 N0 = Facing.rgb;\n")
			TEXT("float Line = 0.0;\n")
			TEXT("for (int I = 0; I < 2; ++I)\n")
			TEXT("{\n")
			TEXT("	float2 Step = I == 0 ? float2(Px.x, 0.0) : float2(0.0, Px.y);\n")
			TEXT("	float2 A = ClampSceneTextureUV(C + Step, PPI_SceneDepth);\n")
			TEXT("	float2 B = ClampSceneTextureUV(C - Step, PPI_SceneDepth);\n")
			TEXT("	float Da = max(SceneTextureLookup(A, PPI_SceneDepth, false).r, 1.0);\n")
			TEXT("	float Db = max(SceneTextureLookup(B, PPI_SceneDepth, false).r, 1.0);\n")
			// 평면은 화면에서 1/깊이가 고르게 변하므로, 그 굽은 정도가 큰 곳이 앞쪽 물체의 윤곽이다
			TEXT("	Line = max(Line, smoothstep(0.010, 0.030, (2.0 * W0 - 1.0 / Da - 1.0 / Db) * D0));\n")
			TEXT("	float3 Na = SceneTextureLookup(A, PPI_WorldNormal, false).rgb;\n")
			TEXT("	float Same = step(abs(Da - D0), 0.03 * D0);\n")
			TEXT("	Line = max(Line, smoothstep(0.30, 0.65, 1.0 - dot(N0, Na)) * Same);\n")
			TEXT("}\n")
			// 하늘과 바닥 아래로 내려간 부분은 지운다. 배경과 작업자는 이쪽에서는 그려지지 않는다 (경계선에서 잘리는 재질).
			TEXT("const float Floor = -30.0, Cell = 1000.0;\n")
			TEXT("float Keep = step(D0, 3.0e6) * step(Floor - 40.0, Pos.z);\n")
			TEXT("float Far = lerp(0.35, 1.0, exp(-D0 / 9000.0));\n")
			TEXT("Holo += float3(0.10, 0.52, 1.0) * (0.50 * Line * Far * Inv);\n")
			// 지운 자리에는 정사각형 격자 바닥을 깐다 (한 칸 10 m). 화면의 물체와 무관하게 시선과 바닥 평면이 만나는 곳으로 그린다.
			TEXT("float3 Dir = normalize(Pos - Cam);\n")
			TEXT("float Down = step(Dir.z, -1.0e-4) * step(Floor, Cam.z);\n")
			TEXT("float Reach = (Floor - Cam.z) / min(Dir.z, -1.0e-4);\n")
			TEXT("float2 Q = (Cam.xy + Dir.xy * Reach) / Cell;\n")
			TEXT("float2 Wd = max(fwidth(Q), 1.0e-6);\n")
			TEXT("float2 Gd = abs(frac(Q - 0.5) - 0.5) / Wd;\n")
			TEXT("float Grid = (1.0 - saturate(min(Gd.x, Gd.y))) * saturate(1.2 - 2.5 * max(Wd.x, Wd.y)) * Down * exp(-Reach / 200000.0);\n")
			TEXT("float3 Ground = float3(0.004, 0.011, 0.028) * Inv + float3(0.10, 0.52, 1.0) * (0.16 * Grid * Inv);\n")
			TEXT("Holo = lerp(Ground, Holo, Keep);\n")
			// 바뀌는 경계에 밝은 띠. 가는 선이 아니라 같은 폭으로 번진 빛이라, 빠르게 움직여도 여러 줄로 끊겨 보이지 않는다
			TEXT("float Away = (Wipe - UV.x) / 0.016;\n")
			TEXT("float Edge = exp(-Away * Away) * step(-0.04, Wipe) * step(Wipe, 1.04);\n")
			TEXT("return lerp(Scene.rgb, Holo, On) + float3(0.25, 0.75, 1.0) * (0.45 * Edge * Inv);"),
			{{TEXT("Scene"), PPI_PostProcessInput0}, {TEXT("Depth"), PPI_SceneDepth}, {TEXT("Facing"), PPI_WorldNormal}});
	}
}

UMaterialInterface* FTwinBuilder::Material(const FTwinGlbMaterial& Source)
{
	if (UMaterialInterface** Found = Materials.Find(Source.Name))
	{
		return *Found;
	}
	const FString Name = TEXT("MI_") + Source.Name;
	const FString PackageName = TEXT("/Game/Materials/") + Name;
	UMaterialInstanceConstant* Instance = LoadExisting<UMaterialInstanceConstant>(PackageName, Name);
	// 마스터 재질을 만드는 동안 GC 가 돌 수 있어서, 빈 패키지와 팩토리는 그 뒤에 만든다
	UMaterial* Parent = Instance ? nullptr : MasterMaterial(Source.bTranslucent);
	if (UMaterial* Base = Instance ? Instance->GetMaterial() : nullptr)
	{
		if (AllowInstances(Base))                           // 예전에 만든 마스터 재질
		{
			Base->MarkPackageDirty();
			Touched.AddUnique(Base->GetPackage());
		}
	}
	UPackage* Package = Instance ? Instance->GetPackage() : CreatePackage(*PackageName);
	if (!Instance)
	{
		UMaterialInstanceConstantFactoryNew* Factory = NewObject<UMaterialInstanceConstantFactoryNew>();
		Factory->InitialParent = Parent;
		Instance = CastChecked<UMaterialInstanceConstant>(Factory->FactoryCreateNew(
			UMaterialInstanceConstant::StaticClass(), Package, *Name, RF_Public | RF_Standalone, nullptr, GWarn));
		FAssetRegistryModule::AssetCreated(Instance);
	}
	// 값은 Tools/modeling/materials.py 의 팔레트를 따른다
	const EMaterialParameterAssociation Global = EMaterialParameterAssociation::GlobalParameter;
	UMaterialEditingLibrary::SetMaterialInstanceVectorParameterValue(Instance, TEXT("BaseColor"),
		FLinearColor(Source.Color.R, Source.Color.G, Source.Color.B, 1.0f), Global);
	UMaterialEditingLibrary::SetMaterialInstanceScalarParameterValue(Instance, TEXT("Metallic"), Source.Metallic, Global);
	UMaterialEditingLibrary::SetMaterialInstanceScalarParameterValue(Instance, TEXT("Roughness"), Source.Roughness, Global);
	UMaterialEditingLibrary::SetMaterialInstanceScalarParameterValue(Instance, TEXT("Emissive"), Source.Emissive, Global);
	if (Source.bTranslucent)
	{
		UMaterialEditingLibrary::SetMaterialInstanceScalarParameterValue(Instance, TEXT("Opacity"), Source.Color.A, Global);
	}
	UMaterialEditingLibrary::UpdateMaterialInstance(Instance);
	Package->MarkPackageDirty();
	Touched.AddUnique(Package);
	Materials.Add(Source.Name, Instance);
	return Instance;
}

// ---------------------------------------------------------------- 메시

UStaticMesh* FTwinBuilder::ImportMesh(const FString& MeshName, const FTwinGlb& Glb, const Twin::FPartDef* Part)
{
	const FString AssetName = TEXT("SM_") + MeshName;
	const FString PackageName = TwinData::MeshPackage(MeshName);
	UStaticMesh* Mesh = LoadExisting<UStaticMesh>(PackageName, AssetName);
	UPackage* Package = Mesh ? Mesh->GetPackage() : CreatePackage(*PackageName);
	const bool bNew = Mesh == nullptr;
	if (bNew)
	{
		Mesh = NewObject<UStaticMesh>(Package, *AssetName, RF_Public | RF_Standalone);
		Mesh->InitResources();
		Mesh->SetLightingGuid(FGuid::NewGuid());
	}
	else
	{
		Mesh->Modify();
	}

	FMeshDescription Desc;
	FStaticMeshAttributes Attributes(Desc);
	Attributes.Register();
	TVertexAttributesRef<FVector3f> Positions = Attributes.GetVertexPositions();
	TVertexInstanceAttributesRef<FVector3f> Normals = Attributes.GetVertexInstanceNormals();
	TVertexInstanceAttributesRef<FVector2f> UVs = Attributes.GetVertexInstanceUVs();
	TVertexInstanceAttributesRef<FVector4f> Colors = Attributes.GetVertexInstanceColors();
	TPolygonGroupAttributesRef<FName> SlotNames = Attributes.GetPolygonGroupMaterialSlotNames();

	UVs.SetNumChannels(5);

	TArray<FStaticMaterial> StaticMaterials;
	TArray<FVertexInstanceID> Corners;
	int32 NumTriangles = 0;
	FPolygonGroupID PaintGroup = INDEX_NONE;
	for (const FTwinGlbPrimitive& Prim : Glb.Primitives)
	{
		const FTwinGlbMaterial& Source = Glb.Materials[Prim.Material];
		FPolygonGroupID Group;
		if (!Source.bTranslucent)
		{
			if (PaintGroup == INDEX_NONE)
			{
				const FName SlotName(TEXT("paint"));
				StaticMaterials.Add(FStaticMaterial(PaintMaterial(), SlotName, SlotName));
				PaintGroup = Desc.CreatePolygonGroup();
				SlotNames[PaintGroup] = SlotName;
			}
			Group = PaintGroup;
		}
		else
		{
			const FName SlotName(*Source.Name);
			StaticMaterials.Add(FStaticMaterial(Material(Source), SlotName, SlotName));
			Group = Desc.CreatePolygonGroup();
			SlotNames[Group] = SlotName;
		}

		const bool bCarPaint = Source.Name == TEXT("car_paint");   // 차량마다 색을 바꿀 수 있는 면
		const bool bTint = Prim.Tints.Num() == Prim.Positions.Num();
		const float Detail = static_cast<float>(Source.Detail);
		Corners.Reset(Prim.Positions.Num());
		for (int32 I = 0; I < Prim.Positions.Num(); ++I)
		{
			const FVertexID Vertex = Desc.CreateVertex();
			Positions[Vertex] = Prim.Positions[I];
			const FVertexInstanceID Corner = Desc.CreateVertexInstance(Vertex);
			Normals[Corner] = Prim.Normals[I];
			UVs.Set(Corner, 0, Prim.UVs[I]);
			const FVector3f Tint = bTint ? Prim.Tints[I] : FVector3f::OneVector;
			UVs.Set(Corner, 1, FVector2f(Source.Color.R * Tint.X, Source.Color.G * Tint.Y));
			UVs.Set(Corner, 2, FVector2f(Source.Color.B * Tint.Z, Source.Metallic));
			UVs.Set(Corner, 3, FVector2f(Source.Roughness, Source.Emissive));
			UVs.Set(Corner, 4, FVector2f(Detail, 0.0f));
			Colors[Corner] = FVector4f(bCarPaint ? 0.0f : 1.0f, 1.0f, 1.0f, 1.0f);
			Corners.Add(Corner);
		}
		for (int32 I = 0; I + 2 < Prim.Indices.Num(); I += 3)
		{
			const int32 A = static_cast<int32>(Prim.Indices[I]);
			const int32 B = static_cast<int32>(Prim.Indices[I + 1]);
			const int32 C = static_cast<int32>(Prim.Indices[I + 2]);
			if (A == B || B == C || A == C)
			{
				continue;
			}
			const FVertexInstanceID Triangle[3] = {Corners[A], Corners[B], Corners[C]};
			Desc.CreateTriangle(Group, MakeArrayView(Triangle, 3));
			++NumTriangles;
		}
	}

	Mesh->SetNumSourceModels(1);
	FMeshBuildSettings& Settings = Mesh->GetSourceModel(0).BuildSettings;
	Settings.bRecomputeNormals = false;                    // 모델러가 준 법선을 그대로 쓴다
	Settings.bRecomputeTangents = true;
	Settings.bUseMikkTSpace = true;
	Settings.bRemoveDegenerates = true;
	Settings.bGenerateLightmapUVs = false;                 // 조명은 전부 동적이다
	Settings.bUseFullPrecisionUVs = true;                  // 색과 m 단위 UV 를 그대로 싣는다
	Settings.bBuildReversedIndexBuffer = false;
	if (MeshName.EndsWith(TEXT("_yard")))
	{
		// 야적장에는 같은 차가 수천 대 선다. 가까운 차만 원래 모델로 그리고 먼 차는 엔진이 줄인 단계로 그린다.
		static const float Percent[] = {1.0f, 0.3f, 0.08f, 0.02f, 0.005f, 0.0015f};
		static const float Screen[] = {1.0f, 0.3f, 0.1f, 0.035f, 0.016f, 0.007f};
		const int32 NumLods = UE_ARRAY_COUNT(Percent);
		const FMeshBuildSettings Base = Settings;
		Mesh->SetNumSourceModels(NumLods);
		Mesh->SetAutoComputeLODScreenSize(false);
		for (int32 Lod = 0; Lod < NumLods; ++Lod)
		{
			FStaticMeshSourceModel& Model = Mesh->GetSourceModel(Lod);
			Model.BuildSettings = Base;
			Model.ReductionSettings.PercentTriangles = Percent[Lod];
			Model.ScreenSize.Default = Screen[Lod];
		}
	}
	else if (MeshName.EndsWith(TEXT("__port")) && !MeshName.EndsWith(TEXT("surroundings__port")))
	{
		// 배의 겉모양. 멀리서는 난간과 줄이 화소보다 가늘어 엔진이 줄인 단계로 그린다.
		static const float Percent[] = {1.0f, 0.45f, 0.15f};
		static const float Screen[] = {1.0f, 0.35f, 0.12f};
		const FMeshBuildSettings Base = Settings;
		Mesh->SetNumSourceModels(UE_ARRAY_COUNT(Percent));
		Mesh->SetAutoComputeLODScreenSize(false);
		for (int32 Lod = 0; Lod < UE_ARRAY_COUNT(Percent); ++Lod)
		{
			FStaticMeshSourceModel& Model = Mesh->GetSourceModel(Lod);
			Model.BuildSettings = Base;
			Model.ReductionSettings.PercentTriangles = Percent[Lod];
			Model.ScreenSize.Default = Screen[Lod];
		}
	}
	Mesh->CreateMeshDescription(0, MoveTemp(Desc));
	Mesh->CommitMeshDescription(0, UStaticMesh::FCommitMeshDescriptionParams());
	Mesh->SetStaticMaterials(StaticMaterials);
	Mesh->SetImportVersion(EImportStaticMeshVersion::LastVersion);

	// 충돌체는 모델러가 만든 볼록 껍질을 그대로 쓴다 (간섭 검사에 쓴 것과 같은 모양)
	Mesh->CreateBodySetup();
	UBodySetup* Body = Mesh->GetBodySetup();
	Body->Modify();
	Body->RemoveSimpleCollision();
	Body->CollisionTraceFlag = CTF_UseSimpleAsComplex;
	if (Part)
	{
		for (const Twin::FHull& Hull : Part->Hulls)
		{
			FKConvexElem Elem;
			Elem.VertexData.Reserve(static_cast<int32>(Hull.Points.size()));
			for (const Twin::FVec3& P : Hull.Points)
			{
				Elem.VertexData.Add(TwinData::ToPoint(P.X, P.Y, P.Z));
			}
			Elem.UpdateElemBox();
			Body->AggGeom.ConvexElems.Add(Elem);
		}
	}
	Mesh->SetCustomizedCollision(true);
	Body->InvalidatePhysicsData();
	Mesh->PostEditChange();                                // 렌더 데이터와 충돌 데이터를 만든다
	Body->CreatePhysicsMeshes();
	if (Mesh->GetNumTriangles(0) != NumTriangles)
	{
		UE_LOG(LogTitanic, Warning, TEXT("%s: 삼각형 수가 달라졌습니다 (GLB %d, 빌드 후 %d)"), *MeshName, NumTriangles, Mesh->GetNumTriangles(0));
	}

	if (bNew)
	{
		FAssetRegistryModule::AssetCreated(Mesh);
	}
	Package->MarkPackageDirty();
	Touched.AddUnique(Package);
	return Mesh;
}

bool FTwinBuilder::ImportMeshes(const FString& Only)
{
	const FString SourceDir = FPaths::Combine(FPaths::ProjectDir(), TEXT("SourceArt"), TEXT("Models"));
	TArray<FString> Files;
	IFileManager::Get().FindFiles(Files, *FPaths::Combine(SourceDir, TEXT("*.glb")), true, false);
	Files.Sort();
	if (Files.Num() == 0)
	{
		UE_LOG(LogTitanic, Error, TEXT("GLB 파일이 없습니다: %s (git lfs pull 을 했는지 확인하세요)"), *SourceDir);
		return false;
	}

	// 메시 이름 -> 충돌체를 가진 파트
	TMap<FString, const Twin::FPartDef*> Parts;
	for (const Twin::FAssetDef& Asset : Scene.Assets())
	{
		for (const Twin::FPartDef& Part : Asset.Parts)
		{
			Parts.Add(UTF8_TO_TCHAR(Part.Mesh.c_str()), &Part);
		}
	}

	TArray<FString> Wanted;
	Only.ParseIntoArray(Wanted, TEXT(","));
	const TArray<FString> AllFiles = Files;
	if (Wanted.Num() > 0)
	{
		Files.RemoveAll([&Wanted](const FString& File)
		{
			return !Wanted.ContainsByPredicate([&File](const FString& Name) { return File.Contains(Name); });
		});
	}

	int32 Failed = 0, NoHull = 0;
	FScopedSlowTask Task(static_cast<float>(Files.Num()), LOCTEXT("Import", "GLB 모델 임포트"));
	Task.MakeDialog();
	for (const FString& File : Files)
	{
		Task.EnterProgressFrame(1.0f, FText::FromString(File));
		const FString MeshName = FPaths::GetBaseFilename(File);
		FTwinGlb Glb;
		FString Error;
		if (!LoadTwinGlb(FPaths::Combine(SourceDir, File), Glb, Error))
		{
			UE_LOG(LogTitanic, Error, TEXT("%s: %s"), *File, *Error);
			++Failed;
			continue;
		}
		const Twin::FPartDef* const* Part = Parts.Find(MeshName);
		if (!Part)
		{
			UE_LOG(LogTitanic, Warning, TEXT("%s: assets.json 에 없는 메시라 충돌체 없이 임포트합니다"), *File);
			++NoHull;
		}
		ImportMesh(MeshName, Glb, Part ? *Part : nullptr);
	}
	for (const TPair<FString, const Twin::FPartDef*>& Pair : Parts)
	{
		if (!AllFiles.Contains(Pair.Key + TEXT(".glb")))
		{
			UE_LOG(LogTitanic, Error, TEXT("assets.json 의 메시 %s 에 해당하는 GLB 가 없습니다"), *Pair.Key);
			++Failed;
		}
	}

	const bool bSaved = UEditorLoadingAndSavingUtils::SavePackages(Touched, false);
	UE_LOG(LogTitanic, Display, TEXT("메시 %d개 임포트, 재질 %d개, 실패 %d개, 충돌체 없음 %d개, 저장 %s"),
		Files.Num() - Failed, Materials.Num(), Failed, NoHull, bSaved ? TEXT("성공") : TEXT("실패"));
	return Failed == 0 && bSaved;
}

// ---------------------------------------------------------------- 레벨

void FTwinBuilder::PlaceStatics(UWorld* World)
{
	Twin::FFrame Frame;
	Scene.Evaluate(0.0, Frame);
	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	int32 Placed = 0, Missing = 0;
	for (const Twin::FGroup& Group : Scene.Groups())
	{
		if (!Group.bStatic)
		{
			continue;
		}
		const FString GroupName = UTF8_TO_TCHAR(Group.Name.c_str());
		const TCHAR* Folder = Group.Kind == Twin::EGroupKind::Site ? TEXT("Twin/Building") : TEXT("Twin/Props");
		for (int32 S = Group.FirstSlot; S < Group.FirstSlot + Group.NumSlots; ++S)
		{
			const Twin::FSlot& Slot = Scene.Slots()[static_cast<size_t>(S)];
			const FString MeshName = UTF8_TO_TCHAR(Scene.MeshName(Slot).c_str());
			UStaticMesh* Mesh = LoadObject<UStaticMesh>(nullptr, *TwinData::MeshObjectPath(MeshName));
			if (!Mesh)
			{
				UE_LOG(LogTitanic, Error, TEXT("%s: 메시 %s 가 없습니다"), *GroupName, *MeshName);
				++Missing;
				continue;
			}
			const FTransform Transform = TwinData::ToTransform(Frame.Slots[static_cast<size_t>(S)].World);
			AStaticMeshActor* Actor = World->SpawnActor<AStaticMeshActor>(AStaticMeshActor::StaticClass(), Transform, Params);
			if (!Actor)
			{
				continue;
			}
			const FString Label = Group.NumSlots > 1 ? GroupName + TEXT(" ") + UTF8_TO_TCHAR(Slot.Label.c_str()) : GroupName;
			Tagged(Actor, Label, Folder);
			Actor->GetStaticMeshComponent()->SetStaticMesh(Mesh);
			Actor->GetStaticMeshComponent()->SetCollisionProfileName(TEXT("BlockAll"));
			++Placed;
		}
	}
	UE_LOG(LogTitanic, Display, TEXT("고정물 %d개 배치, 메시 없음 %d개"), Placed, Missing);
}

void FTwinBuilder::PlaceEnvironment(UWorld* World)
{
	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	const TCHAR* Folder = TEXT("Twin/Environment");
	const double SizeX = Scene.SizeX(), SizeY = Scene.SizeY();

	Tagged(World->SpawnActor<ATwinFactory>(ATwinFactory::StaticClass(), FTransform::Identity, Params), TEXT("TwinFactory"), TEXT("Twin"));

	// 햇빛은 남쪽 높은 곳에서 들어온다. 실제 방위로 남쪽은 공장 좌표의 (+X, -Y) 쪽이고, 이른 오후의 해에 맞춘다.
	// 조명 액터는 기본 회전이 있어서 스폰 변환에 넣으면 그 위에 겹친다. 방향은 스폰 뒤에 따로 준다.
	if (ADirectionalLight* Sun = Tagged(World->SpawnActor<ADirectionalLight>(ADirectionalLight::StaticClass(),
		FTransform(TwinData::ToPoint(SizeX * 0.5, SizeY * 0.5, 60.0)), Params), TEXT("Sun"), Folder))
	{
		Sun->SetActorRotation(FRotator(-52.0, -110.0, 0.0));
		Sun->GetLightComponent()->SetMobility(EComponentMobility::Movable);
		Sun->GetLightComponent()->SetIntensity(8.0f);
	}
	if (ASkyLight* Sky = Tagged(World->SpawnActor<ASkyLight>(ASkyLight::StaticClass(),
		FTransform(TwinData::ToPoint(SizeX * 0.5, SizeY * 0.5, 40.0)), Params), TEXT("SkyLight"), Folder))
	{
		Sky->GetLightComponent()->SetMobility(EComponentMobility::Movable);
		Sky->GetLightComponent()->bRealTimeCapture = true;
		Sky->GetLightComponent()->MarkRenderStateDirty();
	}
	Tagged(World->SpawnActor<ASkyAtmosphere>(ASkyAtmosphere::StaticClass(), FTransform::Identity, Params), TEXT("SkyAtmosphere"), Folder);
	Tagged(World->SpawnActor<AVolumetricCloud>(AVolumetricCloud::StaticClass(), FTransform::Identity, Params), TEXT("Clouds"), Folder);
	// 먼 산과 바다가 흐려지는 정도의 옅은 안개. 건물 안에는 끼지 않게 멀리서 시작한다.
	if (AExponentialHeightFog* Fog = Tagged(World->SpawnActor<AExponentialHeightFog>(AExponentialHeightFog::StaticClass(),
		FTransform(TwinData::ToPoint(SizeX * 0.5, SizeY * 0.5, 0.0)), Params), TEXT("Fog"), Folder))
	{
		Fog->GetComponent()->SetFogDensity(0.006f);
		Fog->GetComponent()->SetFogHeightFalloff(0.05f);
		Fog->GetComponent()->SetStartDistance(30000.0f);
		Fog->GetComponent()->SetFogInscatteringColor(FLinearColor(0.42f, 0.50f, 0.58f));
	}

	// 자동 노출의 기본 보정(+1 스톱)을 빼서 햇빛 든 바닥이 하얗게 날아가지 않게 한다
	if (APostProcessVolume* Post = Tagged(World->SpawnActor<APostProcessVolume>(APostProcessVolume::StaticClass(), FTransform::Identity, Params), TEXT("Exposure"), Folder))
	{
		Post->bUnbound = true;
		Post->Settings.bOverride_AutoExposureBias = true;
		Post->Settings.AutoExposureBias = 0.0f;
	}

	// 천장 조명. 등기구는 건물 모델에 들어 있고, 빛은 기둥 간격 한 칸에 하나씩만 둔다.
	// 그림자를 끈 빛이라 지붕과 벽을 뚫는다. 아래로만 비추고 닿는 거리를 줄여 밖으로 새지 않게 한다.
	const Twin::JValue& Building = Scene.Layout()["building"];
	const Twin::JValue& ColX = Building["col_x"];
	const Twin::JValue& ColY = Building["col_y"];
	const double LampZ = Building["lights"]["z"].AsNum(10.0) - 0.4;
	const Twin::JValue& Mezzanine = Building["mezzanine"];
	int32 Lamps = 0;
	for (size_t IX = 0; IX + 1 < ColX.Size(); ++IX)
	{
		for (size_t IY = 0; IY + 1 < ColY.Size(); ++IY)
		{
			const double X = (ColX[IX].AsNum() + ColX[IX + 1].AsNum()) * 0.5;
			const double Y = (ColY[IY].AsNum() + ColY[IY + 1].AsNum()) * 0.5;
			ASpotLight* Lamp = Tagged(World->SpawnActor<ASpotLight>(ASpotLight::StaticClass(),
				FTransform(TwinData::ToPoint(X, Y, LampZ)), Params), FString::Printf(TEXT("Lamp %02d"), Lamps), TEXT("Twin/Environment/Lamps"));
			if (USpotLightComponent* Light = Lamp ? Cast<USpotLightComponent>(Lamp->GetLightComponent()) : nullptr)
			{
				Lamp->SetActorRotation(FRotator(-90.0, 0.0, 0.0));
				Light->SetMobility(EComponentMobility::Movable);
				Light->SetIntensityUnits(ELightUnits::Candelas);
				// 2층 하역장 위는 바닥이 가까워서 같은 밝기면 하얗게 뜬다
				const bool bOverMezzanine = X > Mezzanine["x0"].AsNum() && X < Mezzanine["x1"].AsNum() && Y > Mezzanine["y0"].AsNum() && Y < Mezzanine["y1"].AsNum();
				Light->SetIntensity(bOverMezzanine ? 200.0f : 550.0f);
				Light->SetAttenuationRadius(1500.0f);
				Light->SetInnerConeAngle(25.0f);
				Light->SetOuterConeAngle(65.0f);
				Light->SetSourceRadius(80.0f);
				Light->SetCastShadows(false);
				++Lamps;
			}
		}
	}

	// 시작 위치: 서쪽 통로 위에서 라인을 내려다본다
	Tagged(World->SpawnActor<APlayerStart>(APlayerStart::StaticClass(),
		FTransform(FRotator(-12.0, 25.0, 0.0), TwinData::ToPoint(12.0, 52.0, 5.0)), Params), TEXT("PlayerStart"), Folder);
	UE_LOG(LogTitanic, Display, TEXT("조명 %d개 배치"), Lamps);
}

// 가까운 나무. a_site.py 가 남긴 SourceArt/Env/trees.csv 의 자리에 메시마다 인스턴스로 놓는다. 줄기 충돌체는 surroundings__green 에 있다.
void FTwinBuilder::PlaceTrees(UWorld* World)
{
	TArray<FString> Lines;
	const FString Path = FPaths::Combine(FPaths::ProjectDir(), TEXT("SourceArt/Env/trees.csv"));
	if (!FFileHelper::LoadFileToStringArray(Lines, *Path))
	{
		UE_LOG(LogTitanic, Error, TEXT("나무 자리표를 읽지 못했습니다: %s"), *Path);
		return;
	}
	TMap<FString, TArray<FTransform>> Spots;
	for (int32 I = 1; I < Lines.Num(); ++I)
	{
		TArray<FString> C;
		if (Lines[I].ParseIntoArray(C, TEXT(",")) != 8)
		{
			continue;
		}
		const auto Num = [&C](int32 K) { return FCString::Atod(*C[K]); };
		Spots.FindOrAdd(C[0]).Emplace(FRotator(0.0, -Num(4), 0.0), FVector(Num(1), -Num(2), Num(3)) * 100.0, FVector(Num(5), Num(6), Num(7)));
	}
	int32 Count = 0;
	for (const TPair<FString, TArray<FTransform>>& Spot : Spots)
	{
		UStaticMesh* Mesh = LoadObject<UStaticMesh>(nullptr, *FString::Printf(TEXT("/Game/Meshes/%s.%s"), *Spot.Key, *Spot.Key));
		AActor* Actor = Mesh ? World->SpawnActor<AActor>() : nullptr;
		if (!Actor)
		{
			UE_LOG(LogTitanic, Error, TEXT("나무 메시 %s 가 없습니다"), *Spot.Key);
			continue;
		}
		UInstancedStaticMeshComponent* Trees = NewObject<UInstancedStaticMeshComponent>(Actor, TEXT("Trees"), RF_Transactional);
		Trees->SetMobility(EComponentMobility::Static);
		Trees->SetStaticMesh(Mesh);
		Trees->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Actor->SetRootComponent(Trees);
		Actor->AddInstanceComponent(Trees);
		Trees->RegisterComponent();
		Trees->AddInstances(Spot.Value, false, true);
		Tagged(Actor, Spot.Key, TEXT("Twin/Building"));
		Count += Spot.Value.Num();
	}
	UE_LOG(LogTitanic, Display, TEXT("나무 %d그루를 메시 %d가지로 배치"), Count, Spots.Num());
}

bool FTwinBuilder::BuildLevel()
{
	UWorld* World = FPackageName::DoesPackageExist(MapPackage)
		? UEditorLoadingAndSavingUtils::LoadMap(MapPackage)
		: UEditorLoadingAndSavingUtils::NewBlankMap(false);
	if (!World)
	{
		UE_LOG(LogTitanic, Error, TEXT("레벨을 열지 못했습니다: %s"), MapPackage);
		return false;
	}

	// 전에 만든 액터만 지우고, 손으로 추가한 액터는 남긴다
	TArray<AActor*> Old;
	for (TActorIterator<AActor> It(World); It; ++It)
	{
		if (It->Tags.Contains(GeneratedTag))
		{
			Old.Add(*It);
		}
	}
	for (AActor* Actor : Old)
	{
		World->EditorDestroyActor(Actor, false);
	}

	PlaceStatics(World);
	PlaceTrees(World);
	PlaceEnvironment(World);

	if (!UEditorLoadingAndSavingUtils::SaveMap(World, MapPackage))
	{
		UE_LOG(LogTitanic, Error, TEXT("레벨을 저장하지 못했습니다: %s"), MapPackage);
		return false;
	}
	UE_LOG(LogTitanic, Display, TEXT("레벨 저장: %s (이전 액터 %d개 교체)"), MapPackage, Old.Num());
	return true;
}

#undef LOCTEXT_NAMESPACE
