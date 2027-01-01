#include "Misc/AutomationTest.h"
#include "HalloramaTypes.h"
#include "HalloramaTraceLogger.h"
#include "HalloramaWorldStateSubsystem.h"
#include "HalloramaSaveSubsystem.h"
#include "HalloramaFogControllerComponent.h"
#include "HalloramaEntityActor.h"
#include "HalloramaSkyWarpSubsystem.h"
#include "HalloramaDeadlineSubsystem.h"
#include "HalloramaDevCommandRouter.h"
#include "Engine/GameInstance.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	FString GetP3MissionsDir()
	{
		return FPaths::Combine(HalloramaRepoPaths::GetRepoRoot(), TEXT("data"), TEXT("missions"));
	}

	FString GetP3CiDir(const FString& SubName)
	{
		return FPaths::Combine(HalloramaRepoPaths::GetDefaultSaveDir(), TEXT("_ci_verify"), SubName);
	}

	void P3RecreateDir(const FString& Dir)
	{
		IFileManager::Get().DeleteDirectory(*Dir, false, true);
		IFileManager::Get().MakeDirectory(*Dir, true);
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FHalloramaPhase3CrossDistrictRippleTest,
	"Hallorama.Phase3.CrossDistrictRippleD01ToD12",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter
)
bool FHalloramaPhase3CrossDistrictRippleTest::RunTest(const FString& Parameters)
{
	UGameInstance* GI = NewObject<UGameInstance>(GetTransientPackage());
	UHalloramaWorldStateSubsystem* WS = NewObject<UHalloramaWorldStateSubsystem>(GI);
	FString Err;
	TestTrue(TEXT("Load world_vars.json"), WS->LoadDefinitionsFromFile(HalloramaRepoPaths::GetWorldVarsPath(), Err));

	UHalloramaFogControllerComponent* FC = NewObject<UHalloramaFogControllerComponent>(GetTransientPackage());
	TestTrue(TEXT("Init FogController D01"), FC->InitializeController(WS, TEXT("D01")));
	TestEqual(TEXT("D01 base fog calm_mist"), FC->GetEffectiveFogMood(), EHalloramaFogMood::CalmMist);

	UHalloramaSaveSubsystem* SS = NewObject<UHalloramaSaveSubsystem>(GI);
	SS->SetWorldStateOverride(WS);
	SS->SetFogController(FC);
	SS->SetCurrentDistrictId(TEXT("D01"));

	UHalloramaSkyWarpSubsystem* SW = NewObject<UHalloramaSkyWarpSubsystem>(GI);
	SW->SetDependenciesForTest(WS, SS, FC);

	// Flip AB=2 in D01 -> D01 fog switches to storm_amber
	WS->SetVar(TEXT("AB"), 2, TEXT("d01_destroy_core"));
	TestEqual(TEXT("D01 AB==2 fog storm_amber"), FC->GetEffectiveFogMood(), EHalloramaFogMood::StormAmber);

	// Warp D01 -> D12 -> cross-district ripple: D12 fog_override AB==2 forces echo_corrupt!
	TestTrue(TEXT("BeginWarp D12"), SW->BeginWarp(TEXT("D12"), 0.8f));
	SW->CompleteWarpImmediatelyForTest();
	TestEqual(TEXT("Arrived D12"), FC->GetCurrentDistrictId(), FString(TEXT("D12")));
	TestEqual(TEXT("D12 cross-district ripple AB==2 -> echo_corrupt"), FC->GetEffectiveFogMood(), EHalloramaFogMood::EchoCorrupt);
	TestEqual(TEXT("AB==2 preserved across warp"), WS->GetVar(TEXT("AB")), static_cast<uint8>(2));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FHalloramaPhase3RescueAndReloadRecoveryTest,
	"Hallorama.Phase3.DeadlineRecoveryRescueAndFallenBeacon",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter
)
bool FHalloramaPhase3RescueAndReloadRecoveryTest::RunTest(const FString& Parameters)
{
	const FString Dir = GetP3CiDir(TEXT("phase3_recovery"));
	P3RecreateDir(Dir);

	UGameInstance* GI = NewObject<UGameInstance>(GetTransientPackage());
	UHalloramaWorldStateSubsystem* WS = NewObject<UHalloramaWorldStateSubsystem>(GI);
	FString Err;
	TestTrue(TEXT("Load world_vars.json"), WS->LoadDefinitionsFromFile(HalloramaRepoPaths::GetWorldVarsPath(), Err));

	UHalloramaDeadlineSubsystem* DL = NewObject<UHalloramaDeadlineSubsystem>(GI);
	DL->SetDependenciesForTest(WS);
	TestTrue(TEXT("Load data/missions"), DL->LoadMissionsFromDir(GetP3MissionsDir(), Err));

	UHalloramaSaveSubsystem* SS = NewObject<UHalloramaSaveSubsystem>(GI);
	SS->SetWorldStateOverride(WS);
	SS->SetDeadlineSubsystem(DL);
	SS->SetSaveRootDir(Dir);
	SS->ResetSessionState(true);

	// Configure real D12.AriaRescue entity actor (Broken_2 = Fallen_Beacon)
	AHalloramaEntityActor* AriaActor = NewObject<AHalloramaEntityActor>(GetTransientPackage());
	const FString AriaPath = FPaths::Combine(HalloramaRepoPaths::GetRepoRoot(), TEXT("data"), TEXT("entities"), TEXT("d12_aria_rescue.json"));
	TestTrue(TEXT("Configure D12.AriaRescue"), AriaActor->ConfigureFromEntityJson(AriaPath, Err));
	AriaActor->BindWorldState(WS);
	TestEqual(TEXT("Aria starts Pending (0)"), AriaActor->GetCurrentAppliedState(), static_cast<uint8>(0));

	// 1. Start TM_D12_AriaRescue (180s), advance 172s -> 8.0s left, quicksave
	TestTrue(TEXT("Start TM_D12_AriaRescue"), DL->StartDeadline(TEXT("TM_D12_AriaRescue"), Err));
	TestTrue(TEXT("Advance 172s"), DL->AdvanceTimer(TEXT("TM_D12_AriaRescue"), 172.0, Err));
	TestEqual(TEXT("Remaining is 8.0s"), DL->GetRemainingSec(TEXT("TM_D12_AriaRescue")), 8.0);

	FString SavePath;
	FHalloramaSaveMetadata SavedMeta, LoadedMeta;
	TestTrue(TEXT("Quicksave mid-timer"), SS->SaveQuickRing(SavePath, SavedMeta, Err));
	TestEqual(TEXT("Saved timer count==1"), SavedMeta.ActiveTimers.Num(), 1);
	TestEqual(TEXT("Saved remaining_sec==8.0"), SavedMeta.ActiveTimers[0].RemainingSec, 8.0);

	// 2. Expire timer -> SV=2 (Lost_Expired), LA=2 (Sealed_Forever), Aria swaps to Broken_2 (Fallen_Beacon)
	TestTrue(TEXT("Expire timer (+10s)"), DL->AdvanceTimer(TEXT("TM_D12_AriaRescue"), 10.0, Err));
	TestFalse(TEXT("Timer removed after expiry"), DL->IsDeadlineActive(TEXT("TM_D12_AriaRescue")));
	TestEqual(TEXT("SV locked to 2"), WS->GetVar(TEXT("SV")), static_cast<uint8>(2));
	TestEqual(TEXT("LA locked to 2"), WS->GetVar(TEXT("LA")), static_cast<uint8>(2));
	TestEqual(TEXT("Aria swapped to Broken_2 (Fallen_Beacon)"), AriaActor->GetCurrentAppliedState(), static_cast<uint8>(2));

	// 3. Quickload -> restores SV=0, Aria Pending, exact remaining_sec=8.0, AND re-subscribes dirty-flag!
	TestTrue(TEXT("Quickload slot 0"), SS->LoadQuickRing(0, LoadedMeta, Err));
	TestEqual(TEXT("Restored SV==0"), WS->GetVar(TEXT("SV")), static_cast<uint8>(0));
	TestEqual(TEXT("Restored Aria Pending (0)"), AriaActor->GetCurrentAppliedState(), static_cast<uint8>(0));
	TestTrue(TEXT("Restored timer active"), DL->IsDeadlineActive(TEXT("TM_D12_AriaRescue")));
	TestEqual(TEXT("Restored exact remaining_sec==8.0"), DL->GetRemainingSec(TEXT("TM_D12_AriaRescue")), 8.0);

	// 4. Rescue via DevCommandRouter (must fire re-subscribed dirty flag & cancel timer!)
	FString Msg;
	TestTrue(TEXT("rescue cmd"), FHalloramaDevCommandRouter::Execute(TEXT("rescue"), WS, SS, nullptr, Msg, nullptr, nullptr, DL));
	TestEqual(TEXT("SV locked to 1 (Saved_In_Time)"), WS->GetVar(TEXT("SV")), static_cast<uint8>(1));
	TestEqual(TEXT("Aria swapped to Taken_1 (Saved)"), AriaActor->GetCurrentAppliedState(), static_cast<uint8>(1));
	TestFalse(TEXT("Timer canceled by re-subscribed dirty flag"), DL->IsDeadlineActive(TEXT("TM_D12_AriaRescue")));

	// 5. Subsequent expiry attempt cannot overwrite locked SV=1
	DL->AdvanceTimer(TEXT("TM_D12_AriaRescue"), 500.0, Err);
	TestEqual(TEXT("SV stayed locked at 1"), WS->GetVar(TEXT("SV")), static_cast<uint8>(1));
	TestEqual(TEXT("Cannot overwrite locked SV=1 with 2"), WS->SetVar(TEXT("SV"), 2, TEXT("late_expire")), EHalloramaSetResult::LockedRejected);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FHalloramaPhase3ClockRulesAndMultipliersTest,
	"Hallorama.Phase3.ClockRulesMultipliersAndTeleportTravel",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter
)
bool FHalloramaPhase3ClockRulesAndMultipliersTest::RunTest(const FString& Parameters)
{
	const FString TempMissions = GetP3CiDir(TEXT("_temp_missions"));
	P3RecreateDir(TempMissions);

	// Two synthetic deadlines: one with include_teleport_travel=true, one false
	const FString MissionJson = TEXT(R"({
		"schema_type": "mission",
		"schema_version": "1.0.0",
		"mission_id": "M99_ClockTest",
		"title": "Clock Rules Test",
		"source_district": "D01",
		"target_district": "D12",
		"steps": [{ "step_id": "s1", "district_id": "D01", "summary": "test" }],
		"deadlines": [
			{
				"deadline_id": "TM_WarpCounts",
				"clock": "T_m",
				"duration_sec": 60,
				"pause_in_cutscene": true,
				"include_teleport_travel": true,
				"fallback_rule": "EMPTY",
				"fallback_action": { "description": "test", "effects": [{ "var": "AB", "set_value": 2 }] }
			},
			{
				"deadline_id": "TM_WarpPaused",
				"clock": "T_m",
				"duration_sec": 60,
				"pause_in_cutscene": false,
				"include_teleport_travel": false,
				"fallback_rule": "RIVAL_SOLO",
				"fallback_action": { "description": "test", "effects": [{ "var": "AC", "set_value": 1 }] }
			}
		],
		"outcomes": [{ "outcome_id": "o1", "conditions": [{ "var": "AB", "op": "==", "value": 2 }], "effects": [{ "var": "AB", "set_value": 2 }] }]
	})");
	FFileHelper::SaveStringToFile(MissionJson, *FPaths::Combine(TempMissions, TEXT("m99_clock_test.json")));

	UGameInstance* GI = NewObject<UGameInstance>(GetTransientPackage());
	UHalloramaWorldStateSubsystem* WS = NewObject<UHalloramaWorldStateSubsystem>(GI);
	FString Err;
	TestTrue(TEXT("Load world_vars.json"), WS->LoadDefinitionsFromFile(HalloramaRepoPaths::GetWorldVarsPath(), Err));

	UHalloramaDeadlineSubsystem* DL = NewObject<UHalloramaDeadlineSubsystem>(GI);
	DL->SetDependenciesForTest(WS);
	TestTrue(TEXT("Load temp missions"), DL->LoadMissionsFromDir(TempMissions, Err));

	UHalloramaFogControllerComponent* FC = NewObject<UHalloramaFogControllerComponent>(GetTransientPackage());
	TestTrue(TEXT("Init FogController D01"), FC->InitializeController(WS, TEXT("D01")));
	UHalloramaSaveSubsystem* SS = NewObject<UHalloramaSaveSubsystem>(GI);
	SS->SetWorldStateOverride(WS);
	SS->SetFogController(FC);
	SS->SetDeadlineSubsystem(DL);

	UHalloramaSkyWarpSubsystem* SW = NewObject<UHalloramaSkyWarpSubsystem>(GI);
	SW->SetDependenciesForTest(WS, SS, FC, nullptr, DL);

	TestTrue(TEXT("Start TM_WarpCounts"), DL->StartDeadline(TEXT("TM_WarpCounts"), Err));
	TestTrue(TEXT("Start TM_WarpPaused"), DL->StartDeadline(TEXT("TM_WarpPaused"), Err));

	// Cutscene pause isolates pause_in_cutscene=true from false
	DL->SetInCutscene(true);
	DL->AdvanceTimer(TEXT("TM_WarpCounts"), 10.0, Err);
	DL->AdvanceTimer(TEXT("TM_WarpPaused"), 10.0, Err);
	TestEqual(TEXT("pause_in_cutscene=true froze at 60s"), DL->GetRemainingSec(TEXT("TM_WarpCounts")), 60.0);
	TestEqual(TEXT("pause_in_cutscene=false drained to 50s"), DL->GetRemainingSec(TEXT("TM_WarpPaused")), 50.0);
	DL->SetInCutscene(false);

	// Teleport warp (1.5s) drains include_teleport_travel=true ONLY
	TestTrue(TEXT("BeginWarp D12 (1.5s)"), SW->BeginWarp(TEXT("D12"), 1.5f));
	SW->CompleteWarpImmediatelyForTest();
	TestEqual(TEXT("include_teleport_travel=true drained 1.5s -> 58.5s"), DL->GetRemainingSec(TEXT("TM_WarpCounts")), 58.5);
	TestEqual(TEXT("include_teleport_travel=false lost 0.0s -> 50.0s"), DL->GetRemainingSec(TEXT("TM_WarpPaused")), 50.0);

	// Accessibility multiplier: Relaxed (1.5x) drains 15s at 10s base
	DL->SetDifficultyMode(EHalloramaDifficultyMode::Relaxed);
	DL->AdvanceTimer(TEXT("TM_WarpPaused"), 15.0, Err);
	TestTrue(TEXT("Relaxed 15s -> 40s remaining"), FMath::IsNearlyEqual(DL->GetRemainingSec(TEXT("TM_WarpPaused")), 40.0, 0.01));

	// Accessibility multiplier: NoFail prevents expiry
	DL->SetDifficultyMode(EHalloramaDifficultyMode::NoFail);
	DL->AdvanceTimer(TEXT("TM_WarpPaused"), 999.0, Err);
	TestTrue(TEXT("NoFail keeps timer active"), DL->IsDeadlineActive(TEXT("TM_WarpPaused")));
	TestEqual(TEXT("NoFail AC unchanged"), WS->GetVar(TEXT("AC")), static_cast<uint8>(0));

	IFileManager::Get().DeleteDirectory(*TempMissions, false, true);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
