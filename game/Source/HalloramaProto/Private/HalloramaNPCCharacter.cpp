#include "HalloramaNPCCharacter.h"
#include "HalloramaAIController.h"
#include "HalloramaInteractableComponent.h"
#include "HalloramaWorldStateSubsystem.h"
#include "HalloramaSignalBusSubsystem.h"
#include "HalloramaAttributeSet.h"
#include "Dom/JsonObject.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

AHalloramaNPCCharacter::AHalloramaNPCCharacter()
{
	PrimaryActorTick.bCanEverTick = false;
	PrimaryActorTick.bStartWithTickEnabled = false;

	// Tightening 3: guarantee NPCs auto-possess AHalloramaAIController in world and when spawned dynamically.
	AIControllerClass = AHalloramaAIController::StaticClass();
	AutoPossessAI = EAutoPossessAI::PlacedInWorldOrSpawned;

	InteractableComponent = CreateDefaultSubobject<UHalloramaInteractableComponent>(TEXT("NPCInteractable"));
	InteractableComponent->SetupAttachment(RootComponent);
	InteractableComponent->bInteractionEnabled = false;
}

void AHalloramaNPCCharacter::BeginPlay()
{
	Super::BeginPlay();
	if (!BehaviorId.IsEmpty() && States.Num() == 0)
	{
		const FString Candidate = FPaths::Combine(HalloramaRepoPaths::GetAiBehaviorsDir(), BehaviorId.ToLower() + TEXT(".json"));
		FString IgnoredErr;
		ConfigureFromBehaviorJson(Candidate, IgnoredErr);
	}
	ConfigureDialogueInteract();
	SubscribeSignalsAndVars();
}

void AHalloramaNPCCharacter::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	UnsubscribeAll();
	Super::EndPlay(EndPlayReason);
}

void AHalloramaNPCCharacter::SetDependenciesForTest(UHalloramaWorldStateSubsystem* InWS, UHalloramaSignalBusSubsystem* InSB)
{
	UnsubscribeAll();
	WSOverride = InWS;
	SBOverride = InSB;
	SubscribeSignalsAndVars();
}

UHalloramaWorldStateSubsystem* AHalloramaNPCCharacter::ResolveWS() const
{
	if (UHalloramaWorldStateSubsystem* O = WSOverride.Get()) return O;
	if (UWorld* W = GetWorld()) if (UGameInstance* GI = W->GetGameInstance()) return GI->GetSubsystem<UHalloramaWorldStateSubsystem>();
	return nullptr;
}

UHalloramaSignalBusSubsystem* AHalloramaNPCCharacter::ResolveSB() const
{
	if (UHalloramaSignalBusSubsystem* O = SBOverride.Get()) return O;
	if (UWorld* W = GetWorld()) if (UGameInstance* GI = W->GetGameInstance()) return GI->GetSubsystem<UHalloramaSignalBusSubsystem>();
	return nullptr;
}

void AHalloramaNPCCharacter::ConfigureDialogueInteract()
{
	if (!InteractableComponent)
	{
		return;
	}
	if (!DialogueTreeId.IsEmpty())
	{
		FHalloramaEntityInteractionConfig Cfg;
		Cfg.bHasExplicitConfig = true;
		Cfg.ActionType = EHalloramaInteractAction::StartDialogue;
		Cfg.Label = FString::Printf(TEXT("Talk to %s"), EntityId.IsEmpty() ? *GetName() : *EntityId);
		Cfg.TriggerDialogueTreeId = DialogueTreeId;
		InteractableComponent->ApplyInteractionConfig(Cfg);
	}
}

