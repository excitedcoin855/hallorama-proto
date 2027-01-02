#include "HalloramaDeadlineSubsystem.h"
#include "HalloramaWorldStateSubsystem.h"
#include "HalloramaTraceLogger.h"
#include "HalloramaProtoModule.h"
#include "Dom/JsonObject.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

void UHalloramaDeadlineSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	Collection.InitializeDependency<UHalloramaWorldStateSubsystem>();
	TraceLogger = FHalloramaTraceLogger::GetDefault();

	FString Err;
	const FString MissionsDir = FPaths::Combine(HalloramaRepoPaths::GetRepoRoot(), TEXT("data"), TEXT("missions"));
	if (!LoadMissionsFromDir(MissionsDir, Err))
	{
		UE_LOG(LogHallorama, Error, TEXT("DeadlineSubsystem failed loading missions: %s"), *Err);
	}
}

void UHalloramaDeadlineSubsystem::Deinitialize()
{
	ClearAllActiveDeadlines();
	Super::Deinitialize();
}

void UHalloramaDeadlineSubsystem::SetDependenciesForTest(
	UHalloramaWorldStateSubsystem* InWS,
	TSharedPtr<FHalloramaTraceLogger> InLogger
)
{
	WorldStateOverride = InWS;
	TraceLogger = InLogger.IsValid() ? InLogger : FHalloramaTraceLogger::GetDefault();
}

UHalloramaWorldStateSubsystem* UHalloramaDeadlineSubsystem::ResolveWorldState() const
{
	if (UHalloramaWorldStateSubsystem* Override = WorldStateOverride.Get())
	{
		return Override;
	}
	if (UGameInstance* GI = GetGameInstance())
	{
		return GI->GetSubsystem<UHalloramaWorldStateSubsystem>();
	}
	return nullptr;
}

double UHalloramaDeadlineSubsystem::GetDrainRate() const
{
	switch (DifficultyMode)
	{
	case EHalloramaDifficultyMode::Normal:  return 1.0;
	case EHalloramaDifficultyMode::Relaxed: return 1.0 / 1.5;
	case EHalloramaDifficultyMode::NoFail:  return 0.0;
	default:                                 return 1.0;
	}
}

