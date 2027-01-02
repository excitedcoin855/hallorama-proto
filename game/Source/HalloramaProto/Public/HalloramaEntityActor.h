#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "HalloramaTypes.h"
#include "HalloramaEntityActor.generated.h"

class UStaticMeshComponent;
class UStaticMesh;
class UMaterialInterface;
class UHalloramaWorldStateSubsystem;
class UHalloramaInteractableComponent;
class UHalloramaDestructionComponent;

USTRUCT(BlueprintType)
struct HALLORAMAPROTO_API FHalloramaEntityStateVisual
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hallorama")
	TObjectPtr<UStaticMesh> Mesh = nullptr;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hallorama")
	TObjectPtr<UMaterialInterface> Material = nullptr;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hallorama")
	bool bVisible = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hallorama")
	bool bCollision = true;
};

/**
 * 3-state reactive entity actor bound strictly via dirty-flag subscription (zero Tick polling).
 */
UCLASS()
class HALLORAMAPROTO_API AHalloramaEntityActor : public AActor
{
	GENERATED_BODY()

public:
	AHalloramaEntityActor();

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hallorama")
	FString EntityId;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hallorama")
	FName WorldVarKey;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hallorama")
	TArray<FHalloramaEntityStateVisual> StateVisuals;

	// Optional v2 metadata parsed one-way from entity JSON
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hallorama|Meta")
	FString EntityKind;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hallorama|Meta")
	TMap<FName, float> Stats;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hallorama|Meta")
	TArray<FString> DestructionRuleIds;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hallorama|Meta")
	TArray<FName> EntityGameplayTagNames;

	FHalloramaEntityInteractionConfig InteractionConfig;

	/** Binds explicitly to a WorldStateSubsystem (also called automatically in BeginPlay). */
	void BindWorldState(UHalloramaWorldStateSubsystem* InWorldState);

	/** Reads EntityId, WorldVarKey, visibility, collision, and /Game/Entities paths from JSON one-way. */
	bool ConfigureFromEntityJson(const FString& EntityJsonPath, FString& OutError);

	/** Applies state slot 0 (Intact_0), 1 (Taken_1), or 2 (Broken_2). */
	void ApplyState(uint8 StateValue, const FString& Reason);

	uint8 GetCurrentAppliedState() const { return CurrentAppliedState; }
	int32 GetSwapCount() const { return SwapCount; }
	UStaticMeshComponent* GetMeshComponent() const { return MeshComponent; }
	UHalloramaInteractableComponent* GetInteractableComponent() const { return InteractableComponent; }
	UHalloramaDestructionComponent* GetDestructionComponent() const { return DestructionComponent; }

	/** Configures default vertical-slice interaction metadata by EntityId (no-op for props). */
	UFUNCTION(BlueprintCallable, Category = "Hallorama")
	void ConfigureDefaultInteraction();

protected:
	virtual void OnConstruction(const FTransform& Transform) override;
	virtual void PostLoad() override;
#if WITH_EDITOR
	virtual void PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent) override;
#endif
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	void ApplyPreviewVisualFromSlot(uint8 SlotIndex);
	void HandleWorldVarChanged(FName VarKey, uint8 OldValue, uint8 NewValue, const FString& Reason);
	void UnbindWorldState();

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Hallorama", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UStaticMeshComponent> MeshComponent;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Hallorama", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UHalloramaInteractableComponent> InteractableComponent;

	UPROPERTY(Transient)
	TObjectPtr<UHalloramaDestructionComponent> DestructionComponent;

	TWeakObjectPtr<UHalloramaWorldStateSubsystem> BoundWorldState;
	FDelegateHandle SubscriptionHandle;
	uint8 CurrentAppliedState = 255;
	int32 SwapCount = 0;
};
