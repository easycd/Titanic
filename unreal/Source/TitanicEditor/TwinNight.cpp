// 낮과 밤에 쓰는 에셋: 별과 달, 새 등, 바닥 빛 지도와 그 재질. Titanic.Build night 또는 -run=TitanicBuild -night
// 원본은 SourceArt/Night (GLB 는 Tools/night/kit 이 블렌더에서, LightMap.png 는 Tools/night/lights.py 가 만든다).
// 기존 메시와 재질은 건드리지 않는다.
#include "TwinBuilder.h"

#include "AssetRegistry/AssetRegistryModule.h"
#include "Core/TwinJson.h"
#include "Engine/StaticMesh.h"
#include "Engine/Texture2D.h"
#include "Factories/MaterialFactoryNew.h"
#include "Factories/TextureFactory.h"
#include "FileHelpers.h"
#include "HAL/FileManager.h"
#include "MaterialEditingLibrary.h"
#include "Materials/Material.h"
#include "Materials/MaterialExpressionCameraPositionWS.h"
#include "Materials/MaterialExpressionConstant.h"
#include "Materials/MaterialExpressionCustom.h"
#include "Materials/MaterialExpressionScalarParameter.h"
#include "Materials/MaterialExpressionSceneTexture.h"
#include "Materials/MaterialExpressionSkyAtmosphereViewLuminance.h"
#include "Materials/MaterialExpressionTextureCoordinate.h"
#include "Materials/MaterialExpressionTextureObject.h"
#include "Materials/MaterialExpressionVectorParameter.h"
#include "Materials/MaterialExpressionVertexNormalWS.h"
#include "Materials/MaterialExpressionWorldPosition.h"
#include "MeshDescription.h"
#include "Misc/FileHelper.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "PhysicsEngine/BodySetup.h"
#include "StaticMeshAttributes.h"
#include "Titanic.h"
#include "TwinData.h"
#include "TwinGlb.h"
#include "UObject/Package.h"

