#pragma once

#include "Commandlets/Commandlet.h"
#include "TitanicBuildCommandlet.generated.h"

// 에디터를 띄우지 않고 임포트와 레벨 생성을 돌린다.
//   UnrealEditor-Cmd.exe Titanic.uproject -run=TitanicBuild [-meshes] [-level]
UCLASS()
class UTitanicBuildCommandlet : public UCommandlet
{
	GENERATED_BODY()

public:
	virtual int32 Main(const FString& Params) override;
};
