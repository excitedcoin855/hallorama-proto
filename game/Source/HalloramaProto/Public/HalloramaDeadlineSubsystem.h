#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "TimerManager.h"
#include "HalloramaTypes.h"
#include "HalloramaDeadlineSubsystem.generated.h"

class UHalloramaWorldStateSubsystem;
class FHalloramaTraceLogger;

UENUM(BlueprintType)
enum class EHalloramaDifficultyMode : uint8
{
	Normal,  // 1.0x drain
	Relaxed, // 1.5x time budget (drains at 1 / 1.5)
	NoFail   // Countdown never triggers failure expiry
};

struct HALLORAMAPROTO_API FHalloramaDeadlineEffect
{
	FName VarKey;
	uint8 SetValue = 0;
	FString Reason;
};

struct HALLORAMAPROTO_API FHalloramaDeadlineDefinition
{
	FString DeadlineId;
	FString MissionId;
	double DurationSec = 180.0;
	bool bPauseInCutscene = true;
	bool bIncludeTeleportTravel = true;
	bool bHasSuccessCondition = false;
	FHalloramaVarCondition SuccessCondition;
	FString FallbackRule; // EMPTY | FALLEN_BEACON | RIVAL_SOLO
	FString FallbackDescription;
	FString FallbackCutsceneId;
	FString FallbackSpawnEntityId;
	TArray<FHalloramaDeadlineEffect> FallbackEffects;
};

struct HALLORAMAPROTO_API FHalloramaActiveDeadlineState
{
	FString DeadlineId;
	double RemainingSec = 0.0;
	bool bPaused = false;
	FTimerHandle ExpiryTimerHandle;
	FDelegateHandle SuccessSubHandle;
};

DECLARE_MULTICAST_DELEGATE_FiveParams(
	FOnHalloramaDeadlineStateChanged,
	const FString& /*DeadlineId*/,
	bool /*bActive*/,
	double /*RemainingSec*/,
	bool /*bPaused*/,
	EHalloramaDifficultyMode /*DifficultyMode*/
);

/**
 * Two-clock T_m Mission Deadline runtime (zero Tick polling).
 *
 * - Loads deadlines one-way from ../data/missions/*.json.
 * - Uses FTimerHandle for real-time expiry and AdvanceTimer() for deterministic tests.
 * - Always snapshots live remaining time from FTimerManager before pause, save, or
 *   difficulty change.
 * - Re-registers dirty-flag success_condition subscriptions cleanly on save reload.
 */
UCLASS()
class HALLORAMAPROTO_API UHalloramaDeadlineSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	bool LoadMissionsFromDir(const FString& MissionsDir, FString& OutError);
	void SetDependenciesForTest(
		UHalloramaWorldStateSubsystem* InWS,
		TSharedPtr<FHalloramaTraceLogger> InLogger = nullptr
	);

	bool StartDeadline(const FString& DeadlineId, FString& OutError);
	bool AdvanceTimer(const FString& DeadlineId, double DeltaSec, FString& OutError);
	bool CancelDeadline(const FString& DeadlineId, const FString& Reason);

	void SetDifficultyMode(EHalloramaDifficultyMode Mode);
	EHalloramaDifficultyMode GetDifficultyMode() const { return DifficultyMode; }
	double GetDrainRate() const;

	void SetInCutscene(bool bNowInCutscene);
	bool IsInCutscene() const { return bInCutscene; }

	/**
	 * Applies warp elapsed duration strictly to active deadlines with
	 * include_teleport_travel == true (and not paused in cutscene).
	 */
	void NotifyTeleportWarpElapsed(double WarpDurationSec);

	bool IsDeadlineActive(const FString& DeadlineId) const;
	double GetRemainingSec(const FString& DeadlineId) const;
	bool IsDeadlinePaused(const FString& DeadlineId) const;
	const FHalloramaDeadlineDefinition* GetDefinition(const FString& DeadlineId) const;

	/** Snapshots live remaining_sec from FTimerManager for atomic quicksave serialization. */
	TArray<FHalloramaActiveTimer> ExportActiveTimersForSave();

	/** Restores exact remaining_sec/paused state and re-registers dirty-flag subscriptions. */
	void RestoreActiveTimersFromLoad(const TArray<FHalloramaActiveTimer>& Timers);

	void ClearAllActiveDeadlines();

	/** Returns primary active deadline snapshot for pure-Slate HUD display. */
	bool GetPrimaryActiveDeadline(FString& OutDeadlineId, double& OutRemainingSec, double& OutDurationSec, bool& OutPaused);

	FOnHalloramaDeadlineStateChanged OnDeadlineStateChanged;

private:
	static bool IsLiveGameplayWorld();
	void RefreshDisplayHeartbeatTimer();
	void HandleDisplayHeartbeat();
	void BroadcastPrimaryDeadlineState();
	UHalloramaWorldStateSubsystem* ResolveWorldState() const;
	void SnapshotLiveRemaining(FHalloramaActiveDeadlineState& State);
	void ScheduleOrClearTimer(FHalloramaActiveDeadlineState& State);
	bool ShouldBePaused(const FHalloramaDeadlineDefinition& Def) const;
	void BindSuccessSubscription(FHalloramaActiveDeadlineState& State, const FHalloramaDeadlineDefinition& Def);
	void UnbindSuccessSubscription(FHalloramaActiveDeadlineState& State, const FHalloramaDeadlineDefinition& Def);
	void HandleSuccessVarChanged(FName VarKey, uint8 OldValue, uint8 NewValue, const FString& Reason);
	void HandleDeadlineExpired(FString DeadlineId);
	void ExecuteExpiry(const FString& DeadlineId);

	TMap<FString, FHalloramaDeadlineDefinition> Definitions;
	TMap<FString, FHalloramaActiveDeadlineState> ActiveDeadlines;

	EHalloramaDifficultyMode DifficultyMode = EHalloramaDifficultyMode::Normal;
	bool bInCutscene = false;
	FTimerHandle DisplayHeartbeatHandle;

	TWeakObjectPtr<UHalloramaWorldStateSubsystem> WorldStateOverride;
	TSharedPtr<FHalloramaTraceLogger> TraceLogger;
};