namespace
{
const TCHAR* NightVersion = TEXT("// TwinNight 13");       // 셰이더를 고치면 번호를 올린다. 번호가 같은 재질은 다시 만들지 않는다

// 별과 하늘. 메시 하나에 둥근 하늘과 별(작은 사각형)이 함께 있다. 색은 UV1 과 UV2 에, 별 안의 자리(-1~1)는 UV0 에 들어 있다.
// 하늘빛은 엔진의 대기에서 읽으므로 별이 없는 곳은 원래 하늘과 같다.
const TCHAR* StarsCode = TEXT(R"HLSL(
float3 Dir = normalize(WP - Cam);
float Milk = round(UV.x * 0.25);                            // 별이 놓인 자리의 은하수 밝기. 가로 자리에 4 단위로 얹혀 있다
UV.x -= Milk * 4.0;
float3 Tint = float3(C0.x, C0.y, C1.x);
float Soft = exp(-4.0 * dot(UV, UV));
float Air = smoothstep(0.01, 0.30, Dir.z);                 // 지평선 가까이에서는 공기에 묻힌다
float Away = length(Dir - MoonDir.xyz);
float Ring = Halo * (0.030 * exp(-max(Away - MoonEdge, 0.0) / 0.045) + 0.010 * exp(-Away / 0.22));
float Wash = 1.0 - 0.8 * Halo * exp(-Away / 0.16);         // 달 가까이의 별은 달빛에 묻힌다
Mask = (MoonEdge > 0.0 && Away < MoonEdge * 0.97) || (SunEdge > 0.0 && length(Dir - SunDir.xyz) < SunEdge * 0.97) ? 0.0 : 1.0;    // 달과 해가 있는 자리는 비운다
#if PIXELSHADER
clip(Mask - 0.5);                                          // 하늘 단계에서는 마스크를 다시 보지 않아 달을 덮는다. 여기서 직접 뚫는다
#endif
// 해가 진 쪽 지평선에 남는 주황 띠
float Band = Dusk * exp(-max(Dir.z, 0.0) / 0.20) * pow(saturate(dot(normalize(Dir.xy + 1e-5), normalize(SunDir.xy + 1e-5)) * 0.5 + 0.5), 4.0);
return Sky * lerp(1.0, float3(3.2, 1.15, 0.40), Band) + (Tint * Soft + float3(0.86, 0.92, 1.0) * Milk * 0.0005) * (Air * Wash * Stars) + float3(0.70, 0.82, 1.0) * (Ring * Air);
)HLSL");

// 달. 색과 굴곡은 경위도로 펼친 그림에서 읽는다. 해가 비추는 쪽만 밝아서 날짜에 맞는 모양이 저절로 나온다.
// 밝기는 롬멜-젤리거 식이다: 보름달은 가장자리까지 고르게 밝고, 명암 경계에서만 크레이터가 도드라진다. 어두운 쪽은 하늘색 그대로라 낮달이 된다.
const TCHAR* MoonCode = TEXT(R"HLSL(
float3 Out = normalize(N);
float3 On = float3(dot(Out, AxisX.xyz), -dot(Out, AxisY.xyz), dot(Out, AxisZ.xyz));      // 달의 좌표: +X 앞면, +Y 동쪽, +Z 북쪽
float2 At = float2(atan2(On.y, On.x) / 6.2831853 + 0.5, 0.5 - asin(clamp(On.z, -1.0, 1.0)) / 3.14159265);
float3 Albedo = Texture2DSampleBias(Color, ColorSampler, At, -0.7).rgb;
float3 Bend = Texture2DSampleBias(Relief, ReliefSampler, At, -0.7).rgb * 2.0 - 1.0;
Bend = normalize(AxisX.xyz * Bend.x - AxisY.xyz * Bend.y + AxisZ.xyz * Bend.z);
float Lit = saturate(dot(Bend, SunDir.xyz)) * smoothstep(-0.06, 0.08, dot(Out, SunDir.xyz));
Lit = 2.0 * Lit / (Lit + saturate(dot(Out, AxisX.xyz)) + 0.02);
return Sky + float3(0.75, 0.85, 1.0) * (0.026 * Halo * (1.0 - saturate(Lit * 1.5))) + Albedo * Tint.rgb * ((Lit + 0.003) * Glow);
)HLSL");

// 해. 가장자리로 갈수록 조금 어둡다
const TCHAR* SunCode = TEXT(R"HLSL(
float Edge = saturate(dot(normalize(N), -SunDir.xyz));
return Sky + Tint.rgb * (Glow * (0.4 + 0.6 * sqrt(Edge)));
)HLSL");

// 바닥 빛. 위에서 본 빛 지도를 읽어 표면의 색, 방향, 높이에 맞춰 더한다. 차 지붕과 옆면도 등이 있는 쪽이 밝다.
//   지도: R G = 빛이 오는 쪽, B = 밝기의 제곱근, A = 빛이 닿는 높이의 끝
const TCHAR* GroundCode = TEXT(R"HLSL(
float D0 = Depth.r;
if (D0 > 1.5e6)
{
	return Scene.rgb;                                       // 하늘과 15 km 너머
}
float3 N0 = normalize(Facing.rgb + float3(0, 0, 1e-4));
float3 P = Pos * 0.01;                                     // m
float2 Q = float2(P.x, -P.y);                              // 공장 좌표
Q += float2(N0.x, -N0.y) * 1.6 * saturate(2.0 * (1.0 - abs(N0.z)));      // 벽은 바깥 바닥의 빛을 받는다. 건물 안쪽 벽은 안을 읽어 어둡다
float2 UVm = (Q - Area.xy) / Area.zw;
UVm.y = 1.0 - UVm.y;
if (any(UVm < 0.0) || any(UVm > 1.0))
{
	return Scene.rgb;
}
float4 M = Map.SampleLevel(MapSampler, UVm, 0);
float Top = lerp(Range.y, Range.z, M.a);
float White = saturate((Top - P.z - 9.0) / 8.0);           // 1 = 높은 조명탑, 0 = 가로등
// 노출이 밝은 야적장에 맞춰져 있어 가로등만 있는 길은 실제보다 밝게 한다. Road: x 배율, y 등 아래의 또렷함, z 끝 밝기
float Low = Range.x * pow(M.b, Road.y) * Road.x, Cap = lerp(110.0, Road.z, saturate(N0.z));
Low /= sqrt(1.0 + Low * Low / (Cap * Cap));                // 등 바로 아래와 투광등 앞의 벽이 하얗게 타지 않게 누른다
float E = lerp(Low, Range.x * pow(M.b, 1.24), White) * saturate(M.b * 10.0);
E *= saturate((Top - P.z) * 0.4);                          // 지붕과 갑판처럼 높은 곳에는 닿지 않는다
if (E < 0.02)
{
	return Scene.rgb;
}
float2 H = M.rg * 2.0 - 1.0;
float3 L = float3(H.x, -H.y, 0.0);
L.z = sqrt(max(1.0 - dot(L.xy, L.xy), 0.09));
L = normalize(L);
// 여러 등에서 오는 빛이라 그늘진 쪽도 조금은 밝다
float Side = saturate(dot(N0, L)) * 0.85 + 0.15 * saturate(N0.z * 0.5 + 0.5);
float Shade = 1.0;
if (Shadow > 0.0 && D0 < 15000.0)
{
	// 등 쪽으로 2.4 m 까지 화면의 깊이를 더듬어 차 밑과 바퀴 옆의 그늘을 만든다
	float Hash = frac(52.9829189 * frac(dot(floor(Parameters.SvPosition.xy), float2(0.06711056, 0.00583715))));
	float Hit = 0.0;
	for (int I = 0; I < 7; ++I)
	{
		float T = (I + 0.35 + 0.6 * Hash) / 7.0;
		float3 Ray = (Pos - Cam) + N0 * 4.0 + L * (240.0 * T * T);
		float4 Clip = mul(float4(Ray, 1.0), ResolvedView.TranslatedWorldToClip);
		float2 At = Clip.xy / Clip.w * float2(0.5, -0.5) + 0.5;
		if (all(At > 0.0) && all(At < 1.0))
		{
			float Seen = SceneTextureLookup(ViewportUVToSceneTextureUV(At, PPI_SceneDepth), PPI_SceneDepth, false).r;
			float Gap = Clip.w - Seen;
			Hit = max(Hit, step(3.0 + 0.002 * D0, Gap) * step(Gap, 180.0) * (1.0 - T * 0.5));
		}
	}
	Shade = 1.0 - Shadow * Hit * saturate(2.0 - D0 / 7500.0);
}
float3 Light = lerp(float3(1.0, 0.76, 0.48), float3(0.92, 0.97, 1.0), White);     // 높은 조명탑은 흰빛, 가로등은 누런빛
float Energy = E * Power / max(L.z, 0.35) * Shade;
float3 Eye = normalize(Cam - Pos);
float3 Mid = normalize(Eye + L);
float A = max(Rough.r * Rough.r, 0.03);
float NoH = saturate(dot(N0, Mid));
float Ggx = A * A / (3.14159 * pow(NoH * NoH * (A * A - 1.0) + 1.0, 2.0));
float Gloss = min(Ggx * 0.012, 0.35) * saturate(dot(N0, L));       // 차 지붕의 번들거림
float3 Paint = pow(max(Base.rgb, 1e-4), lerp(0.75, 1.0, White));       // 가로등만 있는 길에서는 검은 아스팔트도 빛이 닿은 것이 보이게 한다
return Scene.rgb + Light * Energy * (Paint * (Side / 3.14159) + Gloss);
)HLSL");

// 등 둘레에 번지는 빛. 정점은 한 점에 모여 있고 셰이더가 카메라를 보는 사각형으로 편다.
const TCHAR* GlowPlaceCode = TEXT(R"HLSL(
float2 C = UV * 2.0 - 1.0;
float3 To = Cam - WP;
float Far = max(length(To), 1.0);
float Wide = max(Size, Far * 0.0014);                      // 아주 멀어도 한두 화소는 남는다
return (ResolvedView.ViewRight * C.x + ResolvedView.ViewUp * C.y) * Wide + To / Far * min(80.0, Far * 0.3);
)HLSL");
const TCHAR* GlowCode = TEXT(R"HLSL(
float2 C = UV * 2.0 - 1.0;
float3 To = Cam - WP;
float Far = max(length(To), 1.0);
float R = saturate(1.0 - length(C));
float Ahead = saturate(dot(normalize(N), To / Far) * 0.9 + 0.35);      // 뒤에서 보면 어둡다
float Small = saturate(Size / (Far * 0.0014));
return Tint.rgb * (Glow * (R * R * R * 0.7 + 0.8 * pow(R, 12.0)) * Ahead * lerp(0.5, 1.0, Small));
)HLSL");

struct FSource
{
	const TCHAR* Name;
	UMaterialExpression* Node;
};

template <typename T>
T* Node(UMaterial* Mat)
{
	return CastChecked<T>(UMaterialEditingLibrary::CreateMaterialExpression(Mat, T::StaticClass(), -600, Mat->GetExpressions().Num() * 120));
}

UMaterialExpression* Scalar(UMaterial* Mat, const TCHAR* Name, float Default)
{
	UMaterialExpressionScalarParameter* Out = Node<UMaterialExpressionScalarParameter>(Mat);
	Out->ParameterName = Name;
	Out->DefaultValue = Default;
	return Out;
}

UMaterialExpression* Vector(UMaterial* Mat, const TCHAR* Name, const FLinearColor& Default)
{
	UMaterialExpressionVectorParameter* Out = Node<UMaterialExpressionVectorParameter>(Mat);
	Out->ParameterName = Name;
	Out->DefaultValue = Default;
	return Out;
}

UMaterialExpression* Coord(UMaterial* Mat, int32 Index)
{
	UMaterialExpressionTextureCoordinate* Out = Node<UMaterialExpressionTextureCoordinate>(Mat);
	Out->CoordinateIndex = Index;
	return Out;
}

UMaterialExpression* Screen(UMaterial* Mat, ESceneTextureId Id)
{
	UMaterialExpressionSceneTexture* Out = Node<UMaterialExpressionSceneTexture>(Mat);
	Out->SceneTextureId = Id;
	return Out;
}

UMaterialExpressionCustom* Custom(UMaterial* Mat, const TCHAR* Code, std::initializer_list<FSource> Sources)
{
	UMaterialExpressionCustom* Out = Node<UMaterialExpressionCustom>(Mat);
	Out->Description = TEXT("TwinNight");
	Out->Code = FString(NightVersion) + Code;
	Out->OutputType = CMOT_Float3;
	Out->Inputs.Reset();
	for (const FSource& Source : Sources)
	{
		FCustomInput& Input = Out->Inputs.AddDefaulted_GetRef();
		Input.InputName = Source.Name;
		Input.Input.Connect(Source.Node->IsA<UMaterialExpressionVectorParameter>() ? 5 : 0, Source.Node);      // 벡터 값은 다섯째 핀이 RGBA 다
	}
	return Out;
}

// 새로 만들거나 예전 그래프를 비운 재질. 이미 지금 판이면 nullptr
UMaterial* Begin(const TCHAR* Name)
{
	const FString PackageName = FString(TEXT("/Game/Materials/")) + Name;
	if (FPackageName::DoesPackageExist(PackageName))
	{
		if (UMaterial* Mat = LoadObject<UMaterial>(nullptr, *(PackageName + TEXT(".") + Name)))
		{
			for (const UMaterialExpression* Expression : Mat->GetExpressions())
			{
				const UMaterialExpressionCustom* Found = Cast<UMaterialExpressionCustom>(Expression);
				if (Found && Found->Code.StartsWith(NightVersion))
				{
					return nullptr;
				}
			}
			UMaterialEditingLibrary::DeleteAllMaterialExpressions(Mat);
			return Mat;
		}
	}
	UMaterialFactoryNew* Factory = NewObject<UMaterialFactoryNew>();
	UMaterial* Mat = CastChecked<UMaterial>(Factory->FactoryCreateNew(
		UMaterial::StaticClass(), CreatePackage(*PackageName), Name, RF_Public | RF_Standalone, nullptr, GWarn));
	FAssetRegistryModule::AssetCreated(Mat);
	return Mat;
}
}

