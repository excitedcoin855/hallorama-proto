#include "HalloramaPlayerController.h"
#include "HalloramaCharacter.h"
#include "HalloramaDevBarSubsystem.h"
#include "HalloramaCutsceneSubsystem.h"
#include "HalloramaDialogueSubsystem.h"
#include "HalloramaSkyWarpSubsystem.h"
#include "HalloramaSaveSubsystem.h"
#include "HalloramaHUDSubsystem.h"
#include "EnhancedInputComponent.h"
#include "EnhancedInputSubsystems.h"
#include "InputAction.h"
#include "InputActionValue.h"
#include "InputCoreTypes.h"
#include "InputMappingContext.h"
#include "InputModifiers.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "Kismet/GameplayStatics.h"

AHalloramaPlayerController::AHalloramaPlayerController()
{
	PrimaryActorTick.bCanEverTick = false;
	PrimaryActorTick.bStartWithTickEnabled = false;
}

bool AHalloramaPlayerController::IsLiveGameplayWorld()
{
	return !IsRunningCommandlet() && !IsRunningDedicatedServer() && GEngine && GEngine->GameViewport != nullptr;
}

void AHalloramaPlayerController::BuildTransientEnhancedInput()
{
	if (RuntimeMappingContext)
	{
		return;
	}
	RuntimeMappingContext = NewObject<UInputMappingContext>(this, TEXT("IMC_HalloramaRuntime"));

	auto MakeAct = [this](const TCHAR* Name, EInputActionValueType ValueType) -> UInputAction*
	{
		UInputAction* Act = NewObject<UInputAction>(this, Name);
		Act->ValueType = ValueType;
		return Act;
	};

	IA_Move = MakeAct(TEXT("IA_Hallorama_Move"), EInputActionValueType::Axis2D);
	IA_Look = MakeAct(TEXT("IA_Hallorama_Look"), EInputActionValueType::Axis2D);
	IA_Sprint = MakeAct(TEXT("IA_Hallorama_Sprint"), EInputActionValueType::Boolean);
	IA_Crouch = MakeAct(TEXT("IA_Hallorama_Crouch"), EInputActionValueType::Boolean);
	IA_Jump = MakeAct(TEXT("IA_Hallorama_Jump"), EInputActionValueType::Boolean);
	IA_Interact = MakeAct(TEXT("IA_Hallorama_Interact"), EInputActionValueType::Boolean);
	IA_QuickSave = MakeAct(TEXT("IA_Hallorama_QuickSave"), EInputActionValueType::Boolean);
	IA_QuickLoad = MakeAct(TEXT("IA_Hallorama_QuickLoad"), EInputActionValueType::Boolean);
	IA_Pause = MakeAct(TEXT("IA_Hallorama_Pause"), EInputActionValueType::Boolean);
	IA_Slot1 = MakeAct(TEXT("IA_Hallorama_Slot1"), EInputActionValueType::Boolean);
	IA_Slot2 = MakeAct(TEXT("IA_Hallorama_Slot2"), EInputActionValueType::Boolean);
	IA_Slot3 = MakeAct(TEXT("IA_Hallorama_Slot3"), EInputActionValueType::Boolean);
	IA_Slot4 = MakeAct(TEXT("IA_Hallorama_Slot4"), EInputActionValueType::Boolean);
	IA_Dash = MakeAct(TEXT("IA_Hallorama_Dash"), EInputActionValueType::Boolean);

	// WASD (swizzle + negate modifiers for clean Axis2D)
	UInputModifierSwizzleAxis* SwizzleYX = NewObject<UInputModifierSwizzleAxis>(this);
	SwizzleYX->Order = EInputAxisSwizzle::YXZ;
	UInputModifierNegate* Negate = NewObject<UInputModifierNegate>(this);

	FEnhancedActionKeyMapping& MapW = RuntimeMappingContext->MapKey(IA_Move, EKeys::W);
	MapW.Modifiers.Add(SwizzleYX);
	FEnhancedActionKeyMapping& MapS = RuntimeMappingContext->MapKey(IA_Move, EKeys::S);
	MapS.Modifiers.Add(SwizzleYX);
	MapS.Modifiers.Add(Negate);
	FEnhancedActionKeyMapping& MapD = RuntimeMappingContext->MapKey(IA_Move, EKeys::D);
	(void)MapD;
	FEnhancedActionKeyMapping& MapA = RuntimeMappingContext->MapKey(IA_Move, EKeys::A);
	MapA.Modifiers.Add(Negate);

	RuntimeMappingContext->MapKey(IA_Look, EKeys::Mouse2D);
	RuntimeMappingContext->MapKey(IA_Sprint, EKeys::LeftShift);
	RuntimeMappingContext->MapKey(IA_Crouch, EKeys::C);
	RuntimeMappingContext->MapKey(IA_Jump, EKeys::SpaceBar);
	RuntimeMappingContext->MapKey(IA_Interact, EKeys::E);
	RuntimeMappingContext->MapKey(IA_QuickSave, EKeys::F5);
	RuntimeMappingContext->MapKey(IA_QuickLoad, EKeys::F9);
	RuntimeMappingContext->MapKey(IA_Pause, EKeys::Escape);
	RuntimeMappingContext->MapKey(IA_Slot1, EKeys::One);
	RuntimeMappingContext->MapKey(IA_Slot2, EKeys::Two);
	RuntimeMappingContext->MapKey(IA_Slot3, EKeys::Three);
	RuntimeMappingContext->MapKey(IA_Slot4, EKeys::Four);
	RuntimeMappingContext->MapKey(IA_Dash, EKeys::Q);
	RuntimeMappingContext->MapKey(IA_Dash, EKeys::RightMouseButton);
}