bool UHalloramaDeadlineSubsystem::LoadMissionsFromDir(const FString& MissionsDir, FString& OutError)
{
	TArray<FString> Files;
	IFileManager::Get().FindFiles(Files, *FPaths::Combine(MissionsDir, TEXT("*.json")), true, false);
	Files.Sort();

	if (Files.Num() == 0)
	{
		OutError = FString::Printf(TEXT("No mission JSON files found in %s"), *MissionsDir);
		return false;
	}

	Definitions.Empty();
	for (const FString& FileName : Files)
	{
		const FString FullPath = FPaths::Combine(MissionsDir, FileName);
		FString Raw;
		if (!FFileHelper::LoadFileToString(Raw, *FullPath))
		{
			OutError = FString::Printf(TEXT("Failed to read mission file: %s"), *FullPath);
			return false;
		}
		TSharedPtr<FJsonObject> Root;
		TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Raw);
		if (!FJsonSerializer::Deserialize(Reader, Root) || !Root.IsValid())
		{
			OutError = FString::Printf(TEXT("Invalid JSON in mission file: %s"), *FullPath);
			return false;
		}

		const FString MissionId = Root->GetStringField(TEXT("mission_id"));
		const TArray<TSharedPtr<FJsonValue>>* DeadlinesPtr = nullptr;
		if (!Root->TryGetArrayField(TEXT("deadlines"), DeadlinesPtr) || !DeadlinesPtr)
		{
			continue;
		}

		for (const TSharedPtr<FJsonValue>& Val : *DeadlinesPtr)
		{
			if (!Val.IsValid() || Val->Type != EJson::Object)
			{
				continue;
			}
			const TSharedPtr<FJsonObject> DlObj = Val->AsObject();
			FHalloramaDeadlineDefinition Def;
			Def.DeadlineId = DlObj->GetStringField(TEXT("deadline_id"));
			Def.MissionId = MissionId;
			Def.DurationSec = DlObj->GetNumberField(TEXT("duration_sec"));
			Def.bPauseInCutscene = DlObj->GetBoolField(TEXT("pause_in_cutscene"));
			Def.bIncludeTeleportTravel = DlObj->GetBoolField(TEXT("include_teleport_travel"));
			Def.FallbackRule = DlObj->GetStringField(TEXT("fallback_rule"));

			const TSharedPtr<FJsonObject>* ScPtr = nullptr;
			if (DlObj->TryGetObjectField(TEXT("success_condition"), ScPtr) && ScPtr)
			{
				Def.bHasSuccessCondition = true;
				Def.SuccessCondition.VarKey = FName(*(*ScPtr)->GetStringField(TEXT("var")));
				Def.SuccessCondition.Op = (*ScPtr)->GetStringField(TEXT("op"));
				Def.SuccessCondition.Value = static_cast<uint8>(FMath::RoundToInt((*ScPtr)->GetNumberField(TEXT("value"))));
			}

			const TSharedPtr<FJsonObject>* FaPtr = nullptr;
			if (DlObj->TryGetObjectField(TEXT("fallback_action"), FaPtr) && FaPtr)
			{
				(*FaPtr)->TryGetStringField(TEXT("description"), Def.FallbackDescription);
				(*FaPtr)->TryGetStringField(TEXT("cutscene_id"), Def.FallbackCutsceneId);
				(*FaPtr)->TryGetStringField(TEXT("spawn_entity_id"), Def.FallbackSpawnEntityId);

				const TArray<TSharedPtr<FJsonValue>>* EffsPtr = nullptr;
				if ((*FaPtr)->TryGetArrayField(TEXT("effects"), EffsPtr) && EffsPtr)
				{
					for (const TSharedPtr<FJsonValue>& EffVal : *EffsPtr)
					{
						if (!EffVal.IsValid() || EffVal->Type != EJson::Object)
						{
							continue;
						}
						const TSharedPtr<FJsonObject> EffObj = EffVal->AsObject();
						FHalloramaDeadlineEffect Eff;
						Eff.VarKey = FName(*EffObj->GetStringField(TEXT("var")));
						Eff.SetValue = static_cast<uint8>(FMath::RoundToInt(EffObj->GetNumberField(TEXT("set_value"))));
						EffObj->TryGetStringField(TEXT("reason"), Eff.Reason);
						Def.FallbackEffects.Add(Eff);
					}
				}
			}
			Definitions.Add(Def.DeadlineId, Def);
		}
	}
	return true;
}

bool UHalloramaDeadlineSubsystem::ShouldBePaused(const FHalloramaDeadlineDefinition& Def) const
{
	return (bInCutscene && Def.bPauseInCutscene) || (DifficultyMode == EHalloramaDifficultyMode::NoFail);
}

void UHalloramaDeadlineSubsystem::SnapshotLiveRemaining(FHalloramaActiveDeadlineState& State)
{
	UWorld* World = GetWorld();
	if (!World || !State.ExpiryTimerHandle.IsValid())
	{
		return;
	}
	FTimerManager& TM = World->GetTimerManager();
	if (TM.IsTimerActive(State.ExpiryTimerHandle))
	{
		const float RealRemaining = TM.GetTimerRemaining(State.ExpiryTimerHandle);
		const double Rate = GetDrainRate();
		if (RealRemaining >= 0.0f && Rate > 0.0)
		{
			// Convert scaled wall-clock remaining back into canonical base T_m remaining_sec
			State.RemainingSec = FMath::Max(0.0, static_cast<double>(RealRemaining) * Rate);
		}
	}
}