bool FTwinBuilder::BuildNight()
{
	const FString SourceDir = FPaths::Combine(FPaths::ProjectDir(), TEXT("SourceArt"), TEXT("Night"));
	const auto Keep = [this](UObject* Asset)
	{
		Asset->MarkPackageDirty();
		Touched.AddUnique(Asset->GetPackage());
	};
	int32 Failed = 0;

	// 그림을 새로 들여온다. 다시 만들었을 수 있어서 늘 덮어쓴다
	const auto Import = [&](const TCHAR* File, const TCHAR* Name, bool bColor, bool bMips) -> UTexture2D*
	{
		const FString Path = FString(TEXT("/Game/Materials/")) + Name, Source = FPaths::Combine(SourceDir, File);
		if (UTexture2D* Old = LoadObject<UTexture2D>(nullptr, *(Path + TEXT(".") + Name), nullptr, LOAD_NoWarn | LOAD_Quiet))
		{
			Old->GetPackage()->FullyLoad();                // 파일에 걸린 채로 덮어쓰면 저장에 실패한다
		}
		UTextureFactory* Factory = NewObject<UTextureFactory>();
		Factory->AddToRoot();
		Factory->SuppressImportOverwriteDialog();
		bool bCancelled = false;
		UTexture2D* Image = Cast<UTexture2D>(Factory->ImportObject(UTexture2D::StaticClass(), CreatePackage(*Path), Name, RF_Public | RF_Standalone, Source, nullptr, bCancelled));
		Factory->RemoveFromRoot();
		if (!Image)
		{
			UE_LOG(LogTitanic, Error, TEXT("그림을 들여오지 못했습니다: %s"), *Source);
			return nullptr;
		}
		Image->SRGB = bColor;
		Image->CompressionSettings = TC_BC7;
		Image->MipGenSettings = bMips ? TMGS_FromTextureGroup : TMGS_NoMipmaps;
		Image->NeverStream = true;
		Image->VirtualTextureStreaming = false;
		Image->AddressX = bMips ? TA_Wrap : TA_Clamp;      // 달은 경도로 한 바퀴 돈다
		Image->AddressY = TA_Clamp;
		Image->PostEditChange();
		FAssetRegistryModule::AssetCreated(Image);
		Keep(Image);
		return Image;
	};
	UTexture2D* Map = Import(TEXT("LightMap.png"), TEXT("T_TwinLightMap"), false, false);
	UTexture2D* MoonColor = Import(TEXT("MoonColor.png"), TEXT("T_TwinMoonColor"), true, true);
	UTexture2D* MoonRelief = Import(TEXT("MoonNormal.png"), TEXT("T_TwinMoonNormal"), false, true);
	if (!Map || !MoonColor || !MoonRelief)
	{
		return false;
	}

	const auto Finish = [&Keep](UMaterial* Mat, UMaterialExpression* Look)
	{
		if (Look)
		{
			UMaterialEditingLibrary::ConnectMaterialProperty(Look, FString(), MP_EmissiveColor);
		}
		UMaterialEditingLibrary::RecompileMaterial(Mat);
		Keep(Mat);
	};
	if (UMaterial* Mat = Begin(TEXT("M_TwinStars")))
	{
		Mat->SetShadingModel(MSM_Unlit);
		Mat->bIsSky = true;
		Mat->BlendMode = BLEND_Masked;
		Mat->TwoSided = true;
		UMaterialExpressionCustom* Look = Custom(Mat, StarsCode, {
			{TEXT("WP"), Node<UMaterialExpressionWorldPosition>(Mat)}, {TEXT("Cam"), Node<UMaterialExpressionCameraPositionWS>(Mat)},
			{TEXT("UV"), Coord(Mat, 0)}, {TEXT("C0"), Coord(Mat, 1)}, {TEXT("C1"), Coord(Mat, 2)},
			{TEXT("Sky"), Node<UMaterialExpressionSkyAtmosphereViewLuminance>(Mat)},
			{TEXT("MoonDir"), Vector(Mat, TEXT("MoonDir"), FLinearColor(0.0f, 0.0f, 1.0f))}, {TEXT("MoonEdge"), Scalar(Mat, TEXT("MoonEdge"), 0.0f)},
			{TEXT("SunDir"), Vector(Mat, TEXT("SunDir"), FLinearColor(1.0f, 0.0f, 0.0f))}, {TEXT("SunEdge"), Scalar(Mat, TEXT("SunEdge"), 0.0f)}, {TEXT("Dusk"), Scalar(Mat, TEXT("Dusk"), 0.0f)},
			{TEXT("Halo"), Scalar(Mat, TEXT("Halo"), 0.0f)}, {TEXT("Stars"), Scalar(Mat, TEXT("Stars"), 1.0f)}});
		FCustomOutput& Mask = Look->AdditionalOutputs.AddDefaulted_GetRef();
		Mask.OutputName = TEXT("Mask");
		Mask.OutputType = CMOT_Float1;
		Look->RebuildOutputs();
		UMaterialEditingLibrary::ConnectMaterialProperty(Look, TEXT("Mask"), MP_OpacityMask);
		Finish(Mat, Look);
	}
	if (UMaterial* Mat = Begin(TEXT("M_TwinMoon")))
	{
		Mat->SetShadingModel(MSM_Unlit);
		Mat->bIsSky = true;
		const auto Picture = [Mat](UTexture2D* Image, EMaterialSamplerType Type)
		{
			UMaterialExpressionTextureObject* Out = Node<UMaterialExpressionTextureObject>(Mat);
			Out->Texture = Image;
			Out->SamplerType = Type;
			return Out;
		};
		Finish(Mat, Custom(Mat, MoonCode, {
			{TEXT("N"), Node<UMaterialExpressionVertexNormalWS>(Mat)},
			{TEXT("Color"), Picture(MoonColor, SAMPLERTYPE_Color)}, {TEXT("Relief"), Picture(MoonRelief, SAMPLERTYPE_LinearColor)},
			{TEXT("Sky"), Node<UMaterialExpressionSkyAtmosphereViewLuminance>(Mat)},
			{TEXT("AxisX"), Vector(Mat, TEXT("AxisX"), FLinearColor(1.0f, 0.0f, 0.0f))}, {TEXT("AxisY"), Vector(Mat, TEXT("AxisY"), FLinearColor(0.0f, 1.0f, 0.0f))},
			{TEXT("AxisZ"), Vector(Mat, TEXT("AxisZ"), FLinearColor(0.0f, 0.0f, 1.0f))}, {TEXT("SunDir"), Vector(Mat, TEXT("SunDir"), FLinearColor(1.0f, 0.0f, 0.0f))},
			{TEXT("Halo"), Scalar(Mat, TEXT("Halo"), 0.0f)}, {TEXT("Tint"), Vector(Mat, TEXT("Tint"), FLinearColor::White)}, {TEXT("Glow"), Scalar(Mat, TEXT("Glow"), 0.5f)}}));
	}
	if (UMaterial* Mat = Begin(TEXT("M_TwinSun")))
	{
		Mat->SetShadingModel(MSM_Unlit);
		Mat->bIsSky = true;
		Finish(Mat, Custom(Mat, SunCode, {
			{TEXT("N"), Node<UMaterialExpressionVertexNormalWS>(Mat)}, {TEXT("Sky"), Node<UMaterialExpressionSkyAtmosphereViewLuminance>(Mat)},
			{TEXT("SunDir"), Vector(Mat, TEXT("SunDir"), FLinearColor(1.0f, 0.0f, 0.0f))},
			{TEXT("Tint"), Vector(Mat, TEXT("Tint"), FLinearColor::White)}, {TEXT("Glow"), Scalar(Mat, TEXT("Glow"), 400.0f)}}));
	}
	if (UMaterial* Mat = Begin(TEXT("M_TwinLamp")))
	{
		// 등 렌즈. 꺼져 있을 때는 뿌연 유리판이다
		UMaterialExpressionCustom* Look = Custom(Mat, TEXT("\nreturn Tint.rgb * On;"),
			{{TEXT("Tint"), Vector(Mat, TEXT("Tint"), FLinearColor::White)}, {TEXT("On"), Scalar(Mat, TEXT("On"), 0.0f)}});
		const auto Constant = [Mat](float Value)
		{
			UMaterialExpressionConstant* Out = Node<UMaterialExpressionConstant>(Mat);
			Out->R = Value;
			return Out;
		};
		UMaterialEditingLibrary::ConnectMaterialProperty(Constant(0.55f), FString(), MP_BaseColor);
		UMaterialEditingLibrary::ConnectMaterialProperty(Constant(0.25f), FString(), MP_Roughness);
		Mat->CheckMaterialUsage(MATUSAGE_InstancedStaticMeshes);
		Finish(Mat, Look);
	}
	if (UMaterial* Mat = Begin(TEXT("M_TwinGlow")))
	{
		Mat->SetShadingModel(MSM_Unlit);
		Mat->BlendMode = BLEND_Additive;
		Mat->TwoSided = true;
		Mat->TranslucencyPass = MTP_BeforeDOF;                // 디지털 화면이 덮을 수 있게 그 앞에서 그린다
		Mat->bUseTranslucencyVertexFog = false;
		UMaterialExpression* Pos = Node<UMaterialExpressionWorldPosition>(Mat);
		UMaterialExpression* Cam = Node<UMaterialExpressionCameraPositionWS>(Mat);
		UMaterialExpression* Size = Scalar(Mat, TEXT("Size"), 100.0f);
		UMaterialExpression* Uv = Coord(Mat, 0);
		UMaterialEditingLibrary::ConnectMaterialProperty(
			Custom(Mat, GlowPlaceCode, {{TEXT("UV"), Uv}, {TEXT("WP"), Pos}, {TEXT("Cam"), Cam}, {TEXT("Size"), Size}}), FString(), MP_WorldPositionOffset);
		Mat->CheckMaterialUsage(MATUSAGE_InstancedStaticMeshes);
		Finish(Mat, Custom(Mat, GlowCode, {
			{TEXT("UV"), Uv}, {TEXT("WP"), Pos}, {TEXT("Cam"), Cam}, {TEXT("N"), Node<UMaterialExpressionVertexNormalWS>(Mat)}, {TEXT("Size"), Size},
			{TEXT("Tint"), Vector(Mat, TEXT("Tint"), FLinearColor::White)}, {TEXT("Glow"), Scalar(Mat, TEXT("Glow"), 0.0f)}}));
	}
	if (UMaterial* Mat = Begin(TEXT("M_TwinNight")))
	{
		Mat->MaterialDomain = MD_PostProcess;
		Mat->BlendableLocation = BL_SceneColorBeforeDOF;
		Mat->BlendablePriority = -10;                         // 디지털 화면(0)보다 먼저
		UMaterialExpressionTextureObject* Texture = Node<UMaterialExpressionTextureObject>(Mat);
		Texture->Texture = Map;
		Texture->SamplerType = SAMPLERTYPE_LinearColor;
		Finish(Mat, Custom(Mat, GroundCode, {
			{TEXT("Scene"), Screen(Mat, PPI_PostProcessInput0)}, {TEXT("Depth"), Screen(Mat, PPI_SceneDepth)},
			{TEXT("Facing"), Screen(Mat, PPI_WorldNormal)}, {TEXT("Base"), Screen(Mat, PPI_BaseColor)}, {TEXT("Rough"), Screen(Mat, PPI_Roughness)},
			{TEXT("Pos"), Node<UMaterialExpressionWorldPosition>(Mat)}, {TEXT("Cam"), Node<UMaterialExpressionCameraPositionWS>(Mat)},
			{TEXT("Map"), Texture}, {TEXT("Area"), Vector(Mat, TEXT("MapArea"), FLinearColor(0.0f, 0.0f, 1.0f, 1.0f))},
			{TEXT("Range"), Vector(Mat, TEXT("MapRange"), FLinearColor(0.0f, 0.0f, 1.0f))},
			{TEXT("Road"), Vector(Mat, TEXT("Road"), FLinearColor(14.0f, 2.5f, 260.0f))},
			{TEXT("Power"), Scalar(Mat, TEXT("Power"), 0.0f)}, {TEXT("Shadow"), Scalar(Mat, TEXT("Shadow"), 0.0f)}}));
	}

	// 충돌체는 GLB 옆의 hulls.json 에서 읽는다 (공장 좌표 m)
	std::string Text, JsonError;
	FString Raw;
	Twin::JValue Hulls;
	if (FFileHelper::LoadFileToString(Raw, *FPaths::Combine(SourceDir, TEXT("hulls.json"))))
	{
		Text = TCHAR_TO_UTF8(*Raw);
		Twin::ParseJson(Text, Hulls, JsonError);
	}
	const auto Skin = [](const TCHAR* Name)
	{
		return LoadObject<UMaterialInterface>(nullptr, *FString::Printf(TEXT("/Game/Materials/%s.%s"), Name, Name));
	};
	TArray<FString> Files;
	IFileManager::Get().FindFiles(Files, *FPaths::Combine(SourceDir, TEXT("*.glb")), true, false);
	Files.Sort();
	for (const FString& File : Files)
	{
		const FString MeshName = FPaths::GetBaseFilename(File);
		FTwinGlb Glb;
		FString Error;
		if (!LoadTwinGlb(FPaths::Combine(SourceDir, File), Glb, Error))
		{
			UE_LOG(LogTitanic, Error, TEXT("%s: %s"), *File, *Error);
			++Failed;
			continue;
		}
		const TCHAR* Look = MeshName.EndsWith(TEXT("__stars")) ? TEXT("M_TwinStars") : MeshName.EndsWith(TEXT("__moon")) ? TEXT("M_TwinMoon")
			: MeshName.EndsWith(TEXT("_lens")) ? TEXT("M_TwinLamp") : MeshName.EndsWith(TEXT("_glow")) ? TEXT("M_TwinGlow") : nullptr;
		if (Look)
		{
			ImportLook(MeshName, Glb, Skin(Look));
			continue;
		}
		// 기둥은 다른 모델과 같은 도장 재질을 쓴다
		Twin::FPartDef Part;
		const Twin::JValue& Rows = Hulls[TCHAR_TO_UTF8(*MeshName)];
		for (size_t I = 0; I < Rows.Size(); ++I)
		{
			Twin::FHull Hull;
			for (size_t K = 0; K < Rows[I].Size(); ++K)
			{
				Twin::FVec3 P;
				P.X = Rows[I][K][static_cast<size_t>(0)].AsNum();
				P.Y = Rows[I][K][static_cast<size_t>(1)].AsNum();
				P.Z = Rows[I][K][static_cast<size_t>(2)].AsNum();
				Hull.Points.push_back(P);
			}
			Part.Hulls.push_back(Hull);
		}
		if (Part.Hulls.empty())
		{
			UE_LOG(LogTitanic, Error, TEXT("%s: hulls.json 에 충돌체가 없습니다"), *MeshName);
			++Failed;
		}
		ImportMesh(MeshName, Glb, &Part);
	}
	const bool bSaved = UEditorLoadingAndSavingUtils::SavePackages(Touched, false);
	UE_LOG(LogTitanic, Display, TEXT("밤 에셋: 메시 %d개, 실패 %d개, 저장 %s"), Files.Num() - Failed, Failed, bSaved ? TEXT("성공") : TEXT("실패"));
	return Files.Num() > 0 && Failed == 0 && bSaved;
}

