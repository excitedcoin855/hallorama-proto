#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "HalloramaTypes.h"
#include "HalloramaDestructionComponent.generated.h"

class UHalloramaWorldStateSubsystem;
class UHalloramaSignalBusSubsystem;
class AHalloramaEntityActor;

struct HALLORAMAPROTO_API FHalloramaDestructionRuleDef
{
	FString RuleId;
	FString TargetEntityId;
	FString Trigger; // damage | ability_tag | world_var | signal
	float Threshold = 0.0f;
	FName TriggerTag;
	FString TriggerSignal;
	bool bHasCondition = false;
	FHalloramaVarCondition TriggerCondition;
	uint8 ResultState = 2;
	EHalloramaPersistence Persistence = EHalloramaPersistence::Echo;
	FString VfxCue;
	FString DebrisAssetRef;
	TArray<TPair<FName, uint8>> Effects;
	TArray<FString> EmitsSignals;
};

/**
 * Data-driven destruction & Niagara VFX rule evaluator (zero Tick polling).
 * Enforces strict persistence (Tightening 4):
 * - volatile: mutates local actor state ONLY (never writes WorldState)
 * - echo:     standard WorldState mutation
 * - locked:   persists and blocks subsequent overwrite
 */
UCLASS(ClassGroup = (Hallorama), meta = (BlueprintSpawnableComponent))
class HALLORAMAPROTO_API UHalloramaDestructionComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UHalloramaDestructionComponent();

	void SetDependenciesForTest(UHalloramaWorldStateSubsystem* InWS, UHalloramaSignalBusSubsystem* InSB = nullptr);
	bool LoadRulesForEntity(const FString& EntityId, const TArray<FString>& RuleIds, const FString& RulesDir, FString& OutError);

	/** Evaluates trigger against threshold/tag/signal; returns true iff entity broke/changed state. */
	bool EvaluateTrigger(const FString& TriggerType, float Magnitude = 0.0f, FName TagName = NAME_None, const FString& SignalId = TEXT(""));

	bool IsDestroyed() const { return bRuleTriggered; }
	FString GetLastEvaluationResult() const { return LastEvalResult; }
	FString GetLastVfxCue() const { return LastVfxCue; }

protected:
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	void SubscribeTriggers();
	void UnsubscribeTriggers();
	void HandleSignal(const FString& SignalId, const FString& Source, const FString& Payload);
	void HandleWorldVar(FName VarKey, uint8 OldValue, uint8 NewValue, const FString& Reason);
	void ApplyBreakRule(const FHalloramaDestructionRuleDef& Rule);
	void TriggerNiagaraOrTraceVfx(const FHalloramaDestructionRuleDef& Rule);
	UHalloramaWorldStateSubsystem* ResolveWS() const;
	UHalloramaSignalBusSubsystem* ResolveSB() const;

	TArray<FHalloramaDestructionRuleDef> Rules;
	bool bRuleTriggered = false;
	bool bLockedBroken = false;
	FString LastEvalResult = TEXT("INTACT");
	FString LastVfxCue;

	TArray<TPair<FString, FDelegateHandle>> SignalHandles;
	TArray<TPair<FName, FDelegateHandle>> VarHandles;
	TWeakObjectPtr<UHalloramaWorldStateSubsystem> WSOverride;
	TWeakObjectPtr<UHalloramaSignalBusSubsystem> SBOverride;
};