bool AHalloramaNPCCharacter::ConfigureFromBehaviorJson(const FString& BehaviorJsonPath, FString& OutError)
{
	FString Raw;
	if (!FFileHelper::LoadFileToString(Raw, *BehaviorJsonPath))
	{
		OutError = FString::Printf(TEXT("Unable to read AI behavior JSON: %s"), *BehaviorJsonPath);
		return false;
	}
	TSharedPtr<FJsonObject> Root;
	TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Raw);
	if (!FJsonSerializer::Deserialize(Reader, Root) || !Root.IsValid())
	{
		OutError = FString::Printf(TEXT("Invalid AI behavior JSON: %s"), *BehaviorJsonPath);
		return false;
	}

	BehaviorId = Root->GetStringField(TEXT("behavior_id"));
	CurrentStateId = Root->GetStringField(TEXT("initial_state"));

	const TSharedPtr<FJsonObject>* PercPtr = nullptr;
	if (Root->TryGetObjectField(TEXT("perception"), PercPtr) && PercPtr)
	{
		double Num = 0.0;
		if ((*PercPtr)->TryGetNumberField(TEXT("sight_radius"), Num)) PerceptionConfig.SightRadius = static_cast<float>(Num);
		if ((*PercPtr)->TryGetNumberField(TEXT("lose_sight_radius"), Num)) PerceptionConfig.LoseSightRadius = static_cast<float>(Num);
		if ((*PercPtr)->TryGetNumberField(TEXT("peripheral_vision_deg"), Num)) PerceptionConfig.PeripheralVisionDeg = static_cast<float>(Num);
		if ((*PercPtr)->TryGetNumberField(TEXT("hearing_range"), Num)) PerceptionConfig.HearingRange = static_cast<float>(Num);
		if ((*PercPtr)->TryGetNumberField(TEXT("suspicion_gain_per_sec"), Num)) PerceptionConfig.SuspicionGainPerSec = static_cast<float>(Num);
		if ((*PercPtr)->TryGetNumberField(TEXT("suspicion_decay_per_sec"), Num)) PerceptionConfig.SuspicionDecayPerSec = static_cast<float>(Num);
		if ((*PercPtr)->TryGetNumberField(TEXT("suspicion_threshold"), Num)) PerceptionConfig.SuspicionThreshold = static_cast<float>(Num);
		if ((*PercPtr)->TryGetNumberField(TEXT("hostile_threshold"), Num)) PerceptionConfig.HostileThreshold = static_cast<float>(Num);
		(*PercPtr)->TryGetBoolField(TEXT("pierces_disguise"), PerceptionConfig.bPiercesDisguise);
		if ((*PercPtr)->TryGetNumberField(TEXT("disguise_pierce_radius"), Num)) PerceptionConfig.DisguisePierceRadius = static_cast<float>(Num);
		FString FactionStr;
		if ((*PercPtr)->TryGetStringField(TEXT("faction_tag"), FactionStr) && !FactionStr.IsEmpty())
		{
			PerceptionConfig.FactionTag = FName(*FactionStr);
		}
	}

	if (AHalloramaAIController* AIC = Cast<AHalloramaAIController>(GetController()))
	{
		AIC->ApplyPerceptionConfig(
			PerceptionConfig.SightRadius,
			PerceptionConfig.LoseSightRadius,
			PerceptionConfig.PeripheralVisionDeg,
			PerceptionConfig.HearingRange
		);
	}

	States.Empty();
	const TArray<TSharedPtr<FJsonValue>>* StatesArr = nullptr;
	if (Root->TryGetArrayField(TEXT("states"), StatesArr) && StatesArr)
	{
		for (const TSharedPtr<FJsonValue>& Val : *StatesArr)
		{
			if (!Val.IsValid() || Val->Type != EJson::Object) continue;
			const TSharedPtr<FJsonObject> SObj = Val->AsObject();
			FHalloramaAIStateDef SDef;
			SDef.StateId = SObj->GetStringField(TEXT("state_id"));
			SObj->TryGetStringField(TEXT("dialogue_tree_id"), SDef.DialogueTreeId);
			if (SDef.StateId == CurrentStateId && !SDef.DialogueTreeId.IsEmpty() && DialogueTreeId.IsEmpty())
			{
				DialogueTreeId = SDef.DialogueTreeId;
			}
			const TArray<TSharedPtr<FJsonValue>>* EnterSig = nullptr;
			if (SObj->TryGetArrayField(TEXT("on_enter_signals"), EnterSig) && EnterSig)
			{
				for (const TSharedPtr<FJsonValue>& SV : *EnterSig)
				{
					if (SV.IsValid() && SV->Type == EJson::String) SDef.OnEnterSignals.Add(SV->AsString());
				}
			}
			const TArray<TSharedPtr<FJsonValue>>* TransArr = nullptr;
			if (SObj->TryGetArrayField(TEXT("transitions"), TransArr) && TransArr)
			{
				for (const TSharedPtr<FJsonValue>& TV : *TransArr)
				{
					if (!TV.IsValid() || TV->Type != EJson::Object) continue;
					const TSharedPtr<FJsonObject> TObj = TV->AsObject();
					FHalloramaAITransition Tr;
					Tr.TargetState = TObj->GetStringField(TEXT("target_state"));
					TObj->TryGetStringField(TEXT("listen_signal"), Tr.ListenSignal);
					const TSharedPtr<FJsonObject>* CondPtr = nullptr;
					if (TObj->TryGetObjectField(TEXT("condition"), CondPtr) && CondPtr)
					{
						Tr.bHasCondition = true;
						Tr.Condition.VarKey = FName(*(*CondPtr)->GetStringField(TEXT("var")));
						Tr.Condition.Op = (*CondPtr)->GetStringField(TEXT("op"));
						Tr.Condition.Value = static_cast<uint8>(FMath::RoundToInt((*CondPtr)->GetNumberField(TEXT("value"))));
					}
					SDef.Transitions.Add(Tr);
				}
			}
			States.Add(SDef.StateId, SDef);
		}
	}

	ConfigureDialogueInteract();
	SubscribeSignalsAndVars();
	return true;
}

