#include "TwinData.h"

#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

#include <string>

namespace TwinData
{
static bool ReadText(const FString& Path, std::string& Out, FString& OutError)
{
	TArray<uint8> Bytes;
	if (!FFileHelper::LoadFileToArray(Bytes, *Path))
	{
		OutError = FString::Printf(TEXT("파일을 읽지 못했습니다: %s"), *Path);
		return false;
	}
	Out.assign(reinterpret_cast<const char*>(Bytes.GetData()), static_cast<size_t>(Bytes.Num()));
	return true;
}

bool LoadText(const FString& Name, std::string& Out, FString& OutError)
{
	return ReadText(FPaths::Combine(FPaths::ProjectContentDir(), TEXT("Data"), Name), Out, OutError);
}

bool LoadScene(Twin::FScene& Scene, FString& OutError)
{
	const FString Dir = FPaths::Combine(FPaths::ProjectContentDir(), TEXT("Data"));
	std::string Layout, Assets, Error;
	if (!ReadText(FPaths::Combine(Dir, TEXT("layout.json")), Layout, OutError) ||
		!ReadText(FPaths::Combine(Dir, TEXT("assets.json")), Assets, OutError))
	{
		return false;
	}
	if (!Scene.Load(Layout, Assets, Error))
	{
		OutError = FString(UTF8_TO_TCHAR(Error.c_str()));
		return false;
	}
	return true;
}

FString MeshPackage(const FString& MeshName)
{
	return TEXT("/Game/Meshes/SM_") + MeshName;
}

FString MeshObjectPath(const FString& MeshName)
{
	return FString::Printf(TEXT("/Game/Meshes/SM_%s.SM_%s"), *MeshName, *MeshName);
}
}
