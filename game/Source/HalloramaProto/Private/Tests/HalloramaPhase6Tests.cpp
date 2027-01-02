#include "Misc/AutomationTest.h"
#include "HalloramaTypes.h"
#include "HalloramaTraceLogger.h"
#include "HalloramaWorldStateSubsystem.h"
#include "HalloramaDeadlineSubsystem.h"
#include "HalloramaCutsceneSubsystem.h"
#include "HalloramaSaveSubsystem.h"
#include "HalloramaFogControllerComponent.h"
#include "HalloramaSkyWarpSubsystem.h"
#include "HalloramaHUDSubsystem.h"
#include "HalloramaEntityActor.h"
#include "HalloramaWarpPadActor.h"
#include "HalloramaInteractableComponent.h"
#include "HalloramaCharacter.h"
#include "HalloramaPlayerController.h"
#include "HalloramaGameMode.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "HAL/FileManager.h"
#include "Misc/Paths.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	struct FPhase6Harness
	{
		UGameInstance* GI = nullptr;
		UWorld* World = nullptr;
		UHalloramaWorldStateSubsystem* WS = nullptr;
		UHalloramaDeadlineSubsystem* DL = nullptr;
		UHalloramaCutsceneSubsystem* CS = nullptr;
		UHalloramaFogControllerComponent* FC = nullptr;
		UHalloramaSaveSubsystem* SS = nullptr;
		UHalloramaSkyWarpSubsystem* SW = nullptr;
		TSharedPtr<FHalloramaTraceLogger> Logger;
		FString SaveDir;

		bool Init(FAutomationTestBase* Test, const FString& SubDir)
		{
			SaveDir = FPaths::Combine(HalloramaRepoPaths::GetDefaultSaveDir(), TEXT("_ci_verify"), SubDir);
			IFileManager::Get().DeleteDirectory(*SaveDir, false, true);
			IFileManager::Get().MakeDirectory(*SaveDir, true);

			Logger = FHalloramaTraceLogger::GetDefault();
			GI = NewObject<UGameInstance>(GetTransientPackage());
			WS = NewObject<UHalloramaWorldStateSubsystem>(GI);
			FString Err;
			if (!Test->TestTrue(FString::Printf(TEXT("Load world_vars.json (%s)"), *Err), WS->LoadDefinitionsFromFile(HalloramaRepoPaths::GetWorldVarsPath(), Err)))
			{
				return false;
			}

			DL = NewObject<UHalloramaDeadlineSubsystem>(GI);
			DL->SetDependenciesForTest(WS, Logger);
			const FString Root = HalloramaRepoPaths::GetRepoRoot();
			Test->TestTrue(FString::Printf(TEXT("Load missions (%s)"), *Err), DL->LoadMissionsFromDir(FPaths::Combine(Root, TEXT("data"), TEXT("missions")), Err));

			CS = NewObject<UHalloramaCutsceneSubsystem>(GI);
			CS->SetDependenciesForTest(WS, DL, Logger);
			Test->TestTrue(FString::Printf(TEXT("Load entity presence (%s)"), *Err), CS->LoadEntityPresenceFromDir(FPaths::Combine(Root, TEXT("data"), TEXT("entities")), Err));
			Test->TestTrue(FString::Printf(TEXT("Load cutscenes (%s)"), *Err), CS->LoadCutscenesFromDir(FPaths::Combine(Root, TEXT("data"), TEXT("cutscenes")), Err));

			FC = NewObject<UHalloramaFogControllerComponent>();
			Test->TestTrue(TEXT("Init FogController D01"), FC->InitializeController(WS, TEXT("D01")));

			SS = NewObject<UHalloramaSaveSubsystem>(GI);
			SS->SetWorldStateOverride(WS);
			SS->SetFogController(FC);
			SS->SetSaveRootDir(SaveDir);
			SS->ResetSessionState(true);

			SW = NewObject<UHalloramaSkyWarpSubsystem>(GI);
			SW->SetDependenciesForTest(WS, SS, FC, Logger, DL);
			SW->SetOpenLevelEnabled(false);
			SW->LoadDistrictMapPaths();
			SS->SetSkyWarpSubsystem(SW);

			World = UWorld::CreateWorld(EWorldType::Game, false, *FString::Printf(TEXT("Phase6_%s"), *SubDir));
			return World != nullptr;
		}

		~FPhase6Harness()
		{
			if (World)
			{
				World->DestroyWorld(false);
				World = nullptr;
			}
		}
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FHalloramaPhase6PlayableSliceFlowTest,
	"Hallorama.Phase6.PlayableCharacterAndInteractions",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter
)
bool FHalloramaPhase6PlayableSliceFlowTest::RunTest(const FString& Parameters)
{
	FPhase6Harness H;
	if (!H.Init(this, TEXT("phase6_slice_flow")))
	{
		return false;
	}

	const FString Root = HalloramaRepoPaths::GetRepoRoot();
	AHalloramaCharacter* Char = H.World->SpawnActor<AHalloramaCharacter>(FVector::ZeroVector, FRotator::ZeroRotator);
	TestNotNull(TEXT("Spawned AHalloramaCharacter"), Char);
	TestFalse(TEXT("Character tick disabled or no WorldState polling"), Char->GetFocusedInteractable() != nullptr);

	// 1) D01.PowerCore.01 -> AB=2, storm_amber, starts TM_D12_AriaRescue
	AHalloramaEntityActor* PowerCore = H.World->SpawnActor<AHalloramaEntityActor>(FVector(250, 0, 0), FRotator::ZeroRotator);
	FString Err;
	TestTrue(FString::Printf(TEXT("Config PowerCore (%s)"), *Err), PowerCore->ConfigureFromEntityJson(FPaths::Combine(Root, TEXT("data/entities/d01_power_core_01.json")), Err));
	PowerCore->BindWorldState(H.WS);
	PowerCore->GetInteractableComponent()->SetDependenciesForTest(H.WS, H.DL, H.CS, H.SW);

	FString PromptObserved;
	Char->OnInteractFocusChanged.AddLambda([&](const FString& P) { PromptObserved = P; });
	Char->RegisterOverlappingInteractable(PowerCore->GetInteractableComponent());
	TestTrue(TEXT("PowerCore prompt non-empty"), !PromptObserved.IsEmpty());

	FString Feedback;
	TestTrue(TEXT("Interact PowerCore"), Char->HandleInteractAction(Feedback));
	TestEqual(TEXT("AB set to 2"), H.WS->GetVar(TEXT("AB")), static_cast<uint8>(2));
	TestEqual(TEXT("D01 fog storm_amber"), H.FC->GetEffectiveFogMood(), EHalloramaFogMood::StormAmber);
	TestTrue(TEXT("TM_D12_AriaRescue active"), H.DL->IsDeadlineActive(TEXT("TM_D12_AriaRescue")));
	Char->UnregisterOverlappingInteractable(PowerCore->GetInteractableComponent());

	// 2) D01.Watchtower.02 -> AC=2
	AHalloramaEntityActor* Tower = H.World->SpawnActor<AHalloramaEntityActor>(FVector(-350, 500, 0), FRotator::ZeroRotator);
	TestTrue(FString::Printf(TEXT("Config Watchtower (%s)"), *Err), Tower->ConfigureFromEntityJson(FPaths::Combine(Root, TEXT("data/entities/d01_watchtower_02.json")), Err));
	Tower->BindWorldState(H.WS);
	Tower->GetInteractableComponent()->SetDependenciesForTest(H.WS, H.DL, H.CS, H.SW);
	Char->RegisterOverlappingInteractable(Tower->GetInteractableComponent());
	TestTrue(TEXT("Interact Watchtower"), Char->HandleInteractAction(Feedback));
	TestEqual(TEXT("AC set to 2"), H.WS->GetVar(TEXT("AC")), static_cast<uint8>(2));
	Char->UnregisterOverlappingInteractable(Tower->GetInteractableComponent());

	// 3) Sky-Warp Pad D01 -> D12 (preserves AB=2, D12 fog echo_corrupt, include_teleport_travel deducted)
	const double RemainingBeforeWarp = H.DL->GetRemainingSec(TEXT("TM_D12_AriaRescue"));
	AHalloramaWarpPadActor* Pad = H.World->SpawnActor<AHalloramaWarpPadActor>(FVector(0, -260, 0), FRotator::ZeroRotator);
	Pad->TargetDistrictId = TEXT("D12");
	Pad->PromptLabel = TEXT("Sky-Warp to Spire");
	Pad->WarpDurationSec = 0.8f;
	Pad->SyncPadConfig();
	Pad->GetInteractableComponent()->SetDependenciesForTest(H.WS, H.DL, H.CS, H.SW);
	TestTrue(TEXT("WarpPad interact starts warp"), Pad->GetInteractableComponent()->ExecuteInteract(Char, Feedback));
	H.SW->CompleteWarpImmediatelyForTest();
	TestEqual(TEXT("Arrived in D12"), H.SS->GetCurrentDistrictId(), FString(TEXT("D12")));
	TestEqual(TEXT("AB preserved after warp"), H.WS->GetVar(TEXT("AB")), static_cast<uint8>(2));
	TestEqual(TEXT("D12 fog echo_corrupt"), H.FC->GetEffectiveFogMood(), EHalloramaFogMood::EchoCorrupt);
	TestTrue(TEXT("Deadline deducted warp travel"), H.DL->GetRemainingSec(TEXT("TM_D12_AriaRescue")) < RemainingBeforeWarp);

	// 4) Rescue Aria -> SV=1, cancels T_m, launches CS_D12_AriaOutcome
	AHalloramaEntityActor* Aria = H.World->SpawnActor<AHalloramaEntityActor>(FVector(750, 0, 0), FRotator::ZeroRotator);
	TestTrue(FString::Printf(TEXT("Config Aria (%s)"), *Err), Aria->ConfigureFromEntityJson(FPaths::Combine(Root, TEXT("data/entities/d12_aria_rescue.json")), Err));
	Aria->BindWorldState(H.WS);
	Aria->GetInteractableComponent()->SetDependenciesForTest(H.WS, H.DL, H.CS, H.SW);
	TestTrue(TEXT("Aria interactable initially Rescue Aria"), Aria->GetInteractableComponent()->GetPromptText().Contains(TEXT("Rescue Aria")));
	TestTrue(TEXT("Interact Aria rescue"), Aria->GetInteractableComponent()->ExecuteInteract(Char, Feedback));
	TestEqual(TEXT("SV locked to 1"), H.WS->GetVar(TEXT("SV")), static_cast<uint8>(1));
	TestFalse(TEXT("TM_D12_AriaRescue canceled/inactive"), H.DL->IsDeadlineActive(TEXT("TM_D12_AriaRescue")));
	TestTrue(TEXT("CS_D12_AriaOutcome playing"), H.CS->IsPlaying());
	TestEqual(TEXT("Active cutscene matches"), H.CS->GetActiveCutsceneId(), FString(TEXT("CS_D12_AriaOutcome")));
	TestTrue(TEXT("Prompt re-evaluated after interact"), !Aria->GetInteractableComponent()->GetPromptText().Contains(TEXT("[E] Rescue Aria")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FHalloramaPhase6ExpiredBeaconTest,
	"Hallorama.Phase6.ExpiredFallenBeaconInteraction",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter
)
bool FHalloramaPhase6ExpiredBeaconTest::RunTest(const FString& Parameters)
{
	FPhase6Harness H;
	if (!H.Init(this, TEXT("phase6_expired_beacon")))
	{
		return false;
	}

	const FString Root = HalloramaRepoPaths::GetRepoRoot();
	FString Err;
	TestTrue(TEXT("Set AB=2"), H.WS->SetVar(TEXT("AB"), 2, TEXT("p6_expire")) == EHalloramaSetResult::Ok);
	TestTrue(TEXT("Start TM_D12_AriaRescue"), H.DL->StartDeadline(TEXT("TM_D12_AriaRescue"), Err));
	TestTrue(FString::Printf(TEXT("Advance timer to expiry (%s)"), *Err), H.DL->AdvanceTimer(TEXT("TM_D12_AriaRescue"), 250.0, Err));
	TestEqual(TEXT("SV expired -> 2"), H.WS->GetVar(TEXT("SV")), static_cast<uint8>(2));
	TestEqual(TEXT("LA expired -> 2"), H.WS->GetVar(TEXT("LA")), static_cast<uint8>(2));

	AHalloramaEntityActor* Aria = H.World->SpawnActor<AHalloramaEntityActor>(FVector(750, 0, 0), FRotator::ZeroRotator);
	TestTrue(FString::Printf(TEXT("Config Aria (%s)"), *Err), Aria->ConfigureFromEntityJson(FPaths::Combine(Root, TEXT("data/entities/d12_aria_rescue.json")), Err));
	Aria->BindWorldState(H.WS);
	Aria->GetInteractableComponent()->SetDependenciesForTest(H.WS, H.DL, H.CS, H.SW);
	TestEqual(TEXT("Aria actor applied Broken_2"), Aria->GetCurrentAppliedState(), static_cast<uint8>(2));
	TestTrue(TEXT("Prompt switched to Fallen Beacon"), Aria->GetInteractableComponent()->GetPromptText().Contains(TEXT("Fallen Beacon")));

	TArray<FString> FiredCues;
	H.CS->OnDialogueCueFired.AddLambda([&](const FString& CueId, const FString&, const FString&) { FiredCues.Add(CueId); });

	FString Feedback;
	TestTrue(TEXT("Interact Fallen Beacon works despite mesh collision=false"), Aria->GetInteractableComponent()->ExecuteInteract(nullptr, Feedback));
	TestTrue(TEXT("CS_D12_AriaOutcome playing"), H.CS->IsPlaying());
	TestTrue(FString::Printf(TEXT("Advance cutscene (%s)"), *Err), H.CS->AdvanceCutscene(12.0, Err));
	TestFalse(TEXT("aria_line_01 skipped when SV=2"), FiredCues.Contains(TEXT("aria_line_01")));
	TestTrue(TEXT("beacon_line_01 fired when SV=2"), FiredCues.Contains(TEXT("beacon_line_01")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FHalloramaPhase6HudAndSaveRoundTripTest,
	"Hallorama.Phase6.SlateHudNullRhiAndSaveRoundTrip",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter
)
bool FHalloramaPhase6HudAndSaveRoundTripTest::RunTest(const FString& Parameters)
{
	FPhase6Harness H;
	if (!H.Init(this, TEXT("phase6_hud_save")))
	{
		return false;
	}

	UHalloramaHUDSubsystem* HUD = NewObject<UHalloramaHUDSubsystem>(H.GI);
	HUD->SetDistrictInfo(TEXT("D01"), EHalloramaFogMood::CalmMist);
	HUD->SetInteractPrompt(TEXT("[E] Overload PowerCore"));
	HUD->ShowToast(TEXT("Saved slot 0"));

	TestTrue(TEXT("HUD district badge contains D01"), HUD->GetDistrictBadgeText().Contains(TEXT("D01")));
	TestEqual(TEXT("HUD prompt matches"), HUD->GetInteractPrompt(), FString(TEXT("[E] Overload PowerCore")));
	TestEqual(TEXT("HUD toast matches"), HUD->GetToastText(), FString(TEXT("Saved slot 0")));

	// Player transform round-trip inside QuickRing save
	const FVector SavedLoc(123.5, -456.25, 110.0);
	const FRotator SavedRot(0.0, 45.0, 0.0);
	H.WS->SetVar(TEXT("AC"), 1, TEXT("p6_save"));
	FString SavePath, Err;
	FHalloramaSaveMetadata SavedMeta;
	TestTrue(FString::Printf(TEXT("SaveQuickRing (%s)"), *Err), H.SS->SaveQuickRing(SavePath, SavedMeta, Err, SavedLoc, SavedRot));

	H.WS->SetVar(TEXT("AC"), 0, TEXT("p6_mutate"));
	FHalloramaSaveMetadata LoadedMeta;
	TestTrue(FString::Printf(TEXT("LoadQuickRing (%s)"), *Err), H.SS->LoadQuickRing(SavedMeta.SlotIndex, LoadedMeta, Err));
	TestEqual(TEXT("Restored AC=1"), H.WS->GetVar(TEXT("AC")), static_cast<uint8>(1));
	TestTrue(TEXT("Restored Location matches"), LoadedMeta.Location.Equals(SavedLoc, 0.1));
	TestTrue(TEXT("Restored Yaw matches"), FMath::IsNearlyEqual(LoadedMeta.Rotation.Yaw, SavedRot.Yaw, 0.1));

	// Pending restore transform consume-once check
	H.SS->SetPendingRestoreTransform(SavedLoc, SavedRot);
	FVector OutLoc;
	FRotator OutRot;
	TestTrue(TEXT("ConsumePendingRestoreTransform returns true once"), H.SS->ConsumePendingRestoreTransform(OutLoc, OutRot));
	TestTrue(TEXT("Consumed location matches"), OutLoc.Equals(SavedLoc, 0.1));
	TestFalse(TEXT("Second consume returns false"), H.SS->ConsumePendingRestoreTransform(OutLoc, OutRot));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FHalloramaPhase6CutsceneAudioEnvelopeTest,
	"Hallorama.Phase6.CutsceneAudioEnvelopeAndFallback",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter
)
bool FHalloramaPhase6CutsceneAudioEnvelopeTest::RunTest(const FString& Parameters)
{
	FPhase6Harness H;
	if (!H.Init(this, TEXT("phase6_audio_env")))
	{
		return false;
	}

	// CS_D12_AriaOutcome: volume=0.85, fade_in=1.5s, fade_out=3.0s, duration=24.0s, auto_duck=true
	// aria_line_01: at_sec=2.0, duration=4.5, requires SV=1
	FString Err;
	TestTrue(TEXT("Set SV=1"), H.WS->SetVar(TEXT("SV"), 1, TEXT("p6_audio")) == EHalloramaSetResult::Ok);
	TestTrue(FString::Printf(TEXT("Play CS_D12_AriaOutcome (%s)"), *Err), H.CS->PlayCutscene(TEXT("CS_D12_AriaOutcome"), Err));

	// Mid fade-in at t=0.75 (half of 1.5s * 0.85 = 0.425)
	TestTrue(TEXT("Advance to 0.75s"), H.CS->AdvanceCutscene(0.75, Err));
	const double GainFadeIn = H.CS->GetComputedMusicGain();
	TestTrue(FString::Printf(TEXT("Fade-in gain %.3f in (0.3, 0.55)"), GainFadeIn), GainFadeIn > 0.3 && GainFadeIn < 0.55);

	// During dialogue at t=3.0 (auto-ducked: 0.85 * 0.35 = 0.2975)
	TestTrue(TEXT("Advance to 3.0s"), H.CS->AdvanceCutscene(2.25, Err));
	TestTrue(TEXT("Music duck active"), H.CS->IsMusicDucked());
	const double GainDucked = H.CS->GetComputedMusicGain();
	TestTrue(FString::Printf(TEXT("Ducked gain %.3f near 0.298"), GainDucked), FMath::IsNearlyEqual(GainDucked, 0.85 * 0.35, 0.05));

	// After dialogue at t=8.0 (full volume: 0.85)
	TestTrue(TEXT("Advance to 8.0s"), H.CS->AdvanceCutscene(5.0, Err));
	TestFalse(TEXT("Music duck released"), H.CS->IsMusicDucked());
	const double GainFull = H.CS->GetComputedMusicGain();
	TestTrue(FString::Printf(TEXT("Full gain %.3f near 0.85"), GainFull), FMath::IsNearlyEqual(GainFull, 0.85, 0.05));

	// Fade-out at t=22.5 (1.5s remaining out of 3.0s fade_out -> 0.425)
	TestTrue(TEXT("Advance to 22.5s"), H.CS->AdvanceCutscene(14.5, Err));
	const double GainFadeOut = H.CS->GetComputedMusicGain();
	TestTrue(FString::Printf(TEXT("Fade-out gain %.3f in (0.3, 0.55)"), GainFadeOut), GainFadeOut > 0.3 && GainFadeOut < 0.55);

	// Complete at t=24.0 -> Carry_To_Gameplay
	TestTrue(TEXT("Advance to completion"), H.CS->AdvanceCutscene(2.0, Err));
	TestFalse(TEXT("Cutscene finished"), H.CS->IsPlaying());
	TestEqual(TEXT("End behavior Carry_To_Gameplay"), H.CS->GetLastMusicEndBehavior(), FString(TEXT("Carry_To_Gameplay")));
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