void AHalloramaNPCCharacter::SubscribeSignalsAndVars()
{
	UnsubscribeAll();
	UHalloramaSignalBusSubsystem* SB = ResolveSB();
	UHalloramaWorldStateSubsystem* WS = ResolveWS();
	for (const TPair<FString, FHalloramaAIStateDef>& Pair : States)
	{
		for (const FHalloramaAITransition& Tr : Pair.Value.Transitions)
		{
			if (!Tr.ListenSignal.IsEmpty() && SB)
			{
				FDelegateHandle H = SB->SubscribeSignal(
					Tr.ListenSignal,
					FOnHalloramaSignalEmitted::FDelegate::CreateUObject(this, &AHalloramaNPCCharacter::HandleSignalReceived)
				);
				SignalHandles.Add(TPair<FString, FDelegateHandle>(Tr.ListenSignal, H));
			}
			if (Tr.bHasCondition && WS)
			{
				FDelegateHandle H = WS->SubscribeVar(
					Tr.Condition.VarKey,
					FOnHalloramaVarChanged::FDelegate::CreateUObject(this, &AHalloramaNPCCharacter::HandleWorldVarChanged)
				);
				VarHandles.Add(TPair<FName, FDelegateHandle>(Tr.Condition.VarKey, H));
			}
		}
	}
}

void AHalloramaNPCCharacter::UnsubscribeAll()
{
	if (UHalloramaSignalBusSubsystem* SB = ResolveSB())
	{
		for (const TPair<FString, FDelegateHandle>& Pair : SignalHandles)
		{
			SB->UnsubscribeSignal(Pair.Key, Pair.Value);
		}
	}
	if (UHalloramaWorldStateSubsystem* WS = ResolveWS())
	{
		for (const TPair<FName, FDelegateHandle>& Pair : VarHandles)
		{
			WS->UnsubscribeVar(Pair.Key, Pair.Value);
		}
	}
	SignalHandles.Empty();
	VarHandles.Empty();
}

void AHalloramaNPCCharacter::HandleSignalReceived(const FString& SignalId, const FString&, const FString&)
{
	if (const FHalloramaAIStateDef* Cur = States.Find(CurrentStateId))
	{
		for (const FHalloramaAITransition& Tr : Cur->Transitions)
		{
			if (Tr.ListenSignal == SignalId)
			{
				TransitionToState(Tr.TargetState, FString::Printf(TEXT("signal_%s"), *SignalId));
				break;
			}
		}
	}
}

void AHalloramaNPCCharacter::HandleWorldVarChanged(FName VarKey, uint8, uint8 NewValue, const FString&)
{
	if (const FHalloramaAIStateDef* Cur = States.Find(CurrentStateId))
	{
		for (const FHalloramaAITransition& Tr : Cur->Transitions)
		{
			if (Tr.bHasCondition && Tr.Condition.VarKey == VarKey && Tr.Condition.Evaluate(NewValue))
			{
				TransitionToState(Tr.TargetState, FString::Printf(TEXT("var_%s"), *VarKey.ToString()));
				break;
			}
		}
	}
}

