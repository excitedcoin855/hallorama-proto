#include "Misc/AutomationTest.h"
#include "HalloramaTypes.h"
#include "HalloramaTraceLogger.h"
#include "HalloramaWorldStateSubsystem.h"
#include "HalloramaSaveSubsystem.h"
#include "HalloramaFogControllerComponent.h"
#include "HalloramaDevCommandRouter.h"
#include "Dom/JsonObject.h"
#include "Engine/GameInstance.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	FString GetCiVerifyDir(const FString& SubName)
	{
		return FPaths::Combine(HalloramaRepoPaths::GetDefaultSaveDir(), TEXT("_ci_verify"), SubName);
	}

	void RecreateDir(const FString& Dir)
	{
		IFileManager::Get().DeleteDirectory(*Dir, false, true);
		IFileManager::Get().MakeDirectory(*Dir, true);
	}

	UHalloramaWorldStateSubsystem* CreateTestWorldState(FAutomationTestBase* Test)
	{
		UGameInstance* GI = NewObject<UGameInstance>(GetTransientPackage());
		UHalloramaWorldStateSubsystem* WS = NewObject<UHalloramaWorldStateSubsystem>(GI);
		FString Err;
		const bool bLoaded = WS->LoadDefinitionsFromFile(HalloramaRepoPaths::GetWorldVarsPath(), Err);
		Test->TestTrue(FString::Printf(TEXT("Load world_vars.json (%s)"), *Err), bLoaded);
		return WS;
	}

	UHalloramaSaveSubsystem* CreateTestSaveSubsystem(
		UHalloramaWorldStateSubsystem* WS,
		const FString& SaveDir,
		UHalloramaFogControllerComponent* FC = nullptr
	)
	{
		UObject* Outer = WS ? WS->GetOuter() : static_cast<UObject*>(NewObject<UGameInstance>(GetTransientPackage()));
		UHalloramaSaveSubsystem* SS = NewObject<UHalloramaSaveSubsystem>(Outer);
		SS->SetWorldStateOverride(WS);
		SS->SetFogController(FC);
		SS->SetSaveRootDir(SaveDir);
		SS->ResetSessionState(true);
		return SS;
	}

	TSharedPtr<FJsonObject> LoadJsonFile(const FString& Path)
	{
		FString Raw;
		if (!FFileHelper::LoadFileToString(Raw, *Path))
		{
			return nullptr;
		}
		TSharedPtr<FJsonObject> Root;
		TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Raw);
		if (!FJsonSerializer::Deserialize(Reader, Root))
		{
			return nullptr;
		}
		return Root;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FHalloramaDeltaRoundTripTest,
	"Hallorama.Phase1.DeltaRoundTrip",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter
)
bool FHalloramaDeltaRoundTripTest::RunTest(const FString& Parameters)
{
	const FString Dir = GetCiVerifyDir(TEXT("roundtrip"));
	RecreateDir(Dir);

	UHalloramaWorldStateSubsystem* WS = CreateTestWorldState(this);
	UHalloramaSaveSubsystem* SS = CreateTestSaveSubsystem(WS, Dir);

	TestEqual(TEXT("Set AB=2"), WS->SetVar(TEXT("AB"), 2, TEXT("test")), EHalloramaSetResult::Ok);
	TestEqual(TEXT("AC remains 0"), WS->GetVar(TEXT("AC")), static_cast<uint8>(0));
	SS->SetActiveTimer(TEXT("TM_D12_AriaRescue"), 123.75, true);

	FString SavePath, Err;
	FHalloramaSaveMetadata SavedMeta;
	TestTrue(FString::Printf(TEXT("SaveQuickRing (%s)"), *Err), SS->SaveQuickRing(SavePath, SavedMeta, Err));
	TestEqual(TEXT("Saved slot index is 0"), SavedMeta.SlotIndex, 0);

	TSharedPtr<FJsonObject> Json = LoadJsonFile(SavePath);
	TestTrue(TEXT("Parsed raw save JSON"), Json.IsValid());
	if (!Json.IsValid())
	{
		return false;
	}

	const TSharedPtr<FJsonObject>* WsObj = nullptr;
	TestTrue(TEXT("world_state exists"), Json->TryGetObjectField(TEXT("world_state"), WsObj) && WsObj != nullptr);
	if (WsObj)
	{
		TestTrue(TEXT("Raw disk JSON contains AB"), (*WsObj)->HasField(TEXT("AB")));
		TestEqual(TEXT("Raw disk JSON AB==2"), static_cast<int32>((*WsObj)->GetNumberField(TEXT("AB"))), 2);
		TestFalse(TEXT("Raw disk JSON omits AC (0 value)"), (*WsObj)->HasField(TEXT("AC")));
		TestFalse(TEXT("Raw disk JSON omits LA (0 value)"), (*WsObj)->HasField(TEXT("LA")));
		TestFalse(TEXT("Raw disk JSON omits SV (0 value)"), (*WsObj)->HasField(TEXT("SV")));
	}
	TestTrue(TEXT("parent_save_id is null on root save"), Json->HasTypedField<EJson::Null>(TEXT("parent_save_id")));

	// Mutate state away before reloading
	WS->SetVar(TEXT("AB"), 1, TEXT("mutate_before_reload"));
	WS->SetVar(TEXT("AC"), 2, TEXT("mutate_before_reload"));
	SS->ClearActiveTimers();

	FHalloramaSaveMetadata LoadedMeta;
	TestTrue(FString::Printf(TEXT("LoadQuickRing(0) (%s)"), *Err), SS->LoadQuickRing(0, LoadedMeta, Err));
	TestEqual(TEXT("Restored AB==2"), WS->GetVar(TEXT("AB")), static_cast<uint8>(2));
	TestEqual(TEXT("Restored AC==0"), WS->GetVar(TEXT("AC")), static_cast<uint8>(0));
	TestEqual(TEXT("Restored active timer count"), SS->GetActiveTimers().Num(), 1);
	if (SS->GetActiveTimers().Num() == 1)
	{
		TestEqual(TEXT("Restored timer remaining_sec"), SS->GetActiveTimers()[0].RemainingSec, 123.75);
		TestTrue(TEXT("Restored timer paused"), SS->GetActiveTimers()[0].bPaused);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FHalloramaDirtyFlagTest,
	"Hallorama.Phase1.DirtyFlagAndLockedPersistence",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter
)
bool FHalloramaDirtyFlagTest::RunTest(const FString& Parameters)
{
	UHalloramaWorldStateSubsystem* WS = CreateTestWorldState(this);

	int32 AbCount = 0;
	int32 AcCount = 0;
	int32 LaCount = 0;
	WS->SubscribeVar(TEXT("AB"), FOnHalloramaVarChanged::FDelegate::CreateLambda(
		[&](FName, uint8, uint8, const FString&) { ++AbCount; }));
	WS->SubscribeVar(TEXT("AC"), FOnHalloramaVarChanged::FDelegate::CreateLambda(
		[&](FName, uint8, uint8, const FString&) { ++AcCount; }));
	WS->SubscribeVar(TEXT("LA"), FOnHalloramaVarChanged::FDelegate::CreateLambda(
		[&](FName, uint8, uint8, const FString&) { ++LaCount; }));

	TestEqual(TEXT("AB 0->2 ok"), WS->SetVar(TEXT("AB"), 2, TEXT("test")), EHalloramaSetResult::Ok);
	TestEqual(TEXT("AB subscriber fired once"), AbCount, 1);
	TestEqual(TEXT("AC subscriber fired zero times"), AcCount, 0);

	TestEqual(TEXT("AB 2->2 no change"), WS->SetVar(TEXT("AB"), 2, TEXT("dup")), EHalloramaSetResult::NoChange);
	TestEqual(TEXT("AB subscriber still 1"), AbCount, 1);

	TestEqual(TEXT("AB echo allows 2->1"), WS->SetVar(TEXT("AB"), 1, TEXT("echo_flip")), EHalloramaSetResult::Ok);
	TestEqual(TEXT("AB subscriber now 2"), AbCount, 2);

	TestEqual(TEXT("LA locked 0->1 ok"), WS->SetVar(TEXT("LA"), 1, TEXT("lock_set")), EHalloramaSetResult::Ok);
	TestEqual(TEXT("LA subscriber fired once"), LaCount, 1);
	TestEqual(TEXT("LA locked 1->2 rejected"), WS->SetVar(TEXT("LA"), 2, TEXT("lock_overwrite")), EHalloramaSetResult::LockedRejected);
	TestEqual(TEXT("LA value stayed 1"), WS->GetVar(TEXT("LA")), static_cast<uint8>(1));
	TestEqual(TEXT("LA subscriber still 1"), LaCount, 1);

	TestEqual(TEXT("Unknown key rejected"), WS->SetVar(TEXT("ZZ"), 1, TEXT("bad")), EHalloramaSetResult::UnknownKey);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FHalloramaFogOverridesTest,
	"Hallorama.Phase1.FogOverridesAllOperatorsAndAuto",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter
)
bool FHalloramaFogOverridesTest::RunTest(const FString& Parameters)
{
	// Verify all 6 operators directly
	FHalloramaVarCondition C;
	C.Value = 2;
	C.Op = TEXT("=="); TestTrue(TEXT("=="), C.Evaluate(2) && !C.Evaluate(1));
	C.Op = TEXT("!="); TestTrue(TEXT("!="), C.Evaluate(1) && !C.Evaluate(2));
	C.Op = TEXT(">="); TestTrue(TEXT(">="), C.Evaluate(2) && C.Evaluate(3) && !C.Evaluate(1));
	C.Op = TEXT("<="); TestTrue(TEXT("<="), C.Evaluate(2) && C.Evaluate(1) && !C.Evaluate(3));
	C.Op = TEXT(">");  TestTrue(TEXT(">"),  C.Evaluate(3) && !C.Evaluate(2));
	C.Op = TEXT("<");  TestTrue(TEXT("<"),  C.Evaluate(1) && !C.Evaluate(2));

	// Scan real repo data/districts/*.json and index strictly by JSON district_id
	UHalloramaWorldStateSubsystem* WS = CreateTestWorldState(this);
	UHalloramaFogControllerComponent* FC = NewObject<UHalloramaFogControllerComponent>();
	TestTrue(TEXT("Init FogController from repo data/districts"), FC->InitializeController(WS, TEXT("D01")));
	TestTrue(TEXT("Contains D01"), FC->GetDistrictDefinition(TEXT("D01")) != nullptr);
	TestTrue(TEXT("Contains D12"), FC->GetDistrictDefinition(TEXT("D12")) != nullptr);
	TestEqual(TEXT("D01 base fog calm_mist"), FC->GetEffectiveFogMood(), EHalloramaFogMood::CalmMist);

	// Dirty-flag override: AB==2 triggers echo_corrupt
	WS->SetVar(TEXT("AB"), 2, TEXT("trigger_fog"));
	TestEqual(TEXT("AB==2 switches D01 fog to echo_corrupt"), FC->GetEffectiveFogMood(), EHalloramaFogMood::EchoCorrupt);

	// Manual override via DevCommandRouter, then `fog auto` restores rule-driven mood
	FString Msg;
	TestTrue(TEXT("Manual fog storm_amber"), FHalloramaDevCommandRouter::Execute(TEXT("fog storm_amber"), WS, nullptr, FC, Msg));
	TestEqual(TEXT("Fog is storm_amber manual"), FC->GetEffectiveFogMood(), EHalloramaFogMood::StormAmber);
	TestTrue(TEXT("Manual override flag active"), FC->IsManualOverrideActive());

	TestTrue(TEXT("fog auto clears manual override"), FHalloramaDevCommandRouter::Execute(TEXT("fog auto"), WS, nullptr, FC, Msg));
	TestFalse(TEXT("Manual override cleared"), FC->IsManualOverrideActive());
	TestEqual(TEXT("Fog reverted to rule-driven echo_corrupt"), FC->GetEffectiveFogMood(), EHalloramaFogMood::EchoCorrupt);

	// Verify misleading filename still indexes by JSON district_id
	const FString TempDistDir = GetCiVerifyDir(TEXT("_temp_districts"));
	RecreateDir(TempDistDir);
	const FString MisleadingJson = TEXT(R"({
		"schema_type": "district",
		"schema_version": "1.0.0",
		"district_id": "D07",
		"display_name": "Misleading Filename Test",
		"biome_tag": "test",
		"master_material": "/Game/Materials/M_Hallorama_Shared",
		"fog_mood": "calm_mist",
		"fog_overrides": [
			{ "condition": { "var": "AB", "op": ">=", "value": 1 }, "fog_mood": "storm_amber" },
			{ "condition": { "var": "AC", "op": ">",  "value": 1 }, "fog_mood": "echo_corrupt" }
		],
		"atmosphere": { "fog_density": 0.04, "fog_color_hex": "#334455", "volumetric_scattering": 2.0, "sky_tint_hex": "#667788", "ambient_intensity": 0.5 },
		"entities": [],
		"connected_districts": []
	})");
	FFileHelper::SaveStringToFile(MisleadingJson, *FPaths::Combine(TempDistDir, TEXT("totally_unrelated_name.json")));
	FString Err;
	TestTrue(TEXT("Load misleading filename dir"), FC->LoadDistrictsFromDir(TempDistDir, Err));
	TestTrue(TEXT("Indexed under JSON district_id D07"), FC->GetDistrictDefinition(TEXT("D07")) != nullptr);
	TestTrue(TEXT("SetDistrict D07"), FC->SetDistrict(TEXT("D07"), Err));
	TestEqual(TEXT("D07 fog matches AB>=1 -> storm_amber"), FC->GetEffectiveFogMood(), EHalloramaFogMood::StormAmber);
	WS->SetVar(TEXT("AC"), 2, TEXT("trigger_ac_gt_1"));
	TestEqual(TEXT("D07 fog matches AC>1 -> echo_corrupt"), FC->GetEffectiveFogMood(), EHalloramaFogMood::EchoCorrupt);
	IFileManager::Get().DeleteDirectory(*TempDistDir, false, true);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FHalloramaLineageExportTest,
	"Hallorama.Phase1.LineageExport",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter
)
bool FHalloramaLineageExportTest::RunTest(const FString& Parameters)
{
	const FString Dir = GetCiVerifyDir(TEXT("lineage"));
	RecreateDir(Dir);

	UHalloramaWorldStateSubsystem* WS = CreateTestWorldState(this);
	UHalloramaSaveSubsystem* SS = CreateTestSaveSubsystem(WS, Dir);

	FString Path, Err;
	FHalloramaSaveMetadata AnchorMeta, R0Meta, R1Meta;
	TestTrue(TEXT("Save root anchor"), SS->SaveDecisionAnchor(TEXT("anchor_lineage_01"), TEXT("Lineage Root"), Path, AnchorMeta, Err));
	TestTrue(TEXT("Anchor parent is null"), AnchorMeta.ParentSaveId.IsEmpty());

	WS->SetVar(TEXT("AB"), 1, TEXT("step_1"));
	SS->SetCurrentFogMood(EHalloramaFogMood::StormAmber);
	TestTrue(TEXT("Save ring 0"), SS->SaveQuickRing(Path, R0Meta, Err));
	TestEqual(TEXT("Ring 0 parent is anchor"), R0Meta.ParentSaveId, FString(TEXT("anchor_lineage_01")));

	WS->SetVar(TEXT("AC"), 2, TEXT("step_2"));
	SS->SetActiveTimer(TEXT("TM_D12_AriaRescue"), 88.0, false);
	TestTrue(TEXT("Save ring 1"), SS->SaveQuickRing(Path, R1Meta, Err));
	TestEqual(TEXT("Ring 1 parent is ring 0"), R1Meta.ParentSaveId, R0Meta.SaveId);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FHalloramaRingWrapTest,
	"Hallorama.Phase1.RollingRingWrapAndAnchorImmutability",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter
)
bool FHalloramaRingWrapTest::RunTest(const FString& Parameters)
{
	const FString Dir = GetCiVerifyDir(TEXT("ring_wrap"));
	RecreateDir(Dir);

	UHalloramaWorldStateSubsystem* WS = CreateTestWorldState(this);
	UHalloramaSaveSubsystem* SS = CreateTestSaveSubsystem(WS, Dir);

	FString AnchorPath, Err;
	FHalloramaSaveMetadata AnchorMeta;
	TestTrue(TEXT("Create anchor_wrap_01"), SS->SaveDecisionAnchor(TEXT("anchor_wrap_01"), TEXT("Pre-Wrap Anchor"), AnchorPath, AnchorMeta, Err));

	FString AnchorContentBefore;
	FFileHelper::LoadFileToString(AnchorContentBefore, *AnchorPath);

	// Attempting to overwrite existing Decision Anchor must fail.
	FString DupPath;
	FHalloramaSaveMetadata DupMeta;
	TestFalse(TEXT("Duplicate Decision Anchor rejected"), SS->SaveDecisionAnchor(TEXT("anchor_wrap_01"), TEXT("Overwrite"), DupPath, DupMeta, Err));

	TArray<int32> ExpectedSlots = { 0, 1, 2, 3, 4, 0, 1 };
	TSet<FString> AllIds;
	for (int32 i = 0; i < 7; ++i)
	{
		WS->SetVar(TEXT("AB"), static_cast<uint8>((i % 2) + 1), TEXT("wrap_step"));
		FString P;
		FHalloramaSaveMetadata M;
		TestTrue(FString::Printf(TEXT("Save %d (%s)"), i, *Err), SS->SaveQuickRing(P, M, Err));
		TestEqual(TEXT("Slot wraps 0..4"), M.SlotIndex, ExpectedSlots[i]);
		TestFalse(TEXT("Unique save_id"), AllIds.Contains(M.SaveId));
		AllIds.Add(M.SaveId);
	}

	TestEqual(TEXT("Next ring slot after 7 saves is 2"), SS->GetNextRingSlot(), 2);

	FString AnchorContentAfter;
	FFileHelper::LoadFileToString(AnchorContentAfter, *AnchorPath);
	TestEqual(TEXT("Decision Anchor bytes untouched"), AnchorContentAfter, AnchorContentBefore);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FHalloramaDevRouterAndTraceTest,
	"Hallorama.Phase1.DevCommandRouterAndTrace",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter
)
bool FHalloramaDevRouterAndTraceTest::RunTest(const FString& Parameters)
{
	const FString Dir = GetCiVerifyDir(TEXT("dev_router"));
	RecreateDir(Dir);

	UHalloramaWorldStateSubsystem* WS = CreateTestWorldState(this);
	UHalloramaFogControllerComponent* FC = NewObject<UHalloramaFogControllerComponent>();
	TestTrue(TEXT("Init FogController"), FC->InitializeController(WS, TEXT("D01")));
	UHalloramaSaveSubsystem* SS = CreateTestSaveSubsystem(WS, Dir, FC);

	const TSharedRef<FHalloramaTraceLogger> Logger = FHalloramaTraceLogger::GetDefault();
	FString Msg;
	TestTrue(TEXT("Batch AB=2, LA=1, SV=2"), FHalloramaDevCommandRouter::Execute(TEXT("AB=2, LA=1, SV=2"), WS, SS, FC, Msg, Logger));
	TestTrue(TEXT("fog storm_amber"), FHalloramaDevCommandRouter::Execute(TEXT("fog storm_amber"), WS, SS, FC, Msg, Logger));
	TestTrue(TEXT("timer set"), FHalloramaDevCommandRouter::Execute(TEXT("timer TM_D12_AriaRescue 95.5 true"), WS, SS, FC, Msg, Logger));
	TestTrue(TEXT("quicksave"), FHalloramaDevCommandRouter::Execute(TEXT("quicksave"), WS, SS, FC, Msg, Logger));
	TestTrue(TEXT("fog auto"), FHalloramaDevCommandRouter::Execute(TEXT("fog auto"), WS, SS, FC, Msg, Logger));
	TestTrue(TEXT("quickload 0"), FHalloramaDevCommandRouter::Execute(TEXT("quickload 0"), WS, SS, FC, Msg, Logger));
	TestTrue(TEXT("state"), FHalloramaDevCommandRouter::Execute(TEXT("state"), WS, SS, FC, Msg, Logger));

	TestEqual(TEXT("Reloaded AB==2"), WS->GetVar(TEXT("AB")), static_cast<uint8>(2));
	TestEqual(TEXT("Reloaded LA==1"), WS->GetVar(TEXT("LA")), static_cast<uint8>(1));
	TestEqual(TEXT("Reloaded SV==2"), WS->GetVar(TEXT("SV")), static_cast<uint8>(2));
	TestTrue(TEXT("runtime.jsonl created"), IFileManager::Get().FileExists(*Logger->GetLogFilePath()));
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
