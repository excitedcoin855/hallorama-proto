#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Character.h"
#include "HalloramaCharacter.generated.h"

class UCameraComponent;
class UPrimitiveComponent;
class UHalloramaInteractableComponent;
struct FInputActionValue;

DECLARE_MULTICAST_DELEGATE_OneParam(FOnHalloramaInteractFocusChanged, const FString& /*PromptText*/);
DECLARE_MULTICAST_DELEGATE_OneParam(FOnHalloramaStanceChanged, bool /*bIsCrouching*/);

/**
 * Playable first-person Hallorama character (zero Tick polling).
 * Clean extension seams for Phase 7 GAS AbilitySystemComponent and UE 5.8 GASP/Mover (ADR-011).
 */
UCLASS()
class HALLORAMAPROTO_API AHalloramaCharacter : public ACharacter
{
	GENERATED_BODY()

public:
	AHalloramaCharacter();

	void HandleMoveInput(const FVector2D& MoveAxis);
	void HandleLookInput(const FVector2D& LookAxis);
	void HandleSprintStart();
	void HandleSprintStop();
	void HandleCrouchToggle();
	void HandleJumpAction();
	bool HandleInteractAction(FString& OutFeedback);

	/** Re-evaluates closest overlapping interactable and broadcasts updated prompt text. */
	void RefreshInteractFocus();
	void RegisterOverlappingInteractable(UHalloramaInteractableComponent* Interactable);
	void UnregisterOverlappingInteractable(UHalloramaInteractableComponent* Interactable);

	UHalloramaInteractableComponent* GetFocusedInteractable() const { return FocusedInteractable.Get(); }
	FString GetFocusedPromptText() const;
	UCameraComponent* GetFirstPersonCamera() const { return FirstPersonCamera; }

	FOnHalloramaInteractFocusChanged OnInteractFocusChanged;
	FOnHalloramaStanceChanged OnStanceChanged;

protected:
	virtual void BeginPlay() override;

private:
	UFUNCTION()
	void HandleCapsuleBeginOverlap(
		UPrimitiveComponent* OverlappedComp,
		AActor* OtherActor,
		UPrimitiveComponent* OtherComp,
		int32 OtherBodyIndex,
		bool bFromSweep,
		const FHitResult& SweepResult
	);

	UFUNCTION()
	void HandleCapsuleEndOverlap(
		UPrimitiveComponent* OverlappedComp,
		AActor* OtherActor,
		UPrimitiveComponent* OtherComp,
		int32 OtherBodyIndex
	);

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Hallorama|Camera", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UCameraComponent> FirstPersonCamera;

	TArray<TWeakObjectPtr<UHalloramaInteractableComponent>> OverlappingInteractables;
	TWeakObjectPtr<UHalloramaInteractableComponent> FocusedInteractable;
	bool bIsSprinting = false;
	bool bWantsCrouch = false;
};
