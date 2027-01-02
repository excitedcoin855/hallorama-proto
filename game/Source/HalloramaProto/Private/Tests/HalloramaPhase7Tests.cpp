#include "Misc/AutomationTest.h"
#include "HalloramaTypes.h"
#include "HalloramaTraceLogger.h"
#include "HalloramaWorldStateSubsystem.h"
#include "HalloramaSaveSubsystem.h"
#include "HalloramaSignalBusSubsystem.h"
#include "HalloramaEntityActor.h"
#include "HalloramaInteractableComponent.h"
#include "HalloramaGameMode.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FHalloramaPhase7SparseWorldStateAndTagsTest,
	"Hallorama.Phase7.DynamicSparseWorldStateAndTagsRoundTrip",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter
)
bool FHalloramaPhase7SparseWorldStateAndTagsTest::RunTest(const FString& Parameters)
{
	const FString Root = HalloramaRepoPaths::GetRepoRoot();
	const FString QuinData = FPaths::Combine(Root, TEXT("games"), TEXT("quinoxica"), TEXT("data"));
	const FString SaveDir = FPaths::Combine(HalloramaRepoPaths::GetDefaultSaveDir(), TEXT("_ci_verify"), TEXT("phase7_sparse"));
	IFileManager::Get().DeleteDirectory(*SaveDir, false, true);
	IFileManager::Get().MakeDirectory(*SaveDir, true);

	// Scoped cartridge override verifies Quinoxica loads cleanly without mutating global path state
	FHalloramaScopedDataDirOverride Scoped(QuinData);
	TestEqual(TEXT("ResolveActiveDataDir uses scoped override"), HalloramaRepoPaths::ResolveActiveDataDir(), QuinData);

	UGameInstance* GI = NewObject<UGameInstance>(GetTransientPackage());
	UHalloramaWorldStateSubsystem* WS = NewObject<UHalloramaWorldStateSubsystem>(GI);
	FString Err;
	TestTrue(FString::Printf(TEXT("Load Quinoxica world_vars.json (%s)"), *Err), WS->LoadDefinitionsFromFile(HalloramaRepoPaths::GetWorldVarsPath(), Err));
	TestTrue(TEXT("Quinoxica seeded tag present"), WS->HasGameplayTag(FName(TEXT("Story.Swavasista.Seeded"))));

	int32 DynVarCallbacks = 0;
	WS->SubscribeVar(FName(TEXT("quinoxica.shrine.awakened")), FOnHalloramaVarChanged::FDelegate::CreateLambda(
		[&](FName, uint8, uint8, const FString&) { ++DynVarCallbacks; }));

	int32 TagCallbacks = 0;
	WS->SubscribeTagChanged(FOnHalloramaGameplayTagChanged::FDelegate::CreateLambda(
		[&](FName, bool) { ++TagCallbacks; }));

	TestEqual(TEXT("Set dynamic sparse var"), WS->SetVar(FName(TEXT("quinoxica.shrine.awakened")), 3, TEXT("p7_test")), EHalloramaSetResult::Ok);
	TestEqual(TEXT("NoChange skips subscriber"), WS->SetVar(FName(TEXT("quinoxica.shrine.awakened")), 3, TEXT("p7_test")), EHalloramaSetResult::NoChange);
	TestEqual(TEXT("Dynamic var callback count == 1"), DynVarCallbacks, 1);

	TestTrue(TEXT("Add custom unregistered tag safely"), WS->AddGameplayTag(FName(TEXT("District.Q01.Awakened")), TEXT("p7_test")));
	TestFalse(TEXT("Duplicate tag add is no-op"), WS->AddGameplayTag(FName(TEXT("District.Q01.Awakened")), TEXT("p7_test")));
	TestEqual(TEXT("Tag callback count == 1"), TagCallbacks, 1);

	UHalloramaSaveSubsystem* SS = NewObject<UHalloramaSaveSubsystem>(GI);
	SS->SetWorldStateOverride(WS);
	SS->SetSaveRootDir(SaveDir);
	SS->SetCurrentDistrictId(TEXT("Q01"));
	SS->ResetSessionState(true);

	FString SavePath;
	FHalloramaSaveMetadata SavedMeta;
	TestTrue(FString::Printf(TEXT("SaveQuickRing (%s)"), *Err), SS->SaveQuickRing(SavePath, SavedMeta, Err));

	// Mutate away and reload atomically
	WS->SetVar(FName(TEXT("quinoxica.shrine.awakened")), 0, TEXT("p7_reset"));
	WS->RemoveGameplayTag(FName(TEXT("District.Q01.Awakened")), TEXT("p7_reset"));
	TestFalse(TEXT("Tag removed before load"), WS->HasGameplayTag(FName(TEXT("District.Q01.Awakened"))));

	FHalloramaSaveMetadata LoadedMeta;
	TestTrue(FString::Printf(TEXT("LoadQuickRing (%s)"), *Err), SS->LoadQuickRing(SavedMeta.SlotIndex, LoadedMeta, Err));
	TestEqual(TEXT("Restored dynamic var == 3"), WS->GetVar(FName(TEXT("quinoxica.shrine.awakened"))), static_cast<uint8>(3));
	TestTrue(TEXT("Restored custom tag intact"), WS->HasGameplayTag(FName(TEXT("District.Q01.Awakened"))));
	TestEqual(TEXT("Inferred district from L_Q01_Threshold"), AHalloramaGameMode::InferDistrictIdFromMapName(TEXT("/Game/Maps/L_Q01_Threshold")), FString(TEXT("Q01")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FHalloramaPhase7SignalBusTest,
	"Hallorama.Phase7.SignalBusCrossDistrictZeroTick",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter
)
bool FHalloramaPhase7SignalBusTest::RunTest(const FString& Parameters)
{
	UGameInstance* GI = NewObject<UGameInstance>(GetTransientPackage());
	UHalloramaSignalBusSubsystem* SB = NewObject<UHalloramaSignalBusSubsystem>(GI);
	SB->SetTraceLogger(FHalloramaTraceLogger::GetDefault());

	int32 ReceivedCount = 0;
	FString LastSource;
	const FDelegateHandle Handle = SB->SubscribeSignal(
		TEXT("SIG_Q01_ObeliskAwakened"),
		FOnHalloramaSignalEmitted::FDelegate::CreateLambda([&](const FString&, const FString& Src, const FString&) {
			++ReceivedCount;
			LastSource = Src;
		})
	);

	SB->EmitSignal(TEXT("SIG_Q01_ObeliskAwakened"), TEXT("Q01.Obelisk.01"), TEXT("{\"energy\":100}"));
	TestEqual(TEXT("Subscriber received signal"), ReceivedCount, 1);
	TestEqual(TEXT("Signal source matched"), LastSource, FString(TEXT("Q01.Obelisk.01")));
	TestEqual(TEXT("Emit count == 1"), SB->GetSignalEmitCount(TEXT("SIG_Q01_ObeliskAwakened")), 1);

	SB->UnsubscribeSignal(TEXT("SIG_Q01_ObeliskAwakened"), Handle);
	SB->EmitSignal(TEXT("SIG_Q01_ObeliskAwakened"), TEXT("Q01.Obelisk.01"));
	TestEqual(TEXT("Unsubscribed callback did not fire"), ReceivedCount, 1);
	TestEqual(TEXT("Emit count == 2"), SB->GetSignalEmitCount(TEXT("SIG_Q01_ObeliskAwakened")), 2);
	TestTrue(TEXT("runtime.jsonl exists"), IFileManager::Get().FileExists(*FHalloramaTraceLogger::GetDefault()->GetLogFilePath()));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FHalloramaPhase7DataDrivenEntityTest,
	"Hallorama.Phase7.DataDrivenEntityInteractionZeroHardcode",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter
)
bool FHalloramaPhase7DataDrivenEntityTest::RunTest(const FString& Parameters)
{
	const FString TempDir = FPaths::Combine(HalloramaRepoPaths::GetDefaultSaveDir(), TEXT("_ci_verify"), TEXT("phase7_entity"));
	IFileManager::Get().DeleteDirectory(*TempDir, false, true);
	IFileManager::Get().MakeDirectory(*TempDir, true);
	const FString EntJsonPath = FPaths::Combine(TempDir, TEXT("q01_obelisk_01.json"));

	const FString EntJson = TEXT(R"({
		"schema_type": "entity",
		"schema_version": "2.0.0",
		"entity_id": "Q01.Obelisk.01",
		"display_name": "Awakening Obelisk",
		"district_id": "Q01",
		"category": "interactable",
		"entity_kind": "prop",
		"master_material": "/Game/Materials/M_Hallorama_Shared",
		"stats": { "resonance": 42.5, "integrity": 100 },
		"destruction_rule_ids": ["DR_Q01_ObeliskShatter"],
		"gameplay_tags": ["Story.Swavasista.Seeded"],
		"states": {
			"Intact_0": { "state_value": 0, "label": "Dormant", "mesh": "assets/meshes/q01_obelisk_01_intact_0.glb" },
			"Taken_1": { "state_value": 1, "label": "Attuned", "mesh": "assets/meshes/q01_obelisk_01_taken_1.glb" },
			"Broken_2": { "state_value": 2, "label": "Shattered", "mesh": "assets/meshes/q01_obelisk_01_broken_2.glb" }
		},
		"interaction": {
			"action_type": "signal",
			"label": "Touch Obelisk",
			"target_var": "quinoxica.obelisk.state",
			"target_value": 1,
			"emit_signal_id": "SIG_Q01_ObeliskTouched"
		}
	})");
	TestTrue(TEXT("Write temp Q01 entity JSON"), FFileHelper::SaveStringToFile(EntJson, *EntJsonPath));

	UGameInstance* GI = NewObject<UGameInstance>(GetTransientPackage());
	UHalloramaWorldStateSubsystem* WS = NewObject<UHalloramaWorldStateSubsystem>(GI);
	UHalloramaSignalBusSubsystem* SB = NewObject<UHalloramaSignalBusSubsystem>(GI);

	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false, TEXT("Phase7EntityWorld"));
	TestNotNull(TEXT("Created test UWorld"), World);

	AHalloramaEntityActor* Ent = World->SpawnActor<AHalloramaEntityActor>(FVector::ZeroVector, FRotator::ZeroRotator);
	FString Err;
	TestTrue(FString::Printf(TEXT("ConfigureFromEntityJson (%s)"), *Err), Ent->ConfigureFromEntityJson(EntJsonPath, Err));
	TestEqual(TEXT("EntityKind parsed"), Ent->EntityKind, FString(TEXT("prop")));
	TestTrue(TEXT("Stat resonance parsed"), Ent->Stats.Contains(FName(TEXT("resonance"))));
	TestEqual(TEXT("DestructionRuleIds count == 1"), Ent->DestructionRuleIds.Num(), 1);
	TestTrue(TEXT("Interaction enabled via JSON"), Ent->GetInteractableComponent()->bInteractionEnabled);
	TestTrue(TEXT("Prompt contains Touch Obelisk"), Ent->GetInteractableComponent()->GetPromptText().Contains(TEXT("Touch Obelisk")));

	Ent->GetInteractableComponent()->SetDependenciesForTest(WS, nullptr, nullptr, nullptr, SB);
	int32 SigHits = 0;
	SB->SubscribeSignal(TEXT("SIG_Q01_ObeliskTouched"), FOnHalloramaSignalEmitted::FDelegate::CreateLambda(
		[&](const FString&, const FString&, const FString&) { ++SigHits; }));

	FString Feedback;
	TestTrue(TEXT("Execute data-driven interact"), Ent->GetInteractableComponent()->ExecuteInteract(nullptr, Feedback));
	TestEqual(TEXT("Dynamic var set == 1"), WS->GetVar(FName(TEXT("quinoxica.obelisk.state"))), static_cast<uint8>(1));
	TestEqual(TEXT("Signal bus fired once"), SigHits, 1);

	World->DestroyWorld(false);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
