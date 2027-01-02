#include "HalloramaDestructionComponent.h"
#include "HalloramaEntityActor.h"
#include "HalloramaWorldStateSubsystem.h"
#include "HalloramaSignalBusSubsystem.h"
#include "HalloramaTraceLogger.h"
#include "Dom/JsonObject.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

UHalloramaDestructionComponent::UHalloramaDestructionComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
	PrimaryComponentTick.bStartWithTickEnabled = false;
}

void UHalloramaDestructionComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	UnsubscribeTriggers();
	Super::EndPlay(EndPlayReason);
}

void UHalloramaDestructionComponent::SetDependenciesForTest(UHalloramaWorldStateSubsystem* InWS, UHalloramaSignalBusSubsystem* InSB)
{
	UnsubscribeTriggers();
	WSOverride = InWS;
	SBOverride = InSB;
	SubscribeTriggers();
}

UHalloramaWorldStateSubsystem* UHalloramaDestructionComponent::ResolveWS() const
{
	if (UHalloramaWorldStateSubsystem* O = WSOverride.Get()) return O;
	if (UWorld* W = GetWorld()) if (UGameInstance* GI = W->GetGameInstance()) return GI->GetSubsystem<UHalloramaWorldStateSubsystem>();
	return nullptr;
}

UHalloramaSignalBusSubsystem* UHalloramaDestructionComponent::ResolveSB() const
{
	if (UHalloramaSignalBusSubsystem* O = SBOverride.Get()) return O;
	if (UWorld* W = GetWorld()) if (UGameInstance* GI = W->GetGameInstance()) return GI->GetSubsystem<UHalloramaSignalBusSubsystem>();
	return nullptr;
}

bool UHalloramaDestructionComponent::LoadRulesForEntity(const FString& EntityId, const TArray<FString>& RuleIds, const FString& RulesDir, FString& OutError)
{
	UnsubscribeTriggers();
	Rules.Empty();
	if (!IFileManager::Get().DirectoryExists(*RulesDir))
	{
		return true;
	}
	TArray<FString> Files;
	IFileManager::Get().FindFiles(Files, *FPaths::Combine(RulesDir, TEXT("*.json")), true, false);
	Files.Sort();

	for (const FString& FileName : Files)
	{
		const FString FullPath = FPaths::Combine(RulesDir, FileName);
		FString Raw;
		if (!FFileHelper::LoadFileToString(Raw, *FullPath))
		{
			OutError = FString::Printf(TEXT("Failed reading destruction rule: %s"), *FullPath);
			return false;
		}
		TSharedPtr<FJsonObject> Root;
		TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Raw);
		if (!FJsonSerializer::Deserialize(Reader, Root) || !Root.IsValid())
		{
			OutError = FString::Printf(TEXT("Invalid JSON in destruction rule: %s"), *FullPath);
			return false;
		}

		const FString RuleId = Root->GetStringField(TEXT("rule_id"));
		const FString TargetId = Root->GetStringField(TEXT("target_entity_id"));
		if (!RuleIds.Contains(RuleId) && TargetId != EntityId)
		{
			continue;
		}

		FHalloramaDestructionRuleDef R;
		R.RuleId = RuleId;
		R.TargetEntityId = TargetId;
		Root->TryGetStringField(TEXT("trigger"), R.Trigger);
		double Th = 0.0;
		if (Root->TryGetNumberField(TEXT("threshold"), Th)) R.Threshold = static_cast<float>(Th);
		FString TagStr;
		if (Root->TryGetStringField(TEXT("trigger_tag"), TagStr) && !TagStr.IsEmpty()) R.TriggerTag = FName(*TagStr);
		Root->TryGetStringField(TEXT("trigger_signal"), R.TriggerSignal);
		double ResState = 2.0;
		if (Root->TryGetNumberField(TEXT("result_state"), ResState)) R.ResultState = static_cast<uint8>(FMath::Clamp(FMath::RoundToInt(ResState), 1, 2));
		FString PersStr;
		if (Root->TryGetStringField(TEXT("persistence"), PersStr))
		{
			HalloramaStringUtil::StringToPersistence(PersStr, R.Persistence);
		}
		Root->TryGetStringField(TEXT("vfx_cue"), R.VfxCue);
		Root->TryGetStringField(TEXT("debris_asset_ref"), R.DebrisAssetRef);

		const TSharedPtr<FJsonObject>* CondPtr = nullptr;
		if (Root->TryGetObjectField(TEXT("trigger_condition"), CondPtr) && CondPtr)
		{
			R.bHasCondition = true;
			R.TriggerCondition.VarKey = FName(*(*CondPtr)->GetStringField(TEXT("var")));
			R.TriggerCondition.Op = (*CondPtr)->GetStringField(TEXT("op"));
			R.TriggerCondition.Value = static_cast<uint8>(FMath::RoundToInt((*CondPtr)->GetNumberField(TEXT("value"))));
		}

		const TArray<TSharedPtr<FJsonValue>>* EffPtr = nullptr;
		if (Root->TryGetArrayField(TEXT("effects"), EffPtr) && EffPtr)
		{
			for (const TSharedPtr<FJsonValue>& V : *EffPtr)
			{
				if (!V.IsValid() || V->Type != EJson::Object) continue;
				const TSharedPtr<FJsonObject> EO = V->AsObject();
				R.Effects.Add(TPair<FName, uint8>(
					FName(*EO->GetStringField(TEXT("var"))),
					static_cast<uint8>(FMath::Clamp(FMath::RoundToInt(EO->GetNumberField(TEXT("set_value"))), 0, 255))
				));
			}
		}
		const TArray<TSharedPtr<FJsonValue>>* SigPtr = nullptr;
		if (Root->TryGetArrayField(TEXT("emits_signals"), SigPtr) && SigPtr)
		{
			for (const TSharedPtr<FJsonValue>& V : *SigPtr)
			{
				if (V.IsValid() && V->Type == EJson::String) R.EmitsSignals.Add(V->AsString());
			}
		}
		Rules.Add(R);
	}
	SubscribeTriggers();
	return true;
}