void AHalloramaPlayerController::RegisterMappingContext()
{
	if (!RuntimeMappingContext)
	{
		return;
	}
	if (ULocalPlayer* LP = GetLocalPlayer())
	{
		if (UEnhancedInputLocalPlayerSubsystem* Sub = LP->GetSubsystem<UEnhancedInputLocalPlayerSubsystem>())
		{
			Sub->RemoveMappingContext(RuntimeMappingContext);
			Sub->AddMappingContext(RuntimeMappingContext, 0);
		}
	}
}

void AHalloramaPlayerController::SetupInputComponent()
{
	Super::SetupInputComponent();
	BuildTransientEnhancedInput();

	if (UEnhancedInputComponent* EIC = Cast<UEnhancedInputComponent>(InputComponent))
	{
		EIC->BindAction(IA_Move, ETriggerEvent::Triggered, this, &AHalloramaPlayerController::OnMove);
		EIC->BindAction(IA_Look, ETriggerEvent::Triggered, this, &AHalloramaPlayerController::OnLook);
		EIC->BindAction(IA_Sprint, ETriggerEvent::Started, this, &AHalloramaPlayerController::OnSprintStart);
		EIC->BindAction(IA_Sprint, ETriggerEvent::Completed, this, &AHalloramaPlayerController::OnSprintStop);
		EIC->BindAction(IA_Crouch, ETriggerEvent::Started, this, &AHalloramaPlayerController::OnCrouchToggle);
		EIC->BindAction(IA_Jump, ETriggerEvent::Started, this, &AHalloramaPlayerController::OnJump);
		EIC->BindAction(IA_Interact, ETriggerEvent::Started, this, &AHalloramaPlayerController::OnInteract);
		EIC->BindAction(IA_QuickSave, ETriggerEvent::Started, this, &AHalloramaPlayerController::TriggerQuickSave);
		EIC->BindAction(IA_QuickLoad, ETriggerEvent::Started, this, &AHalloramaPlayerController::TriggerQuickLoad);
		EIC->BindAction(IA_Pause, ETriggerEvent::Started, this, &AHalloramaPlayerController::TogglePauseCursor);
		EIC->BindAction(IA_Slot1, ETriggerEvent::Started, this, &AHalloramaPlayerController::OnSlot1);
		EIC->BindAction(IA_Slot2, ETriggerEvent::Started, this, &AHalloramaPlayerController::OnSlot2);
		EIC->BindAction(IA_Slot3, ETriggerEvent::Started, this, &AHalloramaPlayerController::OnSlot3);
		EIC->BindAction(IA_Slot4, ETriggerEvent::Started, this, &AHalloramaPlayerController::OnSlot4);
		EIC->BindAction(IA_Dash, ETriggerEvent::Started, this, &AHalloramaPlayerController::OnDash);
	}
}

