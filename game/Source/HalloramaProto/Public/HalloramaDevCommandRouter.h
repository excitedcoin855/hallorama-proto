#pragma once

#include "CoreMinimal.h"

class UHalloramaWorldStateSubsystem;
class UHalloramaSaveSubsystem;
class UHalloramaFogControllerComponent;
class UHalloramaSkyWarpSubsystem;
class UHalloramaDeadlineSubsystem;
class UHalloramaCutsceneSubsystem;
class FHalloramaTraceLogger;

/**
 * Pure, Slate-independent command router shared by the F1 Dev State Bar,
 * console command fallback (`hallorama <cmd>`), and headless Automation Tests.
 *
 * Supported commands:
 *   AB=2, LA=1, SV=2
 *   fog <calm_mist|storm_amber|echo_corrupt|auto>
 *   district <D01..D12>
 *   warp <D01..D12>
 *   starttimer <deadline_id>
 *   advancetimer <deadline_id> <sec>
 *   difficulty <normal|relaxed|nofail>
 *   cutscene <on|off>
 *   rescue
 *   playcutscene <cutscene_id>
 *   advancecutscene <sec>
 *   stopcutscene
 *   quicksave
 *   quickload <0..4>
 *   anchor <anchor_id> [label]
 *   loadanchor <anchor_id>
 *   timer <deadline_id> <remaining_sec> [true|false]
 *   state
 */
class HALLORAMAPROTO_API FHalloramaDevCommandRouter
{
public:
	static bool Execute(
		const FString& CommandLine,
		UHalloramaWorldStateSubsystem* WorldState,
		UHalloramaSaveSubsystem* SaveSubsystem,
		UHalloramaFogControllerComponent* FogController,
		FString& OutMessage,
		TSharedPtr<FHalloramaTraceLogger> TraceLogger = nullptr,
		UHalloramaSkyWarpSubsystem* SkyWarp = nullptr,
		UHalloramaDeadlineSubsystem* Deadlines = nullptr,
		UHalloramaCutsceneSubsystem* Cutscenes = nullptr
	);
};