void UHalloramaDestructionComponent::SubscribeTriggers()
{
	UHalloramaSignalBusSubsystem* SB = ResolveSB();
	UHalloramaWorldStateSubsystem* WS = ResolveWS();
	for (const FHalloramaDestructionRuleDef& R : Rules)
	{
		if (R.Trigger == TEXT("signal") && !R.TriggerSignal.IsEmpty() && SB)
		{
			FDelegateHandle H = SB->SubscribeSignal(
				R.TriggerSignal,
				FOnHalloramaSignalEmitted::FDelegate::CreateUObject(this, &UHalloramaDestructionComponent::HandleSignal)
			);
			SignalHandles.Add(TPair<FString, FDelegateHandle>(R.TriggerSignal, H));
		}
		if (R.Trigger == TEXT("world_var") && R.bHasCondition && WS)
		{
			FDelegateHandle H = WS->SubscribeVar(
				R.TriggerCondition.VarKey,
				FOnHalloramaVarChanged::FDelegate::CreateUObject(this, &UHalloramaDestructionComponent::HandleWorldVar)
			);
			VarHandles.Add(TPair<FName, FDelegateHandle>(R.TriggerCondition.VarKey, H));
		}
	}
}

void UHalloramaDestructionComponent::UnsubscribeTriggers()
{
	if (UHalloramaSignalBusSubsystem* SB = ResolveSB())
	{
		for (const TPair<FString, FDelegateHandle>& Pair : SignalHandles) SB->UnsubscribeSignal(Pair.Key, Pair.Value);
	}
	if (UHalloramaWorldStateSubsystem* WS = ResolveWS())
	{
		for (const TPair<FName, FDelegateHandle>& Pair : VarHandles) WS->UnsubscribeVar(Pair.Key, Pair.Value);
	}
	SignalHandles.Empty();
	VarHandles.Empty();
}

void UHalloramaDestructionComponent::HandleSignal(const FString& SignalId, const FString&, const FString&)
{
	EvaluateTrigger(TEXT("signal"), 0.0f, NAME_None, SignalId);
}

void UHalloramaDestructionComponent::HandleWorldVar(FName VarKey, uint8, uint8 NewValue, const FString&)
{
	for (const FHalloramaDestructionRuleDef& R : Rules)
	{
		if (R.Trigger == TEXT("world_var") && R.bHasCondition && R.TriggerCondition.VarKey == VarKey && R.TriggerCondition.Evaluate(NewValue))
		{
			ApplyBreakRule(R);
			return;
		}
	}
}

