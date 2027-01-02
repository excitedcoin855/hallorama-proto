#pragma once

#include "CoreMinimal.h"
#include "AIController.h"
#include "Perception/AIPerceptionTypes.h"
#include "HalloramaAIController.generated.h"

class UAIPerceptionComponent;
class UAISenseConfig_Sight;
class UAISenseConfig_Hearing;

/**
 * Event-driven AI controller owning Sight + Hearing AIPerceptionComponent (zero Tick polling).
 * Ready to bind UE 5.8 UStateTreeComponent assets without requiring external StateTree binaries.
 */
UCLASS()
class HALLORAMAPROTO_API AHalloramaAIController : public AAIController
{
	GENERATED_BODY()

public:
	AHalloramaAIController();

	void ApplyPerceptionConfig(float SightRadius, float LoseSightRadius, float PeripheralVisionDeg, float HearingRange);
	UAIPerceptionComponent* GetHalloramaPerception() const { return PerceptionComp; }

protected:
	virtual void BeginPlay() override;

private:
	UFUNCTION()
	void HandleTargetPerceptionUpdated(AActor* Actor, FAIStimulus Stimulus);

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Hallorama|AI", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UAIPerceptionComponent> PerceptionComp;

	UPROPERTY(Transient)
	TObjectPtr<UAISenseConfig_Sight> SightConfig;

	UPROPERTY(Transient)
	TObjectPtr<UAISenseConfig_Hearing> HearingConfig;
};