void AHalloramaPlayerController::BeginPlay()
{
	Super::BeginPlay();
	BuildTransientEnhancedInput();
	RegisterMappingContext();
	BindSubsystemLocks();
	BindCharacterHud(GetPawn());
	ApplyInputModeState();
}

void AHalloramaPlayerController::OnPossess(APawn* InPawn)
{
	Super::OnPossess(InPawn);
	BindCharacterHud(InPawn);
}

void AHalloramaPlayerController::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	UnbindSubsystemLocks();
	Super::EndPlay(EndPlayReason);
}

void AHalloramaPlayerController::BindSubsystemLocks()
{
	UGameInstance* GI = GetGameInstance();
	if (!GI)
	{
		return;
	}
	if (UHalloramaDevBarSubsystem* DB = GI->GetSubsystem<UHalloramaDevBarSubsystem>())
	{
		DevBarHandle = DB->OnDevBarVisibilityChanged.AddUObject(this, &AHalloramaPlayerController::HandleDevBarToggled);
	}
	if (UHalloramaCutsceneSubsystem* CS = GI->GetSubsystem<UHalloramaCutsceneSubsystem>())
	{
		CutsceneHandle = CS->OnCutsceneStateChanged.AddUObject(this, &AHalloramaPlayerController::HandleCutsceneStateChanged);
	}
	if (UHalloramaDialogueSubsystem* Dlg = GI->GetSubsystem<UHalloramaDialogueSubsystem>())
	{
		DialogueHandle = Dlg->OnDialogueStateChanged.AddUObject(this, &AHalloramaPlayerController::HandleDialogueStateChanged);
	}
	if (UHalloramaSkyWarpSubsystem* SW = GI->GetSubsystem<UHalloramaSkyWarpSubsystem>())
	{
		WarpHandle = SW->OnWarpCurtainChanged.AddUObject(this, &AHalloramaPlayerController::HandleWarpCurtainChanged);
	}
}

void AHalloramaPlayerController::UnbindSubsystemLocks()
{
	if (UGameInstance* GI = GetGameInstance())
	{
		if (UHalloramaDevBarSubsystem* DB = GI->GetSubsystem<UHalloramaDevBarSubsystem>())
		{
			DB->OnDevBarVisibilityChanged.Remove(DevBarHandle);
		}
		if (UHalloramaCutsceneSubsystem* CS = GI->GetSubsystem<UHalloramaCutsceneSubsystem>())
		{
			CS->OnCutsceneStateChanged.Remove(CutsceneHandle);
		}
		if (UHalloramaDialogueSubsystem* Dlg = GI->GetSubsystem<UHalloramaDialogueSubsystem>())
		{
			Dlg->OnDialogueStateChanged.Remove(DialogueHandle);
		}
		if (UHalloramaSkyWarpSubsystem* SW = GI->GetSubsystem<UHalloramaSkyWarpSubsystem>())
		{
			SW->OnWarpCurtainChanged.Remove(WarpHandle);
		}
	}
	DevBarHandle.Reset();
	CutsceneHandle.Reset();
	DialogueHandle.Reset();
	WarpHandle.Reset();
}

void AHalloramaPlayerController::BindCharacterHud(APawn* InPawn)
{
	AHalloramaCharacter* Char = Cast<AHalloramaCharacter>(InPawn);
	if (!Char)
	{
		return;
	}
	if (UGameInstance* GI = GetGameInstance())
	{
		if (UHalloramaHUDSubsystem* HUD = GI->GetSubsystem<UHalloramaHUDSubsystem>())
		{
			Char->OnInteractFocusChanged.Remove(FocusHandle);
			FocusHandle = Char->OnInteractFocusChanged.AddUObject(HUD, &UHalloramaHUDSubsystem::SetInteractPrompt);
			HUD->SetInteractPrompt(Char->GetFocusedPromptText());
		}
	}
}

void AHalloramaPlayerController::ApplyInputModeState()
{
	const bool bUiCursor = bLockedByDevBar || bLockedByPause || bLockedByDialogue;
	const bool bBlockMove = bLockedByDevBar || bLockedByCutscene || bLockedByDialogue || bLockedByPause || bLockedByWarp;

	SetIgnoreMoveInput(bBlockMove);
	SetIgnoreLookInput(bBlockMove);
	bShowMouseCursor = bUiCursor;

	if (IsLiveGameplayWorld())
	{
		if (bUiCursor)
		{
			FInputModeGameAndUI Mode;
			Mode.SetHideCursorDuringCapture(false);
			SetInputMode(Mode);
		}
		else
		{
			FInputModeGameOnly Mode;
			SetInputMode(Mode);
		}
	}
}

