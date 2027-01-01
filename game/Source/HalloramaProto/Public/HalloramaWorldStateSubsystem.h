#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "HalloramaTypes.h"
#include "HalloramaWorldStateSubsystem.generated.h"

class FHalloramaTraceLogger;

DECLARE_MULTICAST_DELEGATE_FourParams(
	FOnHalloramaVarChanged,
	FName /*VarKey*/,
	uint8 /*OldValue*/,
	uint8 /*NewValue*/,
	const FString& /*Reason*/
);

/**
 * Single-source-of-truth runtime store for uint8 (0..255) world variables.
 *
 * - One-way push loaded from ../data/world_vars.json.
 * - Strictly dirty-flag subscription dispatch (zero per-frame polling).
 * - Enforces echo vs locked persistence rules.
 */
UCLASS()
class HALLORAMAPROTO_API UHalloramaWorldStateSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	/** Loads canonical variable definitions one-way from world_vars.json. */
	bool LoadDefinitionsFromFile(const FString& FilePath, FString& OutError);

	/** Overrides the trace logger (primarily for isolated automated tests). */
	void SetTraceLogger(TSharedPtr<FHalloramaTraceLogger> InLogger);

	/** Mutates a world variable, firing subscribers only when the value changes. */
	EHalloramaSetResult SetVar(
		FName Key,
		uint8 NewValue,
		const FString& Reason,
		bool bBypassLockForLoad = false
	);

	uint8 GetVar(FName Key) const;
	bool HasVar(FName Key) const;
	const FHalloramaVarDefinition* GetDefinition(FName Key) const;
	TArray<FName> GetAllVarKeys() const;

	/** Returns strictly non-zero world variables (uint8_nonzero 1..255) for delta saves. */
	TMap<FName, uint8> ExportDeltaState() const;

	/**
	 * Restores a full snapshot (defaults = 0 + non-zero deltas) bypassing locked checks.
	 * Fires dirty-flag subscribers strictly for variables whose value actually changed.
	 */
	void ApplySnapshotForLoad(const TMap<FName, uint8>& DeltaState, const FString& Reason);

	/** Subscribe to mutations of one specific 2-letter variable key. */
	FDelegateHandle SubscribeVar(FName Key, FOnHalloramaVarChanged::FDelegate Delegate);
	void UnsubscribeVar(FName Key, FDelegateHandle Handle);

	/** Wildcard observer for diagnostics / UI refresh (still strictly event-driven). */
	FDelegateHandle SubscribeAnyVar(FOnHalloramaVarChanged::FDelegate Delegate);
	void UnsubscribeAnyVar(FDelegateHandle Handle);

	/** Compact single-line summary of non-zero delta state. */
	FString FormatDeltaSummary() const;

private:
	TMap<FName, FHalloramaVarDefinition> Definitions;
	TMap<FName, uint8> Values;
	TMap<FName, FOnHalloramaVarChanged> KeySubscribers;
	FOnHalloramaVarChanged AnyVarChanged;
	TSharedPtr<FHalloramaTraceLogger> TraceLogger;
};
