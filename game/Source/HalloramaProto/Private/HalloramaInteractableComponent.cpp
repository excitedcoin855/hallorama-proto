#include "HalloramaInteractableComponent.h"
#include "HalloramaWorldStateSubsystem.h"
#include "HalloramaDeadlineSubsystem.h"
#include "HalloramaCutsceneSubsystem.h"
#include "HalloramaSkyWarpSubsystem.h"
#include "HalloramaSignalBusSubsystem.h"
#include "HalloramaDialogueSubsystem.h"
#include "HalloramaTraceLogger.h"
#include "Components/SphereComponent.h"
#include "Dom/JsonObject.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"

UHalloramaInteractableComponent::UHalloramaInteractableComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
	PrimaryComponentTick.bStartWithTickEnabled = false;

	TriggerSphere = CreateDefaultSubobject<USphereComponent>(TEXT("InteractTrigger"));
	TriggerSphere->SetupAttachment(this);
	TriggerSphere->SetSphereRadius(TriggerRadius);
	TriggerSphere->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	TriggerSphere->SetCollisionResponseToAllChannels(ECR_Ignore);
	TriggerSphere->SetCollisionResponseToChannel(ECC_Pawn, ECR_Overlap);
	TriggerSphere->SetGenerateOverlapEvents(true);
}

void UHalloramaInteractableComponent::BeginPlay()
{
	Super::BeginPlay();
	if (TriggerSphere)
	{
		TriggerSphere->SetSphereRadius(TriggerRadius);
		TriggerSphere->SetCollisionEnabled(bInteractionEnabled ? ECollisionEnabled::QueryOnly : ECollisionEnabled::NoCollision);
	}
	if (!WSOverride.IsValid())
	{
		BindWorldState(ResolveWS());
	}
	RefreshCachedPrompt();
}

void UHalloramaInteractableComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	UnbindWorldState();
	Super::EndPlay(EndPlayReason);
}

void UHalloramaInteractableComponent::SetDependenciesForTest(
	UHalloramaWorldStateSubsystem* InWS,
	UHalloramaDeadlineSubsystem* InDL,
	UHalloramaCutsceneSubsystem* InCS,
	UHalloramaSkyWarpSubsystem* InSW,
	UHalloramaSignalBusSubsystem* InSB
)
{
	WSOverride = InWS;
	DLOverride = InDL;
	CSOverride = InCS;
	SWOverride = InSW;
	SBOverride = InSB;
	BindWorldState(InWS);
	RefreshCachedPrompt();
}

void UHalloramaInteractableComponent::ApplyInteractionConfig(const FHalloramaEntityInteractionConfig& Config)
{
	if (!Config.bHasExplicitConfig)
	{
		return;
	}
	bInteractionEnabled = true;
	ActionType = Config.ActionType;
	InteractLabel = Config.Label;
	TargetVarKey = Config.TargetVarKey;
	TargetStateValue = Config.TargetStateValue;
	TriggerDeadlineId = Config.TriggerDeadlineId;
	TriggerCutsceneId = Config.TriggerCutsceneId;
	TriggerDialogueTreeId = Config.TriggerDialogueTreeId;
	TargetDistrictId = Config.TargetDistrictId;
	EmitSignalId = Config.EmitSignalId;
	WarpDurationSec = Config.WarpDurationSec;
	TriggerRadius = Config.TriggerRadius;
	if (TriggerSphere)
	{
		TriggerSphere->SetSphereRadius(TriggerRadius);
		TriggerSphere->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	}
	RefreshCachedPrompt();
}

UHalloramaWorldStateSubsystem* UHalloramaInteractableComponent::ResolveWS() const
{
	if (UHalloramaWorldStateSubsystem* O = WSOverride.Get()) return O;
	if (UWorld* W = GetWorld()) if (UGameInstance* GI = W->GetGameInstance()) return GI->GetSubsystem<UHalloramaWorldStateSubsystem>();
	return nullptr;
}

UHalloramaDeadlineSubsystem* UHalloramaInteractableComponent::ResolveDL() const
{
	if (UHalloramaDeadlineSubsystem* O = DLOverride.Get()) return O;
	if (UWorld* W = GetWorld()) if (UGameInstance* GI = W->GetGameInstance()) return GI->GetSubsystem<UHalloramaDeadlineSubsystem>();
	return nullptr;
}

UHalloramaCutsceneSubsystem* UHalloramaInteractableComponent::ResolveCS() const
{
	if (UHalloramaCutsceneSubsystem* O = CSOverride.Get()) return O;
	if (UWorld* W = GetWorld()) if (UGameInstance* GI = W->GetGameInstance()) return GI->GetSubsystem<UHalloramaCutsceneSubsystem>();
	return nullptr;
}

