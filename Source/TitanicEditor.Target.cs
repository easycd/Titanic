using UnrealBuildTool;

public class TitanicEditorTarget : TargetRules
{
	public TitanicEditorTarget(TargetInfo Target) : base(Target)
	{
		Type = TargetType.Editor;
		DefaultBuildSettings = BuildSettingsVersion.Latest;
		IncludeOrderVersion = EngineIncludeOrderVersion.Latest;
		ExtraModuleNames.AddRange(new string[] { "Titanic", "TitanicEditor" });
	}
}
