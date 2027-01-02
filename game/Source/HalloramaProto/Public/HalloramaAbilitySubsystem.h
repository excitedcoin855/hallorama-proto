#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "GameplayAbilitySpec.h"
#include "HalloramaDataGameplayAbility.h"
#include "HalloramaAbilitySubsystem.generated.h"

class UAbilitySystemComponent;
class UHalloramaWorldStateSubsystem;
class UHalloramaSignalBusSubsystem;
class UHalloramaAnimSequenceSubsystem;

DECLARE_MULTICAST_DELEGATE_ThreeParams(
	FOnHalloramaAbilityExecuted,
	const FString& /*AbilityId*/,
	bool /*bSuccess*/,
	const FString& /*Feedback*/
);

/**
 * Data-driven GAS Ability Box registry (zero Tick polling).
 * Loads abilities/*.json from the active cartridge and grants distinct SourceObject-backed
 * FGameplayAbilitySpec entries onto any UAbilitySystemComponent.
 */
UCLASS()
class HALLORAMAPROTO_API UHalloramaAbilitySubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	void SetDependenciesForTest(
		UHalloramaWorldStateSubsystem* InWS,
		UHalloramaSignalBusSubsystem* InSB = nullptr,
		UHalloramaAnimSequenceSubsystem* InAnim = nullptr
	);

	bool LoadAbilitiesFromDir(const FString& AbilitiesDir, FString& OutError);
	const FHalloramaAbilityDefinition* GetDefinition(const FString& AbilityId) const { return Definitions.Find(AbilityId); }

	/** Guarantees InitAbilityActorInfo(Owner, Avatar) and grants SourceObject-tagged specs. */
	void GrantAllAbilitiesToASC(UAbilitySystemComponent* ASC, AActor* OwnerActor, AActor* AvatarActor);

	bool ActivateAbilityById(UAbilitySystemComponent* ASC, const FString& AbilityId, FString& OutFeedback, double NowSecOverride = -1.0);
	bool ExecuteGrantedDef(UAbilitySystemComponent* ASC, const FHalloramaAbilityDefinition& Def, FString& OutFeedback, double NowSecOverride = -1.0);

	void SetQuickSlotAbility(int32 SlotIndex, const FString& AbilityId);
	FString GetQuickSlotAbility(int32 SlotIndex) const;
	TArray<FString> GetAllAbilityIds() const;

	FOnHalloramaAbilityExecuted OnAbilityExecuted;

private:
	UHalloramaWorldStateSubsystem* ResolveWS() const;
	UHalloramaSignalBusSubsystem* ResolveSB() const;
	UHalloramaAnimSequenceSubsystem* ResolveAnim() const;

	TMap<FString, FHalloramaAbilityDefinition> Definitions;
	TMap<FString, double> CooldownReadyAt;
	TMap<int32, FString> QuickSlots;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UHalloramaAbilityDefObject>> GrantedDefObjects;

	TWeakObjectPtr<UHalloramaWorldStateSubsystem> WSOverride;
	TWeakObjectPtr<UHalloramaSignalBusSubsystem> SBOverride;
	TWeakObjectPtr<UHalloramaAnimSequenceSubsystem> AnimOverride;
};