// 보이기만 하는 메시. 재질 하나, 충돌체 없음. 정점 색은 UV1 = (R, G), UV2 = (B, 0) 에 싣는다
UStaticMesh* FTwinBuilder::ImportLook(const FString& MeshName, const FTwinGlb& Glb, UMaterialInterface* Look)
{
	const FString AssetName = TEXT("SM_") + MeshName, PackageName = TwinData::MeshPackage(MeshName);
	UStaticMesh* Mesh = FPackageName::DoesPackageExist(PackageName) ? LoadObject<UStaticMesh>(nullptr, *TwinData::MeshObjectPath(MeshName)) : nullptr;
	const bool bNew = Mesh == nullptr;
	if (bNew)
	{
		Mesh = NewObject<UStaticMesh>(CreatePackage(*PackageName), *AssetName, RF_Public | RF_Standalone);
		Mesh->InitResources();
		Mesh->SetLightingGuid(FGuid::NewGuid());
	}
	FMeshDescription Desc;
	FStaticMeshAttributes Attributes(Desc);
	Attributes.Register();
	TVertexAttributesRef<FVector3f> Positions = Attributes.GetVertexPositions();
	TVertexInstanceAttributesRef<FVector3f> Normals = Attributes.GetVertexInstanceNormals();
	TVertexInstanceAttributesRef<FVector2f> UVs = Attributes.GetVertexInstanceUVs();
	UVs.SetNumChannels(3);
	const FName SlotName(TEXT("look"));
	const FPolygonGroupID Group = Desc.CreatePolygonGroup();
	Attributes.GetPolygonGroupMaterialSlotNames()[Group] = SlotName;
	for (const FTwinGlbPrimitive& Prim : Glb.Primitives)
	{
		TArray<FVertexInstanceID> Corners;
		const bool bTint = Prim.Tints.Num() == Prim.Positions.Num();
		for (int32 I = 0; I < Prim.Positions.Num(); ++I)
		{
			const FVertexID Vertex = Desc.CreateVertex();
			Positions[Vertex] = Prim.Positions[I];
			const FVertexInstanceID Corner = Desc.CreateVertexInstance(Vertex);
			const FVector3f Tint = bTint ? Prim.Tints[I] : FVector3f::OneVector;
			Normals[Corner] = Prim.Normals[I];
			UVs.Set(Corner, 0, Prim.UVs[I]);
			UVs.Set(Corner, 1, FVector2f(Tint.X, Tint.Y));
			UVs.Set(Corner, 2, FVector2f(Tint.Z, 0.0f));
			Corners.Add(Corner);
		}
		for (int32 I = 0; I + 2 < Prim.Indices.Num(); I += 3)
		{
			const FVertexInstanceID Triangle[3] = {Corners[Prim.Indices[I]], Corners[Prim.Indices[I + 1]], Corners[Prim.Indices[I + 2]]};
			if (Triangle[0] != Triangle[1] && Triangle[1] != Triangle[2] && Triangle[0] != Triangle[2])
			{
				Desc.CreateTriangle(Group, MakeArrayView(Triangle, 3));
			}
		}
	}
	Mesh->SetNumSourceModels(1);
	FMeshBuildSettings& Settings = Mesh->GetSourceModel(0).BuildSettings;
	Settings.bRecomputeNormals = false;
	Settings.bRecomputeTangents = true;
	Settings.bUseMikkTSpace = false;
	Settings.bRemoveDegenerates = false;                   // 번지는 빛의 사각형은 거의 한 점이다
	Settings.bGenerateLightmapUVs = false;
	Settings.bUseFullPrecisionUVs = true;
	Settings.DistanceFieldResolutionScale = 0.0f;
	Mesh->CreateMeshDescription(0, MoveTemp(Desc));
	Mesh->CommitMeshDescription(0, UStaticMesh::FCommitMeshDescriptionParams());
	Mesh->SetStaticMaterials({FStaticMaterial(Look, SlotName, SlotName)});
	Mesh->SetImportVersion(EImportStaticMeshVersion::LastVersion);
	Mesh->CreateBodySetup();
	Mesh->GetBodySetup()->RemoveSimpleCollision();
	Mesh->GetBodySetup()->CollisionTraceFlag = CTF_UseSimpleAsComplex;
	Mesh->bSupportRayTracing = false;
	Mesh->PostEditChange();
	if (bNew)
	{
		FAssetRegistryModule::AssetCreated(Mesh);
	}
	Mesh->MarkPackageDirty();
	Touched.AddUnique(Mesh->GetPackage());
	return Mesh;
}
