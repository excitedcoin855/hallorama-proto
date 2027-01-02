#pragma once

#include "CoreMinimal.h"
#include "GameFramework/PlayerController.h"
#include "HalloramaPlayerController.generated.h"

class UInputMappingContext;
class UInputAction;
struct FInputActionValue;
struct FHalloramaDialogueViewModel;
enum class EHalloramaWarpPhase : uint8;

/**
 * Enhanced Input PlayerController (zero Tick polling, GC-safe transient UPROPERTY input objects).
 * Manages reference-counted input locks for F1 Dev Bar, T_cs cutscenes, Esc pause, and Sky-Warp.
 */
UCLASS()
class HALLORAMAPROTO_API AHalloramaPlayerController : public APlayerController
{
	GENERATED_BODY()

public:
	AHalloramaPlayerController();

	void TriggerQuickSave();
	void TriggerQuickLoad();
	void TogglePauseCursor();

	bool IsGameplayInputLocked() const { return bLockedByDevBar || bLockedByCutscene || bLockedByDialogue || bLockedByPause || bLockedByWarp; }
	bool IsLockedByDialogue() const { return bLockedByDialogue; }
	void RouteNumberKeyAction(int32 SlotIndex);

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void SetupInputComponent() override;
	virtual void OnPossess(APawn* InPawn) override;

private:
	static bool IsLiveGameplayWorld();
	void BuildTransientEnhancedInput();
	void RegisterMappingContext();
	void ApplyInputModeState();
	void BindSubsystemLocks();
	void UnbindSubsystemLocks();
	void BindCharacterHud(APawn* InPawn);

	void OnMove(const FInputActionValue& Value);
	void OnLook(const FInputActionValue& Value);
	void OnSprintStart();
	void OnSprintStop();
	void OnCrouchToggle();
	void OnJump();
	void OnInteract();
	void OnSlot1();
	void OnSlot2();
	void OnSlot3();
	void OnSlot4();
	void OnDash();

	void HandleDevBarToggled(bool bVisible);
	void HandleCutsceneStateChanged(const FString& CutsceneId, bool bPlaying, double DurationSec, bool bAutoDuck);
	void HandleDialogueStateChanged(bool bActive, const FHalloramaDialogueViewModel& View);
	void HandleWarpCurtainChanged(float Alpha, EHalloramaWarpPhase Phase);

	// GC-safe transient Enhanced Input assets (zero binary .uasset bloat).
	UPROPERTY(Transient)
	TObjectPtr<UInputMappingContext> RuntimeMappingContext;

	UPROPERTY(Transient)
	TObjectPtr<UInputAction> IA_Move;

	UPROPERTY(Transient)
	TObjectPtr<UInputAction> IA_Look;

	UPROPERTY(Transient)
	TObjectPtr<UInputAction> IA_Sprint;

	UPROPERTY(Transient)
	TObjectPtr<UInputAction> IA_Crouch;

	UPROPERTY(Transient)
	TObjectPtr<UInputAction> IA_Jump;

	UPROPERTY(Transient)
	TObjectPtr<UInputAction> IA_Interact;

	UPROPERTY(Transient)
	TObjectPtr<UInputAction> IA_QuickSave;

	UPROPERTY(Transient)
	TObjectPtr<UInputAction> IA_QuickLoad;

	UPROPERTY(Transient)
	TObjectPtr<UInputAction> IA_Pause;

	UPROPERTY(Transient)
	TObjectPtr<UInputAction> IA_Slot1;

	UPROPERTY(Transient)
	TObjectPtr<UInputAction> IA_Slot2;

	UPROPERTY(Transient)
	TObjectPtr<UInputAction> IA_Slot3;

	UPROPERTY(Transient)
	TObjectPtr<UInputAction> IA_Slot4;

	UPROPERTY(Transient)
	TObjectPtr<UInputAction> IA_Dash;

	bool bLockedByDevBar = false;
	bool bLockedByCutscene = false;
	bool bLockedByDialogue = false;
	bool bLockedByPause = false;
	bool bLockedByWarp = false;

	FDelegateHandle DevBarHandle;
	FDelegateHandle CutsceneHandle;
	FDelegateHandle DialogueHandle;
	FDelegateHandle WarpHandle;
	FDelegateHandle FocusHandle;
};