bool UHalloramaDestructionComponent::EvaluateTrigger(const FString& TriggerType, float Magnitude, FName TagName, const FString& SignalId)
{
	if (bLockedBroken)
	{
		LastEvalResult = TEXT("LOCKED_ALREADY_BROKEN");
		return false;
	}
	for (const FHalloramaDestructionRuleDef& R : Rules)
	{
		if (R.Trigger != TriggerType) continue;
		if (TriggerType == TEXT("damage"))
		{
			if (Magnitude < R.Threshold)
			{
				LastEvalResult = TEXT("STAYS SAFE");
				return false;
			}
			ApplyBreakRule(R);
			return true;
		}
		if (TriggerType == TEXT("ability_tag") && !R.TriggerTag.IsNone() && R.TriggerTag == TagName)
		{
			ApplyBreakRule(R);
			return true;
		}
		if (TriggerType == TEXT("signal") && !R.TriggerSignal.IsEmpty() && R.TriggerSignal == SignalId)
		{
			ApplyBreakRule(R);
			return true;
		}
	}
	LastEvalResult = TEXT("STAYS SAFE");
	return false;
}

void UHalloramaDestructionComponent::ApplyBreakRule(const FHalloramaDestructionRuleDef& Rule)
{
	bRuleTriggered = true;
	LastEvalResult = TEXT("BREAKS");
	if (Rule.Persistence == EHalloramaPersistence::Locked)
	{
		bLockedBroken = true;
	}

	AHalloramaEntityActor* Ent = Cast<AHalloramaEntityActor>(GetOwner());
	if (Ent)
	{
		Ent->ApplyState(Rule.ResultState, FString::Printf(TEXT("destruction_%s"), *Rule.RuleId));
	}

	// Tightening 4: volatile mutates LOCAL actor state only (zero WorldState writes).
	if (Rule.Persistence != EHalloramaPersistence::Volatile)
	{
		if (UHalloramaWorldStateSubsystem* WS = ResolveWS())
		{
			if (Ent && !Ent->WorldVarKey.IsNone())
			{
				WS->SetVar(Ent->WorldVarKey, Rule.ResultState, FString::Printf(TEXT("destruction_%s"), *Rule.RuleId));
			}
			for (const TPair<FName, uint8>& Eff : Rule.Effects)
			{
				WS->SetVar(Eff.Key, Eff.Value, FString::Printf(TEXT("destruction_%s"), *Rule.RuleId));
			}
		}
	}

	if (UHalloramaSignalBusSubsystem* SB = ResolveSB())
	{
		for (const FString& SigId : Rule.EmitsSignals)
		{
			SB->EmitSignal(SigId, Rule.TargetEntityId);
		}
	}

	TriggerNiagaraOrTraceVfx(Rule);
}

void UHalloramaDestructionComponent::TriggerNiagaraOrTraceVfx(const FHalloramaDestructionRuleDef& Rule)
{
	LastVfxCue = Rule.VfxCue;
	if (Rule.VfxCue.IsEmpty())
	{
		return;
	}

	if (!IsRunningCommandlet() && !IsRunningDedicatedServer() && GEngine && GEngine->GameViewport && GetOwner())
	{
		if (Rule.VfxCue.StartsWith(TEXT("/Game/")))
		{
			if (UNiagaraSystem* Sys = Cast<UNiagaraSystem>(StaticLoadObject(UNiagaraSystem::StaticClass(), nullptr, *Rule.VfxCue, nullptr, LOAD_Quiet | LOAD_NoWarn)))
			{
				UNiagaraFunctionLibrary::SpawnSystemAtLocation(GetWorld(), Sys, GetOwner()->GetActorLocation(), GetOwner()->GetActorRotation());
			}
		}
	}

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("rule_id"), Rule.RuleId);
	Payload->SetStringField(TEXT("vfx_cue"), Rule.VfxCue);
	Payload->SetStringField(TEXT("persistence"), HalloramaStringUtil::PersistenceToString(Rule.Persistence));
	FHalloramaTraceLogger::GetDefault()->LogEvent(TEXT("destruction_vfx_cue"), Payload);
}
