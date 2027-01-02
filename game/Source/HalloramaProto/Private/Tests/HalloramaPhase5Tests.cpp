#include "Misc/AutomationTest.h"
#include "HalloramaTypes.h"
#include "HalloramaTraceLogger.h"
#include "HalloramaWorldStateSubsystem.h"
#include "HalloramaSaveSubsystem.h"
#include "HalloramaFogControllerComponent.h"
#include "HalloramaSkyWarpSubsystem.h"
#include "Engine/GameInstance.h"
#include "HAL/FileManager.h"
#include "Misc/Paths.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	UHalloramaWorldStateSubsystem* CreatePhase5WorldState(FAutomationTestBase* Test)
	{
		UGameInstance* GI = NewObject<UGameInstance>(GetTransientPackage());
		UHalloramaWorldStateSubsystem* WS = NewObject<UHalloramaWorldStateSubsystem>(GI);
		FString Err;
		const bool bOk = WS->LoadDefinitionsFromFile(HalloramaRepoPaths::GetWorldVarsPath(), Err);
		Test->TestTrue(FString::Printf(TEXT("Load world_vars.json (%s)"), *Err), bOk);
		return WS;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FHalloramaPhase5AllDistrictsLoadTest,
	"Hallorama.Phase5.AllTwelveDistrictsLoadOneWay",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter
)
bool FHalloramaPhase5AllDistrictsLoadTest::RunTest(const FString& Parameters)
{
	UHalloramaWorldStateSubsystem* WS = CreatePhase5WorldState(this);
	UHalloramaFogControllerComponent* FC = NewObject<UHalloramaFogControllerComponent>();
	TestTrue(TEXT("Init FogController from data/districts"), FC->InitializeController(WS, TEXT("D01")));

	const TArray<FString> LoadedIds = FC->GetLoadedDistrictIds();
	TestEqual(TEXT("Loaded exactly 12 districts"), LoadedIds.Num(), 12);

	for (int32 i = 1; i <= 12; ++i)
	{
		const FString Id = FString::Printf(TEXT("D%02d"), i);
		TestTrue(FString::Printf(TEXT("Contains %s"), *Id), FC->GetDistrictDefinition(Id) != nullptr);
	}

	// Verify last-match wins precedence on D04, D08, D11, D12
	WS->SetVar(TEXT("AC"), 2, TEXT("p5_prec"));
	WS->SetVar(TEXT("AB"), 2, TEXT("p5_prec"));
	TestEqual(TEXT("D04 AC=2+AB=2 -> storm_amber (AB last-match)"), FC->EvaluateRuleDrivenMood(TEXT("D04")), EHalloramaFogMood::StormAmber);

	WS->SetVar(TEXT("SV"), 1, TEXT("p5_prec"));
	TestEqual(TEXT("D08 AC=2+SV=1 -> calm_mist (SV last-match)"), FC->EvaluateRuleDrivenMood(TEXT("D08")), EHalloramaFogMood::CalmMist);

	TestEqual(TEXT("D12 AB=2 -> echo_corrupt"), FC->EvaluateRuleDrivenMood(TEXT("D12")), EHalloramaFogMood::EchoCorrupt);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FHalloramaPhase5MultiHopWarpTest,
	"Hallorama.Phase5.MultiHopSkyWarpChainAndClampedSave",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter
)
bool FHalloramaPhase5MultiHopWarpTest::RunTest(const FString& Parameters)
{
	const FString SaveDir = FPaths::Combine(HalloramaRepoPaths::GetDefaultSaveDir(), TEXT("_ci_verify"), TEXT("phase5_multihop"));
	IFileManager::Get().DeleteDirectory(*SaveDir, false, true);
	IFileManager::Get().MakeDirectory(*SaveDir, true);

	UHalloramaWorldStateSubsystem* WS = CreatePhase5WorldState(this);
	UGameInstance* GI = Cast<UGameInstance>(WS->GetOuter());
	UHalloramaFogControllerComponent* FC = NewObject<UHalloramaFogControllerComponent>();
	TestTrue(TEXT("Init FogController D01"), FC->InitializeController(WS, TEXT("D01")));

	UHalloramaSaveSubsystem* SS = NewObject<UHalloramaSaveSubsystem>(GI);
	SS->SetWorldStateOverride(WS);
	SS->SetFogController(FC);
	SS->SetSaveRootDir(SaveDir);
	SS->ResetSessionState(true);

	UHalloramaSkyWarpSubsystem* SW = NewObject<UHalloramaSkyWarpSubsystem>(GI);
	SW->SetDependenciesForTest(WS, SS, FC, FHalloramaTraceLogger::GetDefault());
	SS->SetSkyWarpSubsystem(SW);

	TestEqual(TEXT("Flip AB=2 in D01"), WS->SetVar(TEXT("AB"), 2, TEXT("p5_chain")), EHalloramaSetResult::Ok);
	TestEqual(TEXT("D01 fog storm_amber"), FC->GetEffectiveFogMood(), EHalloramaFogMood::StormAmber);

	// Hop 1: D01 -> D04
	TestTrue(TEXT("Warp D01 -> D04"), SW->BeginWarp(TEXT("D04"), 0.8f, FVector(10, 20, 100), FRotator::ZeroRotator));
	SW->CompleteWarpImmediatelyForTest();
	TestEqual(TEXT("In D04"), SS->GetCurrentDistrictId(), FString(TEXT("D04")));
	TestEqual(TEXT("AB preserved"), WS->GetVar(TEXT("AB")), static_cast<uint8>(2));
	TestEqual(TEXT("D04 fog storm_amber"), FC->GetEffectiveFogMood(), EHalloramaFogMood::StormAmber);

	// Hop 2: D04 -> D08 with mid-warp save clamping check
	TestTrue(TEXT("Begin warp D04 -> D08"), SW->BeginWarp(TEXT("D08"), 0.8f, FVector(50, 60, 100), FRotator::ZeroRotator));
	FString SavePath, Err;
	FHalloramaSaveMetadata MidMeta;
	TestTrue(FString::Printf(TEXT("Save clamped mid-warp (%s)"), *Err), SS->SaveQuickRing(SavePath, MidMeta, Err));
	TestEqual(TEXT("Clamped save district is D04"), MidMeta.DistrictId, FString(TEXT("D04")));
	SW->CompleteWarpImmediatelyForTest();
	TestEqual(TEXT("In D08"), SS->GetCurrentDistrictId(), FString(TEXT("D08")));
	TestEqual(TEXT("D08 base fog echo_corrupt"), FC->GetEffectiveFogMood(), EHalloramaFogMood::EchoCorrupt);

	// Dirty-flag flip in D08: AC=2 -> storm_amber, SV=1 -> calm_mist (last-match wins)
	TestEqual(TEXT("Flip AC=2"), WS->SetVar(TEXT("AC"), 2, TEXT("p5_chain")), EHalloramaSetResult::Ok);
	TestEqual(TEXT("D08 AC=2 -> storm_amber"), FC->GetEffectiveFogMood(), EHalloramaFogMood::StormAmber);
	TestEqual(TEXT("Flip SV=1"), WS->SetVar(TEXT("SV"), 1, TEXT("p5_chain")), EHalloramaSetResult::Ok);
	TestEqual(TEXT("D08 AC=2+SV=1 -> calm_mist"), FC->GetEffectiveFogMood(), EHalloramaFogMood::CalmMist);

	// Hop 3: D08 -> D12
	TestTrue(TEXT("Begin warp D08 -> D12"), SW->BeginWarp(TEXT("D12"), 0.8f, FVector(0, 0, 100), FRotator::ZeroRotator));
	SW->CompleteWarpImmediatelyForTest();
	TestEqual(TEXT("In D12"), SS->GetCurrentDistrictId(), FString(TEXT("D12")));
	TestEqual(TEXT("D12 AB=2 -> echo_corrupt"), FC->GetEffectiveFogMood(), EHalloramaFogMood::EchoCorrupt);
	TestEqual(TEXT("SV stayed locked at 1"), WS->GetVar(TEXT("SV")), static_cast<uint8>(1));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FHalloramaPhase5BulkMutationsZeroTickTest,
	"Hallorama.Phase5.BulkStateMutationsZeroTickTrace",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter
)
bool FHalloramaPhase5BulkMutationsZeroTickTest::RunTest(const FString& Parameters)
{
	UHalloramaWorldStateSubsystem* WS = CreatePhase5WorldState(this);
	UHalloramaFogControllerComponent* FC = NewObject<UHalloramaFogControllerComponent>();
	TestTrue(TEXT("Init FogController D01"), FC->InitializeController(WS, TEXT("D01")));
	TestFalse(TEXT("FogController tick disabled"), FC->PrimaryComponentTick.bCanEverTick);

	int32 AbCallbacks = 0;
	WS->SubscribeVar(TEXT("AB"), FOnHalloramaVarChanged::FDelegate::CreateLambda(
		[&](FName, uint8, uint8, const FString&) { ++AbCallbacks; }));

	int32 ExpectedAbChanges = 0;
	for (int32 i = 0; i < 200; ++i)
	{
		const uint8 NextAb = static_cast<uint8>((i % 3));
		if (WS->SetVar(TEXT("AB"), NextAb, TEXT("p5_bulk")) == EHalloramaSetResult::Ok)
		{
			++ExpectedAbChanges;
		}
		if (i % 10 == 0)
		{
			const FString Dist = FString::Printf(TEXT("D%02d"), ((i / 10) % 12) + 1);
			FString Err;
			TestTrue(FString::Printf(TEXT("Switch to %s"), *Dist), FC->SetDistrict(Dist, Err));
		}
	}

	TestEqual(TEXT("AB subscriber count matches exact mutations"), AbCallbacks, ExpectedAbChanges);
	TestTrue(TEXT("runtime.jsonl exists"), IFileManager::Get().FileExists(*FHalloramaTraceLogger::GetDefault()->GetLogFilePath()));
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