void UHalloramaDeadlineSubsystem::ScheduleOrClearTimer(FHalloramaActiveDeadlineState& State)
{
	const FHalloramaDeadlineDefinition* Def = Definitions.Find(State.DeadlineId);
	if (!Def)
	{
		return;
	}
	State.bPaused = ShouldBePaused(*Def);

	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}
	FTimerManager& TM = World->GetTimerManager();
	TM.ClearTimer(State.ExpiryTimerHandle);

	if (State.bPaused || State.RemainingSec <= 0.0)
	{
		return;
	}

	const double Rate = GetDrainRate();
	if (Rate <= 0.0)
	{
		return;
	}

	const float ScaledSec = static_cast<float>(State.RemainingSec / Rate);
	const FString CapturedId = State.DeadlineId;
	TM.SetTimer(
		State.ExpiryTimerHandle,
		FTimerDelegate::CreateUObject(this, &UHalloramaDeadlineSubsystem::HandleDeadlineExpired, CapturedId),
		ScaledSec,
		false
	);
}

void UHalloramaDeadlineSubsystem::BindSuccessSubscription(
	FHalloramaActiveDeadlineState& State,
	const FHalloramaDeadlineDefinition& Def
)
{
	UnbindSuccessSubscription(State, Def);
	UHalloramaWorldStateSubsystem* WS = ResolveWorldState();
	if (!WS || !Def.bHasSuccessCondition)
	{
		return;
	}
	State.SuccessSubHandle = WS->SubscribeVar(
		Def.SuccessCondition.VarKey,
		FOnHalloramaVarChanged::FDelegate::CreateUObject(
			this,
			&UHalloramaDeadlineSubsystem::HandleSuccessVarChanged
		)
	);
}

void UHalloramaDeadlineSubsystem::UnbindSuccessSubscription(
	FHalloramaActiveDeadlineState& State,
	const FHalloramaDeadlineDefinition& Def
)
{
	if (!State.SuccessSubHandle.IsValid())
	{
		return;
	}
	if (UHalloramaWorldStateSubsystem* WS = ResolveWorldState())
	{
		WS->UnsubscribeVar(Def.SuccessCondition.VarKey, State.SuccessSubHandle);
	}
	State.SuccessSubHandle.Reset();
}

void UHalloramaDeadlineSubsystem::HandleSuccessVarChanged(FName, uint8, uint8, const FString&)
{
	UHalloramaWorldStateSubsystem* WS = ResolveWorldState();
	if (!WS)
	{
		return;
	}
	TArray<FString> Completed;
	for (const TPair<FString, FHalloramaActiveDeadlineState>& Pair : ActiveDeadlines)
	{
		const FHalloramaDeadlineDefinition* Def = Definitions.Find(Pair.Key);
		if (Def && Def->bHasSuccessCondition)
		{
			const uint8 Val = WS->GetVar(Def->SuccessCondition.VarKey);
			if (Def->SuccessCondition.Evaluate(Val))
			{
				Completed.Add(Pair.Key);
			}
		}
	}
	for (const FString& DlId : Completed)
	{
		CancelDeadline(DlId, TEXT("success_condition_met"));
	}
}

bool UHalloramaDeadlineSubsystem::StartDeadline(const FString& DeadlineId, FString& OutError)
{
	const FHalloramaDeadlineDefinition* Def = Definitions.Find(DeadlineId);
	if (!Def)
	{
		OutError = FString::Printf(TEXT("Unknown deadline_id '%s'"), *DeadlineId);
		return false;
	}

	if (UHalloramaWorldStateSubsystem* WS = ResolveWorldState())
	{
		if (Def->bHasSuccessCondition &&
			Def->SuccessCondition.Evaluate(WS->GetVar(Def->SuccessCondition.VarKey)))
		{
			OutError = FString::Printf(TEXT("Deadline '%s' already satisfied"), *DeadlineId);
			return false;
		}
	}

	if (ActiveDeadlines.Contains(DeadlineId))
	{
		CancelDeadline(DeadlineId, TEXT("restart"));
	}

	FHalloramaActiveDeadlineState NewState;
	NewState.DeadlineId = DeadlineId;
	NewState.RemainingSec = Def->DurationSec;
	NewState.bPaused = ShouldBePaused(*Def);
	BindSuccessSubscription(NewState, *Def);
	ScheduleOrClearTimer(NewState);
	ActiveDeadlines.Add(DeadlineId, NewState);
	RefreshDisplayHeartbeatTimer();
	BroadcastPrimaryDeadlineState();

	if (!TraceLogger.IsValid())
	{
		TraceLogger = FHalloramaTraceLogger::GetDefault();
	}
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("deadline_id"), DeadlineId);
	Payload->SetNumberField(TEXT("remaining_sec"), NewState.RemainingSec);
	Payload->SetBoolField(TEXT("paused"), NewState.bPaused);
	TraceLogger->LogEvent(TEXT("deadline_started"), Payload);
	return true;
}

