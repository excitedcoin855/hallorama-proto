#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "TimerManager.h"
#include "HalloramaSkyWarpSubsystem.generated.h"

class UHalloramaWorldStateSubsystem;
class UHalloramaFogControllerComponent;
class UHalloramaSaveSubsystem;
class UHalloramaDeadlineSubsystem;
class FHalloramaTraceLogger;

UENUM(BlueprintType)
enum class EHalloramaWarpPhase : uint8
{
	Idle,
	WarpingOut,
	Transitioning,
	WarpingIn
};

DECLARE_MULTICAST_DELEGATE_TwoParams(
	FOnHalloramaWarpCurtainChanged,
	float /*CurtainAlpha*/,
	EHalloramaWarpPhase /*Phase*/
);

DECLARE_MULTICAST_DELEGATE_OneParam(
	FOnHalloramaWarpAudioCue,
	FName /*CueName*/
);

/**
 * Async Sky-Warp transition controller (0.5-1.5s, timer-driven, zero Tick polling).
 * Preserves WorldState across warps and snapshots pre-warp district/transform so
 * mid-warp quicksaves safely clamp instead of failing or capturing torn state.
 */
UCLASS()
class HALLORAMAPROTO_API UHalloramaSkyWarpSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	void SetDependenciesForTest(
		UHalloramaWorldStateSubsystem* InWS,
		UHalloramaSaveSubsystem* InSS,
		UHalloramaFogControllerComponent* InFC,
		TSharedPtr<FHalloramaTraceLogger> InLogger = nullptr,
		UHalloramaDeadlineSubsystem* InDL = nullptr
	);

	bool BeginWarp(
		const FString& TargetDistrictId,
		float DurationSec = 0.8f,
		const FVector& CurrentLocation = FVector::ZeroVector,
		const FRotator& CurrentRotation = FRotator::ZeroRotator
	);

	/** Deterministic completion helper for headless Automation Tests. */
	void CompleteWarpImmediatelyForTest();

	/** Loads district_id -> ue_map_path mappings from data/districts/*.json. */
	void LoadDistrictMapPaths();

	/** Resolves district_id -> UE map path from data/districts/*.json. */
	FString GetMapPathForDistrict(const FString& DistrictId) const;

	/** Fades curtain smoothly back to 0.0 after arriving in a newly opened district map. */
	void PlayArrivalFadeIn();

	void SetOpenLevelEnabled(bool bEnable) { bOpenLevelOnComplete = bEnable; }

	bool IsWarping() const { return CurrentPhase != EHalloramaWarpPhase::Idle; }
	EHalloramaWarpPhase GetPhase() const { return CurrentPhase; }
	FString GetPreWarpDistrictId() const { return PreWarpDistrictId; }
	FVector GetPreWarpLocation() const { return PreWarpLocation; }
	FRotator GetPreWarpRotation() const { return PreWarpRotation; }
	FString GetTargetDistrictId() const { return TargetDistrictId; }

	FOnHalloramaWarpCurtainChanged OnWarpCurtainChanged;
	FOnHalloramaWarpAudioCue OnWarpAudioCue;

private:
	static bool IsLiveGameplayWorld();
	void HandleCurtainFadeStep();
	void AdvanceToTransition();
	void AdvanceToWarpingIn();
	void FinishWarp();
	UHalloramaSaveSubsystem* ResolveSaveSubsystem() const;
	UHalloramaFogControllerComponent* ResolveFogController() const;
	UHalloramaDeadlineSubsystem* ResolveDeadlineSubsystem() const;

	EHalloramaWarpPhase CurrentPhase = EHalloramaWarpPhase::Idle;
	float ActiveDurationSec = 0.8f;
	float CurtainAlpha = 0.0f;
	bool bOpenLevelOnComplete = true;
	TMap<FString, FString> DistrictMapPaths;

	FString PreWarpDistrictId = TEXT("D01");
	FVector PreWarpLocation = FVector::ZeroVector;
	FRotator PreWarpRotation = FRotator::ZeroRotator;
	FString TargetDistrictId;

	FTimerHandle WarpTimerHandle;
	FTimerHandle CurtainFadeTimerHandle;
	TWeakObjectPtr<UHalloramaWorldStateSubsystem> WorldStateOverride;
	TWeakObjectPtr<UHalloramaSaveSubsystem> SaveSubsystemOverride;
	TWeakObjectPtr<UHalloramaFogControllerComponent> FogControllerOverride;
	TWeakObjectPtr<UHalloramaDeadlineSubsystem> DeadlineOverride;
	TSharedPtr<FHalloramaTraceLogger> TraceLogger;
};