void AHalloramaPlayerController::HandleDevBarToggled(bool bVisible)
{
	bLockedByDevBar = bVisible;
	ApplyInputModeState();
}

void AHalloramaPlayerController::HandleCutsceneStateChanged(const FString&, bool bPlaying, double, bool)
{
	bLockedByCutscene = bPlaying;
	ApplyInputModeState();
}

void AHalloramaPlayerController::HandleDialogueStateChanged(bool bActive, const FHalloramaDialogueViewModel&)
{
	bLockedByDialogue = bActive;
	ApplyInputModeState();
}

void AHalloramaPlayerController::HandleWarpCurtainChanged(float, EHalloramaWarpPhase Phase)
{
	bLockedByWarp = (Phase == EHalloramaWarpPhase::WarpingOut || Phase == EHalloramaWarpPhase::Transitioning);
	ApplyInputModeState();
}

void AHalloramaPlayerController::TogglePauseCursor()
{
	// Tightening 2: Esc closes active dialogue cleanly BEFORE ever opening Pause.
	if (bLockedByDialogue)
	{
		if (UGameInstance* GI = GetGameInstance())
		{
			if (UHalloramaDialogueSubsystem* Dlg = GI->GetSubsystem<UHalloramaDialogueSubsystem>())
			{
				Dlg->CloseDialogue();
				return;
			}
		}
	}
	if (bLockedByDevBar)
	{
		if (UGameInstance* GI = GetGameInstance())
		{
			if (UHalloramaDevBarSubsystem* DB = GI->GetSubsystem<UHalloramaDevBarSubsystem>())
			{
				DB->ToggleDevBar();
			}
		}
		return;
	}
	bLockedByPause = !bLockedByPause;
	ApplyInputModeState();
}

void AHalloramaPlayerController::OnMove(const FInputActionValue& Value)
{
	if (IsGameplayInputLocked()) return;
	if (AHalloramaCharacter* Char = Cast<AHalloramaCharacter>(GetPawn()))
	{
		Char->HandleMoveInput(Value.Get<FVector2D>());
	}
}

void AHalloramaPlayerController::OnLook(const FInputActionValue& Value)
{
	if (IsGameplayInputLocked()) return;
	if (AHalloramaCharacter* Char = Cast<AHalloramaCharacter>(GetPawn()))
	{
		const FVector2D Axis = Value.Get<FVector2D>();
		Char->HandleLookInput(FVector2D(Axis.X, -Axis.Y));
	}
}

void AHalloramaPlayerController::OnSprintStart()
{
	if (AHalloramaCharacter* Char = Cast<AHalloramaCharacter>(GetPawn())) Char->HandleSprintStart();
}

void AHalloramaPlayerController::OnSprintStop()
{
	if (AHalloramaCharacter* Char = Cast<AHalloramaCharacter>(GetPawn())) Char->HandleSprintStop();
}

void AHalloramaPlayerController::OnCrouchToggle()
{
	if (IsGameplayInputLocked()) return;
	if (AHalloramaCharacter* Char = Cast<AHalloramaCharacter>(GetPawn())) Char->HandleCrouchToggle();
}

void AHalloramaPlayerController::OnJump()
{
	if (IsGameplayInputLocked()) return;
	if (AHalloramaCharacter* Char = Cast<AHalloramaCharacter>(GetPawn())) Char->HandleJumpAction();
}

void AHalloramaPlayerController::OnInteract()
{
	if (IsGameplayInputLocked()) return;
	if (AHalloramaCharacter* Char = Cast<AHalloramaCharacter>(GetPawn()))
	{
		FString Feedback;
		Char->HandleInteractAction(Feedback);
		if (UGameInstance* GI = GetGameInstance())
		{
			if (UHalloramaHUDSubsystem* HUD = GI->GetSubsystem<UHalloramaHUDSubsystem>())
			{
				if (!Feedback.IsEmpty())
				{
					HUD->ShowToast(Feedback);
				}
			}
		}
	}
}

