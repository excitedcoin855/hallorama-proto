#include "HalloramaWarpPadActor.h"
#include "HalloramaInteractableComponent.h"
#include "Components/StaticMeshComponent.h"

AHalloramaWarpPadActor::AHalloramaWarpPadActor()
{
	PrimaryActorTick.bCanEverTick = false;
	PrimaryActorTick.bStartWithTickEnabled = false;

	PadMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("PadMesh"));
	SetRootComponent(PadMesh);
	PadMesh->SetMobility(EComponentMobility::Movable);

	InteractableComponent = CreateDefaultSubobject<UHalloramaInteractableComponent>(TEXT("WarpInteractable"));
	InteractableComponent->SetupAttachment(PadMesh);
	InteractableComponent->ActionType = EHalloramaInteractAction::SkyWarp;
	InteractableComponent->bInteractionEnabled = true;
	InteractableComponent->TriggerRadius = 240.0f;
}

void AHalloramaWarpPadActor::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	SyncPadConfig();
}

void AHalloramaWarpPadActor::BeginPlay()
{
	Super::BeginPlay();
	SyncPadConfig();
}

void AHalloramaWarpPadActor::SyncPadConfig()
{
	if (!InteractableComponent)
	{
		return;
	}
	InteractableComponent->ActionType = EHalloramaInteractAction::SkyWarp;
	InteractableComponent->TargetDistrictId = TargetDistrictId;
	InteractableComponent->InteractLabel = PromptLabel;
	InteractableComponent->WarpDurationSec = WarpDurationSec;
	InteractableComponent->bInteractionEnabled = true;
	InteractableComponent->RefreshCachedPrompt();
}