bool UHalloramaDeadlineSubsystem::AdvanceTimer(const FString& DeadlineId, double DeltaSec, FString& OutError)
{
	FHalloramaActiveDeadlineState* State = ActiveDeadlines.Find(DeadlineId);
	if (!State)
	{
		OutError = FString::Printf(TEXT("Deadline '%s' is not active"), *DeadlineId);
		return false;
	}
	const FHalloramaDeadlineDefinition* Def = Definitions.Find(DeadlineId);
	if (!Def)
	{
		OutError = FString::Printf(TEXT("Missing definition for '%s'"), *DeadlineId);
		return false;
	}

	SnapshotLiveRemaining(*State);
	if (bInCutscene && Def->bPauseInCutscene)
	{
		return true;
	}
	if (DifficultyMode == EHalloramaDifficultyMode::NoFail)
	{
		return true;
	}

	const double Drain = FMath::Max(0.0, DeltaSec) * GetDrainRate();
	State->RemainingSec = FMath::Max(0.0, State->RemainingSec - Drain);

	if (State->RemainingSec <= 0.0)
	{
		ExecuteExpiry(DeadlineId);
	}
	else
	{
		ScheduleOrClearTimer(*State);
	}
	return true;
}

bool UHalloramaDeadlineSubsystem::CancelDeadline(const FString& DeadlineId, const FString& Reason)
{
	FHalloramaActiveDeadlineState* State = ActiveDeadlines.Find(DeadlineId);
	if (!State)
	{
		return false;
	}
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(State->ExpiryTimerHandle);
	}
	if (const FHalloramaDeadlineDefinition* Def = Definitions.Find(DeadlineId))
	{
		UnbindSuccessSubscription(*State, *Def);
	}
	ActiveDeadlines.Remove(DeadlineId);
	RefreshDisplayHeartbeatTimer();
	BroadcastPrimaryDeadlineState();

	if (!TraceLogger.IsValid())
	{
		TraceLogger = FHalloramaTraceLogger::GetDefault();
	}
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("deadline_id"), DeadlineId);
	Payload->SetStringField(TEXT("reason"), Reason);
	TraceLogger->LogEvent(TEXT("deadline_canceled"), Payload);
	return true;
}

void UHalloramaDeadlineSubsystem::SetDifficultyMode(EHalloramaDifficultyMode Mode)
{
	// Snapshot live remaining time at OLD rate before changing mode & rescheduling!
	for (TPair<FString, FHalloramaActiveDeadlineState>& Pair : ActiveDeadlines)
	{
		SnapshotLiveRemaining(Pair.Value);
	}
	DifficultyMode = Mode;
	for (TPair<FString, FHalloramaActiveDeadlineState>& Pair : ActiveDeadlines)
	{
		ScheduleOrClearTimer(Pair.Value);
	}
	BroadcastPrimaryDeadlineState();
}

void UHalloramaDeadlineSubsystem::SetInCutscene(bool bNowInCutscene)
{
	if (bInCutscene == bNowInCutscene)
	{
		return;
	}
	for (TPair<FString, FHalloramaActiveDeadlineState>& Pair : ActiveDeadlines)
	{
		SnapshotLiveRemaining(Pair.Value);
	}
	bInCutscene = bNowInCutscene;
	for (TPair<FString, FHalloramaActiveDeadlineState>& Pair : ActiveDeadlines)
	{
		ScheduleOrClearTimer(Pair.Value);
	}
	BroadcastPrimaryDeadlineState();
}