UHalloramaSkyWarpSubsystem* UHalloramaInteractableComponent::ResolveSW() const
{
	if (UHalloramaSkyWarpSubsystem* O = SWOverride.Get()) return O;
	if (UWorld* W = GetWorld()) if (UGameInstance* GI = W->GetGameInstance()) return GI->GetSubsystem<UHalloramaSkyWarpSubsystem>();
	return nullptr;
}

UHalloramaSignalBusSubsystem* UHalloramaInteractableComponent::ResolveSB() const
{
	if (UHalloramaSignalBusSubsystem* O = SBOverride.Get()) return O;
	if (UWorld* W = GetWorld()) if (UGameInstance* GI = W->GetGameInstance()) return GI->GetSubsystem<UHalloramaSignalBusSubsystem>();
	return nullptr;
}

void UHalloramaInteractableComponent::BindWorldState(UHalloramaWorldStateSubsystem* InWS)
{
	UnbindWorldState();
	if (!InWS || TargetVarKey.IsNone())
	{
		return;
	}
	WSOverride = InWS;
	SubHandle = InWS->SubscribeVar(
		TargetVarKey,
		FOnHalloramaVarChanged::FDelegate::CreateUObject(this, &UHalloramaInteractableComponent::HandleWorldVarChanged)
	);
}

void UHalloramaInteractableComponent::UnbindWorldState()
{
	if (UHalloramaWorldStateSubsystem* WS = WSOverride.Get())
	{
		if (SubHandle.IsValid() && !TargetVarKey.IsNone())
		{
			WS->UnsubscribeVar(TargetVarKey, SubHandle);
		}
	}
	SubHandle.Reset();
}

void UHalloramaInteractableComponent::HandleWorldVarChanged(FName, uint8, uint8, const FString&)
{
	RefreshCachedPrompt();
}

void UHalloramaInteractableComponent::RefreshCachedPrompt()
{
	if (!bInteractionEnabled)
	{
		CachedPromptText.Empty();
		return;
	}

	if (ActionType == EHalloramaInteractAction::SkyWarp)
	{
		CachedPromptText = InteractLabel.IsEmpty()
			? FString::Printf(TEXT("[E] Sky-Warp to %s"), *TargetDistrictId)
			: FString::Printf(TEXT("[E] %s"), *InteractLabel);
		return;
	}

	if (ActionType == EHalloramaInteractAction::AriaRescueOrBeacon)
	{
		const UHalloramaWorldStateSubsystem* WS = ResolveWS();
		const uint8 Sv = WS ? WS->GetVar(TEXT("SV")) : 0;
		if (Sv == 0)
		{
			CachedPromptText = TEXT("[E] Rescue Aria");
		}
		else if (Sv == 2)
		{
			CachedPromptText = TEXT("[E] Inspect Fallen Beacon");
		}
		else
		{
			CachedPromptText = TEXT("[E] Aria Saved (Replay Outcome)");
		}
		return;
	}

	CachedPromptText = FString::Printf(TEXT("[E] %s"), *InteractLabel);
}

