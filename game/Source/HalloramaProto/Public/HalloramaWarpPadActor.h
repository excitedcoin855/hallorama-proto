#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "HalloramaWarpPadActor.generated.h"

class UStaticMeshComponent;
class UHalloramaInteractableComponent;

/**
 * Sky-Warp pad actor (zero Tick polling) delegating [E] travel to UHalloramaSkyWarpSubsystem.
 */
UCLASS()
class HALLORAMAPROTO_API AHalloramaWarpPadActor : public AActor
{
	GENERATED_BODY()

public:
	AHalloramaWarpPadActor();

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hallorama|Warp")
	FString TargetDistrictId = TEXT("D12");

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hallorama|Warp")
	FString PromptLabel = TEXT("Sky-Warp to Spire");

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hallorama|Warp")
	float WarpDurationSec = 0.8f;

	UFUNCTION(BlueprintCallable, Category = "Hallorama|Warp")
	void SyncPadConfig();

	UHalloramaInteractableComponent* GetInteractableComponent() const { return InteractableComponent; }

protected:
	virtual void OnConstruction(const FTransform& Transform) override;
	virtual void BeginPlay() override;

private:
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Hallorama|Warp", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UStaticMeshComponent> PadMesh;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Hallorama|Warp", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UHalloramaInteractableComponent> InteractableComponent;
};