void UHalloramaDeadlineSubsystem::NotifyTeleportWarpElapsed(double WarpDurationSec)
{
	if (WarpDurationSec <= 0.0)
	{
		return;
	}
	TArray<FString> ActiveIds;
	ActiveDeadlines.GetKeys(ActiveIds);
	for (const FString& DlId : ActiveIds)
	{
		const FHalloramaDeadlineDefinition* Def = Definitions.Find(DlId);
		if (!Def || !Def->bIncludeTeleportTravel)
		{
			continue;
		}
		FString IgnoredErr;
		AdvanceTimer(DlId, WarpDurationSec, IgnoredErr);
	}
}

void UHalloramaDeadlineSubsystem::HandleDeadlineExpired(FString DeadlineId)
{
	ExecuteExpiry(DeadlineId);
}

void UHalloramaDeadlineSubsystem::ExecuteExpiry(const FString& DeadlineId)
{
	const FHalloramaDeadlineDefinition* Def = Definitions.Find(DeadlineId);
	if (!Def || DifficultyMode == EHalloramaDifficultyMode::NoFail)
	{
		return;
	}

	UHalloramaWorldStateSubsystem* WS = ResolveWorldState();
	if (WS && Def->bHasSuccessCondition &&
		Def->SuccessCondition.Evaluate(WS->GetVar(Def->SuccessCondition.VarKey)))
	{
		CancelDeadline(DeadlineId, TEXT("already_succeeded"));
		return;
	}

	// Cancel first so fallback mutations don't trigger recursive callbacks
	CancelDeadline(DeadlineId, TEXT("expired"));

	if (WS)
	{
		for (const FHalloramaDeadlineEffect& Eff : Def->FallbackEffects)
		{
			WS->SetVar(Eff.VarKey, Eff.SetValue, FString::Printf(TEXT("deadline_expired_%s"), *DeadlineId));
		}
	}

	if (!TraceLogger.IsValid())
	{
		TraceLogger = FHalloramaTraceLogger::GetDefault();
	}
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("deadline_id"), DeadlineId);
	Payload->SetStringField(TEXT("fallback_rule"), Def->FallbackRule);
	if (!Def->FallbackSpawnEntityId.IsEmpty())
	{
		Payload->SetStringField(TEXT("spawn_entity_id"), Def->FallbackSpawnEntityId);
	}
	if (!Def->FallbackCutsceneId.IsEmpty())
	{
		Payload->SetStringField(TEXT("cutscene_id"), Def->FallbackCutsceneId);
	}
	TraceLogger->LogEvent(TEXT("deadline_expired"), Payload);
}

bool UHalloramaDeadlineSubsystem::IsDeadlineActive(const FString& DeadlineId) const
{
	return ActiveDeadlines.Contains(DeadlineId);
}

double UHalloramaDeadlineSubsystem::GetRemainingSec(const FString& DeadlineId) const
{
	if (const FHalloramaActiveDeadlineState* State = ActiveDeadlines.Find(DeadlineId))
	{
		return State->RemainingSec;
	}
	return 0.0;
}

bool UHalloramaDeadlineSubsystem::IsDeadlinePaused(const FString& DeadlineId) const
{
	if (const FHalloramaActiveDeadlineState* State = ActiveDeadlines.Find(DeadlineId))
	{
		return State->bPaused;
	}
	return false;
}

const FHalloramaDeadlineDefinition* UHalloramaDeadlineSubsystem::GetDefinition(const FString& DeadlineId) const
{
	return Definitions.Find(DeadlineId);
}

TArray<FHalloramaActiveTimer> UHalloramaDeadlineSubsystem::ExportActiveTimersForSave()
{
	TArray<FHalloramaActiveTimer> Out;
	TArray<FString> Keys;
	ActiveDeadlines.GetKeys(Keys);
	Keys.Sort();
	for (const FString& Key : Keys)
	{
		FHalloramaActiveDeadlineState& State = ActiveDeadlines[Key];
		SnapshotLiveRemaining(State);
		FHalloramaActiveTimer T;
		T.DeadlineId = State.DeadlineId;
		T.RemainingSec = State.RemainingSec;
		T.bPaused = State.bPaused;
		Out.Add(T);
	}
	return Out;
}

