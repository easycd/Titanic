using System.IO;
using UnrealBuildTool;

public class Titanic : ModuleRules
{
	public Titanic(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(new string[] { "Core", "CoreUObject", "Engine", "InputCore", "Slate", "SlateCore" });
		PrivateDependencyModuleNames.AddRange(new string[] { "ProceduralMeshComponent", "RenderCore", "RHI", "HTTP", "Json" });

		// Core 폴더는 엔진 없이도 컴파일되는 계산 코드다 (Tools/check/core_test 가 따로 빌드해 검증한다)
		PublicIncludePaths.Add(ModuleDirectory);
		PublicIncludePaths.Add(Path.Combine(ModuleDirectory, "Core"));
		PublicDefinitions.Add("TWIN_API=TITANIC_API");
	}
}
