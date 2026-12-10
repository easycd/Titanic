#include "TwinGlb.h"

#include "Misc/FileHelper.h"
#include "TwinJson.h"

#include <string>

namespace
{
const uint32 GlbMagic = 0x46546C67;                        // "glTF"
const uint32 GlbChunkJson = 0x4E4F534A;
const uint32 GlbChunkBin = 0x004E4942;
const int32 GlbFloat = 5126;
const int32 GlbUInt32 = 5125;

uint32 ReadU32(const TArray<uint8>& Bytes, int64 Offset)
{
	uint32 Value = 0;
	FMemory::Memcpy(&Value, Bytes.GetData() + Offset, sizeof(Value));
	return Value;
}

struct FGlbView
{
	const uint8* Data = nullptr;
	int32 Count = 0;
};

// 접근자가 가리키는 버퍼 구간. 형식이 다르거나 범위를 벗어나면 Data 가 nullptr 이다.
FGlbView Accessor(const Twin::JValue& Doc, const TArray<uint8>& Bytes, int64 BinStart, int64 BinSize,
	int32 Index, int32 ComponentType, const char* Type, int32 ElementSize)
{
	FGlbView View;
	const Twin::JValue& Acc = Doc["accessors"][static_cast<size_t>(Index)];
	const Twin::JValue& BufferView = Doc["bufferViews"][static_cast<size_t>(Acc["bufferView"].AsInt(-1))];
	if (!Acc.IsObject() || !BufferView.IsObject() || Acc["componentType"].AsInt() != ComponentType || Acc["type"].AsStr() != Type)
	{
		return View;
	}
	const int64 Offset = static_cast<int64>(BufferView["byteOffset"].AsNum()) + static_cast<int64>(Acc["byteOffset"].AsNum());
	const int32 Count = Acc["count"].AsInt();
	if (Offset < 0 || Count < 0 || Offset + static_cast<int64>(Count) * ElementSize > BinSize)
	{
		return View;
	}
	View.Data = Bytes.GetData() + BinStart + Offset;
	View.Count = Count;
	return View;
}
}