bool UHalloramaInteractableComponent::ExecuteInteract(AActor* InstigatorActor, FString& OutFeedback)
{
	if (!bInteractionEnabled)
	{
		OutFeedback = TEXT("Interaction disabled");
		return false;
	}

	if (ActionType == EHalloramaInteractAction::SkyWarp)
	{
		UHalloramaSkyWarpSubsystem* SW = ResolveSW();
		if (!SW)
		{
			OutFeedback = TEXT("SkyWarpSubsystem unavailable");
			return false;
		}
		const FVector Loc = InstigatorActor ? InstigatorActor->GetActorLocation() : FVector::ZeroVector;
		const FRotator Rot = InstigatorActor ? InstigatorActor->GetActorRotation() : FRotator::ZeroRotator;
		const bool bOk = SW->BeginWarp(TargetDistrictId, WarpDurationSec, Loc, Rot);
		OutFeedback = bOk ? FString::Printf(TEXT("Warping to %s"), *TargetDistrictId) : TEXT("Warp busy or invalid district");
		return bOk;
	}

	if (ActionType == EHalloramaInteractAction::AriaRescueOrBeacon)
	{
		UHalloramaWorldStateSubsystem* WS = ResolveWS();
		UHalloramaCutsceneSubsystem* CS = ResolveCS();
		if (!WS)
		{
			OutFeedback = TEXT("WorldStateSubsystem unavailable");
			return false;
		}
		const uint8 Sv = WS->GetVar(TEXT("SV"));
		if (Sv == 0)
		{
			WS->SetVar(TEXT("SV"), 1, TEXT("interact_rescue_aria"));
			OutFeedback = TEXT("Aria rescued! SV=1");
		}
		else if (Sv == 2)
		{
			OutFeedback = TEXT("Inspecting Fallen Beacon (SV=2)");
		}
		else
		{
			OutFeedback = TEXT("Replaying Aria outcome");
		}
		if (CS && !TriggerCutsceneId.IsEmpty())
		{
			FString CsErr;
			CS->PlayCutscene(TriggerCutsceneId, CsErr);
		}
		RefreshCachedPrompt();
		return true;
	}

	if (ActionType == EHalloramaInteractAction::EmitSignal)
	{
		if (UHalloramaSignalBusSubsystem* SB = ResolveSB())
		{
			SB->EmitSignal(EmitSignalId, GetOwner() ? GetOwner()->GetName() : TEXT("interactable"));
		}
		if (!TargetVarKey.IsNone())
		{
			if (UHalloramaWorldStateSubsystem* WS = ResolveWS())
			{
				WS->SetVar(TargetVarKey, TargetStateValue, FString::Printf(TEXT("interact_%s"), *InteractLabel));
			}
		}
		RefreshCachedPrompt();
		OutFeedback = FString::Printf(TEXT("%s -> %s"), *InteractLabel, *EmitSignalId);
		return true;
	}

	if (ActionType == EHalloramaInteractAction::StartDialogue)
	{
		UHalloramaDialogueSubsystem* Dlg = nullptr;
		if (UWorld* W = GetWorld()) if (UGameInstance* GI = W->GetGameInstance()) Dlg = GI->GetSubsystem<UHalloramaDialogueSubsystem>();
		if (!Dlg || TriggerDialogueTreeId.IsEmpty())
		{
			OutFeedback = TEXT("DialogueSubsystem or TreeId unavailable");
			return false;
		}
		FString DlgErr;
		const bool bOk = Dlg->StartDialogue(TriggerDialogueTreeId, DlgErr);
		OutFeedback = bOk ? FString::Printf(TEXT("Dialogue: %s"), *TriggerDialogueTreeId) : DlgErr;
		return bOk;
	}

	if (ActionType == EHalloramaInteractAction::PlayCutscene)
	{
		if (UHalloramaCutsceneSubsystem* CS = ResolveCS())
		{
			FString CsErr;
			CS->PlayCutscene(TriggerCutsceneId, CsErr);
		}
		if (!EmitSignalId.IsEmpty())
		{
			if (UHalloramaSignalBusSubsystem* SB = ResolveSB())
			{
				SB->EmitSignal(EmitSignalId, GetOwner() ? GetOwner()->GetName() : TEXT("interactable"));
			}
		}
		OutFeedback = FString::Printf(TEXT("%s -> %s"), *InteractLabel, *TriggerCutsceneId);
		return true;
	}

	// Default: SetWorldVar + optional deadline/cutscene/signal hooks
	UHalloramaWorldStateSubsystem* WS = ResolveWS();
	if (!WS || TargetVarKey.IsNone())
	{
		OutFeedback = TEXT("WorldState or TargetVarKey missing");
		return false;
	}
	const EHalloramaSetResult Res = WS->SetVar(TargetVarKey, TargetStateValue, FString::Printf(TEXT("interact_%s"), *InteractLabel));
	if (!TriggerDeadlineId.IsEmpty())
	{
		if (UHalloramaDeadlineSubsystem* DL = ResolveDL())
		{
			if (!DL->IsDeadlineActive(TriggerDeadlineId))
			{
				FString DlErr;
				DL->StartDeadline(TriggerDeadlineId, DlErr);
			}
		}
	}
	if (!TriggerCutsceneId.IsEmpty())
	{
		if (UHalloramaCutsceneSubsystem* CS = ResolveCS())
		{
			FString CsErr;
			CS->PlayCutscene(TriggerCutsceneId, CsErr);
		}
	}
	if (!EmitSignalId.IsEmpty())
	{
		if (UHalloramaSignalBusSubsystem* SB = ResolveSB())
		{
			SB->EmitSignal(EmitSignalId, GetOwner() ? GetOwner()->GetName() : TEXT("interactable"));
		}
		else
		{
			TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
			Payload->SetStringField(TEXT("signal_id"), EmitSignalId);
			Payload->SetStringField(TEXT("source"), GetOwner() ? GetOwner()->GetName() : TEXT("interactable"));
			FHalloramaTraceLogger::GetDefault()->LogEvent(TEXT("signal_emitted"), Payload);
		}
	}
	RefreshCachedPrompt();
	OutFeedback = FString::Printf(TEXT("%s -> %s=%u (%s)"), *InteractLabel, *TargetVarKey.ToString(), TargetStateValue, *HalloramaStringUtil::SetResultToString(Res));
	return (Res == EHalloramaSetResult::Ok || Res == EHalloramaSetResult::NoChange);
}
