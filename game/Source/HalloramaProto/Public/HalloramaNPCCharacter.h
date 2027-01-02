#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Character.h"
#include "HalloramaTypes.h"
#include "HalloramaNPCCharacter.generated.h"

class UHalloramaInteractableComponent;
class UHalloramaWorldStateSubsystem;
class UHalloramaSignalBusSubsystem;
class UHalloramaAttributeSet;

UENUM(BlueprintType)
enum class EHalloramaAlertLevel : uint8
{
	Unaware,
	Suspicious,
	Searching,
	Hostile
};

struct HALLORAMAPROTO_API FHalloramaAIPerceptionConfig
{
	float SightRadius = 1200.0f;
	float LoseSightRadius = 1500.0f;
	float PeripheralVisionDeg = 65.0f;
	float HearingRange = 900.0f;
	float SuspicionGainPerSec = 45.0f;
	float SuspicionDecayPerSec = 20.0f;
	float SuspicionThreshold = 30.0f;
	float HostileThreshold = 100.0f;
	bool bPiercesDisguise = false;
	float DisguisePierceRadius = 220.0f;
	FName FactionTag;
};

struct HALLORAMAPROTO_API FHalloramaAITransition
{
	FString TargetState;
	bool bHasCondition = false;
	FHalloramaVarCondition Condition;
	FString ListenSignal;
};

struct HALLORAMAPROTO_API FHalloramaAIStateDef
{
	FString StateId;
	TArray<FString> OnEnterSignals;
	FString DialogueTreeId;
	TArray<FHalloramaAITransition> Transitions;
};

DECLARE_MULTICAST_DELEGATE_TwoParams(FOnHalloramaAlertLevelChanged, const FString& /*EntityId*/, EHalloramaAlertLevel /*NewLevel*/);

/**
 * Data-driven stealth/combat NPC driven by ai_behaviors/*.json (zero Tick polling).
 * Auto-possessed by AHalloramaAIController; auto-configures [E] StartDialogue when dialogue_tree_id is set.
 */
UCLASS()
class HALLORAMAPROTO_API AHalloramaNPCCharacter : public ACharacter
{
	GENERATED_BODY()

public:
	AHalloramaNPCCharacter();

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hallorama|AI")
	FString EntityId;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hallorama|AI")
	FString BehaviorId;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hallorama|AI")
	FString DialogueTreeId;

	void SetDependenciesForTest(UHalloramaWorldStateSubsystem* InWS, UHalloramaSignalBusSubsystem* InSB);
	bool ConfigureFromBehaviorJson(const FString& BehaviorJsonPath, FString& OutError);
	void ConfigureDialogueInteract();

	/** Evaluates sight/hearing stimulus + disguise checks and updates the suspicion ladder. */
	EHalloramaAlertLevel EvaluatePerceptionStimulus(
		float Distance,
		bool bSightHit,
		float NoiseStrength,
		float DeltaSec,
		const UHalloramaWorldStateSubsystem* WS,
		const UHalloramaAttributeSet* TargetAttrs
	);

	bool TransitionToState(const FString& NewStateId, const FString& Reason);
	EHalloramaAlertLevel GetAlertLevel() const { return AlertLevel; }
	float GetSuspicionValue() const { return SuspicionValue; }
	FString GetCurrentBehaviorState() const { return CurrentStateId; }
	UHalloramaInteractableComponent* GetInteractableComponent() const { return InteractableComponent; }
	const FHalloramaAIPerceptionConfig& GetPerceptionConfig() const { return PerceptionConfig; }

	FOnHalloramaAlertLevelChanged OnAlertLevelChanged;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	void SubscribeSignalsAndVars();
	void UnsubscribeAll();
	void HandleSignalReceived(const FString& SignalId, const FString& Source, const FString& Payload);
	void HandleWorldVarChanged(FName VarKey, uint8 OldValue, uint8 NewValue, const FString& Reason);
	UHalloramaWorldStateSubsystem* ResolveWS() const;
	UHalloramaSignalBusSubsystem* ResolveSB() const;
	void SetAlertLevel(EHalloramaAlertLevel NewLevel);

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Hallorama|Interact", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UHalloramaInteractableComponent> InteractableComponent;

	FHalloramaAIPerceptionConfig PerceptionConfig;
	TMap<FString, FHalloramaAIStateDef> States;
	FString CurrentStateId;
	EHalloramaAlertLevel AlertLevel = EHalloramaAlertLevel::Unaware;
	float SuspicionValue = 0.0f;

	TArray<TPair<FString, FDelegateHandle>> SignalHandles;
	TArray<TPair<FName, FDelegateHandle>> VarHandles;
	TWeakObjectPtr<UHalloramaWorldStateSubsystem> WSOverride;
	TWeakObjectPtr<UHalloramaSignalBusSubsystem> SBOverride;
};
