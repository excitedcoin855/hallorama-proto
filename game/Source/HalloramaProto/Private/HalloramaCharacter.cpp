#include "HalloramaCharacter.h"
#include "HalloramaInteractableComponent.h"
#include "HalloramaAttributeSet.h"
#include "HalloramaAbilitySubsystem.h"
#include "HalloramaFluidTraversalComponent.h"
#include "AbilitySystemComponent.h"
#include "Camera/CameraComponent.h"
#include "Components/CapsuleComponent.h"
#include "Engine/GameInstance.h"
#include "GameFramework/CharacterMovementComponent.h"

AHalloramaCharacter::AHalloramaCharacter()
{
	PrimaryActorTick.bCanEverTick = false;
	PrimaryActorTick.bStartWithTickEnabled = false;

	bUseControllerRotationYaw = true;
	bUseControllerRotationPitch = false;
	bUseControllerRotationRoll = false;

	FirstPersonCamera = CreateDefaultSubobject<UCameraComponent>(TEXT("FirstPersonCamera"));
	FirstPersonCamera->SetupAttachment(GetCapsuleComponent());
	FirstPersonCamera->SetRelativeLocation(FVector(0.0f, 0.0f, 64.0f));
	FirstPersonCamera->bUsePawnControlRotation = true;

	AbilitySystemComponent = CreateDefaultSubobject<UAbilitySystemComponent>(TEXT("HalloramaASC"));
	AttributeSet = CreateDefaultSubobject<UHalloramaAttributeSet>(TEXT("HalloramaAttributes"));
	FluidTraversal = CreateDefaultSubobject<UHalloramaFluidTraversalComponent>(TEXT("HalloramaFluidTraversal"));

	if (UCharacterMovementComponent* Move = GetCharacterMovement())
	{
		Move->MaxWalkSpeed = 480.0f;
		Move->MaxWalkSpeedCrouched = 260.0f;
		Move->JumpZVelocity = 460.0f;
		Move->GroundFriction = 8.0f;
		Move->BrakingDecelerationWalking = 2048.0f;
		Move->GetNavAgentPropertiesRef().bCanCrouch = true;
	}
}

void AHalloramaCharacter::BeginPlay()
{
	Super::BeginPlay();
	if (AbilitySystemComponent)
	{
		AbilitySystemComponent->InitAbilityActorInfo(this, this);
		if (UGameInstance* GI = GetGameInstance())
		{
			if (UHalloramaAbilitySubsystem* AS = GI->GetSubsystem<UHalloramaAbilitySubsystem>())
			{
				AS->GrantAllAbilitiesToASC(AbilitySystemComponent, this, this);
			}
		}
	}
	if (UCapsuleComponent* Cap = GetCapsuleComponent())
	{
		Cap->OnComponentBeginOverlap.AddDynamic(this, &AHalloramaCharacter::HandleCapsuleBeginOverlap);
		Cap->OnComponentEndOverlap.AddDynamic(this, &AHalloramaCharacter::HandleCapsuleEndOverlap);
	}
}

void AHalloramaCharacter::HandleMoveInput(const FVector2D& MoveAxis)
{
	if (!Controller || MoveAxis.IsNearlyZero())
	{
		return;
	}
	const FRotator YawRot(0.0f, Controller->GetControlRotation().Yaw, 0.0f);
	const FVector Forward = FRotationMatrix(YawRot).GetUnitAxis(EAxis::X);
	const FVector Right = FRotationMatrix(YawRot).GetUnitAxis(EAxis::Y);
	AddMovementInput(Forward, MoveAxis.Y);
	AddMovementInput(Right, MoveAxis.X);
}

void AHalloramaCharacter::HandleLookInput(const FVector2D& LookAxis)
{
	AddControllerYawInput(LookAxis.X);
	AddControllerPitchInput(LookAxis.Y);
}

void AHalloramaCharacter::HandleSprintStart()
{
	bIsSprinting = true;
	if (!bWantsCrouch)
	{
		if (UCharacterMovementComponent* Move = GetCharacterMovement())
		{
			Move->MaxWalkSpeed = 760.0f;
		}
	}
}

void AHalloramaCharacter::HandleSprintStop()
{
	bIsSprinting = false;
	if (UCharacterMovementComponent* Move = GetCharacterMovement())
	{
		Move->MaxWalkSpeed = 480.0f;
	}
}

void AHalloramaCharacter::HandleCrouchToggle()
{
	bWantsCrouch = !bWantsCrouch;
	if (bWantsCrouch)
	{
		Crouch();
		if (UCharacterMovementComponent* Move = GetCharacterMovement())
		{
			Move->MaxWalkSpeed = 260.0f;
		}
	}
	else
	{
		UnCrouch();
		if (UCharacterMovementComponent* Move = GetCharacterMovement())
		{
			Move->MaxWalkSpeed = bIsSprinting ? 760.0f : 480.0f;
		}
	}
	OnStanceChanged.Broadcast(bWantsCrouch);
}