bool AHalloramaNPCCharacter::TransitionToState(const FString& NewStateId, const FString& Reason)
{
	const FHalloramaAIStateDef* Next = States.Find(NewStateId);
	if (!Next || NewStateId == CurrentStateId)
	{
		return false;
	}
	CurrentStateId = NewStateId;
	if (!Next->DialogueTreeId.IsEmpty())
	{
		DialogueTreeId = Next->DialogueTreeId;
		ConfigureDialogueInteract();
	}
	if (UHalloramaSignalBusSubsystem* SB = ResolveSB())
	{
		for (const FString& SigId : Next->OnEnterSignals)
		{
			SB->EmitSignal(SigId, EntityId.IsEmpty() ? GetName() : EntityId, Reason);
		}
	}
	return true;
}

void AHalloramaNPCCharacter::SetAlertLevel(EHalloramaAlertLevel NewLevel)
{
	if (AlertLevel == NewLevel)
	{
		return;
	}
	AlertLevel = NewLevel;
	OnAlertLevelChanged.Broadcast(EntityId.IsEmpty() ? GetName() : EntityId, NewLevel);
}

EHalloramaAlertLevel AHalloramaNPCCharacter::EvaluatePerceptionStimulus(
	float Distance,
	bool bSightHit,
	float NoiseStrength,
	float DeltaSec,
	const UHalloramaWorldStateSubsystem* WS,
	const UHalloramaAttributeSet* TargetAttrs
)
{
	const UHalloramaWorldStateSubsystem* EffectiveWS = WS ? WS : ResolveWS();
	const float Visibility = TargetAttrs ? TargetAttrs->GetVisibility() : 1.0f;
	const float NoiseAttr = TargetAttrs ? TargetAttrs->GetNoiseLevel() : NoiseStrength;

	// Disguise check: matching State.Disguised.<Faction> passes unless enforcer or inside close pierce radius.
	bool bDisguisedPass = false;
	if (bSightHit && EffectiveWS && !PerceptionConfig.FactionTag.IsNone())
	{
		if (EffectiveWS->HasGameplayTag(PerceptionConfig.FactionTag))
		{
			const bool bPierced = PerceptionConfig.bPiercesDisguise || (Distance <= PerceptionConfig.DisguisePierceRadius);
			if (!bPierced)
			{
				bDisguisedPass = true;
			}
		}
	}

	const bool bHeard = (NoiseStrength > 0.05f || NoiseAttr > 0.55f) && Distance <= PerceptionConfig.HearingRange;
	const bool bSpotted = bSightHit && !bDisguisedPass && Distance <= PerceptionConfig.SightRadius;

	if (bSpotted)
	{
		const float RangeFactor = FMath::Clamp(1.0f - (Distance / FMath::Max(1.0f, PerceptionConfig.SightRadius)) * 0.5f, 0.5f, 1.25f);
		SuspicionValue = FMath::Clamp(SuspicionValue + PerceptionConfig.SuspicionGainPerSec * Visibility * RangeFactor * DeltaSec, 0.0f, PerceptionConfig.HostileThreshold);
	}
	else if (bHeard)
	{
		SuspicionValue = FMath::Clamp(SuspicionValue + PerceptionConfig.SuspicionGainPerSec * FMath::Max(NoiseStrength, 0.35f) * DeltaSec, 0.0f, PerceptionConfig.HostileThreshold);
	}
	else
	{
		SuspicionValue = FMath::Max(0.0f, SuspicionValue - PerceptionConfig.SuspicionDecayPerSec * DeltaSec);
	}

	if (SuspicionValue >= PerceptionConfig.HostileThreshold)
	{
		SetAlertLevel(EHalloramaAlertLevel::Hostile);
	}
	else if (SuspicionValue >= PerceptionConfig.SuspicionThreshold * 2.0f)
	{
		SetAlertLevel(EHalloramaAlertLevel::Searching);
	}
	else if (SuspicionValue >= PerceptionConfig.SuspicionThreshold)
	{
		SetAlertLevel(EHalloramaAlertLevel::Suspicious);
	}
	else
	{
		SetAlertLevel(EHalloramaAlertLevel::Unaware);
	}
	return AlertLevel;
}
