#include "HalloramaDataGameplayAbility.h"
#include "HalloramaAttributeSet.h"
#include "HalloramaAbilitySubsystem.h"
#include "HalloramaWorldStateSubsystem.h"
#include "HalloramaSignalBusSubsystem.h"
#include "HalloramaAnimSequenceSubsystem.h"
#include "HalloramaFluidTraversalComponent.h"
#include "HalloramaTraceLogger.h"
#include "AbilitySystemComponent.h"
#include "Dom/JsonObject.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"

UHalloramaDataGameplayAbility::UHalloramaDataGameplayAbility()
{
	InstancingPolicy = EGameplayAbilityInstancingPolicy::InstancedPerActor;
}

bool UHalloramaDataGameplayAbility::CanActivateAbility(
	const FGameplayAbilitySpecHandle Handle,
	const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayTagContainer* SourceTags,
	const FGameplayTagContainer* TargetTags,
	FGameplayTagContainer* OptionalRelevantTags
) const
{
	if (!Super::CanActivateAbility(Handle, ActorInfo, SourceTags, TargetTags, OptionalRelevantTags))
	{
		return false;
	}
	if (!ActorInfo || !ActorInfo->AbilitySystemComponent.IsValid())
	{
		return false;
	}
	const FGameplayAbilitySpec* Spec = ActorInfo->AbilitySystemComponent->FindAbilitySpecFromHandle(Handle);
	const UHalloramaAbilityDefObject* DefObj = Spec ? Cast<UHalloramaAbilityDefObject>(Spec->SourceObject) : nullptr;
	if (!DefObj)
	{
		return true;
	}
	UWorld* W = ActorInfo->OwnerActor.IsValid() ? ActorInfo->OwnerActor->GetWorld() : nullptr;
	UGameInstance* GI = W ? W->GetGameInstance() : nullptr;
	UHalloramaWorldStateSubsystem* WS = GI ? GI->GetSubsystem<UHalloramaWorldStateSubsystem>() : nullptr;
	if (WS)
	{
		for (const FName& BlockTag : DefObj->Def.BlockedByTags)
		{
			if (WS->HasGameplayTag(BlockTag))
			{
				return false;
			}
		}
	}
	return true;
}

void UHalloramaDataGameplayAbility::ActivateAbility(
	const FGameplayAbilitySpecHandle Handle,
	const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo,
	const FGameplayEventData* TriggerEventData
)
{
	Super::ActivateAbility(Handle, ActorInfo, ActivationInfo, TriggerEventData);
	if (ActorInfo && ActorInfo->AbilitySystemComponent.IsValid())
	{
		if (const FGameplayAbilitySpec* Spec = ActorInfo->AbilitySystemComponent->FindAbilitySpecFromHandle(Handle))
		{
			if (const UHalloramaAbilityDefObject* DefObj = Cast<UHalloramaAbilityDefObject>(Spec->SourceObject))
			{
				UWorld* W = ActorInfo->OwnerActor.IsValid() ? ActorInfo->OwnerActor->GetWorld() : nullptr;
				UGameInstance* GI = W ? W->GetGameInstance() : nullptr;
				if (GI)
				{
					if (UHalloramaAbilitySubsystem* AS = GI->GetSubsystem<UHalloramaAbilitySubsystem>())
					{
						FString Ignored;
						AS->ExecuteGrantedDef(ActorInfo->AbilitySystemComponent.Get(), DefObj->Def, Ignored);
					}
				}
			}
		}
	}
	EndAbility(Handle, ActorInfo, ActivationInfo, true, false);
}

