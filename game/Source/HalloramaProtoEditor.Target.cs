using UnrealBuildTool;
using System.Collections.Generic;

public class HalloramaProtoEditorTarget : TargetRules
{
	public HalloramaProtoEditorTarget(TargetInfo Target) : base(Target)
	{
		Type = TargetType.Editor;
		DefaultBuildSettings = BuildSettingsVersion.V7;
		IncludeOrderVersion = EngineIncludeOrderVersion.Unreal5_8;
		ExtraModuleNames.Add("HalloramaProto");
	}
}