void AHalloramaPlayerController::RouteNumberKeyAction(int32 SlotIndex)
{
	// Tightening 2: While dialogue is open, 1-4 route EXCLUSIVELY to dialogue choice selection.
	if (bLockedByDialogue)
	{
		if (UGameInstance* GI = GetGameInstance())
		{
			if (UHalloramaDialogueSubsystem* Dlg = GI->GetSubsystem<UHalloramaDialogueSubsystem>())
			{
				FString DlgErr;
				Dlg->SelectChoice(SlotIndex, DlgErr);
				return;
			}
		}
		return;
	}
	if (IsGameplayInputLocked()) return;
	if (AHalloramaCharacter* Char = Cast<AHalloramaCharacter>(GetPawn()))
	{
		FString Feedback;
		Char->ActivateQuickSlot(SlotIndex, Feedback);
		if (UGameInstance* GI = GetGameInstance())
		{
			if (UHalloramaHUDSubsystem* HUD = GI->GetSubsystem<UHalloramaHUDSubsystem>())
			{
				if (!Feedback.IsEmpty()) HUD->ShowToast(Feedback);
			}
		}
	}
}

void AHalloramaPlayerController::OnSlot1() { RouteNumberKeyAction(0); }
void AHalloramaPlayerController::OnSlot2() { RouteNumberKeyAction(1); }
void AHalloramaPlayerController::OnSlot3() { RouteNumberKeyAction(2); }
void AHalloramaPlayerController::OnSlot4() { RouteNumberKeyAction(3); }

void AHalloramaPlayerController::OnDash()
{
	if (IsGameplayInputLocked()) return;
	if (AHalloramaCharacter* Char = Cast<AHalloramaCharacter>(GetPawn()))
	{
		FString Feedback;
		Char->TriggerDash(Feedback);
	}
}

void AHalloramaPlayerController::TriggerQuickSave()
{
	UGameInstance* GI = GetGameInstance();
	UHalloramaSaveSubsystem* SS = GI ? GI->GetSubsystem<UHalloramaSaveSubsystem>() : nullptr;
	if (!SS)
	{
		return;
	}
	const APawn* P = GetPawn();
	FString Path, Err;
	FHalloramaSaveMetadata Meta;
	SS->SaveQuickRing(Path, Meta, Err, P ? P->GetActorLocation() : FVector::ZeroVector, P ? P->GetActorRotation() : FRotator::ZeroRotator);
}

void AHalloramaPlayerController::TriggerQuickLoad()
{
	UGameInstance* GI = GetGameInstance();
	UHalloramaSaveSubsystem* SS = GI ? GI->GetSubsystem<UHalloramaSaveSubsystem>() : nullptr;
	if (!SS)
	{
		return;
	}
	const FString CurrentDistrict = SS->GetCurrentDistrictId();
	const int32 LatestSlot = (SS->GetNextRingSlot() + UHalloramaSaveSubsystem::RingSlotCount - 1) % UHalloramaSaveSubsystem::RingSlotCount;

	FHalloramaSaveMetadata Meta;
	FString Err;
	if (!SS->LoadQuickRing(LatestSlot, Meta, Err))
	{
		if (UHalloramaHUDSubsystem* HUD = GI->GetSubsystem<UHalloramaHUDSubsystem>())
		{
			HUD->ShowToast(FString::Printf(TEXT("Quickload failed: %s"), *Err));
		}
		return;
	}

	// Cross-district F9 transition in live PIE vs immediate transform restore
	if (IsLiveGameplayWorld() && Meta.DistrictId != CurrentDistrict)
	{
		if (UHalloramaSkyWarpSubsystem* SW = GI->GetSubsystem<UHalloramaSkyWarpSubsystem>())
		{
			const FString MapPath = SW->GetMapPathForDistrict(Meta.DistrictId);
			if (!MapPath.IsEmpty())
			{
				SS->SetPendingRestoreTransform(Meta.Location, Meta.Rotation);
				UGameplayStatics::OpenLevel(this, FName(*MapPath));
				return;
			}
		}
	}

	if (APawn* P = GetPawn())
	{
		P->SetActorLocationAndRotation(Meta.Location, Meta.Rotation, false, nullptr, ETeleportType::TeleportPhysics);
		SetControlRotation(Meta.Rotation);
	}
}
