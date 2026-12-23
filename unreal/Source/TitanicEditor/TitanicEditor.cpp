#include "HAL/IConsoleManager.h"
#include "Modules/ModuleManager.h"
#include "TwinBuilder.h"

IMPLEMENT_MODULE(FDefaultModuleImpl, TitanicEditor);

namespace
{
// Titanic.Build         메시 임포트와 레벨 생성을 모두 한다
// Titanic.Build meshes  SourceArt/Models 의 GLB 만 다시 임포트한다
// Titanic.Build level   Content/Data/layout.json 대로 레벨만 다시 만든다
// Titanic.Build night   별, 달, 등, 바닥 빛만 다시 만든다 (SourceArt/Night)
FAutoConsoleCommand GCmdBuild(
	TEXT("Titanic.Build"), TEXT("GLB 모델을 임포트하고 공장 레벨을 만든다. 인자: meshes | level | night"),
	FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& Args)
	{
		const bool bAll = Args.Num() == 0;
		FTwinBuilder Builder;
		if (Args.Contains(TEXT("night")))
		{
			Builder.BuildNight();
			return;
		}
		Builder.Run(bAll || Args.Contains(TEXT("meshes")), bAll || Args.Contains(TEXT("level")));
	}));
}
