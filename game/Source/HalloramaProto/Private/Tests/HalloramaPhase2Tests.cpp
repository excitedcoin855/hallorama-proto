#include "Misc/AutomationTest.h"
#include "HalloramaTypes.h"
#include "HalloramaTraceLogger.h"
#include "HalloramaWorldStateSubsystem.h"
#include "HalloramaSaveSubsystem.h"
#include "HalloramaFogControllerComponent.h"
#include "HalloramaEntityActor.h"
#include "HalloramaSkyWarpSubsystem.h"
#include "HalloramaDevCommandRouter.h"
#include "Components/StaticMeshComponent.h"
#include "Dom/JsonObject.h"
#include "Engine/GameInstance.h"
#include "Engine/StaticMesh.h"
#include "HAL/FileManager.h"
#include "Materials/MaterialInterface.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	FString GetP2CiDir(const FString& SubName)
	{
		return FPaths::Combine(HalloramaRepoPaths::GetDefaultSaveDir(), TEXT("_ci_verify"), SubName);
	}

	void P2RecreateDir(const FString& Dir)
	{
		IFileManager::Get().DeleteDirectory(*Dir, false, true);
		IFileManager::Get().MakeDirectory(*Dir, true);
	}

	TSharedPtr<FJsonObject> P2LoadJson(const FString& Path)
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
	FHalloramaEntityThreeStateSwapTest,
	"Hallorama.Phase2.EntityActorThreeStateSwap",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter
)
bool FHalloramaEntityThreeStateSwapTest::RunTest(const FString& Parameters)
{
	UGameInstance* GI = NewObject<UGameInstance>(GetTransientPackage());
	UHalloramaWorldStateSubsystem* WS = NewObject<UHalloramaWorldStateSubsystem>(GI);
	FString Err;
	TestTrue(TEXT("Load world_vars.json"), WS->LoadDefinitionsFromFile(HalloramaRepoPaths::GetWorldVarsPath(), Err));

	AHalloramaEntityActor* Actor = NewObject<AHalloramaEntityActor>(GetTransientPackage());
	const FString EntityPath = FPaths::Combine(HalloramaRepoPaths::GetRepoRoot(), TEXT("data"), TEXT("entities"), TEXT("d01_power_core_01.json"));
	TestTrue(FString::Printf(TEXT("Configure entity from JSON (%s)"), *Err), Actor->ConfigureFromEntityJson(EntityPath, Err));
	TestEqual(TEXT("EntityId loaded"), Actor->EntityId, FString(TEXT("D01.PowerCore.01")));
	TestEqual(TEXT("WorldVarKey is AB"), Actor->WorldVarKey, FName(TEXT("AB")));
	TestTrue(TEXT("State 0 mesh loaded"), Actor->StateVisuals[0].Mesh != nullptr);
	TestTrue(TEXT("State 1 mesh loaded"), Actor->StateVisuals[1].Mesh != nullptr);
	TestTrue(TEXT("State 2 mesh loaded"), Actor->StateVisuals[2].Mesh != nullptr);
	TestTrue(TEXT("State 0 MI loaded"), Actor->StateVisuals[0].Material != nullptr);
	TestTrue(TEXT("State 1 MI loaded"), Actor->StateVisuals[1].Material != nullptr);
	TestTrue(TEXT("State 2 MI loaded"), Actor->StateVisuals[2].Material != nullptr);

	Actor->BindWorldState(WS);
	TestEqual(TEXT("Initial state is 0"), Actor->GetCurrentAppliedState(), static_cast<uint8>(0));
	TestEqual(TEXT("Initial swap count is 1"), Actor->GetSwapCount(), 1);
	TestEqual(TEXT("Mesh matches Intact_0"), Actor->GetMeshComponent()->GetStaticMesh().Get(), Actor->StateVisuals[0].Mesh.Get());
	TestEqual(TEXT("MI matches Intact_0"), Actor->GetMeshComponent()->GetMaterial(0), Actor->StateVisuals[0].Material.Get());

	WS->SetVar(TEXT("AB"), 1, TEXT("take_core"));
	TestEqual(TEXT("State swapped to 1"), Actor->GetCurrentAppliedState(), static_cast<uint8>(1));
	TestEqual(TEXT("Mesh matches Taken_1"), Actor->GetMeshComponent()->GetStaticMesh().Get(), Actor->StateVisuals[1].Mesh.Get());
	TestEqual(TEXT("MI matches Taken_1"), Actor->GetMeshComponent()->GetMaterial(0), Actor->StateVisuals[1].Material.Get());

	WS->SetVar(TEXT("AB"), 2, TEXT("destroy_core"));
	TestEqual(TEXT("State swapped to 2"), Actor->GetCurrentAppliedState(), static_cast<uint8>(2));
	TestEqual(TEXT("Mesh matches Broken_2"), Actor->GetMeshComponent()->GetStaticMesh().Get(), Actor->StateVisuals[2].Mesh.Get());
	TestEqual(TEXT("MI matches Broken_2"), Actor->GetMeshComponent()->GetMaterial(0), Actor->StateVisuals[2].Material.Get());
	TestEqual(TEXT("Swap count is 3"), Actor->GetSwapCount(), 3);

	// Duplicate AB=2 must NOT trigger redundant swap
	WS->SetVar(TEXT("AB"), 2, TEXT("duplicate_set"));
	TestEqual(TEXT("Duplicate AB=2 leaves swap count at 3"), Actor->GetSwapCount(), 3);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FHalloramaEntityAndFogIntegrationTest,
	"Hallorama.Phase2.EntityAndFogDirtyFlagIntegration",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter
)
bool FHalloramaEntityAndFogIntegrationTest::RunTest(const FString& Parameters)
{
	UGameInstance* GI = NewObject<UGameInstance>(GetTransientPackage());
	UHalloramaWorldStateSubsystem* WS = NewObject<UHalloramaWorldStateSubsystem>(GI);
	FString Err;
	TestTrue(TEXT("Load world_vars.json"), WS->LoadDefinitionsFromFile(HalloramaRepoPaths::GetWorldVarsPath(), Err));

	UHalloramaFogControllerComponent* FC = NewObject<UHalloramaFogControllerComponent>(GetTransientPackage());
	TestTrue(TEXT("Init FogController D01"), FC->InitializeController(WS, TEXT("D01")));
	TestEqual(TEXT("Initial fog calm_mist"), FC->GetEffectiveFogMood(), EHalloramaFogMood::CalmMist);

	AHalloramaEntityActor* Actor = NewObject<AHalloramaEntityActor>(GetTransientPackage());
	const FString EntityPath = FPaths::Combine(HalloramaRepoPaths::GetRepoRoot(), TEXT("data"), TEXT("entities"), TEXT("d01_power_core_01.json"));
	TestTrue(TEXT("Configure entity"), Actor->ConfigureFromEntityJson(EntityPath, Err));
	Actor->BindWorldState(WS);

	// Single dirty-flag flip AB=2 updates BOTH entity (Broken_2) AND volumetric fog (storm_amber)
	WS->SetVar(TEXT("AB"), 2, TEXT("p2_integration"));
	TestEqual(TEXT("Entity flipped to Broken_2"), Actor->GetCurrentAppliedState(), static_cast<uint8>(2));
	TestEqual(TEXT("Fog flipped calm_mist -> storm_amber"), FC->GetEffectiveFogMood(), EHalloramaFogMood::StormAmber);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FHalloramaSkyWarpClampTest,
	"Hallorama.Phase2.SkyWarpPreservesStateAndClampsSave",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter
)
bool FHalloramaSkyWarpClampTest::RunTest(const FString& Parameters)
{
	const FString Dir = GetP2CiDir(TEXT("sky_warp"));
	P2RecreateDir(Dir);

	UGameInstance* GI = NewObject<UGameInstance>(GetTransientPackage());
	UHalloramaWorldStateSubsystem* WS = NewObject<UHalloramaWorldStateSubsystem>(GI);
	FString Err;
	TestTrue(TEXT("Load world_vars.json"), WS->LoadDefinitionsFromFile(HalloramaRepoPaths::GetWorldVarsPath(), Err));

	UHalloramaFogControllerComponent* FC = NewObject<UHalloramaFogControllerComponent>(GetTransientPackage());
	TestTrue(TEXT("Init FogController D01"), FC->InitializeController(WS, TEXT("D01")));

	UHalloramaSaveSubsystem* SS = NewObject<UHalloramaSaveSubsystem>(GI);
	SS->SetWorldStateOverride(WS);
	SS->SetFogController(FC);
	SS->SetSaveRootDir(Dir);
	SS->ResetSessionState(true);
	SS->SetCurrentDistrictId(TEXT("D01"));

	UHalloramaSkyWarpSubsystem* SW = NewObject<UHalloramaSkyWarpSubsystem>(GI);
	SW->SetDependenciesForTest(WS, SS, FC);
	SS->SetSkyWarpSubsystem(SW);

	// Seed rich world state that must survive Sky-Warp untouched
	WS->SetVar(TEXT("AB"), 1, TEXT("pre_warp"));
	WS->SetVar(TEXT("AC"), 2, TEXT("pre_warp"));
	WS->SetVar(TEXT("LA"), 1, TEXT("pre_warp"));
	WS->SetVar(TEXT("SV"), 1, TEXT("pre_warp"));

	const FVector PreLoc(120.0, -45.0, 100.0);
	const FRotator PreRot(0.0, 90.0, 0.0);
	TestTrue(TEXT("BeginWarp D12"), SW->BeginWarp(TEXT("D12"), 0.8f, PreLoc, PreRot));
	TestTrue(TEXT("SkyWarp is warping"), SW->IsWarping());

	// Mid-warp quicksave must SUCCEED and clamp to pre-warp D01 + PreLoc/PreRot
	FString SavePath;
	FHalloramaSaveMetadata MidMeta;
	const FVector BogusMidWarpLoc(9999.0, 9999.0, 9999.0);
	TestTrue(FString::Printf(TEXT("Mid-warp SaveQuickRing succeeds (%s)"), *Err), SS->SaveQuickRing(SavePath, MidMeta, Err, BogusMidWarpLoc, FRotator(45.0, 0.0, 0.0)));
	TestEqual(TEXT("Clamped district is pre-warp D01"), MidMeta.DistrictId, FString(TEXT("D01")));
	TestTrue(TEXT("Clamped location equals PreLoc"), MidMeta.Location.Equals(PreLoc, 0.01));
	TestTrue(TEXT("Clamped rotation equals PreRot"), MidMeta.Rotation.Equals(PreRot, 0.01));

	// Confirm raw JSON reflects clamped pre-warp D01 + preserved delta world_state
	TSharedPtr<FJsonObject> Json = P2LoadJson(SavePath);
	TestTrue(TEXT("Clamped save JSON parsed"), Json.IsValid());
	if (Json.IsValid())
	{
		TestEqual(TEXT("Disk district_id clamped to D01"), Json->GetStringField(TEXT("district_id")), FString(TEXT("D01")));
	}

	// Confirm save_clamped_mid_warp event was logged to runtime.jsonl
	FString LogContent;
	TestTrue(TEXT("runtime.jsonl readable"), FFileHelper::LoadFileToString(LogContent, *HalloramaRepoPaths::GetRuntimeLogPath()));
	TestTrue(TEXT("save_clamped_mid_warp event logged"), LogContent.Contains(TEXT("save_clamped_mid_warp")));

	// Complete warp -> district updates to D12 while all WorldState vars stay preserved
	SW->CompleteWarpImmediatelyForTest();
	TestFalse(TEXT("Warp completed"), SW->IsWarping());
	TestEqual(TEXT("Arrived district D12"), SS->GetCurrentDistrictId(), FString(TEXT("D12")));
	TestEqual(TEXT("FogController arrived D12"), FC->GetCurrentDistrictId(), FString(TEXT("D12")));
	TestEqual(TEXT("Preserved AB==1"), WS->GetVar(TEXT("AB")), static_cast<uint8>(1));
	TestEqual(TEXT("Preserved AC==2"), WS->GetVar(TEXT("AC")), static_cast<uint8>(2));
	TestEqual(TEXT("Preserved LA==1"), WS->GetVar(TEXT("LA")), static_cast<uint8>(1));
	TestEqual(TEXT("Preserved SV==1"), WS->GetVar(TEXT("SV")), static_cast<uint8>(1));
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