bool UHalloramaDataGameplayAbility::ExecuteDefinitionOnActor(
	UAbilitySystemComponent* ASC,
	const FHalloramaAbilityDefinition& Def,
	UHalloramaWorldStateSubsystem* WS,
	UHalloramaSignalBusSubsystem* SB,
	UHalloramaAnimSequenceSubsystem* AnimSub,
	double NowSec,
	double& InOutCooldownReadyAt,
	FString& OutFeedback
)
{
	if (!ASC)
	{
		OutFeedback = TEXT("AbilitySystemComponent missing");
		return false;
	}

	if (NowSec < InOutCooldownReadyAt)
	{
		OutFeedback = FString::Printf(TEXT("%s on cooldown (%.1fs)"), *Def.DisplayName, InOutCooldownReadyAt - NowSec);
		return false;
	}

	// Check blocked_by_tags against WorldState canonical dynamic tag store
	if (WS)
	{
		for (const FName& BlockTag : Def.BlockedByTags)
		{
			if (WS->HasGameplayTag(BlockTag))
			{
				OutFeedback = FString::Printf(TEXT("%s blocked by tag '%s'"), *Def.DisplayName, *BlockTag.ToString());
				return false;
			}
		}
	}

	// Resource validation & deduction
	const UHalloramaAttributeSet* Attrs = ASC->GetSet<UHalloramaAttributeSet>();
	if (Def.CostAmount > 0.0f && Attrs)
	{
		const FString Res = Def.CostResource.ToLower();
		if (Res == TEXT("stamina"))
		{
			if (Attrs->GetStamina() < Def.CostAmount)
			{
				OutFeedback = FString::Printf(TEXT("Insufficient Stamina for %s"), *Def.DisplayName);
				return false;
			}
			ASC->SetNumericAttributeBase(UHalloramaAttributeSet::GetStaminaAttribute(), FMath::Max(0.0f, Attrs->GetStamina() - Def.CostAmount));
		}
		else if (Res == TEXT("health"))
		{
			if (Attrs->GetHealth() <= Def.CostAmount)
			{
				OutFeedback = FString::Printf(TEXT("Insufficient Health for %s"), *Def.DisplayName);
				return false;
			}
			ASC->SetNumericAttributeBase(UHalloramaAttributeSet::GetHealthAttribute(), FMath::Max(1.0f, Attrs->GetHealth() - Def.CostAmount));
		}
		else
		{
			// Default shared pool: Focus (energy / mana)
			if (Attrs->GetFocus() < Def.CostAmount)
			{
				OutFeedback = FString::Printf(TEXT("Insufficient Focus for %s"), *Def.DisplayName);
				return false;
			}
			ASC->SetNumericAttributeBase(UHalloramaAttributeSet::GetFocusAttribute(), FMath::Max(0.0f, Attrs->GetFocus() - Def.CostAmount));
		}
	}

	if (Def.CooldownSec > 0.0)
	{
		InOutCooldownReadyAt = NowSec + Def.CooldownSec;
	}

	// Mutate tags safely via dynamic TSet<FName> store
	if (WS)
	{
		for (const FName& RemTag : Def.RemovesTags)
		{
			WS->RemoveGameplayTag(RemTag, FString::Printf(TEXT("ability_%s"), *Def.AbilityId));
		}
		for (const FName& GrantTag : Def.GrantedTags)
		{
			WS->AddGameplayTag(GrantTag, FString::Printf(TEXT("ability_%s"), *Def.AbilityId));
		}
		for (const FHalloramaAbilityEffect& Eff : Def.Effects)
		{
			if (!Eff.VarKey.IsNone())
			{
				WS->SetVar(Eff.VarKey, Eff.SetValue, Eff.Reason.IsEmpty() ? FString::Printf(TEXT("ability_%s"), *Def.AbilityId) : Eff.Reason);
			}
		}
	}

	// Traversal dash impulse hook
	if (Def.TargetMode.Equals(TEXT("dash"), ESearchCase::IgnoreCase) || Def.DashDistance > 0.0f)
	{
		if (AActor* Avatar = ASC->GetAvatarActor())
		{
			if (UHalloramaFluidTraversalComponent* Trav = Avatar->FindComponentByClass<UHalloramaFluidTraversalComponent>())
			{
				const float Dist = Def.DashDistance > 0.0f ? Def.DashDistance : 450.0f;
				const float Dur = Def.DurationSec > 0.0f ? Def.DurationSec : 0.18f;
				Trav->ExecuteDashImpulse(Avatar->GetActorForwardVector(), Dist, Dur);
			}
		}
	}

	// Signal bus emissions
	const FString SourceName = ASC->GetAvatarActor() ? ASC->GetAvatarActor()->GetName() : TEXT("gas_ability");
	if (SB)
	{
		for (const FString& SigId : Def.EmitsSignals)
		{
			SB->EmitSignal(SigId, SourceName);
		}
	}

	// Composite animation sequence hook
	if (AnimSub && !Def.AnimSeqId.IsEmpty())
	{
		FString AnimErr;
		AnimSub->PlaySequence(FName(*SourceName), Def.AnimSeqId, AnimErr);
	}

	// VFX cue trace log (safe under -NullRHI)
	if (!Def.VfxCue.IsEmpty())
	{
		TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
		Payload->SetStringField(TEXT("ability_id"), Def.AbilityId);
		Payload->SetStringField(TEXT("vfx_cue"), Def.VfxCue);
		Payload->SetStringField(TEXT("source"), SourceName);
		FHalloramaTraceLogger::GetDefault()->LogEvent(TEXT("vfx_cue_triggered"), Payload);
	}

	OutFeedback = FString::Printf(TEXT("Activated %s (%s)"), *Def.DisplayName, *Def.Kind);
	return true;
}
