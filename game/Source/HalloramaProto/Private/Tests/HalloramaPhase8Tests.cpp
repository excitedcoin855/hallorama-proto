#include "Misc/AutomationTest.h"
#include "HalloramaTypes.h"
#include "HalloramaTraceLogger.h"
#include "HalloramaWorldStateSubsystem.h"
#include "HalloramaSignalBusSubsystem.h"
#include "HalloramaAnimSequenceSubsystem.h"
#include "HalloramaAbilitySubsystem.h"
#include "HalloramaAttributeSet.h"
#include "HalloramaFluidTraversalComponent.h"
#include "HalloramaDialogueSubsystem.h"
#include "HalloramaNPCCharacter.h"
#include "HalloramaAIController.h"
#include "HalloramaEntityActor.h"
#include "HalloramaDestructionComponent.h"
#include "HalloramaCharacter.h"
#include "HalloramaPlayerController.h"
#include "HalloramaHUDSubsystem.h"
#include "AbilitySystemComponent.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	FString PrepPhase8Dir(const FString& SubName)
	{
		const FString Dir = FPaths::Combine(HalloramaRepoPaths::GetDefaultSaveDir(), TEXT("_ci_verify"), SubName);
		IFileManager::Get().DeleteDirectory(*Dir, false, true);
		IFileManager::Get().MakeDirectory(*Dir, true);
		return Dir;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FHalloramaPhase8GasSharedPathTest,
	"Hallorama.Phase8.GasGadgetAndSpellSharedPath",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter
)
bool FHalloramaPhase8GasSharedPathTest::RunTest(const FString& Parameters)
{
	const FString Dir = PrepPhase8Dir(TEXT("phase8_gas"));
	FFileHelper::SaveStringToFile(TEXT(R"({
		"schema_type": "ability",
		"schema_version": "2.0.0",
		"ability_id": "ab_persona_mask",
		"kind": "gadget",
		"display_name": "Persona Mask",
		"granted_tags": ["State.Disguised.Guard"],
		"blocked_by_tags": ["State.InCombat"],
		"cost": { "resource": "focus", "amount": 20, "cooldown_sec": 2.0 },
		"emits_signals": ["SIG_Q01_DisguiseOn"]
	})"), *FPaths::Combine(Dir, TEXT("ab_persona_mask.json")));

	FFileHelper::SaveStringToFile(TEXT(R"({
		"schema_type": "ability",
		"schema_version": "2.0.0",
		"ability_id": "ab_resonance_blink",
		"kind": "spell",
		"display_name": "Resonance Blink",
		"target_mode": "dash",
		"dash_distance": 500,
		"duration_sec": 0.16,
		"cost": { "resource": "focus", "amount": 35, "cooldown_sec": 1.0 },
		"effects": [{ "var": "quinoxica.blink.used", "set_value": 1, "reason": "blink" }],
		"emits_signals": ["SIG_Q01_BlinkCast"],
		"vfx_cue": "VFX_ResonanceBlink"
	})"), *FPaths::Combine(Dir, TEXT("ab_resonance_blink.json")));

	UGameInstance* GI = NewObject<UGameInstance>(GetTransientPackage());
	UHalloramaWorldStateSubsystem* WS = NewObject<UHalloramaWorldStateSubsystem>(GI);
	UHalloramaSignalBusSubsystem* SB = NewObject<UHalloramaSignalBusSubsystem>(GI);
	UHalloramaAbilitySubsystem* AS = NewObject<UHalloramaAbilitySubsystem>(GI);
	AS->SetDependenciesForTest(WS, SB);
	FString Err;
	TestTrue(FString::Printf(TEXT("Load abilities (%s)"), *Err), AS->LoadAbilitiesFromDir(Dir, Err));

	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false, TEXT("Phase8GasWorld"));
	AHalloramaCharacter* Char = World->SpawnActor<AHalloramaCharacter>(FVector::ZeroVector, FRotator::ZeroRotator);
	UAbilitySystemComponent* ASC = Char->GetAbilitySystemComponent();
	AS->GrantAllAbilitiesToASC(ASC, Char, Char);

	// Tightening 1: verify multiple JSON abilities coexist with distinct SourceObjects
	TestEqual(TEXT("Two distinct GAS specs granted"), ASC->GetActivatableAbilities().Num(), 2);

	int32 DisguiseSigs = 0;
	SB->SubscribeSignal(TEXT("SIG_Q01_DisguiseOn"), FOnHalloramaSignalEmitted::FDelegate::CreateLambda([&](const FString&, const FString&, const FString&) { ++DisguiseSigs; }));

	// Blocked when State.InCombat tag is active
	WS->AddGameplayTag(FName(TEXT("State.InCombat")), TEXT("p8_test"));
	FString Feedback;
	TestFalse(TEXT("Persona Mask blocked by State.InCombat"), AS->ActivateAbilityById(ASC, TEXT("ab_persona_mask"), Feedback, 10.0));
	WS->RemoveGameplayTag(FName(TEXT("State.InCombat")), TEXT("p8_test"));

	// Activate gadget
	TestTrue(FString::Printf(TEXT("Activate Persona Mask (%s)"), *Feedback), AS->ActivateAbilityById(ASC, TEXT("ab_persona_mask"), Feedback, 10.0));
	TestTrue(TEXT("Disguise tag granted"), WS->HasGameplayTag(FName(TEXT("State.Disguised.Guard"))));
	TestEqual(TEXT("Focus deducted 100->80"), Char->GetAttributeSet()->GetFocus(), 80.0f);
	TestEqual(TEXT("Disguise signal emitted"), DisguiseSigs, 1);

	// Cooldown blocks immediate recast
	TestFalse(TEXT("Cooldown blocks Persona Mask at 10.5s"), AS->ActivateAbilityById(ASC, TEXT("ab_persona_mask"), Feedback, 10.5));

	// Activate spell on exact same C++ path
	TestTrue(FString::Printf(TEXT("Activate Resonance Blink (%s)"), *Feedback), AS->ActivateAbilityById(ASC, TEXT("ab_resonance_blink"), Feedback, 11.0));
	TestEqual(TEXT("Focus deducted 80->45"), Char->GetAttributeSet()->GetFocus(), 45.0f);
	TestEqual(TEXT("Blink WorldState var mutated"), WS->GetVar(FName(TEXT("quinoxica.blink.used"))), static_cast<uint8>(1));
	TestEqual(TEXT("Blink signal emitted"), SB->GetSignalEmitCount(TEXT("SIG_Q01_BlinkCast")), 1);

	World->DestroyWorld(false);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FHalloramaPhase8FluidityAndAnimTest,
	"Hallorama.Phase8.FluidityBufferCoyoteAndCompositeAnim",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter
)
bool FHalloramaPhase8FluidityAndAnimTest::RunTest(const FString& Parameters)
{
	const FString Dir = PrepPhase8Dir(TEXT("phase8_anim"));
	FFileHelper::SaveStringToFile(TEXT(R"({
		"schema_type": "animation_sequence",
		"schema_version": "2.0.0",
		"anim_seq_id": "ANIM_BlinkSlash_Comp",
		"rig_profile": "humanoid_gasp",
		"duration_sec": 2.0,
		"root_motion": true,
		"locomotion_tags": ["Anim.Traversal.Blink"],
		"composite_clips": {
			"alpha": { "asset_ref": "assets/meshes/a.glb", "duration_sec": 0.5, "cancel_window_sec": 0.1 },
			"beta":  { "asset_ref": "assets/meshes/b.glb", "duration_sec": 0.5, "cancel_window_sec": 0.2 },
			"gamma": { "asset_ref": "assets/meshes/c.glb", "duration_sec": 0.5 },
			"delta": { "asset_ref": "assets/meshes/d.glb", "duration_sec": 0.5 }
		},
		"notifies": [
			{ "at_sec": 0.3, "notify_type": "signal", "emit_signal": "SIG_Q01_SlashImpact" },
			{ "at_sec": 0.6, "notify_type": "vfx", "vfx_cue": "VFX_SlashTrail" }
		]
	})"), *FPaths::Combine(Dir, TEXT("anim_blink_slash.json")));

	UHalloramaFluidTraversalComponent* Trav = NewObject<UHalloramaFluidTraversalComponent>();
	Trav->NotifyLeftGround(10.0);
	TestTrue(TEXT("Coyote valid at +0.09s"), Trav->CanCoyoteJump(10.09));
	TestFalse(TEXT("Coyote expired at +0.20s"), Trav->CanCoyoteJump(10.20));

	Trav->BufferAction(TEXT("Jump"), 20.0);
	TestTrue(TEXT("Buffered Jump consumed at +0.10s"), Trav->ConsumeBufferedAction(TEXT("Jump"), 20.10));
	TestFalse(TEXT("Buffered Jump already consumed"), Trav->ConsumeBufferedAction(TEXT("Jump"), 20.11));

	UGameInstance* GI = NewObject<UGameInstance>(GetTransientPackage());
	UHalloramaSignalBusSubsystem* SB = NewObject<UHalloramaSignalBusSubsystem>(GI);
	UHalloramaAnimSequenceSubsystem* Anim = NewObject<UHalloramaAnimSequenceSubsystem>(GI);
	Anim->SetDependenciesForTest(SB);
	FString Err;
	TestTrue(FString::Printf(TEXT("Load anim seq (%s)"), *Err), Anim->LoadSequencesFromDir(Dir, Err));
	TestTrue(TEXT("Locomotion tag exposed"), Anim->GetLocomotionTags(TEXT("ANIM_BlinkSlash_Comp")).Contains(FName(TEXT("Anim.Traversal.Blink"))));
	TestTrue(TEXT("Play sequence"), Anim->PlaySequence(TEXT("Player"), TEXT("ANIM_BlinkSlash_Comp"), Err));

	TestTrue(TEXT("Advance to 0.45s (alpha cancel window)"), Anim->AdvanceSequence(TEXT("Player"), 0.45));
	TestTrue(TEXT("In cancel window"), Anim->IsInCancelWindow(TEXT("Player")));
	TestEqual(TEXT("Signal notify emitted"), SB->GetSignalEmitCount(TEXT("SIG_Q01_SlashImpact")), 1);

	TestTrue(TEXT("Advance to completion"), Anim->AdvanceSequence(TEXT("Player"), 2.0));
	TestFalse(TEXT("Sequence finished"), Anim->IsPlaying(TEXT("Player")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FHalloramaPhase8StealthPerceptionTest,
	"Hallorama.Phase8.StealthPerceptionDisguiseAndSignalTransitions",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter
)
bool FHalloramaPhase8StealthPerceptionTest::RunTest(const FString& Parameters)
{
	const FString Dir = PrepPhase8Dir(TEXT("phase8_ai"));
	const FString GuardPath = FPaths::Combine(Dir, TEXT("ai_guard.json"));
	FFileHelper::SaveStringToFile(TEXT(R"({
		"schema_type": "ai_behavior",
		"schema_version": "2.0.0",
		"behavior_id": "ai_guard_01",
		"archetype": "enemy",
		"initial_state": "patrol",
		"perception": {
			"sight_radius": 1000,
			"hearing_range": 600,
			"suspicion_gain_per_sec": 60,
			"suspicion_decay_per_sec": 20,
			"suspicion_threshold": 30,
			"hostile_threshold": 100,
			"pierces_disguise": false,
			"disguise_pierce_radius": 200,
			"faction_tag": "State.Disguised.Guard"
		},
		"states": [
			{ "state_id": "patrol", "transitions": [{ "target_state": "investigate", "listen_signal": "SIG_Q01_Alarm" }] },
			{ "state_id": "investigate", "on_enter_signals": ["SIG_Q01_GuardAlerted"] }
		]
	})"), *GuardPath);

	UGameInstance* GI = NewObject<UGameInstance>(GetTransientPackage());
	UHalloramaWorldStateSubsystem* WS = NewObject<UHalloramaWorldStateSubsystem>(GI);
	UHalloramaSignalBusSubsystem* SB = NewObject<UHalloramaSignalBusSubsystem>(GI);

	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false, TEXT("Phase8AIWorld"));
	AHalloramaNPCCharacter* Guard = World->SpawnActor<AHalloramaNPCCharacter>(FVector::ZeroVector, FRotator::ZeroRotator);
	TestEqual(TEXT("NPC AutoPossessAI configured"), Guard->AutoPossessAI, EAutoPossessAI::PlacedInWorldOrSpawned);
	TestTrue(TEXT("NPC AIControllerClass is HalloramaAIController"), Guard->AIControllerClass == AHalloramaAIController::StaticClass());

	FString Err;
	Guard->SetDependenciesForTest(WS, SB);
	TestTrue(FString::Printf(TEXT("Config guard (%s)"), *Err), Guard->ConfigureFromBehaviorJson(GuardPath, Err));

	// Disguise shields player outside pierce radius (500 > 200)
	WS->AddGameplayTag(FName(TEXT("State.Disguised.Guard")), TEXT("p8_test"));
	TestEqual(TEXT("Disguised player at 500cm stays Unaware"), Guard->EvaluatePerceptionStimulus(500.0f, true, 0.0f, 1.0f, WS, nullptr), EHalloramaAlertLevel::Unaware);

	// Close range (150 <= 200) pierces disguise and climbs ladder to Suspicious -> Searching -> Hostile
	TestEqual(TEXT("Close range pierces disguise -> Suspicious"), Guard->EvaluatePerceptionStimulus(150.0f, true, 0.0f, 0.6f, WS, nullptr), EHalloramaAlertLevel::Suspicious);
	TestEqual(TEXT("Continues climbing -> Hostile"), Guard->EvaluatePerceptionStimulus(150.0f, true, 0.0f, 2.0f, WS, nullptr), EHalloramaAlertLevel::Hostile);

	// Signal bus transition fires on_enter_signals
	SB->EmitSignal(TEXT("SIG_Q01_Alarm"), TEXT("test"));
	TestEqual(TEXT("Guard transitioned to investigate"), Guard->GetCurrentBehaviorState(), FString(TEXT("investigate")));
	TestEqual(TEXT("Guard emitted on_enter signal"), SB->GetSignalEmitCount(TEXT("SIG_Q01_GuardAlerted")), 1);

	World->DestroyWorld(false);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FHalloramaPhase8DialogueWheelTest,
	"Hallorama.Phase8.DialogueWheelRequirementsAndEffects",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter
)
bool FHalloramaPhase8DialogueWheelTest::RunTest(const FString& Parameters)
{
	const FString Dir = PrepPhase8Dir(TEXT("phase8_dlg"));
	FFileHelper::SaveStringToFile(TEXT(R"({
		"schema_type": "dialogue_tree",
		"schema_version": "2.0.0",
		"tree_id": "DT_Q01_Watcher",
		"speaker_entity_id": "Q01.Watcher.01",
		"start_node_id": "n1",
		"nodes": [
			{
				"node_id": "n1",
				"speaker": "Watcher",
				"text": "Who crosses the threshold?",
				"choices": [
					{
						"choice_id": "c_bluff",
						"label": "Show Guard Seal",
						"required_tags": ["State.Disguised.Guard"],
						"effects": [{ "var": "quinoxica.gate.open", "set_value": 1, "reason": "bluff" }],
						"emits_signals": ["SIG_Q01_GatePassed"],
						"next_node_id": null
					},
					{
						"choice_id": "c_stat",
						"label": "Demand Passage",
						"required_stats": [{ "stat": "trust", "op": ">=", "value": 50 }],
						"next_node_id": null
					}
				]
			}
		]
	})"), *FPaths::Combine(Dir, TEXT("dt_watcher.json")));

	UGameInstance* GI = NewObject<UGameInstance>(GetTransientPackage());
	UHalloramaWorldStateSubsystem* WS = NewObject<UHalloramaWorldStateSubsystem>(GI);
	UHalloramaSignalBusSubsystem* SB = NewObject<UHalloramaSignalBusSubsystem>(GI);
	UHalloramaDialogueSubsystem* Dlg = NewObject<UHalloramaDialogueSubsystem>(GI);
	Dlg->SetDependenciesForTest(WS, SB);

	FString Err;
	TestTrue(FString::Printf(TEXT("Load dialogue (%s)"), *Err), Dlg->LoadDialogueTreesFromDir(Dir, Err));
	TMap<FName, float> WatcherStats;
	WatcherStats.Add(FName(TEXT("trust")), 10.0f);
	Dlg->SetEntityStatsOverride(TEXT("Q01.Watcher.01"), WatcherStats);

	TestTrue(FString::Printf(TEXT("Start dialogue (%s)"), *Err), Dlg->StartDialogue(TEXT("DT_Q01_Watcher"), Err));
	TestFalse(TEXT("Bluff locked without tag"), Dlg->GetCurrentView().Choices[0].bUnlocked);
	TestFalse(TEXT("Stat choice locked with trust=10 < 50"), Dlg->GetCurrentView().Choices[1].bUnlocked);
	TestFalse(TEXT("Selecting locked choice rejected"), Dlg->SelectChoice(0, Err));

	// Grant disguise tag, restart, select bluff choice
	WS->AddGameplayTag(FName(TEXT("State.Disguised.Guard")), TEXT("p8_test"));
	TestTrue(TEXT("Restart dialogue"), Dlg->StartDialogue(TEXT("DT_Q01_Watcher"), Err));
	TestTrue(TEXT("Bluff unlocked with tag"), Dlg->GetCurrentView().Choices[0].bUnlocked);
	TestTrue(FString::Printf(TEXT("Select bluff (%s)"), *Err), Dlg->SelectChoice(0, Err));
	TestFalse(TEXT("Dialogue closed on null next_node_id"), Dlg->IsDialogueActive());
	TestEqual(TEXT("Choice WorldState effect applied"), WS->GetVar(FName(TEXT("quinoxica.gate.open"))), static_cast<uint8>(1));
	TestEqual(TEXT("Choice signal emitted"), SB->GetSignalEmitCount(TEXT("SIG_Q01_GatePassed")), 1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FHalloramaPhase8DestructionTest,
	"Hallorama.Phase8.DestructionSafeVsBreakAndNiagaraFallback",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter
)
bool FHalloramaPhase8DestructionTest::RunTest(const FString& Parameters)
{
	const FString Dir = PrepPhase8Dir(TEXT("phase8_dest"));
	FFileHelper::SaveStringToFile(TEXT(R"({
		"schema_type": "destruction_rule",
		"schema_version": "2.0.0",
		"rule_id": "DR_Q01_SealBreak",
		"target_entity_id": "Q01.Seal.01",
		"trigger": "damage",
		"threshold": 50.0,
		"result_state": 2,
		"persistence": "locked",
		"vfx_cue": "VFX_SealShatter",
		"emits_signals": ["SIG_Q01_SealBroken"]
	})"), *FPaths::Combine(Dir, TEXT("dr_seal.json")));

	FFileHelper::SaveStringToFile(TEXT(R"({
		"schema_type": "destruction_rule",
		"schema_version": "2.0.0",
		"rule_id": "DR_Q01_CrateVolatile",
		"target_entity_id": "Q01.Crate.01",
		"trigger": "ability_tag",
		"trigger_tag": "Ability.Spell.ArcBurst",
		"result_state": 2,
		"persistence": "volatile",
		"vfx_cue": "VFX_CrateWood"
	})"), *FPaths::Combine(Dir, TEXT("dr_crate.json")));

	UGameInstance* GI = NewObject<UGameInstance>(GetTransientPackage());
	UHalloramaWorldStateSubsystem* WS = NewObject<UHalloramaWorldStateSubsystem>(GI);
	UHalloramaSignalBusSubsystem* SB = NewObject<UHalloramaSignalBusSubsystem>(GI);
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false, TEXT("Phase8DestWorld"));

	// Locked destruction rule
	AHalloramaEntityActor* Seal = World->SpawnActor<AHalloramaEntityActor>(FVector::ZeroVector, FRotator::ZeroRotator);
	Seal->EntityId = TEXT("Q01.Seal.01");
	Seal->WorldVarKey = FName(TEXT("quinoxica.seal.state"));
	UHalloramaDestructionComponent* Dest = NewObject<UHalloramaDestructionComponent>(Seal);
	Dest->RegisterComponent();
	Dest->SetDependenciesForTest(WS, SB);
	FString Err;
	TestTrue(FString::Printf(TEXT("Load locked rule (%s)"), *Err), Dest->LoadRulesForEntity(Seal->EntityId, { TEXT("DR_Q01_SealBreak") }, Dir, Err));

	TestFalse(TEXT("Damage 25 < 50 stays safe"), Dest->EvaluateTrigger(TEXT("damage"), 25.0f));
	TestEqual(TEXT("Result STAYS SAFE"), Dest->GetLastEvaluationResult(), FString(TEXT("STAYS SAFE")));
	TestTrue(TEXT("Damage 60 >= 50 breaks"), Dest->EvaluateTrigger(TEXT("damage"), 60.0f));
	TestEqual(TEXT("Result BREAKS"), Dest->GetLastEvaluationResult(), FString(TEXT("BREAKS")));
	TestEqual(TEXT("WorldState mutated on locked rule"), WS->GetVar(FName(TEXT("quinoxica.seal.state"))), static_cast<uint8>(2));
	TestEqual(TEXT("VFX cue captured safely under -NullRHI"), Dest->GetLastVfxCue(), FString(TEXT("VFX_SealShatter")));
	TestEqual(TEXT("Signal emitted"), SB->GetSignalEmitCount(TEXT("SIG_Q01_SealBroken")), 1);
	TestFalse(TEXT("Locked rule ignores repeat hit"), Dest->EvaluateTrigger(TEXT("damage"), 99.0f));

	// Tightening 4: volatile rule mutates local actor state ONLY (never writes WorldState)
	AHalloramaEntityActor* Crate = World->SpawnActor<AHalloramaEntityActor>(FVector(100, 0, 0), FRotator::ZeroRotator);
	Crate->EntityId = TEXT("Q01.Crate.01");
	Crate->WorldVarKey = FName(TEXT("quinoxica.crate.state"));
	UHalloramaDestructionComponent* CrateDest = NewObject<UHalloramaDestructionComponent>(Crate);
	CrateDest->RegisterComponent();
	CrateDest->SetDependenciesForTest(WS, SB);
	TestTrue(FString::Printf(TEXT("Load volatile rule (%s)"), *Err), CrateDest->LoadRulesForEntity(Crate->EntityId, { TEXT("DR_Q01_CrateVolatile") }, Dir, Err));
	TestTrue(TEXT("Volatile breaks on ability_tag"), CrateDest->EvaluateTrigger(TEXT("ability_tag"), 0.0f, FName(TEXT("Ability.Spell.ArcBurst"))));
	TestEqual(TEXT("Crate local actor state == 2"), Crate->GetCurrentAppliedState(), static_cast<uint8>(2));
	TestEqual(TEXT("Volatile NEVER writes WorldState"), WS->GetVar(FName(TEXT("quinoxica.crate.state"))), static_cast<uint8>(0));

	World->DestroyWorld(false);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
