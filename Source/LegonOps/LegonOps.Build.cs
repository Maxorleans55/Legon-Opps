using UnrealBuildTool;

public class LegonOps : ModuleRules
{
	public LegonOps(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		PublicDependencyModuleNames.AddRange(new string[] {
			"Core", "CoreUObject", "Engine", "InputCore", "ProceduralMeshComponent", "Json", "AssetRegistry",
			"Slate", "SlateCore", "RenderCore"
		});
	}
}
