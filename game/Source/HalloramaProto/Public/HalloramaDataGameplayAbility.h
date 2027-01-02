#pragma once

#include "CoreMinimal.h"
#include "Abilities/GameplayAbility.h"
#include "HalloramaTypes.h"
#include "HalloramaDataGameplayAbility.generated.h"

class UHalloramaWorldStateSubsystem;
class UHalloramaSignalBusSubsystem;
class UHalloramaAnimSequenceSubsystem;

struct HALLORAMAPROTO_API FHalloramaAbilityEffect
{
	FName VarKey;
	uint8 SetValue = 0;
	FString Reason;
};

struct HALLORAMAPROTO_API FHalloramaAbilityDefinition
{
	FString AbilityId;
	FString Kind; // gadget | spell | traversal | passive
	FString DisplayName;
	FString TargetMode = TEXT("self");
	float Range = 0.0f;
	float DashDistance = 0.0f;
	float DurationSec = 0.0f;
	FString CostResource = TEXT("focus");
	float CostAmount = 0.0f;
	double CooldownSec = 0.0;
	TArray<FName> GrantedTags;
	TArray<FName> BlockedByTags;
	TArray<FName> RemovesTags;
	TArray<FHalloramaAbilityEffect> Effects;
	TArray<FString> EmitsSignals;
	FString AnimSeqId;
	FString VfxCue;
};

/**
 * Lightweight SourceObject attached to FGameplayAbilitySpec so multiple JSON abilities
 * (gadgets, spells, traversal) coexist cleanly on one UAbilitySystemComponent.
 */
UCLASS()
class HALLORAMAPROTO_API UHalloramaAbilityDefObject : public UObject
{
	GENERATED_BODY()

public:
	FHalloramaAbilityDefinition Def;
};

/**
 * Unified data-driven UGameplayAbility executing gadgets, spells, and traversal moves
 * purely from JSON definitions attached via FGameplayAbilitySpec.SourceObject.
 */
UCLASS()
class HALLORAMAPROTO_API UHalloramaDataGameplayAbility : public UGameplayAbility
{
	GENERATED_BODY()

public:
	UHalloramaDataGameplayAbility();

	virtual bool CanActivateAbility(
		const FGameplayAbilitySpecHandle Handle,
		const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayTagContainer* SourceTags,
		const FGameplayTagContainer* TargetTags,
		FGameplayTagContainer* OptionalRelevantTags
	) const override;

	virtual void ActivateAbility(
		const FGameplayAbilitySpecHandle Handle,
		const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayAbilityActivationInfo ActivationInfo,
		const FGameplayEventData* TriggerEventData
	) override;

	static bool ExecuteDefinitionOnActor(
		UAbilitySystemComponent* ASC,
		const FHalloramaAbilityDefinition& Def,
		UHalloramaWorldStateSubsystem* WS,
		UHalloramaSignalBusSubsystem* SB,
		UHalloramaAnimSequenceSubsystem* AnimSub,
		double NowSec,
		double& InOutCooldownReadyAt,
		FString& OutFeedback
	);
};