void UHalloramaDeadlineSubsystem::RestoreActiveTimersFromLoad(const TArray<FHalloramaActiveTimer>& Timers)
{
	ClearAllActiveDeadlines();
	UHalloramaWorldStateSubsystem* WS = ResolveWorldState();
	for (const FHalloramaActiveTimer& Timer : Timers)
	{
		const FHalloramaDeadlineDefinition* Def = Definitions.Find(Timer.DeadlineId);
		if (!Def)
		{
			continue;
		}
		if (WS && Def->bHasSuccessCondition &&
			Def->SuccessCondition.Evaluate(WS->GetVar(Def->SuccessCondition.VarKey)))
		{
			continue;
		}

		FHalloramaActiveDeadlineState Restored;
		Restored.DeadlineId = Timer.DeadlineId;
		Restored.RemainingSec = FMath::Max(0.0, Timer.RemainingSec);
		Restored.bPaused = Timer.bPaused;
		// Re-register dirty-flag success_condition subscription cleanly on reload!
		BindSuccessSubscription(Restored, *Def);
		if (!Timer.bPaused)
		{
			ScheduleOrClearTimer(Restored);
		}
		ActiveDeadlines.Add(Restored.DeadlineId, Restored);
	}
	RefreshDisplayHeartbeatTimer();
	BroadcastPrimaryDeadlineState();
}

void UHalloramaDeadlineSubsystem::ClearAllActiveDeadlines()
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(DisplayHeartbeatHandle);
	}
	TArray<FString> Keys;
	ActiveDeadlines.GetKeys(Keys);
	for (const FString& Key : Keys)
	{
		CancelDeadline(Key, TEXT("clear_all"));
	}
	ActiveDeadlines.Empty();
	BroadcastPrimaryDeadlineState();
}

bool UHalloramaDeadlineSubsystem::IsLiveGameplayWorld()
{
	return !IsRunningCommandlet() && !IsRunningDedicatedServer() && GEngine && GEngine->GameViewport != nullptr;
}

void UHalloramaDeadlineSubsystem::RefreshDisplayHeartbeatTimer()
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}
	FTimerManager& TM = World->GetTimerManager();
	if (ActiveDeadlines.Num() > 0 && IsLiveGameplayWorld())
	{
		if (!TM.IsTimerActive(DisplayHeartbeatHandle))
		{
			TM.SetTimer(
				DisplayHeartbeatHandle,
				this,
				&UHalloramaDeadlineSubsystem::HandleDisplayHeartbeat,
				0.1f,
				true
			);
		}
	}
	else
	{
		TM.ClearTimer(DisplayHeartbeatHandle);
	}
}

void UHalloramaDeadlineSubsystem::HandleDisplayHeartbeat()
{
	BroadcastPrimaryDeadlineState();
}

void UHalloramaDeadlineSubsystem::BroadcastPrimaryDeadlineState()
{
	FString DlId;
	double Rem = 0.0;
	double Dur = 0.0;
	bool bPaused = false;
	const bool bActive = GetPrimaryActiveDeadline(DlId, Rem, Dur, bPaused);
	OnDeadlineStateChanged.Broadcast(DlId, bActive, Rem, bPaused, DifficultyMode);
}

bool UHalloramaDeadlineSubsystem::GetPrimaryActiveDeadline(
	FString& OutDeadlineId,
	double& OutRemainingSec,
	double& OutDurationSec,
	bool& OutPaused
)
{
	if (ActiveDeadlines.Num() == 0)
	{
		OutDeadlineId.Empty();
		OutRemainingSec = 0.0;
		OutDurationSec = 0.0;
		OutPaused = false;
		return false;
	}
	TArray<FString> Keys;
	ActiveDeadlines.GetKeys(Keys);
	Keys.Sort();
	FHalloramaActiveDeadlineState& State = ActiveDeadlines[Keys[0]];
	SnapshotLiveRemaining(State);
	const FHalloramaDeadlineDefinition* Def = Definitions.Find(State.DeadlineId);
	OutDeadlineId = State.DeadlineId;
	OutRemainingSec = State.RemainingSec;
	OutDurationSec = Def ? Def->DurationSec : State.RemainingSec;
	OutPaused = State.bPaused;
	return true;
}
