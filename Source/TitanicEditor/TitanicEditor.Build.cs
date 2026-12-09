using UnrealBuildTool;

public class TitanicEditor : ModuleRules
{
	public TitanicEditor(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		PrivateDependencyModuleNames.AddRange(new string[]
		{
			"Core", "CoreUObject", "Engine", "UnrealEd", "Titanic",
			"MeshDescription", "StaticMeshDescription", "MaterialEditor", "AssetRegistry", "PhysicsCore"
		});
	}
}
