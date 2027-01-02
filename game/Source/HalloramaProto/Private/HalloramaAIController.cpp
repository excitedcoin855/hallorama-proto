#include "HalloramaAIController.h"
#include "HalloramaNPCCharacter.h"
#include "Perception/AIPerceptionComponent.h"
#include "Perception/AISenseConfig_Sight.h"
#include "Perception/AISenseConfig_Hearing.h"

AHalloramaAIController::AHalloramaAIController()
{
	PrimaryActorTick.bCanEverTick = false;
	PrimaryActorTick.bStartWithTickEnabled = false;

	PerceptionComp = CreateDefaultSubobject<UAIPerceptionComponent>(TEXT("HalloramaPerception"));
	SetPerceptionComponent(*PerceptionComp);

	SightConfig = CreateDefaultSubobject<UAISenseConfig_Sight>(TEXT("SightConfig"));
	SightConfig->SightRadius = 1200.0f;
	SightConfig->LoseSightRadius = 1500.0f;
	SightConfig->PeripheralVisionAngleDegrees = 65.0f;
	SightConfig->DetectionByAffiliation.bDetectEnemies = true;
	SightConfig->DetectionByAffiliation.bDetectNeutrals = true;
	SightConfig->DetectionByAffiliation.bDetectFriendlies = true;
	PerceptionComp->ConfigureSense(*SightConfig);
	PerceptionComp->SetDominantSense(SightConfig->GetSenseImplementation());

	HearingConfig = CreateDefaultSubobject<UAISenseConfig_Hearing>(TEXT("HearingConfig"));
	HearingConfig->HearingRange = 900.0f;
	HearingConfig->DetectionByAffiliation.bDetectEnemies = true;
	HearingConfig->DetectionByAffiliation.bDetectNeutrals = true;
	HearingConfig->DetectionByAffiliation.bDetectFriendlies = true;
	PerceptionComp->ConfigureSense(*HearingConfig);
}

void AHalloramaAIController::BeginPlay()
{
	Super::BeginPlay();
	if (PerceptionComp)
	{
		PerceptionComp->OnTargetPerceptionUpdated.AddDynamic(this, &AHalloramaAIController::HandleTargetPerceptionUpdated);
	}
}

void AHalloramaAIController::ApplyPerceptionConfig(float SightRadius, float LoseSightRadius, float PeripheralVisionDeg, float HearingRange)
{
	if (!PerceptionComp)
	{
		return;
	}
	if (SightConfig)
	{
		SightConfig->SightRadius = SightRadius;
		SightConfig->LoseSightRadius = FMath::Max(SightRadius, LoseSightRadius);
		SightConfig->PeripheralVisionAngleDegrees = PeripheralVisionDeg;
		PerceptionComp->ConfigureSense(*SightConfig);
	}
	if (HearingConfig)
	{
		HearingConfig->HearingRange = HearingRange;
		PerceptionComp->ConfigureSense(*HearingConfig);
	}
	PerceptionComp->RequestStimuliListenerUpdate();
}

void AHalloramaAIController::HandleTargetPerceptionUpdated(AActor* Actor, FAIStimulus Stimulus)
{
	AHalloramaNPCCharacter* NPC = Cast<AHalloramaNPCCharacter>(GetPawn());
	if (!NPC || !Actor)
	{
		return;
	}
	const float Dist = FVector::Dist(NPC->GetActorLocation(), Actor->GetActorLocation());
	const bool bIsSight = Stimulus.Type == UAISense::GetSenseID<UAISense_Sight>();
	const float NoiseStrength = bIsSight ? 0.0f : FMath::Clamp(Stimulus.Strength, 0.1f, 1.0f);
	NPC->EvaluatePerceptionStimulus(Dist, bIsSight && Stimulus.WasSuccessfullySensed(), NoiseStrength, 0.5f, nullptr, nullptr);
}