void AHalloramaCharacter::HandleJumpAction()
{
	if (bWantsCrouch)
	{
		HandleCrouchToggle();
	}
	Jump();
}

void AHalloramaCharacter::RegisterOverlappingInteractable(UHalloramaInteractableComponent* Interactable)
{
	if (!Interactable)
	{
		return;
	}
	OverlappingInteractables.AddUnique(Interactable);
	RefreshInteractFocus();
}

void AHalloramaCharacter::UnregisterOverlappingInteractable(UHalloramaInteractableComponent* Interactable)
{
	OverlappingInteractables.Remove(Interactable);
	RefreshInteractFocus();
}

void AHalloramaCharacter::RefreshInteractFocus()
{
	const FVector MyLoc = GetActorLocation();
	UHalloramaInteractableComponent* Best = nullptr;
	double BestDistSq = TNumericLimits<double>::Max();

	for (int32 i = OverlappingInteractables.Num() - 1; i >= 0; --i)
	{
		UHalloramaInteractableComponent* Comp = OverlappingInteractables[i].Get();
		if (!Comp)
		{
			OverlappingInteractables.RemoveAt(i);
			continue;
		}
		if (!Comp->CanInteract())
		{
			continue;
		}
		const double DistSq = FVector::DistSquared(MyLoc, Comp->GetComponentLocation());
		if (DistSq < BestDistSq || (FMath::IsNearlyEqual(DistSq, BestDistSq) && Comp->GetName() < (Best ? Best->GetName() : FString())))
		{
			BestDistSq = DistSq;
			Best = Comp;
		}
	}

	FocusedInteractable = Best;
	OnInteractFocusChanged.Broadcast(GetFocusedPromptText());
}

FString AHalloramaCharacter::GetFocusedPromptText() const
{
	if (const UHalloramaInteractableComponent* Comp = FocusedInteractable.Get())
	{
		return Comp->GetPromptText();
	}
	return FString();
}

bool AHalloramaCharacter::HandleInteractAction(FString& OutFeedback)
{
	UHalloramaInteractableComponent* Comp = FocusedInteractable.Get();
	if (!Comp)
	{
		OutFeedback = TEXT("Nothing to interact with");
		return false;
	}
	const bool bOk = Comp->ExecuteInteract(this, OutFeedback);
	// Deterministic focus & prompt refresh immediately after state mutation
	RefreshInteractFocus();
	return bOk;
}

bool AHalloramaCharacter::ActivateQuickSlot(int32 SlotIndex, FString& OutFeedback)
{
	if (!AbilitySystemComponent)
	{
		OutFeedback = TEXT("ASC missing");
		return false;
	}
	if (UGameInstance* GI = GetGameInstance())
	{
		if (UHalloramaAbilitySubsystem* AS = GI->GetSubsystem<UHalloramaAbilitySubsystem>())
		{
			const FString AbilityId = AS->GetQuickSlotAbility(SlotIndex);
			if (AbilityId.IsEmpty())
			{
				OutFeedback = FString::Printf(TEXT("Quick-slot %d empty"), SlotIndex + 1);
				return false;
			}
			return AS->ActivateAbilityById(AbilitySystemComponent, AbilityId, OutFeedback);
		}
	}
	OutFeedback = TEXT("AbilitySubsystem unavailable");
	return false;
}

bool AHalloramaCharacter::TriggerDash(FString& OutFeedback)
{
	if (FluidTraversal && FluidTraversal->ExecuteDashImpulse(GetActorForwardVector(), 450.0f, 0.18f))
	{
		OutFeedback = TEXT("Dash");
		return true;
	}
	OutFeedback = TEXT("Dash unavailable");
	return false;
}

void AHalloramaCharacter::HandleCapsuleBeginOverlap(
	UPrimitiveComponent*,
	AActor* OtherActor,
	UPrimitiveComponent*,
	int32,
	bool,
	const FHitResult&
)
{
	if (!OtherActor)
	{
		return;
	}
	if (UHalloramaInteractableComponent* Comp = OtherActor->FindComponentByClass<UHalloramaInteractableComponent>())
	{
		RegisterOverlappingInteractable(Comp);
	}
}

void AHalloramaCharacter::HandleCapsuleEndOverlap(
	UPrimitiveComponent*,
	AActor* OtherActor,
	UPrimitiveComponent*,
	int32
)
{
	if (!OtherActor)
	{
		return;
	}
	if (UHalloramaInteractableComponent* Comp = OtherActor->FindComponentByClass<UHalloramaInteractableComponent>())
	{
		UnregisterOverlappingInteractable(Comp);
	}
}
