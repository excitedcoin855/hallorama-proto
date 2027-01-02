#pragma once

#include "CoreMinimal.h"
#include "Components/SceneComponent.h"
#include "HalloramaTypes.h"
#include "HalloramaInteractableComponent.generated.h"

class USphereComponent;
class UHalloramaWorldStateSubsystem;
class UHalloramaDeadlineSubsystem;
class UHalloramaCutsceneSubsystem;
class UHalloramaSkyWarpSubsystem;
class UHalloramaSignalBusSubsystem;
class UHalloramaDialogueSubsystem;

/**
 * Reusable event-driven interactable component (zero Tick polling).
 * Uses a dedicated USphereComponent overlap trigger independent of StaticMesh collision
 * so Broken_2 / Fallen_Beacon (collision=false) remains interactable.
 */
UCLASS(ClassGroup = (Hallorama), meta = (BlueprintSpawnableComponent))
class HALLORAMAPROTO_API UHalloramaInteractableComponent : public USceneComponent
{
	GENERATED_BODY()

public:
	UHalloramaInteractableComponent();

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hallorama|Interact")
	EHalloramaInteractAction ActionType = EHalloramaInteractAction::SetWorldVar;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hallorama|Interact")
	FString InteractLabel = TEXT("Interact");

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hallorama|Interact")
	FName TargetVarKey;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hallorama|Interact")
	uint8 TargetStateValue = 2;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hallorama|Interact")
	FString TriggerDeadlineId;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hallorama|Interact")
	FString TriggerCutsceneId;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hallorama|Interact")
	FString TriggerDialogueTreeId;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hallorama|Interact")
	FString TargetDistrictId;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hallorama|Interact")
	float WarpDurationSec = 0.8f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hallorama|Interact")
	FString EmitSignalId;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hallorama|Interact")
	bool bInteractionEnabled = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hallorama|Interact")
	float TriggerRadius = 220.0f;

	void SetDependenciesForTest(
		UHalloramaWorldStateSubsystem* InWS,
		UHalloramaDeadlineSubsystem* InDL = nullptr,
		UHalloramaCutsceneSubsystem* InCS = nullptr,
		UHalloramaSkyWarpSubsystem* InSW = nullptr,
		UHalloramaSignalBusSubsystem* InSB = nullptr
	);

	void ApplyInteractionConfig(const FHalloramaEntityInteractionConfig& Config);

	void BindWorldState(UHalloramaWorldStateSubsystem* InWS);
	void RefreshCachedPrompt();
	FString GetPromptText() const { return CachedPromptText; }
	bool CanInteract() const { return bInteractionEnabled && !CachedPromptText.IsEmpty(); }
	USphereComponent* GetTriggerSphere() const { return TriggerSphere; }

	bool ExecuteInteract(AActor* InstigatorActor, FString& OutFeedback);

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	void HandleWorldVarChanged(FName VarKey, uint8 OldValue, uint8 NewValue, const FString& Reason);
	void UnbindWorldState();
	UHalloramaWorldStateSubsystem* ResolveWS() const;
	UHalloramaDeadlineSubsystem* ResolveDL() const;
	UHalloramaCutsceneSubsystem* ResolveCS() const;
	UHalloramaSkyWarpSubsystem* ResolveSW() const;
	UHalloramaSignalBusSubsystem* ResolveSB() const;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Hallorama|Interact", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<USphereComponent> TriggerSphere;

	FString CachedPromptText;
	FDelegateHandle SubHandle;
	TWeakObjectPtr<UHalloramaWorldStateSubsystem> WSOverride;
	TWeakObjectPtr<UHalloramaDeadlineSubsystem> DLOverride;
	TWeakObjectPtr<UHalloramaCutsceneSubsystem> CSOverride;
	TWeakObjectPtr<UHalloramaSkyWarpSubsystem> SWOverride;
	TWeakObjectPtr<UHalloramaSignalBusSubsystem> SBOverride;
};
