#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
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

DECLARE_MULTICAST_DELEGATE_TwoParams(
	FOnHalloramaGameplayTagChanged,
	FName /*TagName*/,
	bool /*bAdded*/
);

/**
 * Single-source-of-truth runtime store for uint8 (0..255) world variables + dynamic GameplayTags.
 *
 * - One-way push loaded from active cartridge's world_vars.json (ResolveActiveDataDir()).
 * - Strictly dirty-flag subscription dispatch (zero per-frame polling).
 * - Supports legacy AB/AC/LA/SV AND arbitrary sparse dynamic FName keys (ADR-005).
 * - Canonical TSet<FName> tag store mirrored safely into FGameplayTagContainer (bErrorIfNotFound=false).
 */
UCLASS()
class HALLORAMAPROTO_API UHalloramaWorldStateSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	bool LoadDefinitionsFromFile(const FString& FilePath, FString& OutError);
	void SetTraceLogger(TSharedPtr<FHalloramaTraceLogger> InLogger);

	/** Mutates a defined or valid sparse dynamic variable; fires subscribers only on change. */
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
	static bool IsValidDynamicVarKey(FName Key);
	static bool IsValidDynamicTagName(FName TagName);

	TMap<FName, uint8> ExportDeltaState() const;
	void ApplySnapshotForLoad(const TMap<FName, uint8>& DeltaState, const FString& Reason);

	// Dynamic GameplayTag API (safe for unregistered custom cartridge tags via TSet<FName>)
	bool AddGameplayTag(FName TagName, const FString& Reason);
	bool AddGameplayTag(FGameplayTag Tag, const FString& Reason);
	bool RemoveGameplayTag(FName TagName, const FString& Reason);
	bool RemoveGameplayTag(FGameplayTag Tag, const FString& Reason);
	bool HasGameplayTag(FName TagName) const;
	bool HasGameplayTag(FGameplayTag Tag) const;
	TSet<FName> GetGameplayTagNames() const { return OwnedTagNames; }
	const FGameplayTagContainer& GetGameplayTags() const { return MirroredGameplayTags; }
	void ApplyGameplayTagsForLoad(const TSet<FName>& LoadedTagNames, const FString& Reason);
	FDelegateHandle SubscribeTagChanged(FOnHalloramaGameplayTagChanged::FDelegate Delegate);
	void UnsubscribeTagChanged(FDelegateHandle Handle);

	FDelegateHandle SubscribeVar(FName Key, FOnHalloramaVarChanged::FDelegate Delegate);
	void UnsubscribeVar(FName Key, FDelegateHandle Handle);
	FDelegateHandle SubscribeAnyVar(FOnHalloramaVarChanged::FDelegate Delegate);
	void UnsubscribeAnyVar(FDelegateHandle Handle);

	FString FormatDeltaSummary() const;

private:
	void RebuildMirroredTagContainer();
	bool ParseVariableSection(const TSharedPtr<class FJsonObject>& SectionObj, bool bRequireTwoLetters, FString& OutError);

	TMap<FName, FHalloramaVarDefinition> Definitions;
	TMap<FName, uint8> Values;
	TSet<FName> OwnedTagNames;
	FGameplayTagContainer MirroredGameplayTags;
	TMap<FName, FOnHalloramaVarChanged> KeySubscribers;
	FOnHalloramaVarChanged AnyVarChanged;
	FOnHalloramaGameplayTagChanged TagChangedDelegate;
	TSharedPtr<FHalloramaTraceLogger> TraceLogger;
};
