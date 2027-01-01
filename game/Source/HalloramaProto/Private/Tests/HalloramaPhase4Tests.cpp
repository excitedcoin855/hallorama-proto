#include "Misc/AutomationTest.h"
#include "HalloramaTypes.h"
#include "HalloramaTraceLogger.h"
#include "HalloramaWorldStateSubsystem.h"
#include "HalloramaDeadlineSubsystem.h"
#include "HalloramaCutsceneSubsystem.h"
#include "HalloramaDevCommandRouter.h"
#include "Engine/GameInstance.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	FString GetP4DataSubdir(const FString& Sub)
	{
		return FPaths::Combine(HalloramaRepoPaths::GetRepoRoot(), TEXT("data"), Sub);
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FHalloramaPhase4SavedPathAndFaceLayerTest,
	"Hallorama.Phase4.CutsceneSavedPathFaceOffsetAndAutoDuck",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter
)
bool FHalloramaPhase4SavedPathAndFaceLayerTest::RunTest(const FString& Parameters)
{
	UGameInstance* GI = NewObject<UGameInstance>(GetTransientPackage());
	UHalloramaWorldStateSubsystem* WS = NewObject<UHalloramaWorldStateSubsystem>(GI);
	UHalloramaDeadlineSubsystem* DL = NewObject<UHalloramaDeadlineSubsystem>(GI);
	UHalloramaCutsceneSubsystem* CS = NewObject<UHalloramaCutsceneSubsystem>(GI);
	FString Err;

	TestTrue(TEXT("Load world_vars"), WS->LoadDefinitionsFromFile(HalloramaRepoPaths::GetWorldVarsPath(), Err));
	DL->SetDependenciesForTest(WS);
	TestTrue(TEXT("Load missions"), DL->LoadMissionsFromDir(GetP4DataSubdir(TEXT("missions")), Err));
	CS->SetDependenciesForTest(WS, DL);
	TestTrue(TEXT("Load entities presence"), CS->LoadEntityPresenceFromDir(GetP4DataSubdir(TEXT("entities")), Err));
	TestTrue(TEXT("Load cutscenes"), CS->LoadCutscenesFromDir(GetP4DataSubdir(TEXT("cutscenes")), Err));

	// Start TM_D12_AriaRescue then mark SV=1 (Saved_In_Time) -> test pause using another synthetic timer check
	// Start TM_D12_AriaRescue first with SV=0 to verify pause_in_cutscene=true!
	TestTrue(TEXT("Start TM_D12_AriaRescue"), DL->StartDeadline(TEXT("TM_D12_AriaRescue"), Err));
	TestTrue(TEXT("Play CS_D12_AriaOutcome"), CS->PlayCutscene(TEXT("CS_D12_AriaOutcome"), Err));
	TestTrue(TEXT("T_m paused during cutscene"), DL->IsDeadlinePaused(TEXT("TM_D12_AriaRescue")));
	DL->AdvanceTimer(TEXT("TM_D12_AriaRescue"), 25.0, Err);
	TestEqual(TEXT("T_m frozen at 180.0s"), DL->GetRemainingSec(TEXT("TM_D12_AriaRescue")), 180.0);
	CS->StopCutscene(TEXT("pause_check"));
	TestFalse(TEXT("T_m resumed after cutscene"), DL->IsDeadlinePaused(TEXT("TM_D12_AriaRescue")));

	// Now set SV=1 (Saved_In_Time) and verify face_anim (1.75s) fires BEFORE dialogue (2.0s) even on a large 4.0s jump!
	WS->SetVar(TEXT("SV"), 1, TEXT("aria_saved"));
	TArray<FString> EventOrder;
	CS->OnFaceLayerTriggered.AddLambda([&](const FString& Speaker, const FString& FaceAnim, double AtSec)
	{
		EventOrder.Add(FString::Printf(TEXT("face:%s@%.2f"), *FaceAnim, AtSec));
	});
	CS->OnDialogueCueFired.AddLambda([&](const FString& CueId, const FString&, const FString&)
	{
		EventOrder.Add(FString::Printf(TEXT("dlg:%s"), *CueId));
	});

	TestTrue(TEXT("Play saved cutscene"), CS->PlayCutscene(TEXT("CS_D12_AriaOutcome"), Err));
	TestTrue(TEXT("Large jump 4.0s"), CS->AdvanceCutscene(4.0, Err));
	TestEqual(TEXT("Order count is 2"), EventOrder.Num(), 2);
	if (EventOrder.Num() == 2)
	{
		TestEqual(TEXT("First event is face@1.75"), EventOrder[0], FString(TEXT("face:aria_relieved_01@1.75")));
		TestEqual(TEXT("Second event is aria_line_01"), EventOrder[1], FString(TEXT("dlg:aria_line_01")));
	}
	TestTrue(TEXT("auto_duck active during spoken dialogue"), CS->IsMusicDucked());

	// Advance past dialogue end (2.0 + 4.5 = 6.5s) -> auto_duck MUST release!
	TestTrue(TEXT("Advance +3.5s -> 7.5s"), CS->AdvanceCutscene(3.5, Err));
	TestFalse(TEXT("auto_duck released after dialogue ended"), CS->IsMusicDucked());

	// Advance past duration_sec (24.0s) -> auto-completes with Carry_To_Gameplay
	TestTrue(TEXT("Advance +20.0s -> auto complete"), CS->AdvanceCutscene(20.0, Err));
	TestFalse(TEXT("Cutscene auto-stopped at end"), CS->IsPlaying());
	TestEqual(TEXT("music.end_behavior is Carry_To_Gameplay"), CS->GetLastMusicEndBehavior(), FString(TEXT("Carry_To_Gameplay")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FHalloramaPhase4AbsentSkipAndBeaconTest,
	"Hallorama.Phase4.CutsceneSkipIfAbsentWhenBroken2",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter
)
bool FHalloramaPhase4AbsentSkipAndBeaconTest::RunTest(const FString& Parameters)
{
	UGameInstance* GI = NewObject<UGameInstance>(GetTransientPackage());
	UHalloramaWorldStateSubsystem* WS = NewObject<UHalloramaWorldStateSubsystem>(GI);
	UHalloramaCutsceneSubsystem* CS = NewObject<UHalloramaCutsceneSubsystem>(GI);
	FString Err;

	TestTrue(TEXT("Load world_vars"), WS->LoadDefinitionsFromFile(HalloramaRepoPaths::GetWorldVarsPath(), Err));
	CS->SetDependenciesForTest(WS, nullptr);
	TestTrue(TEXT("Load entities presence"), CS->LoadEntityPresenceFromDir(GetP4DataSubdir(TEXT("entities")), Err));
	TestTrue(TEXT("Load cutscenes"), CS->LoadCutscenesFromDir(GetP4DataSubdir(TEXT("cutscenes")), Err));

	// SV=2 (Lost_Expired / Broken_2 Fallen_Beacon) -> aria_line_01 + face cue skipped, beacon_line_01 fires!
	WS->SetVar(TEXT("SV"), 2, TEXT("aria_expired"));
	TArray<FString> FiredDlg;
	int32 FaceFired = 0;
	CS->OnDialogueCueFired.AddLambda([&](const FString& CueId, const FString&, const FString&) { FiredDlg.Add(CueId); });
	CS->OnFaceLayerTriggered.AddLambda([&](const FString&, const FString&, double) { ++FaceFired; });

	TestTrue(TEXT("Play CS_D12_AriaOutcome"), CS->PlayCutscene(TEXT("CS_D12_AriaOutcome"), Err));
	TestTrue(TEXT("Advance 25.0s"), CS->AdvanceCutscene(25.0, Err));
	TestEqual(TEXT("Face layer skipped for absent Aria"), FaceFired, 0);
	TestEqual(TEXT("Only beacon_line_01 fired"), FiredDlg.Num(), 1);
	if (FiredDlg.Num() == 1)
	{
		TestEqual(TEXT("Fired cue is beacon_line_01"), FiredDlg[0], FString(TEXT("beacon_line_01")));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FHalloramaPhase4TriggersAndEndBehaviorsTest,
	"Hallorama.Phase4.WorldVarTriggersAndMusicEndBehaviors",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter
)
bool FHalloramaPhase4TriggersAndEndBehaviorsTest::RunTest(const FString& Parameters)
{
	const FString TempDir = FPaths::Combine(HalloramaRepoPaths::GetDefaultSaveDir(), TEXT("_ci_verify"), TEXT("_temp_cutscenes"));
	IFileManager::Get().DeleteDirectory(*TempDir, false, true);
	IFileManager::Get().MakeDirectory(*TempDir, true);

	const FString StopCs = TEXT(R"({
		"schema_type": "cutscene",
		"schema_version": "1.0.0",
		"cutscene_id": "CS_Temp_Stop",
		"clock": "T_cs",
		"duration_sec": 10.0,
		"district_id": "D01",
		"music": { "track": "assets/audio/test.ogg", "fade_in_sec": 0.5, "fade_out_sec": 1.0, "end_behavior": "Stop", "auto_duck": false },
		"dialogue_cues": [],
		"world_var_triggers": [{ "at_sec": 3.0, "effect": { "var": "AB", "set_value": 2, "reason": "cs_boom" } }]
	})");
	const FString FadeCs = TEXT(R"({
		"schema_type": "cutscene",
		"schema_version": "1.0.0",
		"cutscene_id": "CS_Temp_Fade",
		"clock": "T_cs",
		"duration_sec": 5.0,
		"district_id": "D12",
		"music": { "track": "assets/audio/test2.ogg", "fade_in_sec": 0.5, "fade_out_sec": 1.0, "end_behavior": "Fade_Out", "auto_duck": false },
		"dialogue_cues": []
	})");
	FFileHelper::SaveStringToFile(StopCs, *FPaths::Combine(TempDir, TEXT("cs_temp_stop.json")));
	FFileHelper::SaveStringToFile(FadeCs, *FPaths::Combine(TempDir, TEXT("cs_temp_fade.json")));

	UGameInstance* GI = NewObject<UGameInstance>(GetTransientPackage());
	UHalloramaWorldStateSubsystem* WS = NewObject<UHalloramaWorldStateSubsystem>(GI);
	UHalloramaCutsceneSubsystem* CS = NewObject<UHalloramaCutsceneSubsystem>(GI);
	FString Err;

	TestTrue(TEXT("Load world_vars"), WS->LoadDefinitionsFromFile(HalloramaRepoPaths::GetWorldVarsPath(), Err));
	CS->SetDependenciesForTest(WS, nullptr);
	TestTrue(TEXT("Load temp cutscenes"), CS->LoadCutscenesFromDir(TempDir, Err));

	TestTrue(TEXT("Play CS_Temp_Stop"), CS->PlayCutscene(TEXT("CS_Temp_Stop"), Err));
	TestTrue(TEXT("Advance 2.0s (before trigger)"), CS->AdvanceCutscene(2.0, Err));
	TestEqual(TEXT("AB still 0"), WS->GetVar(TEXT("AB")), static_cast<uint8>(0));
	TestTrue(TEXT("Advance +2.0s (past trigger)"), CS->AdvanceCutscene(2.0, Err));
	TestEqual(TEXT("world_var_trigger fired AB==2"), WS->GetVar(TEXT("AB")), static_cast<uint8>(2));
	TestTrue(TEXT("Advance +6.0s (auto complete Stop)"), CS->AdvanceCutscene(6.0, Err));
	TestEqual(TEXT("End behavior Stop"), CS->GetLastMusicEndBehavior(), FString(TEXT("Stop")));

	TestTrue(TEXT("Play CS_Temp_Fade"), CS->PlayCutscene(TEXT("CS_Temp_Fade"), Err));
	TestTrue(TEXT("Advance 5.0s (auto complete Fade_Out)"), CS->AdvanceCutscene(5.0, Err));
	TestEqual(TEXT("End behavior Fade_Out"), CS->GetLastMusicEndBehavior(), FString(TEXT("Fade_Out")));

	IFileManager::Get().DeleteDirectory(*TempDir, false, true);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
