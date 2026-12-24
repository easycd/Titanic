#include "TitanicBuildCommandlet.h"

#include "Misc/Parse.h"
#include "TwinBuilder.h"

int32 UTitanicBuildCommandlet::Main(const FString& Params)
{
	if (FParse::Param(*Params, TEXT("night")))
	{
		return FTwinBuilder().BuildNight() ? 0 : 1;
	}
	const bool bMeshes = FParse::Param(*Params, TEXT("meshes"));
	const bool bLevel = FParse::Param(*Params, TEXT("level"));
	const bool bAll = !bMeshes && !bLevel;
	FString Only;
	FParse::Value(*Params, TEXT("only="), Only, false);
	FTwinBuilder Builder;
	return Builder.Run(bAll || bMeshes, bAll || bLevel, Only) ? 0 : 1;
}
