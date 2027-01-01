using UnrealBuildTool;

public class HalloramaProtoEditor : ModuleRules
{
	public HalloramaProtoEditor(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(new string[]
		{
			"Core",
			"CoreUObject",
			"Engine",
			"UnrealEd",
			"HalloramaProto"
		});
	}
}
