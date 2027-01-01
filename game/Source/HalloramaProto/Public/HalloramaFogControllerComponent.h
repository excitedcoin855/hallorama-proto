#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "HalloramaTypes.h"
#include "HalloramaFogControllerComponent.generated.h"

class UHalloramaWorldStateSubsystem;
class FHalloramaTraceLogger;

DECLARE_MULTICAST_DELEGATE_TwoParams(
	FOnHalloramaFogMoodChanged,
	EHalloramaFogMood /*NewMood*/,
	bool /*bIsManualOverride*/
);

/**
 * Pure dirty-flag fog controller.
 *
 * - Scans all data/districts/*.json files and indexes strictly by JSON `district_id`.
 * - Subscribes only to world_var keys referenced in the active district's `fog_overrides`.
 * - Evaluates all 6 SCHEMA.json operators (==, !=, >=, <=, >, <) with zero Tick polling.
 */
UCLASS(ClassGroup = (Hallorama), meta = (BlueprintSpawnableComponent))
class HALLORAMAPROTO_API UHalloramaFogControllerComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UHalloramaFogControllerComponent();

	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	/** Scans every *.json file in DistrictsDir and indexes them by JSON `district_id`. */
	bool LoadDistrictsFromDir(const FString& DistrictsDir, FString& OutError);

	/** Binds to WorldState and loads/activates InitialDistrictId. */
	bool InitializeController(
		UHalloramaWorldStateSubsystem* InWorldState,
		const FString& InitialDistrictId,
		const FString& DistrictsDirOverride = FString()
	);

	void SetTraceLogger(TSharedPtr<FHalloramaTraceLogger> InLogger);

	bool SetDistrict(const FString& DistrictId, FString& OutError);
	FString GetCurrentDistrictId() const { return CurrentDistrictId; }
	const FHalloramaDistrictDefinition* GetDistrictDefinition(const FString& DistrictId) const;
	TArray<FString> GetLoadedDistrictIds() const;

	/** Pins a manual fog mood override (disables rule-driven mood until ClearManualFogOverride). */
	void SetManualFogMood(EHalloramaFogMood Mood);

	/** Clears manual fog override (`fog auto`) and immediately re-evaluates district rules. */
	void ClearManualFogOverride();

	bool IsManualOverrideActive() const { return bHasManualOverride; }
	EHalloramaFogMood GetEffectiveFogMood() const { return EffectiveFogMood; }

	/** Evaluates base mood + fog_overrides without mutating component state. */
	EHalloramaFogMood EvaluateRuleDrivenMood(const FString& DistrictId) const;

	FOnHalloramaFogMoodChanged OnFogMoodChanged;

private:
	void BindSubscriptionsForCurrentDistrict();
	void UnbindAllSubscriptions();
	void HandleSubscribedVarChanged(FName VarKey, uint8 OldValue, uint8 NewValue, const FString& Reason);
	void RecomputeEffectiveMood(const FString& Reason);
	void ApplyMoodToWorldFog(EHalloramaFogMood Mood);

	TWeakObjectPtr<UHalloramaWorldStateSubsystem> WorldStatePtr;
	TSharedPtr<FHalloramaTraceLogger> TraceLogger;
	TMap<FString, FHalloramaDistrictDefinition> Districts;
	TArray<TPair<FName, FDelegateHandle>> ActiveSubscriptions;

	FString CurrentDistrictId;
	bool bHasManualOverride = false;
	EHalloramaFogMood ManualMood = EHalloramaFogMood::CalmMist;
	EHalloramaFogMood EffectiveFogMood = EHalloramaFogMood::CalmMist;
};