bool LoadTwinGlb(const FString& Path, FTwinGlb& Out, FString& OutError)
{
	TArray<uint8> Bytes;
	if (!FFileHelper::LoadFileToArray(Bytes, *Path))
	{
		OutError = TEXT("파일을 읽지 못했습니다");
		return false;
	}
	const int64 Size = Bytes.Num();
	if (Size < 28 || ReadU32(Bytes, 0) != GlbMagic || ReadU32(Bytes, 4) != 2)
	{
		OutError = TEXT("GLB 2.0 파일이 아닙니다");
		return false;
	}
	const int64 JsonSize = ReadU32(Bytes, 12);
	const int64 BinHeader = 20 + JsonSize;
	if (ReadU32(Bytes, 16) != GlbChunkJson || BinHeader + 8 > Size || ReadU32(Bytes, BinHeader + 4) != GlbChunkBin)
	{
		OutError = TEXT("GLB 청크 구성이 예상과 다릅니다");
		return false;
	}
	const int64 BinSize = ReadU32(Bytes, BinHeader);
	const int64 BinStart = BinHeader + 8;
	if (BinStart + BinSize > Size)
	{
		OutError = TEXT("GLB 버퍼가 잘렸습니다");
		return false;
	}

	Twin::JValue Doc;
	std::string JsonError;
	if (!Twin::ParseJson(std::string(reinterpret_cast<const char*>(Bytes.GetData()) + 20, static_cast<size_t>(JsonSize)), Doc, JsonError))
	{
		OutError = FString(UTF8_TO_TCHAR(JsonError.c_str()));
		return false;
	}

	Out = FTwinGlb();
	for (const Twin::JValue& JMat : Doc["materials"].Arr)
	{
		FTwinGlbMaterial Mat;
		Mat.Name = UTF8_TO_TCHAR(JMat["name"].AsStr().c_str());
		const Twin::JValue& Pbr = JMat["pbrMetallicRoughness"];
		const Twin::JValue& C = Pbr["baseColorFactor"];
		if (C.IsArray() && C.Size() == 4)
		{
			Mat.Color = FLinearColor(static_cast<float>(C[static_cast<size_t>(0)].AsNum()), static_cast<float>(C[static_cast<size_t>(1)].AsNum()),
				static_cast<float>(C[static_cast<size_t>(2)].AsNum()), static_cast<float>(C[static_cast<size_t>(3)].AsNum()));
		}
		Mat.Metallic = static_cast<float>(Pbr["metallicFactor"].AsNum(1.0));
		Mat.Roughness = static_cast<float>(Pbr["roughnessFactor"].AsNum(1.0));
		Mat.bTranslucent = JMat["alphaMode"].AsStr() == "BLEND";
		Mat.Detail = JMat["extras"]["detail"].AsInt(0);
		if (JMat.Has("emissiveFactor"))
		{
			Mat.Emissive = static_cast<float>(JMat["extensions"]["KHR_materials_emissive_strength"]["emissiveStrength"].AsNum(1.0));
		}
		Out.Materials.Add(Mat);
	}

	for (const Twin::JValue& JPrim : Doc["meshes"][static_cast<size_t>(0)]["primitives"].Arr)
	{
		const Twin::JValue& Attr = JPrim["attributes"];
		const FGlbView Pos = Accessor(Doc, Bytes, BinStart, BinSize, Attr["POSITION"].AsInt(-1), GlbFloat, "VEC3", 12);
		const FGlbView Nrm = Accessor(Doc, Bytes, BinStart, BinSize, Attr["NORMAL"].AsInt(-1), GlbFloat, "VEC3", 12);
		const FGlbView Tex = Accessor(Doc, Bytes, BinStart, BinSize, Attr["TEXCOORD_0"].AsInt(-1), GlbFloat, "VEC2", 8);
		const FGlbView Idx = Accessor(Doc, Bytes, BinStart, BinSize, JPrim["indices"].AsInt(-1), GlbUInt32, "SCALAR", 4);
		if (!Pos.Data || !Nrm.Data || !Tex.Data || !Idx.Data || Nrm.Count != Pos.Count || Tex.Count != Pos.Count || Idx.Count % 3 != 0)
		{
			OutError = TEXT("프리미티브 형식이 예상과 다릅니다");
			return false;
		}
		FTwinGlbPrimitive& Prim = Out.Primitives.AddDefaulted_GetRef();
		Prim.Material = JPrim["material"].AsInt();
		if (!Out.Materials.IsValidIndex(Prim.Material))
		{
			OutError = TEXT("재질 번호가 범위를 벗어났습니다");
			return false;
		}
		Prim.Positions.SetNumUninitialized(Pos.Count);
		Prim.Normals.SetNumUninitialized(Pos.Count);
		Prim.UVs.SetNumUninitialized(Pos.Count);
		if (Attr.Has("COLOR_0"))
		{
			const FGlbView Col = Accessor(Doc, Bytes, BinStart, BinSize, Attr["COLOR_0"].AsInt(-1), GlbFloat, "VEC3", 12);
			if (!Col.Data || Col.Count != Pos.Count)
			{
				OutError = TEXT("정점 색 형식이 예상과 다릅니다");
				return false;
			}
			Prim.Tints.SetNumUninitialized(Pos.Count);
			FMemory::Memcpy(Prim.Tints.GetData(), Col.Data, static_cast<SIZE_T>(Pos.Count) * 12);
		}
		for (int32 I = 0; I < Pos.Count; ++I)
		{
			// glTF (x, y, z) 는 공장 좌표 (x, -z, y) 이고, 언리얼은 다시 y 를 뒤집어 (x, z, y) 가 된다. m 를 cm 로.
			float P[3], N[3], T[2];
			FMemory::Memcpy(P, Pos.Data + I * 12, 12);
			FMemory::Memcpy(N, Nrm.Data + I * 12, 12);
			FMemory::Memcpy(T, Tex.Data + I * 8, 8);
			Prim.Positions[I] = FVector3f(P[0] * 100.0f, P[2] * 100.0f, P[1] * 100.0f);
			Prim.Normals[I] = FVector3f(N[0], N[2], N[1]);
			Prim.UVs[I] = FVector2f(T[0], T[1]);
		}
		// 좌표계가 뒤집히지만 언리얼은 앞면 감기 방향도 glTF 와 반대라서 인덱스 순서는 그대로 둔다
		Prim.Indices.SetNumUninitialized(Idx.Count);
		FMemory::Memcpy(Prim.Indices.GetData(), Idx.Data, static_cast<SIZE_T>(Idx.Count) * 4);
		for (int32 I = 0; I + 2 < Idx.Count; I += 3)
		{
			if (Prim.Indices[I] >= static_cast<uint32>(Pos.Count) || Prim.Indices[I + 1] >= static_cast<uint32>(Pos.Count) ||
				Prim.Indices[I + 2] >= static_cast<uint32>(Pos.Count))
			{
				OutError = TEXT("인덱스가 정점 범위를 벗어났습니다");
				return false;
			}
		}
	}
	if (Out.Primitives.Num() == 0)
	{
		OutError = TEXT("프리미티브가 없습니다");
		return false;
	}
	return true;
}
