#include "TitanicBuildCommandlet.h"

#include "Misc/Parse.h"
#include "TwinBuilder.h"

int32 UTitanicBuildCommandlet::Main(const FString& Params)
{
	const bool bMeshes = FParse::Param(*Params, TEXT("meshes"));
	const bool bLevel = FParse::Param(*Params, TEXT("level"));
	const bool bAll = !bMeshes && !bLevel;
	FTwinBuilder Builder;
	return Builder.Run(bAll || bMeshes, bAll || bLevel) ? 0 : 1;
}
