#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "HalloramaTypes.h"
#include "HalloramaSaveSubsystem.generated.h"

class UHalloramaWorldStateSubsystem;
class UHalloramaFogControllerComponent;
class UHalloramaSkyWarpSubsystem;
class UHalloramaDeadlineSubsystem;
class FHalloramaTraceLogger;

DECLARE_MULTICAST_DELEGATE_FourParams(
	FOnHalloramaSaveEvent,
	const FString& /*EventType*/,
	int32 /*SlotOrNegative*/,
	bool /*bClampedMidWarp*/,
	const FString& /*Message*/
);

/**
 * Atomic JSON save subsystem implementing:
 * - 5-slot rolling quicksave ring (slots 0..4, save_type="quick_ring")
 * - Immutable Decision Anchors (save_type="decision_anchor")
 * - Strictly delta-only world_state (omits all 0 values, uint8_nonzero 1..255)
 * - Atomic save.tmp write + JSON self-verification + MoveFileExW replace
 *
 * Lineage note:
 * `parent_save_id` records historical branching lineage at the moment of save.
 * Older rolling-ring slots naturally rotate off disk after 5+ quicksaves, so a
 * surviving ring save may legitimately point to an evicted historical ring save_id.
 * Decision Anchors never rotate out of the ring and remain permanently addressable.
 */
UCLASS()
class HALLORAMAPROTO_API UHalloramaSaveSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	static constexpr int32 RingSlotCount = 5;

	virtual void Initialize(FSubsystemCollectionBase& Collection) override;

	/** Overrides the root save directory (for isolated tests / _ci_verify exports). */
	void SetSaveRootDir(const FString& InSaveRootDir);
	FString GetSaveRootDir() const { return SaveRootDir; }

	/** Resets in-memory ring cursor, sequence counter, and optionally last_save_id. */
	void ResetSessionState(bool bClearLastSaveId = true);

	void SetWorldStateOverride(UHalloramaWorldStateSubsystem* InWorldState);
	void SetFogController(UHalloramaFogControllerComponent* InFogController);
	void SetSkyWarpSubsystem(UHalloramaSkyWarpSubsystem* InSkyWarp);
	void SetDeadlineSubsystem(UHalloramaDeadlineSubsystem* InDeadline);
	void SetTraceLogger(TSharedPtr<FHalloramaTraceLogger> InLogger);

	void SetCurrentDistrictId(const FString& DistrictId);
	FString GetCurrentDistrictId() const { return CurrentDistrictId; }

	void SetCurrentFogMood(EHalloramaFogMood Mood);
	EHalloramaFogMood GetCurrentFogMood() const;

	void SetActiveTimer(const FString& DeadlineId, double RemainingSec, bool bPaused);
	void ClearActiveTimers();
	const TArray<FHalloramaActiveTimer>& GetActiveTimers() const { return ActiveTimers; }

	int32 GetNextRingSlot() const { return NextRingSlot; }
	FString GetLastSaveId() const { return LastSaveId; }

	FString GetQuickRingPath(int32 SlotIndex) const;
	FString GetDecisionAnchorPath(const FString& AnchorId) const;
	FString GetRingCursorPath() const;

	bool SaveQuickRing(
		FString& OutSavePath,
		FHalloramaSaveMetadata& OutMeta,
		FString& OutError,
		const FVector& Location = FVector::ZeroVector,
		const FRotator& Rotation = FRotator::ZeroRotator
	);

	bool LoadQuickRing(int32 SlotIndex, FHalloramaSaveMetadata& OutMeta, FString& OutError);

	bool SaveDecisionAnchor(
		const FString& AnchorId,
		const FString& AnchorLabel,
		FString& OutSavePath,
		FHalloramaSaveMetadata& OutMeta,
		FString& OutError,
		const FVector& Location = FVector::ZeroVector,
		const FRotator& Rotation = FRotator::ZeroRotator
	);

	bool LoadDecisionAnchor(
		const FString& AnchorId,
		FHalloramaSaveMetadata& OutMeta,
		FString& OutError
	);

	void SetPendingRestoreTransform(const FVector& Location, const FRotator& Rotation);
	bool ConsumePendingRestoreTransform(FVector& OutLocation, FRotator& OutRotation);

	FOnHalloramaSaveEvent OnSaveEvent;

private:
	UHalloramaWorldStateSubsystem* ResolveWorldState() const;
	UHalloramaDeadlineSubsystem* ResolveDeadlineSubsystem() const;
	bool WriteSaveAtomically(
		const FString& TargetPath,
		const FHalloramaSaveMetadata& Meta,
		FString& OutError
	);
	bool WriteRingCursorAtomically(FString& OutError);
	bool LoadRingCursorIfPresent();
	bool ReadAndApplySave(const FString& Path, FHalloramaSaveMetadata& OutMeta, FString& OutError);
	static bool ValidateSerializedSaveJson(const FString& JsonText, FString& OutError);
	static bool AtomicWriteStringToFile(const FString& TargetPath, const FString& Content, FString& OutError);
	FString GenerateSaveId(const FString& Prefix);

	FString SaveRootDir;
	FString CurrentDistrictId = TEXT("D01");
	EHalloramaFogMood FallbackFogMood = EHalloramaFogMood::CalmMist;
	TArray<FHalloramaActiveTimer> ActiveTimers;

	int32 NextRingSlot = 0;
	int32 SaveSequence = 0;
	FString LastSaveId;
	bool bHasPendingRestoreTransform = false;
	FVector PendingRestoreLocation = FVector::ZeroVector;
	FRotator PendingRestoreRotation = FRotator::ZeroRotator;

	TWeakObjectPtr<UHalloramaWorldStateSubsystem> WorldStateOverride;
	TWeakObjectPtr<UHalloramaFogControllerComponent> FogControllerPtr;
	TWeakObjectPtr<UHalloramaSkyWarpSubsystem> SkyWarpPtr;
	TWeakObjectPtr<UHalloramaDeadlineSubsystem> DeadlinePtr;
	TSharedPtr<FHalloramaTraceLogger> TraceLogger;
};
